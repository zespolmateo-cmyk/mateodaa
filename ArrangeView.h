#pragma once
#include "Engine.h"
#include "Theme.h"

class TrackHeader : public juce::Component
{
public:
    TrackHeader (mdaw::Engine&, mdaw::Track&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void refreshFromModel();
    mdaw::Track& track;
    bool selected = false;
    std::function<void (int)> onSelect;

private:
    mdaw::Engine& engine;
    juce::Label name;
    juce::TextButton arm { "R" }, mute { "M" }, solo { "S" }, monitor { "I" };
    juce::ComboBox input;
    juce::Slider volume, pan;
};

class ArrangeView : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit ArrangeView (mdaw::Engine&);
    void rebuild();
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int x, int y) override;

    void deleteSelected();
    void splitSelectedAtPlayhead();
    void duplicateSelected();
    void zoom (double factor, int aroundX = -1);
    void scrollToStart() { scrollSec = 0; repaint(); }

    bool snap = true;
    int selectedTrackId = -1;
    std::function<void (const juce::String&)> onError;

    static constexpr int headerW = 270, rulerH = 30, trackH = 88;

private:
    enum class Drag { none, move, trimStart, trimEnd, fadeIn, fadeOut, ruler, loop };

    double secToX (double s) const { return headerW + (s - scrollSec) * pxPerSec; }
    double xToSec (double x) const { return scrollSec + (x - headerW) / pxPerSec; }
    mdaw::int64 xToSamples (double x) const { return (mdaw::int64) (juce::jmax (0.0, xToSec (x)) * engine.sampleRate); }
    double toSec (mdaw::int64 s) const { return (double) s / engine.sampleRate; }
    mdaw::int64 snapSamples (mdaw::int64 s, bool force = false) const;
    int laneAt (int y) const { return (y - rulerH + scrollY) / trackH; }
    int laneTop (int lane) const { return rulerH + lane * trackH - scrollY; }
    juce::Rectangle<float> clipRect (int lane, const mdaw::Clip&) const;

    struct Hit { int lane = -1; int clipIndex = -1; Drag zone = Drag::none; };
    Hit hitTest (juce::Point<int>) const;
    mdaw::Clip* selectedClip (mdaw::Track** owner = nullptr);
    void drawClip (juce::Graphics&, const mdaw::Track&, const mdaw::Clip&, juce::Rectangle<float>, bool sel);
    void showClipMenu();
    void showLaneMenu (int lane);

    mdaw::Engine& engine;
    juce::OwnedArray<TrackHeader> headers;
    double pxPerSec = 60.0, scrollSec = 0.0;
    int scrollY = 0;
    int selectedClipId = -1;

    Drag drag = Drag::none;
    mdaw::Clip dragOrig;
    int dragLane = -1;
    double dragStartX = 0;
    mdaw::int64 loopAnchor = 0;
    int lastStructure = -1;
};
