#include "../Shared/ModuleBase.h"

using namespace juce;

class NoiseProcessor : public ModuleProcessor
{
public:
    static StringArray targets() { return { "None", "Level", "Pan", "Width" }; }

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto pct = [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; };
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "level", 1 }, "Level", NormalisableRange<float> (0.0f, 1.0f), 0.8f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pan", 1 }, "Pan", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                      {
                                                          const int p = roundToInt (v * 100.0f);
                                                          return p == 0 ? String ("C") : (p < 0 ? "L" + String (-p) : "R" + String (p));
                                                      })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "width", 1 }, "Width", NormalisableRange<float> (0.0f, 2.0f), 1.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "channels", 1 }, "Channels", StringArray { "Stereo", "Mono" }, 0));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "colour", 1 }, "Colour", StringArray { "White", "Pink", "Brown" }, 0));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "play", 1 }, "Play", StringArray { "Always", "MIDI notes" }, 0));
        auto secs = [] (float v, int) { return v < 1.0f ? String (roundToInt (v * 1000.0f)) + " ms" : String (v, 2) + " s"; };
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", NormalisableRange<float> (0.001f, 5.0f, 0.0f, 0.3f), 0.005f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", NormalisableRange<float> (0.005f, 10.0f, 0.0f, 0.3f), 0.3f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
        LfoParams::add (l, targets());
        return l;
    }

    NoiseProcessor() : ModuleProcessor ("Noise", Colour (0xffff5a6e), true, layout()) {}

    String subtitle() const override { return "PlugRack module  |  noise for sweeps and risers"; }

    std::vector<Section> uiSections() const override
    {
        return { { "Noise", { { "level", "Level" }, { "pan", "Pan", Ctl::bipolar }, { "width", "Width" },
                              { "channels", "Channels", Ctl::combo }, { "colour", "Colour", Ctl::combo },
                              { "play", "Play", Ctl::combo }, { "attack", "Attack" }, { "release", "Release" } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        fs = sr;
        lfo.prepare (sr);
        env = 0.0f; held = 0;
        for (auto* p : pink) std::fill (p, p + 7, 0.0f);
        brown[0] = brown[1] = 0.0f;
        sLevel.reset (sr, 0.02); sPan.reset (sr, 0.02); sWidth.reset (sr, 0.02);
        sLevel.setCurrentAndTargetValue (Dsp::levelGain (param ("level")));
        sPan.setCurrentAndTargetValue (param ("pan"));
        sWidth.setCurrentAndTargetValue (param ("width"));
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples();
        buf.clear();
        lfo.beginBlock (getPlayHead());

        const bool mono = param ("channels") > 0.5f;
        const int colour = (int) std::round (param ("colour"));
        const bool gated = param ("play") > 0.5f;
        const float attackStep = 1.0f / (float) (jmax (0.001f, param ("attack")) * fs);
        const float relCoeff = (float) std::exp (std::log (0.0001) / (jmax (0.005f, param ("release")) * fs));

        auto* L = buf.getWritePointer (0);
        auto* R = buf.getWritePointer (1);
        auto it = midi.begin();

        constexpr int chunk = 32;
        for (int start = 0; start < n; start += chunk)
        {
            const int len = jmin (chunk, n - start);
            const float lv = lfo.advance (len);
            lfo.lastValue = lv;
            const float level = jlimit (0.0f, 1.0f, param ("level") + lfo.amountFor (1, lv));
            const float pan   = jlimit (-1.0f, 1.0f, param ("pan") + lfo.amountFor (2, lv) * 1.0f);
            const float width = jlimit (0.0f, 2.0f, param ("width") + lfo.amountFor (3, lv) * 2.0f);
            sLevel.setTargetValue (Dsp::levelGain (level));
            sPan.setTargetValue (pan);
            sWidth.setTargetValue (width);

            for (int i = start; i < start + len; ++i)
            {
                while (it != midi.end() && (*it).samplePosition <= i)
                {
                    const auto m = (*it).getMessage();
                    if (m.isNoteOn()) ++held;
                    else if (m.isNoteOff()) held = jmax (0, held - 1);
                    else if (m.isAllNotesOff() || m.isAllSoundOff()) held = 0;
                    ++it;
                }

                float target = 1.0f;
                if (gated)
                {
                    if (held > 0) env = jmin (1.0f, env + attackStep);
                    else env *= relCoeff;
                    target = env;
                }
                else env = 1.0f;

                float a = gen (0, colour);
                float b = mono ? a : gen (1, colour);

                const float w = sWidth.getNextValue();
                const float mid = 0.5f * (a + b), side = 0.5f * (a - b) * w;
                a = mid + side; b = mid - side;

                float gl, gr;
                Dsp::panGains (sPan.getNextValue(), gl, gr);
                const float g = sLevel.getNextValue() * target;
                L[i] = a * g * gl;
                R[i] = b * g * gr;
            }
        }
    }

private:
    float gen (int ch, int colour)
    {
        const float w = rng[ch].next();
        switch (colour)
        {
            case 1:   // pink (Paul Kellet's refined filter)
            {
                float* p = pink[ch];
                p[0] = 0.99886f * p[0] + w * 0.0555179f;
                p[1] = 0.99332f * p[1] + w * 0.0750759f;
                p[2] = 0.96900f * p[2] + w * 0.1538520f;
                p[3] = 0.86650f * p[3] + w * 0.3104856f;
                p[4] = 0.55000f * p[4] + w * 0.5329522f;
                p[5] = -0.7616f * p[5] - w * 0.0168980f;
                const float out = p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + w * 0.5362f;
                p[6] = w * 0.115926f;
                return out * 0.11f;
            }
            case 2:   // brown
                brown[ch] = (brown[ch] + 0.02f * w) / 1.02f;
                return brown[ch] * 3.5f;
            default:
                return w * 0.5f;
        }
    }

    double fs = 48000.0;
    Dsp::Xorshift rng[2] { { 0x12345678u }, { 0x9abcdef1u } };
    float pink[2][7] {};
    float brown[2] {};
    float env = 0.0f;
    int held = 0;
    LinearSmoothedValue<float> sLevel, sPan, sWidth;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NoiseProcessor(); }
