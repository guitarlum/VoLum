#pragma once

// VoLumBuildBLayout.h -- Pure geometry, hit-testing, and A/B compare state for
// Entry B Round 4 (The Sonic Atlas & Studio Board) on VoLum's 900x600 canvas.
//
// Zero iPlug2 dependency so unit tests validate every pixel rectangle,
// non-overlap invariant, stationary signal board geometry, sculpt console
// slots, rig sheet matrix, custom vault grid, and A/B compare transitions.

#include "VoLumAmpeteCatalog.h"
#include "VoLumHeaderChrome.h"
#include "VoLumSonicAtlasCatalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>

namespace volum::build_b
{

struct Rect
{
  float L = 0.f;
  float T = 0.f;
  float R = 0.f;
  float B = 0.f;

  float W() const { return R - L; }
  float H() const { return B - T; }
  float MW() const { return (L + R) * 0.5f; }
  float MH() const { return (T + B) * 0.5f; }
  bool Empty() const { return W() <= 0.f || H() <= 0.f; }

  bool Contains(float x, float y) const { return !Empty() && x >= L && x <= R && y >= T && y <= B; }

  bool Overlaps(const Rect& o, float margin = 0.f) const
  {
    if (Empty() || o.Empty())
      return false;
    return (L < o.R + margin) && (R + margin > o.L) && (T < o.B + margin) && (B + margin > o.T);
  }

  Rect Inset(float dx, float dy) const { return {L + dx, T + dy, R - dx, B - dy}; }

  template <typename TargetRect>
  TargetRect As() const
  {
    return TargetRect(L, T, R, B);
  }
};

template <typename SourceRect>
inline Rect FromRect(const SourceRect& r)
{
  return {r.L, r.T, r.R, r.B};
}

enum class StageMode : int
{
  Atlas = 0, // Default: Always-live 2D Sonic Atlas + Live Hero & Dossier
  RigSheet = 1, // 1-click full 8-effect 38-parameter studio patch sheet
  Vault = 2, // Spacious 2-column 50-custom-amp browser + Live Hero & Dossier
  Count = 3
};

inline constexpr bool IsValidStageMode(StageMode m)
{
  const int v = static_cast<int>(m);
  return v >= 0 && v < static_cast<int>(StageMode::Count);
}

enum class RackUnit : int
{
  None = -1, // Sculpt Console focused on AMP
  Pitch = 0,
  Comp = 1,
  Nam1 = 2,
  Nam2 = 3,
  Chorus = 4,
  Delay = 5,
  Reverb = 6,
  Tremolo = 7,
  Count = 8
};

inline constexpr int kRackUnitCount = static_cast<int>(RackUnit::Count);

inline constexpr bool IsValidRackUnit(RackUnit u)
{
  const int i = static_cast<int>(u);
  return i >= 0 && i < kRackUnitCount;
}

inline constexpr bool IsPreUnit(RackUnit u)
{
  const int i = static_cast<int>(u);
  return i >= 0 && i < 4;
}

inline constexpr bool IsPostUnit(RackUnit u)
{
  const int i = static_cast<int>(u);
  return i >= 4 && i < 8;
}

inline constexpr const char* RackUnitName(RackUnit u)
{
  switch (u)
  {
    case RackUnit::Pitch: return "PITCH";
    case RackUnit::Comp: return "COMP";
    case RackUnit::Nam1: return "NAM 1";
    case RackUnit::Nam2: return "NAM 2";
    case RackUnit::Chorus: return "CHORUS";
    case RackUnit::Delay: return "DELAY";
    case RackUnit::Reverb: return "REVERB";
    case RackUnit::Tremolo: return "TREM";
    default: return "";
  }
}

inline constexpr int RackUnitModeCount(RackUnit u)
{
  switch (u)
  {
    case RackUnit::Pitch: return 2;
    case RackUnit::Chorus: return 4;
    case RackUnit::Delay: return 3;
    case RackUnit::Reverb: return 3;
    case RackUnit::Tremolo: return 3;
    default: return 0;
  }
}

inline constexpr const char* RackUnitModeShortLabel(RackUnit u, int modeIdx)
{
  switch (u)
  {
    case RackUnit::Pitch: return modeIdx == 0 ? "TRANS" : "OCT";
    case RackUnit::Chorus:
      switch (modeIdx)
      {
        case 0: return "CLS";
        case 1: return "WRP";
        case 2: return "CLR";
        default: return "ENS";
      }
    case RackUnit::Delay:
      switch (modeIdx)
      {
        case 0: return "DIG";
        case 1: return "ANA";
        default: return "REV";
      }
    case RackUnit::Reverb:
      switch (modeIdx)
      {
        case 0: return "HALL";
        case 1: return "PLATE";
        default: return "OKTA";
      }
    case RackUnit::Tremolo:
      switch (modeIdx)
      {
        case 0: return "OPT";
        case 1: return "BIAS";
        default: return "HARM";
      }
    default: return "";
  }
}

inline constexpr const char* RackUnitModeFullLabel(RackUnit u, int modeIdx)
{
  switch (u)
  {
    case RackUnit::Pitch: return modeIdx == 0 ? "Transpose" : "Octave";
    case RackUnit::Chorus:
      switch (modeIdx)
      {
        case 0: return "Classic";
        case 1: return "Warp";
        case 2: return "Clear";
        default: return "Ensemble";
      }
    case RackUnit::Delay:
      switch (modeIdx)
      {
        case 0: return "Digital";
        case 1: return "Analog";
        default: return "Reverse";
      }
    case RackUnit::Reverb:
      switch (modeIdx)
      {
        case 0: return "Hall";
        case 1: return "Plate";
        default: return "Oktaverb";
      }
    case RackUnit::Tremolo:
      switch (modeIdx)
      {
        case 0: return "Optical";
        case 1: return "Bias";
        default: return "Harmonic";
      }
    default: return "";
  }
}

inline constexpr bool RackUnitHasCapturePicker(RackUnit u)
{
  return u == RackUnit::Nam1 || u == RackUnit::Nam2;
}

inline constexpr const char* RackUnitCompBadgeLabel()
{
  return "FET";
}

inline constexpr const char* SpeakerShortLabel(int speakerIdx)
{
  constexpr const char* kSpkShort[4] = {"No Cab", "G12", "G65", "V30"};
  return kSpkShort[(speakerIdx >= 0 && speakerIdx < 4) ? speakerIdx : 0];
}

inline void CountSoundingEffects(const std::array<bool, kRackUnitCount>& active,
                                 const std::array<bool, kRackUnitCount>& captureLoaded, int& outPre, int& outPost)
{
  outPre = 0;
  for (int i = 0; i < 4; ++i)
  {
    const auto ru = static_cast<RackUnit>(i);
    const bool sounding = RackUnitHasCapturePicker(ru)
                            ? (active[static_cast<size_t>(i)] && captureLoaded[static_cast<size_t>(i)])
                            : active[static_cast<size_t>(i)];
    if (sounding)
      ++outPre;
  }
  outPost = 0;
  for (int i = 4; i < 8; ++i)
    if (active[static_cast<size_t>(i)])
      ++outPost;
}

// ===========================================================================
// Global BUILD layout constants (900x600 logical canvas)
// ===========================================================================
inline constexpr float kCanvasW = 900.f;
inline constexpr float kCanvasH = 600.f;
inline constexpr float kMarginX = 8.f;
inline constexpr float kWorkspaceTop = 52.f;
inline constexpr float kWorkspaceBot = 558.f; // 42px left for 24px footer + 16px keyboard hint + 2px top gap
inline constexpr float kFooterH = 24.f;
inline constexpr float kHintH = 16.f;

inline constexpr float kRightRailW = 92.f;
inline constexpr float kColGap = 6.f;

// Upper Stage (y = 52..320, 268px tall)
inline constexpr float kUpperStageH = 268.f;
inline constexpr float kStageGap = 5.f;
inline constexpr float kAtlasMapW = 508.f;
inline constexpr float kHeroCardW = 272.f; // 508 + 6 + 272 = 786

// Middle Stationary 9-Module Hardware Signal Board (y = 325..409, 84px tall)
inline constexpr float kSignalBoardH = 84.f;
inline constexpr float kSignalBoardRailH = 17.f;

// Lower Stationary Studio Sculpt Console (y = 414..558, 144px tall)
inline constexpr float kSculptConsoleH = 144.f;

// Minimum readable font size invariant across all Entry B controls.
inline constexpr float kMinFontPt = 10.f;

// ===========================================================================
// Sculpt Console Effect Knob Slots (right bay of stationary Sculpt Console)
// ===========================================================================
struct DrawerSlots
{
  int knobCount = 0;
  float knobDiam = 54.f;
  std::array<Rect, 6> labelRects{};
  std::array<Rect, 6> knobRects{};
  std::array<Rect, 6> valueRects{};
  Rect subPillRect{};
  Rect subToggleLeftSwitch{};
  Rect subToggleLeftLabel{};
  Rect subToggleRightSwitch{};
  Rect subToggleRightLabel{};
  Rect subToggleSingleSwitch{};
  Rect subToggleSingleLabel{};
};

inline DrawerSlots ComputeDrawerSlots(const Rect& deck, int knobCount, bool hasSubRow)
{
  DrawerSlots s;
  s.knobCount = std::clamp(knobCount, 1, 6);
  const float innerL = deck.L + 10.f;
  const float innerR = deck.R - 10.f;
  const float innerW = std::max(60.f, innerR - innerL);

  const float labelH = 15.f;
  const float valueH = 15.f;
  const float knobDiam = hasSubRow ? 50.f : ((s.knobCount >= 6) ? 52.f : 56.f);
  s.knobDiam = knobDiam;

  const float colW = std::min(88.f, innerW / static_cast<float>(s.knobCount));
  const float rowW = colW * static_cast<float>(s.knobCount);
  const float rowL = deck.MW() - rowW * 0.5f;

  const float stackH = labelH + knobDiam + 2.f + valueH;
  const float subH = 34.f;
  const float subGap = 6.f;
  const float totalH = hasSubRow ? (stackH + subGap + subH) : stackH;
  const float topY = deck.MH() - totalH * 0.5f;

  const float labelTop = topY;
  const float knobTop = labelTop + labelH;
  const float valueTop = knobTop + knobDiam + 2.f;

  for (int i = 0; i < s.knobCount; ++i)
  {
    const float cx = rowL + (static_cast<float>(i) + 0.5f) * colW;
    const float halfLbl = std::min(43.f, colW * 0.5f);
    s.labelRects[static_cast<size_t>(i)] = {cx - halfLbl, labelTop, cx + halfLbl, labelTop + labelH};
    s.knobRects[static_cast<size_t>(i)] = {cx - knobDiam * 0.5f, knobTop, cx + knobDiam * 0.5f, knobTop + knobDiam};
    s.valueRects[static_cast<size_t>(i)] = {cx - 34.f, valueTop, cx + 34.f, valueTop + valueH};
  }

  const float subTop = std::min(deck.B - subH - 2.f, valueTop + valueH + subGap);
  const float pillH = 24.f;
  const float pillTop = subTop + (subH - pillH) * 0.5f;
  const float pillW = std::min(248.f, innerW - 24.f);
  s.subPillRect = {deck.MW() - pillW * 0.5f, pillTop, deck.MW() + pillW * 0.5f, pillTop + pillH};

  const float swW = 60.f;
  const float lblW = 94.f;
  const float pairW = swW + 4.f + lblW;
  const float pairGap = 24.f;
  const float leftStart = deck.MW() - pairW - pairGap * 0.5f;
  const float rightStart = deck.MW() + pairGap * 0.5f;
  s.subToggleLeftSwitch = {leftStart, subTop, leftStart + swW, subTop + subH};
  s.subToggleLeftLabel = {leftStart + swW + 4.f, subTop, leftStart + pairW, subTop + subH};
  s.subToggleRightSwitch = {rightStart, subTop, rightStart + swW, subTop + subH};
  s.subToggleRightLabel = {rightStart + swW + 4.f, subTop, rightStart + pairW, subTop + subH};

  const float singleStart = deck.MW() - pairW * 0.5f;
  s.subToggleSingleSwitch = {singleStart, subTop, singleStart + swW, subTop + subH};
  s.subToggleSingleLabel = {singleStart + swW + 4.f, subTop, singleStart + pairW, subTop + subH};

  return s;
}

// ===========================================================================
// Stationary 9-Module Signal Board + Sculpt Console Effect Header Geometry
// Every unit rect is 100% INVARIANT across all focused/expanded selections!
// ===========================================================================
struct RackGeometry
{
  Rect bounds{}; // Spans Signal Board (y=325..409) + Sculpt Console (y=414..558)
  Rect boardBounds{}; // y=325..409
  Rect preRail{};
  Rect preLockBtn{};
  Rect preStoreBtn{};
  Rect ampRail{};
  Rect postRail{};
  Rect postLockBtn{};
  Rect postStoreBtn{};

