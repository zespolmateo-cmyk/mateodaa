#include "MixerView.h"

using namespace juce;
using namespace mdaw;

//==============================================================================
ChannelStrip::ChannelStrip (Engine& e, Track& t, bool isMaster) : engine (e), track (t), master (isMaster)
{
    name.setText (t.name, dontSendNotification);
    name.setJustificationType (Justification::centred);
    name.setEditable (false, ! isMaster, false);
    name.onTextChange = [this] { track.name = name.getText(); };
    addAndMakeVisible (name);

    const bool audio = t.type == TrackType::Audio && ! isMaster;
    if (audio)
    {
        const auto names = engine.inputNames();
        for (int i = 0; i < names.size(); ++i) input.addItem ("In " + String (i + 1), i + 1);
        for (int i = 0; i + 1 < names.size(); i += 2) input.addItem ("In " + String (i + 1) + "+" + String (i + 2), 1000 + i);
        if (names.isEmpty()) input.addItem ("No inputs", 1);
        input.setSelectedId (t.inputStereo.load() ? 1000 + t.inputChannel.load() : 1 + t.inputChannel.load(), dontSendNotification);
        input.onChange = [this]
        {
            const int id = input.getSelectedId();
            if (id >= 1000) { track.inputChannel = id - 1000; track.inputStereo = true; }
            else if (id >= 1) { track.inputChannel = id - 1; track.inputStereo = false; }
        };
        input.setWantsKeyboardFocus (false);
        addAndMakeVisible (input);
    }

    for (int i = 0; i < 6; ++i)
    {
        auto& b = inserts[i];
        b.setWantsKeyboardFocus (false);
        b.setColour (TextButton::buttonOnColourId, t.colour.withAlpha (0.8f));
        b.onClickMods = [this, i] (bool popup) { insertClicked (i, nullptr, popup); };
        b.setTooltip ("Click: add / open plugin.  Right-click: bypass / remove");
        addAndMakeVisible (b);
    }

    if (! isMaster && t.type != TrackType::FX)
    {
        for (int s = 0; s < Track::numSends; ++s)
        {
            auto& cb = sendTarget[s];
            cb.addItem ("send -", 1);
            for (auto& fx : engine.tracks)
                if (fx->type == TrackType::FX) cb.addItem (fx->name, 100 + fx->id);
            cb.setSelectedId (t.sends[s].targetId.load() > 0 ? 100 + t.sends[s].targetId.load() : 1, dontSendNotification);
            cb.onChange = [this, s] { const int id = sendTarget[s].getSelectedId(); track.sends[s].targetId = id >= 100 ? id - 100 : -1; };
            cb.setWantsKeyboardFocus (false);
            addAndMakeVisible (cb);

            auto& k = sendLevel[s];
            k.setSliderStyle (Slider::RotaryVerticalDrag);
            k.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
            k.setRange (-60.0, 6.0, 0.1);
            k.setSkewFactorFromMidPoint (-12.0);
            k.setValue (t.sends[s].levelDb.load(), dontSendNotification);
            k.setDoubleClickReturnValue (true, 0.0);
            k.setPopupDisplayEnabled (true, true, this);
            k.setTextValueSuffix (" dB");
            k.onValueChange = [this, s] { track.sends[s].levelDb = (float) sendLevel[s].getValue(); };
            k.setWantsKeyboardFocus (false);
            addAndMakeVisible (k);

            auto& p = sendPre[s];
            p.setButtonText ("P");
            p.setTooltip ("Pre-fader send");
            p.setClickingTogglesState (true);
            p.setToggleState (t.sends[s].pre.load(), dontSendNotification);
            p.onClick = [this, s] { track.sends[s].pre = sendPre[s].getToggleState(); };
            p.setWantsKeyboardFocus (false);
            addAndMakeVisible (p);
        }
    }

    if (! isMaster && t.type != TrackType::FX)
    {
        output.addItem ("-> Master", 1);
        for (auto& b : engine.tracks)
            if (b->type == TrackType::Bus && b.get() != &t) output.addItem ("-> " + b->name, 100 + b->id);
        output.setSelectedId (t.outputId.load() > 0 ? 100 + t.outputId.load() : 1, dontSendNotification);
        output.onChange = [this] { const int id = output.getSelectedId(); track.outputId = id >= 100 ? id - 100 : -1; };
        output.setWantsKeyboardFocus (false);
        addAndMakeVisible (output);
    }

    pan.setSliderStyle (Slider::RotaryVerticalDrag);
    pan.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    pan.setRange (-1.0, 1.0, 0.01);
    pan.getProperties().set ("bipolar", true);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.onValueChange = [this] { track.pan = (float) pan.getValue(); };
    pan.setWantsKeyboardFocus (false);
    if (! isMaster) addAndMakeVisible (pan);

    fader.setSliderStyle (Slider::LinearVertical);
    fader.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    fader.setRange (-60.0, 12.0, 0.1);
    fader.setSkewFactorFromMidPoint (-10.0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.onValueChange = [this] { track.volumeDb = (float) fader.getValue(); repaint (dbArea); };
    fader.setWantsKeyboardFocus (false);
    addAndMakeVisible (fader);

    auto setupBtn = [this] (TextButton& b, Colour c, std::atomic<bool>& flag)
    {
        b.setClickingTogglesState (true);
        b.setColour (TextButton::buttonOnColourId, c);
        b.onClick = [&b, &flag] { flag = b.getToggleState(); };
        b.setWantsKeyboardFocus (false);
        addAndMakeVisible (b);
    };
    setupBtn (mute, Theme::mute, t.mute);
    if (! isMaster) setupBtn (solo, Theme::solo, t.solo);
    if (audio) { setupBtn (arm, Theme::rec, t.arm); setupBtn (monitor, Theme::monitor, t.monitor); }

    refresh();
}

void ChannelStrip::refresh()
{
    if (! fader.isMouseButtonDown()) fader.setValue (track.volumeDb.load(), dontSendNotification);
    if (! pan.isMouseButtonDown()) pan.setValue (track.pan.load(), dontSendNotification);
    mute.setToggleState (track.mute.load(), dontSendNotification);
    solo.setToggleState (track.solo.load(), dontSendNotification);
    arm.setToggleState (track.arm.load(), dontSendNotification);
    monitor.setToggleState (track.monitor.load(), dontSendNotification);
    if (! name.isBeingEdited() && name.getText() != track.name) name.setText (track.name, dontSendNotification);

    for (int i = 0; i < 6; ++i)
    {
        String txt = "-";
        bool on = false;
        if (i < (int) track.plugins.size() && track.plugins[(size_t) i]->instance != nullptr)
        {
            txt = track.plugins[(size_t) i]->instance->getName();
            on = ! track.plugins[(size_t) i]->bypass.load();
        }
        else if (i == (int) track.plugins.size()) txt = "+ insert";
        if (inserts[i].getButtonText() != txt) inserts[i].setButtonText (txt);
        inserts[i].setToggleState (on, dontSendNotification);
        inserts[i].setEnabled (i <= (int) track.plugins.size());
    }
    repaint (meterArea);
}

void ChannelStrip::insertClicked (int slot, const MouseEvent*, bool popup)
{
    if (slot >= (int) track.plugins.size()) { showPluginMenu(); return; }
    auto* inst = track.plugins[(size_t) slot]->instance.get();
    if (! popup) { if (openEditor) openEditor (inst); return; }

    PopupMenu m;
    m.addItem (1, "Open editor");
    m.addItem (2, "Bypass", true, track.plugins[(size_t) slot]->bypass.load());
    m.addSeparator();
    m.addItem (3, "Remove");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&inserts[slot]), [this, slot, inst] (int r)
    {
        if (slot >= (int) track.plugins.size() || track.plugins[(size_t) slot]->instance.get() != inst) return;
        if (r == 1 && openEditor) openEditor (inst);
        if (r == 2) track.plugins[(size_t) slot]->bypass = ! track.plugins[(size_t) slot]->bypass.load();
        if (r == 3)
        {
            if (closeEditor) closeEditor (inst);
            engine.removePlugin (track, slot);
        }
        refresh();
    });
}

