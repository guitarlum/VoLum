#pragma once

// The buttons of BUILD's signal line: switches, words to choose from, the amp's channels
// and SUPPORT's polarity. Everything with more than two positions is a star row
// (VoLumStarRow.h).

#include "VoLumColorHelpers.h"
#include "VoLumKeyboardNav.h"
#include "VoLumLineView.h"
#include "VoLumSecondPress.h"
#include "VoLumSignalLineLayout.h"
#include "VoLumSignalPictures.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

// A small light with its name, bound to an on/off parameter: GATE, EQ, SYNC, PING-PONG.
class VoLumLightSwitchControl : public IControl
{
public:
  VoLumLightSwitchControl(const IRECT& bounds, int paramIdx, const char* label)
  : IControl(bounds, paramIdx)
  , mLabel(label)
  {
  }

  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() > 0.5;
    const float cx = mRECT.L + kLampX;
    const float cy = mRECT.MH();
    if (mMouseIsOver)
      g.FillRoundRect(VoLumColors::SEL_BG_SOFT, mRECT, 2.f);
    if (on)
      DrawSoftGlowCircle(g, cx, cy, 9.f, VoLumColors::AMBER.WithOpacity(0.55f));
    g.FillCircle(on ? VoLumColors::AMBER : IColor(255, 30, 30, 38), cx, cy, 3.1f);
    g.DrawCircle(on ? VoLumColors::GOLD : VoLumColors::CREAM_DIM.WithOpacity(mMouseIsOver ? 1.f : 0.6f), cx, cy, 3.6f);
    const IColor ink = mMouseIsOver ? VoLumColors::TEXT_BRIGHT : (on ? VoLumColors::CREAM : VoLumColors::CREAM_DIM);
    volum::line::DrawFitted(g, kFont, ink, mLabel,
                            IRECT(mRECT.L + volum::line::kSwitchLabelX, mRECT.T + 1.f, mRECT.R, mRECT.B + 1.f), 8.f,
                            EAlign::Near);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    const auto pressed = mSecondPress.Press();
    SetValueFromUserInput(GetValue() > 0.5 ? 0.0 : 1.0);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      volum::ui::PressAgain(*this, x, y, mod);
  }

private:
  static constexpr float kFont = 9.5f;
  static constexpr float kLampX = 4.8f;
  const char* mLabel;
  volum::ui::SecondPressGate mSecondPress;
};

// Every choice of a mode, spelled out: one click on the word is the mode. Two lines when
// the words need them.
class VoLumWordPickerControl : public IControl
{
public:
  VoLumWordPickerControl(const IRECT& bounds, int paramIdx, std::vector<const char*> words, bool twoLines, int power,
                         volum::line::LineViewPtr view)
  : IControl(bounds, paramIdx)
  , mWords(std::move(words))
  , mCells(volum::line::WordCells({bounds.L, bounds.T, bounds.R, bounds.B}, mWords, twoLines))
  , mPower(power)
  , mView(std::move(view))
  {
  }

  // Offers only some values of an enum whose order is fixed by saved presets: word i
  // stands for `values[i]` of 0..`last`.
  void SetValueMap(std::vector<int> values, int last)
  {
    mValues = std::move(values);
    mLast = last;
  }

