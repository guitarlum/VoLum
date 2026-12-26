#pragma once

// VoLumBuildBLayout.h — Pure geometry, hit-testing, and A/B compare state for
// Entry B (The Sonic Atlas & Live Rack) on VoLum's 900x600 logical canvas.
//
// Zero iPlug2 dependency so unit tests can validate every pixel rectangle,
// non-overlap invariant, drawer slot layout, and A/B compare transition directly.

#include "VoLumAmpeteCatalog.h"
#include "VoLumHeaderChrome.h"
#include "VoLumSonicAtlasCatalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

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

enum class RackUnit : int
{
  None = -1,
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

inline constexpr bool RackUnitHasCapturePicker(RackUnit u)
{
  return u == RackUnit::Nam1 || u == RackUnit::Nam2;
}

// ===========================================================================
// Global BUILD layout constants (900x600 logical canvas)
// ===========================================================================
inline constexpr float kCanvasW = 900.f;
inline constexpr float kCanvasH = 600.f;
inline constexpr float kMarginX = 8.f;
inline constexpr float kWorkspaceTop = 52.f;
inline constexpr float kWorkspaceBot = 558.f; // Leaves 42px for 24px footer + 16px keyboard hint + 2px top gap
inline constexpr float kFooterH = 24.f;
inline constexpr float kHintH = 16.f;

inline constexpr float kMonolithW = 326.f;
inline constexpr float kColGap = 6.f;
inline constexpr float kRightRailW = 92.f;

inline constexpr float kRackHeaderH = 22.f;
inline constexpr float kRackUnitCollapsedH = 34.f;
inline constexpr float kRackGap = 3.f;
inline constexpr float kRackSectionExtraGap = 4.f;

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

inline DrawerSlots ComputeDrawerSlots(const Rect& drawer, int knobCount, bool hasSubRow)
{
  DrawerSlots s;
  s.knobCount = std::clamp(knobCount, 1, 6);
  const float innerL = drawer.L + 10.f;
  const float innerR = drawer.R - 10.f;
  const float innerW = std::max(40.f, innerR - innerL);

  const float labelH = 16.f;
  const float valueH = 16.f;
  const float knobDiam = (s.knobCount >= 6) ? 50.f : 56.f;
  s.knobDiam = knobDiam;

  const float colW = std::min(78.f, innerW / static_cast<float>(s.knobCount));
  const float rowW = colW * static_cast<float>(s.knobCount);
  const float rowL = drawer.MW() - rowW * 0.5f;

  const float stackH = labelH + knobDiam + 2.f + valueH;
  const float subH = 34.f;
  const float subGap = 12.f;
  const float totalH = hasSubRow ? (stackH + subGap + subH) : stackH;
  const float topY = drawer.MH() - totalH * 0.5f;

  const float labelTop = topY;
  const float knobTop = labelTop + labelH;
  const float valueTop = knobTop + knobDiam + 2.f;

  for (int i = 0; i < s.knobCount; ++i)
  {
    const float cx = rowL + (static_cast<float>(i) + 0.5f) * colW;
    const float halfLbl = std::min(40.f, colW * 0.5f + 2.f);
    s.labelRects[static_cast<size_t>(i)] = {cx - halfLbl, labelTop, cx + halfLbl, labelTop + labelH};
    s.knobRects[static_cast<size_t>(i)] = {cx - knobDiam * 0.5f, knobTop, cx + knobDiam * 0.5f, knobTop + knobDiam};
    s.valueRects[static_cast<size_t>(i)] = {cx - 32.f, valueTop, cx + 32.f, valueTop + valueH};
  }

  const float subTop = valueTop + valueH + subGap;
  const float pillH = 26.f;
  const float pillTop = subTop + (subH - pillH) * 0.5f;
  const float pillW = std::min(240.f, innerW - 24.f);
  s.subPillRect = {drawer.MW() - pillW * 0.5f, pillTop, drawer.MW() + pillW * 0.5f, pillTop + pillH};

  const float swW = 60.f;
  const float lblW = 92.f;
  const float pairW = swW + 4.f + lblW;
  const float pairGap = 24.f;
  const float leftStart = drawer.MW() - pairW - pairGap * 0.5f;
  const float rightStart = drawer.MW() + pairGap * 0.5f;
  s.subToggleLeftSwitch = {leftStart, subTop, leftStart + swW, subTop + subH};
  s.subToggleLeftLabel = {leftStart + swW + 4.f, subTop, leftStart + pairW, subTop + subH};
  s.subToggleRightSwitch = {rightStart, subTop, rightStart + swW, subTop + subH};
  s.subToggleRightLabel = {rightStart + swW + 4.f, subTop, rightStart + pairW, subTop + subH};

  const float singleStart = drawer.MW() - pairW * 0.5f;
  s.subToggleSingleSwitch = {singleStart, subTop, singleStart + swW, subTop + subH};
  s.subToggleSingleLabel = {singleStart + swW + 4.f, subTop, singleStart + pairW, subTop + subH};

  return s;
}

struct RackGeometry
{
  Rect bounds{};
  Rect preHeader{};
  Rect preLockBtn{};
  Rect preStoreBtn{};
  Rect postHeader{};
  Rect postLockBtn{};
  Rect postStoreBtn{};
  std::array<Rect, kRackUnitCount> unitRects{};
  std::array<Rect, kRackUnitCount> headerRects{};
  std::array<Rect, kRackUnitCount> bypassRects{};
  std::array<Rect, kRackUnitCount> iconRects{};
  std::array<Rect, kRackUnitCount> nameRects{};
  std::array<Rect, kRackUnitCount> modeAreaRects{};
  std::array<Rect, kRackUnitCount> telemetryRects{};
  std::array<Rect, kRackUnitCount> chevronRects{};
  Rect expandedDrawerRect{};
  Rect collapsedSpaceRect{};
  RackUnit expandedUnit = RackUnit::Delay;

