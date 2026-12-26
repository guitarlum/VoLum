#pragma once

#include "VoLumDialTone.h"
#include "VoLumListMenu.h"
#include "NeuralAmpModelerControls.h"

// A trim is a knob with a different face, not a second parameter controller.
// Keep NAM's host gestures, wheel accumulation, keyboard steps and exact entry.
class VoLumTrimControl : public NAMKnobControl
{
public:
  VoLumTrimControl(const IRECT& bounds, int param, const char* label, const char* unit, const IVStyle& style)
  : NAMKnobControl(bounds, param, label, style, IBitmap())
  , mLabel(label)
  , mUnit(unit)
  {
    SetGearing(volum::dial::TrimDrag::Gearing(bounds.H()));
    SetTooltip("Drag right or up to increase. Shift/Ctrl fine. Right-click or Enter for an exact value.");
  }
  // iPlug routes right-clicks on bound controls here before OnMouseDown.
  // Let VST3 keep its automation menu; other builds can open the editor directly.
  void CreateContextMenu(IPopupMenu& menu) override
  {
#if defined(VST3_API) || defined(VST3C_API)
    menu.AddItem("Enter exact value");
#else
    (void)menu;
    PromptExactValueEntry();
#endif
  }
  void OnContextSelection(int item) override
  {
    if (item == 0)
      PromptExactValueEntry();
  }
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    mDrag = {};
    if (mod.R)
    {
      PromptExactValueEntry();
      return;
    }
    NAMKnobControl::OnMouseDown(x, y, mod);
  }
  void OnMouseDrag(float x, float y, float dx, float dy, const IMouseMod& mod) override
  {
    if (mod.R)
      return;
    const float delta = mDrag.VerticalDelta(dx, dy);
    if (delta != 0.f)
      NAMKnobControl::OnMouseDrag(x, y, 0.f, delta, mod);
  }
  void OnRescale() override {}
  void OnResize() override
  {
    SetTargetRECT(mRECT);
    mWidgetBounds = mRECT;
    SetDirty(false);
  }
  void Draw(IGraphics& g) override
  {
    const auto* p = GetParam();
    if (!p)
      return;
    const bool focus = IsSelectedForKeyboard();
    const auto color = focus ? VoLumColors::GOLD : VoLumColors::TEAL;
    if (mMouseIsOver || focus)
      g.FillRect(color.WithOpacity(.13f), mRECT);
    if (focus)
      g.DrawRect(color, mRECT);
    const float x = mRECT.MW(), y = mRECT.T + 28;
    const float end = -41 + float(GetValue()) * 82;
    g.DrawArc(VoLumColors::CREAM_DIM.WithOpacity(.4f), x, y, 25, -41, 41, nullptr, 1.5f);
    g.DrawArc(color, x, y, 25, -41, end, nullptr, 1.6f);
    const float a = end * .01745329f;
    g.FillCircle(focus ? color : VoLumColors::CREAM, x + 25 * std::sin(a), y - 25 * std::cos(a), 1.8f);
    WDL_String value;
    p->GetDisplay(value);
    if (std::strcmp(mUnit, "%") == 0)
    {
      const double percent = p->Value() * 100.;
      value.SetFormatted(24, std::abs(percent - std::round(percent)) < .005 ? "%.0f%%" : "%.1f%%", percent);
    }
    else
      value.Append(mUnit);
    const char* label = mLabel;
    if (GetParamIdx() == kDelayAge)
    {
      auto* plugin = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
      const int mode = plugin->GetParam(kDelayMode)->Int();
      label = mode == volum::kVoLumDelayModeDigital ? "Grit" : mode == volum::kVoLumDelayModeAnalog ? "Wear" : "Bloom";
    }
    const auto print = [&](const char* str, IText font, const IRECT& r) {
      IRECT size;
      g.MeasureText(font, str, size);
      if (size.W() > r.W() - 3)
        font.mSize *= (r.W() - 3) / size.W();
      g.DrawText(font, str, r);
    };
    print(value.Get(), IText(12.5f, VoLumColors::CREAM, "Josefin-Bold"), mRECT.GetReducedFromTop(8).GetFromTop(15));
    print(label, IText(11, focus ? color : VoLumColors::TEXT_MED, "Josefin-Sans"), mRECT.GetFromBottom(13));
  }

private:
  volum::dial::TrimDrag mDrag;
  const char* mLabel;
  const char* mUnit;
};

