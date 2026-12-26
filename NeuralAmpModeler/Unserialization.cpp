#include "VoLumChunkVersion.h"
#include "VoLumChunkLayout.h"
#include "VoLumChunkSafeRead.h"
#include "VoLumDiagLog.h"
#include "VoLumJsonMigration.h"

// Unserialization
//
// Tail-included from NeuralAmpModeler.cpp; this is NOT a standalone translation
// unit. iPlug2 project files only list NeuralAmpModeler.cpp; by tail-including
// this file plus VoLumLoader.inc.cpp / VoLumSettings.inc.cpp we keep the per-
// platform project files unchanged while splitting the 4.5k-line plugin .cpp
// into navigable chunks. Adding this file to vcxproj / pbxproj as a real TU is
// tracked as a 1.1 hygiene follow-up.
//
// This plugin is used in important places, so we need to be considerate when
// attempting to unserialize. If the project was last saved with a legacy
// version, then we need it to "update" to the current version is as
// reasonable a way as possible.
//
// In order to handle older versions, the pattern is:
// 1. Implement unserialization for every version into a version-specific
//    struct (Let's use our friend nlohmann::json. Why not?)
// 2. Implement an "update" from each struct to the next one.
// 3. Implement assigning the data contained in the current struct to the
//    current plugin configuration.
//
// This way, a constant amount of effort is required every time the
// serialization changes instead of having to implement a current
// unserialization for each past version.

// Add new unserialization versions to the top, then add logic to the class method at the bottom.

// Boilerplate

void NeuralAmpModeler::_UnserializeApplyConfig(nlohmann::json& config)
{
  auto getParamByName = [&](std::string& name) {
    // Could use a map but eh
    for (int i = 0; i < kNumParams; i++)
    {
      iplug::IParam* param = GetParam(i);
      if (strcmp(param->GetName(), name.c_str()) == 0)
      {
        return param;
      }
    }
    // else
    return (iplug::IParam*)nullptr;
  };
  TRACE
  ENTER_PARAMS_MUTEX
  for (auto it = config.begin(); it != config.end(); ++it)
  {
    std::string name = it.key();
    iplug::IParam* pParam = getParamByName(name);
    if (pParam != nullptr)
    {
      if (!it->is_number())
      {
        iplug::Trace(TRACELOC, "%s SKIPPED-NON-NUMERIC", name.c_str());
        continue;
      }
      pParam->Set(*it);
      iplug::Trace(TRACELOC, "%s %f", pParam->GetName(), pParam->Value());
    }
    else
    {
      iplug::Trace(TRACELOC, "%s NOT-FOUND", name.c_str());
    }
  }
  OnParamReset(iplug::EParamSource::kPresetRecall);
  LEAVE_PARAMS_MUTEX

  mNAMPaths.live.Set(config.value("NAMPath", "").c_str());
  mIRPaths.live.Set(config.value("IRPath", "").c_str());

  if (mNAMPaths.live.GetLength())
  {
    _StageModel(mNAMPaths.live);
  }
  if (mIRPaths.live.GetLength())
  {
    _StageIR(mIRPaths.live);
  }
}

// Unserialize NAM Path, IR path, then named keys
int _UnserializePathsAndExpectedKeys(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config,
                                     std::vector<std::string>& paramNames)
{
  int pos = startPos;
  WDL_String path;
  pos = volum::SafeGetStr(chunk, pos, path);
  if (pos < 0)
    return -1;
  config["NAMPath"] = std::string(path.Get());
  pos = volum::SafeGetStr(chunk, pos, path);
  if (pos < 0)
    return -1;
  config["IRPath"] = std::string(path.Get());

  for (auto it = paramNames.begin(); it != paramNames.end(); ++it)
  {
    double v = 0.0;
    pos = chunk.Get(&v, pos);
    // A truncated chunk used to leave every remaining name at 0.0 in `config`,
    // which the caller then applied to live params as if the project had asked
    // for it. Failing here keeps a short read from silently rewriting the rig.
    if (pos < 0)
      return -1;
    config[*it] = v;
  }
  return pos;
}

void _RenameKeys(nlohmann::json& j, std::unordered_map<std::string, std::string> newNames)
{
  // Assumes no aliasing!
  for (auto it = newNames.begin(); it != newNames.end(); ++it)
  {
    volum::RenameJsonKeyIfPresent(j, it->first.c_str(), it->second.c_str());
  }
}

// v0.7.12

void _UpdateConfigFrom_0_7_12(nlohmann::json& config)
{
  // Fill me in once something changes!
}

