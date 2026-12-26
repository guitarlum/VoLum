#pragma once

// VoLum: fill nam::dspData from a .nam without building a DSP, and pick which
// sibling captures to prefetch so an 8-entry LRU never evicts the model just
// loaded. Used by the loader thread (VoLumLoader.inc.cpp) and its doctests.

#include <algorithm>
#include <cmath>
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

// Feed-forward architectures whose delay lines are zero-initialized on Reset()
// and whose finite receptive field is flushed completely by a single Reset()
// prewarm. Recurrent architectures (LSTM, or WaveNet/SlimmableWavenet with a
// recurrent condition_dsp) and unknown/container types return false so they
// retain legacy construction-time + ResetAndPrewarm warmup behavior.
inline bool IsSinglePrewarmSafeConfig(const std::string& arch, const nlohmann::json& cfg, const int depth = 0)
{
  if (depth > 8)
    return false;
  if (arch == "ConvNet" || arch == "Linear")
    return true;
  if (arch == "WaveNet")
  {
    if (!cfg.is_object())
      return false;
    const auto condIt = cfg.find("condition_dsp");
    if (condIt == cfg.end() || condIt->is_null())
      return true;
    if (!condIt->is_object())
      return false;
    const auto condArchIt = condIt->find("architecture");
    const auto condCfgIt = condIt->find("config");
    if (condArchIt == condIt->end() || !condArchIt->is_string() || condCfgIt == condIt->end())
      return false;
    return IsSinglePrewarmSafeConfig(condArchIt->get<std::string>(), *condCfgIt, depth + 1);
  }
  if (arch == "SlimmableWavenet")
  {
    if (!cfg.is_object())
      return false;
    const auto& modelJson = cfg.contains("model") ? cfg["model"] : cfg;
    return IsSinglePrewarmSafeConfig("WaveNet", modelJson, depth + 1);
  }
  return false;
}

// Construct a nam::DSP from parsed dspData without mutating `conf`. For
// feed-forward models (and A2 SlimmableContainer slices whose selected child is
// feed-forward), skips nam::create_dsp's construction-time prewarm and builds
// only the outer slice selected by slimmableSize so the caller's Reset()
// prewarms once at the real host block size. Recurrent / nested-container /
// unknown models preserve Core's construction-time prewarm and set
// *outSinglePrewarmSafe = false so ResamplingNAM::Reset preserves ResetAndPrewarm.
// Copies outer metadata identically to nam::get_dsp(dspData&).
inline std::unique_ptr<nam::DSP> BuildDspFromData(const nam::dspData& conf, const double slimmableSize,
                                                  bool* outSinglePrewarmSafe = nullptr)
{
  try
  {
    nam::verify_config_version(conf.version);

    const double expectedSampleRate = conf.expected_sample_rate;
    std::unique_ptr<nam::DSP> dsp;
    bool singlePrewarmSafe = false;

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

      // Unwrap only the outer SlimmableContainer when its selected child is
      // single-prewarm-safe. Do not call SetSlimmableSize on the unwrapped
      // child: Core's ContainerModel::SetSlimmableSize only selects the outer
      // slice and leaves any nested SlimmableModel at its default Full size.
      if (IsSinglePrewarmSafeConfig(subArch, subCfg))
      {
        const auto weightsIt = subModel.find("weights");
        if (weightsIt == subModel.end())
          throw std::runtime_error("Corrupted model file is missing weights.");

        const double subSr = nam::get_sample_rate_from_nam_file(subModel);
        const double childExpectedSr =
          (subSr != NAM_UNKNOWN_EXPECTED_SAMPLE_RATE) ? subSr : expectedSampleRate;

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
        if (auto* slim = dynamic_cast<nam::SlimmableModel*>(dsp.get()))
          slim->SetSlimmableSize(slimmableSize);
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
        dsp->prewarm();
      if (auto* slim = dynamic_cast<nam::SlimmableModel*>(dsp.get()))
        slim->SetSlimmableSize(slimmableSize);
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