// Anchored choice menus share the same full-canvas dismissal and Escape route
// as the cab, preset and support pickers. The parameter is always the authority.
class VoLumMixerChoiceControl : public IControl
{
public:
  VoLumMixerChoiceControl(const IRECT& bounds, int param, std::vector<std::string> labels, int first = 0)
  : IControl(bounds, param)
  , mLabels(std::move(labels))
  , mFirst(first)
  {
    SetTooltip(bounds.W() >= 100 ? "Click the name for all modes. Arrows step one mode." : "Click to choose");
  }
  void Draw(IGraphics& g) override
  {
    const int index = std::clamp(GetParam()->Int() - mFirst, 0, int(mLabels.size()) - 1);
    const bool div = GetParamIdx() == kDelayDivision || GetParamIdx() == kTremoloDivision;
    const auto col = mMouseIsOver ? VoLumColors::GOLD : div ? VoLumColors::TEAL : VoLumColors::AMBER;
    if (mRECT.W() >= 100)
    {
      for (int dir : {-1, 1})
      {
        const auto key = dir == 1 ? mRECT.GetFromRight(22) : mRECT.GetFromLeft(22);
        const float x = key.MW(), y = key.MH();
        g.DrawLine(col, x - dir * 2, y - 4, x + dir * 2, y, nullptr, 1.6f);
        g.DrawLine(col, x - dir * 2, y + 4, x + dir * 2, y, nullptr, 1.6f);
      }
      g.DrawText(IText(13, col, "Josefin-Bold"), mLabels[index].c_str(), mRECT.GetHPadded(-22));
      return;
    }
    IText text(11.5f, col, "Josefin-Bold");
    IRECT measured;
    g.MeasureText(text, mLabels[index].c_str(), measured);
    if (measured.W() > mRECT.W() - 3)
      text.mSize *= (mRECT.W() - 3) / measured.W();
    g.DrawText(text, mLabels[index].c_str(), mRECT.GetReducedFromBottom(7));
    g.DrawText(IText(10, col, "Josefin-Sans"), div ? "Division" : "v", mRECT.GetFromBottom(13));
  }
  void OnMouseDown(float x, float, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    if (const int delta = volum::dial::ChoiceStep(x - mRECT.L, mRECT.W()))
    {
      const int next = volum::dial::StepChoice(GetParam()->Int(), mFirst, int(mLabels.size()), delta);
      SetValueFromUserInput(GetParam()->ToNormalized(next));
      return;
    }
    auto* menu = GetUI()->GetControlWithTag(kCtrlTagVoLumDialMenu)->As<VoLumListMenuControl>();
    std::vector<VoLumListMenuControl::Row> rows;
    for (int i = 0; i < int(mLabels.size()); ++i)
      rows.push_back({mLabels[i], i + mFirst});
    menu->SetRows(rows, GetParam()->Int());
    menu->SetSelectionStyle(VoLumSelectionStyle::AmberPicker);
    const float top = mRECT.T - 4.f - VoLumListMenuControl::MenuHeight(rows.size());
    menu->SetMenuRect(IRECT(mRECT.L, top, mRECT.L + 124, mRECT.T - 4));
    menu->SetCallback([this](int value) {
      const int param = GetParamIdx();
      GetDelegate()->BeginInformHostOfParamChangeFromUI(param);
      SetValueFromUserInput(GetParam()->ToNormalized(value));
      GetDelegate()->EndInformHostOfParamChangeFromUI(param);
    });
    menu->Hide(false);
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take() && volum::dial::ChoiceStep(x - mRECT.L, mRECT.W()))
      volum::ui::PressAgain(*this, x, y, mod);
  }

private:
  volum::ui::SecondPressGate mSecondPress;
  std::vector<std::string> mLabels;
  int mFirst;
};

class VoLumMixerSwitchControl : public IControl
{
public:
  VoLumMixerSwitchControl(const IRECT& r, int param, const char* label, const char* tip)
  : IControl(r, param)
  , mLabel(label)
  {
    SetTooltip(tip);
  }
  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() > .5;
    const bool amp = mRECT.W() > 90;
    const auto key = mRECT.GetPadded(-1);
    g.DrawRoundRect(VoLumColors::FRAME, key, 3);
    DrawVoLumSelection(g, key, on, mMouseIsOver, VoLumSelectionStyle::Brass);
    if (amp)
      g.FillCircle(on ? VoLumColors::TEAL : VoLumColors::GOLD_DIM, key.L + 12, key.MH(), 3);
    IText text(11.5f, SelectionInkColor(VoLumSelectionStyle::Brass, on), "Josefin-Bold");
    IRECT measured;
    g.MeasureText(text, mLabel, measured);
    if (measured.W() > mRECT.W() - 4)
      text.mSize *= (mRECT.W() - 4) / measured.W();
    g.DrawText(text, mLabel, amp ? key.GetReducedFromLeft(12) : key);
  }
  void OnMouseDown(float, float, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    SetValueFromUserInput(GetValue() > .5 ? 0. : 1.);
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      volum::ui::PressAgain(*this, x, y, mod);
  }

