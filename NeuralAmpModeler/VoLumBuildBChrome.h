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
        IText(9.5f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), label, IRECT(r.L, r.T + 1.f, r.R, r.B));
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
// Instant A <-> B Amp Compare button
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

  // activeSlot: 0 = A active, 1 = B active, -1 = neither
  void SetState(int activeSlot, const std::string& nameA, const std::string& nameB)
  {
    if (mActiveSlot == activeSlot && mNameA == nameA && mNameB == nameB)
      return;
    mActiveSlot = activeSlot;
    mNameA = nameA;
    mNameB = nameB;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(mHovered ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK, mRECT, 4.f);
    g.DrawRoundRect(mHovered ? VoLumColors::GOLD : VoLumColors::FRAME, mRECT, 4.f, nullptr, mHovered ? 1.2f : 1.f);

    const float pad = 3.f;
    const float badgeW = 24.f;
    const IRECT aRect(mRECT.L + pad, mRECT.T + pad, mRECT.L + pad + badgeW, mRECT.B - pad);
    const IRECT bRect(mRECT.R - pad - badgeW, mRECT.T + pad, mRECT.R - pad, mRECT.B - pad);
    const IRECT arrowRect(aRect.R + 4.f, mRECT.T + 4.f, bRect.L - 4.f, mRECT.B - 4.f);

    // Slot A badge (Gold)
    const bool aOn = (mActiveSlot == 0);
    g.FillRoundRect(aOn ? VoLumColors::SEL_BG : IColor(255, 16, 16, 22), aRect, 3.f);
    g.DrawRoundRect(aOn ? VoLumColors::GOLD : IColor(60, 200, 162, 78), aRect, 3.f, nullptr, aOn ? 1.2f : 0.8f);
    g.DrawText(
      IText(10.5f, aOn ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
      "A", IRECT(aRect.L, aRect.T + 1.f, aRect.R, aRect.B));

    // Slot B badge (Teal)
    const bool bOn = (mActiveSlot == 1);
    g.FillRoundRect(bOn ? IColor(72, 48, 125, 118) : IColor(255, 16, 16, 22), bRect, 3.f);
    g.DrawRoundRect(bOn ? VoLumColors::TEAL : IColor(60, 91, 196, 196), bRect, 3.f, nullptr, bOn ? 1.2f : 0.8f);
    g.DrawText(
      IText(10.5f, bOn ? VoLumColors::TEAL : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
      "B", IRECT(bRect.L, bRect.T + 1.f, bRect.R, bRect.B));

    volum::build_b::glyphs::DrawCompareArrows(g, arrowRect, mHovered ? VoLumColors::GOLD : VoLumColors::GOLD_DIM);
  }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    if (mCallback)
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
      std::string tip = "A/B Compare";
      if (!mNameA.empty() && !mNameB.empty())
        tip = "Compare A (" + mNameA + ") <-> B (" + mNameB + ")";
      SetTooltip(tip.c_str());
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
  int mActiveSlot = 0;
  std::string mNameA;
  std::string mNameB;
  bool mHovered = false;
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
    const IText subTxt(8.5f, subCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const std::string fitSub = FitTextToWidth(mSubMemo, g, subTxt, mSubtitle.c_str(), subR.W());
    g.DrawText(subTxt, fitSub.c_str(), subR);

    // [ ATLAS ] pill button
    g.FillRoundRect(mHoverBtn ? VoLumColors::SEL_BG : IColor(24, 200, 162, 78), btn, 3.f);
    g.DrawRoundRect(mHoverBtn ? VoLumColors::GOLD : VoLumColors::FRAME, btn, 3.f, nullptr, mHoverBtn ? 1.25f : 1.f);
    g.DrawText(IText(9.5f, mHoverBtn ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD, "Josefin-Bold", EAlign::Center,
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
// Gain Compass: 15 gain-ordered clickable amp dots (CLEAN -----> HI-GAIN)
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

  void SetState(int activeFactoryIdx, bool isCustomActive, int pinAFactoryIdx, int pinBFactoryIdx,
                const std::string& customName)
  {
    if (mActiveFactoryIdx == activeFactoryIdx && mIsCustomActive == isCustomActive && mPinAFactoryIdx == pinAFactoryIdx
        && mPinBFactoryIdx == pinBFactoryIdx && mCustomName == customName)
      return;
    mActiveFactoryIdx = activeFactoryIdx;
    mIsCustomActive = isCustomActive;
    mPinAFactoryIdx = pinAFactoryIdx;
    mPinBFactoryIdx = pinBFactoryIdx;
    mCustomName = customName;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawPanelDepth(g, mRECT, 3.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 3.f, nullptr, 1.f);

    // Top row: CLEAN | Hovered or Active Amp Name | HI-GAIN
    const IRECT topRow(mRECT.L + 8.f, mRECT.T + 3.f, mRECT.R - 8.f, mRECT.T + 16.f);
    g.DrawText(IText(8.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "CLEAN", topRow);
    g.DrawText(IText(8.f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Far, EVAlign::Middle), "HI-GAIN", topRow);

    std::string midLabel;
    IColor midCol = VoLumColors::GOLD;
    if (mHoveredPos >= 0 && mHoveredPos < volum::kAmpCount)
    {
      const int ampIdx = volum::atlas::kGainOrder[static_cast<size_t>(mHoveredPos)];
      midLabel = volum::atlas::MetaForAmp(ampIdx).shortName;
      midCol = VoLumColors::TEXT_BRIGHT;
    }
    else if (mIsCustomActive)
    {
      midLabel = mCustomName.empty() ? "Custom Amp" : ("Custom: " + mCustomName);
      midCol = VoLumColors::CUSTOM_ART_BRIGHT;
    }
    else if (mActiveFactoryIdx >= 0 && mActiveFactoryIdx < volum::kAmpCount)
    {
      midLabel = volum::atlas::MetaForAmp(mActiveFactoryIdx).shortName;
      midCol = VoLumColors::GOLD;
    }

    const IRECT midR(mRECT.L + 58.f, mRECT.T + 3.f, mRECT.R - 58.f, mRECT.T + 16.f);
    const IText midTxt(9.f, midCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string fitMid = FitTextToWidth(mLabelMemo, g, midTxt, midLabel.c_str(), midR.W());
    g.DrawText(midTxt, fitMid.c_str(), midR);

    // Bottom spectrum rail + 15 clickable dots
    const float railY = mRECT.B - 12.f;
    const float x0 = DotX(0);
    const float x1 = DotX(volum::kAmpCount - 1);
    g.PathClear();
    g.PathMoveTo(x0, railY);
    g.PathLineTo(x1, railY);
    g.PathStroke(IPattern::CreateLinearGradient(
                   x0, railY, x1, railY, {{IColor(110, 91, 196, 196), 0.f}, {IColor(140, 232, 168, 92), 1.f}}),
                 1.5f);

    for (int pos = 0; pos < volum::kAmpCount; ++pos)
    {
      const int ampIdx = volum::atlas::kGainOrder[static_cast<size_t>(pos)];
      const float cx = DotX(pos);
      const bool active = (!mIsCustomActive && ampIdx == mActiveFactoryIdx);
      const bool hovered = (pos == mHoveredPos);
      const bool isPinA = (ampIdx == mPinAFactoryIdx);
      const bool isPinB = (ampIdx == mPinBFactoryIdx);

      if (active)
      {
        DrawSoftGlowCircle(g, cx, railY, 9.f, IColor(95, 252, 222, 145));
        g.FillCircle(VoLumColors::GOLD, cx, railY, 4.8f);
        g.DrawCircle(VoLumColors::TEXT_BRIGHT, cx, railY, 4.8f, nullptr, 1.f);
      }
      else if (hovered)
      {
        g.FillCircle(VoLumColors::TEXT_BRIGHT, cx, railY, 4.2f);
        g.DrawCircle(VoLumColors::GOLD, cx, railY, 5.5f, nullptr, 1.f);
      }
      else
      {
        const float t = static_cast<float>(pos) / static_cast<float>(volum::kAmpCount - 1);
        const IColor dotCol(
          220, static_cast<int>(120 + 112 * t), static_cast<int>(185 - 20 * t), static_cast<int>(188 - 102 * t));
        g.FillCircle(dotCol, cx, railY, 3.0f);
      }

      // Subtle pin marker tick below dot for A (gold) / B (teal)
      if (isPinA || isPinB)
      {
        const IColor pCol = isPinA ? VoLumColors::GOLD : VoLumColors::TEAL;
        g.FillCircle(pCol, cx, railY + 7.f, 1.6f);
      }
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);
    const int pos = HitDot(x, y);
    if (pos >= 0 && pos < volum::kAmpCount && mSelectAmp)
      mSelectAmp(volum::atlas::kGainOrder[static_cast<size_t>(pos)]);
  }

  void OnMouseDblClick(float, float, const IMouseMod&) override { (void)mSecondPress.Take(); }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const int pos = HitDot(x, y);
    if (pos != mHoveredPos)
    {
      mHoveredPos = pos;
      if (pos >= 0 && pos < volum::kAmpCount)
      {
        const int ampIdx = volum::atlas::kGainOrder[static_cast<size_t>(pos)];
        const auto& meta = volum::atlas::MetaForAmp(ampIdx);
        std::string tip = std::string(volum::kAmps[ampIdx].displayName) + " - " + meta.voice;
        SetTooltip(tip.c_str());
      }
      else
      {
        SetTooltip("Gain Compass: click any dot to jump directly to an amp (Clean -> Hi-Gain)");
      }
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHoveredPos != -1)
    {
      mHoveredPos = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

private:
  float DotX(int pos) const
  {
    const float pad = 16.f;
    const float span = std::max(1.f, mRECT.W() - 2.f * pad);
    return mRECT.L + pad + span * (static_cast<float>(pos) / static_cast<float>(volum::kAmpCount - 1));
  }

  int HitDot(float x, float y) const
  {
    if (y < mRECT.T + 12.f || y > mRECT.B)
      return -1;
    int best = -1;
    float bestDist = 14.f;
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
  int mPinAFactoryIdx = 14;
  int mPinBFactoryIdx = 3;
  std::string mCustomName;
  int mHoveredPos = -1;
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
                bool atlasOpen, bool expandedIsPre)
  {
    if (mPreCount == preActiveCount && mPostCount == postActiveCount && mPreLocked == preLocked
        && mPostLocked == postLocked && mDualActive == dualActive && mAtlasOpen == atlasOpen
        && mExpandedIsPre == expandedIsPre)
      return;
    mPreCount = preActiveCount;
    mPostCount = postActiveCount;
    mPreLocked = preLocked;
    mPostLocked = postLocked;
    mDualActive = dualActive;
    mAtlasOpen = atlasOpen;
    mExpandedIsPre = expandedIsPre;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawPanelDepth(g, mRECT, 3.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 3.f, nullptr, 1.f);

    // "IN" meter header (actual VoLumMeterControl sits right below this label)
    const IRECT inLbl(mRECT.L + 4.f, mRECT.T + 5.f, mRECT.R - 4.f, mRECT.T + 19.f);
    g.DrawText(IText(9.5f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "IN", inLbl);

    // Signal flow vertical connectors
    const float cx = mRECT.MW();
    auto drawArrowDown = [&](float y0, float y1, const IColor& col) {
      g.DrawLine(col, cx, y0, cx, y1, nullptr, 1.2f);
      g.DrawLine(col, cx - 3.f, y1 - 3.f, cx, y1, nullptr, 1.2f);
      g.DrawLine(col, cx + 3.f, y1 - 3.f, cx, y1, nullptr, 1.2f);
    };
    drawArrowDown(mFlowPre.B + 1.f, mFlowAmp.T - 1.f, mPreCount > 0 ? VoLumColors::AMBER : VoLumColors::FRAME);
    drawArrowDown(mFlowAmp.B + 1.f, mFlowPost.T - 1.f, mPostCount > 0 ? VoLumColors::AMBER : VoLumColors::FRAME);

    auto drawFlowBadge = [&](const IRECT& r, const std::string& txt, bool lit, bool accentTeal, bool hovered) {
      const IColor fill =
        accentTeal ? IColor(68, 48, 125, 118)
                   : (lit ? IColor(52, 232, 168, 92) : (hovered ? VoLumColors::SEL_BG_SOFT : VoLumColors::WELL_DARK));
      const IColor border =
        accentTeal ? VoLumColors::TEAL
                   : (lit ? VoLumColors::AMBER : (hovered ? VoLumColors::GOLD_DIM : VoLumColors::BTN_OFF_BORDER));
      const IColor ink = accentTeal ? VoLumColors::TEAL : (lit ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM);
      g.FillRoundRect(fill, r, 3.f);
      g.DrawRoundRect(border, r, 3.f, nullptr, hovered ? 1.25f : 1.f);
      g.DrawText(
        IText(9.f, ink, "Josefin-Bold", EAlign::Center, EVAlign::Middle), txt.c_str(), IRECT(r.L, r.T + 1.f, r.R, r.B));
    };

    char preBuf[24];
    std::snprintf(preBuf, sizeof(preBuf), mPreCount > 0 ? "PRE %d" : "PRE", mPreCount);
    drawFlowBadge(mFlowPre, preBuf, mPreCount > 0 || (!mAtlasOpen && mExpandedIsPre), false, mHoverZone == 0);

    drawFlowBadge(mFlowAmp, mDualActive ? "DUAL" : "AMP", true, mDualActive, mHoverZone == 1);

    char postBuf[24];
    std::snprintf(postBuf, sizeof(postBuf), mPostCount > 0 ? "POST %d" : "POST", mPostCount);
    drawFlowBadge(mFlowPost, postBuf, mPostCount > 0 || (!mAtlasOpen && !mExpandedIsPre), false, mHoverZone == 2);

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

    const IRECT line1(mHoldBtn.L + 2.f, mHoldBtn.T + 25.f, mHoldBtn.R - 2.f, mHoldBtn.T + 38.f);
    const IRECT line2(mHoldBtn.L + 2.f, mHoldBtn.T + 37.f, mHoldBtn.R - 2.f, mHoldBtn.B - 3.f);
    const IColor txtCol = (allLocked || partialLock) ? VoLumColors::GOLD : VoLumColors::TEXT_DIM;
    g.DrawText(IText(8.5f, txtCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "HOLD", line1);
    const char* sub = allLocked ? "LOCKED" : (mPreLocked ? "PRE ONLY" : (mPostLocked ? "POST ONLY" : "PEDALS"));
    g.DrawText(IText(8.f, allLocked ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center,
                     EVAlign::Middle),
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
  bool mExpandedIsPre = false;
  int mHoverZone = -1;
  FocusSectionCallback mFocusSection;
  HoldToggleCallback mToggleHold;
  volum::ui::SecondPressGate mSecondPress;
};
