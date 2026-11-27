#include "MainComponent.h"

using namespace juce;
using namespace mdaw;

//==============================================================================
PluginWindow::PluginWindow (AudioPluginInstance& p, std::function<void()> onClose)
    : DocumentWindow (p.getName(), Theme::bg, DocumentWindow::closeButton), onClosed (std::move (onClose))
{
    setUsingNativeTitleBar (true);
    AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
    if (ed == nullptr) ed = new GenericAudioProcessorEditor (p);
    setContentOwned (ed, true);
    setResizable (ed->isResizable(), false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

//==============================================================================
namespace
{
    class ScanThread : public ThreadWithProgressWindow
    {
    public:
        ScanThread (Engine& e, File pedal, std::function<void (int, StringArray)> done)
            : ThreadWithProgressWindow ("Scanning VST3 plugins...", true, true), engine (e), deadMansPedal (std::move (pedal)), onDone (std::move (done)) {}

        void run() override
        {
            for (auto* format : engine.formatManager.getFormats())
            {
                if (format->getName() != "VST3") continue;
                PluginDirectoryScanner scanner (engine.knownPlugins, *format, format->getDefaultLocationsToSearch(), true, deadMansPedal, false);
                String name;
                for (;;)
                {
                    if (threadShouldExit()) return;
                    setStatusMessage ("Scanning: " + scanner.getNextPluginFileThatWillBeScanned());
                    setProgress (scanner.getProgress());
                    if (! scanner.scanNextFile (true, name)) break;
                }
                failed.addArray (scanner.getFailedFiles());
            }
        }

        void threadComplete (bool) override
        {
            if (onDone) onDone (engine.knownPlugins.getNumTypes(), failed);
        }

    private:
        Engine& engine;
        File deadMansPedal;
        std::function<void (int, StringArray)> onDone;
        StringArray failed;
    };

    class ExportThread : public ThreadWithProgressWindow
    {
    public:
        ExportThread (Engine& e, File f, int64 s, int64 en, std::function<void (bool, String)> done)
            : ThreadWithProgressWindow ("Exporting mix...", true, true), engine (e), file (std::move (f)), start (s), end (en), onDone (std::move (done)) {}

        void run() override
        {
            ok = engine.renderToFile (file, start, end, 2.0, [this] (float p) { setProgress (p); return ! threadShouldExit(); }, error);
        }
        void threadComplete (bool) override { if (onDone) onDone (ok, error); }

    private:
        Engine& engine;
        File file;
        int64 start, end;
        std::function<void (bool, String)> onDone;
        bool ok = false;
        String error;
    };
}

//==============================================================================
MainComponent::MainComponent()
    : engineOwner (std::make_unique<Engine>()), engine (*engineOwner), arrange (engine), mixer (engine)
{
    PropertiesFile::Options o;
    o.applicationName = "MateoDAW";
    o.filenameSuffix = ".settings";
    o.folderName = "MateoDAW";
    o.osxLibrarySubFolder = "Application Support";
    props.setStorageParameters (o);

    // plugin list
    if (auto xml = XmlDocument::parse (pluginListFile())) engine.knownPlugins.recreateFromXml (*xml);

    // audio device (prefer ASIO the first time, e.g. RME)
    auto saved = props.getUserSettings()->getXmlValue ("audioDevice");
    engine.deviceManager.initialise (64, 64, saved.get(), true);
    if (saved == nullptr)
        for (auto* type : engine.deviceManager.getAvailableDeviceTypes())
            if (type->getTypeName() == "ASIO") { engine.deviceManager.setCurrentAudioDeviceType ("ASIO", true); break; }
    engine.deviceManager.addAudioCallback (&engine);
    engine.deviceManager.addChangeListener (this);
    engine.onRecordingFinished = [this] { arrange.repaint(); };

    auto add = [this] (TextButton& b, const String& tip, std::function<void()> fn, Colour on = Theme::accent)
    {
        b.setWantsKeyboardFocus (false);
        b.setTooltip (tip);
        b.setColour (TextButton::buttonOnColourId, on);
        b.onClick = std::move (fn);
        addAndMakeVisible (b);
    };
    add (newBtn, "New project (Ctrl+N)", [this] { newProject(); });
    add (openBtn, "Open project (Ctrl+O)", [this] { openProject(); });
    add (saveBtn, "Save project (Ctrl+S)", [this] { saveProject (false); });
    add (saveAsBtn, "Save project as...", [this] { saveProject (true); });
    add (importBtn, "Import audio files (WAV, AIFF, FLAC, MP3) at the playhead", [this] { importAudio(); });
    add (exportBtn, "Export the mix to WAV (loop range if LOOP is on)", [this] { exportMix(); });
    add (audioBtn, "Audio device settings (ASIO, buffer size, channels)", [this] { showAudioSettings(); });
    add (pluginsBtn, "Scan for VST3 plugins", [this] { scanPlugins(); });
    add (addAudioBtn, "Add audio track", [this] { engine.addTrack (TrackType::Audio); });
    add (addBusBtn, "Add bus (route tracks to it, e.g. backing vocals)", [this] { engine.addTrack (TrackType::Bus); });
    add (addFxBtn, "Add FX return (feed it with sends, e.g. reverb)", [this] { engine.addTrack (TrackType::FX); });
    add (mixerBtn, "Arrange / Mixer (Tab)", [this] { setMixerVisible (! mixerVisible); });
    add (homeBtn, "Go to start (Home)", [this] { engine.setPosition (0); arrange.scrollToStart(); });
    add (playBtn, "Play / stop (Space)", [this] { togglePlay(); });
    add (stopBtn, "Stop (press twice: go to start)", [this]
    {
        if (! engine.playing.load()) { engine.setPosition (0); arrange.scrollToStart(); }
        engine.stop();
    });
    add (recBtn, "Record armed tracks (R)", [this]
    {
        bool armed = false;
        for (auto& t : engine.tracks) if (t->type == TrackType::Audio && t->arm.load()) armed = true;
        if (! armed && ! engine.recording.load()) { showError ("Record", "Arm a track first (R button on the track)."); return; }
        engine.toggleRecord();
    }, Theme::rec);
    add (loopBtn, "Loop on/off (L). Drag in the upper ruler to set the range.", [this] { engine.loopOn = ! engine.loopOn.load(); });
    add (metroBtn, "Metronome (C)", [this] { engine.metronome = ! engine.metronome.load(); });
    add (snapBtn, "Snap to grid", [this] { arrange.snap = ! arrange.snap; });
    add (zoomOut, "Zoom out (-)", [this] { arrange.zoom (0.8); });
    add (zoomIn, "Zoom in (+)", [this] { arrange.zoom (1.25); });
    recBtn.setColour (TextButton::buttonColourId, Theme::rec.darker (0.6f));

    tempoLabel.setEditable (true);
    tempoLabel.setJustificationType (Justification::centred);
    tempoLabel.setFont (Theme::font (16.0f));
    tempoLabel.setColour (Label::backgroundColourId, Theme::well);
    tempoLabel.setTooltip ("Tempo (double-click to type)");
    tempoLabel.onTextChange = [this]
    {
        const double t = tempoLabel.getText().retainCharacters ("0123456789.,").replaceCharacter (',', '.').getDoubleValue();
        if (t >= 20.0 && t <= 300.0) engine.tempo = t;
        tempoLabel.setText (String (engine.tempo.load(), 2) + " BPM", dontSendNotification);
    };
    tempoLabel.setText (String (engine.tempo.load(), 2) + " BPM", dontSendNotification);
    addAndMakeVisible (tempoLabel);

    arrange.onError = [this] (const String& m) { showError ("Import", m); };
    addAndMakeVisible (arrange);
    mixer.openEditor = [this] (AudioPluginInstance* p) { openPluginEditor (p); };
    mixer.closeEditor = [this] (AudioPluginInstance* p) { closePluginEditor (p); };
    addChildComponent (mixer);

    // start with one audio track
    engine.addTrack (TrackType::Audio);

    setWantsKeyboardFocus (true);
    setSize (1500, 900);
    startTimerHz (30);
    updateTitle();
}

MainComponent::~MainComponent()
{
    stopTimer();
    closeAllPluginWindows();
    engine.deviceManager.removeChangeListener (this);
    engine.deviceManager.removeAudioCallback (&engine);
}

File MainComponent::pluginListFile() const
{
    auto dir = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("MateoDAW");
    dir.createDirectory();
    return dir.getChildFile ("plugins.xml");
}

void MainComponent::changeListenerCallback (ChangeBroadcaster*)
{
    if (auto xml = engine.deviceManager.createStateXml())
    {
        props.getUserSettings()->setValue ("audioDevice", xml.get());
        props.saveIfNeeded();
    }
}

//==============================================================================
void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (84);
    statusArea = r.removeFromBottom (22);

    auto row1 = top.removeFromTop (40).reduced (8, 5);
    logoArea = row1.removeFromLeft (150);
    for (auto* b : { &newBtn, &openBtn, &saveBtn, &saveAsBtn })   { b->setBounds (row1.removeFromLeft (b == &saveAsBtn ? 72 : 56)); row1.removeFromLeft (3); }
    row1.removeFromLeft (14);
    for (auto* b : { &importBtn, &exportBtn })                    { b->setBounds (row1.removeFromLeft (66)); row1.removeFromLeft (3); }
    row1.removeFromLeft (14);
    for (auto* b : { &audioBtn, &pluginsBtn })                    { b->setBounds (row1.removeFromLeft (70)); row1.removeFromLeft (3); }
    mixerBtn.setBounds (row1.removeFromRight (90));
    row1.removeFromRight (20);
    for (auto* b : { &addFxBtn, &addBusBtn, &addAudioBtn })       { b->setBounds (row1.removeFromRight (72)); row1.removeFromRight (3); }

    auto row2 = top.reduced (8, 4);
    homeBtn.setBounds (row2.removeFromLeft (40)); row2.removeFromLeft (3);
    playBtn.setBounds (row2.removeFromLeft (70)); row2.removeFromLeft (3);
    stopBtn.setBounds (row2.removeFromLeft (64)); row2.removeFromLeft (3);
    recBtn.setBounds (row2.removeFromLeft (60)); row2.removeFromLeft (12);
    loopBtn.setBounds (row2.removeFromLeft (60)); row2.removeFromLeft (3);
    metroBtn.setBounds (row2.removeFromLeft (64)); row2.removeFromLeft (3);
    snapBtn.setBounds (row2.removeFromLeft (60)); row2.removeFromLeft (16);
    positionArea = row2.removeFromLeft (300);
    row2.removeFromLeft (10);
    tempoLabel.setBounds (row2.removeFromLeft (120).reduced (0, 2));
    row2.removeFromLeft (16);
    zoomOut.setBounds (row2.removeFromLeft (34)); row2.removeFromLeft (3);
    zoomIn.setBounds (row2.removeFromLeft (34));

    arrange.setBounds (r);
    mixer.setBounds (r);
}

void MainComponent::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
    g.setColour (Theme::panel);
    g.fillRect (0, 0, getWidth(), 84);
    g.setColour (Theme::edge);
    g.drawHorizontalLine (40, 0.0f, (float) getWidth());
    g.drawHorizontalLine (83, 0.0f, (float) getWidth());

    g.setFont (Theme::font (22.0f));
    g.setColour (Theme::accent);
    g.drawText ("MATEO", logoArea.withWidth (90), Justification::centredLeft);
    g.setColour (Theme::text);
    g.drawText ("DAW", logoArea.withTrimmedLeft (84), Justification::centredLeft);

    // position display
    auto p = positionArea.toFloat();
    g.setColour (Theme::well);
    g.fillRoundedRectangle (p, 5.0f);
    const double sr = engine.sampleRate;
    const double sec = (double) engine.position.load() / sr;
    const double beats = sec * engine.tempo.load() / 60.0;
    const int bar = (int) (beats / engine.beatsPerBar) + 1;
    const int beat = (int) std::fmod (beats, (double) engine.beatsPerBar) + 1;
    const int sixteenth = (int) std::fmod (beats * 4.0, 4.0) + 1;
    g.setFont (Theme::font (20.0f));
    g.setColour (engine.recording.load() ? Theme::rec : Theme::accent);
    g.drawText (String (bar).paddedLeft ('0', 3) + " . " + String (beat) + " . " + String (sixteenth), p.removeFromLeft (150.0f).toNearestInt(), Justification::centred);
    const int mins = (int) (sec / 60.0);
    g.setColour (Theme::text);
    g.drawText (String (mins).paddedLeft ('0', 2) + ":" + String (std::fmod (sec, 60.0), 3).paddedLeft ('0', 6), p.toNearestInt(), Justification::centred);

    // status bar
    g.setColour (Theme::panel);
    g.fillRect (statusArea);
    g.setFont (Theme::font (11.0f, false));
    g.setColour (Theme::dim);
    String st;
    if (auto* d = engine.deviceManager.getCurrentAudioDevice())
        st << d->getTypeName() << ": " << d->getName() << "   " << String (d->getCurrentSampleRate(), 0) << " Hz   buffer "
           << d->getCurrentBufferSizeSamples() << "   in " << engine.numActiveInputs() << "   rec offset " << engine.recordLatency() << " smp   CPU "
           << String (roundToInt (engine.cpuLoad.load() * 100.0f)) << " %";
    else
        st << "No audio device - click AUDIO";
    g.drawText (st, statusArea.reduced (8, 0), Justification::centredLeft);
    g.drawText (engine.projectFile.existsAsFile() ? engine.projectFile.getFullPathName() : String ("Unsaved project"),
                statusArea.reduced (8, 0), Justification::centredRight);
}