  bool IsDirty() override
  {
    if (!IsHidden() && !mView->Covered())
      if (const bool lit = GetDelegate()->GetParam(mPower)->Bool(); lit != mLit)
      {
        mLit = lit;
        SetDirty(false);
      }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    const int selected = SelectedWord();
    if (mFont <= 0.f)
      FitFont(g);
    for (int i = 0; i < static_cast<int>(mCells.size()); ++i)
    {
      const auto& cell = mCells[static_cast<std::size_t>(i)];
      const IRECT r = volum::line::ToRect(cell);
      const bool on = i == selected;
      // A mode of a bypassed pedal is still chosen, just not playing.
      IBlend dim(EBlend::Default, mLit ? 1.f : 0.55f);
      if (on && !mLit)
        g.FillRoundRect(VoLumColors::AMBER, r.GetPadded(-1.f), 2.5f, &dim);
      else
        DrawVoLumSelection(g, r, on, i == mHovered, VoLumSelectionStyle::AmberPicker, 2.5f, 1.f);
      const IColor ink = on ? SelectionInkColor(VoLumSelectionStyle::AmberPicker, true)
                            : (i == mHovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM);
      g.DrawText(VoLumType::Label(mFont, ink), mWords[static_cast<std::size_t>(i)], r.GetVShifted(1.f));
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    const int word = WordAt(x, y);
    if (word >= 0)
      SetValueFromUserInput(static_cast<double>(ValueOf(word)) / static_cast<double>(Last()));
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      volum::ui::PressAgain(*this, x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const int word = WordAt(x, y);
    if (word == mHovered)
      return;
    mHovered = word;
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    if (mHovered < 0)
      return;
    mHovered = -1;
    SetDirty(false);
  }

private:
  // One size for all words of a picker, as large as the longest allows.
  void FitFont(IGraphics& g)
  {
    mFont = 9.5f;
    for (std::size_t i = 0; i < mCells.size(); ++i)
      while (mFont > 8.f
             && MeasureTextWidth(g, VoLumType::Label(mFont, VoLumColors::CREAM), mWords[i]) > mCells[i].W() - 3.f)
        mFont -= 0.25f;
  }

  int Last() const { return mValues.empty() ? static_cast<int>(mWords.size()) - 1 : mLast; }
  int ValueOf(int word) const { return mValues.empty() ? word : mValues[static_cast<std::size_t>(word)]; }

  // The nearest offered value, so a preset with a retired one still shows where it plays.
  int SelectedWord() const
  {
    const int current = static_cast<int>(std::lround(GetValue() * Last()));
    int best = 0;
    int distance = std::numeric_limits<int>::max();
    for (int i = 0; i < static_cast<int>(mWords.size()); ++i)
      if (const int d = std::abs(ValueOf(i) - current); d < distance)
      {
        distance = d;
        best = i;
      }
    return best;
  }

  int WordAt(float x, float y) const
  {
    for (std::size_t i = 0; i < mCells.size(); ++i)
      if (mCells[i].Contains(x, y))
        return static_cast<int>(i);
    return -1;
  }

  std::vector<const char*> mWords;
  std::vector<volum::line::Box> mCells;
  std::vector<int> mValues;
  int mLast = 0;
  const int mPower;
  volum::line::LineViewPtr mView;
  bool mLit = true;
  int mHovered = -1;
  float mFont = 0.f;
  volum::ui::SecondPressGate mSecondPress;
};

// The amp's channels as numbered buttons. Same data, callback and keyboard steps as the
// stepper it derives from; only the look and the hit areas differ. An amp with more
// channels than fit falls back to the stepper's arrows.
class VoLumChannelButtonsControl : public VoLumChannelStepControl
{
public:
  VoLumChannelButtonsControl(const IRECT& bounds, ChangeCallback cb, bool support)
  : VoLumChannelStepControl(bounds, std::move(cb))
  , mSupport(support)
  {
  }

  void Draw(IGraphics& g) override
  {
    if (!Fits())
    {
      VoLumChannelStepControl::Draw(g);
      return;
    }
    const IColor lane = mSupport ? VoLumColors::TEAL : VoLumColors::GOLD;
    g.DrawText(VoLumType::Label(11.f, VoLumColors::CREAM_DIM, EAlign::Near), "CH",
               IRECT(mRECT.L, mRECT.T, mRECT.L + kCaption, mRECT.B).GetVShifted(1.f));
    if (GetNumChannels() == 0)
    {
      g.DrawText(VoLumType::Label(12.f, VoLumColors::CREAM_DIM, EAlign::Near), "---",
                 IRECT(mRECT.L + kCaption, mRECT.T, mRECT.R, mRECT.B));
      return;
    }
    for (int i = 0; i < GetNumChannels(); ++i)
    {
      const IRECT r = Button(i);
      const bool on = i == GetSelected();
      const bool hot = i == mHovered;
      g.FillRoundRect(VoLumColors::BTN_OFF_BG, r, 3.f);
      if (!on)
        g.DrawRoundRect(hot ? VoLumColors::GOLD_DIM : VoLumColors::BTN_OFF_BORDER, r, 3.f);
      DrawVoLumSelection(g, r, on, hot, VoLumSelectionStyle::Brass, 3.f, 0.f);
      const IColor ink = on ? (mSupport ? lane : VoLumColors::SEL_TEXT) : VoLumColors::BTN_OFF_TEXT;
      g.DrawText(VoLumType::Label(12.5f, ink), Label(i).c_str(), r.GetVShifted(1.f));
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!Fits())
    {
      VoLumChannelStepControl::OnMouseDown(x, y, mod);
      return;
    }
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    const int hit = ButtonAt(x, y);
    if (hit >= 0 && hit != GetSelected())
      StepKeyboard(hit - GetSelected());
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!Fits())
      VoLumChannelStepControl::OnMouseDblClick(x, y, mod);
    else if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    if (!Fits())
      VoLumChannelStepControl::OnMouseOver(x, y, mod);
    const int hit = ButtonAt(x, y);
    if (hit == mHovered)
      return;
    mHovered = hit;
    SetTooltip(hit >= 0 ? "Channel" : "");
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHovered = -1;
    VoLumChannelStepControl::OnMouseOut();
  }

private:
  static constexpr float kCaption = 20.f;

  float Step() const { return volum::line::ChannelButtonStep(mRECT.W() - kCaption, GetNumChannels()); }
  bool Fits() const { return GetNumChannels() == 0 || Step() >= 15.f; }
  IRECT Button(int i) const
  {
    const float step = Step();
    const float l = mRECT.L + kCaption + step * static_cast<float>(i);
    return IRECT(l, mRECT.T, l + step - 2.f, mRECT.B);
  }
  int ButtonAt(float x, float y) const
  {
    for (int i = 0; i < GetNumChannels(); ++i)
      if (Button(i).GetPadded(1.f).Contains(x, y))
        return i;
    return -1;
  }

  bool mSupport;
  int mHovered = -1;
  volum::ui::SecondPressGate mSecondPress;
};

// Phase flip of the SUPPORT lane. On by default: two captured amps usually need it.
class VoLumSupportPolarityControl : public IControl
{
public:
  using IsActiveCallback = std::function<bool()>;
  using ToggleCallback = std::function<void()>;

