#pragma once

// VoLumLiveRackControl.h -- Stationary 9-Module Horizontal Signal Board and
// Stationary Studio Sculpt Console chrome for Entry B Round 4
// (The Sonic Atlas & Studio Board).
//
// Zero vertical jumping: all 8 PRE/POST pedal tiles and the center AMP bridge
// tile stay locked at 100% invariant coordinates regardless of which unit is
// selected in the Sculpt Console below.
//
// Performance: all 16 effect motif icons (8 small + 8 large, lit & dimmed) are
// cached in NanoVG layers (StartLayer/EndLayer) with OnResize/OnRescale rebuild,
// and SyncState() is strictly equality-gated for 0 idle repaints.

#include "VoLumBuildBChrome.h"
#include "VoLumBuildBLayout.h"
#include "VoLumColorHelpers.h"
#include "VoLumSecondPress.h"
#include "VoLumTriptychMotifs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>

namespace volum::build_b
{

struct SheetParamCell
{
  std::string label;
  std::string value;
  float norm = 0.f; // [0..1] for visual brass level bar
  bool hasBar = true;

  bool operator==(const SheetParamCell& o) const
  {
    return label == o.label && value == o.value && std::fabs(norm - o.norm) < 1e-4f && hasBar == o.hasBar;
  }
  bool operator!=(const SheetParamCell& o) const { return !(*this == o); }
};

struct RackUnitState
{
  bool active = false;
  int modeIdx = 0;
  bool captureLoaded = false;
  std::string captureName;
  std::string faderValue; // Short value displayed over the tile's brass micro-fader
  float faderNorm = 0.f; // [0..1] bar fill for tile micro-fader
  int sheetParamCount = 0;
  std::array<SheetParamCell, 6> sheetParams{};

  bool operator==(const RackUnitState& o) const
  {
    return active == o.active && modeIdx == o.modeIdx && captureLoaded == o.captureLoaded
           && captureName == o.captureName && faderValue == o.faderValue && std::fabs(faderNorm - o.faderNorm) < 1e-4f
           && sheetParamCount == o.sheetParamCount && sheetParams == o.sheetParams;
  }
  bool operator!=(const RackUnitState& o) const { return !(*this == o); }
};

struct RackSnapshot
{
  RackUnit expanded = RackUnit::None; // None = AMP focused in Sculpt Console
  bool preLocked = false;
  bool preDirty = false;
  bool postLocked = false;
  bool postDirty = false;
  bool dualActive = false;
  bool supportFocused = false;
  std::string ampShortName;
  std::string ampChCabSummary;
  std::string dualHeaderSummary;
  std::array<RackUnitState, kRackUnitCount> units{};

  bool operator==(const RackSnapshot& o) const
  {
    return expanded == o.expanded && preLocked == o.preLocked && preDirty == o.preDirty && postLocked == o.postLocked
           && postDirty == o.postDirty && dualActive == o.dualActive && supportFocused == o.supportFocused
           && ampShortName == o.ampShortName && ampChCabSummary == o.ampChCabSummary
           && dualHeaderSummary == o.dualHeaderSummary && units == o.units;
  }
  bool operator!=(const RackSnapshot& o) const { return !(*this == o); }
};

inline EVoLumEffectFocus EffectFocusForRackUnit(RackUnit u)
{
  switch (u)
  {
    case RackUnit::Pitch: return EVoLumEffectFocus::PITCH;
    case RackUnit::Comp: return EVoLumEffectFocus::COMP;
    case RackUnit::Nam1: return EVoLumEffectFocus::PRE_NAM1;
    case RackUnit::Nam2: return EVoLumEffectFocus::PRE_NAM2;
    case RackUnit::Chorus: return EVoLumEffectFocus::CHORUS;
    case RackUnit::Delay: return EVoLumEffectFocus::DELAY;
    case RackUnit::Reverb: return EVoLumEffectFocus::REVERB;
    case RackUnit::Tremolo: return EVoLumEffectFocus::TREMOLO;
    default: return EVoLumEffectFocus::AMP;
  }
}

inline RackUnit RackUnitForEffectFocus(EVoLumEffectFocus f)
{
  switch (f)
  {
    case EVoLumEffectFocus::PITCH: return RackUnit::Pitch;
    case EVoLumEffectFocus::COMP: return RackUnit::Comp;
    case EVoLumEffectFocus::PRE_NAM1: return RackUnit::Nam1;
    case EVoLumEffectFocus::PRE_NAM2: return RackUnit::Nam2;
    case EVoLumEffectFocus::CHORUS: return RackUnit::Chorus;
    case EVoLumEffectFocus::DELAY: return RackUnit::Delay;
    case EVoLumEffectFocus::REVERB: return RackUnit::Reverb;
    case EVoLumEffectFocus::TREMOLO: return RackUnit::Tremolo;
    default: return RackUnit::None;
  }
}

} // namespace volum::build_b

