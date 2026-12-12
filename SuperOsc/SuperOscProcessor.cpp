#include "../Shared/ModuleBase.h"
#include <juce_dsp/juce_dsp.h>

using namespace juce;

// Supersaw-style oscillator played by the track's MIDI (or a drone).
// Anti-aliasing: band-limited saw/square (PolyBLEP) generated at 4x (or 2x) the sample rate,
// then filtered down with a steep half-band filter.
class SuperOscProcessor : public ModuleProcessor
{
public:
    static constexpr int maxNotes = 8, maxUnison = 16;

    static StringArray targets() { return { "None", "Pitch", "Level", "Pan", "Blend", "Pulse width", "Detune", "Width" }; }

    static AudioProcessorValueTreeState::ParameterLayout layout()
    {
        AudioProcessorValueTreeState::ParameterLayout l;
        auto pct = [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; };
        auto secs = [] (float v, int) { return v < 1.0f ? String (roundToInt (v * 1000.0f)) + " ms" : String (v, 2) + " s"; };
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "blend", 1 }, "Blend", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                      {
                                                          const int sq = roundToInt (v * 100.0f);
                                                          return sq == 0 ? String ("Saw") : sq == 100 ? String ("Square") : String (100 - sq) + " / " + String (sq);
                                                      })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pw", 1 }, "Pulse Width", NormalisableRange<float> (0.05f, 0.95f), 0.5f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterInt> (ParameterID { "voices", 1 }, "Voices", 1, maxUnison, 7));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "detune", 1 }, "Detune", NormalisableRange<float> (0.0f, 1.0f), 0.35f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "width", 1 }, "Width", NormalisableRange<float> (0.0f, 1.0f), 0.8f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pitch", 1 }, "Pitch", NormalisableRange<float> (-48.0f, 48.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                      { return (v > 0.005f ? "+" : "") + String (v, std::abs (v - std::round (v)) < 0.01f ? 0 : 1) + " st"; })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fine", 1 }, "Fine", NormalisableRange<float> (-100.0f, 100.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                      { return (v > 0.5f ? "+" : "") + String (roundToInt (v)) + " ct"; })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "level", 1 }, "Level", NormalisableRange<float> (0.0f, 1.0f), 0.8f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pan", 1 }, "Pan", NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                      {
                                                          const int p = roundToInt (v * 100.0f);
                                                          return p == 0 ? String ("C") : (p < 0 ? "L" + String (-p) : "R" + String (p));
                                                      })));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", NormalisableRange<float> (0.001f, 10.0f, 0.0f, 0.3f), 0.005f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", NormalisableRange<float> (0.005f, 10.0f, 0.0f, 0.3f), 0.3f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction (secs)));
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { "glide", 1 }, "Glide", NormalisableRange<float> (0.0f, 2.0f, 0.0f, 0.4f), 0.0f,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
                                                      { return v < 0.001f ? String ("Off") : v < 1.0f ? String (roundToInt (v * 1000.0f)) + " ms" : String (v, 2) + " s"; })));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "play", 1 }, "Play", StringArray { "MIDI", "Drone C3" }, 0));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { "quality", 1 }, "Quality", StringArray { "High (4x)", "Eco (2x)" }, 0));
        LfoParams::add (l, targets());
        return l;
    }

    SuperOscProcessor() : ModuleProcessor ("SuperOsc", Colour (0xff3fd9a6), true, layout()) {}

    String subtitle() const override { return "PlugRack module  |  plays the track's MIDI"; }

    std::vector<Section> uiSections() const override
    {
        return { { "Osc", { { "blend", "Saw / Sq" }, { "pw", "Pulse W." }, { "voices", "Voices" }, { "detune", "Detune" },
                            { "width", "Width" }, { "pitch", "Pitch", Ctl::bipolar }, { "fine", "Fine", Ctl::bipolar } } },
                 { "Output", { { "level", "Level" }, { "pan", "Pan", Ctl::bipolar }, { "attack", "Attack" }, { "release", "Release" },
                               { "glide", "Glide" }, { "play", "Play", Ctl::combo }, { "quality", "Quality", Ctl::combo } } } };
    }

    void prepareToPlay (double sr, int block) override
    {
        fs = sr;
        lfo.prepare (sr);
        os2 = std::make_unique<dsp::Oversampling<float>> (2, 1, dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os4 = std::make_unique<dsp::Oversampling<float>> (2, 2, dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os2->initProcessing ((size_t) block);
        os4->initProcessing ((size_t) block);
        for (auto& n : notes) n.active = false;
        sLevel.reset (sr, 0.02); sPan.reset (sr, 0.02);
        sLevel.setCurrentAndTargetValue (Dsp::levelGain (param ("level")));
        sPan.setCurrentAndTargetValue (param ("pan"));
        lastQuality = -1;
        drone = false;
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buf, MidiBuffer& midi) override
    {
        ScopedNoDenormals nd;
        const int n = buf.getNumSamples();
        buf.clear();
        lfo.beginBlock (getPlayHead());

        const int quality = (int) std::round (param ("quality"));
        auto& os = quality == 0 ? *os4 : *os2;
        if (quality != lastQuality)
        {
            lastQuality = quality;
            setLatencySamples (roundToInt (os.getLatencyInSamples()));
        }
        const int factor = (int) os.getOversamplingFactor();
        osRate = fs * factor;

        // drone: one held C3 while "Drone" is chosen
        const bool wantDrone = param ("play") > 0.5f;
        if (wantDrone != drone)
        {
            drone = wantDrone;
            if (drone) noteOn (48, 1.0f);
            else noteOff (48);
        }

        dsp::AudioBlock<float> block (buf);
        auto up = os.processSamplesUp (block);    // silent input: we write our own signal into the oversampled block
        auto* L = up.getChannelPointer (0);
        auto* R = up.getChannelPointer (1);
        const int upN = (int) up.getNumSamples();
        FloatVectorOperations::clear (L, upN);
        FloatVectorOperations::clear (R, upN);

        auto it = midi.begin();
        const int chunk = 32;
        for (int start = 0; start < n; start += chunk)
        {
            const int len = jmin (chunk, n - start);

            // MIDI events inside this chunk are applied at the chunk start (32 samples = under 1 ms)
            while (it != midi.end() && (*it).samplePosition < start + len)
            {
                handleMidi ((*it).getMessage());
                ++it;
            }

            const float lv = lfo.advance (len);
            lfo.lastValue = lv;
            updateChunk (lv);
            render (L + start * factor, R + start * factor, len * factor);
        }

        os.processSamplesDown (block);
    }

private:
    struct Note
    {
        bool active = false, releasing = false;
        int key = 0;
        float vel = 1.0f, env = 0.0f, pitch = 0.0f, target = 0.0f;
        uint32_t age = 0;
        std::array<double, maxUnison> phase {};
    };

    void handleMidi (const MidiMessage& m)
    {
        if (m.isNoteOn()) { if (! drone) noteOn (m.getNoteNumber(), m.getFloatVelocity()); }
        else if (m.isNoteOff()) { if (! drone) noteOff (m.getNoteNumber()); }
        else if (m.isPitchWheel()) bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f * 2.0f;
        else if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& nt : notes) if (! drone) nt.releasing = true;
    }

    void noteOn (int key, float vel)
    {
        Note* slot = nullptr;
        for (auto& nt : notes) if (nt.active && nt.key == key) { slot = &nt; break; }
        if (slot == nullptr) for (auto& nt : notes) if (! nt.active) { slot = &nt; break; }
        if (slot == nullptr)
        {
            slot = &notes[0];
            for (auto& nt : notes) if (nt.age < slot->age) slot = &nt;
        }
        const bool fresh = ! slot->active;
        slot->active = true; slot->releasing = false;
        slot->key = key; slot->vel = vel;
        slot->age = ++ageCounter;
        slot->target = (float) key;
        const bool glide = param ("glide") > 0.001f && lastKey >= 0;
        slot->pitch = glide ? (float) lastKey : (float) key;
        lastKey = key;
        if (fresh)
        {
            slot->env = 0.0f;
            for (auto& p : slot->phase) p = random.nextDouble();   // free-running supersaw phases: no phasey attack
        }
    }

    void noteOff (int key)
    {
        for (auto& nt : notes)
            if (nt.active && nt.key == key) nt.releasing = true;
    }

    void updateChunk (float lv)
    {
        voices = jlimit (1, maxUnison, (int) std::round (param ("voices")));
        const float detune = jlimit (0.0f, 1.0f, param ("detune") + lfo.amountFor (6, lv));
        const float width = jlimit (0.0f, 1.0f, param ("width") + lfo.amountFor (7, lv));
        blend = jlimit (0.0f, 1.0f, param ("blend") + lfo.amountFor (4, lv));
        pw = jlimit (0.05f, 0.95f, param ("pw") + lfo.amountFor (5, lv) * 0.9f);
        pitchOffset = param ("pitch") + param ("fine") * 0.01f + bend + lfo.amountFor (1, lv) * 24.0f;

        const float maxCents = 60.0f * std::pow (detune, 1.6f);
        const float norm = 0.5f / std::sqrt ((float) voices);
        for (int k = 0; k < voices; ++k)
        {
            const float o = voices == 1 ? 0.0f : (2.0f * (float) k / (float) (voices - 1) - 1.0f);
            ratio[(size_t) k] = std::pow (2.0, o * maxCents / 1200.0);
            float gl, gr;
            Dsp::panGains (o * width, gl, gr);
            uniL[(size_t) k] = gl * norm;
            uniR[(size_t) k] = gr * norm;
        }

        const float level = jlimit (0.0f, 1.0f, param ("level") + lfo.amountFor (2, lv));
        const float pan = jlimit (-1.0f, 1.0f, param ("pan") + lfo.amountFor (3, lv));
        sLevel.setTargetValue (Dsp::levelGain (level));
        sPan.setTargetValue (pan);

        attackStep = 1.0f / (float) (jmax (0.001f, param ("attack")) * osRate);
        relCoeff = (float) std::exp (std::log (0.0001) / (jmax (0.005f, param ("release")) * osRate));
        const float glide = param ("glide");
        glideCoeff = glide < 0.001f ? 0.0f : (float) std::exp (-1.0 / (glide * 0.25 * osRate));
    }

    static inline float blep (double t, double dt)
    {
        if (t < dt) { const double x = t / dt; return (float) (x + x - x * x - 1.0); }
        if (t > 1.0 - dt) { const double x = (t - 1.0) / dt; return (float) (x * x + x + x + 1.0); }
        return 0.0f;
    }

    void render (float* L, float* R, int count)
    {
        // level/pan move once per chunk (smoothed), envelopes and glide per sample
        const float g0 = sLevel.getCurrentValue();
        sLevel.skip (count / juce::jmax (1, (int) (osRate / fs)));
        const float g1 = sLevel.getCurrentValue();
        const float p0 = sPan.getCurrentValue();
        sPan.skip (count / juce::jmax (1, (int) (osRate / fs)));
        const float p1 = sPan.getCurrentValue();
        float gl0, gr0, gl1, gr1;
        Dsp::panGains (p0, gl0, gr0);
        Dsp::panGains (p1, gl1, gr1);

        const float sawAmt = 1.0f - blend, sqAmt = blend;
        const float dc = 2.0f * pw - 1.0f;

        for (auto& nt : notes)
        {
            if (! nt.active) continue;
            const float velGain = 0.25f + 0.75f * nt.vel;
            for (int i = 0; i < count; ++i)
            {
                // glide
                if (glideCoeff > 0.0f) nt.pitch = nt.target + (nt.pitch - nt.target) * glideCoeff;
                else nt.pitch = nt.target;
                // envelope
                if (nt.releasing) nt.env *= relCoeff;
                else nt.env = jmin (1.0f, nt.env + attackStep);
                if (nt.releasing && nt.env < 0.0001f) { nt.active = false; break; }

                if ((i & 15) == 0)
                {
                    const double hz = 440.0 * std::pow (2.0, (nt.pitch + pitchOffset - 69.0) / 12.0);
                    baseInc = jlimit (0.0, 0.45, hz / osRate);
                }

                float l = 0.0f, r = 0.0f;
                for (int k = 0; k < voices; ++k)
                {
                    const double dt = jmin (0.45, baseInc * ratio[(size_t) k]);
                    double& ph = nt.phase[(size_t) k];
                    ph += dt;
                    if (ph >= 1.0) ph -= 1.0;

                    float v = 0.0f;
                    if (sawAmt > 0.0f)
                        v += sawAmt * ((float) (2.0 * ph - 1.0) - blep (ph, dt));
                    if (sqAmt > 0.0f)
                    {
                        float sq = ph < pw ? 1.0f : -1.0f;
                        sq += blep (ph, dt);
                        double t2 = ph + 1.0 - pw; if (t2 >= 1.0) t2 -= 1.0;
                        sq -= blep (t2, dt);
                        v += sqAmt * (sq - dc);
                    }
                    l += v * uniL[(size_t) k];
                    r += v * uniR[(size_t) k];
                }
                const float t = (float) i / (float) count;
                const float g = (g0 + (g1 - g0) * t) * nt.env * velGain;
                L[i] += l * g * (gl0 + (gl1 - gl0) * t);
                R[i] += r * g * (gr0 + (gr1 - gr0) * t);
            }
        }
    }

    double fs = 48000.0, osRate = 192000.0, baseInc = 0.0;
    std::unique_ptr<dsp::Oversampling<float>> os2, os4;
    int lastQuality = -1;
    std::array<Note, maxNotes> notes;
    uint32_t ageCounter = 0;
    int lastKey = -1;
    bool drone = false;
    float bend = 0.0f;
    int voices = 7;
    float blend = 0.0f, pw = 0.5f, pitchOffset = 0.0f, attackStep = 0.001f, relCoeff = 0.999f, glideCoeff = 0.0f;
    std::array<double, maxUnison> ratio {};
    std::array<float, maxUnison> uniL {}, uniR {};
    LinearSmoothedValue<float> sLevel, sPan;
    Random random;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SuperOscProcessor(); }
