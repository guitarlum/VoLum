#pragma once

// VoLumSonicAtlasControl.h — Full-workspace 2D Sonic Constellation Map,
// Amp Dossier Card, Scrollable Custom Amps Tray, and Live Pedal Audition Bar
// for Entry B (The Sonic Atlas & Live Rack).
//
// Performance guarantees:
//   - Static 2D map grid + 15 factory fractal jewels cached in mMapBaseLayer
//   - Inspected amp dossier hero art cached in mDossierArtLayer
//   - All 13 custom amp thumbnail styles cached in mCustomArtLayers
//   - Equality-gated SyncState() => zero idle repaints!

#include "VoLumAmpListScroll.h"
#include "VoLumBuildBChrome.h"
#include "VoLumBuildBLayout.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumSecondPress.h"
#include "VoLumSonicAtlasCatalog.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace volum::build_b
{

struct AtlasSnapshot
{
  int activeFactoryIdx = 0;
  int activeCustomIdx = -1; // -1 => factory amp is active
  int pinAFactoryIdx = 14; // -1 if custom
  std::string pinACustomId;
  int pinBFactoryIdx = 3; // -1 if custom
  std::string pinBCustomId;
  std::vector<std::string> customIds;
  std::vector<std::string> customNames;
  std::vector<int> customArts;
  bool preLocked = false;
  bool preDirty = false;
  bool postLocked = false;
  bool postDirty = false;
  std::array<bool, kRackUnitCount> fxActive{};
  std::array<std::string, kRackUnitCount> fxSubTag{};

  bool operator==(const AtlasSnapshot& o) const
  {
    return activeFactoryIdx == o.activeFactoryIdx && activeCustomIdx == o.activeCustomIdx
           && pinAFactoryIdx == o.pinAFactoryIdx && pinACustomId == o.pinACustomId && pinBFactoryIdx == o.pinBFactoryIdx
           && pinBCustomId == o.pinBCustomId && customIds == o.customIds && customNames == o.customNames
           && customArts == o.customArts && preLocked == o.preLocked && preDirty == o.preDirty
           && postLocked == o.postLocked && postDirty == o.postDirty && fxActive == o.fxActive
           && fxSubTag == o.fxSubTag;
  }
  bool operator!=(const AtlasSnapshot& o) const { return !(*this == o); }
};

} // namespace volum::build_b

class VoLumSonicAtlasControl : public IControl
{
public:
  struct Callbacks
  {
    std::function<void(int factoryIdx, bool openRack)> onSelectFactory;
    std::function<void(int customIdx, bool openRack)> onSelectCustom;
    std::function<void()> onAddCustom;
    std::function<void(int customIdx)> onEditCustom;
    std::function<void(int customIdx)> onDeleteCustom;
    std::function<void(bool isSlotA, const volum::build_b::AmpRef& ref)> onPinAB;
    std::function<void()> onOpenRack;
    std::function<void()> onToggleHoldPedals;
    std::function<void(bool isPre)> onStoreSection;
    std::function<void(volum::build_b::RackUnit unit)> onToggleFxBypass;
    std::function<void(volum::build_b::RackUnit unit)> onJumpToFx;
  };

  VoLumSonicAtlasControl(const IRECT& bounds, Callbacks cbs)
  : IControl(bounds)
  , mCbs(std::move(cbs))
  {
    mGeom = volum::build_b::ComputeAtlasGeometry(volum::build_b::FromRect(bounds));
  }

  void SyncState(const volum::build_b::AtlasSnapshot& snap)
  {
    if (mSnap == snap)
      return;
    const bool customCountChanged = (mSnap.customIds.size() != snap.customIds.size());
    mSnap = snap;
    if (customCountChanged)
      ClampCustomScroll();
    SetDirty(false);
  }

  void ScrollToRevealCustom(int idx)
  {
    if (idx < 0 || idx >= static_cast<int>(mSnap.customNames.size()))
      return;
    const float top = static_cast<float>(idx) * kCustomRowH;
    const float bot = top + kCustomRowH;
    const float viewH = mGeom.customList.H();
    if (top < mScrollOffset)
      mScrollOffset = top;
    else if (bot > mScrollOffset + viewH)
      mScrollOffset = bot - viewH;
    ClampCustomScroll();
    SetDirty(false);
  }

  void OnResize() override
  {
    mGeom = volum::build_b::ComputeAtlasGeometry(volum::build_b::FromRect(mRECT));
    mMapBaseLayer = nullptr;
    mDossierArtLayer = nullptr;
    ClampCustomScroll();
  }

  void OnRescale() override
  {
    mMapBaseLayer = nullptr;
    mDossierArtLayer = nullptr;
    for (auto& l : mCustomArtLayers)
      l = nullptr;
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::build_b;

    // 1. Ensure cached layers are built BEFORE setting any clip regions.
    EnsureMapBaseLayer(g);
    EnsureDossierArtLayer(g);
    EnsureCustomArtLayers(g);

    // 2. Draw 2D Sonic Constellation Map + dynamic selection/hover/pin rings
    DrawMap(g);

    // 3. Draw Top-Right Amp Dossier Card
    DrawDossier(g);

    // 4. Draw Bottom-Right Scrollable Custom Amps Tray
    DrawCustomTray(g);

    // 5. Draw Bottom Live Pedal Audition Bar
    DrawAuditionBar(g);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);

