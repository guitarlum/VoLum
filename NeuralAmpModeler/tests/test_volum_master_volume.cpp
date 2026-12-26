#include "third_party/doctest.h"
#include "../VoLumChunkIdTail.h"
#include "../VoLumMasterVolume.h"
#include "../VoLumParams.h"
#include "../VoLumUserSettingsIO.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::filesystem::path RepoRoot()
{
  auto dir = std::filesystem::path(__FILE__).parent_path();
  for (int i = 0; i < 6; ++i)
  {
    if (std::filesystem::exists(dir / "NeuralAmpModeler" / "NeuralAmpModeler.cpp"))
      return dir;
    dir = dir.parent_path();
  }
  return {};
}

std::string ReadText(const std::filesystem::path& path)
{
  std::ifstream f(path, std::ios::binary);
  REQUIRE_MESSAGE(f.good(), path.string());
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}
} // namespace

TEST_CASE("MasterVolume: piecewise console taper hits exact engraved ticks and round-trips")
{
  CHECK(volum::MasterDbToFaderNorm(6.0) == doctest::Approx(0.0));
  CHECK(volum::MasterDbToFaderNorm(0.0) == doctest::Approx(0.22));
  CHECK(volum::MasterDbToFaderNorm(-12.0) == doctest::Approx(0.56));
  CHECK(volum::MasterDbToFaderNorm(-24.0) == doctest::Approx(0.78));
  CHECK(volum::MasterDbToFaderNorm(-40.0) == doctest::Approx(1.0));

  CHECK(volum::FaderNormToMasterDb(0.0) == doctest::Approx(6.0));
  CHECK(volum::FaderNormToMasterDb(0.22) == doctest::Approx(0.0));
  CHECK(volum::FaderNormToMasterDb(0.56) == doctest::Approx(-12.0));
  CHECK(volum::FaderNormToMasterDb(0.78) == doctest::Approx(-24.0));
  CHECK(volum::FaderNormToMasterDb(1.0) == doctest::Approx(-40.0));
  // Bottom snap ensures dragging near the floor lands cleanly on OFF (-40 dB).
  CHECK(volum::FaderNormToMasterDb(0.995) == doctest::Approx(-40.0));

  // Strictly monotonic across the whole travel and round-trips inside 0.01 dB.
  double prevNorm = -1.0;
  for (double db = 6.0; db >= -39.5; db -= 0.5)
  {
    const double n = volum::MasterDbToFaderNorm(db);
    CHECK(n > prevNorm);
    prevNorm = n;
    CHECK(volum::FaderNormToMasterDb(n) == doctest::Approx(db).epsilon(1e-4));
  }
}

TEST_CASE("MasterVolume: drag quantization is a 0.1 dB grid, snaps near zero, and rejects non-finite")
{
  // The fader, the wheel, and the saved value all pass through QuantizeMasterDb.
  // Engraved ticks stay exact.
  CHECK(volum::QuantizeMasterDb(6.0) == doctest::Approx(6.0));
  CHECK(volum::QuantizeMasterDb(0.0) == doctest::Approx(0.0));
  CHECK(volum::QuantizeMasterDb(-12.0) == doctest::Approx(-12.0));
  CHECK(volum::QuantizeMasterDb(-24.0) == doctest::Approx(-24.0));
  CHECK(volum::QuantizeMasterDb(-40.0) == doctest::Approx(-40.0));

  // 0.1 dB param step. Halfway cases round away from zero (std::round).
  CHECK(volum::QuantizeMasterDb(1.24) == doctest::Approx(1.2));
  CHECK(volum::QuantizeMasterDb(1.25) == doctest::Approx(1.3));
  CHECK(volum::QuantizeMasterDb(-1.24) == doctest::Approx(-1.2));
  CHECK(volum::QuantizeMasterDb(-1.25) == doctest::Approx(-1.3));

  // A hair either side of unity, and a negative zero, land on +0.0.
  CHECK(volum::QuantizeMasterDb(0.04) == 0.0);
  CHECK(volum::QuantizeMasterDb(-0.04) == 0.0);
  CHECK(volum::QuantizeMasterDb(-0.0) == 0.0);
  CHECK_FALSE(std::signbit(volum::QuantizeMasterDb(-0.04)));

  // Out of range clamps. The mute floor stays the floor; just above it does not.
  CHECK(volum::QuantizeMasterDb(9.0) == doctest::Approx(6.0));
  CHECK(volum::QuantizeMasterDb(-80.0) == doctest::Approx(-40.0));
  CHECK(volum::QuantizeMasterDb(-39.94) == doctest::Approx(-39.9));

  // A bad host or a torn settings value must not stick a NaN on the fader.
  CHECK(volum::QuantizeMasterDb(std::numeric_limits<double>::quiet_NaN()) == 0.0);
  CHECK(volum::QuantizeMasterDb(std::numeric_limits<double>::infinity()) == 0.0);
  CHECK(volum::QuantizeMasterDb(-std::numeric_limits<double>::infinity()) == 0.0);
}

