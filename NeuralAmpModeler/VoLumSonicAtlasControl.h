#pragma once

// VoLumSonicAtlasControl.h -- Unified 3-mode Upper Centerpiece Stage for
// Entry B Round 4 (The Sonic Atlas & Studio Board):
//   1. StageMode::Atlas    (default): Always-live 2D Sonic Constellation Map (508x268)
//   2. StageMode::RigSheet (1-click): Full 8-effect 38-parameter directly editable Studio Patch Sheet (786x268)
//   3. StageMode::Vault    (1-click): Spacious 2-column 50-custom-amp gallery (508x268)
//
// Performance guarantees:
//   - Static 2D map grid + Art Deco compass arcs + all 15 factory fractal jewels
//     cached in mMapBaseLayer (never redrawn on mouse hover/sweeps!)
//   - Active control bounds track mapRect (508x268) in Atlas/Vault and stageBounds
//     (786x268) in RigSheet so Atlas hover sweeps never dirty Hero or Dossier!
//   - Rig Sheet caches its header and unchanged cards in NanoVG layers while an
//     actively dragged card draws directly (0 FBO churn during parameter drags).
//   - All 13 custom amp art styles cached in mCustomArtLayers
//   - Strict equality-gated SyncState() => 0 unsolicited idle repaints!

#include "VoLumAmpListScroll.h"
#include "VoLumBuildBChrome.h"
#include "VoLumBuildBLayout.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumKeyboardModel.h"
#include "VoLumLiveRackControl.h"
#include "VoLumSecondPress.h"
#include "VoLumSonicAtlasCatalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace volum::build_b
{

struct AtlasSnapshot
{
  StageMode stageMode = StageMode::Atlas;
  int activeFactoryIdx = 0;
  int activeCustomIdx = -1; // -1 => factory amp is active
  bool dualActive = false;
  bool supportFocused = false;
  int supportFactoryIdx = -1;
  int supportCustomIdx = -1;
  bool hasPinA = false;
  int pinAFactoryIdx = -1;
  std::string pinACustomId;
  bool hasPinB = false;
  int pinBFactoryIdx = -1;
  std::string pinBCustomId;
  std::vector<std::string> customIds;
  std::vector<std::string> customNames;
  std::vector<int> customArts;

  // Populated ONLY when stageMode == StageMode::RigSheet so dragging knobs in
  // Atlas/Vault mode never dirties this control.
  RackSnapshot rack{};

  bool operator==(const AtlasSnapshot& o) const
  {
    const bool baseEq = stageMode == o.stageMode && activeFactoryIdx == o.activeFactoryIdx
                        && activeCustomIdx == o.activeCustomIdx && dualActive == o.dualActive
                        && supportFocused == o.supportFocused && supportFactoryIdx == o.supportFactoryIdx
                        && supportCustomIdx == o.supportCustomIdx && hasPinA == o.hasPinA
                        && pinAFactoryIdx == o.pinAFactoryIdx && pinACustomId == o.pinACustomId && hasPinB == o.hasPinB
                        && pinBFactoryIdx == o.pinBFactoryIdx && pinBCustomId == o.pinBCustomId
                        && customIds == o.customIds && customNames == o.customNames && customArts == o.customArts;
    if (!baseEq)
      return false;
    return (stageMode == StageMode::RigSheet) ? (rack == o.rack) : true;
  }
  bool operator!=(const AtlasSnapshot& o) const { return !(*this == o); }
};

} // namespace volum::build_b

class VoLumSonicAtlasControl : public IControl
{
public:
  struct Callbacks
  {
    std::function<void(int factoryIdx)> onSelectFactory;
    std::function<void(int customIdx)> onSelectCustom;
    std::function<void()> onAddCustom;
    std::function<void(int customIdx)> onEditCustom;
    std::function<void(int customIdx)> onDeleteCustom;
    std::function<void(const volum::build_b::DossierHoverInfo& hover)> onHoverAmpChanged;
    std::function<void(volum::build_b::RackUnit unit)> onToggleFxBypass;
    std::function<void(volum::build_b::RackUnit unit, int modeIdx)> onSelectFxMode;
    std::function<void(volum::build_b::RackUnit unit, const IRECT& anchor)> onOpenFxCapture;
    std::function<void(volum::build_b::RackUnit unit)> onFocusFxUnit;
    std::function<void()> onCloseRigSheet;
    std::function<void(int paramIdx, float deltaNorm, int phase)> onSheetParamDrag;
    std::function<void(int paramIdx, bool isDelayRouting, int steps, bool fine)> onSheetParamWheel;
    std::function<void(int paramIdx, bool isDelayRouting)> onSheetParamReset;
    std::function<void(int paramIdx, bool isDelayRouting)> onSheetCellClick;
  };

  VoLumSonicAtlasControl(const IRECT& stageBounds, Callbacks cbs)
  : IControl(stageBounds)
  , mStageBounds(volum::build_b::FromRect(stageBounds))
  , mCbs(std::move(cbs))
  {
    mGeom = volum::build_b::ComputeAtlasGeometry(mStageBounds);
    SetTargetAndDrawRECTs(mGeom.mapRect.As<IRECT>());
  }

  // Keep control bounds tight to mapRect (508x268) in Atlas/Vault so hover
  // repaints never intersect Hero or Dossier, and expand to full stageBounds
  // (786x268) when Rig Sheet is active.
  void SetActiveBounds(const IRECT& fullStageBounds, bool rigSheet)
  {
    const auto nextStage = volum::build_b::FromRect(fullStageBounds);
    if (std::fabs(nextStage.L - mStageBounds.L) > 0.25f || std::fabs(nextStage.T - mStageBounds.T) > 0.25f
        || std::fabs(nextStage.R - mStageBounds.R) > 0.25f || std::fabs(nextStage.B - mStageBounds.B) > 0.25f)
    {
      mStageBounds = nextStage;
      mGeom = volum::build_b::ComputeAtlasGeometry(mStageBounds);
      InvalidateStaticLayers();
    }
    const IRECT target = rigSheet ? fullStageBounds : mGeom.mapRect.As<IRECT>();
    if (std::fabs(mRECT.L - target.L) > 0.25f || std::fabs(mRECT.T - target.T) > 0.25f
        || std::fabs(mRECT.R - target.R) > 0.25f || std::fabs(mRECT.B - target.B) > 0.25f)
    {
      SetTargetAndDrawRECTs(target);
    }
  }

  void SyncState(const volum::build_b::AtlasSnapshot& snap)
  {
    using namespace volum::build_b;
    if (mSnap == snap)
      return;
    const bool modeChanged = (mSnap.stageMode != snap.stageMode);
    const bool customCountChanged = (mSnap.customIds.size() != snap.customIds.size());

    if (modeChanged)
    {
      CancelActiveSheetDrag();
      mSheetHeaderLayer = nullptr;
      for (size_t i = 0; i < kRackUnitCount; ++i)
      {
        mSheetCardLayers[i] = nullptr;
        mSheetCardSkipCache[i] = false;
      }
    }
    else if (snap.stageMode == StageMode::RigSheet)
    {
      if (mSnap.rack.dualHeaderSummary != snap.rack.dualHeaderSummary)
        mSheetHeaderLayer = nullptr;
      for (int i = 0; i < kRackUnitCount; ++i)
      {
        const auto u = static_cast<RackUnit>(i);
        const bool focusChanged = ((mSnap.rack.expanded == u) != (snap.rack.expanded == u));
        if (focusChanged || mSnap.rack.units[static_cast<size_t>(i)] != snap.rack.units[static_cast<size_t>(i)])
        {
          mSheetCardLayers[static_cast<size_t>(i)] = nullptr;
          mSheetCardSkipCache[static_cast<size_t>(i)] = !focusChanged;
        }
      }
    }

    mSnap = snap;
    if (customCountChanged)
      ClampVaultScroll();
    if (modeChanged)
    {
      mHover = {};
      if (mCbs.onHoverAmpChanged)
        mCbs.onHoverAmpChanged({});
    }
    SetDirty(false);
  }

  void ScrollToRevealCustom(int idx)
  {
    if (idx < 0 || idx >= static_cast<int>(mSnap.customNames.size()))
      return;
    const int row = idx / volum::build_b::AtlasGeometry::kVaultCols;
    const float top = static_cast<float>(row) * kVaultRowH;
    const float bot = top + kVaultRowH;
    const float viewH = mGeom.vaultList.H();
    if (top < mScrollOffset)
      mScrollOffset = top;
    else if (bot > mScrollOffset + viewH)
      mScrollOffset = bot - viewH;
    ClampVaultScroll();
    SetDirty(false);
  }

