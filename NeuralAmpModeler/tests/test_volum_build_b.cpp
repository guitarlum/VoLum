// Entry B (The Sonic Atlas & Studio Board -- Round 4) comprehensive unit tests:
//   - VoLumSonicAtlasCatalog: 15-amp metadata completeness, unified atlasX <->
//     kGainOrder monotonicity, Modern High-Gain quadrant accuracy (all 7 amps),
//     zero jewel/nameplate collisions across all 105 pairs on 508x268 map
//   - Dual Amp Atlas tether: all 210 ordered MAIN/SUPPORT pairs non-degenerate
//   - VoLumBuildBLayout: 900x600 top-level architecture, header parity, 3-mode
//     stage switcher, named A/B button, long preset bar, right rail & master bay
//   - Stationary 9-Module Signal Board: bitwise-identical rects across all 9
//     focus states (zero vertical row jumping!), strict PRE->AMP->POST order
//   - Studio Sculpt Console: horizontal 6-knob AMP strip + all 8 effect drawer
//     configurations (all modes & sub-rows) with zero overlap
//   - Full Rig Sheet: all 8 cards, mode pills, and 48 param cells cleanly laid out
//   - Custom Amp Vault: 2-column gallery for 0, 1, 14, and 50 custom amps
//   - Typography audit: scans all Round 4 UI headers enforcing >= 10.0 pt font
//   - CompareHistory: full state machine, pins, unpin, Factory<->Custom, delete
//   - Preset bar & long-name fitting: (unsaved) suffix protection
//   - Runtime & perf invariants: NanoVG layer caching + invalidation, zero idle
//     repaint gates, 38-param Rig Sheet population, armed-empty NAM exclusion,
//     honest signal rail, and Dual Amp SUPPORT routing

#include "doctest.h"

#include "VoLumBuildBLayout.h"
#include "VoLumHeaderChrome.h"
#include "VoLumMasterVolume.h"
#include "VoLumSonicAtlasCatalog.h"
#include "VoLumTextFit.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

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
  return !inner.Empty() && inner.L >= outer.L - tol && inner.T >= outer.T - tol && inner.R <= outer.R + tol
         && inner.B <= outer.B + tol;
}

bool RectsDisjoint(const volum::build_b::Rect& a, const volum::build_b::Rect& b, float tol = 0.01f)
{
  return (a.R <= b.L + tol) || (b.R <= a.L + tol) || (a.B <= b.T + tol) || (b.B <= a.T + tol);
}

bool RectsExactEqual(const volum::build_b::Rect& a, const volum::build_b::Rect& b)
{
  return a.L == b.L && a.T == b.T && a.R == b.R && a.B == b.B;
}

// Extracts every numeric font size passed as the first argument to IText(...)
// or VoLumType::<Helper>(...) in a source file.
std::vector<std::pair<int, float>> ExtractFontSizes(const std::string& src)
{
  std::vector<std::pair<int, float>> out;
  const std::vector<std::string> needles = {
    "IText(", "VoLumType::Label(", "VoLumType::Value(", "VoLumType::Title(", "VoLumType::Heading(", "VoLumType::Body("};

  int line = 1;
  for (size_t i = 0; i < src.size(); ++i)
  {
    if (src[i] == '\n')
    {
      ++line;
      continue;
    }
    for (const auto& needle : needles)
    {
      if (i + needle.size() <= src.size() && src.compare(i, needle.size(), needle) == 0)
      {
        size_t pos = i + needle.size();
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos])))
          ++pos;
        if (pos < src.size() && (std::isdigit(static_cast<unsigned char>(src[pos])) || src[pos] == '.'))
        {
          char* endPtr = nullptr;
          const float sz = std::strtof(src.c_str() + pos, &endPtr);
          if (endPtr && endPtr > src.c_str() + pos && sz > 0.f)
            out.emplace_back(line, sz);
        }
      }
    }
  }
  return out;
}

} // namespace

TEST_CASE("Entry B Sonic Atlas catalog: 15 amps, unified gain order, quadrant accuracy, zero collisions")
{
  CHECK(static_cast<int>(volum::atlas::kAmpMeta.size()) == volum::kAmpCount);
  CHECK(static_cast<int>(volum::atlas::kGainOrder.size()) == volum::kAmpCount);

  std::set<int> seenGain;
  int modernHighGainCount = 0;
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

    const int gainPos = volum::atlas::GainOrderPosForAmp(i);
    CHECK(gainPos >= 0);
    CHECK(gainPos < volum::kAmpCount);
    CHECK(volum::atlas::kGainOrder[static_cast<size_t>(gainPos)] == i);
    seenGain.insert(volum::atlas::kGainOrder[static_cast<size_t>(i)]);

    // All 7 Modern High-Gain amps (including Lichtlaerm & Marshall JVM) sit
    // strictly inside the upper-right TIGHT & MODERN HI-GAIN quadrant.
    if (std::string(m.familyLabel) == "Modern High-Gain")
    {
      ++modernHighGainCount;
      CHECK_MESSAGE(m.atlasX >= 0.52f, m.shortName << " X=" << m.atlasX);
      CHECK_MESSAGE(m.atlasY <= 0.50f, m.shortName << " Y=" << m.atlasY);
      CHECK(volum::atlas::IsHighGainAmp(i));
    }
  }
  CHECK(static_cast<int>(seenGain.size()) == volum::kAmpCount);
  CHECK(modernHighGainCount == 7);

  // Specifically verify Lichtlaerm Prom. (6) and Marshall JVM (9).
  CHECK(volum::atlas::MetaForAmp(6).atlasX >= 0.85f);
  CHECK(volum::atlas::MetaForAmp(6).atlasY <= 0.45f);
  CHECK(volum::atlas::MetaForAmp(9).atlasX >= 0.65f);
  CHECK(volum::atlas::MetaForAmp(9).atlasY <= 0.25f);

  // Unified gain axis: strictly ascending atlasX and non-decreasing gainRating.
  for (int pos = 1; pos < volum::kAmpCount; ++pos)
  {
    const auto& prev = volum::atlas::MetaForAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos - 1)]);
    const auto& curr = volum::atlas::MetaForAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos)]);
    CHECK_MESSAGE(prev.atlasX < curr.atlasX, prev.shortName << " (" << prev.atlasX << ") >= " << curr.shortName);
    CHECK_MESSAGE(prev.gainRating <= curr.gainRating, prev.shortName << " (g" << prev.gainRating << ") > "
                                                                     << curr.shortName << " (g" << curr.gainRating
                                                                     << ")");
  }

  // Zero jewel/label overlaps across all 105 amp pairs on the 508x268 Atlas map,
  // with clearance from quadrant labels and X/Y axes.
  const volum::build_b::Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto geom = volum::build_b::ComputeBuildBGeometry(canvas);
  const auto& mapR = geom.atlas.mapRect;
  const volum::build_b::Rect safePlot{mapR.L + 16.f, mapR.T + 18.f, mapR.R - 6.f, mapR.B - 18.f};

  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const auto& ri = geom.atlas.jewelRects[static_cast<size_t>(i)];
    const auto& li = geom.atlas.labelRects[static_cast<size_t>(i)];
    CHECK_MESSAGE(RectInside(ri, safePlot), "Jewel " << i << " out of safe plot");
    CHECK_MESSAGE(RectInside(li, safePlot), "Label " << i << " out of safe plot");
    CHECK_MESSAGE(RectsDisjoint(ri, li), "Jewel " << i << " overlaps its own label");

    for (int j = i + 1; j < volum::kAmpCount; ++j)
    {
      const auto& rj = geom.atlas.jewelRects[static_cast<size_t>(j)];
      const auto& lj = geom.atlas.labelRects[static_cast<size_t>(j)];
      CHECK_MESSAGE(RectsDisjoint(ri, rj), "Jewels " << i << " & " << j << " overlap");
      CHECK_MESSAGE(RectsDisjoint(li, lj), "Labels " << i << " & " << j << " overlap");
      CHECK_MESSAGE(RectsDisjoint(ri, lj), "Jewel " << i << " overlaps label " << j);
      CHECK_MESSAGE(RectsDisjoint(rj, li), "Jewel " << j << " overlaps label " << i);

      const float dx = ri.MW() - rj.MW();
      const float dy = ri.MH() - rj.MH();
      const float dist = std::sqrt(dx * dx + dy * dy);
      CHECK_MESSAGE(dist >= 40.f, "Jewels " << i << " and " << j << " too close: " << dist);
    }
  }
}

