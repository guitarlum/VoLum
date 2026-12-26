#pragma once

// The left side of a pedal: enamel motif and latching metal footswitch.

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
    const auto artRect = mRECT.GetPadded(-3, -24, -3, -43);
    const int variant = _MotifVariant();
    if (!g.CheckLayer(mArtLayer) || mCachedBypassed != bypassed || mCachedVariant != variant)
    {
      g.StartLayer(this, mRECT);
      _DrawFractalArt(g, artRect, bypassed);
      const float x = Power().MW(), y = Power().MH();
      const auto ink = bypassed ? VoLumColors::CREAM_DIM : VoLumColors::GOLD;
      g.FillCircle(VoLumColors::HERO_BG, x, y + 1, 16);
      g.DrawCircle(ink, x, y, 15, nullptr, bypassed ? 1 : 2);
      g.PathCircle(x, y, 11);
      g.PathFill(IPattern::CreateRadialGradient(
        x - 3, y - 5, 16,
        {{IColor(255, 210, 205, 186), 0.f}, {IColor(255, 100, 92, 80), .58f}, {IColor(255, 34, 31, 33), 1.f}}));
      g.FillCircle(VoLumColors::HERO_BG, x, y, 7);
      g.FillCircle(bypassed ? VoLumColors::FRAME : VoLumColors::AMBER, x, y, 5);
      if (!bypassed)
        g.FillCircle(VoLumColors::GOLD, x, y - 1, 3);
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


  IRECT Power() const { return volum::dial::Stomp(volum::dial::Index(mEffect)).As<IRECT>(); }
  EVoLumEffectFocus mEffect;
  bool mIsFocused = false;
  bool mHovered = false;
  ILayerPtr mArtLayer;
  bool mCachedBypassed = false;
  int mCachedVariant = -1; // PITCH motif sub-mode the cached art layer was drawn for.
  ClickCallback mCallback;
  volum::ui::SecondPressGate mSecondPress;
};
