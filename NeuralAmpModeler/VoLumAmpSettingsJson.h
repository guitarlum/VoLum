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
  const int64_t x = v;
  uint64_t u = 0;
  if (x < 0)
  {
    out.push_back('-');
    u = static_cast<uint64_t>(-x);
  }
  else
  {
    u = static_cast<uint64_t>(x);
  }
  char* p = buf + sizeof(buf);
  do
  {
    *--p = static_cast<char>('0' + (u % 10));
    u /= 10;
  } while (u != 0);
  out.append(p, static_cast<std::size_t>((buf + sizeof(buf)) - p));
}

inline void AppendJsonDouble(std::string& out, double v)
{
  if (!std::isfinite(v))
  {
    out.append("null", 4);
    return;
  }
  char buf[64];
  char* end = ::nlohmann::detail::to_chars(buf, buf + sizeof(buf), v);
  out.append(buf, static_cast<std::size_t>(end - buf));
}

} // namespace detail

// Direct compact JSON writer matching AmpSettingsToJson(s) without allocating
// intermediate nlohmann::json DOM nodes. Verified field-for-field against
// AmpSettingsToJson in test_volum_content_store.cpp.
inline bool AppendAmpSettingsJson(std::string& out, const VoLumAmpSettings& s)
{
  using detail::AppendJsonBool;
  using detail::AppendJsonDouble;
  using detail::AppendJsonInt;
  using detail::AppendJsonString;

  auto kvInt = [&](const char* keyLit, std::size_t keyLen, int v, bool comma = true) {
    if (comma)
      out.push_back(',');
    out.append(keyLit, keyLen);
    AppendJsonInt(out, v);
  };
  auto kvBool = [&](const char* keyLit, std::size_t keyLen, bool v, bool comma = true) {
    if (comma)
      out.push_back(',');
    out.append(keyLit, keyLen);
    AppendJsonBool(out, v);
  };
  auto kvDbl = [&](const char* keyLit, std::size_t keyLen, double v, bool comma = true) {
    if (comma)
      out.push_back(',');
    out.append(keyLit, keyLen);
    AppendJsonDouble(out, v);
  };
  auto kvStr = [&](const char* keyLit, std::size_t keyLen, const std::string& v, bool comma = true) -> bool {
    if (comma)
      out.push_back(',');
    out.append(keyLit, keyLen);
    return AppendJsonString(out, v);
  };

#define VOLUM_K(lit) lit, (sizeof(lit) - 1)
  out.push_back('{');
  // WriteAmpCoreBlock
  kvInt(VOLUM_K("\"speaker\":"), s.speakerIdx, false);
  kvInt(VOLUM_K("\"channel\":"), s.channelIdx);
  kvDbl(VOLUM_K("\"input\":"), s.inputLevel);
  kvDbl(VOLUM_K("\"gate\":"), s.gateThreshold);
  kvDbl(VOLUM_K("\"bass\":"), s.toneBass);
  kvDbl(VOLUM_K("\"mid\":"), s.toneMid);
  kvDbl(VOLUM_K("\"treble\":"), s.toneTreble);
  kvDbl(VOLUM_K("\"output\":"), s.outputLevel);
  kvBool(VOLUM_K("\"noiseGate\":"), s.noiseGateActive);
  kvBool(VOLUM_K("\"eq\":"), s.eqActive);

  // PreBlockToJson
  kvBool(VOLUM_K("\"preCompActive\":"), s.preCompActive);
  kvDbl(VOLUM_K("\"preCompAmount\":"), s.preCompAmount);
  kvDbl(VOLUM_K("\"preCompRatio\":"), s.preCompRatio);
  kvDbl(VOLUM_K("\"preCompAttack\":"), s.preCompAttack);
  kvDbl(VOLUM_K("\"preCompRelease\":"), s.preCompRelease);
  kvDbl(VOLUM_K("\"preCompMix\":"), s.preCompMix);
  kvDbl(VOLUM_K("\"preCompLevel\":"), s.preCompLevel);
  kvBool(VOLUM_K("\"preNam1Active\":"), s.preNam1Active);
  kvInt(VOLUM_K("\"preNam1Capture\":"), s.preNam1Capture);
  kvDbl(VOLUM_K("\"preNam1Gain\":"), s.preNam1Gain);
  kvDbl(VOLUM_K("\"preNam1Bass\":"), s.preNam1Bass);
  kvDbl(VOLUM_K("\"preNam1Mid\":"), s.preNam1Mid);
  kvDbl(VOLUM_K("\"preNam1MidFreq\":"), s.preNam1MidFreq);
  kvDbl(VOLUM_K("\"preNam1Treble\":"), s.preNam1Treble);
  kvDbl(VOLUM_K("\"preNam1Level\":"), s.preNam1Level);
  kvBool(VOLUM_K("\"preNam2Active\":"), s.preNam2Active);
  kvInt(VOLUM_K("\"preNam2Capture\":"), s.preNam2Capture);
  kvDbl(VOLUM_K("\"preNam2Gain\":"), s.preNam2Gain);
  kvDbl(VOLUM_K("\"preNam2Bass\":"), s.preNam2Bass);
  kvDbl(VOLUM_K("\"preNam2Mid\":"), s.preNam2Mid);
  kvDbl(VOLUM_K("\"preNam2MidFreq\":"), s.preNam2MidFreq);
  kvDbl(VOLUM_K("\"preNam2Treble\":"), s.preNam2Treble);
  kvDbl(VOLUM_K("\"preNam2Level\":"), s.preNam2Level);
  kvBool(VOLUM_K("\"prePitchActive\":"), s.prePitchActive);
  kvInt(VOLUM_K("\"prePitchMode\":"), s.prePitchMode);
  kvDbl(VOLUM_K("\"prePitchSemitones\":"), s.prePitchSemitones);
  kvDbl(VOLUM_K("\"prePitchMix\":"), s.prePitchMix);
  kvDbl(VOLUM_K("\"prePitchOctDown\":"), s.prePitchOctDown);
  kvDbl(VOLUM_K("\"prePitchOctUp\":"), s.prePitchOctUp);
  kvDbl(VOLUM_K("\"prePitchDry\":"), s.prePitchDry);
  kvInt(VOLUM_K("\"prePitchVoicing\":"), s.prePitchVoicing);
  kvDbl(VOLUM_K("\"prePitchLevel\":"), s.prePitchLevel);
  kvInt(VOLUM_K("\"prePitchTransChar\":"), s.prePitchTransChar);
  out.append(",\"prePitchModes\":[");
  for (int i = 0; i < kVoLumPitchModeCount; ++i)
  {
    if (i > 0)
      out.push_back(',');
    out.push_back('{');
    kvDbl(VOLUM_K("\"mix\":"), s.prePitchModes[i].mix, false);
    kvDbl(VOLUM_K("\"dry\":"), s.prePitchModes[i].dry);
    kvDbl(VOLUM_K("\"level\":"), s.prePitchModes[i].level);
    kvInt(VOLUM_K("\"voicing\":"), s.prePitchModes[i].voicing);
    out.push_back('}');
  }
  out.push_back(']');

  // WriteDualAmpUserSettings
  kvBool(VOLUM_K("\"dualAmpActive\":"), s.dualAmpActive);
  kvInt(VOLUM_K("\"dualAmpRoute\":"), s.dualAmpRoute);
  kvDbl(VOLUM_K("\"mainAmpPan\":"), s.mainAmpPan);
  kvInt(VOLUM_K("\"supportAmp\":"), s.supportAmpIdx);
  kvInt(VOLUM_K("\"supportSpeaker\":"), s.supportSpeakerIdx);
  kvInt(VOLUM_K("\"supportChannel\":"), s.supportChannelIdx);
  kvDbl(VOLUM_K("\"supportInput\":"), s.supportInputLevel);
  kvDbl(VOLUM_K("\"supportGate\":"), s.supportGateThreshold);
  kvDbl(VOLUM_K("\"supportBass\":"), s.supportToneBass);
  kvDbl(VOLUM_K("\"supportMid\":"), s.supportToneMid);
  kvDbl(VOLUM_K("\"supportTreble\":"), s.supportToneTreble);
  kvDbl(VOLUM_K("\"supportOutput\":"), s.supportOutputLevel);
  kvBool(VOLUM_K("\"supportNoiseGate\":"), s.supportNoiseGateActive);
  kvBool(VOLUM_K("\"supportEq\":"), s.supportEqActive);
  kvDbl(VOLUM_K("\"supportPan\":"), s.supportAmpPan);
  kvBool(VOLUM_K("\"supportPolarityInvert\":"), s.supportPolarityInvert);
  if (!kvStr(VOLUM_K("\"supportCustomId\":"), s.supportCustomId))
    return false;
  kvInt(VOLUM_K("\"supportCustomSlot\":"), s.supportCustomSlot);
  kvInt(VOLUM_K("\"supportCustomChannel\":"), s.supportCustomChannel);

  // PostBlockToJson
  kvBool(VOLUM_K("\"postValid\":"), s.postValid);
  kvBool(VOLUM_K("\"postDelayActive\":"), s.postDelayActive);
  kvDbl(VOLUM_K("\"postDelayTime\":"), s.postDelayTime);
  kvDbl(VOLUM_K("\"postDelayFeedback\":"), s.postDelayFeedback);
  kvDbl(VOLUM_K("\"postDelayMix\":"), s.postDelayMix);
  kvInt(VOLUM_K("\"postDelayMode\":"), s.postDelayMode);
  kvDbl(VOLUM_K("\"postDelayTone\":"), s.postDelayTone);
  kvDbl(VOLUM_K("\"postDelayAge\":"), s.postDelayAge);
  kvBool(VOLUM_K("\"postDelayPingPong\":"), s.postDelayPingPong);
  kvBool(VOLUM_K("\"postDelaySync\":"), s.postDelaySync);
  kvInt(VOLUM_K("\"postDelayDivision\":"), s.postDelayDivision);
  kvBool(VOLUM_K("\"postReverbActive\":"), s.postReverbActive);
  kvDbl(VOLUM_K("\"postReverbMix\":"), s.postReverbMix);
  kvDbl(VOLUM_K("\"postReverbDecay\":"), s.postReverbDecay);
  kvDbl(VOLUM_K("\"postReverbTone\":"), s.postReverbTone);
  kvDbl(VOLUM_K("\"postReverbPreDelay\":"), s.postReverbPreDelay);
  kvDbl(VOLUM_K("\"postReverbShimmer\":"), s.postReverbShimmer);
  kvInt(VOLUM_K("\"postReverbMode\":"), s.postReverbMode);
  kvInt(VOLUM_K("\"postReverbSubMode\":"), s.postReverbSubMode);
  kvBool(VOLUM_K("\"postTremoloActive\":"), s.postTremoloActive);
  kvInt(VOLUM_K("\"postTremoloMode\":"), s.postTremoloMode);
  kvDbl(VOLUM_K("\"postTremoloRate\":"), s.postTremoloRate);
  kvDbl(VOLUM_K("\"postTremoloDepth\":"), s.postTremoloDepth);
  kvDbl(VOLUM_K("\"postTremoloShape\":"), s.postTremoloShape);
  kvDbl(VOLUM_K("\"postTremoloMix\":"), s.postTremoloMix);
  kvDbl(VOLUM_K("\"postTremoloCrossover\":"), s.postTremoloCrossover);
  kvBool(VOLUM_K("\"postTremoloSync\":"), s.postTremoloSync);
  kvInt(VOLUM_K("\"postTremoloDivision\":"), s.postTremoloDivision);
  kvBool(VOLUM_K("\"postChorusActive\":"), s.postChorusActive);
  kvInt(VOLUM_K("\"postChorusMode\":"), s.postChorusMode);
  kvDbl(VOLUM_K("\"postChorusRate\":"), s.postChorusRate);
  kvDbl(VOLUM_K("\"postChorusDepth\":"), s.postChorusDepth);
  kvDbl(VOLUM_K("\"postChorusTone\":"), s.postChorusTone);
  kvDbl(VOLUM_K("\"postChorusWidth\":"), s.postChorusWidth);
  kvDbl(VOLUM_K("\"postChorusMix\":"), s.postChorusMix);

  out.append(",\"postDelayModes\":[");
  for (int i = 0; i < kVoLumDelayModeCount; ++i)
  {
    if (i > 0)
      out.push_back(',');
    out.push_back('{');
    kvDbl(VOLUM_K("\"time\":"), s.postDelayModes[i].time, false);
    kvDbl(VOLUM_K("\"feedback\":"), s.postDelayModes[i].feedback);
    kvDbl(VOLUM_K("\"mix\":"), s.postDelayModes[i].mix);
    kvDbl(VOLUM_K("\"tone\":"), s.postDelayModes[i].tone);
    kvDbl(VOLUM_K("\"age\":"), s.postDelayModes[i].age);
    kvBool(VOLUM_K("\"pingPong\":"), s.postDelayModes[i].pingPong);
    out.push_back('}');
  }
  out.push_back(']');

  out.append(",\"postReverbModes\":[");
  for (int i = 0; i < kVoLumReverbModeCount; ++i)
  {
    if (i > 0)
      out.push_back(',');
    out.push_back('{');
    kvDbl(VOLUM_K("\"mix\":"), s.postReverbModes[i].mix, false);
    kvDbl(VOLUM_K("\"decay\":"), s.postReverbModes[i].decay);
    kvDbl(VOLUM_K("\"tone\":"), s.postReverbModes[i].tone);
    kvDbl(VOLUM_K("\"preDelay\":"), s.postReverbModes[i].preDelay);
    kvDbl(VOLUM_K("\"shimmer\":"), s.postReverbModes[i].shimmer);
    kvInt(VOLUM_K("\"subMode\":"), s.postReverbModes[i].subMode);
    out.push_back('}');
  }
  out.push_back(']');

  out.append(",\"postOktaverbSubModes\":[");
  for (int i = 0; i < 3; ++i)
  {
    if (i > 0)
      out.push_back(',');
    out.push_back('{');
    kvDbl(VOLUM_K("\"mix\":"), s.postOktaverbSubModes[i].mix, false);
    kvDbl(VOLUM_K("\"decay\":"), s.postOktaverbSubModes[i].decay);
    kvDbl(VOLUM_K("\"tone\":"), s.postOktaverbSubModes[i].tone);
    kvDbl(VOLUM_K("\"preDelay\":"), s.postOktaverbSubModes[i].preDelay);
    kvDbl(VOLUM_K("\"shimmer\":"), s.postOktaverbSubModes[i].shimmer);
    out.push_back('}');
  }
  out.push_back(']');

  out.append(",\"postTremoloModes\":[");
  for (int i = 0; i < kVoLumTremoloModeCount; ++i)
  {
    if (i > 0)
      out.push_back(',');
    out.push_back('{');
    kvDbl(VOLUM_K("\"rate\":"), s.postTremoloModes[i].rate, false);
    kvDbl(VOLUM_K("\"depth\":"), s.postTremoloModes[i].depth);
    kvDbl(VOLUM_K("\"shape\":"), s.postTremoloModes[i].shape);
    kvDbl(VOLUM_K("\"mix\":"), s.postTremoloModes[i].mix);
    kvDbl(VOLUM_K("\"crossover\":"), s.postTremoloModes[i].crossover);
    out.push_back('}');
  }
  out.push_back(']');

  out.append(",\"postChorusModes\":[");
  for (int i = 0; i < kVoLumChorusModeCount; ++i)
  {
    if (i > 0)
      out.push_back(',');
    out.push_back('{');
    kvDbl(VOLUM_K("\"rate\":"), s.postChorusModes[i].rate, false);
    kvDbl(VOLUM_K("\"depth\":"), s.postChorusModes[i].depth);
    kvDbl(VOLUM_K("\"tone\":"), s.postChorusModes[i].tone);
    kvDbl(VOLUM_K("\"width\":"), s.postChorusModes[i].width);
    kvDbl(VOLUM_K("\"mix\":"), s.postChorusModes[i].mix);
    out.push_back('}');
  }
  out.push_back(']');

  // AmpSettingsToJson's own id fields
  if (!kvStr(VOLUM_K("\"activeIrId\":"), s.activeIrId))
    return false;
  if (!kvStr(VOLUM_K("\"supportActiveIrId\":"), s.supportActiveIrId))
    return false;
  out.push_back('}');
#undef VOLUM_K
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