  // 8 Stationary Effect Tiles (4 PRE left of AMP, 4 POST right of AMP)
  std::array<Rect, kRackUnitCount> unitRects{};
  std::array<Rect, kRackUnitCount> bypassRects{};
  std::array<Rect, kRackUnitCount> nameRects{};
  std::array<Rect, kRackUnitCount> modeChipRects{}; // Direct mode cycle OR NAM capture chip on tile
  std::array<Rect, kRackUnitCount> faderRects{}; // Directly draggable signature-param micro-fader

  // Stationary Center AMP Core Bridge Tile
  Rect ampTileRect{};

  // Stationary Lower Studio Sculpt Console (y=414..558)
  Rect consoleBounds{};
  Rect fxIdentityBay{}; // Left 228px of console when an effect is focused
  Rect fxMotifRect{};
  Rect fxTitleRect{};
  Rect fxPowerBtn{};
  Rect fxModeArea{};
  Rect fxKnobDeck{}; // Right 546px of console when an effect is focused

  RackUnit expandedUnit = RackUnit::None; // Currently focused effect (None = AMP)

  // Mode pills inside the Sculpt Console left identity bay (for the focused effect)
  Rect ConsoleModePillRect(RackUnit u, int modeIdx) const
  {
    const int count = RackUnitModeCount(u);
    if (count <= 0 || modeIdx < 0 || modeIdx >= count)
      return {};
    const float gap = 4.f;
    const float totalW = fxModeArea.W();
    const float pillW = (totalW - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
    const float left = fxModeArea.L + static_cast<float>(modeIdx) * (pillW + gap);
    return {left, fxModeArea.T, left + pillW, fxModeArea.B};
  }

  // Capture picker button inside the Sculpt Console left identity bay (for NAM 1 / NAM 2)
  Rect ConsoleCaptureBtnRect() const { return fxModeArea; }
};

inline RackGeometry ComputeRackGeometry(const Rect& boardRect, const Rect& consoleRect, RackUnit focused)
{
  RackGeometry g;
  g.bounds = {boardRect.L, boardRect.T, boardRect.R, consoleRect.B};
  g.boardBounds = boardRect;
  g.consoleBounds = consoleRect;
  g.expandedUnit = IsValidRackUnit(focused) ? focused : RackUnit::None;

  // 9 stationary cards across 786px:
  //   PRE 4 tiles: 4 * 82 + 3 * 3 = 337px  (L .. L+337)
  //   Gap + arrow: 8px
  //   AMP center tile: 96px                (L+345 .. L+441)
  //   Gap + arrow: 8px
  //   POST 4 tiles: 4 * 82 + 3 * 3 = 337px (L+449 .. L+786)
  // Total: 337 + 8 + 96 + 8 + 337 = 786px EXACT!
  const float tileW = 82.f;
  const float tileGap = 3.f;
  const float preGroupW = 4.f * tileW + 3.f * tileGap; // 337
  const float ampGap = 8.f;
  const float ampW = std::max(84.f, boardRect.W() - 2.f * preGroupW - 2.f * ampGap); // 96 on 786

  const float preL = boardRect.L;
  const float preR = preL + preGroupW;
  const float ampL = preR + ampGap;
  const float ampR = ampL + ampW;
  const float postL = ampR + ampGap;
  const float postR = boardRect.R;

  const float railT = boardRect.T;
  const float railB = railT + kSignalBoardRailH;
  g.preRail = {preL, railT, preR, railB};
  g.preLockBtn = {preR - 68.f, railT, preR, railB};
  g.preStoreBtn = {g.preLockBtn.L - 62.f, railT, g.preLockBtn.L - 4.f, railB};

  g.ampRail = {ampL, railT, ampR, railB};

  g.postRail = {postL, railT, postR, railB};
  g.postLockBtn = {postR - 68.f, railT, postR, railB};
  g.postStoreBtn = {g.postLockBtn.L - 62.f, railT, g.postLockBtn.L - 4.f, railB};

  const float tileT = railB + 2.f;
  const float tileB = boardRect.B;

  auto fillEffectTile = [&](int idx, float x) {
    const Rect r{x, tileT, x + tileW, tileB};
    g.unitRects[static_cast<size_t>(idx)] = r;
    g.bypassRects[static_cast<size_t>(idx)] = {r.L + 3.f, r.T + 3.f, r.L + 23.f, r.T + 19.f};
    g.nameRects[static_cast<size_t>(idx)] = {r.L + 24.f, r.T + 2.f, r.R - 3.f, r.T + 20.f};
    g.modeChipRects[static_cast<size_t>(idx)] = {r.L + 4.f, r.T + 22.f, r.R - 4.f, r.T + 40.f};
    g.faderRects[static_cast<size_t>(idx)] = {r.L + 4.f, r.T + 43.f, r.R - 4.f, r.B - 4.f};
  };

  for (int i = 0; i < 4; ++i)
    fillEffectTile(i, preL + static_cast<float>(i) * (tileW + tileGap));

  g.ampTileRect = {ampL, tileT, ampR, tileB};

  for (int i = 0; i < 4; ++i)
    fillEffectTile(4 + i, postL + static_cast<float>(i) * (tileW + tileGap));

  // Stationary Lower Sculpt Console bays (for effect mode)
  const float idW = 228.f;
  g.fxIdentityBay = {consoleRect.L + 6.f, consoleRect.T + 6.f, consoleRect.L + 6.f + idW, consoleRect.B - 6.f};
  g.fxMotifRect = {
    g.fxIdentityBay.L + 6.f, g.fxIdentityBay.T + 8.f, g.fxIdentityBay.L + 62.f, g.fxIdentityBay.T + 64.f};
  g.fxTitleRect = {g.fxMotifRect.R + 10.f, g.fxIdentityBay.T + 10.f, g.fxIdentityBay.R - 6.f, g.fxIdentityBay.T + 32.f};
  g.fxPowerBtn = {g.fxMotifRect.R + 10.f, g.fxIdentityBay.T + 37.f, g.fxIdentityBay.R - 10.f, g.fxIdentityBay.T + 63.f};
  g.fxModeArea = {g.fxIdentityBay.L + 6.f, g.fxIdentityBay.B - 34.f, g.fxIdentityBay.R - 6.f, g.fxIdentityBay.B - 6.f};

  g.fxKnobDeck = {g.fxIdentityBay.R + 10.f, consoleRect.T + 6.f, consoleRect.R - 6.f, consoleRect.B - 6.f};

  return g;
}

// ===========================================================================
// Upper Stage Geometry:
//   - Always-Live 2D Sonic Atlas (left 508x268 in Atlas mode)
//   - Custom Amp Vault (left 508x268 in Vault mode: 2-column 14-visible grid)
//   - Full Rig Sheet (full 786x268 in RigSheet mode: all 8 FX + 38 params)
//   - Live Hero & Interactive Dossier (right 272x268 in Atlas & Vault modes)
// ===========================================================================
struct RigSheetCardRects
{
  Rect card{};
  Rect header{};
  Rect bypass{};
  Rect title{};
  Rect modeArea{};
  std::array<Rect, 6> paramCells{};

