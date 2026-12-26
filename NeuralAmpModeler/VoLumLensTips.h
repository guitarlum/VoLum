#pragma once

// What the settings in BUILD's open section say when the pointer rests on them.
// Only settings whose name does not already tell the story have an entry.

#include "VoLumParams.h"

namespace volum::line
{

inline const char* LensTip(int param)
{
  switch (param)
  {
    case kDelayTime:
      return "Delay time in ms. With TEMPO SYNC on it becomes a musical DIVISION locked to the song tempo.";

    case kTremoloRate:
      return "Tremolo speed in Hz. With TEMPO SYNC on it becomes a musical DIVISION locked to the song tempo.";
    case kTremoloDepth: return "How far the volume dips each cycle. 100% = full silence at the trough.";
    case kTremoloShape: return "Morphs the LFO from a smooth sine (0%) toward a hard square-wave chop (100%).";
    case kTremoloMix: return "Blend between dry and the tremolo'd signal. 100% = fully modulated.";
    case kTremoloCrossover:
      return "HARMONIC mode only: the split frequency where the low and high bands pulse out of phase.";
    case kTremoloMode:
      return "OPTICAL = asymmetric photocell throb (sag down, snap up) | BIAS = smooth symmetric "
             "sine | HARMONIC = phasey out-of-phase band split (adds the X-OVER knob).";

    case kChorusRate:
      return "LFO speed. Each voice has its own range: CLASSIC 0.1-10 Hz, WARPED 0.2-6, CLEAR "
             "0.1-2, ENSEMBLE 0.15-3.";
    case kChorusDepth:
      return "Detune in cents, the same strength at any RATE (CLASSIC: the Juno delay sweep, "
             "0-6 ms). High values go seasick; at the slowest rates the deepest settings are capped.";
    case kChorusTone:
      return "Low-pass on the wet voice only (3-12 kHz). Counter-clockwise darkens the chorus "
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
             "pick INSTANT (mono) or POLY (chords) below.";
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

    case kMainAmpPan: return "Pan the MAIN amp lane.";
    case kSupportAmpPan: return "Pan the SUPPORT amp lane.";
    default: return "";
  }
}

} // namespace volum::line
