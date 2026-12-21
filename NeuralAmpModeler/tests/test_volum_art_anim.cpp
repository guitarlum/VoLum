#include "third_party/doctest.h"

#include "../VoLumAmpeteCatalog.h"
#include "../VoLumCustomModel.h"
#include "../VoLumPlayLight.h"
#include "../art/VoLumArtCustomDrive.h"
#include "../art/VoLumArtHarmonicMath.h"
#include "../art/VoLumArtLaneFit.h"
#include "../art/VoLumArtMapleMath.h"
#include "../art/VoLumArtMotion.h"
#include "../art/VoLumArtRegistry.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace
{
std::filesystem::path PluginRoot()
{
  return std::filesystem::path(__FILE__).parent_path().parent_path();
}

std::string ReadText(const std::filesystem::path& path)
{
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in.good());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// "VoLumArtHkTriamp.h" -> "HkTriamp"
std::string ArtName(const char* file)
{
  std::string s(file);
  return s.substr(std::strlen("VoLumArt"), s.size() - std::strlen("VoLumArt") - 2);
}

constexpr float kTick = 1.f / 60.f;

// One PLAY tick the way VoLumPlaySurfaceControl::Tick runs it.
void Step(volum::PlayLight& light, volumart::ArtMotionState& s, float inNorm, float dt = kTick)
{
  light = volum::AdvancePlayLight(light, inNorm);
  volumart::AdvanceArtMotion(s, light.energy, light.attack, volum::PlayBloomWeight(volum::PlayGlowAmount(light)), dt);
}
} // namespace

TEST_CASE("Art anim: Art registry has one row per fractal case, matching the amp catalog")
{
  REQUIRE(volumart::kFactoryArtCount == volum::kAmpCount);
  std::set<int> amps;
  for (int c = 0; c < volumart::kFactoryArtCount; ++c)
  {
    const volumart::ArtSpec& spec = volumart::kArtSpecs[c];
    INFO("case " << c << " " << spec.amp);
    CHECK(spec.fractalCase == c);
    REQUIRE(spec.ampIdx >= 0);
    REQUIRE(spec.ampIdx < volum::kAmpCount);
    CHECK(volum::kAmpFractalCase[spec.ampIdx] == c);
    CHECK(std::string(spec.amp) == volum::kAmps[spec.ampIdx].displayName);
    CHECK(amps.insert(spec.ampIdx).second);
    CHECK(std::string(spec.file).rfind("VoLumArt", 0) == 0);
    CHECK(std::strlen(spec.motif) > 0);
  }
  CHECK_FALSE(volumart::ArtAnimates(-1));
  CHECK_FALSE(volumart::ArtAnimates(volumart::kFactoryArtCount));
}

TEST_CASE("Art anim: Phase 1 animates the two pilot arts")
{
  CHECK(volumart::ArtAnimates(4)); // H&K TriAmp Mk2
  CHECK(volumart::ArtAnimates(12)); // Soldano SLO100
  CHECK(volumart::kCustomArtAnimate);
}

TEST_CASE("Art anim: Every factory art owns one file, wired into the dispatch")
{
  const auto artDir = PluginRoot() / "art";
  const std::string dispatch = ReadText(artDir / "VoLumArtDispatch.h");
  for (const auto& spec : volumart::kArtSpecs)
  {
    INFO(spec.file);
    const std::string name = ArtName(spec.file);
    const std::string file = ReadText(artDir / spec.file);
    CHECK(file.find("inline void Draw" + name + "Hero(IGraphics& g, const IRECT& rect)") != std::string::npos);
    CHECK(file.find("inline std::unique_ptr<ArtAnimator> Make" + name + "Animator()") != std::string::npos);
    CHECK(dispatch.find("#include \"" + std::string(spec.file) + "\"") != std::string::npos);
    const std::string c = "case " + std::to_string(spec.fractalCase) + ": ";
    CHECK(dispatch.find(c + "art::Draw" + name + "Hero(g, r); break;") != std::string::npos);
    CHECK(dispatch.find(c + "return art::Make" + name + "Animator();") != std::string::npos);
  }
}

TEST_CASE("Art anim: Art files keep to the animator contract")
{
  // Each art file sees only the art vocabulary (the colour helpers and the
  // fractal umbrella include each other), builds layers only through
  // ArtLayer::Build in Prepare, and draws from (rect, motion) alone.
  namespace fs = std::filesystem;
  int files = 0;
  for (const auto& entry : fs::directory_iterator(PluginRoot() / "art"))
  {
    const std::string leaf = entry.path().filename().string();
    if (entry.path().extension() != ".h")
      continue;
    ++files;
    INFO(leaf);
    const std::string text = ReadText(entry.path());
    CHECK(text.find("VoLumFractalArt.h\"") == std::string::npos);
    CHECK(text.find("VoLumColorHelpers.h\"") == std::string::npos);
    for (auto at = text.find("rand("); at != std::string::npos; at = text.find("rand(", at + 1))
    {
      const char before = at > 0 ? text[at - 1] : ' ';
      CHECK_MESSAGE((std::isalnum(static_cast<unsigned char>(before)) || before == '_'), "rand( at " << at);
    }
    CHECK(text.find("steady_clock") == std::string::npos);
    CHECK(text.find("system_clock") == std::string::npos);
    if (leaf != "VoLumArtAnimator.h")
    {
      CHECK(text.find("StartLayer") == std::string::npos);
      CHECK(text.find("ResumeLayer") == std::string::npos);
    }
  }
  CHECK(files >= volumart::kFactoryArtCount + 5);
}

