#pragma once

// VoLum cab/speaker row picker (VoLumSpeakerRowControl).
//
// Renders the four speaker-cab buttons (1x12 / 2x12 / 4x10 / 4x12) under the
// hero panel and forwards selection changes to the plugin. Extracted from
// VoLumCoreControls.h on the 1.0 hygiene split.

#include "VoLumCabStep.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomModel.h"
#include "VoLumImportNaming.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

class VoLumSpeakerRowControl : public IControl
{
public:
  using ChangeCallback = std::function<void(int speakerIdx)>;
  using IrMenuCallback = std::function<void(const IRECT& anchor)>;

  VoLumSpeakerRowControl(const IRECT& bounds, ChangeCallback cb = nullptr)
  : IControl(bounds)
  , mCallback(cb)
  {
    mSelected = 3;
  }

  // The plugin sets this to open the anchored Custom IR dropdown (F7).
  void SetIrMenuCallback(IrMenuCallback cb) { mIrMenuCb = std::move(cb); }

  // Reflects whether a custom IR is the active cab (sourced from the DIRECT
  // capture). When active, the baked-cab buttons read as unselected.
  bool IsIrCabActive() const { return mIrCabActive; }
  const std::string& IrName() const { return mIrName; }

  void SetIrCab(bool active, const char* name)
  {
    mIrCabActive = active;
    mIrName = name ? name : "";
    SetDirty(false);
  }

  // Enable/disable the Custom IR cab button. A custom amp needs a DIRECT (raw,
  // cab-less) capture for an IR to convolve; when it has none the button greys
  // out, ignores clicks, and shows `hint` on hover. Factory amps are always
  // enabled (their No-Cab path is the DIRECT signal).
  void SetIrEnabled(bool enabled, const char* hint = "")
  {
    mIrEnabled = enabled;
    mIrDisabledHint = hint ? hint : "";
    SetDirty(false);
  }
  bool IsIrEnabled() const { return mIrEnabled; }

  // Enable/disable the "No Cab" (raw DIRECT) button. In the channel-first model a
  // custom amp's selected channel may not own a DIRECT capture, in which case No
  // Cab has nothing to play and is greyed out / ignores clicks. Factory amps and
  // any channel that owns a DIRECT capture keep it enabled.
  void SetNoCabEnabled(bool enabled, const char* hint = "")
  {
    mNoCabEnabled = enabled;
    mNoCabDisabledHint = hint ? hint : "";
    SetDirty(false);
  }
  bool IsNoCabEnabled() const { return mNoCabEnabled; }

  // Override the three cab-button labels (slots 1-3). Used when a custom amp is
  // active so the row shows that amp's named cabs instead of G12/G65/V30. An
  // empty name marks the slot as having no capture (rendered disabled).
  void SetCabNames(const std::string& a, const std::string& b, const std::string& c)
  {
    mCabNames[0] = a;
    mCabNames[1] = b;
    mCabNames[2] = c;
    SetDirty(false);
  }

