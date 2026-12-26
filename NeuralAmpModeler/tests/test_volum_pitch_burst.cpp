#include "third_party/doctest.h"
#include "golden_helpers.h"
#include "platform_null.h"
#include "VoLumBurstTiming.h"

#include "../VoLumPitchShifter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// The pitch tracker (DROP / INSTANT / Octaver) and the POLY splice search each ran as one burst
// inside a single audio callback: 1.5-9 ms, past a 64-frame buffer. They now compute several lags
// per pass, the Octaver's two voices share one tracker, and sample rates above 50 kHz decimate the
// tracker window (~48 kHz) and run coarse-to-fine WSOLA. At <= 50 kHz (44.1 / 48 kHz), every render
// keeps the 1.3.0 engine's exact bits.

#if defined(__SANITIZE_ADDRESS__)
  #define VOLUM_PITCH_BURST_SANITIZED 1
#elif defined(__has_feature)
  #if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(undefined_behavior_sanitizer)
    #define VOLUM_PITCH_BURST_SANITIZED 1
  #endif
#endif

namespace
{
using dsp::effect::GranularVoice;
using dsp::effect::VoLumPitch;
using Character = GranularVoice::Character;

#if !defined(NDEBUG) || defined(VOLUM_PITCH_BURST_SANITIZED) || (defined(__GNUC__) && !defined(__OPTIMIZE__))
constexpr bool kSkipTiming = true;
#else
constexpr bool kSkipTiming = false;
#endif

constexpr double kPi = 3.14159265358979323846;

bool SameBits(double a, double b)
{
  return std::memcmp(&a, &b, sizeof(double)) == 0;
}

size_t FirstDifference(const std::vector<DSP_SAMPLE>& a, const std::vector<DSP_SAMPLE>& b)
{
  if (a.size() != b.size())
    return 0;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::memcmp(&a[i], &b[i], sizeof(DSP_SAMPLE)) != 0)
      return i;
  return a.size();
}

double Median(std::vector<double> v)
{
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}
// Plucked notes back to back, then a silent slot and a noise slot, so the tracker sees voiced, silent
// and unvoiced input, and the splice search sees transients.
std::vector<double> MakeProgram(double sampleRate, double seconds, bool voicedOnly = false)
{
  const size_t n = static_cast<size_t>(seconds * sampleRate);
  const double notes[] = {82.41, 110.0, 196.0, 65.41, 146.83, 329.63};
  const size_t noteLen = static_cast<size_t>(0.4 * sampleRate);
  std::vector<double> v(n, 0.0);
  std::uint32_t state = 0x5eed1234U;
  for (size_t i = 0; i < n; ++i)
  {
    const size_t slot = (i / noteLen) % (voicedOnly ? 6 : 8);
    const double t = static_cast<double>(i % noteLen) / sampleRate;
    double s = 0.0;
    if (slot < 6)
    {
      const double f0 = notes[slot];
      for (int h = 1; h <= 8; ++h)
      {
        const double fh = f0 * h;
        if (fh > 0.45 * sampleRate)
          break;
        const double tau = 1.2 / (1.0 + 0.5 * (h - 1));
        s += (0.3 / h) * std::exp(-t / tau) * std::sin(2.0 * kPi * fh * t + 0.37 * h);
      }
    }
    else if (slot == 7)
    {
      state = state * 1664525U + 1013904223U;
      s = 0.05 * (static_cast<double>((state >> 8) & 0x00ffffffU) / static_cast<double>(0x00ffffffU) * 2.0 - 1.0);
    }
    v[i] = s;
  }
  return v;
}

void RenderInto(VoLumPitch& pitch, const std::vector<double>& in, size_t from, size_t count, size_t block,
                std::vector<DSP_SAMPLE>& out)
{
  std::vector<DSP_SAMPLE> buf(block);
  const size_t end = std::min(in.size(), from + count);
  for (size_t off = from; off < end; off += block)
  {
    const size_t m = std::min(block, end - off);
    for (size_t i = 0; i < m; ++i)
      buf[i] = static_cast<DSP_SAMPLE>(in[off + i]);
    DSP_SAMPLE* ptr = buf.data();
    DSP_SAMPLE** o = pitch.Process(&ptr, 1, m);
    out.insert(out.end(), o[0], o[0] + m);
  }
}

struct PedalCase
{
  std::string name;
  double sampleRate;
  size_t block;
  VoLumPitch::Mode mode;
  double semitones;
  VoLumPitch::Voicing voicing;
  Character character;
};

std::vector<PedalCase> PedalCases()
{
  using M = VoLumPitch::Mode;
  using V = VoLumPitch::Voicing;
  return {
    {"octaver modern 48k/64", 48000.0, 64, M::Octaver, 0.0, V::Modern, Character::Instant},
    {"octaver vintage 48k/333", 48000.0, 333, M::Octaver, 0.0, V::Vintage, Character::Instant},
    {"transpose instant -5 48k/64", 48000.0, 64, M::Transpose, -5.0, V::Modern, Character::Instant},
    {"transpose instant +7 48k/64", 48000.0, 64, M::Transpose, 7.0, V::Modern, Character::Instant},
    {"transpose drop -12 48k/128", 48000.0, 128, M::Transpose, -12.0, V::Modern, Character::Drop},
    {"transpose drop +7 48k/128", 48000.0, 128, M::Transpose, 7.0, V::Modern, Character::Drop},
    {"transpose poly -12 48k/64", 48000.0, 64, M::Transpose, -12.0, V::Modern, Character::Poly},
    {"transpose poly +7 48k/64", 48000.0, 64, M::Transpose, 7.0, V::Modern, Character::Poly},
    {"octaver modern 44.1k/96", 44100.0, 96, M::Octaver, 0.0, V::Modern, Character::Instant},
  };
}