void MainComponent::timerCallback()
{
    // decay meters
    auto decay = [] (Track& t) { t.meterL = t.meterL.load() * 0.82f; t.meterR = t.meterR.load() * 0.82f; };
    for (auto& t : engine.tracks) decay (*t);
    decay (*engine.master);

    playBtn.setToggleState (engine.playing.load(), dontSendNotification);
    recBtn.setToggleState (engine.recording.load(), dontSendNotification);
    loopBtn.setToggleState (engine.loopOn.load(), dontSendNotification);
    metroBtn.setToggleState (engine.metronome.load(), dontSendNotification);
    snapBtn.setToggleState (arrange.snap, dontSendNotification);
    mixerBtn.setToggleState (mixerVisible, dontSendNotification);
    if (! tempoLabel.isBeingEdited()) tempoLabel.setText (String (engine.tempo.load(), 2) + " BPM", dontSendNotification);

    if (mixerVisible) mixer.refresh(); else arrange.refresh();
    repaint (positionArea);
    repaint (statusArea);

    if (Component::getCurrentlyFocusedComponent() == nullptr && isShowing()) grabKeyboardFocus();
}

bool MainComponent::keyPressed (const KeyPress& k)
{
    const auto c = k.getTextCharacter();
    const bool cmd = k.getModifiers().isCommandDown();
    if (k == KeyPress::spaceKey) { togglePlay(); return true; }
    if (k == KeyPress::homeKey) { engine.setPosition (0); arrange.scrollToStart(); return true; }
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { arrange.deleteSelected(); return true; }
    if (k == KeyPress::tabKey) { setMixerVisible (! mixerVisible); return true; }
    if (cmd && (c == 's' || c == 'S' || k.getKeyCode() == 'S')) { saveProject (k.getModifiers().isShiftDown()); return true; }
    if (cmd && k.getKeyCode() == 'O') { openProject(); return true; }
    if (cmd && k.getKeyCode() == 'N') { newProject(); return true; }
    if (cmd) return false;
    switch (CharacterFunctions::toLowerCase (c))
    {
        case 'r': recBtn.triggerClick(); return true;
        case 'l': engine.loopOn = ! engine.loopOn.load(); return true;
        case 'c': engine.metronome = ! engine.metronome.load(); return true;
        case 's': arrange.splitSelectedAtPlayhead(); return true;
        case 'd': arrange.duplicateSelected(); return true;
        case '+': case '=': arrange.zoom (1.25); return true;
        case '-': arrange.zoom (0.8); return true;
        default: break;
    }
    return false;
}

