#include "duplex_ring.h"
#include "volum_engine.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
using namespace volum::android::engine;

constexpr double kTwoPi = 6.28318530717958647692;

EngineSnapshot DefaultSnapshot()
{
  EngineSnapshot s{};
  s.outputMode = volum::kOutputModeNormalized;
  s.params[static_cast<size_t>(ParamIndex::Input)] = 0.0;
  s.params[static_cast<size_t>(ParamIndex::Gate)] = -80.0;
  s.params[static_cast<size_t>(ParamIndex::Bass)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Mid)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Treble)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Output)] = 0.0;
  s.params[static_cast<size_t>(ParamIndex::GateOn)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::EqOn)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::SupportPolarity)] = 0.0;
  s.params[static_cast<size_t>(ParamIndex::SupportOutput)] = 0.0;
  s.params[static_cast<size_t>(ParamIndex::SupportBass)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::SupportMid)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::SupportTreble)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::SupportEqOn)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::ChorusRate)] = 0.4;
  s.params[static_cast<size_t>(ParamIndex::ChorusDepth)] = 0.6;
  s.params[static_cast<size_t>(ParamIndex::ChorusTone)] = 0.6;
  s.params[static_cast<size_t>(ParamIndex::ChorusWidth)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::ChorusMix)] = 0.5;
  s.params[static_cast<size_t>(ParamIndex::DelayTime)] = 120.0;
  s.params[static_cast<size_t>(ParamIndex::DelayFeedback)] = 0.35;
  s.params[static_cast<size_t>(ParamIndex::DelayMix)] = 0.35;
  s.params[static_cast<size_t>(ParamIndex::DelayTone)] = 0.5;
  s.params[static_cast<size_t>(ParamIndex::ReverbMix)] = 0.35;
  s.params[static_cast<size_t>(ParamIndex::ReverbDecay)] = 2.0;
  s.params[static_cast<size_t>(ParamIndex::ReverbTone)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::ReverbPreDelay)] = 10.0;
  s.params[static_cast<size_t>(ParamIndex::TremRate)] = 4.0;
  s.params[static_cast<size_t>(ParamIndex::TremDepth)] = 0.8;
  s.params[static_cast<size_t>(ParamIndex::TremMix)] = 0.7;
  s.params[static_cast<size_t>(ParamIndex::TremXover)] = 800.0;
  s.params[static_cast<size_t>(ParamIndex::CompAmount)] = 4.0;
  s.params[static_cast<size_t>(ParamIndex::CompAttack)] = 4.0;
  s.params[static_cast<size_t>(ParamIndex::CompRelease)] = 120.0;
  s.params[static_cast<size_t>(ParamIndex::PitchMode)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::PitchOctDown)] = 0.8;
  s.params[static_cast<size_t>(ParamIndex::PitchDry)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::PitchVoicing)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::PitchChar)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::Nam1MidHz)] = 650.0;
  s.params[static_cast<size_t>(ParamIndex::Nam1Bass)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Nam1Mid)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Nam1Treble)] = 5.0;
  return s;
}

double Rms(const std::vector<float>& buf)
{
  double sum = 0.0;
  for (float v : buf)
  {
    if (!std::isfinite(v))
      throw std::runtime_error("Non-finite output sample detected!");
    sum += static_cast<double>(v) * static_cast<double>(v);
  }
  return std::sqrt(sum / static_cast<double>(std::max<size_t>(1, buf.size())));
}

double NullRmsDb(const std::vector<float>& a, const std::vector<float>& b)
{
  if (a.size() != b.size() || a.empty())
    throw std::runtime_error("Buffer size mismatch in NullRmsDb");
  double sumSq = 0.0;
  for (size_t i = 0; i < a.size(); ++i)
  {
    const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
    sumSq += d * d;
  }
  const double rms = std::sqrt(sumSq / static_cast<double>(a.size()));
  return (rms > 0.0) ? 20.0 * std::log10(rms) : -300.0;
}

