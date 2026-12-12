#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

// PlugRack's Grid look: dark greys, one accent colour per module.
namespace Pal
{
    const juce::Colour bg { 0xff1b1b1e }, panel { 0xff26262b }, bar { 0xff232327 }, edge { 0xff36363d },
        text { 0xffe7e7ea }, dim { 0xff8d8d97 }, faint { 0xff55555e }, knob { 0xff3b3b42 };
}

inline juce::Font uiFont (float h, bool bold = false)
{
    auto o = juce::FontOptions (h);
    return juce::Font (bold ? o.withStyle ("Bold") : o);
}

class ModuleLook : public juce::LookAndFeel_V4
{
public:
    explicit ModuleLook (juce::Colour a) : accent (a)
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff26262b));
        setColour (juce::PopupMenu::textColourId, Pal::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3d3d45));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2c2c32));
        setColour (juce::ComboBox::textColourId, Pal::text);
        setColour (juce::ComboBox::outlineColourId, Pal::edge);
        setColour (juce::ComboBox::arrowColourId, Pal::dim);
        setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2c2c32));
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, Pal::text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xff2c2c32));
        setColour (juce::BubbleComponent::outlineColourId, Pal::edge);
        setColour (juce::TooltipWindow::textColourId, Pal::text);
    }

    juce::Colour accent;

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 3.0f;
        const auto c = b.getCentre();
        const bool bipolar = s.getProperties().getWithDefault ("bipolar", false);
        const float angle = start + pos * (end - start);
        const float from = bipolar ? (start + end) * 0.5f : start;

        juce::Path track;
        track.addCentredArc (c.x, c.y, r, r, 0.0f, start, end, true);
        g.setColour (Pal::faint.withAlpha (0.7f));
        g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, r, r, 0.0f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent.withAlpha (s.isEnabled() ? (s.isMouseOverOrDragging() ? 1.0f : 0.9f) : 0.3f));
        g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float ri = r - 6.0f;
        g.setColour (Pal::knob);
        g.fillEllipse (c.x - ri, c.y - ri, ri * 2, ri * 2);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawEllipse (c.x - ri, c.y - ri, ri * 2, ri * 2, 1.0f);
        g.setColour (Pal::text);
        g.drawLine (juce::Line<float> (c.getPointOnCircumference (ri * 0.25f, angle), c.getPointOnCircumference (ri * 0.88f, angle)), 2.2f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        if (b.getToggleState())
        {
            g.setColour (accent.withMultipliedBrightness (over ? 1.1f : 1.0f));
            g.fillRoundedRectangle (r, 4.0f);
            return;
        }
        g.setColour (down ? juce::Colour (0xff44444c) : over ? juce::Colour (0xff36363d) : juce::Colour (0xff2c2c32));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Pal::edge);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setColour (b.getToggleState() ? juce::Colours::black : Pal::text);
        g.setFont (uiFont (12.0f, true));
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (juce::Colour (0xff2c2c32));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver (true) ? Pal::faint.brighter (0.3f) : Pal::edge);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path arrow;
        const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
        g.setColour (Pal::dim);
        g.fillPath (arrow);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return uiFont (12.5f, true); }
    juce::Font getPopupMenuFont() override { return uiFont (13.5f); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
        label.setJustificationType (juce::Justification::centredLeft);
    }
};