  void SetFactoryCabs()
  {
    mCabNames[0] = "G12";
    mCabNames[1] = "G65";
    mCabNames[2] = "V30";
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const std::string labels[] = {"No Cab", mCabNames[0], mCabNames[1], mCabNames[2]};
    const bool compact = (mRECT.W() < 358.f);
    const float noCabW = compact ? 54.f : 64.f;
    const float btnW = compact ? 45.f : 52.f;
    const float irBtnW = compact ? 98.f : 104.f;
    const float btnH = std::min(26.f, std::max(20.f, mRECT.H() - 2.f));
    const float gap = compact ? 4.f : 6.f;
    const float divGap = compact ? 8.f : 12.f;
    const float noCabFont = compact ? 11.5f : 13.f;
    const float cabFont = compact ? 12.5f : 14.f;
    const float irFont = compact ? 10.5f : 12.f;

    // Single row, no section captions: [No Cab] | [cab1] [cab2] [cab3] | [~ Custom IR]
    const float cabsW = 3.f * btnW + 2.f * gap;
    const float totalW = noCabW + divGap + cabsW + divGap + irBtnW;
    float x = mRECT.MW() - totalW / 2.f;
    const float btnY = mRECT.MH() - btnH / 2.f;
    // IV/Josefin bold caps sit visually high in short rects - nudge text area down for optical centering
    const float btnTextNudgeY = compact ? 2.f : 3.f;

    // "No Cab" button (index 0) -- teal/cyan accent when active (was "AMP"). When
    // the selected channel owns no DIRECT capture it greys out like an empty cab.
    {
      IRECT btn(x, btnY, x + noCabW, btnY + btnH);
      if (!mNoCabEnabled)
      {
        g.FillRoundRect(VoLumColors::BTN_OFF_BG, btn, 3.f);
        g.DrawRoundRect(IColor(50, 200, 162, 70), btn, 3.f, nullptr, 1.f);
        g.DrawText(IText(noCabFont, IColor(70, 235, 220, 200), "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                   labels[0].c_str(), IRECT(btn.L, btn.T + btnTextNudgeY, btn.R, btn.B));
      }
      else
      {
        bool isOn = (0 == mSelected) && !mIrCabActive;
        bool isHovered = (0 == mHovered);
        if (isOn)
          g.FillRoundRect(VoLumColors::SEL_GLOW, btn.GetPadded(2.5f), 5.f);
        g.FillRoundRect(ButtonFill(isOn, isHovered, true), btn, 3.f);
        g.DrawRoundRect(ButtonBorder(isOn, isHovered, true), btn, 3.f, nullptr, isHovered ? 1.35f : 1.f);
        IText btnText(noCabFont, ButtonText(isOn, isHovered), "Josefin-Bold", EAlign::Center, EVAlign::Middle);
        g.DrawText(btnText, labels[0].c_str(), IRECT(btn.L, btn.T + btnTextNudgeY, btn.R, btn.B));
      }
      mBtnRects[0] = btn;
      x += noCabW;
    }

    // Divider
    float divX = x + divGap / 2.f;
    g.DrawLine(IColor(60, 200, 162, 78), divX, btnY + 4.f, divX, btnY + btnH - 4.f);
    x += divGap;

    // Cab buttons (indices 1-3) — factory G12/G65/V30, or a custom amp's named
    // cabs. An empty label means the slot has no capture and is disabled.
    for (int i = 1; i < 4; i++)
    {
      IRECT btn(x, btnY, x + btnW, btnY + btnH);
      const bool empty = labels[i].empty();
      bool isOn = (i == mSelected) && !mIrCabActive;
      bool isHovered = (i == mHovered) && !empty;
      if (empty)
      {
        g.FillRoundRect(VoLumColors::BTN_OFF_BG, btn, 3.f);
        g.DrawRoundRect(IColor(50, 200, 162, 70), btn, 3.f, nullptr, 1.f);
        g.DrawText(IText(noCabFont, IColor(70, 235, 220, 200), "Josefin-Bold", EAlign::Center, EVAlign::Middle), "--",
                   IRECT(btn.L, btn.T + btnTextNudgeY, btn.R, btn.B));
      }
      else
      {
        if (isOn)
          g.FillRoundRect(VoLumColors::SEL_GLOW, btn.GetPadded(2.5f), 5.f);
        g.FillRoundRect(isOn ? ButtonFill(true, isHovered, false) : ButtonFill(false, isHovered, false), btn, 3.f);
        g.DrawRoundRect(isOn ? ButtonBorder(true, isHovered, false) : ButtonBorder(false, isHovered, false), btn, 3.f,
                        nullptr, isHovered ? 1.35f : 1.f);
        IColor cabTextCol = ButtonText(isOn, isHovered);
        IText btnTextCab(cabFont, cabTextCol, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
        const IRECT cabLblR(btn.L + 2.f, btn.T + btnTextNudgeY, btn.R - 2.f, btn.B);
        const std::string fitCab = FitTextToWidth(g, btnTextCab, labels[i].c_str(), cabLblR.W());
        g.DrawText(btnTextCab, fitCab.c_str(), cabLblR);
      }
      mBtnRects[i] = btn;
      x += btnW + gap;
    }

    // Divider before the Custom IR cab dropdown
    float divX2 = (x - gap) + divGap / 2.f;
    g.DrawLine(IColor(60, 200, 162, 78), divX2, btnY + 4.f, divX2, btnY + btnH - 4.f);
    x += divGap - gap;

    // Custom IR cab dropdown button (F7) with an impulse-response glyph. When
    // active it is the selected cab and shows the IR name.
    {
      IRECT btn(x, btnY, x + irBtnW, btnY + btnH);
      const bool isHovered = (4 == mHovered) && mIrEnabled;
      const float glyphL = btn.L + (compact ? 6.f : 9.f);
      const float glyphR = glyphL + 12.f;
      if (!mIrEnabled)
      {
        // No DIRECT capture on this custom amp: render disabled like an empty cab
        // slot so the user can see the IR cab is unavailable here.
        g.FillRoundRect(VoLumColors::BTN_OFF_BG, btn, 3.f);
        g.DrawRoundRect(IColor(50, 196, 122, 70), btn, 3.f, nullptr, 1.f);
        const IColor dim(90, 196, 150, 120);
        DrawIrGlyph(g, IRECT(glyphL, btn.T + 5.f, glyphR, btn.B - 5.f), dim);
        g.DrawText(IText(irFont, dim, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "Custom IR",
                   IRECT(glyphR + 2.f, btn.T + btnTextNudgeY, btn.R - 3.f, btn.B));
        mIrBtnRect = btn;
      }
      else
      {
        // Custom IR gets its own copper accent when active, distinct from the teal
        // "No Cab" and the gold stock cabs.
        const IColor fill = mIrCabActive ? VoLumColors::BTN_IR_ON_BG : ButtonFill(false, isHovered, false);
        const IColor border = mIrCabActive ? VoLumColors::BTN_IR_ON_BORDER : ButtonBorder(false, isHovered, false);
        if (mIrCabActive)
          g.FillRoundRect(IColor(70, 196, 122, 80), btn.GetPadded(2.5f), 5.f);
        g.FillRoundRect(fill, btn, 3.f);
        g.DrawRoundRect(border, btn, 3.f, nullptr, isHovered ? 1.35f : 1.f);
        const IColor txt = mIrCabActive ? VoLumColors::BTN_IR_ON_TEXT : ButtonText(false, isHovered);
        DrawIrGlyph(g, IRECT(glyphL, btn.T + 5.f, glyphR, btn.B - 5.f), txt);
        std::string label = mIrCabActive && !mIrName.empty() ? TruncatedIr() : "Custom IR";
        const IText irTxt(
          mIrCabActive ? (compact ? 10.f : 11.f) : irFont, txt, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
        const IRECT irLblR(glyphR + 2.f, btn.T + btnTextNudgeY, btn.R - 3.f, btn.B);
        const std::string fitIr = FitTextToWidth(g, irTxt, label.c_str(), irLblR.W());
        g.DrawText(irTxt, fitIr.c_str(), irLblR);
        mIrBtnRect = btn;
      }
    }
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    int next = HitTestButton(x, y);
    if (next < 0 && mIrBtnRect.Contains(x, y))
      next = 4;
    if (next != mHovered)
    {
      mHovered = next;
      const char* tip = "";
      if (next == 0)
        tip = mNoCabEnabled
                ? "No cab - raw amp, no speaker"
                : (mNoCabDisabledHint.empty() ? "No DIRECT capture on this channel" : mNoCabDisabledHint.c_str());
      else if (next >= 1 && next <= 3)
        tip = mCabNames[next - 1].empty() ? "" : "Cabinet";
      else if (next == 4)
        tip = mIrEnabled ? "Custom IR - use your own impulse response"
                         : (mIrDisabledHint.empty() ? "Custom IR needs a DIRECT capture" : mIrDisabledHint.c_str());
      SetTooltip(tip);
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

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);

    if (mIrBtnRect.Contains(x, y))
    {
      // Disabled (no DIRECT capture on this custom amp): swallow the click.
      if (mIrEnabled && mIrMenuCb)
        mIrMenuCb(mIrBtnRect);
      return;
    }

    for (int i = 0; i < 4; i++)
    {
      if (mBtnRects[i].Contains(x, y) && Selectable(i) && (i != mSelected || mIrCabActive))
      {
        // Choosing a baked cab clears any active custom IR cab.
        mIrCabActive = false;
        mSelected = i;
        if (mCallback)
          mCallback(i);
        SetDirty(false);
        return;
      }
    }
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  // Keyboard equivalent of clicking the next cab button (the S shortcut). Runs the
  // same callback a click runs, for the same reason the channel stepper does: the
  // keyboard's own copy of the cab logic had no custom-amp branch, so S on a custom
  // amp wrote the underlying factory amp's cab and pulled in the factory channel
  // labels while the audio kept playing the custom capture.
  //
  // Slots the mouse cannot click - No Cab with no DIRECT capture on this channel, a
  // cab slot the amp has no capture for - are skipped rather than landed on. Returns
  // false when there is nothing to move to, so the caller can leave the key
  // unhandled instead of reporting a change that did not happen.
  bool StepKeyboard(int direction)
  {
    if (!mCallback)
      return false;

    const bool selectable[volum::kNumCabRowSlots] = {Selectable(0), Selectable(1), Selectable(2), Selectable(3)};
    const int next = volum::NextSelectableCab(mSelected, direction, mIrCabActive, selectable);
    if (next < 0)
      return false;

    mIrCabActive = false;
    mSelected = next;
    mCallback(next);
    SetDirty(false);
    return true;
  }

  int GetSelected() const { return mSelected; }

  void SetSelected(int idx)
  {
    mSelected = idx;
    SetDirty(false);
  }

  // Kept for ABI parity with prior dual-amp UX iteration; the cab row no longer changes color
  // for the support lane (lane is conveyed by knob-label LED dots instead).
  void SetSupportAccent(bool /*support*/) {}

private:
  // Tiny impulse-response icon: a spike that decays to the right over a baseline.
  static void DrawIrGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float base = r.B;
    const float x0 = r.L;
    const float w = r.W();
    g.DrawLine(IColor(col.A / 2, col.R, col.G, col.B), r.L, base, r.R, base, nullptr, 1.f);
    const int n = 5;
    for (int i = 0; i < n; i++)
    {
      const float bx = x0 + (w * i) / (float)n;
      const float h = r.H() * std::pow(0.55f, (float)i);
      g.DrawLine(col, bx, base, bx, base - h, nullptr, i == 0 ? 1.7f : 1.f);
    }
  }

  std::string TruncatedIr() const { return volum::custom::IrChipLabel(mIrName); }

  // No Cab (index 0) is gated by DIRECT availability on the current channel; cab
  // slots 1-3 with an empty label have no capture. Either way the slot cannot be
  // chosen - by mouse or by keyboard.
  bool Selectable(int idx) const
  {
    if (idx == 0)
      return mNoCabEnabled;
    if (idx >= 1 && idx <= 3)
      return !mCabNames[static_cast<size_t>(idx - 1)].empty();
    return false;
  }

  int HitTestButton(float x, float y) const
  {
    for (int i = 0; i < 4; ++i)
      if (mBtnRects[i].Contains(x, y))
        return i;
    return -1;
  }

  // Codified selection language: one brass treatment marks the active cab in the
  // row (No Cab + the three cabs alike). Custom IR keeps its copper BYO identity
  // (handled inline). The ampButton flag is retained for call-site parity only.
  static IColor ButtonFill(bool active, bool hovered, bool /*ampButton*/)
  {
    if (active)
      return VoLumColors::SEL_BG;
    if (hovered)
      return VoLumColors::SEL_BG_SOFT;
    return VoLumColors::BTN_OFF_BG;
  }

  static IColor ButtonBorder(bool active, bool hovered, bool /*ampButton*/)
  {
    if (active)
      return VoLumColors::SEL_BORDER;
    if (hovered)
      return VoLumColors::GOLD_DIM;
    return VoLumColors::BTN_OFF_BORDER;
  }

  static IColor ButtonText(bool active, bool hovered)
  {
    if (active)
      return VoLumColors::SEL_TEXT;
    if (hovered)
      return VoLumColors::TEXT_BRIGHT;
    return VoLumColors::BTN_OFF_TEXT;
  }

  int mSelected = 3;
  int mHovered = -1;
  // Labels for cab slots 1-3 (index 0 is always "No Cab"). Factory default; a
  // custom amp overrides these via SetCabNames.
  std::string mCabNames[3] = {"G12", "G65", "V30"};
  IRECT mBtnRects[4];
  IRECT mIrBtnRect;
  bool mIrCabActive = false;
  std::string mIrName;
  bool mIrEnabled = true;
  std::string mIrDisabledHint;
  bool mNoCabEnabled = true;
  std::string mNoCabDisabledHint;
  ChangeCallback mCallback;
  IrMenuCallback mIrMenuCb;
  volum::ui::SecondPressGate mSecondPress;
};