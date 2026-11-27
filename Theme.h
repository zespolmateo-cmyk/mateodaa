#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
    const juce::Colour bg       { 0xff12161b };
    const juce::Colour panel    { 0xff1b2028 };
    const juce::Colour panel2   { 0xff232a33 };
    const juce::Colour edge     { 0xff2f3843 };
    const juce::Colour well     { 0xff0c0f13 };
    const juce::Colour text     { 0xffdfe6ee };
    const juce::Colour dim      { 0xff8592a1 };
    const juce::Colour accent   { 0xff3fe0c5 };
    const juce::Colour rec      { 0xffff4d5e };
    const juce::Colour mute     { 0xffffc94a };
    const juce::Colour solo     { 0xff5aa9ff };
    const juce::Colour monitor  { 0xff8bdc6e };

    inline juce::Font font (float h, bool bold = true)
    {
        return juce::Font (juce::FontOptions (h).withStyle (bold ? "Bold" : "Regular"));
    }
}

class DawLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DawLookAndFeel()
    {
        using namespace juce;
        setColourScheme ({ Theme::panel, Theme::bg, Theme::panel2, Theme::edge, Theme::text, Theme::accent,
                           Colours::black, Theme::accent, Theme::text });
        setColour (TextButton::buttonColourId, Theme::panel2);
        setColour (TextButton::buttonOnColourId, Theme::accent);
        setColour (TextButton::textColourOffId, Theme::text);
        setColour (TextButton::textColourOnId, Colours::black);
        setColour (ComboBox::backgroundColourId, Theme::well);
        setColour (ComboBox::outlineColourId, Theme::edge);
        setColour (ComboBox::arrowColourId, Theme::accent);
        setColour (Label::textColourId, Theme::text);
        setColour (Slider::thumbColourId, Theme::text);
        setColour (Slider::trackColourId, Theme::accent);
        setColour (Slider::backgroundColourId, Theme::well);
        setColour (Slider::rotarySliderFillColourId, Theme::accent);
        setColour (Slider::rotarySliderOutlineColourId, Theme::well);
        setColour (Slider::textBoxTextColourId, Theme::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (PopupMenu::backgroundColourId, Theme::panel2);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent.withAlpha (0.8f));
        setColour (PopupMenu::highlightedTextColourId, Colours::black);
        setColour (ResizableWindow::backgroundColourId, Theme::bg);
        setColour (DocumentWindow::textColourId, Theme::text);
        setColour (ScrollBar::thumbColourId, Theme::edge.brighter (0.3f));
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        using namespace juce;
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();
        const auto base = on ? b.findColour (TextButton::buttonOnColourId) : Theme::panel2;
        auto top = base.brighter (over ? 0.25f : 0.12f), bot = base.darker (0.35f);
        if (down) std::swap (top, bot);
        g.setGradientFill (ColourGradient (top, 0, r.getY(), bot, 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Colours::white.withAlpha (on ? 0.35f : 0.12f));
        g.drawLine (r.getX() + 4, r.getY() + 1, r.getRight() - 4, r.getY() + 1, 1.0f);
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return Theme::font (juce::jmin (13.0f, h * 0.55f)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return Theme::font (12.0f, false); }
    juce::Font getPopupMenuFont() override { return Theme::font (13.0f, false); }
    juce::Font getLabelFont (juce::Label&) override { return Theme::font (12.5f); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        using namespace juce;
        auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float rad = jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const float ang = start + pos * (end - start);
        const bool bipolar = (bool) s.getProperties()["bipolar"];
        Path track; track.addCentredArc (c.x, c.y, rad - 2, rad - 2, 0, start, end, true);
        g.setColour (Theme::well); g.strokePath (track, PathStrokeType (3.0f));
        const float from = bipolar ? (start + end) * 0.5f : start;
        Path val; val.addCentredArc (c.x, c.y, rad - 2, rad - 2, 0, jmin (from, ang), jmax (from, ang), true);
        g.setColour (s.findColour (Slider::rotarySliderFillColourId)); g.strokePath (val, PathStrokeType (3.0f));
        const float kr = rad * 0.62f;
        g.setGradientFill (ColourGradient (Colour (0xff5d6773), c.x, c.y - kr, Colour (0xff1c2127), c.x, c.y + kr, false));
        g.fillEllipse (Rectangle<float> (kr * 2, kr * 2).withCentre (c));
        g.setColour (Colours::white.withAlpha (0.25f));
        g.drawEllipse (Rectangle<float> (kr * 2, kr * 2).withCentre (c).reduced (0.5f), 1.0f);
        g.setColour (Theme::text);
        g.drawLine (c.x + kr * 0.3f * std::sin (ang), c.y - kr * 0.3f * std::cos (ang), c.x + kr * 0.95f * std::sin (ang), c.y - kr * 0.95f * std::cos (ang), 2.0f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        using namespace juce;
        if (style != Slider::LinearVertical) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s); return; }
        const float cx = x + w * 0.5f;
        g.setColour (Theme::well);
        g.fillRoundedRectangle (cx - 3, (float) y - 4, 6, (float) h + 8, 3);
        auto cap = Rectangle<float> (jmin (40.0f, w - 4.0f), 22.0f).withCentre ({ cx, pos });
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (cap.translated (0, 3), 4);
        g.setGradientFill (ColourGradient (Colour (0xff6b7480), 0, cap.getY(), Colour (0xff1d2127), 0, cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 4);
        g.setColour (Theme::accent); g.fillRect (cap.getX() + 4, pos - 1, cap.getWidth() - 8, 2.0f);
        g.setColour (Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (cap, 4, 1);
    }
};
