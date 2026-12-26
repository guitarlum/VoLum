#pragma once

// The controls inside the open section of BUILD's signal line.
//
// VoLumLensKnob is still a NAMKnobControl: host gestures, wheel and keyboard steps,
// exact entry, the selection and the reset on double-click are the same code as every
// other knob. Only the look and the drag change: a brass rail, a value label beside a
// dot, or a chip on the stereo line. All of them move one to one with the pointer.

#include "NeuralAmpModelerControls.h"
#include "VoLumBuildGlyphs.h"
#include "VoLumColorHelpers.h"
#include "VoLumKeyboardNav.h"
#include "VoLumSecondPress.h"
#include "VoLumSignalLineLayout.h"
#include "VoLumSignalPictures.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// A setting as text: "35%", "320 ms", "5.0". Percent hides a zero decimal.
inline std::string VoLumFormatSetting(const IParam* param, const char* suffix)
{
  WDL_String str;
  if (!param)
    return {};
  if (std::strcmp(suffix, "%") == 0)
  {
    const double percent = param->Value() * 100.0;
    if (std::fabs(percent - std::round(percent)) < 0.005)
      str.SetFormatted(16, "%.0f%%", percent);
    else
      str.SetFormatted(16, "%.1f%%", percent);
    return str.Get();
  }
  param->GetDisplay(str);
  if (suffix[0])
  {
    str.Append(" ");
    str.Append(suffix);
  }
  return str.Get();
}

// -1..1 as a mixer shows it: L100, C, R40.
inline std::string VoLumFormatPan(double pan)
{
  const int amount = static_cast<int>(std::lround(std::fabs(pan) * 100.0));
  if (amount == 0)
    return "C";
  return (pan < 0.0 ? "L" : "R") + std::to_string(amount);
}

class VoLumLensKnob : public NAMKnobControl
{
public:
  enum class Kind
  {
    Rail,
    Row,
    Pan
  };

  VoLumLensKnob(const IRECT& bounds, int paramIdx, const char* label, const char* suffix, Kind kind,
                const IVStyle& style, bool support = false)
  : NAMKnobControl(bounds, paramIdx, label, style, IBitmap())
  , mLabel(label)
  , mSuffix(suffix)
  , mKind(kind)
  , mSupport(support)
  , mHitRect(bounds)
  {
    mHideCursorOnDrag = false; // the thumb follows the pointer, so keep both in sight
  }

  // No bitmap to rescale.
  void OnRescale() override {}

  // Moves the control without touching its value or selection. `hit` is the part that
  // reacts to the mouse, `draw` may be larger (a pan chip shows its value beside it).
  void Place(const IRECT& draw, const IRECT& hit)
  {
    if (draw == mRECT && hit == mHitRect)
      return;
    const bool over = mMouseIsOver;
    mHitRect = hit;
    SetTargetAndDrawRECTs(draw);
    mMouseIsOver = over;
  }

  bool IsHit(float x, float y) const override { return mHitRect.Contains(x, y); }

  // GRIT, WEAR and BLOOM share one knob.
  void SetLensLabel(const char* label)
  {
    if (mLabel == label)
      return;
    mLabel = label;
    SetKeyboardLabel(label);
    SetDirty(false);
  }
  const char* GetLensLabel() const { return mLabel.c_str(); }
  std::string ValueText() const
  {
    if (mKind == Kind::Pan)
      return VoLumFormatPan(GetParam()->Value());
    return VoLumFormatSetting(GetParam(), mSuffix);
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    if (IsDisabled())
      return;
    // A label sits beside a dot that may move either way, so it accepts both axes.
    const float delta = mKind == Kind::Pan ? dX : (mKind == Kind::Rail ? -dY : dX - dY);
    DragBy(mMouseDragValue, delta, Travel(), mod.S || mod.C);
  }