TEST_CASE("MasterVolume: readout formatting handles positive, unity, negative, mute floor, and MUTE")
{
  CHECK(volum::FormatMasterDb(0.0, false) == "0.0 dB");
  CHECK(volum::FormatMasterDb(-0.04, false) == "0.0 dB");
  CHECK(volum::FormatMasterDb(3.5, false) == "+3.5 dB");
  CHECK(volum::FormatMasterDb(6.0, false) == "+6.0 dB");
  CHECK(volum::FormatMasterDb(-6.0, false) == "-6.0 dB");
  CHECK(volum::FormatMasterDb(-40.0, false) == "\xE2\x88\x92\xE2\x88\x9E dB");
  CHECK(volum::FormatMasterDb(-39.95, false) == "\xE2\x88\x92\xE2\x88\x9E dB");
  CHECK(volum::FormatMasterDb(0.0, true) == "MUTED");
  CHECK(volum::FormatMasterDb(6.0, true) == "MUTED");
}

TEST_CASE("MasterVolume: DSP is bit-identical at unity, silences at mute/floor, boosts +6 dB, and smooths steps")
{
  volum::MasterVolumeDsp dsp;
  dsp.Reset(48000.0, 0.0, false);

  // Bit-identical passthrough at 0.0 dB unity (and near-unity host automation epsilon)
  CHECK(volum::MasterVolumeTargetGain(1e-6, false) == 1.0);
  std::array<double, 64> l{};
  std::array<double, 64> r{};
  for (size_t i = 0; i < l.size(); ++i)
  {
    l[i] = std::sin(0.1 * static_cast<double>(i));
    r[i] = std::cos(0.13 * static_cast<double>(i));
  }
  const auto lOrig = l;
  const auto rOrig = r;
  double* chans[2] = {l.data(), r.data()};
  dsp.Process(chans, 2, l.size(), 0.0, false, 48000.0);
  for (size_t i = 0; i < l.size(); ++i)
  {
    CHECK(l[i] == lOrig[i]);
    CHECK(r[i] == rOrig[i]);
  }

  // Mute engages smoothly (no single-sample step jump) and settles to silence
  std::vector<double> ml(4096, 0.5);
  std::vector<double> mr(4096, -0.5);
  double* mch[2] = {ml.data(), mr.data()};
  dsp.Process(mch, 2, ml.size(), 0.0, true, 48000.0);
  CHECK(ml[0] > 0.45); // ramp started near 0.5, no instant hard click
  CHECK(std::fabs(ml[0] - 0.5) < 0.02);
  CHECK(std::fabs(ml.back()) < 1e-6);
  CHECK(ml.back() == -mr.back()); // stereo tracking identical

  // Subsequent muted block is exact zero
  std::fill(ml.begin(), ml.end(), 0.8);
  std::fill(mr.begin(), mr.end(), -0.8);
  dsp.Process(mch, 2, ml.size(), 0.0, true, 48000.0);
  CHECK(ml.back() == 0.0);
  CHECK(mr.back() == 0.0);

  // Reset to -40 dB mute floor outputs exact zero
  dsp.Reset(48000.0, -40.0, false);
  std::fill(ml.begin(), ml.end(), 0.5);
  std::fill(mr.begin(), mr.end(), 0.5);
  dsp.Process(mch, 2, 64, -40.0, false, 48000.0);
  for (size_t i = 0; i < 64; ++i)
  {
    CHECK(ml[i] == 0.0);
    CHECK(mr[i] == 0.0);
  }

  // +6 dB boost scales amplitude by ~1.995x
  dsp.Reset(48000.0, 6.0, false);
  std::array<double, 16> bl{};
  bl.fill(0.25);
  double* bch[1] = {bl.data()};
  dsp.Process(bch, 1, bl.size(), 6.0, false, 48000.0);
  const double expected = 0.25 * std::pow(10.0, 6.0 / 20.0);
  CHECK(bl[0] == doctest::Approx(expected).epsilon(1e-6));
}