private:
  const char* mLabel;
  volum::ui::SecondPressGate mSecondPress;
};

class VoLumDialActionsControl : public IControl
{
public:
  VoLumDialActionsControl(VoLumAmpListControl* list, std::function<void()> save)
  : IControl(IRECT(10, 4, 704, 42))
  , mList(list)
  , mSave(std::move(save))
  {
  }
  void Draw(IGraphics& g) override
  {
    auto* p = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
    const bool locked = p->_VolumIsPreLocked() && p->_VolumIsPostLocked();
    const std::string prev = mList->PreviousName();
    const auto button = [&](const IRECT& r, const std::string& name, bool on, IColor col) {
      g.DrawRoundRect(VoLumColors::FRAME, r, 3);
      DrawVoLumSelection(g, r, on, mHover == r.L, VoLumSelectionStyle::Brass);
      const IText text(13, col, "Josefin-Bold");
      g.DrawText(text, FitTextToWidth(g, text, name.c_str(), r.W() - 9).c_str(), r);
    };
    button(Keep(), locked ? "FX locked" : "Keep FX", locked, VoLumColors::GOLD);
    button(Compare(), prev.empty() ? "A/B   -" : "A/B   " + prev, false,
           prev.empty() ? VoLumColors::CREAM_DIM : VoLumColors::TEAL);
    button(Save(), "Save as  +", false, VoLumColors::GOLD);
  }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    auto* p = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
    if (Keep().Contains(x, y))
    {
      const bool lock = volum::dial::KeepBoth(p->_VolumIsPreLocked(), p->_VolumIsPostLocked());
      if (p->_VolumIsPreLocked() != lock)
        p->_VolumSetPreLocked(lock);
      if (p->_VolumIsPostLocked() != lock)
        p->_VolumSetPostLocked(lock);
      SetDirty(false);
    }
    else if (Compare().Contains(x, y))
      mList->Select(mList->Previous());
    else if (Save().Contains(x, y))
      mSave();
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take() && Compare().Contains(x, y))
      OnMouseDown(x, y, mod);
  }
  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    const float next = Keep().Contains(x, y)      ? Keep().L
                       : Compare().Contains(x, y) ? Compare().L
                       : Save().Contains(x, y)    ? Save().L
                                                  : 0;
    if (next == mHover)
      return;
    mHover = next;
    SetTooltip(next == Keep().L      ? "Carry PRE and POST across amp changes. Unlock to restore this amp's settings."
               : next == Compare().L ? "Return to the previous amp"
               : next == Save().L    ? "Save as a new User preset"
                                     : "");
    SetDirty(false);
  }
  void OnMouseOut() override
  {
    mHover = 0;
    SetDirty(false);
  }

private:
  static IRECT Keep() { return {105, 10, 197, 36}; }
  static IRECT Compare() { return {205, 10, 319, 36}; }
  static IRECT Save() { return {582, 10, 690, 36}; }
  VoLumAmpListControl* mList;
  std::function<void()> mSave;
  float mHover = 0;
  volum::ui::SecondPressGate mSecondPress;
};

class VoLumBuildInputControl : public NAMMeterControl
{
public:
  using NAMMeterControl::NAMMeterControl;
  void OnResize() override { SetTargetRECT(mRECT); }
  void Draw(IGraphics& g) override
  {
    g.DrawText(IText(11, VoLumColors::GOLD, "Josefin-Bold"), "IN", mRECT.GetFromLeft(24));
    for (int i = 0; i < 21; ++i)
    {
      const float x = mRECT.L + 26.f + i * 5.f;
      g.FillRect(
        GetValue() * 21 > i ? VoLumColors::TEAL : VoLumColors::FRAME, IRECT(x, mRECT.MH() - 4, x + 3, mRECT.MH() + 4));
    }
  }
};
