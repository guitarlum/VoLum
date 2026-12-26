#include "third_party/doctest.h"
#include "VoLumTestAllocTrack.h"
#include "VoLumTestTempDir.h"

#define VOLUM_DSP_STAGING_SKIP_WDL
#include "../VoLumResamplingNam.h"
#include "../VoLumSharedDspCache.h"

#include "activations.h"
#include "dsp.h"
#include "get_dsp.h"
#include "slimmable.h"
#include "wavenet/model.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <psapi.h>
#endif

// The parsed-.nam cache is one per process: every plugin instance's loader
// thread reads and fills it. Threads stand in for instances here.

namespace
{
namespace fs = std::filesystem;
using volum::nam_cache::AcquireDspData;
using volum::nam_cache::DspCacheKey;
using volum::nam_cache::FinishLegacyLstmPrewarm;
using volum::nam_cache::GlobalDspCache;
using volum::nam_cache::kLegacyNamDefaultMaxBufferSize;
using volum::nam_cache::LegacyLstmPrewarmRemainder;
using volum::nam_cache::PrefetchDspData;
using volum::nam_cache::SharedDspCache;

fs::path RepoRoot()
{
  return fs::path(__FILE__).parent_path().parent_path().parent_path();
}

fs::path Rig(const char* name)
{
  return RepoRoot() / "rigs" / "Ampete One" / name;
}

std::string Utf8(const fs::path& p)
{
#if defined(__cpp_char8_t)
  const std::u8string u8 = p.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
  return p.u8string();
#endif
}

std::string ReadText(const fs::path& path)
{
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in.good());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// The global cache outlives a test case, so every case parses copies under a
// directory no other case uses.
class ScratchDir
{
public:
  explicit ScratchDir(const char* tag)
  {
    static std::atomic<int> counter{0};
    dir = volum_test::ProcessTempRoot()
          / ("volum-dsp-cache-" + std::string(tag) + "-"
             + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-"
             + std::to_string(counter++));
    fs::create_directories(dir);
  }
  ~ScratchDir()
  {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  ScratchDir(const ScratchDir&) = delete;
  ScratchDir& operator=(const ScratchDir&) = delete;

  std::string Copy(const char* rig)
  {
    const fs::path to = dir / rig;
    fs::copy_file(Rig(rig), to);
    return Utf8(to);
  }

  fs::path dir;
};

std::vector<NAM_SAMPLE> Render(nam::DSP& model)
{
  model.Reset(48000.0, 64);
  std::vector<NAM_SAMPLE> in(2048), out(2048, 0);
  for (size_t i = 0; i < in.size(); ++i)
    in[i] = static_cast<NAM_SAMPLE>(0.2 * std::sin(0.031 * static_cast<double>(i)));
  for (size_t off = 0; off < in.size(); off += 64)
  {
    NAM_SAMPLE* ip = in.data() + off;
    NAM_SAMPLE* op = out.data() + off;
    model.process(&ip, &op, 64);
  }
  return out;
}

// What the loader's makeModel does with a shared entry.
std::vector<NAM_SAMPLE> RenderShared(const SharedDspCache::Entry& entry)
{
  nam::dspData copy = *entry;
  auto model = nam::get_dsp(copy);
  REQUIRE(model != nullptr);
  return Render(*model);
}

std::vector<NAM_SAMPLE> RenderDirect(const std::string& path)
{
  auto model = nam::get_dsp(fs::u8path(path));
  REQUIRE(model != nullptr);
  return Render(*model);
}

bool SameBits(const std::vector<NAM_SAMPLE>& a, const std::vector<NAM_SAMPLE>& b)
{
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(NAM_SAMPLE)) == 0;
}
} // namespace

TEST_CASE("Shared NAM cache: two instances' loaders parse a capture once")
{
  nam::activations::Activation::enable_fast_tanh();
  ScratchDir scratch("share");
  const std::string path = scratch.Copy("G12-Ampt-2.nam");

  SharedDspCache::Entry a, b;
  bool parsedA = false, parsedB = true, prefetched = true;
  std::thread([&]() { a = AcquireDspData(GlobalDspCache(), path, &parsedA); }).join();
  std::thread([&]() { b = AcquireDspData(GlobalDspCache(), path, &parsedB); }).join();
  std::thread([&]() { prefetched = PrefetchDspData(GlobalDspCache(), path); }).join();

  CHECK(parsedA);
  CHECK_FALSE(parsedB);
  CHECK(a == b);
  CHECK_FALSE(prefetched);
  CHECK(SameBits(RenderShared(b), RenderDirect(path)));
}

TEST_CASE("Shared NAM cache: a capture rewritten in place is parsed again")
{
  ScratchDir scratch("key");
  const std::string path = scratch.Copy("G12-Ampt-2.nam");
  const fs::path file = fs::u8path(path);
  SharedDspCache cache;
  bool parsed = false;

  const auto first = AcquireDspData(cache, path, &parsed);
  CHECK(parsed);
  AcquireDspData(cache, path, &parsed);
  CHECK_FALSE(parsed);
  AcquireDspData(cache, Utf8(scratch.dir / "." / "G12-Ampt-2.nam"), &parsed);
  CHECK_FALSE(parsed);

  const auto mtime = fs::last_write_time(file);
  fs::last_write_time(file, mtime + std::chrono::seconds(5));
  AcquireDspData(cache, path, &parsed);
  CHECK(parsed);

  // One byte longer, back at the first parse's modification time.
  {
    std::ofstream(file, std::ios::binary | std::ios::app) << ' ';
  }
  fs::last_write_time(file, mtime);
  AcquireDspData(cache, path, &parsed);
  CHECK(parsed);

  fs::copy_file(Rig("G12-Ampt-3.nam"), file, fs::copy_options::overwrite_existing);
  const auto replaced = AcquireDspData(cache, path, &parsed);
  CHECK(parsed);
  CHECK_FALSE((replaced->config == first->config && replaced->weights == first->weights));
}

TEST_CASE("Shared NAM cache: an entry outlives its eviction and the instance that loaded it")
{
  nam::activations::Activation::enable_fast_tanh();
  ScratchDir scratch("life");
  const std::string p1 = scratch.Copy("G12-Ampt-1.nam");
  const std::string p2 = scratch.Copy("G12-Ampt-2.nam");
  const std::string p3 = scratch.Copy("G12-Ampt-3.nam");
  SharedDspCache cache(2);

  // One instance's loader parses p1 and the instance goes away; another
  // instance's loads then evict p1 while a third still builds from it.
  SharedDspCache::Entry held;
  std::thread([&]() { held = AcquireDspData(cache, p1); }).join();
  std::thread([&]() {
    AcquireDspData(cache, p2);
    AcquireDspData(cache, p3);
  }).join();
  CHECK_FALSE(cache.Contains(DspCacheKey(p1)));
  CHECK(cache.Size() == 2);
  REQUIRE(held != nullptr);
  CHECK(SameBits(RenderShared(held), RenderDirect(p1)));

  // Loaders racing on a cache too small for their captures: every model built
  // from whatever entry it got renders the file's own bits.
  const std::string paths[] = {p1, p2, p3};
  std::vector<std::vector<NAM_SAMPLE>> reference;
  for (const auto& p : paths)
    reference.push_back(RenderDirect(p));
  std::atomic<int> mismatches{0};
  std::vector<std::thread> loaders;
  for (int t = 0; t < 4; ++t)
  {
    loaders.emplace_back([&, t]() {
      for (int i = 0; i < 6; ++i)
      {
        const int which = (t + i) % 3;
        const auto entry = AcquireDspData(cache, paths[which]);
        if (!SameBits(RenderShared(entry), reference[static_cast<size_t>(which)]))
          ++mismatches;
      }
    });
  }
  for (auto& l : loaders)
    l.join();
  CHECK(mismatches.load() == 0);
  CHECK(cache.Size() <= 2);
}

TEST_CASE("Shared NAM cache: prefetch skips captures cached or being parsed elsewhere")
{
  ScratchDir scratch("fetch");
  const std::string p1 = scratch.Copy("G12-Ampt-1.nam");
  const std::string p2 = scratch.Copy("G12-Ampt-2.nam");
  const std::string p3 = scratch.Copy("G12-Ampt-3.nam");
  SharedDspCache cache(2);

  const std::string key = DspCacheKey(p1);
  REQUIRE_FALSE(key.empty());
  REQUIRE(cache.BeginFetch(key));
  CHECK_FALSE(cache.BeginFetch(key));
  CHECK_FALSE(PrefetchDspData(cache, p1));
  cache.EndFetch(key);

  CHECK(PrefetchDspData(cache, p1));
  CHECK(cache.Contains(key));
  CHECK_FALSE(PrefetchDspData(cache, p1));

  CHECK(PrefetchDspData(cache, p2));
  CHECK(PrefetchDspData(cache, p3));
  CHECK_FALSE(cache.Contains(key));
  CHECK(PrefetchDspData(cache, p1));

  // A failed parse gives its claim back.
  const fs::path broken = scratch.dir / "broken.nam";
  std::ofstream(broken, std::ios::binary) << R"({"version": "0.5.4", "architecture": "WaveNet", "config": {}})";
  const std::string brokenPath = Utf8(broken);
  CHECK_THROWS(PrefetchDspData(cache, brokenPath));
  CHECK(cache.BeginFetch(DspCacheKey(brokenPath)));

  CHECK(DspCacheKey(Utf8(scratch.dir / "missing.nam")).empty());
}