TEST_CASE("Entry B Dual Amp Atlas tether and DUAL badge have 0 overlaps across all 210 ordered pairs")
{
  const volum::build_b::Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto geom = volum::build_b::ComputeBuildBGeometry(canvas);
  const auto& mapR = geom.atlas.mapRect;
  const volum::build_b::Rect safePlot{mapR.L + 16.f, mapR.T + 18.f, mapR.R - 6.f, mapR.B - 18.f};

  int pairCount = 0;
  int badgeOverlapCount = 0;
  for (int m = 0; m < volum::kAmpCount; ++m)
  {
    for (int s = 0; s < volum::kAmpCount; ++s)
    {
      if (m == s)
        continue;
      ++pairCount;
      const auto& rm = geom.atlas.jewelRects[static_cast<size_t>(m)];
      const auto& rs = geom.atlas.jewelRects[static_cast<size_t>(s)];
      const float x0 = rm.MW();
      const float y0 = rm.MH();
      const float x1 = rs.MW();
      const float y1 = rs.MH();
      CHECK(mapR.Contains(x0, y0));
      CHECK(mapR.Contains(x1, y1));

      const float dist = std::hypot(x1 - x0, y1 - y0);
      CHECK_MESSAGE(dist >= 40.f, "Degenerate Dual Amp tether for (" << m << "," << s << "): " << dist);

      // Bezier control point matching VoLumSonicAtlasControl tether curve.
      const float ctrlX = (x0 + x1) * 0.5f;
      const float ctrlY = std::max(mapR.T + 14.f, (y0 + y1) * 0.5f - 26.f);
      CHECK(mapR.Contains(ctrlX, ctrlY));

      // Verify collision-free DUAL badge placement against all 15 jewels,
      // all 15 amp nameplates, and the safe plot boundaries.
      const auto badge = volum::build_b::ComputeDualBadgeRect(geom.atlas, m, s);
      CHECK_MESSAGE(RectInside(badge, safePlot), "DUAL badge out of safe plot for (" << m << "," << s << ")");
      for (int k = 0; k < volum::kAmpCount; ++k)
      {
        const auto& kj = geom.atlas.jewelRects[static_cast<size_t>(k)];
        const auto& kl = geom.atlas.labelRects[static_cast<size_t>(k)];
        if (!RectsDisjoint(badge, kj) || !RectsDisjoint(badge, kl))
          ++badgeOverlapCount;
      }
    }
  }
  CHECK(pairCount == volum::kAmpCount * (volum::kAmpCount - 1));
  CHECK(pairCount == 210);
  CHECK(badgeOverlapCount == 0);

  // Explicit regression check for peer-reported pair: THC Sunset (14) + Marshall 2204 (7) vs Ampete One (0).
  const auto sunsetJcmBadge = volum::build_b::ComputeDualBadgeRect(geom.atlas, 14, 7);
  CHECK(RectInside(sunsetJcmBadge, safePlot));
  CHECK(RectsDisjoint(sunsetJcmBadge, geom.atlas.labelRects[0]));
  CHECK(RectsDisjoint(sunsetJcmBadge, geom.atlas.jewelRects[0]));
}

TEST_CASE("Entry B 900x600 top-level architecture, header parity, right rail, and upper stage have zero overlap")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto chrome = volum::LayoutHeaderChrome(178.f, 900.f, 0.f);
  const auto g = ComputeBuildBGeometry(canvas, RackUnit::None);

  // Header controls align optically on chrome [inkT..inkB] and stay left of PLAY/BUILD toggle.
  CHECK(g.logo.R < g.pivot.L);
  CHECK(g.pivot.R < g.compareAB.L);
  CHECK(g.compareAB.R < g.presetBar.L);
  CHECK(g.presetBar.R <= chrome.toggleL - 6.f);
  CHECK(g.compareAB.W() >= 136.f);
  CHECK(g.presetBar.W() >= 240.f);
  CHECK(g.pivot.T == doctest::Approx(chrome.inkT));
  CHECK(g.pivot.B == doctest::Approx(chrome.inkB));
  CHECK(g.compareAB.T == doctest::Approx(chrome.inkT));
  CHECK(g.presetBar.T == doctest::Approx(chrome.inkT));

  // 3-segment Stage Switcher: [ ATLAS | RIG SHEET | VAULT ].
  CHECK(RectInside(g.pivotAtlas, g.pivot));
  CHECK(RectInside(g.pivotRigSheet, g.pivot));
  CHECK(RectInside(g.pivotVault, g.pivot));
  CHECK(RectsDisjoint(g.pivotAtlas, g.pivotRigSheet));
  CHECK(RectsDisjoint(g.pivotRigSheet, g.pivotVault));
  CHECK(g.pivotAtlas.W() >= 60.f);
  CHECK(g.pivotRigSheet.W() >= 80.f);
  CHECK(g.pivotVault.W() >= 65.f);

  // Top-level zones sit cleanly inside 900x600 without overlapping each other.
  CHECK(RectInside(g.headerPlate, canvas));
  CHECK(RectInside(g.atlas.stageBounds, canvas));
  CHECK(RectInside(g.rack.boardBounds, canvas));
  CHECK(RectInside(g.rack.consoleBounds, canvas));
  CHECK(RectInside(g.rightRail, canvas));
  CHECK(RectInside(g.footer, canvas));
  CHECK(RectInside(g.hint, canvas));

  CHECK(RectsDisjoint(g.headerPlate, g.atlas.stageBounds));
  CHECK(RectsDisjoint(g.atlas.stageBounds, g.rack.boardBounds));
  CHECK(RectsDisjoint(g.rack.boardBounds, g.rack.consoleBounds));
  CHECK(RectsDisjoint(g.rack.consoleBounds, g.footer));
  CHECK(RectsDisjoint(g.footer, g.hint));
  CHECK(RectsDisjoint(g.atlas.stageBounds, g.rightRail));
  CHECK(RectsDisjoint(g.rack.boardBounds, g.rightRail));
  CHECK(RectsDisjoint(g.rack.consoleBounds, g.rightRail));
  CHECK(RectsDisjoint(g.rightRail, g.footer));

  // Right Signal & Master Rail.
  CHECK(RectInside(g.signalCard, g.rightRail));
  CHECK(RectInside(g.masterFader, g.rightRail));
  CHECK(RectsDisjoint(g.signalCard, g.masterFader));
  CHECK(g.masterFader.W() >= volum::master_bay::kBuildBayW);
  CHECK(g.masterFader.H() >= 150.f);

  CHECK(RectInside(g.inLabel, g.signalCard));
  CHECK(RectInside(g.inMeter, g.signalCard));
  CHECK(RectInside(g.flowPre, g.signalCard));
  CHECK(RectInside(g.flowAmp, g.signalCard));
  CHECK(RectInside(g.flowPost, g.signalCard));
  CHECK(RectInside(g.holdPedalsBtn, g.signalCard));
  CHECK(RectsDisjoint(g.inLabel, g.inMeter));
  CHECK(RectsDisjoint(g.inMeter, g.flowPre));
  CHECK(RectsDisjoint(g.flowPre, g.flowAmp));
  CHECK(RectsDisjoint(g.flowAmp, g.flowPost));
  CHECK(RectsDisjoint(g.flowPost, g.holdPedalsBtn));

  // Master Fader internal parts (slot, mute button, unity cap) stay cleanly inside masterFader.
  const volum::master_bay::Rect bayRect{g.masterFader.L, g.masterFader.T, g.masterFader.R, g.masterFader.B};
  const auto parts = volum::master_bay::LayoutParts(bayRect, false);
  CHECK(parts.slot.L >= g.masterFader.L + 10.f);
  CHECK(parts.slot.R <= g.masterFader.R - 10.f);
  CHECK(parts.mute.B <= g.masterFader.B - 2.f);
  CHECK(parts.slot.B < parts.mute.T);

  // Upper Stage left Atlas + right Hero & Interactive Dossier.
  CHECK(RectInside(g.atlas.mapRect, g.atlas.stageBounds));
  CHECK(RectInside(g.atlas.heroRect, g.atlas.stageBounds));
  CHECK(RectInside(g.atlas.dualBlendRect, g.atlas.stageBounds));
  CHECK(RectInside(g.atlas.dossierRect, g.atlas.stageBounds));
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.heroRect));
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.dualBlendRect));
  CHECK(RectsDisjoint(g.atlas.mapRect, g.atlas.dossierRect));
  CHECK(RectsDisjoint(g.atlas.heroRect, g.atlas.dualBlendRect));
  CHECK(RectsDisjoint(g.atlas.dualBlendRect, g.atlas.dossierRect));

  CHECK(RectInside(g.atlas.dossierLaneToggle, g.atlas.dossierRect));
  CHECK(RectInside(g.atlas.dossierPinA, g.atlas.dossierRect));
  CHECK(RectInside(g.atlas.dossierPinB, g.atlas.dossierRect));
  CHECK(RectInside(g.atlas.dossierVaultBtn, g.atlas.dossierRect));
  CHECK(RectInside(g.atlas.dossierNewBtn, g.atlas.dossierRect));
  CHECK(RectsDisjoint(g.atlas.dossierPinA, g.atlas.dossierPinB));
  CHECK(RectsDisjoint(g.atlas.dossierPinB, g.atlas.dossierVaultBtn));
  CHECK(RectsDisjoint(g.atlas.dossierVaultBtn, g.atlas.dossierNewBtn));
  CHECK(RectsDisjoint(g.atlas.dossierLaneToggle, g.atlas.dossierNewBtn));
}

