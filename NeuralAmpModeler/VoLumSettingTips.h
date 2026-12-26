#pragma once

// What the settings of BUILD's signal line say when the pointer rests on them: every one
// tells what it changes before it is touched.

#include "VoLumParams.h"

namespace volum::line
{

inline const char* SettingTip(int param)
{
  switch (param)
  {
    case kDelayTime: return "Delay time in ms. With SYNC on it becomes a note length locked to the song tempo.";
    case kDelayFeedback: return "How many echoes follow. High values keep repeating for a long time.";
    case kDelayMix: return "How loud the echoes are beside the dry signal.";
    case kDelayTone: return "Colour of the echoes. Lower is darker, higher is brighter.";
    case kDelaySync: return "Lock the echoes to the song tempo and choose a note length instead of ms.";
    case kDelayPingPong: return "Echoes jump between left and right.";
    case kDelayMode:
      return "DIGITAL = clean repeats | ANALOG = warm bucket-brigade repeats | REVERSE = every echo plays backwards.";

    case kReverbMix: return "How loud the room is beside the dry signal.";
    case kReverbDecay: return "How long the room rings on, in seconds.";
    case kReverbTone: return "Colour of the room. Lower is darker, higher is brighter.";
    case kReverbPreDelay: return "Gap between the note and the start of the room, in ms. Keeps fast playing clear.";
    case kReverbShimmer: return "How much of the room comes back an octave higher.";
    case kReverbMode:
      return "HALL = large and smooth | PLATE = dense and bright | OKTAVERB = a room with octaves in it.";
    case kReverbSubMode: return "How the octaves in the room behave: HALO, SHIMMER or BLOOM.";

    case kTremoloRate: return "Tremolo speed in Hz. With SYNC on it becomes a note length locked to the song tempo.";
    case kTremoloSync: return "Lock the pulse to the song tempo and choose a note length instead of Hz.";
    case kTremoloDepth: return "How far the volume dips each cycle. 100% = full silence at the trough.";
    case kTremoloShape: return "Morphs the LFO from a smooth sine (0%) toward a hard square-wave chop (100%).";
    case kTremoloMix: return "Blend between dry and the tremolo'd signal. 100% = fully modulated.";
    case kTremoloCrossover:
      return "HARMONIC mode only: the split frequency where the low and high bands pulse out of phase.";
    case kTremoloMode:
      return "OPTICAL = asymmetric photocell throb (sag down, snap up) | BIAS = smooth symmetric "
             "sine | HARMONIC = phasey out-of-phase band split (adds X-OVER).";

    case kChorusRate:
      return "LFO speed. Each voice has its own range: CLASSIC 0.1-10 Hz, WARPED 0.2-6, CLEAR "
             "0.1-2, ENSEMBLE 0.15-3.";
    case kChorusDepth:
      return "Detune in cents, the same strength at any RATE (CLASSIC: the Juno delay sweep, "
             "0-6 ms). High values go seasick; at the slowest rates the deepest settings are capped.";
    case kChorusTone:
      return "Low-pass on the wet voice only (3-12 kHz). Lower darkens the chorus "
             "without dulling the dry amp.";
    case kChorusWidth:
      return "How far apart the left and right modulation runs. 0% is mono-safe, 100% is the "
             "widest image. ENSEMBLE: spreads the L/C/R voices; CLEAR: stereo cross-mix.";
    case kChorusMix:
      return "Dry/wet blend. 0% is bit-perfect bypass; on WARPED, 100% is full vibrato with no dry left.";
    case kChorusMode:
      return "CLASSIC = Juno-60 stereo sweep | WARPED = tape wow and flutter (MIX 100% = vibrato) | "
             "CLEAR = Dimension-style wide, mono-clean | ENSEMBLE = 80s tri-stereo rack chorus, L/C/R.";

    case kPrePitchSemitones:
      return "Transpose the whole signal in half-steps (-12..+7). Tuned tightest for drop tuning; "
             "pick INSTANT (mono) or POLY (chords) above.";
    case kPrePitchMix: return "Blend between dry and the shifted signal. 100% = fully retuned.";
    case kPrePitchLevel: return "Output level of the Pitch pedal (dB). 0 = unity gain.";
    case kPrePitchOctDown: return "Level of the octave-down (sub) voice. Stacks independently with OCT UP and DRY.";
    case kPrePitchOctUp: return "Level of the octave-up voice. Stacks independently with OCT DN and DRY.";
    case kPrePitchDry:
      return "Level of the unshifted (dry) voice. The Octaver blends three independent voices (OCT DN / OCT UP / "
             "DRY), so there is no single wet/dry MIX like the other effects.";
    case kPrePitchMode:
      return "TRANSPOSE = shift the whole signal by semitones (drop tuning / capo) | OCTAVER = "
             "Polyphonic blend of independent octave-down / octave-up / dry voices.";
    case kPrePitchVoicing:
      return "Octaver voice colour. VINTAGE = warmer octave voices (tanh drive + low-pass) | "
             "MODERN = clean. Shapes the wet voices only, so raise OCT DN/UP to hear it.";
    case kPrePitchTransChar:
      return "Transpose engine. INSTANT = lowest latency (~8.6 ms), tightest attack, single "
             "notes / lead lines - use for fast live tracking | POLY = tracks CHORDS, not just "
             "single notes (~14 ms) - use for riffs, dyads and full chords. Both hold pitch on "
             "low drop-tuned strings.";

    case kPreCompAmount: return "How hard the signal is pushed into the compressor. More = more squeeze and sustain.";
    case kPreCompAttack: return "How long a note stays untouched before the squeeze sets in, in ms.";
    case kPreCompRelease: return "How long the squeeze takes to let go, in ms.";
    case kPreCompLevel: return "Output level of the compressor (dB). 0 = unity gain.";

    case kPreNam1Gain:
    case kPreNam2Gain: return "Level into the pedal (dB). More = more drive.";
    case kPreNam1Bass:
    case kPreNam2Bass: return "Lows after the pedal. 5 = unchanged.";
    case kPreNam1Mid:
    case kPreNam2Mid: return "Mids after the pedal. 5 = unchanged. MID Hz sets where they sit.";
    case kPreNam1MidFreq:
    case kPreNam2MidFreq: return "Where MID works: lower is thicker, higher cuts more.";
    case kPreNam1Treble:
    case kPreNam2Treble: return "Highs after the pedal. 5 = unchanged.";
    case kPreNam1Level:
    case kPreNam2Level: return "Level out of the pedal into the amp (dB).";

    case kInputLevel:
    case kSupportInputLevel: return "Level into the amp (dB). More = more gain.";
    case kNoiseGateThreshold:
    case kSupportNoiseGateThreshold: return "Noise gate: anything quieter than this is muted (dB).";
    case kNoiseGateActive:
    case kSupportNoiseGateActive: return "Noise gate on or off";
    case kEQActive:
    case kSupportEQActive: return "BASS, MID and TREBLE on or off";
    case kToneBass:
    case kSupportToneBass: return "Lows of the amp. 5 = as captured.";
    case kToneMid:
    case kSupportToneMid: return "Mids of the amp. 5 = as captured.";
    case kToneTreble:
    case kSupportToneTreble: return "Highs of the amp. 5 = as captured.";
    case kOutputLevel:
    case kSupportOutputLevel: return "Level of this amp (dB).";
    case kMainAmpPan: return "Where the MAIN amp sits between left and right.";
    case kSupportAmpPan: return "Where the SUPPORT amp sits between left and right.";
    default: return "";
  }
}

// GRIT, WEAR and BLOOM: one setting that means something else in each delay mode.
inline const char* DelayAgeTip(int mode)
{
  switch (mode)
  {
    case kVoLumDelayModeDigital:
      return "Digital mode: adds bit-crush quantisation and a tape-machine noise "
             "floor on top of the repeats. At 0 the wet signal is bit-perfect.";
    case kVoLumDelayModeAnalog:
      return "Analog mode: increases BBD chorus depth, HF darkness and compander "
             "softness. 0.5 is classic Memory Man, 1.0 is heavy chorused wear.";
    case kVoLumDelayModeReverse:
      return "Reverse mode: softens the old edge-faded reverse slice toward a "
             "smooth sin^2 swell. Higher = more pad-like bloom.";
    default: return "Adds character to the delay tail (effect varies by mode).";
  }
}

} // namespace volum::line
