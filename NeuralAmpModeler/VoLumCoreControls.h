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
#include <limits>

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

// Compact horizontal 3-way pill switch bound to a parameter index.
// Effect staging currently uses this for Oktaverb sub-modes
// (Dark / Shimmer / Bloom), but the control remains generic.
// Labels can be swapped at runtime via SetLabels so a single pill can repurpose
// per-mode without re-attaching controls.
class VoLumSubModePillControl : public IControl
{
public:
  VoLumSubModePillControl(const IRECT& bounds, int paramIdx, const std::vector<std::string>& labels)
  : IControl(bounds, paramIdx)
  , mLabels(labels)
  {
  }

  void SetLabels(const std::vector<std::string>& labels)
  {
    if (mLabels == labels)
      return;
    mLabels = labels;
    SetDirty(false);
  }

  // Overrides the size that follows from the pill's height.
  void SetFontSize(float size) { mFontSize = size; }

  // Optionally map each pill slot to a specific PARAM integer value, for a pill
  // that exposes only a SUBSET of an enum param (e.g. show INSTANT+POLY out of a
  // {Drop,Instant,Poly} enum whose order is serialization-frozen). `denom` is the
  // param's (enum count - 1) used to normalize. When unset, the pill maps slot i
  // to normalized i/(n-1) as before.
  void SetValueMap(const std::vector<int>& values, int denom)
  {
    mValues = values;
    mValueDenom = denom;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const int n = static_cast<int>(mLabels.size());
    if (n <= 0)
      return;
    const int selected = SelectedSlot(n);
    const float itemW = mRECT.W() / static_cast<float>(n);

    g.FillRoundRect(IColor(160, 14, 16, 22), mRECT, 4.f);
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 4.f, nullptr, 1.f);

    // Font size scales with pill height. Cap is ~2pt smaller than the prior 11.5 so the
    // slim 28-tall row reads as a single horizontal lockup without the labels feeling
    // chunky next to neighbouring 34 px AMP-row toggles. Lower bound preserves legibility
    // if a host sizes the pill smaller still.
    const float fontSize = mFontSize > 0.f ? mFontSize : std::clamp(mRECT.H() * 0.34f, 7.5f, 9.5f);

    for (int i = 0; i < n; ++i)
    {
      const float l = mRECT.L + i * itemW;
      const float r = (i == n - 1) ? mRECT.R : (mRECT.L + (i + 1) * itemW);
      const IRECT itemArea(l, mRECT.T, r, mRECT.B);
      const bool isSelected = (i == selected);

      // Selection chrome via the shared helper (rounded amber fill / soft amber
      // hover wash). See VoLumColorHelpers.h DrawVoLumSelection.
      DrawVoLumSelection(g, itemArea, isSelected, i == mHovered, VoLumSelectionStyle::AmberPicker,
                         /*roundness=*/3.f, /*inset=*/1.5f);

      if (i > 0)
        g.DrawLine(IColor(96, 200, 162, 78), itemArea.L, mRECT.T + 3.f, itemArea.L, mRECT.B - 3.f, nullptr, 1.f);

      const IColor textCol = SelectionInkColor(VoLumSelectionStyle::AmberPicker, isSelected);
      const IText text(fontSize, textCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
      const IRECT textArea = itemArea.GetPadded(-3.f, 0.f, -3.f, 0.f);
      g.DrawText(text, mLabels[i].c_str(), textArea);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& /*mod*/) override
  {
    const auto pressed = mSecondPress.Press();
    const int n = static_cast<int>(mLabels.size());
    if (n <= 0)
      return;
    const float itemW = mRECT.W() / static_cast<float>(n);
    const int idx = std::clamp(static_cast<int>((x - mRECT.L) / itemW), 0, n - 1);
    if (!mValues.empty() && mValueDenom > 0)
      SetValue(static_cast<double>(mValues[static_cast<size_t>(idx)]) / static_cast<double>(mValueDenom));
    else
      SetValue(static_cast<double>(idx) / static_cast<double>(n - 1));
    SetDirty(true);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      volum::ui::PressAgain(*this, x, y, mod);
  }

  void OnMouseOver(float x, float /*y*/, const IMouseMod& /*mod*/) override
  {
    const int n = static_cast<int>(mLabels.size());
    if (n <= 0)
      return;
    const float itemW = mRECT.W() / static_cast<float>(n);
    const int idx = std::clamp(static_cast<int>((x - mRECT.L) / itemW), 0, n - 1);
    if (idx != mHovered)
    {
      mHovered = idx;
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHovered != -1)
    {
      mHovered = -1;
      SetDirty(false);
    }
  }

private:
  // Which pill slot is currently selected. With a value-map, pick the slot whose
  // mapped param value is nearest the live param int (so a legacy value outside
  // the exposed subset - e.g. a retired Drop=0 - shows the nearest kept option).
  int SelectedSlot(int n) const
  {
    if (!mValues.empty() && mValueDenom > 0)
    {
      const int cur = static_cast<int>(GetValue() * mValueDenom + 0.5);
      int best = 0, bestDist = std::numeric_limits<int>::max();
      for (int i = 0; i < static_cast<int>(mValues.size()) && i < n; ++i)
      {
        const int d = std::abs(mValues[static_cast<size_t>(i)] - cur);
        if (d < bestDist)
        {
          bestDist = d;
          best = i;
        }
      }
      return best;
    }
    return std::clamp(static_cast<int>(GetValue() * (n - 1) + 0.5), 0, n - 1);
  }

  std::vector<std::string> mLabels;
  std::vector<int> mValues;
  int mValueDenom = 0;
  float mFontSize = 0.f;
  int mHovered = -1;
  volum::ui::SecondPressGate mSecondPress;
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