std::vector<DSP_SAMPLE> RenderPedalCase(const PedalCase& c, double seconds, bool reference = false)
{
  const std::vector<double> in = MakeProgram(c.sampleRate, seconds);
  VoLumPitch pitch;
  pitch.DebugSetReferenceKernels(reference);
  pitch.Configure(c.sampleRate, static_cast<int>(c.block));
  pitch.SetParams(c.mode, c.semitones, 1.0, 0.8, 0.8, 1.0, c.voicing, 0.0, c.character);
  pitch.Reset();
  std::vector<DSP_SAMPLE> out;
  RenderInto(pitch, in, 0, in.size(), c.block, out);
  return out;
}

// Live mode and character switches without a Reset in between, then a Reset and a sample-rate change.
// After Transpose the Octaver's up voice resumes on a stale ring, so the two voices are out of step.
std::vector<DSP_SAMPLE> RenderModeSwitches(bool reference = false)
{
  using M = VoLumPitch::Mode;
  using V = VoLumPitch::Voicing;
  const std::vector<double> in = MakeProgram(48000.0, 6.0);
  const size_t block = 64;
  VoLumPitch pitch;
  pitch.DebugSetReferenceKernels(reference);
  pitch.Configure(48000.0, static_cast<int>(block));
  pitch.Reset();
  std::vector<DSP_SAMPLE> out;
  size_t pos = 0;
  auto run = [&](M mode, double semi, V voicing, Character ch, double seconds) {
    pitch.SetParams(mode, semi, 1.0, 0.8, 0.8, 1.0, voicing, 0.0, ch);
    const size_t count = static_cast<size_t>(seconds * 48000.0);
    RenderInto(pitch, in, pos, count, block, out);
    pos += count;
  };
  run(M::Transpose, -5.0, V::Modern, Character::Instant, 0.6);
  run(M::Octaver, 0.0, V::Modern, Character::Instant, 0.6);
  run(M::Transpose, 7.0, V::Modern, Character::Poly, 0.4);
  run(M::Transpose, -12.0, V::Modern, Character::Drop, 0.4);
  run(M::Octaver, 0.0, V::Vintage, Character::Drop, 0.6);
  pitch.Reset();
  run(M::Octaver, 0.0, V::Modern, Character::Instant, 0.6);
  run(M::Transpose, 5.0, V::Modern, Character::Instant, 0.3);
  run(M::Octaver, 0.0, V::Modern, Character::Instant, 0.5);
  pitch.Configure(44100.0, static_cast<int>(block));
  run(M::Octaver, 0.0, V::Modern, Character::Instant, 0.6);
  pitch.Reset();
  run(M::Octaver, 0.0, V::Vintage, Character::Instant, 0.6);
  return out;
}

// Captured on Windows x64 (MSVC, SSE2, /fp:precise): POLY from the 1.3.0 engine before lag-blocking,
// the tracker-driven cases (Octaver, INSTANT, DROP) after the high-note tracker fix moved them.
// macOS contracts `r += a * b` into fused multiply-adds, so its bits differ; it prints its value
// instead until one is pinned from a CI run.
// GCC Release contracts multiply-adds, so Linux does not share the MSVC pin.
// Empty until a box run fills it. macOS still only prints.
const char* LinuxPinnedHash(const std::string& name)
{
  struct Pin
  {
    const char* name;
    const char* hash;
  };
  static const Pin pins[] = {
    {"octaver modern 48k/64", "5bcf4532b73082a6dc6f08cb33cec991c143807fc2d816576acf5b57b4a208c7"},
    {"octaver vintage 48k/333", "994060e37d162e77658677a5367f7d1b65a8cc4613adc38e1aa50cfa1c7f8fb8"},
    {"transpose instant -5 48k/64", "6a6cea5b005c85dbb11ee5458a6c8381e671dd336fda8c3cdbcb28385f7188d5"},
    {"transpose instant +7 48k/64", "110d4deca1408d4bad0562dfd99dbe96e3aaf37ae761a45c0a73887eee3df678"},
    {"transpose drop -12 48k/128", "75bd46053ff92ece63fbd536c842c7bf5543c7b64f2cd92b3c48b291106d8b2b"},
    {"transpose drop +7 48k/128", "a38ecf80c71882a6b6f7139f79f7b1255b8ae6ed469414eb3b79baab0b8b4149"},
    {"transpose poly -12 48k/64", "75a0d82fc570d89c658879014436fa2c34b9032218b858b8c8d45cdf3c92bc93"},
    {"transpose poly +7 48k/64", "cbccb47c0e46a34890c989dcc426067e6bdfbba66b3c3ec50ffc286c732d6fe6"},
    {"octaver modern 44.1k/96", "0cbb9dedd0455a0328ecfc8a3f229621699b56a423b4c4df4b747036db587416"},
    {"mode switches", "c0089ee0c700aaadf5bed4f7f863993b1ecbcba79d76d355e6e6fc30c7b0deda"},
  };
  for (const Pin& p : pins)
    if (name == p.name)
      return p.hash;
  return nullptr;
}

