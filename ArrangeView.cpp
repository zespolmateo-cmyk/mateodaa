#include "ArrangeView.h"

using namespace juce;
using namespace mdaw;

//==============================================================================
// TrackHeader
//==============================================================================
TrackHeader::TrackHeader (Engine& e, Track& t) : track (t), engine (e)
{
    name.setText (t.name, dontSendNotification);
    name.setEditable (false, true, false);
    name.setFont (Theme::font (13.5f));
    name.onTextChange = [this] { track.name = name.getText(); };
    name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (name);

    auto setupBtn = [this] (TextButton& b, Colour c, const String& tip, std::atomic<bool>& flag)
    {
        b.setClickingTogglesState (true);
        b.setWantsKeyboardFocus (false);
        b.setColour (TextButton::buttonOnColourId, c);
        b.setTooltip (tip);
        b.onClick = [&b, &flag] { flag = b.getToggleState(); };
        addAndMakeVisible (b);
    };
    const bool audio = t.type == TrackType::Audio;
    if (audio)
    {
        setupBtn (arm, Theme::rec, "Record arm", t.arm);
        setupBtn (monitor, Theme::monitor, "Input monitoring (switch off when you monitor through TotalMix)", t.monitor);
    }
    setupBtn (mute, Theme::mute, "Mute", t.mute);
    setupBtn (solo, Theme::solo, "Solo", t.solo);

    if (audio)
    {
        input.setWantsKeyboardFocus (false);
        input.onChange = [this]
        {
            const int id = input.getSelectedId();
            if (id >= 1000) { track.inputChannel = id - 1000; track.inputStereo = true; }
            else if (id >= 1) { track.inputChannel = id - 1; track.inputStereo = false; }
        };
        addAndMakeVisible (input);
    }

    volume.setSliderStyle (Slider::LinearBar);
    volume.setRange (-60.0, 6.0, 0.1);
    volume.setSkewFactorFromMidPoint (-12.0);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setTextValueSuffix (" dB");
    volume.setColour (Slider::trackColourId, t.colour.withAlpha (0.6f));
    volume.setWantsKeyboardFocus (false);
    volume.onValueChange = [this] { track.volumeDb = (float) volume.getValue(); };
    addAndMakeVisible (volume);

    pan.setSliderStyle (Slider::RotaryVerticalDrag);
    pan.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    pan.setRange (-1.0, 1.0, 0.01);
    pan.setDoubleClickReturnValue (true, 0.0);
    pan.getProperties().set ("bipolar", true);
    pan.setTooltip ("Pan");
    pan.setWantsKeyboardFocus (false);
    pan.onValueChange = [this] { track.pan = (float) pan.getValue(); };
    addAndMakeVisible (pan);

    refreshFromModel();
}

void TrackHeader::refreshFromModel()
{
    name.setText (track.name, dontSendNotification);
    arm.setToggleState (track.arm.load(), dontSendNotification);
    mute.setToggleState (track.mute.load(), dontSendNotification);
    solo.setToggleState (track.solo.load(), dontSendNotification);
    monitor.setToggleState (track.monitor.load(), dontSendNotification);
    volume.setValue (track.volumeDb.load(), dontSendNotification);
    pan.setValue (track.pan.load(), dontSendNotification);

    if (track.type == TrackType::Audio)
    {
        input.clear (dontSendNotification);
        const auto names = engine.inputNames();
        for (int i = 0; i < names.size(); ++i) input.addItem ("In " + String (i + 1) + "  " + names[i], i + 1);
        for (int i = 0; i + 1 < names.size(); i += 2) input.addItem ("In " + String (i + 1) + "+" + String (i + 2) + " (stereo)", 1000 + i);
        if (names.isEmpty()) input.addItem ("No inputs (AUDIO settings)", 1);
        const int id = track.inputStereo.load() ? 1000 + track.inputChannel.load() : 1 + track.inputChannel.load();
        input.setSelectedId (id, dontSendNotification);
    }
}