  VoLumSupportPolarityControl(const IRECT& bounds, IsActiveCallback isActiveCb, ToggleCallback toggleCb)
  : IControl(bounds)
  , mIsActiveCallback(std::move(isActiveCb))
  , mToggleCallback(std::move(toggleCb))
  {
    SetTooltip("Flip polarity");
  }

  void Draw(IGraphics& g) override
  {
    const bool active = mIsActiveCallback ? mIsActiveCallback() : false;
    const IColor glyph = active ? (mMouseIsOver ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL)
                                : (mMouseIsOver ? VoLumColors::CREAM : VoLumColors::CREAM_DIM.WithOpacity(0.7f));
    g.DrawRoundRect(VoLumColors::TEAL.WithOpacity(active ? 0.9f : 0.3f), mRECT, 3.f, nullptr, 1.2f);
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();
    g.DrawCircle(glyph, cx, cy, 5.6f, nullptr, active ? 1.9f : 1.4f);
    g.DrawLine(glyph, cx - 7.f, cy + 7.f, cx + 7.f, cy - 7.f, nullptr, active ? 1.9f : 1.4f);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    const auto pressed = mSecondPress.Press();
    if (mToggleCallback)
      mToggleCallback();
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

private:
  IsActiveCallback mIsActiveCallback;
  ToggleCallback mToggleCallback;
  volum::ui::SecondPressGate mSecondPress;
};
