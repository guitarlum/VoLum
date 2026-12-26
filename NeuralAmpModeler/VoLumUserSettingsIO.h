#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

#include "VoLumAmpeteCatalog.h"
#include "VoLumMasterVolume.h"
#include "VoLumOutputMode.h"

#if __has_include(<nlohmann/json.hpp>)
  #include <nlohmann/json.hpp>
#elif __has_include(<json.hpp>)
  #include <json.hpp>
#else
  #error "nlohmann json header not found (expected iPlug Dependencies/Extras layout)"
#endif


namespace volum
{

// v5 stores independent Oktaverb knob snapshots per Halo / Shimmer / Bloom sub-mode.
// Slot 0 was originally "Dark" in 0.9.1 and became "Halo" (dual +-12 in feedback) in
// 0.9.2; the index stays stable so existing presets / settings keep loading.
// v6 adds per-main-amp POST live values (delay + reverb knob positions, modes, and
// active toggles) under each amps[<folderName>] entry. Legacy v<6 settings are
// restored to factory POST defaults per amp on first load so brand-new amps don't
// inherit stale tweaks from a single global POST scene.
//
// PRE/POST lock fields (`preLocked`, `postLocked`, `liveLockedPre`, `liveLockedPost`)
// were introduced in VoLum 1.0.1. They are purely additive optional keys: older
// readers ignore unknown fields, and the version reader (`VolumUserSettingsFromJson`)
// is forward-tolerant, so a settings file written by a newer build with `version > 6`
// is still loaded by this reader without triggering a destructive legacy migration.
// Bumping `kVoLumUserSettingsVersion` is therefore reserved for changes that
// fundamentally alter how existing keys are interpreted, NOT for additive fields.
inline constexpr int kVoLumUserSettingsVersion = 6;

// See VoLumAmpeteCatalog.h for delay/reverb mode constants and snapshot structs.

inline int RemapLegacyOktaverbSubModeToV4Settings(int oldSubMode)
{
  switch (oldSubMode)
  {
    case 2: return kVoLumOktaverbSubModeHalo; // old Oct+Sub -> slot 0 (now Halo)
    case 0:
    case 1:
    default: return kVoLumOktaverbSubModeShimmer; // old Oct / Oct+5th -> Shimmer
  }
}

struct VoLumEffectSettings
{
  bool reverbActive = false;
  int reverbMode = 0;
  // The 10 ms pre-delay defaults date from 1.2.1. Until then the reverb produced no
  // wet energy at all for the first 53 ms (Hall) or 172 ms (Plate), so the pre-delay
  // defaults were sitting inside a hole and had almost nothing to do. Now that the
  // wet signal starts where the pre-delay says it does, 20-30 ms is an audible gap
  // before the reverb arrives, which is a deliberate effect rather than a default.
  ReverbModeSnapshot reverbModes[kVoLumReverbModeCount] = {
    // Hall: the good Cathedral-ish recipe from iteration 2, exposed simply as Hall.
    ReverbModeSnapshot{0.20, 2.5, 5.0, 10.0, 0.0, /*subMode*/ 0},
    // Plate: restored dev/original plate behaviour and defaults.
    ReverbModeSnapshot{0.20, 2.5, 4.5, 10.0, 0.0, /*subMode*/ 0},
    // Oktaverb: high-quality pitch-reverb with Halo / Shimmer / Bloom voices.
    ReverbModeSnapshot{0.30, 6.0, 6.0, 10.0, 0.70, /*subMode*/ kVoLumOktaverbSubModeShimmer},
  };

  // Defaults are placeholders until final voicing values are chosen by ear.
  // Per-mode default knob snapshots. Halo wants a brighter tone than the old Dark
  // since the +12 voice carries the body; Shimmer / Bloom unchanged.
  OktaverbSubModeSnapshot oktaverbSubModes[3] = {
    // Halo (was Dark in 0.9.1): bright tone, moderate decay, midway intensity.
    OktaverbSubModeSnapshot{0.30, 5.5, 6.0, 10.0, 0.65},
    // Shimmer
    OktaverbSubModeSnapshot{0.30, 6.0, 6.0, 10.0, 0.70},
    // Bloom
    OktaverbSubModeSnapshot{0.30, 5.5, 5.5, 10.0, 0.75},
  };

  // Tremolo per-mode knob memory (live working copy; synced to/from each amp's
  // postTremoloModes). tremoloMode tracks the live selected mode so a mode
  // switch knows which snapshot to save before loading the new one.
  int tremoloMode = kVoLumTremoloModeOptical;
  TremoloModeSnapshot tremoloModes[kVoLumTremoloModeCount] = {
    TremoloModeSnapshot{3.0, 0.85, 0.0, 0.60, 800.0}, // Optical
    TremoloModeSnapshot{3.0, 0.85, 0.0, 0.60, 800.0}, // Bias
    TremoloModeSnapshot{3.0, 0.85, 0.0, 0.60, 800.0}, // Harmonic
  };

  // Chorus per-mode knob memory (live working copy; synced to/from each amp's
  // postChorusModes). chorusActive / chorusMode track the live power switch and
  // selected voice the same way delayActive / reverbActive do. Additive optional
  // JSON key; do not bump kVoLumUserSettingsVersion.
  bool chorusActive = false;
  int chorusMode = kVoLumChorusModeDefault;
  ChorusModeSnapshot chorusModes[kVoLumChorusModeCount] = {
    kVoLumChorusModeDefaults[0],
    kVoLumChorusModeDefaults[1],
    kVoLumChorusModeDefaults[2],
    kVoLumChorusModeDefaults[3],
  };

  bool delayActive = false;
  int delayMode = kVoLumDelayModeDigital;
  // Default snapshots per design guide.
  DelayModeSnapshot delayModes[kVoLumDelayModeCount] = {
    // Digital: clean, defaults flat tone, no age
    DelayModeSnapshot{320.0, 0.35, 0.28, 0.50, 0.00, false},
    // Analog (Memory Man): warmer, slightly more feedback, age=0.5 for chorus depth
    DelayModeSnapshot{320.0, 0.42, 0.32, 0.50, 0.50, false},
    // Reverse: restored dev core; Bloom defaults to 0 so the old edge fade remains the
    // baseline. Mix lowered from 0.40 to 0.32 alongside the reverse blend-law fix so a
    // fresh patch sits at the same level as Digital / Analog at the same Mix.
    DelayModeSnapshot{600.0, 0.30, 0.32, 0.50, 0.00, false},
  };
};

// kChorusActive restore mapping. Delay/reverb restore reads fx.delayActive /
// fx.reverbActive; chorus must do the same rather than assigning the live param
// to itself. Pack-settings import applies this after _VolumRestoreEffectSettings.
inline double VoLumEffectChorusActiveParam(const VoLumEffectSettings& fx)
{
  return fx.chorusActive ? 1.0 : 0.0;
}

namespace detail
{
struct JsonObjectEmitter
{
  nlohmann::json& obj;

  template <std::size_t N, typename T>
  bool Field(const char (&key)[N], const T& value)
  {
    obj[key] = value;
    return true;
  }