TEST_CASE("Shared NAM cache: only loader threads and host-thread _StageModel reach it")
{
  const fs::path src = RepoRoot() / "NeuralAmpModeler";
  for (const auto& e : fs::directory_iterator(src))
  {
    const auto ext = e.path().extension();
    if (ext != ".h" && ext != ".cpp")
      continue;
    const std::string name = e.path().filename().string();
    if (name == "VoLumSharedDspCache.h" || name == "VoLumLoader.inc.cpp" || name == "NeuralAmpModeler.cpp")
      continue;
    const std::string text = ReadText(e.path());
    INFO(name);
    for (const char* token : {"GlobalDspCache", "AcquireDspData", "PrefetchDspData", "BeginFetch"})
      CHECK(text.find(token) == std::string::npos);
  }

  // In NeuralAmpModeler.cpp, only synchronous host-thread _StageModel (called
  // from UnserializeState, never ProcessBlock) may reach the shared cache.
  const std::string plugin = ReadText(src / "NeuralAmpModeler.cpp");
  const size_t stageStart = plugin.find("std::string NeuralAmpModeler::_StageModel(");
  REQUIRE(stageStart != std::string::npos);
  const size_t stageEnd = plugin.find("\n}", stageStart);
  REQUIRE(stageEnd != std::string::npos);
  int stageUses = 0;
  for (const char* token : {"GlobalDspCache", "AcquireDspData", "PrefetchDspData", "BeginFetch"})
  {
    for (size_t at = plugin.find(token); at != std::string::npos; at = plugin.find(token, at + 1))
    {
      INFO(token << " at offset " << at);
      CHECK(at > stageStart);
      CHECK(at < stageEnd);
      ++stageUses;
    }
  }
  CHECK(stageUses >= 2);

  // In the loader, every use sits in _VolumQueueMainPrefetch or the loader
  // thread's main, never in the drain that runs on the audio thread.
  const std::string loader = ReadText(src / "VoLumLoader.inc.cpp");
  int uses = 0;
  for (const char* token : {"GlobalDspCache", "dspCache", "DspCacheKey", "AcquireDspData", "PrefetchDspData"})
  {
    for (size_t at = loader.find(token); at != std::string::npos; at = loader.find(token, at + 1))
    {
      const size_t fn = loader.rfind("void NeuralAmpModeler::", at);
      REQUIRE(fn != std::string::npos);
      const std::string owner = loader.substr(fn, loader.find('(', fn) - fn);
      INFO(token << " in " << owner);
      CHECK((owner == "void NeuralAmpModeler::_VolumQueueMainPrefetch"
             || owner == "void NeuralAmpModeler::_VolumLoaderThreadMain"));
      ++uses;
    }
  }
  CHECK(uses > 0);
  CHECK(ReadText(src / "NeuralAmpModeler.h").find("mVolumDspCache") == std::string::npos);
}

TEST_CASE("Shared NAM cache: survives static destruction at process exit")
{
  // A host may call exit() while a loader thread is mid-parse; a function-local static cache would
  // be destroyed under it. The accessor hands out a heap object that is deliberately never freed.
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSharedDspCache.h");
  const size_t fn = header.find("inline SharedDspCache& GlobalDspCache()");
  REQUIRE(fn != std::string::npos);
  const std::string body = header.substr(fn, header.find('}', fn) - fn);
  CHECK(body.find("new SharedDspCache") != std::string::npos);
  CHECK(body.find("static SharedDspCache cache") == std::string::npos);
  CHECK(&volum::nam_cache::GlobalDspCache() == &volum::nam_cache::GlobalDspCache());
}

TEST_CASE("Shared NAM cache: parse cost and memory of a full cache (info)")
{
  nam::activations::Activation::enable_fast_tanh();
  std::vector<std::string> paths;
  for (const auto& e : fs::recursive_directory_iterator(RepoRoot() / "rigs"))
    if (e.path().extension() == ".nam")
      paths.push_back(Utf8(e.path()));
  std::sort(paths.begin(), paths.end());
  REQUIRE(paths.size() >= volum::nam_cache::kSharedDspCacheMaxEntries);
  paths.resize(volum::nam_cache::kSharedDspCacheMaxEntries);

  using Clock = std::chrono::steady_clock;
  auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
  SharedDspCache cache;
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX before{};
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&before), sizeof(before));
#endif
  const auto t0 = Clock::now();
  size_t estimate = 0;
  for (const auto& p : paths)
  {
    const auto entry = AcquireDspData(cache, p);
    estimate += entry->weights.size() * sizeof(float) + entry->config.dump().size() + entry->metadata.dump().size();
  }
  const auto t1 = Clock::now();
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX after{};
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&after), sizeof(after));
  const double privateMiB =
    (static_cast<double>(after.PrivateUsage) - static_cast<double>(before.PrivateUsage)) / 1048576.0;
#else
  const double privateMiB = 0.0;
#endif
  for (const auto& p : paths)
    AcquireDspData(cache, p);
  const auto t2 = Clock::now();
  nam::dspData copy = *AcquireDspData(cache, paths.front());
  const auto t3 = Clock::now();
  auto model = nam::get_dsp(copy);
  const auto t4 = Clock::now();
  REQUIRE(model != nullptr);

  const double n = static_cast<double>(paths.size());
  MESSAGE("INFO: " << paths.size() << " captures: parse " << ms(t1 - t0) / n << " ms each, hit " << ms(t2 - t1) / n
                   << " ms each, copy " << ms(t3 - t2) << " ms, build " << ms(t4 - t3) << " ms; full cache "
                   << privateMiB << " MiB private bytes, " << static_cast<double>(estimate) / 1048576.0
                   << " MiB weights + JSON text");
}

namespace
{
std::vector<NAM_SAMPLE> RenderResampled(ResamplingNAM& model, int block, int totalFrames)
{
  std::vector<NAM_SAMPLE> in(static_cast<size_t>(totalFrames));
  std::vector<NAM_SAMPLE> out(static_cast<size_t>(totalFrames), static_cast<NAM_SAMPLE>(0.0));
  unsigned seed = 0x12345u;
  for (int i = 0; i < totalFrames; ++i)
  {
    seed = seed * 1103515245u + 12345u;
    const double noise = (static_cast<int>((seed >> 16) & 0x7fff) - 16384) / 65536.0;
    in[static_cast<size_t>(i)] = static_cast<NAM_SAMPLE>(0.25 * std::sin(0.031 * static_cast<double>(i)) + 0.1 * noise);
  }
  for (int off = 0; off < totalFrames; off += block)
    model.process(in.data() + off, out.data() + off, std::min(block, totalFrames - off));
  return out;
}

void CheckMetadataMatches(nam::DSP& actual, nam::DSP& expected)
{
  CHECK(actual.GetExpectedSampleRate() == expected.GetExpectedSampleRate());
  CHECK(actual.HasLoudness() == expected.HasLoudness());
  if (expected.HasLoudness())
    CHECK(actual.GetLoudness() == expected.GetLoudness());
  CHECK(actual.HasInputLevel() == expected.HasInputLevel());
  if (expected.HasInputLevel())
    CHECK(actual.GetInputLevel() == expected.GetInputLevel());
  CHECK(actual.HasOutputLevel() == expected.HasOutputLevel());
  if (expected.HasOutputLevel())
    CHECK(actual.GetOutputLevel() == expected.GetOutputLevel());
}
} // namespace

TEST_CASE("BuildDspFromData is bit-exact against nam::get_dsp + ResetAndPrewarm on bundled A2 captures")
{
  nam::activations::Activation::enable_fast_tanh();
  const fs::path rigs[] = {
    RepoRoot() / "rigs" / "Soldano SLO100" / "AMP-SLO1-1.nam",
    RepoRoot() / "rigs" / "Ampete One" / "G12-Ampt-2.nam",
    RepoRoot() / "rigs" / "PrePedals" / "FX-Minotaur-Klon-1.nam",
  };
  SharedDspCache cache;

  for (const auto& rig : rigs)
  {
    REQUIRE(fs::exists(rig));
    const auto shared = AcquireDspData(cache, Utf8(rig));
    const std::string configSnapshot = shared->config.dump();
    const std::vector<float> weightsSnapshot = shared->weights;

    for (const bool lite : {false, true})
    {
      const double slimSize = lite ? 0.0 : 1.0;
      for (const double rate : {48000.0, 44100.0, 96000.0})
      {
        CAPTURE(rig.filename().string());
        CAPTURE(lite);
        CAPTURE(rate);

        // Reference: legacy nam::get_dsp(path) + explicit ResetAndPrewarm
        auto refCore = nam::get_dsp(rig);
        REQUIRE(refCore != nullptr);
        if (auto* slim = dynamic_cast<nam::SlimmableModel*>(refCore.get()))
          slim->SetSlimmableSize(slimSize);

        // New single-submodel + single-prewarm builder from shared cache entry
        bool singlePrewarm = false;
        auto newCore = volum::nam_cache::BuildDspFromData(*shared, slimSize, &singlePrewarm);
        REQUIRE(newCore != nullptr);
        CHECK(singlePrewarm);

        // Verify metadata directly on the encapsulated model before ResamplingNAM copies it.
        CheckMetadataMatches(*newCore, *refCore);

        auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), rate);
        refWrap->Reset(rate, 64);
        refWrap->prewarm(); // emulate old ResetAndPrewarm double-prewarm

        auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), rate, singlePrewarm);
        newWrap->Reset(rate, 64);

        CheckMetadataMatches(*newWrap, *refWrap);
        const auto refOut = RenderResampled(*refWrap, 64, 4096);
        const auto newOut = RenderResampled(*newWrap, 64, 4096);
        CHECK(SameBits(newOut, refOut));
      }
    }

    // Shared cache entry must remain completely unmodified across all builds.
    CHECK(shared->config.dump() == configSnapshot);
    CHECK(shared->weights == weightsSnapshot);
  }
}

