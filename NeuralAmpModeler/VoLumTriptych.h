#pragma once

#include "VoLumColorHelpers.h"
#include "VoLumKeyboardNav.h"
#include "VoLumSecondPress.h"
#include "VoLumTriptychLayout.h"
#include "VoLumTriptychState.h"
#include "VoLumTriptychMotifs.h"
#include "VoLumTriptychMenus.h"
#include "VoLumPedalCardControl.h"
#include "NeuralAmpModeler.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <cstddef>
#include <string>
#include <vector>

using namespace iplug;
using namespace igraphics;

#include "VoLumDialTone.h"
// Two wired rows. The casting and legends never change during a gesture.
class VoLumTriptychControl : public IControl
{
public:
  using Callback = std::function<void(EVoLumSection)>;
  VoLumTriptychControl(const IRECT& bounds, Callback callback)
  : IControl(bounds)
  , mCallback(std::move(callback))
  {
  }
  void SetFocus(EVoLumEffectFocus focus)
  {
    if (mFocus != focus)
    {
      mFocus = focus;
      SetDirty(false);
    }
  }
  void OnRescale() override { mEnamel = nullptr; }
  void Draw(IGraphics& g) override
  {
    using namespace volum::dial;
    auto* p = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());

    if (!g.CheckLayer(mEnamel))
    {
      g.StartLayer(this, mRECT);
      const IColor enamel[] = {{255, 47, 60, 76}, {255, 77, 57, 43}, {255, 78, 49, 42}, {255, 45, 67, 51},
                               {255, 29, 69, 74}, {255, 34, 57, 76}, {255, 65, 51, 80}, {255, 71, 46, 56}};
      for (int i = 0; i < 8; ++i)
      {
        const auto r = Strip(i).As<IRECT>();
        if (i % 4 != 3)
        {
          g.DrawLine(VoLumColors::GOLD_DIM, r.R, r.MH(), r.R + 8, r.MH(), nullptr, 4);
          g.DrawLine(VoLumColors::GOLD, r.R, r.MH() - 1, r.R + 8, r.MH() - 1);
        }
        g.PathRoundRect(r, 8);
        g.PathFill(IPattern::CreateLinearGradient(
          r.L, r.T, r.L, r.B, {{enamel[i], 0.f}, {IColor(255, 24, 24, 31), .86f}, {VoLumColors::HERO_BG, 1.f}}));
        g.DrawRoundRect(VoLumColors::CREAM_DIM.WithOpacity(.48f), r.GetPadded(-1), 7);
        g.DrawLine(VoLumColors::CREAM_DIM.WithOpacity(.45f), r.L + 9, r.T + 3, r.R - 9, r.T + 3);
        g.DrawLine(VoLumColors::BG, r.L + 44, r.T + 30, r.L + 44, r.B - 9);
        g.DrawText(IText(13, VoLumColors::CREAM, "Josefin-Bold", EAlign::Near), kNames[i],
                   IRECT(r.L + 9, r.T + 4, r.L + 70, r.T + 25));
      }
      mEnamel = g.EndLayer();
    }
    g.DrawLayer(mEnamel);
    for (int i = 0; i < 8; ++i)
    {
      const bool on = p->GetParam(kPower[i])->Bool();
      const auto r = Strip(i).As<IRECT>();
      if (mFocus == kOrder[i])
        g.DrawRoundRect(VoLumColors::GOLD, r.GetPadded(-1), 7, nullptr, 1.6f);
      if (on)
        g.DrawLine(VoLumColors::TEAL, r.L + 9, r.T + 24, r.L + 37, r.T + 24, nullptr, 2);
      if (i == 1)
        g.DrawText(IText(11.5f, VoLumColors::CREAM_DIM, "Josefin-Bold"), "FET  /  4:1", Row(i, -1).As<IRECT>());
      if (i == 2 || i == 3)
      {
        const int capture = p->GetParam(i == 2 ? kPreNam1Capture : kPreNam2Capture)->Int();
        const std::string name = capture ? p->_VolumGetPreCaptureLabel(capture) : "+ Capture";
        const auto r = Row(i, -1).As<IRECT>();
        const IColor col = capture ? VoLumColors::AMBER : VoLumColors::TEAL;
        if (mHover == i)
          g.FillRoundRect(VoLumColors::HERO_BG, r, 2);
        IText text(13, col, "Josefin-Bold", EAlign::Far);
        const auto ink = r.GetPadded(-4, 0, -13, 0);
        IRECT measured;
        g.MeasureText(text, name.c_str(), measured);
        if (measured.W() > ink.W())
          text.mSize = std::max(10.f, text.mSize * ink.W() / measured.W());
        g.PathClipRegion(ink);
        g.DrawText(text, FitTextToWidth(g, text, name.c_str(), ink.W()).c_str(), ink);
        g.PathClipRegion();
        const float x = r.R - 8, y = r.MH();
        g.DrawLine(col, x - 3, y - 1, x, y + 2);
        g.DrawLine(col, x, y + 2, x + 3, y - 1);
      }
    }
    for (const bool pre : {true, false})
    {
      const auto lock = Lock(pre), store = Store(pre);
      const bool locked = pre ? p->_VolumIsPreLocked() : p->_VolumIsPostLocked();
      const bool dirty = locked && (pre ? p->_VolumIsPreDirty() : p->_VolumIsPostDirty());
      _DrawLockIcon(g, lock.GetFromLeft(24).GetCentredInside(16, 16), locked, mHover == (pre ? 10 : 11));
      g.DrawText(IText(12, locked ? VoLumColors::GOLD : VoLumColors::CREAM, "Josefin-Bold"), pre ? "PRE" : "POST",
                 lock.GetReducedFromLeft(24));
      if (dirty)
      {
        g.FillRoundRect(VoLumColors::TEAL.WithOpacity(.12f), store, 3);
        _DrawStoreToAmpIcon(g, store.GetFromLeft(20).GetCentredInside(14, 14), mHover == (pre ? 12 : 13));
        g.DrawText(IText(12, VoLumColors::TEAL, "Josefin-Bold"), "Store", store.GetReducedFromLeft(17));
      }
      const float y = lock.MH(), l = dirty ? 160 : 88;
      g.DrawLine(VoLumColors::FRAME, l, y, 724, y);
      for (float x : {204.f, 402.f, 600.f, 724.f})
      {
        g.DrawLine(VoLumColors::GOLD, x - 4, y - 3, x, y);
        g.DrawLine(VoLumColors::GOLD, x - 4, y + 3, x, y);
      }
      g.DrawText(IText(11, VoLumColors::GOLD, "Josefin-Bold"), pre ? "AMP" : "MASTER", IRECT(726, y - 10, 794, y + 10));
    }
  }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    auto* plugin = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
    for (int i : {2, 3})
    {
      const auto r = volum::dial::Row(i, -1).As<IRECT>();
      if (r.Contains(x, y))
      {
        plugin->_VolumShowPreCaptureMenu(i - 2, r);
        return;
      }
    }
    if (Lock(true).Contains(x, y))
      plugin->_VolumSetPreLocked(!plugin->_VolumIsPreLocked());
    else if (Lock(false).Contains(x, y))
      plugin->_VolumSetPostLocked(!plugin->_VolumIsPostLocked());
    else if (Store(true).Contains(x, y) && plugin->_VolumIsPreLocked() && plugin->_VolumIsPreDirty())
      plugin->_VolumStorePreToCurrentAmp();
    else if (Store(false).Contains(x, y) && plugin->_VolumIsPostLocked() && plugin->_VolumIsPostDirty())
      plugin->_VolumStorePostToCurrentAmp();
    else if (volum::triptych_layout::Rail(true).Contains(x, y))
      mCallback(x >= 726 ? EVoLumSection::AMP : EVoLumSection::PRE);
    else if (volum::triptych_layout::Rail(false).Contains(x, y))
      mCallback(EVoLumSection::POST);
    if (auto* bar = GetUI()->GetControlWithTag(kCtrlTagVoLumDialActions))
      bar->SetDirty(false);
    SetDirty(false);
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take() && !Lock(true).Contains(x, y) && !Lock(false).Contains(x, y))
      OnMouseDown(x, y, mod);
  }
  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    int next = -1;
    for (int i : {2, 3})
      if (volum::dial::Row(i, -1).As<IRECT>().Contains(x, y))
        next = i;
    for (bool pre : {true, false})
    {
      if (Lock(pre).Contains(x, y))
        next = pre ? 10 : 11;
      if (Store(pre).Contains(x, y))
        next = pre ? 12 : 13;
    }
    if (next == mHover)
      return;
    mHover = next;
    const char* tip = "";
    if (next == 10 || next == 11)
      tip = "Lock this section across amps. Unlock to restore this amp's own settings.";
    if (next == 12 || next == 13)
      tip = "Store the locked section to this amp";
    if (next == 2 || next == 3)
    {
      auto* p = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
      tip = p->_VolumGetPreCaptureLabel(p->GetParam(next == 2 ? kPreNam1Capture : kPreNam2Capture)->Int());
    }
    SetCaptureHint(next == 2 || next == 3 ? tip : "");
    SetTooltip(tip);
    SetDirty(false);
  }
  void OnMouseOut() override
  {
    mHover = -1;
    SetCaptureHint("");
    SetTooltip("");
    SetDirty(false);
  }

