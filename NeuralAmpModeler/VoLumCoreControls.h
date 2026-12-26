#pragma once

#include "VoLumColorHelpers.h"
#include "VoLumFractalArt.h"
#include "VoLumTunerDSP.h"
#include "VoLumMetronomeDSP.h"
#include "VoLumDualAmpInput.h"
#include "VoLumHeaderChrome.h"
#include "VoLumTunerMetronomeOverlay.h"
#include "VoLumSpeakerRow.h"
#include "VoLumKeyboardNav.h"
#include "VoLumExactEntry.h"
#include "VoLumSettingsOverlay.h"
#include "VoLumSettingsTabs.h"
#include "VoLumMidiFootswitch.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cstdlib>
#include <functional>

// BUILD's header strip and what shows through where nothing else draws. The star map
// and the signal line cover the rest.
class VoLumBackgroundControl : public IControl
{
public:
  VoLumBackgroundControl(const IRECT& bounds, float headerH)
  : IControl(bounds)
  , mHeaderH(headerH)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    g.FillRect(IColor(255, 12, 12, 18), mRECT);
    const IRECT header = mRECT.GetFromTop(mHeaderH);
    FillVGradient(g, header, VoLumColors::PANEL_TOP, VoLumColors::PANEL_BOT);
    g.DrawLine(VoLumColors::FRAME, header.L, header.B, header.R, header.B);
  }

private:
  float mHeaderH;
};

class VoLumKnobSelectionClearControl : public IControl
{
public:
  using ClearCallback = std::function<void()>;

  VoLumKnobSelectionClearControl(const IRECT& bounds, ClearCallback callback)
  : IControl(bounds)
  , mCallback(callback)
  {
  }

  void Draw(IGraphics& g) override {}

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mCallback)
      mCallback();
  }

private:
  ClearCallback mCallback;
};

class VoLumLogoControl : public IControl
{
public:
  VoLumLogoControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    // Same size and place as in PLAY's header, so switching views moves nothing up here.
    const auto chrome = volum::LayoutHeaderChrome(mRECT.R, mRECT.R + 1.f, mRECT.T);
    const float left = mRECT.L + volum::kHeaderRail;
    g.DrawText(VoLumType::Display(22.f, VoLumColors::GOLD, EAlign::Near), "VoLum",
               IRECT(left, chrome.inkT - 2.f, mRECT.R - 12.f, chrome.inkT + 18.f));
    g.DrawText(VoLumType::Label(10.f, VoLumColors::GOLD_DIM, EAlign::Near), "NAM PLAYER",
               IRECT(left, chrome.inkT + 16.f, mRECT.R - 12.f, chrome.inkB + 2.f));
  }
};

class VoLumFooterControl : public IControl
{
public:
  VoLumFooterControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    const IText text(
      12.f, mAlert ? VoLumColors::AMBER : VoLumColors::TEXT_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Middle);
    const float inset = mAlert ? 8.f : 0.f;
    const std::string fitted = FitNames(g, text, mRECT.W() - 2.f * inset);
    if (mAlert)
    {
      // A warning has to be seen from the other end of the line.
      const IRECT chip(mRECT.L, mRECT.T, mRECT.L + MeasureTextWidth(g, text, fitted.c_str()) + 2.f * inset, mRECT.B);
      g.FillRoundRect(VoLumColors::AMBER.WithOpacity(0.16f), chip, 3.f);
      g.DrawRoundRect(VoLumColors::AMBER.WithOpacity(0.8f), chip.GetPadded(-0.5f), 3.f);
    }
    g.DrawText(text, fitted.c_str(), mRECT.GetReducedFromLeft(inset).GetVShifted(1.f));
  }

  void SetText(const char* text) { SetStatus(text, false); }

  void SetStatus(const char* text, bool alert)
  {
    const char* t = text ? text : "";
    if (mText == t && mAlert == alert)
      return;
    mText = t;
    if (mAlert != alert && mOnEdge)
    {
      const float right = alert ? mAlertR : mNormalR;
      SetTargetAndDrawRECTs(IRECT(mRECT.L, mRECT.T, right, mRECT.B));
      mOnEdge(right);
    }
    mAlert = alert;
    SetDirty(false);
  }

  // A warning is read in full: while one is up the line reaches further right, and
  // `onEdge` tells whoever shares the row where it ends.
  void SetAlertRoom(float right, std::function<void(float)> onEdge)
  {
    mNormalR = mRECT.R;
    mAlertR = right;
    mOnEdge = std::move(onEdge);
  }

private:
  // With Dual Amp two capture names share the line.
  std::string FitNames(IGraphics& g, const IText& text, float width) const
  {
    static const std::string kBetween = "  |  ";
    const std::size_t cut = mText.find(kBetween);
    if (cut == std::string::npos)
      return FitTextToWidth(g, text, mText.c_str(), width);
    return volum::textfit::FitPair(mText.substr(0, cut), mText.substr(cut + kBetween.size()), kBetween, width,
                                   [&](const char* s) { return MeasureTextWidth(g, text, s); });
  }

  std::string mText = "(no rig loaded)";
  bool mAlert = false;
  float mNormalR = 0.f;
  float mAlertR = 0.f;
  std::function<void(float)> mOnEdge;
};

// Art Deco channel stepper: gold-themed [<] Ch 1 [>]


// VoLumTunerControl + VoLumMetronomeButtonControl + VoLumMetronomeControl
// live in VoLumTunerMetronomeOverlay.h.
