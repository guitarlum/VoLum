#include "third_party/doctest.h"
#include "VoLumTestTempDir.h"

#include "../VoLumSharedDspCache.h"
#define VOLUM_DSP_STAGING_SKIP_WDL
#include "../VoLumResamplingNam.h"

#include "activations.h"
#include "get_dsp.h"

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
using volum::nam_cache::GlobalDspCache;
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
      if (auto* slim = dynamic_cast<nam::SlimmableModel*>(refCore.get()))
        slim->SetSlimmableSize(slimSize);

      bool singlePrewarm = false;
      auto newCore = volum::nam_cache::BuildDspFromData(*shared, slimSize, &singlePrewarm);
      REQUIRE(newCore != nullptr);
      CheckMetadataMatches(*newCore, *refCore);

      const bool refHasFeedForwardRf = refCore->FeedForwardReceptiveField() > 0;
      auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0);
      refWrap->Reset(48000.0, 64);
      if (refHasFeedForwardRf)
        refWrap->prewarm(); // emulate legacy ResetAndPrewarm on A2 models (others already ran ResetAndPrewarm)

      auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm);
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
  bool singlePrewarm = true;
  auto newCore = volum::nam_cache::BuildDspFromData(lstmData, 1.0, &singlePrewarm);
  CHECK_FALSE(singlePrewarm);
  CheckMetadataMatches(*newCore, *refCore);

  // Reference uses ResamplingNAM default (singlePrewarm=false -> ResetAndPrewarm).
  auto refWrap = std::make_unique<ResamplingNAM>(std::move(refCore), 48000.0);
  auto newWrap = std::make_unique<ResamplingNAM>(std::move(newCore), 48000.0, singlePrewarm);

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
    auto badWrap = std::make_unique<ResamplingNAM>(nam::get_dsp(badCopy), 48000.0, /*singlePrewarm=*/true);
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