  Rect ModePillRect(RackUnit u, int modeIdx) const
  {
    const int count = RackUnitModeCount(u);
    if (count <= 0 || modeIdx < 0 || modeIdx >= count)
      return {};
    const Rect& area = modeAreaRects[static_cast<size_t>(u)];
    const float gap = 3.f;
    const float pillW = (count == 4) ? 38.f : ((count == 3) ? 46.f : 56.f);
    const float pillH = 20.f;
    const float top = area.MH() - pillH * 0.5f;
    const float left = area.L + static_cast<float>(modeIdx) * (pillW + gap);
    return {left, top, std::min(area.R, left + pillW), top + pillH};
  }

  Rect CaptureChipRect(RackUnit u) const
  {
    if (!RackUnitHasCapturePicker(u))
      return {};
    const Rect& area = modeAreaRects[static_cast<size_t>(u)];
    const float chipH = 22.f;
    const float top = area.MH() - chipH * 0.5f;
    return {area.L, top, area.R - 4.f, top + chipH};
  }
};

inline RackGeometry ComputeRackGeometry(const Rect& rackBounds, RackUnit expanded)
{
  RackGeometry g;
  g.bounds = rackBounds;
  g.expandedUnit = IsValidRackUnit(expanded) ? expanded : RackUnit::None;

  const bool hasExpanded = IsValidRackUnit(g.expandedUnit);
  const float fixedH = 2.f * kRackHeaderH + 7.f * kRackUnitCollapsedH + 9.f * kRackGap + kRackSectionExtraGap;
  const float expandedH = std::max(kRackUnitCollapsedH + 110.f, rackBounds.H() - fixedH);

  float y = rackBounds.T;

  // PRE section header
  g.preHeader = {rackBounds.L, y, rackBounds.R, y + kRackHeaderH};
  g.preLockBtn = {rackBounds.R - 88.f, y + 2.f, rackBounds.R - 4.f, y + kRackHeaderH - 2.f};
  g.preStoreBtn = {g.preLockBtn.L - 82.f, y + 2.f, g.preLockBtn.L - 5.f, y + kRackHeaderH - 2.f};
  y = g.preHeader.B + kRackGap;

  auto placeUnit = [&](int idx) {
    const bool isExp = hasExpanded && (idx == static_cast<int>(g.expandedUnit));
    const float h = isExp ? expandedH : kRackUnitCollapsedH;
    const Rect uRect{rackBounds.L, y, rackBounds.R, y + h};
    const Rect hRect{rackBounds.L, y, rackBounds.R, y + kRackUnitCollapsedH};
    g.unitRects[static_cast<size_t>(idx)] = uRect;
    g.headerRects[static_cast<size_t>(idx)] = hRect;

    const float cy = hRect.MH();
    g.bypassRects[static_cast<size_t>(idx)] = {hRect.L + 7.f, cy - 7.f, hRect.L + 33.f, cy + 7.f};
    g.iconRects[static_cast<size_t>(idx)] = {hRect.L + 39.f, cy - 10.f, hRect.L + 59.f, cy + 10.f};
    g.nameRects[static_cast<size_t>(idx)] = {hRect.L + 64.f, hRect.T, hRect.L + 118.f, hRect.B};
    g.modeAreaRects[static_cast<size_t>(idx)] = {hRect.L + 120.f, hRect.T, hRect.L + 284.f, hRect.B};
    g.chevronRects[static_cast<size_t>(idx)] = {hRect.R - 20.f, hRect.T, hRect.R - 4.f, hRect.B};
    g.telemetryRects[static_cast<size_t>(idx)] = {
      hRect.L + 288.f, hRect.T, g.chevronRects[static_cast<size_t>(idx)].L - 4.f, hRect.B};

    if (isExp)
      g.expandedDrawerRect = {uRect.L + 2.f, hRect.B + 1.f, uRect.R - 2.f, uRect.B - 2.f};

    y = uRect.B + kRackGap;
  };

  for (int i = 0; i < 4; ++i)
    placeUnit(i);

  y += kRackSectionExtraGap;

  // POST section header
  g.postHeader = {rackBounds.L, y, rackBounds.R, y + kRackHeaderH};
  g.postLockBtn = {rackBounds.R - 88.f, y + 2.f, rackBounds.R - 4.f, y + kRackHeaderH - 2.f};
  g.postStoreBtn = {g.postLockBtn.L - 82.f, y + 2.f, g.postLockBtn.L - 5.f, y + kRackHeaderH - 2.f};
  y = g.postHeader.B + kRackGap;

  for (int i = 4; i < 8; ++i)
    placeUnit(i);

  if (!hasExpanded && y + 16.f < rackBounds.B)
    g.collapsedSpaceRect = {rackBounds.L, y + 4.f, rackBounds.R, rackBounds.B};

  return g;
}

struct AtlasGeometry
{
  Rect bounds{};
  Rect mapRect{};
  std::array<Rect, volum::kAmpCount> jewelRects{};
  std::array<Rect, volum::kAmpCount> labelRects{};
  Rect dossierCard{};
  Rect dossierArt{};
  Rect dossierLaneToggle{};
  Rect dossierChRow{};
  Rect dossierPinA{};
  Rect dossierPinB{};
  Rect dossierEditBtn{};
  Rect customTray{};
  Rect customHeader{};
  Rect customAddBtn{};
  Rect customList{};
  Rect auditionBar{};
  Rect auditionHoldBtn{};
  Rect auditionStorePreBtn{};
  Rect auditionStorePostBtn{};
  std::array<Rect, kRackUnitCount> auditionChips{};
};

inline AtlasGeometry ComputeAtlasGeometry(const Rect& atlasBounds)
{
  AtlasGeometry a;
  a.bounds = atlasBounds;

  const float audH = 58.f;
  const float topBot = atlasBounds.B - audH - 6.f;
  const float dossierW = 242.f;

  a.mapRect = {atlasBounds.L, atlasBounds.T, atlasBounds.R - dossierW - 6.f, topBot};

  // Place all 15 factory jewels inside the map with generous edge margins so
  // no jewel or nameplate ever collides with the X/Y axis labels or frame.
  const float padL = 48.f;
  const float padR = 44.f;
  const float padT = 38.f;
  const float padB = 48.f;
  const float innerW = std::max(40.f, a.mapRect.W() - padL - padR);
  const float innerH = std::max(40.f, a.mapRect.H() - padT - padB);
  const float jewelSz = 34.f;

  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    const auto& meta = volum::atlas::kAmpMeta[static_cast<size_t>(i)];
    const float cx = a.mapRect.L + padL + meta.atlasX * innerW;
    const float cy = a.mapRect.T + padT + meta.atlasY * innerH;
    a.jewelRects[static_cast<size_t>(i)] = {
      cx - jewelSz * 0.5f, cy - jewelSz * 0.5f, cx + jewelSz * 0.5f, cy + jewelSz * 0.5f};
    a.labelRects[static_cast<size_t>(i)] = {
      cx - 46.f, cy + jewelSz * 0.5f + 2.f, cx + 46.f, cy + jewelSz * 0.5f + 16.f};
  }