  template <std::size_t N, typename ElemFn>
  bool ObjectArray(const char (&key)[N], int count, ElemFn&& emitElem)
  {
    nlohmann::json arr = nlohmann::json::array();
    for (int i = 0; i < count; ++i)
    {
      nlohmann::json elem = nlohmann::json::object();
      JsonObjectEmitter sub{elem};
      if (!emitElem(i, sub))
        return false;
      arr.push_back(std::move(elem));
    }
    obj[key] = std::move(arr);
    return true;
  }
};
} // namespace detail

template <typename Emit>
inline bool VisitDualAmpFields(const VoLumAmpSettings& s, Emit& e)
{
  // 1.2.0: custom SUPPORT partner binding + its own cab/channel (additive; older
  // readers ignore). Lets a custom support amp's cab + gain stage round-trip
  // through presets, the dual-amp settings sidecar, and DAW scenes.
  return e.Field("dualAmpActive", s.dualAmpActive) && e.Field("dualAmpRoute", s.dualAmpRoute)
         && e.Field("mainAmpPan", s.mainAmpPan) && e.Field("supportAmp", s.supportAmpIdx)
         && e.Field("supportSpeaker", s.supportSpeakerIdx) && e.Field("supportChannel", s.supportChannelIdx)
         && e.Field("supportInput", s.supportInputLevel) && e.Field("supportGate", s.supportGateThreshold)
         && e.Field("supportBass", s.supportToneBass) && e.Field("supportMid", s.supportToneMid)
         && e.Field("supportTreble", s.supportToneTreble) && e.Field("supportOutput", s.supportOutputLevel)
         && e.Field("supportNoiseGate", s.supportNoiseGateActive) && e.Field("supportEq", s.supportEqActive)
         && e.Field("supportPan", s.supportAmpPan) && e.Field("supportPolarityInvert", s.supportPolarityInvert)
         && e.Field("supportCustomId", s.supportCustomId) && e.Field("supportCustomSlot", s.supportCustomSlot)
         && e.Field("supportCustomChannel", s.supportCustomChannel);
}

inline void WriteDualAmpUserSettings(nlohmann::json& a, const VoLumAmpSettings& s)
{
  detail::JsonObjectEmitter e{a};
  VisitDualAmpFields(s, e);
}

inline bool HasDualAmpUserSettings(const nlohmann::json& j)
{
  if (!j.contains("amps") || !j["amps"].is_object())
    return false;

  static constexpr const char* kDualKeys[] = {
    "dualAmpActive",    "dualAmpRoute",   "mainAmpPan",    "supportAmp",
    "supportSpeaker",   "supportChannel", "supportInput",  "supportGate",
    "supportBass",      "supportMid",     "supportTreble", "supportOutput",
    "supportNoiseGate", "supportEq",      "supportPan",    "supportPolarityInvert",
  };

  for (const auto& item : j["amps"].items())
  {
    if (!item.value().is_object())
      continue;
    for (const char* key : kDualKeys)
      if (item.value().contains(key))
        return true;
  }
  return false;
}

inline nlohmann::json VolumDualAmpUserSettingsToJson(const VoLumAmpSettings* ampSettings, int ampCount)
{
  nlohmann::json j;
  j["version"] = kVoLumUserSettingsVersion;

  nlohmann::json amps = nlohmann::json::object();
  for (int i = 0; i < ampCount; ++i)
  {
    nlohmann::json a;
    WriteDualAmpUserSettings(a, ampSettings[i]);
    amps[kAmps[i].folderName] = a;
  }
  j["amps"] = amps;
  return j;
}

inline nlohmann::json DelayModeSnapshotsToJson(const DelayModeSnapshot* modes, int modeCount)
{
  nlohmann::json out = nlohmann::json::array();
  for (int i = 0; i < modeCount; ++i)
  {
    out.push_back({
      {"time", modes[i].time},
      {"feedback", modes[i].feedback},
      {"mix", modes[i].mix},
      {"tone", modes[i].tone},
      {"age", modes[i].age},
      {"pingPong", modes[i].pingPong},
    });
  }
  return out;
}

inline nlohmann::json ReverbModeSnapshotsToJson(const ReverbModeSnapshot* modes, int modeCount)
{
  nlohmann::json out = nlohmann::json::array();
  for (int i = 0; i < modeCount; ++i)
  {
    out.push_back({
      {"mix", modes[i].mix},
      {"decay", modes[i].decay},
      {"tone", modes[i].tone},
      {"preDelay", modes[i].preDelay},
      {"shimmer", modes[i].shimmer},
      {"subMode", modes[i].subMode},
    });
  }
  return out;
}

inline nlohmann::json PitchModeSnapshotsToJson(const PitchModeSnapshot* modes, int modeCount)
{
  nlohmann::json out = nlohmann::json::array();
  for (int i = 0; i < modeCount; ++i)
  {
    out.push_back({
      {"mix", modes[i].mix},
      {"dry", modes[i].dry},
      {"level", modes[i].level},
      {"voicing", modes[i].voicing},
    });
  }
  return out;
}

inline nlohmann::json TremoloModeSnapshotsToJson(const TremoloModeSnapshot* modes, int modeCount)
{
  nlohmann::json out = nlohmann::json::array();
  for (int i = 0; i < modeCount; ++i)
  {
    out.push_back({
      {"rate", modes[i].rate},
      {"depth", modes[i].depth},
      {"shape", modes[i].shape},
      {"mix", modes[i].mix},
      {"crossover", modes[i].crossover},
    });
  }
  return out;
}

inline nlohmann::json ChorusModeSnapshotsToJson(const ChorusModeSnapshot* modes, int modeCount)
{
  nlohmann::json out = nlohmann::json::array();
  for (int i = 0; i < modeCount; ++i)
  {
    out.push_back({
      {"rate", modes[i].rate},
      {"depth", modes[i].depth},
      {"tone", modes[i].tone},
      {"width", modes[i].width},
      {"mix", modes[i].mix},
    });
  }
  return out;
}

inline nlohmann::json OktaverbSubModeSnapshotsToJson(const OktaverbSubModeSnapshot* subModes, int subModeCount)
{
  nlohmann::json out = nlohmann::json::array();
  for (int i = 0; i < subModeCount; ++i)
  {
    out.push_back({
      {"mix", subModes[i].mix},
      {"decay", subModes[i].decay},
      {"tone", subModes[i].tone},
      {"preDelay", subModes[i].preDelay},
      {"shimmer", subModes[i].shimmer},
    });
  }
  return out;
}

// Serialize just the PRE block of a VoLumAmpSettings (compressor + two PRE NAM
// pedals). Used for the standalone live-lock snapshot so we can persist the live
// PRE state independently of any per-amp slot when the user has PRE locked.
namespace detail
{
inline bool JsonGetClampedInt(const nlohmann::json& obj, const char* key, int& target, int minValue, int maxValue)
{
  if (!obj.contains(key) || !obj[key].is_number_integer())
    return false;
  const long long v = obj[key].get<long long>();
  if (v < minValue || v > maxValue)
    return false;
  target = static_cast<int>(v);
  return true;
}
inline bool JsonGetClampedDouble(const nlohmann::json& obj, const char* key, double& target, double minValue,
                                 double maxValue)
{
  if (!obj.contains(key) || !obj[key].is_number())
    return false;
  const double v = obj[key].get<double>();
  if (!std::isfinite(v) || v < minValue || v > maxValue)
    return false;
  target = v;
  return true;
}
inline bool JsonGetBool(const nlohmann::json& obj, const char* key, bool& target)
{
  if (!obj.contains(key) || !obj[key].is_boolean())
    return false;
  target = obj[key].get<bool>();
  return true;
}

// A present value outside the range is a corrupt setting: write the design
// default and raise healed. A missing key leaves the target alone.
inline bool JsonHealDouble(const nlohmann::json& obj, const char* key, double& target, double minValue, double maxValue,
                           double def, bool& healed)
{
  if (!obj.contains(key))
    return false;
  if (!obj[key].is_number())
  {
    target = def;
    healed = true;
    return true;
  }
  const double v = obj[key].get<double>();
  if (!std::isfinite(v) || v < minValue || v > maxValue)
  {
    target = def;
    healed = true;
    return true;
  }
  target = v;
  return true;
}
} // namespace detail

// Read a PRE block snapshot from JSON. A present out-of-range ratio, attack,
// or NAM mid frequency writes the design default and sets didHeal. Other
// missing or rejected fields leave `out`. Returns true when at least one
// recognized PRE key was present.
inline bool PreBlockFromJson(const nlohmann::json& o, VoLumAmpSettings& out, bool* didHeal = nullptr)
{
  const VoLumAmpSettings defaults;
  bool any = false;
  bool healed = false;
  any |= detail::JsonGetBool(o, "preCompActive", out.preCompActive);
  any |= detail::JsonGetClampedDouble(o, "preCompAmount", out.preCompAmount, 0.0, 10.0);
  any |= detail::JsonHealDouble(o, "preCompRatio", out.preCompRatio, 1.0, 20.0, defaults.preCompRatio, healed);
  any |= detail::JsonHealDouble(o, "preCompAttack", out.preCompAttack, 0.1, 30.0, defaults.preCompAttack, healed);
  any |= detail::JsonGetClampedDouble(o, "preCompRelease", out.preCompRelease, 20.0, 800.0);
  any |= detail::JsonGetClampedDouble(o, "preCompMix", out.preCompMix, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "preCompLevel", out.preCompLevel, -20.0, 20.0);
  any |= detail::JsonGetBool(o, "preNam1Active", out.preNam1Active);
  any |= detail::JsonGetClampedInt(o, "preNam1Capture", out.preNam1Capture, 0, 127);
  any |= detail::JsonGetClampedDouble(o, "preNam1Gain", out.preNam1Gain, -20.0, 20.0);
  any |= detail::JsonGetClampedDouble(o, "preNam1Bass", out.preNam1Bass, 0.0, 10.0);
  any |= detail::JsonGetClampedDouble(o, "preNam1Mid", out.preNam1Mid, 0.0, 10.0);
  any |=
    detail::JsonHealDouble(o, "preNam1MidFreq", out.preNam1MidFreq, 150.0, 2500.0, defaults.preNam1MidFreq, healed);
  any |= detail::JsonGetClampedDouble(o, "preNam1Treble", out.preNam1Treble, 0.0, 10.0);
  any |= detail::JsonGetClampedDouble(o, "preNam1Level", out.preNam1Level, -20.0, 20.0);
  any |= detail::JsonGetBool(o, "preNam2Active", out.preNam2Active);
  any |= detail::JsonGetClampedInt(o, "preNam2Capture", out.preNam2Capture, 0, 127);
  any |= detail::JsonGetClampedDouble(o, "preNam2Gain", out.preNam2Gain, -20.0, 20.0);
  any |= detail::JsonGetClampedDouble(o, "preNam2Bass", out.preNam2Bass, 0.0, 10.0);
  any |= detail::JsonGetClampedDouble(o, "preNam2Mid", out.preNam2Mid, 0.0, 10.0);
  any |= detail::JsonGetClampedDouble(o, "preNam2MidFreq", out.preNam2MidFreq, 150.0, 2500.0);
  any |= detail::JsonGetClampedDouble(o, "preNam2Treble", out.preNam2Treble, 0.0, 10.0);
  any |= detail::JsonGetClampedDouble(o, "preNam2Level", out.preNam2Level, -20.0, 20.0);
  any |= detail::JsonGetBool(o, "prePitchActive", out.prePitchActive);
  any |= detail::JsonGetClampedInt(o, "prePitchMode", out.prePitchMode, 0, 1);
  any |= detail::JsonGetClampedDouble(o, "prePitchSemitones", out.prePitchSemitones, -12.0, 7.0);
  any |= detail::JsonGetClampedDouble(o, "prePitchMix", out.prePitchMix, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "prePitchOctDown", out.prePitchOctDown, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "prePitchOctUp", out.prePitchOctUp, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "prePitchDry", out.prePitchDry, 0.0, 1.0);
  any |= detail::JsonGetClampedInt(o, "prePitchVoicing", out.prePitchVoicing, 0, 1);
  any |= detail::JsonGetClampedDouble(o, "prePitchLevel", out.prePitchLevel, -20.0, 20.0);
  any |=
    detail::JsonGetClampedInt(o, "prePitchTransChar", out.prePitchTransChar, 0, volum::kVoLumPitchCharacterCount - 1);
  if (o.contains("prePitchModes") && o["prePitchModes"].is_array())
  {
    const auto& modes = o["prePitchModes"];
    for (int i = 0; i < kVoLumPitchModeCount && i < static_cast<int>(modes.size()); ++i)
    {
      const auto& m = modes[i];
      auto& dst = out.prePitchModes[i];
      detail::JsonGetClampedDouble(m, "mix", dst.mix, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "dry", dst.dry, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "level", dst.level, -20.0, 20.0);
      detail::JsonGetClampedInt(m, "voicing", dst.voicing, 0, 1);
    }
    any = true;
  }
  if (didHeal && healed)
    *didHeal = true;
  return any;
}

inline bool PostBlockFromJson(const nlohmann::json& o, VoLumAmpSettings& out)
{
  const VoLumAmpSettings defaults;
  bool any = false;
  any |= detail::JsonGetBool(o, "postValid", out.postValid);
  any |= detail::JsonGetBool(o, "postDelayActive", out.postDelayActive);
  any |= detail::JsonGetClampedDouble(o, "postDelayTime", out.postDelayTime, 10.0, 2000.0);
  any |= detail::JsonGetClampedDouble(o, "postDelayFeedback", out.postDelayFeedback, 0.0, 0.99);
  any |= detail::JsonGetClampedDouble(o, "postDelayMix", out.postDelayMix, 0.0, 1.0);
  any |= detail::JsonGetClampedInt(o, "postDelayMode", out.postDelayMode, 0, kVoLumDelayModeCount - 1);
  any |= detail::JsonGetClampedDouble(o, "postDelayTone", out.postDelayTone, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postDelayAge", out.postDelayAge, 0.0, 1.0);
  any |= detail::JsonGetBool(o, "postDelayPingPong", out.postDelayPingPong);
  any |= detail::JsonGetBool(o, "postDelaySync", out.postDelaySync);
  any |= detail::JsonGetClampedInt(o, "postDelayDivision", out.postDelayDivision, 0, kVoLumTremoloDivisionCount - 1);
  any |= detail::JsonGetBool(o, "postReverbActive", out.postReverbActive);
  any |= detail::JsonGetClampedDouble(o, "postReverbMix", out.postReverbMix, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postReverbDecay", out.postReverbDecay, 0.1, 10.0);
  any |= detail::JsonGetClampedDouble(o, "postReverbTone", out.postReverbTone, 0.0, 10.0);
  any |= detail::JsonGetClampedDouble(o, "postReverbPreDelay", out.postReverbPreDelay, 0.0, 200.0);
  any |= detail::JsonGetClampedDouble(o, "postReverbShimmer", out.postReverbShimmer, 0.0, 1.0);
  any |= detail::JsonGetClampedInt(o, "postReverbMode", out.postReverbMode, 0, kVoLumReverbModeCount - 1);
  any |= detail::JsonGetClampedInt(o, "postReverbSubMode", out.postReverbSubMode, 0, 2);
  any |= detail::JsonGetBool(o, "postTremoloActive", out.postTremoloActive);
  any |= detail::JsonGetClampedInt(o, "postTremoloMode", out.postTremoloMode, 0, kVoLumTremoloModeCount - 1);
  any |= detail::JsonGetClampedDouble(o, "postTremoloRate", out.postTremoloRate, 0.1, 20.0);
  any |= detail::JsonGetClampedDouble(o, "postTremoloDepth", out.postTremoloDepth, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postTremoloShape", out.postTremoloShape, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postTremoloMix", out.postTremoloMix, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postTremoloCrossover", out.postTremoloCrossover, 200.0, 2000.0);
  any |= detail::JsonGetBool(o, "postTremoloSync", out.postTremoloSync);
  any |=
    detail::JsonGetClampedInt(o, "postTremoloDivision", out.postTremoloDivision, 0, kVoLumTremoloDivisionCount - 1);
  any |= detail::JsonGetBool(o, "postChorusActive", out.postChorusActive);
  any |= detail::JsonGetClampedInt(o, "postChorusMode", out.postChorusMode, 0, kVoLumChorusModeCount - 1);
  any |= detail::JsonGetClampedDouble(o, "postChorusRate", out.postChorusRate, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postChorusDepth", out.postChorusDepth, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postChorusTone", out.postChorusTone, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postChorusWidth", out.postChorusWidth, 0.0, 1.0);
  any |= detail::JsonGetClampedDouble(o, "postChorusMix", out.postChorusMix, 0.0, 1.0);
  if (o.contains("postChorusModes") && o["postChorusModes"].is_array())
  {
    const auto& modes = o["postChorusModes"];
    for (int i = 0; i < kVoLumChorusModeCount && i < static_cast<int>(modes.size()); ++i)
    {
      const auto& m = modes[i];
      auto& dst = out.postChorusModes[i];
      detail::JsonGetClampedDouble(m, "rate", dst.rate, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "depth", dst.depth, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "tone", dst.tone, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "width", dst.width, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "mix", dst.mix, 0.0, 1.0);
    }
    any = true;
  }
  if (o.contains("postDelayModes") && o["postDelayModes"].is_array())
  {
    const auto& modes = o["postDelayModes"];
    for (int i = 0; i < kVoLumDelayModeCount && i < static_cast<int>(modes.size()); ++i)
    {
      const auto& m = modes[i];
      auto& dst = out.postDelayModes[i];
      detail::JsonGetClampedDouble(m, "time", dst.time, 10.0, 2000.0);
      detail::JsonGetClampedDouble(m, "feedback", dst.feedback, 0.0, 0.99);
      detail::JsonGetClampedDouble(m, "mix", dst.mix, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "tone", dst.tone, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "age", dst.age, 0.0, 1.0);
      detail::JsonGetBool(m, "pingPong", dst.pingPong);
    }
    any = true;
  }
  if (o.contains("postReverbModes") && o["postReverbModes"].is_array())
  {
    const auto& modes = o["postReverbModes"];
    for (int i = 0; i < kVoLumReverbModeCount && i < static_cast<int>(modes.size()); ++i)
    {
      const auto& m = modes[i];
      auto& dst = out.postReverbModes[i];
      detail::JsonGetClampedDouble(m, "mix", dst.mix, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "decay", dst.decay, 0.1, 10.0);
      detail::JsonGetClampedDouble(m, "tone", dst.tone, 0.0, 10.0);
      detail::JsonGetClampedDouble(m, "preDelay", dst.preDelay, 0.0, 200.0);
      detail::JsonGetClampedDouble(m, "shimmer", dst.shimmer, 0.0, 1.0);
      detail::JsonGetClampedInt(m, "subMode", dst.subMode, 0, 2);
    }
    any = true;
  }
  if (o.contains("postOktaverbSubModes") && o["postOktaverbSubModes"].is_array())
  {
    const auto& subs = o["postOktaverbSubModes"];
    for (int i = 0; i < 3 && i < static_cast<int>(subs.size()); ++i)
    {
      const auto& m = subs[i];
      auto& dst = out.postOktaverbSubModes[i];
      detail::JsonGetClampedDouble(m, "mix", dst.mix, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "decay", dst.decay, 0.1, 10.0);
      detail::JsonGetClampedDouble(m, "tone", dst.tone, 0.0, 10.0);
      detail::JsonGetClampedDouble(m, "preDelay", dst.preDelay, 0.0, 200.0);
      detail::JsonGetClampedDouble(m, "shimmer", dst.shimmer, 0.0, 1.0);
    }
    any = true;
  }
  if (o.contains("postTremoloModes") && o["postTremoloModes"].is_array())
  {
    const auto& modes = o["postTremoloModes"];
    for (int i = 0; i < kVoLumTremoloModeCount && i < static_cast<int>(modes.size()); ++i)
    {
      const auto& m = modes[i];
      auto& dst = out.postTremoloModes[i];
      detail::JsonGetClampedDouble(m, "rate", dst.rate, 0.1, 20.0);
      detail::JsonGetClampedDouble(m, "depth", dst.depth, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "shape", dst.shape, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "mix", dst.mix, 0.0, 1.0);
      detail::JsonGetClampedDouble(m, "crossover", dst.crossover, 200.0, 2000.0);
    }
    any = true;
  }
  (void)defaults;
  return any;
}

template <typename Emit>
inline bool VisitPreFields(const VoLumAmpSettings& s, Emit& e)
{
  return e.Field("preCompActive", s.preCompActive) && e.Field("preCompAmount", s.preCompAmount)
         && e.Field("preCompRatio", s.preCompRatio) && e.Field("preCompAttack", s.preCompAttack)
         && e.Field("preCompRelease", s.preCompRelease) && e.Field("preCompMix", s.preCompMix)
         && e.Field("preCompLevel", s.preCompLevel) && e.Field("preNam1Active", s.preNam1Active)
         && e.Field("preNam1Capture", s.preNam1Capture) && e.Field("preNam1Gain", s.preNam1Gain)
         && e.Field("preNam1Bass", s.preNam1Bass) && e.Field("preNam1Mid", s.preNam1Mid)
         && e.Field("preNam1MidFreq", s.preNam1MidFreq) && e.Field("preNam1Treble", s.preNam1Treble)
         && e.Field("preNam1Level", s.preNam1Level) && e.Field("preNam2Active", s.preNam2Active)
         && e.Field("preNam2Capture", s.preNam2Capture) && e.Field("preNam2Gain", s.preNam2Gain)
         && e.Field("preNam2Bass", s.preNam2Bass) && e.Field("preNam2Mid", s.preNam2Mid)
         && e.Field("preNam2MidFreq", s.preNam2MidFreq) && e.Field("preNam2Treble", s.preNam2Treble)
         && e.Field("preNam2Level", s.preNam2Level) && e.Field("prePitchActive", s.prePitchActive)
         && e.Field("prePitchMode", s.prePitchMode) && e.Field("prePitchSemitones", s.prePitchSemitones)
         && e.Field("prePitchMix", s.prePitchMix) && e.Field("prePitchOctDown", s.prePitchOctDown)
         && e.Field("prePitchOctUp", s.prePitchOctUp) && e.Field("prePitchDry", s.prePitchDry)
         && e.Field("prePitchVoicing", s.prePitchVoicing) && e.Field("prePitchLevel", s.prePitchLevel)
         && e.Field("prePitchTransChar", s.prePitchTransChar)
         && e.ObjectArray("prePitchModes", kVoLumPitchModeCount, [&](int i, auto& sub) {
              return sub.Field("mix", s.prePitchModes[i].mix) && sub.Field("dry", s.prePitchModes[i].dry)
                     && sub.Field("level", s.prePitchModes[i].level)
                     && sub.Field("voicing", s.prePitchModes[i].voicing);
            });
}

inline nlohmann::json PreBlockToJson(const VoLumAmpSettings& s)
{
  nlohmann::json o = nlohmann::json::object();
  detail::JsonObjectEmitter e{o};
  VisitPreFields(s, e);
  return o;
}

template <typename Emit>
inline bool VisitPostFields(const VoLumAmpSettings& s, Emit& e)
{
  return e.Field("postValid", s.postValid) && e.Field("postDelayActive", s.postDelayActive)
         && e.Field("postDelayTime", s.postDelayTime) && e.Field("postDelayFeedback", s.postDelayFeedback)
         && e.Field("postDelayMix", s.postDelayMix) && e.Field("postDelayMode", s.postDelayMode)
         && e.Field("postDelayTone", s.postDelayTone) && e.Field("postDelayAge", s.postDelayAge)
         && e.Field("postDelayPingPong", s.postDelayPingPong) && e.Field("postDelaySync", s.postDelaySync)
         && e.Field("postDelayDivision", s.postDelayDivision) && e.Field("postReverbActive", s.postReverbActive)
         && e.Field("postReverbMix", s.postReverbMix) && e.Field("postReverbDecay", s.postReverbDecay)
         && e.Field("postReverbTone", s.postReverbTone) && e.Field("postReverbPreDelay", s.postReverbPreDelay)
         && e.Field("postReverbShimmer", s.postReverbShimmer) && e.Field("postReverbMode", s.postReverbMode)
         && e.Field("postReverbSubMode", s.postReverbSubMode) && e.Field("postTremoloActive", s.postTremoloActive)
         && e.Field("postTremoloMode", s.postTremoloMode) && e.Field("postTremoloRate", s.postTremoloRate)
         && e.Field("postTremoloDepth", s.postTremoloDepth) && e.Field("postTremoloShape", s.postTremoloShape)
         && e.Field("postTremoloMix", s.postTremoloMix) && e.Field("postTremoloCrossover", s.postTremoloCrossover)
         && e.Field("postTremoloSync", s.postTremoloSync) && e.Field("postTremoloDivision", s.postTremoloDivision)
         && e.Field("postChorusActive", s.postChorusActive) && e.Field("postChorusMode", s.postChorusMode)
         && e.Field("postChorusRate", s.postChorusRate) && e.Field("postChorusDepth", s.postChorusDepth)
         && e.Field("postChorusTone", s.postChorusTone) && e.Field("postChorusWidth", s.postChorusWidth)
         && e.Field("postChorusMix", s.postChorusMix)
         && e.ObjectArray(
           "postDelayModes", kVoLumDelayModeCount,
           [&](int i, auto& sub) {
             return sub.Field("time", s.postDelayModes[i].time) && sub.Field("feedback", s.postDelayModes[i].feedback)
                    && sub.Field("mix", s.postDelayModes[i].mix) && sub.Field("tone", s.postDelayModes[i].tone)
                    && sub.Field("age", s.postDelayModes[i].age) && sub.Field("pingPong", s.postDelayModes[i].pingPong);
           })
         && e.ObjectArray("postReverbModes", kVoLumReverbModeCount,
                          [&](int i, auto& sub) {
                            return sub.Field("mix", s.postReverbModes[i].mix)
                                   && sub.Field("decay", s.postReverbModes[i].decay)
                                   && sub.Field("tone", s.postReverbModes[i].tone)
                                   && sub.Field("preDelay", s.postReverbModes[i].preDelay)
                                   && sub.Field("shimmer", s.postReverbModes[i].shimmer)
                                   && sub.Field("subMode", s.postReverbModes[i].subMode);
                          })
         && e.ObjectArray("postOktaverbSubModes", 3,
                          [&](int i, auto& sub) {
                            return sub.Field("mix", s.postOktaverbSubModes[i].mix)
                                   && sub.Field("decay", s.postOktaverbSubModes[i].decay)
                                   && sub.Field("tone", s.postOktaverbSubModes[i].tone)
                                   && sub.Field("preDelay", s.postOktaverbSubModes[i].preDelay)
                                   && sub.Field("shimmer", s.postOktaverbSubModes[i].shimmer);
                          })
         && e.ObjectArray("postTremoloModes", kVoLumTremoloModeCount,
                          [&](int i, auto& sub) {
                            return sub.Field("rate", s.postTremoloModes[i].rate)
                                   && sub.Field("depth", s.postTremoloModes[i].depth)
                                   && sub.Field("shape", s.postTremoloModes[i].shape)
                                   && sub.Field("mix", s.postTremoloModes[i].mix)
                                   && sub.Field("crossover", s.postTremoloModes[i].crossover);
                          })
         && e.ObjectArray("postChorusModes", kVoLumChorusModeCount, [&](int i, auto& sub) {
              return sub.Field("rate", s.postChorusModes[i].rate) && sub.Field("depth", s.postChorusModes[i].depth)
                     && sub.Field("tone", s.postChorusModes[i].tone) && sub.Field("width", s.postChorusModes[i].width)
                     && sub.Field("mix", s.postChorusModes[i].mix);
            });
}

inline nlohmann::json PostBlockToJson(const VoLumAmpSettings& s)
{
  nlohmann::json o = nlohmann::json::object();
  detail::JsonObjectEmitter e{o};
  VisitPostFields(s, e);
  return o;
}

// Main-amp core block (cab/channel + tone + gates). Lives here with the other
// block writers/readers so the whole VoLumAmpSettings field list has a single
// source of truth; VoLumAmpSettingsJson.h composes these for presets/content.
template <typename Emit>
inline bool VisitAmpCoreFields(const VoLumAmpSettings& s, Emit& e)
{
  return e.Field("speaker", s.speakerIdx) && e.Field("channel", s.channelIdx) && e.Field("input", s.inputLevel)
         && e.Field("gate", s.gateThreshold) && e.Field("bass", s.toneBass) && e.Field("mid", s.toneMid)
         && e.Field("treble", s.toneTreble) && e.Field("output", s.outputLevel)
         && e.Field("noiseGate", s.noiseGateActive) && e.Field("eq", s.eqActive);
}

inline void WriteAmpCoreBlock(nlohmann::json& a, const VoLumAmpSettings& s)
{
  detail::JsonObjectEmitter e{a};
  VisitAmpCoreFields(s, e);
}

// Returns true if any field was clamped/reset (i.e. the source was malformed).
inline bool ReadAmpCoreBlock(const nlohmann::json& a, VoLumAmpSettings& s)
{
  const VoLumAmpSettings d;
  bool healed = false;
  auto i = [&](const char* k, int& t, int lo, int hi, int def) {
    if (!a.contains(k))
      return;
    if (!a[k].is_number_integer())
    {
      t = def;
      healed = true;
      return;
    }
    const long long v = a[k].get<long long>();
    if (v < lo || v > hi)
    {
      t = def;
      healed = true;
      return;
    }
    t = static_cast<int>(v);
  };
  auto dbl = [&](const char* k, double& t, double lo, double hi, double def) {
    if (!a.contains(k))
      return;
    if (!a[k].is_number())
    {
      t = def;
      healed = true;
      return;
    }
    const double v = a[k].get<double>();
    if (!std::isfinite(v) || v < lo || v > hi)
    {
      t = def;
      healed = true;
      return;
    }
    t = v;
  };
  auto b = [&](const char* k, bool& t, bool def) {
    if (!a.contains(k))
      return;
    if (!a[k].is_boolean())
    {
      t = def;
      healed = true;
      return;
    }
    t = a[k].get<bool>();
  };
  i("speaker", s.speakerIdx, 0, 127, d.speakerIdx);
  i("channel", s.channelIdx, 0, 127, d.channelIdx);
  dbl("input", s.inputLevel, -20.0, 20.0, d.inputLevel);
  dbl("gate", s.gateThreshold, -100.0, 0.0, d.gateThreshold);
  dbl("bass", s.toneBass, 0.0, 10.0, d.toneBass);
  dbl("mid", s.toneMid, 0.0, 10.0, d.toneMid);
  dbl("treble", s.toneTreble, 0.0, 10.0, d.toneTreble);
  dbl("output", s.outputLevel, -40.0, 10.0, d.outputLevel);
  b("noiseGate", s.noiseGateActive, d.noiseGateActive);
  b("eq", s.eqActive, d.eqActive);
  return healed;
}

// Inverse of WriteDualAmpUserSettings. A present value outside its range
// heals to the scene default. A missing key leaves `s` unchanged.
inline bool ReadDualAmpUserSettings(const nlohmann::json& a, VoLumAmpSettings& s, int ampCount)
{
  const VoLumAmpSettings d;
  bool healed = false;
  detail::JsonGetBool(a, "dualAmpActive", s.dualAmpActive);
  detail::JsonGetClampedInt(a, "dualAmpRoute", s.dualAmpRoute, 0, 2);
  detail::JsonGetClampedDouble(a, "mainAmpPan", s.mainAmpPan, -1.0, 1.0);
  detail::JsonGetClampedInt(a, "supportAmp", s.supportAmpIdx, -1, std::max(0, ampCount - 1));
  detail::JsonGetClampedInt(a, "supportSpeaker", s.supportSpeakerIdx, 0, 3);
  detail::JsonGetClampedInt(a, "supportChannel", s.supportChannelIdx, 0, 127);
  detail::JsonGetClampedDouble(a, "supportInput", s.supportInputLevel, -20.0, 20.0);
  detail::JsonGetClampedDouble(a, "supportGate", s.supportGateThreshold, -100.0, 0.0);
  detail::JsonGetClampedDouble(a, "supportBass", s.supportToneBass, 0.0, 10.0);
  detail::JsonGetClampedDouble(a, "supportMid", s.supportToneMid, 0.0, 10.0);
  detail::JsonGetClampedDouble(a, "supportTreble", s.supportToneTreble, 0.0, 10.0);
  detail::JsonHealDouble(a, "supportOutput", s.supportOutputLevel, -40.0, 10.0, d.supportOutputLevel, healed);
  detail::JsonGetBool(a, "supportNoiseGate", s.supportNoiseGateActive);
  detail::JsonGetBool(a, "supportEq", s.supportEqActive);
  detail::JsonGetClampedDouble(a, "supportPan", s.supportAmpPan, -1.0, 1.0);
  detail::JsonGetBool(a, "supportPolarityInvert", s.supportPolarityInvert);
  if (a.contains("supportCustomId") && a["supportCustomId"].is_string())
    s.supportCustomId = a["supportCustomId"].get<std::string>();
  detail::JsonGetClampedInt(a, "supportCustomSlot", s.supportCustomSlot, -2, 2);
  detail::JsonGetClampedInt(a, "supportCustomChannel", s.supportCustomChannel, 0, 8);
  return healed;
}

// Which preset each amp had selected, keyed by owner key ("factory:<idx>" or a
// custom amp id).
//
// Through 1.2.0 only the focused amp's id was stored, as a single string. Every
// other amp therefore came back reading "No Preset" on the next launch even though
// its selection was still sitting in its bank - and if the session happened to end
// on an amp with nothing recalled, the stored id was empty and no amp restored at
// all. The single key is still written next to this one, because 1.2.0 reads it.
//
// Ids only, never the recalled snapshot that the "(unsaved)" marker diffs against.
// That baseline is the preset's own stored content, which already lives in the
// content registry; a second copy here would be free to drift from the first.
// Readers rebuild it from the bank (see _VolumSyncPresetOwner).
//
// Additive, so no version bump - see the note on kVoLumUserSettingsVersion.
inline nlohmann::json VolumActivePresetIdsToJson(const std::unordered_map<std::string, std::string>& byOwner)
{
  nlohmann::json j = nlohmann::json::object();
  for (const auto& entry : byOwner)
    if (!entry.first.empty() && !entry.second.empty())
      j[entry.first] = entry.second;
  return j;
}

// Tolerant by construction: a missing key, a value of the wrong type, or an entry
// naming a preset that no longer exists all have to degrade to "this amp has no
// preset selected" rather than failing the settings load, which would cost the user
// every other setting in the file.
inline std::unordered_map<std::string, std::string> VolumActivePresetIdsFromJson(const nlohmann::json& j)
{
  std::unordered_map<std::string, std::string> byOwner;
  if (!j.is_object())
    return byOwner;
  for (auto it = j.begin(); it != j.end(); ++it)
  {
    if (!it.value().is_string())
      continue;
    const std::string presetId = it.value().get<std::string>();
    if (it.key().empty() || presetId.empty())
      continue;
    byOwner[it.key()] = presetId;
  }
  return byOwner;
}

// Plugin Lite toggles must not dump the whole machine file (that would move
// standalone PLAY/BUILD, midiCh, midiRecallCc, lastPlaySlot, and scenes). Read-merge-write only this key.
inline nlohmann::json MergeMachineBoolIntoSettings(nlohmann::json j, const char* key, bool value)
{
  if (!j.is_object())
    j = nlohmann::json::object();
  if (!j.contains("version"))
    j["version"] = kVoLumUserSettingsVersion;
  j[key] = value;
  return j;
}

inline nlohmann::json MergeLiteModeIntoSettings(nlohmann::json j, bool liteMode)
{
  return MergeMachineBoolIntoSettings(std::move(j), "liteMode", liteMode);
}

inline nlohmann::json MergeAnimatePlayArtIntoSettings(nlohmann::json j, bool animatePlayArt)
{
  return MergeMachineBoolIntoSettings(std::move(j), "animatePlayArt", animatePlayArt);
}

// Keys a plugin instance merges into the machine file on its own
// (_VolumSaveMachineBool, _VolumSaveCalibrationDefaults). The standalone's
// whole-file save carries them too, from values that are only as new as its own
// last load or write of each key.
inline constexpr const char* kMachineSharedKeys[] = {
  "liteMode", "animatePlayArt", "CalibrateInput", "InputCalibrationLevel", "buildTipSeen"};

inline nlohmann::json MachineSharedKeyValues(const nlohmann::json& doc)
{
  nlohmann::json out = nlohmann::json::object();
  if (!doc.is_object())
    return out;
  for (const char* key : kMachineSharedKeys)
    if (doc.contains(key))
      out[key] = doc[key];
  return out;
}

inline nlohmann::json MachineSharedKeyValues(bool liteMode, bool animatePlayArt, bool calibrateInput,
                                             double inputCalibrationLevel, bool buildTipSeen = false)
{
  return {{"liteMode", liteMode},
          {"animatePlayArt", animatePlayArt},
          {"CalibrateInput", calibrateInput},
          {"InputCalibrationLevel", inputCalibrationLevel},
          {"buildTipSeen", buildTipSeen}};
}

// `synced` holds each shared key as this process last loaded or wrote it. A
// shared key in `mine` that still equals that value was not changed here, so the
// value on disk wins: a plugin's newer Lite / Animate art / calibration survives a
// standalone save that only moved a knob. A key changed here is written.
inline void KeepOtherWritersMachineKeys(nlohmann::json& mine, const nlohmann::json& disk, const nlohmann::json& synced)
{
  if (!mine.is_object() || !disk.is_object())
    return;
  for (const char* key : kMachineSharedKeys)
  {
    if (!disk.contains(key) || !mine.contains(key))
      continue;
    const bool changedHere = !synced.is_object() || !synced.contains(key) || synced[key] != mine[key];
    if (!changedHere)
      mine[key] = disk[key];
  }
}

// Output mode (Raw / Normalized / Calibrated) is a plugin param. In a DAW the
// project owns it; the standalone has no project, so it keeps the choice under
// this optional key. A missing key (files from before 1.3.0) or a bad value reads
// as the default.
inline constexpr const char* kOutputModeMachineKey = "outputMode";

inline int OutputModeFromJson(const nlohmann::json& value)
{
  if (!value.is_object() || !value.contains(kOutputModeMachineKey) || !value[kOutputModeMachineKey].is_number_integer())
    return kOutputModeDefault;
  const long long mode = value[kOutputModeMachineKey].get<long long>();
  if (mode < 0 || mode >= kOutputModeCount)
    return kOutputModeDefault;
  return static_cast<int>(mode);
}

// A plugin keeps `fallback` (the param as the host project or a new insert has
// it): a standalone Raw choice must not move the next VST3 insert.
inline int OutputModeFromMachineSettings(bool standalone, const nlohmann::json& value, int fallback)
{
  return standalone ? OutputModeFromJson(value) : fallback;
}

// Master Volume (+6..-40 dB) and Master Mute are preset-independent global
// controls. Standalone persists them in volum-settings.json (additive keys, no
// version bump); plugin instances persist per-instance in the DAW chunk id tail
// and ignore the standalone machine file.
inline double MasterVolumeFromJson(const nlohmann::json& value, double fallback = kMasterVolumeDefaultDb)
{
  if (!value.is_object() || !value.contains(kMasterVolumeMachineKey) || !value[kMasterVolumeMachineKey].is_number())
    return fallback;
  const double db = value[kMasterVolumeMachineKey].get<double>();
  if (!std::isfinite(db) || db < kMasterVolumeMinDb || db > kMasterVolumeMaxDb)
    return fallback;
  return QuantizeMasterDb(db);
}

inline bool MasterMuteFromJson(const nlohmann::json& value, bool fallback = false)
{
  if (!value.is_object() || !value.contains(kMasterMuteMachineKey) || !value[kMasterMuteMachineKey].is_boolean())
    return fallback;
  return value[kMasterMuteMachineKey].get<bool>();
}

inline double MasterVolumeFromMachineSettings(bool standalone, const nlohmann::json& value, double fallback)
{
  return standalone ? MasterVolumeFromJson(value, fallback) : fallback;
}

inline bool MasterMuteFromMachineSettings(bool standalone, const nlohmann::json& value, bool fallback)
{
  return standalone ? MasterMuteFromJson(value, fallback) : fallback;
}

inline nlohmann::json VolumUserSettingsToJson(const VoLumAmpSettings* ampSettings, int ampCount, int lastAmpIdx,
                                              const VoLumEffectSettings* fx = nullptr, bool includeDualAmp = true,
                                              bool preLocked = false, bool postLocked = false,
                                              const VoLumAmpSettings* liveLockedPre = nullptr,
                                              const VoLumAmpSettings* liveLockedPost = nullptr, bool liteMode = false,
                                              bool calibrateInput = false, double inputCalibrationLevel = 12.0,
                                              bool animatePlayArt = true)
{
  nlohmann::json j;
  j["version"] = kVoLumUserSettingsVersion;
  j["lastAmpIdx"] = lastAmpIdx;
  j["preLocked"] = preLocked;
  j["postLocked"] = postLocked;
  // VoLum 1.2.0: machine-global A2 Lite mode (false = Full, default). Additive
  // optional key; older readers ignore it, so no version bump.
  j["liteMode"] = liteMode;
  // VoLum 1.3.0: machine-global "Animate art in PLAY" (default on). Additive, no bump.
  j["animatePlayArt"] = animatePlayArt;
  // Machine-global input-interface calibration defaults. These are existing
  // EParams and still round-trip in DAW project chunks; the JSON values only
  // seed new instances/startup, and a restored project remains authoritative.
  j["CalibrateInput"] = calibrateInput;
  j["InputCalibrationLevel"] = inputCalibrationLevel;
  // Live lock snapshots: persisted independently of per-amp slots so that
  // reopening the app with a lock still on restores the exact live PRE/POST
  // the user was hearing, without ever mutating any amp's stored scene.
  if (preLocked && liveLockedPre)
    j["liveLockedPre"] = PreBlockToJson(*liveLockedPre);
  if (postLocked && liveLockedPost)
    j["liveLockedPost"] = PostBlockToJson(*liveLockedPost);

  nlohmann::json amps = nlohmann::json::object();
  for (int i = 0; i < ampCount; ++i)
  {
    const auto& s = ampSettings[i];
    // Single source of truth: compose the same block writers the rest of the
    // settings/preset codec uses instead of re-listing every field inline. A
    // field added to a block writer (WriteAmpCoreBlock / PreBlockToJson /
    // PostBlockToJson / WriteDualAmpUserSettings) is now automatically persisted
    // per-amp; previously it had to be added here too or it was silently dropped.
    // Guarded by the exhaustive round-trip pin in test_volum_user_settings_io.cpp.
    nlohmann::json a;
    WriteAmpCoreBlock(a, s);
    // VoLum 1.2.0: per-amp + per-lane custom IR ids (opaque content-store ids;
    // empty == baked cab). Additive optional keys; older readers ignore them.
    a["activeIrId"] = s.activeIrId;
    a["supportActiveIrId"] = s.supportActiveIrId;
    a.update(PreBlockToJson(s));
    // POST per-amp live values (v6+). postValid distinguishes a real per-amp scene
    // from a legacy / never-saved slot; restore initializes postValid=false slots to
    // factory POST defaults instead of inheriting the previously selected amp.
    a.update(PostBlockToJson(s));
    if (includeDualAmp)
      WriteDualAmpUserSettings(a, s);

    amps[kAmps[i].folderName] = a;
  }
  j["amps"] = amps;

  if (fx)
  {
    nlohmann::json e;
    e["delayActive"] = fx->delayActive;
    e["delayMode"] = fx->delayMode;
    e["reverbActive"] = fx->reverbActive;
    e["reverbMode"] = fx->reverbMode;
    e["chorusActive"] = fx->chorusActive;
    e["delayModes"] = DelayModeSnapshotsToJson(fx->delayModes, kVoLumDelayModeCount);
    e["reverbModes"] = ReverbModeSnapshotsToJson(fx->reverbModes, kVoLumReverbModeCount);
    e["oktaverbSubModes"] = OktaverbSubModeSnapshotsToJson(fx->oktaverbSubModes, 3);
    e["tremoloMode"] = fx->tremoloMode;
    e["tremoloModes"] = TremoloModeSnapshotsToJson(fx->tremoloModes, kVoLumTremoloModeCount);
    e["chorusMode"] = fx->chorusMode;
    e["chorusModes"] = ChorusModeSnapshotsToJson(fx->chorusModes, kVoLumChorusModeCount);
    j["effects"] = e;
  }

  return j;
}

inline void VolumUserSettingsFromJson(const nlohmann::json& j, VoLumAmpSettings* ampSettings, int ampCount,
                                      int* lastAmpIdx, VoLumEffectSettings* fx = nullptr, bool* didHeal = nullptr,
                                      bool* preLocked = nullptr, bool* postLocked = nullptr,
                                      VoLumAmpSettings* liveLockedPre = nullptr,
                                      VoLumAmpSettings* liveLockedPost = nullptr, bool* haveLiveLockedPre = nullptr,
                                      bool* haveLiveLockedPost = nullptr, bool* liteMode = nullptr,
                                      bool* calibrateInput = nullptr, double* inputCalibrationLevel = nullptr,
                                      bool* animatePlayArt = nullptr)
{
  bool healed = false;
  auto loadInt = [&](const nlohmann::json& obj, const char* key, int& target, int minValue, int maxValue,
                     int defaultValue) {
    if (!obj.contains(key))
      return;
    const auto& field = obj[key];
    if (!field.is_number_integer())
    {
      target = defaultValue;
      healed = true;
      return;
    }
    const auto value = field.get<long long>();
    if (value < minValue || value > maxValue)
    {
      target = defaultValue;
      healed = true;
      return;
    }
    target = static_cast<int>(value);
  };
  auto loadDouble = [&](const nlohmann::json& obj, const char* key, double& target, double minValue, double maxValue,
                        double defaultValue) {
    if (!obj.contains(key))
      return;
    const auto& field = obj[key];
    if (!field.is_number())
    {
      target = defaultValue;
      healed = true;
      return;
    }
    const double value = field.get<double>();
    if (!std::isfinite(value) || value < minValue || value > maxValue)
    {
      target = defaultValue;
      healed = true;
      return;
    }
    target = value;
  };
  auto loadBool = [&](const nlohmann::json& obj, const char* key, bool& target, bool defaultValue) {
    if (!obj.contains(key))
      return;
    const auto& field = obj[key];
    if (!field.is_boolean())
    {
      target = defaultValue;
      healed = true;
      return;
    }
    target = field.get<bool>();
  };

  int settingsVersion = 1;
  if (j.contains("version") && j["version"].is_number_integer())
  {
    // Forward-tolerant: a settings file written by a newer build can contain
    // version > kVoLumUserSettingsVersion. Treat it as "current schema, ignore
    // unknown fields" rather than as a corrupt v1 file that needs migration.
    // This prevents A/B downgrades from blowing away the user's tweaks.
    const long long rawVersion = j["version"].get<long long>();
    if (rawVersion >= kVoLumUserSettingsVersion)
      settingsVersion = kVoLumUserSettingsVersion;
    else if (rawVersion >= 1)
      settingsVersion = static_cast<int>(rawVersion);
    else
    {
      settingsVersion = 1;
      healed = true;
    }
  }
  else if (j.contains("version"))
  {
    settingsVersion = 1;
    healed = true;
  }
  const bool resetLegacyPreCaptureSelections = settingsVersion < 3;

  if (lastAmpIdx && j.contains("lastAmpIdx"))
  {
    const int defaultLastAmpIdx = 0;
    loadInt(j, "lastAmpIdx", *lastAmpIdx, 0, ampCount - 1, defaultLastAmpIdx);
  }

  // PRE/POST lock flags: optional, no version gate (older files omit them, older
  // readers ignore them).
  if (preLocked)
  {
    *preLocked = false;
    loadBool(j, "preLocked", *preLocked, false);
  }
  if (postLocked)
  {
    *postLocked = false;
    loadBool(j, "postLocked", *postLocked, false);
  }

  // VoLum 1.2.0: machine-global A2 Lite mode. Optional, no version gate; default
  // Full (false) when the key is absent (older files / fresh installs).
  if (liteMode)
  {
    *liteMode = false;
    loadBool(j, "liteMode", *liteMode, false);
  }
  // VoLum 1.3.0: "Animate art in PLAY". Optional, no version gate; default on.
  if (animatePlayArt)
  {
    *animatePlayArt = true;
    loadBool(j, "animatePlayArt", *animatePlayArt, true);
  }

  // Additive global calibration defaults. Missing keys (pre-1.2.1 settings)
  // retain the long-standing defaults without requesting a settings migration.
  if (calibrateInput)
  {
    *calibrateInput = false;
    loadBool(j, "CalibrateInput", *calibrateInput, false);
  }
  if (inputCalibrationLevel)
  {
    *inputCalibrationLevel = 12.0;
    loadDouble(j, "InputCalibrationLevel", *inputCalibrationLevel, -60.0, 60.0, 12.0);
  }

  // Live lock snapshots: stored independently of per-amp slots so that the
  // exact PRE/POST live state at shutdown comes back at startup without ever
  // mutating any amp's stored scene. Optional; absent on older files.
  if (haveLiveLockedPre)
    *haveLiveLockedPre = false;
  if (haveLiveLockedPost)
    *haveLiveLockedPost = false;
  if (liveLockedPre && j.contains("liveLockedPre") && j["liveLockedPre"].is_object())
  {
    const bool any = PreBlockFromJson(j["liveLockedPre"], *liveLockedPre);
    if (haveLiveLockedPre)
      *haveLiveLockedPre = any;
  }
  if (liveLockedPost && j.contains("liveLockedPost") && j["liveLockedPost"].is_object())
  {
    const bool any = PostBlockFromJson(j["liveLockedPost"], *liveLockedPost);
    if (haveLiveLockedPost)
      *haveLiveLockedPost = any;
  }

  if (j.contains("amps") && j["amps"].is_object())
  {
    bool resetAmpSettings = false;
    for (int i = 0; i < ampCount; ++i)
    {
      const char* key = kAmps[i].folderName;
      if (!j["amps"].contains(key))
        continue;

      const auto& a = j["amps"][key];
      if (a.contains("channel") && a["channel"].is_number_integer() && a["channel"].get<long long>() < 0)
      {
        resetAmpSettings = true;
        break;
      }
    }

    if (resetAmpSettings)
    {
      for (int i = 0; i < ampCount; ++i)
        ampSettings[i] = VoLumAmpSettings{};
      healed = true;
    }
    else
    {
      for (int i = 0; i < ampCount; ++i)
      {
        const char* key = kAmps[i].folderName;
        if (!j["amps"].contains(key))
          continue;

        const auto& a = j["amps"][key];
        auto& s = ampSettings[i];
        const VoLumAmpSettings defaults;
        // Same block readers the writer composes, so a field added to a block
        // is loaded here without a second hand-written list.
        if (ReadAmpCoreBlock(a, s))
          healed = true;
        if (a.contains("activeIrId") && a["activeIrId"].is_string())
          s.activeIrId = a["activeIrId"].get<std::string>();
        if (a.contains("supportActiveIrId") && a["supportActiveIrId"].is_string())
          s.supportActiveIrId = a["supportActiveIrId"].get<std::string>();
        bool preHealed = false;
        PreBlockFromJson(a, s, &preHealed);
        if (preHealed)
          healed = true;
        if (resetLegacyPreCaptureSelections && a.contains("preNam1Capture")
            && s.preNam1Capture != defaults.preNam1Capture)
        {
          s.preNam1Capture = defaults.preNam1Capture;
          healed = true;
        }
        if (resetLegacyPreCaptureSelections && a.contains("preNam2Capture")
            && s.preNam2Capture != defaults.preNam2Capture)
        {
          s.preNam2Capture = defaults.preNam2Capture;
          healed = true;
        }
        if (ReadDualAmpUserSettings(a, s, ampCount))
          healed = true;
        PostBlockFromJson(a, s);
      }
    }
  }

  if (fx && j.contains("effects") && j["effects"].is_object())
  {
    const auto& e = j["effects"];
    const VoLumEffectSettings defaults;
    loadBool(e, "delayActive", fx->delayActive, defaults.delayActive);
    loadBool(e, "reverbActive", fx->reverbActive, defaults.reverbActive);
    loadBool(e, "chorusActive", fx->chorusActive, defaults.chorusActive);
    // Additive key: older files stored chorus on/off only on the per-amp scene.
    // Seed the global snapshot from the current amp so restore does not force
    // the switch off (and OnIdle then persist that over postChorusActive).
    if (!e.contains("chorusActive") && ampSettings && ampCount > 0)
    {
      int idx = 0;
      if (lastAmpIdx)
        idx = std::clamp(*lastAmpIdx, 0, ampCount - 1);
      fx->chorusActive = ampSettings[idx].postChorusActive;
    }

    // Settings v3 (effect-staging) introduces the smaller delay mode order
    //   {Digital, Analog, Reverse} (was {Tape, Digital, PingPong, Reverse}).
    const bool legacyDelayLayout = settingsVersion < 3;
    const bool legacyOktaverbSubModes = settingsVersion < 4;

    int rawDelayMode = defaults.delayMode;
    // Legacy settings may contain the old Reverse index (3), so allow that until we remap.
    loadInt(e, "delayMode", rawDelayMode, 0, legacyDelayLayout ? 3 : kVoLumDelayModeCount - 1, defaults.delayMode);
    int rawReverbMode = defaults.reverbMode;
    loadInt(e, "reverbMode", rawReverbMode, 0, kVoLumReverbModeCount - 1, defaults.reverbMode);

    DelayModeSnapshot rawDelayModes[kVoLumDelayModeCount];
    for (int i = 0; i < kVoLumDelayModeCount; ++i)
      rawDelayModes[i] = defaults.delayModes[i];

    DelayModeSnapshot legacyOldModes[4] = {
      defaults.delayModes[kVoLumDelayModeDigital], // old Tape slot, remapped below
      defaults.delayModes[kVoLumDelayModeDigital], // old Digital
      defaults.delayModes[kVoLumDelayModeDigital], // old PingPong
      defaults.delayModes[kVoLumDelayModeReverse], // old Reverse
    };

    if (e.contains("delayModes") && e["delayModes"].is_array())
    {
      const auto& modes = e["delayModes"];
      const int maxModes = legacyDelayLayout ? 4 : kVoLumDelayModeCount;
      for (int i = 0; i < maxModes && i < static_cast<int>(modes.size()); ++i)
      {
        const auto& mode = modes[i];
        DelayModeSnapshot& dst = legacyDelayLayout ? legacyOldModes[i] : rawDelayModes[i];
        const DelayModeSnapshot& def = legacyDelayLayout ? legacyOldModes[i] : defaults.delayModes[i];
        loadDouble(mode, "time", dst.time, 10.0, 2000.0, def.time);
        loadDouble(mode, "feedback", dst.feedback, 0.0, 0.99, def.feedback);
        loadDouble(mode, "mix", dst.mix, 0.0, 1.0, def.mix);
        loadDouble(mode, "tone", dst.tone, 0.0, 1.0, def.tone);
        loadDouble(mode, "age", dst.age, 0.0, 1.0, def.age);
        loadBool(mode, "pingPong", dst.pingPong, def.pingPong);
      }
    }
    else
    {
      // Legacy flat fields: pre-mode-snapshot schema. Fill Digital/Analog with these values;
      // Reverse keeps its staging default.
      DelayModeSnapshot legacy;
      loadDouble(e, "delayTime", legacy.time, 10.0, 2000.0, DelayModeSnapshot{}.time);
      loadDouble(e, "delayFeedback", legacy.feedback, 0.0, 0.99, DelayModeSnapshot{}.feedback);
      loadDouble(e, "delayMix", legacy.mix, 0.0, 1.0, DelayModeSnapshot{}.mix);
      for (int i = 0; i < kVoLumDelayModeReverse; ++i)
      {
        rawDelayModes[i].time = legacy.time;
        rawDelayModes[i].feedback = legacy.feedback;
        rawDelayModes[i].mix = legacy.mix;
      }
      for (int i = 0; i < 3; ++i)
        legacyOldModes[i] = legacy;
    }

    if (legacyDelayLayout)
    {
      // Old order: 0=Tape, 1=Digital, 2=PingPong, 3=Reverse.
      // New order: 0=Digital, 1=Analog, 2=Reverse. Old Tape is removed and falls back to
      // Digital; old PingPong folds into Digital with pingPong=true.
      auto carryLegacyCore = [](DelayModeSnapshot& dst, const DelayModeSnapshot& src) {
        dst.time = src.time;
        dst.feedback = src.feedback;
        dst.mix = src.mix;
      };

      const DelayModeSnapshot oldTape = legacyOldModes[0];
      const DelayModeSnapshot oldDigital = legacyOldModes[1];
      const DelayModeSnapshot oldPingPong = legacyOldModes[2];
      const DelayModeSnapshot oldReverse = legacyOldModes[3];

      DelayModeSnapshot newDigital = defaults.delayModes[kVoLumDelayModeDigital];
      DelayModeSnapshot newAnalog = defaults.delayModes[kVoLumDelayModeAnalog];
      DelayModeSnapshot newReverse = defaults.delayModes[kVoLumDelayModeReverse];
      carryLegacyCore(newDigital, oldDigital);
      carryLegacyCore(newReverse, oldReverse);

      if (rawDelayMode == 2)
      {
        carryLegacyCore(newDigital, oldPingPong);
        newDigital.pingPong = true;
      }
      else if (rawDelayMode == 0)
      {
        // Tape is not part of staging. Preserve the user's old Tape timing as Digital
        // only when Tape was the active mode; otherwise old Digital remains the source.
        carryLegacyCore(newDigital, oldTape);
      }

      fx->delayModes[kVoLumDelayModeDigital] = newDigital;
      fx->delayModes[kVoLumDelayModeAnalog] = newAnalog;
      fx->delayModes[kVoLumDelayModeReverse] = newReverse;

      switch (rawDelayMode)
      {
        case 0: fx->delayMode = kVoLumDelayModeDigital; break; // old Tape -> Digital
        case 1: fx->delayMode = kVoLumDelayModeDigital; break;
        case 2: fx->delayMode = kVoLumDelayModeDigital; break; // PingPong -> Digital + pingPong=true
        case 3: fx->delayMode = kVoLumDelayModeReverse; break;
        default: fx->delayMode = defaults.delayMode; break;
      }

      healed = true;
    }
    else
    {
      for (int i = 0; i < kVoLumDelayModeCount; ++i)
        fx->delayModes[i] = rawDelayModes[i];
      fx->delayMode = std::clamp(rawDelayMode, 0, kVoLumDelayModeCount - 1);
    }

    // Reverb mode snapshots
    if (e.contains("reverbModes") && e["reverbModes"].is_array())
    {
      const auto& modes = e["reverbModes"];
      const int avail = static_cast<int>(modes.size());
      for (int i = 0; i < kVoLumReverbModeCount; ++i)
      {
        if (i < avail)
        {
          const auto& mode = modes[i];
          loadDouble(mode, "mix", fx->reverbModes[i].mix, 0.0, 1.0, defaults.reverbModes[i].mix);
          loadDouble(mode, "decay", fx->reverbModes[i].decay, 0.1, 10.0, defaults.reverbModes[i].decay);
          loadDouble(mode, "tone", fx->reverbModes[i].tone, 0.0, 10.0, defaults.reverbModes[i].tone);
          loadDouble(mode, "preDelay", fx->reverbModes[i].preDelay, 0.0, 200.0, defaults.reverbModes[i].preDelay);
          loadDouble(mode, "shimmer", fx->reverbModes[i].shimmer, 0.0, 1.0, defaults.reverbModes[i].shimmer);
          loadInt(mode, "subMode", fx->reverbModes[i].subMode, 0, 2, defaults.reverbModes[i].subMode);
          if (legacyOktaverbSubModes && i == kVoLumReverbModeOktaverb)
          {
            fx->reverbModes[i].subMode = RemapLegacyOktaverbSubModeToV4Settings(fx->reverbModes[i].subMode);
            healed = true;
          }
        }
        else
        {
          fx->reverbModes[i] = defaults.reverbModes[i];
        }
      }
    }
    else
    {
      ReverbModeSnapshot legacy;
      loadDouble(e, "reverbMix", legacy.mix, 0.0, 1.0, ReverbModeSnapshot{}.mix);
      loadDouble(e, "reverbDecay", legacy.decay, 0.1, 10.0, ReverbModeSnapshot{}.decay);
      loadDouble(e, "reverbTone", legacy.tone, 0.0, 10.0, ReverbModeSnapshot{}.tone);
      loadDouble(e, "reverbPreDelay", legacy.preDelay, 0.0, 80.0, ReverbModeSnapshot{}.preDelay);
      loadDouble(e, "reverbShimmer", legacy.shimmer, 0.0, 1.0, ReverbModeSnapshot{}.shimmer);
      for (int i = 0; i < kVoLumReverbModeCount; ++i)
        fx->reverbModes[i] = legacy;
    }

    bool loadedOktaverbSubModes = false;
    if (e.contains("oktaverbSubModes") && e["oktaverbSubModes"].is_array())
    {
      const auto& modes = e["oktaverbSubModes"];
      const int avail = static_cast<int>(modes.size());
      for (int i = 0; i < 3; ++i)
      {
        if (i < avail)
        {
          const auto& mode = modes[i];
          loadDouble(mode, "mix", fx->oktaverbSubModes[i].mix, 0.0, 1.0, defaults.oktaverbSubModes[i].mix);
          loadDouble(mode, "decay", fx->oktaverbSubModes[i].decay, 0.1, 10.0, defaults.oktaverbSubModes[i].decay);
          loadDouble(mode, "tone", fx->oktaverbSubModes[i].tone, 0.0, 10.0, defaults.oktaverbSubModes[i].tone);
          loadDouble(
            mode, "preDelay", fx->oktaverbSubModes[i].preDelay, 0.0, 200.0, defaults.oktaverbSubModes[i].preDelay);
          loadDouble(mode, "shimmer", fx->oktaverbSubModes[i].shimmer, 0.0, 1.0, defaults.oktaverbSubModes[i].shimmer);
        }
        else
        {
          fx->oktaverbSubModes[i] = defaults.oktaverbSubModes[i];
        }
      }
      loadedOktaverbSubModes = true;
    }

    if (!loadedOktaverbSubModes)
    {
      const auto& okt = fx->reverbModes[kVoLumReverbModeOktaverb];
      for (auto& sub : fx->oktaverbSubModes)
      {
        sub.mix = okt.mix;
        sub.decay = okt.decay;
        sub.tone = okt.tone;
        sub.preDelay = okt.preDelay;
        sub.shimmer = okt.shimmer;
      }
    }

    fx->reverbMode = std::clamp(rawReverbMode, 0, kVoLumReverbModeCount - 1);

    if (e.contains("tremoloModes") && e["tremoloModes"].is_array())
    {
      const auto& modes = e["tremoloModes"];
      const int avail = static_cast<int>(modes.size());
      for (int i = 0; i < kVoLumTremoloModeCount; ++i)
      {
        if (i < avail)
        {
          const auto& mode = modes[i];
          loadDouble(mode, "rate", fx->tremoloModes[i].rate, 0.1, 20.0, defaults.tremoloModes[i].rate);
          loadDouble(mode, "depth", fx->tremoloModes[i].depth, 0.0, 1.0, defaults.tremoloModes[i].depth);
          loadDouble(mode, "shape", fx->tremoloModes[i].shape, 0.0, 1.0, defaults.tremoloModes[i].shape);
          loadDouble(mode, "mix", fx->tremoloModes[i].mix, 0.0, 1.0, defaults.tremoloModes[i].mix);
          loadDouble(
            mode, "crossover", fx->tremoloModes[i].crossover, 200.0, 2000.0, defaults.tremoloModes[i].crossover);
        }
        else
        {
          fx->tremoloModes[i] = defaults.tremoloModes[i];
        }
      }
    }
    int rawTremoloMode = defaults.tremoloMode;
    loadInt(e, "tremoloMode", rawTremoloMode, 0, kVoLumTremoloModeCount - 1, defaults.tremoloMode);
    fx->tremoloMode = std::clamp(rawTremoloMode, 0, kVoLumTremoloModeCount - 1);

    if (e.contains("chorusModes") && e["chorusModes"].is_array())
    {
      const auto& modes = e["chorusModes"];
      const int avail = static_cast<int>(modes.size());
      for (int i = 0; i < kVoLumChorusModeCount; ++i)
      {
        if (i < avail)
        {
          const auto& mode = modes[i];
          loadDouble(mode, "rate", fx->chorusModes[i].rate, 0.0, 1.0, defaults.chorusModes[i].rate);
          loadDouble(mode, "depth", fx->chorusModes[i].depth, 0.0, 1.0, defaults.chorusModes[i].depth);
          loadDouble(mode, "tone", fx->chorusModes[i].tone, 0.0, 1.0, defaults.chorusModes[i].tone);
          loadDouble(mode, "width", fx->chorusModes[i].width, 0.0, 1.0, defaults.chorusModes[i].width);
          loadDouble(mode, "mix", fx->chorusModes[i].mix, 0.0, 1.0, defaults.chorusModes[i].mix);
        }
        else
        {
          fx->chorusModes[i] = defaults.chorusModes[i];
        }
      }
    }
    int rawChorusMode = defaults.chorusMode;
    loadInt(e, "chorusMode", rawChorusMode, 0, kVoLumChorusModeCount - 1, defaults.chorusMode);
    fx->chorusMode = std::clamp(rawChorusMode, 0, kVoLumChorusModeCount - 1);
  }

  if (didHeal)
    *didHeal = healed;
}

} // namespace volum
