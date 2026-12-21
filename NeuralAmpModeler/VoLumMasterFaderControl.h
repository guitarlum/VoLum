#pragma once

// VoLum Art Deco Output Meter-Fader Bay control, shared across BUILD (92x150)
// and PLAY (76x122 compact). Fuses global Master Volume (+6..-40 dB / OFF),
// twin stereo L/R live segmented OUT meters, 0 dB unity detent, dB readout,
// and one-click MUTE (which remembers fader position) into one bay.

#include "VoLumColorHelpers.h"
#include "VoLumKeyboardModel.h"
#include "VoLumMasterVolume.h"
#include "VoLumParams.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

class VoLumMasterFaderControl : public IControl
{
public:
  VoLumMasterFaderControl(const IRECT& bounds, bool compact)
  : IControl(bounds)
  , mCompact(compact)
  {
    // Opt-in screenshot/UAT harness only (inert when unset): lets automated
    // captures show live twin meter bars without an audio stream.
    if (const char* fake = std::getenv("VOLUM_MASTER_FAKE_PEAK"); fake && fake[0])
    {
      char* end = nullptr;
      const float v = std::strtof(fake, &end);
      if (end != fake && std::isfinite(v))
        mFakePeak = std::clamp(v, 0.f, 1.f);
    }
  }

  void SetCovered(bool covered) { mCovered = covered; }
  void MarkDirtyIfVisible()
  {
    if (!mCovered && !IsHidden())
      SetDirty(false);
  }