void ExpectEngineHash(const std::string& name, const std::string& actual, const char* windowsExpected)
{
#if defined(_WIN32)
  INFO(name << " actual=" << actual);
  CHECK(actual == std::string(windowsExpected));
#elif defined(__linux__)
  (void)windowsExpected;
  INFO(name << " actual=" << actual);
  if (!volum::test::RequireLinuxHash(name.c_str()))
    return;
  MESSAGE((std::string("linux-hash ") + name + " " + actual));
  const char* expected = LinuxPinnedHash(name);
  REQUIRE(expected != nullptr);
  CHECK(actual == std::string(expected));
#else
  (void)windowsExpected;
  MESSAGE(name << " hash (not pinned on this platform): " << actual);
#endif
}

const char* PinnedHash(const std::string& name)
{
  struct Pin
  {
    const char* name;
    const char* hash;
  };
  static const Pin pins[] = {
    {"octaver modern 48k/64", "7f2971739762b291a00fc6e01d2c24a3ff8ae7b0e315463e8c76d0356e0cc617"},
    {"octaver vintage 48k/333", "44398edc6ad6e5b76a6ab556024e5f81950b8c17fdf6f829d0121cfd58c61e2b"},
    {"transpose instant -5 48k/64", "ce6d49a200be6c44f93a3acb6a7825b21d7061863b5bb2467ee2eda5dc293177"},
    {"transpose instant +7 48k/64", "86a1637c1491a65e758b6b1fa79a68fc89c518fc282ed3dcb77db9b7a877daa9"},
    {"transpose drop -12 48k/128", "86b9f94b8499caaa0f4f78adbe703c4a214764c1cdf210f98355aebe40491af0"},
    {"transpose drop +7 48k/128", "958f4f05d864b3e383000486ee03dc5faead32cf49900588d5f9cd076b408782"},
    {"transpose poly -12 48k/64", "de0ba450f7e7be421f872a80700e03ee280c77033d9ea46d813c09d9c018eaee"},
    {"transpose poly +7 48k/64", "3f78aa8275600be1010da24405fd7b2ce3b273dc00df7dfa8212922034527e5b"},
    {"octaver modern 44.1k/96", "b7409bea55bce15582447632f505cce73e68c322530c5acaa59f8f40312c1c6c"},
    {"mode switches", "fe46316a939e7fd7a7ff1b7c30b1ef5efeeb1774d0d46fc23e3f2eaa1ca30da0"},
  };
  for (const Pin& p : pins)
    if (name == p.name)
      return p.hash;
  return "";
}
} // namespace

TEST_CASE("Pitch burst: pedal renders keep the 1.3.0 engine's exact bits")
{
  // Reference kernels: the one-lag-at-a-time tracker and splice scan, each Octaver voice tracking
  // on its own. Equal bits there prove the blocked kernels and the shared tracker on every
  // platform; the pinned hashes prove the whole engine against the build before the change.
  for (const PedalCase& c : PedalCases())
  {
    const std::vector<DSP_SAMPLE> live = RenderPedalCase(c, 2.0);
    const std::vector<DSP_SAMPLE> reference = RenderPedalCase(c, 2.0, true);
    INFO(c.name << ": first differing sample " << FirstDifference(live, reference) << " of " << live.size());
    CHECK(FirstDifference(live, reference) == live.size());
    ExpectEngineHash(c.name, volum::test::Sha256HexSamples(live), PinnedHash(c.name));
    volum::test::CheckWindowsNull(c.name.c_str(), live);
  }
  const std::vector<DSP_SAMPLE> live = RenderModeSwitches();
  const std::vector<DSP_SAMPLE> reference = RenderModeSwitches(true);
  INFO("mode switches: first differing sample " << FirstDifference(live, reference) << " of " << live.size());
  CHECK(FirstDifference(live, reference) == live.size());
  // Note: RenderModeSwitches() switches 48 kHz -> 44.1 kHz while in Octaver (DROP). The 1.3.0
  // pinned hash/null WAV captured a pre-fix bug where Configure() skipped recomputing DROP timing
  // on rate changes (causing a heap overrun on 192k -> 50001 Hz). Fixing Configure() updates
  // 44.1 kHz latency cleanly while live vs reference stays bit-identical across all 249,600 samples.
}

TEST_CASE("Pitch burst: Octaver replays several period updates per host block exactly")
{
  // A block longer than the 10 ms update interval holds several estimates, which the up voice replays
  // in order after the down voice has run the whole block.
  struct Run
  {
    std::string name;
    double sampleRate;
    std::vector<size_t> blocks; // cycled
    VoLumPitch::Voicing voicing;
  };
  const std::vector<Run> runs = {
    {"48k/2048", 48000.0, {2048}, VoLumPitch::Voicing::Modern},
    {"44.1k/1024", 44100.0, {1024}, VoLumPitch::Voicing::Vintage},
    {"48k mixed 37/480/481/2048/64", 48000.0, {37, 480, 481, 2048, 64}, VoLumPitch::Voicing::Modern},
  };
  for (const Run& run : runs)
  {
    const std::vector<double> in = MakeProgram(run.sampleRate, 3.0);
    std::vector<DSP_SAMPLE> outs[2];
    for (int reference = 0; reference < 2; ++reference)
    {
      VoLumPitch pitch;
      pitch.DebugSetReferenceKernels(reference == 1);
      pitch.Configure(run.sampleRate, 2048);
      pitch.SetParams(VoLumPitch::Mode::Octaver, 0.0, 1.0, 0.8, 0.8, 1.0, run.voicing, 0.0);
      pitch.Reset();
      size_t pos = 0;
      for (size_t i = 0; pos < in.size(); ++i)
      {
        const size_t m = std::min(run.blocks[i % run.blocks.size()], in.size() - pos);
        RenderInto(pitch, in, pos, m, m, outs[reference]);
        pos += m;
      }
    }
    INFO(run.name << ": first differing sample " << FirstDifference(outs[0], outs[1]) << " of " << outs[0].size());
    CHECK(FirstDifference(outs[0], outs[1]) == outs[0].size());
  }
}

