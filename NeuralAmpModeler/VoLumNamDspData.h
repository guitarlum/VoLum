#pragma once

// VoLum: fill nam::dspData from a .nam without building a DSP, and pick which
// sibling captures to prefetch so an 8-entry LRU never evicts the model just
// loaded. Used by the loader thread (VoLumLoader.inc.cpp) and its doctests.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../NeuralAmpModelerCore/NAM/get_dsp.h"
#include "../NeuralAmpModelerCore/NAM/lstm.h"
#include "../NeuralAmpModelerCore/NAM/model_config.h"
#include "../NeuralAmpModelerCore/NAM/slimmable.h"
#include "VoLumCustomModel.h"

namespace volum
{
namespace nam_cache
{

// One instance's working set in the shared cache (VoLumSharedDspCache.h): the
// loaded model plus its prefetched siblings.
inline constexpr size_t kDspCacheMaxEntries = 8;
inline constexpr size_t kPrefetchMaxEntries = kDspCacheMaxEntries - 1;

// Mirror NeuralAmpModelerCore/NAM/get_dsp.cpp get_dsp(path, conf) fill of
// returnedConfig (exists check, istream >> j, version check, field copy) without
// the discarded create_dsp / get_dsp(dspData&) builds. Translates JSON and
// version-parse exceptions to std::runtime_error so callers never see uncaught
// non-runtime_error exceptions on corrupt files.
inline void FillDspDataFromNamFile(const std::filesystem::path& configFilename, nam::dspData& out)
{
  try
  {
    if (!std::filesystem::exists(configFilename))
      throw std::runtime_error("Config file doesn't exist!\n");
    std::ifstream i(configFilename);
    nlohmann::json j;
    i >> j;

    if (!j.is_object())
      throw std::runtime_error("Corrupted model file: root JSON value must be an object.");

    nam::verify_config_version(j.at("version").get<std::string>());

    auto weightsIt = j.find("weights");
    if (weightsIt == j.end())
      throw std::runtime_error("Corrupted model file is missing weights.");

    out.version = j.at("version").get<std::string>();
    out.architecture = j.at("architecture").get<std::string>();
    out.config = j.at("config");
    out.metadata = j.value("metadata", nlohmann::json());
    out.weights = weightsIt->get<std::vector<float>>();
    out.expected_sample_rate = nam::get_sample_rate_from_nam_file(j);
  }
  catch (const std::runtime_error&)
  {
    throw;
  }
  catch (const std::exception& e)
  {
    throw std::runtime_error(e.what());
  }
}

// NAMCore's upstream default before VoLum lowered NAM_DEFAULT_MAX_BUFFER_SIZE
// to 128 to avoid retaining 13 MiB of prewarm buffers per A2 WaveNet model.
inline constexpr int kLegacyNamDefaultMaxBufferSize = 4096;

inline int RoundedPrewarmCount(int prewarmSamples, int blockSize)
{
  if (prewarmSamples <= 0)
    return 0;
  const int64_t b = std::max(blockSize, 1);
  return static_cast<int>(((static_cast<int64_t>(prewarmSamples) + b - 1) / b) * b);
}

inline int LegacyPrewarmRemainder(int prewarmSamples, int currentDefaultMaxBufferSize = NAM_DEFAULT_MAX_BUFFER_SIZE)
{
  const int legacy = RoundedPrewarmCount(prewarmSamples, kLegacyNamDefaultMaxBufferSize);
  const int actual = RoundedPrewarmCount(prewarmSamples, currentDefaultMaxBufferSize);
  return legacy > actual ? (legacy - actual) : 0;
}

inline int LstmPrewarmSamples(double expectedSampleRate)
{
  const int rawPrewarm = std::isfinite(expectedSampleRate) ? static_cast<int>(0.5 * expectedSampleRate) : 0;
  return rawPrewarm <= 0 ? 1 : rawPrewarm;
}

// nam::DSP::prewarm() rounds PrewarmSamples() up to whole mMaxBufferSize blocks,
// and nam::lstm::LSTM retains recurrent state across Reset(). Return how many
// additional zero samples a top-level LSTM needs after nam::get_dsp() so its
// startup prewarm count matches the legacy 4096-frame default.
inline int LegacyLstmPrewarmRemainder(double expectedSampleRate,
                                      int currentDefaultMaxBufferSize = NAM_DEFAULT_MAX_BUFFER_SIZE)
{
  return LegacyPrewarmRemainder(LstmPrewarmSamples(expectedSampleRate), currentDefaultMaxBufferSize);
}

inline void FeedPrewarmZeros(nam::DSP& dsp, int numZeros, int chunkSize = NAM_DEFAULT_MAX_BUFFER_SIZE)
{
  if (numZeros <= 0)
    return;
  const int inChannels = dsp.NumInputChannels();
  const int outChannels = dsp.NumOutputChannels();
  const int step = std::max(chunkSize, 1);

  std::vector<std::vector<NAM_SAMPLE>> inputBuffers(
    static_cast<size_t>(inChannels), std::vector<NAM_SAMPLE>(static_cast<size_t>(step), 0));
  std::vector<std::vector<NAM_SAMPLE>> outputBuffers(
    static_cast<size_t>(outChannels), std::vector<NAM_SAMPLE>(static_cast<size_t>(step), 0));
  std::vector<NAM_SAMPLE*> inputPtrs(static_cast<size_t>(inChannels));
  std::vector<NAM_SAMPLE*> outputPtrs(static_cast<size_t>(outChannels));
  for (int ch = 0; ch < inChannels; ++ch)
    inputPtrs[static_cast<size_t>(ch)] = inputBuffers[static_cast<size_t>(ch)].data();
  for (int ch = 0; ch < outChannels; ++ch)
    outputPtrs[static_cast<size_t>(ch)] = outputBuffers[static_cast<size_t>(ch)].data();

  int remaining = numZeros;
  while (remaining > 0)
  {
    const int n = std::min(remaining, step);
    dsp.process(inputPtrs.data(), outputPtrs.data(), n);
    remaining -= n;
  }
}

namespace detail
{
struct ModelPrewarmInfo
{
  bool containsLstm = false;
  int prewarmSamples = 0; // mirrors DSP::PrewarmSamples()
  int creationExtraZeros = 0; // missing zeros from nam::get_dsp()
  int prewarmExtraZeros = 0; // missing zeros per subsequent prewarm() at DEFAULT
  int containerDepth = 0; // nested ContainerModel levels above the active leaf
};

// Mirrors WaveNet::WaveNet() + LayerArray::get_receptive_field() + Head::receptive_field()
// in NeuralAmpModelerCore/NAM/wavenet/model.cpp.
inline int WaveNetPrewarmSamplesFromConfig(const nlohmann::json& modelCfg, int condPrewarmSamples)
{
  int prewarm = condPrewarmSamples;
  if (modelCfg.contains("layers") && modelCfg["layers"].is_array())
  {
    for (const auto& lc : modelCfg["layers"])
    {
      if (!lc.contains("dilations") || !lc["dilations"].is_array())
        continue;
      const auto& dilations = lc["dilations"];
      const bool hasKernelSizes = lc.contains("kernel_sizes") && lc["kernel_sizes"].is_array();
      const int singleKernelSize = hasKernelSizes ? 0 : lc.value("kernel_size", 1);
      for (size_t i = 0; i < dilations.size(); ++i)
      {
        const int d = dilations[i].get<int>();
        const int k = hasKernelSizes ? lc["kernel_sizes"][i].get<int>() : singleKernelSize;
        prewarm += d * (k - 1);
      }
      int headKernelSize = 1;
      if (lc.contains("head") && lc["head"].is_object())
        headKernelSize = lc["head"].value("kernel_size", 1);
      prewarm += headKernelSize - 1;
    }
  }
  if (modelCfg.contains("head") && modelCfg["head"].is_object())
  {
    const auto& hj = modelCfg["head"];
    if (hj.contains("kernel_sizes") && hj["kernel_sizes"].is_array())
    {
      for (const auto& ks : hj["kernel_sizes"])
        prewarm += ks.get<int>() - 1;
    }
  }
  return prewarm;
}

inline bool IsSlimmableWavenetConfig(const std::string& architecture, const nlohmann::json& config)
{
  if (architecture == "SlimmableWavenet")
    return true;
  if (architecture != "WaveNet" || !config.is_object() || !config.contains("layers") || !config["layers"].is_array())
    return false;
  for (const auto& lc : config["layers"])
  {
    if (lc.contains("slimmable") && lc["slimmable"].is_object()
        && lc["slimmable"].value("method", "") == "slice_channels_uniform")
      return true;
  }
  return false;
}

inline bool HasUnforwardedNestedBufferCap(const std::string& architecture, const nlohmann::json& config,
                                          bool insideConditionDsp = false)
{
  if (architecture == "SlimmableContainer")
  {
    if (insideConditionDsp)
      return true;
    if (!config.is_object() || !config.contains("submodels") || !config["submodels"].is_array())
      return false;
    for (const auto& entry : config["submodels"])
    {
      if (!entry.is_object() || !entry.contains("model") || !entry["model"].is_object())
        continue;
      const auto& sub = entry["model"];
      if (sub.contains("architecture") && sub.contains("config")
          && HasUnforwardedNestedBufferCap(sub["architecture"].get<std::string>(), sub["config"], false))
        return true;
    }
    return false;
  }
  if (IsSlimmableWavenetConfig(architecture, config))
  {
    if (insideConditionDsp)
      return true;
    const nlohmann::json& modelCfg = (architecture == "SlimmableWavenet" && config.is_object()
                                      && config.contains("model") && config["model"].is_object())
                                       ? config["model"]
                                       : config;
    if (modelCfg.is_object() && modelCfg.contains("condition_dsp") && modelCfg["condition_dsp"].is_object())
    {
      const auto& cond = modelCfg["condition_dsp"];
      if (cond.contains("architecture") && cond.contains("config"))
        return HasUnforwardedNestedBufferCap(cond["architecture"].get<std::string>(), cond["config"], true);
    }
    return false;
  }
  if (architecture == "WaveNet" && config.is_object() && config.contains("condition_dsp")
      && config["condition_dsp"].is_object())
  {
    const auto& cond = config["condition_dsp"];
    if (cond.contains("architecture") && cond.contains("config"))
      return HasUnforwardedNestedBufferCap(cond["architecture"].get<std::string>(), cond["config"], true);
  }
  return false;
}

inline void ExtractSlimmableWavenetChannels(const nlohmann::json& modelCfg, std::vector<int>& outOriginalChannels,
                                            std::vector<std::vector<int>>& outPerArrayAllowed)
{
  outOriginalChannels.clear();
  outPerArrayAllowed.clear();
  if (!modelCfg.is_object() || !modelCfg.contains("layers") || !modelCfg["layers"].is_array())
    return;
  for (const auto& lc : modelCfg["layers"])
  {
    const int channels = lc.value("channels", 0);
    outOriginalChannels.push_back(channels);
    std::vector<int> allowed;
    if (lc.contains("slimmable") && lc["slimmable"].is_object()
        && lc["slimmable"].value("method", "") == "slice_channels_uniform")
    {
      const auto& slimCfg = lc["slimmable"];
      if (slimCfg.contains("kwargs") && slimCfg["kwargs"].is_object() && slimCfg["kwargs"].contains("allowed_channels")
          && slimCfg["kwargs"]["allowed_channels"].is_array())
      {
        for (const auto& ch : slimCfg["kwargs"]["allowed_channels"])
          allowed.push_back(ch.get<int>());
      }
      else
      {
        for (int c = 1; c <= channels; ++c)
          allowed.push_back(c);
      }
    }
    outPerArrayAllowed.push_back(std::move(allowed));
  }
}

inline std::vector<int> ResolveSlimmableWavenetChannels(double ratio, const std::vector<int>& originalChannels,
                                                        const std::vector<std::vector<int>>& perArrayAllowed)
{
  std::vector<int> target(originalChannels.size());
  for (size_t i = 0; i < originalChannels.size(); ++i)
  {
    const auto& allowed = perArrayAllowed[i];
    if (allowed.empty())
    {
      target[i] = originalChannels[i];
    }
    else
    {
      const int idx = std::clamp(static_cast<int>(std::floor(ratio * static_cast<double>(allowed.size()))), 0,
                                 static_cast<int>(allowed.size()) - 1);
      target[i] = allowed[static_cast<size_t>(idx)];
    }
  }
  return target;
}

inline ModelPrewarmInfo InspectModelPrewarm(const std::string& architecture, const nlohmann::json& config,
                                            double expectedSampleRate, int currentDefaultMaxBufferSize);

inline ModelPrewarmInfo InspectModelJson(const nlohmann::json& modelJson, int currentDefaultMaxBufferSize)
{
  if (!modelJson.is_object() || !modelJson.contains("architecture") || !modelJson.contains("config"))
    return {};
  const std::string arch = modelJson["architecture"].get<std::string>();
  const double sr = nam::get_sample_rate_from_nam_file(modelJson);
  return InspectModelPrewarm(arch, modelJson["config"], sr, currentDefaultMaxBufferSize);
}

inline ModelPrewarmInfo InspectModelPrewarm(const std::string& architecture, const nlohmann::json& config,
                                            double expectedSampleRate, int currentDefaultMaxBufferSize)
{
  if (architecture == "LSTM")
  {
    const int prewarm = LstmPrewarmSamples(expectedSampleRate);
    const int rem = LegacyPrewarmRemainder(prewarm, currentDefaultMaxBufferSize);
    return {true, prewarm, rem, rem};
  }
  if (architecture == "WaveNet" || architecture == "SlimmableWavenet")
  {
    const nlohmann::json& modelCfg = (architecture == "SlimmableWavenet" && config.is_object()
                                      && config.contains("model") && config["model"].is_object())
                                       ? config["model"]
                                       : config;
    if (!modelCfg.is_object() || !modelCfg.contains("condition_dsp") || !modelCfg["condition_dsp"].is_object())
      return {};
    const ModelPrewarmInfo cond = InspectModelJson(modelCfg["condition_dsp"], currentDefaultMaxBufferSize);
    if (!cond.containsLstm)
      return {};
    const int wnPrewarm = WaveNetPrewarmSamplesFromConfig(modelCfg, cond.prewarmSamples);
    const int wnRem = LegacyPrewarmRemainder(wnPrewarm, currentDefaultMaxBufferSize);
    return {true, wnPrewarm, cond.creationExtraZeros + wnRem, wnRem};
  }
  if (architecture == "SlimmableContainer")
  {
    if (!config.is_object() || !config.contains("submodels") || !config["submodels"].is_array()
        || config["submodels"].empty())
      return {};
    bool anyLstm = false;
    ModelPrewarmInfo lastInfo{};
    for (const auto& entry : config["submodels"])
    {
      if (!entry.is_object() || !entry.contains("model"))
        continue;
      lastInfo = InspectModelJson(entry["model"], currentDefaultMaxBufferSize);
      if (lastInfo.containsLstm)
        anyLstm = true;
    }
    if (!anyLstm)
      return {};
    // ContainerModel::PrewarmSamples() returns 0; create_dsp calls container->prewarm()
    // which prewarms the default active (last) submodel a second time at DEFAULT.
    return {true, 0, lastInfo.creationExtraZeros + lastInfo.prewarmExtraZeros, lastInfo.prewarmExtraZeros,
            1 + lastInfo.containerDepth};
  }
  return {};
}
} // namespace detail

// Tracks remaining legacy 4096-block prewarm work for models containing an LSTM
// inside SlimmableContainer or SlimmableWavenet across SetSlimmableSize / Reset,
// plus any nested buffer-size cap required by Core wrappers that do not forward
// SetMaxBufferSize (e.g. WaveNet -> condition_dsp(SlimmableContainer)).
// Inactive (zero cost) for ordinary non-LSTM models.
struct LegacyLstmPrewarmPlan
{
  struct SubmodelState
  {
    double maxValue = 1.0;
    int prewarmExtraZeros = 0;
    int pendingExtraZeros = 0;
    int childContainerDepth = 0;
    int cappedResetPrewarmSamples = 0;
    bool primed = false;
  };

