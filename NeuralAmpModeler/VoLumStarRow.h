#pragma once

// A setting in BUILD's signal line: its name, its value, and a star on a thread between
// less and more. Nothing in the lower half works any other way.
//
// VoLumStarRowControl is still a NAMKnobControl: host gestures, wheel and keyboard steps,
// exact entry, the selection and the reset on double-click are the same code as every
// other knob. Only the look and the drag change: sideways, and always this one setting.

#include "NeuralAmpModelerControls.h"
#include "VoLumKeyboardNav.h"
#include "VoLumLineView.h"

#include <algorithm>
#include <cmath>
#include <cstring>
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

namespace volum::line
{

struct RowLook
{
  const char* name;
  const char* value;
  float star; // 0..1
  float zero; // where the lit part of the thread starts: the middle for -20..+20 dB
  IColor accent;
  bool lit; // its pedal is on
  bool off; // its switch took it out of use
  bool hot;
  bool selected;
};

inline void DrawChevron(IGraphics& g, float x, float y, float dir, const IColor& c)
{
  g.DrawLine(c, x - dir * 1.5f, y - 3.f, x + dir * 1.5f, y, nullptr, 1.3f);
  g.DrawLine(c, x + dir * 1.5f, y, x - dir * 1.5f, y + 3.f, nullptr, 1.3f);
}

inline void DrawStarRow(IGraphics& g, const IRECT& r, const RowLook& look)
{
  DrawVoLumSelection(g, r, look.selected, look.hot, VoLumSelectionStyle::Brass, 2.f, 0.5f);
  const Thread t = ThreadOf({r.L, r.T, r.R, r.B});
  const float alpha = look.off ? 0.35f : (look.lit ? 1.f : 0.75f);

  const IRECT text(r.L + 3.f, t.y - 13.5f, r.R - 3.f, t.y - 2.5f);
  const IText value = VoLumType::Label(
    10.5f, (look.lit || look.hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM).WithOpacity(alpha), EAlign::Far);
  const IColor nameInk = look.hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM.WithOpacity(alpha);
  const auto room = [&](const std::string& v) { return text.W() - MeasureTextWidth(g, value, v.c_str()) - 3.f; };
  // Where both do not fit, the unit goes before a letter of the name does.
  std::string shown = look.value;
  if (const std::size_t unit = shown.find(' ');
      unit != std::string::npos && MeasureTextWidth(g, VoLumType::Label(8.5f, nameInk), look.name) > room(shown))
    shown.erase(unit);
  g.DrawText(value, shown.c_str(), text);
  DrawFitted(g, 10.f, nameInk, look.name, IRECT(text.L, text.T, text.L + room(shown), text.B), 8.5f, EAlign::Near);

  const float x = t.At(look.star);
  const float zero = t.At(look.zero);
  g.DrawLine(VoLumColors::CREAM_DIM.WithOpacity(0.26f * alpha), t.l, t.y, t.r, t.y);
  if (std::fabs(x - zero) > 0.5f)
    g.DrawLine(look.accent.WithOpacity((look.lit ? 0.75f : 0.4f) * alpha), std::min(x, zero), t.y, std::max(x, zero),
               t.y, nullptr, 1.4f);
  DrawSettingStar(g, x, t.y, look.accent, look.lit && !look.off, look.hot || look.selected);
  if (look.hot && !look.off)
  {
    if (x - 9.f > r.L + 2.f)
      DrawChevron(g, x - 9.f, t.y, -1.f, VoLumColors::GOLD);
    if (x + 9.f < r.R - 2.f)
      DrawChevron(g, x + 9.f, t.y, 1.f, VoLumColors::GOLD);
  }
}

} // namespace volum::line

class VoLumStarRowControl : public NAMKnobControl
{
public:
  // `power` is the switch of the pedal this setting belongs to, kNoParameter for the amps.
  VoLumStarRowControl(const IRECT& bounds, int paramIdx, const char* label, const char* suffix, int power,
                      const IVStyle& style, volum::line::LineViewPtr view, bool support = false)
  : NAMKnobControl(bounds, paramIdx, label, style, IBitmap())
  , mView(std::move(view))
  , mSupport(support)
  , mLabel(label)
  , mSuffix(suffix)
  , mPower(power)
  {
    mHideCursorOnDrag = false; // the star moves with the pointer, so keep both in sight
  }