TEST_CASE("BuildDspFromData matches nam::get_dsp bit-for-bit on legacy and example NAM architectures")
{
  nam::activations::Activation::enable_fast_tanh();
  const fs::path examplesDir = RepoRoot() / "NeuralAmpModelerCore" / "example_models";
  REQUIRE(fs::is_directory(examplesDir));

  std::vector<fs::path> examples;
  for (const auto& e : fs::directory_iterator(examplesDir))
    if (e.is_regular_file() && e.path().extension() == ".nam")
      examples.push_back(e.path());
  std::sort(examples.begin(), examples.end());
  REQUIRE(examples.size() >= 6);

  SharedDspCache cache;
  for (const auto& path : examples)
  {
    const auto shared = AcquireDspData(cache, Utf8(path));
    for (const double slimSize : {1.0, 0.0})
    {
      CAPTURE(path.filename().string());
      CAPTURE(slimSize);

      auto refCore = nam::get_dsp(path);
      REQUIRE(refCore != nullptr);
      auto refPlan = FinishLegacyLstmPrewarm(refCore.get(), *shared);

      bool singlePrewarm = false;
      volum::nam_cache::LegacyLstmPrewarmPlan newPlan;
      auto newCore = volum::nam_cache::BuildDspFromData(*shared, slimSize, &singlePrewarm, &newPlan);
      REQUIRE(newCore != nullptr);
      CheckMetadataMatches(*newCore, *refCore);

      const bool refHasFeedForwardRf = refCore->FeedForwardReceptiveField() > 0;
      auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0, std::move(refPlan));
      refWrap->SetSlimmableSize(slimSize);
      refWrap->Reset(48000.0, 64);
      if (refHasFeedForwardRf)
        refWrap->prewarm(); // emulate legacy ResetAndPrewarm on A2 models (others already ran ResetAndPrewarm)

      auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm, std::move(newPlan));
      newWrap->Reset(48000.0, 64);

      CheckMetadataMatches(*newWrap, *refWrap);
      CHECK(SameBits(RenderResampled(*newWrap, 64, 2048), RenderResampled(*refWrap, 64, 2048)));
    }
  }

  // Synthetic ConvNet (2 blocks: channels=2, dilations=[1,2], batchnorm=false, Tanh -> 6+10+3 = 19 weights)
  {
    nam::dspData convData;
    convData.version = "0.5.4";
    convData.architecture = "ConvNet";
    convData.expected_sample_rate = 48000.0;
    convData.metadata = {{"loudness", -18.5}, {"input_level_dbu", 12.0}, {"output_level_dbu", -3.0}};
    convData.config = {
      {"channels", 2},
      {"dilations", {1, 2}},
      {"batchnorm", false},
      {"activation", "Tanh"},
    };
    convData.weights.resize(19);
    for (size_t i = 0; i < convData.weights.size(); ++i)
      convData.weights[i] = 0.05f * static_cast<float>(static_cast<int>(i % 7) - 3);

    nam::dspData refCopy = convData;
    auto refCore = nam::get_dsp(refCopy);
    bool singlePrewarm = false;
    auto newCore = volum::nam_cache::BuildDspFromData(convData, 1.0, &singlePrewarm);
    CHECK(singlePrewarm);
    CheckMetadataMatches(*newCore, *refCore);

    auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0);
    refWrap->Reset(48000.0, 64);

    auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm);
    newWrap->Reset(48000.0, 64);

    CheckMetadataMatches(*newWrap, *refWrap);
    CHECK(SameBits(RenderResampled(*newWrap, 64, 1024), RenderResampled(*refWrap, 64, 1024)));
  }

  // Synthetic Linear (receptive_field=8, bias=true -> 9 weights)
  {
    nam::dspData linData;
    linData.version = "0.5.4";
    linData.architecture = "Linear";
    linData.expected_sample_rate = 48000.0;
    linData.metadata = {{"loudness", -14.0}, {"input_level_dbu", 10.0}, {"output_level_dbu", 2.5}};
    linData.config = {{"receptive_field", 8}, {"bias", true}};
    linData.weights = {0.5f, -0.25f, 0.125f, -0.0625f, 0.03f, -0.02f, 0.01f, -0.005f, 0.001f};

    nam::dspData refCopy = linData;
    auto refCore = nam::get_dsp(refCopy);
    bool singlePrewarm = true;
    auto newCore = volum::nam_cache::BuildDspFromData(linData, 0.0, &singlePrewarm);
    // Linear retains input history across resets with 0 prewarm samples -> keep legacy warmup.
    CHECK_FALSE(singlePrewarm);
    CheckMetadataMatches(*newCore, *refCore);

    // Conditioned WaveNet (even with a Linear condition_dsp) conservatively keeps legacy warmup.
    const nlohmann::json conditionedWaveNetCfg = {
      {"condition_dsp", {{"architecture", "Linear"}, {"config", {{"receptive_field", 8}, {"bias", false}}}}}};
    CHECK_FALSE(volum::nam_cache::IsSinglePrewarmSafeConfig("WaveNet", conditionedWaveNetCfg));
    CHECK_FALSE(volum::nam_cache::IsSinglePrewarmSafeConfig("SlimmableWavenet", {{"model", conditionedWaveNetCfg}}));
    CHECK(volum::nam_cache::IsSinglePrewarmSafeConfig("WaveNet", nlohmann::json::object()));

    auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0);
    refWrap->Reset(48000.0, 64);

    auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm);
    newWrap->Reset(48000.0, 64);

    CheckMetadataMatches(*newWrap, *refWrap);
    CHECK(SameBits(RenderResampled(*newWrap, 64, 1024), RenderResampled(*refWrap, 64, 1024)));
  }

  // Error handling: invalid containers throw std::runtime_error cleanly
  {
    nam::dspData bad;
    bad.version = "0.7.0";
    bad.architecture = "SlimmableContainer";
    bad.expected_sample_rate = 48000.0;
    bad.config = {{"submodels", nlohmann::json::array()}};
    CHECK_THROWS_AS(volum::nam_cache::BuildDspFromData(bad, 1.0), std::runtime_error);

    bad.config = {{"submodels", {{{"max_value", 0.5}, {"model", nlohmann::json::object()}}}}};
    CHECK_THROWS_AS(volum::nam_cache::BuildDspFromData(bad, 1.0), std::runtime_error);

    bad.version = "99.0.0";
    CHECK_THROWS_AS(volum::nam_cache::BuildDspFromData(bad, 1.0), std::runtime_error);

    // Invalid semver string (nam::ParseVersion throws std::invalid_argument internally).
    bad.version = "not-a-semver";
    CHECK_THROWS_AS(volum::nam_cache::BuildDspFromData(bad, 1.0), std::runtime_error);
  }
}

TEST_CASE("BuildDspFromData preserves slow-decay LSTM state across load and OnReset")
{
  nam::activations::Activation::enable_fast_tanh();

  // 1-layer, 1-cell LSTM with forget bias = 9.0, initial cell = 0.5, zero other
  // gates, unit head weight, zero head bias. Its cell decays slowly enough that
  // dropping construction prewarm or ResetAndPrewarm shifts output dramatically.
  nam::dspData lstmData;
  lstmData.version = "0.5.4";
  lstmData.architecture = "LSTM";
  lstmData.expected_sample_rate = 48000.0;
  lstmData.metadata = {{"loudness", -16.0}};
  lstmData.config = {{"num_layers", 1}, {"input_size", 1}, {"hidden_size", 1}};
  lstmData.weights = {
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, // _w (4x2)
    0.0f, 9.0f, 0.0f, 0.0f, // _b [i, f, g, o]
    0.0f, // initial h
    0.5f, // initial c
    1.0f, // head weight
    0.0f // head bias
  };

  nam::dspData refCopy = lstmData;
  auto refCore = nam::get_dsp(refCopy);
  auto refPlan = FinishLegacyLstmPrewarm(refCore.get(), lstmData);
  bool singlePrewarm = true;
  volum::nam_cache::LegacyLstmPrewarmPlan newPlan;
  auto newCore = volum::nam_cache::BuildDspFromData(lstmData, 1.0, &singlePrewarm, &newPlan);
  CHECK_FALSE(singlePrewarm);
  CheckMetadataMatches(*newCore, *refCore);

  // Reference uses ResamplingNAM default (singlePrewarm=false -> ResetAndPrewarm).
  auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0, std::move(refPlan));
  auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm, std::move(newPlan));

  // First Reset (initial load)
  refWrap->Reset(48000.0, 64);
  newWrap->Reset(48000.0, 64);
  const auto refOut1 = RenderResampled(*refWrap, 64, 512);
  const auto newOut1 = RenderResampled(*newWrap, 64, 512);
  CHECK(SameBits(newOut1, refOut1));
  CHECK(std::abs(static_cast<double>(refOut1[0])) > 1e-4);

  // Prove a single-prewarmed LSTM would have diverged (guard against a vacuously matching test).
  {
    nam::dspData badCopy = lstmData;
    auto badCore = nam::get_dsp(badCopy);
    FinishLegacyLstmPrewarm(badCore.get(), lstmData);
    auto badWrap = std::make_unique<ResamplingNAM>(std::move(badCore), 48000.0, /*singlePrewarm=*/true);
    badWrap->Reset(48000.0, 64);
    CHECK_FALSE(SameBits(RenderResampled(*badWrap, 64, 512), refOut1));
  }

  // Second Reset (OnReset) must stay bit-exact too.
  refWrap->Reset(48000.0, 64);
  newWrap->Reset(48000.0, 64);
  CHECK(SameBits(RenderResampled(*newWrap, 64, 512), RenderResampled(*refWrap, 64, 512)));
}

