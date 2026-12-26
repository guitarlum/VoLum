#pragma once

#include "VoLumColorHelpers.h"
#include "VoLumFractalArt.h"
#include "VoLumTunerDSP.h"
#include "VoLumMetronomeDSP.h"
#include "VoLumHero.h"
#include "VoLumTunerMetronomeOverlay.h"
#include "VoLumAmpList.h"
#include "VoLumSpeakerRow.h"
#include "VoLumKeyboardNav.h"
#include "VoLumExactEntry.h"
#include "VoLumSettingsOverlay.h"
#include "VoLumSettingsTabs.h"
#include "VoLumMidiFootswitch.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <functional>

class VoLumBackgroundControl : public IControl
{
public:
  explicit VoLumBackgroundControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }
  void Draw(IGraphics& g) override
  {
    if (!g.CheckLayer(mCabinet))
    {
      g.StartLayer(this, mRECT);
      FillVGradient(g, mRECT, IColor(255, 21, 21, 29), IColor(255, 12, 12, 18));
      DrawVignette(g, mRECT, 72);
      volum::dial::ReceiverCase(g);
      g.DrawLine(VoLumColors::FRAME, 0, 574, 900, 574);
      mCabinet = g.EndLayer();
    }
    g.DrawLayer(mCabinet);
  }
  void OnRescale() override { mCabinet = nullptr; }

private:
  ILayerPtr mCabinet;
};

class VoLumKnobSelectionClearControl : public IControl
{
public:
  using ClearCallback = std::function<void()>;

  VoLumKnobSelectionClearControl(const IRECT& bounds, ClearCallback callback)
  : IControl(bounds)
  , mCallback(callback)
  {
  }

  void Draw(IGraphics& g) override {}

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mCallback)
      mCallback();
  }

private:
  ClearCallback mCallback;
};

class VoLumLogoControl : public IControl
{
public:
  VoLumLogoControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {

    g.DrawText(IText(26, VoLumColors::GOLD, "Poiret-One"), "VoLum", mRECT.GetFromTop(28));
    g.DrawText(IText(9, VoLumColors::GOLD_DIM, "Josefin-Bold"), "NAM PLAYER", mRECT.GetFromBottom(13));
  }
};

// VoLumHeroImageControl + VoLumSupportPolarityControl live in VoLumHero.h.

class VoLumSubRowTextControl : public IControl
{
public:
  VoLumSubRowTextControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {

    const auto* list = GetUI()->GetControlWithTag(kCtrlTagVoLumAmpList)->As<VoLumAmpListControl>();
    const int i = volum::dial::Position(list->GetSelected());
    const char* voice = list->GetCustomSelected() >= 0 || i < 0 ? "Custom" : volum::dial::kStations[i].voice;
    const IText caption(12, VoLumColors::TEXT_MED, "Josefin-Sans");
    const IText name(20, VoLumColors::GOLD, "Josefin-Bold");
    const auto left = mRECT.GetFromTop(24);
    g.DrawText(name, FitTextToWidth(g, name, mName.c_str(), left.W()).c_str(), left);
    g.DrawText(caption, voice, mRECT.GetFromBottom(17));
  }

  void SetName(const char* name, bool /*isAmp*/)
  {
    mName = name && name[0] ? name : "AMP";
    SetDirty(false);
  }

private:
  std::string mName;
};

class VoLumFooterControl : public IControl
{
public:
  VoLumFooterControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    // Inset from the window's L-corners so 12.5 px Josefin has a real middle
    // in the 24 px band instead of sitting on the hairline.
    const IRECT ink = mRECT.GetPadded(-18.f, 0.f, -18.f, 0.f);
    const IText text(
      12.5f, mAlert ? VoLumColors::AMBER : VoLumColors::TEXT_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle);
    const std::string fitted = FitTextToWidth(g, text, mText.c_str(), ink.W());
    g.DrawText(text, fitted.c_str(), ink);
  }

  void SetText(const char* text) { SetStatus(text, false); }

  void SetStatus(const char* text, bool alert)
  {
    const char* t = text ? text : "";
    if (mText == t && mAlert == alert)
      return;
    mText = t;
    mAlert = alert;
    SetDirty(false);
  }

private:
  std::string mText = "(no rig loaded)";
  bool mAlert = false;
};