    // Custom scrollbar grab
    const float contentH = CustomContentH();
    const IRECT listR = mGeom.customList.As<IRECT>();
    const float rowR = CustomRowRight();
    if (volum::amplist::Scrollable(contentH, listR.H()) && listR.Contains(x, y) && x >= rowR)
    {
      const auto sm = volum::amplist::ComputeScroll(listR.T, listR.B, listR.H(), contentH, mScrollOffset);
      if (y >= sm.thumbY && y <= sm.thumbY + sm.thumbH)
        mDragGrabDY = y - sm.thumbY;
      else
        mDragGrabDY = sm.thumbH * 0.5f;
      mDraggingScroll = true;
      mScrollOffset = volum::amplist::ThumbYToScroll(y - mDragGrabDY, sm.trackTop, sm.trackH, sm.thumbH, sm.maxScroll);
      SetDirty(false);
      return;
    }

    // Dossier action buttons
    if (mGeom.dossierPinA.Contains(x, y))
    {
      if (mCbs.onPinAB)
        mCbs.onPinAB(true, InspectedAmpRef());
      return;
    }
    if (mGeom.dossierPinB.Contains(x, y))
    {
      if (mCbs.onPinAB)
        mCbs.onPinAB(false, InspectedAmpRef());
      return;
    }
    if (mGeom.dossierEditBtn.Contains(x, y))
    {
      if (mCbs.onOpenRack)
        mCbs.onOpenRack();
      return;
    }

    // Custom tray "+ NEW"
    if (mGeom.customAddBtn.Contains(x, y))
    {
      if (mCbs.onAddCustom)
        mCbs.onAddCustom();
      return;
    }

    // Custom tray rows (edit, delete, or select)
    if (listR.Contains(x, y))
    {
      const int idx = HitCustomRow(x, y);
      if (idx >= 0 && idx < static_cast<int>(mSnap.customNames.size()))
      {
        const IRECT r = CustomRowRect(idx);
        const IRECT binR = CustomBinRect(r);
        const IRECT penR = CustomPenRect(r);
        if (binR.Contains(x, y))
        {
          if (mCbs.onDeleteCustom)
            mCbs.onDeleteCustom(idx);
          return;
        }
        if (penR.Contains(x, y))
        {
          if (mCbs.onEditCustom)
            mCbs.onEditCustom(idx);
          return;
        }
        if (mCbs.onSelectCustom)
          mCbs.onSelectCustom(idx, false);
        return;
      }
    }

    // 2D Map factory jewels (single-click auditions in Atlas)
    const int jewel = HitJewel(x, y);
    if (jewel >= 0)
    {
      if (mCbs.onSelectFactory)
        mCbs.onSelectFactory(jewel, false);
      return;
    }

