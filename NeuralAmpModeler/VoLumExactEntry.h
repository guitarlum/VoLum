#pragma once

// VoLum inline exact-value entry + numeric param display.
//
// - VoLumExactEntryControl: small text-entry overlay anchored next to the
//   focused knob; lets the user type an exact value instead of dragging.
// - VoLumParamValueControl: read-only formatted-value label that mirrors the
//   knob position (replaces the IPlug2 default tooltip readout).
//
// Extracted from VoLumCoreControls.h on the 1.0 hygiene split.

#include "VoLumColorHelpers.h"
#include "VoLumNumericEntry.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <functional>
#include <string>

class VoLumExactEntryControl : public IControl
{
public:
  VoLumExactEntryControl(const IRECT& bounds, int paramIdx, const char* label = "")
  : IControl(bounds, paramIdx)
  , mLabel(label ? label : "")
  {
    mIgnoreMouse = false;
    mText = IText(22.f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Center, EVAlign::Middle, 0.f,
                  IColor(245, 14, 16, 22), VoLumColors::TEXT_BRIGHT);
    SetTextEntryLength(12);
  }

  void Draw(IGraphics& g) override
  {
    // Esc inside the number box ends iPlug2's text entry without telling this control,
    // so the panel stayed up with nothing to type into and the next click went to it
    // (to close it) instead of to what was under the pointer. The dismissal marks every
    // control dirty, so this runs on the next frame.
    SyncTextEntryState();
    if (mHide)
      return;

    g.FillRect(IColor(182, 8, 10, 14), mRECT);

    const IRECT panel = GetPanelRect();
    const IRECT frame = panel.GetPadded(10.f);
    const IRECT entry = GetEntryRect();
    const IRECT titleRect(panel.L + 24.f, panel.T + 18.f, panel.R - 24.f, panel.T + 38.f);
    const IRECT rangeRect(panel.L + 24.f, titleRect.B + 8.f, panel.R - 24.f, titleRect.B + 26.f);
    const IRECT hintRect(panel.L + 24.f, entry.B + 10.f, panel.R - 24.f, entry.B + 26.f);

    g.FillRoundRect(IColor(255, 22, 22, 30), panel, 10.f);
    g.DrawRoundRect(VoLumColors::FRAME, panel, 10.f, nullptr, 1.2f);
    g.DrawRoundRect(IColor(90, 200, 180, 100), frame, 8.f, nullptr, 1.f);

    DrawCornerAccent(g, panel.L + 11.f, panel.T + 11.f, 16.f, false, false);
    DrawCornerAccent(g, panel.R - 11.f, panel.T + 11.f, 16.f, true, false);
    DrawCornerAccent(g, panel.L + 11.f, panel.B - 11.f, 16.f, false, true);
    DrawCornerAccent(g, panel.R - 11.f, panel.B - 11.f, 16.f, true, true);

    g.DrawText(IText(14.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
               mLabel.empty() ? "EXACT VALUE" : mLabel.c_str(), titleRect);
    g.DrawText(IText(11.5f, VoLumColors::TEXT_MED, "Josefin-Sans", EAlign::Center, EVAlign::Middle), mRangeText.c_str(),
               rangeRect);

    g.FillRoundRect(IColor(235, 14, 16, 22), entry, 6.f);
    g.DrawRoundRect(IColor(72, 200, 162, 78), entry, 6.f, nullptr, 1.f);
    g.DrawRoundRect(IColor(36, 200, 162, 78), entry.GetPadded(2.f), 5.f, nullptr, 1.f);

    g.DrawText(IText(10.5f, VoLumColors::TEXT_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle),
               "Type a number, press Enter to apply, Esc to cancel", hintRect);
  }

  // Hit-tests at the moment of the click, which can come before the draw that hides a
  // panel whose number box Esc has just ended. Without this the click is routed to the
  // panel and swallowed (IGraphics::OnMouseDown captures the hit control).
  bool IsHit(float x, float y) const override
  {
    const auto* ui = GetUI();
    auto* inEntry = ui ? const_cast<IGraphics*>(ui)->GetControlInTextEntry() : nullptr;
    if (!volum::ExactEntryTakesClicks(mEditing, inEntry == this))
      return false;
    return IControl::IsHit(x, y);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const auto pressed = mSecondPress.Press();
    SyncTextEntryState();
    if (mHide)
      return;

    auto* ui = GetUI();
    if (!ui)
      return;

    if (!GetPanelRect().Contains(x, y))
    {
      Hide(true);
      if (auto* textEntry = ui->GetTextEntryControl())
        textEntry->DismissEdit();
      return;
    }

    if (!mEditing && GetEntryRect().Contains(x, y))
      StartEntry();
  }

  // Bound to the knob being edited, so the stock double-click would reset it.
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnTextEntryCompletion(const char* str, int /*valIdx*/) override
  {
    mCompleted = true;
    mEditing = false;
    Hide(true);

    // Reached because StartEntry opens the box with kNoValIdx, which keeps iPlug2
    // from converting the text itself. Its conversion ends in atof(), so "abc", ""
    // and "-" all arrived as 0 and were applied: a typo moved the knob instead of
    // cancelling. Parse here and leave the parameter alone when the text is not a
    // number. See VoLumNumericEntry.h.
    const auto* pParam = GetParam();
    if (!pParam)
      return;

    // Enum and bool params map names, not numbers ("Off", "Poly"). Only knobs reach
    // this control today, but a list-valued one arriving later should not silently
    // stop accepting its own display text. Matched against the param's own display
    // texts rather than handed to StringToValue, which returns 0 for anything it does
    // not recognise - which would move the parameter to its minimum on a typo, the
    // one behaviour the numeric path below exists to stop.
    if (pParam->Type() == IParam::kTypeEnum || pParam->Type() == IParam::kTypeBool)
    {
      double mapped = 0.0;
      if (pParam->MapDisplayText(str ? str : "", &mapped))
        SetValueFromUserInput(pParam->ToNormalized(mapped), 0);
      return; // no match: cancel, exactly like an unparseable number below
    }

    double typed = 0.0;
    if (!volum::ParseNumericEntry(str ? str : "", typed))
      return;

    SetValueFromUserInput(pParam->ToNormalized(pParam->Constrain(typed)), 0);
  }

  void SetValueFromUserInput(double value, int valIdx) override
  {
    mEditing = false;
    Hide(true);
    IControl::SetValueFromUserInput(value, valIdx);
  }

  void SetLabel(const char* label)
  {
    mLabel = label ? label : "";
    SetDirty(false);
  }

  void ShowForParam(int paramIdx, const char* label = nullptr)
  {
    SetParamIdx(paramIdx);
    SetLabel(label);
    BuildRangeText();
    Hide(false);
    mEditing = false;
    SetDirty(false);
  }

  void StartEntry()
  {
    if (mHide)
      return;

    auto* ui = GetUI();
    if (!ui)
      return;

    WDL_String currentText;
    if (const auto* pParam = GetParam())
      pParam->GetDisplay(currentText, false);

    mEditing = true;
    BuildRangeText();
    // kNoValIdx so completion comes back as raw text (see OnTextEntryCompletion)
    // rather than as a value iPlug2 has already turned into a number - by then an
    // unparseable entry is indistinguishable from a deliberate zero.
    ui->CreateTextEntry(*this, mText, GetEntryRect(), currentText.Get(), kNoValIdx);
    SetDirty(false);
  }

  bool IsEditing() const { return mEditing; }

  // The text control commits before it reports whether it handled Return.
  // If the same key bubbles to the window, don't open another editor. Expire
  // on the next graphics tick too, since a mouse click can also end an edit.
  bool TakeCompletion()
  {
    const bool completed = mCompleted;
    mCompleted = false;
    return completed;
  }
  bool IsDirty() override
  {
    mCompleted = false;
    return IControl::IsDirty();
  }

  void CancelEntry()
  {
    if (auto* ui = GetUI())
    {
      if (ui->GetControlInTextEntry() == this)
        if (auto* textEntry = ui->GetTextEntryControl())
          textEntry->DismissEdit();
    }

    mEditing = false;
    Hide(true);
    SetDirty(false);
  }

  void SyncTextEntryState()
  {
    auto* ui = GetUI();
    if (!ui)
      return;

    if (mEditing && ui->GetControlInTextEntry() != this)
    {
      mEditing = false;
      Hide(true);
      SetDirty(false);
    }
  }

  void Hide(bool hide) override
  {
    IControl::Hide(hide);
    if (hide)
      mEditing = false;
  }

private:
  IRECT GetPanelRect() const { return mRECT.GetCentredInside(340.f, 156.f); }

  IRECT GetEntryRect() const
  {
    const IRECT panel = GetPanelRect();
    return IRECT(panel.L + 28.f, panel.T + 64.f, panel.R - 28.f, panel.T + 106.f);
  }

  void BuildRangeText()
  {
    mRangeText.clear();
    if (const auto* pParam = GetParam())
    {
      WDL_String minText;
      WDL_String maxText;
      pParam->GetDisplay(pParam->GetMin(), false, minText, false);
      pParam->GetDisplay(pParam->GetMax(), false, maxText, false);
      mRangeText = "Range ";
      mRangeText += minText.Get();
      mRangeText += " to ";
      mRangeText += maxText.Get();
      if (const char* label = pParam->GetLabel(); label && label[0])
      {
        mRangeText += " ";
        mRangeText += label;
      }
    }
  }

  std::string mLabel;
  std::string mRangeText;
  bool mEditing = false;
  bool mCompleted = false;
  volum::ui::SecondPressGate mSecondPress;
};

class VoLumParamValueControl : public IControl
{
public:
  VoLumParamValueControl(const IRECT& bounds, int paramIdx, const char* suffix = "")
  : IControl(bounds, paramIdx)
  , mSuffix(suffix)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    WDL_String str;
    const auto* pParam = GetParam();
    if (pParam)
    {
      if (std::strcmp(mSuffix, "%") == 0)
      {
        const double percent = pParam->Value() * 100.0;
        if (std::fabs(percent - std::round(percent)) < 0.005)
          str.SetFormatted(16, "%.0f%%", percent);
        else
          str.SetFormatted(16, "%.1f%%", percent);
      }
      else
      {
        pParam->GetDisplay(str);
        if (mSuffix[0])
        {
          str.Append(" ");
          str.Append(mSuffix);
        }
      }
    }

    IText text(13.5f, VoLumColors::TEXT_BRIGHT, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    g.DrawText(text, str.Get(), mRECT);
  }

  void SetValueFromDelegate(double value, int valIdx) override
  {
    IControl::SetValueFromDelegate(value, valIdx);
    SetDirty(false);
  }

  // Lane belonging is conveyed by the knob pointer dot turning teal, not by tinting the value
  // text. Kept as a no-op for ABI parity with prior dual-amp UX iterations.
  void SetSupportAccent(bool /*support*/) {}

private:
  const char* mSuffix;
};