  // No bitmap to rescale.
  void OnRescale() override {}

  bool IsDirty() override
  {
    if (!IsHidden() && !mView->Covered())
      Poll();
    return NAMKnobControl::IsDirty();
  }

  // GRIT, WEAR and BLOOM share one knob.
  void SetRowLabel(const char* label)
  {
    if (mLabel == label)
      return;
    mLabel = label;
    SetKeyboardLabel(label);
    SetDirty(false);
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)dY; // up and down belong to the rows above and below
    if (IsDisabled())
      return;
    // The unrounded position, so fine moves add up.
    mMouseDragValue = volum::line::DragValue(static_cast<float>(mMouseDragValue), dX, Travel(), mod.S || mod.C);
    const IParam* param = GetParam();
    const bool stepped = param && param->GetStepped() && param->GetStep() > 0;
    SetValueFromUserInput(stepped ? param->ConstrainNormalized(mMouseDragValue) : mMouseDragValue);
  }

  // The hand, the wheel and the arrow keys end here. A reset does not, so it glides.
  void SetValueFromUserInput(double value, int valIdx = 0) override
  {
    if (const IParam* param = GetParam())
      value = param->ToNormalized(volum::line::HandValue(GetParamIdx(), param->FromNormalized(value)));
    NAMKnobControl::SetValueFromUserInput(value, valIdx);
    mView->Place(GetParamIdx());
  }

  void Draw(IGraphics& g) override
  {
    const IParam* param = GetParam();
    const bool bipolar = param && param->GetMin() < 0. && param->GetMax() > 0.;
    volum::line::DrawStarRow(
      g, mRECT,
      {mLabel.c_str(), ValueText().c_str(), mShown, bipolar ? static_cast<float>(param->ToNormalized(0.)) : 0.f,
       Accent(), mLit, IsDisabled(), Hot(), IsSelectedForKeyboard()});
  }

protected:
  virtual float Travel() const { return volum::line::kDragTravel; }
  virtual std::string ValueText() const { return VoLumFormatSetting(GetParam(), mSuffix); }

  bool Hot() const { return (mMouseIsOver || mMouseDown) && !IsDisabled(); }
  IColor Accent() const { return mSupport ? VoLumColors::TEAL : VoLumColors::GOLD; }

  volum::line::LineViewPtr mView;
  const bool mSupport;
  float mShown = 0.f; // where the star was last painted

private:
  void Poll()
  {
    const float shown = mView->Shown(GetParamIdx());
    const bool lit = mPower < 0 || GetDelegate()->GetParam(mPower)->Bool();
    if (shown == mShown && lit == mLit)
      return;
    mShown = shown;
    mLit = lit;
    SetDirty(false);
  }

  std::string mLabel;
  const char* mSuffix;
  const int mPower;
  bool mLit = true;
};

