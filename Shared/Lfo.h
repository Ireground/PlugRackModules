#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// One LFO per module with two targets. Synced mode locks to REAPER's song position while playing,
// so wobbles always land on the grid; Free mode runs in Hz.
namespace LfoParams
{
    inline const juce::StringArray& shapes()
    {
        static const juce::StringArray s { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Random steps", "Smooth random" };
        return s;
    }
    struct Div { const char* name; double beats; };
    inline const std::vector<Div>& divisions()
    {
        static const std::vector<Div> d {
            { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 }, { "1/2D", 3.0 }, { "1/2", 2.0 }, { "1/2T", 4.0 / 3.0 },
            { "1/4D", 1.5 }, { "1/4", 1.0 }, { "1/4T", 2.0 / 3.0 }, { "1/8D", 0.75 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 },
            { "1/16D", 0.375 }, { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 }, { "1/32", 0.125 } };
        return d;
    }
    inline juce::StringArray divisionNames()
    {
        juce::StringArray s;
        for (auto& d : divisions()) s.add (d.name);
        return s;
    }

    inline void add (juce::AudioProcessorValueTreeState::ParameterLayout& layout, const juce::StringArray& targets)
    {
        using namespace juce;
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfoShape", 1 }, "LFO Shape", shapes(), 0));
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfoMode", 1 }, "LFO Mode", StringArray { "Synced", "Free" }, 0));
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfoDiv", 1 }, "LFO Division", divisionNames(), 7));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "lfoRate", 1 }, "LFO Rate",
                                                           NormalisableRange<float> (0.02f, 30.0f, 0.0f, 0.3f), 2.0f,
                                                           AudioParameterFloatAttributes().withLabel ("Hz")
                                                               .withStringFromValueFunction ([] (float v, int) { return String (v, v < 1.0f ? 2 : 1) + " Hz"; })));
        for (int k = 1; k <= 2; ++k)
        {
            layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfoT" + String (k), 1 }, "LFO Target " + String (k), targets, 0));
            layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "lfoA" + String (k), 1 }, "LFO Amount " + String (k),
                                                               NormalisableRange<float> (-100.0f, 100.0f), 0.0f,
                                                               AudioParameterFloatAttributes().withLabel ("%")
                                                                   .withStringFromValueFunction ([] (float v, int) { return (v > 0.5f ? "+" : "") + String (roundToInt (v)) + " %"; })));
        }
    }
}

class Lfo
{
public:
    void attach (juce::AudioProcessorValueTreeState& s)
    {
        shape = s.getRawParameterValue ("lfoShape");
        mode  = s.getRawParameterValue ("lfoMode");
        div   = s.getRawParameterValue ("lfoDiv");
        rate  = s.getRawParameterValue ("lfoRate");
        t[0] = s.getRawParameterValue ("lfoT1"); a[0] = s.getRawParameterValue ("lfoA1");
        t[1] = s.getRawParameterValue ("lfoT2"); a[1] = s.getRawParameterValue ("lfoA2");
    }

    void prepare (double sampleRate) { fs = sampleRate; phase = 0.0; }

    void beginBlock (juce::AudioPlayHead* ph)
    {
        const auto& divs = LfoParams::divisions();
        const int di = juce::jlimit (0, (int) divs.size() - 1, (int) std::round (div->load()));
        const bool synced = mode->load() < 0.5f;
        double bpm = 120.0;
        juce::Optional<double> ppq;
        bool playing = false;
        if (ph != nullptr)
            if (auto pos = ph->getPosition())
            {
                if (auto b = pos->getBpm()) bpm = *b;
                playing = pos->getIsPlaying();
                ppq = pos->getPpqPosition();
            }
        if (synced)
        {
            const double beats = divs[(size_t) di].beats;
            inc = bpm / 60.0 / beats / fs;
            if (playing && ppq.hasValue())
            {
                const double p = std::fmod (*ppq / beats, 1.0);
                setPhase (p < 0.0 ? p + 1.0 : p);
            }
        }
        else
            inc = rate->load() / fs;
        currentShape = (int) std::round (shape->load());
    }

    // advance by n samples and return the value (-1..1)
    float advance (int n)
    {
        double p = phase + inc * n;
        if (p >= 1.0) { p -= std::floor (p); newCycle(); }
        phase = p;
        return value();
    }

    float value() const
    {
        const float p = (float) phase;
        switch (currentShape)
        {
            case 0: return std::sin (p * juce::MathConstants<float>::twoPi);
            case 1: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
            case 2: return 2.0f * p - 1.0f;
            case 3: return 1.0f - 2.0f * p;
            case 4: return p < 0.5f ? 1.0f : -1.0f;
            case 5: return held;
            case 6: { const float x = 0.5f - 0.5f * std::cos (p * juce::MathConstants<float>::pi); return held + (next - held) * x; }
            default: return 0.0f;
        }
    }

    // total modulation for a target (index into the module's target list; 0 = None), -1..1 scaled by the amounts
    float amountFor (int target, float lfoValue) const
    {
        float sum = 0.0f;
        for (int k = 0; k < 2; ++k)
            if ((int) std::round (t[k]->load()) == target && target != 0)
                sum += a[k]->load() * 0.01f * lfoValue;
        return sum;
    }

    float displayPhase() const { return (float) phase; }
    float lastValue = 0.0f;

private:
    void setPhase (double p)
    {
        if (p < phase - 0.5) newCycle();   // wrapped
        phase = p;
    }
    void newCycle()
    {
        held = next;
        next = random.nextFloat() * 2.0f - 1.0f;
        if (currentShape == 5) held = random.nextFloat() * 2.0f - 1.0f;
    }

    std::atomic<float>* shape = nullptr, *mode = nullptr, *div = nullptr, *rate = nullptr;
    std::array<std::atomic<float>*, 2> t {}, a {};
    double fs = 48000.0, phase = 0.0, inc = 0.0;
    int currentShape = 0;
    float held = 0.0f, next = 0.0f;
    juce::Random random;
};
