#pragma once
#include "Engine.h"
#include "Theme.h"
#include "ArrangeView.h"
#include "MixerView.h"

class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioPluginInstance&, std::function<void()> onClose);
    void closeButtonPressed() override { if (onClosed) onClosed(); }
private:
    std::function<void()> onClosed;
};

class MainComponent : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    void openProjectFile (const juce::File&);
    void confirmQuit (std::function<void()> quit);

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void newProject();
    void openProject();
    void saveProject (bool saveAs, std::function<void()> after = {});
    void importAudio();
    void exportMix();
    void showAudioSettings();
    void scanPlugins();
    void togglePlay();
    void setMixerVisible (bool);
    void openPluginEditor (juce::AudioPluginInstance*);
    void closePluginEditor (juce::AudioPluginInstance*);
    void closeAllPluginWindows();
    void showError (const juce::String& title, const juce::String& msg);
    void updateTitle();
    juce::File pluginListFile() const;

    std::unique_ptr<mdaw::Engine> engineOwner;
    mdaw::Engine& engine;
    juce::ApplicationProperties props;
    juce::TooltipWindow tooltips { this, 600 };

    juce::TextButton newBtn { "NEW" }, openBtn { "OPEN" }, saveBtn { "SAVE" }, saveAsBtn { "SAVE AS" },
                     importBtn { "IMPORT" }, exportBtn { "EXPORT" }, audioBtn { "AUDIO" }, pluginsBtn { "PLUGINS" },
                     addAudioBtn { "+ AUDIO" }, addBusBtn { "+ BUS" }, addFxBtn { "+ FX" }, mixerBtn { "MIXER" },
                     homeBtn { "|<" }, playBtn { "PLAY" }, stopBtn { "STOP" }, recBtn { "REC" }, loopBtn { "LOOP" },
                     metroBtn { "CLICK" }, snapBtn { "SNAP" }, zoomOut { "-" }, zoomIn { "+" };
    juce::Label tempoLabel;
    juce::Rectangle<int> positionArea, statusArea, logoArea;

    ArrangeView arrange;
    MixerView mixer;
    bool mixerVisible = false;

    std::map<juce::AudioProcessor*, std::unique_ptr<PluginWindow>> pluginWindows;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> worker;
};
