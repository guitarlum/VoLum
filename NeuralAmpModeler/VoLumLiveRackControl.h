#pragma once

// VoLumLiveRackControl.h — Center-Right 8-Unit Live Studio Rack for Entry B.
//
// Shows ALL 8 effects (PRE: Pitch, Comp, NAM 1, NAM 2; POST: Chorus, Delay,
// Reverb, Tremolo) simultaneously with:
//   - 1-click bypass LED toggles
//   - cached 20x20 effect motif thumbnails (DrawEffectMotif)
//   - inline 1-click mode pills (TRANS|OCT, CLS|WRP|CLR|ENS, DIG|ANA|REV,
//     HALL|PLATE|OKTA, OPT|BIAS|HARM)
//   - inline 1-click teal NAM 1 / NAM 2 capture chips
//   - live numeric telemetry per effect
//   - 1 expanded full-size knob drawer (real NAMKnobControl/toggles sit on top)
//   - per-section LOCK PRE / LOCK POST + conditional teal STORE TO AMP buttons
//
// Equality-gated SyncState() guarantees zero repaints during silent idle.

#include "VoLumBuildBChrome.h"
#include "VoLumBuildBLayout.h"
#include "VoLumColorHelpers.h"
#include "VoLumSecondPress.h"
#include "VoLumTriptychMotifs.h"

#include <array>
#include <cmath>
#include <functional>
#include <string>

namespace volum::build_b
{

struct RackUnitSnapshot
{
  bool active = false;
  int modeIdx = 0;
  std::string captureName;
  bool captureLoaded = false;
  std::string telemetry;

  bool operator==(const RackUnitSnapshot& o) const
  {
    return active == o.active && modeIdx == o.modeIdx && captureName == o.captureName
           && captureLoaded == o.captureLoaded && telemetry == o.telemetry;
  }
  bool operator!=(const RackUnitSnapshot& o) const { return !(*this == o); }
};

struct RackSnapshot
{
  RackUnit expanded = RackUnit::Delay;
  bool preLocked = false;
  bool preDirty = false;
  bool postLocked = false;
  bool postDirty = false;
  std::array<RackUnitSnapshot, kRackUnitCount> units{};

  bool operator==(const RackSnapshot& o) const
  {
    return expanded == o.expanded && preLocked == o.preLocked && preDirty == o.preDirty && postLocked == o.postLocked
           && postDirty == o.postDirty && units == o.units;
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
    default: return EVoLumEffectFocus::DELAY;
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
    default: return RackUnit::Delay;
  }
}

} // namespace volum::build_b

class VoLumLiveRackControl : public IControl
{
public:
  using ExpandCallback = std::function<void(volum::build_b::RackUnit unit)>;
  using BypassCallback = std::function<void(volum::build_b::RackUnit unit)>;
  using ModeCallback = std::function<void(volum::build_b::RackUnit unit, int modeIdx)>;
  using CaptureMenuCallback = std::function<void(volum::build_b::RackUnit unit, const IRECT& anchor)>;
  using LockCallback = std::function<void(bool isPre)>;
  using StoreCallback = std::function<void(bool isPre)>;
  using HeadlineDragCallback = std::function<void(volum::build_b::RackUnit unit, float deltaNorm, int phase)>;

  struct Callbacks
  {
    ExpandCallback onExpand;
    BypassCallback onToggleBypass;
    ModeCallback onSelectMode;
    CaptureMenuCallback onOpenCaptureMenu;
    LockCallback onToggleLock;
    StoreCallback onStore;
    HeadlineDragCallback onDragHeadline;
  };

  VoLumLiveRackControl(const IRECT& bounds, Callbacks cbs)
  : IControl(bounds)
  , mCbs(std::move(cbs))
  {
    mGeom = volum::build_b::ComputeRackGeometry(volum::build_b::FromRect(bounds), mSnap.expanded);
  }

  void SyncState(const volum::build_b::RackSnapshot& snap)
  {
    if (mSnap == snap)
      return;
    const bool expandedChanged = (mSnap.expanded != snap.expanded);
    mSnap = snap;
    if (expandedChanged)
      mGeom = volum::build_b::ComputeRackGeometry(volum::build_b::FromRect(mRECT), mSnap.expanded);
    SetDirty(false);
  }

  const volum::build_b::RackGeometry& Geometry() const { return mGeom; }