  Rect ModePill(RackUnit u, int idx) const
  {
    const int n = RackUnitModeCount(u);
    if (n <= 0 || idx < 0 || idx >= n)
      return {};
    const float gap = 2.f;
    const float w = (modeArea.W() - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    const float l = modeArea.L + static_cast<float>(idx) * (w + gap);
    return {l, modeArea.T + 1.f, l + w, modeArea.B - 1.f};
  }
};

struct AtlasGeometry
{
  Rect stageBounds{}; // Full 786x268 upper stage

  // Left pane (508x268) shared by Atlas Map (Atlas mode) and Custom Vault (Vault mode)
  Rect mapRect{};
  std::array<Rect, volum::kAmpCount> jewelRects{};
  std::array<Rect, volum::kAmpCount> labelRects{};

  // Custom Amp Vault (508x268 2-column gallery)
  Rect vaultHeader{};
  Rect vaultAddBtn{};
  Rect vaultList{};
  static constexpr int kVaultCols = 2;
  static constexpr float kVaultRowH = 34.f;

  // Right pane (272x268): Hero + Dual Blend / Gain Band + Interactive Dossier
  Rect heroRect{}; // Real VoLumHeroImageControl (272x138)
  Rect dualBlendRect{}; // Real VoLumDualBlendControl when Dual ON, or Gain/Voice strip when Mono (272x22)
  Rect dossierRect{}; // Interactive Dossier Card (272x104)
  Rect dossierPinA{};
  Rect dossierPinB{};
  Rect dossierVaultBtn{};
  Rect dossierNewBtn{};
  Rect dossierLaneToggle{}; // MAIN | SUP toggle shown when Dual Amp is active