  bool active = false;
  bool isContainer = false;
  bool isSlimmableWavenet = false;
  int maxEncapsulatedBlockSizeCap = 0;
  int cappedResetPrewarmSamples = 0;
  int slimmableWavenetCondExtraZeros = 0;
  bool slimmableWavenetPendingCondExtra = false;
  std::vector<int> slimmableWavenetOriginalChannels;
  std::vector<std::vector<int>> slimmableWavenetAllowedChannels;
  std::vector<int> slimmableWavenetCurrentChannels;
  std::vector<int> slimmableWavenetPendingChannels;
  std::vector<SubmodelState> submodels;
  size_t activeIndex = 0;

  void OnSetSlimmableSize(nam::DSP& dsp, double val, int currentEncapsulatedBlockSize)
  {
    if (!active)
      return;
    if (isContainer && !submodels.empty())
    {
      size_t targetIndex = submodels.size() - 1;
      for (size_t i = 0; i < submodels.size(); ++i)
      {
        if (val < submodels[i].maxValue)
        {
          targetIndex = i;
          break;
        }
      }
      if (targetIndex == activeIndex)
        return;
      auto& sub = submodels[targetIndex];
      if (currentEncapsulatedBlockSize <= 0)
      {
        // ContainerModel::SetSlimmableSize ran ResetAndPrewarm(sr, 0), which
        // executed (childContainerDepth + 2) prewarm() passes at DEFAULT.
        sub.pendingExtraZeros += (2 + sub.childContainerDepth) * sub.prewarmExtraZeros;
        sub.primed = false;
      }
      else
      {
        // ContainerModel::SetSlimmableSize ran ResetAndPrewarm(sr, hostBlock);
        // any nested ContainerModel levels inside an unprimed child each ran
        // one DSP::Reset -> prewarm() at DEFAULT before reaching the leaf.
        if (!sub.primed)
          sub.pendingExtraZeros += sub.childContainerDepth * sub.prewarmExtraZeros;
        sub.primed = true;
      }
      const int chunk = currentEncapsulatedBlockSize > 0 ? currentEncapsulatedBlockSize : NAM_DEFAULT_MAX_BUFFER_SIZE;
      FeedPrewarmZeros(dsp, sub.pendingExtraZeros, chunk);
      sub.pendingExtraZeros = 0;
      activeIndex = targetIndex;
    }
    else if (isSlimmableWavenet && slimmableWavenetCondExtraZeros > 0 && !slimmableWavenetOriginalChannels.empty())
    {
      auto target =
        detail::ResolveSlimmableWavenetChannels(val, slimmableWavenetOriginalChannels, slimmableWavenetAllowedChannels);
      if (target == slimmableWavenetCurrentChannels)
      {
        slimmableWavenetPendingChannels.clear();
        slimmableWavenetPendingCondExtra = false;
        return;
      }
      if (target == slimmableWavenetPendingChannels)
        return;
      if (currentEncapsulatedBlockSize > 0)
      {
        // FeedPrewarmZeros calls dsp.process(), which promotes the staged
        // SlimmableWavenet rebuild and warms its freshly created condition_dsp.
        FeedPrewarmZeros(dsp, slimmableWavenetCondExtraZeros, currentEncapsulatedBlockSize);
        slimmableWavenetCurrentChannels = std::move(target);
        slimmableWavenetPendingChannels.clear();
        slimmableWavenetPendingCondExtra = false;
      }
      else
      {
        slimmableWavenetPendingChannels = std::move(target);
        slimmableWavenetPendingCondExtra = true;
      }
    }
  }