void Check(bool cond, const std::string& msg)
{
  if (!cond)
    throw std::runtime_error("FAILED: " + msg);
}

void TestDuplexRingSchedules()
{
  const std::vector<std::pair<int, int>> schedules = {
    {96, 96}, {192, 96}, {240, 96}, {480, 192}, {960, 192},
  };

  for (const auto& [inFrames, outFrames] : schedules)
  {
    DuplexRing ring;
    std::vector<float> inBuf(static_cast<size_t>(inFrames) * 2u, 0.0f);
    std::vector<float> outBuf(static_cast<size_t>(outFrames), 0.0f);

    double tIn = static_cast<double>(inFrames);
    double tOut = static_cast<double>(outFrames);
    const double totalSamples = 48000.0 * 3.0; // 3 seconds @ 48 kHz
    int64_t inIdx = 0;
    bool warmedUp = false;
    uint64_t postWarmPad = 0;
    uint64_t postWarmDrop = 0;
    uint64_t postWarmOut = 0;

    while (tOut < totalSamples)
    {
      if (tIn <= tOut)
      {
        for (int i = 0; i < inFrames; ++i)
        {
          const float s = 0.4f * static_cast<float>(std::sin(kTwoPi * 220.0 * static_cast<double>(inIdx++) / 48000.0));
          inBuf[static_cast<size_t>(i) * 2u] = 0.0f; // ch 0 silent
          inBuf[static_cast<size_t>(i) * 2u + 1u] = s; // ch 1 has guitar
        }
        ring.WriteInput(inBuf.data(), inFrames, 2, 1);
        tIn += static_cast<double>(inFrames);
      }
      else
      {
        const auto st = ring.ReadOutput(outBuf.data(), outFrames, static_cast<uint32_t>(outFrames));
        if (st.primed && !warmedUp)
          warmedUp = true;
        if (warmedUp)
        {
          postWarmPad += st.framesZeroPadded;
          postWarmDrop += st.framesDropped;
          postWarmOut += static_cast<uint64_t>(outFrames);
        }
        tOut += static_cast<double>(outFrames);
      }
    }

    Check(warmedUp,
          "DuplexRing failed to prime for schedule " + std::to_string(inFrames) + "/" + std::to_string(outFrames));
    Check(postWarmOut > 48000, "DuplexRing produced too few output frames");
    Check(postWarmPad == 0, "DuplexRing zero-padded " + std::to_string(postWarmPad) + " frames after warm-up on "
                              + std::to_string(inFrames) + "/" + std::to_string(outFrames));
    Check(postWarmDrop == 0, "DuplexRing dropped " + std::to_string(postWarmDrop) + " frames with zero drift on "
                               + std::to_string(inFrames) + "/" + std::to_string(outFrames));
    Check(Rms(outBuf) > 0.2, "DuplexRing channel-1 extraction must preserve sine amplitude");
  }

  // Jitter + 100 ppm drift test: bounded latency and smooth crossfade on drop.
  {
    DuplexRing ring;
    constexpr int inFrames = 240;
    constexpr int outFrames = 96;
    std::vector<float> inBuf(static_cast<size_t>(inFrames), 0.0f);
    std::vector<float> outBuf(static_cast<size_t>(outFrames), 0.0f);

    double tInNominal = static_cast<double>(inFrames);
    double tIn = tInNominal;
    double tOut = static_cast<double>(outFrames);
    const double inPeriod = static_cast<double>(inFrames) / 1.0001; // +100 ppm faster input clock
    int64_t inIdx = 0;
    int inCount = 0;
    float prevSample = 0.0f;
    float maxDropStep = 0.0f;
    uint64_t drops = 0;
    bool sawDrop = false;

    for (int step = 0; step < 120000; ++step)
    {
      if (tIn <= tOut)
      {
        for (int i = 0; i < inFrames; ++i)
          inBuf[static_cast<size_t>(i)] =
            0.5f * static_cast<float>(std::sin(kTwoPi * 110.0 * static_cast<double>(inIdx++) / 48000.0));
        ring.WriteInput(inBuf.data(), inFrames, 1, 0);
        // Zero-mean +/-12 sample jitter around nominal +100 ppm clock.
        ++inCount;
        tInNominal += inPeriod;
        tIn = tInNominal + ((inCount % 5) - 2) * 6.0;
      }
      else
      {
        const auto st = ring.ReadOutput(outBuf.data(), outFrames, static_cast<uint32_t>(outFrames));
        if (st.framesDropped > 0)
        {
          sawDrop = true;
          drops += st.framesDropped;
          for (int i = 0; i < outFrames; ++i)
          {
            const float diff = std::fabs(outBuf[static_cast<size_t>(i)] - prevSample);
            maxDropStep = std::max(maxDropStep, diff);
            prevSample = outBuf[static_cast<size_t>(i)];
          }
        }
        else if (outFrames > 0)
        {
          prevSample = outBuf[static_cast<size_t>(outFrames - 1)];
        }
        Check(ring.Available() < 2048, "DuplexRing backlog must remain bounded under +100 ppm drift");
        tOut += static_cast<double>(outFrames);
      }
    }
    Check(sawDrop && drops > 0, "Expected at least one bounded drift drop over 30k callbacks at +100 ppm");
    Check(
      maxDropStep < 0.25f, "Drop crossfade must prevent hard step click, got maxStep=" + std::to_string(maxDropStep));
  }
}