TEST_CASE("Art anim: BUILD and the static PLAY path draw factory art through the dispatch")
{
  const std::string fractal = ReadText(PluginRoot() / "VoLumFractalArt.h");
  CHECK(fractal.find("volumart::DrawFactoryHeroArt(g, rect, ampIdx % 15);") != std::string::npos);
  CHECK(fractal.find("#include \"art/VoLumArtDispatch.h\"") != std::string::npos);
  // The per-case bodies left this file.
  CHECK(fractal.find("Burning Ship \"sea\"") == std::string::npos);

  const std::string play = ReadText(PluginRoot() / "VoLumPlaySurface.h");
  const auto fn = play.find("bool DrawAnimatedStageArt(");
  REQUIRE(fn != std::string::npos);
  const auto prepare = play.find("->Prepare(g, this, paint)");
  const auto clip = play.find("g.PathClipRegion(paint);", fn);
  const auto draw = play.find("slot.anim->Draw(g, paint, m);", fn);
  REQUIRE(prepare != std::string::npos);
  REQUIRE(clip != std::string::npos);
  REQUIRE(draw != std::string::npos);
  // Layers are built with no clip set, then the art draws inside its clip.
  CHECK(fn < prepare);
  CHECK(prepare < clip);
  CHECK(clip < draw);
  CHECK(play.find("->Prepare(", prepare + 1) == std::string::npos);
  // Motion only advances from Tick (PLAY shown), never from Draw.
  CHECK(play.find("volumart::AdvanceArtMotion(") > play.find("void Tick()"));
  CHECK(play.find("volumart::AdvanceArtMotion(")
        < play.find("void Draw(IGraphics& g) override", play.find("void Tick()")));
}

TEST_CASE("Art anim: Art motion stays at rest through silence")
{
  volum::PlayLight light;
  volumart::ArtMotionState s;
  for (int i = 0; i < 600; ++i)
    Step(light, s, 0.f);
  CHECK(s.m.IsRest());
  CHECK(s.m.clock == 0.0);
  CHECK(s.m.onsets == 0u);
  CHECK(s.m.bloom == 0.f);
  CHECK(s.m.Wake() == 0.f);

  // Hum and noise under the energy floor (-62 dBFS here) are silence too.
  for (int i = 0; i < 600; ++i)
    Step(light, s, volum::MeterNormFromDb(-62.f));
  CHECK(s.m.IsRest());
  CHECK(s.m.clock == 0.0);
}

TEST_CASE("Art anim: A pick is one onset, and a held note does not repeat it")
{
  volum::PlayLight light;
  volumart::ArtMotionState s;
  for (int i = 0; i < 60; ++i)
    Step(light, s, 0.f);
  Step(light, s, 0.83f);
  CHECK(s.m.onsets == 1u);
  CHECK(s.m.onsetAge[0] == 0.f);
  CHECK(s.m.pick > 0.9f);
  CHECK_FALSE(s.m.IsRest());
  for (int i = 0; i < 180; ++i)
    Step(light, s, 0.83f);
  CHECK(s.m.onsets == 1u);
  CHECK(s.m.pick < 0.05f);
  CHECK(s.m.energy > 0.9f);
  CHECK(s.m.onsetAge[0] == doctest::Approx(180.f * kTick).epsilon(0.01));
}

TEST_CASE("Art anim: Separate picks each stamp an onset, newest first")
{
  volum::PlayLight light;
  volumart::ArtMotionState s;
  for (int pick = 0; pick < 3; ++pick)
  {
    for (int i = 0; i < 6; ++i)
      Step(light, s, 0.83f);
    for (int i = 0; i < 54; ++i)
      Step(light, s, 0.f);
  }
  CHECK(s.m.onsets == 3u);
  CHECK(s.m.onsetAge[0] < s.m.onsetAge[1]);
  CHECK(s.m.onsetAge[1] < s.m.onsetAge[2]);
  CHECK(s.m.onsetAge[1] - s.m.onsetAge[0] == doctest::Approx(1.f).epsilon(0.02));
  CHECK(s.m.onsetAge[3] >= volumart::kNoOnset);
}

TEST_CASE("Art anim: The motion clock runs only while sounding, never faster than wall time")
{
  volum::PlayLight light;
  volumart::ArtMotionState s;
  for (int i = 0; i < 120; ++i)
    Step(light, s, 0.83f);
  const double sounding = s.m.clock;
  CHECK(sounding > 2.0 * volumart::kClockRateFloor * 0.5);
  CHECK(sounding <= 2.0 + 1e-6);
  for (int i = 0; i < 600; ++i)
    Step(light, s, 0.f);
  const double settled = s.m.clock;
  CHECK(s.m.IsRest());
  for (int i = 0; i < 600; ++i)
    Step(light, s, 0.f);
  CHECK(s.m.clock == settled);
  // A stalled frame cannot fling the clock.
  Step(light, s, 0.83f, 5.f);
  CHECK(s.m.clock - settled <= volumart::kMaxMotionDt + 1e-9);
}

TEST_CASE("Art anim: Silence returns to rest within the release plus the event age")
{
  volum::PlayLight light;
  volumart::ArtMotionState s;
  for (int i = 0; i < 120; ++i)
    Step(light, s, 0.83f);
  int ticks = 0;
  while (!s.m.IsRest() && ticks < 60 * 10)
  {
    Step(light, s, 0.f);
    ++ticks;
  }
  CHECK(s.m.IsRest());
  CHECK(ticks * kTick < 3.5f);
  CHECK(s.m.bloom == 0.f);
}

TEST_CASE("Art anim: The frame PLAY draws in silence is the exact rest frame")
{
  // Silence identity: whatever the clock or pick count, a resting animator is
  // handed RestMotion, so it can only draw its static art.
  volum::PlayLight light;
  volumart::ArtMotionState s;
  for (int i = 0; i < 120; ++i)
    Step(light, s, 0.83f);
  for (int i = 0; i < 600; ++i)
    Step(light, s, 0.f);
  const volumart::ArtMotion m = volumart::LiveArtMotion(s, 12u);
  CHECK(m.IsRest());
  CHECK(m.energy == 0.f);
  CHECK(m.pick == 0.f);
  CHECK(m.bloom == 0.f);
  CHECK(m.seed == 12u);
  CHECK(m.Wake() == 0.f);

  // Silence with a stale lift (a light that has not quite reached 0 in float) is
  // still drawn as the rest frame.
  volumart::ArtMotionState stale;
  stale.m.bloom = 0.02f;
  REQUIRE(stale.m.IsRest());
  CHECK(volumart::LiveArtMotion(stale, 3u).bloom == 0.f);

  // Sounding: the live values pass through with this panel's seed.
  Step(light, s, 0.83f);
  const volumart::ArtMotion live = volumart::LiveArtMotion(s, 4u);
  CHECK_FALSE(live.IsRest());
  CHECK(live.seed == 4u);
  CHECK(live.bloom > 0.f);
}

