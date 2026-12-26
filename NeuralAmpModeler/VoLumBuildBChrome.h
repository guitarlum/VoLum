#pragma once

// VoLumBuildBChrome.h — Art Deco Noir chrome controls for Entry B
// (The Sonic Atlas & Live Rack):
//   - Shared vector glyphs (padlock, chevron, compare arrows, save, pen, bin, plus)
//   - VoLumBuildBBackgroundControl (full-canvas Art Deco backdrop)
//   - VoLumBuildBLogoControl (compact 46px header brand lockup)
//   - VoLumViewPivotControl (SONIC ATLAS | LIVE RACK segmented switch)
//   - VoLumCompareABControl (A <-> B instant amp compare pill)
//   - VoLumAmpIdentityControl (amp nameplate + voice/lane badge + ATLAS button)
//   - VoLumAmpMonolithPanelControl (framed Ch/Cab & Amp Knobs panel backdrops)
//   - VoLumGainCompassControl (15-dot Clean -> High-Gain quick-jump strip)
//   - VoLumSignalRailControl (right-rail IN / PRE->AMP->POST flow + HOLD PEDALS)

#include "VoLumBuildBLayout.h"
#include "VoLumColorHelpers.h"
#include "VoLumSecondPress.h"
#include "VoLumSonicAtlasCatalog.h"

#include <algorithm>
#include <chrono>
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

  // Top shutter
  g.DrawRect(col, IRECT(l + s * 0.22f, t, rr - s * 0.28f, t + s * 0.34f), nullptr, 1.1f);
  // Bottom label well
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
// Full-canvas Art Deco Noir backdrop for Entry B (no left sidebar gutter)
// ---------------------------------------------------------------------------
class VoLumBuildBBackgroundControl : public IControl
{
public:
  explicit VoLumBuildBBackgroundControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    FillVGradient(g, mRECT, IColor(255, 22, 22, 30), IColor(255, 11, 11, 17));
    DrawVignette(g, mRECT, 74);

    // Outer gold frame + 4 Art Deco corner accents
    g.DrawRect(VoLumColors::FRAME, mRECT);
    const float cs = 18.f;
    const float m = 5.f;
    DrawCornerAccent(g, mRECT.L + m, mRECT.T + m, cs, false, false);
    DrawCornerAccent(g, mRECT.R - m, mRECT.T + m, cs, true, false);
    DrawCornerAccent(g, mRECT.L + m, mRECT.B - m, cs, false, true);
    DrawCornerAccent(g, mRECT.R - m, mRECT.B - m, cs, true, true);
  }
};

// ---------------------------------------------------------------------------
// Compact header brand lockup (fits inside the 46px header band)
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
    const IRECT titleR(mRECT.L, mRECT.T + 1.f, mRECT.R, mRECT.T + 25.f);
    g.DrawText(IText(22.f, VoLumColors::GOLD, "Poiret-One", EAlign::Center, EVAlign::Middle), "VoLum", titleR);

    const IRECT subR(mRECT.L, mRECT.T + 24.f, mRECT.R, mRECT.B - 1.f);
    g.DrawText(IText(7.5f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "NAM PLAYER", subR);
  }
};

// ---------------------------------------------------------------------------
// Segmented view pivot: [ SONIC ATLAS | LIVE RACK ]
// ---------------------------------------------------------------------------
class VoLumViewPivotControl : public IControl
{
public:
  using ToggleCallback = std::function<void(bool atlasOpen)>;

  VoLumViewPivotControl(const IRECT& bounds, ToggleCallback cb)
  : IControl(bounds)
  , mCallback(std::move(cb))
  {
  }

  void SetAtlasOpen(bool open)
  {
    if (mAtlasOpen == open)
      return;
    mAtlasOpen = open;
    SetDirty(false);
  }

  bool IsAtlasOpen() const { return mAtlasOpen; }