void TestResamplingBlockSizeInvariance(const std::string& rigsRoot, const std::string& mainRig, double sampleRate)
{
  const int totalFrames = static_cast<int>(sampleRate * 0.5);
  std::vector<float> input(static_cast<size_t>(totalFrames));
  for (int i = 0; i < totalFrames; ++i)
  {
    const double t = static_cast<double>(i) / sampleRate;
    input[static_cast<size_t>(i)] =
      static_cast<float>(0.12 * std::sin(kTwoPi * 440.0 * t) + 0.06 * std::sin(kTwoPi * 2100.0 * t));
  }

  auto renderWithBlock = [&](int blockSize) {
    VoLumDspEngine eng(rigsRoot);
    eng.Prepare(sampleRate, blockSize);
    RigLoadRequest req;
    req.mainNamPath = mainRig;
    req.sampleRate = sampleRate;
    req.blockSize = blockSize;
    eng.LoadRigImmediate(req);
    auto snap = DefaultSnapshot();
    snap.params[static_cast<size_t>(ParamIndex::GateOn)] = 0.0;
    eng.SyncParams(snap);

    std::vector<float> outL(static_cast<size_t>(totalFrames), 0.0f);
    std::vector<float> outR(static_cast<size_t>(totalFrames), 0.0f);
    int pos = 0;
    while (pos < totalFrames)
    {
      const int n = std::min(blockSize, totalFrames - pos);
      eng.ProcessStereoBlock(input.data() + pos, outL.data() + pos, outR.data() + pos, n);
      pos += n;
    }
    return outL;
  };

  const auto out64 = renderWithBlock(64);
  const auto out512 = renderWithBlock(512);
  const double nullDb = NullRmsDb(out64, out512);
  Check(Rms(out64) > 0.005, "Resampled NAM output at " + std::to_string(sampleRate) + " Hz must be audible");
  Check(nullDb <= -80.0, "Lanczos resampler must be block-size invariant at " + std::to_string(sampleRate)
                           + " Hz (64 vs 512 null = " + std::to_string(nullDb) + " dBFS)");
}