  // One step of a drag. `value` is the caller's unrounded position, so fine moves add up.
  void DragBy(double& value, float delta, float travel, bool fine)
  {
    value = volum::line::DragValue(static_cast<float>(value), delta, travel, fine);
    const IParam* param = GetParam();
    const bool stepped = param && param->GetStepped() && param->GetStep() > 0;
    SetValueFromUserInput(stepped ? param->ConstrainNormalized(value) : value);
  }

  void Draw(IGraphics& g) override
  {
    switch (mKind)
    {
      case Kind::Rail: DrawRail(g); break;
      case Kind::Row: DrawRow(g); break;
      case Kind::Pan: DrawPan(g); break;
    }
  }

private:
  bool Hot() const { return (mMouseIsOver || mMouseDown) && !IsDisabled(); }
  IColor Accent() const { return mSupport ? VoLumColors::TEAL : VoLumColors::GOLD; }

  float Travel() const
  {
    switch (mKind)
    {
      case Kind::Rail: return mRECT.H() - volum::line::kRailAbove - volum::line::kRailBelow;
      case Kind::Row: return 160.f;
      case Kind::Pan: return mPanTravel;
    }
    return 100.f;
  }

  void DrawRail(IGraphics& g)
  {
    const bool off = IsDisabled();
    const float x = mRECT.MW();
    const float top = mRECT.T + volum::line::kRailAbove;
    const float bottom = mRECT.B - volum::line::kRailBelow;
    const float h = bottom - top;
    const float v = static_cast<float>(GetValue());
    const float y = bottom - v * h;
    const IParam* param = GetParam();
    const float zero =
      param && param->GetMin() < 0. && param->GetMax() > 0. ? static_cast<float>(param->ToNormalized(0.)) : 0.f;
    const float yZero = bottom - zero * h;

    g.FillRoundRect(IColor(255, 40, 40, 48), IRECT(x - 1.5f, top, x + 1.5f, bottom), 1.5f);
    const IColor fill = mSupport ? VoLumColors::TEAL_DIM : volum::line::ink::kBrass;
    g.FillRect(fill.WithOpacity(off ? 0.4f : 1.f), IRECT(x - 1.5f, std::min(y, yZero), x + 1.5f, std::max(y, yZero)));
    for (int i = 0; i <= 4; ++i)
    {
      const float ty = top + h * static_cast<float>(i) / 4.f;
      g.DrawLine(volum::line::ink::kBrass.WithOpacity(0.4f), x - 8.f, ty, x - 5.f, ty);
    }

    const bool hot = Hot();
    if (hot || IsSelectedForKeyboard())
      DrawSoftGlowCircle(g, x, y, 18.f, Accent().WithOpacity(0.45f));
    const IColor cap = off ? VoLumColors::CREAM_DIM.WithOpacity(0.8f) : (hot ? VoLumColors::TEXT_BRIGHT : Accent());
    g.FillRoundRect(cap, IRECT(x - 9.f, y - 4.f, x + 9.f, y + 4.f), 2.f);
    g.DrawLine(IColor(255, 43, 32, 16), x - 6.f, y, x + 6.f, y, nullptr, 1.2f);
    if (IsSelectedForKeyboard())
      g.DrawRoundRect(VoLumColors::SEL_BORDER, IRECT(x - 12.f, y - 7.f, x + 12.f, y + 7.f), 3.f, nullptr, 1.3f);

    // Value and name read as one block below the bar.
    g.DrawText(VoLumType::Label(12.f, off ? VoLumColors::CREAM_DIM : VoLumColors::TEXT_BRIGHT), ValueText().c_str(),
               IRECT(mRECT.L - 4.f, bottom + 7.f, mRECT.R + 4.f, bottom + 21.f));
    g.DrawText(VoLumType::Label(11.f, hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM), mLabel.c_str(),
               IRECT(mRECT.L - 4.f, bottom + 20.f, mRECT.R + 4.f, bottom + 34.f));
  }