void TrackHeader::resized()
{
    auto r = getLocalBounds().reduced (6, 5).withTrimmedLeft (8).withTrimmedRight (14);
    auto row1 = r.removeFromTop (24);
    auto btns = row1.removeFromRight (track.type == TrackType::Audio ? 104 : 52);
    const int bw = btns.getWidth() / (track.type == TrackType::Audio ? 4 : 2);
    if (track.type == TrackType::Audio) { arm.setBounds (btns.removeFromLeft (bw).reduced (1)); monitor.setBounds (btns.removeFromRight (bw).reduced (1)); }
    mute.setBounds (btns.removeFromLeft (bw).reduced (1));
    solo.setBounds (btns.removeFromLeft (bw).reduced (1));
    name.setBounds (row1);
    r.removeFromTop (4);
    auto row2 = r.removeFromTop (24);
    pan.setBounds (row2.removeFromRight (30).withSizeKeepingCentre (30, 30));
    if (track.type == TrackType::Audio) input.setBounds (row2.withTrimmedRight (6));
    r.removeFromTop (5);
    volume.setBounds (r.removeFromTop (20).withTrimmedRight (36));
}

void TrackHeader::paint (Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (selected ? Theme::panel2.brighter (0.08f) : Theme::panel);
    g.fillRect (r);
    g.setColour (track.colour);
    g.fillRect (r.removeFromLeft (6));
    g.setColour (Theme::edge);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());

    if (track.type != TrackType::Audio)
    {
        g.setFont (Theme::font (11.0f));
        g.setColour (track.type == TrackType::Bus ? Theme::dim.brighter (0.3f) : Colour (0xffc48bff));
        g.drawText (track.type == TrackType::Bus ? "BUS  (route tracks here)" : "FX RETURN  (use sends)",
                    14, 34, getWidth() - 60, 24, Justification::centredLeft);
    }

    // meter
    auto m = Rectangle<float> ((float) getWidth() - 14.0f, 6.0f, 8.0f, (float) getHeight() - 12.0f);
    g.setColour (Theme::well);
    g.fillRect (m);
    auto lvl = [] (float v) { return jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (v, -60.0f) + 60.0f) / 63.0f); };
    const float l = lvl (track.meterL.load()), rr = lvl (track.meterR.load());
    const float hw = m.getWidth() * 0.5f - 0.5f;
    g.setColour (jmax (track.meterL.load(), track.meterR.load()) > 0.99f ? Theme::rec : Theme::monitor);
    g.fillRect (m.getX(), m.getBottom() - m.getHeight() * l, hw, m.getHeight() * l);
    g.fillRect (m.getX() + hw + 1.0f, m.getBottom() - m.getHeight() * rr, hw, m.getHeight() * rr);
}

void TrackHeader::mouseUp (const MouseEvent& e)
{
    if (onSelect) onSelect (track.id);
    if (e.mods.isPopupMenu())
    {
        PopupMenu m;
        m.addItem (1, "Rename");
        m.addItem (2, "Move up");
        m.addItem (3, "Move down");
        m.addSeparator();
        m.addItem (4, "Delete track");
        const int id = track.id;
        auto* eng = &engine;
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this), [this, id, eng] (int r)
        {
            if (r == 1) name.showEditor();
            if (r == 2) eng->moveTrack (id, -1);
            if (r == 3) eng->moveTrack (id, +1);
            if (r == 4) MessageManager::callAsync ([eng, id] { eng->removeTrack (id); });
        });
    }
    else if (e.getNumberOfClicks() >= 2)
        name.showEditor();
}

//==============================================================================
// ArrangeView
//==============================================================================
ArrangeView::ArrangeView (Engine& e) : engine (e)
{
    setWantsKeyboardFocus (false);
    rebuild();
}