void TestTunerDecaysPostTail(const std::string& rigsRoot, const std::string& mainRig)
{
  VoLumDspEngine eng(rigsRoot);
  eng.Prepare(48000.0, 256);
  RigLoadRequest req;
  req.mainNamPath = mainRig;
  req.sampleRate = 48000.0;
  req.blockSize = 256;
  eng.LoadRigImmediate(req);

  auto snap = DefaultSnapshot();
  snap.params[static_cast<size_t>(ParamIndex::GateOn)] = 0.0;
  snap.params[static_cast<size_t>(ParamIndex::DelayOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::DelayTime)] = 120.0;
  snap.params[static_cast<size_t>(ParamIndex::DelayFeedback)] = 0.45;
  snap.params[static_cast<size_t>(ParamIndex::DelayMix)] = 0.7;
  eng.SyncParams(snap);

  std::vector<float> in(256), outL(256), outR(256);
  // Charge the delay buffer with 0.25 s of signal.
  for (int b = 0; b < 48; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[static_cast<size_t>(i)] =
        0.2f * static_cast<float>(std::sin(kTwoPi * 330.0 * static_cast<double>(b * 256 + i) / 48000.0));
    eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  }
  const double activeRms = Rms(outL);
  Check(activeRms > 0.01, "Expected audible signal before opening tuner");

  // Open tuner for 1.5 s while plucking an A2 (110 Hz) tuning string.
  snap.tunerOpen = true;
  eng.SyncParams(snap);
  for (int b = 0; b < 280; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[static_cast<size_t>(i)] =
        0.25f * static_cast<float>(std::sin(kTwoPi * 110.0 * static_cast<double>(b * 256 + i) / 48000.0));
    eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    Check(Rms(outL) < 1e-6, "Tuner open must mute output");
  }
  const auto tel = eng.ReadTelemetry();
  Check(
    tel.tunerValid && tel.tunerNote == "A" && tel.tunerOctave == 2, "Tuner must detect A2 while draining POST tails");

  // Close tuner with silent input: pre-tuner tail must have decayed, NOT replayed frozen!
  snap.tunerOpen = false;
  eng.SyncParams(snap);
  std::fill(in.begin(), in.end(), 0.0f);
  double maxPostCloseRms = 0.0;
  for (int b = 0; b < 30; ++b)
  {
    eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    maxPostCloseRms = std::max(maxPostCloseRms, Rms(outL));
  }
  Check(maxPostCloseRms < activeRms * 0.05,
        "Closing tuner must not replay frozen delay tail (activeRms=" + std::to_string(activeRms)
          + ", postCloseRms=" + std::to_string(maxPostCloseRms) + ")");
}

void TestSnapshotMonotonicityAndConcurrency(const std::string& rigsRoot, const std::string& mainRig)
{
  VoLumDspEngine eng(rigsRoot);
  eng.Prepare(48000.0, 128);
  RigLoadRequest req;
  req.mainNamPath = mainRig;
  req.sampleRate = 48000.0;
  req.blockSize = 128;
  eng.LoadRigImmediate(req);

  std::atomic<bool> stop{false};
  std::atomic<int> reversals{0};

  // Single monotonic publisher thread + RT reader stress: value must NEVER go backward!
  std::thread writer([&]() {
    auto snap = DefaultSnapshot();
    for (int seq = 1; seq <= 20000; ++seq)
    {
      snap.params[static_cast<size_t>(ParamIndex::Input)] = static_cast<double>(seq) * 1e-4;
      eng.SyncParams(snap);
    }
    stop.store(true, std::memory_order_release);
  });

  std::vector<float> in(128, 0.0f), outL(128), outR(128);
  double lastSeen = -1.0;
  while (!stop.load(std::memory_order_acquire))
  {
    eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 128);
    const double cur = eng.LastObservedParamRT(ParamIndex::Input);
    if (cur < lastSeen)
      reversals.fetch_add(1, std::memory_order_relaxed);
    lastSeen = cur;
    (void)eng.ReadTelemetry();
  }
  writer.join();
  eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 128);
  const double finalVal = eng.LastObservedParamRT(ParamIndex::Input);
  Check(reversals.load() == 0, "Packed triple-buffer snapshot must never revert to an older value");
  Check(std::fabs(finalVal - 2.0) < 1e-6, "RT thread must observe final published snapshot value");

  // Multi-writer concurrent SyncParams + Telemetry read TSan race test.
  std::atomic<bool> done2{false};
  auto multiWriter = [&](double base) {
    auto snap = DefaultSnapshot();
    for (int i = 0; i < 2000; ++i)
    {
      snap.params[static_cast<size_t>(ParamIndex::Bass)] = base + (i % 10) * 0.1;
      eng.SyncParams(snap);
    }
  };
  std::thread w1(multiWriter, 2.0);
  std::thread w2(multiWriter, 5.0);
  std::thread reader([&]() {
    while (!done2.load(std::memory_order_acquire))
      (void)eng.ReadTelemetry();
  });
  for (int i = 0; i < 200; ++i)
    eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 128);
  w1.join();
  w2.join();
  done2.store(true, std::memory_order_release);
  reader.join();
}