  void DrawRow(IGraphics& g)
  {
    g.FillRect(volum::line::ink::kPlate, mRECT);
    DrawVoLumSelection(g, mRECT, IsSelectedForKeyboard(), Hot(), VoLumSelectionStyle::Brass, 2.f, 0.5f);
    const IRECT ink = mRECT.GetPadded(-5.f, 0.f, -5.f, 0.f).GetVShifted(1.f);
    const std::string text = ValueText();
    const IText value =
      VoLumType::Label(12.f, IsDisabled() ? VoLumColors::CREAM_DIM : VoLumColors::TEXT_BRIGHT, EAlign::Far);
    // The row is made for the longest value. Should one still be longer, the name gives way.
    const IText name = VoLumType::Label(11.f, Hot() ? VoLumColors::CREAM : VoLumColors::CREAM_DIM, EAlign::Near);
    const float room = ink.W() - MeasureTextWidth(g, value, text.c_str()) - 5.f;
    g.DrawText(name, FitTextToWidth(g, name, mLabel.c_str(), room).c_str(), ink);
    g.DrawText(value, text.c_str(), ink);
  }

  void DrawPan(IGraphics& g)
  {
    const IRECT& r = mHitRect;
    const bool hot = Hot();
    const bool selected = IsSelectedForKeyboard();
    const float cx = r.MW();
    // A small flag that points at the stereo line: MAIN from above, SUPPORT from below.
    const float tip = mSupport ? r.T : r.B;
    const float base = mSupport ? r.B : r.T;
    const float shoulder = mSupport ? r.T + 4.f : r.B - 4.f;
    if (hot || selected)
      DrawSoftGlowCircle(g, cx, r.MH(), 18.f, Accent().WithOpacity(0.5f));
    g.PathClear();
    g.PathMoveTo(cx - 9.f, base);
    g.PathLineTo(cx + 9.f, base);
    g.PathLineTo(cx + 9.f, shoulder);
    g.PathLineTo(cx, tip);
    g.PathLineTo(cx - 9.f, shoulder);
    g.PathClose();
    g.PathFill(hot ? VoLumColors::TEXT_BRIGHT : Accent());
    if (selected)
      g.DrawRoundRect(VoLumColors::SEL_BORDER, IRECT(cx - 11.f, r.T, cx + 11.f, r.B), 3.f, nullptr, 1.3f);
    const float mid = (base + shoulder) * 0.5f;
    g.DrawText(VoLumType::Label(10.f, IColor(255, 26, 18, 8)), mSupport ? "S" : "M",
               IRECT(cx - 9.f, mid - 6.f, cx + 9.f, mid + 7.f));
    if (!hot && !selected)
      return;
    using volum::line::Box;
    const Box value = volum::line::PanValueBox(Box{r.L, r.T, r.R, r.B}, Box{mRECT.L, mRECT.T, mRECT.R, mRECT.B});
    g.DrawText(VoLumType::Label(11.f, VoLumColors::TEXT_BRIGHT, value.L < r.L ? EAlign::Far : EAlign::Near),
               ValueText().c_str(), IRECT(value.L, value.T, value.R, value.B).GetVShifted(1.f));
  }

public:
  void SetPanTravel(float travel) { mPanTravel = travel; }

private:
  std::string mLabel;
  const char* mSuffix;
  Kind mKind;
  bool mSupport;
  IRECT mHitRect;
  float mPanTravel = 300.f;
};

// VoLum's slide switch with its name beside it, bound to an on/off parameter.
class VoLumLensSwitchControl : public IControl
{
public:
  VoLumLensSwitchControl(const IRECT& bounds, int paramIdx, const char* label, const IRECT& pill)
  : IControl(bounds, paramIdx)
  , mLabel(label)
  , mPill(pill)
  {
  }

  // Runs before a switch flips; returning true means the press was used up. An empty NAM
  // slot opens its list instead of switching on nothing.
  void SetIntercept(std::function<bool()> intercept) { mIntercept = std::move(intercept); }