//==============================================================================
void MainComponent::togglePlay()
{
    if (engine.playing.load()) engine.stop();
    else engine.play();
}

void MainComponent::setMixerVisible (bool v)
{
    mixerVisible = v;
    mixer.setVisible (v);
    arrange.setVisible (! v);
    if (v) mixer.rebuild(); else arrange.rebuild();
}

void MainComponent::showError (const String& title, const String& msg)
{
    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, title, msg);
}

void MainComponent::updateTitle()
{
    if (auto* w = findParentComponentOfClass<DocumentWindow>())
        w->setName ("Mateo DAW  -  " + (engine.projectFile.existsAsFile() ? engine.projectFile.getFileNameWithoutExtension() : String ("Untitled")));
}

void MainComponent::openPluginEditor (AudioPluginInstance* p)
{
    if (p == nullptr) return;
    auto it = pluginWindows.find (p);
    if (it != pluginWindows.end()) { it->second->toFront (true); return; }
    pluginWindows[p] = std::make_unique<PluginWindow> (*p, [this, p] { MessageManager::callAsync ([this, p] { closePluginEditor (p); }); });
}

void MainComponent::closePluginEditor (AudioPluginInstance* p)
{
    pluginWindows.erase (p);
}

void MainComponent::closeAllPluginWindows()
{
    pluginWindows.clear();
}