TEST_CASE("BuildDspFromData selects only the outer SlimmableContainer slice and preserves child sample_rate")
{
  nam::activations::Activation::enable_fast_tanh();

  auto makeLinearJson = [](float gain, double sr) -> nlohmann::json {
    nlohmann::json j = {
      {"version", "0.5.4"},
      {"architecture", "Linear"},
      {"config", {{"receptive_field", 4}, {"bias", false}}},
      {"weights", {gain, 0.0f, 0.0f, 0.0f}},
    };
    if (sr > 0.0)
      j["sample_rate"] = sr;
    return j;
  };

  // 1. Nested SlimmableContainer: outer Lite (0.0) selects inner container,
  // whose own default Full slice (gain 0.75, not 0.25) must stay active.
  {
    nlohmann::json innerContainer = {
      {"version", "0.7.0"},
      {"architecture", "SlimmableContainer"},
      {"sample_rate", 48000},
      {"config",
       {{"submodels",
         {
           {{"max_value", 0.5}, {"model", makeLinearJson(0.25f, 48000.0)}},
           {{"max_value", 1.0}, {"model", makeLinearJson(0.75f, 48000.0)}},
         }}}},
      {"weights", nlohmann::json::array()},
    };

    nam::dspData outer;
    outer.version = "0.7.0";
    outer.architecture = "SlimmableContainer";
    outer.expected_sample_rate = 48000.0;
    outer.config = {
      {"submodels",
       {
         {{"max_value", 0.5}, {"model", innerContainer}},
         {{"max_value", 1.0}, {"model", makeLinearJson(1.0f, 48000.0)}},
       }},
    };

    nam::dspData refCopy = outer;
    auto refCore = nam::get_dsp(refCopy);
    if (auto* slim = dynamic_cast<nam::SlimmableModel*>(refCore.get()))
      slim->SetSlimmableSize(0.0);

    bool singlePrewarm = true;
    auto newCore = volum::nam_cache::BuildDspFromData(outer, 0.0, &singlePrewarm);
    CHECK_FALSE(singlePrewarm);

    auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0);
    refWrap->Reset(48000.0, 64);
    auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm);
    newWrap->Reset(48000.0, 64);
    CHECK(SameBits(RenderResampled(*newWrap, 64, 512), RenderResampled(*refWrap, 64, 512)));
  }

  // 2. SlimmableWavenet nested inside a SlimmableContainer: outer Lite (0.0)
  // selects the child SlimmableWavenet, which must stay at its default Full
  // channel count (matching Core ContainerModel::SetSlimmableSize).
  {
    const fs::path slimPath = RepoRoot() / "NeuralAmpModelerCore" / "example_models" / "slimmable_wavenet.nam";
    REQUIRE(fs::exists(slimPath));
    nlohmann::json slimJson;
    {
      std::ifstream in(slimPath);
      in >> slimJson;
    }

    nam::dspData outer;
    outer.version = "0.7.0";
    outer.architecture = "SlimmableContainer";
    outer.expected_sample_rate = nam::get_sample_rate_from_nam_file(slimJson);
    outer.config = {
      {"submodels",
       {
         {{"max_value", 0.5}, {"model", slimJson}},
         {{"max_value", 1.0}, {"model", makeLinearJson(1.0f, outer.expected_sample_rate)}},
       }},
    };

    nam::dspData refCopy = outer;
    auto refCore = nam::get_dsp(refCopy);
    if (auto* slim = dynamic_cast<nam::SlimmableModel*>(refCore.get()))
      slim->SetSlimmableSize(0.0);

    bool singlePrewarm = false;
    auto newCore = volum::nam_cache::BuildDspFromData(outer, 0.0, &singlePrewarm);
    CHECK(singlePrewarm);

    auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0);
    refWrap->Reset(48000.0, 64);
    auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm);
    newWrap->Reset(48000.0, 64);
    CHECK(SameBits(RenderResampled(*newWrap, 64, 1024), RenderResampled(*refWrap, 64, 1024)));
  }

  // 3. Outer container with unknown sample_rate (-1) wrapping a single-prewarm-safe
  // child with an explicit sample_rate (48000): unwrapped child receives its declared rate.
  {
    const fs::path slimPath = RepoRoot() / "NeuralAmpModelerCore" / "example_models" / "slimmable_wavenet.nam";
    REQUIRE(fs::exists(slimPath));
    nlohmann::json slimJson;
    {
      std::ifstream in(slimPath);
      in >> slimJson;
    }
    slimJson["sample_rate"] = 48000.0;

    nam::dspData outer;
    outer.version = "0.7.0";
    outer.architecture = "SlimmableContainer";
    outer.expected_sample_rate = NAM_UNKNOWN_EXPECTED_SAMPLE_RATE;
    outer.config = {
      {"submodels",
       {
         {{"max_value", 0.5}, {"model", slimJson}},
         {{"max_value", 1.0}, {"model", makeLinearJson(0.9f, 48000.0)}},
       }},
    };

    bool singlePrewarm = false;
    auto dsp = volum::nam_cache::BuildDspFromData(outer, 0.0, &singlePrewarm);
    REQUIRE(dsp != nullptr);
    CHECK(singlePrewarm);
    CHECK(dsp->GetExpectedSampleRate() == 48000.0);
  }

  // 4. Outer container selecting a Linear child conservatively keeps legacy warmup
  // (Core ContainerModel keeps the outer expected_sample_rate).
  {
    nam::dspData outer;
    outer.version = "0.7.0";
    outer.architecture = "SlimmableContainer";
    outer.expected_sample_rate = 48000.0;
    outer.config = {
      {"submodels",
       {
         {{"max_value", 0.5}, {"model", makeLinearJson(0.5f, 48000.0)}},
         {{"max_value", 1.0}, {"model", makeLinearJson(0.9f, 48000.0)}},
       }},
    };

    bool singlePrewarm = true;
    auto dsp = volum::nam_cache::BuildDspFromData(outer, 0.0, &singlePrewarm);
    REQUIRE(dsp != nullptr);
    CHECK_FALSE(singlePrewarm);
    CHECK(dsp->GetExpectedSampleRate() == 48000.0);
  }
}

TEST_CASE("FillDspDataFromNamFile and PrefetchDspData handle malformed files with std::runtime_error")
{
  ScratchDir scratch("malformed");
  SharedDspCache cache(4);

  struct BadCase
  {
    const char* name;
    const char* body;
  };
  const BadCase cases[] = {
    {"truncated.nam", "{\"version\": \"0.5.4\", \"arch"},
    {"invalid_json.nam", "not json at all!!!"},
    {"non_object.nam", "[1, 2, 3]"},
    {"missing_version.nam", "{\"architecture\": \"Linear\", \"config\": {}, \"weights\": []}"},
    {"wrong_type_version.nam", "{\"version\": 123, \"architecture\": \"Linear\", \"config\": {}, \"weights\": []}"},
    {"invalid_semver.nam",
     "{\"version\": \"not-a-semver\", \"architecture\": \"Linear\", \"config\": {}, \"weights\": []}"},
    {"missing_arch.nam", "{\"version\": \"0.5.4\", \"config\": {}, \"weights\": []}"},
    {"wrong_type_weights.nam",
     "{\"version\": \"0.5.4\", \"architecture\": \"Linear\", \"config\": {}, \"weights\": \"oops\"}"},
  };

  for (const auto& c : cases)
  {
    CAPTURE(c.name);
    const fs::path p = scratch.dir / c.name;
    {
      std::ofstream out(p, std::ios::binary);
      out << c.body;
    }
    const std::string pathStr = Utf8(p);
    nam::dspData data;
    CHECK_THROWS_AS(volum::nam_cache::FillDspDataFromNamFile(p, data), std::runtime_error);
    CHECK_THROWS_AS(PrefetchDspData(cache, pathStr), std::runtime_error);
    // Failed prefetch must release its in-flight claim.
    const std::string key = DspCacheKey(pathStr);
    REQUIRE_FALSE(key.empty());
    CHECK(cache.BeginFetch(key));
    cache.EndFetch(key);
  }
}

