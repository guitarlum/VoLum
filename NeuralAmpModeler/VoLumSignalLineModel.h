#pragma once

// BUILD's signal line as data: one line runs from IN to OUT through eight pedals and the
// amp, all of them on screen at all times. This header names the sections and says which
// settings, switches and modes each has and what state its picture shows. No IGraphics,
// no plugin.

#include "VoLumAmpeteCatalog.h"
#include "VoLumParams.h"
#include "VoLumTriptychState.h"
#include "VoLumUiGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace volum::line
{

using geom::Box;
using geom::Lerp;

// Apple's headers declare a function named Delay, so code outside this namespace has to
// write Section::Delay.
enum Section : int
{
  Pitch,
  Comp,
  Nam1,
  Nam2,
  Amp,
  Chorus,
  Delay,
  Reverb,
  Trem,
  kSectionCount
};

inline constexpr float kBandT = 322.f;
inline constexpr float kBandB = 600.f;
inline constexpr float kLineL = 34.f;
inline constexpr float kLineR = 796.f;
inline constexpr float kStatusT = 584.f;
inline constexpr float kStatusB = 599.f;

inline Section SectionForFocus(EVoLumEffectFocus focus)
{
  switch (focus)
  {
    case EVoLumEffectFocus::PITCH: return Pitch;
    case EVoLumEffectFocus::COMP: return Comp;
    case EVoLumEffectFocus::PRE_NAM1: return Nam1;
    case EVoLumEffectFocus::PRE_NAM2: return Nam2;
    case EVoLumEffectFocus::AMP: return Amp;
    case EVoLumEffectFocus::CHORUS: return Chorus;
    case EVoLumEffectFocus::DELAY: return Delay;
    case EVoLumEffectFocus::REVERB: return Reverb;
    case EVoLumEffectFocus::TREMOLO: return Trem;
  }
  return Amp;
}

inline EVoLumEffectFocus FocusForSection(Section section)
{
  switch (section)
  {
    case Pitch: return EVoLumEffectFocus::PITCH;
    case Comp: return EVoLumEffectFocus::COMP;
    case Nam1: return EVoLumEffectFocus::PRE_NAM1;
    case Nam2: return EVoLumEffectFocus::PRE_NAM2;
    case Chorus: return EVoLumEffectFocus::CHORUS;
    case Delay: return EVoLumEffectFocus::DELAY;
    case Reverb: return EVoLumEffectFocus::REVERB;
    case Trem: return EVoLumEffectFocus::TREMOLO;
    case Amp:
    case kSectionCount: break;
  }
  return EVoLumEffectFocus::AMP;
}

inline constexpr bool IsNam(Section s)
{
  return s == Nam1 || s == Nam2;
}

// --- What each section can change --------------------------------------------

struct Setting
{
  const char* label;
  int param;
  const char* suffix;
};

enum PitchIdx : int
{
  kPitchSemi,
  kPitchMix,
  kPitchDown,
  kPitchUp,
  kPitchDry,
  kPitchLevel
};
enum CompIdx : int
{
  kCompInput,
  kCompAttack,
  kCompRelease,
  kCompOutput
};
enum NamIdx : int
{
  kNamGain,
  kNamBass,
  kNamMid,
  kNamMidHz,
  kNamTreble,
  kNamLevel
};
enum ChorusIdx : int
{
  kChoRate,
  kChoDepth,
  kChoTone,
  kChoWidth,
  kChoMix
};
enum DelayIdx : int
{
  kDlyTime,
  kDlyFeedback,
  kDlyMix,
  kDlyTone,
  kDlyAge,
  kDlyDivision
};
enum ReverbIdx : int
{
  kRevMix,
  kRevDecay,
  kRevTone,
  kRevPreDelay,
  kRevIntensity
};
enum TremIdx : int
{
  kTrmRate,
  kTrmDepth,
  kTrmShape,
  kTrmMix,
  kTrmCrossover,
  kTrmDivision
};
enum AmpIdx : int
{
  kAmpInput,
  kAmpGate,
  kAmpBass,
  kAmpMid,
  kAmpTreble,
  kAmpOutput,
  kAmpPan
};

inline constexpr Setting kPitchTable[] = {
  {"SEMI", kPrePitchSemitones, "st"}, {"MIX", kPrePitchMix, "%"}, {"OCT DN", kPrePitchOctDown, "%"},
  {"OCT UP", kPrePitchOctUp, "%"},    {"DRY", kPrePitchDry, "%"}, {"LEVEL", kPrePitchLevel, "dB"},
};
inline constexpr Setting kCompTable[] = {
  {"INPUT", kPreCompAmount, ""},
  {"ATTACK", kPreCompAttack, "ms"},
  {"RELEASE", kPreCompRelease, "ms"},
  {"OUTPUT", kPreCompLevel, "dB"},
};
inline constexpr Setting kNam1Table[] = {
  {"GAIN", kPreNam1Gain, "dB"},      {"BASS", kPreNam1Bass, ""},     {"MID", kPreNam1Mid, ""},
  {"MID Hz", kPreNam1MidFreq, "Hz"}, {"TREBLE", kPreNam1Treble, ""}, {"LEVEL", kPreNam1Level, "dB"},
};
inline constexpr Setting kNam2Table[] = {
  {"GAIN", kPreNam2Gain, "dB"},      {"BASS", kPreNam2Bass, ""},     {"MID", kPreNam2Mid, ""},
  {"MID Hz", kPreNam2MidFreq, "Hz"}, {"TREBLE", kPreNam2Treble, ""}, {"LEVEL", kPreNam2Level, "dB"},
};
inline constexpr Setting kChorusTable[] = {
  {"RATE", kChorusRate, "%"},   {"DEPTH", kChorusDepth, "%"}, {"TONE", kChorusTone, "%"},
  {"WIDTH", kChorusWidth, "%"}, {"MIX", kChorusMix, "%"},
};
inline constexpr Setting kDelayTable[] = {
  {"TIME", kDelayTime, "ms"}, {"FEEDBACK", kDelayFeedback, "%"}, {"MIX", kDelayMix, "%"}, {"TONE", kDelayTone, ""},
  {"AGE", kDelayAge, ""},     {"DIVISION", kDelayDivision, ""},
};
inline constexpr Setting kReverbTable[] = {
  {"MIX", kReverbMix, "%"},           {"DECAY", kReverbDecay, "s"},       {"TONE", kReverbTone, ""},
  {"PRE-DLY", kReverbPreDelay, "ms"}, {"INTENSITY", kReverbShimmer, "%"},
};
inline constexpr Setting kTremTable[] = {
  {"RATE", kTremoloRate, "Hz"}, {"DEPTH", kTremoloDepth, "%"},       {"SHAPE", kTremoloShape, "%"},
  {"MIX", kTremoloMix, "%"},    {"X-OVER", kTremoloCrossover, "Hz"}, {"DIVISION", kTremoloDivision, ""},
};
inline constexpr Setting kMainAmpTable[] = {
  {"INPUT", kInputLevel, "dB"}, {"GATE", kNoiseGateThreshold, "dB"}, {"BASS", kToneBass, ""},  {"MID", kToneMid, ""},
  {"TREBLE", kToneTreble, ""},  {"OUTPUT", kOutputLevel, "dB"},      {"PAN", kMainAmpPan, ""},
};
inline constexpr Setting kSupportAmpTable[] = {
  {"INPUT", kSupportInputLevel, "dB"}, {"GATE", kSupportNoiseGateThreshold, "dB"},
  {"BASS", kSupportToneBass, ""},      {"MID", kSupportToneMid, ""},
  {"TREBLE", kSupportToneTreble, ""},  {"OUTPUT", kSupportOutputLevel, "dB"},
  {"PAN", kSupportAmpPan, ""},
};

struct ParamTable
{
  const Setting* rows = nullptr;
  int count = 0;
  const Setting& operator[](int i) const { return rows[i]; }
};

template <std::size_t N>
constexpr ParamTable MakeTable(const Setting (&rows)[N])
{
  return {rows, static_cast<int>(N)};
}

inline ParamTable TableFor(Section section, bool supportLane = false)
{
  switch (section)
  {
    case Pitch: return MakeTable(kPitchTable);
    case Comp: return MakeTable(kCompTable);
    case Nam1: return MakeTable(kNam1Table);
    case Nam2: return MakeTable(kNam2Table);
    case Chorus: return MakeTable(kChorusTable);
    case Delay: return MakeTable(kDelayTable);
    case Reverb: return MakeTable(kReverbTable);
    case Trem: return MakeTable(kTremTable);
    case Amp:
    case kSectionCount: break;
  }
  return supportLane ? MakeTable(kSupportAmpTable) : MakeTable(kMainAmpTable);
}

// The section a setting belongs to, for either amp; kSectionCount when it is none of ours.
inline Section SectionOfParam(int param)
{
  for (int s = 0; s < kSectionCount; ++s)
    for (const bool support : {false, true})
    {
      const ParamTable table = TableFor(static_cast<Section>(s), support);
      for (int i = 0; i < table.count; ++i)
        if (table[i].param == param)
          return static_cast<Section>(s);
    }
  return kSectionCount;
}

struct SectionParams
{
  int active;
  int mode; // -1 when the effect has only one
};

inline SectionParams SwitchesFor(Section section)
{
  switch (section)
  {
    case Pitch: return {kPrePitchActive, kPrePitchMode};
    case Comp: return {kPreCompActive, -1};
    case Nam1: return {kPreNam1Active, -1};
    case Nam2: return {kPreNam2Active, -1};
    case Chorus: return {kChorusActive, kChorusMode};
    case Delay: return {kDelayActive, kDelayMode};
    case Reverb: return {kReverbActive, kReverbMode};
    case Trem: return {kTremoloActive, kTremoloMode};
    case Amp:
    case kSectionCount: break;
  }
  return {-1, -1};
}

inline const char* Title(Section section)
{
  static constexpr const char* kTitles[kSectionCount] = {
    "PITCH", "COMP", "NAM 1", "NAM 2", "AMP", "CHORUS", "DELAY", "REVERB", "TREMOLO"};
  return kTitles[section];
}

inline std::vector<const char*> ModeNames(Section section)
{
  switch (section)
  {
    case Pitch: return {"TRANSPOSE", "OCTAVER"};
    case Chorus: return {"CLASSIC", "WARPED", "CLEAR", "ENSEMBLE"};
    case Delay: return {"DIGITAL", "ANALOG", "REVERSE"};
    case Reverb: return {"HALL", "PLATE", "OKTAVERB"};
    case Trem: return {"OPTICAL", "BIAS", "HARMONIC"};
    default: return {};
  }
}

// The one knob whose meaning, and so its name, follows the delay mode.
inline const char* DelayAgeLabel(int mode)
{
  switch (mode)
  {
    case kVoLumDelayModeDigital: return "GRIT";
    case kVoLumDelayModeAnalog: return "WEAR";
    case kVoLumDelayModeReverse: return "BLOOM";
    default: return "AGE";
  }
}

// --- Tempo divisions -----------------------------------------------------------
// The parameter's own order is by note name. A drag needs them by length, so pulling
// to the right always means a longer note.

inline constexpr int kDivisionCount = 8;
inline constexpr const char* kDivisionNames[kDivisionCount] = {
  "1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"};
inline constexpr int kDivisionByLength[kDivisionCount] = {7, 6, 4, 3, 5, 1, 2, 0};

inline int DivisionRank(int division)
{
  for (int i = 0; i < kDivisionCount; ++i)
    if (kDivisionByLength[i] == division)
      return i;
  return 0;
}

inline float DivisionToDrag(int division)
{
  return static_cast<float>(DivisionRank(division)) / static_cast<float>(kDivisionCount - 1);
}

inline int DragToDivision(float drag)
{
  const int rank = static_cast<int>(std::lround(std::clamp(drag, 0.f, 1.f) * static_cast<float>(kDivisionCount - 1)));
  return kDivisionByLength[rank];
}

// --- State of one effect, as the pictures see it ---------------------------------

struct EffectState
{
  bool on = false;
  bool empty = false; // NAM slot without a capture
  bool missing = false; // NAM slot whose file could not be loaded
  bool sync = false;
  bool pingPong = false;
  int mode = 0;
  int capture = 0; // NAM slots only: which pedal
  // Normalized 0..1 in the order of TableFor(section). A tempo division is stored as its
  // drag position (DivisionToDrag).
  std::array<float, 8> n{};

  bool operator==(const EffectState& o) const
  {
    return on == o.on && empty == o.empty && missing == o.missing && sync == o.sync && pingPong == o.pingPong
           && mode == o.mode && capture == o.capture && n == o.n;
  }
  bool operator!=(const EffectState& o) const { return !(*this == o); }
};

} // namespace volum::line