  const float rightL = a.mapRect.R + 6.f;
  const float dossierH = 216.f;
  a.dossierCard = {rightL, atlasBounds.T, atlasBounds.R, atlasBounds.T + dossierH};
  a.dossierArt = {a.dossierCard.L + 8.f, a.dossierCard.T + 8.f, a.dossierCard.R - 8.f, a.dossierCard.T + 74.f};
  a.dossierLaneToggle = {a.dossierArt.R - 108.f, a.dossierArt.T + 4.f, a.dossierArt.R - 4.f, a.dossierArt.T + 22.f};
  a.dossierChRow = {a.dossierCard.L + 8.f, a.dossierCard.T + 150.f, a.dossierCard.R - 8.f, a.dossierCard.T + 174.f};

  const float btnY = a.dossierCard.B - 32.f;
  const float btnH = 24.f;
  const float btnL = a.dossierCard.L + 8.f;
  const float btnR = a.dossierCard.R - 8.f;
  const float btnGap = 5.f;
  const float pinW = 58.f;
  a.dossierPinA = {btnL, btnY, btnL + pinW, btnY + btnH};
  a.dossierPinB = {a.dossierPinA.R + btnGap, btnY, a.dossierPinA.R + btnGap + pinW, btnY + btnH};
  a.dossierEditBtn = {a.dossierPinB.R + btnGap, btnY, btnR, btnY + btnH};

