// Entry B (The Sonic Atlas & Live Rack) unit tests:
//   - VoLumSonicAtlasCatalog: 15-amp metadata completeness, unique gain order, non-overlapping 2D map coordinates
//   - VoLumBuildBLayout: 900x600 geometry bounds, header parity with LayoutHeaderChrome, zero overlap across
//     monolith, all 8 expanded rack drawers, right signal/master rail, and Sonic Atlas view
//   - CompareHistory: automatic A/B history, explicit pinning, custom-amp deletion repair
//   - Wiring guards: zero idle repaint equality gates on Entry B controls

#include "doctest.h"

#include "VoLumBuildBLayout.h"
#include "VoLumHeaderChrome.h"
#include "VoLumSonicAtlasCatalog.h"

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

std::string ReadBuildBSource(const char* relName)
{
  const auto path = BuildBRepoRoot() / "NeuralAmpModeler" / relName;
  std::ifstream in(path, std::ios::binary);
  REQUIRE_MESSAGE(in.good(), path.string());
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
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

TEST_CASE("Entry B Sonic Atlas catalog covers all 15 factory amps cleanly")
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
  }
  CHECK(static_cast<int>(seenGain.size()) == volum::kAmpCount);

  // Verify map jewels do not collide on the 900x600 Sonic Atlas canvas.
  const volum::build_b::Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto geom = volum::build_b::ComputeBuildBGeometry(canvas);
  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const auto& ri = geom.atlas.jewelRects[static_cast<size_t>(i)];
    CHECK(RectInside(ri, geom.atlas.mapRect));
    for (int j = i + 1; j < volum::kAmpCount; ++j)
    {
      const auto& rj = geom.atlas.jewelRects[static_cast<size_t>(j)];
      const float dx = ri.MW() - rj.MW();
      const float dy = ri.MH() - rj.MH();
      const float dist = std::sqrt(dx * dx + dy * dy);
      CHECK_MESSAGE(dist >= 42.f, "Jewels " << i << " and " << j << " are too close: " << dist);
    }
  }
}

TEST_CASE("Entry B 900x600 geometry has clean zones and header parity with PLAY")
{
  const volum::build_b::Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto chrome = volum::LayoutHeaderChrome(178.f, 900.f, 0.f);
  const auto g = volum::build_b::ComputeBuildBGeometry(canvas, volum::build_b::RackUnit::Delay);

  // Header controls stay strictly left of PLAY/BUILD toggle and align optically on inkT..inkB.
  CHECK(g.logo.R < g.pivot.L);
  CHECK(g.pivot.R < g.compareAB.L);
  CHECK(g.compareAB.R < g.presetBar.L);
  CHECK(g.presetBar.R <= chrome.toggleL - 6.f);
  CHECK(g.presetBar.W() >= 190.f);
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

  // Sonic Atlas internal sub-panels are non-overlapping.
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.dossierCard));
  CHECK(RectsDisjoint(g.atlas.dossierCard, g.atlas.customTray));
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.auditionBar));
  CHECK(RectsDisjoint(g.atlas.customTray, g.atlas.auditionBar));
  for (int i = 0; i < volum::build_b::kRackUnitCount; ++i)
  {
    CHECK(RectInside(g.atlas.auditionChips[static_cast<size_t>(i)], g.atlas.auditionBar));
    if (i > 0)
      CHECK(RectsDisjoint(
        g.atlas.auditionChips[static_cast<size_t>(i - 1)], g.atlas.auditionChips[static_cast<size_t>(i)]));
  }
}

TEST_CASE("Entry B Live Rack drawer fits every one of the 8 effects with zero overlap")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};

  for (int uIdx = 0; uIdx < kRackUnitCount; ++uIdx)
  {
    const auto u = static_cast<RackUnit>(uIdx);
    const auto g = ComputeBuildBGeometry(canvas, u);
    const auto& r = g.rack;

    CHECK(RectInside(r.preHeader, r.bounds));
    CHECK(RectInside(r.postHeader, r.bounds));
    CHECK(RectInside(r.expandedDrawerRect, r.bounds));
    CHECK(r.expandedDrawerRect.H() >= 140.f);

    // Adjacent rack units stay strictly non-overlapping and inside rack bounds.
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

    // Drawer slots fit inside expandedDrawerRect for 3, 4, 5, and 6 knobs (with and without sub-row).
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

TEST_CASE("Entry B CompareHistory tracks A/B transitions, explicit pins, and custom deletion")
{
  using namespace volum::build_b;
  CompareHistory h;
  CHECK(h.slotA == AmpRef::Factory(14));
  CHECK(h.slotB == AmpRef::Factory(3));

  // Selecting a new amp rotates A -> B automatically until pinned.
  h.OnAmpSelected(AmpRef::Factory(5));
  CHECK(h.slotA == AmpRef::Factory(5));
  CHECK(h.slotB == AmpRef::Factory(14));
  CHECK(h.ToggleTarget(AmpRef::Factory(5)) == AmpRef::Factory(14));
  CHECK(h.ToggleTarget(AmpRef::Factory(14)) == AmpRef::Factory(5));

  // Explicit pin locks the pair against casual browsing.
  h.PinSlot(true, AmpRef::Factory(1));
  h.PinSlot(false, AmpRef::Custom("amp_42"));
  h.OnAmpSelected(AmpRef::Factory(9));
  CHECK(h.slotA == AmpRef::Factory(1));
  CHECK(h.slotB == AmpRef::Custom("amp_42"));
  CHECK(h.ToggleTarget(AmpRef::Factory(1)) == AmpRef::Custom("amp_42"));
  CHECK(h.ToggleTarget(AmpRef::Custom("amp_42")) == AmpRef::Factory(1));

  // Deleting a pinned custom amp heals the slot cleanly without dangling id.
  h.OnCustomDeleted("amp_42", AmpRef::Factory(0));
  CHECK_FALSE(h.slotB.isCustom);
}

TEST_CASE("Entry B controls gate SetDirty on equality for zero idle repainting")
{
  const std::string rack = ReadBuildBSource("VoLumLiveRackControl.h");
  CHECK(rack.find("if (mSnap == snap)\n      return;") != std::string::npos);

  const std::string atlas = ReadBuildBSource("VoLumSonicAtlasControl.h");
  CHECK(atlas.find("if (mSnap == snap)\n      return;") != std::string::npos);

  const std::string chrome = ReadBuildBSource("VoLumBuildBChrome.h");
  CHECK(chrome.find("if (mAtlasOpen == open)\n      return;") != std::string::npos);
  CHECK(chrome.find("if (mActiveSlot == activeSlot && mNameA == nameA && mNameB == nameB)\n      return;")
        != std::string::npos);
}