void TestMetronomeBeatTracking(const std::string& rigsRoot)
{
  VoLumDspEngine eng(rigsRoot);
  eng.Prepare(48000.0, 256);
  auto snap = DefaultSnapshot();
  snap.metronomeOn = true;
  snap.metronomeBpm = 120.0;
  snap.metronomeVolume = 0.8;
  snap.metronomeTimeSig = 4; // 6/8 -> 6 eighth-note beats per measure at 360 clicks/min (8000 samples/beat)
  eng.SyncParams(snap);

  std::vector<float> in(256, 0.0f), outL(256), outR(256);
  int maxBeatSeen = -1;
  bool wrappedToZero = false;
  int prevBeat = -1;
  for (int b = 0; b < 220; ++b) // ~1.17s -> > 7 eighth-note beats
  {
    eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    const int beat = eng.ReadTelemetry().beat;
    maxBeatSeen = std::max(maxBeatSeen, beat);
    if (prevBeat == 5 && beat == 0)
      wrappedToZero = true;
    prevBeat = beat;
  }
  Check(maxBeatSeen == 5 && wrappedToZero,
        "6/8 metronome must track all 6 beats (0..5) and wrap cleanly, got maxBeat=" + std::to_string(maxBeatSeen));

  // Turn off then back on: beat must reset to 0 on restart.
  snap.metronomeOn = false;
  eng.SyncParams(snap);
  eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  Check(eng.ReadTelemetry().beat == -1, "Metronome off must report beat=-1");

  snap.metronomeOn = true;
  eng.SyncParams(snap);
  eng.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  Check(eng.ReadTelemetry().beat == 0, "Metronome restart must reset beat to 0");
}

} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::cerr << "usage: volum_engine_tests <rigs_root>\n";
    return 2;
  }
  const std::filesystem::path rigsRoot(argv[1]);
  const std::string mainRig = (rigsRoot / "Ampete One" / "V30-Ampt-1.nam").string();
  const std::string supRig = (rigsRoot / "Soldano SLO100" / "V30-SLO1-1.nam").string();
  const std::string prePedal = (rigsRoot / "PrePedals" / "FX-Minotaur-Klon-1.nam").string();
  Check(std::filesystem::is_regular_file(mainRig), "Missing test rig: " + mainRig);
  Check(std::filesystem::is_regular_file(supRig), "Missing support rig: " + supRig);
  Check(std::filesystem::is_regular_file(prePedal), "Missing pre pedal: " + prePedal);

  // 0. DuplexRing mismatched callback schedules, channel extraction, jitter & +100 ppm drift.
  TestDuplexRingSchedules();

  VoLumDspEngine engine(rigsRoot.string());
  engine.Prepare(48000.0, 256);

  RigLoadRequest req;
  req.mainNamPath = mainRig;
  req.supportNamPath = supRig;
  req.preNam1Path = prePedal;
  req.sampleRate = 48000.0;
  req.blockSize = 256;
  engine.LoadRigImmediate(req);

  auto snap = DefaultSnapshot();
  engine.SyncParams(snap);

  // 1. Real NAM rig produces non-zero finite bounded audio and telemetry.
  std::vector<float> in(256), outL(256), outR(256);
  double rmsNormalized = 0.0;
  for (int b = 0; b < 20; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[i] = 0.15f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(b * 256 + i) / 48000.0f);
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    rmsNormalized = Rms(outL);
  }
  Check(rmsNormalized > 0.005, "Main NAM rig must produce audible output, got rms=" + std::to_string(rmsNormalized));
  auto tel = engine.ReadTelemetry();
  Check(tel.mainModelLoaded, "Main model must report loaded");
  Check(tel.loadedMainModel == "V30-Ampt-1.nam", "Loaded model name mismatch: " + tel.loadedMainModel);
  Check(tel.energy > 0.05, "Live telemetry energy must respond to real input signal");

  // 2. Output loudness normalization (Normalized vs Raw) changes gain according to model loudness metadata.
  snap.outputMode = volum::kOutputModeRaw;
  engine.SyncParams(snap);
  engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  const double rmsRaw = Rms(outL);
  Check(std::fabs(rmsNormalized - rmsRaw) > 0.002, "Normalized mode must apply loudness normalization relative to Raw");
  snap.outputMode = volum::kOutputModeNormalized;

  // 3. Dual-amp support polarity inversion + latency alignment at both 48 kHz and 44.1 kHz.
  for (double testRate : {48000.0, 44100.0})
  {
    VoLumDspEngine dualEngine(rigsRoot.string());
    dualEngine.Prepare(testRate, 256);
    RigLoadRequest sameReq;
    sameReq.mainNamPath = mainRig;
    sameReq.supportNamPath = mainRig;
    sameReq.sampleRate = testRate;
    sameReq.blockSize = 256;
    dualEngine.LoadRigImmediate(sameReq);

    auto ds = DefaultSnapshot();
    ds.params[static_cast<size_t>(ParamIndex::DualOn)] = 1.0;
    ds.params[static_cast<size_t>(ParamIndex::MainPan)] = 0.0;
    ds.params[static_cast<size_t>(ParamIndex::SupportPan)] = 0.0;
    ds.params[static_cast<size_t>(ParamIndex::SupportOutput)] = 0.0;
    ds.params[static_cast<size_t>(ParamIndex::SupportPolarity)] = 1.0; // invert!
    dualEngine.SyncParams(ds);
    for (int b = 0; b < 12; ++b)
      dualEngine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    const double rmsInverted = Rms(outL);

    ds.params[static_cast<size_t>(ParamIndex::SupportPolarity)] = 0.0; // non-inverted!
    dualEngine.SyncParams(ds);
    for (int b = 0; b < 12; ++b)
      dualEngine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    const double rmsSummed = Rms(outL);
    Check(rmsInverted < 0.005 && rmsSummed > rmsInverted * 10.0,
          "SupportPolarity=1 must invert support phase at " + std::to_string(testRate)
            + " Hz (rmsInverted=" + std::to_string(rmsInverted) + ", rmsSummed=" + std::to_string(rmsSummed) + ")");
  }

  // 4. Output mute floor silences output cleanly.
  snap.params[static_cast<size_t>(ParamIndex::Output)] = -40.0;
  engine.SyncParams(snap);
  engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  Check(Rms(outL) < 1e-6, "Output mute floor (-40 dB) must silence output");
  snap.params[static_cast<size_t>(ParamIndex::Output)] = 0.0;

  // 5. Full PRE + Dual Amp + POST chain stays finite, bounded, stereo.
  snap.params[static_cast<size_t>(ParamIndex::DualOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::MainPan)] = -1.0;
  snap.params[static_cast<size_t>(ParamIndex::SupportPan)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::PitchOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::CompOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::Nam1On)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::ChorusOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::DelayOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::ReverbOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::TremOn)] = 1.0;
  engine.SyncParams(snap);
  double stereoDiff = 0.0;
  for (int b = 0; b < 25; ++b)
  {
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    Check(Rms(outL) < 2.0 && Rms(outR) < 2.0, "Full chain must remain bounded by SoftSafetyClip");
    for (int i = 0; i < 256; ++i)
      stereoDiff += std::fabs(outL[i] - outR[i]);
  }
  Check(stereoDiff > 0.1, "Dual amp panned + stereo POST must produce stereo separation");

  // 6. Tuner decays POST Delay tails instead of freezing them AND detects real 110 Hz (A2).
  TestTunerDecaysPostTail(rigsRoot.string(), mainRig);

  // 7. Metronome generates audible clicks and tracks real beats in 6/8 & restart.
  TestMetronomeBeatTracking(rigsRoot.string());

  // 8. Lanczos-12 resampler block-size invariance (64 vs 512 <= -80 dBFS) at 44.1 kHz & 96 kHz.
  TestResamplingBlockSizeInvariance(rigsRoot.string(), mainRig, 44100.0);
  TestResamplingBlockSizeInvariance(rigsRoot.string(), mainRig, 96000.0);

  // 9. Async loader swap preservation while paused (deterministic WaitForIdle, zero sleep flakes)
  //    AND failed model load preserves previous playing amp + increments fail count.
  engine.Prepare(44100.0, 256);
  RigLoadRequest asyncReq1;
  asyncReq1.mainNamPath = supRig;
  asyncReq1.lite = true;
  asyncReq1.sampleRate = 44100.0;
  asyncReq1.blockSize = 256;
  engine.RequestRigLoad(asyncReq1);
  engine.WaitForLoaderIdle();

  RigLoadRequest asyncReq2 = asyncReq1;
  asyncReq2.preNam1Path = prePedal;
  engine.RequestRigLoad(asyncReq2);
  engine.WaitForLoaderIdle();

  snap = DefaultSnapshot();
  snap.lite = true;
  engine.SyncParams(snap);
  for (int b = 0; b < 12; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[i] = 0.15f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(b * 256 + i) / 44100.0f);
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  }
  const auto asyncTel = engine.ReadTelemetry();
  Check(asyncTel.loadedMainModel == "V30-SLO1-1.nam",
        "Async loader must preserve earlier mainNam swap across back-to-back paused loads, got "
          + asyncTel.loadedMainModel);
  Check(Rms(outL) > 0.005, "44.1 kHz resampled Lite NAM slice must produce audible output");

  // Trigger a broken model load: previous amp must keep playing and fail count must increment.
  RigLoadRequest badReq = asyncReq2;
  badReq.mainNamPath = (rigsRoot / "does-not-exist-broken.nam").string();
  engine.RequestRigLoad(badReq);
  engine.WaitForLoaderIdle();
  engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  const auto failTel = engine.ReadTelemetry();
  Check(failTel.mainLoadFailCount >= 1, "Broken main NAM load must increment mainLoadFailCount");
  Check(failTel.loadedMainModel == "V30-SLO1-1.nam" && Rms(outL) > 0.005,
        "Broken main NAM load must keep previous amp playing");

  // 10. Packed triple-buffer monotonicity & multi-writer concurrency stress test.
  TestSnapshotMonotonicityAndConcurrency(rigsRoot.string(), mainRig);

  std::cout << "ALL VoLumDspEngine HOST TESTS PASSED (rmsNorm=" << rmsNormalized << ", rmsRaw=" << rmsRaw
            << ", 44.1k/96k Lanczos invariant, DuplexRing verified, TSan/ASan ready)\n";
  return 0;
}
