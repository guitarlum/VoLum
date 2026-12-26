#pragma once

// VoLumBuildBChrome.h -- Art Deco Noir chrome controls for Entry B Round 4
// (The Sonic Atlas & Studio Board):
//   - Shared vector glyphs (padlock, chevron, compare arrows, save, pen, bin, plus)
//   - VoLumBuildBBackgroundControl (layer-cached 900x600 Art Deco backdrop)
//   - VoLumBuildBLogoControl (compact 46px header brand lockup)
//   - VoLumViewPivotControl ([ ATLAS | RIG SHEET | VAULT (N) ] 3-way stage switcher)
//   - VoLumCompareABControl (named A/B instant amp compare pill)
//   - VoLumAmpDossierControl (live Hero gain/voice bar + interactive Hover/Active Dossier)
//   - VoLumSignalRailControl (right-rail IN / PRE->AMP->POST flow + HOLD PEDALS)

#include "VoLumBuildBLayout.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumSecondPress.h"
#include "VoLumSonicAtlasCatalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

namespace volum::build_b::glyphs
{

inline void DrawPadlock(IGraphics& g, const IRECT& r, bool locked, const IColor& col)
{
  const float cx = r.MW();
  const float cy = r.MH();
  const float s = std::min(r.W(), r.H());
  const float bodyW = s * 0.56f;
  const float bodyH = s * 0.38f;
  const float shackleRise = s * 0.32f;
  const float totalH = bodyH + shackleRise;
  const float bodyTop = cy - totalH * 0.5f + shackleRise;
  const float bodyL = cx - bodyW * 0.5f;
  const float bodyR = cx + bodyW * 0.5f;
  const IRECT body(bodyL, bodyTop, bodyR, bodyTop + bodyH);
  const float stroke = std::max(1.4f, s * 0.12f);

  g.FillRoundRect(col, body, std::min(1.8f, bodyW * 0.15f));

  IStrokeOptions opts;
  opts.mCapOption = ELineCap::Round;
  opts.mJoinOption = ELineJoin::Round;

  if (locked)
  {
    const float inset = bodyW * 0.18f;
    const float lf = bodyL + inset;
    const float rf = bodyR - inset;
    const float ctrlY = bodyTop - shackleRise * 1.12f;
    g.PathClear();
    g.PathMoveTo(lf, bodyTop + 0.4f);
    g.PathLineTo(lf, bodyTop - shackleRise * 0.38f);
    g.PathCubicBezierTo(lf, ctrlY, rf, ctrlY, rf, bodyTop - shackleRise * 0.38f);
    g.PathLineTo(rf, bodyTop + 0.4f);
    g.PathStroke(col, stroke, opts, nullptr);
  }
  else
  {
    const float hingeX = bodyR - bodyW * 0.18f;
    const float topY = bodyTop - shackleRise * 1.16f;
    const float looseX = bodyL + bodyW * 0.10f;
    const float looseY = bodyTop - shackleRise * 0.52f;
    g.PathClear();
    g.PathMoveTo(hingeX, bodyTop + 0.4f);
    g.PathLineTo(hingeX, bodyTop - shackleRise * 0.42f);
    g.PathCubicBezierTo(hingeX - bodyW * 0.04f, topY, looseX + bodyW * 0.34f, topY, looseX, looseY);
    g.PathStroke(col, stroke, opts, nullptr);
  }
}

inline void DrawChevron(IGraphics& g, const IRECT& r, bool expanded, const IColor& col, float thickness = 1.5f)
{
  const float cx = r.MW();
  const float cy = r.MH();
  const float s = std::min(r.W(), r.H()) * 0.24f;
  if (expanded)
  {
    g.DrawLine(col, cx - s, cy - s * 0.55f, cx, cy + s * 0.55f, nullptr, thickness);
    g.DrawLine(col, cx, cy + s * 0.55f, cx + s, cy - s * 0.55f, nullptr, thickness);
  }
  else
  {
    g.DrawLine(col, cx - s * 0.55f, cy - s, cx + s * 0.55f, cy, nullptr, thickness);
    g.DrawLine(col, cx + s * 0.55f, cy, cx - s * 0.55f, cy + s, nullptr, thickness);
  }
}

inline void DrawCompareArrows(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float cy = r.MH();
  const float x0 = r.L + 2.f;
  const float x1 = r.R - 2.f;
  const float ah = 3.2f;
  g.DrawLine(col, x0, cy, x1, cy, nullptr, 1.3f);
  g.DrawLine(col, x0 + ah, cy - ah, x0, cy, nullptr, 1.3f);
  g.DrawLine(col, x0 + ah, cy + ah, x0, cy, nullptr, 1.3f);
  g.DrawLine(col, x1 - ah, cy - ah, x1, cy, nullptr, 1.3f);
  g.DrawLine(col, x1 - ah, cy + ah, x1, cy, nullptr, 1.3f);
}

inline void DrawSaveDiskGlyph(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float s = std::min(r.W(), r.H()) * 0.68f;
  const float cx = r.MW();
  const float cy = r.MH();
  const float l = cx - s * 0.5f;
  const float t = cy - s * 0.5f;
  const float rr = cx + s * 0.5f;
  const float b = cy + s * 0.5f;
  const float notch = s * 0.22f;

  g.PathClear();
  g.PathMoveTo(l, t);
  g.PathLineTo(rr - notch, t);
  g.PathLineTo(rr, t + notch);
  g.PathLineTo(rr, b);
  g.PathLineTo(l, b);
  g.PathClose();
  g.PathStroke(IPattern(col), 1.3f);

  g.DrawRect(col, IRECT(l + s * 0.22f, t, rr - s * 0.28f, t + s * 0.34f), nullptr, 1.1f);
  g.DrawRect(col, IRECT(l + s * 0.18f, b - s * 0.38f, rr - s * 0.18f, b), nullptr, 1.1f);
}

inline void DrawPlusGlyph(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float cx = r.MW();
  const float cy = r.MH();
  const float s = std::min(r.W(), r.H()) * 0.28f;
  g.DrawLine(col, cx - s, cy, cx + s, cy, nullptr, 1.5f);
  g.DrawLine(col, cx, cy - s, cx, cy + s, nullptr, 1.5f);
}

inline void DrawPenGlyph(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float cx = r.MW();
  const float cy = r.MH();
  const float t = 1.3f;
  g.DrawLine(col, cx - 4.5f, cy + 3.5f, cx + 2.5f, cy - 3.5f, nullptr, t);
  g.DrawLine(col, cx - 2.f, cy + 5.f, cx + 4.5f, cy - 1.5f, nullptr, t);
  g.DrawLine(col, cx + 2.5f, cy - 3.5f, cx + 4.5f, cy - 1.5f, nullptr, t);
  g.DrawLine(col, cx - 4.5f, cy + 3.5f, cx - 5.5f, cy + 6.f, nullptr, t);
  g.DrawLine(col, cx - 2.f, cy + 5.f, cx - 5.5f, cy + 6.f, nullptr, t);
}

inline void DrawBinGlyph(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float cx = r.MW();
  const float cy = r.MH();
  const IRECT body(cx - 4.5f, cy - 2.5f, cx + 4.5f, cy + 5.5f);
  g.DrawRect(col, body, nullptr, 1.25f);
  g.DrawLine(col, cx - 6.f, cy - 2.5f, cx + 6.f, cy - 2.5f, nullptr, 1.25f);
  g.DrawLine(col, cx - 2.f, cy - 5.f, cx + 2.f, cy - 5.f, nullptr, 1.25f);
}

} // namespace volum::build_b::glyphs