class VoLumLiveRackControl : public IControl
{
public:
  struct Callbacks
  {
    std::function<void(volum::build_b::RackUnit unit)> onToggleBypass;
    std::function<void(volum::build_b::RackUnit unit, int modeIdx)> onSelectMode;
    std::function<void(volum::build_b::RackUnit unit, const IRECT& anchor)> onOpenCapture;
    std::function<void(volum::build_b::RackUnit unit)> onFocusUnit; // None => focus AMP
    std::function<void(bool isPre)> onToggleLock;
    std::function<void(bool isPre)> onStoreSection;
    std::function<void(volum::build_b::RackUnit unit, float deltaNorm, int phase)> onDragHeadline;
  };

  VoLumLiveRackControl(const IRECT& bounds, const volum::build_b::RackGeometry& geom, Callbacks cbs)
  : IControl(bounds)
  , mGeom(geom)
  , mCbs(std::move(cbs))
  {
  }

  void SyncState(const volum::build_b::RackSnapshot& snap)
  {
    if (mSnap == snap)
      return;
    mSnap = snap;
    mGeom.expandedUnit = snap.expanded;
    SetDirty(false);
  }

  const volum::build_b::RackGeometry& Geometry() const { return mGeom; }

  void OnResize() override { InvalidateMotifLayers(); }
  void OnRescale() override { InvalidateMotifLayers(); }

  void Draw(IGraphics& g) override
  {
    using namespace volum::build_b;

    // Build cached motif layers BEFORE drawing (never inside a clip).
    EnsureLargeMotifLayer(g);

    // 1. Section headers above the Stationary 9-Module Signal Board
    DrawSectionRail(g, true);
    DrawAmpRail(g);
    DrawSectionRail(g, false);

    // 2. 4 PRE stationary tiles -> AMP core tile -> 4 POST stationary tiles
    for (int i = 0; i < 4; ++i)
      DrawEffectTile(g, static_cast<RackUnit>(i));
    DrawSignalArrow(g, mGeom.unitRects[3].R, mGeom.ampTileRect.L, mGeom.ampTileRect.MH());
    DrawAmpCoreTile(g);
    DrawSignalArrow(g, mGeom.ampTileRect.R, mGeom.unitRects[4].L, mGeom.ampTileRect.MH());
    for (int i = 4; i < 8; ++i)
      DrawEffectTile(g, static_cast<RackUnit>(i));

    // 3. Lower Stationary Studio Sculpt Console backdrop & left bay
    DrawSculptConsole(g);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    if (mod.R)
      return;

    // PRE / POST Lock & Store buttons
    if (mGeom.preLockBtn.Contains(x, y))
    {
      if (mCbs.onToggleLock)
        mCbs.onToggleLock(true);
      return;
    }
    if (mSnap.preLocked && mSnap.preDirty && mGeom.preStoreBtn.Contains(x, y))
    {
      if (mCbs.onStoreSection)
        mCbs.onStoreSection(true);
      return;
    }
    if (mGeom.postLockBtn.Contains(x, y))
    {
      if (mCbs.onToggleLock)
        mCbs.onToggleLock(false);
      return;
    }
    if (mSnap.postLocked && mSnap.postDirty && mGeom.postStoreBtn.Contains(x, y))
    {
      if (mCbs.onStoreSection)
        mCbs.onStoreSection(false);
      return;
    }

    // Center AMP core tile -> focus AMP in Sculpt Console
    if (mGeom.ampTileRect.Contains(x, y) || mGeom.ampRail.Contains(x, y))
    {
      if (mCbs.onFocusUnit)
        mCbs.onFocusUnit(RackUnit::None);
      return;
    }

    // Stationary 8 Effect Tiles
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      if (!mGeom.unitRects[static_cast<size_t>(i)].Contains(x, y))
        continue;

      // 1. Power LED toggle (never steals console focus)
      if (mGeom.bypassRects[static_cast<size_t>(i)].Contains(x, y))
      {
        if (mCbs.onToggleBypass)
          mCbs.onToggleBypass(u);
        return;
      }

      // 2. Capture chip (NAM 1/2) opens dropdown directly; Mode chip cycles mode directly
      if (mGeom.modeChipRects[static_cast<size_t>(i)].Contains(x, y))
      {
        if (RackUnitHasCapturePicker(u))
        {
          if (mCbs.onOpenCapture)
            mCbs.onOpenCapture(u, mGeom.modeChipRects[static_cast<size_t>(i)].As<IRECT>());
          return;
        }
        const int modeCount = RackUnitModeCount(u);
        if (modeCount > 0 && mCbs.onSelectMode)
        {
          const int curMode = mSnap.units[static_cast<size_t>(i)].modeIdx;
          mCbs.onSelectMode(u, (curMode + 1) % modeCount);
          return;
        }
      }

      // 3. Direct draggable brass micro-fader for signature param (e.g., Delay Time / Reverb Mix)
      if (mGeom.faderRects[static_cast<size_t>(i)].Contains(x, y))
      {
        mDragUnit = u;
        mDragStartX = x;
        mDragLastX = x;
        mDragMoved = false;
        if (mCbs.onDragHeadline)
          mCbs.onDragHeadline(u, 0.f, 0);
        return;
      }

      // 4. Anywhere else on tile selects unit in Sculpt Console below (zero row shift!)
      if (mCbs.onFocusUnit)
        mCbs.onFocusUnit(u);
      return;
    }