void ArrangeView::rebuild()
{
    headers.clear();
    for (auto& t : engine.tracks)
    {
        auto* h = headers.add (new TrackHeader (engine, *t));
        h->selected = t->id == selectedTrackId;
        h->onSelect = [this] (int id)
        {
            selectedTrackId = id;
            for (auto* hh : headers) { hh->selected = hh->track.id == id; hh->repaint(); }
        };
        addAndMakeVisible (h);
    }
    lastStructure = engine.structureVersion.load();
    resized();
    repaint();
}

void ArrangeView::resized()
{
    const int maxScroll = jmax (0, (int) headers.size() * trackH + rulerH + 40 - getHeight());
    scrollY = jlimit (0, maxScroll, scrollY);
    for (int i = 0; i < headers.size(); ++i)
    {
        const int y = laneTop (i);
        headers[i]->setBounds (0, y, headerW, trackH);
        headers[i]->setVisible (y + trackH > rulerH && y < getHeight());
    }
}

void ArrangeView::refresh()
{
    if (engine.structureVersion.load() != lastStructure) rebuild();

    // follow the playhead
    if (engine.playing.load())
    {
        const double pos = toSec (engine.position.load());
        const double visible = (getWidth() - headerW) / pxPerSec;
        if (pos > scrollSec + visible * 0.92 || pos < scrollSec) scrollSec = jmax (0.0, pos - visible * 0.1);
    }
    for (auto* h : headers) h->repaint (h->getWidth() - 16, 0, 16, h->getHeight());
    repaint (headerW, 0, getWidth() - headerW, getHeight());
}

mdaw::int64 ArrangeView::snapSamples (int64 s, bool force) const
{
    if (! snap && ! force) return s;
    const double beat = engine.sampleRate * 60.0 / engine.tempo.load();
    const double grid = beat * pxPerSec / engine.sampleRate < 10.0 ? beat * engine.beatsPerBar : beat;
    return (int64) (std::round ((double) s / grid) * grid);
}

Rectangle<float> ArrangeView::clipRect (int lane, const Clip& c) const
{
    const float x0 = (float) secToX (toSec (c.start)), x1 = (float) secToX (toSec (c.end()));
    return { x0, (float) laneTop (lane) + 3.0f, jmax (2.0f, x1 - x0), (float) trackH - 6.0f };
}

ArrangeView::Hit ArrangeView::hitTest (Point<int> p) const
{
    Hit h;
    if (p.x < headerW || p.y < rulerH) return h;
    h.lane = laneAt (p.y);
    if (h.lane < 0 || h.lane >= (int) engine.tracks.size()) { h.lane = -1; return h; }
    auto& t = *engine.tracks[(size_t) h.lane];
    for (int k = (int) t.clips.size() - 1; k >= 0; --k)
    {
        const auto r = clipRect (h.lane, t.clips[(size_t) k]);
        if (! r.contains (p.toFloat())) continue;
        h.clipIndex = k;
        const auto& c = t.clips[(size_t) k];
        const float fiX = r.getX() + (float) (toSec (c.fadeIn) * pxPerSec);
        const float foX = r.getRight() - (float) (toSec (c.fadeOut) * pxPerSec);
        if (p.y < r.getY() + 14 && std::abs (p.x - fiX) < 8 && p.x > r.getX() + 4) h.zone = Drag::fadeIn;
        else if (p.y < r.getY() + 14 && std::abs (p.x - foX) < 8 && p.x < r.getRight() - 4) h.zone = Drag::fadeOut;
        else if (p.x < r.getX() + 7) h.zone = Drag::trimStart;
        else if (p.x > r.getRight() - 7) h.zone = Drag::trimEnd;
        else h.zone = Drag::move;
        return h;
    }
    return h;
}

Clip* ArrangeView::selectedClip (Track** owner)
{
    for (auto& t : engine.tracks)
        for (auto& c : t->clips)
            if (c.id == selectedClipId) { if (owner != nullptr) *owner = t.get(); return &c; }
    return nullptr;
}