  // Rig Sheet (full 786x268 matrix of all 8 PRE & POST effects)
  Rect sheetHeader{};
  std::array<RigSheetCardRects, kRackUnitCount> sheetCards{};
};

inline AtlasGeometry ComputeAtlasGeometry(const Rect& stageBounds)
{
  AtlasGeometry a;
  a.stageBounds = stageBounds;

  const float mapW = std::min(kAtlasMapW, stageBounds.W() - kHeroCardW - kColGap);
  a.mapRect = {stageBounds.L, stageBounds.T, stageBounds.L + mapW, stageBounds.B};

  // Place all 15 factory jewels inside the 508x268 map with clean margins from
  // quadrant titles, left Y-axis, and bottom X-axis.
  const float padL = 44.f;
  const float padR = 44.f;
  const float padT = 32.f;
  const float padB = 42.f;
  const float innerW = std::max(40.f, a.mapRect.W() - padL - padR);
  const float innerH = std::max(40.f, a.mapRect.H() - padT - padB);
  const float jewelSz = 24.f;
  const float labelH = 13.f;

  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const auto& meta = volum::atlas::kAmpMeta[static_cast<size_t>(i)];
    const float cx = a.mapRect.L + padL + meta.atlasX * innerW;
    const float cy = a.mapRect.T + padT + meta.atlasY * innerH;
    const float labelHalfW = (std::string_view(meta.shortName).size() >= 15) ? 45.f : 41.f;
    a.jewelRects[static_cast<size_t>(i)] = {
      cx - jewelSz * 0.5f, cy - jewelSz * 0.5f, cx + jewelSz * 0.5f, cy + jewelSz * 0.5f};
    a.labelRects[static_cast<size_t>(i)] = {
      cx - labelHalfW, cy + jewelSz * 0.5f + 2.f, cx + labelHalfW, cy + jewelSz * 0.5f + 2.f + labelH};
  }

  // Custom Amp Vault (replaces left 508x268 pane when Vault mode is open)
  a.vaultHeader = {a.mapRect.L + 8.f, a.mapRect.T + 6.f, a.mapRect.R - 8.f, a.mapRect.T + 32.f};
  a.vaultAddBtn = {a.vaultHeader.R - 114.f, a.vaultHeader.T + 1.f, a.vaultHeader.R, a.vaultHeader.B - 1.f};
  a.vaultList = {a.mapRect.L + 8.f, a.vaultHeader.B + 6.f, a.mapRect.R - 8.f, a.mapRect.B - 6.f};

  // Right Live Hero & Interactive Dossier column (272x268)
  const float rightL = a.mapRect.R + kColGap;
  const float rightR = stageBounds.R;
  a.heroRect = {rightL, stageBounds.T, rightR, stageBounds.T + 138.f};
  a.dualBlendRect = {rightL, a.heroRect.B + 2.f, rightR, a.heroRect.B + 24.f};
  a.dossierRect = {rightL, a.dualBlendRect.B + 2.f, rightR, stageBounds.B};

  a.dossierLaneToggle = {a.dossierRect.R - 92.f, a.dossierRect.T + 5.f, a.dossierRect.R - 6.f, a.dossierRect.T + 23.f};

  const float btnH = 22.f;
  const float btnY = a.dossierRect.B - btnH - 6.f;
  const float bL = a.dossierRect.L + 6.f;
  const float bR = a.dossierRect.R - 6.f;
  const float bGap = 4.f;
  const float pinW = 50.f;
  const float newW = 58.f;
  a.dossierPinA = {bL, btnY, bL + pinW, btnY + btnH};
  a.dossierPinB = {a.dossierPinA.R + bGap, btnY, a.dossierPinA.R + bGap + pinW, btnY + btnH};
  a.dossierNewBtn = {bR - newW, btnY, bR, btnY + btnH};
  a.dossierVaultBtn = {a.dossierPinB.R + bGap, btnY, a.dossierNewBtn.L - bGap, btnY + btnH};

  // Full-width Rig Sheet (786x268): 18px header + 2 rows x 4 columns of 192x121 cards
  a.sheetHeader = {stageBounds.L, stageBounds.T, stageBounds.R, stageBounds.T + 20.f};
  const float cardGapX = 6.f;
  const float cardGapY = 6.f;
  const float cardW = (stageBounds.W() - 3.f * cardGapX) / 4.f; // 192.0
  const float gridT = a.sheetHeader.B + 4.f;
  const float cardH = (stageBounds.B - gridT - cardGapY) * 0.5f; // 119.0

  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const int row = i / 4;
    const int col = i % 4;
    const float cl = stageBounds.L + static_cast<float>(col) * (cardW + cardGapX);
    const float ct = gridT + static_cast<float>(row) * (cardH + cardGapY);
    auto& sc = a.sheetCards[static_cast<size_t>(i)];
    sc.card = {cl, ct, cl + cardW, ct + cardH};
    sc.header = {cl + 4.f, ct + 3.f, cl + cardW - 4.f, ct + 23.f};
    sc.bypass = {sc.header.L, sc.header.T + 2.f, sc.header.L + 20.f, sc.header.B - 2.f};
    const float titleW = (i == static_cast<int>(RackUnit::Chorus)) ? 50.f : 54.f;
    sc.title = {sc.bypass.R + 4.f, sc.header.T, sc.bypass.R + 4.f + titleW, sc.header.B};
    sc.modeArea = {sc.title.R + 2.f, sc.header.T, sc.header.R, sc.header.B};

    // 2 columns x 3 rows of parameter cells inside card body
    const float bodyL = cl + 6.f;
    const float bodyR = cl + cardW - 6.f;
    const float bodyT = sc.header.B + 5.f;
    const float bodyB = ct + cardH - 5.f;
    const float cellGapX = 6.f;
    const float cellGapY = 3.f;
    const float cellW = (bodyR - bodyL - cellGapX) * 0.5f;
    const float cellH = (bodyB - bodyT - 2.f * cellGapY) / 3.f;
    for (int p = 0; p < 6; ++p)
    {
      const int pr = p / 2;
      const int pc = p % 2;
      const float pl = bodyL + static_cast<float>(pc) * (cellW + cellGapX);
      const float pt = bodyT + static_cast<float>(pr) * (cellH + cellGapY);
      sc.paramCells[static_cast<size_t>(p)] = {pl, pt, pl + cellW, pt + cellH};
    }
  }