TEST_CASE("Art anim: Debug frames: energy 0 is rest at any clock, energy 1 lights like playing")
{
  for (const char* spec : {"13:0:7.3", "5:0:0", "c3:0:99", "c6:0:7.3", "c7:0:7.3"})
  {
    INFO(spec);
    const auto d = volumart::ParseArtAnimDebug(spec);
    REQUIRE(d.on);
    const volumart::ArtMotion m = volumart::DebugArtMotion(d, 1u, 42.0);
    CHECK(m.IsRest());
    CHECK(m.bloom == 0.f);
    CHECK(volum::PlayGlowAmount(volumart::DebugPlayLight(d)) == 0.f);
  }
  const auto d = volumart::ParseArtAnimDebug("5:1:2.5:0.8");
  const volumart::ArtMotion m = volumart::DebugArtMotion(d, 4u, 0.0);
  CHECK(m.energy == 1.f);
  CHECK(m.pick == doctest::Approx(0.8f));
  CHECK(m.clock == doctest::Approx(2.5));
  CHECK(m.onsets == 1u);
  CHECK(m.onsetAge[0] < volumart::kMaxEventAge);
  CHECK(m.bloom == doctest::Approx(volum::PlayBloomWeight(volum::PlayGlowAmount(volumart::DebugPlayLight(d)))));
  CHECK(volumart::DebugPlayLight(d).energy == 1.f);
  const auto run = volumart::ParseArtAnimDebug("3:1:run");
  CHECK(volumart::DebugArtMotion(run, 3u, 12.5).clock == doctest::Approx(12.5));
}

TEST_CASE("Art anim: VOLUM_ART_ANIM_DEBUG grammar")
{
  auto p = volumart::ParseArtAnimDebug;
  CHECK_FALSE(p(nullptr).on);
  CHECK_FALSE(p("").on);

  auto a = p("5");
  CHECK(a.on);
  CHECK(a.art == 5);
  CHECK_FALSE(a.custom);
  CHECK_FALSE(a.legacy);
  CHECK(a.energy == 0.f);
  CHECK(a.clock == 0.0);

  auto off = p("13:off");
  CHECK(off.on);
  CHECK(off.legacy);
  CHECK(off.art == 13);

  auto full = p("13:1:2.5:0.8");
  CHECK(full.on);
  CHECK(full.energy == 1.f);
  CHECK(full.clock == doctest::Approx(2.5));
  CHECK(full.pick == doctest::Approx(0.8f));
  CHECK_FALSE(full.runClock);

  auto custom = p("c3:0.5:run");
  CHECK(custom.on);
  CHECK(custom.custom);
  CHECK(custom.art == 3);
  CHECK(custom.energy == doctest::Approx(0.5f));
  CHECK(custom.runClock);

  // Out of range clamps; malformed stays off.
  CHECK(p("20").art == 14);
  CHECK(p("c99").art == volum::custom::kNumCustomArts - 1);
  for (int style = 0; style < volum::custom::kNumCustomArts; ++style)
  {
    const std::string spec = "c" + std::to_string(style) + ":0.8:2.5:0.7";
    const auto parsed = p(spec.c_str());
    CHECK(parsed.on);
    CHECK(parsed.custom);
    CHECK_FALSE(parsed.reserved);
    CHECK(parsed.art == style);
    CHECK(parsed.energy == doctest::Approx(0.8f));
    CHECK(parsed.pick == doctest::Approx(0.7f));
  }
  for (int ridx = 0; ridx < volumart::kReservedAmpArtCount; ++ridx)
  {
    const std::string spec = "r" + std::to_string(ridx) + ":0.9:1.8:0.6";
    const auto parsed = p(spec.c_str());
    CHECK(parsed.on);
    CHECK(parsed.reserved);
    CHECK_FALSE(parsed.custom);
    CHECK(parsed.art == ridx);
  }
  CHECK(p("r9").art == volumart::kReservedAmpArtCount - 1);
  CHECK(p("5:2").energy == 1.f);
  CHECK(p("5:0.5:1:7").pick == 1.f);
  for (const char* bad : {"x", "-1", "5.5", "5:abc", "5:1:soon", "5:1:-2", "5:1:2:3:4", "c", "r", ":1", "5:1:2:x"})
  {
    INFO(std::string(bad));
    CHECK_FALSE(p(bad).on);
  }
}

namespace
{
// PLAY paint rects at 900 x 600: the mono panel and the MAIN Dual lane.
constexpr volumart::ArtBox kMonoPaint{28.f, 72.f, 690.f, 384.f};
constexpr volumart::ArtBox kDualLane{28.f, 72.f, 337.f, 384.f};

void CheckInside(const volumart::ArtBox& outer, const volumart::ArtBox& b)
{
  CHECK(b.L >= outer.L - 1e-3f);
  CHECK(b.T >= outer.T - 1e-3f);
  CHECK(b.R <= outer.R + 1e-3f);
  CHECK(b.B <= outer.B + 1e-3f);
}
} // namespace