    // Lower Sculpt Console left identity bay (when an effect is focused)
    if (IsValidRackUnit(mSnap.expanded))
    {
      const RackUnit u = mSnap.expanded;
      if (mGeom.fxPowerBtn.Contains(x, y))
      {
        if (mCbs.onToggleBypass)
          mCbs.onToggleBypass(u);
        return;
      }
      if (RackUnitHasCapturePicker(u))
      {
        if (mGeom.ConsoleCaptureBtnRect().Contains(x, y))
        {
          if (mCbs.onOpenCapture)
            mCbs.onOpenCapture(u, mGeom.ConsoleCaptureBtnRect().As<IRECT>());
          return;
        }
      }
      else
      {
        const int modeCount = RackUnitModeCount(u);
        for (int m = 0; m < modeCount; ++m)
        {
          if (mGeom.ConsoleModePillRect(u, m).Contains(x, y))
          {
            if (mCbs.onSelectMode)
              mCbs.onSelectMode(u, m);
            return;
          }
        }
      }
    }
  }

  void OnMouseDrag(float x, float, float, float, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    if (!IsValidRackUnit(mDragUnit))
      return;
    const float dx = x - mDragLastX;
    if (std::fabs(x - mDragStartX) > 2.5f)
      mDragMoved = true;
    mDragLastX = x;
    if (mDragMoved && std::fabs(dx) > 0.f && mCbs.onDragHeadline)
    {
      const float scale = (mod.S || mod.C) ? 0.002f : 0.008f;
      mCbs.onDragHeadline(mDragUnit, dx * scale, 1);
    }
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    using namespace volum::build_b;
    if (!IsValidRackUnit(mDragUnit))
      return;
    const RackUnit u = mDragUnit;
    const bool moved = mDragMoved;
    mDragUnit = RackUnit::None;
    mDragMoved = false;
    if (mCbs.onDragHeadline)
      mCbs.onDragHeadline(u, 0.f, 2);
    if (!moved && mCbs.onFocusUnit)
      mCbs.onFocusUnit(u);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const HoverTarget next = HitTest(x, y);
    if (next == mHover)
      return;
    mHover = next;
    UpdateTooltip();
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    if (mHover.kind != HoverKind::None)
    {
      mHover = {};
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  enum class HoverKind
  {
    None,
    PreLock,
    PreStore,
    PostLock,
    PostStore,
    AmpTile,
    Bypass,
    ModeChip,
    Fader,
    TileBody,
    ConsolePower,
    ConsoleModePill,
    ConsoleCapture
  };

  struct HoverTarget
  {
    HoverKind kind = HoverKind::None;
    int unit = -1;
    int sub = -1;
    bool operator==(const HoverTarget& o) const { return kind == o.kind && unit == o.unit && sub == o.sub; }
  };

  void InvalidateMotifLayers()
  {
    for (auto& pair : mLargeMotifLayers)
    {
      pair[0] = nullptr;
      pair[1] = nullptr;
    }
  }

  void EnsureLargeMotifLayer(IGraphics& g)
  {
    using namespace volum::build_b;
    if (!IsValidRackUnit(mSnap.expanded))
      return;
    const int idx = static_cast<int>(mSnap.expanded);
    const auto& st = mSnap.units[static_cast<size_t>(idx)];
    const bool dimmed = !st.active || (RackUnitHasCapturePicker(mSnap.expanded) && !st.captureLoaded);
    const int slot = dimmed ? 1 : 0;
    auto& lyr = mLargeMotifLayers[static_cast<size_t>(idx)][static_cast<size_t>(slot)];
    if (g.CheckLayer(lyr))
      return;
    const IRECT r(0.f, 0.f, 56.f, 56.f);
    g.StartLayer(this, r);
    DrawEffectMotif(g, r, EffectFocusForRackUnit(mSnap.expanded), dimmed);
    lyr = g.EndLayer();
  }

  HoverTarget HitTest(float x, float y) const
  {
    using namespace volum::build_b;
    if (mGeom.preLockBtn.Contains(x, y))
      return {HoverKind::PreLock, -1, -1};
    if (mSnap.preLocked && mSnap.preDirty && mGeom.preStoreBtn.Contains(x, y))
      return {HoverKind::PreStore, -1, -1};
    if (mGeom.postLockBtn.Contains(x, y))
      return {HoverKind::PostLock, -1, -1};
    if (mSnap.postLocked && mSnap.postDirty && mGeom.postStoreBtn.Contains(x, y))
      return {HoverKind::PostStore, -1, -1};
    if (mGeom.ampTileRect.Contains(x, y))
      return {HoverKind::AmpTile, -1, -1};

    for (int i = 0; i < kRackUnitCount; ++i)
    {
      if (!mGeom.unitRects[static_cast<size_t>(i)].Contains(x, y))
        continue;
      if (mGeom.bypassRects[static_cast<size_t>(i)].Contains(x, y))
        return {HoverKind::Bypass, i, -1};
      if (mGeom.modeChipRects[static_cast<size_t>(i)].Contains(x, y))
        return {HoverKind::ModeChip, i, -1};
      if (mGeom.faderRects[static_cast<size_t>(i)].Contains(x, y))
        return {HoverKind::Fader, i, -1};
      return {HoverKind::TileBody, i, -1};
    }

    if (IsValidRackUnit(mSnap.expanded))
    {
      const RackUnit u = mSnap.expanded;
      if (mGeom.fxPowerBtn.Contains(x, y))
        return {HoverKind::ConsolePower, static_cast<int>(u), -1};
      if (RackUnitHasCapturePicker(u))
      {
        if (mGeom.ConsoleCaptureBtnRect().Contains(x, y))
          return {HoverKind::ConsoleCapture, static_cast<int>(u), -1};
      }
      else
      {
        const int n = RackUnitModeCount(u);
        for (int m = 0; m < n; ++m)
          if (mGeom.ConsoleModePillRect(u, m).Contains(x, y))
            return {HoverKind::ConsoleModePill, static_cast<int>(u), m};
      }
    }
    return {};
  }

  void UpdateTooltip()
  {
    using namespace volum::build_b;
    switch (mHover.kind)
    {
      case HoverKind::PreLock: SetTooltip("Lock PRE pedals across amp changes"); break;
      case HoverKind::PreStore: SetTooltip("Store locked PRE pedals into current amp"); break;
      case HoverKind::PostLock: SetTooltip("Lock POST effects across amp changes"); break;
      case HoverKind::PostStore: SetTooltip("Store locked POST effects into current amp"); break;
      case HoverKind::AmpTile: SetTooltip("Focus AMP tone stack, channel & cab in Sculpt Console"); break;
      case HoverKind::Bypass: SetTooltip("Toggle effect ON / BYPASS"); break;
      case HoverKind::ModeChip:
      {
        const auto u = static_cast<RackUnit>(mHover.unit);
        SetTooltip(RackUnitHasCapturePicker(u) ? "Choose or manage NAM pedal capture"
                                               : "Cycle effect mode (or open console below for direct pills)");
        break;
      }
      case HoverKind::Fader:
        SetTooltip("Drag horizontally to adjust primary control live; click to open full knobs below");
        break;
      case HoverKind::TileBody: SetTooltip("Focus effect in Sculpt Console below (stationary, no row shift)"); break;
      case HoverKind::ConsolePower: SetTooltip("Toggle effect ON / BYPASS"); break;
      case HoverKind::ConsoleModePill: SetTooltip("Switch effect mode"); break;
      case HoverKind::ConsoleCapture: SetTooltip("Choose or manage NAM pedal capture"); break;
      default: SetTooltip(""); break;
    }
  }

  void DrawSectionRail(IGraphics& g, bool isPre)
  {
    const IRECT rail = (isPre ? mGeom.preRail : mGeom.postRail).As<IRECT>();
    const IRECT lockR = (isPre ? mGeom.preLockBtn : mGeom.postLockBtn).As<IRECT>();
    const IRECT storeR = (isPre ? mGeom.preStoreBtn : mGeom.postStoreBtn).As<IRECT>();
    const bool locked = isPre ? mSnap.preLocked : mSnap.postLocked;
    const bool dirty = isPre ? mSnap.preDirty : mSnap.postDirty;
    const bool hovLock = (mHover.kind == (isPre ? HoverKind::PreLock : HoverKind::PostLock));
    const bool hovStore = (mHover.kind == (isPre ? HoverKind::PreStore : HoverKind::PostStore));

    g.DrawText(IText(10.f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle),
               isPre ? "PRE CHAIN" : "POST CHAIN", IRECT(rail.L + 2.f, rail.T, rail.L + 110.f, rail.B));

    const float lineR = (locked && dirty) ? (storeR.L - 6.f) : (lockR.L - 6.f);
    if (lineR > rail.L + 84.f)
      g.DrawLine(VoLumColors::DIVIDER, rail.L + 82.f, rail.MH(), lineR, rail.MH());

    if (locked && dirty)
    {
      g.FillRoundRect(hovStore ? VoLumColors::SEL_BG : IColor(28, 232, 168, 92), storeR, 2.5f);
      g.DrawRoundRect(VoLumColors::AMBER, storeR, 2.5f, nullptr, 1.f);
      g.DrawText(IText(10.f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "STORE",
                 IRECT(storeR.L, storeR.T + 0.5f, storeR.R, storeR.B));
    }

    g.FillRoundRect(
      locked ? VoLumColors::SEL_BG : (hovLock ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK), lockR, 2.5f);
    g.DrawRoundRect(locked ? VoLumColors::GOLD : (hovLock ? VoLumColors::GOLD_DIM : VoLumColors::FRAME), lockR, 2.5f,
                    nullptr, locked ? 1.1f : 0.85f);
    volum::build_b::glyphs::DrawPadlock(g, IRECT(lockR.L + 4.f, lockR.T + 2.f, lockR.L + 16.f, lockR.B - 2.f), locked,
                                        locked ? VoLumColors::GOLD : VoLumColors::CREAM_DIM);
    g.DrawText(
      IText(10.f, locked ? VoLumColors::GOLD : VoLumColors::CREAM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
      locked ? "LOCKED" : "LOCK", IRECT(lockR.L + 15.f, lockR.T + 0.5f, lockR.R - 2.f, lockR.B));
  }

  void DrawAmpRail(IGraphics& g)
  {
    const IRECT rail = mGeom.ampRail.As<IRECT>();
    const bool focused = !volum::build_b::IsValidRackUnit(mSnap.expanded);
    const IColor col = mSnap.dualActive ? VoLumColors::TEAL : (focused ? VoLumColors::GOLD : VoLumColors::GOLD_DIM);
    g.DrawText(IText(10.f, col, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
               mSnap.dualActive ? "DUAL AMP" : "AMP CORE", rail);
  }

  static void DrawSignalArrow(IGraphics& g, float x0, float x1, float cy)
  {
    const float mx = (x0 + x1) * 0.5f;
    g.DrawLine(VoLumColors::GOLD_DIM, x0 + 1.f, cy, x1 - 1.f, cy, nullptr, 1.3f);
    g.DrawLine(VoLumColors::GOLD, mx - 1.f, cy - 3.f, x1 - 1.f, cy, nullptr, 1.3f);
    g.DrawLine(VoLumColors::GOLD, mx - 1.f, cy + 3.f, x1 - 1.f, cy, nullptr, 1.3f);
  }

  void DrawAmpCoreTile(IGraphics& g)
  {
    const IRECT r = mGeom.ampTileRect.As<IRECT>();
    const bool focused = !volum::build_b::IsValidRackUnit(mSnap.expanded);
    const bool hovered = (mHover.kind == HoverKind::AmpTile);
    const IColor accent = mSnap.dualActive && mSnap.supportFocused ? VoLumColors::TEAL : VoLumColors::GOLD;

    DrawPanelDepth(g, r, 4.f);
    if (focused)
      g.FillRoundRect(IColor(32, accent.R, accent.G, accent.B), r, 4.f);
    else if (hovered)
      g.FillRoundRect(VoLumColors::SEL_BG_SOFT, r, 4.f);

    g.DrawRoundRect(
      focused ? accent : (hovered ? VoLumColors::GOLD_DIM : VoLumColors::FRAME), r, 4.f, nullptr, focused ? 1.6f : 1.f);
    if (focused)
    {
      // Bottom indicator tab linking into Sculpt Console
      g.FillRect(accent, IRECT(r.L + 16.f, r.B - 3.f, r.R - 16.f, r.B));
    }

    g.DrawText(
      IText(10.5f, focused ? VoLumColors::TEXT_BRIGHT : accent, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
      mSnap.dualActive ? (mSnap.supportFocused ? "SUPPORT" : "MAIN") : "AMP",
      IRECT(r.L + 4.f, r.T + 4.f, r.R - 4.f, r.T + 20.f));

    const IRECT nameR(r.L + 4.f, r.T + 21.f, r.R - 4.f, r.T + 38.f);
    const IText nameTxt(10.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string fitNm = FitTextToWidth(mAmpNameMemo, g, nameTxt, mSnap.ampShortName.c_str(), nameR.W());
    g.DrawText(nameTxt, fitNm.c_str(), nameR);

    const IRECT chR(r.L + 4.f, r.T + 41.f, r.R - 4.f, r.B - 6.f);
    const IText chTxt(10.f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string fitCh = FitTextToWidth(mAmpCabMemo, g, chTxt, mSnap.ampChCabSummary.c_str(), chR.W());
    g.DrawText(chTxt, fitCh.c_str(), chR);
  }

  void DrawEffectTile(IGraphics& g, volum::build_b::RackUnit u)
  {
    using namespace volum::build_b;
    const int idx = static_cast<int>(u);
    const auto& st = mSnap.units[static_cast<size_t>(idx)];
    const IRECT r = mGeom.unitRects[static_cast<size_t>(idx)].As<IRECT>();
    const IRECT bypR = mGeom.bypassRects[static_cast<size_t>(idx)].As<IRECT>();
    const IRECT nameR = mGeom.nameRects[static_cast<size_t>(idx)].As<IRECT>();
    const IRECT chipR = mGeom.modeChipRects[static_cast<size_t>(idx)].As<IRECT>();
    const IRECT fadR = mGeom.faderRects[static_cast<size_t>(idx)].As<IRECT>();

    const bool focused = (mSnap.expanded == u);
    const bool isNam = RackUnitHasCapturePicker(u);
    const bool armedEmpty = isNam && st.active && !st.captureLoaded;
    const bool sounding = isNam ? (st.active && st.captureLoaded) : st.active;
    const bool tileHov = (mHover.unit == idx);

    DrawPanelDepth(g, r, 4.f);
    if (focused)
      g.FillRoundRect(IColor(32, 200, 162, 78), r, 4.f);
    else if (sounding)
      g.FillRoundRect(IColor(16, 200, 162, 78), r, 4.f);
    else if (tileHov)
      g.FillRoundRect(VoLumColors::SEL_BG_SOFT, r, 4.f);

    const IColor border =
      focused
        ? VoLumColors::GOLD
        : (armedEmpty ? VoLumColors::AMBER
                      : (sounding ? VoLumColors::SEL_BORDER : (tileHov ? VoLumColors::GOLD_DIM : VoLumColors::FRAME)));
    g.DrawRoundRect(border, r, 4.f, nullptr, focused ? 1.55f : 1.f);
    if (focused)
      g.FillRect(VoLumColors::GOLD, IRECT(r.L + 14.f, r.B - 3.f, r.R - 14.f, r.B));

    // 1. Power LED button
    const bool bypHov = (mHover.kind == HoverKind::Bypass && mHover.unit == idx);
    const IColor ledCol = armedEmpty ? VoLumColors::AMBER : (sounding ? VoLumColors::GOLD : IColor(68, 200, 162, 78));
    g.FillRoundRect(
      sounding ? IColor(54, 200, 162, 78) : (bypHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK), bypR, 3.f);
    g.DrawRoundRect(
      sounding ? VoLumColors::GOLD : (bypHov ? VoLumColors::GOLD_DIM : VoLumColors::FRAME), bypR, 3.f, nullptr, 0.9f);
    g.FillCircle(ledCol, bypR.MW(), bypR.MH(), sounding ? 3.5f : 2.6f);

    // 2. Effect name (>= 10pt)
    g.DrawText(IText(10.f, sounding || focused ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold",
                     EAlign::Near, EVAlign::Middle),
               RackUnitName(u), IRECT(nameR.L + 1.f, nameR.T + 1.f, nameR.R, nameR.B));

    // 3. Mode chip OR Capture chip (1-click direct action!)
    const bool chipHov = (mHover.kind == HoverKind::ModeChip && mHover.unit == idx);
    std::string chipText;
    IColor chipBorder = VoLumColors::FRAME;
    IColor chipFill = VoLumColors::WELL_DARK;
    IColor chipInk = VoLumColors::CREAM;
    if (isNam)
    {
      chipText = st.captureLoaded ? st.captureName : "Load...";
      chipBorder =
        armedEmpty ? VoLumColors::AMBER : (st.captureLoaded ? VoLumColors::CUSTOM_ART_BRIGHT : VoLumColors::FRAME);
      chipFill = chipHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK;
      chipInk =
        armedEmpty ? VoLumColors::AMBER : (st.captureLoaded ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM);
    }
    else if (RackUnitModeCount(u) > 0)
    {
      chipText = RackUnitModeShortLabel(u, st.modeIdx);
      chipFill = sounding ? IColor(42, 232, 168, 92) : (chipHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK);
      chipBorder = sounding ? VoLumColors::AMBER : (chipHov ? VoLumColors::GOLD : VoLumColors::FRAME);
      chipInk = sounding ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM;
    }
    else
    {
      chipText = "OPTICAL";
      chipInk = sounding ? VoLumColors::GOLD : VoLumColors::CREAM_DIM;
    }

    g.FillRoundRect(chipFill, chipR, 2.5f);
    g.DrawRoundRect(chipHov ? VoLumColors::GOLD : chipBorder, chipR, 2.5f, nullptr, chipHov ? 1.15f : 0.85f);
    const IText chipTxt(10.f, chipInk, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string fitChip =
      FitTextToWidth(mChipMemos[static_cast<size_t>(idx)], g, chipTxt, chipText.c_str(), chipR.W() - 4.f);
    g.DrawText(chipTxt, fitChip.c_str(), IRECT(chipR.L + 2.f, chipR.T + 1.f, chipR.R - 2.f, chipR.B));

    // 4. Directly draggable brass micro-fader + live value readout (>= 10pt)
    const bool fadHov = (mHover.kind == HoverKind::Fader && mHover.unit == idx) || (mDragUnit == u);
    DrawInsetWell(g, fadR, 2.5f);
    const float fillW = std::clamp(st.faderNorm, 0.f, 1.f) * std::max(0.f, fadR.W() - 2.f);
    if (fillW > 1.f)
    {
      const IColor barCol = sounding ? IColor(92, 200, 162, 78) : IColor(38, 200, 162, 78);
      g.FillRoundRect(barCol, IRECT(fadR.L + 1.f, fadR.T + 1.f, fadR.L + 1.f + fillW, fadR.B - 1.f), 2.f);
    }
    g.DrawRoundRect(fadHov ? VoLumColors::GOLD : IColor(54, 200, 162, 78), fadR, 2.5f, nullptr, fadHov ? 1.1f : 0.8f);

    const IText valTxt(10.f, sounding || fadHov ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold",
                       EAlign::Center, EVAlign::Middle);
    const std::string fitVal =
      FitTextToWidth(mValMemos[static_cast<size_t>(idx)], g, valTxt, st.faderValue.c_str(), fadR.W() - 4.f);
    g.DrawText(valTxt, fitVal.c_str(), IRECT(fadR.L + 2.f, fadR.T + 0.5f, fadR.R - 2.f, fadR.B));
  }

  void DrawSculptConsole(IGraphics& g)
  {
    using namespace volum::build_b;
    const IRECT c = mGeom.consoleBounds.As<IRECT>();
    const bool isAmp = !IsValidRackUnit(mSnap.expanded);
    const bool supFocus = isAmp && mSnap.dualActive && mSnap.supportFocused;

    DrawPanelDepth(g, c, 4.f);
    const IColor frameCol = supFocus ? VoLumColors::TEAL : VoLumColors::FRAME;
    g.DrawRoundRect(frameCol, c, 4.f, nullptr, supFocus ? 1.35f : 1.f);
    DrawCornerAccent(g, c.L + 4.f, c.T + 4.f, 8.f, false, false, supFocus ? VoLumColors::TEAL : VoLumColors::CORNER);
    DrawCornerAccent(g, c.R - 4.f, c.T + 4.f, 8.f, true, false, supFocus ? VoLumColors::TEAL : VoLumColors::CORNER);
    DrawCornerAccent(g, c.L + 4.f, c.B - 4.f, 8.f, false, true, supFocus ? VoLumColors::TEAL : VoLumColors::CORNER);
    DrawCornerAccent(g, c.R - 4.f, c.B - 4.f, 8.f, true, true, supFocus ? VoLumColors::TEAL : VoLumColors::CORNER);

    if (isAmp)
    {
      // Vertical divider separating CH/Cab/Switches bay (left) from 6-knob console strip (right)
      const float divX = c.L + 345.f;
      g.DrawLine(VoLumColors::DIVIDER, divX, c.T + 10.f, divX, c.B - 10.f);

      // Subtle section divider above NG / EQ switches
      g.DrawLine(VoLumColors::DIVIDER, c.L + 14.f, c.B - 48.f, divX - 10.f, c.B - 48.f);

      // Console strip header above the 6 AMP knobs
      const IRECT hdr(divX + 10.f, c.T + 7.f, c.R - 12.f, c.T + 23.f);
      const char* stripTitle = supFocus ? "SUPPORT AMP TONE STACK  \xC2\xB7  GAIN & EQ"
                                        : (mSnap.dualActive ? "MAIN AMP TONE STACK  \xC2\xB7  GAIN & EQ"
                                                            : "AMP TONE STACK  \xC2\xB7  GAIN & EQ");
      g.DrawText(IText(10.f, supFocus ? VoLumColors::TEAL : VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Near,
                       EVAlign::Middle),
                 stripTitle, hdr);
      g.DrawLine(VoLumColors::DIVIDER, divX + 10.f, c.T + 24.f, c.R - 12.f, c.T + 24.f);
      return;
    }

    // Effect Sculpt Console: left identity + cached large motif + power + direct mode pills / capture picker
    const RackUnit u = mSnap.expanded;
    const int idx = static_cast<int>(u);
    const auto& st = mSnap.units[static_cast<size_t>(idx)];
    const bool isNam = RackUnitHasCapturePicker(u);
    const bool armedEmpty = isNam && st.active && !st.captureLoaded;
    const bool sounding = isNam ? (st.active && st.captureLoaded) : st.active;

    const float divX = mGeom.fxIdentityBay.R + 5.f;
    g.DrawLine(VoLumColors::DIVIDER, divX, c.T + 10.f, divX, c.B - 10.f);

    // Cached 56x56 effect motif inside recessed well
    const IRECT motifR = mGeom.fxMotifRect.As<IRECT>();
    DrawInsetWell(g, motifR, 4.f);
    g.DrawRoundRect(sounding ? VoLumColors::GOLD_DIM : VoLumColors::FRAME, motifR, 4.f, nullptr, 1.f);
    const int lyrSlot = sounding ? 0 : 1;
    auto& lyr = mLargeMotifLayers[static_cast<size_t>(idx)][static_cast<size_t>(lyrSlot)];
    if (lyr && g.CheckLayer(lyr))
      g.DrawFittedLayer(lyr, motifR.GetPadded(-3.f), nullptr);

    // Effect Title
    const IRECT titleR = mGeom.fxTitleRect.As<IRECT>();
    g.DrawText(
      IText(14.f, sounding ? VoLumColors::GOLD : VoLumColors::CREAM, "Josefin-Bold", EAlign::Near, EVAlign::Middle),
      RackUnitName(u), titleR);

    // Tactile Power Toggle Button
    const IRECT pwrR = mGeom.fxPowerBtn.As<IRECT>();
    const bool pwrHov = (mHover.kind == HoverKind::ConsolePower);
    g.FillRoundRect(
      armedEmpty ? IColor(68, 232, 168, 92)
                 : (st.active ? VoLumColors::SEL_BG : (pwrHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK)),
      pwrR, 3.f);
    g.DrawRoundRect(armedEmpty
                      ? VoLumColors::AMBER
                      : (st.active ? VoLumColors::GOLD : (pwrHov ? VoLumColors::GOLD_DIM : VoLumColors::FRAME)),
                    pwrR, 3.f, nullptr, (st.active || pwrHov) ? 1.25f : 1.f);
    g.FillCircle(armedEmpty ? VoLumColors::AMBER : (st.active ? VoLumColors::GOLD : IColor(72, 200, 162, 78)),
                 pwrR.L + 13.f, pwrR.MH(), 3.6f);
    g.DrawText(IText(10.5f, st.active ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold",
                     EAlign::Center, EVAlign::Middle),
               armedEmpty ? "EMPTY" : (st.active ? "ACTIVE" : "BYPASS"),
               IRECT(pwrR.L + 16.f, pwrR.T + 1.f, pwrR.R - 4.f, pwrR.B));

    // Bottom of left identity bay: Direct 1-click Mode Pills (SSOT AmberPicker) OR Capture Picker
    const IRECT modeArea = mGeom.fxModeArea.As<IRECT>();
    if (isNam)
    {
      const bool capHov = (mHover.kind == HoverKind::ConsoleCapture);
      g.FillRoundRect(capHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK, modeArea, 3.f);
      g.DrawRoundRect(
        capHov ? VoLumColors::GOLD : (st.captureLoaded ? VoLumColors::CUSTOM_ART_BRIGHT : VoLumColors::FRAME), modeArea,
        3.f, nullptr, capHov ? 1.25f : 1.f);
      const std::string lbl = st.captureLoaded ? st.captureName : "Choose NAM capture...";
      const IText capTxt(10.5f, st.captureLoaded ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold",
                         EAlign::Near, EVAlign::Middle);
      const std::string fitCap = FitTextToWidth(mConsoleCapMemo, g, capTxt, lbl.c_str(), modeArea.W() - 24.f);
      g.DrawText(capTxt, fitCap.c_str(), IRECT(modeArea.L + 8.f, modeArea.T + 1.f, modeArea.R - 18.f, modeArea.B));
      volum::build_b::glyphs::DrawChevron(
        g, IRECT(modeArea.R - 18.f, modeArea.T + 4.f, modeArea.R - 4.f, modeArea.B - 4.f), true, VoLumColors::GOLD);
    }
    else
    {
      const int modeCount = RackUnitModeCount(u);
      if (modeCount > 0)
      {
        for (int m = 0; m < modeCount; ++m)
        {
          const IRECT pr = mGeom.ConsoleModePillRect(u, m).As<IRECT>();
          const bool active = (st.modeIdx == m);
          const bool hov = (mHover.kind == HoverKind::ConsoleModePill && mHover.sub == m);
          DrawVoLumSelection(g, pr, active, hov, VoLumSelectionStyle::AmberPicker, 3.f, 0.f);
          if (!active)
            g.DrawRoundRect(hov ? VoLumColors::AMBER : VoLumColors::FRAME, pr, 3.f, nullptr, 0.85f);
          const IColor ink = SelectionInkColor(VoLumSelectionStyle::AmberPicker, active);
          g.DrawText(IText(10.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), RackUnitModeShortLabel(u, m),
                     IRECT(pr.L, pr.T + 1.f, pr.R, pr.B));
        }
      }
      else
      {
        g.DrawText(IText(10.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                   "1176 FET STUDIO COMPRESSOR", modeArea);
      }
    }
  }

  volum::build_b::RackGeometry mGeom;
  volum::build_b::RackSnapshot mSnap;
  Callbacks mCbs;
  HoverTarget mHover{};
  volum::build_b::RackUnit mDragUnit = volum::build_b::RackUnit::None;
  float mDragStartX = 0.f;
  float mDragLastX = 0.f;
  bool mDragMoved = false;
  std::array<std::array<ILayerPtr, 2>, volum::build_b::kRackUnitCount> mLargeMotifLayers{};
  std::array<volum::textfit::Memo, volum::build_b::kRackUnitCount> mChipMemos{};
  std::array<volum::textfit::Memo, volum::build_b::kRackUnitCount> mValMemos{};
  volum::textfit::Memo mAmpNameMemo;
  volum::textfit::Memo mAmpCabMemo;
  volum::textfit::Memo mConsoleCapMemo;
  volum::ui::SecondPressGate mSecondPress;
};
