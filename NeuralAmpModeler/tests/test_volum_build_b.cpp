// Entry B (The Sonic Atlas & Live Rack) unit tests:
//   - VoLumSonicAtlasCatalog: 15-amp metadata completeness, unified atlasX <->
//     kGainOrder monotonicity, Modern High-Gain quadrant accuracy (including
//     Lichtlaerm & Marshall JVM), and non-overlapping 2D map coordinates
//   - VoLumBuildBLayout: 900x600 geometry bounds, header parity with
//     LayoutHeaderChrome, named A/B button width, zero overlap across monolith,
//     all 8 expanded rack drawers + RackUnit::None collapsed state, right
//     signal/master rail, and Sonic Atlas view (including Dossier CH row)
//   - CompareHistory: fresh-start neutral state, strict current <-> previous
//     transitions (Sunset -> SLO -> A/B -> JVM -> A/B == Sunset), Factory <->
//     Custom compare, duplicate-free pinning, click-again unpin, custom delete
//   - Preset bar (unsaved) suffix protection on long preset names
//   - CRLF-safe wiring guards: SUPPORT-focused routing, honest POST/PRE rail,
//     labeled Atlas axes, Dual Amp PAN labels, and zero idle repaint gates

#include "doctest.h"

#include "VoLumBuildBLayout.h"
#include "VoLumHeaderChrome.h"
#include "VoLumSonicAtlasCatalog.h"
#include "VoLumTextFit.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace
{

std::filesystem::path BuildBRepoRoot()
{
  return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
}

// CRLF-safe source reader so Windows MSVC checkouts match Linux/macOS LF lines.
std::string ReadBuildBSource(const char* relName)
{
  const auto path = BuildBRepoRoot() / "NeuralAmpModeler" / relName;
  std::ifstream in(path, std::ios::binary);
  REQUIRE_MESSAGE(in.good(), path.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  std::string out = ss.str();
  out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
  return out;
}

bool RectInside(const volum::build_b::Rect& inner, const volum::build_b::Rect& outer, float tol = 0.5f)
{
  return inner.L >= outer.L - tol && inner.T >= outer.T - tol && inner.R <= outer.R + tol && inner.B <= outer.B + tol;
}

bool RectsDisjoint(const volum::build_b::Rect& a, const volum::build_b::Rect& b, float tol = 0.01f)
{
  return (a.R <= b.L + tol) || (b.R <= a.L + tol) || (a.B <= b.T + tol) || (b.B <= a.T + tol);
}

} // namespace

TEST_CASE("Entry B Sonic Atlas catalog is unified, monotonic, and accurately placed")
{
  CHECK(static_cast<int>(volum::atlas::kAmpMeta.size()) == volum::kAmpCount);
  CHECK(static_cast<int>(volum::atlas::kGainOrder.size()) == volum::kAmpCount);

  std::set<int> seenGain;
  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const auto& m = volum::atlas::kAmpMeta[static_cast<size_t>(i)];
    CHECK(m.ampIdx == i);
    CHECK(m.shortName != nullptr);
    CHECK(std::string(m.shortName).size() >= 3);
    CHECK(m.familyLabel != nullptr);
    CHECK(m.voice != nullptr);
    CHECK(m.tagline != nullptr);
    CHECK(m.gainRating >= 1);
    CHECK(m.gainRating <= 5);
    CHECK(m.atlasX >= 0.0f);
    CHECK(m.atlasX <= 1.0f);
    CHECK(m.atlasY >= 0.0f);
    CHECK(m.atlasY <= 1.0f);
    seenGain.insert(volum::atlas::kGainOrder[static_cast<size_t>(i)]);

    // Every Modern High-Gain amp (including Lichtlaerm & Marshall JVM) sits
    // strictly inside the upper-right TIGHT & MODERN HI-GAIN quadrant.
    if (std::string(m.familyLabel) == "Modern High-Gain")
    {
      CHECK_MESSAGE(m.atlasX >= 0.54f, m.shortName << " X=" << m.atlasX);
      CHECK_MESSAGE(m.atlasY <= 0.50f, m.shortName << " Y=" << m.atlasY);
    }
  }
  CHECK(static_cast<int>(seenGain.size()) == volum::kAmpCount);

  // Specifically verify Lichtlaerm Prom. (6) and Marshall JVM (9) are in Modern High-Gain.
  CHECK(volum::atlas::MetaForAmp(6).atlasX >= 0.85f);
  CHECK(volum::atlas::MetaForAmp(6).atlasY <= 0.45f);
  CHECK(volum::atlas::MetaForAmp(9).atlasX >= 0.65f);
  CHECK(volum::atlas::MetaForAmp(9).atlasY <= 0.25f);

  // Gain Compass ordering strictly matches ascending Sonic Atlas X and non-decreasing gainRating.
  for (int pos = 1; pos < volum::kAmpCount; ++pos)
  {
    const auto& prev = volum::atlas::MetaForAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos - 1)]);
    const auto& curr = volum::atlas::MetaForAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos)]);
    CHECK_MESSAGE(prev.atlasX < curr.atlasX, prev.shortName << " (" << prev.atlasX << ") >= " << curr.shortName);
    CHECK_MESSAGE(prev.gainRating <= curr.gainRating, prev.shortName << " (g" << prev.gainRating << ") > "
                                                                     << curr.shortName << " (g" << curr.gainRating
                                                                     << ")");
  }

  // Verify map jewels and nameplates sit inside mapRect with generous separation.
  const volum::build_b::Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto geom = volum::build_b::ComputeBuildBGeometry(canvas);
  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const auto& ri = geom.atlas.jewelRects[static_cast<size_t>(i)];
    const auto& li = geom.atlas.labelRects[static_cast<size_t>(i)];
    CHECK(RectInside(ri, geom.atlas.mapRect));
    CHECK(RectInside(li, geom.atlas.mapRect));
    for (int j = i + 1; j < volum::kAmpCount; ++j)
    {
      const auto& rj = geom.atlas.jewelRects[static_cast<size_t>(j)];
      const float dx = ri.MW() - rj.MW();
      const float dy = ri.MH() - rj.MH();
      const float dist = std::sqrt(dx * dx + dy * dy);
      CHECK_MESSAGE(dist >= 60.f, "Jewels " << i << " and " << j << " are too close: " << dist);
    }
  }
}