TEST_CASE("Entry B Stationary 9-Module Signal Board never jumps across all 9 focus states")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto base = ComputeBuildBGeometry(canvas, RackUnit::None).rack;

  // Verify strict left-to-right signal-chain geometry:
  //   PITCH -> COMP -> NAM 1 -> NAM 2 -> AMP -> CHORUS -> DELAY -> REVERB -> TREM
  CHECK(base.unitRects[0].R < base.unitRects[1].L);
  CHECK(base.unitRects[1].R < base.unitRects[2].L);
  CHECK(base.unitRects[2].R < base.unitRects[3].L);
  CHECK(base.unitRects[3].R < base.ampTileRect.L);
  CHECK(base.ampTileRect.R < base.unitRects[4].L);
  CHECK(base.unitRects[4].R < base.unitRects[5].L);
  CHECK(base.unitRects[5].R < base.unitRects[6].L);
  CHECK(base.unitRects[6].R < base.unitRects[7].L);

  CHECK(RectInside(base.ampTileRect, base.boardBounds));
  CHECK(RectInside(base.preLockBtn, base.preRail));
  CHECK(RectInside(base.preStoreBtn, base.preRail));
  CHECK(RectsDisjoint(base.preStoreBtn, base.preLockBtn));
  CHECK(RectInside(base.postLockBtn, base.postRail));
  CHECK(RectInside(base.postStoreBtn, base.postRail));
  CHECK(RectsDisjoint(base.postStoreBtn, base.postLockBtn));

  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto u = base.unitRects[static_cast<size_t>(i)];
    const auto byp = base.bypassRects[static_cast<size_t>(i)];
    const auto nm = base.nameRects[static_cast<size_t>(i)];
    const auto chip = base.modeChipRects[static_cast<size_t>(i)];
    const auto fad = base.faderRects[static_cast<size_t>(i)];
    CHECK(RectInside(u, base.boardBounds));
    CHECK(RectInside(byp, u));
    CHECK(RectInside(nm, u));
    CHECK(RectInside(chip, u));
    CHECK(RectInside(fad, u));
    CHECK(RectsDisjoint(byp, nm));
    CHECK(RectsDisjoint(byp, chip));
    CHECK(RectsDisjoint(nm, chip));
    CHECK(RectsDisjoint(chip, fad));
    CHECK(byp.W() >= 18.f);
    CHECK(byp.H() >= 14.f);
    CHECK(chip.W() >= 70.f);
    CHECK(chip.H() >= 16.f);
    CHECK(fad.W() >= 70.f);
    CHECK(fad.H() >= 16.f);
  }

  // Every Signal Board coordinate MUST be bitwise identical regardless of which
  // unit (None / Pitch..Tremolo) is focused in the Sculpt Console below.
  for (int f = 0; f < kRackUnitCount; ++f)
  {
    const auto cur = ComputeBuildBGeometry(canvas, static_cast<RackUnit>(f)).rack;
    CHECK(cur.expandedUnit == static_cast<RackUnit>(f));
    CHECK(RectsExactEqual(base.boardBounds, cur.boardBounds));
    CHECK(RectsExactEqual(base.consoleBounds, cur.consoleBounds));
    CHECK(RectsExactEqual(base.ampTileRect, cur.ampTileRect));
    CHECK(RectsExactEqual(base.preLockBtn, cur.preLockBtn));
    CHECK(RectsExactEqual(base.preStoreBtn, cur.preStoreBtn));
    CHECK(RectsExactEqual(base.postLockBtn, cur.postLockBtn));
    CHECK(RectsExactEqual(base.postStoreBtn, cur.postStoreBtn));
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      CHECK(RectsExactEqual(base.unitRects[static_cast<size_t>(i)], cur.unitRects[static_cast<size_t>(i)]));
      CHECK(RectsExactEqual(base.bypassRects[static_cast<size_t>(i)], cur.bypassRects[static_cast<size_t>(i)]));
      CHECK(RectsExactEqual(base.nameRects[static_cast<size_t>(i)], cur.nameRects[static_cast<size_t>(i)]));
      CHECK(RectsExactEqual(base.modeChipRects[static_cast<size_t>(i)], cur.modeChipRects[static_cast<size_t>(i)]));
      CHECK(RectsExactEqual(base.faderRects[static_cast<size_t>(i)], cur.faderRects[static_cast<size_t>(i)]));
    }
  }
}

TEST_CASE("Entry B Studio Sculpt Console: AMP strip and all 8 effect drawers have zero overlap")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto g = ComputeBuildBGeometry(canvas, RackUnit::None);
  const auto& con = g.rack.consoleBounds;

  // AMP Sculpt Console (left bay: CH + Speaker Row + NG/EQ; right bay: 6 horizontal knobs).
  CHECK(RectInside(g.ampLeftBay, con));
  CHECK(RectInside(g.ampKnobBay, con));
  CHECK(RectsDisjoint(g.ampLeftBay, g.ampKnobBay));
  CHECK(RectInside(g.chLabel, g.ampLeftBay));
  CHECK(RectInside(g.chStepper, g.ampLeftBay));
  CHECK(RectInside(g.speakerRow, g.ampLeftBay));
  CHECK(RectInside(g.ampNoiseGateSwitch, g.ampLeftBay));
  CHECK(RectInside(g.ampNoiseGateLabel, g.ampLeftBay));
  CHECK(RectInside(g.ampEqSwitch, g.ampLeftBay));
  CHECK(RectInside(g.ampEqLabel, g.ampLeftBay));
  CHECK(RectsDisjoint(g.chLabel, g.chStepper));
  CHECK(RectsDisjoint(g.chStepper, g.speakerRow));
  CHECK(RectsDisjoint(g.speakerRow, g.ampNoiseGateSwitch));
  CHECK(RectsDisjoint(g.speakerRow, g.ampEqSwitch));
  CHECK(RectsDisjoint(g.ampNoiseGateSwitch, g.ampNoiseGateLabel));
  CHECK(RectsDisjoint(g.ampNoiseGateLabel, g.ampEqSwitch));
  CHECK(RectsDisjoint(g.ampEqSwitch, g.ampEqLabel));
  CHECK(g.ampNoiseGateSwitch.H() >= 34.f);
  CHECK(g.ampEqSwitch.H() >= 34.f);
  CHECK(g.speakerRow.W() >= 320.f);

  for (int i = 0; i < 6; ++i)
  {
    const auto lbl = g.ampKnobLabels[static_cast<size_t>(i)];
    const auto knb = g.ampKnobRects[static_cast<size_t>(i)];
    const auto val = g.ampKnobValues[static_cast<size_t>(i)];
    CHECK(RectInside(lbl, g.ampKnobBay));
    CHECK(RectInside(knb, g.ampKnobBay));
    CHECK(RectInside(val, g.ampKnobBay));
    CHECK(RectsDisjoint(lbl, knb));
    CHECK(RectsDisjoint(knb, val));
    if (i > 0)
    {
      CHECK(g.ampKnobRects[static_cast<size_t>(i - 1)].R < knb.L);
      CHECK(RectsDisjoint(g.ampKnobLabels[static_cast<size_t>(i - 1)], lbl));
      CHECK(RectsDisjoint(g.ampKnobValues[static_cast<size_t>(i - 1)], val));
    }
  }

  // Effect Sculpt Console left identity bay & right knob deck.
  const auto& r = g.rack;
  CHECK(RectInside(r.fxIdentityBay, con));
  CHECK(RectInside(r.fxKnobDeck, con));
  CHECK(RectsDisjoint(r.fxIdentityBay, r.fxKnobDeck));
  CHECK(RectInside(r.fxMotifRect, r.fxIdentityBay));
  CHECK(RectInside(r.fxTitleRect, r.fxIdentityBay));
  CHECK(RectInside(r.fxPowerBtn, r.fxIdentityBay));
  CHECK(RectInside(r.fxModeArea, r.fxIdentityBay));
  CHECK(RectsDisjoint(r.fxMotifRect, r.fxTitleRect));
  CHECK(RectsDisjoint(r.fxMotifRect, r.fxPowerBtn));
  CHECK(RectsDisjoint(r.fxTitleRect, r.fxPowerBtn));
  CHECK(RectsDisjoint(r.fxMotifRect, r.fxModeArea));
  CHECK(RectsDisjoint(r.fxPowerBtn, r.fxModeArea));

  // Verify every effect's console mode pills AND every real drawer configuration.
  struct DrawerSpec
  {
    RackUnit unit;
    int knobs;
    bool hasSub;
    const char* name;
  };
  const std::vector<DrawerSpec> specs = {
    {RackUnit::Pitch, 3, true, "Pitch Transpose"},
    {RackUnit::Pitch, 4, true, "Pitch Octaver"},
    {RackUnit::Comp, 4, false, "Comp"},
    {RackUnit::Nam1, 6, false, "NAM 1"},
    {RackUnit::Nam2, 6, false, "NAM 2"},
    {RackUnit::Chorus, 5, false, "Chorus"},
    {RackUnit::Delay, 5, true, "Delay Digital/Analog/Reverse"},
    {RackUnit::Reverb, 4, false, "Reverb Hall/Plate"},
    {RackUnit::Reverb, 5, true, "Reverb Oktaverb"},
    {RackUnit::Tremolo, 4, true, "Tremolo Optical/Bias"},
    {RackUnit::Tremolo, 5, true, "Tremolo Harmonic"},
  };

  for (int uIdx = 0; uIdx < kRackUnitCount; ++uIdx)
  {
    const auto u = static_cast<RackUnit>(uIdx);
    const int modes = RackUnitModeCount(u);
    for (int m = 0; m < modes; ++m)
    {
      const Rect pill = r.ConsoleModePillRect(u, m);
      CHECK(RectInside(pill, r.fxModeArea));
      CHECK(pill.W() >= 46.f);
      CHECK(std::string(RackUnitModeShortLabel(u, m)).size() >= 3);
      CHECK(std::string(RackUnitModeFullLabel(u, m)).size() >= 4);
      if (m > 0)
        CHECK(RectsDisjoint(r.ConsoleModePillRect(u, m - 1), pill));
    }
  }

  for (const auto& sp : specs)
  {
    const auto s = ComputeDrawerSlots(r.fxKnobDeck, sp.knobs, sp.hasSub);
    CHECK(s.knobCount == sp.knobs);
    for (int k = 0; k < sp.knobs; ++k)
    {
      CHECK_MESSAGE(RectInside(s.labelRects[static_cast<size_t>(k)], r.fxKnobDeck), sp.name << " lbl " << k);
      CHECK_MESSAGE(RectInside(s.knobRects[static_cast<size_t>(k)], r.fxKnobDeck), sp.name << " knob " << k);
      CHECK_MESSAGE(RectInside(s.valueRects[static_cast<size_t>(k)], r.fxKnobDeck), sp.name << " val " << k);
      CHECK(RectsDisjoint(s.labelRects[static_cast<size_t>(k)], s.knobRects[static_cast<size_t>(k)]));
      CHECK(RectsDisjoint(s.knobRects[static_cast<size_t>(k)], s.valueRects[static_cast<size_t>(k)]));
      if (k > 0)
      {
        CHECK(RectsDisjoint(s.knobRects[static_cast<size_t>(k - 1)], s.knobRects[static_cast<size_t>(k)]));
        CHECK(RectsDisjoint(s.valueRects[static_cast<size_t>(k - 1)], s.valueRects[static_cast<size_t>(k)]));
      }
    }
    if (sp.hasSub)
    {
      CHECK(RectInside(s.subPillRect, r.fxKnobDeck));
      CHECK(RectInside(s.subToggleLeftSwitch, r.fxKnobDeck));
      CHECK(RectInside(s.subToggleLeftLabel, r.fxKnobDeck));
      CHECK(RectInside(s.subToggleRightSwitch, r.fxKnobDeck));
      CHECK(RectInside(s.subToggleRightLabel, r.fxKnobDeck));
      CHECK(RectInside(s.subToggleSingleSwitch, r.fxKnobDeck));
      CHECK(RectInside(s.subToggleSingleLabel, r.fxKnobDeck));
      CHECK(RectsDisjoint(s.valueRects[0], s.subPillRect));
      CHECK(RectsDisjoint(s.valueRects[0], s.subToggleLeftSwitch));
      CHECK(RectsDisjoint(s.subToggleLeftSwitch, s.subToggleLeftLabel));
      CHECK(RectsDisjoint(s.subToggleLeftLabel, s.subToggleRightSwitch));
      CHECK(RectsDisjoint(s.subToggleRightSwitch, s.subToggleRightLabel));
      CHECK(RectsDisjoint(s.subToggleSingleSwitch, s.subToggleSingleLabel));
    }
  }
}

