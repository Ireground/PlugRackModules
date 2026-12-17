#pragma once
#include "Look.h"
#include "Lfo.h"

//==============================================================================
struct Ctl
{
    enum Kind { knob, bipolar, combo };
    juce::String id, label;
    Kind kind = knob;
};
struct Section
{
    juce::String title;
    std::vector<Ctl> ctls;
};

//==============================================================================
class ModuleProcessor : public juce::AudioProcessor
{
public:
    ModuleProcessor (const juce::String& n, juce::Colour c, bool midiIn, juce::AudioProcessorValueTreeState::ParameterLayout layout)
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "PARAMS", std::move (layout)), moduleName (n), accent (c), wantsMidi (midiIn)
    {
        lfo.attach (apvts);
    }

    juce::AudioProcessorValueTreeState apvts;
    Lfo lfo;
    const juce::String moduleName;
    const juce::Colour accent;
    int editorWidth = 0;   // 0 = default size

    virtual std::vector<Section> uiSections() const = 0;
    virtual juce::String subtitle() const = 0;

    float param (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    const juce::String getName() const override { return moduleName; }
    bool acceptsMidi() const override { return wantsMidi; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && (l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainInputChannelSet().isDisabled());
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        auto st = apvts.copyState();
        st.setProperty ("editorW", editorWidth, nullptr);
        if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (xml->hasTagName (apvts.state.getType()))
            {
                auto st = juce::ValueTree::fromXml (*xml);
                editorWidth = st.getProperty ("editorW", 0);
                apvts.replaceState (st);
            }
    }

private:
    const bool wantsMidi;
};

//==============================================================================
class ModuleEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    static constexpr int cellW = 78, comboW = 116, rowH = 112, headerH = 46, pad = 14;
    static int widthOf (const Ctl& c) { return c.kind == Ctl::combo ? comboW : cellW; }

    explicit ModuleEditor (ModuleProcessor& p)
        : AudioProcessorEditor (p), proc (p), themed (loadTheme (p.accent)), look (p.accent), content (*this)
    {
        setLookAndFeel (&look);
        sections = p.uiSections();
        Section lfo { "LFO", { { "lfoShape", "Shape", Ctl::combo }, { "lfoMode", "Mode", Ctl::combo },
                               { "lfoRate", "Rate", Ctl::knob },   // shares a cell with the division
                               { "lfoT1", "Target 1", Ctl::combo }, { "lfoA1", "Amount 1", Ctl::bipolar },
                               { "lfoT2", "Target 2", Ctl::combo }, { "lfoA2", "Amount 2", Ctl::bipolar } } };
        sections.push_back (lfo);

        int maxRow = 0;
        for (auto& s : sections)
        {
            int w = 0;
            for (auto& c : s.ctls) w += c.id == "lfoRate" ? comboW : widthOf (c);
            maxRow = juce::jmax (maxRow, w);
        }
        baseW = pad * 2 + 76 + maxRow;
        baseH = headerH + (int) sections.size() * rowH + 8;

        addAndMakeVisible (content);
        for (int si = 0; si < (int) sections.size(); ++si)
        {
            const int y = headerH + si * rowH;
            content.rows.push_back ({ sections[(size_t) si].title, juce::Rectangle<int> (pad, y + 4, baseW - pad * 2, rowH - 8) });
            int x = pad + 76;
            for (auto& c : sections[(size_t) si].ctls)
            {
                const int w = c.id == "lfoRate" ? comboW : widthOf (c);
                auto* cell = content.cells.add (new Cell (*this, c));
                cell->setBounds (x, y + 10, w, rowH - 20);
                content.addAndMakeVisible (cell);
                if (c.id == "lfoRate")
                {
                    divCell = content.cells.add (new Cell (*this, { "lfoDiv", "Rate", Ctl::combo }));
                    divCell->setBounds (cell->getBounds());
                    content.addAndMakeVisible (divCell);
                    rateCell = cell;
                }
                x += w;
            }
        }
        content.lfoArea = { pad + 6, headerH + ((int) sections.size() - 1) * rowH + 34, 62, 42 };

        themeBtn.setTooltip ("Skins and colours, shared with your other plugins");
        themeBtn.onClick = [this] { theme.setVisible (! theme.isVisible()); theme.toFront (false); };
        themeBtn.setBounds (baseW - pad - 64, 10, 64, 24);
        content.addAndMakeVisible (themeBtn);
        theme.setTopLeftPosition (baseW - theme.panelW - pad, headerH + 2);
        theme.onChange = [this] { themeChanged(); };
        content.addChildComponent (theme);

        // read the saved size first: setting the limits would overwrite it
        const int saved = proc.editorWidth;
        setResizable (true, true);
        setResizeLimits (juce::roundToInt (baseW * 0.75), juce::roundToInt (baseH * 0.75), baseW * 2, baseH * 2);
        getConstrainer()->setFixedAspectRatio ((double) baseW / (double) baseH);
        const int w = saved > 0 ? juce::jlimit (juce::roundToInt (baseW * 0.75), baseW * 2, saved) : baseW;
        setSize (w, juce::roundToInt (w * (double) baseH / baseW));
        ready = true;
        timerCallback();
        startTimerHz (30);
    }

    ~ModuleEditor() override { stopTimer(); setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) override { g.fillAll (Pal::bg); }

    void resized() override
    {
        const float s = (float) getWidth() / (float) baseW;
        content.setBounds (0, 0, baseW, baseH);
        content.setTransform (juce::AffineTransform::scale (s));
        if (ready) proc.editorWidth = getWidth();
    }