  void Draw(IGraphics& g) override
  {
    const IRECT atlasR = AtlasRect();
    const IRECT rackR = RackRect();

    g.FillRoundRect(VoLumColors::WELL_DARK, mRECT, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 4.f, nullptr, 1.f);

    auto drawSeg = [&](const IRECT& r, const char* label, bool active, bool hovered) {
      if (active)
      {
        g.FillRoundRect(VoLumColors::SEL_BG, r, 3.f);
        g.DrawRoundRect(VoLumColors::SEL_BORDER, r, 3.f, nullptr, 1.15f);
      }
      else if (hovered)
      {
        g.FillRoundRect(VoLumColors::SEL_BG_SOFT, r, 3.f);
      }
      const IColor ink = active ? VoLumColors::GOLD : (hovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM);
      g.DrawText(
        IText(10.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), label, IRECT(r.L, r.T + 1.f, r.R, r.B));
    };

    drawSeg(atlasR, "SONIC ATLAS", mAtlasOpen, mHoverSeg == 0);
    drawSeg(rackR, "LIVE RACK", !mAtlasOpen, mHoverSeg == 1);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    const bool wantAtlas = AtlasRect().Contains(x, y);
    if (wantAtlas != mAtlasOpen)
    {
      mAtlasOpen = wantAtlas;
      if (mCallback)
        mCallback(mAtlasOpen);
      SetDirty(false);
    }
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { (void)mSecondPress.Take(); }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const int seg = AtlasRect().Contains(x, y) ? 0 : (RackRect().Contains(x, y) ? 1 : -1);
    if (seg != mHoverSeg)
    {
      mHoverSeg = seg;
      SetTooltip(seg == 0 ? "Browse all amps on the 2D Sonic Atlas" : "Edit amp & live 8-unit studio rack");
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
  IRECT AtlasRect() const
  {
    const float split = mRECT.L + mRECT.W() * 0.52f;
    return IRECT(mRECT.L + 2.f, mRECT.T + 2.f, split - 1.f, mRECT.B - 2.f);
  }
  IRECT RackRect() const
  {
    const float split = mRECT.L + mRECT.W() * 0.52f;
    return IRECT(split + 1.f, mRECT.T + 2.f, mRECT.R - 2.f, mRECT.B - 2.f);
  }

  bool mAtlasOpen = false;
  int mHoverSeg = -1;
  ToggleCallback mCallback;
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

  // targetName: amp that clicking A/B will jump to (empty when !canCompare).
  // activePinSlot: 0 = currently on pinned A, 1 = on pinned B, -1 = unpinned/other.
  void SetState(bool canCompare, const std::string& targetName, const std::string& tooltip, bool pinned,
                int activePinSlot)
  {
    if (mCanCompare == canCompare && mTargetName == targetName && mTooltipText == tooltip && mPinned == pinned
        && mActivePinSlot == activePinSlot)
      return;
    mCanCompare = canCompare;
    mTargetName = targetName;
    mTooltipText = tooltip;
    mPinned = pinned;
    mActivePinSlot = activePinSlot;
    if (mHovered)
      SetTooltip(mTooltipText.c_str());
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const bool hot = mHovered && mCanCompare;
    const IColor bg = hot ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK;
    const IColor border =
      !mCanCompare
        ? IColor(48, 200, 162, 78)
        : (hot ? VoLumColors::GOLD
               : (mPinned ? (mActivePinSlot == 1 ? VoLumColors::TEAL : VoLumColors::GOLD) : VoLumColors::FRAME));
    g.FillRoundRect(bg, mRECT, 4.f);
    g.DrawRoundRect(border, mRECT, 4.f, nullptr, hot ? 1.25f : 1.f);

    const float pad = 3.f;
    const IRECT badgeR(mRECT.L + pad, mRECT.T + pad, mRECT.L + pad + 34.f, mRECT.B - pad);
    const IColor badgeFill =
      !mCanCompare
        ? IColor(255, 16, 16, 22)
        : (mActivePinSlot == 1 ? IColor(72, 48, 125, 118) : (mPinned ? VoLumColors::SEL_BG : IColor(36, 200, 162, 78)));
    const IColor badgeBorder =
      !mCanCompare ? IColor(42, 200, 162, 78) : (mActivePinSlot == 1 ? VoLumColors::TEAL : VoLumColors::GOLD);
    const IColor badgeInk =
      !mCanCompare ? IColor(115, 166, 149, 124) : (mActivePinSlot == 1 ? VoLumColors::TEAL : VoLumColors::GOLD);
    g.FillRoundRect(badgeFill, badgeR, 3.f);
    g.DrawRoundRect(badgeBorder, badgeR, 3.f, nullptr, mPinned ? 1.15f : 0.85f);
    g.DrawText(IText(10.f, badgeInk, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "A/B",
               IRECT(badgeR.L, badgeR.T + 1.f, badgeR.R, badgeR.B));

    // Pin indicator dot when explicit A or B pin is active
    const float textRight = mPinned ? (mRECT.R - 13.f) : (mRECT.R - 6.f);
    if (mPinned)
    {
      const IColor pinCol = (mActivePinSlot == 1) ? VoLumColors::TEAL : VoLumColors::GOLD;
      g.FillCircle(pinCol, mRECT.R - 7.f, mRECT.MH(), 2.4f);
    }

    const IRECT nameR(badgeR.R + 5.f, mRECT.T + 1.f, textRight, mRECT.B);
    const IColor nameCol =
      !mCanCompare ? IColor(110, 166, 149, 124) : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD);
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
  bool mHovered = false;
  volum::textfit::Memo mTargetMemo;
  CompareCallback mCallback;
  volum::ui::SecondPressGate mSecondPress;
};

// ---------------------------------------------------------------------------
// Amp Identity Strip beneath the Hero image (Name + Voice/Dual tag + ATLAS btn)
// ---------------------------------------------------------------------------
class VoLumAmpIdentityControl : public IControl
{
public:
  using OpenAtlasCallback = std::function<void()>;

  VoLumAmpIdentityControl(const IRECT& bounds, OpenAtlasCallback cb)
  : IControl(bounds)
  , mOpenAtlas(std::move(cb))
  {
  }

  void SetInfo(const std::string& ampName, const std::string& subtitle, bool supportFocused, bool isCustom)
  {
    if (mName == ampName && mSubtitle == subtitle && mSupportFocused == supportFocused && mIsCustom == isCustom)
      return;
    mName = ampName;
    mSubtitle = subtitle;
    mSupportFocused = supportFocused;
    mIsCustom = isCustom;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawPanelDepth(g, mRECT, 3.f);
    const IColor border = mSupportFocused ? VoLumColors::TEAL : VoLumColors::FRAME;
    g.DrawRoundRect(border, mRECT, 3.f, nullptr, 1.f);

    const IRECT btn = AtlasBtnRect();
    const IRECT textArea(mRECT.L + 8.f, mRECT.T + 2.f, btn.L - 6.f, mRECT.B - 2.f);

    // Amp name (top) + concise voice/lane subtitle (bottom)
    const IRECT nameR(textArea.L, mRECT.T + 2.f, textArea.R, mRECT.T + 18.f);
    const IText nameTxt(
      13.f, mSupportFocused ? VoLumColors::TEAL : VoLumColors::GOLD, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitName = FitTextToWidth(mNameMemo, g, nameTxt, mName.c_str(), nameR.W());
    g.DrawText(nameTxt, fitName.c_str(), nameR);

    const IRECT subR(textArea.L, mRECT.T + 17.f, textArea.R, mRECT.B - 1.f);
    const IColor subCol =
      mSupportFocused ? VoLumColors::TEAL_DIM : (mIsCustom ? VoLumColors::CUSTOM_ART_BRIGHT : VoLumColors::CREAM_DIM);
    const IText subTxt(9.5f, subCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitSub = FitTextToWidth(mSubMemo, g, subTxt, mSubtitle.c_str(), subR.W());
    g.DrawText(subTxt, fitSub.c_str(), subR);

    // [ ATLAS ] pill button
    g.FillRoundRect(mHoverBtn ? VoLumColors::SEL_BG : IColor(24, 200, 162, 78), btn, 3.f);
    g.DrawRoundRect(mHoverBtn ? VoLumColors::GOLD : VoLumColors::FRAME, btn, 3.f, nullptr, mHoverBtn ? 1.25f : 1.f);
    g.DrawText(IText(10.f, mHoverBtn ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD, "Josefin-Bold", EAlign::Center,
                     EVAlign::Middle),
               "ATLAS", IRECT(btn.L, btn.T + 1.f, btn.R, btn.B));
  }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    if (mOpenAtlas)
      mOpenAtlas();
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { (void)mSecondPress.Take(); }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const bool overBtn = AtlasBtnRect().Contains(x, y);
    if (overBtn != mHoverBtn || !mHovered)
    {
      mHovered = true;
      mHoverBtn = overBtn;
      SetTooltip("Open the 2D Sonic Atlas amp browser");
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHovered || mHoverBtn)
    {
      mHovered = false;
      mHoverBtn = false;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  IRECT AtlasBtnRect() const { return IRECT(mRECT.R - 60.f, mRECT.T + 4.f, mRECT.R - 5.f, mRECT.B - 4.f); }

  std::string mName;
  std::string mSubtitle;
  bool mSupportFocused = false;
  bool mIsCustom = false;
  bool mHovered = false;
  bool mHoverBtn = false;
  volum::textfit::Memo mNameMemo;
  volum::textfit::Memo mSubMemo;
  OpenAtlasCallback mOpenAtlas;
  volum::ui::SecondPressGate mSecondPress;
};

// ---------------------------------------------------------------------------
// Static framed panel backdrops for Ch/Cab panel + Amp Knobs panel
// ---------------------------------------------------------------------------
class VoLumAmpMonolithPanelControl : public IControl
{
public:
  VoLumAmpMonolithPanelControl(const IRECT& bounds, const IRECT& chCabPanel, const IRECT& ampKnobPanel)
  : IControl(bounds)
  , mChCabPanel(chCabPanel)
  , mAmpKnobPanel(ampKnobPanel)
  {
    mIgnoreMouse = true;
  }

  void SetDualState(bool dualActive, bool supportFocused)
  {
    if (mDualActive == dualActive && mSupportFocused == supportFocused)
      return;
    mDualActive = dualActive;
    mSupportFocused = supportFocused;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    // Channel + Cab panel
    DrawPanelDepth(g, mChCabPanel, 3.f);
    g.DrawRoundRect(VoLumColors::FRAME, mChCabPanel, 3.f, nullptr, 1.f);
    // Subtle divider between channel stepper row and speaker cab row
    const float splitY = mChCabPanel.T + 29.f;
    g.DrawLine(VoLumColors::DIVIDER, mChCabPanel.L + 8.f, splitY, mChCabPanel.R - 8.f, splitY);

    // Amp Knobs panel (teal border accent when Dual Amp SUPPORT lane is focused)
    DrawPanelDepth(g, mAmpKnobPanel, 3.f);
    const bool sup = mDualActive && mSupportFocused;
    g.DrawRoundRect(sup ? VoLumColors::TEAL : VoLumColors::FRAME, mAmpKnobPanel, 3.f, nullptr, sup ? 1.25f : 1.f);
    if (sup)
    {
      DrawCornerAccent(g, mAmpKnobPanel.L + 3.f, mAmpKnobPanel.T + 3.f, 8.f, false, false, VoLumColors::TEAL);
      DrawCornerAccent(g, mAmpKnobPanel.R - 3.f, mAmpKnobPanel.T + 3.f, 8.f, true, false, VoLumColors::TEAL);
    }
    // Subtle divider above NG / EQ toggles
    const float togDivY = mAmpKnobPanel.B - 39.f;
    g.DrawLine(VoLumColors::DIVIDER, mAmpKnobPanel.L + 10.f, togDivY, mAmpKnobPanel.R - 10.f, togDivY);
  }

private:
  IRECT mChCabPanel;
  IRECT mAmpKnobPanel;
  bool mDualActive = false;
  bool mSupportFocused = false;
};

// ---------------------------------------------------------------------------
// Gain Compass: 15 gain-ordered clickable & sweepable amp dots (CLEAN -> HI-GAIN)
// Mirrors the focused lane (MAIN = gold, Dual SUPPORT = teal), previews hovered
// amp name + voice without loading, and supports held-sweep ~85ms dwell loads.
// ---------------------------------------------------------------------------
class VoLumGainCompassControl : public IControl
{
public:
  using SelectAmpCallback = std::function<void(int factoryAmpIdx)>;

  VoLumGainCompassControl(const IRECT& bounds, SelectAmpCallback cb)
  : IControl(bounds)
  , mSelectAmp(std::move(cb))
  {
  }

  void SetState(int activeFactoryIdx, bool isCustomActive, bool supportFocused, bool supportEmpty, int pinAFactoryIdx,
                int pinBFactoryIdx, const std::string& customName)
  {
    if (mActiveFactoryIdx == activeFactoryIdx && mIsCustomActive == isCustomActive && mSupportFocused == supportFocused
        && mSupportEmpty == supportEmpty && mPinAFactoryIdx == pinAFactoryIdx && mPinBFactoryIdx == pinBFactoryIdx
        && mCustomName == customName)
      return;
    mActiveFactoryIdx = activeFactoryIdx;
    mIsCustomActive = isCustomActive;
    mSupportFocused = supportFocused;
    mSupportEmpty = supportEmpty;
    mPinAFactoryIdx = pinAFactoryIdx;
    mPinBFactoryIdx = pinBFactoryIdx;
    mCustomName = customName;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawPanelDepth(g, mRECT, 3.f);
    const IColor laneAccent = mSupportFocused ? VoLumColors::TEAL : VoLumColors::GOLD;
    g.DrawRoundRect(
      mSupportFocused ? VoLumColors::TEAL : VoLumColors::FRAME, mRECT, 3.f, nullptr, mSupportFocused ? 1.25f : 1.f);

    // Top row: CLEAN | Hovered/Swept or Focused-Lane Amp Readout | HI-GAIN
    const IRECT topRow(mRECT.L + 7.f, mRECT.T + 2.f, mRECT.R - 7.f, mRECT.T + 17.f);
    g.DrawText(IText(9.f, VoLumColors::TEAL_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "CLEAN", topRow);
    g.DrawText(IText(9.f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Far, EVAlign::Middle), "HI-GAIN", topRow);

    const int previewPos = mDragging ? mDragPos : mHoveredPos;
    std::string midLabel;
    IColor midCol = laneAccent;
    if (previewPos >= 0 && previewPos < volum::kAmpCount)
    {
      const int ampIdx = volum::atlas::kGainOrder[static_cast<size_t>(previewPos)];
      const auto& meta = volum::atlas::MetaForAmp(ampIdx);
      midLabel = std::string(meta.shortName) + " \xC2\xB7 " + meta.voice;
      midCol = VoLumColors::TEXT_BRIGHT;
    }
    else if (mSupportFocused && mSupportEmpty)
    {
      midLabel = "SUP: Choose support amp";
      midCol = VoLumColors::TEAL;
    }
    else if (mIsCustomActive)
    {
      const std::string base = mCustomName.empty() ? "Custom Amp" : mCustomName;
      midLabel = (mSupportFocused ? "SUP: " : "Custom: ") + base;
      midCol = mSupportFocused ? VoLumColors::TEAL : VoLumColors::CUSTOM_ART_BRIGHT;
    }
    else if (mActiveFactoryIdx >= 0 && mActiveFactoryIdx < volum::kAmpCount)
    {
      const auto& meta = volum::atlas::MetaForAmp(mActiveFactoryIdx);
      midLabel = (mSupportFocused ? "SUP: " : "") + std::string(meta.shortName);
      midCol = laneAccent;
    }

    const IRECT midR(mRECT.L + 50.f, mRECT.T + 2.f, mRECT.R - 52.f, mRECT.T + 17.f);
    const IText midTxt(9.5f, midCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string fitMid = FitTextToWidth(mLabelMemo, g, midTxt, midLabel.c_str(), midR.W());
    g.DrawText(midTxt, fitMid.c_str(), midR);

    // Bottom spectrum rail + 15 clickable / sweepable dots
    const float railY = mRECT.B - 11.f;
    const float x0 = DotX(0);
    const float x1 = DotX(volum::kAmpCount - 1);
    g.PathClear();
    g.PathMoveTo(x0, railY);
    g.PathLineTo(x1, railY);
    g.PathStroke(IPattern::CreateLinearGradient(
                   x0, railY, x1, railY, {{IColor(115, 91, 196, 196), 0.f}, {IColor(150, 232, 168, 92), 1.f}}),
                 1.6f);

    for (int pos = 0; pos < volum::kAmpCount; ++pos)
    {
      const int ampIdx = volum::atlas::kGainOrder[static_cast<size_t>(pos)];
      const float cx = DotX(pos);
      const bool active = (!mIsCustomActive && !(mSupportFocused && mSupportEmpty) && ampIdx == mActiveFactoryIdx);
      const bool hovered = (pos == previewPos);
      const bool isPinA = (!mSupportFocused && ampIdx == mPinAFactoryIdx);
      const bool isPinB = (!mSupportFocused && ampIdx == mPinBFactoryIdx);

      if (active)
      {
        const IColor glow = mSupportFocused ? IColor(95, 91, 196, 196) : IColor(95, 252, 222, 145);
        DrawSoftGlowCircle(g, cx, railY, 9.5f, glow);
        g.FillCircle(laneAccent, cx, railY, 5.0f);
        g.DrawCircle(VoLumColors::TEXT_BRIGHT, cx, railY, 5.0f, nullptr, 1.05f);
      }
      else if (hovered)
      {
        DrawSoftGlowCircle(g, cx, railY, 8.5f, mSupportFocused ? IColor(70, 91, 196, 196) : IColor(70, 232, 168, 92));
        g.FillCircle(VoLumColors::TEXT_BRIGHT, cx, railY, 4.4f);
        g.DrawCircle(laneAccent, cx, railY, 5.8f, nullptr, 1.1f);
      }
      else
      {
        const float t = static_cast<float>(pos) / static_cast<float>(volum::kAmpCount - 1);
        const IColor dotCol(
          225, static_cast<int>(120 + 112 * t), static_cast<int>(185 - 20 * t), static_cast<int>(188 - 102 * t));
        g.FillCircle(dotCol, cx, railY, 3.2f);
      }

      // Subtle pin marker tick below dot for A (gold) / B (teal)
      if (isPinA || isPinB)
      {
        const IColor pCol = isPinA ? VoLumColors::GOLD : VoLumColors::TEAL;
        g.FillCircle(pCol, cx, railY + 7.f, 1.7f);
      }
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    const int pos = HitDot(x, y, false);
    if (pos >= 0 && pos < volum::kAmpCount)
    {
      mDragging = true;
      mDragPos = pos;
      mHoveredPos = pos;
      mLastLoadedDragPos = -1;
      mDragPosSince = std::chrono::steady_clock::now();
      SetDirty(false);
    }
  }

  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override
  {
    if (!mDragging)
      return;
    const int pos = HitDot(x, y, true);
    if (pos < 0 || pos >= volum::kAmpCount)
      return;
    const auto now = std::chrono::steady_clock::now();
    if (pos != mDragPos)
    {
      mDragPos = pos;
      mHoveredPos = pos;
      mDragPosSince = now;
      SetDirty(false);
      return;
    }
    if (pos != mLastLoadedDragPos)
    {
      const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - mDragPosSince).count();
      if (elapsedMs >= kSweepDwellMs && mSelectAmp)
      {
        mLastLoadedDragPos = pos;
        mSelectAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos)]);
      }
    }
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    if (!mDragging)
      return;
    mDragging = false;
    const int pos = mDragPos;
    const int lastLoaded = mLastLoadedDragPos;
    mDragPos = -1;
    mLastLoadedDragPos = -1;
    if (pos >= 0 && pos < volum::kAmpCount && pos != lastLoaded && mSelectAmp)
      mSelectAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos)]);
    SetDirty(false);
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { (void)mSecondPress.Take(); }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const int pos = HitDot(x, y, false);
    if (pos != mHoveredPos)
    {
      mHoveredPos = pos;
      if (pos >= 0 && pos < volum::kAmpCount)
      {
        const int ampIdx = volum::atlas::kGainOrder[static_cast<size_t>(pos)];
        const auto& meta = volum::atlas::MetaForAmp(ampIdx);
        std::string tip = std::string(mSupportFocused ? "[SUPPORT] " : "") + volum::kAmps[ampIdx].displayName + " - "
                          + meta.voice + " (click or sweep-pause to load)";
        SetTooltip(tip.c_str());
      }
      else
      {
        SetTooltip(mSupportFocused ? "Gain Compass (SUPPORT lane): click or drag-pause to assign support amp"
                                   : "Gain Compass: click or drag-pause to jump cleanly across Clean -> Hi-Gain");
      }
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHoveredPos != -1 && !mDragging)
    {
      mHoveredPos = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  static constexpr int64_t kSweepDwellMs = 85;

  float DotX(int pos) const
  {
    const float pad = 16.f;
    const float span = std::max(1.f, mRECT.W() - 2.f * pad);
    return mRECT.L + pad + span * (static_cast<float>(pos) / static_cast<float>(volum::kAmpCount - 1));
  }

  int HitDot(float x, float y, bool allowVerticalSlop) const
  {
    if (!allowVerticalSlop && (y < mRECT.T + 10.f || y > mRECT.B))
      return -1;
    int best = -1;
    float bestDist = allowVerticalSlop ? 1e6f : 14.f;
    for (int pos = 0; pos < volum::kAmpCount; ++pos)
    {
      const float d = std::abs(x - DotX(pos));
      if (d < bestDist)
      {
        bestDist = d;
        best = pos;
      }
    }
    return best;
  }

  int mActiveFactoryIdx = 0;
  bool mIsCustomActive = false;
  bool mSupportFocused = false;
  bool mSupportEmpty = false;
  int mPinAFactoryIdx = -1;
  int mPinBFactoryIdx = -1;
  std::string mCustomName;
  int mHoveredPos = -1;
  bool mDragging = false;
  int mDragPos = -1;
  int mLastLoadedDragPos = -1;
  std::chrono::steady_clock::time_point mDragPosSince{};
  volum::textfit::Memo mLabelMemo;
  SelectAmpCallback mSelectAmp;
  volum::ui::SecondPressGate mSecondPress;
};

// ---------------------------------------------------------------------------
// Far-Right Signal Flow & HOLD PEDALS Rail Card (sits above Master Fader)
// ---------------------------------------------------------------------------
class VoLumSignalRailControl : public IControl
{
public:
  using FocusSectionCallback = std::function<void(int section /*0=PRE, 1=AMP, 2=POST*/)>;
  using HoldToggleCallback = std::function<void()>;

  VoLumSignalRailControl(const IRECT& bounds, const IRECT& flowPre, const IRECT& flowAmp, const IRECT& flowPost,
                         const IRECT& holdBtn, FocusSectionCallback focusCb, HoldToggleCallback holdCb)
  : IControl(bounds)
  , mFlowPre(flowPre)
  , mFlowAmp(flowAmp)
  , mFlowPost(flowPost)
  , mHoldBtn(holdBtn)
  , mFocusSection(std::move(focusCb))
  , mToggleHold(std::move(holdCb))
  {
  }

  void SetState(int preActiveCount, int postActiveCount, bool preLocked, bool postLocked, bool dualActive,
                bool atlasOpen, int expandedSection /*-1=none, 0=pre, 1=post*/)
  {
    if (mPreCount == preActiveCount && mPostCount == postActiveCount && mPreLocked == preLocked
        && mPostLocked == postLocked && mDualActive == dualActive && mAtlasOpen == atlasOpen
        && mExpandedSection == expandedSection)
      return;
    mPreCount = preActiveCount;
    mPostCount = postActiveCount;
    mPreLocked = preLocked;
    mPostLocked = postLocked;
    mDualActive = dualActive;
    mAtlasOpen = atlasOpen;
    mExpandedSection = expandedSection;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawPanelDepth(g, mRECT, 3.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 3.f, nullptr, 1.f);

    // "IN" meter header (actual VoLumMeterControl sits right below this label)
    const IRECT inLbl(mRECT.L + 4.f, mRECT.T + 5.f, mRECT.R - 4.f, mRECT.T + 19.f);
    g.DrawText(IText(10.5f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "IN", inLbl);

    // Signal flow vertical connectors
    const float cx = mRECT.MW();
    auto drawArrowDown = [&](float y0, float y1, const IColor& col) {
      g.DrawLine(col, cx, y0, cx, y1, nullptr, 1.2f);
      g.DrawLine(col, cx - 3.f, y1 - 3.f, cx, y1, nullptr, 1.2f);
      g.DrawLine(col, cx + 3.f, y1 - 3.f, cx, y1, nullptr, 1.2f);
    };
    drawArrowDown(mFlowPre.B + 1.f, mFlowAmp.T - 1.f, mPreCount > 0 ? VoLumColors::AMBER : VoLumColors::FRAME);
    drawArrowDown(mFlowAmp.B + 1.f, mFlowPost.T - 1.f, mPostCount > 0 ? VoLumColors::AMBER : VoLumColors::FRAME);

    // Strictly lit amber ONLY when DSP effects in that stage are actually active!
    // An open drawer on an all-off section gets only a quiet border cue, never amber fill.
    auto drawFlowBadge = [&](const IRECT& r, const std::string& txt, bool lit, bool drawerFocused, bool accentTeal,
                             bool hovered) {
      const IColor fill =
        accentTeal ? IColor(68, 48, 125, 118)
                   : (lit ? IColor(52, 232, 168, 92) : (hovered ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK));
      const IColor border =
        accentTeal
          ? VoLumColors::TEAL
          : (lit
               ? VoLumColors::AMBER
               : (hovered ? VoLumColors::GOLD : (drawerFocused ? VoLumColors::GOLD_DIM : VoLumColors::BTN_OFF_BORDER)));
      const IColor ink = accentTeal ? VoLumColors::TEAL
                                    : (lit ? VoLumColors::TEXT_BRIGHT
                                           : (drawerFocused ? VoLumColors::TEXT_MED : VoLumColors::CREAM_DIM));
      g.FillRoundRect(fill, r, 3.f);
      g.DrawRoundRect(border, r, 3.f, nullptr, hovered ? 1.25f : 1.f);
      g.DrawText(IText(10.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), txt.c_str(),
                 IRECT(r.L, r.T + 1.f, r.R, r.B));
    };

    char preBuf[24];
    std::snprintf(preBuf, sizeof(preBuf), mPreCount > 0 ? "PRE %d" : "PRE", mPreCount);
    drawFlowBadge(mFlowPre, preBuf, mPreCount > 0, !mAtlasOpen && mExpandedSection == 0, false, mHoverZone == 0);

    drawFlowBadge(mFlowAmp, mDualActive ? "DUAL" : "AMP", true, false, mDualActive, mHoverZone == 1);

    char postBuf[24];
    std::snprintf(postBuf, sizeof(postBuf), mPostCount > 0 ? "POST %d" : "POST", mPostCount);
    drawFlowBadge(mFlowPost, postBuf, mPostCount > 0, !mAtlasOpen && mExpandedSection == 1, false, mHoverZone == 2);

    // Unified HOLD PEDALS master lock button
    const bool allLocked = mPreLocked && mPostLocked;
    const bool partialLock = (mPreLocked != mPostLocked);
    const bool hoverHold = (mHoverZone == 3);
    const IColor hFill = allLocked ? VoLumColors::SEL_BG
                                   : (partialLock ? IColor(28, 232, 168, 92)
                                                  : (hoverHold ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK));
    const IColor hBorder =
      allLocked ? VoLumColors::GOLD
                : (partialLock ? VoLumColors::AMBER : (hoverHold ? VoLumColors::GOLD_DIM : VoLumColors::FRAME));
    g.FillRoundRect(hFill, mHoldBtn, 4.f);
    g.DrawRoundRect(hBorder, mHoldBtn, 4.f, nullptr, (allLocked || hoverHold) ? 1.25f : 1.f);

    const IRECT lockIcon(mHoldBtn.MW() - 9.f, mHoldBtn.T + 6.f, mHoldBtn.MW() + 9.f, mHoldBtn.T + 22.f);
    const IColor lockCol =
      allLocked ? VoLumColors::GOLD : (partialLock ? VoLumColors::AMBER : IColor(255, 166, 152, 134));
    volum::build_b::glyphs::DrawPadlock(g, lockIcon, allLocked || partialLock, lockCol);

    const IRECT line1(mHoldBtn.L + 2.f, mHoldBtn.T + 24.f, mHoldBtn.R - 2.f, mHoldBtn.T + 38.f);
    const IRECT line2(mHoldBtn.L + 2.f, mHoldBtn.T + 37.f, mHoldBtn.R - 2.f, mHoldBtn.B - 3.f);
    const IColor txtCol = (allLocked || partialLock) ? VoLumColors::GOLD : VoLumColors::TEXT_DIM;
    g.DrawText(IText(10.f, txtCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "HOLD", line1);
    const char* sub = allLocked ? "LOCKED" : (mPreLocked ? "PRE ONLY" : (mPostLocked ? "POST ONLY" : "PEDALS"));
    g.DrawText(IText(9.5f, allLocked ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold",
                     EAlign::Center, EVAlign::Middle),
               sub, line2);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);

    if (mHoldBtn.Contains(x, y))
    {
      if (mToggleHold)
        mToggleHold();
      return;
    }
    if (mFlowPre.Contains(x, y) && mFocusSection)
      mFocusSection(0);
    else if (mFlowAmp.Contains(x, y) && mFocusSection)
      mFocusSection(1);
    else if (mFlowPost.Contains(x, y) && mFocusSection)
      mFocusSection(2);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take() && mHoldBtn.Contains(x, y))
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    int z = -1;
    if (mFlowPre.Contains(x, y))
      z = 0;
    else if (mFlowAmp.Contains(x, y))
      z = 1;
    else if (mFlowPost.Contains(x, y))
      z = 2;
    else if (mHoldBtn.Contains(x, y))
      z = 3;

    if (z != mHoverZone)
    {
      mHoverZone = z;
      const char* tip = "";
      if (z == 0)
        tip = "Jump to PRE pedals (before amp)";
      else if (z == 1)
        tip = "Show Live Rack amp & studio rack";
      else if (z == 2)
        tip = "Jump to POST pedals (after amp & cab)";
      else if (z == 3)
        tip = "Hold Pedals: keep PRE & POST pedal settings locked when switching amps";
      SetTooltip(tip);
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHoverZone != -1)
    {
      mHoverZone = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  IRECT mFlowPre;
  IRECT mFlowAmp;
  IRECT mFlowPost;
  IRECT mHoldBtn;
  int mPreCount = 0;
  int mPostCount = 0;
  bool mPreLocked = false;
  bool mPostLocked = false;
  bool mDualActive = false;
  bool mAtlasOpen = false;
  int mExpandedSection = -1;
  int mHoverZone = -1;
  FocusSectionCallback mFocusSection;
  HoldToggleCallback mToggleHold;
  volum::ui::SecondPressGate mSecondPress;
};