  void Place(const IRECT& bounds, const IRECT& pill)
  {
    if (bounds == mRECT)
      return;
    mPill = pill;
    SetTargetAndDrawRECTs(bounds);
  }

  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() > 0.5;
    volum::line::DrawPowerPill(g, mPill, on, mMouseIsOver);
    if (!mLabel[0])
      return;
    const IColor ink = mMouseIsOver ? VoLumColors::TEXT_BRIGHT : (on ? VoLumColors::CREAM : VoLumColors::CREAM_DIM);
    g.DrawText(VoLumType::Label(11.5f, ink, EAlign::Near), mLabel,
               IRECT(mPill.R + 6.f, mRECT.T, mRECT.R, mRECT.B).GetVShifted(1.f));
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    const auto pressed = mSecondPress.Press();
    if (mIntercept && mIntercept())
      return;
    SetValueFromUserInput(GetValue() > 0.5 ? 0.0 : 1.0);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      volum::ui::PressAgain(*this, x, y, mod);
  }

private:
  const char* mLabel;
  IRECT mPill;
  std::function<bool()> mIntercept;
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

  void Place(const IRECT& bounds)
  {
    if (bounds != mRECT)
      SetTargetAndDrawRECTs(bounds);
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

// The tempo division beside the TIME / RATE dot: "< DIVISION 1/8 >". Right is always the
// longer note, the same way the dot drags. Reuses the stepper's data and callback.
class VoLumDivisionRowControl : public VoLumChannelStepControl
{
public:
  VoLumDivisionRowControl(const IRECT& bounds, ChangeCallback cb)
  : VoLumChannelStepControl(bounds, std::move(cb))
  {
    SetTooltip("Note length, locked to the song tempo. Right is longer.");
  }

  void Place(const IRECT& bounds)
  {
    if (bounds != mRECT)
      SetTargetAndDrawRECTs(bounds);
  }

  void Draw(IGraphics& g) override
  {
    g.FillRect(volum::line::ink::kPlate, mRECT);
    DrawVoLumSelection(g, mRECT, false, mHoverSide != 0, VoLumSelectionStyle::Brass, 2.f, 0.5f);
    const auto arrow = [&](float x, float dir, bool hot) {
      const float y = mRECT.MH();
      const IColor c = hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD_DIM;
      g.DrawLine(c, x - dir * 2.f, y - 4.f, x + dir * 2.f, y, nullptr, 1.5f);
      g.DrawLine(c, x + dir * 2.f, y, x - dir * 2.f, y + 4.f, nullptr, 1.5f);
    };
    arrow(mRECT.L + 7.f, -1.f, mHoverSide < 0);
    arrow(mRECT.R - 7.f, 1.f, mHoverSide > 0);
    const IRECT ink = mRECT.GetPadded(-14.f, 0.f, -14.f, 0.f).GetVShifted(1.f);
    g.DrawText(VoLumType::Label(11.f, VoLumColors::CREAM_DIM, EAlign::Near), "DIVISION", ink);
    g.DrawText(VoLumType::Label(12.f, VoLumColors::TEXT_BRIGHT, EAlign::Far), Label(GetSelected()).c_str(), ink);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)y;
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    StepLength(x < mRECT.MW() ? -1 : 1);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    (void)x;
    (void)y;
    (void)mod;
    const int steps = mWheel.OnDelta(d);
    if (steps != 0)
      StepLength(steps > 0 ? 1 : -1);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)y;
    (void)mod;
    const int side = x < mRECT.MW() ? -1 : 1;
    if (side == mHoverSide)
      return;
    mHoverSide = side;
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHoverSide = 0;
    SetDirty(false);
  }

private:
  void StepLength(int direction)
  {
    if (GetNumChannels() != volum::line::kDivisionCount)
      return;
    const int rank =
      std::clamp(volum::line::DivisionRank(GetSelected()) + direction, 0, volum::line::kDivisionCount - 1);
    const int next = volum::line::kDivisionByLength[rank];
    if (next != GetSelected())
      StepKeyboard(next - GetSelected());
  }

  int mHoverSide = 0;
  volum::keyboard::WheelAccumulator mWheel;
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