TEST_CASE("MasterVolume: BUILD and PLAY bay geometry matches approved layout with zero overlap")
{
  // BUILD: beside the signal line, (802, 344, 894, 588) = 92x244
  const auto buildBay = volum::master_bay::BuildBayRect(894.f, 348.f, 584.f);
  CHECK(buildBay.L == doctest::Approx(802.f));
  CHECK(buildBay.T == doctest::Approx(344.f));
  CHECK(buildBay.R == doctest::Approx(894.f));
  CHECK(buildBay.B == doctest::Approx(588.f));
  CHECK(buildBay.W() == doctest::Approx(92.f));
  CHECK(buildBay.H() == doctest::Approx(244.f));
  // Clears the right end of the signal line (796)
  CHECK(buildBay.L >= 796.f + 6.f);

  const auto buildParts = volum::master_bay::LayoutParts(buildBay, false);
  CHECK(buildParts.segments == 20);
  CHECK(buildParts.slot.T > buildParts.hdrLineY);
  CHECK(buildParts.valY - 7.f >= buildParts.slot.B);
  CHECK(buildParts.valY + 7.f < buildParts.mute.T);
  CHECK(buildParts.mute.B < buildBay.B);

  // PLAY: windowR = 900, boardT = 470, boardB = 592 -> (812, 470, 888, 592) = 76x122
  const auto playBay = volum::master_bay::PlayBayRect(900.f, 470.f, 592.f);
  CHECK(playBay.L == doctest::Approx(812.f));
  CHECK(playBay.T == doctest::Approx(470.f));
  CHECK(playBay.R == doctest::Approx(888.f));
  CHECK(playBay.B == doctest::Approx(592.f));
  CHECK(playBay.W() == doctest::Approx(76.f));
  CHECK(playBay.H() == doctest::Approx(122.f));
  // Clears PLAY stompboard right edge (900 - 96 = 804) by 8 px
  const float playBoardR = 900.f - volum::master_bay::kPlayBoardRightInset;
  CHECK(playBoardR == doctest::Approx(804.f));
  CHECK(playBay.L - playBoardR == doctest::Approx(8.f));

  const auto playParts = volum::master_bay::LayoutParts(playBay, true);
  CHECK(playParts.segments == 16);
  CHECK(playParts.slot.T > playParts.hdrLineY);
  CHECK(playParts.valY - 7.f >= playParts.slot.B);
  CHECK(playParts.valY + 7.f < playParts.mute.T);
  CHECK(playParts.mute.B < playBay.B);
}