  void BeforeReset(nam::DSP& dsp)
  {
    if (!active || !isContainer || activeIndex >= submodels.size())
      return;
    auto& sub = submodels[activeIndex];
    if (!sub.primed)
    {
      // Each nested ContainerModel::Reset runs DSP::Reset -> prewarm() BEFORE
      // forwarding Reset(sr, hostBlock) to its child, so (1 + childContainerDepth)
      // prewarm() passes still run at NAM_DEFAULT_MAX_BUFFER_SIZE.
      FeedPrewarmZeros(dsp, (1 + sub.childContainerDepth) * sub.prewarmExtraZeros, NAM_DEFAULT_MAX_BUFFER_SIZE);
      sub.primed = true;
    }
  }

  void AfterReset(nam::DSP& dsp, int rawEncapsulatedBlockSize, int effectiveEncapsulatedBlockSize,
                  bool singlePrewarmReset = false)
  {
    if (active && isSlimmableWavenet && slimmableWavenetPendingCondExtra)
    {
      slimmableWavenetPendingCondExtra = false;
      slimmableWavenetCurrentChannels = std::move(slimmableWavenetPendingChannels);
      slimmableWavenetPendingChannels.clear();
      FeedPrewarmZeros(dsp, slimmableWavenetCondExtraZeros, effectiveEncapsulatedBlockSize);
    }
    if (effectiveEncapsulatedBlockSize > 0 && effectiveEncapsulatedBlockSize < rawEncapsulatedBlockSize)
    {
      const int prewarmSamples = (isContainer && activeIndex < submodels.size())
                                   ? submodels[activeIndex].cappedResetPrewarmSamples
                                   : cappedResetPrewarmSamples;
      if (prewarmSamples > 0)
      {
        const int passes = singlePrewarmReset ? 1 : 2;
        const int uncapped = RoundedPrewarmCount(prewarmSamples, rawEncapsulatedBlockSize);
        const int capped = RoundedPrewarmCount(prewarmSamples, effectiveEncapsulatedBlockSize);
        if (uncapped > capped)
          FeedPrewarmZeros(dsp, passes * (uncapped - capped), effectiveEncapsulatedBlockSize);
      }
    }
  }
};

// Feed construction-time missing legacy 4096-block prewarm zeros to a freshly
// constructed model (top-level LSTM, WaveNet/SlimmableWavenet with LSTM
// condition_dsp, or SlimmableContainer with any LSTM submodel) and return the
// plan needed for subsequent SetSlimmableSize / Reset transitions.
// No-op (returns inactive plan) for ordinary non-LSTM models.
inline LegacyLstmPrewarmPlan FinishLegacyLstmPrewarm(nam::DSP* dsp, const nam::dspData& conf)
{
  LegacyLstmPrewarmPlan plan;
  if (!dsp)
    return plan;

  if (detail::HasUnforwardedNestedBufferCap(conf.architecture, conf.config))
    plan.maxEncapsulatedBlockSizeCap = NAM_DEFAULT_MAX_BUFFER_SIZE;

  if (conf.architecture == "SlimmableContainer")
  {
    if (!conf.config.is_object() || !conf.config.contains("submodels") || !conf.config["submodels"].is_array()
        || conf.config["submodels"].empty())
      return plan;
    bool anyLstm = false;
    plan.submodels.reserve(conf.config["submodels"].size());
    for (const auto& entry : conf.config["submodels"])
    {
      LegacyLstmPrewarmPlan::SubmodelState st;
      st.maxValue = entry.at("max_value").get<double>();
      if (entry.contains("model"))
      {
        const auto info = detail::InspectModelJson(entry["model"], NAM_DEFAULT_MAX_BUFFER_SIZE);
        if (info.containsLstm)
        {
          anyLstm = true;
          st.prewarmExtraZeros = info.prewarmExtraZeros;
          st.pendingExtraZeros = info.creationExtraZeros;
          st.childContainerDepth = info.containerDepth;
          if (plan.maxEncapsulatedBlockSizeCap > 0 && info.prewarmSamples > 0)
            st.cappedResetPrewarmSamples = info.prewarmSamples;
        }
      }
      plan.submodels.push_back(st);
    }
    if (!anyLstm)
    {
      plan.submodels.clear();
      return plan;
    }
    plan.active = true;
    plan.isContainer = true;
    plan.activeIndex = plan.submodels.size() - 1;
    // create_dsp called ContainerModel::prewarm() on the default active (last) submodel.
    auto& activeSub = plan.submodels[plan.activeIndex];
    activeSub.pendingExtraZeros += activeSub.prewarmExtraZeros;
    FeedPrewarmZeros(*dsp, activeSub.pendingExtraZeros, NAM_DEFAULT_MAX_BUFFER_SIZE);
    activeSub.pendingExtraZeros = 0;
    return plan;
  }

  const auto info =
    detail::InspectModelPrewarm(conf.architecture, conf.config, conf.expected_sample_rate, NAM_DEFAULT_MAX_BUFFER_SIZE);
  if (!info.containsLstm)
    return plan;

  if (plan.maxEncapsulatedBlockSizeCap > 0 && info.prewarmSamples > 0)
    plan.cappedResetPrewarmSamples = info.prewarmSamples;

  FeedPrewarmZeros(*dsp, info.creationExtraZeros, NAM_DEFAULT_MAX_BUFFER_SIZE);

  if (detail::IsSlimmableWavenetConfig(conf.architecture, conf.config))
  {
    const nlohmann::json& modelCfg =
      (conf.architecture == "SlimmableWavenet" && conf.config.contains("model") && conf.config["model"].is_object())
        ? conf.config["model"]
        : conf.config;
    if (modelCfg.contains("condition_dsp") && modelCfg["condition_dsp"].is_object())
    {
      const auto cond = detail::InspectModelJson(modelCfg["condition_dsp"], NAM_DEFAULT_MAX_BUFFER_SIZE);
      if (cond.containsLstm && cond.creationExtraZeros > 0)
      {
        plan.active = true;
        plan.isSlimmableWavenet = true;
        plan.slimmableWavenetCondExtraZeros = cond.creationExtraZeros;
        detail::ExtractSlimmableWavenetChannels(
          modelCfg, plan.slimmableWavenetOriginalChannels, plan.slimmableWavenetAllowedChannels);
        plan.slimmableWavenetCurrentChannels = plan.slimmableWavenetOriginalChannels;
      }
    }
  }
  return plan;
}

// Convenience overload for top-level nam::lstm::LSTM callers without dspData.
inline void FinishLegacyLstmPrewarm(nam::DSP* dsp)
{
  auto* lstm = dynamic_cast<nam::lstm::LSTM*>(dsp);
  if (!lstm)
    return;
  FeedPrewarmZeros(*lstm, LegacyLstmPrewarmRemainder(lstm->GetExpectedSampleRate()), NAM_DEFAULT_MAX_BUFFER_SIZE);
}

// Feed-forward architectures whose delay lines are zero-initialized on Reset()
// and whose finite receptive field is flushed completely by a single Reset()
// prewarm. Recurrent models (LSTM), Linear (retains history across Reset with
// zero prewarm samples), conditioned WaveNets (condition_dsp may retain state),
// and unknown/container types return false so they retain legacy warmup behavior.
inline bool IsSinglePrewarmSafeConfig(const std::string& arch, const nlohmann::json& cfg)
{
  if (arch == "ConvNet")
    return true;
  if (arch == "WaveNet")
  {
    if (!cfg.is_object())
      return false;
    const auto condIt = cfg.find("condition_dsp");
    return condIt == cfg.end() || condIt->is_null();
  }
  if (arch == "SlimmableWavenet")
  {
    if (!cfg.is_object())
      return false;
    const auto& modelJson = cfg.contains("model") ? cfg["model"] : cfg;
    return IsSinglePrewarmSafeConfig("WaveNet", modelJson);
  }
  return false;
}

// Construct a nam::DSP from parsed dspData without mutating `conf`. For
// feed-forward models (and A2 SlimmableContainer slices whose selected child is
// feed-forward), skips nam::create_dsp's construction-time prewarm and builds
// only the outer slice selected by slimmableSize so the caller's Reset()
// prewarms once at the real host block size. Recurrent / nested-container /
// unknown models preserve Core's construction-time prewarm (including legacy
// 4096-block LSTM warmup via FinishLegacyLstmPrewarm) and set
// *outSinglePrewarmSafe = false so ResamplingNAM::Reset preserves ResetAndPrewarm.
// Copies outer metadata identically to nam::get_dsp(dspData&).
inline std::unique_ptr<nam::DSP> BuildDspFromData(const nam::dspData& conf, const double slimmableSize,
                                                  bool* outSinglePrewarmSafe = nullptr,
                                                  LegacyLstmPrewarmPlan* outLegacyLstmPlan = nullptr)
{
  try
  {
    nam::verify_config_version(conf.version);

    const double expectedSampleRate = conf.expected_sample_rate;
    std::unique_ptr<nam::DSP> dsp;
    bool singlePrewarmSafe = false;
    LegacyLstmPrewarmPlan legacyLstmPlan;

    if (conf.architecture == "SlimmableContainer")
    {
      if (!conf.config.is_object() || !conf.config.contains("submodels") || !conf.config["submodels"].is_array()
          || conf.config["submodels"].empty())
        throw std::runtime_error("SlimmableContainer: 'submodels' must be a non-empty array");

      const auto& subs = conf.config["submodels"];
      double prevMax = 0.0;
      size_t activeIndex = subs.size() - 1;
      bool picked = false;

      for (size_t i = 0; i < subs.size(); ++i)
      {
        const auto& entry = subs[i];
        if (!entry.is_object() || !entry.contains("max_value") || !entry.contains("model")
            || !entry["model"].is_object())
          throw std::runtime_error("SlimmableContainer: invalid submodel entry");

        const double maxVal = entry["max_value"].get<double>();
        if (i > 0 && maxVal <= prevMax)
          throw std::runtime_error("ContainerModel: submodels must be sorted by ascending max_value");
        prevMax = maxVal;

        const double subSr = nam::get_sample_rate_from_nam_file(entry["model"]);
        if (subSr != expectedSampleRate && subSr != NAM_UNKNOWN_EXPECTED_SAMPLE_RATE
            && expectedSampleRate != NAM_UNKNOWN_EXPECTED_SAMPLE_RATE)
          throw std::runtime_error("ContainerModel: submodel sample rate mismatch");

        if (!picked && slimmableSize < maxVal)
        {
          activeIndex = i;
          picked = true;
        }
      }
      if (prevMax < 1.0)
        throw std::runtime_error("ContainerModel: last submodel max_value must be >= 1.0");

      const auto& subModel = subs[activeIndex]["model"];
      nam::verify_config_version(subModel.at("version").get<std::string>());

      const std::string subArch = subModel.at("architecture").get<std::string>();
      const auto& subCfg = subModel.at("config");

      const double subSr = nam::get_sample_rate_from_nam_file(subModel);
      // Preserve ContainerModel's legacy effective sample rate (GetNAMSampleRate
      // treats <= 0 as 48 kHz): an outer container without sample_rate metadata
      // (-1) falls back to 48 kHz even if a child declares e.g. 44.1 kHz, so
      // only unwrap when the unwrapped child has the same effective rate.
      const double effectiveOuterSr = (expectedSampleRate > 0.0) ? expectedSampleRate : 48000.0;
      const double effectiveChildSr = (subSr > 0.0) ? subSr : effectiveOuterSr;
      const bool preservesEffectiveSr = (effectiveChildSr == effectiveOuterSr);

      // Unwrap only the outer SlimmableContainer when its selected child is
      // single-prewarm-safe and preserves effective sample rate. Do not call
      // SetSlimmableSize on the unwrapped child: Core's ContainerModel only
      // selects the outer slice and leaves any nested SlimmableModel at Full.
      if (IsSinglePrewarmSafeConfig(subArch, subCfg) && preservesEffectiveSr)
      {
        const auto weightsIt = subModel.find("weights");
        if (weightsIt == subModel.end())
          throw std::runtime_error("Corrupted model file is missing weights.");

        const double childExpectedSr = (subSr != NAM_UNKNOWN_EXPECTED_SAMPLE_RATE) ? subSr : expectedSampleRate;

        auto modelConfig = nam::parse_model_config_json(subArch, subCfg, childExpectedSr);
        auto weights = weightsIt->get<std::vector<float>>();
        dsp = modelConfig->create(std::move(weights), childExpectedSr);
        singlePrewarmSafe = true;
      }
      else
      {
        auto modelConfig = nam::parse_model_config_json(conf.architecture, conf.config, expectedSampleRate);
        std::vector<float> weights = conf.weights;
        dsp = modelConfig->create(std::move(weights), expectedSampleRate);
        dsp->prewarm();
        legacyLstmPlan = FinishLegacyLstmPrewarm(dsp.get(), conf);
        if (auto* slim = dynamic_cast<nam::SlimmableModel*>(dsp.get()))
        {
          slim->SetSlimmableSize(slimmableSize);
          legacyLstmPlan.OnSetSlimmableSize(*dsp, slimmableSize, 0);
        }
        singlePrewarmSafe = false;
      }
    }
    else
    {
      singlePrewarmSafe = IsSinglePrewarmSafeConfig(conf.architecture, conf.config);
      auto modelConfig = nam::parse_model_config_json(conf.architecture, conf.config, expectedSampleRate);
      std::vector<float> weights = conf.weights;
      dsp = modelConfig->create(std::move(weights), expectedSampleRate);
      if (!singlePrewarmSafe)
      {
        dsp->prewarm();
        legacyLstmPlan = FinishLegacyLstmPrewarm(dsp.get(), conf);
      }
      if (auto* slim = dynamic_cast<nam::SlimmableModel*>(dsp.get()))
      {
        slim->SetSlimmableSize(slimmableSize);
        legacyLstmPlan.OnSetSlimmableSize(*dsp, slimmableSize, 0);
      }
    }

    if (!conf.metadata.is_null() && conf.metadata.is_object())
    {
      auto extract = [&conf](const char* key) -> std::optional<double> {
        const auto it = conf.metadata.find(key);
        if (it != conf.metadata.end() && !it->is_null())
          return it->get<double>();
        return std::nullopt;
      };
      if (const auto loudness = extract("loudness"))
        dsp->SetLoudness(*loudness);
      if (const auto inputLevel = extract("input_level_dbu"))
        dsp->SetInputLevel(*inputLevel);
      if (const auto outputLevel = extract("output_level_dbu"))
        dsp->SetOutputLevel(*outputLevel);
    }

    if (outSinglePrewarmSafe != nullptr)
      *outSinglePrewarmSafe = singlePrewarmSafe;
    if (outLegacyLstmPlan != nullptr)
      *outLegacyLstmPlan = std::move(legacyLstmPlan);

    return dsp;
  }
  catch (const std::runtime_error&)
  {
    throw;
  }
  catch (const std::exception& e)
  {
    throw std::runtime_error(e.what());
  }
}

struct PrefetchCandidate
{
  std::string path;
  int tier = 2; // 0 same speaker, 1 same channel other cab, 2 other
  int distance = 0;
  std::string filename;
};

// Order siblings for prefetch: same speaker with adjacent channels first, then
// the same channel on other cabs. Cap at maxPrefetch (normally
// kPrefetchMaxEntries) so the loaded model stays in an 8-entry LRU.
inline std::vector<std::string> SelectPrefetchPaths(const std::string& loadedPath,
                                                    const std::vector<std::string>& siblingPaths, size_t maxPrefetch)
{
  const auto loaded = custom::ParseNamFileName(loadedPath);
  std::vector<PrefetchCandidate> candidates;
  candidates.reserve(siblingPaths.size());

  for (const auto& path : siblingPaths)
  {
    if (path.empty() || path == loadedPath)
      continue;

    PrefetchCandidate c;
    c.path = path;
    c.filename = std::filesystem::path(path).filename().string();
    const auto parsed = custom::ParseNamFileName(path);

    if (loaded.matched && parsed.matched && loaded.channel > 0 && parsed.channel > 0 && loaded.slot == parsed.slot)
    {
      c.tier = 0;
      c.distance = std::abs(parsed.channel - loaded.channel);
    }
    else if (loaded.matched && parsed.matched && loaded.channel > 0 && parsed.channel == loaded.channel)
    {
      c.tier = 1;
      c.distance = std::abs(parsed.slot - loaded.slot);
    }
    else
    {
      c.tier = 2;
      c.distance = 0;
    }
    candidates.push_back(std::move(c));
  }

  std::stable_sort(candidates.begin(), candidates.end(), [](const PrefetchCandidate& a, const PrefetchCandidate& b) {
    if (a.tier != b.tier)
      return a.tier < b.tier;
    if (a.distance != b.distance)
      return a.distance < b.distance;
    return a.filename < b.filename;
  });

  std::vector<std::string> out;
  out.reserve(std::min(maxPrefetch, candidates.size()));
  for (const auto& c : candidates)
  {
    if (out.size() >= maxPrefetch)
      break;
    out.push_back(c.path);
  }
  return out;
}

// Split a priority-ordered prefetch list. `promote` is the already-cached
// paths, lowest priority first, so touching them in order leaves the most
// likely next pick at the front of an LRU. `fetch` is the rest, best first.
struct PrefetchActions
{
  std::vector<std::string> promote;
  std::vector<std::string> fetch;
};

template <typename IsCached>
inline PrefetchActions PlanPrefetchActions(const std::vector<std::string>& selected, IsCached isCached)
{
  PrefetchActions actions;
  for (auto it = selected.rbegin(); it != selected.rend(); ++it)
  {
    if (isCached(*it))
      actions.promote.push_back(*it);
  }
  for (const auto& path : selected)
  {
    if (!isCached(path))
      actions.fetch.push_back(path);
  }
  return actions;
}

// Tiny LRU used by the cache-cap doctest (mirrors storeCache / touchCache).
inline void LruTouch(std::deque<std::string>& order, const std::string& key)
{
  order.erase(std::remove(order.begin(), order.end(), key), order.end());
  order.push_front(key);
}

inline void LruStore(std::unordered_map<std::string, int>& cache, std::deque<std::string>& order,
                     const std::string& key, size_t maxEntries)
{
  cache[key] = 1;
  LruTouch(order, key);
  while (order.size() > maxEntries)
  {
    cache.erase(order.back());
    order.pop_back();
  }
}

} // namespace nam_cache
} // namespace volum