    // Live Pedal Audition Bar
    if (mGeom.auditionHoldBtn.Contains(x, y))
    {
      if (mCbs.onToggleHoldPedals)
        mCbs.onToggleHoldPedals();
      return;
    }
    if (mSnap.preLocked && mSnap.preDirty && mGeom.auditionStorePreBtn.Contains(x, y))
    {
      if (mCbs.onStoreSection)
        mCbs.onStoreSection(true);
      return;
    }
    if (mSnap.postLocked && mSnap.postDirty && mGeom.auditionStorePostBtn.Contains(x, y))
    {
      if (mCbs.onStoreSection)
        mCbs.onStoreSection(false);
      return;
    }
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      if (mGeom.auditionChips[static_cast<size_t>(i)].Contains(x, y))
      {
        const auto u = static_cast<RackUnit>(i);
        if (mod.R)
        {
          if (mCbs.onJumpToFx)
            mCbs.onJumpToFx(u);
        }
        else if (mCbs.onToggleFxBypass)
        {
          mCbs.onToggleFxBypass(u);
        }
        return;
      }
    }
  }

  // Double-clicking a factory jewel or custom amp selects it AND jumps straight to Live Rack.
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    using namespace volum::build_b;
    if (!mSecondPress.Take())
      return;

    const int jewel = HitJewel(x, y);
    if (jewel >= 0)
    {
      if (mCbs.onSelectFactory)
        mCbs.onSelectFactory(jewel, true);
      return;
    }

    const IRECT listR = mGeom.customList.As<IRECT>();
    if (listR.Contains(x, y) && x < CustomRowRight())
    {
      const int idx = HitCustomRow(x, y);
      if (idx >= 0 && idx < static_cast<int>(mSnap.customNames.size()))
      {
        const IRECT r = CustomRowRect(idx);
        if (!CustomBinRect(r).Contains(x, y) && !CustomPenRect(r).Contains(x, y))
        {
          if (mCbs.onSelectCustom)
            mCbs.onSelectCustom(idx, true);
          return;
        }
      }
    }

    // Allow fast double-click toggling on audition pedal chips
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      if (mGeom.auditionChips[static_cast<size_t>(i)].Contains(x, y))
      {
        OnMouseDown(x, y, mod);
        return;
      }
    }
  }

  void OnMouseDrag(float, float y, float, float, const IMouseMod&) override
  {
    if (!mDraggingScroll)
      return;
    const IRECT listR = mGeom.customList.As<IRECT>();
    const auto sm = volum::amplist::ComputeScroll(listR.T, listR.B, listR.H(), CustomContentH(), mScrollOffset);
    mScrollOffset = volum::amplist::ThumbYToScroll(y - mDragGrabDY, sm.trackTop, sm.trackH, sm.thumbH, sm.maxScroll);
    SetDirty(false);
  }

  void OnMouseUp(float, float, const IMouseMod&) override { mDraggingScroll = false; }

  void OnMouseWheel(float x, float y, const IMouseMod&, float d) override
  {
    if (!mGeom.customTray.Contains(x, y))
      return;
    const float contentH = CustomContentH();
    const float viewH = mGeom.customList.H();
    if (!volum::amplist::Scrollable(contentH, viewH))
      return;
    mScrollOffset = std::clamp(mScrollOffset - d * kCustomRowH * 2.f, 0.f, std::max(0.f, contentH - viewH));
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const HoverState next = HitHover(x, y);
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
  static constexpr float kCustomRowH = 26.f;

  enum class HoverKind
  {
    None,
    Jewel,
    PinA,
    PinB,
    EditRig,
    CustomAdd,
    CustomRow,
    CustomEdit,
    CustomDelete,
    HoldBtn,
    StorePre,
    StorePost,
    AuditionChip
  };

  struct HoverState
  {
    HoverKind kind = HoverKind::None;
    int idx = -1;
    bool operator==(const HoverState& o) const { return kind == o.kind && idx == o.idx; }
  };

  volum::build_b::AmpRef InspectedAmpRef() const
  {
    using namespace volum::build_b;
    if (mHover.kind == HoverKind::Jewel && mHover.idx >= 0 && mHover.idx < volum::kAmpCount)
      return AmpRef::Factory(mHover.idx);
    if ((mHover.kind == HoverKind::CustomRow || mHover.kind == HoverKind::CustomEdit
         || mHover.kind == HoverKind::CustomDelete)
        && mHover.idx >= 0 && mHover.idx < static_cast<int>(mSnap.customIds.size()))
      return AmpRef::Custom(mSnap.customIds[static_cast<size_t>(mHover.idx)]);
    if (mSnap.activeCustomIdx >= 0 && mSnap.activeCustomIdx < static_cast<int>(mSnap.customIds.size()))
      return AmpRef::Custom(mSnap.customIds[static_cast<size_t>(mSnap.activeCustomIdx)]);
    return AmpRef::Factory(mSnap.activeFactoryIdx);
  }

  int InspectedCustomIndex() const
  {
    if ((mHover.kind == HoverKind::CustomRow || mHover.kind == HoverKind::CustomEdit
         || mHover.kind == HoverKind::CustomDelete)
        && mHover.idx >= 0 && mHover.idx < static_cast<int>(mSnap.customIds.size()))
      return mHover.idx;
    if (mHover.kind == HoverKind::Jewel)
      return -1;
    return mSnap.activeCustomIdx;
  }

  int InspectedFactoryIndex() const
  {
    if (mHover.kind == HoverKind::Jewel && mHover.idx >= 0 && mHover.idx < volum::kAmpCount)
      return mHover.idx;
    return std::clamp(mSnap.activeFactoryIdx, 0, volum::kAmpCount - 1);
  }

  float CustomContentH() const { return static_cast<float>(mSnap.customNames.size()) * kCustomRowH; }

  float CustomRowRight() const
  {
    return volum::amplist::RowRightX(mGeom.customList.R, CustomContentH(), mGeom.customList.H());
  }

  void ClampCustomScroll()
  {
    const float maxS = std::max(0.f, CustomContentH() - mGeom.customList.H());
    mScrollOffset = std::clamp(mScrollOffset, 0.f, maxS);
  }

  IRECT CustomRowRect(int idx) const
  {
    const float top = mGeom.customList.T + static_cast<float>(idx) * kCustomRowH - mScrollOffset;
    return IRECT(mGeom.customList.L, top, CustomRowRight(), top + kCustomRowH - 1.f);
  }

  static IRECT CustomBinRect(const IRECT& row) { return IRECT(row.R - 20.f, row.T + 3.f, row.R - 2.f, row.B - 3.f); }
  static IRECT CustomPenRect(const IRECT& row) { return IRECT(row.R - 40.f, row.T + 3.f, row.R - 22.f, row.B - 3.f); }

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

  int HitCustomRow(float x, float y) const
  {
    if (!mGeom.customList.Contains(x, y) || x >= CustomRowRight())
      return -1;
    const int idx = static_cast<int>((y - mGeom.customList.T + mScrollOffset) / kCustomRowH);
    if (idx < 0 || idx >= static_cast<int>(mSnap.customNames.size()))
      return -1;
    return idx;
  }

  HoverState HitHover(float x, float y) const
  {
    using namespace volum::build_b;
    const int j = HitJewel(x, y);
    if (j >= 0)
      return {HoverKind::Jewel, j};
    if (mGeom.dossierPinA.Contains(x, y))
      return {HoverKind::PinA, -1};
    if (mGeom.dossierPinB.Contains(x, y))
      return {HoverKind::PinB, -1};
    if (mGeom.dossierEditBtn.Contains(x, y))
      return {HoverKind::EditRig, -1};
    if (mGeom.customAddBtn.Contains(x, y))
      return {HoverKind::CustomAdd, -1};

    const int ci = HitCustomRow(x, y);
    if (ci >= 0)
    {
      const IRECT r = CustomRowRect(ci);
      if (CustomBinRect(r).Contains(x, y))
        return {HoverKind::CustomDelete, ci};
      if (CustomPenRect(r).Contains(x, y))
        return {HoverKind::CustomEdit, ci};
      return {HoverKind::CustomRow, ci};
    }

    if (mGeom.auditionHoldBtn.Contains(x, y))
      return {HoverKind::HoldBtn, -1};
    if (mSnap.preLocked && mSnap.preDirty && mGeom.auditionStorePreBtn.Contains(x, y))
      return {HoverKind::StorePre, -1};
    if (mSnap.postLocked && mSnap.postDirty && mGeom.auditionStorePostBtn.Contains(x, y))
      return {HoverKind::StorePost, -1};

    for (int i = 0; i < kRackUnitCount; ++i)
      if (mGeom.auditionChips[static_cast<size_t>(i)].Contains(x, y))
        return {HoverKind::AuditionChip, i};

    return {};
  }

  void UpdateTooltip()
  {
    switch (mHover.kind)
    {
      case HoverKind::Jewel: SetTooltip("Click to audition amp; double-click to edit in Live Rack"); break;
      case HoverKind::PinA: SetTooltip("Pin inspected amp to Compare Slot A"); break;
      case HoverKind::PinB: SetTooltip("Pin inspected amp to Compare Slot B"); break;
      case HoverKind::EditRig: SetTooltip("Switch to Live Rack to dial this amp & effects"); break;
      case HoverKind::CustomAdd: SetTooltip("Import or build a new custom NAM amp"); break;
      case HoverKind::CustomRow: SetTooltip("Click to audition custom amp; double-click to edit in Live Rack"); break;
      case HoverKind::CustomEdit: SetTooltip("Edit custom amp"); break;
      case HoverKind::CustomDelete: SetTooltip("Delete custom amp"); break;
      case HoverKind::HoldBtn: SetTooltip("Hold Pedals: lock PRE & POST pedal settings across amp changes"); break;
      case HoverKind::StorePre: SetTooltip("Store locked PRE pedals into current amp"); break;
      case HoverKind::StorePost: SetTooltip("Store locked POST pedals into current amp"); break;
      case HoverKind::AuditionChip:
        SetTooltip("Left-click: toggle pedal ON/OFF | Right-click: open in Live Rack");
        break;
      default: SetTooltip(""); break;
    }
  }

  void EnsureMapBaseLayer(IGraphics& g)
  {
    if (g.CheckLayer(mMapBaseLayer))
      return;
    const IRECT mr = mGeom.mapRect.As<IRECT>();
    g.StartLayer(this, mr);

    // Rich dark constellation well with dual ambient corner blooms
    DrawInsetWell(g, mr, 4.f);
    DrawSoftGlowCircle(g, mr.L + mr.W() * 0.18f, mr.T + mr.H() * 0.28f, mr.W() * 0.42f, IColor(28, 91, 196, 196));
    DrawSoftGlowCircle(g, mr.R - mr.W() * 0.16f, mr.T + mr.H() * 0.34f, mr.W() * 0.44f, IColor(28, 232, 148, 72));

    // Brass coordinate gridlines (25% / 50% / 75%)
    const IColor gridMinor(24, 200, 162, 78);
    const IColor gridMajor(44, 200, 162, 78);
    for (int i = 1; i <= 3; ++i)
    {
      const float frac = static_cast<float>(i) * 0.25f;
      const float gx = mr.L + mr.W() * frac;
      const float gy = mr.T + mr.H() * frac;
      g.DrawLine(i == 2 ? gridMajor : gridMinor, gx, mr.T + 18.f, gx, mr.B - 18.f);
      g.DrawLine(i == 2 ? gridMajor : gridMinor, mr.L + 12.f, gy, mr.R - 12.f, gy);
    }

    // Subtle quadrant family watermarks
    const IText wm(9.f, IColor(86, 200, 162, 78), "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const IText wmR(9.f, IColor(86, 200, 162, 78), "Josefin-Bold", EAlign::Far, EVAlign::Middle);
    g.DrawText(wm, "CLEAN & CHIME", IRECT(mr.L + 12.f, mr.T + 5.f, mr.MW() - 6.f, mr.T + 18.f));
    g.DrawText(wmR, "TIGHT & MODERN HI-GAIN", IRECT(mr.MW() + 6.f, mr.T + 5.f, mr.R - 12.f, mr.T + 18.f));
    g.DrawText(wm, "VINTAGE WARMTH", IRECT(mr.L + 12.f, mr.B - 20.f, mr.MW() - 6.f, mr.B - 6.f));
    g.DrawText(wmR, "CRUNCH & CLASSIC ROAR", IRECT(mr.MW() + 6.f, mr.B - 20.f, mr.R - 12.f, mr.B - 6.f));

    // Bottom center X-axis caption with crisp vector brass arrows
    {
      const float ay = mr.B - 13.f;
      const float cx = mr.MW();
      g.DrawText(IText(8.5f, VoLumColors::TEAL_DIM, "Josefin-Bold", EAlign::Far, EVAlign::Middle), "CLEAN",
                 IRECT(cx - 122.f, ay - 6.f, cx - 64.f, ay + 7.f));
      g.DrawText(IText(8.5f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "GAIN",
                 IRECT(cx - 24.f, ay - 6.f, cx + 24.f, ay + 7.f));
      g.DrawText(IText(8.5f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "HI-GAIN",
                 IRECT(cx + 64.f, ay - 6.f, cx + 132.f, ay + 7.f));
      const IColor arrCol = VoLumColors::GOLD_DIM;
      g.DrawLine(arrCol, cx - 58.f, ay, cx - 26.f, ay, nullptr, 1.1f);
      g.DrawLine(arrCol, cx - 58.f, ay, cx - 54.f, ay - 2.8f, nullptr, 1.1f);
      g.DrawLine(arrCol, cx - 58.f, ay, cx - 54.f, ay + 2.8f, nullptr, 1.1f);
      g.DrawLine(arrCol, cx + 26.f, ay, cx + 58.f, ay, nullptr, 1.1f);
      g.DrawLine(arrCol, cx + 58.f, ay, cx + 54.f, ay - 2.8f, nullptr, 1.1f);
      g.DrawLine(arrCol, cx + 58.f, ay, cx + 54.f, ay + 2.8f, nullptr, 1.1f);
    }

    // All 15 factory amp fractal jewels
    const IColor thmBright(225, 130, 218, 226);
    const IColor thmDim(125, 100, 182, 205);
    for (int i = 0; i < volum::kAmpCount; ++i)
    {
      const IRECT jr = mGeom.jewelRects[static_cast<size_t>(i)].As<IRECT>();
      g.FillRoundRect(IColor(235, 12, 13, 20), jr, 4.f);
      DrawSidebarMiniFractal(g, jr.GetPadded(-3.f), FractalCaseForAmp(i), thmBright, thmDim);
      g.DrawRoundRect(IColor(75, 120, 195, 210), jr, 4.f, nullptr, 1.f);
    }

    // Frame + corners
    g.DrawRoundRect(VoLumColors::FRAME, mr, 4.f, nullptr, 1.f);
    DrawCornerAccent(g, mr.L + 4.f, mr.T + 4.f, 10.f, false, false, VoLumColors::GOLD_DIM);
    DrawCornerAccent(g, mr.R - 4.f, mr.T + 4.f, 10.f, true, false, VoLumColors::GOLD_DIM);
    DrawCornerAccent(g, mr.L + 4.f, mr.B - 4.f, 10.f, false, true, VoLumColors::GOLD_DIM);
    DrawCornerAccent(g, mr.R - 4.f, mr.B - 4.f, 10.f, true, true, VoLumColors::GOLD_DIM);

    mMapBaseLayer = g.EndLayer();
  }

  void EnsureDossierArtLayer(IGraphics& g)
  {
    const int customIdx = InspectedCustomIndex();
    const bool isCustom = (customIdx >= 0 && customIdx < static_cast<int>(mSnap.customArts.size()));
    const int artKey = isCustom ? mSnap.customArts[static_cast<size_t>(customIdx)] : InspectedFactoryIndex();

    if (mDossierArtLayer && g.CheckLayer(mDossierArtLayer) && mCachedDossierIsCustom == isCustom
        && mCachedDossierKey == artKey)
      return;

    mCachedDossierIsCustom = isCustom;
    mCachedDossierKey = artKey;

    const IRECT ar = mGeom.dossierArt.As<IRECT>();
    g.StartLayer(this, ar);
    g.FillRoundRect(VoLumColors::HERO_BG, ar, 3.f);
    if (isCustom)
      DrawCustomAmpArt(g, ar.GetPadded(-2.f), artKey);
    else
      DrawHeroFractalArt(g, ar.GetPadded(-2.f), FractalCaseForAmp(artKey));
    g.DrawRoundRect(VoLumColors::HERO_BORDER, ar, 3.f, nullptr, 1.f);
    DrawCornerAccent(g, ar.L + 3.f, ar.T + 3.f, 7.f, false, false, VoLumColors::HERO_CORNER);
    DrawCornerAccent(g, ar.R - 3.f, ar.T + 3.f, 7.f, true, false, VoLumColors::HERO_CORNER);
    mDossierArtLayer = g.EndLayer();
  }

  void EnsureCustomArtLayers(IGraphics& g)
  {
    if (mSnap.customNames.empty())
      return;
    const IRECT r(0.f, 0.f, 20.f, 20.f);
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

  void DrawMap(IGraphics& g)
  {
    const IRECT mr = mGeom.mapRect.As<IRECT>();
    if (mMapBaseLayer && g.CheckLayer(mMapBaseLayer))
      g.DrawFittedLayer(mMapBaseLayer, mr, nullptr);

    // Dynamic selection halos, hover highlights, pin badges, and nameplates
    for (int i = 0; i < volum::kAmpCount; ++i)
    {
      const IRECT jr = mGeom.jewelRects[static_cast<size_t>(i)].As<IRECT>();
      const IRECT lr = mGeom.labelRects[static_cast<size_t>(i)].As<IRECT>();
      const bool active = (mSnap.activeCustomIdx < 0 && mSnap.activeFactoryIdx == i);
      const bool hovered = (mHover.kind == HoverKind::Jewel && mHover.idx == i);
      const bool pinA = (mSnap.pinACustomId.empty() && mSnap.pinAFactoryIdx == i);
      const bool pinB = (mSnap.pinBCustomId.empty() && mSnap.pinBFactoryIdx == i);

      if (active)
      {
        DrawSoftGlowCircle(g, jr.MW(), jr.MH(), 28.f, IColor(95, 252, 222, 145));
        g.DrawRoundRect(VoLumColors::GOLD, jr.GetPadded(2.f), 5.f, nullptr, 1.8f);
      }
      else if (hovered)
      {
        DrawSoftGlowCircle(g, jr.MW(), jr.MH(), 24.f, IColor(60, 120, 210, 220));
        g.DrawRoundRect(VoLumColors::TEXT_BRIGHT, jr.GetPadded(1.5f), 4.5f, nullptr, 1.35f);
      }

      // Pin badges (top-right corner of jewel)
      if (pinA || pinB)
      {
        const IRECT pb(jr.R - 9.f, jr.T - 5.f, jr.R + 5.f, jr.T + 8.f);
        const IColor pBg = pinA ? VoLumColors::GOLD : VoLumColors::TEAL;
        g.FillRoundRect(pBg, pb, 2.5f);
        g.DrawText(IText(8.f, IColor(255, 16, 14, 10), "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                   pinA ? "A" : "B", IRECT(pb.L, pb.T + 0.5f, pb.R, pb.B));
      }

      // Crisp pill nameplate beneath jewel
      const char* name = volum::atlas::MetaForAmp(i).shortName;
      const IColor txtCol = active ? VoLumColors::GOLD : (hovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEXT_MED);
      if (active || hovered)
        g.FillRoundRect(IColor(200, 12, 12, 19), lr, 2.5f);
      g.DrawText(IText(9.f, txtCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle), name,
                 IRECT(lr.L, lr.T + 0.5f, lr.R, lr.B));
    }
  }

  void DrawDossier(IGraphics& g)
  {
    const IRECT card = mGeom.dossierCard.As<IRECT>();
    const IRECT artR = mGeom.dossierArt.As<IRECT>();
    DrawPanelDepth(g, card, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, card, 4.f, nullptr, 1.f);

    if (mDossierArtLayer && g.CheckLayer(mDossierArtLayer))
      g.DrawFittedLayer(mDossierArtLayer, artR, nullptr);

    const int customIdx = InspectedCustomIndex();
    const bool isCustom = (customIdx >= 0 && customIdx < static_cast<int>(mSnap.customNames.size()));

    std::string title;
    std::string voice;
    std::string tagline;
    int gainRating = 0;

    if (isCustom)
    {
      title = mSnap.customNames[static_cast<size_t>(customIdx)];
      voice = "CUSTOM NAM AMP";
      tagline = "User-imported Neural Amp Modeler profile. Click Edit Rig to dial tone & cabs.";
      gainRating = 0;
    }
    else
    {
      const int fi = InspectedFactoryIndex();
      const auto& meta = volum::atlas::MetaForAmp(fi);
      title = volum::kAmps[fi].displayName;
      voice = std::string(meta.familyLabel) + "  |  " + meta.voice;
      tagline = meta.tagline;
      gainRating = meta.gainRating;
    }

    // Name
    const IRECT nameR(card.L + 10.f, artR.B + 5.f, card.R - 10.f, artR.B + 27.f);
    const IText nameTxt(17.5f, isCustom ? VoLumColors::CUSTOM_ART_BRIGHT : IColor(255, 248, 224, 158), "Poiret-One",
                        EAlign::Near, EVAlign::Middle);
    const std::string fitName = FitTextToWidth(mDossierNameMemo, g, nameTxt, title.c_str(), nameR.W());
    g.DrawText(nameTxt, fitName.c_str(), nameR);

    // Voice + 5-pip Gain Meter
    const IRECT voiceR(card.L + 10.f, nameR.B + 1.f, card.R - (gainRating > 0 ? 58.f : 10.f), nameR.B + 15.f);
    const IText voiceTxt(8.5f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitVoice = FitTextToWidth(mDossierVoiceMemo, g, voiceTxt, voice.c_str(), voiceR.W());
    g.DrawText(voiceTxt, fitVoice.c_str(), voiceR);

    if (gainRating > 0)
    {
      const float py = voiceR.MH();
      for (int p = 0; p < 5; ++p)
      {
        const float px = card.R - 50.f + static_cast<float>(p) * 9.f;
        const bool filled = (p < gainRating);
        g.FillCircle(filled ? VoLumColors::AMBER : IColor(55, 200, 162, 78), px, py, 2.8f);
      }
    }

    // 2-line wrapped tagline
    const IRECT tagR(card.L + 10.f, voiceR.B + 4.f, card.R - 10.f, mGeom.dossierPinA.T - 6.f);
    DrawWrappedTwoLines(
      g, tagR, tagline, IText(9.5f, VoLumColors::TEXT_MED, "Josefin-Sans", EAlign::Near, EVAlign::Top));

    // Action buttons: [ Pin A ] [ Pin B ] [ Edit Rig > ]
    const auto ref = InspectedAmpRef();
    const bool isA = ref.isCustom ? (mSnap.pinACustomId == ref.customId)
                                  : (mSnap.pinACustomId.empty() && mSnap.pinAFactoryIdx == ref.factoryIdx);
    const bool isB = ref.isCustom ? (mSnap.pinBCustomId == ref.customId)
                                  : (mSnap.pinBCustomId.empty() && mSnap.pinBFactoryIdx == ref.factoryIdx);

    auto drawBtn = [&](const IRECT& r, const char* lbl, bool active, bool teal, bool hov) {
      const IColor fill = active ? (teal ? IColor(72, 48, 125, 118) : VoLumColors::SEL_BG)
                                 : (hov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK);
      const IColor border =
        active ? (teal ? VoLumColors::TEAL : VoLumColors::GOLD) : (hov ? VoLumColors::GOLD_DIM : VoLumColors::FRAME);
      const IColor ink = active ? (teal ? VoLumColors::TEAL : VoLumColors::GOLD)
                                : (hov ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEXT_MED);
      g.FillRoundRect(fill, r, 3.f);
      g.DrawRoundRect(border, r, 3.f, nullptr, (active || hov) ? 1.2f : 1.f);
      g.DrawText(
        IText(9.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), lbl, IRECT(r.L, r.T + 1.f, r.R, r.B));
    };

    drawBtn(mGeom.dossierPinA.As<IRECT>(), isA ? "PIN A *" : "PIN A", isA, false, mHover.kind == HoverKind::PinA);
    drawBtn(mGeom.dossierPinB.As<IRECT>(), isB ? "PIN B *" : "PIN B", isB, true, mHover.kind == HoverKind::PinB);
    drawBtn(mGeom.dossierEditBtn.As<IRECT>(), "EDIT RIG >", true, false, mHover.kind == HoverKind::EditRig);
  }

  void DrawCustomTray(IGraphics& g)
  {
    const IRECT tray = mGeom.customTray.As<IRECT>();
    const IRECT hdr = mGeom.customHeader.As<IRECT>();
    const IRECT addBtn = mGeom.customAddBtn.As<IRECT>();
    const IRECT listR = mGeom.customList.As<IRECT>();

    DrawPanelDepth(g, tray, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, tray, 4.f, nullptr, 1.f);

    char hdrBuf[40];
    std::snprintf(hdrBuf, sizeof(hdrBuf), "CUSTOM AMPS (%d)", static_cast<int>(mSnap.customNames.size()));
    g.DrawText(IText(9.5f, VoLumColors::CUSTOM_ART_BRIGHT, "Josefin-Bold", EAlign::Near, EVAlign::Middle), hdrBuf,
               IRECT(hdr.L + 2.f, hdr.T + 1.f, addBtn.L - 4.f, hdr.B));

    // [+ NEW] button
    const bool hovAdd = (mHover.kind == HoverKind::CustomAdd);
    g.FillRoundRect(hovAdd ? VoLumColors::SEL_BG : IColor(24, 120, 210, 220), addBtn, 3.f);
    g.DrawRoundRect(hovAdd ? VoLumColors::GOLD : VoLumColors::CUSTOM_ART_DIM, addBtn, 3.f, nullptr, 1.f);
    g.DrawText(IText(9.f, hovAdd ? VoLumColors::TEXT_BRIGHT : VoLumColors::CUSTOM_ART_BRIGHT, "Josefin-Bold",
                     EAlign::Center, EVAlign::Middle),
               "+ NEW", IRECT(addBtn.L, addBtn.T + 1.f, addBtn.R, addBtn.B));

    g.DrawLine(VoLumColors::DIVIDER, tray.L + 6.f, hdr.B + 1.f, tray.R - 6.f, hdr.B + 1.f);

    if (mSnap.customNames.empty())
    {
      g.DrawText(IText(9.5f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle),
                 "No custom amps yet. Click + NEW.", listR);
      return;
    }

    const float contentH = CustomContentH();
    const bool scrollable = volum::amplist::Scrollable(contentH, listR.H());
    ClampCustomScroll();

    g.PathClipRegion(listR);
    for (int i = 0; i < static_cast<int>(mSnap.customNames.size()); ++i)
    {
      const IRECT row = CustomRowRect(i);
      if (row.B < listR.T - 1.f || row.T > listR.B + 1.f)
        continue;

      const bool sel = (mSnap.activeCustomIdx == i);
      const bool hov = ((mHover.kind == HoverKind::CustomRow || mHover.kind == HoverKind::CustomEdit
                         || mHover.kind == HoverKind::CustomDelete)
                        && mHover.idx == i);

      if (sel)
      {
        g.FillRoundRect(VoLumColors::ITEM_SEL_BG, row, 3.f);
        g.DrawRoundRect(VoLumColors::ITEM_SEL_BORDER, row, 3.f);
        g.FillRect(VoLumColors::GOLD, IRECT(row.L, row.T + 2.f, row.L + 2.5f, row.B - 2.f));
      }
      else if (hov)
      {
        g.FillRoundRect(VoLumColors::ITEM_HOVER, row, 3.f);
      }

      // Cached 20x20 art thumbnail
      const IRECT thumb(row.L + 5.f, row.MH() - 9.f, row.L + 23.f, row.MH() + 9.f);
      const int artId = (i < static_cast<int>(mSnap.customArts.size()))
                          ? (std::max(0, mSnap.customArts[static_cast<size_t>(i)]) % volum::custom::kNumCustomArts)
                          : 0;
      if (mCustomArtLayers[static_cast<size_t>(artId)] && g.CheckLayer(mCustomArtLayers[static_cast<size_t>(artId)]))
        g.DrawFittedLayer(mCustomArtLayers[static_cast<size_t>(artId)], thumb, nullptr);
      g.DrawRect(IColor(64, 120, 195, 210), thumb);

      // Edit / Delete affordances on hover or selection
      const bool showActions = sel || hov;
      const IRECT penR = CustomPenRect(row);
      const IRECT binR = CustomBinRect(row);
      const float nameRight = showActions ? (penR.L - 4.f) : (row.R - 6.f);
      const IRECT nameR(thumb.R + 6.f, row.T + 1.f, nameRight, row.B);
      const IText nt(
        10.5f, sel ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEXT_MED, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
      const std::string fit = FitTextToWidth(g, nt, mSnap.customNames[static_cast<size_t>(i)].c_str(), nameR.W());
      g.DrawText(nt, fit.c_str(), nameR);

      if (showActions)
      {
        const bool hovPen = (mHover.kind == HoverKind::CustomEdit && mHover.idx == i);
        const bool hovBin = (mHover.kind == HoverKind::CustomDelete && mHover.idx == i);
        volum::build_b::glyphs::DrawPenGlyph(g, penR, hovPen ? VoLumColors::GOLD : VoLumColors::CREAM_DIM);
        volum::build_b::glyphs::DrawBinGlyph(g, binR, hovBin ? VoLumColors::DANGER : VoLumColors::CREAM_DIM);
      }
    }
    g.PathClipRegion();

    if (scrollable)
    {
      const auto sm = volum::amplist::ComputeScroll(listR.T, listR.B, listR.H(), contentH, mScrollOffset);
      const IRECT track = VoLumScrollTrackRect(listR);
      const IRECT thumb(track.L, sm.thumbY, track.R, sm.thumbY + sm.thumbH);
      DrawVoLumScrollbar(g, track, thumb, mDraggingScroll);
    }
  }

  void DrawAuditionBar(IGraphics& g)
  {
    using namespace volum::build_b;
    const IRECT bar = mGeom.auditionBar.As<IRECT>();
    DrawPanelDepth(g, bar, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, bar, 4.f, nullptr, 1.f);

    // Left: HOLD PEDALS + mini PRE/POST store buttons
    const IRECT holdR = mGeom.auditionHoldBtn.As<IRECT>();
    const bool allLocked = mSnap.preLocked && mSnap.postLocked;
    const bool partial = (mSnap.preLocked != mSnap.postLocked);
    const bool hovHold = (mHover.kind == HoverKind::HoldBtn);
    g.FillRoundRect(
      allLocked ? VoLumColors::SEL_BG : (hovHold ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK), holdR, 3.f);
    g.DrawRoundRect(allLocked ? VoLumColors::GOLD : (partial ? VoLumColors::AMBER : VoLumColors::FRAME), holdR, 3.f,
                    nullptr, (allLocked || hovHold) ? 1.2f : 1.f);
    const IRECT padR(holdR.L + 5.f, holdR.T + 4.f, holdR.L + 19.f, holdR.B - 4.f);
    volum::build_b::glyphs::DrawPadlock(
      g, padR, allLocked || partial, allLocked ? VoLumColors::GOLD : IColor(255, 166, 152, 134));
    g.DrawText(IText(8.5f, allLocked ? VoLumColors::GOLD : VoLumColors::TEXT_MED, "Josefin-Bold", EAlign::Center,
                     EVAlign::Middle),
               allLocked ? "PEDALS HELD" : "HOLD PEDALS", IRECT(padR.R + 2.f, holdR.T + 1.f, holdR.R - 3.f, holdR.B));

    auto drawMiniStore = [&](const IRECT& r, const char* lbl, bool enabled, bool hov) {
      if (!enabled)
      {
        g.FillRoundRect(IColor(120, 10, 11, 16), r, 2.5f);
        g.DrawRoundRect(IColor(32, 200, 162, 78), r, 2.5f, nullptr, 0.8f);
        g.DrawText(IText(7.5f, IColor(90, 166, 149, 124), "Josefin-Bold", EAlign::Center, EVAlign::Middle), lbl,
                   IRECT(r.L, r.T + 0.5f, r.R, r.B));
        return;
      }
      g.FillRoundRect(hov ? IColor(92, 48, 125, 118) : IColor(60, 48, 125, 118), r, 2.5f);
      g.DrawRoundRect(VoLumColors::TEAL, r, 2.5f, nullptr, 1.f);
      g.DrawText(IText(7.5f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Center, EVAlign::Middle), lbl,
                 IRECT(r.L, r.T + 0.5f, r.R, r.B));
    };
    drawMiniStore(mGeom.auditionStorePreBtn.As<IRECT>(), "SAVE PRE", mSnap.preLocked && mSnap.preDirty,
                  mHover.kind == HoverKind::StorePre);
    drawMiniStore(mGeom.auditionStorePostBtn.As<IRECT>(), "SAVE POST", mSnap.postLocked && mSnap.postDirty,
                  mHover.kind == HoverKind::StorePost);

    // 8 Live Pedal Audition Chips
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto u = static_cast<RackUnit>(i);
      const IRECT cr = mGeom.auditionChips[static_cast<size_t>(i)].As<IRECT>();
      const bool on = mSnap.fxActive[static_cast<size_t>(i)];
      const bool hov = (mHover.kind == HoverKind::AuditionChip && mHover.idx == i);
      const IColor accent = RackUnitHasCapturePicker(u) ? VoLumColors::TEAL : VoLumColors::AMBER;

      g.FillRoundRect(
        on ? accent.WithOpacity(0.18f) : (hov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK), cr, 3.5f);
      g.DrawRoundRect(on ? accent : (hov ? VoLumColors::GOLD_DIM : IColor(52, 200, 162, 78)), cr, 3.5f, nullptr,
                      (on || hov) ? 1.2f : 0.9f);

      // Top LED bar
      if (on)
        g.FillRoundRect(accent, IRECT(cr.L + 8.f, cr.T + 3.f, cr.R - 8.f, cr.T + 5.5f), 1.f);

      g.DrawText(IText(9.5f, on ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center,
                       EVAlign::Middle),
                 RackUnitName(u), IRECT(cr.L + 2.f, cr.T + 8.f, cr.R - 2.f, cr.T + 25.f));

      const std::string& sub = mSnap.fxSubTag[static_cast<size_t>(i)];
      const IText subTxt(
        8.f, on ? accent : IColor(145, 166, 149, 124), "Josefin-Bold", EAlign::Center, EVAlign::Middle);
      const IRECT subR(cr.L + 3.f, cr.T + 25.f, cr.R - 3.f, cr.B - 3.f);
      const std::string fitSub = FitTextToWidth(g, subTxt, sub.empty() ? (on ? "ON" : "OFF") : sub.c_str(), subR.W());
      g.DrawText(subTxt, fitSub.c_str(), subR);
    }
  }

  static void DrawWrappedTwoLines(IGraphics& g, const IRECT& box, const std::string& text, const IText& style)
  {
    if (text.empty() || box.W() <= 10.f)
      return;
    std::string line1;
    std::string line2;
    size_t pos = 0;
    while (pos < text.size())
    {
      while (pos < text.size() && text[pos] == ' ')
        ++pos;
      if (pos >= text.size())
        break;
      const size_t nextSpace = text.find(' ', pos);
      const std::string word = (nextSpace == std::string::npos) ? text.substr(pos) : text.substr(pos, nextSpace - pos);
      const std::string candidate = line1.empty() ? word : (line1 + " " + word);
      if (MeasureTextWidth(g, style, candidate.c_str()) <= box.W())
      {
        line1 = candidate;
        pos = (nextSpace == std::string::npos) ? text.size() : nextSpace + 1;
      }
      else
      {
        if (line1.empty())
        {
          line1 = FitTextToWidth(g, style, word.c_str(), box.W());
          pos = (nextSpace == std::string::npos) ? text.size() : nextSpace + 1;
        }
        break;
      }
    }
    if (pos < text.size())
      line2 = FitTextToWidth(g, style, text.substr(pos).c_str(), box.W());

    const float lineH = 13.f;
    g.DrawText(style, line1.c_str(), IRECT(box.L, box.T, box.R, box.T + lineH));
    if (!line2.empty())
      g.DrawText(style, line2.c_str(), IRECT(box.L, box.T + lineH, box.R, box.T + 2.f * lineH));
  }

  volum::build_b::AtlasSnapshot mSnap;
  volum::build_b::AtlasGeometry mGeom;
  Callbacks mCbs;
  HoverState mHover;
  float mScrollOffset = 0.f;
  bool mDraggingScroll = false;
  float mDragGrabDY = 0.f;
  ILayerPtr mMapBaseLayer;
  ILayerPtr mDossierArtLayer;
  bool mCachedDossierIsCustom = false;
  int mCachedDossierKey = -1;
  std::array<ILayerPtr, volum::custom::kNumCustomArts> mCustomArtLayers;
  volum::textfit::Memo mDossierNameMemo;
  volum::textfit::Memo mDossierVoiceMemo;
  volum::ui::SecondPressGate mSecondPress;
};