TEST_CASE("MasterVolume: standalone machine settings and plugin ChunkIdTail persistence round-trip cleanly")
{
  // Standalone volum-settings.json: additive keys without bumping kVoLumUserSettingsVersion
  CHECK(volum::kVoLumUserSettingsVersion == 6);
  {
    nlohmann::json j = {{"version", volum::kVoLumUserSettingsVersion}, {"masterVolume", -6.5}, {"masterMute", true}};
    CHECK(volum::MasterVolumeFromJson(j) == doctest::Approx(-6.5));
    CHECK(volum::MasterMuteFromJson(j) == true);
    CHECK(volum::MasterVolumeFromMachineSettings(/*standalone=*/true, j, 0.0) == doctest::Approx(-6.5));
    CHECK(volum::MasterMuteFromMachineSettings(/*standalone=*/true, j, false) == true);
    // Plugin must ignore standalone machine settings and keep its own fallback
    CHECK(volum::MasterVolumeFromMachineSettings(/*standalone=*/false, j, -3.0) == doctest::Approx(-3.0));
    CHECK(volum::MasterMuteFromMachineSettings(/*standalone=*/false, j, false) == false);
  }
  {
    // Missing / out-of-range / wrong-type keys preserve the caller's fallback
    // (e.g. a Pack import without master keys does not reset listening level).
    nlohmann::json missing = {{"version", volum::kVoLumUserSettingsVersion}};
    CHECK(volum::MasterVolumeFromJson(missing) == doctest::Approx(0.0));
    CHECK(volum::MasterMuteFromJson(missing) == false);
    CHECK(volum::MasterVolumeFromMachineSettings(true, missing, -8.5) == doctest::Approx(-8.5));
    CHECK(volum::MasterMuteFromMachineSettings(true, missing, true) == true);

    nlohmann::json bad = {{"masterVolume", 99.0}, {"masterMute", "nope"}};
    CHECK(volum::MasterVolumeFromJson(bad) == doctest::Approx(0.0));
    CHECK(volum::MasterVolumeFromJson(bad, -4.0) == doctest::Approx(-4.0));
    CHECK(volum::MasterMuteFromJson(bad) == false);

    nlohmann::json bounds = {{"masterVolume", 6.0}, {"masterMute", false}};
    CHECK(volum::MasterVolumeFromJson(bounds) == doctest::Approx(6.0));
    nlohmann::json floor = {{"masterVolume", -40.0}, {"masterMute", false}};
    CHECK(volum::MasterVolumeFromJson(floor) == doctest::Approx(-40.0));
  }

  // Plugin ChunkIdTail JSON round-trip: masterDb + masterMute
  {
    volum::ChunkIdTail out;
    out.masterVolumeDb = -9.5;
    out.masterMute = true;
    const nlohmann::json encoded = volum::IdTailToJson(out);
    const volum::ChunkIdTail in = volum::IdTailFromJson(encoded);
    CHECK(in.masterPresent);
    CHECK(in.masterVolumeDb == doctest::Approx(-9.5));
    CHECK(in.masterMute == true);
  }

  // Legacy ChunkIdTail without masterDb/masterMute leaves defaults untouched
  {
    const nlohmann::json legacy = {{"v", 6}, {"activePresetId", "factory:0:clean"}};
    const volum::ChunkIdTail in = volum::IdTailFromJson(legacy);
    CHECK_FALSE(in.masterPresent);
    CHECK(in.masterVolumeDb == doctest::Approx(0.0));
    CHECK(in.masterMute == false);
  }
}

TEST_CASE("MasterVolume: signal chain order, preset isolation, and both-view wiring invariants")
{
  const std::string plugin = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  const auto postPos = plugin.find("_VolumProcessPostChain(");
  const auto tunerPos = plugin.find("if (processingPlan.silenceForTuner)");
  const auto masterPos = plugin.find("mMasterVolumeDsp.Process(");
  const auto metroPos = plugin.find("mMetronomeDSP.Process(");
  const auto safetyPos = plugin.find("volum::SoftSafetyClip(");
  REQUIRE(postPos != std::string::npos);
  REQUIRE(tunerPos != std::string::npos);
  REQUIRE(masterPos != std::string::npos);
  REQUIRE(metroPos != std::string::npos);
  REQUIRE(safetyPos != std::string::npos);
  CHECK(postPos < tunerPos);
  CHECK(tunerPos < masterPos);
  CHECK(masterPos < metroPos);
  CHECK(metroPos < safetyPos);

  // Master Volume / Mute must never mark presets dirty
  CHECK(plugin.find("paramIdx != kMasterVolume") != std::string::npos);
  CHECK(plugin.find("paramIdx != kMasterMute") != std::string::npos);

  // Master Volume must NOT live in VoLumAmpSettings or preset JSON codecs
  const std::string ampCatalog = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpeteCatalog.h");
  const std::string ampSettingsJson = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpSettingsJson.h");
  CHECK(ampCatalog.find("masterVolume") == std::string::npos);
  CHECK(ampCatalog.find("masterMute") == std::string::npos);
  CHECK(ampSettingsJson.find("masterVolume") == std::string::npos);
  CHECK(ampSettingsJson.find("masterMute") == std::string::npos);

  // Both BUILD and PLAY attach VoLumMasterFaderControl
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const std::string build = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNightAtlasMap.inc.cpp");
  CHECK(build.find("kCtrlTagVoLumMasterFader") != std::string::npos);
  CHECK(build.find("BuildBayRect(b.R - 6.f, 348.f, 584.f)") != std::string::npos);
  CHECK(layout.find("kCtrlTagVoLumPlayMasterFader") != std::string::npos);
  // PLAY Master Fader attaches after PLAY surface and before overlays
  const auto playSurfacePos = layout.find("kCtrlTagVoLumPlaySurface);");
  const auto playMasterPos = layout.find("kCtrlTagVoLumPlayMasterFader);");
  const auto settingsBoxPos = layout.find("kCtrlTagSettingsBox)");
  REQUIRE(playSurfacePos != std::string::npos);
  REQUIRE(playMasterPos != std::string::npos);
  REQUIRE(settingsBoxPos != std::string::npos);
  CHECK(playSurfacePos < playMasterPos);
  CHECK(playMasterPos < settingsBoxPos);
}

