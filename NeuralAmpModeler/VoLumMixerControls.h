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
    // Roughly 150 logical pixels for full travel, even in a 19 px row.
    SetGearing(8.);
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
    const float y = mRECT.B - 1;
    g.DrawLine(VoLumColors::FRAME, mRECT.L, y, mRECT.R, y);
    g.DrawLine(color.WithOpacity(.85f), mRECT.L, y, mRECT.L + float(GetValue()) * mRECT.W(), y);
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
    IText text(11.5f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Far);
    IRECT measured;
    g.MeasureText(text, value.Get(), measured);
    const float width = std::min(52.f, measured.W() + 2);
    if (measured.W() > width)
      text.mSize *= width / measured.W();
    IText name(11.5f, focus ? color : VoLumColors::TEXT_MED, "Josefin-Sans", EAlign::Near);
    const IRECT ink = mRECT.GetPadded(-2, 0, -2, -1);
    g.MeasureText(name, label, measured);
    if (measured.W() > ink.W() - width)
      name.mSize = std::max(9.5f, name.mSize * (ink.W() - width - 1.f) / measured.W());
    g.DrawText(text, value.Get(), ink);
    g.DrawText(name, FitTextToWidth(g, name, label, ink.W() - width).c_str(), ink);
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
  }
  void Draw(IGraphics& g) override
  {
    const int index = std::clamp(GetParam()->Int() - mFirst, 0, int(mLabels.size()) - 1);
    const bool div = GetParamIdx() == kDelayDivision || GetParamIdx() == kTremoloDivision;
    g.FillRoundRect(VoLumColors::HERO_BG, mRECT, 2);
    g.DrawRoundRect(mMouseIsOver ? VoLumColors::GOLD : VoLumColors::FRAME, mRECT, 2);
    const auto col = div ? VoLumColors::TEAL : VoLumColors::AMBER;
    const IText text(12, col, "Josefin-Bold", EAlign::Near);
    const auto ink = mRECT.GetPadded(-4, 0, -13, 0);
    const std::string label = (div ? "Div   " : "") + mLabels[index];
    g.DrawText(text, FitTextToWidth(g, text, label.c_str(), ink.W()).c_str(), ink);
    const float x = mRECT.R - 8, y = mRECT.MH();
    g.DrawLine(col, x - 3, y - 1, x, y + 2);
    g.DrawLine(col, x, y + 2, x + 3, y - 1);
  }
  void OnMouseDown(float, float, const IMouseMod&) override
  {
    ClearVoLumKnobSelection(this);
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
  void OnMouseDblClick(float, float, const IMouseMod&) override {}

private:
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
    g.DrawRoundRect(VoLumColors::FRAME, mRECT, 3);
    DrawVoLumSelection(g, mRECT, on, mMouseIsOver, VoLumSelectionStyle::Brass);
    IText text(11.5f, SelectionInkColor(VoLumSelectionStyle::Brass, on), "Josefin-Bold");
    IRECT measured;
    g.MeasureText(text, mLabel, measured);
    if (measured.W() > mRECT.W() - 4)
      text.mSize *= (mRECT.W() - 4) / measured.W();
    g.DrawText(text, mLabel, mRECT);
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