  return a;
}

// ===========================================================================
// Dual Amp Atlas "DUAL" tether badge placement (guaranteed 0/210 overlaps)
// ===========================================================================
inline Rect ComputeDualBadgeRect(const AtlasGeometry& atlas, int mainIdx, int supportIdx)
{
  const Rect& mr = atlas.mapRect;
  const int m = std::clamp(mainIdx, 0, volum::kAmpCount - 1);
  const int s = std::clamp(supportIdx, 0, volum::kAmpCount - 1);
  const Rect& mJr = atlas.jewelRects[static_cast<size_t>(m)];
  const Rect& sJr = atlas.jewelRects[static_cast<size_t>(s)];

  const float x0 = mJr.MW();
  const float y0 = mJr.MH();
  const float x1 = sJr.MW();
  const float y1 = sJr.MH();
  const float dx = x1 - x0;
  const float dy = y1 - y0;
  const float len = std::max(1.f, std::hypot(dx, dy));
  const float nx = -dy / len;
  const float ny = dx / len;
  const float midX = (x0 + x1) * 0.5f;
  const float midY = (y0 + y1) * 0.5f;

  constexpr float halfW = 19.f;
  constexpr float halfH = 7.5f;
  // Safe interior plot bounds avoiding left Y-axis, bottom X-axis, quadrant
  // titles, and top "PICKING SUPPORT AMP" banner.
  const Rect safePlot{mr.L + 18.f, mr.T + 20.f, mr.R - 10.f, mr.B - 33.f};

  auto pillAt = [&](float px, float py) -> Rect {
    const float cx = std::clamp(px, safePlot.L + halfW, safePlot.R - halfW);
    const float cy = std::clamp(py, safePlot.T + halfH, safePlot.B - halfH);
    return {cx - halfW, cy - halfH, cx + halfW, cy + halfH};
  };

  auto collides = [&](const Rect& r) -> bool {
    if (r.L < safePlot.L - 0.1f || r.R > safePlot.R + 0.1f || r.T < safePlot.T - 0.1f || r.B > safePlot.B + 0.1f)
      return true;
    for (int k = 0; k < volum::kAmpCount; ++k)
    {
      // Pad jewels (including room for top SUP / Pin A / Pin B markers) and nameplates.
      const Rect& kj = atlas.jewelRects[static_cast<size_t>(k)];
      const Rect kjGuard{kj.L - 4.f, kj.T - 7.f, kj.R + 4.f, kj.B + 2.f};
      const Rect& kl = atlas.labelRects[static_cast<size_t>(k)];
      const Rect klGuard{kl.L - 2.f, kl.T - 2.f, kl.R + 2.f, kl.B + 2.f};
      if (r.Overlaps(kjGuard) || r.Overlaps(klGuard))
        return true;
    }
    return false;
  };

  // Search ordered by increasing perpendicular offset first, then proximity to
  // tether midpoint, so the badge stays visually anchored to the tether line.
  static constexpr std::array<float, 7> kFracs = {0.50f, 0.42f, 0.58f, 0.34f, 0.66f, 0.25f, 0.75f};
  static constexpr std::array<float, 9> kPerp = {0.f, 16.f, -16.f, 26.f, -26.f, 36.f, -36.f, 48.f, -48.f};

  for (float pOff : kPerp)
  {
    for (float t : kFracs)
    {
      const float px = x0 + dx * t + nx * pOff;
      const float py = y0 + dy * t + ny * pOff;
      const Rect cand = pillAt(px, py);
      if (!collides(cand))
        return cand;
    }
  }

  // Fallback spiral scan around the tether midpoint for worst-case dense regions.
  for (int ring = 1; ring <= 14; ++ring)
  {
    const float rad = static_cast<float>(ring) * 14.f;
    for (int step = 0; step < 16; ++step)
    {
      const float ang = static_cast<float>(step) * (6.2831853f / 16.f);
      const Rect cand = pillAt(midX + std::cos(ang) * rad, midY + std::sin(ang) * rad);
      if (!collides(cand))
        return cand;
    }
  }

  return pillAt(midX, midY);
}

// ===========================================================================
// Rig Sheet parameter cell hit-testing helper (pure geometry)
// ===========================================================================
struct RigSheetCellHit
{
  bool hit = false;
  RackUnit unit = RackUnit::None;
  int cellIdx = -1;
};

inline RigSheetCellHit HitTestRigSheetCell(const AtlasGeometry& atlas, float x, float y,
                                           const std::array<int, kRackUnitCount>& paramCounts)
{
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const auto& sc = atlas.sheetCards[static_cast<size_t>(i)];
    if (!sc.card.Contains(x, y))
      continue;
    const int n = std::clamp(paramCounts[static_cast<size_t>(i)], 0, 6);
    for (int p = 0; p < n; ++p)
    {
      if (sc.paramCells[static_cast<size_t>(p)].Contains(x, y))
        return {true, static_cast<RackUnit>(i), p};
    }
    return {};
  }
  return {};
}

// ===========================================================================
// Pure Tile Micro-Fader Drag & Double-Click State Machine (used by
// VoLumLiveRackControl and unit-tested directly)
// ===========================================================================
struct TileFaderDragState
{
  RackUnit unit = RackUnit::None;
  float startX = 0.f;
  float lastX = 0.f;
  bool moved = false;
  bool hostEditOpen = false;

  bool Active() const { return IsValidRackUnit(unit); }

  struct Actions
  {
    bool endEdit = false;
    RackUnit endedUnit = RackUnit::None;
    bool beginEdit = false;
    RackUnit begunUnit = RackUnit::None;
    bool applyDelta = false;
    RackUnit deltaUnit = RackUnit::None;
    float deltaNorm = 0.f;
    bool resetUnit = false;
    RackUnit resetTarget = RackUnit::None;
    bool focusUnit = false;
    RackUnit focusTarget = RackUnit::None;
  };

  Actions CancelIfActive()
  {
    Actions a;
    if (IsValidRackUnit(unit))
    {
      if (hostEditOpen)
      {
        a.endEdit = true;
        a.endedUnit = unit;
      }
      unit = RackUnit::None;
      moved = false;
      hostEditOpen = false;
    }
    return a;
  }

  Actions OnFaderDown(RackUnit u, float x)
  {
    Actions a = CancelIfActive();
    if (!IsValidRackUnit(u))
      return a;
    unit = u;
    startX = x;
    lastX = x;
    moved = false;
    hostEditOpen = true;
    a.beginEdit = true;
    a.begunUnit = u;
    return a;
  }

  Actions OnFaderDrag(float x, bool fine)
  {
    Actions a;
    if (!IsValidRackUnit(unit))
      return a;
    const float dx = x - lastX;
    if (std::fabs(x - startX) > 2.5f)
      moved = true;
    lastX = x;
    if (moved && std::fabs(dx) > 0.f)
    {
      const float scale = fine ? 0.002f : 0.008f;
      a.applyDelta = true;
      a.deltaUnit = unit;
      a.deltaNorm = dx * scale;
    }
    return a;
  }

  Actions OnMouseUp()
  {
    Actions a;
    if (!IsValidRackUnit(unit))
      return a;
    const RackUnit u = unit;
    const bool didMove = moved;
    if (hostEditOpen)
    {
      a.endEdit = true;
      a.endedUnit = u;
    }
    unit = RackUnit::None;
    moved = false;
    hostEditOpen = false;
    if (!didMove)
    {
      a.focusUnit = true;
      a.focusTarget = u;
    }
    return a;
  }

  // Double-clicking a tile micro-fader cancels any open drag cleanly, resets
  // the signature parameter to default, and NEVER leaves a drag active.
  Actions OnFaderDblClick(RackUnit u)
  {
    Actions a = CancelIfActive();
    if (IsValidRackUnit(u))
    {
      a.resetUnit = true;
      a.resetTarget = u;
    }
    return a;
  }
};

// ===========================================================================
// Stepped Manual Edit Quantization (e.g. kPrePitchSemitones [-12..+7 st])
// Callers keep a smooth continuous drag accumulator in [0, 1] while quantizing
// the outgoing manual parameter edit so DSP, display, and persisted JSON agree
// on exact integer steps.
// ===========================================================================
inline double QuantizeSteppedValue(double rawNorm, double minVal, double maxVal, double step)
{
  const double clamped = std::clamp(rawNorm, 0.0, 1.0);
  if (maxVal <= minVal)
    return minVal;
  const double rawVal = minVal + clamped * (maxVal - minVal);
  if (step <= 0.0)
    return std::clamp(rawVal, minVal, maxVal);
  return std::clamp(std::round((rawVal - minVal) / step) * step + minVal, minVal, maxVal);
}

inline double QuantizeSteppedNormalized(double rawNorm, double minVal, double maxVal, double step)
{
  const double clamped = std::clamp(rawNorm, 0.0, 1.0);
  if (maxVal <= minVal || step <= 0.0)
    return clamped;
  const double snappedVal = QuantizeSteppedValue(clamped, minVal, maxVal, step);
  return std::clamp((snappedVal - minVal) / (maxVal - minVal), 0.0, 1.0);
}

// ===========================================================================
// Pure Rig Sheet Parameter Bar Drag & Double-Click State Machine (used by
// VoLumSonicAtlasControl and unit-tested directly)
// ===========================================================================
struct SheetParamDragState
{
  enum class DragAxis : int
  {
    Undecided = 0,
    Horizontal = 1,
    Vertical = 2
  };

  RackUnit unit = RackUnit::None;
  int cellIdx = -1;
  int paramIdx = -1;
  float cellW = 87.f;
  float startX = 0.f;
  float startY = 0.f;
  float lastX = 0.f;
  float lastY = 0.f;
  bool moved = false;
  bool hostEditOpen = false;
  DragAxis axis = DragAxis::Undecided;

