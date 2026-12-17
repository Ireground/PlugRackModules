# PlugRackModules

Three simple VST3 modules for building transitions in PlugRack:
- **Noise**: white, pink or brown noise, stereo or mono, with width
- **SuperOsc**: saw/square supersaw with up to 16 voices, played by the track's MIDI
- **MultiFilter**: Moog Ladder, Sallen-Key, State Variable, Acid (303-style) and Scream (MS-20-style) filters at 6, 12 or 24 dB

Each module has one LFO with two targets. All three use PlugRack's look and also work on a normal REAPER track.

## Skins
**Theme** (top right) switches between Grid (PlugRack's look), Midnight, Silver, Graphite and Simple, with brightness, accent colour, background tint and tint strength for each skin. The choice is shared with the other Ireground plugins. Picking Grid here or in PlugRack switches both.

## Noise
| Control | What it does |
|---|---|
| Level, Pan | Volume (0–100 %, with a natural fade curve) and position |
| Width | 0 % = mono, 100 % = fully stereo, 200 % = extra wide |
| Channels | Stereo (independent left/right noise) or Mono |
| Colour | White (bright), Pink (balanced), Brown (dark) |
| Play | *Always*, or only while *MIDI notes* are held, using Attack and Release |

LFO targets: Level, Pan, Width.

## SuperOsc
| Control | What it does |
|---|---|
| Saw / Sq | Blends from saw to square |
| Pulse W. | Pulse width of the square |
| Voices, Detune, Width | Supersaw: up to 16 detuned voices spread across the stereo field |
| Pitch, Fine | Shift ±48 semitones and ±100 cents (great for risers) |
| Level, Pan, Attack, Release, Glide | Output and envelope. Glide slides between notes |
| Play | *MIDI* plays the notes and chords on the track (up to 8 at once). *Drone C3* plays on its own, no MIDI needed |
| Quality | *High (4x)* or *Eco (2x)* |

**Anti-aliasing:** the saw and square are band-limited (PolyBLEP) and generated at 4× the sample rate (2× in Eco), then filtered down with a steep half-band filter. Measured at 48 kHz, alias tones stay 74–80 dB below the harmonics in High, even at very high notes, so fast pitch rises stay clean.

LFO targets: Pitch (±24 semitones at 100 %), Level, Pan, Blend, Pulse width, Detune, Width.

## MultiFilter
| Control | What it does |
|---|---|
| Type | **Moog Ladder**: warm, fat, just starts to sing at 100 % resonance. **Sallen-Key**: smooth, Korg-35 style. **State Variable**: clean and precise. **Acid**: a diode ladder like the 303's. Squelchy, thins out at low cutoffs, and screams as you push resonance and cutoff up. **Scream**: MS-20 style, self-oscillates and howls at high resonance. |
| Mode | Low-pass, High-pass, Band-pass. Acid is a low-pass by nature: its high-pass uses the ladder's high-pass |
| Slope | 6, 12 or 24 dB per octave, for every type. A 6 dB filter can't resonate, so Resonance does little there |
| Frequency, Resonance | Cutoff and peak. On Acid the peak follows the Frequency knob, so sweeps track exactly |
| Drive | Up to 24 dB of soft saturation going in |
| Mix | Dry/wet, phase-aligned |

It runs at 8× internally with linear-phase filters, and the drive stage uses anti-aliased saturation (the antiderivative method), so it doesn't create the harmonics that would fold back. Tested at 44.1 kHz with a 5 kHz tone, 24 dB of drive and 70 % resonance: the aliases that showed up at 1.4, 8.6 and 11.4 kHz went from −38 dB to below −120 dB, and nothing anywhere in the spectrum comes within 98 dB of the tone. Below 0 dBFS with Drive at 0, the State Variable adds no distortion at all. In the other types the resonance is held in check by turning it down a little when it rings loudly, not by clipping it, so noise stays smooth at high resonance. Filter knobs glide over about 15 ms, so sweeps from macros or automation don't crackle. Latency (65 samples) is reported to REAPER. CPU is about 9 % of one core.

LFO targets: Frequency (±5 octaves at 100 %), Resonance, Drive, Mix.

## LFO (all modules)
Shapes: sine, triangle, saw up, saw down, square, random steps, smooth random. **Synced** mode follows REAPER's tempo (4 bars to 1/32, with dotted and triplet values) and locks to the song position while playing, so wobbles land on the grid. **Free** mode runs in Hz. Two targets, each with its own amount (−100 to +100 %). The small preview shows where the LFO is.

## With PlugRack
In PlugRack, **Templates → Transition** loads Noise, SuperOsc, Noise 2 and SuperOsc 2 into a MultiFilter, and cascades their Level from the Master knob, a quarter note apart.

## Build
GitHub Actions builds the three Windows VST3s on every push: **Actions → latest run → PlugRackModules-VST3-Windows**. Copy `Noise.vst3`, `SuperOsc.vst3` and `MultiFilter.vst3` to `C:\Program Files\Common Files\VST3`. Each build on `main` is also published as the **latest** release for PluginUpdater.