TEST_CASE("NAM default max buffer size keeps retained A2 model memory low and grows for large blocks")
{
  static_assert(NAM_DEFAULT_MAX_BUFFER_SIZE == 128,
                "VoLum builds must define NAM_DEFAULT_MAX_BUFFER_SIZE=128 to avoid 4096-frame prewarm bloat");
  CHECK(NAM_DEFAULT_MAX_BUFFER_SIZE == 128);

  nam::activations::Activation::enable_fast_tanh();
  const std::string rigPath = Utf8(Rig("AMP-Ampt-1.nam"));
  SharedDspCache cache;
  const auto entry = AcquireDspData(cache, rigPath);
  REQUIRE(entry != nullptr);

  // Warm one-time singletons before measuring retained heap for a single model.
  {
    nam::dspData warmCopy = *entry;
    auto warm = nam::get_dsp(warmCopy);
    REQUIRE(warm != nullptr);
    if (auto* slim = dynamic_cast<nam::SlimmableModel*>(warm.get()))
      slim->SetSlimmableSize(1.0);
    warm->Reset(48000.0, 128);
  }

  std::unique_ptr<nam::DSP> model;
  int64_t retainedBytes = 0;
  {
    volum_test::ScopedNewBytesTracker tracker;
    {
      nam::dspData copy = *entry;
      model = nam::get_dsp(copy);
    }
    REQUIRE(model != nullptr);
    if (auto* slim = dynamic_cast<nam::SlimmableModel*>(model.get()))
      slim->SetSlimmableSize(1.0);
    model->Reset(48000.0, 128);
    retainedBytes = tracker.RetainedBytes();
  }
  MESSAGE("INFO: bundled A2 model @48k/128 retained=" << (static_cast<double>(retainedBytes) / 1048576.0) << " MiB");
  // Sanity lower bound proves the tracker measured real model heap, not 0;
  // upper bound guards against regressing back toward the 13.01 MB 4096-frame default.
  constexpr int64_t kMinExpectedBytes = 100 * 1024;
  constexpr int64_t kMaxRetainedBytes = 2500 * 1024;
  CHECK(retainedBytes > kMinExpectedBytes);
  CHECK(retainedBytes < kMaxRetainedBytes);

  // Verify block sizes from 32 up to 8192 produce finite, non-zero, bit-identical
  // audio to block-by-block processing (proving larger host blocks grow seamlessly).
  constexpr size_t kTotalFrames = 8192;
  std::vector<NAM_SAMPLE> input(kTotalFrames);
  for (size_t i = 0; i < kTotalFrames; ++i)
  {
    const double t = static_cast<double>(i) / 48000.0;
    const double env = std::exp(-2.0 * t);
    const double s = std::sin(2.0 * 3.14159265358979323846 * 110.0 * t)
                     + 0.4 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * t + 0.3)
                     + 0.2 * std::sin(2.0 * 3.14159265358979323846 * 440.0 * t + 1.1);
    input[i] = static_cast<NAM_SAMPLE>(0.25 * env * s);
  }

  auto renderAtBlock = [&](nam::DSP& dsp, int blockSize) {
    dsp.Reset(48000.0, blockSize);
    std::vector<NAM_SAMPLE> out(kTotalFrames, 0);
    for (size_t off = 0; off < kTotalFrames; off += static_cast<size_t>(blockSize))
    {
      NAM_SAMPLE* ip = input.data() + off;
      NAM_SAMPLE* op = out.data() + off;
      dsp.process(&ip, &op, blockSize);
    }
    return out;
  };

  nam::dspData refCopy = *entry;
  auto refModel = nam::get_dsp(refCopy);
  REQUIRE(refModel != nullptr);
  if (auto* slim = dynamic_cast<nam::SlimmableModel*>(refModel.get()))
    slim->SetSlimmableSize(1.0);
  const std::vector<NAM_SAMPLE> refOut = renderAtBlock(*refModel, 64);
  CHECK(std::all_of(refOut.begin(), refOut.end(), [](NAM_SAMPLE v) { return std::isfinite(v); }));
  CHECK(std::any_of(refOut.begin(), refOut.end(), [](NAM_SAMPLE v) { return v != 0; }));

  for (const int blockSize : {32, 64, 128, 512, 2048, 8192})
  {
    CAPTURE(blockSize);
    // Re-use the 128-frame model and grow it across every host block size.
    const std::vector<NAM_SAMPLE> grownOut = renderAtBlock(*model, blockSize);
    CHECK(std::all_of(grownOut.begin(), grownOut.end(), [](NAM_SAMPLE v) { return std::isfinite(v); }));
    CHECK(std::any_of(grownOut.begin(), grownOut.end(), [](NAM_SAMPLE v) { return v != 0; }));
    CHECK(SameBits(grownOut, refOut));
  }
}

TEST_CASE("FinishLegacyLstmPrewarm matches legacy 4096-block warmup for slow-decay LSTMs with and without SR metadata")
{
  CHECK(LegacyLstmPrewarmRemainder(-1.0) == 3968);
  CHECK(LegacyLstmPrewarmRemainder(44100.0) == 2432);
  CHECK(LegacyLstmPrewarmRemainder(48000.0) == 512);
  CHECK(LegacyLstmPrewarmRemainder(96000.0) == 1152);
  CHECK(LegacyLstmPrewarmRemainder(16384.0) == 0);

  // Slow-decay 1-cell LSTM (forget bias 9.5 -> sigmoid ~0.999925, time constant
  // ~13.4k samples) so the difference between 128-frame and 4096-frame prewarm
  // rounding is clearly visible in output unless FinishLegacyLstmPrewarm runs.
  // Layout: _w (4x2 row-major i/f/g/o x [x, h]), _b (i/f/g/o), h0, c0, head_w, head_b.
  const std::vector<float> kWeights = {
    0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -2.0f, 9.5f, 0.0f, 2.0f, 0.5f, 1.0f, 1.0f, 0.0f};

  constexpr int kBlockSize = 128;
  constexpr size_t kFrames = 1024;
  std::vector<NAM_SAMPLE> input(kFrames);
  for (size_t i = 0; i < kFrames; ++i)
    input[i] = static_cast<NAM_SAMPLE>(0.2 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * i / 48000.0));

  auto render = [&](nam::DSP& dsp) {
    dsp.ResetAndPrewarm(48000.0, kBlockSize);
    std::vector<NAM_SAMPLE> out(kFrames, 0);
    for (size_t off = 0; off < kFrames; off += kBlockSize)
    {
      NAM_SAMPLE* ip = input.data() + off;
      NAM_SAMPLE* op = out.data() + off;
      dsp.process(&ip, &op, kBlockSize);
    }
    return out;
  };

  for (const double expectedSr : {48000.0, -1.0})
  {
    CAPTURE(expectedSr);

    // Exact legacy NAM_DEFAULT_MAX_BUFFER_SIZE=4096 construction warmup:
    // construct LSTM directly (no prewarm in ctor), then process ceil(prewarm/4096)*4096 zeros.
    std::vector<float> refWeights = kWeights;
    nam::lstm::LSTM legacyRef(1, 1, 1, 1, 1, refWeights, expectedSr);
    const int rawPrewarm = static_cast<int>(0.5 * expectedSr);
    const int prewarmSamples = rawPrewarm <= 0 ? 1 : rawPrewarm;
    std::vector<NAM_SAMPLE> zeros(kLegacyNamDefaultMaxBufferSize, 0);
    std::vector<NAM_SAMPLE> scratch(kLegacyNamDefaultMaxBufferSize, 0);
    NAM_SAMPLE* zp = zeros.data();
    NAM_SAMPLE* sp = scratch.data();
    for (int processed = 0; processed < prewarmSamples; processed += kLegacyNamDefaultMaxBufferSize)
      legacyRef.process(&zp, &sp, kLegacyNamDefaultMaxBufferSize);
    const std::vector<NAM_SAMPLE> legacyOut = render(legacyRef);

    nlohmann::json j = {
      {"version", "0.5.4"},
      {"architecture", "LSTM"},
      {"config", {{"num_layers", 1}, {"input_size", 1}, {"hidden_size", 1}}},
      {"weights", kWeights},
    };
    if (expectedSr > 0.0)
      j["sample_rate"] = expectedSr;

    // Without FinishLegacyLstmPrewarm, the 128-frame default produces a real audio diff.
    auto unfixed = nam::get_dsp(j);
    REQUIRE(unfixed != nullptr);
    const std::vector<NAM_SAMPLE> unfixedOut = render(*unfixed);
    CHECK_FALSE(SameBits(unfixedOut, legacyOut));

    // With FinishLegacyLstmPrewarm, output is 100% bit-identical to legacy 4096.
    auto fixed = nam::get_dsp(j);
    REQUIRE(fixed != nullptr);
    FinishLegacyLstmPrewarm(fixed.get());
    const std::vector<NAM_SAMPLE> fixedOut = render(*fixed);
    CHECK(SameBits(fixedOut, legacyOut));
  }

  // BuildDspFromData must invoke FinishLegacyLstmPrewarm and both VoLum runtime
  // model-creation paths must route through BuildDspFromData with lstmPlan into ResamplingNAM.
  const std::string namData = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNamDspData.h");
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");
  const std::string plugin = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  CHECK(namData.find("FinishLegacyLstmPrewarm(dsp.get(), conf)") != std::string::npos);
  CHECK(loader.find("BuildDspFromData(*shared, slimmableSize, &singlePrewarm, &lstmPlan)") != std::string::npos);
  CHECK(loader.find("std::move(lstmPlan)") != std::string::npos);
  CHECK(plugin.find("BuildDspFromData(*shared, slimSize, &singlePrewarm, &lstmPlan)") != std::string::npos);
  CHECK(plugin.find("std::move(lstmPlan)") != std::string::npos);
}