TEST_CASE("Entry B Full Rig Sheet lays out all 8 effects, mode pills, and 48 parameter cells cleanly")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto a = ComputeBuildBGeometry(canvas).atlas;

  CHECK(RectInside(a.sheetHeader, a.stageBounds));
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto u = static_cast<RackUnit>(i);
    const auto& sc = a.sheetCards[static_cast<size_t>(i)];
    CHECK(RectInside(sc.card, a.stageBounds));
    CHECK(RectsDisjoint(a.sheetHeader, sc.card));
    CHECK(RectInside(sc.header, sc.card));
    CHECK(RectInside(sc.bypass, sc.header));
    CHECK(RectInside(sc.title, sc.header));
    CHECK(RectInside(sc.modeArea, sc.header));
    CHECK(RectsDisjoint(sc.bypass, sc.title));
    CHECK(RectsDisjoint(sc.title, sc.modeArea));

    const int modes = RackUnitModeCount(u);
    for (int m = 0; m < modes; ++m)
    {
      const Rect pill = sc.ModePill(u, m);
      CHECK(RectInside(pill, sc.modeArea));
      if (m > 0)
        CHECK(RectsDisjoint(sc.ModePill(u, m - 1), pill));
    }

    for (int p = 0; p < 6; ++p)
    {
      const Rect cell = sc.paramCells[static_cast<size_t>(p)];
      CHECK(RectInside(cell, sc.card));
      CHECK(RectsDisjoint(sc.header, cell));
      CHECK(cell.W() >= 84.f);
      CHECK(cell.H() >= 26.f);
      for (int q = p + 1; q < 6; ++q)
        CHECK(RectsDisjoint(cell, sc.paramCells[static_cast<size_t>(q)]));
    }

    for (int j = i + 1; j < kRackUnitCount; ++j)
      CHECK(RectsDisjoint(sc.card, a.sheetCards[static_cast<size_t>(j)].card));
  }

  // Row 0 = PRE (0..3), Row 1 = POST (4..7).
  for (int col = 0; col < 4; ++col)
    CHECK(a.sheetCards[static_cast<size_t>(col)].card.B < a.sheetCards[static_cast<size_t>(col + 4)].card.T);
}

TEST_CASE("Entry B Custom Amp Vault 2-column grid handles 0, 1, 14, and 50 custom amps cleanly")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto a = ComputeBuildBGeometry(canvas).atlas;

  CHECK(RectInside(a.vaultHeader, a.mapRect));
  CHECK(RectInside(a.vaultAddBtn, a.vaultHeader));
  CHECK(RectInside(a.vaultList, a.mapRect));
  CHECK(RectsDisjoint(a.vaultHeader, a.vaultList));

  const int visibleRows = static_cast<int>(std::floor(a.vaultList.H() / AtlasGeometry::kVaultRowH));
  const int visibleCards = visibleRows * AtlasGeometry::kVaultCols;
  CHECK(visibleCards >= 12); // spacious 2-column gallery (vs Round 3's cramped 7-row tray)

  for (int count : {0, 1, 12, 14, 50})
  {
    const int totalRows = (count + AtlasGeometry::kVaultCols - 1) / AtlasGeometry::kVaultCols;
    const float contentH = static_cast<float>(totalRows) * AtlasGeometry::kVaultRowH;
    const float maxScroll = std::max(0.f, contentH - a.vaultList.H());
    if (count <= visibleCards)
      CHECK(maxScroll == doctest::Approx(0.f));
    else
      CHECK(maxScroll > 0.f);

    const float listW = a.vaultList.W() - (maxScroll > 0.f ? 10.f : 0.f);
    const float colGap = 6.f;
    const float colW = (listW - colGap) * 0.5f;
    CHECK(colW >= 220.f);

    for (float scroll : {0.f, maxScroll * 0.5f, maxScroll})
    {
      for (int i = 0; i < count; ++i)
      {
        const int row = i / AtlasGeometry::kVaultCols;
        const int col = i % AtlasGeometry::kVaultCols;
        const float cx = a.vaultList.L + static_cast<float>(col) * (colW + colGap);
        const float cy = a.vaultList.T + static_cast<float>(row) * AtlasGeometry::kVaultRowH - scroll;
        const Rect card{cx, cy, cx + colW, cy + AtlasGeometry::kVaultRowH - 3.f};
        const Rect thumb{card.L + 4.f, card.MH() - 12.f, card.L + 28.f, card.MH() + 12.f};
        const Rect pen{card.R - 44.f, card.T + 4.f, card.R - 25.f, card.B - 4.f};
        const Rect bin{card.R - 23.f, card.T + 4.f, card.R - 4.f, card.B - 4.f};
        const Rect nameRect{thumb.R + 6.f, card.T + 2.f, pen.L - 4.f, card.B - 2.f};
        CHECK(RectInside(thumb, card));
        CHECK(RectInside(nameRect, card));
        CHECK(RectInside(pen, card));
        CHECK(RectInside(bin, card));
        CHECK(RectsDisjoint(thumb, nameRect));
        CHECK(RectsDisjoint(nameRect, pen));
        CHECK(RectsDisjoint(pen, bin));
        CHECK(nameRect.W() >= 140.f);
        CHECK(pen.W() >= 18.f);
        CHECK(bin.W() >= 18.f);
      }
    }
  }
}

TEST_CASE("Entry B typography audit enforces >= 10.0 pt font size across all Round 4 UI controls")
{
  const std::vector<const char*> files = {"VoLumBuildBChrome.h", "VoLumLiveRackControl.h", "VoLumSonicAtlasControl.h"};

  int totalChecked = 0;
  for (const char* name : files)
  {
    const std::string src = ReadBuildBSource(name);
    const auto sizes = ExtractFontSizes(src);
    CHECK_MESSAGE(!sizes.empty(), "Expected font declarations in " << name);
    for (const auto& entry : sizes)
    {
      const int line = entry.first;
      const float sz = entry.second;
      ++totalChecked;
      CHECK_MESSAGE(sz >= volum::build_b::kMinFontPt, name << ":" << line << " has font size " << sz << " pt (< "
                                                           << volum::build_b::kMinFontPt << " pt)");
    }
  }
  CHECK(totalChecked >= 40);
}

TEST_CASE("Entry B CompareHistory full state machine: neutral start, strict A/B, pins, unpin, Factory<->Custom, delete")
{
  using namespace volum::build_b;
  CompareHistory h;

  // Fresh startup: no ghost unvisited amp.
  h.OnAmpInitialized(AmpRef::Factory(14)); // THC Sunset
  CHECK_FALSE(h.CanCompare(AmpRef::Factory(14)));
  CHECK(h.ToggleTarget(AmpRef::Factory(14)) == AmpRef::Factory(14));

  // Strict sequence: Sunset -> SLO -> A/B (Sunset) -> JVM -> A/B MUST return Sunset.
  h.OnAmpSelected(AmpRef::Factory(13)); // SLO100
  CHECK(h.CanCompare(AmpRef::Factory(13)));
  CHECK(h.ToggleTarget(AmpRef::Factory(13)) == AmpRef::Factory(14));

  h.OnAmpSelected(AmpRef::Factory(14)); // A/B jumps back to Sunset
  CHECK(h.ToggleTarget(AmpRef::Factory(14)) == AmpRef::Factory(13));

  h.OnAmpSelected(AmpRef::Factory(9)); // JVM
  CHECK(h.ToggleTarget(AmpRef::Factory(9)) == AmpRef::Factory(14));

  // Seamless Factory <-> Custom A/B without pins.
  h.OnAmpSelected(AmpRef::Custom("amp_77"));
  CHECK(h.ToggleTarget(AmpRef::Custom("amp_77")) == AmpRef::Factory(9));
  h.OnAmpSelected(AmpRef::Factory(9));
  CHECK(h.ToggleTarget(AmpRef::Factory(9)) == AmpRef::Custom("amp_77"));

  // Single pin A compares against current live amp when different.
  h.PinSlot(true, AmpRef::Factory(3)); // Pin A = Diezel Herbert
  CHECK(h.IsPinnedA(AmpRef::Factory(3)));
  CHECK(h.ToggleTarget(AmpRef::Factory(9)) == AmpRef::Factory(3));
  h.OnAmpSelected(AmpRef::Factory(3)); // switches from Factory(9) -> Factory(3), setting previous = Factory(9)
  CHECK(h.ToggleTarget(AmpRef::Factory(3)) == AmpRef::Factory(9)); // falls back to recent when already on Pin A

  // Duplicate pin prevention: pinning Sunset to B, then Sunset to A clears B (never A == B).
  h.PinSlot(false, AmpRef::Factory(14));
  CHECK(h.IsPinnedB(AmpRef::Factory(14)));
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
  CHECK(h.ToggleTarget(AmpRef::Factory(3)) == AmpRef::Factory(9));

  // Deleting a pinned or historical custom amp clears dangling references cleanly.
  h.PinSlot(false, AmpRef::Custom("amp_99"));
  h.OnAmpSelected(AmpRef::Custom("amp_99"));
  h.OnAmpSelected(AmpRef::Factory(0));
  CHECK(h.hasPinB);
  h.OnCustomDeleted("amp_99");
  CHECK_FALSE(h.hasPinB);
  CHECK_FALSE(h.hasPrevious);
}