TEST_CASE("Art anim: Lane fit leaves mono PLAY, BUILD and an art that fits untouched")
{
  using volumart::ArtBox;
  using volumart::LaneFit;
  const ArtBox huge{-50.f, 40.f, 800.f, 420.f};
  CHECK(LaneFit(kMonoPaint, huge, volumart::kLaneFitMargin, 1.f).Identity());
  // BUILD: the mono hero art and one Dual lane's art.
  CHECK(LaneFit({328.f, 116.f, 750.f, 312.f}, huge, volumart::kLaneFitMargin, 1.f).Identity());
  CHECK(LaneFit({332.f, 138.f, 528.f, 280.f}, huge, volumart::kLaneFitMargin, 1.f).Identity());
  CHECK_FALSE(volumart::IsNarrowLane(662.f, 312.f));
  CHECK_FALSE(volumart::IsNarrowLane(196.f, 142.f));
  CHECK(volumart::IsNarrowLane(309.f, 312.f));
  // A Dual lane art that already sits inside the margin.
  CHECK(LaneFit(kDualLane, {60.f, 100.f, 300.f, 360.f}, volumart::kLaneFitMargin, 1.f).Identity());
  CHECK(LaneFit(kDualLane, {}, volumart::kLaneFitMargin, 1.f).Identity());
}

TEST_CASE("Art anim: Lane fit shrinks an overflowing art whole into a Dual lane, centred")
{
  using volumart::ArtBox;
  using volumart::ArtLaneFit;
  const float m = volumart::kLaneFitMargin;
  const ArtBox room{kDualLane.L + m, kDualLane.T + m, kDualLane.R - m, kDualLane.B - m};
  const float laneMid = 0.5f * (kDualLane.L + kDualLane.R);

  // A planted art leaning out past the right edge (the Marshall tree): its foot stays down.
  const ArtBox tree{40.f, 110.f, 380.f, 369.f};
  const ArtLaneFit a = volumart::LaneFit(kDualLane, tree, m, 1.f);
  CHECK(a.s < 1.f);
  CHECK(a.s == doctest::Approx(room.W() / tree.W()));
  const ArtBox at = a.Map(tree);
  CheckInside(room, at);
  CHECK(0.5f * (at.L + at.R) == doctest::Approx(laneMid));
  CHECK(a.Y(tree.B) == doctest::Approx(tree.B));
  CHECK(a.Unmap(kDualLane).Contains(tree));

  // An art spilling over both sides (the JVM curve), anchored at its middle.
  const ArtBox curve{-10.f, 100.f, 375.f, 356.f};
  const ArtLaneFit b = volumart::LaneFit(kDualLane, curve, m, 0.5f);
  const ArtBox bt = b.Map(curve);
  CheckInside(room, bt);
  CHECK(bt.W() == doctest::Approx(room.W()));
  CHECK(bt.H() / bt.W() == doctest::Approx(curve.H() / curve.W()));
  CHECK(0.5f * (bt.L + bt.R) == doctest::Approx(laneMid));
  CHECK(0.5f * (bt.T + bt.B) == doctest::Approx(0.5f * (curve.T + curve.B)));

  // Too tall to hold its anchor: pulled up inside the lane instead.
  const ArtBox tall{0.f, 60.f, 360.f, 400.f};
  CheckInside(room, volumart::LaneFit(kDualLane, tall, m, 1.f).Map(tall));

  // A small art only out of place is moved, never enlarged.
  const ArtBox small{300.f, 100.f, 350.f, 200.f};
  const ArtLaneFit c = volumart::LaneFit(kDualLane, small, m, 0.5f);
  CHECK(c.s == 1.f);
  CheckInside(room, c.Map(small));

  const ArtBox back = a.Unmap(a.Map(tree));
  CHECK(back.L == doctest::Approx(tree.L));
  CHECK(back.B == doctest::Approx(tree.B));
}

TEST_CASE("Art anim: The arts that overflow a Dual lane draw static and motion through their lane fit")
{
  for (const char* name : {"Marshall2204", "Jvm210", "Brunetti"})
  {
    INFO(name);
    const std::string text = ReadText(PluginRoot() / "art" / ("VoLumArt" + std::string(name) + ".h"));
    const std::string fit = std::string(name) + "Fit(";
    CHECK(text.find("LaneFit(ArtBoxOf(rect), " + std::string(name) + "Extent(rect)") != std::string::npos);
    const auto hero = text.find("inline void Draw" + std::string(name) + "Hero(IGraphics& g, const IRECT& rect)");
    REQUIRE(hero != std::string::npos);
    const auto body = text.substr(hero, text.find("\n}", hero) - hero);
    CHECK(body.find(fit + "rect)") != std::string::npos);
    CHECK(body.find("LaneFitted(g, ") != std::string::npos);
    CHECK(text.find("mFit = " + fit + "r);") != std::string::npos);
    CHECK(text.find("LaneFitted(g, mFit, ") != std::string::npos);
  }
}

TEST_CASE("Art anim: Motion noise is deterministic, bounded and smooth")
{
  for (uint32_t i = 0; i < 2000; ++i)
  {
    const float h = volumart::Hash01(i * 2654435761u);
    CHECK(h >= 0.f);
    CHECK(h < 1.f);
  }
  CHECK(volumart::Hash01(7u) == volumart::Hash01(7u));
  CHECK(volumart::Hash01(7u) != volumart::Hash01(8u));
  float prev = volumart::Noise1(0.f, 3u);
  for (int i = 1; i <= 4000; ++i)
  {
    const float x = i * 0.005f;
    const float n = volumart::Noise1(x, 3u);
    CHECK(n >= -0.5f);
    CHECK(n <= 0.5f);
    CHECK(std::abs(n - prev) < 0.02f);
    prev = n;
  }
  CHECK(volumart::Noise1(1.25f, 3u) != volumart::Noise1(1.25f, 4u));
  CHECK(volumart::Smoothstep(0.f, 1.f, -1.f) == 0.f);
  CHECK(volumart::Smoothstep(0.f, 1.f, 0.5f) == doctest::Approx(0.5f));
  CHECK(volumart::Smoothstep(0.f, 1.f, 2.f) == 1.f);
}