  // Called on OnIdle (~60 Hz). Applies console-meter ballistics and only marks
  // dirty when a visible segment or safety-clip state actually changes.
  void UpdateMeters(float rawL, float rawR, bool safetyActive)
  {
    const bool muted = IsMuted();
    const double db = CurrentDb();
    const bool silent = muted || volum::IsLevelMuteValue(db, volum::kMasterVolumeMinDb);

    float targetL = silent ? 0.f : rawL;
    float targetR = silent ? 0.f : rawR;
    if (mFakePeak >= 0.f && !silent)
    {
      const double gainLin = volum::MasterVolumeTargetGain(db, false);
      const float scaled = std::clamp(mFakePeak * static_cast<float>(std::pow(gainLin, 0.45)), 0.f, 1.f);
      targetL = scaled;
      targetR = std::clamp(scaled * 0.94f, 0.f, 1.f);
    }

    const float nextL = volum::master_bay::StepMeterBallistic(mLevelL, targetL);
    const float nextR = volum::master_bay::StepMeterBallistic(mLevelR, targetR);

    const int segs = mCompact ? 16 : 20;
    const int prevSegL = volum::master_bay::LitSegmentCount(mLevelL, segs);
    const int prevSegR = volum::master_bay::LitSegmentCount(mLevelR, segs);
    const int nextSegL = volum::master_bay::LitSegmentCount(nextL, segs);
    const int nextSegR = volum::master_bay::LitSegmentCount(nextR, segs);

    const bool changed = (prevSegL != nextSegL) || (prevSegR != nextSegR) || (mSafetyActive != safetyActive);
    mLevelL = nextL;
    mLevelR = nextR;
    mSafetyActive = safetyActive;

    if (changed && !mCovered && !IsHidden())
      SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const auto p = Parts();
    const double masterDb = CurrentDb();
    const bool muted = IsMuted();
    const float cornerR = mCompact ? 2.f : 3.f;

    // 1. Bay plate + brass frame + Art Deco corner accents
    DrawPanelDepth(g, mRECT, cornerR);
    const IRECT borderRect = mRECT.GetPadded(-0.5f);
    const IColor frameCol =
      muted ? VoLumColors::DANGER.WithOpacity(0.55f)
            : ((mDragging || mFaderHover) ? VoLumColors::GOLD_DIM.WithOpacity(0.68f) : VoLumColors::FRAME);
    g.DrawRoundRect(frameCol, borderRect, cornerR, nullptr, 1.f);

    const float cInset = mCompact ? 3.5f : 4.5f;
    const float cLen = mCompact ? 5.f : 6.5f;
    const IColor cCol = muted ? VoLumColors::DANGER.WithOpacity(0.75f) : VoLumColors::CORNER.WithOpacity(0.72f);
    DrawCornerAccent(g, mRECT.L + cInset, mRECT.T + cInset, cLen, false, false, cCol);
    DrawCornerAccent(g, mRECT.R - cInset, mRECT.T + cInset, cLen, true, false, cCol);
    DrawCornerAccent(g, mRECT.L + cInset, mRECT.B - cInset, cLen, false, true, cCol);
    DrawCornerAccent(g, mRECT.R - cInset, mRECT.B - cInset, cLen, true, true, cCol);

    // 2. Header: MASTER + top hairline divider
    const IColor hdrCol = muted ? VoLumColors::DANGER : (mDragging ? VoLumColors::GOLD : VoLumColors::GOLD_DIM);
    g.DrawText(VoLumType::Label(mCompact ? 9.5f : 10.5f, hdrCol), "MASTER",
               IRECT(mRECT.L + 4.f, p.hdrY - 7.f, mRECT.R - 4.f, p.hdrY + 7.f));
    g.DrawLine(IColor(46, 200, 162, 78), mRECT.L + 10.f, p.hdrLineY, mRECT.R - 10.f, p.hdrLineY, nullptr, 1.f);

    // 3. Recessed Fader + Twin Stereo OUT Meter Channel
    const IRECT slotRect = p.slot.As<IRECT>();
    DrawInsetWell(g, slotRect, 2.f);
    g.DrawRoundRect(IColor(61, 200, 162, 78), slotRect.GetPadded(-0.5f), 2.f, nullptr, 1.f);

    const auto capModel = volum::master_bay::CapRectForDb(p, masterDb);
    const IRECT capRect = capModel.As<IRECT>();
    const float capY = capRect.MH();
    const double norm = volum::MasterDbToFaderNorm(masterDb);

    // Subtle gain-ceiling wash below handle so level reads even in silence
    if (!muted && norm < 0.99)
    {
      const IRECT washRect(slotRect.L + 1.5f, capY, slotRect.R - 1.5f, slotRect.B - 1.f);
      if (washRect.H() > 1.f)
        FillVGradient(g, washRect, VoLumColors::GOLD.WithOpacity(0.15f), VoLumColors::CORNER.WithOpacity(0.03f));
    }

    // Twin stereo L/R segmented OUT meter ladders inside the channel
    const int segs = p.segments;
    const float segPad = 2.5f;
    const float segStep = (slotRect.H() - segPad * 2.f) / static_cast<float>(segs);
    const float segDrawH = std::max(1.2f, segStep - 1.15f);
    const float barW = (slotRect.W() - 7.f) * 0.5f;
    const float barLX = slotRect.L + 2.5f;
    const float barRX = barLX + barW + 2.f;

    const float effL = muted ? 0.f : std::clamp(mLevelL, 0.f, 1.f);
    const float effR = muted ? 0.f : std::clamp(mLevelR, 0.f, 1.f);

    for (int i = 0; i < segs; ++i)
    {
      const float frac = static_cast<float>(segs - i) / static_cast<float>(segs);
      const float sy = slotRect.T + segPad + static_cast<float>(i) * segStep;
      const bool isHot = frac > 0.84f;
      const bool isClip = frac > 0.94f && mSafetyActive;
      const IColor litCol = isClip ? VoLumColors::DANGER : (isHot ? VoLumColors::AMBER : VoLumColors::GOLD);
      const IColor dimCol = muted ? VoLumColors::CREAM_DIM.WithOpacity(0.06f) : VoLumColors::GOLD.WithOpacity(0.08f);

      g.FillRect(frac <= effL ? litCol : dimCol, IRECT(barLX, sy, barLX + barW, sy + segDrawH));
      g.FillRect(frac <= effR ? litCol : dimCol, IRECT(barRX, sy, barRX + barW, sy + segDrawH));
    }

    // Center precision fader guide groove between L and R ladders
    g.FillRect(
      IColor(184, 0, 0, 0), IRECT(slotRect.MW() - 0.75f, slotRect.T + 2.f, slotRect.MW() + 0.75f, slotRect.B - 2.f));

    // 4. Engraved Scale Ticks & 0 dB Unity Detent Diamond
    struct TickMark
    {
      double db;
      const char* label;
      bool unity;
    };
    static constexpr TickMark kFullMarks[] = {
      {6.0, "+6", false}, {0.0, "0", true}, {-12.0, "-12", false}, {-24.0, "-24", false}, {-40.0, "OFF", false}};
    static constexpr TickMark kCompactMarks[] = {
      {6.0, "+6", false}, {0.0, "0", true}, {-12.0, "-12", false}, {-40.0, "OFF", false}};
    const TickMark* marks = mCompact ? kCompactMarks : kFullMarks;
    const int markCount = mCompact ? 4 : 5;
    const float travelH = p.travelB - p.travelT;

    for (int i = 0; i < markCount; ++i)
    {
      const auto& m = marks[i];
      const float ty = p.travelT + static_cast<float>(volum::MasterDbToFaderNorm(m.db)) * travelH;
      if (m.unity)
      {
        const bool atUnity = std::fabs(masterDb) < volum::kMasterVolumeUnityIndicatorEpsDb && !muted;
        FillDiamond(g, p.leftTickX - 1.5f, ty, 2.4f, atUnity ? VoLumColors::GOLD : VoLumColors::CORNER);
        g.DrawLine(VoLumColors::GOLD, p.tickStartX, ty, p.tickStartX + 4.5f, ty, nullptr, 1.25f);
        g.DrawText(VoLumType::Label(mCompact ? 8.5f : 9.2f, VoLumColors::GOLD, EAlign::Near), "0",
                   IRECT(p.tickStartX + 6.f, ty - 6.f, mRECT.R - 2.f, ty + 6.f));
      }
      else
      {
        g.DrawLine(VoLumColors::CORNER.WithOpacity(0.42f), p.tickStartX, ty, p.tickStartX + 3.f, ty, nullptr, 0.9f);
        g.DrawText(VoLumType::Label(mCompact ? 7.2f : 8.0f, VoLumColors::CREAM_DIM, EAlign::Near), m.label,
                   IRECT(p.tickStartX + 4.5f, ty - 5.5f, mRECT.R - 1.f, ty + 5.5f));
      }
    }

    // 5. Machined Art Deco Brass Fader Cap
    g.FillRoundRect(IColor(175, 0, 0, 0), capRect.GetTranslated(0.f, 1.8f), 2.5f);

    g.PathRoundRect(capRect, 2.5f);
    g.PathFill(IPattern::CreateLinearGradient(capRect.L, capRect.T, capRect.L, capRect.B,
                                              {{IColor(255, 58, 52, 44), 0.f},
                                               {IColor(255, 34, 32, 38), 0.22f},
                                               {IColor(255, 22, 22, 29), 0.50f},
                                               {IColor(255, 36, 33, 41), 0.78f},
                                               {IColor(255, 50, 43, 35), 1.f}}));

    if (mDragging || mFaderHover)
    {
      g.DrawRoundRect(
        VoLumColors::GOLD.WithOpacity(mDragging ? 0.65f : 0.35f), capRect.GetPadded(1.5f), 3.5f, nullptr, 1.5f);
    }

    const IColor capRim = muted ? VoLumColors::DANGER.WithOpacity(0.72f)
                                : (mDragging ? VoLumColors::GOLD : VoLumColors::GOLD_DIM.WithOpacity(0.85f));
    g.DrawRoundRect(capRim, capRect.GetPadded(-0.5f), 2.f, nullptr, 1.1f);

    // Top metallic specular edge
    g.DrawLine(VoLumColors::TEXT_BRIGHT.WithOpacity(0.25f), capRect.L + 3.f, capRect.T + 1.5f, capRect.R - 3.f,
               capRect.T + 1.5f, nullptr, 0.8f);

    // Subtle vertical knurl grip lines on left/right wings
    const float capW = capRect.W();
    const IColor knurlCol = VoLumColors::GOLD_DIM.WithOpacity(0.22f);
    const float knurlOffsets[4] = {4.f, 6.5f, capW - 6.5f, capW - 4.f};
    for (float off : knurlOffsets)
      g.DrawLine(knurlCol, capRect.L + off, capRect.T + 2.5f, capRect.L + off, capRect.B - 2.5f, nullptr, 0.8f);

    // Center luminous engraved hairline (aligns with 0 dB diamond)
    g.FillRect(muted ? VoLumColors::DANGER : VoLumColors::GOLD,
               IRECT(capRect.L + 2.5f, capY - 0.85f, capRect.R - 2.5f, capY + 0.85f));

    // 6. Numeric Readout (Michroma-Regular)
    const std::string readout = volum::FormatMasterDb(masterDb, muted);
    const IColor valCol =
      muted ? VoLumColors::DANGER
            : (mDragging ? VoLumColors::GOLD
                         : (std::fabs(masterDb) < 0.05 ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD_DIM));
    g.DrawText(VoLumType::Value(mCompact ? 8.6f : 9.4f, valCol), readout.c_str(),
               IRECT(mRECT.L + 2.f, p.valY - 7.f, mRECT.R - 2.f, p.valY + 7.f));

    // 7. Compact Hardware MUTE Pill Button
    const IRECT muteRect = p.mute.As<IRECT>();
    if (muted)
    {
      g.FillRoundRect(VoLumColors::DANGER_FILL, muteRect, 2.5f);
      g.DrawRoundRect(VoLumColors::DANGER, muteRect, 2.5f, nullptr, 1.1f);
    }
    else
    {
      g.FillRoundRect(mMuteHover ? IColor(36, 200, 162, 78) : VoLumColors::WELL_DARK, muteRect, 2.5f);
      g.DrawRoundRect(mMuteHover ? VoLumColors::GOLD_DIM : IColor(87, 200, 162, 78), muteRect, 2.5f, nullptr, 0.9f);
    }

    const float dotX = muteRect.L + (mCompact ? 8.5f : 10.5f);
    const float dotY = muteRect.MH();
    g.FillCircle(muted ? VoLumColors::DANGER : IColor(90, 200, 162, 78), dotX, dotY, mCompact ? 2.0f : 2.2f);

    const IColor muteInk = muted ? VoLumColors::TEXT_BRIGHT : (mMuteHover ? VoLumColors::GOLD : VoLumColors::CREAM_DIM);
    g.DrawText(VoLumType::Label(mCompact ? 8.0f : 8.8f, muteInk), muted ? "MUTED" : "MUTE",
               IRECT(muteRect.L + 9.f, muteRect.T, muteRect.R - 2.f, muteRect.B));
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    if (mod.R)
      return;

    ClearVoLumKnobSelection(this);
    const auto p = Parts();
    if (p.mute.Contains(x, y))
    {
      ToggleMuteFromUI();
      return;
    }

    const auto cap = volum::master_bay::CapRectForDb(p, CurrentDb());
    const volum::master_bay::Rect capHit{cap.L - 4.f, cap.T - 3.f, cap.R + 4.f, cap.B + 3.f};
    const bool hitCap = capHit.Contains(x, y);
    const bool hitSlot = FaderJumpRect(p).Contains(x, y);
    if (hitCap || hitSlot)
    {
      auto* pDel = GetDelegate();
      if (!pDel)
        return;
      mDragging = true;
      mLastDragY = y;
      pDel->BeginInformHostOfParamChangeFromUI(kMasterVolume);

      if (hitCap)
      {
        mDragNorm = volum::MasterDbToFaderNorm(CurrentDb());
      }
      else
      {
        const double nextDb = volum::master_bay::YToMasterDb(p, y);
        mDragNorm = volum::MasterDbToFaderNorm(nextDb);
        PushMasterDb(nextDb);
      }
      SetDirty(false);
    }
  }