  void OnResize() override
  {
    mGeom = volum::build_b::ComputeAtlasGeometry(mStageBounds);
    InvalidateStaticLayers();
    ClampVaultScroll();
  }

  void OnRescale() override
  {
    InvalidateStaticLayers();
    for (auto& l : mCustomArtLayers)
      l = nullptr;
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::build_b;

    // Build all NanoVG cached layers BEFORE setting any PathClipRegion.
    if (mSnap.stageMode == StageMode::Atlas)
      EnsureMapBaseLayer(g);
    else if (mSnap.stageMode == StageMode::Vault)
      EnsureCustomArtLayers(g);

    switch (mSnap.stageMode)
    {
      case StageMode::Atlas: DrawAtlasMap(g); break;
      case StageMode::RigSheet: DrawRigSheet(g); break;
      case StageMode::Vault: DrawCustomVault(g); break;
      default: DrawAtlasMap(g); break;
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    CancelActiveSheetDrag();
    if (mod.R)
      return;

    if (mSnap.stageMode == StageMode::Atlas)
    {
      if (!mGeom.mapRect.Contains(x, y))
        return;
      const int jewel = HitJewel(x, y);
      if (jewel >= 0 && mCbs.onSelectFactory)
        mCbs.onSelectFactory(jewel);
      return;
    }

    if (mSnap.stageMode == StageMode::Vault)
    {
      if (!mGeom.mapRect.Contains(x, y))
        return;

      if (mGeom.vaultAddBtn.Contains(x, y))
      {
        if (mCbs.onAddCustom)
          mCbs.onAddCustom();
        return;
      }

      if (mSnap.customNames.empty())
      {
        if (VaultEmptyAddRect().Contains(x, y) && mCbs.onAddCustom)
          mCbs.onAddCustom();
        return;
      }

      const IRECT listR = mGeom.vaultList.As<IRECT>();
      const float contentH = VaultContentH();
      const float rowR = VaultRowRight();
      if (volum::amplist::Scrollable(contentH, listR.H()) && listR.Contains(x, y) && x >= rowR)
      {
        const auto sm = volum::amplist::ComputeScroll(listR.T, listR.B, listR.H(), contentH, mScrollOffset);
        if (y >= sm.thumbY && y <= sm.thumbY + sm.thumbH)
          mDragGrabDY = y - sm.thumbY;
        else
          mDragGrabDY = sm.thumbH * 0.5f;
        mDraggingScroll = true;
        mScrollOffset =
          volum::amplist::ThumbYToScroll(y - mDragGrabDY, sm.trackTop, sm.trackH, sm.thumbH, sm.maxScroll);
        SetDirty(false);
        return;
      }

      const int idx = HitVaultCard(x, y);
      if (idx >= 0 && idx < static_cast<int>(mSnap.customNames.size()))
      {
        const IRECT r = VaultCardRect(idx);
        if (VaultBinRect(r).Contains(x, y))
        {
          if (mCbs.onDeleteCustom)
            mCbs.onDeleteCustom(idx);
          return;
        }
        if (VaultPenRect(r).Contains(x, y))
        {
          if (mCbs.onEditCustom)
            mCbs.onEditCustom(idx);
          return;
        }
        if (mCbs.onSelectCustom)
          mCbs.onSelectCustom(idx);
      }
      return;
    }

    // StageMode::RigSheet
    if (RigSheetCloseRect().Contains(x, y))
    {
      if (mCbs.onCloseRigSheet)
        mCbs.onCloseRigSheet();
      return;
    }

    // Check direct parameter cell interaction first (all 38+ cells editable directly!)
    const auto cellHit = HitSheetParamCell(x, y);
    if (cellHit.hit)
    {
      const auto& st = mSnap.rack.units[static_cast<size_t>(cellHit.unit)];
      const auto& pc = st.sheetParams[static_cast<size_t>(cellHit.cellIdx)];
      if (pc.hasBar && pc.paramIdx >= 0)
      {
        const float cellW =
          mGeom.sheetCards[static_cast<size_t>(cellHit.unit)].paramCells[static_cast<size_t>(cellHit.cellIdx)].W();
        DispatchSheetDragActions(mSheetDrag.OnCellDown(cellHit.unit, cellHit.cellIdx, pc.paramIdx, cellW, x, y));
        InvalidateSheetCard(cellHit.unit, true);
        SetDirty(false);
        return;
      }
      if (!pc.hasBar && (pc.paramIdx >= 0 || pc.isDelayRouting))
      {
        if (mCbs.onSheetCellClick)
          mCbs.onSheetCellClick(pc.paramIdx, pc.isDelayRouting);
        return;
      }
    }

    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      const auto& sc = mGeom.sheetCards[static_cast<size_t>(i)];
      if (!sc.card.Contains(x, y))
        continue;

      if (sc.bypass.Contains(x, y))
      {
        if (mCbs.onToggleFxBypass)
          mCbs.onToggleFxBypass(u);
        return;
      }

      if (RackUnitHasCapturePicker(u))
      {
        if (sc.modeArea.Contains(x, y))
        {
          if (mCbs.onOpenFxCapture)
            mCbs.onOpenFxCapture(u, sc.modeArea.As<IRECT>());
          return;
        }
      }
      else
      {
        const int n = RackUnitModeCount(u);
        for (int m = 0; m < n; ++m)
        {
          if (sc.ModePill(u, m).Contains(x, y))
          {
            if (mCbs.onSelectFxMode)
              mCbs.onSelectFxMode(u, m);
            return;
          }
        }
      }

      if (mCbs.onFocusFxUnit)
        mCbs.onFocusFxUnit(u);
      return;
    }
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    CancelActiveSheetDrag();

    if (mSnap.stageMode == StageMode::RigSheet)
    {
      const auto cellHit = HitSheetParamCell(x, y);
      if (cellHit.hit)
      {
        (void)mSecondPress.Take();
        const auto& st = mSnap.rack.units[static_cast<size_t>(cellHit.unit)];
        const auto& pc = st.sheetParams[static_cast<size_t>(cellHit.cellIdx)];
        if (pc.paramIdx >= 0 || pc.isDelayRouting)
        {
          DispatchSheetDragActions(
            mSheetDrag.OnCellDblClick(cellHit.unit, cellHit.cellIdx, pc.paramIdx), pc.isDelayRouting);
          InvalidateSheetCard(cellHit.unit);
          if (auto* pGfx = GetUI())
            pGfx->ReleaseMouseCapture();
          SetDirty(false);
        }
        return;
      }
      if (mSecondPress.Take())
        OnMouseDown(x, y, mod);
      return;
    }
    (void)mSecondPress.Take();
  }

