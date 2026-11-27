#pragma once
#include "Engine.h"
#include "Theme.h"

/** Button that reports whether it was right-clicked. */
class InsertButton : public juce::TextButton
{
public:
    std::function<void (bool popup)> onClickMods;
    void clicked (const juce::ModifierKeys& m) override { if (onClickMods) onClickMods (m.isPopupMenu()); }
};

class ChannelStrip : public juce::Component
{
public:
    ChannelStrip (mdaw::Engine&, mdaw::Track&, bool isMaster);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

    std::function<void (juce::AudioPluginInstance*)> openEditor, closeEditor;
    static constexpr int width = 118;

private:
    void insertClicked (int slot, const juce::MouseEvent* e, bool popup);
    void showPluginMenu();

    mdaw::Engine& engine;
    mdaw::Track& track;
    bool master;

    juce::Label name;
    juce::ComboBox input, output;
    InsertButton inserts[6];
    juce::ComboBox sendTarget[mdaw::Track::numSends];
    juce::Slider sendLevel[mdaw::Track::numSends];
    juce::TextButton sendPre[mdaw::Track::numSends];
    juce::Slider pan, fader;
    juce::TextButton arm { "R" }, mute { "M" }, solo { "S" }, monitor { "I" };
    juce::Rectangle<int> meterArea, dbArea;
};

class MixerView : public juce::Component
{
public:
    explicit MixerView (mdaw::Engine&);
    void rebuild();
    void refresh();
    void resized() override;
    void paint (juce::Graphics&) override;

    std::function<void (juce::AudioPluginInstance*)> openEditor, closeEditor;

private:
    mdaw::Engine& engine;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<ChannelStrip> strips;
    std::unique_ptr<ChannelStrip> masterStrip;
    int lastStructure = -1;
};
