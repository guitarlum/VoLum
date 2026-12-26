#pragma once

// Full VoLumAmpSettings <-> JSON codec.
//
// volum-settings.json has its own (heavily tested) per-amp serializer inside
// VoLumUserSettingsIO.h that is intentionally left untouched. This header gives
// a reusable codec for the 1.2.0 content store: preset snapshots and isolated
// per-custom-amp scenes both need to round-trip a *complete* VoLumAmpSettings
// (core tone + PRE + dual-amp + POST + the new id-based custom-content refs).
//
// It composes the existing PRE/POST/dual helpers from VoLumUserSettingsIO.h and
// only adds the small main-amp core block + the two id strings, so the field
// list stays in lock-step with the rest of the settings code.

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

#include "VoLumCustomModel.h"
#include "VoLumUserSettingsIO.h"

#if __has_include(<nlohmann/json.hpp>)
  #include <nlohmann/json.hpp>
#elif __has_include(<json.hpp>)
  #include <json.hpp>
#else
  #error "nlohmann json header not found (expected iPlug Dependencies/Extras layout)"
#endif

namespace volum
{

// WriteAmpCoreBlock / ReadAmpCoreBlock now live in VoLumUserSettingsIO.h next to
// the other block writers/readers (single source of truth for the field list);
// they are visible here via that include.

inline void ReadDualAmpBlock(const nlohmann::json& a, VoLumAmpSettings& s)
{
  const VoLumAmpSettings d;
  detail::JsonGetBool(a, "dualAmpActive", s.dualAmpActive);
  detail::JsonGetClampedInt(a, "dualAmpRoute", s.dualAmpRoute, 0, 2);
  detail::JsonGetClampedDouble(a, "mainAmpPan", s.mainAmpPan, -1.0, 1.0);
  detail::JsonGetClampedInt(a, "supportAmp", s.supportAmpIdx, -1, kAmpCount - 1);
  detail::JsonGetClampedInt(a, "supportSpeaker", s.supportSpeakerIdx, 0, 3);
  detail::JsonGetClampedInt(a, "supportChannel", s.supportChannelIdx, 0, 127);
  detail::JsonGetClampedDouble(a, "supportInput", s.supportInputLevel, -20.0, 20.0);
  detail::JsonGetClampedDouble(a, "supportGate", s.supportGateThreshold, -100.0, 0.0);
  detail::JsonGetClampedDouble(a, "supportBass", s.supportToneBass, 0.0, 10.0);
  detail::JsonGetClampedDouble(a, "supportMid", s.supportToneMid, 0.0, 10.0);
  detail::JsonGetClampedDouble(a, "supportTreble", s.supportToneTreble, 0.0, 10.0);
  detail::JsonGetClampedDouble(a, "supportOutput", s.supportOutputLevel, -40.0, 10.0);
  detail::JsonGetBool(a, "supportNoiseGate", s.supportNoiseGateActive);
  detail::JsonGetBool(a, "supportEq", s.supportEqActive);
  detail::JsonGetClampedDouble(a, "supportPan", s.supportAmpPan, -1.0, 1.0);
  detail::JsonGetBool(a, "supportPolarityInvert", s.supportPolarityInvert);
  // 1.2.0: custom SUPPORT partner binding + its own cab/channel.
  if (a.contains("supportCustomId") && a["supportCustomId"].is_string())
    s.supportCustomId = a["supportCustomId"].get<std::string>();
  detail::JsonGetClampedInt(a, "supportCustomSlot", s.supportCustomSlot, -2, 2);
  detail::JsonGetClampedInt(a, "supportCustomChannel", s.supportCustomChannel, 0, 8);
  (void)d;
}

inline nlohmann::json AmpSettingsToJson(const VoLumAmpSettings& s)
{
  nlohmann::json a;
  WriteAmpCoreBlock(a, s);
  a.update(PreBlockToJson(s));
  WriteDualAmpUserSettings(a, s);
  a.update(PostBlockToJson(s));
  a["activeIrId"] = s.activeIrId;
  a["supportActiveIrId"] = s.supportActiveIrId;
  // supportCustomId + custom support cab/channel are written by
  // WriteDualAmpUserSettings above (single source of truth).
  return a;
}

// Reads into `s` (already holding defaults). Out-of-range / wrong-type fields
// fall back to defaults. Returns true if anything was healed.
inline bool AmpSettingsFromJson(const nlohmann::json& a, VoLumAmpSettings& s)
{
  if (!a.is_object())
    return false;
  bool healed = ReadAmpCoreBlock(a, s);
  PreBlockFromJson(a, s);
  ReadDualAmpBlock(a, s);
  PostBlockFromJson(a, s);
  if (a.contains("activeIrId") && a["activeIrId"].is_string())
    s.activeIrId = a["activeIrId"].get<std::string>();
  if (a.contains("supportActiveIrId") && a["supportActiveIrId"].is_string())
    s.supportActiveIrId = a["supportActiveIrId"].get<std::string>();
  // supportCustomId + custom support cab/channel are read by ReadDualAmpBlock.
  return healed;
}

// The apply path heals !postValid to true before snapshotting (factory POST
// defaults, then _VolumSavePostToSlot). Reconstructors that copy the shipped
// bank as the dirty baseline must apply the same heal; the bank keeps
// postValid=false as the "never written" sentinel for restore.
inline VoLumAmpSettings HealedFactoryPresetSettings(VoLumAmpSettings s)
{
  s.postValid = true;
  return s;
}

namespace detail
{
template <typename Snapshot, std::size_t N, typename Same>
bool SnapshotsEqual(const Snapshot (&a)[N], const Snapshot (&b)[N], Same same)
{
  for (std::size_t i = 0; i < N; ++i)
    if (!same(a[i], b[i]))
      return false;
  return true;
}
} // namespace detail

// Value-equality over the sounding settings. Used by the F5 preset
// "(unsaved)" indicator: the live scene is dirty iff it differs from the
// recalled snapshot, so an A/B edit that lands back on the preset clears the
// flag. It compares exactly the fields AmpSettingsToJson writes, block by
// block, with the exact double == the JSON tree compare it replaces used (that
// compare built two nlohmann trees on every PLAY tick and UI param event). A
// codec field missing here fails the "agrees with the JSON tree compare" case in
// test_volum_user_settings_io.cpp, which keeps the JSON compare as its oracle.
//
// postValid is excluded: it is a restore sentinel ("POST was never written"),
// not a knob. Live save always stamps it true; a shipped Factory snapshot may
// not. Including it made every relaunched Factory preset read as (unsaved).
inline bool AmpSettingsEqual(const VoLumAmpSettings& a, const VoLumAmpSettings& b)
{
  // WriteAmpCoreBlock
  if (!(a.speakerIdx == b.speakerIdx && a.channelIdx == b.channelIdx && a.inputLevel == b.inputLevel
        && a.gateThreshold == b.gateThreshold && a.toneBass == b.toneBass && a.toneMid == b.toneMid
        && a.toneTreble == b.toneTreble && a.outputLevel == b.outputLevel && a.noiseGateActive == b.noiseGateActive
        && a.eqActive == b.eqActive))
    return false;
  // PreBlockToJson
  if (!(a.preCompActive == b.preCompActive && a.preCompAmount == b.preCompAmount && a.preCompRatio == b.preCompRatio
        && a.preCompAttack == b.preCompAttack && a.preCompRelease == b.preCompRelease && a.preCompMix == b.preCompMix
        && a.preCompLevel == b.preCompLevel))
    return false;
  if (!(a.preNam1Active == b.preNam1Active && a.preNam1Capture == b.preNam1Capture && a.preNam1Gain == b.preNam1Gain
        && a.preNam1Bass == b.preNam1Bass && a.preNam1Mid == b.preNam1Mid && a.preNam1MidFreq == b.preNam1MidFreq
        && a.preNam1Treble == b.preNam1Treble && a.preNam1Level == b.preNam1Level))
    return false;
  if (!(a.preNam2Active == b.preNam2Active && a.preNam2Capture == b.preNam2Capture && a.preNam2Gain == b.preNam2Gain
        && a.preNam2Bass == b.preNam2Bass && a.preNam2Mid == b.preNam2Mid && a.preNam2MidFreq == b.preNam2MidFreq
        && a.preNam2Treble == b.preNam2Treble && a.preNam2Level == b.preNam2Level))
    return false;
  if (!(a.prePitchActive == b.prePitchActive && a.prePitchMode == b.prePitchMode
        && a.prePitchSemitones == b.prePitchSemitones && a.prePitchMix == b.prePitchMix
        && a.prePitchOctDown == b.prePitchOctDown && a.prePitchOctUp == b.prePitchOctUp
        && a.prePitchDry == b.prePitchDry && a.prePitchVoicing == b.prePitchVoicing
        && a.prePitchLevel == b.prePitchLevel && a.prePitchTransChar == b.prePitchTransChar))
    return false;
  if (!detail::SnapshotsEqual(
        a.prePitchModes, b.prePitchModes, [](const PitchModeSnapshot& x, const PitchModeSnapshot& y) {
          return x.mix == y.mix && x.dry == y.dry && x.level == y.level && x.voicing == y.voicing;
        }))
    return false;
  // WriteDualAmpUserSettings
  if (!(a.dualAmpActive == b.dualAmpActive && a.dualAmpRoute == b.dualAmpRoute && a.mainAmpPan == b.mainAmpPan
        && a.supportAmpIdx == b.supportAmpIdx && a.supportSpeakerIdx == b.supportSpeakerIdx
        && a.supportChannelIdx == b.supportChannelIdx && a.supportInputLevel == b.supportInputLevel
        && a.supportGateThreshold == b.supportGateThreshold && a.supportToneBass == b.supportToneBass
        && a.supportToneMid == b.supportToneMid && a.supportToneTreble == b.supportToneTreble
        && a.supportOutputLevel == b.supportOutputLevel && a.supportNoiseGateActive == b.supportNoiseGateActive
        && a.supportEqActive == b.supportEqActive && a.supportAmpPan == b.supportAmpPan
        && a.supportPolarityInvert == b.supportPolarityInvert && a.supportCustomId == b.supportCustomId
        && a.supportCustomSlot == b.supportCustomSlot && a.supportCustomChannel == b.supportCustomChannel))
    return false;
  // PostBlockToJson, without postValid
  if (!(a.postDelayActive == b.postDelayActive && a.postDelayTime == b.postDelayTime
        && a.postDelayFeedback == b.postDelayFeedback && a.postDelayMix == b.postDelayMix
        && a.postDelayMode == b.postDelayMode && a.postDelayTone == b.postDelayTone && a.postDelayAge == b.postDelayAge
        && a.postDelayPingPong == b.postDelayPingPong && a.postDelaySync == b.postDelaySync
        && a.postDelayDivision == b.postDelayDivision))
    return false;
  if (!(a.postReverbActive == b.postReverbActive && a.postReverbMix == b.postReverbMix
        && a.postReverbDecay == b.postReverbDecay && a.postReverbTone == b.postReverbTone
        && a.postReverbPreDelay == b.postReverbPreDelay && a.postReverbShimmer == b.postReverbShimmer
        && a.postReverbMode == b.postReverbMode && a.postReverbSubMode == b.postReverbSubMode))
    return false;
  if (!(a.postTremoloActive == b.postTremoloActive && a.postTremoloMode == b.postTremoloMode
        && a.postTremoloRate == b.postTremoloRate && a.postTremoloDepth == b.postTremoloDepth
        && a.postTremoloShape == b.postTremoloShape && a.postTremoloMix == b.postTremoloMix
        && a.postTremoloCrossover == b.postTremoloCrossover && a.postTremoloSync == b.postTremoloSync
        && a.postTremoloDivision == b.postTremoloDivision))
    return false;
  if (!(a.postChorusActive == b.postChorusActive && a.postChorusMode == b.postChorusMode
        && a.postChorusRate == b.postChorusRate && a.postChorusDepth == b.postChorusDepth
        && a.postChorusTone == b.postChorusTone && a.postChorusWidth == b.postChorusWidth
        && a.postChorusMix == b.postChorusMix))
    return false;
  if (!detail::SnapshotsEqual(
        a.postDelayModes, b.postDelayModes, [](const DelayModeSnapshot& x, const DelayModeSnapshot& y) {
          return x.time == y.time && x.feedback == y.feedback && x.mix == y.mix && x.tone == y.tone && x.age == y.age
                 && x.pingPong == y.pingPong;
        }))
    return false;
  if (!detail::SnapshotsEqual(
        a.postReverbModes, b.postReverbModes, [](const ReverbModeSnapshot& x, const ReverbModeSnapshot& y) {
          return x.mix == y.mix && x.decay == y.decay && x.tone == y.tone && x.preDelay == y.preDelay
                 && x.shimmer == y.shimmer && x.subMode == y.subMode;
        }))
    return false;
  if (!detail::SnapshotsEqual(a.postOktaverbSubModes, b.postOktaverbSubModes,
                              [](const OktaverbSubModeSnapshot& x, const OktaverbSubModeSnapshot& y) {
                                return x.mix == y.mix && x.decay == y.decay && x.tone == y.tone
                                       && x.preDelay == y.preDelay && x.shimmer == y.shimmer;
                              }))
    return false;
  if (!detail::SnapshotsEqual(
        a.postTremoloModes, b.postTremoloModes, [](const TremoloModeSnapshot& x, const TremoloModeSnapshot& y) {
          return x.rate == y.rate && x.depth == y.depth && x.shape == y.shape && x.mix == y.mix
                 && x.crossover == y.crossover;
        }))
    return false;
  if (!detail::SnapshotsEqual(
        a.postChorusModes, b.postChorusModes, [](const ChorusModeSnapshot& x, const ChorusModeSnapshot& y) {
          return x.rate == y.rate && x.depth == y.depth && x.tone == y.tone && x.width == y.width && x.mix == y.mix;
        }))
    return false;
  // AmpSettingsToJson's own id fields
  return a.activeIrId == b.activeIrId && a.supportActiveIrId == b.supportActiveIrId;
}

// Exact persisted equality matching AmpSettingsToJson(a) == AmpSettingsToJson(b)
// (includes postValid, which AmpSettingsEqual intentionally ignores for preset
// dirty tracking).
inline bool AmpSettingsPersistedEqual(const VoLumAmpSettings& a, const VoLumAmpSettings& b)
{
  return a.postValid == b.postValid && AmpSettingsEqual(a, b);
}

namespace detail
{

// Append an RFC 8259 JSON-quoted string directly into `out`. Returns false on
// ill-formed UTF-8, matching nlohmann::json::dump()'s rejection contract.
inline bool AppendJsonString(std::string& out, const std::string& s)
{
  out.push_back('"');
  const std::size_t n = s.size();
  std::size_t i = 0;
  std::size_t runStart = 0;
  auto flushRun = [&](std::size_t end) {
    if (end > runStart)
      out.append(s.data() + runStart, end - runStart);
  };
  while (i < n)
  {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 0x20 && c < 0x80 && c != '"' && c != '\\')
    {
      ++i;
      continue;
    }
    if (c >= 0x80)
    {
      const std::size_t seqLen = custom::Utf8ValidSequenceLength(s, i);
      if (seqLen == 0)
        return false;
      i += seqLen;
      continue;
    }
    flushRun(i);
    switch (c)
    {
      case '"': out.append("\\\"", 2); break;
      case '\\': out.append("\\\\", 2); break;
      case '\b': out.append("\\b", 2); break;
      case '\f': out.append("\\f", 2); break;
      case '\n': out.append("\\n", 2); break;
      case '\r': out.append("\\r", 2); break;
      case '\t': out.append("\\t", 2); break;
      default:
      {
        static constexpr char kHex[] = "0123456789abcdef";
        const char esc[6] = {'\\', 'u', '0', '0', kHex[(c >> 4) & 0xF], kHex[c & 0xF]};
        out.append(esc, 6);
        break;
      }
    }
    ++i;
    runStart = i;
  }
  flushRun(n);
  out.push_back('"');
  return true;
}

inline void AppendJsonBool(std::string& out, bool v)
{
  if (v)
    out.append("true", 4);
  else
    out.append("false", 5);
}

inline void AppendJsonInt(std::string& out, int v)
{
  char buf[24];
  const auto res = std::to_chars(buf, buf + sizeof(buf), v);
  out.append(buf, static_cast<std::size_t>(res.ptr - buf));
}

inline void AppendJsonDouble(std::string& out, double v)
{
  if (!std::isfinite(v))
  {
    out.append("null", 4);
    return;
  }
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L                                                       \
  && (!defined(__APPLE__)                                                                                              \
      || (defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__)                                                       \
          && __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ >= 130300))
  char buf[64];
  const auto res = std::to_chars(buf, buf + sizeof(buf), v);
  const std::size_t len = static_cast<std::size_t>(res.ptr - buf);
  out.append(buf, len);
  // Preserve JSON float token type on round-trip (matching nlohmann::json::dump),
  // e.g. 5.0 -> "5.0" rather than integer "5".
  bool hasFracOrExp = false;
  for (std::size_t i = 0; i < len; ++i)
  {
    if (buf[i] == '.' || buf[i] == 'e' || buf[i] == 'E')
    {
      hasFracOrExp = true;
      break;
    }
  }
  if (!hasFracOrExp)
    out.append(".0", 2);
#else
  // macOS builds targeting < 13.3 cannot call floating-point std::to_chars
  // (libc++ availability). Fall back to public nlohmann::json(double).dump().
  out.append(nlohmann::json(v).dump());
#endif
}