void ArrangeView::mouseDown (const MouseEvent& e)
{
    drag = Drag::none;
    if (e.x < headerW) return;

    if (e.y < rulerH)
    {
        if (e.mods.isShiftDown() || e.y < rulerH / 2)
        {
            loopAnchor = snapSamples (xToSamples (e.x));
            drag = Drag::loop;
        }
        else
        {
            engine.setPosition (xToSamples (e.x));
            drag = Drag::ruler;
        }
        repaint();
        return;
    }

    const auto h = hitTest (e.getPosition());
    if (h.lane >= 0)
    {
        selectedTrackId = engine.tracks[(size_t) h.lane]->id;
        for (auto* hh : headers) { hh->selected = hh->track.id == selectedTrackId; hh->repaint(); }
    }

    if (h.clipIndex >= 0)
    {
        auto& c = engine.tracks[(size_t) h.lane]->clips[(size_t) h.clipIndex];
        selectedClipId = c.id;
        dragOrig = c;
        dragLane = h.lane;
        dragStartX = e.x;
        drag = e.mods.isPopupMenu() ? Drag::none : h.zone;
        if (e.mods.isPopupMenu()) showClipMenu();
    }
    else
    {
        selectedClipId = -1;
        if (e.mods.isPopupMenu()) showLaneMenu (h.lane);
        else engine.setPosition (snapSamples (xToSamples (e.x)));
    }
    repaint();
}

void ArrangeView::mouseDrag (const MouseEvent& e)
{
    if (drag == Drag::ruler) { engine.setPosition (xToSamples (e.x)); repaint(); return; }
    if (drag == Drag::loop)
    {
        const int64 b = snapSamples (xToSamples (e.x));
        engine.loopStart = jmin (loopAnchor, b);
        engine.loopEnd = jmax (loopAnchor, b);
        engine.loopOn = engine.loopEnd.load() - engine.loopStart.load() > (int64) (engine.sampleRate * 0.05);
        repaint();
        return;
    }
    if (drag == Drag::none) return;

    const int64 d = (int64) ((e.x - dragStartX) / pxPerSec * engine.sampleRate);
    const int64 minLen = (int64) (engine.sampleRate * 0.01);
    {
        const ScopedLock sl (engine.lock);
        Track* owner = nullptr;
        auto* c = selectedClip (&owner);
        if (c == nullptr) return;
        const int64 assetLen = c->asset != nullptr ? c->asset->data.getNumSamples() : c->length;

        switch (drag)
        {
            case Drag::move:
            {
                c->start = jmax ((int64) 0, snapSamples (jmax ((int64) 0, dragOrig.start + d)));
                const int lane = laneAt (e.y);
                if (lane >= 0 && lane < (int) engine.tracks.size() && lane != dragLane)
                {
                    auto& target = *engine.tracks[(size_t) lane];
                    if (target.type == TrackType::Audio && &target != owner)
                    {
                        Clip moved = *c;
                        owner->clips.erase (owner->clips.begin() + (c - owner->clips.data()));
                        target.clips.push_back (moved);
                        dragLane = lane;
                    }
                }
                break;
            }
            case Drag::trimStart:
            {
                int64 ns = snapSamples (dragOrig.start + d);
                ns = jlimit (dragOrig.start - dragOrig.offset, dragOrig.end() - minLen, ns);
                c->offset = dragOrig.offset + (ns - dragOrig.start);
                c->start = ns;
                c->length = dragOrig.end() - ns;
                c->fadeIn = jmin (c->fadeIn, c->length / 2);
                break;
            }
            case Drag::trimEnd:
            {
                const int64 ne = snapSamples (dragOrig.end() + d);
                c->length = jlimit (minLen, assetLen - dragOrig.offset, ne - dragOrig.start);
                c->fadeOut = jmin (c->fadeOut, c->length / 2);
                break;
            }
            case Drag::fadeIn:  c->fadeIn  = jlimit ((int64) 0, c->length - c->fadeOut, dragOrig.fadeIn + d); break;
            case Drag::fadeOut: c->fadeOut = jlimit ((int64) 0, c->length - c->fadeIn, dragOrig.fadeOut - d); break;
            default: break;
        }
    }
    engine.clipVersion++;
    repaint();
}