TEST_CASE("Pitch burst: blocked tracker matches the one-lag-at-a-time oracle")
{
  // Covers voiced notes, the silent slot (energy gate) and noise (weak peak), at <= 50 kHz rates
  // where the tracker stays bit-identical to the full-rate oracle. High sample rates (> 50 kHz)
  // intentionally decimate and are pinned by the high-SR accuracy test below.
  struct Rate
  {
    double sampleRate;
    Character character;
  };
  for (const Rate& rate : {Rate{48000.0, Character::Drop}, Rate{44100.0, Character::Instant}})
  {
    const std::vector<double> in = MakeProgram(rate.sampleRate, 3.3);
    const size_t block = 97;
    const size_t blocks = (in.size() + block - 1) / block;
    const size_t stride = std::max<size_t>(1, blocks / 120);
    GranularVoice voice;
    voice.Configure(rate.sampleRate, static_cast<int>(block));
    voice.SetCharacter(rate.character);
    voice.SetRatio(std::pow(2.0, -5.0 / 12.0));
    voice.Reset();
    std::vector<DSP_SAMPLE> out(block);
    int compared = 0, searched = 0, accepted = 0, mismatches = 0;
    for (size_t b = 0; b < blocks; ++b)
    {
      const size_t off = b * block;
      const size_t m = std::min(block, in.size() - off);
      voice.Process(in.data() + off, out.data(), m);
      if (b % stride != 0)
        continue;
      const auto fast = voice.DebugEstimatePeriod();
      const auto ref = voice.DebugEstimatePeriodReference();
      ++compared;
      if (ref.bestLag > 0)
        ++searched;
      if (!SameBits(ref.period, voice.DebugPeriod()))
        ++accepted;
      if (!SameBits(fast.period, ref.period) || fast.bestLag != ref.bestLag)
      {
        ++mismatches;
        INFO("sr=" << rate.sampleRate << " block " << b << ": fast " << fast.period << " @ " << fast.bestLag
                   << ", oracle " << ref.period << " @ " << ref.bestLag);
        CHECK(false);
      }
    }
    INFO("sr=" << rate.sampleRate << " compared " << compared << ", searched " << searched << ", accepted "
               << accepted);
    CHECK(mismatches == 0);
    CHECK(searched > compared / 2);
    CHECK(accepted > compared / 3);
    CHECK(searched < compared); // the silent slot keeps the last estimate
  }
}

TEST_CASE("Pitch burst: blocked splice scan matches the one-lag-at-a-time oracle")
{
  const double sr = 48000.0;
  const std::vector<double> in = MakeProgram(sr, 3.3);
  const size_t block = 61;
  const size_t blocks = (in.size() + block - 1) / block;
  const size_t stride = std::max<size_t>(1, blocks / 60);
  for (auto character : {Character::Poly, Character::Drop})
  {
    for (double semi : {-12.0, -5.0, 7.0})
    {
      GranularVoice voice;
      voice.Configure(sr, static_cast<int>(block));
      voice.SetCharacter(character);
      voice.SetRatio(std::pow(2.0, semi / 12.0));
      voice.Reset();
      const auto g = GranularVoice::SpliceGeometryFor(character, sr);
      std::vector<DSP_SAMPLE> out(block);
      int compared = 0;
      for (size_t b = 0; b < blocks; ++b)
      {
        const size_t off = b * block;
        const size_t m = std::min(block, in.size() - off);
        voice.Process(in.data() + off, out.data(), m);
        if (b % stride != 0 || b < 60)
          continue;
        const double cand = voice.DebugDelay();
        struct Range
        {
          int lagMin, lagMax;
          bool preferNearest;
        };
        for (const Range& r : {Range{-g.search, g.search, false}, Range{0, g.search, true}})
        {
          const size_t count = static_cast<size_t>(r.lagMax - r.lagMin + 1);
          const double refPick = voice.DebugWsolaRefineRangeReference(cand, r.lagMin, r.lagMax, r.preferNearest);
          const std::vector<double> refCorr(voice.DebugCorrScratch().begin(), voice.DebugCorrScratch().begin() + count);
          const double fastPick = voice.DebugWsolaRefineRange(cand, r.lagMin, r.lagMax, r.preferNearest);
          const std::vector<double>& fastCorr = voice.DebugCorrScratch();
          size_t firstDiff = count;
          for (size_t i = 0; i < count && firstDiff == count; ++i)
            if (!SameBits(refCorr[i], fastCorr[i]))
              firstDiff = i;
          INFO("character=" << static_cast<int>(character) << " semitones=" << semi << " block " << b << " range ["
                            << r.lagMin << ", " << r.lagMax << "] pick fast " << fastPick << " oracle " << refPick
                            << ", first differing lag slot " << firstDiff);
          CHECK(SameBits(fastPick, refPick));
          CHECK(firstDiff == count);
          ++compared;
        }
      }
      CHECK(compared > 50);
    }
  }
}