  void OnResize() override
  {
    mGeom = volum::build_b::ComputeRackGeometry(volum::build_b::FromRect(mRECT), mSnap.expanded);
  }

  void OnRescale() override
  {
    for (auto& l : mMotifLayers)
      l = nullptr;
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::build_b;

    // Build all 16 cached motif layers (8 active + 8 dimmed) BEFORE any clip region changes.
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      const auto& st = mSnap.units[static_cast<size_t>(i)];
      const bool sounding = RackUnitHasCapturePicker(u) ? (st.active && st.captureLoaded) : st.active;
      const size_t slot = static_cast<size_t>(sounding ? i : (i + kRackUnitCount));
      if (!g.CheckLayer(mMotifLayers[slot]))
      {
        const IRECT buildR(0.f, 0.f, 20.f, 20.f);
        g.StartLayer(this, buildR);
        DrawEffectMotif(g, buildR, EffectFocusForRackUnit(u), !sounding, 0);
        mMotifLayers[slot] = g.EndLayer();
      }
    }

    // Section headers: PRE & POST
    DrawSectionHeader(g, mGeom.preHeader.As<IRECT>(), mGeom.preLockBtn.As<IRECT>(), mGeom.preStoreBtn.As<IRECT>(),
                      "PRE  |  BEFORE AMP", mSnap.preLocked, mSnap.preDirty, true);
    DrawSectionHeader(g, mGeom.postHeader.As<IRECT>(), mGeom.postLockBtn.As<IRECT>(), mGeom.postStoreBtn.As<IRECT>(),
                      "POST  |  AFTER AMP & CAB", mSnap.postLocked, mSnap.postDirty, false);

    // Draw all 8 rack units
    for (int i = 0; i < kRackUnitCount; ++i)
      DrawUnit(g, static_cast<RackUnit>(i));