// ---------------------------------------------------------------------------
// Layer-cached full-canvas Art Deco Noir backdrop for Entry B
// ---------------------------------------------------------------------------
class VoLumBuildBBackgroundControl : public IControl
{
public:
  explicit VoLumBuildBBackgroundControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void OnResize() override { mBgLayer = nullptr; }
  void OnRescale() override { mBgLayer = nullptr; }

  void Draw(IGraphics& g) override
  {
    if (!g.CheckLayer(mBgLayer))
    {
      g.StartLayer(this, mRECT);
      FillVGradient(g, mRECT, IColor(255, 22, 22, 30), IColor(255, 11, 11, 17));
      DrawVignette(g, mRECT, 74);

      g.DrawRect(VoLumColors::FRAME, mRECT);
      const float cs = 18.f;
      const float m = 5.f;
      DrawCornerAccent(g, mRECT.L + m, mRECT.T + m, cs, false, false);
      DrawCornerAccent(g, mRECT.R - m, mRECT.T + m, cs, true, false);
      DrawCornerAccent(g, mRECT.L + m, mRECT.B - m, cs, false, true);
      DrawCornerAccent(g, mRECT.R - m, mRECT.B - m, cs, true, true);
      mBgLayer = g.EndLayer();
    }
    g.DrawLayer(mBgLayer);
  }

private:
  ILayerPtr mBgLayer;
};

// ---------------------------------------------------------------------------
// Compact header brand lockup (fits cleanly inside the 46px header band)
// ---------------------------------------------------------------------------
class VoLumBuildBLogoControl : public IControl
{
public:
  explicit VoLumBuildBLogoControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    const IRECT titleR(mRECT.L, mRECT.T + 2.f, mRECT.R, mRECT.B - 4.f);
    g.DrawText(IText(24.f, VoLumColors::GOLD, "Poiret-One", EAlign::Center, EVAlign::Middle), "VoLum", titleR);
    g.DrawLine(IColor(80, 200, 162, 78), mRECT.L + 10.f, mRECT.B - 3.f, mRECT.R - 10.f, mRECT.B - 3.f, nullptr, 1.f);
  }
};

// ---------------------------------------------------------------------------
// 3-Segment Upper Stage Switcher: [ ATLAS | RIG SHEET | VAULT (N) ]
// ---------------------------------------------------------------------------
class VoLumViewPivotControl : public IControl
{
public:
  using ModeCallback = std::function<void(volum::build_b::StageMode mode)>;

  VoLumViewPivotControl(const IRECT& bounds, ModeCallback cb)
  : IControl(bounds)
  , mCallback(std::move(cb))
  {
  }

  void SetState(volum::build_b::StageMode mode, int customCount)
  {
    if (mMode == mode && mCustomCount == customCount)
      return;
    mMode = mode;
    mCustomCount = customCount;
    SetDirty(false);
  }

  volum::build_b::StageMode Mode() const { return mMode; }