struct CompactJsonObjectEmitter
{
  std::string& out;
  bool first = true;

  template <std::size_t N>
  void BeginKey(const char (&key)[N])
  {
    if (!first)
      out.push_back(',');
    first = false;
    out.push_back('"');
    out.append(key, N - 1);
    out.append("\":", 2);
  }

  template <std::size_t N>
  bool Field(const char (&key)[N], bool v)
  {
    BeginKey(key);
    AppendJsonBool(out, v);
    return true;
  }

  template <std::size_t N>
  bool Field(const char (&key)[N], int v)
  {
    BeginKey(key);
    AppendJsonInt(out, v);
    return true;
  }

  template <std::size_t N>
  bool Field(const char (&key)[N], double v)
  {
    BeginKey(key);
    AppendJsonDouble(out, v);
    return true;
  }

  template <std::size_t N>
  bool Field(const char (&key)[N], const std::string& v)
  {
    BeginKey(key);
    return AppendJsonString(out, v);
  }

  template <std::size_t N, typename ElemFn>
  bool ObjectArray(const char (&key)[N], int count, ElemFn&& emitElem)
  {
    BeginKey(key);
    out.push_back('[');
    for (int i = 0; i < count; ++i)
    {
      if (i > 0)
        out.push_back(',');
      out.push_back('{');
      CompactJsonObjectEmitter sub{out, true};
      if (!emitElem(i, sub))
        return false;
      out.push_back('}');
    }
    out.push_back(']');
    return true;
  }
};

} // namespace detail