int _GetConfigFrom_0_7_12(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{"Input",
                                      "Threshold",
                                      "Bass",
                                      "Middle",
                                      "Treble",
                                      "Output",
                                      "NoiseGateActive",
                                      "ToneStack",
                                      "IRToggle",
                                      "CalibrateInput",
                                      "InputCalibrationLevel",
                                      "OutputMode"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  // Then update:
  _UpdateConfigFrom_0_7_12(config);
  return pos;
}

// v0.7.14 (adds VoLum "AmpeteRig"; 13 param doubles after paths — keep 0.7.12..0.7.13 on 12 doubles)

void _UpdateConfigFrom_0_7_14(nlohmann::json& config)
{
  std::unordered_map<std::string, std::string> renames{{"AmpeteRig", "RigFile"}};
  _RenameKeys(config, renames);
  _UpdateConfigFrom_0_7_12(config);
}

int _GetConfigFrom_0_7_14(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{"Input",
                                      "Threshold",
                                      "Bass",
                                      "Middle",
                                      "Treble",
                                      "Output",
                                      "NoiseGateActive",
                                      "ToneStack",
                                      "IRToggle",
                                      "CalibrateInput",
                                      "InputCalibrationLevel",
                                      "OutputMode",
                                      "AmpeteRig"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_7_14(config);
  return pos;
}

// v0.7.15 (same params as 0.7.14, per-amp settings appended after SerializeParams)

void _UpdateConfigFrom_0_7_15(nlohmann::json& config)
{
  _UpdateConfigFrom_0_7_14(config);
}

int _GetConfigFrom_0_7_15(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  int pos = _GetConfigFrom_0_7_14(chunk, startPos, config);
  return pos;
}

// v0.8.1 (PRE pedalboard params added)

void _UpdateConfigFrom_0_8_1(nlohmann::json& config)
{
  _UpdateConfigFrom_0_7_15(config);
}

int _GetConfigFrom_0_8_1(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{
    "Input",          "Threshold",       "Bass",           "Middle",         "Treble",
    "Output",         "NoiseGateActive", "ToneStack",      "IRToggle",       "DelayActive",
    "DelayTime",      "DelayFeedback",   "DelayMix",       "DelayMode",      "ReverbActive",
    "ReverbMix",      "ReverbDecay",     "ReverbTone",     "ReverbPreDelay", "ReverbShimmer",
    "ReverbMode",     "BoostActive",     "BoostDrive",     "BoostTone",      "BoostLevel",
    "PreCompActive",  "PreCompAmount",   "PreCompRatio",   "PreCompAttack",  "PreCompRelease",
    "PreCompMix",     "PreCompLevel",    "PreNam1Active",  "PreNam1Capture", "PreNam1Gain",
    "PreNam1Bass",    "PreNam1Mid",      "PreNam1MidFreq", "PreNam1Treble",  "PreNam1Level",
    "PreNam2Active",  "PreNam2Capture",  "PreNam2Gain",    "PreNam2Bass",    "PreNam2Mid",
    "PreNam2MidFreq", "PreNam2Treble",   "PreNam2Level",   "CalibrateInput", "InputCalibrationLevel",
    "OutputMode",     "RigFile"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_8_1(config);
  return pos;
}

// v0.8.3 (Dual Amp stereo params added)

void _UpdateConfigFrom_0_8_3(nlohmann::json& config)
{
  _UpdateConfigFrom_0_8_1(config);
  // v0.8.3 itself didn't add params past what the loader names; the v0.9.0 jump is handled
  // by _MigrateDelayReverbToV0_9_0 from _UnserializeStateWithKnownVersion for ALL pre-0.9.0
  // chunks (so 0.5.0-0.8.3 all migrate, not just 0.8.3).
}

// v0.9.0 chunk migration: implemented in VoLumJsonMigration.h as
// volum::MigrateDelayReverbToV0_9_0 so it's reachable from tests without exposing the
// file-static _GetConfigFrom_X chain.

int _GetConfigFrom_0_8_3(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{"Input",
                                      "Threshold",
                                      "Bass",
                                      "Middle",
                                      "Treble",
                                      "Output",
                                      "NoiseGateActive",
                                      "ToneStack",
                                      "IRToggle",
                                      "DelayActive",
                                      "DelayTime",
                                      "DelayFeedback",
                                      "DelayMix",
                                      "DelayMode",
                                      "ReverbActive",
                                      "ReverbMix",
                                      "ReverbDecay",
                                      "ReverbTone",
                                      "ReverbPreDelay",
                                      "ReverbShimmer",
                                      "ReverbMode",
                                      "BoostActive",
                                      "BoostDrive",
                                      "BoostTone",
                                      "BoostLevel",
                                      "PreCompActive",
                                      "PreCompAmount",
                                      "PreCompRatio",
                                      "PreCompAttack",
                                      "PreCompRelease",
                                      "PreCompMix",
                                      "PreCompLevel",
                                      "PreNam1Active",
                                      "PreNam1Capture",
                                      "PreNam1Gain",
                                      "PreNam1Bass",
                                      "PreNam1Mid",
                                      "PreNam1MidFreq",
                                      "PreNam1Treble",
                                      "PreNam1Level",
                                      "PreNam2Active",
                                      "PreNam2Capture",
                                      "PreNam2Gain",
                                      "PreNam2Bass",
                                      "PreNam2Mid",
                                      "PreNam2MidFreq",
                                      "PreNam2Treble",
                                      "PreNam2Level",
                                      "CalibrateInput",
                                      "InputCalibrationLevel",
                                      "OutputMode",
                                      "RigFile",
                                      "DualAmpActive",
                                      "DualAmpRoute",
                                      "MainAmpPan",
                                      "SupportAmp",
                                      "SupportSpeaker",
                                      "SupportChannel",
                                      "SupportInput",
                                      "SupportThreshold",
                                      "SupportBass",
                                      "SupportMiddle",
                                      "SupportTreble",
                                      "SupportOutput",
                                      "SupportNoiseGateActive",
                                      "SupportToneStack",
                                      "SupportAmpPan"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_8_3(config);
  return pos;
}

// v0.9.0 (effect-staging: DelayTone/Age/PingPong + ReverbSubMode;
// new delay mode order Digital/Analog/Reverse).
// v0.9.1 reuses this byte layout and remaps ReverbSubMode meaning after load.

void _UpdateConfigFrom_0_9_0(nlohmann::json& /*config*/)
{
  // No-op: 0.9.0+ share the current param byte layout, so chunks saved here need no field changes.
}

int _GetConfigFrom_0_9_0(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  // Param order matches the EParams enum at v0.9.0+.
  std::vector<std::string> paramNames{"Input",
                                      "Threshold",
                                      "Bass",
                                      "Middle",
                                      "Treble",
                                      "Output",
                                      "NoiseGateActive",
                                      "ToneStack",
                                      "IRToggle",
                                      "DelayActive",
                                      "DelayTime",
                                      "DelayFeedback",
                                      "DelayMix",
                                      "DelayMode",
                                      "DelayTone",
                                      "DelayAge",
                                      "DelayPingPong",
                                      "ReverbActive",
                                      "ReverbMix",
                                      "ReverbDecay",
                                      "ReverbTone",
                                      "ReverbPreDelay",
                                      "ReverbShimmer",
                                      "ReverbMode",
                                      "ReverbSubMode",
                                      "BoostActive",
                                      "BoostDrive",
                                      "BoostTone",
                                      "BoostLevel",
                                      "PreCompActive",
                                      "PreCompAmount",
                                      "PreCompRatio",
                                      "PreCompAttack",
                                      "PreCompRelease",
                                      "PreCompMix",
                                      "PreCompLevel",
                                      "PreNam1Active",
                                      "PreNam1Capture",
                                      "PreNam1Gain",
                                      "PreNam1Bass",
                                      "PreNam1Mid",
                                      "PreNam1MidFreq",
                                      "PreNam1Treble",
                                      "PreNam1Level",
                                      "PreNam2Active",
                                      "PreNam2Capture",
                                      "PreNam2Gain",
                                      "PreNam2Bass",
                                      "PreNam2Mid",
                                      "PreNam2MidFreq",
                                      "PreNam2Treble",
                                      "PreNam2Level",
                                      "CalibrateInput",
                                      "InputCalibrationLevel",
                                      "OutputMode",
                                      "RigFile",
                                      "DualAmpActive",
                                      "DualAmpRoute",
                                      "MainAmpPan",
                                      "SupportAmp",
                                      "SupportSpeaker",
                                      "SupportChannel",
                                      "SupportInput",
                                      "SupportThreshold",
                                      "SupportBass",
                                      "SupportMiddle",
                                      "SupportTreble",
                                      "SupportOutput",
                                      "SupportNoiseGateActive",
                                      "SupportToneStack",
                                      "SupportAmpPan"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_9_0(config);
  return pos;
}

// VoLum 0.5.0 (Reverb, Delay, Boost added)

void _UpdateConfigFrom_0_5_0(nlohmann::json& config)
{
  _UpdateConfigFrom_0_7_15(config);
  config["ReverbPreDelay"] = 20.0;
  config["ReverbShimmer"] = 0.5;
}

int _GetConfigFrom_0_5_0(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{
    "Input",      "Threshold",       "Bass",       "Middle",         "Treble",
    "Output",     "NoiseGateActive", "ToneStack",  "IRToggle",       "DelayActive",
    "DelayTime",  "DelayFeedback",   "DelayMix",   "DelayMode",      "ReverbActive",
    "ReverbMix",  "ReverbDecay",     "ReverbTone", "ReverbMode",     "BoostActive",
    "BoostDrive", "BoostTone",       "BoostLevel", "CalibrateInput", "InputCalibrationLevel",
    "OutputMode", "AmpeteRig"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_5_0(config);
  return pos;
}

// VoLum 0.6.0 (Reverb pre-delay, shimmer, Oktaverb mode)

void _UpdateConfigFrom_0_6_0(nlohmann::json& config)
{
  _UpdateConfigFrom_0_7_15(config);
}

int _GetConfigFrom_0_6_0(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{"Input",           "Threshold",      "Bass",
                                      "Middle",          "Treble",         "Output",
                                      "NoiseGateActive", "ToneStack",      "IRToggle",
                                      "DelayActive",     "DelayTime",      "DelayFeedback",
                                      "DelayMix",        "DelayMode",      "ReverbActive",
                                      "ReverbMix",       "ReverbDecay",    "ReverbTone",
                                      "ReverbPreDelay",  "ReverbShimmer",  "ReverbMode",
                                      "BoostActive",     "BoostDrive",     "BoostTone",
                                      "BoostLevel",      "CalibrateInput", "InputCalibrationLevel",
                                      "OutputMode",      "AmpeteRig"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_6_0(config);
  return pos;
}

// VoLum 0.7.0 (renames "AmpeteRig" -> "RigFile"; same layout as 0.6.0 otherwise)

void _UpdateConfigFrom_0_7_0(nlohmann::json& config)
{
  _UpdateConfigFrom_0_7_12(config);
}

int _GetConfigFrom_0_7_0(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{"Input",           "Threshold",      "Bass",
                                      "Middle",          "Treble",         "Output",
                                      "NoiseGateActive", "ToneStack",      "IRToggle",
                                      "DelayActive",     "DelayTime",      "DelayFeedback",
                                      "DelayMix",        "DelayMode",      "ReverbActive",
                                      "ReverbMix",       "ReverbDecay",    "ReverbTone",
                                      "ReverbPreDelay",  "ReverbShimmer",  "ReverbMode",
                                      "BoostActive",     "BoostDrive",     "BoostTone",
                                      "BoostLevel",      "CalibrateInput", "InputCalibrationLevel",
                                      "OutputMode",      "RigFile"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  _UpdateConfigFrom_0_7_0(config);
  return pos;
}

// 0.7.10

void _UpdateConfigFrom_0_7_10(nlohmann::json& config)
{
  // Note: "OutNorm" is Bool-like in v0.7.10, but "OutputMode" is enum.
  // This works because 0 is "Raw" (cf OutNorm false) and 1 is "Calibrated" (cf OutNorm true).
  std::unordered_map<std::string, std::string> newNames{{"OutNorm", "OutputMode"}};
  _RenameKeys(config, newNames);
  // There are new parameters. If they're not included, then 0.7.12 is ok, but future ones might not be.
  config[kCalibrateInputParamName] = (double)kDefaultCalibrateInput;
  config[kInputCalibrationLevelParamName] = kDefaultInputCalibrationLevel;
  _UpdateConfigFrom_0_7_12(config);
}

int _GetConfigFrom_0_7_10(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{
    "Input", "Threshold", "Bass", "Middle", "Treble", "Output", "NoiseGateActive", "ToneStack", "OutNorm", "IRToggle"};
  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  // Then update:
  _UpdateConfigFrom_0_7_10(config);
  return pos;
}

// Earlier than 0.7.10 (Assumed to be 0.7.3-0.7.9)

void _UpdateConfigFrom_Earlier(nlohmann::json& config)
{
  std::unordered_map<std::string, std::string> newNames{{"Gate", "Threshold"}};
  _RenameKeys(config, newNames);
  _UpdateConfigFrom_0_7_10(config);
}

int _GetConfigFrom_Earlier(const iplug::IByteChunk& chunk, int startPos, nlohmann::json& config)
{
  std::vector<std::string> paramNames{
    "Input", "Gate", "Bass", "Middle", "Treble", "Output", "NoiseGateActive", "ToneStack", "OutNorm", "IRToggle"};

  int pos = _UnserializePathsAndExpectedKeys(chunk, startPos, config, paramNames);
  // Then update:
  _UpdateConfigFrom_Earlier(config);
  return pos;
}

//==============================================================================

int NeuralAmpModeler::_UnserializeStateWithKnownVersion(const iplug::IByteChunk& chunk, int startPos)
{
  // We already got through the header before calling this.
  int pos = startPos;

  // Get the version. A chunk that carries our header but no parsable version is
  // corrupt, not old: rejecting it here leaves the instance exactly as it was,
  // whereas the previous ChunkVersion(std::string) construction threw
  // std::invalid_argument out through the host's state callback.
  WDL_String wVersion;
  pos = volum::SafeGetStr(chunk, pos, wVersion);
  if (pos < 0)
    return -1;

  const std::string versionStr(wVersion.Get());
  volum::ChunkVersion version(0, 0, 0);
  if (!volum::TryParseChunkVersion(versionStr, version))
  {
    VOLUM_LOG("state", "rejecting chunk with unparsable version \"" + versionStr + "\"");
    return -1;
  }

  // Act accordingly
  nlohmann::json config;

  if (version >= volum::ChunkVersion(1, 2, 0))
  {
    // Frozen 1.2.2 prefix (93 doubles), not live kNumParams. Extra EParams are
    // restored from id-tail JSON after this read. A 1.2.2 plugin opening a
    // later save therefore still lands on the per-amp tail.
    std::vector<std::string> paramNames;
    paramNames.reserve(kVoLumChunkParamPrefixCount);
    for (int i = 0; i < kVoLumChunkParamPrefixCount; ++i)
      paramNames.push_back(GetParam(i)->GetName());
    pos = _UnserializePathsAndExpectedKeys(chunk, pos, config, paramNames);
  }
  else if (version >= volum::ChunkVersion(0, 9, 0))
  {
    pos = _GetConfigFrom_0_9_0(chunk, pos, config);
  }
  else if (version >= volum::ChunkVersion(0, 8, 3))
  {
    pos = _GetConfigFrom_0_8_3(chunk, pos, config);
  }
  else if (version >= volum::ChunkVersion(0, 8, 1))
  {
    pos = _GetConfigFrom_0_8_1(chunk, pos, config);
  }
  else if (volum::ChunkUses0700SerializedConfig(version))
  {
    pos = _GetConfigFrom_0_7_0(chunk, pos, config);
  }
  else if (volum::ChunkUses0600SerializedConfig(version))
  {
    pos = _GetConfigFrom_0_6_0(chunk, pos, config);
  }
  else if (volum::ChunkUses0500SerializedConfig(version))
  {
    pos = _GetConfigFrom_0_5_0(chunk, pos, config);
  }
  else if (volum::ChunkUses0715SerializedConfig(version))
  {
    pos = _GetConfigFrom_0_7_15(chunk, pos, config);
  }
  else if (version >= volum::ChunkVersion(0, 7, 14))
  {
    pos = _GetConfigFrom_0_7_14(chunk, pos, config);
  }
  else if (version >= volum::ChunkVersion(0, 7, 12))
  {
    pos = _GetConfigFrom_0_7_12(chunk, pos, config);
  }
  else if (version >= volum::ChunkVersion(0, 7, 10))
  {
    pos = _GetConfigFrom_0_7_10(chunk, pos, config);
  }
  else if (version >= volum::ChunkVersion(0, 7, 9))
  {
    pos = _GetConfigFrom_Earlier(chunk, pos, config);
  }
  else
  {
    // You shouldn't be here...
    assert(false);
  }
  VOLUM_LOG("chunk", "decoded state written by version " + versionStr + " (" + std::to_string(chunk.Size())
                       + " bytes, this build reads " + std::to_string(kVoLumChunkParamPrefixCount)
                       + " prefix params, kNumParams=" + std::to_string(kNumParams) + ")");
  // v0.9.0 migration: applied for ALL pre-0.9.0 chunks regardless of which
  // _GetConfigFrom_X_X_X path produced the dict above. Each pre-0.9.0 loader's per-version
  // _UpdateConfigFrom only chains backwards (predecessor), so this single call is what
  // brings the loaded config up to current schema (delay mode reorder + new EParams).
  if (!(version >= volum::ChunkVersion(0, 9, 0)))
    volum::MigrateDelayReverbToV0_9_0(config);
  if (volum::ShouldRemapOktaverbSubModeForChunkVersion(version))
    volum::MigrateOktaverbSubModeToV0_9_1(config);
  if (volum::ShouldRemapReverbMixForChunkVersion(version))
    volum::MigrateReverbMixToEqualPowerV0_9_3(config);

  // Every reader above returns a negative position when the chunk ran out mid-way.
  // Applying a config built from a short read means pushing a half-read project
  // onto the live rig - and a negative `pos` then makes `chunk.Size() - pos` one
  // byte larger than the chunk, so the per-amp section detectors report sections
  // that are not there. Reject before anything is applied, which is what the
  // version-parse failure above already promises: the instance is left as it was.
  if (pos < 0)
  {
    VOLUM_LOG("state", "rejecting truncated chunk written by version " + versionStr);
    return -1;
  }

  _UnserializeApplyConfig(config);
  // Master Volume / Mute sit past the frozen 93-param prefix and travel only in
  // id-tail JSON; reset to unity unmuted before probing the tail so legacy chunks
  // never inherit stale attenuation or mute from a previous instance state.
  GetParam(kMasterVolume)->Set(volum::kMasterVolumeDefaultDb);
  GetParam(kMasterMute)->Set(0.0);

  // VoLum: per-amp settings tail after serialized params (v0.7.15+ and VoLum 0.1.x)
  if (volum::ChunkUses0700SerializedConfig(version) || volum::ChunkUses0600SerializedConfig(version)
      || volum::ChunkUses0500SerializedConfig(version) || volum::ChunkUses0715SerializedConfig(version))
  {
    // SerializeParams wrote kNumParams doubles; now read the per-amp block.
    //
    // Everything below reads into copies and is committed only once the whole tail
    // has been read. A decoder returns a negative position when the chunk ran out,
    // and every later one runs from that negative position. A failed `Get` leaves
    // its destination alone, so the numbers survive - but every boolean is read into
    // a local carrying the decoder's own default and assigned afterwards,
    // unconditionally. A chunk truncated inside this tail therefore reset the noise
    // gate, EQ, pre-comp, PRE-capture and POST toggles of all fifteen amps plus the
    // lock flags, and the instance kept running with them and saved them back out -
    // although this function reported the load as failed.
    //
    // Rejecting outright is not an option here: ChunkUses0715SerializedConfig also
    // matches upstream NAM 0.7.15+ projects, which have no VoLum tail at all, so a
    // short read is a legitimate outcome for them. Leaving the members untouched
    // gives those chunks what they had before (a fresh instance is at its defaults
    // anyway) without letting a truncated VoLum chunk overwrite anything.
    volum::VoLumChunkSelection selection;
    const int selectionEnd = volum::GetVoLumChunkSelection(chunk, pos, selection);
    const bool haveSelection = selectionEnd >= 0;
    if (!haveSelection)
      VOLUM_LOG("state", "no readable per-amp tail in chunk written by version " + versionStr
                           + "; keeping the current per-amp scenes");
    pos = haveSelection ? selectionEnd : pos;

    const int remainingPerAmpBytes = haveSelection ? chunk.Size() - pos : 0;
    const bool hasPreAmpSettings = volum::ChunkHasExtendedPerAmpSettings(remainingPerAmpBytes, volum::kAmpCount);
    const bool hasDualAmpSettings = volum::ChunkHasDualAmpPerAmpSettings(remainingPerAmpBytes, volum::kAmpCount);
    const bool hasSupportPolaritySettings =
      volum::ChunkHasSupportPolarityPerAmpSettings(remainingPerAmpBytes, volum::kAmpCount);
    const bool hasPostPerAmpSettings = volum::ChunkHasPostPerAmpSettings(remainingPerAmpBytes, volum::kAmpCount);
    const bool hasPostSnapshotPerAmpSettings =
      volum::ChunkHasPostSnapshotPerAmpSettings(remainingPerAmpBytes, volum::kAmpCount);
    const bool hasPrePostLockFlags = volum::ChunkHasPrePostLockFlags(remainingPerAmpBytes, volum::kAmpCount);
    // hasPrePostLockSnapshots is computed AFTER the lock flags are read so we
    // know exactly how many extra bytes to expect. Done below.

    auto pendingAmpSettings = mVolumAmpSettings;
    bool pendingPreLocked = false;
    bool pendingPostLocked = false;
    auto pendingLockedPre = mVolumLiveLockedPre;
    auto pendingLockedPost = mVolumLiveLockedPost;

    for (int i = 0; haveSelection && i < volum::kAmpCount; i++)
    {
      auto& s = pendingAmpSettings[i];
      pos = volum::GetLegacyPerAmpSettings(chunk, pos, s);
      if (hasPreAmpSettings)
      {
        pos = volum::GetExtendedPerAmpSettings(chunk, pos, s, version >= volum::ChunkVersion(0, 8, 1));
        if (volum::ShouldResetPreCaptureSlotsForChunkVersion(version))
          volum::ResetPreCaptureSlots(s);
      }
      if (hasDualAmpSettings)
        pos = volum::GetDualAmpPerAmpSettings(chunk, pos, s, hasSupportPolaritySettings);
      if (hasPostPerAmpSettings)
        pos = volum::GetPostPerAmpSettings(chunk, pos, s, hasPostSnapshotPerAmpSettings);
      // hasPostPerAmpSettings == false: legacy chunk pre-dating per-amp POST. Per
      // user policy "we don't have to migrate, we can reset", postValid stays at the
      // struct default (false), so _VolumRestoreFromSettings initializes a meaningful
      // factory POST scene instead of inheriting the previously selected amp.
    }

    if (haveSelection && pos >= 0 && hasPrePostLockFlags)
      pos = volum::GetPrePostLockFlags(chunk, pos, pendingPreLocked, pendingPostLocked);

    // Live lock snapshots are appended after the flags iff the corresponding
    // lock is engaged. Older 1.0.1-dev chunks may have flags without snapshots;
    // detect that case and skip the snapshot read (live PRE/POST then come up
    // empty exactly like before — pre-existing limitation, not a new regression).
    if (haveSelection && pos >= 0
        && volum::ChunkHasPrePostLockSnapshots(
          remainingPerAmpBytes, volum::kAmpCount, pendingPreLocked, pendingPostLocked))
    {
      pos = volum::GetPrePostLockSnapshots(
        chunk, pos, pendingPreLocked, pendingPostLocked, pendingLockedPre, pendingLockedPost);
    }

    const bool perAmpTailComplete = haveSelection && pos >= 0;
    if (perAmpTailComplete)
    {
      mVolumAmpIdx = selection.ampIdx;
      mVolumSpeakerIdx = selection.speakerIdx;
      mVolumChannelIdx = selection.channelIdx;
      mVolumAmpSettings = pendingAmpSettings;
      mVolumPreLocked = pendingPreLocked;
      mVolumPostLocked = pendingPostLocked;
      mVolumLiveLockedPre = pendingLockedPre;
      mVolumLiveLockedPost = pendingLockedPost;
    }
    else if (haveSelection)
    {
      VOLUM_LOG("state", "chunk written by version " + versionStr
                           + " is truncated inside the per-amp tail; keeping the current per-amp scenes");
    }

    // VoLum 1.2.0 id tail (sentinel-probed; absent on <=1.1.0 chunks). Restores
    // the per-amp custom IR cab + custom support refs into the scenes BEFORE
    // _VolumRestoreFromSettings so the active amp's IR/support resolve on load.
    volum::ChunkIdTail idTail;
    int idTailPos = pos;
    // There is no id tail behind a tail that did not read: probing from a negative
    // position would search the chunk from the wrong offset.
    const bool haveIdTail =
      perAmpTailComplete && volum::TryGetChunkIdTail(chunk, pos, chunk.Size(), idTail, &idTailPos);
    if (haveIdTail)
    {
      pos = idTailPos;
      auto applyPitchTail = [](const volum::PitchTail& p, volum::VoLumAmpSettings& s) {
        volum::ApplyPitchTailToSettings(p, s);
      };
      auto applyDelayTail = [](const volum::DelayTail& d, volum::VoLumAmpSettings& s) {
        if (!d.present)
          return;
        s.postDelaySync = d.sync;
        s.postDelayDivision = std::clamp(d.division, 0, volum::kVoLumTremoloDivisionCount - 1);
      };
      auto applyTremoloTail = [](const volum::TremoloTail& t, volum::VoLumAmpSettings& s) {
        if (!t.present)
          return;
        s.postTremoloActive = t.active;
        s.postTremoloMode = std::clamp(t.mode, 0, volum::kVoLumTremoloModeCount - 1);
        s.postTremoloRate = std::clamp(t.rate, 0.1, 20.0);
        s.postTremoloDepth = std::clamp(t.depth, 0.0, 1.0);
        s.postTremoloShape = std::clamp(t.shape, 0.0, 1.0);
        s.postTremoloMix = std::clamp(t.mix, 0.0, 1.0);
        s.postTremoloCrossover = std::clamp(t.crossover, 200.0, 2000.0);
        s.postTremoloSync = t.sync;
        s.postTremoloDivision = std::clamp(t.division, 0, volum::kVoLumTremoloDivisionCount - 1);
        for (int m = 0; m < volum::kVoLumTremoloModeCount; ++m)
        {
          s.postTremoloModes[m].rate = std::clamp(t.modes[m].rate, 0.1, 20.0);
          s.postTremoloModes[m].depth = std::clamp(t.modes[m].depth, 0.0, 1.0);
          s.postTremoloModes[m].shape = std::clamp(t.modes[m].shape, 0.0, 1.0);
          s.postTremoloModes[m].mix = std::clamp(t.modes[m].mix, 0.0, 1.0);
          s.postTremoloModes[m].crossover = std::clamp(t.modes[m].crossover, 200.0, 2000.0);
        }
      };
      auto applyChorusTail = [](const volum::ChorusTail& c, volum::VoLumAmpSettings& s) {
        volum::ApplyChorusTailToSettings(c, s);
      };
      for (int i = 0; i < volum::kAmpCount; ++i)
      {
        mVolumAmpSettings[i].activeIrId = idTail.perAmpIrId[i];
        mVolumAmpSettings[i].supportActiveIrId = idTail.perAmpSupportIrId[i];
        mVolumAmpSettings[i].supportCustomId = idTail.perAmpSupportId[i];
        mVolumAmpSettings[i].supportCustomSlot = idTail.perAmpSupportSlot[i];
        mVolumAmpSettings[i].supportCustomChannel = idTail.perAmpSupportChannel[i];
        applyPitchTail(idTail.perAmpPitch[i], mVolumAmpSettings[i]);
        applyTremoloTail(idTail.perAmpTremolo[i], mVolumAmpSettings[i]);
        applyDelayTail(idTail.perAmpDelay[i], mVolumAmpSettings[i]);
        applyChorusTail(idTail.perAmpChorus[i], mVolumAmpSettings[i]);
      }
      applyPitchTail(idTail.lockedPrePitch, mVolumLiveLockedPre);
      applyTremoloTail(idTail.lockedPostTremolo, mVolumLiveLockedPost);
      applyDelayTail(idTail.lockedPostDelay, mVolumLiveLockedPost);
      mVolumMidiChannel.store(idTail.midiCh);
      mVolumMidiRecallCc.store(idTail.midiRecallCc);
      applyChorusTail(idTail.lockedPostChorus, mVolumLiveLockedPost);
      mVolumActivePresetId = idTail.activePresetId;
      mVolumUiMode = volum::UiModeFromString(idTail.uiMode);
      // 1.3.0: the project's own custom-amp scenes. Installed before the custom
      // re-focus below, which reads them through _VolumCustomScene. An older chunk
      // has none, and the first focus then migrates whatever the pre-1.3.0 shared
      // library still holds for that amp. A current-schema tail with an empty map is
      // authoritative and clears scenes left over in this instance.
      if (idTail.customScenesPresent)
        mVolumCustomScenes = idTail.customScenes;
      if (idTail.masterPresent)
      {
        GetParam(kMasterVolume)->Set(idTail.masterVolumeDb);
        GetParam(kMasterMute)->Set(idTail.masterMute ? 1.0 : 0.0);
      }
    }

    // Scoped rather than assigned: UnserializeState now catches exceptions instead
    // of letting them reach the host, and a throw between these two points used to
    // leave the flag false for the life of the instance. That silently switches off
    // SUPPORT/PRE model loading, latency reporting, settings persistence and
    // preset-dirty tracking - a quieter failure than the crash it replaced.
    //
    // The binary per-amp block always describes a factory amp, so the previous
    // state's custom focus is dropped first; a valid id-tail custom selection is
    // re-focused below.
    mVolumCustomMainIdx = -1;
    {
      struct InitCompleteScope
      {
        bool& flag;
        explicit InitCompleteScope(bool& f)
        : flag(f)
        {
          flag = false;
        }
        ~InitCompleteScope() { flag = true; }
      } initScope(mVolumInitComplete);
      _VolumRestoreFromSettings(mVolumAmpIdx);
      _VolumApplyLiveLockSnapshots();
      _VolumRefreshChannels();
      mVolumNeedsLoad.store(true);
    }

    // Seed the deferred editor-open restore with the CHUNK's selection so
    // OnUIOpen -> _VolumRestoreSessionSelection re-applies THIS project's custom
    // amp/preset to the freshly built UI. The constructor already primed these
    // members from volum-settings.json (the machine-global last pick); for a
    // plugin that source is wrong, so the chunk wins - even when empty (a
    // factory-amp project must not resurrect the settings' custom amp). That holds
    // without an id tail too: a chunk that predates it is a factory-amp project.
    // Resetting the one-shot guard lets the restore run again after this state
    // load. This fixes "VST3/AU reopen drops the focused custom amp" (the immediate
    // select below only reaches the UI when an editor already exists at load time).
    const volum::RestoreSelection chunkSelection =
      haveIdTail ? volum::RestoreSelection{idTail.customMainId, idTail.activePresetId} : volum::RestoreSelection{};
    const volum::RestoreSelection restored = volum::ResolveRestoreSelection(
      /*loadedFromChunk=*/true, chunkSelection, {mVolumRestoreCustomMainId, mVolumRestorePresetId});
    mVolumRestoreCustomMainId = restored.customMainId;
    mVolumRestorePresetId = restored.activePresetId;
    mVolumDidRestorePresetSelection = false;

    // After base restore, re-focus a custom MAIN amp recorded in the id tail so
    // its scene + cabs + .nam load (the binary per-amp array only covers factory
    // amps). Custom support is resolved by _VolumApplyAmpSettings from the
    // restored scene's supportCustomId.
    if (!haveIdTail)
    {
      // Presets did not exist in this chunk schema. Do not leave a custom amp's
      // label/baseline behind after the authoritative factory selection lands.
      mVolumActivePresetId.clear();
      mVolumHasRecalledSnapshot = false;
      // Neither did PLAY: the project reopens where it was made.
      mVolumUiMode = volum::UiMode::Build;
    }
    else
    {
      VOLUM_LOG("chunk", "id tail: customMain='" + restored.customMainId + "' preset='" + restored.activePresetId
                           + "' ampIdx=" + std::to_string(mVolumAmpIdx));

      const int cmi = volum::custom::CustomAmpIndexById(idTail.customMainId);
      if (cmi >= 0)
        _VolumSelectCustomAmp(cmi); // applies the custom scene + cabs + .nam load
      _VolumSyncPresetOwner(); // publish the focused amp's owner key (also clears preset)
      // Restore the active-preset label if it still exists in this amp's bank.
      // The dirty baseline must be the preset's STORED content, not the restored
      // live scene: a project saved with unsaved edits on top of a preset must
      // reopen as dirty (mirrors the standalone session-restore fix).
      if (!idTail.activePresetId.empty())
      {
        if (const auto* factory = volum::FindFactoryPresetById(mVolumFactoryPresets, idTail.activePresetId))
        {
          mVolumActivePresetId = factory->id;
          mVolumRecalledSnapshot = factory->settings;
          mVolumHasRecalledSnapshot = true;
          _VolumRememberActivePreset();
        }
        else
        {
          const auto& banks = volum::content::GlobalContentStore().reg().presetBanks;
          auto it = banks.find(_VolumActiveOwnerKey());
          if (it != banks.end())
            for (const auto& pr : it->second)
              if (pr.id == idTail.activePresetId)
              {
                mVolumActivePresetId = pr.id;
                mVolumRecalledSnapshot = pr.settings;
                mVolumHasRecalledSnapshot = true;
                _VolumRememberActivePreset();
                break;
              }
        }
      }
      mVolumLastRecalledPlaySlot = idTail.lastPlaySlot;
      _VolumRefreshPresetBar();
    }
  }

  mVolumCompareHistory.OnMainInitialized(_VolumCurrentAmpRef());
  _VolumInitSupportCompareFromLiveState();

  // Hosts also load state into an editor that is already open - project load with the
  // window up, undo, host preset switching - and that path never reached the applier,
  // so the cab row kept describing the state the chunk just replaced.
  //
  // The rig above is already applied; only the controls are left. UnserializeState
  // runs this under the host restore gate, so every applier skipped the live
  // IGraphics tree (amp list, hero, cab row, channel stepper, preset bar) on the
  // host's thread. Flag a resync instead of touching it: OnIdle is this plug-in's
  // UI-thread pump, and OnUIOpen re-derives the same controls once they exist.
  mVolumUiSyncPending.store(true);

  return pos;
}

int NeuralAmpModeler::_UnserializeStateWithUnknownVersion(const iplug::IByteChunk& chunk, int startPos)
{
  nlohmann::json config;
  int pos = _GetConfigFrom_Earlier(chunk, startPos, config);
  // Same rule as the versioned path: a short read leaves every parameter it never
  // reached at this reader's own default, and applying that pushes a half-read
  // project onto the live rig. Here there is not even a version to blame it on -
  // the chunk had no VoLum header - so a failed read is reported, not applied.
  if (pos < 0)
  {
    VOLUM_LOG("state", "rejecting truncated headerless chunk");
    return -1;
  }
  _UnserializeApplyConfig(config);
  GetParam(kMasterVolume)->Set(volum::kMasterVolumeDefaultDb);
  GetParam(kMasterMute)->Set(0.0);
  // Headerless NAM-era chunks carry parameters only, so there is no per-amp rig block
  // to apply. They still authoritatively mean "no custom VoLum amp": a chunk this
  // old must not inherit volum-settings.json's machine-global custom amp.
  mVolumCustomMainIdx = -1;
  mVolumRestoreCustomMainId.clear();
  mVolumRestorePresetId.clear();
  mVolumDidRestorePresetSelection = false;
  mVolumActivePresetId.clear();
  mVolumHasRecalledSnapshot = false;
  mVolumUiMode = volum::UiMode::Build;
  mVolumUiSyncPending.store(true);
  return pos;
}
