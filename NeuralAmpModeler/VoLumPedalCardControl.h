#pragma once

// Mixer strip header: the power switch and the cached pedal motif.

#include "VoLumDialTone.h"
#include "VoLumColorHelpers.h"
#include "VoLumPrePedalCaptures.h"
#include "VoLumSecondPress.h"
#include "VoLumTriptychMotifs.h"
#include "VoLumTriptychState.h"
#include "NeuralAmpModeler.h"

#include <functional>
#include <string>
#include <utility>

using namespace iplug;
using namespace igraphics;

class VoLumPedalCardControl : public IControl
{
public:
  using ClickCallback = std::function<void(VoLumPedalCardControl*, bool isBypassClick)>;

  VoLumPedalCardControl(const IRECT& bounds, EVoLumEffectFocus effect, ClickCallback cb)
  : IControl(bounds)
  , mEffect(effect)
  , mCallback(std::move(cb))
  {
  }


  void Draw(IGraphics& g) override
  {
    const bool bypassed = GetValue() < 0.5;
    if (mHovered)
      g.FillRect(VoLumColors::TEAL.WithOpacity(.08f), mRECT.GetPadded(-2));
    const auto title = mRECT.GetFromTop(27).GetPadded(-6, 0, -31, 0);
    g.DrawText(IText(12.f,
                     mIsFocused ? VoLumColors::GOLD
                     : bypassed ? VoLumColors::TEXT_MED
                                : VoLumColors::CREAM,
                     "Josefin-Bold", EAlign::Near),
               volum::dial::kNames[volum::dial::Index(mEffect)], title);
    const auto led = Power().GetCentredInside(23, 12);
    g.FillRoundRect(bypassed ? VoLumColors::HERO_BG : VoLumColors::AMBER.WithOpacity(.5f), led, 6);
    g.DrawRoundRect(bypassed ? VoLumColors::FRAME : VoLumColors::GOLD, led, 6);
    g.FillCircle(
      bypassed ? VoLumColors::CREAM_DIM : VoLumColors::GOLD, bypassed ? led.L + 6 : led.R - 6, led.MH(), 4.5f);
    const auto artRect = mRECT.GetPadded(-7, -24, -7, -1);
    const int variant = _MotifVariant();
    if (!g.CheckLayer(mArtLayer) || mCachedBypassed != bypassed || mCachedVariant != variant)
    {
      g.StartLayer(this, artRect);
      _DrawFractalArt(g, artRect, bypassed);
      mArtLayer = g.EndLayer();
      mCachedBypassed = bypassed;
      mCachedVariant = variant;
    }
    g.DrawLayer(mArtLayer);
  }
  void OnRescale() override { mArtLayer = nullptr; }
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    const auto ledRect = Power();
    if (ledRect.Contains(x, y))
    {
      if (mCallback)
        mCallback(this, true);
      return;
    }
    auto* plugin = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
    const int captureSlot = (mEffect == EVoLumEffectFocus::PRE_NAM1)   ? 0
                            : (mEffect == EVoLumEffectFocus::PRE_NAM2) ? 1
                                                                       : -1;
    if (plugin && captureSlot >= 0)
    {
      const int captureIdx = plugin->GetParam(captureSlot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int();
      const auto action = volum::DecideCaptureCardClick(mIsFocused, captureIdx > volum::kPreCaptureEmptyIndex);
      // Focus first where both are wanted: the focus callback rebuilds the layout,
      // and that pass hides the capture menu unconditionally. Opening before it
      // would close the menu on the same click.
      if (action == volum::CaptureCardClick::FocusThenOpenPicker && mCallback)
        mCallback(this, false);
      if (action != volum::CaptureCardClick::FocusOnly)
      {
        plugin->_VolumShowPreCaptureMenu(captureSlot, mRECT);
        return;
      }
    }
    if (mCallback)
      mCallback(this, false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    if (!mHovered)
    {
      mHovered = true;
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHovered)
    {
      mHovered = false;
      SetDirty(false);
    }
  }

  void SetFocused(bool focused)
  {
    mIsFocused = focused;
    SetDirty(false);
  }

  void SetActiveState(bool active)
  {
    const double value = active ? 1.0 : 0.0;
    const bool wasBypassed = GetValue() < 0.5;
    const bool willBypass = !active;
    if (GetValue() != value)
      SetValue(value);
    if (wasBypassed != willBypass || mCachedBypassed != willBypass)
      mArtLayer = nullptr;
    SetDirty(false);
  }

  EVoLumEffectFocus GetEffect() const { return mEffect; }

private:
  void _DrawFractalArt(IGraphics& g, const IRECT& r, bool dimmed)
  {
    DrawEffectMotif(g, r, mEffect, dimmed, _MotifVariant());
  }

  // PITCH motif variant: 1 = Octaver, 0 = Transpose (or any other effect).
  int _MotifVariant()
  {
    if (mEffect != EVoLumEffectFocus::PITCH)
      return 0;
    auto* plugin = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
    if (!plugin)
      return 0;
    return (plugin->GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose) ? 0 : 1;
  }


  IRECT Power() const { return mRECT.GetFromTop(27).GetFromRight(34); }
  EVoLumEffectFocus mEffect;
  bool mIsFocused = false;
  bool mHovered = false;
  ILayerPtr mArtLayer;
  bool mCachedBypassed = false;
  int mCachedVariant = -1; // PITCH motif sub-mode the cached art layer was drawn for.
  ClickCallback mCallback;
  volum::ui::SecondPressGate mSecondPress;
};