TEST_CASE("MasterVolume: bay hit-mapping, cap placement, meter quantization, and ballistics")
{
  const auto buildBay = volum::master_bay::BuildBayRect(882.f, 388.f, 530.f);
  const auto playBay = volum::master_bay::PlayBayRect(900.f, 470.f, 592.f);
  for (const bool compact : {false, true})
  {
    const auto p = volum::master_bay::LayoutParts(compact ? playBay : buildBay, compact);
    const auto capTop = volum::master_bay::CapRectForDb(p, volum::kMasterVolumeMaxDb);
    const auto capUnity = volum::master_bay::CapRectForDb(p, 0.0);
    const auto capFloor = volum::master_bay::CapRectForDb(p, volum::kMasterVolumeMinDb);

    CHECK(capTop.MH() == doctest::Approx(p.travelT));
    CHECK(capUnity.MH() == doctest::Approx(p.travelT + 0.22f * (p.travelB - p.travelT)));
    CHECK(capFloor.MH() == doctest::Approx(p.travelB));
    CHECK(capUnity.W() == doctest::Approx(p.capW));
    CHECK(capUnity.H() == doctest::Approx(p.capH));
    CHECK(capUnity.MW() == doctest::Approx(p.slot.MW()));

    CHECK(volum::master_bay::YToMasterDb(p, p.travelT - 20.f) == doctest::Approx(volum::kMasterVolumeMaxDb));
    CHECK(volum::master_bay::YToMasterDb(p, capUnity.MH()) == doctest::Approx(0.0));
    CHECK(volum::master_bay::YToMasterDb(p, p.travelB + 20.f) == doctest::Approx(volum::kMasterVolumeMinDb));

    const double midDb = volum::master_bay::YToMasterDb(p, p.travelT + 0.56f * (p.travelB - p.travelT));
    CHECK(midDb == doctest::Approx(-12.0));
  }

  // Segment quantization bounds for BUILD (20) and PLAY (16)
  CHECK(volum::master_bay::LitSegmentCount(-0.2f, 20) == 0);
  CHECK(volum::master_bay::LitSegmentCount(0.0f, 20) == 0);
  CHECK(volum::master_bay::LitSegmentCount(0.5f, 20) == 10);
  CHECK(volum::master_bay::LitSegmentCount(1.0f, 20) == 20);
  CHECK(volum::master_bay::LitSegmentCount(1.5f, 16) == 16);
  CHECK(volum::master_bay::LitSegmentCount(0.5f, 16) == 8);
  CHECK(volum::master_bay::LitSegmentCount(0.5f, 0) == 0);

  // Console-meter ballistics: faster attack than release, settles to exact 0 in silence
  const float risen = volum::master_bay::StepMeterBallistic(0.0f, 1.0f);
  const float fallen = volum::master_bay::StepMeterBallistic(1.0f, 0.0f);
  CHECK(risen > 0.7f);
  CHECK(fallen > 0.85f);
  CHECK(risen > (1.0f - fallen));
  float decay = risen;
  for (int i = 0; i < 80; ++i)
    decay = volum::master_bay::StepMeterBallistic(decay, 0.0f);
  CHECK(decay == 0.0f);
}
