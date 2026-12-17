#include "../Shared/ModuleBase.h"
#include <juce_dsp/juce_dsp.h>
#include "Filters.h"

using namespace juce;

// Moog Ladder, Sallen-Key (Korg-35 style), State Variable, Acid (diode ladder, 303-style) and Scream (MS-20 style,
// self-oscillating), each at 6, 12 or 24 dB. Runs at 8x with linear-phase filters and an anti-aliased drive stage so screaming resonance and drive
// stay clean, and Mix stays phase-aligned.
class MultiFilterProcessor : public ModuleProcessor
{
public:
    static StringArray targets() { return { "None", "Frequency", "Resonance", "Drive", "Mix" }; }

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto pct = [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; };
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "type", 1 }, "Filter Type", StringArray { "Moog Ladder", "Sallen-Key", "State Variable", "Acid", "Scream" }, 2));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "slope", 1 }, "Slope", StringArray { "6 dB", "12 dB", "24 dB" }, 2));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Mode", StringArray { "Low-pass", "High-pass", "Band-pass" }, 0));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "freq", 1 }, "Frequency", NormalisableRange<float> (20.0f, 20000.0f, 0.0f, 0.25f), 1000.0f,
                                                      AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction ([] (float v, int)
                                                      { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "res", 1 }, "Resonance", NormalisableRange<float> (0.0f, 1.0f), 0.3f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "drive", 1 }, "Drive", NormalisableRange<float> (0.0f, 24.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "mix", 1 }, "Mix", NormalisableRange<float> (0.0f, 1.0f), 1.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        LfoParams::add (l, targets());
        return l;
    }

    MultiFilterProcessor() : ModuleProcessor ("MultiFilter", Colour (0xffd8e35a), false, layout()) {}

    String subtitle() const override { return "PlugRack module  |  Moog, Sallen-Key, State Variable, Acid, Scream"; }

    std::vector<Section> uiSections() const override
    {
        return { { "Filter", { { "type", "Type", Ctl::combo }, { "mode", "Mode", Ctl::combo }, { "slope", "Slope", Ctl::combo }, { "freq", "Frequency" },
                               { "res", "Resonance" }, { "drive", "Drive" }, { "mix", "Mix" } } } };
    }

    void prepareToPlay (double sr, int block) override
    {
        fs = sr;
        lfo.prepare (sr);
        os = std::make_unique<dsp::Oversampling<float>> (2, 3, dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);   // 8x
        os->initProcessing ((size_t) block);
        latency = roundToInt (os->getLatencyInSamples());
        setLatencySamples (latency);
        dry.setSize (2, block + latency + 1);
        dryDelay.setSize (2, latency + block + 8);
        dryDelay.clear();
        dryPos = 0;
        for (auto& f : ch) f.reset();
        gliding = false;
        sFreq = std::log2 (param ("freq"));
        sRes = param ("res"); sDrive = param ("drive"); sMix = param ("mix");
        mixPerChunk.reserve ((size_t) (block / 32 + 4));
        mixCurve.assign ((size_t) block, 1.0f);
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buf, MidiBuffer&) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples();
        if (dry.getNumSamples() < n) dry.setSize (2, n, false, false, true);
        lfo.beginBlock (getPlayHead());

        // keep a latency-aligned dry copy for Mix
        for (int c = 0; c < 2; ++c)
        {
            auto* src = buf.getReadPointer (c);
            auto* d = dry.getWritePointer (c);
            auto* line = dryDelay.getWritePointer (c);
            const int size = dryDelay.getNumSamples();
            int pos = dryPos;
            for (int i = 0; i < n; ++i)
            {
                line[pos] = src[i];
                int rd = pos - latency; if (rd < 0) rd += size;
                d[i] = line[rd];
                if (++pos >= size) pos = 0;
            }
            if (c == 1) dryPos = pos;
        }

        const int type = (int) std::round (param ("type"));
        const int mode = (int) std::round (param ("mode"));
        const int slope = (int) std::round (param ("slope"));

        dsp::AudioBlock<float> block (buf);
        auto up = os->processSamplesUp (block);
        const int factor = (int) os->getOversamplingFactor();
        const double osRate = fs * factor;
        const float hpCoeff = (float) (1.0 - std::exp (-MathConstants<double>::twoPi * Filters::acidFeedbackHpHz / osRate));
        const float slow = (float) (1.0 - std::exp (-1.0 / (0.004 * osRate)));
        auto* L = up.getChannelPointer (0);
        auto* R = up.getChannelPointer (1);

        constexpr int chunk = 32;
        std::vector<float>& mixes = mixPerChunk;
        mixes.clear();
        for (int start = 0; start < n; start += chunk)
        {
            const int len = jmin (chunk, n - start);
            const float lv = lfo.advance (len);
            lfo.lastValue = lv;
            // filter knobs arrive in steps (mouse, macro, automation): glide over about 15 ms, or a sweep sounds grainy
            const std::array<float, 4> knobs { std::log2 (param ("freq")), param ("res"), param ("drive"), param ("mix") };
            if (! gliding) { hand = knobs; gliding = true; }
            const float k15 = 1.0f - std::exp (-(float) len / (0.015f * (float) fs));
            for (size_t k = 0; k < 4; ++k) hand[k] += (knobs[k] - hand[k]) * k15;
            const float freqOct = jlimit (std::log2 (20.0f), std::log2 (20000.0f), hand[0] + lfo.amountFor (1, lv) * 5.0f);
            const float res = jlimit (0.0f, 1.0f, hand[1] + lfo.amountFor (2, lv));
            const float drive = jlimit (0.0f, 24.0f, hand[2] + lfo.amountFor (3, lv) * 24.0f);
            const float mix = jlimit (0.0f, 1.0f, hand[3] + lfo.amountFor (4, lv));
            mixes.push_back (mix);

            const int osStart = start * factor, osLen = len * factor;
            for (int i = 0; i < osLen; i += 8)
            {
                // smooth control values (about 5 ms)
                sFreq += (freqOct - sFreq) * 0.06f;
                sRes += (res - sRes) * 0.06f;
                sDrive += (drive - sDrive) * 0.06f;
                const double fc = jmin (std::pow (2.0, (double) sFreq), osRate * 0.45);
                const float g = (float) std::tan (MathConstants<double>::pi * fc / osRate);
                if (type == Filters::acid) { const float a = Filters::acidA ((float) fc, osRate); diode.set (a, Filters::acidK ((float) fc, sRes, a)); }
                const float dg = Decibels::decibelsToGain (sDrive);
                const float comp = 1.0f / std::sqrt (dg);
                const int end = jmin (osLen, i + 8);
                for (int c = 0; c < 2; ++c)
                {
                    auto* d = c == 0 ? L : R;
                    auto& f = ch[(size_t) c];
                    for (int k = osStart + i; k < osStart + end; ++k)
                    {
                        float x = d[k];
                        if (sDrive > 0.001f) x += (f.drive.run (x * dg) * comp * 1.2f - x) * jmin (1.0f, sDrive);   // anti-aliased saturation, faded in over the first dB
                        else f.drive.follow (x);
                        d[k] = f.process (x, type, mode, slope, g, sRes, diode, hpCoeff, slow);
                    }
                }
            }
        }

        os->processSamplesDown (block);

        // mix with the aligned dry signal
        if (mixCurve.size() < (size_t) n) mixCurve.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            sMix += (mixes[(size_t) (i / chunk)] - sMix) * 0.002f;
            mixCurve[(size_t) i] = sMix;
        }
        for (int c = 0; c < 2; ++c)
        {
            auto* w = buf.getWritePointer (c);
            auto* d = dry.getReadPointer (c);
            for (int i = 0; i < n; ++i)
                w[i] = d[i] + (w[i] - d[i]) * mixCurve[(size_t) i];
        }
    }

private:

    double fs = 48000.0;
    std::unique_ptr<dsp::Oversampling<float>> os;
    int latency = 0;
    AudioBuffer<float> dry, dryDelay;
    int dryPos = 0;
    std::array<Filters::Channel, 2> ch;
    Filters::DiodeCoeffs diode;
    std::array<float, 4> hand {};
    bool gliding = false;
    float sFreq = 10.0f, sRes = 0.3f, sDrive = 0.0f, sMix = 1.0f;
    std::vector<float> mixPerChunk, mixCurve;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MultiFilterProcessor(); }