private:
    static bool loadTheme (juce::Colour own)
    {
        auto& l = ith::localSkin();
        if (! l.used)
        {
            l.used = true;
            ith::ownAccent() = own;
            l.def = { "Grid", 0.85f, 0xffffb84d, 0, 0xffffb84d, 0, 0.35f };
            l.file = ith::folder().getChildFile ("PlugRackTheme.json");      // PlugRack's own file
        }
        ith::ensureLoaded();
        pollTheme();
        Pal::apply();
        return true;
    }

    // a skin picked in another plugin, or Grid picked in PlugRack (that one only touches PlugRack's file)
    static bool pollTheme()
    {
        static juce::Time gridTime;
        const auto t = ith::localSkin().file.getLastModificationTime();
        const bool grid = t != gridTime;
        gridTime = t;
        if (ith::poll()) return true;
        if (grid) ith::load();
        return grid;
    }

    void themeChanged()
    {
        Pal::apply();
        look.refreshColours();
        sendLookAndFeelChange();
        repaint();
    }

    struct Cell : public juce::Component
    {
        Cell (ModuleEditor& e, Ctl c) : ctl (c), param (e.proc.apvts.getParameter (c.id))
        {
            jassert (param != nullptr);
            if (c.kind == Ctl::combo)
            {
                if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (param))
                    box.addItemList (ch->choices, 1);
                addAndMakeVisible (box);
                comboAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (e.proc.apvts, c.id, box);
            }
            else
            {
                slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
                slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
                slider.getProperties().set ("bipolar", c.kind == Ctl::bipolar);
                addAndMakeVisible (slider);
                sliderAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (e.proc.apvts, c.id, slider);
                slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
                slider.onValueChange = [this] { repaint(); };
            }
        }
        void resized() override
        {
            auto b = getLocalBounds();
            b.removeFromTop (16);
            if (ctl.kind == Ctl::combo) box.setBounds (b.withSizeKeepingCentre (b.getWidth() - 8, 24));
            else { b.removeFromBottom (16); slider.setBounds (b.withSizeKeepingCentre (54, 54)); }
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (Pal::dim);
            g.setFont (uiFont (10.5f, true));
            g.drawText (Pal::simple() ? ctl.label : ctl.label.toUpperCase(), getLocalBounds().removeFromTop (14), juce::Justification::centred);
            if (ctl.kind != Ctl::combo)
            {
                g.setColour (slider.isMouseOverOrDragging() ? Pal::text : Pal::dim);
                g.setFont (uiFont (11.0f, slider.isMouseOverOrDragging()));
                g.drawText (param->getCurrentValueAsText(), getLocalBounds().removeFromBottom (15), juce::Justification::centred);
            }
        }
        Ctl ctl;
        juce::RangedAudioParameter* param;
        juce::Slider slider;
        juce::ComboBox box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttach;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttach;
    };

    struct Content : public juce::Component
    {
        explicit Content (ModuleEditor& e) : ed (e) {}
        void paint (juce::Graphics& g) override
        {
            auto& p = ed.proc;
            const auto accent = ed.look.accent;
            g.fillAll (Pal::bg);
            g.setColour (Pal::bar);
            g.fillRect (0, 0, getWidth(), ModuleEditor::headerH);
            g.setColour (accent);
            g.fillRect (0, ModuleEditor::headerH - 2, getWidth(), 2);
            g.setFont (uiFont (19.0f, true));
            g.drawText (p.moduleName, ModuleEditor::pad, 4, 260, 23, juce::Justification::centredLeft);
            g.setColour (Pal::dim);
            g.setFont (uiFont (10.5f));
            g.drawText ("v" JucePlugin_VersionString, ModuleEditor::pad + 1, 27, 100, 13, juce::Justification::centredLeft);
            g.setFont (uiFont (11.5f));
            g.drawText (p.subtitle(), getWidth() / 2 - 40, 0, getWidth() / 2 - 36 - ModuleEditor::pad, ModuleEditor::headerH - 2,
                        juce::Justification::centredRight);

            for (auto& r : rows)
            {
                g.setColour (Pal::panel);
                g.fillRoundedRectangle (r.area.toFloat(), 6.0f);
                g.setColour (Pal::simple() ? accent.withAlpha (0.35f) : Pal::edge);
                g.drawRoundedRectangle (r.area.toFloat().reduced (0.5f), 6.0f, 1.0f);
                g.setColour (accent);
                g.setFont (uiFont (11.5f, true));
                g.drawText ((Pal::simple() ? r.title : r.title.toUpperCase()), r.area.getX() + 10, r.area.getY() + 8, 60, 16, juce::Justification::centredLeft);
            }

            // LFO preview: the wave with a moving dot
            auto a = lfoArea.toFloat();
            g.setColour (Pal::well);
            g.fillRoundedRectangle (a, 4.0f);
            juce::Path wave;
            for (int i = 0; i <= 40; ++i)
            {
                const float ph = (float) i / 40.0f;
                const float v = shapeAt (ph);
                const auto pt = juce::Point<float> (a.getX() + 3 + ph * (a.getWidth() - 6), a.getCentreY() - v * (a.getHeight() * 0.5f - 5));
                if (i == 0) wave.startNewSubPath (pt); else wave.lineTo (pt);
            }
            g.setColour (Pal::faint);
            g.strokePath (wave, juce::PathStrokeType (1.4f));
            const float ph = p.lfo.displayPhase();
            const float v = p.lfo.lastValue;
            g.setColour (accent);
            g.fillEllipse (a.getX() + 3 + ph * (a.getWidth() - 6) - 3.0f, a.getCentreY() - v * (a.getHeight() * 0.5f - 5) - 3.0f, 6.0f, 6.0f);
        }
        float shapeAt (float ph) const
        {
            const int sh = (int) std::round (ed.proc.param ("lfoShape"));
            switch (sh)
            {
                case 0: return std::sin (ph * juce::MathConstants<float>::twoPi);
                case 1: return ph < 0.5f ? 4 * ph - 1 : 3 - 4 * ph;
                case 2: return 2 * ph - 1;
                case 3: return 1 - 2 * ph;
                case 4: return ph < 0.5f ? 1.0f : -1.0f;
                case 5: return ph < 0.25f ? 0.6f : ph < 0.5f ? -0.3f : ph < 0.75f ? 0.9f : -0.7f;
                default: return std::sin (ph * 6.283f) * 0.6f + std::sin (ph * 15.0f) * 0.3f;
            }
        }
        struct Row { juce::String title; juce::Rectangle<int> area; };
        ModuleEditor& ed;
        std::vector<Row> rows;
        juce::OwnedArray<Cell> cells;
        juce::Rectangle<int> lfoArea;
    };

    void timerCallback() override
    {
        if (++pollTicks >= 30) { pollTicks = 0; if (! theme.isVisible() && pollTheme()) themeChanged(); }
        const bool synced = proc.param ("lfoMode") < 0.5f;
        if (rateCell != nullptr) rateCell->setVisible (! synced);
        if (divCell != nullptr) divCell->setVisible (synced);
        content.repaint (content.lfoArea);
    }

    ModuleProcessor& proc;
    const bool themed;            // loads the skin before anything is drawn
    ModuleLook look;
    Content content;
    juce::TextButton themeBtn { "Theme" };
    ThemePanel theme { true };
    juce::TooltipWindow tips { this, 700 };
    int pollTicks = 0;
    std::vector<Section> sections;
    Cell* rateCell = nullptr;
    Cell* divCell = nullptr;
    int baseW = 600, baseH = 300;
    bool ready = false;
};

inline juce::AudioProcessorEditor* ModuleProcessor::createEditor() { return new ModuleEditor (*this); }

//==============================================================================
// shared small helpers
namespace Dsp
{
    inline float levelGain (float v) { return v * v * v; }   // 100 % = 0 dB, 50 % ≈ -18 dB: natural fades

    inline void panGains (float pan, float& gl, float& gr)   // constant power, pan -1..1
    {
        const float a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        gl = std::cos (a) * juce::MathConstants<float>::sqrt2;
        gr = std::sin (a) * juce::MathConstants<float>::sqrt2;
        gl = juce::jmin (gl, 1.0f); gr = juce::jmin (gr, 1.0f);
    }

    struct Xorshift
    {
        uint32_t s = 0x9E3779B9u;
        float next()   // -1..1
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float) (int32_t) s * (1.0f / 2147483648.0f);
        }
    };
}