  a.customTray = {rightL, a.dossierCard.B + 6.f, atlasBounds.R, topBot};
  a.customHeader = {a.customTray.L + 6.f, a.customTray.T + 4.f, a.customTray.R - 6.f, a.customTray.T + 28.f};
  a.customAddBtn = {a.customHeader.R - 56.f, a.customHeader.T + 2.f, a.customHeader.R, a.customHeader.B - 2.f};
  a.customList = {a.customTray.L + 6.f, a.customHeader.B + 4.f, a.customTray.R - 6.f, a.customTray.B - 6.f};

  a.auditionBar = {atlasBounds.L, topBot + 6.f, atlasBounds.R, atlasBounds.B};
  a.auditionHoldBtn = {a.auditionBar.L + 7.f, a.auditionBar.T + 7.f, a.auditionBar.L + 105.f, a.auditionBar.T + 31.f};
  a.auditionStorePreBtn = {
    a.auditionBar.L + 7.f, a.auditionBar.T + 34.f, a.auditionBar.L + 54.f, a.auditionBar.B - 6.f};
  a.auditionStorePostBtn = {
    a.auditionBar.L + 58.f, a.auditionBar.T + 34.f, a.auditionBar.L + 105.f, a.auditionBar.B - 6.f};

  const float chipsL = a.auditionHoldBtn.R + 8.f;
  const float chipsR = a.auditionBar.R - 7.f;
  const float chipGap = 4.f;
  const float chipW = (chipsR - chipsL - 7.f * chipGap) / 8.f;
  for (int i = 0; i < kRackUnitCount; ++i)
  {
    const float cl = chipsL + static_cast<float>(i) * (chipW + chipGap);
    a.auditionChips[static_cast<size_t>(i)] = {cl, a.auditionBar.T + 7.f, cl + chipW, a.auditionBar.B - 7.f};
  }