TEST_CASE("FinishLegacyLstmPrewarm matches legacy 4096-block warmup for nested LSTMs in SlimmableContainer and WaveNet")
{
  const auto makeLstmWeights = [](float forgetBias) {
    return std::vector<float>{
      0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, -2.0f, forgetBias, 0.0f, 2.0f, 0.5f, 1.0f, 1.0f, 0.0f};
  };
  const auto makeLstmJson = [&](float forgetBias, double expectedSr) {
    nlohmann::json j = {
      {"version", "0.5.4"},
      {"architecture", "LSTM"},
      {"config", {{"num_layers", 1}, {"input_size", 1}, {"hidden_size", 1}}},
      {"weights", makeLstmWeights(forgetBias)},
    };
    if (expectedSr > 0.0)
      j["sample_rate"] = expectedSr;
    return j;
  };
  const auto fillDspData = [](const nlohmann::json& j) {
    nam::dspData d;
    d.version = j["version"].get<std::string>();
    d.architecture = j["architecture"].get<std::string>();
    d.config = j["config"];
    d.metadata = j.value("metadata", nlohmann::json());
    d.weights = j["weights"].get<std::vector<float>>();
    d.expected_sample_rate = nam::get_sample_rate_from_nam_file(j);
    return d;
  };

  constexpr int kBlockSize = 128;
  constexpr size_t kFrames = 1024;
  std::vector<NAM_SAMPLE> input(kFrames);
  for (size_t i = 0; i < kFrames; ++i)
    input[i] = static_cast<NAM_SAMPLE>(0.2 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * i / 48000.0));

  auto renderResampling = [&](ResamplingNAM& dsp) {
    std::vector<NAM_SAMPLE> out(kFrames, 0);
    for (size_t off = 0; off < kFrames; off += kBlockSize)
    {
      NAM_SAMPLE* ip = input.data() + off;
      NAM_SAMPLE* op = out.data() + off;
      dsp.process(&ip, &op, kBlockSize);
    }
    return out;
  };

  // 1) SlimmableContainer -> [Lite LSTM, Full LSTM] (with and without SR, Full & Lite & live switch)
  for (const double expectedSr : {48000.0, -1.0})
  {
    CAPTURE(expectedSr);
    nlohmann::json containerJson = {
      {"version", "0.5.4"},
      {"architecture", "SlimmableContainer"},
      {"config",
       {{"submodels", nlohmann::json::array({{{"max_value", 0.5}, {"model", makeLstmJson(9.4f, expectedSr)}},
                                             {{"max_value", 1.0}, {"model", makeLstmJson(9.5f, expectedSr)}}})}}},
      {"weights", nlohmann::json::array()},
    };
    if (expectedSr > 0.0)
      containerJson["sample_rate"] = expectedSr;
    const nam::dspData conf = fillDspData(containerJson);

    const int rawPrewarm = static_cast<int>(0.5 * expectedSr);
    const int prewarmSamples = rawPrewarm <= 0 ? 1 : rawPrewarm;
    const int legacyPerPrewarm = volum::nam_cache::RoundedPrewarmCount(prewarmSamples, kLegacyNamDefaultMaxBufferSize);

    // Helper: direct LSTM warmed with exact legacy 4096-block count before ResetAndPrewarm(48000, 128).
    auto renderLegacySubmodel = [&](float forgetBias, int legacyPrewarmPasses) {
      std::vector<float> w = makeLstmWeights(forgetBias);
      auto lstm = std::make_unique<nam::lstm::LSTM>(1, 1, 1, 1, 1, w, expectedSr);
      volum::nam_cache::FeedPrewarmZeros(*lstm, legacyPrewarmPasses * legacyPerPrewarm, kLegacyNamDefaultMaxBufferSize);
      ResamplingNAM wrapped(std::move(lstm), 48000.0);
      wrapped.Reset(48000.0, kBlockSize);
      return renderResampling(wrapped);
    };

    // Full mode (1.0 -> Reset): create(1) + create_dsp(1) + ContainerModel::Reset->DSP::Reset(1) = 3 passes at 4096.
    const auto legacyFull = renderLegacySubmodel(9.5f, 3);
    {
      nam::dspData unfixedCopy = conf;
      ResamplingNAM unfixed(nam::get_dsp(unfixedCopy), 48000.0);
      unfixed.SetSlimmableSize(1.0);
      unfixed.Reset(48000.0, kBlockSize);
      CHECK_FALSE(SameBits(renderResampling(unfixed), legacyFull));
    }
    {
      nam::dspData fixedCopy = conf;
      auto raw = nam::get_dsp(fixedCopy);
      auto plan = FinishLegacyLstmPrewarm(raw.get(), conf);
      ResamplingNAM fixed(std::move(raw), 48000.0, std::move(plan));
      fixed.SetSlimmableSize(1.0);
      fixed.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(fixed), legacyFull));
    }
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(combined), legacyFull));
    }

    // Lite mode (0.0 before Reset): create(1) + SetSlimmableSize(0)->ResetAndPrewarm(sr,0)(2) + Reset(1) = 4 passes.
    const auto legacyLite = renderLegacySubmodel(9.4f, 4);
    {
      nam::dspData unfixedCopy = conf;
      ResamplingNAM unfixed(nam::get_dsp(unfixedCopy), 48000.0);
      unfixed.SetSlimmableSize(0.0);
      unfixed.Reset(48000.0, kBlockSize);
      CHECK_FALSE(SameBits(renderResampling(unfixed), legacyLite));
    }
    {
      nam::dspData fixedCopy = conf;
      auto raw = nam::get_dsp(fixedCopy);
      auto plan = FinishLegacyLstmPrewarm(raw.get(), conf);
      ResamplingNAM fixed(std::move(raw), 48000.0, std::move(plan));
      fixed.SetSlimmableSize(0.0);
      fixed.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(fixed), legacyLite));
    }
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 0.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(combined), legacyLite));
    }

    // Live switch to Lite AFTER Reset: create(1) at 4096, then SetSlimmableSize(0)->ResetAndPrewarm(sr, 128).
    const auto legacyLiveLite = renderLegacySubmodel(9.4f, 1);
    {
      nam::dspData fixedCopy = conf;
      auto raw = nam::get_dsp(fixedCopy);
      auto plan = FinishLegacyLstmPrewarm(raw.get(), conf);
      ResamplingNAM fixed(std::move(raw), 48000.0, std::move(plan));
      fixed.SetSlimmableSize(1.0);
      fixed.Reset(48000.0, kBlockSize);
      fixed.SetSlimmableSize(0.0);
      CHECK(SameBits(renderResampling(fixed), legacyLiveLite));
    }
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      combined.SetSlimmableSize(0.0);
      CHECK(SameBits(renderResampling(combined), legacyLiveLite));
    }
  }

  // 2) WaveNet -> condition_dsp(slow-decay LSTM) (with and without SR)
  const std::vector<float> kWaveNetWeights = {0.5f, 0.25f, 0.25f, 0.0f, 1.0f, 0.5f, 0.0f, 1.0f, 1.0f};
  for (const double expectedSr : {48000.0, -1.0})
  {
    CAPTURE(expectedSr);
    nlohmann::json wnJson = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"condition_dsp", makeLstmJson(9.5f, expectedSr)},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 1},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false}}})}}},
      {"weights", kWaveNetWeights},
    };
    if (expectedSr > 0.0)
      wnJson["sample_rate"] = expectedSr;
    const nam::dspData conf = fillDspData(wnJson);

    // Exact legacy 4096-block reference:
    // 1) Construct condition_dsp LSTM and warm it with ceil(prewarm_lstm/4096)*4096 zeros.
    // 2) Construct WaveNet with that condition_dsp and run Reset(48000, 4096) (which runs prewarm() at 4096).
    // 3) Wrap in ResamplingNAM and Reset(48000, 128).
    auto wc = nam::wavenet::parse_config_json(wnJson["config"], expectedSr);
    std::vector<float> lstmW = makeLstmWeights(9.5f);
    auto legacyCond = std::make_unique<nam::lstm::LSTM>(1, 1, 1, 1, 1, lstmW, expectedSr);
    const int rawPrewarm = static_cast<int>(0.5 * expectedSr);
    const int prewarmSamples = rawPrewarm <= 0 ? 1 : rawPrewarm;
    volum::nam_cache::FeedPrewarmZeros(
      *legacyCond, volum::nam_cache::RoundedPrewarmCount(prewarmSamples, kLegacyNamDefaultMaxBufferSize),
      kLegacyNamDefaultMaxBufferSize);
    wc.condition_dsp = std::move(legacyCond);
    auto legacyWn = wc.create(kWaveNetWeights, expectedSr);
    legacyWn->Reset(48000.0, kLegacyNamDefaultMaxBufferSize);
    ResamplingNAM legacyWrapped(std::move(legacyWn), 48000.0);
    legacyWrapped.Reset(48000.0, kBlockSize);
    const auto legacyOut = renderResampling(legacyWrapped);

    {
      nam::dspData unfixedCopy = conf;
      ResamplingNAM unfixed(nam::get_dsp(unfixedCopy), 48000.0);
      unfixed.Reset(48000.0, kBlockSize);
      CHECK_FALSE(SameBits(renderResampling(unfixed), legacyOut));
    }
    {
      nam::dspData fixedCopy = conf;
      auto raw = nam::get_dsp(fixedCopy);
      auto plan = FinishLegacyLstmPrewarm(raw.get(), conf);
      ResamplingNAM fixed(std::move(raw), 48000.0, std::move(plan));
      fixed.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(fixed), legacyOut));
    }
    // Combined BuildDspFromData + ResamplingNAM path (PR #60 + #61) must match legacy 4096-block output too.
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(combined), legacyOut));
    }
  }

  // 3) Nested Container -> Container -> LSTM (with and without SR): every nested
  //    ContainerModel::Reset runs an extra DSP::Reset -> prewarm() at DEFAULT.
  for (const double expectedSr : {48000.0, -1.0})
  {
    CAPTURE(expectedSr);
    auto makeInner = [&](float b0, float b1) {
      nlohmann::json inner = {
        {"version", "0.5.4"},
        {"architecture", "SlimmableContainer"},
        {"config",
         {{"submodels", nlohmann::json::array({{{"max_value", 0.5}, {"model", makeLstmJson(b0, expectedSr)}},
                                               {{"max_value", 1.0}, {"model", makeLstmJson(b1, expectedSr)}}})}}},
        {"weights", nlohmann::json::array()},
      };
      if (expectedSr > 0.0)
        inner["sample_rate"] = expectedSr;
      return inner;
    };
    nlohmann::json nestedJson = {
      {"version", "0.5.4"},
      {"architecture", "SlimmableContainer"},
      {"config",
       {{"submodels", nlohmann::json::array({{{"max_value", 0.5}, {"model", makeInner(9.2f, 9.4f)}},
                                             {{"max_value", 1.0}, {"model", makeInner(9.3f, 9.5f)}}})}}},
      {"weights", nlohmann::json::array()},
    };
    if (expectedSr > 0.0)
      nestedJson["sample_rate"] = expectedSr;
    const nam::dspData conf = fillDspData(nestedJson);

    const int rawPrewarm = static_cast<int>(0.5 * expectedSr);
    const int prewarmSamples = rawPrewarm <= 0 ? 1 : rawPrewarm;
    const int legacyPerPrewarm = volum::nam_cache::RoundedPrewarmCount(prewarmSamples, kLegacyNamDefaultMaxBufferSize);
    auto renderLegacyNested = [&](float forgetBias, int legacyPrewarmPasses) {
      std::vector<float> w = makeLstmWeights(forgetBias);
      auto lstm = std::make_unique<nam::lstm::LSTM>(1, 1, 1, 1, 1, w, expectedSr);
      volum::nam_cache::FeedPrewarmZeros(*lstm, legacyPrewarmPasses * legacyPerPrewarm, kLegacyNamDefaultMaxBufferSize);
      ResamplingNAM wrapped(std::move(lstm), 48000.0);
      wrapped.Reset(48000.0, kBlockSize);
      return renderResampling(wrapped);
    };

    // Full (1.0): inner create(2) + outer create_dsp(1) + outer/inner Reset(2) = 5 passes at 4096.
    // Lite (0.0 before Reset): inner create(2) + SetSlimmableSize(sr,0)(3) + outer/inner Reset(2) = 7 passes.
    for (const auto [slimSize, bias, passes] :
         std::vector<std::tuple<double, float, int>>{{1.0, 9.5f, 5}, {0.0, 9.4f, 7}})
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, slimSize, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(combined), renderLegacyNested(bias, passes)));
    }
    // Live switch to Lite AFTER Reset: inner create(2) + SetSlimmableSize(sr,128) inner Reset(1) = 3 passes at 4096.
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      combined.SetSlimmableSize(0.0);
      CHECK(SameBits(renderResampling(combined), renderLegacyNested(9.4f, 3)));
    }
  }

  // 4) Real SlimmableWavenet -> condition_dsp(LSTM): no-op slice change
  //    (allowed_channels=[1]) must NOT inject extra zeros, while a real slice
  //    change (allowed_channels=[1, 2]) must compensate the newly created LSTM.
  {
    nlohmann::json noOpSlimWn = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"condition_dsp", makeLstmJson(9.5f, -1.0)},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 1},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false},
                                           {"slimmable",
                                            {{"method", "slice_channels_uniform"},
                                             {"kwargs", {{"allowed_channels", nlohmann::json::array({1})}}}}}}})}}},
      {"weights", kWaveNetWeights},
    };
    const nam::dspData conf = fillDspData(noOpSlimWn);

    // Reference: WaveNet with condition_dsp(LSTM) at -1 SR (no rebuild on Lite because allowed_channels=[1]).
    auto wc = nam::wavenet::parse_config_json(noOpSlimWn["config"], -1.0);
    std::vector<float> lstmW = makeLstmWeights(9.5f);
    auto legacyCond = std::make_unique<nam::lstm::LSTM>(1, 1, 1, 1, 1, lstmW, -1.0);
    volum::nam_cache::FeedPrewarmZeros(*legacyCond, kLegacyNamDefaultMaxBufferSize, kLegacyNamDefaultMaxBufferSize);
    wc.condition_dsp = std::move(legacyCond);
    auto legacyWn = wc.create(kWaveNetWeights, -1.0);
    legacyWn->Reset(48000.0, kLegacyNamDefaultMaxBufferSize);
    ResamplingNAM legacyWrapped(std::move(legacyWn), 48000.0);
    legacyWrapped.Reset(48000.0, kBlockSize);
    const auto legacyOut = renderResampling(legacyWrapped);

    for (const double slimSize : {1.0, 0.0})
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, slimSize, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(combined), legacyOut));
    }
    // Live post-Reset no-op SetSlimmableSize(0.0) must also match legacyOut.
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      combined.SetSlimmableSize(0.0);
      CHECK(SameBits(renderResampling(combined), legacyOut));
    }

    // Genuine slice-changing SlimmableWavenet (channels=2, allowed_channels=[1, 2])
    // with condition_dsp(LSTM): switching to Lite (0.0) rebuilds the inner WaveNet
    // and condition_dsp, so the newly built LSTM must receive legacy 4096-block warmup.
    const std::vector<float> kSlim2Weights = {
      0.5f,  0.2f, // _rechannel (1 -> 2)
      0.25f, 0.25f, 0.1f, 0.1f, 0.15f, 0.05f, 0.15f, 0.05f, 0.0f, 0.0f, // _conv (2 -> 2, k=2 + bias)
      1.0f,  0.5f, // _input_mixin (1 -> 2)
      0.5f,  0.1f,  0.1f, 0.4f, 0.0f,  0.0f, // _1x1 (2 -> 2 + bias)
      1.0f,  0.3f, // _head_rechannel (2 -> 1)
      1.0f, // _head_scale
    };
    nlohmann::json realSlimWn = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"condition_dsp", makeLstmJson(9.5f, -1.0)},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 2},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false},
                                           {"slimmable",
                                            {{"method", "slice_channels_uniform"},
                                             {"kwargs", {{"allowed_channels", nlohmann::json::array({1, 2})}}}}}}})}}},
      {"weights", kSlim2Weights},
    };
    const nam::dspData slim2Conf = fillDspData(realSlimWn);

    // Legacy 4096-block references for the 1-channel Lite slice of realSlimWn:
    // extract_slimmed_weights takes first row/col of each layer -> weights match
    // {0.5, 0.25, 0.25, 0.0, 1.0, 0.5, 0.0, 1.0, 1.0} = kWaveNetWeights.
    auto makeLegacySlimLite = [&](bool singleResetOnly) {
      auto wcLite = nam::wavenet::parse_config_json(noOpSlimWn["config"], -1.0);
      std::vector<float> lstmWLite = makeLstmWeights(9.5f);
      auto legacyCondLite = std::make_unique<nam::lstm::LSTM>(1, 1, 1, 1, 1, lstmWLite, -1.0);
      volum::nam_cache::FeedPrewarmZeros(*legacyCondLite, kLegacyNamDefaultMaxBufferSize, NAM_DEFAULT_MAX_BUFFER_SIZE);
      wcLite.condition_dsp = std::move(legacyCondLite);
      auto legacyLiteWn = wcLite.create(kWaveNetWeights, -1.0);
      if (singleResetOnly)
      {
        // Post-Reset live SetSlimmableSize(0.0) calls pack->model->Reset(48000, 128) once (no second prewarm).
        ResamplingNAM wrapped(std::move(legacyLiteWn), 48000.0, /*singlePrewarm=*/true);
        wrapped.Reset(48000.0, kBlockSize);
        return renderResampling(wrapped);
      }
      // Pre-Reset SetSlimmableSize(0.0) stages 1-ch WaveNet, then ResamplingNAM::Reset runs ResetAndPrewarm.
      ResamplingNAM wrapped(std::move(legacyLiteWn), 48000.0);
      wrapped.Reset(48000.0, kBlockSize);
      return renderResampling(wrapped);
    };
    const auto legacySlimLitePreResetOut = makeLegacySlimLite(false);
    const auto legacySlimLiteLiveOut = makeLegacySlimLite(true);

    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(slim2Conf, 0.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      CHECK(SameBits(renderResampling(combined), legacySlimLitePreResetOut));
    }
    // Live post-Reset SetSlimmableSize(0.0) rebuilds the 1-ch WaveNet + LSTM and must match legacySlimLiteLiveOut.
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(slim2Conf, 1.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(48000.0, kBlockSize);
      combined.SetSlimmableSize(0.0);
      CHECK(SameBits(renderResampling(combined), legacySlimLiteLiveOut));
    }
  }

  // 5) WaveNet -> condition_dsp(SlimmableContainer -> WaveNet): ContainerModel
  //    does not forward SetMaxBufferSize, so ResamplingNAM must cap encapsulated
  //    block size at <= 128 for Reset and Process even when host block is 256/512
  //    (both native 48 kHz and resampled 44.1 kHz).
  {
    nlohmann::json childWn = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"sample_rate", 48000.0},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 1},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false}}})}}},
      {"weights", kWaveNetWeights},
    };
    nlohmann::json condContainer = {
      {"version", "0.5.4"},
      {"architecture", "SlimmableContainer"},
      {"sample_rate", 48000.0},
      {"config", {{"submodels", nlohmann::json::array({{{"max_value", 1.0}, {"model", childWn}}})}}},
      {"weights", nlohmann::json::array()},
    };
    nlohmann::json outerWn = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"sample_rate", 48000.0},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"condition_dsp", condContainer},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 1},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false}}})}}},
      {"weights", kWaveNetWeights},
    };
    const nam::dspData conf = fillDspData(outerWn);

    for (const auto [hostSr, hostBlk] : std::vector<std::pair<double, int>>{{48000.0, 256}, {44100.0, 512}})
    {
      bool singlePrewarm = true;
      volum::nam_cache::LegacyLstmPrewarmPlan plan;
      auto raw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
      CHECK_FALSE(singlePrewarm);
      CHECK(plan.maxEncapsulatedBlockSizeCap == NAM_DEFAULT_MAX_BUFFER_SIZE);
      ResamplingNAM combined(std::move(raw), 48000.0, singlePrewarm, std::move(plan));
      combined.Reset(hostSr, hostBlk);

      std::vector<NAM_SAMPLE> in(static_cast<size_t>(hostBlk));
      std::vector<NAM_SAMPLE> out(static_cast<size_t>(hostBlk), 0.0);
      for (int i = 0; i < hostBlk; ++i)
        in[static_cast<size_t>(i)] = static_cast<NAM_SAMPLE>(0.15 * std::sin(0.05 * i));
      combined.process(in.data(), out.data(), hostBlk);
      bool allFinite = true;
      for (NAM_SAMPLE s : out)
        allFinite = allFinite && std::isfinite(s);
      CHECK(allFinite);

      // Compare against chunk-safe 128-frame run of the same model at native rate.
      if (hostSr == 48000.0)
      {
        bool spRef = true;
        volum::nam_cache::LegacyLstmPrewarmPlan refPlan;
        auto refRaw = volum::nam_cache::BuildDspFromData(conf, 1.0, &spRef, &refPlan);
        ResamplingNAM ref(std::move(refRaw), 48000.0, spRef, std::move(refPlan));
        ref.Reset(48000.0, 128);
        std::vector<NAM_SAMPLE> refOut(static_cast<size_t>(hostBlk), 0.0);
        for (int off = 0; off < hostBlk; off += 128)
          ref.process(in.data() + off, refOut.data() + off, 128);
        CHECK(SameBits(out, refOut));
      }
    }

    // Also verify WaveNet -> condition_dsp(SlimmableContainer -> LSTM) with
    // unknown SR (-1) and host block 256: buffer cap must preserve the exact
    // uncapped 256-frame ResetAndPrewarm zero count (2 * 256 = 512, total 12800).
    nlohmann::json lstmCondContainer = {
      {"version", "0.5.4"},
      {"architecture", "SlimmableContainer"},
      {"config", {{"submodels", nlohmann::json::array({{{"max_value", 1.0}, {"model", makeLstmJson(9.5f, -1.0)}}})}}},
      {"weights", nlohmann::json::array()},
    };
    nlohmann::json wnCondContainerLstm = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"condition_dsp", lstmCondContainer},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 1},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false}}})}}},
      {"weights", kWaveNetWeights},
    };
    const nam::dspData condLstmConf = fillDspData(wnCondContainerLstm);

    // Legacy 4096-construction + uncapped 256-frame ResetAndPrewarm reference:
    // Container create(1) + Container create_dsp(1) + outer WaveNet prewarm(1) = 3 * 4096 = 12288,
    // plus ResetAndPrewarm(48000, 256) = 2 * 256 = 512 => 12800 total zeros before audio.
    auto wcRef = nam::wavenet::parse_config_json(wnCondContainerLstm["config"], -1.0);
    std::vector<float> lstmWRef = makeLstmWeights(9.5f);
    auto refCondLstm = std::make_unique<nam::lstm::LSTM>(1, 1, 1, 1, 1, lstmWRef, -1.0);
    volum::nam_cache::FeedPrewarmZeros(
      *refCondLstm, 2 * kLegacyNamDefaultMaxBufferSize, kLegacyNamDefaultMaxBufferSize);
    wcRef.condition_dsp = std::move(refCondLstm);
    auto refOuterWn = wcRef.create(kWaveNetWeights, -1.0);
    refOuterWn->Reset(48000.0, kLegacyNamDefaultMaxBufferSize); // 1 * 4096 = 4096 -> total 12288
    ResamplingNAM refWrapped(std::move(refOuterWn), 48000.0);
    refWrapped.Reset(48000.0, 256); // 2 * 256 = 512 -> total 12800

    bool spLstm = true;
    volum::nam_cache::LegacyLstmPrewarmPlan lstmCapPlan;
    auto combRaw = volum::nam_cache::BuildDspFromData(condLstmConf, 1.0, &spLstm, &lstmCapPlan);
    CHECK_FALSE(spLstm);
    CHECK(lstmCapPlan.maxEncapsulatedBlockSizeCap == NAM_DEFAULT_MAX_BUFFER_SIZE);
    ResamplingNAM combWrapped(std::move(combRaw), 48000.0, spLstm, std::move(lstmCapPlan));
    combWrapped.Reset(48000.0, 256);

    std::vector<NAM_SAMPLE> in256(256), outComb(256), outRef(256);
    for (int i = 0; i < 256; ++i)
      in256[static_cast<size_t>(i)] = static_cast<NAM_SAMPLE>(0.15 * std::sin(0.05 * i));
    combWrapped.process(in256.data(), outComb.data(), 256);
    refWrapped.process(in256.data(), outRef.data(), 256);
    CHECK(SameBits(outComb, outRef));
  }

  // 6) Outer SlimmableContainer without sample_rate metadata (-1) wrapping a
  //    44.1 kHz feed-forward child must preserve ContainerModel's legacy
  //    effective rate (-1 -> 48 kHz fallback), resampling, and latency.
  {
    nlohmann::json child44k = {
      {"version", "0.5.4"},
      {"architecture", "WaveNet"},
      {"sample_rate", 44100.0},
      {"config",
       {{"in_channels", 1},
        {"head_scale", 1.0},
        {"layers", nlohmann::json::array({{{"input_size", 1},
                                           {"condition_size", 1},
                                           {"head_size", 1},
                                           {"channels", 1},
                                           {"kernel_size", 2},
                                           {"dilations", nlohmann::json::array({1})},
                                           {"activation", "Tanh"},
                                           {"gated", false},
                                           {"head_bias", false}}})}}},
      {"weights", kWaveNetWeights},
    };
    nlohmann::json outerNoSr = {
      {"version", "0.5.4"},
      {"architecture", "SlimmableContainer"},
      {"config", {{"submodels", nlohmann::json::array({{{"max_value", 1.0}, {"model", child44k}}})}}},
      {"weights", nlohmann::json::array()},
    };
    const nam::dspData conf = fillDspData(outerNoSr);

    nam::dspData legacyCopy = conf;
    auto legacyRaw = nam::get_dsp(legacyCopy);
    const double legacySr = GetNAMSampleRate(legacyRaw);
    ResamplingNAM legacyWrapped(std::move(legacyRaw), legacySr);
    legacyWrapped.Reset(48000.0, kBlockSize);

    bool singlePrewarm = true;
    volum::nam_cache::LegacyLstmPrewarmPlan plan;
    auto combinedRaw = volum::nam_cache::BuildDspFromData(conf, 1.0, &singlePrewarm, &plan);
    CHECK(combinedRaw->GetExpectedSampleRate() == doctest::Approx(NAM_UNKNOWN_EXPECTED_SAMPLE_RATE));
    const double combinedSr = GetNAMSampleRate(combinedRaw);
    ResamplingNAM combinedWrapped(std::move(combinedRaw), combinedSr, singlePrewarm, std::move(plan));
    combinedWrapped.Reset(48000.0, kBlockSize);

    CHECK(combinedWrapped.GetEncapsulatedSampleRate() == doctest::Approx(legacyWrapped.GetEncapsulatedSampleRate()));
    CHECK(combinedWrapped.GetLatency() == legacyWrapped.GetLatency());
    CHECK_FALSE(combinedWrapped.HasResampler());
    CHECK(SameBits(renderResampling(combinedWrapped), renderResampling(legacyWrapped)));
  }
}