TEST_CASE("Entry B preset bar and long names truncate safely while protecting (unsaved)")
{
  auto measure = [](const char* s) { return static_cast<float>(std::string(s ? s : "").size()) * 6.f; };
  const char* suffix = "  (unsaved)";
  const float maxW = 160.f;
  const float availBase = std::max(0.f, maxW - measure(suffix));
  const std::string longName = "Very Long Custom Preset Name That Never Stops Going On Forever";
  const std::string result = volum::textfit::Fit(longName.c_str(), availBase, measure) + suffix;
  CHECK(result.size() >= std::string(suffix).size());
  CHECK(result.rfind(suffix) == result.size() - std::string(suffix).size());
  CHECK(measure(result.c_str()) <= maxW + 6.f);

  // Also test long custom amp, IR, and pedal names fit cleanly into Vault / Chip widths.
  const std::string longCustom = "My_Ultra_Boutique_High_Gain_Custom_Capture_Rev_42_Studio_Master";
  const std::string fittedVault = volum::textfit::Fit(longCustom.c_str(), 140.f, measure);
  const std::string fittedChip = volum::textfit::Fit(longCustom.c_str(), 72.f, measure);
  CHECK(measure(fittedVault.c_str()) <= 140.f + 0.1f);
  CHECK(measure(fittedChip.c_str()) <= 72.f + 0.1f);
  CHECK(fittedVault.size() < longCustom.size());
  CHECK(fittedChip.size() < fittedVault.size());

  const std::string barSrc = ReadBuildBSource("VoLumPresetBar.h");
  CHECK(barSrc.find("kUnsavedSuffix") != std::string::npos);
  CHECK(barSrc.find("availBaseW") != std::string::npos);
}

TEST_CASE("Entry B TileFaderDragState: click-focus, drag, fine-drag, and double-click never leave dangling drag")
{
  using namespace volum::build_b;
  TileFaderDragState st;
  CHECK_FALSE(st.Active());

  // 1. Short click without drag focuses the unit and closes its host edit cleanly.
  auto aDown = st.OnFaderDown(RackUnit::Delay, 420.f);
  CHECK(st.Active());
  CHECK(aDown.beginEdit);
  CHECK(aDown.begunUnit == RackUnit::Delay);
  CHECK_FALSE(aDown.endEdit);

  auto aUp = st.OnMouseUp();
  CHECK_FALSE(st.Active());
  CHECK(aUp.endEdit);
  CHECK(aUp.endedUnit == RackUnit::Delay);
  CHECK(aUp.focusUnit);
  CHECK(aUp.focusTarget == RackUnit::Delay);

  // 2. Normal drag and Shift fine-drag emit scaled deltas and do NOT steal focus on release.
  aDown = st.OnFaderDown(RackUnit::Chorus, 360.f);
  CHECK(aDown.beginEdit);
  auto aSmall = st.OnFaderDrag(361.f, false); // below 2.5px deadzone
  CHECK_FALSE(aSmall.applyDelta);
  auto aDrag = st.OnFaderDrag(371.f, false); // +10px -> +0.08 norm
  CHECK(aDrag.applyDelta);
  CHECK(aDrag.deltaUnit == RackUnit::Chorus);
  CHECK(aDrag.deltaNorm == doctest::Approx(10.f * 0.008f));
  auto aFine = st.OnFaderDrag(381.f, true); // +10px fine -> +0.02 norm
  CHECK(aFine.applyDelta);
  CHECK(aFine.deltaNorm == doctest::Approx(10.f * 0.002f));
  aUp = st.OnMouseUp();
  CHECK_FALSE(st.Active());
  CHECK(aUp.endEdit);
  CHECK_FALSE(aUp.focusUnit);

  // 3. Regression test (Round 4 peer bug): double-clicking Delay tile fader resets the
  //    value, closes the pending host edit immediately, and leaves !Active() so the very
  //    next click (e.g. AMP CORE or another tile) succeeds on the FIRST click.
  int openHostEdits = 0;
  auto applyCount = [&](const TileFaderDragState::Actions& a) {
    if (a.endEdit)
      --openHostEdits;
    if (a.beginEdit)
      ++openHostEdits;
  };

  // First click of double-click opens drag + host edit.
  applyCount(st.OnFaderDown(RackUnit::Delay, 500.f));
  CHECK(openHostEdits == 1);
  CHECK(st.Active());
  // IGraphics sends OnMouseDblClick (and releases capture without sending OnMouseUp).
  const auto aDbl = st.OnFaderDblClick(RackUnit::Delay);
  applyCount(aDbl);
  CHECK(aDbl.endEdit);
  CHECK(aDbl.endedUnit == RackUnit::Delay);
  CHECK(aDbl.resetUnit);
  CHECK(aDbl.resetTarget == RackUnit::Delay);
  CHECK_FALSE(aDbl.beginEdit);
  CHECK_FALSE(st.Active());
  CHECK_FALSE(st.hostEditOpen);
  CHECK(openHostEdits == 0);

  // Subsequent OnMouseUp (if host/OS delivers a stray release) is a harmless no-op.
  const auto aStrayUp = st.OnMouseUp();
  CHECK_FALSE(aStrayUp.endEdit);
  CHECK_FALSE(aStrayUp.focusUnit);
  CHECK(openHostEdits == 0);

  // Immediate next click on another unit works cleanly on the very first click.
  applyCount(st.OnFaderDown(RackUnit::Comp, 120.f));
  CHECK(openHostEdits == 1);
  CHECK(st.unit == RackUnit::Comp);
  const auto aCompUp = st.OnMouseUp();
  applyCount(aCompUp);
  CHECK(aCompUp.focusUnit);
  CHECK(aCompUp.focusTarget == RackUnit::Comp);
  CHECK(openHostEdits == 0);
  CHECK_FALSE(st.Active());

  // Standalone double-click without an active drag still resets cleanly without underflowing edits.
  const auto aCleanDbl = st.OnFaderDblClick(RackUnit::Reverb);
  CHECK_FALSE(aCleanDbl.endEdit);
  CHECK(aCleanDbl.resetUnit);
  CHECK(aCleanDbl.resetTarget == RackUnit::Reverb);
  CHECK_FALSE(st.Active());
}