  void OnMouseDrag(float /*x*/, float y, float /*dX*/, float /*dY*/, const IMouseMod& mod) override
  {
    if (!mDragging)
      return;
    const auto p = Parts();
    const float span = std::max(1.f, p.travelB - p.travelT);
    const double scale = (mod.S || mod.C) ? 0.25 : 1.0;
    const double delta = (static_cast<double>(y - mLastDragY) / static_cast<double>(span)) * scale;
    mDragNorm = std::clamp(mDragNorm + delta, 0.0, 1.0);
    mLastDragY = y;
    const double nextDb = volum::QuantizeMasterDb(volum::FaderNormToMasterDb(mDragNorm));
    PushMasterDb(nextDb);
    SetDirty(false);
  }

  void OnMouseUp(float /*x*/, float /*y*/, const IMouseMod& /*mod*/) override
  {
    if (!mDragging)
      return;
    mDragging = false;
    if (auto* pDel = GetDelegate())
      pDel->EndInformHostOfParamChangeFromUI(kMasterVolume);
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!mSecondPress.Take() || mod.R)
      return;

    const auto p = Parts();
    if (p.mute.Contains(x, y))
    {
      ToggleMuteFromUI();
      return;
    }

    // Snap fader to 0.0 dB unity detent.
    if (auto* pDel = GetDelegate())
    {
      if (auto* param = pDel->GetParam(kMasterVolume))
      {
        pDel->BeginInformHostOfParamChangeFromUI(kMasterVolume);
        pDel->SendParameterValueFromUI(kMasterVolume, param->ToNormalized(volum::kMasterVolumeDefaultDb));
        pDel->EndInformHostOfParamChangeFromUI(kMasterVolume);
      }
    }
    SetDirty(false);
  }

  void OnMouseWheel(float /*x*/, float /*y*/, const IMouseMod& mod, float d) override
  {
    const int steps = mWheel.OnDelta(static_cast<double>(d));
    if (steps == 0)
      return;
    const double stepDb = volum::keyboard::StepForParam(kMasterVolume, mod.S || mod.C);
    const double nextDb = volum::QuantizeMasterDb(CurrentDb() + static_cast<double>(steps) * stepDb);
    if (auto* pDel = GetDelegate())
    {
      if (auto* param = pDel->GetParam(kMasterVolume))
      {
        pDel->BeginInformHostOfParamChangeFromUI(kMasterVolume);
        pDel->SendParameterValueFromUI(kMasterVolume, param->ToNormalized(nextDb));
        pDel->EndInformHostOfParamChangeFromUI(kMasterVolume);
      }
    }
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const IMouseMod& /*mod*/) override
  {
    const auto p = Parts();
    const bool muteHov = p.mute.Contains(x, y);
    const bool faderHov = !muteHov && FaderJumpRect(p).Contains(x, y);
    if (muteHov != mMuteHover || faderHov != mFaderHover)
    {
      mMuteHover = muteHov;
      mFaderHover = faderHov;
      SetDirty(false);
    }
    const char* tip = muteHov ? "Mute master output (remembers fader position)"
                              : "Master volume (+6 to -40 dB / OFF). Drag or scroll to adjust; "
                                "double-click for 0.0 dB unity. Not saved in presets.";
    if (mCurTip != tip)
    {
      mCurTip = tip;
      SetTooltip(tip);
    }
  }

  void OnMouseOut() override
  {
    if (mMuteHover || mFaderHover)
    {
      mMuteHover = false;
      mFaderHover = false;
      SetDirty(false);
    }
    mWheel.Reset();
    if (!mCurTip.empty())
    {
      mCurTip.clear();
      SetTooltip("");
    }
  }