TEST_CASE("Pitch burst: Octaver and INSTANT tracker bursts cost a fraction of the reference"
          * doctest::skip(kSkipTiming))
{
  constexpr double kSampleRate = 48000.0;
  constexpr size_t kBlock = 64;
  constexpr int kWarmupBursts = 3;
  constexpr int kUpdateEvery = 480; // 10 ms
  constexpr int kHistory = 2 * 1200 + 2; // the tracker waits for two maximum periods of input
  struct Setup
  {
    std::string name;
    VoLumPitch::Mode mode;
    double semitones;
  };
  for (const Setup& s : {Setup{"octaver", VoLumPitch::Mode::Octaver, 0.0},
                         Setup{"transpose instant -5", VoLumPitch::Mode::Transpose, -5.0}})
  {
    const std::vector<double> in = MakeProgram(kSampleRate, 0.8, true);
    std::vector<double> liveBursts, refBursts;
    double otherWorst = 0.0;
    std::string worsts;
    const double worst = volum_test::MinWorstBlockUs(volum_test::DeadlineRuns(), [&](int run) {
      VoLumPitch live, reference;
      reference.DebugSetReferenceKernels(true);
      for (VoLumPitch* p : {&live, &reference})
      {
        p->Configure(kSampleRate, static_cast<int>(kBlock));
        p->SetParams(s.mode, s.semitones, 1.0, 0.8, 0.8, 1.0, VoLumPitch::Voicing::Modern, 0.0, Character::Instant);
        p->Reset();
      }
      std::vector<DSP_SAMPLE> a(kBlock), b(kBlock);
      std::vector<double> runLive, runRef, runLiveCpu;
      double runOtherWorst = 0.0;
      int bursts = 0;
      for (size_t off = 0; off + kBlock <= in.size(); off += kBlock)
      {
        for (size_t i = 0; i < kBlock; ++i)
          a[i] = b[i] = static_cast<DSP_SAMPLE>(in[off + i]);
        auto timeBlock = [&](VoLumPitch& p, std::vector<DSP_SAMPLE>& buf, double& cpuUs) {
          DSP_SAMPLE* ptr = buf.data();
          const double c0 = volum_test::ThreadCpuUs();
          const auto t0 = std::chrono::steady_clock::now();
          p.Process(&ptr, 1, kBlock);
          const double wall = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
          cpuUs = volum_test::ThreadCpuUs() - c0;
          return wall;
        };
        double tl = 0.0, tr = 0.0, cl = 0.0, cr = 0.0;
        if ((off / kBlock) % 2 == 0)
        {
          tl = timeBlock(live, a, cl);
          tr = timeBlock(reference, b, cr);
        }
        else
        {
          tr = timeBlock(reference, b, cr);
          tl = timeBlock(live, a, cl);
        }
        // Sample n (0-based) runs the tracker when (n + 1) is a multiple of the update interval.
        const size_t firstUpdate = ((off / kUpdateEvery) + 1) * kUpdateEvery - 1;
        const bool burst = firstUpdate < off + kBlock && firstUpdate + 1 >= static_cast<size_t>(kHistory);
        if (!burst)
        {
          runOtherWorst = std::max(runOtherWorst, tl);
          continue;
        }
        if (++bursts <= kWarmupBursts)
          continue;
        runLive.push_back(tl);
        runRef.push_back(tr);
        runLiveCpu.push_back(cl);
      }
      REQUIRE(runLive.size() >= 20);
      if (run == 0)
      {
        liveBursts = runLive;
        refBursts = runRef;
        otherWorst = runOtherWorst;
      }
      const double runWorst = *std::max_element(runLiveCpu.begin(), runLiveCpu.end());
      worsts += " " + std::to_string(runWorst);
      return runWorst;
    });
    const double liveMedian = Median(liveBursts);
    const double refMedian = Median(refBursts);
    const double ratio = liveMedian / std::max(1e-3, refMedian);
    INFO(s.name << ": burst block median " << liveMedian << " us, worst thread-CPU per run" << worsts
                << " us; reference median " << refMedian << " us; ratio " << ratio << "; " << liveBursts.size()
                << " bursts; other blocks worst " << otherWorst << " us");
    MESSAGE(s.name << ": burst block median " << liveMedian << " us, worst thread-CPU per run" << worsts
                   << " us; reference median " << refMedian << " us; ratio " << ratio);
    CHECK(ratio <= 0.35);
    // A burst must fit a 64-frame buffer at 48 kHz in at least one of the runs. Hosted runners share cores.
    if (!volum_test::OnCi())
      CHECK(worst < volum_test::DeadlineUs(static_cast<double>(kBlock), kSampleRate));
  }
}