void ArrangeView::mouseUp (const MouseEvent&) { drag = Drag::none; }

void ArrangeView::mouseMove (const MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());
    switch (h.zone)
    {
        case Drag::trimStart: case Drag::trimEnd: setMouseCursor (MouseCursor::LeftRightResizeCursor); break;
        case Drag::fadeIn: case Drag::fadeOut:    setMouseCursor (MouseCursor::PointingHandCursor); break;
        case Drag::move:                          setMouseCursor (MouseCursor::DraggingHandCursor); break;
        default:                                  setMouseCursor (e.y < rulerH && e.x > headerW ? MouseCursor::IBeamCursor : MouseCursor::NormalCursor);
    }
}

void ArrangeView::mouseDoubleClick (const MouseEvent& e)
{
    if (e.x > headerW && e.y > rulerH && laneAt (e.y) >= (int) engine.tracks.size())
        engine.addTrack (TrackType::Audio);
}

void ArrangeView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        zoom (w.deltaY > 0 ? 1.25 : 0.8, e.x);
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
    {
        const float dx = std::abs (w.deltaX) > 0.0f ? w.deltaX : w.deltaY;
        scrollSec = jmax (0.0, scrollSec - dx * 300.0 / pxPerSec);
    }
    else
    {
        scrollY -= (int) (w.deltaY * 200.0f);
        resized();
    }
    repaint();
}

void ArrangeView::zoom (double factor, int aroundX)
{
    if (aroundX < headerW) aroundX = headerW + (getWidth() - headerW) / 2;
    const double anchor = xToSec (aroundX);
    pxPerSec = jlimit (2.0, 2000.0, pxPerSec * factor);
    scrollSec = jmax (0.0, anchor - (aroundX - headerW) / pxPerSec);
    repaint();
}

void ArrangeView::filesDropped (const StringArray& files, int x, int y)
{
    const int lane = laneAt (y);
    Track* target = (lane >= 0 && lane < (int) engine.tracks.size() && y > rulerH) ? engine.tracks[(size_t) lane].get() : nullptr;
    const int64 at = x > headerW ? snapSamples (xToSamples (x)) : 0;
    StringArray errors;
    for (auto& f : files)
    {
        String err;
        if (! engine.importAudio (File (f), target, at, err)) errors.add (err);
        target = nullptr;      // further files go to new tracks
    }
    if (! errors.isEmpty() && onError) onError (errors.joinIntoString ("\n"));
    repaint();
}

void ArrangeView::deleteSelected()
{
    {
        const ScopedLock sl (engine.lock);
        for (auto& t : engine.tracks)
            for (auto it = t->clips.begin(); it != t->clips.end(); ++it)
                if (it->id == selectedClipId) { t->clips.erase (it); break; }
    }
    selectedClipId = -1;
    engine.clipVersion++;
    repaint();
}

void ArrangeView::splitSelectedAtPlayhead()
{
    const int64 pos = engine.position.load();
    {
        const ScopedLock sl (engine.lock);
        Track* owner = nullptr;
        auto* c = selectedClip (&owner);
        if (c == nullptr || pos <= c->start || pos >= c->end()) return;
        Clip second = *c;
        second.id = engine.newClipId();
        second.start = pos;
        second.offset = c->offset + (pos - c->start);
        second.length = c->end() - pos;
        second.fadeIn = 0;
        c->length = pos - c->start;
        c->fadeOut = 0;
        owner->clips.push_back (second);
    }
    engine.clipVersion++;
    repaint();
}

void ArrangeView::duplicateSelected()
{
    {
        const ScopedLock sl (engine.lock);
        Track* owner = nullptr;
        auto* c = selectedClip (&owner);
        if (c == nullptr) return;
        Clip d = *c;
        d.id = engine.newClipId();
        d.start = c->end();
        owner->clips.push_back (d);
        selectedClipId = d.id;
    }
    engine.clipVersion++;
    repaint();
}