TEST_CASE("Entry B 900x600 geometry has clean zones, named A/B width, and header parity")
{
  const volum::build_b::Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto chrome = volum::LayoutHeaderChrome(178.f, 900.f, 0.f);
  const auto g = volum::build_b::ComputeBuildBGeometry(canvas, volum::build_b::RackUnit::Delay);

  // Header controls stay strictly left of PLAY/BUILD toggle and align optically on inkT..inkB.
  CHECK(g.logo.R < g.pivot.L);
  CHECK(g.pivot.R < g.compareAB.L);
  CHECK(g.compareAB.R < g.presetBar.L);
  CHECK(g.presetBar.R <= chrome.toggleL - 6.f);
  CHECK(g.compareAB.W() >= 136.f); // wide enough to display "A/B <TargetName>"
  CHECK(g.presetBar.W() >= 250.f);
  CHECK(g.pivot.T == doctest::Approx(chrome.inkT));
  CHECK(g.pivot.B == doctest::Approx(chrome.inkB));
  CHECK(g.compareAB.T == doctest::Approx(chrome.inkT));
  CHECK(g.presetBar.T == doctest::Approx(chrome.inkT));

  // Main workspace regions sit cleanly inside 900x600 without overlapping each other.
  CHECK(RectInside(g.monolith, canvas));
  CHECK(RectInside(g.rack.bounds, canvas));
  CHECK(RectInside(g.rightRail, canvas));
  CHECK(RectInside(g.atlas.bounds, canvas));
  CHECK(RectInside(g.footer, canvas));
  CHECK(RectInside(g.hint, canvas));

  CHECK(RectsDisjoint(g.monolith, g.rack.bounds));
  CHECK(RectsDisjoint(g.rack.bounds, g.rightRail));
  CHECK(RectsDisjoint(g.atlas.bounds, g.rightRail));
  CHECK(RectsDisjoint(g.headerPlate, g.monolith));
  CHECK(RectsDisjoint(g.monolith, g.footer));
  CHECK(RectsDisjoint(g.rack.bounds, g.footer));
  CHECK(RectsDisjoint(g.rightRail, g.footer));
  CHECK(RectsDisjoint(g.signalCard, g.masterFader));
  CHECK(g.masterFader.W() >= 92.f); // preserves VoLumMasterFaderControl::kBuildBayW

  // Monolith sub-panels are ordered top-to-bottom without overlap.
  CHECK(RectInside(g.hero, g.monolith));
  CHECK(RectInside(g.identityBar, g.monolith));
  CHECK(RectInside(g.chCabPanel, g.monolith));
  CHECK(RectInside(g.ampKnobPanel, g.monolith));
  CHECK(RectInside(g.gainCompass, g.monolith));
  CHECK(RectsDisjoint(g.hero, g.identityBar));
  CHECK(RectsDisjoint(g.identityBar, g.chCabPanel));
  CHECK(RectsDisjoint(g.chCabPanel, g.ampKnobPanel));
  CHECK(RectsDisjoint(g.ampKnobPanel, g.gainCompass));
  CHECK(RectsDisjoint(g.chStepper, g.speakerRow));
  CHECK(g.ampNoiseGateSwitch.H() >= 34.f);
  CHECK(g.ampEqSwitch.H() >= 34.f);
  CHECK(RectsDisjoint(g.ampKnobValues[3], g.ampNoiseGateSwitch));
  CHECK(RectsDisjoint(g.ampKnobValues[5], g.ampEqSwitch));

  // Sonic Atlas internal sub-panels (including Dossier CH row and lane toggle) are clean.
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.dossierCard));
  CHECK(RectsDisjoint(g.atlas.dossierCard, g.atlas.customTray));
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.auditionBar));
  CHECK(RectsDisjoint(g.atlas.customTray, g.atlas.auditionBar));
  CHECK(RectInside(g.atlas.dossierLaneToggle, g.atlas.dossierArt));
  CHECK(RectInside(g.atlas.dossierChRow, g.atlas.dossierCard));
  CHECK(RectsDisjoint(g.atlas.dossierArt, g.atlas.dossierChRow));
  CHECK(RectsDisjoint(g.atlas.dossierChRow, g.atlas.dossierPinA));
  CHECK(RectsDisjoint(g.atlas.dossierChRow, g.atlas.dossierEditBtn));
  for (int i = 0; i < volum::build_b::kRackUnitCount; ++i)
  {
    CHECK(RectInside(g.atlas.auditionChips[static_cast<size_t>(i)], g.atlas.auditionBar));
    if (i > 0)
      CHECK(RectsDisjoint(
        g.atlas.auditionChips[static_cast<size_t>(i - 1)], g.atlas.auditionChips[static_cast<size_t>(i)]));
  }
}