private:
  volum::master_bay::BayParts Parts() const
  {
    return volum::master_bay::LayoutParts({mRECT.L, mRECT.T, mRECT.R, mRECT.B}, mCompact);
  }

  // Restricted to the recessed slot / tick travel band so clicking the dB
  // readout or header never accidentally jumps the fader to OFF or +6 dB.
  static volum::master_bay::Rect FaderJumpRect(const volum::master_bay::BayParts& p)
  {
    return {p.bay.L + 2.f, p.slot.T, p.bay.R - 2.f, p.slot.B};
  }

  static void FillDiamond(IGraphics& g, float cx, float cy, float r, const IColor& col)
  {
    g.PathClear();
    g.PathMoveTo(cx, cy - r);
    g.PathLineTo(cx + r, cy);
    g.PathLineTo(cx, cy + r);
    g.PathLineTo(cx - r, cy);
    g.PathClose();
    g.PathFill(col);
  }

  double CurrentDb() const
  {
    if (const auto* pDel = const_cast<VoLumMasterFaderControl*>(this)->GetDelegate())
      if (const auto* param = pDel->GetParam(kMasterVolume))
        return param->Value();
    return volum::kMasterVolumeDefaultDb;
  }

  bool IsMuted() const
  {
    if (const auto* pDel = const_cast<VoLumMasterFaderControl*>(this)->GetDelegate())
      if (const auto* param = pDel->GetParam(kMasterMute))
        return param->Bool();
    return false;
  }

  void PushMasterDb(double db)
  {
    if (auto* pDel = GetDelegate())
      if (auto* param = pDel->GetParam(kMasterVolume))
        pDel->SendParameterValueFromUI(kMasterVolume, param->ToNormalized(db));
  }

  void ToggleMuteFromUI()
  {
    if (auto* pDel = GetDelegate())
    {
      const double next = IsMuted() ? 0.0 : 1.0;
      pDel->BeginInformHostOfParamChangeFromUI(kMasterMute);
      pDel->SendParameterValueFromUI(kMasterMute, next);
      pDel->EndInformHostOfParamChangeFromUI(kMasterMute);
    }
    SetDirty(false);
  }

  bool mCompact = false;
  bool mCovered = false;
  bool mDragging = false;
  bool mFaderHover = false;
  bool mMuteHover = false;
  bool mSafetyActive = false;
  float mLevelL = 0.f;
  float mLevelR = 0.f;
  float mFakePeak = -1.f;
  float mLastDragY = 0.f;
  double mDragNorm = 0.22;
  std::string mCurTip;
  volum::keyboard::WheelAccumulator mWheel;
  volum::ui::SecondPressGate mSecondPress;
};