//==============================================================================
void MainComponent::newProject()
{
    closeAllPluginWindows();
    engine.newProject();
    engine.addTrack (TrackType::Audio);
    arrange.rebuild();
    mixer.rebuild();
    updateTitle();
}

void MainComponent::openProjectFile (const File& f)
{
    closeAllPluginWindows();
    String err;
    if (! engine.loadProject (f, err)) { showError ("Open project", err); return; }
    if (err.isNotEmpty()) showError ("Open project", "Opened with problems:\n" + err);
    arrange.rebuild();
    mixer.rebuild();
    updateTitle();
}

void MainComponent::openProject()
{
    chooser = std::make_unique<FileChooser> ("Open Mateo DAW project", File::getSpecialLocation (File::userDocumentsDirectory), "*.mdaw");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        if (fc.getResult().existsAsFile()) openProjectFile (fc.getResult());
    });
}

void MainComponent::saveProject (bool saveAs, std::function<void()> after)
{
    if (! saveAs && engine.projectFile.existsAsFile())
    {
        String err;
        if (! engine.saveProject (engine.projectFile, err)) showError ("Save", err);
        else if (after) after();
        return;
    }
    chooser = std::make_unique<FileChooser> ("Save Mateo DAW project", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Mateo DAW"), "*.mdaw");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this, after] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File()) return;
        f = f.withFileExtension ("mdaw");
        f.getParentDirectory().createDirectory();
        String err;
        if (! engine.saveProject (f, err)) { showError ("Save", err); return; }
        updateTitle();
        if (after) after();
    });
}