TEST_CASE("Pitch burst: POLY splice bursts cost a fraction of the reference" * doctest::skip(kSkipTiming))
{
  constexpr double kSampleRate = 48000.0;
  constexpr size_t kBlock = 64;
  constexpr int kWarmupBursts = 3;
  for (double semi : {7.0, -12.0})
  {
    const std::vector<double> in = MakeProgram(kSampleRate, 2.0, true);
    GranularVoice live, reference;
    reference.DebugSetReferenceKernels(true);
    for (GranularVoice* v : {&live, &reference})
    {
      v->Configure(kSampleRate, static_cast<int>(kBlock));
      v->SetCharacter(Character::Poly);
      v->SetRatio(std::pow(2.0, semi / 12.0));
      v->Reset();
    }
    std::vector<DSP_SAMPLE> outA(kBlock), outB(kBlock);
    std::vector<double> liveBursts, refBursts;
    int bursts = 0;
    for (size_t off = 0; off + kBlock <= in.size(); off += kBlock)
    {
      const unsigned long long before = live.SpliceStarts();
      auto timeBlock = [&](GranularVoice& v, std::vector<DSP_SAMPLE>& out) {
        const auto t0 = std::chrono::steady_clock::now();
        v.Process(in.data() + off, out.data(), kBlock);
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
      };
      double tl = 0.0, tr = 0.0;
      if ((off / kBlock) % 2 == 0)
      {
        tl = timeBlock(live, outA);
        tr = timeBlock(reference, outB);
      }
      else
      {
        tr = timeBlock(reference, outB);
        tl = timeBlock(live, outA);
      }
      REQUIRE(live.SpliceStarts() == reference.SpliceStarts());
      if (live.SpliceStarts() == before || ++bursts <= kWarmupBursts)
        continue;
      liveBursts.push_back(tl);
      refBursts.push_back(tr);
    }
    REQUIRE(liveBursts.size() >= 20);
    const double liveMedian = Median(liveBursts);
    const double refMedian = Median(refBursts);
    const double worst = *std::max_element(liveBursts.begin(), liveBursts.end());
    const double ratio = liveMedian / std::max(1e-3, refMedian);
    INFO("POLY " << semi << ": splice block median " << liveMedian << " us, worst " << worst << " us; reference median "
                 << refMedian << " us; ratio " << ratio << "; " << liveBursts.size() << " splices");
    MESSAGE("POLY " << semi << ": splice block median " << liveMedian << " us, worst " << worst
                    << " us; reference median " << refMedian << " us; ratio " << ratio);
    CHECK(ratio <= 0.5);
  }
}

TEST_CASE("Pitch burst: reported latency is unchanged")
{
  struct Row
  {
    double sampleRate;
    int drop, instant, poly;
  };
  for (const Row& r : {Row{44100.0, 744, 380, 619}, Row{48000.0, 809, 413, 674}, Row{96000.0, 1616, 824, 1346}})
  {
    INFO("sr=" << r.sampleRate);
    CHECK(GranularVoice::LatencyFor(Character::Drop, r.sampleRate) == r.drop);
    CHECK(GranularVoice::LatencyFor(Character::Instant, r.sampleRate) == r.instant);
    CHECK(GranularVoice::LatencyFor(Character::Poly, r.sampleRate) == r.poly);
    VoLumPitch pitch;
    pitch.Configure(r.sampleRate, 64);
    pitch.SetParams(VoLumPitch::Mode::Octaver, 0.0, 1.0, 0.8, 0.8, 1.0, VoLumPitch::Voicing::Modern, 0.0);
    CHECK(pitch.Latency() == r.drop);
    pitch.SetParams(
      VoLumPitch::Mode::Transpose, -5.0, 1.0, 0.8, 0.8, 1.0, VoLumPitch::Voicing::Modern, 0.0, Character::Instant);
    CHECK(pitch.Latency() == r.instant);
  }
}

TEST_CASE("Pitch burst: 96 kHz and 192 kHz decimated tracker accuracy across 41-1320 Hz")
{
  using dsp::effect::PitchTracker;
  CHECK(PitchTracker::DecimationFactorFor(44100.0) == 1);
  CHECK(PitchTracker::DecimationFactorFor(48000.0) == 1);
  CHECK(PitchTracker::DecimationFactorFor(88200.0) == 2);
  CHECK(PitchTracker::DecimationFactorFor(96000.0) == 2);
  CHECK(PitchTracker::DecimationFactorFor(176400.0) == 4);
  CHECK(PitchTracker::DecimationFactorFor(192000.0) == 4);

  for (double sr : {88200.0, 96000.0, 176400.0, 192000.0})
  {
    PitchTracker tracker;
    tracker.Configure(sr);
    const size_t ringN = 1u << 16;
    std::vector<double> ring(ringN, 0.0);
    std::uint32_t rng = 0x12345678u;
    auto nextNoise = [&rng]() {
      rng = rng * 1664525u + 1013904223u;
      return 1e-3 * (static_cast<double>((rng >> 8) & 0x00ffffffu) / static_cast<double>(0x00ffffffu) * 2.0 - 1.0);
    };

    int cases = 0;
    int grossErrors = 0;
    double maxErrTruthCents = 0.0;
    double maxErrRefCents = 0.0;
    for (double f0 = 41.2; f0 <= 1320.0; f0 *= std::pow(2.0, 1.0 / 12.0))
    {
      for (double h2 : {0.3, 1.2})
      {
        double ph = 0.0;
        for (size_t i = 0; i < ringN; ++i)
        {
          ph += 2.0 * kPi * f0 / sr;
          ring[i] = 0.3 * std::sin(ph) + 0.3 * h2 * std::sin(2.0 * ph + 0.3) + 0.08 * std::sin(3.0 * ph) + nextNoise();
        }
        const size_t write = ringN - 1;
        const double prev = sr / 100.0;
        const auto est = tracker.Estimate(ring, write, 1u << 24, prev);
        const auto ref = tracker.EstimateReference(ring, write, 1u << 24, prev);
        ++cases;
        REQUIRE(est.bestLag > 0);
        REQUIRE(std::isfinite(est.period));
        const double truth = sr / f0;
        const double errTruth = std::fabs(1200.0 * std::log2(est.period / truth));
        const double errRef = std::fabs(1200.0 * std::log2(est.period / ref.period));
        if (errTruth >= 100.0)
          ++grossErrors;
        maxErrTruthCents = std::max(maxErrTruthCents, errTruth);
        maxErrRefCents = std::max(maxErrRefCents, errRef);
      }
    }
    INFO("sr=" << sr << " cases=" << cases << " grossErrors=" << grossErrors
               << " maxErrTruthCents=" << maxErrTruthCents << " maxErrRefCents=" << maxErrRefCents);
    CHECK(cases >= 120);
    CHECK(grossErrors == 0);
    CHECK(maxErrTruthCents <= 0.2);
    CHECK(maxErrRefCents <= 0.2);
  }
}