TEST_CASE("Entry B Rig Sheet direct-edit hit-testing and SheetParamDragState across all 38+ parameter cells")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto g = ComputeBuildBGeometry(canvas, RackUnit::None);

  // Typical Rig Sheet cell counts (4 + 4 + 6 + 6 + 5 + 6 + 6 + 6 = 43 cells in max modes;
  // default non-max modes have 38 cells).
  const std::array<int, kRackUnitCount> maxCounts = {4, 4, 6, 6, 5, 6, 6, 6};
  int totalHits = 0;
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto u = static_cast<RackUnit>(i);
    const auto& sc = g.atlas.sheetCards[static_cast<size_t>(i)];
    // Card header is NOT a parameter cell.
    CHECK_FALSE(HitTestRigSheetCell(g.atlas, sc.header.MW(), sc.header.MH(), maxCounts).hit);

    for (int p = 0; p < 6; ++p)
    {
      const Rect& cell = sc.paramCells[static_cast<size_t>(p)];
      const auto hit = HitTestRigSheetCell(g.atlas, cell.MW(), cell.MH(), maxCounts);
      if (p < maxCounts[static_cast<size_t>(i)])
      {
        ++totalHits;
        CHECK(hit.hit);
        CHECK(hit.unit == u);
        CHECK(hit.cellIdx == p);
      }
      else
      {
        CHECK_FALSE(hit.hit);
      }
    }
  }
  CHECK(totalHits == 43);

  // Behavioral drag, Shift fine-drag, vertical drag, click-focus, and double-click reset state machine.
  SheetParamDragState sd;
  CHECK_FALSE(sd.Active());

  // Click without drag -> balanced Begin/End + focus card unit.
  auto d = sd.OnCellDown(RackUnit::Delay, 0, 42, 88.f, 100.f, 200.f);
  CHECK(sd.Active());
  CHECK(d.beginEdit);
  CHECK(d.begunParam == 42);
  auto u = sd.OnMouseUp();
  CHECK_FALSE(sd.Active());
  CHECK(u.endEdit);
  CHECK(u.endedParam == 42);
  CHECK(u.focusUnit);
  CHECK(u.focusTarget == RackUnit::Delay);

  // Horizontal drag (+dx), Shift fine scaling (0.22x), and zero vertical wobble bleed.
  d = sd.OnCellDown(RackUnit::Comp, 2, 17, 100.f, 200.f, 150.f);
  CHECK(d.beginEdit);
  auto m0 = sd.OnCellDrag(201.f, 150.f, false); // inside 2px deadzone
  CHECK_FALSE(m0.applyDelta);
  auto mRight = sd.OnCellDrag(211.f, 150.f, false); // +10px right -> +0.10 norm (locks Horizontal)
  CHECK(mRight.applyDelta);
  CHECK(mRight.deltaParam == 17);
  CHECK(mRight.deltaNorm == doctest::Approx(0.10f));
  auto mFine = sd.OnCellDrag(221.f, 155.f, true); // +10px right with vertical drift +5px, fine -> +0.022 norm
  CHECK(mFine.applyDelta);
  CHECK(mFine.deltaNorm == doctest::Approx(0.022f));
  u = sd.OnMouseUp();
  CHECK_FALSE(sd.Active());
  CHECK(u.endEdit);
  CHECK_FALSE(u.focusUnit);

  // Diagonal down-and-right drag NEVER cancels (dx and dy do not subtract).
  {
    d = sd.OnCellDown(RackUnit::Delay, 0, 42, 100.f, 100.f, 200.f);
    CHECK(d.beginEdit);
    // Exact 45-degree down-right drag: (+30, +30) must increase by +0.30, never ~0.
    auto mDiag = sd.OnCellDrag(130.f, 230.f, false);
    CHECK(mDiag.applyDelta);
    CHECK(mDiag.deltaNorm == doctest::Approx(0.30f));
    // Multi-step jittery down-right drag alternating (2,1) and (1,2) stays monotonically positive.
    float accum = mDiag.deltaNorm;
    float cx = 130.f;
    float cy = 230.f;
    for (int step = 0; step < 10; ++step)
    {
      cx += (step % 2 == 0) ? 2.f : 1.f;
      cy += (step % 2 == 0) ? 1.f : 2.f;
      const auto ms = sd.OnCellDrag(cx, cy, false);
      CHECK(ms.applyDelta);
      CHECK(ms.deltaNorm > 0.f);
      accum += ms.deltaNorm;
    }
    CHECK(accum == doctest::Approx(0.45f));
    u = sd.OnMouseUp();
    CHECK(u.endEdit);
  }

  // Slightly steeper down-right diagonal (+20, +25) also increases cleanly instead of reversing.
  {
    d = sd.OnCellDown(RackUnit::Delay, 1, 43, 100.f, 100.f, 200.f);
    auto mSloppy = sd.OnCellDrag(120.f, 225.f, false);
    CHECK(mSloppy.applyDelta);
    CHECK(mSloppy.deltaNorm == doctest::Approx(0.20f));
    (void)sd.OnMouseUp();
  }

  // Pure vertical up drag (knob-style instinct) still increases smoothly.
  {
    d = sd.OnCellDown(RackUnit::Comp, 1, 18, 100.f, 200.f, 150.f);
    auto mUp = sd.OnCellDrag(200.f, 130.f, false); // 20px straight up -> +0.20 norm
    CHECK(mUp.applyDelta);
    CHECK(mUp.deltaNorm == doctest::Approx(0.20f));
    auto mDown = sd.OnCellDrag(200.f, 140.f, false); // 10px down -> -0.10 norm
    CHECK(mDown.applyDelta);
    CHECK(mDown.deltaNorm == doctest::Approx(-0.10f));
    (void)sd.OnMouseUp();
  }

  // Double-click cancels any open drag, closes host edit, resets parameter, and leaves !Active().
  d = sd.OnCellDown(RackUnit::Reverb, 1, 55, 88.f, 300.f, 220.f);
  CHECK(d.beginEdit);
  auto dbl = sd.OnCellDblClick(RackUnit::Reverb, 1, 55);
  CHECK(dbl.endEdit);
  CHECK(dbl.endedParam == 55);
  CHECK(dbl.resetCell);
  CHECK(dbl.resetUnit == RackUnit::Reverb);
  CHECK(dbl.resetCellIdx == 1);
  CHECK(dbl.resetParam == 55);
  CHECK_FALSE(sd.Active());
  CHECK_FALSE(sd.hostEditOpen);
}

TEST_CASE("Entry B DualCompareHistory tracks MAIN and SUPPORT A/B & pins independently")
{
  using namespace volum::build_b;
  DualCompareHistory dh;

  // Initialize MAIN on THC Sunset (14), switch to SLO100 (13).
  dh.OnMainInitialized(AmpRef::Factory(14));
  CHECK_FALSE(dh.CanCompare(false, AmpRef::Factory(14)));
  dh.OnMainSelected(AmpRef::Factory(13));
  CHECK(dh.CanCompare(false, AmpRef::Factory(13)));
  CHECK(dh.ToggleTarget(false, AmpRef::Factory(13)) == AmpRef::Factory(14));

  // Enable Dual Amp SUPPORT on Marshall 2204 (7), then switch SUPPORT to Diezel (3).
  dh.OnSupportInitialized(AmpRef::Factory(7));
  CHECK_FALSE(dh.CanCompare(true, AmpRef::Factory(7)));
  dh.OnSupportSelected(AmpRef::Factory(3));
  CHECK(dh.CanCompare(true, AmpRef::Factory(3)));

  // Pressing A/B while SUPPORT is focused swaps SUPPORT (3 -> 7) and NEVER disturbs MAIN!
  const AmpRef nextSup = dh.ToggleTarget(true, AmpRef::Factory(3));
  CHECK(nextSup == AmpRef::Factory(7));
  dh.OnSupportSelected(nextSup);
  CHECK(dh.ToggleTarget(true, AmpRef::Factory(7)) == AmpRef::Factory(3));
  CHECK(dh.ToggleTarget(false, AmpRef::Factory(13)) == AmpRef::Factory(14));

  // Pinning A/B on SUPPORT is isolated from MAIN pins.
  dh.PinSlot(true, true, AmpRef::Factory(7));
  dh.PinSlot(true, false, AmpRef::Custom("sup_custom_1"));
  CHECK(dh.AnyPinned(true));
  CHECK_FALSE(dh.AnyPinned(false));
  CHECK(dh.IsPinnedA(true, AmpRef::Factory(7)));
  CHECK(dh.IsPinnedB(true, AmpRef::Custom("sup_custom_1")));
  CHECK(dh.ToggleTarget(true, AmpRef::Factory(7)) == AmpRef::Custom("sup_custom_1"));
  CHECK(dh.ToggleTarget(false, AmpRef::Factory(13)) == AmpRef::Factory(14));

  // Deleting a custom amp clears dangling references in BOTH MAIN and SUPPORT.
  dh.PinSlot(false, true, AmpRef::Custom("sup_custom_1"));
  CHECK(dh.IsPinnedA(false, AmpRef::Custom("sup_custom_1")));
  dh.OnCustomDeleted("sup_custom_1");
  CHECK_FALSE(dh.IsPinnedA(false, AmpRef::Custom("sup_custom_1")));
  CHECK_FALSE(dh.IsPinnedB(true, AmpRef::Custom("sup_custom_1")));

  // Clearing SUPPORT resets SUPPORT history without touching MAIN.
  dh.OnSupportCleared();
  CHECK_FALSE(dh.AnyPinned(true));
  CHECK_FALSE(dh.CanCompare(true, AmpRef::Factory(7)));
  CHECK(dh.ToggleTarget(false, AmpRef::Factory(13)) == AmpRef::Factory(14));
}

TEST_CASE("Entry B COMP FET label, Sounding Effects counter, and SpeakerShortLabel parity")
{
  using namespace volum::build_b;

  // COMP tile badge matches 1176 FET Studio Compressor console (never OPTICAL).
  CHECK(std::string(RackUnitCompBadgeLabel()) == "FET");
  CHECK(std::string(RackUnitCompBadgeLabel()) != "OPTICAL");

  // Honest PRE/POST Signal Rail count excludes armed-empty NAM capture slots.
  std::array<bool, kRackUnitCount> active = {true, true, true, true, true, false, true, false};
  std::array<bool, kRackUnitCount> loaded = {false, false, false, true, false, false, false, false};
  int preCount = -1;
  int postCount = -1;
  CountSoundingEffects(active, loaded, preCount, postCount);
  // Pre: Pitch (on), Comp (on), NAM1 (on, NOT loaded -> excluded), NAM2 (on, loaded -> included) = 3.
  // Post: Chorus (on), Delay (off), Reverb (on), Tremolo (off) = 2.
  CHECK(preCount == 3);
  CHECK(postCount == 2);

  // Both NAM slots armed-empty -> excluded.
  loaded[static_cast<size_t>(RackUnit::Nam2)] = false;
  CountSoundingEffects(active, loaded, preCount, postCount);
  CHECK(preCount == 2);
  CHECK(postCount == 2);

  // Speaker short labels stay aligned with VoLumAmpeteCatalog speaker order.
  CHECK(std::string(SpeakerShortLabel(0)) == "No Cab");
  CHECK(std::string(SpeakerShortLabel(1)) == "G12");
  CHECK(std::string(SpeakerShortLabel(2)) == "G65");
  CHECK(std::string(SpeakerShortLabel(3)) == "V30");
  CHECK(std::string(SpeakerShortLabel(-1)) == "No Cab");
  CHECK(std::string(SpeakerShortLabel(99)) == "No Cab");
  CHECK(std::string(volum::kSpeakerPrefixes[0]) == "AMP");
  CHECK(std::string(volum::kSpeakerPrefixes[1]) == "G12");
  CHECK(std::string(volum::kSpeakerPrefixes[2]) == "G65");
  CHECK(std::string(volum::kSpeakerPrefixes[3]) == "V30");
}

