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
#include "VoLumDialTone.h"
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

    if (n >= 1 && n <= 6)
    {
      const auto style = VoLumSelectionStyle::Brass;
      for (int i = 0; i < n; ++i)
      {
        const IRECT box(420.f + 28 * i, mRECT.T, 447.f + 28 * i, mRECT.B);
        g.DrawRoundRect(VoLumColors::FRAME, box.GetPadded(-1), 3);
        DrawVoLumSelection(g, box, i == mSelected, i == mHover, style);
        const IText text(13, SelectionInkColor(style, i == mSelected), "Josefin-Bold");
        g.DrawText(text, FitTextToWidth(g, text, mLabels[i].c_str(), box.W() - 4).c_str(), box);
      }
      return;
    }
    const float arrowW = 18.f;

    // Minimal Art Deco: thin gold lines flanking the channel number
    float lineY = mRECT.MH();
    g.DrawLine(IColor(50, 200, 162, 78), mRECT.L, lineY, mRECT.L + arrowW - 4.f, lineY);
    g.DrawLine(IColor(50, 200, 162, 78), mRECT.R - arrowW + 4.f, lineY, mRECT.R, lineY);

    // Left arrow: <
    IRECT leftArea(mRECT.L, mRECT.T, mRECT.L + arrowW, mRECT.B);
    IColor leftCol = mMouseOverLeft ? VoLumColors::GOLD : VoLumColors::TEXT_BRIGHT;
    IText arrowText(17.f, leftCol, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    g.DrawText(arrowText, "<", leftArea);

    // Right arrow: >
    IRECT rightArea(mRECT.R - arrowW, mRECT.T, mRECT.R, mRECT.B);
    IColor rightCol = mMouseOverRight ? VoLumColors::GOLD : VoLumColors::TEXT_BRIGHT;
    IText arrowTextR(17.f, rightCol, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    g.DrawText(arrowTextR, ">", rightArea);

    // Center: channel number — always gold; lane belonging is conveyed by the LED dot on the
    // CHANNEL knob label above, not by tinting the number.
    IRECT center(mRECT.L + arrowW, mRECT.T, mRECT.R - arrowW, mRECT.B);
    const char* label = (n > 0 && mSelected >= 0 && mSelected < n) ? mLabels[mSelected].c_str() : "---";
    IText labelText(19.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    g.DrawText(labelText, label, center);
  }

  // Kept for ABI parity; channel number colour no longer changes per lane.
  void SetSupportAccent(bool /*support*/) {}

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);

    const int n = (int)mLabels.size();
    if (n < 1)
      return;

    const float hitW = 22.f;
    if (n <= 6)
    {
      const int pos = volum::dial::ChannelAt(x, n);
      if (pos < 0)
        return;
      mSelected = pos;
    }
    else if (x < mRECT.L + hitW)
      mSelected = (mSelected - 1 + n) % n;
    else if (x > mRECT.R - hitW)
      mSelected = (mSelected + 1) % n;
    else
      return;

    if (mCallback)
      mCallback(mSelected);
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    const float hitW = 22.f;
    const int hover = volum::dial::ChannelAt(x, GetNumChannels());
    if (hover != mHover)
    {
      mHover = hover;
      SetDirty(false);
    }
    bool left = (x < mRECT.L + hitW);
    bool right = (x > mRECT.R - hitW);
    if (left != mMouseOverLeft || right != mMouseOverRight)
    {
      mMouseOverLeft = left;
      mMouseOverRight = right;
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    mHover = -1;
    mMouseOverLeft = false;
    mMouseOverRight = false;
    SetDirty(false);
  }

private:
  int mHover = -1;
  int mSelected = 0;
  bool mMouseOverLeft = false;
  bool mMouseOverRight = false;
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
    if (!mCaptureHint.empty())
    {
      DrawHintLine(g, mCaptureHint, mRECT);
      return;
    }
    if (mHintText.empty())
    {
      g.DrawText(IText(12.f, VoLumColors::GOLD_DIM, "Josefin-Sans", EAlign::Far),
                 "Drag right or up to increase    /    Double-click to reset", mRECT);
      return;
    }

    const auto split = mHintText.find('\n');
    if (split == std::string::npos)
      DrawHintLine(g, mHintText, mRECT);
    else
    {
      DrawHintLine(g, mHintText.substr(0, split), mRECT.GetFromTop(12));
      DrawHintLine(g, mHintText.substr(split + 1), mRECT.GetFromBottom(12));
    }
  }

  void SetCaptureHint(const char* name)
  {
    mCaptureHint = name;
    SetDirty(false);
  }

  void SetHintText(const char* hintText)
  {
    mHintText = (hintText && hintText[0]) ? hintText : "";
    SetDirty(false);
  }

private:
  static void DrawHintLine(IGraphics& g, const std::string& line, const IRECT& ink)
  {
    IText text(11.f, VoLumColors::GOLD_DIM, "Josefin-Sans");
    IRECT measured;
    g.MeasureText(text, line.c_str(), measured);
    if (measured.W() > ink.W())
      text.mSize = std::max(9.5f, text.mSize * ink.W() / measured.W());
    g.DrawText(text, FitTextToWidth(g, text, line.c_str(), ink.W()).c_str(), ink);
  }
  std::string mHintText, mCaptureHint;
};