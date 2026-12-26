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
#include "VoLumReceiver.h"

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
    for (int i = 0; i < 4; ++i)
    {
      mBtnRects[i] = volum::triptych_layout::Speaker(i).As<IRECT>();
      volum::dial::Keytop(g, mBtnRects[i], labels[i].empty() ? "--" : labels[i].c_str(),
                          i == mSelected && !mIrCabActive, mHovered == i, Selectable(i));
    }
    mIrBtnRect = volum::triptych_layout::Speaker(4).As<IRECT>();
    const std::string label = mIrCabActive && !mIrName.empty() ? TruncatedIr() : "Custom IR";
    volum::dial::Keytop(g, mIrBtnRect, label.c_str(), mIrCabActive, mHovered == 4, mIrEnabled, true);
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
        tip = mIrEnabled ? (mIrCabActive ? mIrName.c_str() : "Custom IR - use your own impulse response")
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