TEST_CASE("Entry B layer-cache rescale and control split architectural guards")
{
  const std::string chrome = ReadBuildBSource("VoLumBuildBChrome.h");
  const std::string rack = ReadBuildBSource("VoLumLiveRackControl.h");
  const std::string atlas = ReadBuildBSource("VoLumSonicAtlasControl.h");

  // All heavy custom controls cache static NanoVG layers and invalidate on rescale.
  CHECK(chrome.find("StartLayer(") != std::string::npos);
  CHECK(chrome.find("OnRescale()") != std::string::npos);
  CHECK(rack.find("class VoLumSculptConsoleControl") != std::string::npos);
  CHECK(rack.find("StartLayer(") != std::string::npos);
  CHECK(rack.find("OnRescale()") != std::string::npos);
  CHECK(rack.find("RackUnitCompBadgeLabel()") != std::string::npos);
  CHECK(atlas.find("StartLayer(") != std::string::npos);
  CHECK(atlas.find("OnRescale()") != std::string::npos);
  CHECK(atlas.find("ComputeDualBadgeRect(") != std::string::npos);
}

TEST_CASE("Entry B hit-test accuracy across Stage Switcher, 15 Atlas jewels, Signal Board, Rig Sheet, and Dossier")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto g = ComputeBuildBGeometry(canvas, RackUnit::Delay);

  // 1. Header Stage Switcher: each segment center hits ONLY itself.
  const std::array<Rect, 3> pivots = {g.pivotAtlas, g.pivotRigSheet, g.pivotVault};
  for (size_t i = 0; i < pivots.size(); ++i)
  {
    const float x = pivots[i].MW();
    const float y = pivots[i].MH();
    for (size_t j = 0; j < pivots.size(); ++j)
      CHECK(pivots[j].Contains(x, y) == (i == j));
  }

  // 2. All 15 Atlas jewels: center of jewel i hits ONLY jewel i.
  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const float x = g.atlas.jewelRects[static_cast<size_t>(i)].MW();
    const float y = g.atlas.jewelRects[static_cast<size_t>(i)].MH();
    for (int j = 0; j < volum::kAmpCount; ++j)
      CHECK(g.atlas.jewelRects[static_cast<size_t>(j)].Contains(x, y) == (i == j));
  }

  // 3. Stationary Signal Board: bypass, modeChip, fader, and AMP bridge hit unambiguously.
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto idx = static_cast<size_t>(i);
    const std::array<Rect, 3> subs = {g.rack.bypassRects[idx], g.rack.modeChipRects[idx], g.rack.faderRects[idx]};
    for (size_t s = 0; s < subs.size(); ++s)
    {
      const float x = subs[s].MW();
      const float y = subs[s].MH();
      CHECK(g.rack.unitRects[idx].Contains(x, y));
      CHECK_FALSE(g.rack.ampTileRect.Contains(x, y));
      for (size_t t = 0; t < subs.size(); ++t)
        CHECK(subs[t].Contains(x, y) == (s == t));
      for (int j = 0; j < kRackUnitCount; ++j)
        if (j != i)
          CHECK_FALSE(g.rack.unitRects[static_cast<size_t>(j)].Contains(x, y));
    }
  }
  {
    const float ax = g.rack.ampTileRect.MW();
    const float ay = g.rack.ampTileRect.MH();
    CHECK(g.rack.ampTileRect.Contains(ax, ay));
    for (int i = 0; i < kRackUnitCount; ++i)
      CHECK_FALSE(g.rack.unitRects[static_cast<size_t>(i)].Contains(ax, ay));
  }

  // 4. Dossier buttons: Pin A, Pin B, Vault, + NEW, and Dual lane toggle never collide.
  const std::array<Rect, 5> dBtns = {g.atlas.dossierPinA, g.atlas.dossierPinB, g.atlas.dossierVaultBtn,
                                     g.atlas.dossierNewBtn, g.atlas.dossierLaneToggle};
  for (size_t i = 0; i < dBtns.size(); ++i)
  {
    const float x = dBtns[i].MW();
    const float y = dBtns[i].MH();
    for (size_t j = 0; j < dBtns.size(); ++j)
      CHECK(dBtns[j].Contains(x, y) == (i == j));
  }

  // 5. Full Rig Sheet: all 8 card bypasses & mode pills hit unambiguously.
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto u = static_cast<RackUnit>(i);
    const auto& sc = g.atlas.sheetCards[static_cast<size_t>(i)];
    CHECK(sc.card.Contains(sc.bypass.MW(), sc.bypass.MH()));
    const int modes = RackUnitModeCount(u);
    for (int m = 0; m < modes; ++m)
    {
      const Rect p = sc.ModePill(u, m);
      for (int k = 0; k < modes; ++k)
        CHECK(sc.ModePill(u, k).Contains(p.MW(), p.MH()) == (m == k));
    }
  }
}

TEST_CASE("Entry B StageMode, RackUnit partitioning, and DSP mode count metadata are exact")
{
  using namespace volum::build_b;
  CHECK(IsValidStageMode(StageMode::Atlas));
  CHECK(IsValidStageMode(StageMode::RigSheet));
  CHECK(IsValidStageMode(StageMode::Vault));
  CHECK_FALSE(IsValidStageMode(StageMode::Count));
  CHECK_FALSE(IsValidStageMode(static_cast<StageMode>(-1)));

  CHECK_FALSE(IsValidRackUnit(RackUnit::None));
  CHECK(std::string(RackUnitName(RackUnit::None)).empty());

  int preCount = 0;
  int postCount = 0;
  int captureCount = 0;
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto u = static_cast<RackUnit>(i);
    CHECK(IsValidRackUnit(u));
    CHECK(std::string(RackUnitName(u)).size() >= 4);
    CHECK(IsPreUnit(u) != IsPostUnit(u));
    if (IsPreUnit(u))
      ++preCount;
    if (IsPostUnit(u))
      ++postCount;
    if (RackUnitHasCapturePicker(u))
      ++captureCount;
  }
  CHECK(preCount == 4);
  CHECK(postCount == 4);
  CHECK(captureCount == 2);

  CHECK(RackUnitModeCount(RackUnit::Pitch) == 2);
  CHECK(RackUnitModeCount(RackUnit::Comp) == 0);
  CHECK(RackUnitModeCount(RackUnit::Nam1) == 0);
  CHECK(RackUnitModeCount(RackUnit::Nam2) == 0);
  CHECK(RackUnitModeCount(RackUnit::Chorus) == 4);
  CHECK(RackUnitModeCount(RackUnit::Delay) == 3);
  CHECK(RackUnitModeCount(RackUnit::Reverb) == 3);
  CHECK(RackUnitModeCount(RackUnit::Tremolo) == 3);
}

TEST_CASE("Entry B keyboard navigation and exact-entry wiring stay intact across Round 4 sections")
{
  const std::string kb = ReadBuildBSource("VoLumKeyboard.inc.cpp");
  const std::string buildLayout = ReadBuildBSource("VoLumLayoutBuild.inc.cpp");

  CHECK(kb.find("key.VK == '1'") != std::string::npos);
  CHECK(kb.find("key.VK == '2'") != std::string::npos);
  CHECK(kb.find("key.VK == '3'") != std::string::npos);
  CHECK(kb.find("mVolumExpandedRackFx = volum::build_b::RackUnit::Comp;") != std::string::npos);
  CHECK(kb.find("mVolumExpandedRackFx = volum::build_b::RackUnit::None;") != std::string::npos);
  CHECK(kb.find("_VolumHandleSaveShortcut()") != std::string::npos);
  CHECK(kb.find("_CycleVoLumKeyboardSpeaker") != std::string::npos);
  CHECK(kb.find("_CycleVoLumKeyboardTarget") != std::string::npos);
  CHECK(kb.find("_PromptVoLumKnobExactEntry") != std::string::npos);
  CHECK(kb.find("exact->StartEntry()") != std::string::npos);
  CHECK(buildLayout.find("_VolumSelectFactoryAmpForFocusedLane(newPos)") != std::string::npos);
}

TEST_CASE("Entry B Master Fader Bay preserves drag taper, 0 dB unity detent, and visible stereo meters")
{
  using namespace volum::build_b;
  const Rect canvas{0.f, 0.f, 900.f, 600.f};
  const auto g = ComputeBuildBGeometry(canvas, RackUnit::None);
  const volum::master_bay::Rect bay{g.masterFader.L, g.masterFader.T, g.masterFader.R, g.masterFader.B};
  const auto parts = volum::master_bay::LayoutParts(bay, false);

  // Full +6 .. 0 .. -40 dB (OFF) drag range maps accurately.
  CHECK(volum::master_bay::YToMasterDb(parts, parts.travelT) == doctest::Approx(6.0));
  const float unityY = parts.travelT + 0.22f * (parts.travelB - parts.travelT);
  CHECK(volum::master_bay::YToMasterDb(parts, unityY) == doctest::Approx(0.0));
  CHECK(volum::master_bay::YToMasterDb(parts, parts.travelB) == doctest::Approx(-40.0));

  // Uncovered stereo meter channel below unity cap and above OFF cap stays generous.
  const auto unityCap = volum::master_bay::CapRectForDb(parts, 0.0);
  const auto offCap = volum::master_bay::CapRectForDb(parts, -40.0);
  CHECK(parts.slot.B - unityCap.B >= 55.f);
  CHECK(offCap.T - parts.slot.T >= 65.f);
  CHECK(parts.mute.W() >= 56.f);
  CHECK(parts.mute.H() >= 14.f);
}