void ChannelStrip::showPluginMenu()
{
    const auto types = engine.knownPlugins.getTypes();
    PopupMenu m;
    if (types.isEmpty())
        m.addItem (-1, "No plugins found: use PLUGINS (scan) in the toolbar", false);
    else
        KnownPluginList::addToMenu (m, types, KnownPluginList::sortByManufacturer);

    m.showMenuAsync (PopupMenu::Options(), [this, types] (int r)
    {
        const int idx = KnownPluginList::getIndexChosenByMenu (types, r);
        if (idx < 0 || idx >= types.size()) return;
        String err;
        if (! engine.addPlugin (track, types.getReference (idx), err))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Plugin", "Could not load " + types.getReference (idx).name + "\n" + err);
        else if (openEditor)
            openEditor (track.plugins.back()->instance.get());
        refresh();
    });
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().reduced (5, 4);
    name.setBounds (r.removeFromTop (22));
    r.removeFromTop (3);
    auto inRow = r.removeFromTop (20);
    if (input.isVisible()) input.setBounds (inRow);
    r.removeFromTop (16);
    for (auto& b : inserts) b.setBounds (r.removeFromTop (20).reduced (0, 1));
    r.removeFromTop (16);
    for (int s = 0; s < Track::numSends; ++s)
    {
        auto row = r.removeFromTop (24);
        sendPre[s].setBounds (row.removeFromRight (18).reduced (0, 3));
        sendLevel[s].setBounds (row.removeFromRight (24));
        sendTarget[s].setBounds (row.reduced (0, 2));
    }
    r.removeFromTop (4);
    output.setBounds (r.removeFromTop (20));
    r.removeFromTop (4);
    pan.setBounds (r.removeFromTop (38).withSizeKeepingCentre (38, 38));
    r.removeFromTop (4);
    auto btns = r.removeFromTop (22);
    const int bw = btns.getWidth() / 4;
    if (track.type == TrackType::Audio && ! master) { arm.setBounds (btns.removeFromLeft (bw).reduced (1)); monitor.setBounds (btns.removeFromRight (bw).reduced (1)); }
    mute.setBounds (btns.removeFromLeft (bw).reduced (1));
    solo.setBounds (btns.removeFromLeft (bw).reduced (1));
    r.removeFromTop (6);
    dbArea = r.removeFromBottom (18);
    meterArea = r.removeFromRight (14);
    fader.setBounds (r);
}