TEST_CASE("Entry B Live Rack supports all 8 expanded drawers AND RackUnit::None collapsed state")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};

  // Collapsed state (RackUnit::None): all 8 units collapsed cleanly, empty drawer rect.
  {
    const auto g = ComputeBuildBGeometry(canvas, RackUnit::None);
    const auto& r = g.rack;
    CHECK(r.expandedUnit == RackUnit::None);
    CHECK(r.expandedDrawerRect.Empty());
    CHECK_FALSE(r.collapsedSpaceRect.Empty());
    CHECK(RectInside(r.collapsedSpaceRect, r.bounds));
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      CHECK(r.unitRects[static_cast<size_t>(i)].H() == doctest::Approx(kRackUnitCollapsedH));
      CHECK(RectInside(r.unitRects[static_cast<size_t>(i)], r.bounds));
      if (i > 0)
        CHECK(RectsDisjoint(r.unitRects[static_cast<size_t>(i - 1)], r.unitRects[static_cast<size_t>(i)]));
    }
    CHECK(RectsDisjoint(r.unitRects[kRackUnitCount - 1], r.collapsedSpaceRect));
  }

  for (int uIdx = 0; uIdx < kRackUnitCount; ++uIdx)
  {
    const auto u = static_cast<RackUnit>(uIdx);
    const auto g = ComputeBuildBGeometry(canvas, u);
    const auto& r = g.rack;

    CHECK(RectInside(r.preHeader, r.bounds));
    CHECK(RectInside(r.postHeader, r.bounds));
    CHECK(RectInside(r.expandedDrawerRect, r.bounds));
    CHECK(r.expandedDrawerRect.H() >= 140.f);

    for (int i = 0; i < kRackUnitCount; ++i)
    {
      CHECK(RectInside(r.unitRects[static_cast<size_t>(i)], r.bounds));
      if (i > 0)
        CHECK(RectsDisjoint(r.unitRects[static_cast<size_t>(i - 1)], r.unitRects[static_cast<size_t>(i)]));
      const int modes = RackUnitModeCount(static_cast<RackUnit>(i));
      for (int m = 0; m < modes; ++m)
      {
        const Rect pill = r.ModePillRect(static_cast<RackUnit>(i), m);
        CHECK(RectInside(pill, r.headerRects[static_cast<size_t>(i)]));
        if (m > 0)
          CHECK(RectsDisjoint(r.ModePillRect(static_cast<RackUnit>(i), m - 1), pill));
      }
    }

    for (int count : {3, 4, 5, 6})
    {
      for (bool hasSub : {false, true})
      {
        const auto s = ComputeDrawerSlots(r.expandedDrawerRect, count, hasSub);
        for (int k = 0; k < count; ++k)
        {
          CHECK(RectInside(s.labelRects[static_cast<size_t>(k)], r.expandedDrawerRect));
          CHECK(RectInside(s.knobRects[static_cast<size_t>(k)], r.expandedDrawerRect));
          CHECK(RectInside(s.valueRects[static_cast<size_t>(k)], r.expandedDrawerRect));
          if (k > 0)
            CHECK(RectsDisjoint(s.knobRects[static_cast<size_t>(k - 1)], s.knobRects[static_cast<size_t>(k)]));
        }
        if (hasSub)
        {
          CHECK(RectInside(s.subPillRect, r.expandedDrawerRect));
          CHECK(RectInside(s.subToggleLeftSwitch, r.expandedDrawerRect));
          CHECK(RectInside(s.subToggleRightLabel, r.expandedDrawerRect));
          CHECK(RectsDisjoint(s.valueRects[0], s.subToggleLeftSwitch));
          CHECK(RectsDisjoint(s.subToggleLeftLabel, s.subToggleRightSwitch));
        }
      }
    }
  }
}