private:
  void SetCaptureHint(const char* text)
  {
    if (auto* hint = GetUI()->GetControlWithTag(kCtrlTagVoLumKeyboardHint))
      hint->As<VoLumKeyboardHintControl>()->SetCaptureHint(text);
  }
  ILayerPtr mEnamel;
  static IRECT Lock(bool pre) { return volum::triptych_layout::Lock(pre).As<IRECT>(); }
  static IRECT Store(bool pre) { return volum::triptych_layout::Store(pre).As<IRECT>(); }
  void _DrawLockIcon(IGraphics& g, const IRECT& r, bool locked, bool hovered)
  {
    const float cx = r.MW();
    const float cy = r.MH();
    // Keep the unlocked rest state opaque so shackle/body overlaps do not double-composite into speckles.
    const IColor unlockedRest(255, 118, 110, 100);
    const IColor col = locked ? (hovered ? VoLumColors::GOLD : VoLumColors::GOLD.WithOpacity(0.72f))
                              : (hovered ? VoLumColors::TEXT_BRIGHT : unlockedRest);

    // Small padlock silhouette: compact body plus an explicit shackle path.
    const float bodyW = r.W() * 0.58f;
    const float bodyH = r.H() * 0.38f;
    const float stroke = std::max(2.6f, r.W() * 0.13f);
    const float shackleRise = r.H() * 0.34f;
    const float totalH = bodyH + shackleRise;
    const float bboxTop = cy - totalH * 0.5f;
    const float bodyTop = bboxTop + shackleRise;
    const float bodyBottom = bodyTop + bodyH;
    const float bodyL = cx - bodyW * 0.5f;
    const float bodyR = cx + bodyW * 0.5f;
    const IRECT body(bodyL, bodyTop, bodyR, bodyBottom);

    g.FillRoundRect(col, body, std::min(2.f, bodyW * 0.12f));

    IStrokeOptions shackleStroke;
    shackleStroke.mCapOption = ELineCap::Round;
    shackleStroke.mJoinOption = ELineJoin::Round;

    if (locked)
    {
      const float footInset = bodyW * 0.18f;
      const float leftFoot = bodyL + footInset;
      const float rightFoot = bodyR - footInset;
      const float topY = bodyTop - shackleRise * 0.98f;
      const float ctrlY = bodyTop - shackleRise * 1.12f;

      g.PathClear();
      g.PathMoveTo(leftFoot, bodyTop + 0.4f);
      g.PathLineTo(leftFoot, bodyTop - shackleRise * 0.40f);
      g.PathCubicBezierTo(leftFoot, ctrlY, rightFoot, ctrlY, rightFoot, bodyTop - shackleRise * 0.40f);
      g.PathLineTo(rightFoot, bodyTop + 0.4f);
      g.PathStroke(col, stroke, shackleStroke, nullptr);
    }
    else
    {
      // Right-hinged open shackle: attached to the body, then swinging up-left.
      const float hingeX = bodyR - bodyW * 0.18f;
      const float hingeY = bodyTop + 0.4f;
      const float topY = bodyTop - shackleRise * 1.16f;
      const float looseX = bodyL + bodyW * 0.10f;
      const float looseY = bodyTop - shackleRise * 0.54f;

      g.PathClear();
      g.PathMoveTo(hingeX, hingeY);
      g.PathLineTo(hingeX, bodyTop - shackleRise * 0.45f);
      g.PathCubicBezierTo(hingeX - bodyW * 0.04f, topY, looseX + bodyW * 0.34f, topY, looseX, looseY);
      g.PathStroke(col, stroke, shackleStroke, nullptr);
    }
  }

  void _DrawStoreToAmpIcon(IGraphics& g, const IRECT& r, bool hovered)
  {
    const float cx = r.MW();
    const float cy = r.MH();
    if (hovered)
      g.FillCircle(VoLumColors::TEAL.WithOpacity(0.18f), cx, cy, r.W() * 0.46f);

    const IColor col = hovered ? VoLumColors::TEAL : VoLumColors::TEAL_DIM.WithOpacity(0.48f);

    // Store-to-amp arrow: down arrow only, no tray/download bar.
    IStrokeOptions arrowStroke;
    arrowStroke.mCapOption = ELineCap::Round;
    arrowStroke.mJoinOption = ELineJoin::Round;
    const float stroke = hovered ? 2.7f : 2.25f;
    const float stemTop = cy - r.H() * 0.30f;
    const float tipY = cy + r.H() * 0.28f;
    const float wingY = cy - r.H() * 0.02f;
    const float wingX = r.W() * 0.23f;

    g.PathClear();
    g.PathMoveTo(cx, stemTop);
    g.PathLineTo(cx, tipY);
    g.PathMoveTo(cx - wingX, wingY);
    g.PathLineTo(cx, tipY);
    g.PathLineTo(cx + wingX, wingY);
    g.PathStroke(col, stroke, arrowStroke, nullptr);
  }


  Callback mCallback;
  EVoLumEffectFocus mFocus = EVoLumEffectFocus::AMP;
  int mHover = -1;
  volum::ui::SecondPressGate mSecondPress;
};