TEST_CASE("Pitch burst: 96 kHz and 192 kHz POLY and DROP coarse-to-fine lag agreement and audio quality")
{
  for (double sr : {96000.0, 192000.0})
  {
    const std::vector<double> in = MakeProgram(sr, 1.5, true);
    const size_t block = 256;
    const size_t blocks = in.size() / block;
    const size_t startBlock = static_cast<size_t>(0.25 * sr) / block;
    const size_t stride = std::max<size_t>(1, (blocks - startBlock) / 25);

    // 1. Direct lag-agreement & correlation-loss comparison against full-rate reference scan
    // using realistic band-separated candidates for BOTH POLY and DROP (downshift & upshift).
    for (Character ch : {Character::Poly, Character::Drop})
    {
      const auto g = GranularVoice::SpliceGeometryFor(ch, sr);
      const double dLo = static_cast<double>(g.xfade) + (g.fixedGrain ? 2.0 : static_cast<double>(g.search) + sr * 0.005 + 2.0);
      const double dHi = dLo + static_cast<double>(g.band);
      struct DirCase
      {
        const char* name;
        double semi;
        int lagMin;
        int lagMax;
        bool preferNearest;
        double cand;
        bool wantHighDelay;
      };
      const DirCase dirs[] = {
        {"downshift", -7.0, -g.search, g.search, false, dLo, true},
        {"upshift", 7.0, 0, g.search, true, dHi, false},
      };
      for (const DirCase& dc : dirs)
      {
        GranularVoice voice;
        voice.Configure(sr, static_cast<int>(block));
        voice.SetCharacter(ch);
        voice.SetRatio(std::pow(2.0, dc.semi / 12.0));
        voice.Reset();
        std::vector<DSP_SAMPLE> out(block);
        int trials = 0, exactLag = 0, withinTol = 0;
        double maxCorrLoss = 0.0;
        size_t lastSampled = 0;
        for (size_t b = 0; b < blocks; ++b)
        {
          voice.Process(in.data() + b * block, out.data(), block);
          if (b < startBlock || (b - lastSampled) < std::max<size_t>(1, stride / 2))
            continue;
          const double curDelay = voice.DebugDelay();
          const bool realisticSeparation =
            dc.wantHighDelay ? (curDelay >= dLo + 0.60 * g.band) : (curDelay <= dLo + 0.40 * g.band);
          if (!realisticSeparation)
            continue;
          lastSampled = b;

          // For DROP, splice jumps by roughly one pitch period (~9-12 ms) rather than full band.
          const double sep = g.fixedGrain ? static_cast<double>(g.band) : (sr / 110.0);
          const double cand = dc.wantHighDelay ? std::max(static_cast<double>(g.xfade) + 1.0, curDelay - sep)
                                               : (curDelay + sep);
          const size_t count = static_cast<size_t>(dc.lagMax - dc.lagMin + 1);
          const double refPick = voice.DebugWsolaRefineRangeReference(cand, dc.lagMin, dc.lagMax, dc.preferNearest);
          const int refLag = static_cast<int>(std::llround(refPick - cand));
          const std::vector<double> refCorr(voice.DebugCorrScratch().begin(), voice.DebugCorrScratch().begin() + count);
          const double refCc = refCorr[static_cast<size_t>(refLag - dc.lagMin)];

          const double fastPick = voice.DebugWsolaRefineRange(cand, dc.lagMin, dc.lagMax, dc.preferNearest);
          const int fastLag = static_cast<int>(std::llround(fastPick - cand));
          REQUIRE(fastLag >= dc.lagMin);
          REQUIRE(fastLag <= dc.lagMax);
          const double fastCc = refCorr[static_cast<size_t>(fastLag - dc.lagMin)];
          const double loss = std::max(0.0, refCc - fastCc);
          ++trials;
          if (fastLag == refLag)
            ++exactLag;
          if (loss <= 0.02)
            ++withinTol;
          maxCorrLoss = std::max(maxCorrLoss, loss);
        }
        INFO("sr=" << sr << " ch=" << static_cast<int>(ch) << " dir=" << dc.name << " trials=" << trials
                   << " exactLag=" << exactLag << " withinTol=" << withinTol << " maxCorrLoss=" << maxCorrLoss);
        REQUIRE(trials >= 15);
        CHECK(static_cast<double>(exactLag) / static_cast<double>(trials) >= 0.85);
        CHECK(static_cast<double>(withinTol) / static_cast<double>(trials) >= 0.95);
        CHECK(maxCorrLoss <= 0.025);
      }
    }

    // 2. End-to-end POLY and DROP splice alignment, bounded output, and waveform continuity at 96k/192k.
    double inMaxStep = 0.0;
    for (size_t i = 1; i < in.size(); ++i)
      inMaxStep = std::max(inMaxStep, std::fabs(in[i] - in[i - 1]));
    for (Character ch : {Character::Poly, Character::Drop})
      for (double semi : {-12.0, -7.0, 7.0})
      {
        GranularVoice voice;
        voice.Configure(sr, static_cast<int>(block));
        voice.SetCharacter(ch);
        voice.SetRatio(std::pow(2.0, semi / 12.0));
        voice.DebugSetMeasureSpliceCorr(true);
        voice.Reset();
        std::vector<DSP_SAMPLE> out(in.size(), 0.0);
        for (size_t off = 0; off < in.size(); off += block)
          voice.Process(in.data() + off, out.data() + off, std::min(block, in.size() - off));

        double peak = 0.0;
        double maxStep = 0.0;
        for (size_t i = 0; i < out.size(); ++i)
        {
          const double v = static_cast<double>(out[i]);
          REQUIRE(std::isfinite(v));
          peak = std::max(peak, std::fabs(v));
          if (i > 0)
            maxStep = std::max(maxStep, std::fabs(v - static_cast<double>(out[i - 1])));
        }
        INFO("sr=" << sr << " ch=" << static_cast<int>(ch) << " semi=" << semi << " splices=" << voice.SpliceStarts()
                   << " meanCorr=" << voice.MeanSpliceCorr() << " peak=" << peak << " maxStep=" << maxStep
                   << " inMaxStep=" << inMaxStep);
        CHECK(voice.SpliceStarts() > 3);
        CHECK(voice.MeanSpliceCorr() > 0.85);
        CHECK(peak > 0.05);
        CHECK(peak < 4.0);
        // Waveform continuity: no splice click larger than the input's own note-onset step.
        CHECK(maxStep <= std::max(0.5, inMaxStep * 1.25));
      }
  }
}