void ArrangeView::showClipMenu()
{
    PopupMenu m;
    m.addItem (1, "Split at playhead   (S)");
    m.addItem (2, "Duplicate   (D)");
    m.addItem (3, "Delete   (Del)");
    m.addSeparator();
    m.addItem (4, "Gain +1 dB");
    m.addItem (5, "Gain -1 dB");
    m.addItem (6, "Reset gain");
    m.addItem (7, "Remove fades");
    m.showMenuAsync (PopupMenu::Options(), [this] (int r)
    {
        if (r == 1) splitSelectedAtPlayhead();
        if (r == 2) duplicateSelected();
        if (r == 3) deleteSelected();
        if (r >= 4 && r <= 7)
        {
            const ScopedLock sl (engine.lock);
            if (auto* c = selectedClip())
            {
                if (r == 4) c->gainDb = jmin (24.0f, c->gainDb + 1.0f);
                if (r == 5) c->gainDb = jmax (-48.0f, c->gainDb - 1.0f);
                if (r == 6) c->gainDb = 0.0f;
                if (r == 7) { c->fadeIn = 0; c->fadeOut = 0; }
            }
            engine.clipVersion++;
            repaint();
        }
    });
}

void ArrangeView::showLaneMenu (int lane)
{
    PopupMenu m;
    m.addItem (1, "Add audio track");
    m.addItem (2, "Add bus");
    m.addItem (3, "Add FX return");
    if (lane >= 0 && lane < (int) engine.tracks.size())
    {
        m.addSeparator();
        m.addItem (4, "Delete track \"" + engine.tracks[(size_t) lane]->name + "\"");
    }
    const int id = (lane >= 0 && lane < (int) engine.tracks.size()) ? engine.tracks[(size_t) lane]->id : -1;
    m.showMenuAsync (PopupMenu::Options(), [this, id] (int r)
    {
        if (r == 1) engine.addTrack (TrackType::Audio);
        if (r == 2) engine.addTrack (TrackType::Bus);
        if (r == 3) engine.addTrack (TrackType::FX);
        if (r == 4 && id > 0) engine.removeTrack (id);
    });
}