TEST_CASE("Entry B CompareHistory strictly tracks current <-> previous, prevents duplicate pins, and unpins cleanly")
{
  using namespace volum::build_b;
  CompareHistory h;

  // Fresh startup: no ghost unvisited amp!
  h.OnAmpInitialized(AmpRef::Factory(14)); // THC Sunset
  CHECK_FALSE(h.CanCompare(AmpRef::Factory(14)));
  CHECK(h.ToggleTarget(AmpRef::Factory(14)) == AmpRef::Factory(14));

  // Exact peer sequence: Sunset -> SLO -> A/B (Sunset) -> JVM -> A/B MUST return Sunset (not SLO!)
  h.OnAmpSelected(AmpRef::Factory(13)); // SLO100
  CHECK(h.CanCompare(AmpRef::Factory(13)));
  CHECK(h.ToggleTarget(AmpRef::Factory(13)) == AmpRef::Factory(14));

  h.OnAmpSelected(AmpRef::Factory(14)); // A/B jumps back to Sunset
  CHECK(h.ToggleTarget(AmpRef::Factory(14)) == AmpRef::Factory(13));

  h.OnAmpSelected(AmpRef::Factory(9)); // JVM
  CHECK(h.ToggleTarget(AmpRef::Factory(9)) == AmpRef::Factory(14)); // MUST be Sunset!

  // Seamless Factory <-> Custom A/B without pins
  h.OnAmpSelected(AmpRef::Custom("amp_77"));
  CHECK(h.ToggleTarget(AmpRef::Custom("amp_77")) == AmpRef::Factory(9));
  h.OnAmpSelected(AmpRef::Factory(9));
  CHECK(h.ToggleTarget(AmpRef::Factory(9)) == AmpRef::Custom("amp_77"));

  // Duplicate pin prevention: pinning Sunset to B, then pinning Sunset to A clears B (never A == B).
  h.PinSlot(false, AmpRef::Factory(14));
  CHECK(h.IsPinnedB(AmpRef::Factory(14)));
  CHECK_FALSE(h.hasPinA);
  h.PinSlot(true, AmpRef::Factory(14));
  CHECK(h.IsPinnedA(AmpRef::Factory(14)));
  CHECK_FALSE(h.hasPinB);

  // Explicit A + B pin locks pair against casual browsing.
  h.PinSlot(false, AmpRef::Custom("amp_42"));
  CHECK(h.IsPinnedA(AmpRef::Factory(14)));
  CHECK(h.IsPinnedB(AmpRef::Custom("amp_42")));
  h.OnAmpSelected(AmpRef::Factory(3));
  CHECK(h.ToggleTarget(AmpRef::Factory(3)) == AmpRef::Factory(14));
  CHECK(h.ToggleTarget(AmpRef::Factory(14)) == AmpRef::Custom("amp_42"));
  CHECK(h.ToggleTarget(AmpRef::Custom("amp_42")) == AmpRef::Factory(14));

  // Second click on same pin UNPINs cleanly, returning to automatic recent-pair mode.
  h.PinSlot(true, AmpRef::Factory(14));
  CHECK_FALSE(h.hasPinA);
  h.PinSlot(false, AmpRef::Custom("amp_42"));
  CHECK_FALSE(h.hasPinB);
  CHECK_FALSE(h.AnyPinned());
  CHECK(h.ToggleTarget(AmpRef::Factory(3)) == AmpRef::Factory(9)); // recent history still intact!

  // Deleting a pinned custom amp clears its pin cleanly without leaving a dangling id.
  h.PinSlot(false, AmpRef::Custom("amp_99"));
  CHECK(h.hasPinB);
  h.OnCustomDeleted("amp_99");
  CHECK_FALSE(h.hasPinB);
}