TEST_CASE("Art anim: Custom art picker contains only the 13 allowed faces, excludes Maple and banned faces")
{
  REQUIRE(volum::custom::kNumCustomArts == volumart::kCustomArtCount);
  REQUIRE(volumart::kCustomArtCount == 13);

  const std::array<const char*, 13> expectedOrder = {
    "Nodal Rose", "Spiral Crown", "Harmonic Bridge", "Signal Labyrinth", "Harmonic Weave", "Octave", "Volute",
    "Carillon",   "Black Opal",   "Fanfare",         "Switchback",       "Portico",        "Pyrite",
  };

  const auto artDir = PluginRoot() / "art";
  const std::string customHub = ReadText(artDir / "VoLumArtCustom.h");
  const std::string dispatch = ReadText(artDir / "VoLumArtDispatch.h");
  const std::string fractal = ReadText(PluginRoot() / "VoLumFractalArt.h");
  const std::string overlay = ReadText(PluginRoot() / "VoLumCustomOverlay.h");

  CHECK(dispatch.find("art::MakeBespokeCustomAnimator(style)") != std::string::npos);
  CHECK(fractal.find("volumart::art::DrawCustomFractalStyle(g, rect, artId)") != std::string::npos);
  // Maple pair must NOT be reachable via DrawCustomAmpArt or the custom picker overlay.
  CHECK(fractal.find("DrawApollonianOrbitCustom") == std::string::npos);
  CHECK(fractal.find("DrawPenrosePrismCustom") == std::string::npos);
  CHECK(overlay.find("Apollonian Orbit") == std::string::npos);
  CHECK(overlay.find("Penrose Prism") == std::string::npos);
  CHECK(overlay.find("volumart::kCustomArtSpecs[a].tooltip") != std::string::npos);

  std::set<std::string> names;
  for (int i = 0; i < volumart::kCustomArtCount; ++i)
  {
    const auto& spec = volumart::kCustomArtSpecs[i];
    INFO("custom style " << i << " " << (spec.name ? spec.name : "<null>"));
    CHECK(spec.style == i);
    REQUIRE(spec.name != nullptr);
    REQUIRE(spec.tooltip != nullptr);
    REQUIRE(spec.file != nullptr);
    CHECK(std::string(spec.name) == expectedOrder[static_cast<size_t>(i)]);
    CHECK(std::string(spec.tooltip) == ("Use " + std::string(spec.name) + " for the amp"));
    CHECK(spec.bespokeAnimator);
    CHECK(names.insert(spec.name).second);

    const std::string stem = ArtName(spec.file); // e.g. "CustomNodalRose"
    const std::string text = ReadText(artDir / spec.file);
    CHECK(text.find("inline void Draw" + stem + "(IGraphics& g, const IRECT& rect)") != std::string::npos);
    CHECK(text.find("inline std::unique_ptr<ArtAnimator> Make" + stem + "Animator()") != std::string::npos);
    CHECK(text.find("if (m.IsRest())") != std::string::npos);
    CHECK(text.find("mFull.DrawLit(g, r, m.bloom);") != std::string::npos);
    CHECK(customHub.find("#include \"" + std::string(spec.file) + "\"") != std::string::npos);
    const std::string cs = "case " + std::to_string(spec.style) + ": ";
    CHECK(customHub.find(cs + "Draw" + stem + "(g, rect); return true;") != std::string::npos);
    CHECK(customHub.find(cs + "return Make" + stem + "Animator();") != std::string::npos);
  }

  // Ruled-out, reserved, and retired faces must never appear in the custom picker.
  for (const char* forbidden : {
         "Apollonian Orbit",
         "Penrose Prism",
         "Fretwork Loom",
         "Branching Star",
         "Hexagram Lace",
         "Undertow",
         "Firebird",
         "Hexagon Rings",
         "Sunburst",
         "Phyllotaxis",
         "Pinwheel",
         "Spirograph",
         "Hexagram",
       })
  {
    INFO(forbidden);
    CHECK(names.count(forbidden) == 0);
  }
}

TEST_CASE("Art anim: Reserved Maple pair stays wired in the app outside the custom art picker")
{
  REQUIRE(volumart::kReservedAmpArtCount == 2);
  CHECK(volumart::ReservedAmpArtValid(0));
  CHECK(volumart::ReservedAmpArtValid(1));
  CHECK_FALSE(volumart::ReservedAmpArtValid(-1));
  CHECK_FALSE(volumart::ReservedAmpArtValid(2));
  CHECK(std::string(volumart::kReservedAmpArtSpecs[0].name) == "Apollonian Orbit");
  CHECK(std::string(volumart::kReservedAmpArtSpecs[1].name) == "Penrose Prism");
  for (const auto& spec : volumart::kReservedAmpArtSpecs)
  {
    CHECK(std::string(spec.file) == "VoLumArtCustomMaple.h");
    CHECK(std::string(spec.reservedFor).find("Mesa") != std::string::npos);
    CHECK(std::string(spec.reservedFor).find("Pearce") != std::string::npos);
  }

  const std::string dispatch = ReadText(PluginRoot() / "art" / "VoLumArtDispatch.h");
  CHECK(dispatch.find("#include \"VoLumArtCustomMaple.h\"") != std::string::npos);
  CHECK(dispatch.find("DrawReservedAmpArt") != std::string::npos);
  CHECK(dispatch.find("MakeReservedAmpArtAnimator") != std::string::npos);
  CHECK(dispatch.find("ApollonianOrbitAnimator") != std::string::npos);
  CHECK(dispatch.find("PenrosePrismAnimator") != std::string::npos);
}