//==============================================================================
void ArrangeView::drawClip (Graphics& g, const Track& t, const Clip& c, Rectangle<float> r, bool sel)
{
    const auto col = t.colour;
    g.setColour (col.withAlpha (0.22f));
    g.fillRoundedRectangle (r, 4.0f);
    auto head = r.withHeight (14.0f);
    g.setColour (col.withAlpha (0.65f));
    g.fillRoundedRectangle (head, 4.0f);
    g.setColour (Colours::black.withAlpha (0.85f));
    g.setFont (Theme::font (10.5f));
    g.drawText (c.name + (std::abs (c.gainDb) > 0.05f ? "  (" + String (c.gainDb, 1) + " dB)" : ""), head.reduced (5.0f, 0.0f).toNearestInt(), Justification::centredLeft, true);

    // waveform
    if (c.asset != nullptr && ! c.asset->peaks.empty())
    {
        auto wave = r.withTrimmedTop (15.0f).reduced (0.0f, 3.0f);
        const float mid = wave.getCentreY(), half = wave.getHeight() * 0.5f;
        const float g0 = dbToGain (c.gainDb);
        const auto& pk = c.asset->peaks;
        g.setColour (col.brighter (0.4f).withAlpha (0.9f));
        const int x0 = (int) jmax ((float) headerW, r.getX()), x1 = (int) jmin ((float) getWidth(), r.getRight());
        for (int x = x0; x < x1; ++x)
        {
            const double s0 = (xToSec (x) - toSec (c.start)) * engine.sampleRate + (double) c.offset;
            const double s1 = (xToSec (x + 1) - toSec (c.start)) * engine.sampleRate + (double) c.offset;
            const int i0 = jlimit (0, (int) pk.size() - 1, (int) (s0 / AudioAsset::peakBlock));
            const int i1 = jlimit (i0, (int) pk.size() - 1, (int) (s1 / AudioAsset::peakBlock));
            float p = 0.0f;
            for (int i = i0; i <= i1; ++i) p = jmax (p, pk[(size_t) i]);
            const double rel = s0 - (double) c.offset;
            float env = 1.0f;
            if (c.fadeIn > 0 && rel < (double) c.fadeIn) env = (float) (rel / (double) c.fadeIn);
            if (c.fadeOut > 0 && rel > (double) (c.length - c.fadeOut)) env = jmin (env, (float) ((double) c.length - rel) / (float) c.fadeOut);
            const float h = jmin (1.0f, p * g0 * jmax (0.0f, env)) * half;
            g.drawVerticalLine (x, mid - h, mid + h + 1.0f);
        }
    }

    // fades
    g.setColour (Colours::white.withAlpha (0.8f));
    if (c.fadeIn > 0)
    {
        const float fx = r.getX() + (float) (toSec (c.fadeIn) * pxPerSec);
        g.drawLine (r.getX(), r.getBottom(), fx, r.getY() + 14.0f, 1.2f);
    }
    if (c.fadeOut > 0)
    {
        const float fx = r.getRight() - (float) (toSec (c.fadeOut) * pxPerSec);
        g.drawLine (fx, r.getY() + 14.0f, r.getRight(), r.getBottom(), 1.2f);
    }
    if (sel)
    {
        g.setColour (Colours::white.withAlpha (0.85f));
        const float fiX = r.getX() + (float) (toSec (c.fadeIn) * pxPerSec);
        const float foX = r.getRight() - (float) (toSec (c.fadeOut) * pxPerSec);
        g.fillRect (Rectangle<float> (7.0f, 7.0f).withCentre ({ jmax (r.getX() + 5.0f, fiX), r.getY() + 7.0f }));
        g.fillRect (Rectangle<float> (7.0f, 7.0f).withCentre ({ jmin (r.getRight() - 5.0f, foX), r.getY() + 7.0f }));
    }
    g.setColour (sel ? Colours::white : col.withAlpha (0.9f));
    g.drawRoundedRectangle (r, 4.0f, sel ? 2.0f : 1.0f);
}