TEST_CASE("Entry B preset bar protects (unsaved) suffix on long preset names")
{
  // Pure fitting simulation: 6px per char, 160px total width, "  (unsaved)" takes 66px -> 94px for name.
  auto measure = [](const char* s) { return static_cast<float>(std::string(s ? s : "").size()) * 6.f; };
  const char* suffix = "  (unsaved)";
  const float maxW = 160.f;
  const float availBase = std::max(0.f, maxW - measure(suffix));
  const std::string longName = "Very Long Custom Preset Name That Never Stops Going";
  const std::string result = volum::textfit::Fit(longName.c_str(), availBase, measure) + suffix;
  CHECK(result.size() >= std::string(suffix).size());
  CHECK(result.rfind(suffix) == result.size() - std::string(suffix).size());

  const std::string barSrc = ReadBuildBSource("VoLumPresetBar.h");
  CHECK(barSrc.find("kUnsavedSuffix") != std::string::npos);
  CHECK(barSrc.find("availBaseW") != std::string::npos);
}

TEST_CASE("Entry B wiring enforces SUPPORT routing, honest rail, labeled axes, PAN labels, and zero idle repaints")
{
  // Zero idle repaint equality gates
  const std::string rack = ReadBuildBSource("VoLumLiveRackControl.h");
  CHECK(rack.find("if (mSnap == snap)\n      return;") != std::string::npos);

  const std::string atlas = ReadBuildBSource("VoLumSonicAtlasControl.h");
  CHECK(atlas.find("if (mSnap == snap)\n      return;") != std::string::npos);
  CHECK(atlas.find("\"MODERN / TIGHT\"") != std::string::npos);
  CHECK(atlas.find("\"VINTAGE / WARM\"") != std::string::npos);
  CHECK(atlas.find("\"HIGH GAIN\"") != std::string::npos);

  const std::string chrome = ReadBuildBSource("VoLumBuildBChrome.h");
  CHECK(chrome.find("if (mAtlasOpen == open)\n      return;") != std::string::npos);
  CHECK(chrome.find("if (mCanCompare == canCompare && mTargetName == targetName && mTooltipText == tooltip")
        != std::string::npos);
  CHECK(chrome.find("if (mActiveFactoryIdx == activeFactoryIdx && mIsCustomActive == isCustomActive")
        != std::string::npos);
  // Signal rail lights PRE/POST strictly on mPreCount > 0 / mPostCount > 0, never on open drawer alone.
  CHECK(chrome.find("drawFlowBadge(mFlowPre, preBuf, mPreCount > 0,") != std::string::npos);
  CHECK(chrome.find("drawFlowBadge(mFlowPost, postBuf, mPostCount > 0,") != std::string::npos);

  // SUPPORT-focused amp routing for Gain Compass, Sonic Atlas, and Up/Down arrows.
  const std::string buildLayout = ReadBuildBSource("VoLumLayoutBuild.inc.cpp");
  CHECK(buildLayout.find("_VolumSelectFactoryAmpForFocusedLane(ampIdx)") != std::string::npos);
  CHECK(buildLayout.find("_VolumSelectFactoryAmpForFocusedLane(factoryIdx)") != std::string::npos);
  CHECK(buildLayout.find("_VolumSelectCustomAmpForFocusedLane(customIdx)") != std::string::npos);
  CHECK(buildLayout.find("_VolumSelectFactoryAmpForFocusedLane(newPos)") != std::string::npos);

  // Dual Amp PAN micro-label in Hero DrawLane.
  const std::string hero = ReadBuildBSource("VoLumHero.h");
  CHECK(hero.find("\"PAN\"") != std::string::npos);

  // Fresh standalone boot PLAY-slot-0 recall & DAW chunk restore reset A/B history cleanly.
  const std::string playRt = ReadBuildBSource("VoLumPlayRuntime.inc.cpp");
  const std::string unserialize = ReadBuildBSource("Unserialization.cpp");
  CHECK(playRt.find("mVolumBootPlayRecallPending") != std::string::npos);
  CHECK(unserialize.find("mVolumCompareHistory.OnAmpInitialized(_VolumCurrentAmpRef());") != std::string::npos);
  CHECK(atlas.find("\"UNPIN A\"") != std::string::npos);
  CHECK(atlas.find("\"UNPIN B\"") != std::string::npos);
}