TEST_CASE("Art anim: Harmonic custom face geometry and motion return to exact rest on silence")
{
  using namespace volumart::harmonic;

  // Nodal Rose Chladni contours: all four tiers populated, finite, inside the unit disk.
  const auto nodal = BuildNodalRoseData(true);
  CHECK(nodal.tier1.size() >= 60);
  CHECK(nodal.tier2.size() >= 60);
  CHECK(nodal.tier3.size() >= 20);
  CHECK(nodal.liveOver.size() >= 40);
  for (const auto& s : nodal.tier1)
  {
    CHECK(std::isfinite(s.x0));
    CHECK(std::isfinite(s.y0));
    CHECK(std::isfinite(s.x1));
    CHECK(std::isfinite(s.y1));
    CHECK(std::hypot(s.x0, s.y0) <= 1.05f);
    CHECK(std::hypot(s.x1, s.y1) <= 1.05f);
  }

  // Spiral Crown: 260 golden-angle points inside the unit disk.
  const auto spiral = BuildSpiralCrownPoints(260);
  REQUIRE(spiral.size() == 260);
  CHECK(spiral.front().r > 0.15f);
  CHECK(spiral.back().r <= 1.0f);

  // Harmonic Bridge: arches above (-1) and below (+1), plus nodal fractions.
  const auto bridge = BuildHarmonicBridgeData();
  CHECK(bridge.arches.size() >= 80);
  int topCount = 0, botCount = 0;
  for (const auto& a : bridge.arches)
  {
    if (a.side < 0)
      ++topCount;
    else if (a.side > 0)
      ++botCount;
  }
  CHECK(topCount == botCount);
  CHECK(bridge.nodes.size() == 13);

  // Signal Labyrinth: order-4 and order-2 chamfered Hilbert curves inside [-1, 1]^2.
  const auto hilbert = BuildHilbertData();
  CHECK(hilbert.mainCurve.size() > 350);
  CHECK(hilbert.coarseCurve.size() > 20);
  for (const auto& pt : hilbert.mainCurve)
  {
    CHECK(std::isfinite(pt.x));
    CHECK(std::isfinite(pt.y));
    CHECK(std::abs(pt.x) <= 1.01f);
    CHECK(std::abs(pt.y) <= 1.01f);
  }

  // Pick pulses: empty at rest, active on pick, zero after expiry.
  volumart::ArtMotion rest = volumart::RestMotion(100u);
  rest.clock = 42.5;
  CHECK(ExtractPickPulses(rest).count == 0);
  CHECK(HarmonicWeaveMicroDrift(rest, 1.f) == 0.f);

  volum::PlayLight light;
  volumart::ArtMotionState state;
  for (int i = 0; i < 6; ++i)
    Step(light, state, 0.9f);
  const auto live = volumart::LiveArtMotion(state, 100u);
  REQUIRE_FALSE(live.IsRest());
  const auto pulses = ExtractPickPulses(live);
  CHECK(pulses.count >= 1);
  CHECK(pulses.items[0].env > 0.5f);

  // Harmonic Weave drift stays bounded even at large clock (no release unwind).
  volumart::ArtMotion late = volumart::RestMotion(104u);
  late.clock = 1800.0;
  late.energy = 0.5f;
  CHECK(std::abs(HarmonicWeaveMicroDrift(late, 1.f)) <= 0.75f);

  // Decay to silence returns pick pulses and drift to exact zero.
  for (int i = 0; i < 300; ++i)
    Step(light, state, 0.f);
  const auto settled = volumart::LiveArtMotion(state, 100u);
  CHECK(settled.IsRest());
  CHECK(ExtractPickPulses(settled).count == 0);
  CHECK(HarmonicWeaveMicroDrift(settled, 1.f) == 0.f);
}

TEST_CASE("Art anim: Custom fractal drive returns to exact zero on silence and reacts to picks and level")
{
  using namespace volumart::art::customfractal;
  volum::PlayLight light;
  volumart::ArtMotionState s;

  // Initial rest: everything is identically zero.
  const FractalDrive d0 = DriveFromMotion(volumart::RestMotion(105u));
  CHECK(d0.rest);
  CHECK(d0.level == 0.f);
  CHECK(d0.pick == 0.f);
  CHECK(d0.tail == 0.f);
  CHECK(d0.after == 0.f);
  CHECK(d0.At(volumart::RestMotion(105u), 0.f) == 0.f);

  // Strike a note: drive wakes up and pick + tail respond.
  for (int i = 0; i < 8; ++i)
    Step(light, s, 0.85f);
  const volumart::ArtMotion live = volumart::LiveArtMotion(s, 105u);
  const FractalDrive dLive = DriveFromMotion(live);
  CHECK_FALSE(dLive.rest);
  CHECK(dLive.level > 0.3f);
  CHECK(dLive.pick > 0.2f);
  CHECK(dLive.tail > 0.3f);
  CHECK(dLive.At(live, 0.05f) > 0.2f);

  // Decay to silence: returns to exact zero regardless of clock value.
  for (int i = 0; i < 300; ++i)
    Step(light, s, 0.f);
  const volumart::ArtMotion quiet = volumart::LiveArtMotion(s, 105u);
  const FractalDrive settled = DriveFromMotion(quiet);
  CHECK(quiet.IsRest());
  CHECK(settled.rest);
  CHECK(settled.level == 0.f);
  CHECK(settled.pick == 0.f);
  CHECK(settled.tail == 0.f);
  CHECK(settled.after == 0.f);
  CHECK(settled.At(quiet, 0.f) == 0.f);
  CHECK(settled.At(quiet, 0.2f) == 0.f);
}