void ArrangeView::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
    const int W = getWidth(), H = getHeight();
    const double beatSec = 60.0 / engine.tempo.load();
    const double barSec = beatSec * engine.beatsPerBar;
    const bool showBeats = beatSec * pxPerSec >= 10.0;
    const int barStep = barSec * pxPerSec >= 40.0 ? 1 : (barSec * pxPerSec >= 12.0 ? 4 : 16);

    // lanes
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (headerW, rulerH, W - headerW, H - rulerH);
        for (int i = 0; i < (int) engine.tracks.size(); ++i)
        {
            const int y = laneTop (i);
            if (y + trackH < rulerH || y > H) continue;
            const auto& t = *engine.tracks[(size_t) i];
            g.setColour (t.id == selectedTrackId ? Theme::panel.brighter (0.04f) : (i % 2 == 0 ? Theme::bg.brighter (0.02f) : Theme::bg));
            g.fillRect (headerW, y, W - headerW, trackH);
            g.setColour (Theme::edge.withAlpha (0.6f));
            g.drawHorizontalLine (y + trackH - 1, (float) headerW, (float) W);
        }

        // grid
        const int firstBar = jmax (0, (int) std::floor (scrollSec / barSec));
        for (int bar = firstBar; ; ++bar)
        {
            const double bs = bar * barSec;
            const float x = (float) secToX (bs);
            if (x > W) break;
            if (bar % barStep == 0) { g.setColour (Colours::white.withAlpha (0.09f)); g.drawVerticalLine ((int) x, (float) rulerH, (float) H); }
            if (showBeats)
                for (int b = 1; b < engine.beatsPerBar; ++b)
                {
                    g.setColour (Colours::white.withAlpha (0.035f));
                    g.drawVerticalLine ((int) secToX (bs + b * beatSec), (float) rulerH, (float) H);
                }
        }

        // loop region
        if (engine.loopOn.load())
        {
            const float lx = (float) secToX (toSec (engine.loopStart.load())), rx = (float) secToX (toSec (engine.loopEnd.load()));
            g.setColour (Theme::accent.withAlpha (0.06f));
            g.fillRect (lx, (float) rulerH, rx - lx, (float) (H - rulerH));
        }

        // clips
        for (int i = 0; i < (int) engine.tracks.size(); ++i)
        {
            const int y = laneTop (i);
            if (y + trackH < rulerH || y > H) continue;
            const auto& t = *engine.tracks[(size_t) i];
            // clips are only modified on the message thread, so reading them here needs no lock
            for (auto& c : t.clips)
            {
                const auto r = clipRect (i, c);
                if (r.getRight() < headerW || r.getX() > W) continue;
                drawClip (g, t, c, r, c.id == selectedClipId);
            }
            // recording in progress
            if (engine.recording.load() && t.arm.load() && t.type == TrackType::Audio)
            {
                const float x0 = (float) secToX (toSec (engine.position.load()) - 0.0);
                g.setColour (Theme::rec.withAlpha (0.25f));
                g.fillRect (Rectangle<float> (x0 - 3.0f, (float) y + 3.0f, 3.0f, (float) trackH - 6.0f));
            }
        }

        if (engine.tracks.empty())
        {
            g.setFont (Theme::font (16.0f));
            g.setColour (Theme::dim);
            g.drawText ("Drag WAV / MP3 files here, or use IMPORT.  Right-click to add tracks.", headerW, rulerH, W - headerW, 120, Justification::centred);
        }
    }

    // ruler
    g.setColour (Theme::panel);
    g.fillRect (headerW, 0, W - headerW, rulerH);
    g.setColour (Theme::panel2);
    g.fillRect (headerW, 0, W - headerW, rulerH / 2);
    if (engine.loopOn.load() || engine.loopEnd.load() > engine.loopStart.load())
    {
        const float lx = (float) secToX (toSec (engine.loopStart.load())), rx = (float) secToX (toSec (engine.loopEnd.load()));
        g.setColour (engine.loopOn.load() ? Theme::accent.withAlpha (0.55f) : Theme::dim.withAlpha (0.3f));
        g.fillRect (jmax ((float) headerW, lx), 2.0f, rx - jmax ((float) headerW, lx), (float) rulerH / 2 - 4);
    }
    g.setFont (Theme::font (10.5f));
    for (int bar = jmax (0, (int) std::floor (scrollSec / barSec)); ; ++bar)
    {
        const float x = (float) secToX (bar * barSec);
        if (x > W) break;
        if (bar % barStep != 0) continue;
        g.setColour (Theme::dim);
        g.drawVerticalLine ((int) x, (float) rulerH / 2, (float) rulerH);
        g.setColour (Theme::text.withAlpha (0.8f));
        g.drawText (String (bar + 1), (int) x + 3, rulerH / 2, 40, rulerH / 2, Justification::centredLeft);
    }
    g.setColour (Theme::edge);
    g.drawHorizontalLine (rulerH - 1, (float) headerW, (float) W);

    // header corner
    g.setColour (Theme::panel);
    g.fillRect (0, 0, headerW, rulerH);
    g.setFont (Theme::font (11.0f));
    g.setColour (Theme::dim);
    g.drawText ("TRACKS", 12, 0, 120, rulerH, Justification::centredLeft);
    g.drawText ("loop: drag upper ruler", headerW - 150, 0, 140, rulerH, Justification::centredRight);

    // playhead
    const float px = (float) secToX (toSec (engine.position.load()));
    if (px >= headerW)
    {
        g.setColour (engine.recording.load() ? Theme::rec : Colours::white);
        g.drawLine (px, 0.0f, px, (float) H, 1.5f);
        Path tri; tri.addTriangle (px - 6, 0, px + 6, 0, px, 9);
        g.fillPath (tri);
    }
}