  bool Active() const { return IsValidRackUnit(unit) && cellIdx >= 0; }

  struct Actions
  {
    bool endEdit = false;
    RackUnit endedUnit = RackUnit::None;
    int endedCell = -1;
    int endedParam = -1;
    bool beginEdit = false;
    RackUnit begunUnit = RackUnit::None;
    int begunCell = -1;
    int begunParam = -1;
    bool applyDelta = false;
    RackUnit deltaUnit = RackUnit::None;
    int deltaCell = -1;
    int deltaParam = -1;
    float deltaNorm = 0.f;
    bool resetCell = false;
    RackUnit resetUnit = RackUnit::None;
    int resetCellIdx = -1;
    int resetParam = -1;
    bool focusUnit = false;
    RackUnit focusTarget = RackUnit::None;
  };

  Actions CancelIfActive()
  {
    Actions a;
    if (Active())
    {
      if (hostEditOpen)
      {
        a.endEdit = true;
        a.endedUnit = unit;
        a.endedCell = cellIdx;
        a.endedParam = paramIdx;
      }
      unit = RackUnit::None;
      cellIdx = -1;
      paramIdx = -1;
      moved = false;
      hostEditOpen = false;
      axis = DragAxis::Undecided;
    }
    return a;
  }

  Actions OnCellDown(RackUnit u, int cell, int param, float width, float x, float y)
  {
    Actions a = CancelIfActive();
    if (!IsValidRackUnit(u) || cell < 0 || param < 0)
      return a;
    unit = u;
    cellIdx = cell;
    paramIdx = param;
    cellW = std::max(60.f, width);
    startX = x;
    startY = y;
    lastX = x;
    lastY = y;
    moved = false;
    hostEditOpen = true;
    axis = DragAxis::Undecided;
    a.beginEdit = true;
    a.begunUnit = u;
    a.begunCell = cell;
    a.begunParam = param;
    return a;
  }

  // Gesture-locked axis: horizontal bars default to horizontal (+dx), including
  // diagonal down-right drags (preventing dx - dy cancellation and packet jitter).
  // Purely vertical knob-style drags (|dy| > 1.5 * |dx| at gesture start) lock
  // to vertical (-dy increases value).
  Actions OnCellDrag(float x, float y, bool fine)
  {
    Actions a;
    if (!Active())
      return a;
    const float dx = x - lastX;
    const float dy = y - lastY;
    if (!moved && std::hypot(x - startX, y - startY) > 2.f)
    {
      moved = true;
      const float totalX = std::fabs(x - startX);
      const float totalY = std::fabs(y - startY);
      axis = (totalY > totalX * 1.5f) ? DragAxis::Vertical : DragAxis::Horizontal;
    }
    lastX = x;
    lastY = y;
    const float deltaPx = (axis == DragAxis::Vertical) ? -dy : dx;
    if (moved && std::fabs(deltaPx) > 0.f)
    {
      const float scale = (fine ? 0.22f : 1.0f) / cellW;
      a.applyDelta = true;
      a.deltaUnit = unit;
      a.deltaCell = cellIdx;
      a.deltaParam = paramIdx;
      a.deltaNorm = deltaPx * scale;
    }
    return a;
  }

  Actions OnMouseUp()
  {
    Actions a;
    if (!Active())
      return a;
    const RackUnit u = unit;
    const int c = cellIdx;
    const int p = paramIdx;
    const bool didMove = moved;
    if (hostEditOpen)
    {
      a.endEdit = true;
      a.endedUnit = u;
      a.endedCell = c;
      a.endedParam = p;
    }
    unit = RackUnit::None;
    cellIdx = -1;
    paramIdx = -1;
    moved = false;
    hostEditOpen = false;
    axis = DragAxis::Undecided;
    if (!didMove)
    {
      a.focusUnit = true;
      a.focusTarget = u;
    }
    return a;
  }

  Actions OnCellDblClick(RackUnit u, int cell, int param)
  {
    Actions a = CancelIfActive();
    if (IsValidRackUnit(u) && cell >= 0)
    {
      a.resetCell = true;
      a.resetUnit = u;
      a.resetCellIdx = cell;
      a.resetParam = param;
    }
    return a;
  }
};

// ===========================================================================
// Complete BUILD Layout Geometry (900x600)
// ===========================================================================
struct BuildBGeometry
{
  // Header (y = 0..46, aligned with LayoutHeaderChrome)
  Rect headerPlate{};
  Rect logo{};
  Rect pivot{};
  Rect pivotAtlas{};
  Rect pivotRigSheet{};
  Rect pivotVault{};
  Rect compareAB{};
  Rect presetBar{};

  // Upper Stage (y = 52..320)
  AtlasGeometry atlas{};

  // Middle Stationary Signal Board (y = 325..409) + Lower Sculpt Console (y = 414..558)
  RackGeometry rack{};

  // AMP Sculpt Console controls (inside rack.consoleBounds when AMP is focused)
  Rect ampLeftBay{};
  Rect chLabel{};
  Rect chStepper{};
  Rect speakerRow{};
  Rect ampNoiseGateSwitch{};
  Rect ampNoiseGateLabel{};
  Rect ampEqSwitch{};
  Rect ampEqLabel{};
  Rect ampKnobBay{};
  std::array<Rect, 6> ampKnobLabels{};
  std::array<Rect, 6> ampKnobRects{};
  std::array<Rect, 6> ampKnobValues{};

  // Far-Right Signal & Master Rail (always visible in BUILD)
  Rect rightRail{};
  Rect signalCard{};
  Rect inLabel{};
  Rect inMeter{};
  Rect flowPre{};
  Rect flowAmp{};
  Rect flowPost{};
  Rect holdPedalsBtn{};
  Rect masterFader{};

  // Bottom Status Footer + Keyboard Hint
  Rect footer{};
  Rect hint{};
};