TEST_CASE(
  "Art anim: Pyrite rotation is continuous across wrap boundaries and partial wake, and custom live draws avoid "
  "per-frame vector allocations")
{
  using namespace volumart::art::customfractal;

  // Quiet sustain (energy = 0.125 -> partial wake ~0.5) across the former 4.488s wrap boundary.
  volumart::ArtMotion quietA = volumart::RestMotion(112u);
  quietA.energy = 0.125f;
  quietA.clock = 4.487;
  volumart::ArtMotion quietB = quietA;
  quietB.clock = 4.489;
  CHECK(std::abs(PyriteRotY(quietB) - PyriteRotY(quietA)) < 0.01f);

  // Full 60,000-frame sweep (1000 s at 60 Hz) at both quiet sustain and full energy:
  // adjacent frames stay continuous and bounded with zero wrap snaps.
  for (float energy : {0.125f, 1.f})
  {
    volumart::ArtMotion cur = volumart::RestMotion(112u);
    cur.energy = energy;
    cur.clock = 0.0;
    float prev = PyriteRotY(cur);
    float maxStep = 0.f;
    for (int f = 1; f <= 60000; ++f)
    {
      cur.clock = static_cast<double>(f) / 60.0;
      const float ang = PyriteRotY(cur);
      maxStep = std::max(maxStep, std::abs(ang - prev));
      prev = ang;
    }
    CHECK(maxStep < 0.02f);
  }

  // Exact rest return at any clock.
  volumart::ArtMotion rest = volumart::RestMotion(112u);
  rest.clock = 1800.0;
  CHECK(PyriteRotY(rest) == doctest::Approx(0.41f));

  // Regression guard: live foreground / Draw functions of the 13 custom faces must
  // not allocate local std::vector instances per frame.
  const auto artDir = PluginRoot() / "art";
  for (const char* file : {"VoLumArtCustomFanfare.h", "VoLumArtCustomPortico.h", "VoLumArtCustomSwitchback.h",
                           "VoLumArtCustomVolute.h", "VoLumArtCustomPyrite.h"})
  {
    INFO(file);
    const std::string text = ReadText(artDir / file);
    const auto fg = text.find("Foreground(");
    const auto rec = text.find("DrawFanRec(");
    const size_t start = (rec != std::string::npos) ? rec : fg;
    REQUIRE(start != std::string::npos);
    const auto end = text.find("inline void DrawCustom", start);
    REQUIRE(end != std::string::npos);
    const std::string liveBody = text.substr(start, end - start);
    CHECK(liveBody.find("std::vector<Vec2>") == std::string::npos);
    CHECK(liveBody.find("std::vector<VisFace>") == std::string::npos);
    CHECK(liveBody.find("BatchedVolute batch;") == std::string::npos);
    CHECK(liveBody.find("std::vector<CrystalCell> cells;") == std::string::npos);
  }
}

TEST_CASE("Art anim: Apollonian Orbit preserves tangency, glides while sounding, and returns to exact rest pose")
{
  const auto gasket = volumart::maple::BuildApollonianGasket(0.024f, 84);
  REQUIRE(gasket.circles.size() >= 40);
  REQUIRE(gasket.kisses.size() >= 20);
  CHECK(gasket.circles[0].r == doctest::Approx(1.f));
  CHECK(gasket.circles[0].k == doctest::Approx(-1.f));

  // Every inner circle lies inside the unit disk; initial chambers are mutually tangent.
  for (size_t i = 1; i < gasket.circles.size(); ++i)
  {
    const auto& c = gasket.circles[i];
    CHECK(std::isfinite(c.x));
    CHECK(std::isfinite(c.y));
    CHECK(c.r > 0.f);
    CHECK(std::hypot(c.x, c.y) + c.r <= 1.006f);
  }
  const auto& c1 = gasket.circles[1];
  const auto& c2 = gasket.circles[2];
  const auto& c3 = gasket.circles[3];
  CHECK(std::hypot(c1.x - c2.x, c1.y - c2.y) == doctest::Approx(c1.r + c2.r).epsilon(0.005));
  CHECK(std::hypot(c1.x - c3.x, c1.y - c3.y) == doctest::Approx(c1.r + c3.r).epsilon(0.005));
  CHECK(std::hypot(c2.x - c3.x, c2.y - c3.y) == doctest::Approx(c2.r + c3.r).epsilon(0.005));

  // Drive a real note phrase -> sounding moves chambers while preserving tangency.
  volum::PlayLight light;
  volumart::ArtMotionState state;
  for (int i = 0; i < 60; ++i)
    Step(light, state, 0.85f);
  const auto liveM = volumart::LiveArtMotion(state, 106u);
  REQUIRE_FALSE(liveM.IsRest());
  const auto liveDrift = volumart::maple::ApollonianDrift(liveM);
  CHECK(std::hypot(liveDrift.re, liveDrift.im) > 0.05f);
  CHECK(std::hypot(liveDrift.re, liveDrift.im) < 0.25f);

  const auto m1 = volumart::maple::MobiusCircle(c1, liveDrift.re, liveDrift.im);
  const auto m2 = volumart::maple::MobiusCircle(c2, liveDrift.re, liveDrift.im);
  const auto m3 = volumart::maple::MobiusCircle(c3, liveDrift.re, liveDrift.im);
  CHECK(std::hypot(m1.x - c1.x, m1.y - c1.y) > 0.02f); // visibly moved
  CHECK(std::hypot(m1.x - m2.x, m1.y - m2.y) == doctest::Approx(m1.r + m2.r).epsilon(0.005)); // tangency preserved
  CHECK(std::hypot(m1.x - m3.x, m1.y - m3.y) == doctest::Approx(m1.r + m3.r).epsilon(0.005));
  CHECK(std::hypot(m2.x - m3.x, m2.y - m3.y) == doctest::Approx(m2.r + m3.r).epsilon(0.005));
  CHECK(std::hypot(m1.x, m1.y) + m1.r == doctest::Approx(1.f).epsilon(0.005));

  // Decay to silence: Apollonian Orbit must return to the EXACT rest pose it started from.
  for (int i = 0; i < 600; ++i)
    Step(light, state, 0.f);
  REQUIRE(state.m.IsRest());
  REQUIRE(state.m.clock > 0.0);
  const auto restM = volumart::LiveArtMotion(state, 106u);
  const auto restDrift = volumart::maple::ApollonianDrift(restM);
  CHECK(restDrift.re == 0.f);
  CHECK(restDrift.im == 0.f);
  for (const auto& c : gasket.circles)
  {
    const auto back = volumart::maple::MobiusCircle(c, restDrift.re, restDrift.im);
    CHECK(back.x == c.x);
    CHECK(back.y == c.y);
    CHECK(back.r == c.r);
  }

  // Quiet near-silence continuity: tiny energy produces tiny drift, no jump.
  volumart::ArtMotion quiet = volumart::RestMotion(106u);
  quiet.energy = 0.01f;
  quiet.clock = 7.3;
  const auto quietDrift = volumart::maple::ApollonianDrift(quiet);
  CHECK(std::hypot(quietDrift.re, quietDrift.im) < 0.005f);

  // Adjacent-frame continuity across 1,000 seconds at 60 Hz (60,000 frames):
  // no polar singularity or chamber flinging anywhere in the cycle.
  volumart::ArtMotion sustained = volumart::RestMotion(106u);
  sustained.energy = 1.f;
  sustained.clock = 0.0;
  auto prevDrift = volumart::maple::ApollonianDrift(sustained);
  auto prevC1 = volumart::maple::MobiusCircle(c1, prevDrift.re, prevDrift.im);
  float maxStepPx = 0.f;
  for (int f = 1; f <= 60000; ++f)
  {
    sustained.clock = static_cast<double>(f) / 60.0;
    const auto d = volumart::maple::ApollonianDrift(sustained);
    const auto curC1 = volumart::maple::MobiusCircle(c1, d.re, d.im);
    const float stepPx = std::hypot(curC1.x - prevC1.x, curC1.y - prevC1.y) * 132.f;
    maxStepPx = std::max(maxStepPx, stepPx);
    prevC1 = curC1;
  }
  CHECK(maxStepPx < 2.5f);

  // Bounded iris spin even at large clock during release (no fast unwind).
  volumart::ArtMotion late = volumart::RestMotion(106u);
  late.clock = 1800.0;
  late.energy = 0.25f;
  const float spinFull = volumart::maple::ApollonianIrisSpin(late);
  late.energy = 0.05f;
  const float spinRelease = volumart::maple::ApollonianIrisSpin(late);
  CHECK(std::abs(spinFull) <= 0.40f);
  CHECK(std::abs(spinFull - spinRelease) <= 0.40f);

  // Short isolated pick envelope decays smoothly to 0 before expiration.
  CHECK(volumart::maple::ApollonianPickEnv(0.05f) > 0.7f);
  CHECK(volumart::maple::ApollonianPickEnv(volumart::maple::kApollonianSparkDur - 0.02f) < 0.01f);
  CHECK(volumart::maple::ApollonianPickEnv(volumart::maple::kApollonianSparkDur) == 0.f);
}

