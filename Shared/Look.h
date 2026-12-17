#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "ThemePanel.h"

// PlugRack's Grid look (dark greys) is the modules' own skin and shares its settings file with PlugRack, so the modules
// follow PlugRack. The other skins come from the shared Ireground theme. Each module keeps its own colour.
namespace Pal
{
    inline juce::Colour bg, panel, bar, edge, text, dim, faint, knob, btn, btnOver, btnDown, menu, menuHi, well;
    inline int style = -1;                       // -1 = Grid
    inline bool simple() { return style == 4; }

    inline void apply()
    {
        using juce::Colour;
        const auto& T = ith::palette();
        const bool own = ith::state().skin == ith::numSkins;
        style = own ? -1 : T.knobStyle;
        text = T.text; dim = T.label; faint = T.track;
        if (own && T.dark)
        {
            const auto& a = ith::state().adj[ith::numSkins];
            const auto& t = ith::tints[a.tint];
            const float off = (14.0f - 40.0f * (a.bright - 0.5f)) / 100.0f;
            auto c = [&] (juce::uint32 argb)
            {
                const Colour k (argb);
                const float l = juce::jlimit (0.0f, 1.0f, k.getLightness() + off);
                return a.tint == 0 ? Colour::fromHSL (k.getHue(), k.getSaturationHSL(), l, 1.0f)
                                   : Colour::fromHSL (t.hue / 360.0f, juce::jlimit (0.0f, 1.0f, t.sat / 100.0f * a.tintStrength), l, 1.0f);
            };
            bg = c (0xff1b1b1e); panel = menu = c (0xff26262b); bar = c (0xff232327); edge = c (0xff36363d);
            text = Colour (0xffe7e7ea); dim = Colour (0xff8d8d97); faint = c (0xff55555e); knob = c (0xff3b3b42);
            btn = c (0xff2c2c32); btnOver = c (0xff36363d); btnDown = c (0xff44444c); menuHi = c (0xff3d3d45); well = c (0xff1e1e22);
            return;
        }
        const bool light = ! T.dark, graphite = T.dark && T.knobStyle == 3, flat = T.dark && T.knobStyle == 4;
        bg = T.bg; edge = T.line; knob = T.knobFace;
        panel = light || graphite || flat ? T.panel : T.inset;
        bar = light || flat ? T.inset2 : graphite ? T.panel : T.bgTop;
        btn = graphite ? T.inset2 : light || flat ? T.inset : T.panel;
        btnOver = light ? btn.darker (0.06f) : btn.brighter (0.14f);
        btnDown = light ? btn.darker (0.14f) : btn.brighter (0.25f);
        menu = light ? T.panel : T.inset; menuHi = T.inset2; well = graphite || light || flat ? T.inset : T.panel;
    }

    // the module's colour: darker on light skins; in Simple another accent can be picked in the theme panel
    inline juce::Colour accent (juce::Colour c)
    {
        if (simple()) return ith::palette().accent;
        if (ith::palette().dark) return c;
        return juce::Colour::fromHSL (c.getHue(), juce::jmin (1.0f, c.getSaturationHSL() * 0.95f), juce::jmin (c.getLightness(), 0.42f), 1.0f);
    }
}

inline juce::Font uiFont (float h, bool bold = false)
{
    auto o = juce::FontOptions (h);
    return juce::Font (bold ? o.withStyle ("Bold") : o);
}

class ModuleLook : public juce::LookAndFeel_V4
{
public:
    explicit ModuleLook (juce::Colour a) : own (a) { refreshColours(); }

    void refreshColours()
    {
        accent = Pal::accent (own);
        setColour (juce::PopupMenu::backgroundColourId, Pal::menu);
        setColour (juce::PopupMenu::textColourId, Pal::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Pal::menuHi);
        setColour (juce::PopupMenu::highlightedTextColourId, Pal::text);
        setColour (juce::ComboBox::backgroundColourId, Pal::btn);
        setColour (juce::ComboBox::textColourId, Pal::text);
        setColour (juce::ComboBox::outlineColourId, Pal::edge);
        setColour (juce::ComboBox::arrowColourId, Pal::dim);
        setColour (juce::TextButton::buttonColourId, Pal::btn);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, Pal::text);
        setColour (juce::TextButton::textColourOnId, ith::onColour (accent));
        setColour (juce::BubbleComponent::backgroundColourId, Pal::btn);
        setColour (juce::BubbleComponent::outlineColourId, Pal::edge);
        setColour (juce::TooltipWindow::textColourId, Pal::text);
    }

    juce::Colour own, accent;
    static float round (float h) { return Pal::style == 3 ? juce::jmin (h * 0.5f, 11.0f) : 4.0f; }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 3.0f;
        const auto c = b.getCentre();
        const bool bipolar = s.getProperties().getWithDefault ("bipolar", false);
        if (Pal::style >= 0)
        {
            ui::knob (g, c, Pal::simple() ? r - 3.0f : r, start, end, pos, bipolar, accent, s.isEnabled(), s.isMouseOverOrDragging());
            return;
        }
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
            g.fillRoundedRectangle (r, round (r.getHeight()));
            return;
        }
        g.setColour (down ? Pal::btnDown : over ? Pal::btnOver : Pal::btn);
        g.fillRoundedRectangle (r, round (r.getHeight()));
        g.setColour (Pal::edge);
        g.drawRoundedRectangle (r, round (r.getHeight()), 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setColour (b.getToggleState() ? ith::onColour (accent) : Pal::text);
        g.setFont (uiFont (12.0f, true));
        g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (Pal::btn);
        g.fillRoundedRectangle (r, round (r.getHeight()));
        g.setColour (box.isMouseOver (true) ? Pal::faint.brighter (0.3f) : Pal::edge);
        g.drawRoundedRectangle (r, round (r.getHeight()), 1.0f);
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