  void Draw(IGraphics& g) override
  {
    using volum::build_b::StageMode;

    g.FillRoundRect(VoLumColors::WELL_DARK, mRECT, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 4.f, nullptr, 1.f);

    char vaultLbl[24];
    if (mCustomCount > 0)
      std::snprintf(vaultLbl, sizeof(vaultLbl), "VAULT %d", mCustomCount);
    else
      std::snprintf(vaultLbl, sizeof(vaultLbl), "VAULT");

    const char* labels[3] = {"ATLAS", "RIG SHEET", vaultLbl};
    for (int i = 0; i < 3; ++i)
    {
      const IRECT r = SegmentRect(i);
      const bool active = (static_cast<int>(mMode) == i);
      const bool hovered = (mHoverSeg == i);
      DrawVoLumSelection(g, r, active, hovered, VoLumSelectionStyle::Brass, 3.f, 0.f);
      const IColor ink = active ? VoLumColors::GOLD : (hovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM);
      g.DrawText(
        IText(10.5f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), labels[i], IRECT(r.L, r.T + 1.f, r.R, r.B));
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    const int seg = HitSegment(x, y);
    if (seg >= 0 && seg < 3)
    {
      const auto next = static_cast<volum::build_b::StageMode>(seg);
      if (next != mMode)
      {
        mMode = next;
        if (mCallback)
          mCallback(mMode);
        SetDirty(false);
      }
    }
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { (void)mSecondPress.Take(); }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const int seg = HitSegment(x, y);
    if (seg != mHoverSeg)
    {
      mHoverSeg = seg;
      if (seg == 0)
        SetTooltip("2D Sonic Atlas: browse all 15 amps by gain & character alongside Live Hero");
      else if (seg == 1)
        SetTooltip("Rig Sheet: inspect all 8 PRE & POST effects and every parameter at once");
      else if (seg == 2)
        SetTooltip("Custom Vault: browse, import, edit, or delete your custom NAM amps");
      else
        SetTooltip("");
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHoverSeg != -1)
    {
      mHoverSeg = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  IRECT SegmentRect(int idx) const
  {
    const float innerL = mRECT.L + 2.f;
    const float innerR = mRECT.R - 2.f;
    const float w = innerR - innerL;
    const float w0 = std::round(w * 0.29f);
    const float w1 = std::round(w * 0.38f);
    if (idx == 0)
      return IRECT(innerL, mRECT.T + 2.f, innerL + w0 - 1.f, mRECT.B - 2.f);
    if (idx == 1)
      return IRECT(innerL + w0 + 1.f, mRECT.T + 2.f, innerL + w0 + w1 - 1.f, mRECT.B - 2.f);
    return IRECT(innerL + w0 + w1 + 1.f, mRECT.T + 2.f, innerR, mRECT.B - 2.f);
  }

  int HitSegment(float x, float y) const
  {
    for (int i = 0; i < 3; ++i)
      if (SegmentRect(i).Contains(x, y))
        return i;
    return -1;
  }

  volum::build_b::StageMode mMode = volum::build_b::StageMode::Atlas;
  int mCustomCount = 0;
  int mHoverSeg = -1;
  ModeCallback mCallback;
  volum::ui::SecondPressGate mSecondPress;
};

// ---------------------------------------------------------------------------
// Instant A/B Amp Compare button with explicit target amp readout
// ---------------------------------------------------------------------------
class VoLumCompareABControl : public IControl
{
public:
  using CompareCallback = std::function<void()>;

  VoLumCompareABControl(const IRECT& bounds, CompareCallback cb)
  : IControl(bounds)
  , mCallback(std::move(cb))
  {
  }

  void SetState(bool canCompare, const std::string& targetName, const std::string& tooltip, bool pinned,
                int activePinSlot, bool supportLane = false)
  {
    if (mCanCompare == canCompare && mTargetName == targetName && mTooltipText == tooltip && mPinned == pinned
        && mActivePinSlot == activePinSlot && mSupportLane == supportLane)
      return;
    mCanCompare = canCompare;
    mTargetName = targetName;
    mTooltipText = tooltip;
    mPinned = pinned;
    mActivePinSlot = activePinSlot;
    mSupportLane = supportLane;
    if (mHovered)
      SetTooltip(mTooltipText.c_str());
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const bool hot = mHovered && mCanCompare;
    const IColor laneAccent = mSupportLane ? VoLumColors::TEAL : VoLumColors::GOLD;
    const IColor bg = hot ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK;
    const IColor border = !mCanCompare
                            ? IColor(48, 200, 162, 78)
                            : (hot ? laneAccent
                                   : (mPinned ? (mActivePinSlot == 1 ? VoLumColors::TEAL : laneAccent)
                                              : (mSupportLane ? VoLumColors::TEAL_DIM : VoLumColors::FRAME)));
    g.FillRoundRect(bg, mRECT, 4.f);
    g.DrawRoundRect(border, mRECT, 4.f, nullptr, hot ? 1.25f : 1.f);

    const float pad = 3.f;
    const IRECT badgeR(mRECT.L + pad, mRECT.T + pad, mRECT.L + pad + 34.f, mRECT.B - pad);
    const bool tealBadge = mSupportLane || (mActivePinSlot == 1);
    const IColor badgeFill = !mCanCompare ? IColor(255, 16, 16, 22)
                                          : (tealBadge ? IColor(72, 48, 125, 118)
                                                       : (mPinned ? VoLumColors::SEL_BG : IColor(36, 200, 162, 78)));
    const IColor badgeBorder =
      !mCanCompare ? IColor(42, 200, 162, 78) : (tealBadge ? VoLumColors::TEAL : VoLumColors::GOLD);
    const IColor badgeInk =
      !mCanCompare ? IColor(115, 166, 149, 124) : (tealBadge ? VoLumColors::TEAL : VoLumColors::GOLD);
    g.FillRoundRect(badgeFill, badgeR, 3.f);
    g.DrawRoundRect(badgeBorder, badgeR, 3.f, nullptr, mPinned || mSupportLane ? 1.15f : 0.85f);
    g.DrawText(IText(10.f, badgeInk, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "A/B",
               IRECT(badgeR.L, badgeR.T + 1.f, badgeR.R, badgeR.B));

    const float textRight = mPinned ? (mRECT.R - 13.f) : (mRECT.R - 6.f);
    if (mPinned)
    {
      const IColor pinCol = (mActivePinSlot == 1 || mSupportLane) ? VoLumColors::TEAL : VoLumColors::GOLD;
      g.FillCircle(pinCol, mRECT.R - 7.f, mRECT.MH(), 2.4f);
    }

    const IRECT nameR(badgeR.R + 5.f, mRECT.T + 1.f, textRight, mRECT.B);
    const IColor nameCol = !mCanCompare ? IColor(110, 166, 149, 124) : (hot ? VoLumColors::TEXT_BRIGHT : laneAccent);
    const IText nameTxt(10.5f, nameCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string raw = mCanCompare && !mTargetName.empty() ? mTargetName : "\xE2\x80\x94";
    const std::string fit = FitTextToWidth(mTargetMemo, g, nameTxt, raw.c_str(), nameR.W());
    g.DrawText(nameTxt, fit.c_str(), nameR);
  }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    if (mCanCompare && mCallback)
      mCallback();
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float, float, const IMouseMod&) override
  {
    if (!mHovered)
    {
      mHovered = true;
      SetTooltip(mTooltipText.empty() ? "Visit another amp to enable A/B compare" : mTooltipText.c_str());
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHovered)
    {
      mHovered = false;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  bool mCanCompare = false;
  std::string mTargetName;
  std::string mTooltipText;
  bool mPinned = false;
  int mActivePinSlot = -1;
  bool mSupportLane = false;
  bool mHovered = false;
  volum::textfit::Memo mTargetMemo;
  CompareCallback mCallback;
  volum::ui::SecondPressGate mSecondPress;
};

// ---------------------------------------------------------------------------
// Live Interactive Dossier & Gain/Voice Band under VoLumHeroImageControl
// Displays the live active amp OR instant hover preview from Sonic Atlas / Vault
// (with cached mini-fractal preview art), 5-pip Gain meter, voice & tagline,
// Dual Amp MAIN|SUP focus toggle, Pin A / Pin B, Vault jump, and + NEW Custom.
// ---------------------------------------------------------------------------
namespace volum::build_b
{

struct DossierHoverInfo
{
  bool active = false;
  bool isCustom = false;
  int factoryIdx = 0;
  int customArtId = 0;
  std::string customId;
  std::string customName;

  bool operator==(const DossierHoverInfo& o) const
  {
    return active == o.active && isCustom == o.isCustom && factoryIdx == o.factoryIdx && customArtId == o.customArtId
           && customId == o.customId && customName == o.customName;
  }
  bool operator!=(const DossierHoverInfo& o) const { return !(*this == o); }
};

struct DossierSnapshot
{
  bool isCustom = false;
  int factoryIdx = 0;
  int customArtId = 0;
  std::string ampName;
  std::string ampId;
  bool dualActive = false;
  bool supportFocused = false;
  bool supportEmpty = false;
  bool pinnedA = false;
  bool pinnedB = false;
  int customCount = 0;
  StageMode stageMode = StageMode::Atlas;

  bool operator==(const DossierSnapshot& o) const
  {
    return isCustom == o.isCustom && factoryIdx == o.factoryIdx && customArtId == o.customArtId && ampName == o.ampName
           && ampId == o.ampId && dualActive == o.dualActive && supportFocused == o.supportFocused
           && supportEmpty == o.supportEmpty && pinnedA == o.pinnedA && pinnedB == o.pinnedB
           && customCount == o.customCount && stageMode == o.stageMode;
  }
  bool operator!=(const DossierSnapshot& o) const { return !(*this == o); }
};

} // namespace volum::build_b

class VoLumAmpDossierControl : public IControl
{
public:
  struct Callbacks
  {
    std::function<void(bool isSlotA, const volum::build_b::AmpRef& ref)> onPinAB;
    std::function<void()> onToggleVault;
    std::function<void()> onAddCustom;
    std::function<void(bool supportFocused)> onSetDualFocus;
  };

  VoLumAmpDossierControl(const IRECT& bounds, const IRECT& gainBarRect, const IRECT& dossierRect, Callbacks cbs)
  : IControl(bounds)
  , mGainBarRect(gainBarRect)
  , mDossierRect(dossierRect)
  , mCbs(std::move(cbs))
  {
    RebuildSubRects();
  }

  void SetSnapshot(const volum::build_b::DossierSnapshot& snap)
  {
    if (mSnap == snap)
      return;
    mSnap = snap;
    SetDirty(false);
  }

  void SetHoverPreview(const volum::build_b::DossierHoverInfo& info)
  {
    if (mHoverPreview == info)
      return;
    mHoverPreview = info;
    SetDirty(false);
  }

  void OnResize() override
  {
    for (auto& l : mFactoryThumbLayers)
      l = nullptr;
    for (auto& l : mCustomThumbLayers)
      l = nullptr;
  }

  void OnRescale() override
  {
    for (auto& l : mFactoryThumbLayers)
      l = nullptr;
    for (auto& l : mCustomThumbLayers)
      l = nullptr;
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::build_b;

    const bool previewing = mHoverPreview.active;
    const bool isCustom = previewing ? mHoverPreview.isCustom : mSnap.isCustom;
    const int factoryIdx =
      std::clamp(previewing ? mHoverPreview.factoryIdx : mSnap.factoryIdx, 0, volum::kAmpCount - 1);
    const int customArtId =
      std::clamp(previewing ? mHoverPreview.customArtId : mSnap.customArtId, 0, volum::custom::kNumCustomArts - 1);

    // Ensure cached hover thumbnail layer is ready before any clip
    if (previewing)
      EnsureThumbLayer(g, isCustom, isCustom ? customArtId : factoryIdx);

    // 1. Top Gain / Voice strip (always visible under Hero; shows hovered preview,
    //    focused lane's 5-pip gain meter + voice, or Dual Support link prompt)
    {
      const bool supStrip = !previewing && mSnap.dualActive && mSnap.supportFocused;
      DrawPanelDepth(g, mGainBarRect, 3.f);
      g.DrawRoundRect(previewing ? VoLumColors::GOLD : (supStrip ? VoLumColors::TEAL : VoLumColors::FRAME),
                      mGainBarRect, 3.f, nullptr, (previewing || supStrip) ? 1.15f : 1.f);

      if (supStrip && mSnap.supportEmpty)
      {
        g.DrawText(IText(10.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                   "CLICK ANY ATLAS STAR TO LINK SUPPORT",
                   IRECT(mGainBarRect.L + 6.f, mGainBarRect.T + 1.f, mGainBarRect.R - 6.f, mGainBarRect.B));
      }
      else if (isCustom)
      {
        g.DrawText(IText(10.f, supStrip ? VoLumColors::TEAL : VoLumColors::CUSTOM_ART_BRIGHT, "Josefin-Bold",
                         EAlign::Near, EVAlign::Middle),
                   previewing ? "PREVIEW  \xC2\xB7  CUSTOM NAM"
                              : (supStrip ? "SUPPORT  \xC2\xB7  CUSTOM NAM" : "CUSTOM NAM CAPTURE"),
                   IRECT(mGainBarRect.L + 8.f, mGainBarRect.T + 1.f, mGainBarRect.R - 8.f, mGainBarRect.B));
      }
      else
      {
        const auto& meta = volum::atlas::MetaForAmp(factoryIdx);
        // 5-pip gain meter on the left
        const float pipX0 = mGainBarRect.L + 10.f;
        const float pipY = mGainBarRect.MH();
        for (int p = 0; p < 5; ++p)
        {
          const bool lit = (p < meta.gainRating);
          const IColor col = lit ? (supStrip ? VoLumColors::TEAL : (p >= 3 ? VoLumColors::AMBER : VoLumColors::GOLD))
                                 : IColor(46, 200, 162, 78);
          g.FillCircle(col, pipX0 + static_cast<float>(p) * 9.f, pipY, lit ? 3.0f : 2.2f);
        }
        const IRECT voiceR(pipX0 + 48.f, mGainBarRect.T + 1.f, mGainBarRect.R - 8.f, mGainBarRect.B);
        const IText voiceTxt(10.f, previewing ? VoLumColors::GOLD : (supStrip ? VoLumColors::TEAL : VoLumColors::CREAM),
                             "Josefin-Bold", EAlign::Far, EVAlign::Middle);
        const std::string fitV = FitTextToWidth(mVoiceMemo, g, voiceTxt, meta.voice, voiceR.W());
        g.DrawText(voiceTxt, fitV.c_str(), voiceR);
      }
    }

    // 2. Main Interactive Dossier Card (272x104)
    DrawPanelDepth(g, mDossierRect, 4.f);
    const bool supAccent = !previewing && mSnap.dualActive && mSnap.supportFocused;
    const IColor cardBorder = previewing ? VoLumColors::GOLD : (supAccent ? VoLumColors::TEAL : VoLumColors::FRAME);
    g.DrawRoundRect(cardBorder, mDossierRect, 4.f, nullptr, (previewing || supAccent) ? 1.25f : 1.f);

    float textL = mDossierRect.L + 8.f;
    if (previewing)
    {
      // Cached mini-fractal preview jewel so sweeping all 15 Atlas stars is instant
      const IRECT thumb(mDossierRect.L + 7.f, mDossierRect.T + 7.f, mDossierRect.L + 47.f, mDossierRect.T + 47.f);
      g.FillRoundRect(VoLumColors::HERO_BG, thumb, 3.f);
      ILayerPtr& lyr = isCustom ? mCustomThumbLayers[static_cast<size_t>(customArtId)]
                                : mFactoryThumbLayers[static_cast<size_t>(factoryIdx)];
      if (lyr && g.CheckLayer(lyr))
        g.DrawFittedLayer(lyr, thumb.GetPadded(-2.f), nullptr);
      g.DrawRoundRect(VoLumColors::GOLD, thumb, 3.f, nullptr, 1.1f);
      textL = thumb.R + 7.f;
    }

    const float titleR = (mSnap.dualActive && !previewing) ? (mLaneToggleRect.L - 4.f) : (mDossierRect.R - 8.f);

    // Title + family/tagline
    std::string title;
    std::string sub1;
    std::string sub2;
    if (previewing)
    {
      if (isCustom)
      {
        title = mHoverPreview.customName.empty() ? "Custom Amp" : mHoverPreview.customName;
        sub1 = "PREVIEW \xC2\xB7 Click to audition";
        sub2 = "User-imported Neural Amp Model";
      }
      else
      {
        const auto& meta = volum::atlas::MetaForAmp(factoryIdx);
        title = volum::kAmps[factoryIdx].displayName;
        sub1 = std::string(meta.familyLabel) + " \xC2\xB7 " + meta.voice;
        sub2 = meta.tagline;
      }
    }
    else if (supAccent && mSnap.supportEmpty)
    {
      title = "Pick Support Amp";
      sub1 = "SUPPORT LANE (TEAL)";
      sub2 = "Click any star on the Atlas to link";
    }
    else if (isCustom)
    {
      title = mSnap.ampName.empty() ? "Custom Amp" : mSnap.ampName;
      sub1 =
        mSnap.dualActive ? (supAccent ? "SUPPORT \xC2\xB7 CUSTOM NAM" : "MAIN \xC2\xB7 CUSTOM NAM") : "CUSTOM NAM AMP";
      sub2 = "Edit cabs, channels & art in Vault";
    }
    else
    {
      const auto& meta = volum::atlas::MetaForAmp(factoryIdx);
      title = volum::kAmps[factoryIdx].displayName;
      sub1 = mSnap.dualActive
               ? ((supAccent ? std::string("SUPPORT \xC2\xB7 ") : std::string("MAIN \xC2\xB7 ")) + meta.voice)
               : (std::string(meta.familyLabel) + " \xC2\xB7 " + meta.voice);
      sub2 = meta.tagline;
    }

    const IRECT nameR(textL, mDossierRect.T + 5.f, titleR, mDossierRect.T + 24.f);
    const IText nameTxt(
      13.f, supAccent ? VoLumColors::TEAL : VoLumColors::GOLD, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitName = FitTextToWidth(mNameMemo, g, nameTxt, title.c_str(), nameR.W());
    g.DrawText(nameTxt, fitName.c_str(), nameR);

    const IRECT sub1R(textL, mDossierRect.T + 25.f, mDossierRect.R - 8.f, mDossierRect.T + 41.f);
    const IColor sub1Col =
      supAccent ? VoLumColors::TEAL_DIM : (isCustom ? VoLumColors::CUSTOM_ART_BRIGHT : VoLumColors::CREAM);
    const IText sub1Txt(10.f, sub1Col, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitSub1 = FitTextToWidth(mSub1Memo, g, sub1Txt, sub1.c_str(), sub1R.W());
    g.DrawText(sub1Txt, fitSub1.c_str(), sub1R);

    const IRECT sub2R(mDossierRect.L + 8.f, mDossierRect.T + 47.f, mDossierRect.R - 8.f, mPinARect.T - 4.f);
    const IText sub2Txt(10.f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Middle);
    const std::string fitSub2 = FitTextToWidth(mSub2Memo, g, sub2Txt, sub2.c_str(), sub2R.W());
    g.DrawText(sub2Txt, fitSub2.c_str(), sub2R);

    // Dual Amp MAIN | SUP inline lane switcher
    if (mSnap.dualActive && !previewing)
    {
      g.FillRoundRect(VoLumColors::WELL_DARK, mLaneToggleRect, 3.f);
      g.DrawRoundRect(VoLumColors::FRAME, mLaneToggleRect, 3.f, nullptr, 0.9f);
      const IRECT mR(
        mLaneToggleRect.L + 1.f, mLaneToggleRect.T + 1.f, mLaneToggleRect.MW() - 0.5f, mLaneToggleRect.B - 1.f);
      const IRECT sR(
        mLaneToggleRect.MW() + 0.5f, mLaneToggleRect.T + 1.f, mLaneToggleRect.R - 1.f, mLaneToggleRect.B - 1.f);
      if (!mSnap.supportFocused)
      {
        g.FillRoundRect(VoLumColors::SEL_BG, mR, 2.f);
        g.DrawRoundRect(VoLumColors::GOLD, mR, 2.f, nullptr, 1.f);
      }
      else
      {
        g.FillRoundRect(IColor(68, 48, 125, 118), sR, 2.f);
        g.DrawRoundRect(VoLumColors::TEAL, sR, 2.f, nullptr, 1.f);
      }
      g.DrawText(IText(10.f, !mSnap.supportFocused ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, "Josefin-Bold",
                       EAlign::Center, EVAlign::Middle),
                 "MAIN", IRECT(mR.L, mR.T + 1.f, mR.R, mR.B));
      g.DrawText(IText(10.f, mSnap.supportFocused ? VoLumColors::TEAL : VoLumColors::CREAM_DIM, "Josefin-Bold",
                       EAlign::Center, EVAlign::Middle),
                 "SUP", IRECT(sR.L, sR.T + 1.f, sR.R, sR.B));
    }

    // Bottom action buttons: [Pin A] [Pin B] [CUSTOMS (N)] [+ NEW]
    auto drawBtn = [&](const IRECT& r, const char* lbl, bool active, bool hov, const IColor& accent) {
      g.FillRoundRect(
        active ? IColor(56, accent.R, accent.G, accent.B) : (hov ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK),
        r, 3.f);
      g.DrawRoundRect(active ? accent : (hov ? VoLumColors::GOLD : VoLumColors::FRAME), r, 3.f, nullptr,
                      (active || hov) ? 1.15f : 0.9f);
      g.DrawText(IText(10.f, active ? VoLumColors::TEXT_BRIGHT : (hov ? VoLumColors::GOLD : VoLumColors::CREAM),
                       "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                 lbl, IRECT(r.L, r.T + 1.f, r.R, r.B));
    };

    drawBtn(mPinARect, mSnap.pinnedA ? "A PIN" : "PIN A", mSnap.pinnedA, mHoverBtn == 0, VoLumColors::GOLD);
    drawBtn(mPinBRect, mSnap.pinnedB ? "B PIN" : "PIN B", mSnap.pinnedB, mHoverBtn == 1, VoLumColors::TEAL);

    char vaultTxt[24];
    if (mSnap.stageMode == StageMode::Vault)
      std::snprintf(vaultTxt, sizeof(vaultTxt), "ATLAS");
    else if (mSnap.customCount > 0)
      std::snprintf(vaultTxt, sizeof(vaultTxt), "CUSTOM (%d)", mSnap.customCount);
    else
      std::snprintf(vaultTxt, sizeof(vaultTxt), "VAULT");
    drawBtn(
      mVaultBtnRect, vaultTxt, mSnap.stageMode == StageMode::Vault, mHoverBtn == 2, VoLumColors::CUSTOM_ART_BRIGHT);
    drawBtn(mNewBtnRect, "+ NEW", false, mHoverBtn == 3, VoLumColors::CUSTOM_ART_BRIGHT);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);

    if (mSnap.dualActive && mLaneToggleRect.Contains(x, y))
    {
      if (mCbs.onSetDualFocus)
        mCbs.onSetDualFocus(x >= mLaneToggleRect.MW());
      return;
    }
    if (mPinARect.Contains(x, y))
    {
      if (!(mSnap.dualActive && mSnap.supportFocused && mSnap.supportEmpty) && mCbs.onPinAB)
        mCbs.onPinAB(true, CurrentAmpRef());
      return;
    }
    if (mPinBRect.Contains(x, y))
    {
      if (!(mSnap.dualActive && mSnap.supportFocused && mSnap.supportEmpty) && mCbs.onPinAB)
        mCbs.onPinAB(false, CurrentAmpRef());
      return;
    }
    if (mVaultBtnRect.Contains(x, y))
    {
      if (mCbs.onToggleVault)
        mCbs.onToggleVault();
      return;
    }
    if (mNewBtnRect.Contains(x, y))
    {
      if (mCbs.onAddCustom)
        mCbs.onAddCustom();
      return;
    }
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { (void)mSecondPress.Take(); }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    int next = -1;
    if (mPinARect.Contains(x, y))
      next = 0;
    else if (mPinBRect.Contains(x, y))
      next = 1;
    else if (mVaultBtnRect.Contains(x, y))
      next = 2;
    else if (mNewBtnRect.Contains(x, y))
      next = 3;
    else if (mSnap.dualActive && mLaneToggleRect.Contains(x, y))
      next = 4;

    if (next != mHoverBtn)
    {
      mHoverBtn = next;
      switch (next)
      {
        case 0: SetTooltip("Pin or unpin current amp in A/B Compare Slot A"); break;
        case 1: SetTooltip("Pin or unpin current amp in A/B Compare Slot B"); break;
        case 2:
          SetTooltip(mSnap.stageMode == volum::build_b::StageMode::Vault ? "Return to 2D Sonic Atlas"
                                                                         : "Open Custom Amp Vault");
          break;
        case 3: SetTooltip("Import or build a new custom NAM amp"); break;
        case 4: SetTooltip("Choose whether Sonic Atlas clicks target MAIN or SUPPORT lane"); break;
        default: SetTooltip(""); break;
      }
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHoverBtn != -1)
    {
      mHoverBtn = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  void RebuildSubRects()
  {
    mLaneToggleRect = IRECT(mDossierRect.R - 92.f, mDossierRect.T + 5.f, mDossierRect.R - 6.f, mDossierRect.T + 23.f);
    const float btnH = 22.f;
    const float btnY = mDossierRect.B - btnH - 6.f;
    const float bL = mDossierRect.L + 6.f;
    const float bR = mDossierRect.R - 6.f;
    const float bGap = 4.f;
    const float pinW = 50.f;
    const float newW = 58.f;
    mPinARect = IRECT(bL, btnY, bL + pinW, btnY + btnH);
    mPinBRect = IRECT(mPinARect.R + bGap, btnY, mPinARect.R + bGap + pinW, btnY + btnH);
    mNewBtnRect = IRECT(bR - newW, btnY, bR, btnY + btnH);
    mVaultBtnRect = IRECT(mPinBRect.R + bGap, btnY, mNewBtnRect.L - bGap, btnY + btnH);
  }

  volum::build_b::AmpRef CurrentAmpRef() const
  {
    if (mSnap.isCustom && !mSnap.ampId.empty())
      return volum::build_b::AmpRef::Custom(mSnap.ampId);
    return volum::build_b::AmpRef::Factory(mSnap.factoryIdx);
  }

  void EnsureThumbLayer(IGraphics& g, bool isCustom, int key)
  {
    const IRECT r(0.f, 0.f, 36.f, 36.f);
    if (isCustom)
    {
      const int cKey = std::clamp(key, 0, volum::custom::kNumCustomArts - 1);
      auto& lyr = mCustomThumbLayers[static_cast<size_t>(cKey)];
      if (!g.CheckLayer(lyr))
      {
        g.StartLayer(this, r);
        DrawCustomAmpArt(g, r, cKey);
        lyr = g.EndLayer();
      }
    }
    else
    {
      const int fKey = std::clamp(key, 0, volum::kAmpCount - 1);
      auto& lyr = mFactoryThumbLayers[static_cast<size_t>(fKey)];
      if (!g.CheckLayer(lyr))
      {
        g.StartLayer(this, r);
        const IColor thmBright(235, 130, 218, 226);
        const IColor thmDim(140, 100, 182, 205);
        DrawSidebarMiniFractal(g, r, FractalCaseForAmp(fKey), thmBright, thmDim);
        lyr = g.EndLayer();
      }
    }
  }

  IRECT mGainBarRect;
  IRECT mDossierRect;
  IRECT mLaneToggleRect;
  IRECT mPinARect;
  IRECT mPinBRect;
  IRECT mVaultBtnRect;
  IRECT mNewBtnRect;
  volum::build_b::DossierSnapshot mSnap;
  volum::build_b::DossierHoverInfo mHoverPreview;
  int mHoverBtn = -1;
  volum::textfit::Memo mNameMemo;
  volum::textfit::Memo mSub1Memo;
  volum::textfit::Memo mSub2Memo;
  volum::textfit::Memo mVoiceMemo;
  std::array<ILayerPtr, volum::kAmpCount> mFactoryThumbLayers{};
  std::array<ILayerPtr, volum::custom::kNumCustomArts> mCustomThumbLayers{};
  Callbacks mCbs;
  volum::ui::SecondPressGate mSecondPress;
};

// ---------------------------------------------------------------------------
// Far-Right Signal & Master Rail Top Card:
//   - IN label (sits over real VoLumMeterControl)
//   - Live vertical signal flow: [PRE n] -> [AMP] -> [POST n]
//   - HOLD PEDALS master lock button (locks/unlocks PRE + POST together)
// ---------------------------------------------------------------------------
class VoLumSignalRailControl : public IControl
{
public:
  struct Callbacks
  {
    std::function<void()> onClickPre;
    std::function<void()> onClickAmp;
    std::function<void()> onClickPost;
    std::function<void()> onToggleHoldPedals;
  };

  VoLumSignalRailControl(const IRECT& bounds, const volum::build_b::BuildBGeometry& geom, Callbacks cbs)
  : IControl(bounds)
  , mInLabel(geom.inLabel.As<IRECT>())
  , mFlowPre(geom.flowPre.As<IRECT>())
  , mFlowAmp(geom.flowAmp.As<IRECT>())
  , mFlowPost(geom.flowPost.As<IRECT>())
  , mHoldBtn(geom.holdPedalsBtn.As<IRECT>())
  , mCbs(std::move(cbs))
  {
  }

  void SetState(int preCount, int postCount, bool preLocked, bool postLocked, bool dualActive, bool rigSheetOpen,
                int focusedSection)
  {
    if (mPreCount == preCount && mPostCount == postCount && mPreLocked == preLocked && mPostLocked == postLocked
        && mDualActive == dualActive && mRigSheetOpen == rigSheetOpen && mFocusedSection == focusedSection)
      return;
    mPreCount = preCount;
    mPostCount = postCount;
    mPreLocked = preLocked;
    mPostLocked = postLocked;
    mDualActive = dualActive;
    mRigSheetOpen = rigSheetOpen;
    mFocusedSection = focusedSection;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawPanelDepth(g, mRECT, 3.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 3.f, nullptr, 1.f);
    DrawCornerAccent(g, mRECT.L + 4.f, mRECT.T + 4.f, 6.f, false, false, VoLumColors::CORNER.WithOpacity(0.68f));
    DrawCornerAccent(g, mRECT.R - 4.f, mRECT.T + 4.f, 6.f, true, false, VoLumColors::CORNER.WithOpacity(0.68f));

    g.DrawText(IText(10.f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "IN", mInLabel);

    auto drawConnector = [&](float topY, float botY, bool hot) {
      const float cx = mRECT.MW();
      const IColor col = hot ? VoLumColors::GOLD : IColor(80, 200, 162, 78);
      g.DrawLine(col, cx, topY + 1.f, cx, botY - 2.f, nullptr, 1.2f);
      g.DrawLine(col, cx - 3.f, botY - 5.f, cx, botY - 1.5f, nullptr, 1.2f);
      g.DrawLine(col, cx + 3.f, botY - 5.f, cx, botY - 1.5f, nullptr, 1.2f);
    };

    auto drawFlowPill = [&](const IRECT& r, const char* label, bool hasActive, bool focused, bool hovered,
                            const IColor& accent) {
      const IColor fill = focused ? IColor(52, accent.R, accent.G, accent.B)
                                  : (hasActive ? IColor(24, accent.R, accent.G, accent.B) : VoLumColors::WELL_DARK);
      const IColor border = focused ? accent : (hovered ? VoLumColors::GOLD : VoLumColors::FRAME);
      g.FillRoundRect(fill, r, 3.f);
      g.DrawRoundRect(border, r, 3.f, nullptr, (focused || hovered) ? 1.2f : 0.9f);
      const IColor ink =
        focused ? VoLumColors::TEXT_BRIGHT : (hasActive ? accent : (hovered ? VoLumColors::GOLD : VoLumColors::CREAM));
      g.DrawText(
        IText(10.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), label, IRECT(r.L, r.T + 1.f, r.R, r.B));
    };

    char preBuf[16];
    char postBuf[16];
    std::snprintf(preBuf, sizeof(preBuf), mPreCount > 0 ? "PRE (%d)" : "PRE", mPreCount);
    std::snprintf(postBuf, sizeof(postBuf), mPostCount > 0 ? "POST (%d)" : "POST", mPostCount);

    drawFlowPill(mFlowPre, preBuf, mPreCount > 0, mFocusedSection == 0, mHoverPart == 0, VoLumColors::GOLD);
    drawConnector(mFlowPre.B, mFlowAmp.T, mPreCount > 0);
    drawFlowPill(mFlowAmp, mDualActive ? "DUAL" : "AMP", true, mFocusedSection == 1, mHoverPart == 1,
                 mDualActive ? VoLumColors::TEAL : VoLumColors::GOLD);
    drawConnector(mFlowAmp.B, mFlowPost.T, mPostCount > 0);
    drawFlowPill(mFlowPost, postBuf, mPostCount > 0, mFocusedSection == 2, mHoverPart == 2, VoLumColors::GOLD);

    // HOLD PEDALS master lock button (locks PRE + POST together in 1 click)
    const bool bothLocked = mPreLocked && mPostLocked;
    const bool partialLock = (mPreLocked != mPostLocked);
    const bool hovHold = (mHoverPart == 3);
    const IColor holdBg = bothLocked ? VoLumColors::SEL_BG
                                     : (partialLock ? IColor(24, 232, 168, 92)
                                                    : (hovHold ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK));
    const IColor holdBorder =
      bothLocked ? VoLumColors::GOLD
                 : (partialLock ? VoLumColors::AMBER : (hovHold ? VoLumColors::GOLD_DIM : VoLumColors::FRAME));
    g.FillRoundRect(holdBg, mHoldBtn, 4.f);
    g.DrawRoundRect(holdBorder, mHoldBtn, 4.f, nullptr, (bothLocked || hovHold) ? 1.25f : 1.f);

    const IRECT lockGlyphR(mHoldBtn.MW() - 9.f, mHoldBtn.T + 5.f, mHoldBtn.MW() + 9.f, mHoldBtn.T + 22.f);
    const IColor lockCol =
      bothLocked ? VoLumColors::GOLD
                 : (partialLock ? VoLumColors::AMBER : (hovHold ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM));
    volum::build_b::glyphs::DrawPadlock(g, lockGlyphR, bothLocked || partialLock, lockCol);

    const IColor lblCol = bothLocked ? VoLumColors::GOLD : (hovHold ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM);
    g.DrawText(IText(10.f, lblCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle), bothLocked ? "PEDALS" : "HOLD",
               IRECT(mHoldBtn.L + 2.f, mHoldBtn.T + 24.f, mHoldBtn.R - 2.f, mHoldBtn.T + 38.f));
    g.DrawText(IText(10.f, bothLocked ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold",
                     EAlign::Center, EVAlign::Middle),
               bothLocked ? "HELD" : (partialLock ? "PARTIAL" : "PEDALS"),
               IRECT(mHoldBtn.L + 2.f, mHoldBtn.T + 37.f, mHoldBtn.R - 2.f, mHoldBtn.B - 2.f));
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    if (mFlowPre.Contains(x, y))
    {
      if (mCbs.onClickPre)
        mCbs.onClickPre();
    }
    else if (mFlowAmp.Contains(x, y))
    {
      if (mCbs.onClickAmp)
        mCbs.onClickAmp();
    }
    else if (mFlowPost.Contains(x, y))
    {
      if (mCbs.onClickPost)
        mCbs.onClickPost();
    }
    else if (mHoldBtn.Contains(x, y))
    {
      if (mCbs.onToggleHoldPedals)
        mCbs.onToggleHoldPedals();
    }
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    int part = -1;
    if (mFlowPre.Contains(x, y))
      part = 0;
    else if (mFlowAmp.Contains(x, y))
      part = 1;
    else if (mFlowPost.Contains(x, y))
      part = 2;
    else if (mHoldBtn.Contains(x, y))
      part = 3;

    if (part != mHoverPart)
    {
      mHoverPart = part;
      switch (part)
      {
        case 0: SetTooltip("Focus PRE pedal chain in Sculpt Console"); break;
        case 1: SetTooltip("Focus AMP tone stack & cab in Sculpt Console"); break;
        case 2: SetTooltip("Focus POST effects chain in Sculpt Console"); break;
        case 3: SetTooltip("Hold Pedals: lock PRE & POST effects while auditioning amps"); break;
        default: SetTooltip(""); break;
      }
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHoverPart != -1)
    {
      mHoverPart = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  IRECT mInLabel;
  IRECT mFlowPre;
  IRECT mFlowAmp;
  IRECT mFlowPost;
  IRECT mHoldBtn;
  int mPreCount = 0;
  int mPostCount = 0;
  bool mPreLocked = false;
  bool mPostLocked = false;
  bool mDualActive = false;
  bool mRigSheetOpen = false;
  int mFocusedSection = 1; // 0=PRE, 1=AMP, 2=POST
  int mHoverPart = -1;
  Callbacks mCbs;
  volum::ui::SecondPressGate mSecondPress;
};