TEST_CASE("Art anim: Penrose Prism builds 10-fold P3 rhombuses and keeps selective dark-ground shimmer")
{
  const auto tiling = volumart::maple::BuildPenroseP3Tiling(4);
  REQUIRE(tiling.rhombuses.size() >= 100);
  int thickCount = 0;
  int thinCount = 0;
  for (const auto& rh : tiling.rhombuses)
  {
    if (rh.thick)
      ++thickCount;
    else
      ++thinCount;
    for (int v = 0; v < 4; ++v)
    {
      CHECK(std::isfinite(rh.vx[static_cast<size_t>(v)]));
      CHECK(std::isfinite(rh.vy[static_cast<size_t>(v)]));
      CHECK(std::hypot(rh.vx[static_cast<size_t>(v)], rh.vy[static_cast<size_t>(v)]) <= 1.02f);
    }
  }
  CHECK(thickCount >= 40);
  CHECK(thinCount >= 30);

  // Continuous 5-fold Fibonacci-spaced Ammann bars spanning across internal tiles.
  REQUIRE(tiling.ammannBars.size() >= 60);
  std::array<int, 5> famCounts{};
  int longBars = 0;
  for (const auto& bar : tiling.ammannBars)
  {
    REQUIRE(bar.family >= 0);
    REQUIRE(bar.family < 5);
    ++famCounts[static_cast<size_t>(bar.family)];
    const float ang = static_cast<float>(bar.family) * (volumart::maple::kPi / 5.f);
    const float nx = -std::sin(ang), ny = std::cos(ang);
    // Both endpoints lie strictly on the straight Ammann line n . p == offset.
    CHECK((bar.x1 * nx + bar.y1 * ny) == doctest::Approx(bar.offset).epsilon(0.002));
    CHECK((bar.x2 * nx + bar.y2 * ny) == doctest::Approx(bar.offset).epsilon(0.002));
    CHECK(std::hypot(bar.x2 - bar.x1, bar.y2 - bar.y1) == doctest::Approx(bar.length).epsilon(0.002));
    if (bar.length > 0.5f)
      ++longBars;
  }
  for (int f = 0; f < 5; ++f)
    CHECK(famCounts[static_cast<size_t>(f)] >= 10);
  CHECK(longBars >= 40);

  // Pick shockwave envelope decays smoothly to 0 before expiration.
  CHECK(volumart::maple::PenroseWaveEnv(0.05f) > 0.7f);
  CHECK(volumart::maple::PenroseWaveEnv(volumart::maple::kPenroseWaveDur - 0.02f) < 0.01f);
  CHECK(volumart::maple::PenroseWaveEnv(volumart::maple::kPenroseWaveDur) == 0.f);

  // At rest, shimmer is identically zero at any clock.
  volumart::ArtMotion rest = volumart::RestMotion(107u);
  rest.clock = 17.4;
  for (const auto& rh : tiling.rhombuses)
    CHECK(volumart::maple::PenroseFacetShimmer(rh, rest) == 0.f);

  // At peak energy, specular shimmer stays selective (< 35% of facets lit at once)
  // so the dark noir ground never washes out, and rotates across time.
  volumart::ArtMotion loudA = volumart::RestMotion(107u);
  loudA.energy = 1.f;
  loudA.pick = 1.f;
  loudA.clock = 1.2;

  volumart::ArtMotion loudB = loudA;
  loudB.clock = 3.1;

  int litA = 0;
  float totalDiff = 0.f;
  for (const auto& rh : tiling.rhombuses)
  {
    const float sA = volumart::maple::PenroseFacetShimmer(rh, loudA);
    const float sB = volumart::maple::PenroseFacetShimmer(rh, loudB);
    CHECK(sA >= 0.f);
    CHECK(sA <= 1.f);
    if (sA >= 0.24f)
      ++litA;
    totalDiff += std::abs(sA - sB);
  }
  CHECK(litA > 0);
  CHECK(static_cast<float>(litA) / static_cast<float>(tiling.rhombuses.size()) < 0.35f);
  CHECK(totalDiff > 5.f);
}
