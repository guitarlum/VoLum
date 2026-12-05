#include "volum_engine.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using namespace volum::android::engine;

EngineSnapshot DefaultSnapshot()
{
  EngineSnapshot s{};
  s.params[static_cast<size_t>(ParamIndex::Input)] = 0.0;
  s.params[static_cast<size_t>(ParamIndex::Gate)] = -80.0;
  s.params[static_cast<size_t>(ParamIndex::Bass)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Mid)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Treble)] = 5.0;
  s.params[static_cast<size_t>(ParamIndex::Output)] = 0.0;
  s.params[static_cast<size_t>(ParamIndex::GateOn)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::EqOn)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::SupportPolarity)] = 1.0;
  s.params[static_cast<size_t>(ParamIndex::SupportOutput)] = -3.0;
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

void Check(bool cond, const std::string& msg)
{
  if (!cond)
    throw std::runtime_error("FAILED: " + msg);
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
  const std::string supRig = (rigsRoot / "Soldano SLO100" / "V30-SLO-1.nam").string();
  const std::string prePedal = (rigsRoot / "PrePedals" / "FX-Minotaur-Klon-1.nam").string();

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
  double rmsDryChain = 0.0;
  for (int b = 0; b < 20; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[i] = 0.15f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(b * 256 + i) / 48000.0f);
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    rmsDryChain = Rms(outL);
  }
  Check(rmsDryChain > 0.005, "Main NAM rig must produce audible output, got rms=" + std::to_string(rmsDryChain));
  auto tel = engine.ReadTelemetry();
  Check(tel.mainModelLoaded, "Main model must report loaded");
  Check(tel.loadedMainModel == "V30-Ampt-1.nam", "Loaded model name mismatch: " + tel.loadedMainModel);
  Check(tel.energy > 0.05, "Live telemetry energy must respond to real input signal");

  // 2. Output mute floor silences output cleanly.
  snap.params[static_cast<size_t>(ParamIndex::Output)] = -40.0;
  engine.SyncParams(snap);
  engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  Check(Rms(outL) < 1e-6, "Output mute floor (-40 dB) must silence output");
  snap.params[static_cast<size_t>(ParamIndex::Output)] = 0.0;

  // 3. Full PRE + Dual Amp + POST chain stays finite, bounded, and produces stereo width.
  snap.params[static_cast<size_t>(ParamIndex::DualOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::MainPan)] = -0.8;
  snap.params[static_cast<size_t>(ParamIndex::SupportPan)] = 0.8;
  snap.params[static_cast<size_t>(ParamIndex::PitchOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::CompOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::Nam1On)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::ChorusOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::DelayOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::ReverbOn)] = 1.0;
  snap.params[static_cast<size_t>(ParamIndex::TremOn)] = 1.0;
  engine.SyncParams(snap);
  double stereoDiff = 0.0;
  for (int b = 0; b < 30; ++b)
  {
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    Check(Rms(outL) < 2.0 && Rms(outR) < 2.0, "Full chain must remain bounded by SoftSafetyClip");
    for (int i = 0; i < 256; ++i)
      stereoDiff += std::fabs(outL[i] - outR[i]);
  }
  Check(stereoDiff > 0.1, "Dual amp panned + stereo POST must produce stereo separation");

  // 4. Tuner detects real 110 Hz (A2) sine and mutes output while open.
  snap = DefaultSnapshot();
  snap.tunerOpen = true;
  engine.SyncParams(snap);
  for (int b = 0; b < 40; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[i] = 0.25f * std::sin(2.0f * 3.14159265f * 110.0f * static_cast<float>(b * 256 + i) / 48000.0f);
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    Check(Rms(outL) < 1e-6, "Tuner open must mute amp output");
  }
  tel = engine.ReadTelemetry();
  Check(tel.tunerValid && tel.tunerNote == "A" && tel.tunerOctave == 2,
        "Tuner must detect A2 (110 Hz), got valid=" + std::to_string(tel.tunerValid) + " note=" + tel.tunerNote
          + std::to_string(tel.tunerOctave));

  // 5. Metronome generates audible clicks even with zero input.
  snap = DefaultSnapshot();
  snap.metronomeOn = true;
  snap.metronomeBpm = 120.0;
  snap.metronomeVolume = 0.8;
  engine.SyncParams(snap);
  std::fill(in.begin(), in.end(), 0.0f);
  double maxMetroRms = 0.0;
  for (int b = 0; b < 10; ++b)
  {
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
    maxMetroRms = std::max(maxMetroRms, Rms(outL));
  }
  Check(maxMetroRms > 0.02, "Metronome must produce audible click output");

  // 6. Lite mode loads slimmable slice cleanly and stays audible.
  req.lite = true;
  engine.LoadRigImmediate(req);
  snap = DefaultSnapshot();
  snap.lite = true;
  engine.SyncParams(snap);
  for (int b = 0; b < 10; ++b)
  {
    for (int i = 0; i < 256; ++i)
      in[i] = 0.15f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(b * 256 + i) / 48000.0f);
    engine.ProcessStereoBlock(in.data(), outL.data(), outR.data(), 256);
  }
  Check(Rms(outL) > 0.005, "Lite slimmable NAM slice must produce audible output");

  std::cout << "ALL VoLumDspEngine HOST TESTS PASSED (rms=" << rmsDryChain << ", tuner=" << tel.tunerNote
            << tel.tunerOctave << " @" << tel.tunerHz << "Hz)\n";
  return 0;
}