inline BuildBGeometry ComputeBuildBGeometry(const Rect& bounds, RackUnit focused = RackUnit::None)
{
  BuildBGeometry g;
  const auto chrome = volum::LayoutHeaderChrome(178.f, bounds.R, bounds.T);

  // Header controls aligned strictly with LayoutHeaderChrome [inkT..inkB]
  g.headerPlate = {bounds.L, bounds.T, bounds.R, chrome.plateB};
  g.logo = {bounds.L + 8.f, bounds.T + 4.f, bounds.L + 80.f, chrome.plateB - 4.f};

  // 3-segment Stage Switcher: [ ATLAS | RIG SHEET | VAULT ]
  g.pivot = {bounds.L + 86.f, chrome.inkT, bounds.L + 314.f, chrome.inkB};
  const float pInnerL = g.pivot.L + 2.f;
  const float pInnerR = g.pivot.R - 2.f;
  const float pW = pInnerR - pInnerL;
  const float wAtlas = std::round(pW * 0.29f);
  const float wSheet = std::round(pW * 0.38f);
  g.pivotAtlas = {pInnerL, g.pivot.T + 2.f, pInnerL + wAtlas - 1.f, g.pivot.B - 2.f};
  g.pivotRigSheet = {g.pivotAtlas.R + 2.f, g.pivot.T + 2.f, g.pivotAtlas.R + 2.f + wSheet - 1.f, g.pivot.B - 2.f};
  g.pivotVault = {g.pivotRigSheet.R + 2.f, g.pivot.T + 2.f, pInnerR, g.pivot.B - 2.f};

  g.compareAB = {g.pivot.R + 6.f, chrome.inkT, g.pivot.R + 148.f, chrome.inkB};
  g.presetBar = {g.compareAB.R + 6.f, chrome.inkT, chrome.toggleL - 8.f, chrome.inkB};

  const float wsT = bounds.T + kWorkspaceTop;
  const float wsB = bounds.T + kWorkspaceBot;

  // Far-right Signal & Master Rail (x = 800..892, y = 52..558)
  g.rightRail = {bounds.R - kMarginX - kRightRailW, wsT, bounds.R - kMarginX, wsB};
  const float masterH = 164.f;
  g.masterFader = {g.rightRail.L, wsB - masterH, g.rightRail.R, wsB};
  g.signalCard = {g.rightRail.L, wsT, g.rightRail.R, g.masterFader.T - 6.f};

  g.inLabel = {g.signalCard.L + 6.f, g.signalCard.T + 6.f, g.signalCard.R - 6.f, g.signalCard.T + 19.f};
  g.inMeter = {g.signalCard.MW() - 6.f, g.inLabel.B + 3.f, g.signalCard.MW() + 6.f, g.inLabel.B + 111.f};

  const float flowTop = g.inMeter.B + 12.f;
  const float flowH = 22.f;
  const float flowGap = 12.f;
  const float flowL = g.signalCard.L + 8.f;
  const float flowR = g.signalCard.R - 8.f;
  g.flowPre = {flowL, flowTop, flowR, flowTop + flowH};
  g.flowAmp = {flowL, g.flowPre.B + flowGap, flowR, g.flowPre.B + flowGap + flowH};
  g.flowPost = {flowL, g.flowAmp.B + flowGap, flowR, g.flowAmp.B + flowGap + flowH};

  g.holdPedalsBtn = {g.signalCard.L + 6.f, g.signalCard.B - 58.f, g.signalCard.R - 6.f, g.signalCard.B - 6.f};

  // Main Studio Canvas (x = 8..794, width = 786px)
  const float mainL = bounds.L + kMarginX;
  const float mainR = g.rightRail.L - kColGap;

  // 1. Upper Centerpiece Stage (y = 52..320, 268px tall)
  const Rect stageRect{mainL, wsT, mainR, wsT + kUpperStageH};
  g.atlas = ComputeAtlasGeometry(stageRect);

  // 2. Middle Stationary 9-Module Signal Board (y = 325..409, 84px tall)
  const float boardT = stageRect.B + kStageGap;
  const Rect boardRect{mainL, boardT, mainR, boardT + kSignalBoardH};

  // 3. Lower Stationary Studio Sculpt Console (y = 414..558, 144px tall)
  const float consoleT = boardRect.B + kStageGap;
  const Rect consoleRect{mainL, consoleT, mainR, wsB};
  g.rack = ComputeRackGeometry(boardRect, consoleRect, focused);

  // AMP Sculpt Console Layout (inside consoleRect, 786x144)
  // Left bay: CH stepper + full Speaker/Cab row + NG/EQ switches (334px wide)
  // Right bay: ALL 6 AMP KNOBS in one sweeping studio console strip (432px wide)
  g.ampLeftBay = {consoleRect.L + 6.f, consoleRect.T + 6.f, consoleRect.L + 340.f, consoleRect.B - 6.f};
  g.chLabel = {g.ampLeftBay.L + 4.f, g.ampLeftBay.T + 8.f, g.ampLeftBay.L + 34.f, g.ampLeftBay.T + 34.f};
  g.chStepper = {g.chLabel.R + 4.f, g.ampLeftBay.T + 8.f, g.ampLeftBay.R - 6.f, g.ampLeftBay.T + 34.f};
  g.speakerRow = {g.ampLeftBay.L + 2.f, g.ampLeftBay.T + 44.f, g.ampLeftBay.R - 2.f, g.ampLeftBay.T + 74.f};

  const float swH = 34.f;
  const float swW = 58.f;
  const float swY = g.ampLeftBay.B - swH - 8.f;
  const float ngX = g.ampLeftBay.L + 14.f;
  const float eqX = g.ampLeftBay.L + 198.f;
  g.ampNoiseGateSwitch = {ngX, swY, ngX + swW, swY + swH};
  g.ampNoiseGateLabel = {ngX + swW + 4.f, swY, ngX + swW + 96.f, swY + swH};
  g.ampEqSwitch = {eqX, swY, eqX + swW, swY + swH};
  g.ampEqLabel = {eqX + swW + 4.f, swY, eqX + swW + 48.f, swY + swH};

  g.ampKnobBay = {g.ampLeftBay.R + 10.f, consoleRect.T + 6.f, consoleRect.R - 6.f, consoleRect.B - 6.f};
  const float kPadX = 6.f;
  const float colW = (g.ampKnobBay.W() - 2.f * kPadX) / 6.f; // ~70px each
  const float knobDiam = 52.f;
  const float lblH = 15.f;
  const float valH = 15.f;
  const float stackH = lblH + knobDiam + 3.f + valH;
  const float stackT = g.ampKnobBay.T + 22.f + ((g.ampKnobBay.H() - 22.f) - stackH) * 0.5f;

  for (int i = 0; i < 6; ++i)
  {
    const float cx = g.ampKnobBay.L + kPadX + (static_cast<float>(i) + 0.5f) * colW;
    const float halfLbl = std::min(34.f, colW * 0.5f);
    g.ampKnobLabels[static_cast<size_t>(i)] = {cx - halfLbl, stackT, cx + halfLbl, stackT + lblH};
    g.ampKnobRects[static_cast<size_t>(i)] = {
      cx - knobDiam * 0.5f, stackT + lblH, cx + knobDiam * 0.5f, stackT + lblH + knobDiam};
    g.ampKnobValues[static_cast<size_t>(i)] = {
      cx - 33.f, stackT + lblH + knobDiam + 3.f, cx + 33.f, stackT + lblH + knobDiam + 3.f + valH};
  }

  // Bottom Status Footer + Keyboard Hint (24px + 16px = 40px)
  const float footTop = bounds.B - kFooterH - kHintH;
  g.footer = {bounds.L + kMarginX, footTop, bounds.R - kMarginX, footTop + kFooterH};
  g.hint = {bounds.L + kMarginX, g.footer.B, bounds.R - kMarginX, g.footer.B + kHintH};

  return g;
}

// ===========================================================================
// A/B Amp Compare History (supports both factory amps and custom amps by id)
// ===========================================================================
struct AmpRef
{
  bool isCustom = false;
  int factoryIdx = 0;
  std::string customId;

  bool operator==(const AmpRef& o) const
  {
    if (isCustom != o.isCustom)
      return false;
    return isCustom ? (customId == o.customId) : (factoryIdx == o.factoryIdx);
  }
  bool operator!=(const AmpRef& o) const { return !(*this == o); }

  static AmpRef Factory(int idx) { return {false, std::clamp(idx, 0, volum::kAmpCount - 1), {}}; }
  static AmpRef Custom(const std::string& id) { return {true, 0, id}; }
};

struct CompareHistory
{
  bool hasCurrent = false;
  AmpRef current{};
  bool hasPrevious = false;
  AmpRef previous{};
  bool hasPinA = false;
  AmpRef pinA{};
  bool hasPinB = false;
  AmpRef pinB{};

  void Reset()
  {
    hasCurrent = false;
    current = {};
    hasPrevious = false;
    previous = {};
    hasPinA = false;
    pinA = {};
    hasPinB = false;
    pinB = {};
  }