TEST_CASE("Pitch burst: 96 kHz and 192 kHz tracker and POLY splice bursts stay far below full-rate reference"
          * doctest::skip(kSkipTiming))
{
  using dsp::effect::PitchTracker;
  for (double sr : {96000.0, 192000.0})
  {
    const std::vector<double> in = MakeProgram(sr, 1.0, true);

    // Tracker single-estimate speedup vs full-rate EstimateReference.
    {
      PitchTracker tracker;
      tracker.Configure(sr);
      std::vector<double> ring(1u << 16, 0.0);
      const size_t copyN = std::min(ring.size(), in.size());
      std::copy(in.begin(), in.begin() + static_cast<long>(copyN), ring.begin());
      std::vector<double> liveUs, refUs;
      const double prev = sr / 110.0;
      for (int i = 0; i < 12; ++i)
      {
        const size_t write = static_cast<size_t>(copyN - 1 - static_cast<size_t>(i) * 256);
        auto timeOne = [&](bool reference) {
          const auto t0 = std::chrono::steady_clock::now();
          auto est = reference ? tracker.EstimateReference(ring, write, 1u << 24, prev)
                               : tracker.Estimate(ring, write, 1u << 24, prev);
          const double dt = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
          REQUIRE(est.bestLag >= 0);
          return dt;
        };
        double tl = 0.0, tr = 0.0;
        if (i % 2 == 0)
        {
          tl = timeOne(false);
          tr = timeOne(true);
        }
        else
        {
          tr = timeOne(true);
          tl = timeOne(false);
        }
        if (i >= 2)
        {
          liveUs.push_back(tl);
          refUs.push_back(tr);
        }
      }
      const double ratio = Median(liveUs) / std::max(1e-3, Median(refUs));
      INFO("tracker sr=" << sr << " live median=" << Median(liveUs) << " us, ref median=" << Median(refUs)
                         << " us, ratio=" << ratio);
      CHECK(ratio <= (sr >= 150000.0 ? 0.15 : 0.45));
    }

    // POLY WSOLA single-splice speedup vs full-rate DebugWsolaRefineRangeReference.
    {
      const auto g = GranularVoice::SpliceGeometryFor(Character::Poly, sr);
      GranularVoice voice;
      voice.Configure(sr, 256);
      voice.SetCharacter(Character::Poly);
      voice.SetRatio(std::pow(2.0, -7.0 / 12.0));
      voice.Reset();
      std::vector<DSP_SAMPLE> out(256);
      const size_t warmBlocks = static_cast<size_t>(0.3 * sr) / 256;
      for (size_t b = 0; b < warmBlocks; ++b)
        voice.Process(in.data() + b * 256, out.data(), 256);

      std::vector<double> liveUs, refUs;
      const double dLo = static_cast<double>(g.xfade) + 2.0;
      const double dHi = dLo + static_cast<double>(g.band);
      for (int i = 0; i < 12; ++i)
      {
        voice.Process(in.data() + (warmBlocks + static_cast<size_t>(i)) * 256, out.data(), 256);
        const double cand = (voice.DebugDelay() >= dLo + 0.5 * g.band) ? dLo : dHi;
        auto timeOne = [&](bool reference) {
          const auto t0 = std::chrono::steady_clock::now();
          const double picked = reference ? voice.DebugWsolaRefineRangeReference(cand, -g.search, g.search, false)
                                          : voice.DebugWsolaRefineRange(cand, -g.search, g.search, false);
          const double dt = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
          REQUIRE(std::isfinite(picked));
          return dt;
        };
        double tl = 0.0, tr = 0.0;
        if (i % 2 == 0)
        {
          tl = timeOne(false);
          tr = timeOne(true);
        }
        else
        {
          tr = timeOne(true);
          tl = timeOne(false);
        }
        if (i >= 2)
        {
          liveUs.push_back(tl);
          refUs.push_back(tr);
        }
      }
      const double ratio = Median(liveUs) / std::max(1e-3, Median(refUs));
      INFO("POLY WSOLA sr=" << sr << " live median=" << Median(liveUs) << " us, ref median=" << Median(refUs)
                            << " us, ratio=" << ratio);
      CHECK(ratio <= (sr >= 150000.0 ? 0.15 : 0.35));
    }
  }
}
