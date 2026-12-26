#pragma once

// VoLum keyboard-navigation controls.
//
// - VoLumChannelStepControl: dual-amp channel stepper used to cycle through
//   per-amp channel snapshots when the keyboard focus is on the support row.
// - VoLumKeyboardHintControl: one quiet line under BUILD's status row while a
//   target is focused. Empty draws nothing, so the band is just bottom pad.
//
// Extracted from VoLumCoreControls.h on the 1.0 hygiene split.

#include "VoLumColorHelpers.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cstdlib>
#include <functional>

class VoLumChannelStepControl : public IControl
{
public:
  using ChangeCallback = std::function<void(int newChannelIdx)>;

  VoLumChannelStepControl(const IRECT& bounds, ChangeCallback cb)
  : IControl(bounds, kNoParameter)
  , mCallback(cb)
  {
  }

  void SetChannels(const std::vector<std::string>& labels, int selected)
  {
    mLabels = labels;
    mSelected = labels.empty() ? 0 : std::clamp(selected, 0, (int)labels.size() - 1);
    SetDirty(false);
  }

  int GetSelected() const { return mSelected; }
  int GetNumChannels() const { return (int)mLabels.size(); }

  // Keyboard Left/Right: advance the selection (wrapping) and fire the SAME
  // callback a mouse click would, so the keyboard path can never diverge from
  // the click path (e.g. forgetting to stage the new channel's .nam).
  void StepKeyboard(int delta)
  {
    const int n = (int)mLabels.size();
    if (n < 1)
      return;
    mSelected = (mSelected + delta + n) % n;
    if (mCallback)
      mCallback(mSelected);
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const int n = (int)mLabels.size();
    const float arrowW = 18.f;

    // Left arrow: <
    IRECT leftArea(mRECT.L, mRECT.T, mRECT.L + arrowW, mRECT.B);
    IColor leftCol = mMouseOverLeft ? VoLumColors::GOLD : VoLumColors::TEXT_BRIGHT;
    IText arrowText(16.f, leftCol, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    g.DrawText(arrowText, "<", leftArea);

    // Right arrow: >
    IRECT rightArea(mRECT.R - arrowW, mRECT.T, mRECT.R, mRECT.B);
    IColor rightCol = mMouseOverRight ? VoLumColors::GOLD : VoLumColors::TEXT_BRIGHT;
    IText arrowTextR(16.f, rightCol, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    g.DrawText(arrowTextR, ">", rightArea);

    // Wide layout: direct 1-click inline channel pills [1] [2] ... [N]
    if (UseInlinePills())
    {
      for (int i = 0; i < n; ++i)
      {
        const IRECT pr = PillRect(i);
        const bool isSel = (i == mSelected);
        const bool isHov = (i == mHoveredPill);
        if (!isSel)
        {
          g.FillRoundRect(VoLumColors::BTN_OFF_BG, pr, 3.f);
          g.DrawRoundRect(isHov ? VoLumColors::GOLD_DIM : VoLumColors::BTN_OFF_BORDER, pr, 3.f, nullptr, 0.9f);
        }
        DrawVoLumSelection(g, pr, isSel, isHov, VoLumSelectionStyle::Brass, 3.f, 0.5f);
        const IText pillTxt(n >= 6 ? 10.f : 11.5f, isSel ? VoLumColors::GOLD : VoLumColors::TEXT_MED, "Josefin-Bold",
                            EAlign::Center, EVAlign::Middle);
        const IRECT lblR(pr.L + 2.f, pr.T + 1.5f, pr.R - 2.f, pr.B);
        const std::string fit = FitTextToWidth(g, pillTxt, mLabels[static_cast<size_t>(i)].c_str(), lblR.W());
        g.DrawText(pillTxt, fit.c_str(), lblR);
      }
      return;
    }

    // Compact layout (single channel or narrow sync-division steppers): < value >
    float lineY = mRECT.MH();
    g.DrawLine(IColor(50, 200, 162, 78), mRECT.L, lineY, mRECT.L + arrowW - 4.f, lineY);
    g.DrawLine(IColor(50, 200, 162, 78), mRECT.R - arrowW + 4.f, lineY, mRECT.R, lineY);

    IRECT center(mRECT.L + arrowW, mRECT.T, mRECT.R - arrowW, mRECT.B);
    const char* label = (n > 0 && mSelected >= 0 && mSelected < n) ? mLabels[mSelected].c_str() : "---";
    const float fs = (mRECT.W() >= 140.f) ? 14.f : 17.f;
    IText labelText(fs, VoLumColors::GOLD, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string fit = FitTextToWidth(g, labelText, label, center.W() - 4.f);
    g.DrawText(labelText, fit.c_str(), center);
  }

  // Kept for ABI parity; channel number colour no longer changes per lane.
  void SetSupportAccent(bool /*support*/) {}

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    ClearVoLumKnobSelection(this);

    const int n = (int)mLabels.size();
    if (n < 1)
      return;

    const float hitW = UseInlinePills() ? 18.f : 22.f;
    if (x < mRECT.L + hitW)
      mSelected = (mSelected - 1 + n) % n;
    else if (x > mRECT.R - hitW)
      mSelected = (mSelected + 1) % n;
    else if (UseInlinePills())
    {
      const int pill = HitPill(x, y);
      if (pill < 0 || pill == mSelected)
        return;
      mSelected = pill;
    }
    else
      return;

    if (mCallback)
      mCallback(mSelected);
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!mSecondPress.Take())
      return;
    const float hitW = UseInlinePills() ? 18.f : 22.f;
    if (x < mRECT.L + hitW || x > mRECT.R - hitW)
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const float hitW = UseInlinePills() ? 18.f : 22.f;
    const bool left = (x < mRECT.L + hitW);
    const bool right = (x > mRECT.R - hitW);
    const int pill = (!left && !right && UseInlinePills()) ? HitPill(x, y) : -1;
    if (left != mMouseOverLeft || right != mMouseOverRight || pill != mHoveredPill)
    {
      mMouseOverLeft = left;
      mMouseOverRight = right;
      mHoveredPill = pill;
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mMouseOverLeft || mMouseOverRight || mHoveredPill != -1)
    {
      mMouseOverLeft = false;
      mMouseOverRight = false;
      mHoveredPill = -1;
      SetDirty(false);
    }
  }

private:
  bool UseInlinePills() const
  {
    const int n = static_cast<int>(mLabels.size());
    return mRECT.W() >= 140.f && n >= 2 && n <= 8;
  }

  IRECT PillRect(int idx) const
  {
    const int n = std::max(1, static_cast<int>(mLabels.size()));
    const float arrowW = 19.f;
    const float gap = 3.f;
    const float innerL = mRECT.L + arrowW;
    const float innerW = std::max(10.f, mRECT.W() - 2.f * arrowW);
    const float pillW = (innerW - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    const float l = innerL + static_cast<float>(idx) * (pillW + gap);
    return IRECT(l, mRECT.T + 1.f, l + pillW, mRECT.B - 1.f);
  }

  int HitPill(float x, float y) const
  {
    const int n = static_cast<int>(mLabels.size());
    for (int i = 0; i < n; ++i)
      if (PillRect(i).Contains(x, y))
        return i;
    return -1;
  }

  int mSelected = 0;
  bool mMouseOverLeft = false;
  bool mMouseOverRight = false;
  int mHoveredPill = -1;
  std::vector<std::string> mLabels;
  ChangeCallback mCallback;
  volum::ui::SecondPressGate mSecondPress;
};

class VoLumKeyboardHintControl : public IControl
{
public:
  explicit VoLumKeyboardHintControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    if (mHintText.empty())
      return;

    const IRECT ink = mRECT.GetPadded(-18.f, 0.f, -18.f, 0.f);
    const IText text(10.f, VoLumColors::GOLD_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    const std::string fitted = FitTextToWidth(g, text, mHintText.c_str(), ink.W());
    g.DrawText(text, fitted.c_str(), ink);
  }

  void SetHintText(const char* hintText)
  {
    mHintText = (hintText && hintText[0]) ? hintText : "";
    SetDirty(false);
  }

private:
  std::string mHintText;
};