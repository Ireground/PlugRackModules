#include "../Shared/ModuleBase.h"
#include <juce_dsp/juce_dsp.h>

using namespace juce;

// Moog Ladder (24 dB, zero-delay feedback), Sallen-Key (12 dB, Korg-35 style) and State Variable (12 dB).
// Runs at 2x with linear-phase filters so drive and resonance stay clean, and Mix stays phase-aligned.
class MultiFilterProcessor : public ModuleProcessor
{
public:
    static StringArray targets() { return { "None", "Frequency", "Resonance", "Drive", "Mix" }; }

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto pct = [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; };
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "type", 1 }, "Filter Type", StringArray { "Moog Ladder", "Sallen-Key", "State Variable" }, 2));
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

    String subtitle() const override { return "PlugRack module  |  Moog Ladder, Sallen-Key, State Variable"; }

    std::vector<Section> uiSections() const override
    {
        return { { "Filter", { { "type", "Type", Ctl::combo }, { "mode", "Mode", Ctl::combo }, { "freq", "Frequency" },
                               { "res", "Resonance" }, { "drive", "Drive" }, { "mix", "Mix" } } } };
    }

    void prepareToPlay (double sr, int block) override
    {
        fs = sr;
        lfo.prepare (sr);
        os = std::make_unique<dsp::Oversampling<float>> (2, 1, dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        os->initProcessing ((size_t) block);
        latency = roundToInt (os->getLatencyInSamples());
        setLatencySamples (latency);
        dry.setSize (2, block + latency + 1);
        dryDelay.setSize (2, latency + block + 8);
        dryDelay.clear();
        dryPos = 0;
        for (auto& f : ch) f = {};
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

        dsp::AudioBlock<float> block (buf);
        auto up = os->processSamplesUp (block);
        const int factor = 2;
        const double osRate = fs * factor;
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
            const float freqOct = jlimit (std::log2 (20.0f), std::log2 (20000.0f), std::log2 (param ("freq")) + lfo.amountFor (1, lv) * 5.0f);
            const float res = jlimit (0.0f, 1.0f, param ("res") + lfo.amountFor (2, lv));
            const float drive = jlimit (0.0f, 24.0f, param ("drive") + lfo.amountFor (3, lv) * 24.0f);
            const float mix = jlimit (0.0f, 1.0f, param ("mix") + lfo.amountFor (4, lv));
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
                        if (sDrive > 0.05f) x = std::tanh (x * dg) * comp * 1.2f;
                        d[k] = f.process (x, type, mode, g, sRes);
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

    struct Channel
    {
        // ladder
        float s[4] {};
        // sallen-key (korg-35 style)
        float z1 = 0, z2 = 0, z3 = 0;
        // svf
        float ic1 = 0, ic2 = 0;

        float process (float x, int type, int mode, float g, float res)
        {
            float y = 0.0f;
            if (type == 0) y = ladder (x, mode, g, res);
            else if (type == 1) y = sallenKey (x, mode, g, res);
            else y = svf (x, mode, g, res);
            if (! std::isfinite (y)) { *this = {}; y = 0.0f; }
            return y;
        }

        float ladder (float x, int mode, float g, float res)
        {
            const float G = g / (1.0f + g), b = 1.0f / (1.0f + g);
            const float k = res * 3.98f;
            const float sigma = G * G * G * b * s[0] + G * G * b * s[1] + G * b * s[2] + b * s[3];
            float u = (x - k * sigma) / (1.0f + k * G * G * G * G);
            u = std::tanh (u);
            float y[5]; y[0] = u;
            for (int i = 0; i < 4; ++i)
            {
                const float v = (y[i] - s[i]) * G;
                y[i + 1] = v + s[i];
                s[i] = y[i + 1] + v;
            }
            const float gainComp = 1.0f + k * 0.85f;   // keeps the level steady as resonance goes up
            switch (mode)
            {
                case 1:  return (y[0] - 4 * y[1] + 6 * y[2] - 4 * y[3] + y[4]);
                case 2:  return 4.0f * (y[2] - 2 * y[3] + y[4]) * (1.0f + k * 0.2f);
                default: return y[4] * gainComp;
            }
        }

        float sallenKey (float x, int mode, float g, float res)
        {
            // Korg-35 (MS-20) low-pass core; high-pass and band-pass are taken from it
            const float G = g / (1.0f + g);
            const float K = 0.01f + res * 1.94f;
            const float lpf2Beta = (K - K * G) / (1.0f + g);
            const float hpf1Beta = -1.0f / (1.0f + g);
            const float alpha0 = 1.0f / (1.0f - K * G + K * G * G);

            // LPF1
            float v = (x - z1) * G; const float y1 = v + z1; z1 = y1 + v;
            const float s35 = hpf1Beta * z3 + lpf2Beta * z2;
            float u = alpha0 * (y1 + s35);
            u = std::tanh (u * 1.2f) / 1.2f;
            // LPF2
            v = (u - z2) * G; const float lp2 = v + z2; z2 = lp2 + v;
            const float y = K * lp2;
            // HPF1 in the feedback path
            v = (y - z3) * G; const float lp3 = v + z3; z3 = lp3 + v;
            const float lp = y / K;
            switch (mode)
            {
                case 1:  return (x - lp) * 0.9f;
                case 2:  return (y1 - lp) * 1.6f;   // what the first stage passes minus the resonant low-pass
                default: return lp;
            }
        }

        float svf (float x, int mode, float g, float res)
        {
            const float k = 2.0f - 1.98f * res;
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            switch (mode)
            {
                case 1:  return x - k * v1 - v2;
                case 2:  return v1 * k;    // unity gain at the centre
                default: return v2;
            }
        }
    };

    double fs = 48000.0;
    std::unique_ptr<dsp::Oversampling<float>> os;
    int latency = 0;
    AudioBuffer<float> dry, dryDelay;
    int dryPos = 0;
    std::array<Channel, 2> ch;
    float sFreq = 10.0f, sRes = 0.3f, sDrive = 0.0f, sMix = 1.0f;
    std::vector<float> mixPerChunk, mixCurve;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MultiFilterProcessor(); }