// Direct compact JSON writer sharing the Visit*Fields schema with
// AmpSettingsToJson without allocating intermediate nlohmann::json DOM nodes.
inline bool AppendAmpSettingsJson(std::string& out, const VoLumAmpSettings& s)
{
  out.push_back('{');
  detail::CompactJsonObjectEmitter e{out, true};
  if (!VisitAmpCoreFields(s, e) || !VisitPreFields(s, e) || !VisitDualAmpFields(s, e) || !VisitPostFields(s, e)
      || !e.Field("activeIrId", s.activeIrId) || !e.Field("supportActiveIrId", s.supportActiveIrId))
    return false;
  out.push_back('}');
  return true;
}

// SetList blanks the selection. It must not force the dirty bit off:
// Manage-delete of the selected User preset forgets the id, Refresh calls
// SetList, and Default would then discard the live sound the confirm promised
// to keep.
inline bool PresetBarSetListPreservesDirty()
{
  return true;
}

// Even with nothing selected: Forget after Manage-delete leaves the live
// sound, and LivePresetDirty(false, live, {}) is the bit Save As / Default need.
inline bool PresetBarNeedsDirtyRecompute(bool /*hasSelectedPreset*/)
{
  return true;
}

// ---------------------------------------------------------------------------
// Per-instance custom-amp scenes (1.3.0)
// ---------------------------------------------------------------------------
//
// Until 1.3.0 a focused custom amp's live knobs lived in the shared content
// library ("customScenes"), which made every catalog write a rewrite of every
// other instance's sounding rig: saving a preset in one DAW track could move the
// knobs on another. Custom amps behave like factory amps now - the scene belongs
// to the VoLum instance, so it travels in the DAW chunk (id tail) and, for the
// standalone, in volum-settings.json.
//
// Keyed by custom-amp library id. One codec for both carriers so a scene written
// by the standalone and one restored from a project cannot drift apart.
inline nlohmann::json CustomScenesToJson(const std::map<std::string, VoLumAmpSettings>& byAmpId)
{
  nlohmann::json j = nlohmann::json::object();
  for (const auto& entry : byAmpId)
    if (!entry.first.empty())
      j[entry.first] = AmpSettingsToJson(entry.second);
  return j;
}

// Tolerant: a wrong-typed entry is dropped rather than failing the load, because
// the cost of refusing is every other scene in the file.
inline std::map<std::string, VoLumAmpSettings> CustomScenesFromJson(const nlohmann::json& j)
{
  std::map<std::string, VoLumAmpSettings> out;
  if (!j.is_object())
    return out;
  for (auto it = j.begin(); it != j.end(); ++it)
  {
    if (it.key().empty() || !it.value().is_object())
      continue;
    VoLumAmpSettings s;
    AmpSettingsFromJson(it.value(), s);
    out[it.key()] = s;
  }
  return out;
}

} // namespace volum