// PAN of one amp in Dual Amp: a flag on the stereo line, MAIN from above and SUPPORT from
// below. The whole half is its handle, so two amps in the same spot stay apart.
class VoLumPanFlagControl : public VoLumStarRowControl
{
public:
  VoLumPanFlagControl(const IRECT& bounds, int paramIdx, const IVStyle& style, volum::line::LineViewPtr view,
                      bool support)
  : VoLumStarRowControl(bounds, paramIdx, "PAN", "", kNoParameter, style, std::move(view), support)
  {
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    const AmpStrip strip = LayoutAmpStrip(true, false);
    const Box flag = PanFlag(strip, mShown, mSupport);
    const IRECT r = ToRect(flag);
    const bool hot = Hot();
    const bool selected = IsSelectedForKeyboard();
    const float cx = r.MW();
    const float tip = mSupport ? r.T : r.B;
    const float base = mSupport ? r.B : r.T;
    const float shoulder = mSupport ? r.T + 3.5f : r.B - 3.5f;
    if (hot || selected)
      DrawSoftGlowCircle(g, cx, r.MH(), 18.f, Accent().WithOpacity(0.5f));
    g.PathClear();
    g.PathMoveTo(cx - 8.f, base);
    g.PathLineTo(cx + 8.f, base);
    g.PathLineTo(cx + 8.f, shoulder);
    g.PathLineTo(cx, tip);
    g.PathLineTo(cx - 8.f, shoulder);
    g.PathClose();
    g.PathFill(hot ? VoLumColors::TEXT_BRIGHT : Accent());
    if (selected)
      g.DrawRoundRect(VoLumColors::SEL_BORDER, IRECT(cx - 10.f, r.T, cx + 10.f, r.B), 3.f, nullptr, 1.3f);
    const float mid = (base + shoulder) * 0.5f;
    g.DrawText(VoLumType::Label(9.5f, IColor(255, 26, 18, 8)), mSupport ? "S" : "M",
               IRECT(cx - 8.f, mid - 6.f, cx + 8.f, mid + 7.f));
    const Box value = PanValueBox(flag, strip.pan);
    g.DrawText(VoLumType::Label(10.f, hot || selected ? VoLumColors::TEXT_BRIGHT : Accent().WithOpacity(0.85f),
                                value.L < flag.L ? EAlign::Far : EAlign::Near),
               ValueText().c_str(), ToRect(value).GetVShifted(1.f));
  }

protected:
  float Travel() const override
  {
    const auto strip = volum::line::LayoutAmpStrip(true, false);
    return strip.panR - strip.panL; // one to one with the pointer
  }
  std::string ValueText() const override { return VoLumFormatPan(GetParam()->Value()); }
};

// TIME or RATE while SYNC is on: the star jumps from one note length to the next. Right is
// always the longer note.
class VoLumNoteStarControl : public IControl
{
public:
  VoLumNoteStarControl(const IRECT& bounds, int paramIdx, int power, volum::line::LineViewPtr view)
  : IControl(bounds, paramIdx)
  , mView(std::move(view))
  , mPower(power)
  {
    SetTooltip("Note length, locked to the song tempo. Right is longer.");
  }

  bool IsDirty() override
  {
    if (!IsHidden() && !mView->Covered())
      Poll();
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    const Thread t = ThreadOf({mRECT.L, mRECT.T, mRECT.R, mRECT.B});
    for (int i = 0; i < kDivisionCount; ++i)
    {
      const float x = t.At(static_cast<float>(i) / static_cast<float>(kDivisionCount - 1));
      g.DrawLine(VoLumColors::GOLD_DIM.WithOpacity(0.7f), x, t.y - 2.f, x, t.y + 2.f);
    }
    DrawStarRow(
      g, mRECT, {"NOTE", kDivisionNames[Division()], mShown, 0.f, VoLumColors::GOLD, mLit, false, mMouseIsOver, false});
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    mDrag = volum::line::DivisionToDrag(Division());
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)dY;
    mDrag = volum::line::DragValue(mDrag, dX, volum::line::kDragTravel, mod.S || mod.C);
    Choose(volum::line::DragToDivision(mDrag));
  }

  // Back to the default, like every other row.
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    if (mSecondPress.Take())
      SetValueToDefault();
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    (void)x;
    (void)y;
    (void)mod;
    const int steps = mWheel.OnDelta(d);
    if (steps == 0)
      return;
    const int rank =
      std::clamp(volum::line::DivisionRank(Division()) + (steps > 0 ? 1 : -1), 0, volum::line::kDivisionCount - 1);
    Choose(volum::line::kDivisionByLength[rank]);
  }

private:
  int Division() const { return std::clamp(GetParam()->Int(), 0, volum::line::kDivisionCount - 1); }
  void Choose(int division) { SetValueFromUserInput(GetParam()->ToNormalized(division)); }

  void Poll()
  {
    const float shown = mView->Shown(GetParamIdx());
    const bool lit = GetDelegate()->GetParam(mPower)->Bool();
    if (shown == mShown && lit == mLit)
      return;
    mShown = shown;
    mLit = lit;
    SetDirty(false);
  }

  volum::line::LineViewPtr mView;
  const int mPower;
  float mShown = 0.f;
  bool mLit = false;
  float mDrag = 0.f;
  volum::keyboard::WheelAccumulator mWheel;
  volum::ui::SecondPressGate mSecondPress;
};