  return a;
}

struct BuildBGeometry
{
  // Header (y = 0..46, aligned with LayoutHeaderChrome)
  Rect headerPlate{};
  Rect logo{};
  Rect pivot{};
  Rect pivotAtlas{};
  Rect pivotRack{};
  Rect compareAB{};
  Rect presetBar{};

  // Left Amp Monolith (Live Rack mode)
  Rect monolith{};
  Rect hero{};
  Rect identityBar{};
  Rect identityAtlasBtn{};
  Rect chCabPanel{};
  Rect chLabel{};
  Rect chStepper{};
  Rect speakerRow{};
  Rect ampKnobPanel{};
  std::array<Rect, 6> ampKnobLabels{};
  std::array<Rect, 6> ampKnobRects{};
  std::array<Rect, 6> ampKnobValues{};
  Rect ampNoiseGateSwitch{};
  Rect ampNoiseGateLabel{};
  Rect ampEqSwitch{};
  Rect ampEqLabel{};
  Rect gainCompass{};

  // Center-Right Live Rack
  RackGeometry rack{};

  // 2D Sonic Atlas (covers Monolith + Rack when Atlas is open)
  AtlasGeometry atlas{};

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

inline BuildBGeometry ComputeBuildBGeometry(const Rect& bounds, RackUnit expanded = RackUnit::Delay)
{
  BuildBGeometry g;
  const auto chrome = volum::LayoutHeaderChrome(178.f, bounds.R, bounds.T);

  // Header controls on the exact same optical band [inkT..inkB] as PLAY/BUILD & tools.
  g.headerPlate = {bounds.L, bounds.T, bounds.R, chrome.plateB};
  g.logo = {bounds.L + 10.f, bounds.T + 4.f, bounds.L + 84.f, chrome.plateB - 4.f};
  g.pivot = {bounds.L + 90.f, chrome.inkT, bounds.L + 252.f, chrome.inkB};
  const float pivotMid = g.pivot.L + 84.f;
  g.pivotAtlas = {g.pivot.L + 2.f, g.pivot.T + 2.f, pivotMid, g.pivot.B - 2.f};
  g.pivotRack = {pivotMid + 2.f, g.pivot.T + 2.f, g.pivot.R - 2.f, g.pivot.B - 2.f};
  g.compareAB = {g.pivot.R + 6.f, chrome.inkT, g.pivot.R + 148.f, chrome.inkB};
  g.presetBar = {g.compareAB.R + 8.f, chrome.inkT, chrome.toggleL - 10.f, chrome.inkB};

  const float wsT = bounds.T + kWorkspaceTop;
  const float wsB = bounds.T + kWorkspaceBot;

  // Far-right Signal & Master Rail
  g.rightRail = {bounds.R - kMarginX - kRightRailW, wsT, bounds.R - kMarginX, wsB};
  const float masterH = 166.f;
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

  g.holdPedalsBtn = {g.signalCard.L + 6.f, g.signalCard.B - 60.f, g.signalCard.R - 6.f, g.signalCard.B - 6.f};

  // Left Amp Monolith
  const float monoL = bounds.L + kMarginX;
  const float monoR = monoL + kMonolithW;
  g.monolith = {monoL, wsT, monoR, wsB};

  g.hero = {monoL, wsT, monoR, wsT + 156.f};
  g.identityBar = {monoL, g.hero.B + 4.f, monoR, g.hero.B + 34.f};
  g.identityAtlasBtn = {g.identityBar.R - 60.f, g.identityBar.T + 4.f, g.identityBar.R - 5.f, g.identityBar.B - 4.f};

  g.chCabPanel = {monoL, g.identityBar.B + 4.f, monoR, g.identityBar.B + 64.f};
  g.chLabel = {monoL + 6.f, g.chCabPanel.T + 4.f, monoL + 36.f, g.chCabPanel.T + 28.f};
  g.chStepper = {monoL + 38.f, g.chCabPanel.T + 4.f, monoR - 6.f, g.chCabPanel.T + 28.f};
  g.speakerRow = {monoL + 2.f, g.chCabPanel.T + 31.f, monoR - 2.f, g.chCabPanel.B - 3.f};

  g.gainCompass = {monoL, wsB - 40.f, monoR, wsB};
  g.ampKnobPanel = {monoL, g.chCabPanel.B + 4.f, monoR, g.gainCompass.T - 4.f};

  // 2x3 Amp Knobs: [INPUT, GATE, BASS] on row 1, [MID, TREBLE, OUTPUT] on row 2
  const float kPanelPadX = 8.f;
  const float colW = (g.ampKnobPanel.W() - 2.f * kPanelPadX) / 3.f;
  const float knobDiam = 44.f;
  const float lblH = 14.f;
  const float valH = 14.f;
  const float rowTops[2] = {g.ampKnobPanel.T + 4.f, g.ampKnobPanel.T + 84.f};
  for (int i = 0; i < 6; ++i)
  {
    const int row = i / 3;
    const int col = i % 3;
    const float cx = g.ampKnobPanel.L + kPanelPadX + (static_cast<float>(col) + 0.5f) * colW;
    const float rt = rowTops[row];
    g.ampKnobLabels[static_cast<size_t>(i)] = {cx - 44.f, rt, cx + 44.f, rt + lblH};
    g.ampKnobRects[static_cast<size_t>(i)] = {
      cx - knobDiam * 0.5f, rt + lblH, cx + knobDiam * 0.5f, rt + lblH + knobDiam};
    g.ampKnobValues[static_cast<size_t>(i)] = {
      cx - 34.f, rt + lblH + knobDiam + 1.f, cx + 34.f, rt + lblH + knobDiam + 1.f + valH};
  }

  // Bottom toggles inside ampKnobPanel (34px slide-switch height so handle bitmap never clips)
  const float swH = 34.f;
  const float swW = 58.f;
  const float swY = g.ampKnobPanel.B - swH - 3.f;
  const float ngX = g.ampKnobPanel.L + 16.f;
  const float eqX = g.ampKnobPanel.L + 196.f;
  g.ampNoiseGateSwitch = {ngX, swY, ngX + swW, swY + swH};
  g.ampNoiseGateLabel = {ngX + swW + 4.f, swY, ngX + swW + 90.f, swY + swH};
  g.ampEqSwitch = {eqX, swY, eqX + swW, swY + swH};
  g.ampEqLabel = {eqX + swW + 4.f, swY, eqX + swW + 44.f, swY + swH};

  // Center-Right 8-Unit Live Studio Rack
  const Rect rackBounds{monoR + kColGap, wsT, g.rightRail.L - kColGap, wsB};
  g.rack = ComputeRackGeometry(rackBounds, expanded);

  // Full 2D Sonic Atlas (spans Monolith + Rack; Right Rail stays visible)
  const Rect atlasBounds{monoL, wsT, g.rightRail.L - kColGap, wsB};
  g.atlas = ComputeAtlasGeometry(atlasBounds);

  // Bottom Status Footer + Keyboard Hint (24px + 16px = 40px at bottom)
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

} // namespace volum::build_b