  void OnMouseDrag(float x, float y, float, float, const IMouseMod& mod) override
  {
    if (mSnap.stageMode == volum::build_b::StageMode::RigSheet && mSheetDrag.Active())
    {
      DispatchSheetDragActions(mSheetDrag.OnCellDrag(x, y, mod.S || mod.C));
      return;
    }
    if (!mDraggingScroll || mSnap.stageMode != volum::build_b::StageMode::Vault)
      return;
    const IRECT listR = mGeom.vaultList.As<IRECT>();
    const auto sm = volum::amplist::ComputeScroll(listR.T, listR.B, listR.H(), VaultContentH(), mScrollOffset);
    mScrollOffset = volum::amplist::ThumbYToScroll(y - mDragGrabDY, sm.trackTop, sm.trackH, sm.thumbH, sm.maxScroll);
    SetDirty(false);
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    mDraggingScroll = false;
    if (mSheetDrag.Active())
    {
      const auto u = mSheetDrag.unit;
      DispatchSheetDragActions(mSheetDrag.OnMouseUp());
      InvalidateSheetCard(u);
      SetDirty(false);
    }
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    using namespace volum::build_b;
    if (mSnap.stageMode == StageMode::RigSheet)
    {
      const auto cellHit = HitSheetParamCell(x, y);
      if (!cellHit.hit)
        return;
      const auto& st = mSnap.rack.units[static_cast<size_t>(cellHit.unit)];
      const auto& pc = st.sheetParams[static_cast<size_t>(cellHit.cellIdx)];
      const int steps = mSheetWheel.OnDelta(static_cast<double>(d));
      if (steps != 0 && (pc.paramIdx >= 0 || pc.isDelayRouting) && mCbs.onSheetParamWheel)
        mCbs.onSheetParamWheel(pc.paramIdx, pc.isDelayRouting, steps, mod.S || mod.C);
      return;
    }
    if (mSnap.stageMode != StageMode::Vault || !mGeom.mapRect.Contains(x, y))
      return;
    const float contentH = VaultContentH();
    const float viewH = mGeom.vaultList.H();
    if (!volum::amplist::Scrollable(contentH, viewH))
      return;
    mScrollOffset = std::clamp(mScrollOffset - d * kVaultRowH * 2.f, 0.f, std::max(0.f, contentH - viewH));
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const HoverState next = HitHover(x, y);
    if (next == mHover)
      return;
    InvalidateForSheetHover(mHover);
    mHover = next;
    InvalidateForSheetHover(mHover);
    EmitHoverPreview();
    UpdateTooltip();
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    if (mHover.kind != HoverKind::None)
    {
      InvalidateForSheetHover(mHover);
      mHover = {};
      if (mCbs.onHoverAmpChanged)
        mCbs.onHoverAmpChanged({});
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  static constexpr int kVaultCols = volum::build_b::AtlasGeometry::kVaultCols;
  static constexpr float kVaultRowH = volum::build_b::AtlasGeometry::kVaultRowH;
  static constexpr float kVaultColGap = 6.f;

  enum class HoverKind
  {
    None,
    Jewel,
    VaultAdd,
    VaultCard,
    VaultEdit,
    VaultDelete,
    SheetClose,
    SheetBypass,
    SheetMode,
    SheetCapture,
    SheetParam,
    SheetCard
  };

  struct HoverState
  {
    HoverKind kind = HoverKind::None;
    int idx = -1;
    int sub = -1;
    bool operator==(const HoverState& o) const { return kind == o.kind && idx == o.idx && sub == o.sub; }
  };

  void InvalidateStaticLayers()
  {
    mMapBaseLayer = nullptr;
    mSheetHeaderLayer = nullptr;
    for (size_t i = 0; i < volum::build_b::kRackUnitCount; ++i)
    {
      mSheetCardLayers[i] = nullptr;
      mSheetCardSkipCache[i] = false;
    }
  }

  void InvalidateSheetCard(volum::build_b::RackUnit u, bool skipCache = false)
  {
    if (!volum::build_b::IsValidRackUnit(u))
      return;
    const size_t idx = static_cast<size_t>(u);
    mSheetCardLayers[idx] = nullptr;
    mSheetCardSkipCache[idx] = skipCache;
  }

  void InvalidateForSheetHover(const HoverState& h)
  {
    if (mSnap.stageMode != volum::build_b::StageMode::RigSheet)
      return;
    if (h.kind == HoverKind::SheetClose)
      mSheetHeaderLayer = nullptr;
    else if (h.idx >= 0 && h.idx < volum::build_b::kRackUnitCount)
      mSheetCardLayers[static_cast<size_t>(h.idx)] = nullptr;
  }

  void CancelActiveSheetDrag()
  {
    if (!mSheetDrag.Active())
      return;
    const auto u = mSheetDrag.unit;
    DispatchSheetDragActions(mSheetDrag.CancelIfActive());
    InvalidateSheetCard(u);
    SetDirty(false);
  }

  void DispatchSheetDragActions(const volum::build_b::SheetParamDragState::Actions& a, bool isDelayRouting = false)
  {
    if (a.endEdit && mCbs.onSheetParamDrag && a.endedParam >= 0)
      mCbs.onSheetParamDrag(a.endedParam, 0.f, 2);
    if (a.beginEdit && mCbs.onSheetParamDrag && a.begunParam >= 0)
      mCbs.onSheetParamDrag(a.begunParam, 0.f, 0);
    if (a.applyDelta && mCbs.onSheetParamDrag && a.deltaParam >= 0)
      mCbs.onSheetParamDrag(a.deltaParam, a.deltaNorm, 1);
    if (a.resetCell && mCbs.onSheetParamReset)
      mCbs.onSheetParamReset(a.resetParam, isDelayRouting);
    if (a.focusUnit && mCbs.onFocusFxUnit)
      mCbs.onFocusFxUnit(a.focusTarget);
  }

  volum::build_b::RigSheetCellHit HitSheetParamCell(float x, float y) const
  {
    std::array<int, volum::build_b::kRackUnitCount> counts{};
    for (size_t i = 0; i < volum::build_b::kRackUnitCount; ++i)
      counts[i] = mSnap.rack.units[i].sheetParamCount;
    return volum::build_b::HitTestRigSheetCell(mGeom, x, y, counts);
  }

  IRECT RigSheetCloseRect() const
  {
    return IRECT(
      mGeom.sheetHeader.R - 110.f, mGeom.sheetHeader.T + 1.f, mGeom.sheetHeader.R - 2.f, mGeom.sheetHeader.B - 1.f);
  }

  IRECT VaultEmptyAddRect() const
  {
    const IRECT lr = mGeom.vaultList.As<IRECT>();
    return IRECT(lr.MW() - 122.f, lr.MH() + 8.f, lr.MW() + 122.f, lr.MH() + 38.f);
  }

  float VaultContentH() const
  {
    const int n = static_cast<int>(mSnap.customNames.size());
    const int rows = (n + kVaultCols - 1) / kVaultCols;
    return static_cast<float>(rows) * kVaultRowH;
  }

  float VaultRowRight() const
  {
    return volum::amplist::RowRightX(mGeom.vaultList.R, VaultContentH(), mGeom.vaultList.H());
  }

  void ClampVaultScroll()
  {
    const float maxS = std::max(0.f, VaultContentH() - mGeom.vaultList.H());
    mScrollOffset = std::clamp(mScrollOffset, 0.f, maxS);
  }

  IRECT VaultCardRect(int idx) const
  {
    const int row = idx / kVaultCols;
    const int col = idx % kVaultCols;
    const float usableW = std::max(60.f, VaultRowRight() - mGeom.vaultList.L);
    const float colW = (usableW - kVaultColGap * static_cast<float>(kVaultCols - 1)) / static_cast<float>(kVaultCols);
    const float l = mGeom.vaultList.L + static_cast<float>(col) * (colW + kVaultColGap);
    const float t = mGeom.vaultList.T + static_cast<float>(row) * kVaultRowH - mScrollOffset;
    return IRECT(l, t, l + colW, t + kVaultRowH - 3.f);
  }

  static IRECT VaultBinRect(const IRECT& card)
  {
    return IRECT(card.R - 22.f, card.T + 4.f, card.R - 3.f, card.B - 4.f);
  }
  static IRECT VaultPenRect(const IRECT& card)
  {
    return IRECT(card.R - 44.f, card.T + 4.f, card.R - 25.f, card.B - 4.f);
  }

  int HitJewel(float x, float y) const
  {
    for (int i = 0; i < volum::kAmpCount; ++i)
    {
      const auto jr = mGeom.jewelRects[static_cast<size_t>(i)].Inset(-4.f, -4.f);
      const auto lr = mGeom.labelRects[static_cast<size_t>(i)];
      if (jr.Contains(x, y) || lr.Contains(x, y))
        return i;
    }
    return -1;
  }

  int HitVaultCard(float x, float y) const
  {
    if (!mGeom.vaultList.Contains(x, y) || x >= VaultRowRight())
      return -1;
    const int n = static_cast<int>(mSnap.customNames.size());
    const int row = static_cast<int>((y - mGeom.vaultList.T + mScrollOffset) / kVaultRowH);
    if (row < 0)
      return -1;
    for (int col = 0; col < kVaultCols; ++col)
    {
      const int idx = row * kVaultCols + col;
      if (idx >= n)
        continue;
      if (VaultCardRect(idx).Contains(x, y))
        return idx;
    }
    return -1;
  }

  HoverState HitHover(float x, float y) const
  {
    using namespace volum::build_b;
    if (mSnap.stageMode == StageMode::Atlas)
    {
      if (!mGeom.mapRect.Contains(x, y))
        return {};
      const int j = HitJewel(x, y);
      if (j >= 0)
        return {HoverKind::Jewel, j, -1};
      return {};
    }

    if (mSnap.stageMode == StageMode::Vault)
    {
      if (!mGeom.mapRect.Contains(x, y))
        return {};
      if (mGeom.vaultAddBtn.Contains(x, y))
        return {HoverKind::VaultAdd, -1, -1};
      if (mSnap.customNames.empty())
      {
        if (VaultEmptyAddRect().Contains(x, y))
          return {HoverKind::VaultAdd, -1, -1};
        return {};
      }
      const int idx = HitVaultCard(x, y);
      if (idx >= 0)
      {
        const IRECT r = VaultCardRect(idx);
        if (VaultBinRect(r).Contains(x, y))
          return {HoverKind::VaultDelete, idx, -1};
        if (VaultPenRect(r).Contains(x, y))
          return {HoverKind::VaultEdit, idx, -1};
        return {HoverKind::VaultCard, idx, -1};
      }
      return {};
    }

    // Rig Sheet
    if (RigSheetCloseRect().Contains(x, y))
      return {HoverKind::SheetClose, -1, -1};
    const auto cellHit = HitSheetParamCell(x, y);
    if (cellHit.hit)
      return {HoverKind::SheetParam, static_cast<int>(cellHit.unit), cellHit.cellIdx};
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      const auto& sc = mGeom.sheetCards[static_cast<size_t>(i)];
      if (!sc.card.Contains(x, y))
        continue;
      if (sc.bypass.Contains(x, y))
        return {HoverKind::SheetBypass, i, -1};
      if (RackUnitHasCapturePicker(u))
      {
        if (sc.modeArea.Contains(x, y))
          return {HoverKind::SheetCapture, i, -1};
      }
      else
      {
        const int n = RackUnitModeCount(u);
        for (int m = 0; m < n; ++m)
          if (sc.ModePill(u, m).Contains(x, y))
            return {HoverKind::SheetMode, i, m};
      }
      return {HoverKind::SheetCard, i, -1};
    }
    return {};
  }

  void EmitHoverPreview()
  {
    if (!mCbs.onHoverAmpChanged)
      return;
    volum::build_b::DossierHoverInfo info;
    if (mHover.kind == HoverKind::Jewel && mHover.idx >= 0 && mHover.idx < volum::kAmpCount)
    {
      info.active = true;
      info.isCustom = false;
      info.factoryIdx = mHover.idx;
    }
    else if ((mHover.kind == HoverKind::VaultCard || mHover.kind == HoverKind::VaultEdit
              || mHover.kind == HoverKind::VaultDelete)
             && mHover.idx >= 0 && mHover.idx < static_cast<int>(mSnap.customNames.size()))
    {
      info.active = true;
      info.isCustom = true;
      info.customId = mSnap.customIds[static_cast<size_t>(mHover.idx)];
      info.customName = mSnap.customNames[static_cast<size_t>(mHover.idx)];
      info.customArtId = (mHover.idx < static_cast<int>(mSnap.customArts.size()))
                           ? mSnap.customArts[static_cast<size_t>(mHover.idx)]
                           : 0;
    }
    mCbs.onHoverAmpChanged(info);
  }

  void UpdateTooltip()
  {
    switch (mHover.kind)
    {
      case HoverKind::Jewel:
        SetTooltip((mSnap.dualActive && mSnap.supportFocused)
                     ? "Click to assign SUPPORT amp (links teal Dual Amp constellation tether)"
                     : "Click to load amp immediately; hover previews dossier on the right");
        break;
      case HoverKind::VaultAdd: SetTooltip("Import or build a new custom NAM amp"); break;
      case HoverKind::VaultCard:
        SetTooltip((mSnap.dualActive && mSnap.supportFocused) ? "Click to assign custom amp to SUPPORT lane"
                                                              : "Click to load custom amp");
        break;
      case HoverKind::VaultEdit: SetTooltip("Edit custom amp"); break;
      case HoverKind::VaultDelete: SetTooltip("Delete custom amp"); break;
      case HoverKind::SheetClose: SetTooltip("Return to 2D Sonic Atlas"); break;
      case HoverKind::SheetBypass: SetTooltip("Toggle effect ON / BYPASS"); break;
      case HoverKind::SheetMode: SetTooltip("Switch effect mode directly"); break;
      case HoverKind::SheetCapture: SetTooltip("Choose or manage NAM pedal capture"); break;
      case HoverKind::SheetParam:
      {
        if (mHover.idx >= 0 && mHover.idx < volum::build_b::kRackUnitCount && mHover.sub >= 0 && mHover.sub < 6)
        {
          const auto& pc =
            mSnap.rack.units[static_cast<size_t>(mHover.idx)].sheetParams[static_cast<size_t>(mHover.sub)];
          if (pc.hasBar)
            mParamTipScratch =
              "Drag or scroll to adjust " + pc.label + " \xC2\xB7 Double-click to reset \xC2\xB7 Shift for fine";
          else
            mParamTipScratch = "Click or scroll to change " + pc.label + " \xC2\xB7 Double-click to reset";
          SetTooltip(mParamTipScratch.c_str());
        }
        break;
      }
      case HoverKind::SheetCard: SetTooltip("Click to edit this effect's knobs in the Sculpt Console below"); break;
      default: SetTooltip(""); break;
    }
  }

  void EnsureMapBaseLayer(IGraphics& g)
  {
    if (g.CheckLayer(mMapBaseLayer))
      return;
    const IRECT mr = mGeom.mapRect.As<IRECT>();
    g.StartLayer(this, mr);

    // Rich Art Deco Noir Tone Observatory backdrop
    DrawInsetWell(g, mr, 4.f);
    DrawSoftGlowCircle(g, mr.L + mr.W() * 0.16f, mr.T + mr.H() * 0.30f, mr.W() * 0.40f, IColor(28, 91, 196, 196));
    DrawSoftGlowCircle(g, mr.R - mr.W() * 0.16f, mr.T + mr.H() * 0.28f, mr.W() * 0.42f, IColor(30, 232, 148, 72));
    DrawSoftGlowCircle(g, mr.L + mr.W() * 0.44f, mr.B - mr.H() * 0.18f, mr.W() * 0.34f, IColor(20, 200, 162, 78));

    // Subtle Art Deco astrolabe concentric brass compass rings centered on plot
    const float cx = mr.MW();
    const float cy = mr.MH() - 2.f;
    g.DrawCircle(IColor(20, 200, 162, 78), cx, cy, 56.f, nullptr, 1.f);
    g.DrawCircle(IColor(16, 200, 162, 78), cx, cy, 108.f, nullptr, 1.f);

    // Coordinate crosshairs & quarter dividers
    const IColor gridMinor(22, 200, 162, 78);
    const IColor gridMajor(48, 200, 162, 78);
    for (int i = 1; i <= 3; ++i)
    {
      const float frac = static_cast<float>(i) * 0.25f;
      const float gx = mr.L + mr.W() * frac;
      const float gy = mr.T + mr.H() * frac;
      g.DrawLine(i == 2 ? gridMajor : gridMinor, gx, mr.T + 18.f, gx, mr.B - 20.f);
      g.DrawLine(i == 2 ? gridMajor : gridMinor, mr.L + 16.f, gy, mr.R - 10.f, gy);
    }

    // Quadrant sonic territory labels (>= 10pt), inset cleanly from corner accents
    g.DrawText(IText(10.f, IColor(175, 130, 214, 214), "Josefin-Bold", EAlign::Near, EVAlign::Middle), "CLEAN & CHIME",
               IRECT(mr.L + 17.f, mr.T + 3.f, mr.MW() - 4.f, mr.T + 17.f));
    g.DrawText(IText(10.f, IColor(195, 240, 190, 110), "Josefin-Bold", EAlign::Far, EVAlign::Middle),
               "TIGHT & MODERN HI-GAIN", IRECT(mr.MW() + 4.f, mr.T + 3.f, mr.R - 17.f, mr.T + 17.f));
    g.DrawText(IText(10.f, IColor(155, 160, 206, 196), "Josefin-Bold", EAlign::Near, EVAlign::Middle), "WARM & VINTAGE",
               IRECT(mr.L + 17.f, mr.B - 31.f, mr.L + 165.f, mr.B - 18.f));
    g.DrawText(IText(10.f, IColor(165, 214, 180, 106), "Josefin-Bold", EAlign::Far, EVAlign::Middle),
               "CRUNCH & VINTAGE ROAR", IRECT(mr.MW() + 4.f, mr.B - 31.f, mr.R - 17.f, mr.B - 18.f));

    // Left vertical Y-axis: TIGHT (top) <-> WARM (bottom)
    {
      const float ax = mr.L + 10.f;
      const float yTop = mr.T + 26.f;
      const float yBot = mr.B - 28.f;
      g.DrawLine(IColor(150, 200, 162, 78), ax, yTop, ax, yBot, nullptr, 1.15f);
      g.DrawLine(VoLumColors::GOLD, ax, yTop, ax - 3.f, yTop + 4.f, nullptr, 1.15f);
      g.DrawLine(VoLumColors::GOLD, ax, yTop, ax + 3.f, yTop + 4.f, nullptr, 1.15f);
      g.DrawLine(VoLumColors::TEAL_DIM, ax, yBot, ax - 3.f, yBot - 4.f, nullptr, 1.15f);
      g.DrawLine(VoLumColors::TEAL_DIM, ax, yBot, ax + 3.f, yBot - 4.f, nullptr, 1.15f);
    }

    // Bottom horizontal X-axis: CLEAN <--- GAIN ---> HIGH GAIN (>= 10pt)
    {
      const float ay = mr.B - 10.f;
      g.DrawText(IText(10.f, VoLumColors::TEAL_DIM, "Josefin-Bold", EAlign::Far, EVAlign::Middle), "CLEAN",
                 IRECT(cx - 150.f, ay - 7.f, cx - 64.f, ay + 8.f));
      g.DrawText(IText(10.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "GAIN",
                 IRECT(cx - 26.f, ay - 7.f, cx + 26.f, ay + 8.f));
      g.DrawText(IText(10.f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "HIGH GAIN",
                 IRECT(cx + 64.f, ay - 7.f, cx + 162.f, ay + 8.f));
      const IColor arrCol = VoLumColors::GOLD_DIM;
      g.DrawLine(arrCol, cx - 58.f, ay, cx - 26.f, ay, nullptr, 1.15f);
      g.DrawLine(arrCol, cx - 58.f, ay, cx - 53.5f, ay - 3.f, nullptr, 1.15f);
      g.DrawLine(arrCol, cx - 58.f, ay, cx - 53.5f, ay + 3.f, nullptr, 1.15f);
      g.DrawLine(arrCol, cx + 26.f, ay, cx + 58.f, ay, nullptr, 1.15f);
      g.DrawLine(arrCol, cx + 58.f, ay, cx + 53.5f, ay - 3.f, nullptr, 1.15f);
      g.DrawLine(arrCol, cx + 58.f, ay, cx + 53.5f, ay + 3.f, nullptr, 1.15f);
    }

    // All 15 factory amp fractal jewels baked into static base layer
    const IColor thmBright(225, 130, 218, 226);
    const IColor thmDim(125, 100, 182, 205);
    for (int i = 0; i < volum::kAmpCount; ++i)
    {
      const IRECT jr = mGeom.jewelRects[static_cast<size_t>(i)].As<IRECT>();
      g.FillRoundRect(IColor(235, 12, 13, 20), jr, 4.f);
      DrawSidebarMiniFractal(g, jr.GetPadded(-2.5f), FractalCaseForAmp(i), thmBright, thmDim);
      g.DrawRoundRect(IColor(78, 120, 195, 210), jr, 4.f, nullptr, 1.f);
    }

    g.DrawRoundRect(VoLumColors::FRAME, mr, 4.f, nullptr, 1.f);
    DrawCornerAccent(g, mr.L + 4.f, mr.T + 4.f, 9.f, false, false, VoLumColors::GOLD_DIM);
    DrawCornerAccent(g, mr.R - 4.f, mr.T + 4.f, 9.f, true, false, VoLumColors::GOLD_DIM);
    DrawCornerAccent(g, mr.L + 4.f, mr.B - 4.f, 9.f, false, true, VoLumColors::GOLD_DIM);
    DrawCornerAccent(g, mr.R - 4.f, mr.B - 4.f, 9.f, true, true, VoLumColors::GOLD_DIM);

    mMapBaseLayer = g.EndLayer();
  }

  void EnsureCustomArtLayers(IGraphics& g)
  {
    if (mSnap.customNames.empty())
      return;
    const IRECT r(0.f, 0.f, 22.f, 22.f);
    for (int a = 0; a < volum::custom::kNumCustomArts; ++a)
    {
      if (!g.CheckLayer(mCustomArtLayers[static_cast<size_t>(a)]))
      {
        g.StartLayer(this, r);
        DrawCustomAmpArt(g, r, a);
        mCustomArtLayers[static_cast<size_t>(a)] = g.EndLayer();
      }
    }
  }

  void DrawAtlasMap(IGraphics& g)
  {
    const IRECT mr = mGeom.mapRect.As<IRECT>();
    if (mMapBaseLayer && g.CheckLayer(mMapBaseLayer))
      g.DrawFittedLayer(mMapBaseLayer, mr, nullptr);

    // Dual Amp glowing teal constellation tether linking MAIN and SUPPORT stars
    if (mSnap.dualActive && mSnap.activeCustomIdx < 0 && mSnap.supportCustomIdx < 0 && mSnap.supportFactoryIdx >= 0
        && mSnap.supportFactoryIdx < volum::kAmpCount && mSnap.activeFactoryIdx >= 0
        && mSnap.activeFactoryIdx < volum::kAmpCount)
    {
      const IRECT mJr = mGeom.jewelRects[static_cast<size_t>(mSnap.activeFactoryIdx)].As<IRECT>();
      const IRECT sJr = mGeom.jewelRects[static_cast<size_t>(mSnap.supportFactoryIdx)].As<IRECT>();
      const float x0 = mJr.MW();
      const float y0 = mJr.MH();
      const float x1 = sJr.MW();
      const float y1 = sJr.MH();
      g.DrawLine(IColor(52, 91, 196, 196), x0, y0, x1, y1, nullptr, 5.f);
      g.DrawLine(VoLumColors::TEAL, x0, y0, x1, y1, nullptr, 1.8f);

      // Guaranteed collision-free DUAL badge placement (0/210 pair overlaps)
      const IRECT pill =
        volum::build_b::ComputeDualBadgeRect(mGeom, mSnap.activeFactoryIdx, mSnap.supportFactoryIdx).As<IRECT>();
      g.FillRoundRect(IColor(232, 14, 22, 28), pill, 3.f);
      g.DrawRoundRect(VoLumColors::TEAL, pill, 3.f, nullptr, 1.f);
      g.DrawText(IText(10.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "DUAL",
                 IRECT(pill.L, pill.T + 0.5f, pill.R, pill.B));
    }

    // Dynamic selection halos, hover highlights, pin markers, and crisp >=10pt nameplates
    for (int i = 0; i < volum::kAmpCount; ++i)
    {
      const IRECT jr = mGeom.jewelRects[static_cast<size_t>(i)].As<IRECT>();
      const IRECT lr = mGeom.labelRects[static_cast<size_t>(i)].As<IRECT>();
      const bool isMain = (mSnap.activeCustomIdx < 0 && mSnap.activeFactoryIdx == i);
      const bool isSup = (mSnap.dualActive && mSnap.supportCustomIdx < 0 && mSnap.supportFactoryIdx == i);
      const bool hovered = (mHover.kind == HoverKind::Jewel && mHover.idx == i);
      const bool pinA = (mSnap.hasPinA && mSnap.pinACustomId.empty() && mSnap.pinAFactoryIdx == i);
      const bool pinB = (mSnap.hasPinB && mSnap.pinBCustomId.empty() && mSnap.pinBFactoryIdx == i);

      if (isMain)
      {
        DrawSoftGlowCircle(g, jr.MW(), jr.MH(), 22.f, IColor(92, 252, 222, 145));
        g.DrawRoundRect(VoLumColors::GOLD, jr.GetPadded(2.f), 5.f, nullptr, 1.8f);
      }
      if (isSup)
      {
        DrawSoftGlowCircle(g, jr.MW(), jr.MH(), 22.f, IColor(86, 91, 196, 196));
        g.DrawRoundRect(VoLumColors::TEAL, jr.GetPadded(isMain ? 4.f : 2.f), 5.f, nullptr, 1.75f);
        const IRECT sb(jr.L - 10.f, jr.T - 6.f, jr.L + 16.f, jr.T + 7.f);
        g.FillRoundRect(IColor(235, 14, 34, 38), sb, 2.5f);
        g.DrawRoundRect(VoLumColors::TEAL, sb, 2.5f, nullptr, 0.9f);
        g.DrawText(IText(10.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "SUP",
                   IRECT(sb.L, sb.T + 0.5f, sb.R, sb.B));
      }
      if (hovered)
      {
        const IColor hCol = (mSnap.dualActive && mSnap.supportFocused) ? VoLumColors::TEAL : VoLumColors::TEXT_BRIGHT;
        DrawSoftGlowCircle(g, jr.MW(), jr.MH(), 20.f, IColor(60, hCol.R, hCol.G, hCol.B));
        g.DrawRoundRect(hCol, jr.GetPadded(2.f), 5.f, nullptr, 1.35f);
      }

      if (pinA || pinB)
      {
        const IRECT pb(jr.R - 8.f, jr.T - 6.f, jr.R + 7.f, jr.T + 7.f);
        const IColor pCol = pinA ? VoLumColors::GOLD : VoLumColors::TEAL;
        g.FillRoundRect(IColor(238, 16, 16, 24), pb, 2.5f);
        g.DrawRoundRect(pCol, pb, 2.5f, nullptr, 1.f);
        g.DrawText(IText(10.f, pCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle), pinA ? "A" : "B",
                   IRECT(pb.L, pb.T + 0.5f, pb.R, pb.B));
      }

      // Nameplate with subtle dark halo pill when active/hovered for legibility
      const auto& meta = volum::atlas::MetaForAmp(i);
      if (isMain || isSup || hovered)
      {
        const IColor pillCol =
          isMain ? IColor(220, 26, 22, 16) : (isSup ? IColor(220, 14, 28, 32) : IColor(210, 18, 18, 26));
        g.FillRoundRect(pillCol, lr, 2.5f);
      }
      const IColor lblCol = isMain
                              ? VoLumColors::GOLD
                              : (isSup ? VoLumColors::TEAL : (hovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM));
      const IText lblTxt(10.f, lblCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
      const std::string fitLbl =
        FitTextToWidth(mJewelLabelMemos[static_cast<size_t>(i)], g, lblTxt, meta.shortName, lr.W());
      g.DrawText(lblTxt, fitLbl.c_str(), lr);
    }

    // Subtle banner when Dual Amp SUPPORT lane is focused so user knows next Atlas click sets SUPPORT
    if (mSnap.dualActive && mSnap.supportFocused)
    {
      const IRECT banner(mr.L + 148.f, mr.T + 3.f, mr.L + 312.f, mr.T + 18.f);
      g.FillRoundRect(IColor(230, 14, 32, 36), banner, 3.f);
      g.DrawRoundRect(VoLumColors::TEAL, banner, 3.f, nullptr, 1.f);
      g.DrawText(IText(10.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "PICKING SUPPORT AMP",
                 IRECT(banner.L, banner.T + 0.5f, banner.R, banner.B));
    }
  }

  void DrawRigSheetHeader(IGraphics& g)
  {
    const IRECT hdr = mGeom.sheetHeader.As<IRECT>();
    DrawPanelDepth(g, hdr, 3.f);
    g.DrawRoundRect(VoLumColors::FRAME, hdr, 3.f, nullptr, 0.9f);

    std::string summary = "STUDIO RIG SHEET  \xC2\xB7  ALL 8 EFFECTS & PARAMETERS";
    if (!mSnap.rack.dualHeaderSummary.empty())
      summary += "  \xC2\xB7  " + mSnap.rack.dualHeaderSummary;
    const IRECT closeR = RigSheetCloseRect();
    const IRECT sumR(hdr.L + 8.f, hdr.T + 1.f, closeR.L - 8.f, hdr.B);
    const IText sumTxt(10.5f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitSum = FitTextToWidth(mSheetHdrMemo, g, sumTxt, summary.c_str(), sumR.W());
    g.DrawText(sumTxt, fitSum.c_str(), sumR);

    const bool hovClose = (mHover.kind == HoverKind::SheetClose);
    g.FillRoundRect(hovClose ? VoLumColors::SEL_BG : VoLumColors::WELL_DARK, closeR, 2.5f);
    g.DrawRoundRect(hovClose ? VoLumColors::GOLD : VoLumColors::FRAME, closeR, 2.5f, nullptr, 0.95f);
    g.DrawText(IText(10.f, hovClose ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD, "Josefin-Bold", EAlign::Center,
                     EVAlign::Middle),
               "BACK TO ATLAS", IRECT(closeR.L, closeR.T + 0.5f, closeR.R, closeR.B));
  }

  void DrawRigSheetCard(IGraphics& g, int i)
  {
    using namespace volum::build_b;
    const auto u = static_cast<RackUnit>(i);
    const auto& sc = mGeom.sheetCards[static_cast<size_t>(i)];
    const auto& st = mSnap.rack.units[static_cast<size_t>(i)];
    const IRECT cardR = sc.card.As<IRECT>();
    const bool isNam = RackUnitHasCapturePicker(u);
    const bool armedEmpty = isNam && st.active && !st.captureLoaded;
    const bool sounding = isNam ? (st.active && st.captureLoaded) : st.active;
    const bool focused = (mSnap.rack.expanded == u);
    const bool cardHov = (mHover.idx == i);

    DrawPanelDepth(g, cardR, 4.f);
    if (sounding)
      g.FillRoundRect(IColor(16, 200, 162, 78), cardR, 4.f);
    const IColor border =
      focused
        ? VoLumColors::GOLD
        : (armedEmpty ? VoLumColors::AMBER
                      : (sounding ? VoLumColors::SEL_BORDER : (cardHov ? VoLumColors::GOLD_DIM : VoLumColors::FRAME)));
    g.DrawRoundRect(border, cardR, 4.f, nullptr, focused ? 1.5f : 1.f);

    // Card Header: Power LED + Name + Direct Mode Pills / Capture Chip
    const IRECT bypR = sc.bypass.As<IRECT>();
    const bool bypHov = (mHover.kind == HoverKind::SheetBypass && mHover.idx == i);
    g.FillRoundRect(
      sounding ? IColor(52, 200, 162, 78) : (bypHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK), bypR, 2.5f);
    g.DrawRoundRect(sounding ? VoLumColors::GOLD : VoLumColors::FRAME, bypR, 2.5f, nullptr, 0.85f);
    g.FillCircle(armedEmpty ? VoLumColors::AMBER : (sounding ? VoLumColors::GOLD : IColor(68, 200, 162, 78)), bypR.MW(),
                 bypR.MH(), 3.2f);

    g.DrawText(IText(10.5f, sounding ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near,
                     EVAlign::Middle),
               RackUnitName(u), sc.title.As<IRECT>());

    const IRECT modeArea = sc.modeArea.As<IRECT>();
    if (isNam)
    {
      const bool capHov = (mHover.kind == HoverKind::SheetCapture && mHover.idx == i);
      g.FillRoundRect(capHov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK, modeArea, 2.5f);
      g.DrawRoundRect(
        armedEmpty ? VoLumColors::AMBER : (st.captureLoaded ? VoLumColors::CUSTOM_ART_BRIGHT : VoLumColors::FRAME),
        modeArea, 2.5f, nullptr, 0.9f);
      const std::string cLbl = st.captureLoaded ? st.captureName : "Load capture...";
      const IText cTxt(
        10.f, armedEmpty ? VoLumColors::AMBER : (st.captureLoaded ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM),
        "Josefin-Bold", EAlign::Center, EVAlign::Middle);
      const std::string fitC =
        FitTextToWidth(mSheetCapMemos[static_cast<size_t>(i)], g, cTxt, cLbl.c_str(), modeArea.W() - 6.f);
      g.DrawText(cTxt, fitC.c_str(), IRECT(modeArea.L + 3.f, modeArea.T + 0.5f, modeArea.R - 3.f, modeArea.B));
    }
    else
    {
      const int modeCount = RackUnitModeCount(u);
      if (modeCount > 0)
      {
        for (int m = 0; m < modeCount; ++m)
        {
          const IRECT pr = sc.ModePill(u, m).As<IRECT>();
          const bool active = (st.modeIdx == m);
          const bool hov = (mHover.kind == HoverKind::SheetMode && mHover.idx == i && mHover.sub == m);
          DrawVoLumSelection(g, pr, active, hov, VoLumSelectionStyle::AmberPicker, 2.f, 0.f);
          if (!active)
            g.DrawRoundRect(hov ? VoLumColors::AMBER : IColor(54, 200, 162, 78), pr, 2.f, nullptr, 0.75f);
          const IColor ink = SelectionInkColor(VoLumSelectionStyle::AmberPicker, active);
          const char* pillLbl = RackUnitModeShortLabel(u, m);
          if (u == RackUnit::Chorus)
          {
            static constexpr const char* kChTiny[4] = {"CL", "WR", "CR", "EN"};
            pillLbl = kChTiny[std::clamp(m, 0, 3)];
          }
          else if (u == RackUnit::Reverb)
          {
            static constexpr const char* kRvTiny[3] = {"HL", "PL", "OK"};
            pillLbl = kRvTiny[std::clamp(m, 0, 2)];
          }
          g.DrawText(IText(10.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), pillLbl,
                     IRECT(pr.L, pr.T + 0.5f, pr.R, pr.B));
        }
      }
      else
      {
        g.DrawText(IText(10.f, sounding ? VoLumColors::GOLD_DIM : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Far,
                         EVAlign::Middle),
                   sounding ? "ACTIVE" : "BYPASS", modeArea);
      }
    }

    g.DrawLine(VoLumColors::DIVIDER, cardR.L + 6.f, sc.header.B + 2.f, cardR.R - 6.f, sc.header.B + 2.f);

    // All 4..6 Parameter Cells (directly draggable, wheelable, and double-click resettable!)
    const int paramN = std::clamp(st.sheetParamCount, 0, 6);
    for (int p = 0; p < paramN; ++p)
    {
      const IRECT cell = sc.paramCells[static_cast<size_t>(p)].As<IRECT>();
      const auto& pc = st.sheetParams[static_cast<size_t>(p)];
      const bool cellHot = (mHover.kind == HoverKind::SheetParam && mHover.idx == i && mHover.sub == p)
                           || (mSheetDrag.Active() && mSheetDrag.unit == u && mSheetDrag.cellIdx == p);

      if (cellHot)
      {
        const IRECT hi(cell.L - 2.f, cell.T - 1.f, cell.R + 2.f, cell.B + 1.f);
        g.FillRoundRect(IColor(28, 200, 162, 78), hi, 2.5f);
        if (!pc.hasBar)
          g.DrawRoundRect(VoLumColors::GOLD_DIM, hi, 2.5f, nullptr, 0.85f);
      }

      const IColor lblCol =
        cellHot ? VoLumColors::CREAM : (sounding ? VoLumColors::CREAM_DIM : IColor(135, 166, 149, 124));
      const IColor valCol =
        cellHot ? VoLumColors::GOLD : (sounding ? VoLumColors::TEXT_BRIGHT : IColor(165, 200, 185, 165));
      const IText lblTxt(10.f, lblCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
      const IText valTxt(10.f, valCol, "Josefin-Bold", EAlign::Far, EVAlign::Middle);

      if (pc.hasBar)
      {
        const IRECT textR(cell.L, cell.T, cell.R, cell.T + 15.f);
        g.DrawText(lblTxt, pc.label.c_str(), textR);
        g.DrawText(valTxt, pc.value.c_str(), textR);
        const IRECT barR(cell.L, cell.B - 5.f, cell.R, cell.B - 1.f);
        g.FillRoundRect(VoLumColors::WELL_DARK, barR, 1.5f);
        const float fw = std::clamp(pc.norm, 0.f, 1.f) * barR.W();
        if (fw > 1.f)
          g.FillRoundRect(cellHot || sounding ? VoLumColors::GOLD : IColor(88, 200, 162, 78),
                          IRECT(barR.L, barR.T, barR.L + fw, barR.B), 1.5f);
        if (cellHot)
          g.DrawRoundRect(VoLumColors::GOLD, barR, 1.5f, nullptr, 0.85f);
      }
      else
      {
        const float combinedW =
          MeasureTextWidth(g, lblTxt, pc.label.c_str()) + MeasureTextWidth(g, valTxt, pc.value.c_str()) + 6.f;
        if (combinedW <= cell.W())
        {
          const IRECT textR(cell.L, cell.T, cell.R, cell.T + 15.f);
          g.DrawText(lblTxt, pc.label.c_str(), textR);
          g.DrawText(valTxt, pc.value.c_str(), textR);
        }
        else
        {
          const IRECT topR(cell.L, cell.T, cell.R, cell.T + 12.f);
          const IRECT botR(cell.L, cell.T + 12.f, cell.R, cell.B);
          g.DrawText(lblTxt, pc.label.c_str(), topR);
          g.DrawText(IText(10.f, valCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle), pc.value.c_str(), botR);
        }
      }
    }
  }

  void DrawRigSheet(IGraphics& g)
  {
    using namespace volum::build_b;

    if (!g.CheckLayer(mSheetHeaderLayer))
    {
      g.StartLayer(this, mGeom.sheetHeader.As<IRECT>());
      DrawRigSheetHeader(g);
      mSheetHeaderLayer = g.EndLayer();
    }

    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      if (mSheetCardSkipCache[static_cast<size_t>(i)] || (mSheetDrag.Active() && mSheetDrag.unit == u))
        continue;
      if (!g.CheckLayer(mSheetCardLayers[static_cast<size_t>(i)]))
      {
        g.StartLayer(this, mGeom.sheetCards[static_cast<size_t>(i)].card.As<IRECT>());
        DrawRigSheetCard(g, i);
        mSheetCardLayers[static_cast<size_t>(i)] = g.EndLayer();
      }
    }

    g.DrawLayer(mSheetHeaderLayer);
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      auto& lyr = mSheetCardLayers[static_cast<size_t>(i)];
      if (!mSheetCardSkipCache[static_cast<size_t>(i)] && !(mSheetDrag.Active() && mSheetDrag.unit == u) && lyr
          && g.CheckLayer(lyr))
      {
        g.DrawLayer(lyr);
      }
      else
      {
        DrawRigSheetCard(g, i);
        mSheetCardSkipCache[static_cast<size_t>(i)] = false;
      }
    }
  }

  void DrawCustomVault(IGraphics& g)
  {
    const IRECT vr = mGeom.mapRect.As<IRECT>();
    DrawPanelDepth(g, vr, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, vr, 4.f, nullptr, 1.f);
    DrawCornerAccent(g, vr.L + 4.f, vr.T + 4.f, 9.f, false, false, VoLumColors::CUSTOM_ART_BRIGHT);
    DrawCornerAccent(g, vr.R - 4.f, vr.T + 4.f, 9.f, true, false, VoLumColors::CUSTOM_ART_BRIGHT);
    DrawCornerAccent(g, vr.L + 4.f, vr.B - 4.f, 9.f, false, true, VoLumColors::CUSTOM_ART_BRIGHT);
    DrawCornerAccent(g, vr.R - 4.f, vr.B - 4.f, 9.f, true, true, VoLumColors::CUSTOM_ART_BRIGHT);

    const IRECT hdr = mGeom.vaultHeader.As<IRECT>();
    const IRECT addR = mGeom.vaultAddBtn.As<IRECT>();
    const IRECT listR = mGeom.vaultList.As<IRECT>();
    const int n = static_cast<int>(mSnap.customNames.size());

    char hdrBuf[64];
    if (n == 0)
    {
      std::snprintf(hdrBuf, sizeof(hdrBuf), "CUSTOM AMP VAULT  \xC2\xB7  0 AMPS");
    }
    else
    {
      const int firstRow = std::max(0, static_cast<int>(std::floor(mScrollOffset / kVaultRowH)));
      const int visRows = std::max(1, static_cast<int>(std::ceil(listR.H() / kVaultRowH)));
      const int firstIdx = std::min(n, firstRow * kVaultCols + 1);
      const int lastIdx = std::min(n, (firstRow + visRows) * kVaultCols);
      std::snprintf(hdrBuf, sizeof(hdrBuf), "CUSTOM AMP VAULT  \xC2\xB7  %d\xE2\x80\x93%d OF %d", firstIdx, lastIdx, n);
    }
    g.DrawText(IText(11.f, VoLumColors::CUSTOM_ART_BRIGHT, "Josefin-Bold", EAlign::Near, EVAlign::Middle), hdrBuf,
               IRECT(hdr.L + 2.f, hdr.T, addR.L - 8.f, hdr.B));

    const bool hovAdd = (mHover.kind == HoverKind::VaultAdd);
    g.FillRoundRect(hovAdd ? VoLumColors::SEL_BG : IColor(34, 120, 210, 220), addR, 3.f);
    g.DrawRoundRect(hovAdd ? VoLumColors::GOLD : VoLumColors::CUSTOM_ART_BRIGHT, addR, 3.f, nullptr, 1.15f);
    g.DrawText(IText(10.5f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "+ NEW CUSTOM",
               IRECT(addR.L, addR.T + 1.f, addR.R, addR.B));

    g.DrawLine(VoLumColors::DIVIDER, vr.L + 8.f, hdr.B + 3.f, vr.R - 8.f, hdr.B + 3.f);

    if (n == 0)
    {
      g.DrawText(IText(12.f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                 "No custom NAM amps in your library yet",
                 IRECT(listR.L + 16.f, listR.MH() - 34.f, listR.R - 16.f, listR.MH() - 14.f));
      g.DrawText(IText(10.5f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle),
                 "Import .nam amp captures with custom channels, cabs, and procedural art",
                 IRECT(listR.L + 16.f, listR.MH() - 14.f, listR.R - 16.f, listR.MH() + 4.f));
      const IRECT cta = VaultEmptyAddRect();
      g.FillRoundRect(hovAdd ? VoLumColors::SEL_BG : IColor(36, 120, 210, 220), cta, 4.f);
      g.DrawRoundRect(hovAdd ? VoLumColors::GOLD : VoLumColors::CUSTOM_ART_BRIGHT, cta, 4.f, nullptr, 1.25f);
      g.DrawText(IText(11.f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                 "+ IMPORT / BUILD CUSTOM AMP", IRECT(cta.L, cta.T + 1.f, cta.R, cta.B));
      return;
    }

    g.PathClipRegion(listR);
    for (int i = 0; i < n; ++i)
    {
      const IRECT card = VaultCardRect(i);
      if (card.B < listR.T - 1.f || card.T > listR.B + 1.f)
        continue;

      const bool isMain = (mSnap.activeCustomIdx == i);
      const bool isSup = (mSnap.dualActive && mSnap.supportCustomIdx == i);
      const bool hovCard = (mHover.idx == i
                            && (mHover.kind == HoverKind::VaultCard || mHover.kind == HoverKind::VaultEdit
                                || mHover.kind == HoverKind::VaultDelete));
      const std::string& cid =
        (i < static_cast<int>(mSnap.customIds.size())) ? mSnap.customIds[static_cast<size_t>(i)] : "";
      const bool pinA = (mSnap.hasPinA && !cid.empty() && mSnap.pinACustomId == cid);
      const bool pinB = (mSnap.hasPinB && !cid.empty() && mSnap.pinBCustomId == cid);

      DrawVoLumSelection(g, card, isMain, hovCard, VoLumSelectionStyle::ListTeal, 3.f, 0.f);
      if (isSup)
        g.DrawRoundRect(VoLumColors::TEAL, card, 3.f, nullptr, 1.25f);
      else if (!isMain)
        g.DrawRoundRect(hovCard ? VoLumColors::GOLD_DIM : IColor(44, 200, 162, 78), card, 3.f, nullptr, 0.85f);

      const IRECT thumb(card.L + 5.f, card.MH() - 11.f, card.L + 27.f, card.MH() + 11.f);
      const int art = (i < static_cast<int>(mSnap.customArts.size()))
                        ? std::clamp(mSnap.customArts[static_cast<size_t>(i)], 0, volum::custom::kNumCustomArts - 1)
                        : 0;
      g.FillRoundRect(VoLumColors::HERO_BG, thumb, 2.5f);
      if (mCustomArtLayers[static_cast<size_t>(art)] && g.CheckLayer(mCustomArtLayers[static_cast<size_t>(art)]))
        g.DrawFittedLayer(mCustomArtLayers[static_cast<size_t>(art)], thumb.GetPadded(-1.f), nullptr);
      g.DrawRoundRect(isMain ? VoLumColors::GOLD : IColor(72, 120, 210, 220), thumb, 2.5f, nullptr, 0.85f);

      const IRECT penR = VaultPenRect(card);
      const IRECT binR = VaultBinRect(card);
      const bool showTools = hovCard || isMain || isSup;
      float nameRight = showTools ? (penR.L - 4.f) : (card.R - 6.f);

      if (pinA || pinB)
      {
        const IRECT pb(nameRight - 15.f, card.MH() - 7.f, nameRight, card.MH() + 7.f);
        const IColor pCol = pinA ? VoLumColors::GOLD : VoLumColors::TEAL;
        g.FillRoundRect(IColor(232, 14, 14, 22), pb, 2.f);
        g.DrawRoundRect(pCol, pb, 2.f, nullptr, 0.9f);
        g.DrawText(IText(10.f, pCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle), pinA ? "A" : "B",
                   IRECT(pb.L, pb.T + 0.5f, pb.R, pb.B));
        nameRight = pb.L - 3.f;
      }
      if (isSup)
      {
        const IRECT sb(nameRight - 28.f, card.MH() - 7.f, nameRight, card.MH() + 7.f);
        g.FillRoundRect(IColor(232, 14, 32, 36), sb, 2.f);
        g.DrawRoundRect(VoLumColors::TEAL, sb, 2.f, nullptr, 0.9f);
        g.DrawText(IText(10.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "SUP",
                   IRECT(sb.L, sb.T + 0.5f, sb.R, sb.B));
        nameRight = sb.L - 3.f;
      }

      const IRECT nameR(thumb.R + 6.f, card.T + 1.f, nameRight, card.B);
      const IText nameTxt(10.5f, isMain ? VoLumColors::GOLD : (isSup ? VoLumColors::TEAL : VoLumColors::TEXT_BRIGHT),
                          "Josefin-Bold", EAlign::Near, EVAlign::Middle);
      const std::string fitNm =
        FitTextToWidth(g, nameTxt, mSnap.customNames[static_cast<size_t>(i)].c_str(), nameR.W());
      g.DrawText(nameTxt, fitNm.c_str(), nameR);

      if (showTools)
      {
        const bool hovPen = (mHover.kind == HoverKind::VaultEdit && mHover.idx == i);
        const bool hovBin = (mHover.kind == HoverKind::VaultDelete && mHover.idx == i);
        if (hovPen)
          g.FillRoundRect(VoLumColors::SEL_BG_SOFT, penR, 2.f);
        if (hovBin)
          g.FillRoundRect(VoLumColors::DANGER_FILL, binR, 2.f);
        volum::build_b::glyphs::DrawPenGlyph(g, penR, hovPen ? VoLumColors::GOLD : VoLumColors::CREAM_DIM);
        volum::build_b::glyphs::DrawBinGlyph(g, binR, hovBin ? VoLumColors::DANGER : VoLumColors::CREAM_DIM);
      }
    }
    g.PathClipRegion();

    const float contentH = VaultContentH();
    if (volum::amplist::Scrollable(contentH, listR.H()))
    {
      const auto sm = volum::amplist::ComputeScroll(listR.T, listR.B, listR.H(), contentH, mScrollOffset);
      const IRECT track = VoLumScrollTrackRect(listR);
      const IRECT thumb(track.L, sm.thumbY, track.R, sm.thumbY + sm.thumbH);
      DrawVoLumScrollbar(g, track, thumb, mDraggingScroll);
    }
  }

  volum::build_b::Rect mStageBounds;
  volum::build_b::AtlasGeometry mGeom;
  volum::build_b::AtlasSnapshot mSnap;
  Callbacks mCbs;
  HoverState mHover{};
  volum::build_b::SheetParamDragState mSheetDrag{};
  volum::keyboard::WheelAccumulator mSheetWheel{};
  float mScrollOffset = 0.f;
  bool mDraggingScroll = false;
  float mDragGrabDY = 0.f;
  ILayerPtr mMapBaseLayer;
  ILayerPtr mSheetHeaderLayer;
  std::array<ILayerPtr, volum::build_b::kRackUnitCount> mSheetCardLayers{};
  std::array<bool, volum::build_b::kRackUnitCount> mSheetCardSkipCache{};
  std::array<ILayerPtr, volum::custom::kNumCustomArts> mCustomArtLayers{};
  std::array<volum::textfit::Memo, volum::kAmpCount> mJewelLabelMemos{};
  std::array<volum::textfit::Memo, volum::build_b::kRackUnitCount> mSheetCapMemos{};
  volum::textfit::Memo mSheetHdrMemo;
  std::string mParamTipScratch;
  volum::ui::SecondPressGate mSecondPress;
};