void ChannelStrip::paint (Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (master ? Theme::panel2 : Theme::panel);
    g.fillRect (r.reduced (1, 0));
    g.setColour (track.colour);
    g.fillRect (r.getX() + 1, 0, r.getWidth() - 2, 3);
    g.setColour (Theme::edge);
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());

    g.setFont (Theme::font (10.0f));
    g.setColour (Theme::dim);
    g.drawText ("INSERTS", inserts[0].getX(), inserts[0].getY() - 15, 100, 14, Justification::centredLeft);
    if (sendTarget[0].isVisible())
        g.drawText ("SENDS", sendTarget[0].getX(), sendTarget[0].getY() - 15, 100, 14, Justification::centredLeft);
    if (track.type == TrackType::FX && ! master)
        g.drawText ("FX -> MASTER", 5, output.getY(), getWidth() - 10, 20, Justification::centred);

    // meter
    auto m = meterArea.toFloat().reduced (2.0f, 0.0f);
    g.setColour (Theme::well);
    g.fillRect (m);
    auto lvl = [] (float v) { return jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (v, -60.0f) + 60.0f) / 66.0f); };
    const float l = lvl (track.meterL.load()), rr = lvl (track.meterR.load());
    const float hw = m.getWidth() * 0.5f - 0.5f;
    ColourGradient grad (Theme::rec, 0, m.getY(), Theme::monitor, 0, m.getBottom(), false);
    grad.addColour (0.12, Theme::mute);
    g.setGradientFill (grad);
    g.fillRect (m.getX(), m.getBottom() - m.getHeight() * l, hw, m.getHeight() * l);
    g.fillRect (m.getX() + hw + 1.0f, m.getBottom() - m.getHeight() * rr, hw, m.getHeight() * rr);

    g.setFont (Theme::font (11.0f));
    g.setColour (Theme::text);
    const float v = track.volumeDb.load();
    g.drawText (v <= -59.9f ? String ("-inf") : (v > 0.05f ? "+" : "") + String (v, 1), dbArea, Justification::centred);
}

//==============================================================================
MixerView::MixerView (Engine& e) : engine (e)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);
    rebuild();
}

void MixerView::rebuild()
{
    strips.clear();
    for (auto& t : engine.tracks)
    {
        auto* s = strips.add (new ChannelStrip (engine, *t, false));
        s->openEditor = [this] (AudioPluginInstance* p) { if (openEditor) openEditor (p); };
        s->closeEditor = [this] (AudioPluginInstance* p) { if (closeEditor) closeEditor (p); };
        content.addAndMakeVisible (s);
    }
    masterStrip = std::make_unique<ChannelStrip> (engine, *engine.master, true);
    masterStrip->openEditor = [this] (AudioPluginInstance* p) { if (openEditor) openEditor (p); };
    masterStrip->closeEditor = [this] (AudioPluginInstance* p) { if (closeEditor) closeEditor (p); };
    addAndMakeVisible (*masterStrip);
    lastStructure = engine.structureVersion.load();
    resized();
}

void MixerView::refresh()
{
    if (engine.structureVersion.load() != lastStructure) rebuild();
    for (auto* s : strips) s->refresh();
    if (masterStrip) masterStrip->refresh();
}

void MixerView::resized()
{
    auto r = getLocalBounds();
    if (masterStrip) masterStrip->setBounds (r.removeFromRight (ChannelStrip::width + 10).withTrimmedLeft (10));
    viewport.setBounds (r);
    const int h = r.getHeight() - viewport.getScrollBarThickness();
    content.setSize (jmax (r.getWidth(), strips.size() * ChannelStrip::width), h);
    for (int i = 0; i < strips.size(); ++i) strips[i]->setBounds (i * ChannelStrip::width, 0, ChannelStrip::width, h);
}

void MixerView::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
    if (strips.isEmpty())
    {
        g.setColour (Theme::dim);
        g.setFont (Theme::font (15.0f));
        g.drawText ("No tracks yet. Add tracks with + AUDIO / + BUS / + FX.", getLocalBounds().withTrimmedRight (140), Justification::centred);
    }
}