TEST_CASE("Entry B QuantizeSteppedNormalized quantizes Pitch SEMI edits on tile fader & Rig Sheet")
{
  using namespace volum::build_b;
  constexpr double kMinSt = -12.0;
  constexpr double kMaxSt = 7.0;
  constexpr double kRangeSt = kMaxSt - kMinSt; // 19.0

  auto normToSt = [&](double norm) { return kMinSt + norm * kRangeSt; };
  auto stToNorm = [&](double st) { return (st - kMinSt) / kRangeSt; };

  // 1. Every integer semitone -12..+7 produces exact integer QuantizeSteppedValue and matching normalized wire value.
  for (int st = -12; st <= 7; ++st)
  {
    const double rawN = stToNorm(static_cast<double>(st));
    CHECK(QuantizeSteppedValue(rawN, kMinSt, kMaxSt, 1.0) == static_cast<double>(st));
    const double qNorm = QuantizeSteppedNormalized(rawN, kMinSt, kMaxSt, 1.0);
    CHECK(normToSt(qNorm) == doctest::Approx(static_cast<double>(st)).epsilon(1e-12));
  }

  // 2. Exact peer-review regressions: fractional 1.368 st -> 1.0 exact; 1.965517 st -> 2.0 exact.
  CHECK(QuantizeSteppedValue(stToNorm(1.368), kMinSt, kMaxSt, 1.0) == 1.0);
  CHECK(QuantizeSteppedValue(stToNorm(1.965517), kMinSt, kMaxSt, 1.0) == 2.0);
  CHECK(QuantizeSteppedValue(stToNorm(-0.4), kMinSt, kMaxSt, 1.0) == 0.0);
  CHECK(QuantizeSteppedValue(stToNorm(-0.6), kMinSt, kMaxSt, 1.0) == -1.0);
  CHECK(QuantizeSteppedValue(-0.2, kMinSt, kMaxSt, 1.0) == -12.0);
  CHECK(QuantizeSteppedValue(1.3, kMinSt, kMaxSt, 1.0) == 7.0);
  CHECK(normToSt(QuantizeSteppedNormalized(stToNorm(1.368), kMinSt, kMaxSt, 1.0))
        == doctest::Approx(1.0).epsilon(1e-12));
  CHECK(normToSt(QuantizeSteppedNormalized(stToNorm(1.965517), kMinSt, kMaxSt, 1.0))
        == doctest::Approx(2.0).epsilon(1e-12));

  // 3. Simulated tile micro-fader drag from 0 st across +11 px (38 -> 49):
  //    smooth accumulator advances continuously, outgoing persisted value is exact integer +1.0.
  {
    TileFaderDragState td;
    double accumNorm = stToNorm(0.0);
    double persistedSt = 0.0;
    (void)td.OnFaderDown(RackUnit::Pitch, 38.f);
    for (float x = 39.f; x <= 49.f; x += 1.f)
    {
      const auto a = td.OnFaderDrag(x, false);
      if (a.applyDelta)
      {
        accumNorm = std::clamp(accumNorm + static_cast<double>(a.deltaNorm), 0.0, 1.0);
        persistedSt = QuantizeSteppedValue(accumNorm, kMinSt, kMaxSt, 1.0);
        // Every single intermediate emitted value must be an exact whole semitone!
        CHECK(persistedSt == std::round(persistedSt));
      }
    }
    (void)td.OnMouseUp();
    CHECK(persistedSt == 1.0);
  }

  // 4. Simulated Rig Sheet SEMI cell drag (including diagonal down-right) stays exact integer.
  {
    SheetParamDragState sd;
    double accumNorm = stToNorm(0.0);
    double persistedSt = 0.0;
    (void)sd.OnCellDown(RackUnit::Pitch, 0, 108, 87.f, 40.f, 100.f);
    for (int step = 1; step <= 9; ++step)
    {
      const auto a = sd.OnCellDrag(40.f + static_cast<float>(step), 100.f + static_cast<float>(step), false);
      if (a.applyDelta)
      {
        accumNorm = std::clamp(accumNorm + static_cast<double>(a.deltaNorm), 0.0, 1.0);
        persistedSt = QuantizeSteppedValue(accumNorm, kMinSt, kMaxSt, 1.0);
        CHECK(persistedSt == std::round(persistedSt));
      }
    }
    (void)sd.OnMouseUp();
    CHECK(persistedSt == 2.0);
  }
}

TEST_CASE("Entry B Dual Amp remembered-partner toggle focuses SUPPORT and preserves per-MAIN A/B")
{
  using namespace volum::build_b;

  // 1. Fresh amp with no remembered partner: Dual ON arms Atlas SUPPORT target without focusing empty cab lane.
  const auto emptyOn = DecideDualToggleFocus(/*nextDualActive=*/true, /*hasSupportAmp=*/false);
  CHECK_FALSE(emptyOn.focusSupport);
  CHECK(emptyOn.atlasPickingSupport);
  CHECK(emptyOn.closeRigSheet);
  CHECK(emptyOn.AtlasClickTargetsSupport());

  // 2. Remembered partner (e.g. Brunetti XL 2 remembering Bad Cat): Dual ON focuses SUPPORT immediately
  //    so the next Atlas click (Lichtlaerm) replaces SUPPORT while keeping MAIN and Dual Amp ON!
  const auto rememberedOn = DecideDualToggleFocus(/*nextDualActive=*/true, /*hasSupportAmp=*/true);
  CHECK(rememberedOn.focusSupport);
  CHECK_FALSE(rememberedOn.atlasPickingSupport);
  CHECK(rememberedOn.closeRigSheet);
  CHECK(rememberedOn.AtlasClickTargetsSupport());

  // 3. Turning Dual OFF always returns focus cleanly to MAIN.
  const auto dualOff = DecideDualToggleFocus(/*nextDualActive=*/false, /*hasSupportAmp=*/true);
  CHECK_FALSE(dualOff.focusSupport);
  CHECK_FALSE(dualOff.atlasPickingSupport);
  CHECK_FALSE(dualOff.AtlasClickTargetsSupport());

  // 4. Full behavioral sequence: Brunetti (2) w/ remembered Bad Cat (1) -> Dual ON -> pick Lichtlaerm (6)
  //    -> SUPPORT A/B swaps Lichtlaerm <-> Bad Cat -> MAIN A/B away to THC Sunset (14) and back to Brunetti (2)
  //    preserves Brunetti's SUPPORT compare history & pins intact!
  const AmpRef thc = AmpRef::Factory(14);
  const AmpRef brunetti = AmpRef::Factory(2);
  const AmpRef badCat = AmpRef::Factory(1);
  const AmpRef lichtlaerm = AmpRef::Factory(6);

  DualCompareHistory dh;
  dh.OnMainInitialized(thc);
  dh.RestoreOrInitSupportForMain(false, AmpRef::Factory(0));

  // Select Brunetti (remembered partner Bad Cat).
  dh.OnMainSelected(brunetti);
  dh.RestoreOrInitSupportForMain(true, badCat);
  CHECK(dh.ToggleTarget(false, brunetti) == thc);
  CHECK_FALSE(dh.CanCompare(true, badCat));

  // Turn Dual ON -> Atlas click Lichtlaerm routes to SUPPORT (because rememberedOn.AtlasClickTargetsSupport() is true).
  REQUIRE(rememberedOn.AtlasClickTargetsSupport());
  dh.OnSupportSelected(lichtlaerm);
  CHECK(dh.CanCompare(true, lichtlaerm));
  CHECK(dh.ToggleTarget(true, lichtlaerm) == badCat);
  // Pin SUPPORT A = Lichtlaerm, B = Bad Cat.
  dh.PinSlot(true, true, lichtlaerm);
  dh.PinSlot(true, false, badCat);

  // Switch MAIN via A/B to THC Sunset (no support partner), then switch MAIN right back to Brunetti!
  // Simulate _VolumRestoreFromSettings triggering _VolumSyncBuildBControls (RestoreOrInitSupportForMain)
  // BEFORE _VolumInitSupportCompareFromLiveState calls RestoreOrInitSupportForMain a second time:
  // both calls must be idempotent and preserve Brunetti's SUPPORT history & pins.
  dh.OnMainSelected(thc);
  CHECK_FALSE(dh.support.hasCurrent); // outgoing SUPPORT never bleeds into incoming MAIN
  dh.RestoreOrInitSupportForMain(false, AmpRef::Factory(0));
  CHECK_FALSE(dh.CanCompare(true, badCat));

  dh.OnMainSelected(brunetti);
  CHECK_FALSE(dh.support.hasCurrent);
  dh.RestoreOrInitSupportForMain(true, lichtlaerm); // mimics _VolumSyncBuildBControls during restore
  dh.RestoreOrInitSupportForMain(true, lichtlaerm); // mimics _VolumInitSupportCompareFromLiveState
  CHECK(dh.CanCompare(true, lichtlaerm));
  CHECK(dh.IsPinnedA(true, lichtlaerm));
  CHECK(dh.IsPinnedB(true, badCat));
  CHECK(dh.ToggleTarget(true, lichtlaerm) == badCat);

  // Also test unpinned previous-history preservation across MAIN A/B round-trip!
  dh.PinSlot(true, true, lichtlaerm); // unpin A
  dh.PinSlot(true, false, badCat); // unpin B
  CHECK_FALSE(dh.AnyPinned(true));
  CHECK(dh.ToggleTarget(true, lichtlaerm) == badCat);
  dh.OnMainSelected(thc);
  dh.RestoreOrInitSupportForMain(false, AmpRef::Factory(0));
  dh.OnMainSelected(brunetti);
  dh.RestoreOrInitSupportForMain(true, lichtlaerm);
  dh.RestoreOrInitSupportForMain(true, lichtlaerm);
  CHECK(dh.CanCompare(true, lichtlaerm));
  CHECK(dh.ToggleTarget(true, lichtlaerm) == badCat);

  // Deleting a custom amp purges cached per-MAIN support histories too.
  const AmpRef customSup = AmpRef::Custom("custom_sup_99");
  dh.PinSlot(true, false, customSup);
  dh.OnMainSelected(thc);
  dh.RestoreOrInitSupportForMain(false, AmpRef::Factory(0));
  dh.OnCustomDeleted("custom_sup_99");
  dh.OnMainSelected(brunetti);
  dh.RestoreOrInitSupportForMain(true, lichtlaerm);
  CHECK_FALSE(dh.IsPinnedB(true, customSup));
}