    // When all drawers are collapsed, draw a subtle recessed studio bay prompt
    if (!IsValidRackUnit(mSnap.expanded) && !mGeom.collapsedSpaceRect.Empty())
    {
      const IRECT sp = mGeom.collapsedSpaceRect.As<IRECT>();
      DrawInsetWell(g, sp, 4.f);
      g.DrawRoundRect(IColor(42, 200, 162, 78), sp, 4.f, nullptr, 1.f);
      DrawCornerAccent(g, sp.L + 4.f, sp.T + 4.f, 8.f, false, false, IColor(72, 200, 162, 78));
      DrawCornerAccent(g, sp.R - 4.f, sp.T + 4.f, 8.f, true, false, IColor(72, 200, 162, 78));
      DrawCornerAccent(g, sp.L + 4.f, sp.B - 4.f, 8.f, false, true, IColor(72, 200, 162, 78));
      DrawCornerAccent(g, sp.R - 4.f, sp.B - 4.f, 8.f, true, true, IColor(72, 200, 162, 78));
      g.DrawText(IText(10.5f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                 "ALL RACK DRAWERS COLLAPSED", IRECT(sp.L + 10.f, sp.MH() - 16.f, sp.R - 10.f, sp.MH() + 2.f));
      g.DrawText(IText(9.5f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle),
                 "Click any rack row to expand controls, or drag its readout to nudge",
                 IRECT(sp.L + 10.f, sp.MH() + 2.f, sp.R - 10.f, sp.MH() + 20.f));
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    using namespace volum::build_b;
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);

    if (mGeom.preLockBtn.Contains(x, y))
    {
      if (mCbs.onToggleLock)
        mCbs.onToggleLock(true);
      return;
    }
    if (mSnap.preLocked && mSnap.preDirty && mGeom.preStoreBtn.Contains(x, y))
    {
      if (mCbs.onStore)
        mCbs.onStore(true);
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
      if (mCbs.onStore)
        mCbs.onStore(false);
      return;
    }

    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      const Rect& hr = mGeom.headerRects[static_cast<size_t>(i)];
      if (!hr.Contains(x, y))
        continue;

      // 1. Bypass toggle pill (never changes which unit is expanded)
      if (mGeom.bypassRects[static_cast<size_t>(i)].Contains(x, y))
      {
        if (mCbs.onToggleBypass)
          mCbs.onToggleBypass(u);
        return;
      }

      // 2. Inline mode pills (selects mode + expands unit)
      const int mc = RackUnitModeCount(u);
      for (int m = 0; m < mc; ++m)
      {
        if (mGeom.ModePillRect(u, m).Contains(x, y))
        {
          if (mCbs.onSelectMode)
            mCbs.onSelectMode(u, m);
          return;
        }
      }

      // 3. Inline NAM 1 / NAM 2 capture picker chip
      if (RackUnitHasCapturePicker(u))
      {
        const Rect chip = mGeom.CaptureChipRect(u);
        if (chip.Contains(x, y))
        {
          if (mCbs.onOpenCaptureMenu)
            mCbs.onOpenCaptureMenu(u, chip.As<IRECT>());
          return;
        }
      }

      // 4. Direct one-axis drag on telemetry readout (plain click still expands/collapses)
      if (mGeom.telemetryRects[static_cast<size_t>(i)].Contains(x, y))
      {
        mDragTelUnit = u;
        mDragTelStartX = x;
        mDragTelStartY = y;
        mDragTelLastX = x;
        mDragTelLastY = y;
        mDragTelMoved = false;
        return;
      }

      // 5. Anywhere else on unit header: toggle expand / collapse cleanly
      if (mCbs.onExpand)
        mCbs.onExpand((u == mSnap.expanded) ? RackUnit::None : u);
      return;
    }
  }

  void OnMouseDrag(float x, float y, float, float, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    if (!IsValidRackUnit(mDragTelUnit))
      return;
    if (!mDragTelMoved)
    {
      const float dist = std::hypot(x - mDragTelStartX, y - mDragTelStartY);
      if (dist < 3.f)
        return;
      mDragTelMoved = true;
      if (mCbs.onDragHeadline)
        mCbs.onDragHeadline(mDragTelUnit, 0.f, 0);
    }
    const float deltaPx = (x - mDragTelLastX) - (y - mDragTelLastY);
    mDragTelLastX = x;
    mDragTelLastY = y;
    const float sens = mod.S ? (1.f / 540.f) : (1.f / 160.f);
    if (mCbs.onDragHeadline && std::fabs(deltaPx) > 0.01f)
      mCbs.onDragHeadline(mDragTelUnit, deltaPx * sens, 1);
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    using namespace volum::build_b;
    if (!IsValidRackUnit(mDragTelUnit))
      return;
    const RackUnit u = mDragTelUnit;
    const bool moved = mDragTelMoved;
    mDragTelUnit = RackUnit::None;
    mDragTelMoved = false;
    if (moved)
    {
      if (mCbs.onDragHeadline)
        mCbs.onDragHeadline(u, 0.f, 2);
    }
    else if (mCbs.onExpand)
    {
      mCbs.onExpand((u == mSnap.expanded) ? RackUnit::None : u);
    }
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    if (!mSecondPress.Take())
      return;
    // Allow rapid double-clicking on bypass toggles and lock buttons; swallow elsewhere.
    if (mGeom.preLockBtn.Contains(x, y) || mGeom.postLockBtn.Contains(x, y))
    {
      OnMouseDown(x, y, mod);
      return;
    }
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      if (mGeom.bypassRects[static_cast<size_t>(i)].Contains(x, y))
      {
        OnMouseDown(x, y, mod);
        return;
      }
    }
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const HoverTarget next = HitHover(x, y);
    if (next == mHover)
      return;
    mHover = next;
    UpdateTooltipForHover();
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
    Bypass,
    ModePill,
    CaptureChip,
    Telemetry,
    Header
  };

  struct HoverTarget
  {
    HoverKind kind = HoverKind::None;
    int unit = -1;
    int pill = -1;
    bool operator==(const HoverTarget& o) const { return kind == o.kind && unit == o.unit && pill == o.pill; }
  };

  HoverTarget HitHover(float x, float y) const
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

    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      if (!mGeom.headerRects[static_cast<size_t>(i)].Contains(x, y))
        continue;
      if (mGeom.bypassRects[static_cast<size_t>(i)].Contains(x, y))
        return {HoverKind::Bypass, i, -1};
      const int mc = RackUnitModeCount(u);
      for (int m = 0; m < mc; ++m)
        if (mGeom.ModePillRect(u, m).Contains(x, y))
          return {HoverKind::ModePill, i, m};
      if (RackUnitHasCapturePicker(u) && mGeom.CaptureChipRect(u).Contains(x, y))
        return {HoverKind::CaptureChip, i, -1};
      if (mGeom.telemetryRects[static_cast<size_t>(i)].Contains(x, y))
        return {HoverKind::Telemetry, i, -1};
      return {HoverKind::Header, i, -1};
    }
    return {};
  }

  void UpdateTooltipForHover()
  {
    using namespace volum::build_b;
    switch (mHover.kind)
    {
      case HoverKind::PreLock:
        SetTooltip(mSnap.preLocked ? "Unlock PRE pedals (restore per-amp memory on switch)"
                                   : "Lock PRE pedals (hold current PRE settings across amp changes)");
        break;
      case HoverKind::PreStore: SetTooltip("Store current locked PRE settings into this amp's memory"); break;
      case HoverKind::PostLock:
        SetTooltip(mSnap.postLocked ? "Unlock POST pedals (restore per-amp memory on switch)"
                                    : "Lock POST pedals (hold current POST settings across amp changes)");
        break;
      case HoverKind::PostStore: SetTooltip("Store current locked POST settings into this amp's memory"); break;
      case HoverKind::Bypass: SetTooltip("Toggle pedal ON / OFF"); break;
      case HoverKind::ModePill: SetTooltip("Switch effect mode and open drawer"); break;
      case HoverKind::CaptureChip: SetTooltip("Load or swap pre-amp NAM pedal capture"); break;
      case HoverKind::Telemetry:
        SetTooltip("Drag left/right or up/down to nudge main parameter; click to expand/collapse");
        break;
      case HoverKind::Header:
        SetTooltip((mHover.unit == static_cast<int>(mSnap.expanded)) ? "Collapse pedal drawer"
                                                                     : "Expand pedal controls in live rack");
        break;
      default: SetTooltip(""); break;
    }
  }

  void DrawSectionHeader(IGraphics& g, const IRECT& bar, const IRECT& lockBtn, const IRECT& storeBtn, const char* title,
                         bool locked, bool dirty, bool isPre)
  {
    g.FillRoundRect(IColor(180, 15, 16, 23), bar, 3.f);
    g.DrawLine(locked ? VoLumColors::GOLD : VoLumColors::DIVIDER, bar.L + 2.f, bar.B, bar.R - 2.f, bar.B);

    const IRECT lblR(bar.L + 8.f, bar.T, (locked && dirty ? storeBtn.L : lockBtn.L) - 6.f, bar.B);
    g.DrawText(
      IText(10.5f, locked ? VoLumColors::GOLD : VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle),
      title, IRECT(lblR.L, lblR.T + 1.f, lblR.R, lblR.B));

    // Conditional teal STORE button when section is locked and modified
    if (locked && dirty)
    {
      const bool hov = (mHover.kind == (isPre ? HoverKind::PreStore : HoverKind::PostStore));
      g.FillRoundRect(hov ? IColor(96, 48, 125, 118) : IColor(62, 48, 125, 118), storeBtn, 3.f);
      g.DrawRoundRect(VoLumColors::TEAL, storeBtn, 3.f, nullptr, hov ? 1.25f : 1.f);
      const IRECT iconR(storeBtn.L + 4.f, storeBtn.T + 2.f, storeBtn.L + 16.f, storeBtn.B - 2.f);
      volum::build_b::glyphs::DrawSaveDiskGlyph(g, iconR, VoLumColors::TEAL);
      g.DrawText(IText(9.5f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "STORE",
                 IRECT(iconR.R + 2.f, storeBtn.T + 1.f, storeBtn.R - 3.f, storeBtn.B));
    }

    // Lock toggle button
    const bool hovLock = (mHover.kind == (isPre ? HoverKind::PreLock : HoverKind::PostLock));
    const IColor lFill = locked ? VoLumColors::SEL_BG : (hovLock ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK);
    const IColor lBorder = locked ? VoLumColors::GOLD : (hovLock ? VoLumColors::GOLD_DIM : VoLumColors::BTN_OFF_BORDER);
    g.FillRoundRect(lFill, lockBtn, 3.f);
    g.DrawRoundRect(lBorder, lockBtn, 3.f, nullptr, (locked || hovLock) ? 1.15f : 0.9f);
    const IRECT padR(lockBtn.L + 4.f, lockBtn.T + 2.f, lockBtn.L + 16.f, lockBtn.B - 2.f);
    volum::build_b::glyphs::DrawPadlock(g, padR, locked, locked ? VoLumColors::GOLD : IColor(255, 152, 142, 128));
    g.DrawText(
      IText(9.5f, locked ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
      locked ? "LOCKED" : (isPre ? "LOCK PRE" : "LOCK POST"),
      IRECT(padR.R + 1.f, lockBtn.T + 1.f, lockBtn.R - 2.f, lockBtn.B));
  }

  void DrawUnit(IGraphics& g, volum::build_b::RackUnit u)
  {
    using namespace volum::build_b;
    const size_t idx = static_cast<size_t>(u);
    const auto& st = mSnap.units[idx];
    const bool expanded = (u == mSnap.expanded);
    const bool isNamSlot = RackUnitHasCapturePicker(u);
    const bool sounding = isNamSlot ? (st.active && st.captureLoaded) : st.active;
    const bool armedEmpty = isNamSlot && st.active && !st.captureLoaded;
    const bool hovHeader = (mHover.unit == static_cast<int>(idx)
                            && (mHover.kind == HoverKind::Header || mHover.kind == HoverKind::Telemetry));
    const IRECT unitR = mGeom.unitRects[idx].As<IRECT>();
    const IRECT hdrR = mGeom.headerRects[idx].As<IRECT>();

    // Rack unit plate
    if (expanded)
    {
      FillVGradient(g, unitR, IColor(255, 25, 25, 34), IColor(255, 14, 14, 21));
      const IColor expBorder = sounding ? (isNamSlot ? VoLumColors::TEAL : VoLumColors::SEL_BORDER)
                                        : (armedEmpty ? VoLumColors::TEAL_DIM : VoLumColors::GOLD_DIM);
      g.DrawRoundRect(expBorder, unitR, 4.f, nullptr, 1.25f);
    }
    else
    {
      FillVGradient(g, unitR, hovHeader ? IColor(255, 26, 26, 36) : IColor(255, 20, 20, 28), IColor(255, 13, 13, 20));
      const IColor border = sounding ? (isNamSlot ? IColor(145, 91, 196, 196) : IColor(135, 232, 168, 92))
                                     : (armedEmpty ? IColor(88, 91, 196, 196)
                                                   : (hovHeader ? VoLumColors::GOLD_DIM : IColor(48, 200, 162, 78)));
      g.DrawRoundRect(border, unitR, 3.5f, nullptr, 1.f);
    }

    // Active status accent bar on left edge (sounding = solid glow, armed-empty = hollow dashed cue)
    if (sounding)
    {
      const IColor barCol = isNamSlot ? VoLumColors::TEAL : VoLumColors::AMBER;
      g.FillRoundRect(barCol, IRECT(unitR.L + 1.f, unitR.T + 3.f, unitR.L + 4.f, unitR.B - 3.f), 1.5f);
    }
    else if (armedEmpty)
    {
      g.DrawRect(
        VoLumColors::TEAL_DIM, IRECT(unitR.L + 1.5f, unitR.T + 6.f, unitR.L + 3.5f, unitR.B - 6.f), nullptr, 1.f);
    }

    // 1. Bypass LED pill (armed-empty renders a distinct hollow ring rather than glowing solid LED)
    {
      const IRECT br = mGeom.bypassRects[idx].As<IRECT>();
      const bool hovByp = (mHover.kind == HoverKind::Bypass && mHover.unit == static_cast<int>(idx));
      const float cr = br.H() * 0.5f;
      const IColor onCol = isNamSlot ? VoLumColors::TEAL : VoLumColors::AMBER;
      if (sounding)
      {
        g.FillRoundRect(onCol.WithOpacity(0.32f), br, cr);
        g.DrawRoundRect(onCol, br, cr, nullptr, hovByp ? 1.35f : 1.05f);
        g.FillCircle(onCol, br.R - cr, br.MH(), br.H() * 0.34f);
      }
      else if (armedEmpty)
      {
        g.FillRoundRect(VoLumColors::WELL_DARK, br, cr);
        g.DrawRoundRect(hovByp ? VoLumColors::TEAL : VoLumColors::TEAL_DIM, br, cr, nullptr, hovByp ? 1.3f : 1.f);
        g.DrawCircle(VoLumColors::TEAL_DIM, br.R - cr, br.MH(), br.H() * 0.32f, nullptr, 1.3f);
      }
      else
      {
        g.FillRoundRect(VoLumColors::WELL_DARK, br, cr);
        g.DrawRoundRect(
          hovByp ? VoLumColors::GOLD_DIM : IColor(90, 180, 165, 140), br, cr, nullptr, hovByp ? 1.3f : 1.f);
        g.FillCircle(IColor(255, 110, 106, 98), br.L + cr, br.MH(), br.H() * 0.34f);
      }
    }

    // 2. Cached 20x20 motif icon (dimmed when bypassed OR armed-empty)
    {
      const IRECT iconR = mGeom.iconRects[idx].As<IRECT>();
      const size_t layerIdx = static_cast<size_t>(sounding ? idx : (idx + kRackUnitCount));
      if (mMotifLayers[layerIdx] && g.CheckLayer(mMotifLayers[layerIdx]))
        g.DrawFittedLayer(mMotifLayers[layerIdx], iconR, nullptr);
    }

    // 3. Unit name
    {
      const IRECT nameR = mGeom.nameRects[idx].As<IRECT>();
      const IColor nameCol = (sounding || expanded) ? VoLumColors::TEXT_BRIGHT
                                                    : (armedEmpty ? VoLumColors::TEAL_DIM : VoLumColors::CREAM_DIM);
      g.DrawText(IText(11.f, nameCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle), RackUnitName(u),
                 IRECT(nameR.L, nameR.T + 1.f, nameR.R, nameR.B));
    }

    // 4. Inline Mode Pills OR NAM Capture Picker Chip
    const int modeCount = RackUnitModeCount(u);
    if (modeCount > 0)
    {
      for (int m = 0; m < modeCount; ++m)
      {
        const IRECT pr = mGeom.ModePillRect(u, m).As<IRECT>();
        const bool isSel = (st.modeIdx == m);
        const bool isHov =
          (mHover.kind == HoverKind::ModePill && mHover.unit == static_cast<int>(idx) && mHover.pill == m);
        IColor ink = isHov ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM;
        if (isSel && sounding)
        {
          DrawVoLumSelection(g, pr, true, isHov, VoLumSelectionStyle::AmberPicker, 3.f, 0.5f);
          ink = SelectionInkColor(VoLumSelectionStyle::AmberPicker, true);
        }
        else if (isSel)
        {
          // Bypassed row: muted selected pill so active bypass lamps dominate visual hierarchy.
          g.FillRoundRect(isHov ? IColor(48, 232, 168, 92) : IColor(28, 200, 162, 78), pr, 3.f);
          g.DrawRoundRect(isHov ? VoLumColors::GOLD : IColor(108, 200, 162, 78), pr, 3.f, nullptr, 0.9f);
          ink = isHov ? VoLumColors::TEXT_BRIGHT : IColor(225, 206, 178, 132);
        }
        else
        {
          g.FillRoundRect(isHov ? VoLumColors::SEL_BG_SOFT : IColor(175, 12, 13, 19), pr, 3.f);
          g.DrawRoundRect(isHov ? VoLumColors::GOLD_DIM : IColor(48, 200, 162, 78), pr, 3.f, nullptr, 0.8f);
        }
        g.DrawText(IText(9.5f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), RackUnitModeShortLabel(u, m),
                   IRECT(pr.L, pr.T + 1.f, pr.R, pr.B));
      }
    }
    else if (isNamSlot)
    {
      const IRECT chip = mGeom.CaptureChipRect(u).As<IRECT>();
      const bool hovChip = (mHover.kind == HoverKind::CaptureChip && mHover.unit == static_cast<int>(idx));
      const IColor chipFill = (st.captureLoaded && st.active)
                                ? IColor(54, 48, 125, 118)
                                : (st.captureLoaded ? IColor(28, 48, 125, 118) : VoLumColors::WELL_DARK);
      const IColor chipBorder =
        hovChip ? VoLumColors::TEAL
                : ((st.captureLoaded && st.active) ? VoLumColors::TEAL
                                                   : (armedEmpty ? VoLumColors::TEAL_DIM : IColor(68, 91, 196, 196)));
      g.FillRoundRect(chipFill, chip, 3.f);
      g.DrawRoundRect(chipBorder, chip, 3.f, nullptr, hovChip ? 1.25f : 1.f);
      const std::string chipLbl = st.captureLoaded && !st.captureName.empty()
                                    ? st.captureName
                                    : (armedEmpty ? "Armed (Pick NAM)" : "Pick NAM...");
      const IText chipTxt(10.f, st.captureLoaded ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL_DIM, "Josefin-Bold",
                          EAlign::Near, EVAlign::Middle);
      const IRECT textR(chip.L + 6.f, chip.T + 1.f, chip.R - 16.f, chip.B);
      const std::string fit = FitTextToWidth(mCaptureMemos[idx], g, chipTxt, chipLbl.c_str(), textR.W());
      g.DrawText(chipTxt, fit.c_str(), textR);
      volum::build_b::glyphs::DrawChevron(
        g, IRECT(chip.R - 14.f, chip.T, chip.R - 3.f, chip.B), true, VoLumColors::TEAL_DIM, 1.2f);
    }

    // 5. Live telemetry readout (also a 1-axis direct drag handle!)
    {
      const IRECT telR = mGeom.telemetryRects[idx].As<IRECT>();
      const bool hovTel = (mHover.kind == HoverKind::Telemetry && mHover.unit == static_cast<int>(idx))
                          || (mDragTelUnit == u && mDragTelMoved);
      if (hovTel)
      {
        const IRECT pill(telR.L, telR.T + 5.f, telR.R, telR.B - 5.f);
        g.FillRoundRect(IColor(32, 200, 162, 78), pill, 3.f);
        g.DrawRoundRect(IColor(110, 200, 162, 78), pill, 3.f, nullptr, 0.85f);
      }
      const std::string telStr = armedEmpty ? "Empty" : st.telemetry;
      const IColor telCol =
        hovTel ? VoLumColors::TEXT_BRIGHT
               : (sounding ? VoLumColors::GOLD : (armedEmpty ? VoLumColors::TEAL_DIM : VoLumColors::CREAM_DIM));
      const IText telTxt(10.f, telCol, "Josefin-Sans", EAlign::Far, EVAlign::Middle);
      const std::string fit = FitTextToWidth(mTelemetryMemos[idx], g, telTxt, telStr.c_str(), telR.W() - 4.f);
      g.DrawText(telTxt, fit.c_str(), IRECT(telR.L, telR.T + 1.f, telR.R - 2.f, telR.B));
    }

    // 6. Expand/collapse chevron
    {
      const IRECT chevR = mGeom.chevronRects[idx].As<IRECT>();
      volum::build_b::glyphs::DrawChevron(
        g, chevR, expanded, expanded ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, 1.5f);
    }

    // 7. Expanded drawer well (real knobs/toggles/pills are positioned inside this rect)
    if (expanded)
    {
      const IRECT drawer = mGeom.expandedDrawerRect.As<IRECT>();
      g.DrawLine(VoLumColors::DIVIDER, hdrR.L + 6.f, hdrR.B, hdrR.R - 6.f, hdrR.B);
      DrawInsetWell(g, drawer, 3.f);
      DrawCornerAccent(g, drawer.L + 3.f, drawer.T + 3.f, 7.f, false, false, IColor(90, 200, 162, 78));
      DrawCornerAccent(g, drawer.R - 3.f, drawer.T + 3.f, 7.f, true, false, IColor(90, 200, 162, 78));
      DrawCornerAccent(g, drawer.L + 3.f, drawer.B - 3.f, 7.f, false, true, IColor(90, 200, 162, 78));
      DrawCornerAccent(g, drawer.R - 3.f, drawer.B - 3.f, 7.f, true, true, IColor(90, 200, 162, 78));
    }
  }

  volum::build_b::RackSnapshot mSnap;
  volum::build_b::RackGeometry mGeom;
  Callbacks mCbs;
  HoverTarget mHover;
  volum::build_b::RackUnit mDragTelUnit = volum::build_b::RackUnit::None;
  float mDragTelStartX = 0.f;
  float mDragTelStartY = 0.f;
  float mDragTelLastX = 0.f;
  float mDragTelLastY = 0.f;
  bool mDragTelMoved = false;
  std::array<ILayerPtr, volum::build_b::kRackUnitCount * 2> mMotifLayers;
  std::array<volum::textfit::Memo, volum::build_b::kRackUnitCount> mCaptureMemos;
  std::array<volum::textfit::Memo, volum::build_b::kRackUnitCount> mTelemetryMemos;
  volum::ui::SecondPressGate mSecondPress;
};