void MainComponent::importAudio()
{
    chooser = std::make_unique<FileChooser> ("Import audio", File::getSpecialLocation (File::userMusicDirectory), "*.wav;*.wave;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                          [this] (const FileChooser& fc)
    {
        Track* target = engine.findTrack (arrange.selectedTrackId);
        if (target != nullptr && target->type != TrackType::Audio) target = nullptr;
        if (target != nullptr && ! target->clips.empty()) target = nullptr;   // keep existing material: use a new track
        StringArray errors;
        for (auto& f : fc.getResults())
        {
            String err;
            if (! engine.importAudio (f, target, engine.position.load(), err)) errors.add (err);
            target = nullptr;
        }
        if (! errors.isEmpty()) showError ("Import", errors.joinIntoString ("\n"));
    });
}

void MainComponent::exportMix()
{
    const bool useLoop = engine.loopOn.load() && engine.loopEnd.load() > engine.loopStart.load();
    const int64 s = useLoop ? engine.loopStart.load() : 0;
    const int64 e = useLoop ? engine.loopEnd.load() : engine.editLength();
    if (e <= s) { showError ("Export", "The project is empty."); return; }

    const auto name = engine.projectFile.existsAsFile() ? engine.projectFile.getFileNameWithoutExtension() : String ("Mix");
    chooser = std::make_unique<FileChooser> ("Export mix (WAV 24-bit)", File::getSpecialLocation (File::userMusicDirectory).getChildFile (name + ".wav"), "*.wav");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this, s, e] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File()) return;
        f = f.withFileExtension ("wav");
        worker = std::make_unique<ExportThread> (engine, f, s, e, [this, f] (bool ok, String err)
        {
            MessageManager::callAsync ([this, ok, err, f]
            {
                worker.reset();
                if (ok) AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Export", "Mix saved:\n" + f.getFullPathName());
                else showError ("Export", err);
            });
        });
        worker->launchThread();
    });
}

void MainComponent::showAudioSettings()
{
    DialogWindow::LaunchOptions o;
    auto* sel = new AudioDeviceSelectorComponent (engine.deviceManager, 0, 64, 2, 64, false, false, false, false);
    sel->setSize (620, 520);
    o.content.setOwned (sel);
    o.dialogTitle = "Audio settings";
    o.dialogBackgroundColour = Theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::scanPlugins()
{
    auto pedal = pluginListFile().getSiblingFile ("scan_in_progress.txt");
    worker = std::make_unique<ScanThread> (engine, pedal, [this] (int count, StringArray failed)
    {
        MessageManager::callAsync ([this, count, failed]
        {
            worker.reset();
            if (auto xml = engine.knownPlugins.createXml()) xml->writeTo (pluginListFile());
            String msg = "Found " + String (count) + " plugins.";
            if (! failed.isEmpty()) msg << "\n\nCould not load:\n" << failed.joinIntoString ("\n");
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Plugins", msg);
        });
    });
    worker->launchThread();
}

void MainComponent::confirmQuit (std::function<void()> quit)
{
    if (engine.tracks.empty() || (engine.tracks.size() == 1 && engine.tracks[0]->clips.empty() && engine.tracks[0]->plugins.empty()))
    {
        quit();
        return;
    }
    AlertWindow::showYesNoCancelBox (MessageBoxIconType::QuestionIcon, "Mateo DAW", "Save changes before closing?",
                                     "Save", "Don't save", "Cancel", this,
                                     ModalCallbackFunction::create ([this, quit] (int r)
    {
        if (r == 1) saveProject (false, quit);
        else if (r == 2) quit();
    }));
}