  // Seed startup amp without inventing a ghost unvisited previous target.
  void OnAmpInitialized(const AmpRef& initial)
  {
    current = initial;
    hasCurrent = true;
    hasPrevious = false;
    previous = {};
  }

  // Strictly tracks current <-> previous visited amp on every real switch.
  void OnAmpSelected(const AmpRef& active)
  {
    if (!hasCurrent)
    {
      current = active;
      hasCurrent = true;
      return;
    }
    if (active != current)
    {
      previous = current;
      hasPrevious = true;
      current = active;
    }
  }

  // Clicking an already-pinned slot with the same target UNPINs it; pinning an
  // amp already assigned to the opposite slot clears the opposite slot so
  // duplicate A == B pins can never exist.
  void PinSlot(bool isSlotA, const AmpRef& target)
  {
    if (isSlotA)
    {
      if (hasPinA && pinA == target)
      {
        hasPinA = false;
        pinA = {};
        return;
      }
      if (hasPinB && pinB == target)
      {
        hasPinB = false;
        pinB = {};
      }
      pinA = target;
      hasPinA = true;
    }
    else
    {
      if (hasPinB && pinB == target)
      {
        hasPinB = false;
        pinB = {};
        return;
      }
      if (hasPinA && pinA == target)
      {
        hasPinA = false;
        pinA = {};
      }
      pinB = target;
      hasPinB = true;
    }
  }

  bool IsPinnedA(const AmpRef& ref) const { return hasPinA && pinA == ref; }
  bool IsPinnedB(const AmpRef& ref) const { return hasPinB && pinB == ref; }
  bool AnyPinned() const { return hasPinA || hasPinB; }

  AmpRef ToggleTarget(const AmpRef& cur) const
  {
    if (hasPinA && hasPinB)
      return (cur == pinA) ? pinB : pinA;
    if (hasPinA)
    {
      if (cur != pinA)
        return pinA;
      if (hasPrevious && previous != cur)
        return previous;
      return cur;
    }
    if (hasPinB)
    {
      if (cur != pinB)
        return pinB;
      if (hasPrevious && previous != cur)
        return previous;
      return cur;
    }
    if (hasPrevious && previous != cur)
      return previous;
    return cur;
  }

  bool CanCompare(const AmpRef& cur) const { return ToggleTarget(cur) != cur; }

  // When a custom amp is deleted, drop any stale references cleanly.
  void OnCustomDeleted(const std::string& deletedId)
  {
    if (hasPinA && pinA.isCustom && pinA.customId == deletedId)
    {
      hasPinA = false;
      pinA = {};
    }
    if (hasPinB && pinB.isCustom && pinB.customId == deletedId)
    {
      hasPinB = false;
      pinB = {};
    }
    if (hasPrevious && previous.isCustom && previous.customId == deletedId)
    {
      hasPrevious = false;
      previous = {};
    }
    if (hasCurrent && current.isCustom && current.customId == deletedId)
    {
      hasCurrent = false;
      current = {};
    }
  }
};

// ===========================================================================
// Dual Amp Toggle Focus & Atlas Routing Policy
// Turning Dual Amp ON always targets SUPPORT (focusing SUPPORT immediately
// when a remembered partner exists, or arming Atlas SUPPORT picking when empty)
// so the next Atlas click never replaces MAIN or disables Dual Amp.
// ===========================================================================
struct DualToggleOutcome
{
  bool focusSupport = false;
  bool atlasPickingSupport = false;
  bool closeRigSheet = false;

  bool AtlasClickTargetsSupport() const { return focusSupport || atlasPickingSupport; }
};

inline DualToggleOutcome DecideDualToggleFocus(bool nextDualActive, bool hasSupportAmp)
{
  if (!nextDualActive)
    return {false, false, false};
  if (hasSupportAmp)
    return {true, false, true};
  return {false, true, true};
}

// ===========================================================================
// Dual Amp Independent Compare History (MAIN and SUPPORT lanes tracked
// separately, with per-MAIN SUPPORT history preserved across MAIN A/B switches
// so pressing A/B with SUPPORT focused swaps SUPPORT while preserving MAIN and
// keeping Dual Amp ON)
// ===========================================================================
struct DualCompareHistory
{
  CompareHistory main{};
  CompareHistory support{};
  std::unordered_map<std::string, CompareHistory> supportByMain{};

  static std::string MainKey(const AmpRef& ref)
  {
    return ref.isCustom ? ("c:" + ref.customId) : ("f:" + std::to_string(ref.factoryIdx));
  }

  CompareHistory& Lane(bool supportLane) { return supportLane ? support : main; }
  const CompareHistory& Lane(bool supportLane) const { return supportLane ? support : main; }

  void OnMainInitialized(const AmpRef& initial)
  {
    supportByMain.clear();
    main.OnAmpInitialized(initial);
  }

  void OnMainSelected(const AmpRef& active)
  {
    if (main.hasCurrent)
      supportByMain[MainKey(main.current)] = support;
    const bool changed = !main.hasCurrent || (active != main.current);
    main.OnAmpSelected(active);
    if (changed)
      support.Reset();
  }

  void RestoreOrInitSupportForMain(bool hasSupportAmp, const AmpRef& liveSupport)
  {
    if (main.hasCurrent)
    {
      const std::string key = MainKey(main.current);
      const auto it = supportByMain.find(key);
      if (it != supportByMain.end())
      {
        support = it->second;
        if (hasSupportAmp)
        {
          if (!support.hasCurrent)
            support.OnAmpInitialized(liveSupport);
          else if (support.current != liveSupport)
            support.OnAmpSelected(liveSupport);
        }
        else
        {
          support.hasCurrent = false;
          support.current = {};
        }
        supportByMain[key] = support;
        return;
      }
    }
    if (hasSupportAmp)
      support.OnAmpInitialized(liveSupport);
    else
      support.Reset();
    if (main.hasCurrent)
      supportByMain[MainKey(main.current)] = support;
  }

  void OnSupportInitialized(const AmpRef& initial)
  {
    support.OnAmpInitialized(initial);
    if (main.hasCurrent)
      supportByMain[MainKey(main.current)] = support;
  }

  void OnSupportSelected(const AmpRef& active)
  {
    support.OnAmpSelected(active);
    if (main.hasCurrent)
      supportByMain[MainKey(main.current)] = support;
  }

  void OnSupportCleared()
  {
    support.Reset();
    if (main.hasCurrent)
      supportByMain[MainKey(main.current)] = support;
  }

  void PinSlot(bool supportLane, bool isSlotA, const AmpRef& target)
  {
    Lane(supportLane).PinSlot(isSlotA, target);
    if (supportLane && main.hasCurrent)
      supportByMain[MainKey(main.current)] = support;
  }

  bool IsPinnedA(bool supportLane, const AmpRef& ref) const { return Lane(supportLane).IsPinnedA(ref); }
  bool IsPinnedB(bool supportLane, const AmpRef& ref) const { return Lane(supportLane).IsPinnedB(ref); }
  bool AnyPinned(bool supportLane) const { return Lane(supportLane).AnyPinned(); }
  AmpRef ToggleTarget(bool supportLane, const AmpRef& cur) const { return Lane(supportLane).ToggleTarget(cur); }
  bool CanCompare(bool supportLane, const AmpRef& cur) const { return Lane(supportLane).CanCompare(cur); }

  void OnCustomDeleted(const std::string& deletedId)
  {
    main.OnCustomDeleted(deletedId);
    support.OnCustomDeleted(deletedId);
    supportByMain.erase("c:" + deletedId);
    for (auto& kv : supportByMain)
      kv.second.OnCustomDeleted(deletedId);
  }
};

} // namespace volum::build_b
