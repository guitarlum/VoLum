#include <algorithm> // std::clamp, std::min
#include <cmath> // pow
#include <chrono> // debug-only custom-amp seeding sandbox naming; settings write debounce clock
#include <cstdlib> // std::getenv (opt-in perf overlay)
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>

#include "Colors.h"
#include "../NeuralAmpModelerCore/NAM/activations.h"
#include "../NeuralAmpModelerCore/NAM/get_dsp.h"
// clang-format off
// These includes need to happen in this order or else the latter won't know
// a bunch of stuff.
#include "NeuralAmpModeler.h"
#include "IPlug_include_in_plug_src.h"
// clang-format on
#include "architecture.hpp"

#if defined(APP_API)
  // Standalone only: lets the Settings page report the audio device's real round-trip
  // latency instead of just our algorithmic delay. See _VolumLatencyReport.
  #include "IPlugAPP_host.h"
  #include "resource.h" // ID_PREFERENCES: Settings opens the app host's Preferences dialog
#endif

#include "NeuralAmpModelerControls.h"
#include "VoLumAmpeteCatalog.h"
#include "VoLumChunkSafeRead.h"
#include "VoLumDiagLog.h"
#include "VoLumIrFileGuard.h"
#include "VoLumLevelMute.h"
#include "VoLumMachineSettingsFile.h"
#include "VoLumMasterSafety.h"
#include "VoLumNanGuard.h"
#include "VoLumPaths.h"
#include "VoLumPrePedalCaptures.h"
#include "VoLumProcessIO.h"
#include "VoLumOutputMode.h"
#include "VoLumProcessingPlan.h"
#include "VoLumWindowFitWin.h"
// VoLum: chunk codec, settings I/O, and custom controls (upstream-equivalent file fence)
#include "VoLumChunkCodec.h"
#include "VoLumChunkIdTail.h"
#include "VoLumUserSettingsIO.h"
#include "VoLumControls.h"
#include "VoLumMasterFaderControl.h"
#include "VoLumCustomUi.h"
#include "VoLumAttachMixer.h"
#include "VoLumCustomNamImport.h"
#include "VoLumPlaySurface.h"
#include "VoLumPackOverlay.h"
#include "VoLumWriteDebounce.h"

using namespace iplug;
using namespace igraphics;

namespace
{
double VolumWriteNowMs()
{
  using clock = std::chrono::steady_clock;
  return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

struct VolumInstanceWriteDebounce
{
  volum::WriteDebounce settings;
  volum::WriteDebounce calibration;
};

std::unordered_map<const NeuralAmpModeler*, VolumInstanceWriteDebounce> gVolumWriteDebounce;

VolumInstanceWriteDebounce& VolumDebounceFor(const NeuralAmpModeler* self)
{
  return gVolumWriteDebounce[self];
}

void VolumForgetWriteDebounce(const NeuralAmpModeler* self)
{
  gVolumWriteDebounce.erase(self);
}

} // namespace

const double kDCBlockerFrequency = 5.0;

// Styles
const IVColorSpec colorSpec{
  DEFAULT_BGCOLOR, // Background
  PluginColors::NAM_THEMECOLOR, // Foreground
  PluginColors::NAM_THEMECOLOR.WithOpacity(0.3f), // Pressed
  PluginColors::NAM_THEMECOLOR.WithOpacity(0.4f), // Frame
  PluginColors::MOUSEOVER, // Highlight
  DEFAULT_SHCOLOR, // Shadow
  PluginColors::NAM_THEMECOLOR, // Extra 1
  COLOR_RED, // Extra 2 --> color for clipping in meters
  PluginColors::NAM_THEMECOLOR.WithContrast(0.1f), // Extra 3
};

const IVStyle style =
  IVStyle{true, // Show label
          true, // Show value
          colorSpec,
          {DEFAULT_TEXT_SIZE + 3.f, EVAlign::Middle, PluginColors::NAM_THEMEFONTCOLOR}, // Knob label text5
          {DEFAULT_TEXT_SIZE + 3.f, EVAlign::Bottom, PluginColors::NAM_THEMEFONTCOLOR}, // Knob value text
          DEFAULT_HIDE_CURSOR,
          DEFAULT_DRAW_FRAME,
          false,
          DEFAULT_EMBOSS,
          0.2f,
          2.f,
          DEFAULT_SHADOW_OFFSET,
          DEFAULT_WIDGET_FRAC,
          DEFAULT_WIDGET_ANGLE};
const IVStyle titleStyle =
  DEFAULT_STYLE.WithValueText(IText(30, COLOR_WHITE, "Michroma-Regular")).WithDrawFrame(false).WithShadowOffset(2.f);
const IVStyle radioButtonStyle =
  style
    .WithColor(EVColor::kON, PluginColors::NAM_THEMECOLOR) // Pressed buttons and their labels
    .WithColor(EVColor::kOFF, PluginColors::NAM_THEMECOLOR.WithOpacity(0.1f)) // Unpressed buttons
    .WithColor(EVColor::kX1, PluginColors::NAM_THEMECOLOR.WithOpacity(0.6f)); // Unpressed buttons' labels

void _SetMuteFloorDbDisplay(IParam* pParam)
{
  const double minimumDb = pParam->GetMin();
  pParam->SetDisplayFunc([minimumDb](double value, WDL_String& display) {
    if (volum::IsLevelMuteValue(value, minimumDb))
      display.Set("\xE2\x88\x92\xE2\x88\x9E");
    else
      display.SetFormatted(32, "%.1f", value);
  });
}

const IColor kGold(255, 200, 162, 78);
const IColor kGoldDim(255, 138, 112, 48);
// Teal counterpart for the support-amp lane: matches VoLumColors::TEAL so the IVKnob pointer
// dot reads at the same brightness as the teal SUPPORT panel border / value text.
const IColor kTeal(255, 91, 196, 196);
const IColor kTealBright(255, 156, 224, 224);
const IVColorSpec volumColorSpec{
  IColor(255, 17, 17, 24), // Background
  kGold, // Foreground
  kGold.WithOpacity(0.3f), // Pressed
  kGold.WithOpacity(0.25f), // Frame
  kGold.WithOpacity(0.5f), // Highlight (hover)
  DEFAULT_SHCOLOR, // Shadow
  kGold, // Extra 1
  COLOR_RED, // Extra 2 (clipping)
  kGold.WithContrast(0.1f), // Extra 3
};
const IColor kGoldBright(255, 252, 235, 218);
const IVStyle volumStyle = IVStyle{true,
                                   true,
                                   volumColorSpec,
                                   {DEFAULT_TEXT_SIZE + 3.f, EVAlign::Middle, kGoldBright},
                                   {DEFAULT_TEXT_SIZE + 3.f, EVAlign::Bottom, kGoldBright},
                                   DEFAULT_HIDE_CURSOR,
                                   DEFAULT_DRAW_FRAME,
                                   false,
                                   DEFAULT_EMBOSS,
                                   0.2f,
                                   2.f,
                                   DEFAULT_SHADOW_OFFSET,
                                   DEFAULT_WIDGET_FRAC,
                                   DEFAULT_WIDGET_ANGLE};
// kBG is transparent so the IVKnobControl's square control-background isn't filled:
// the procedural dial (VoLumDialKnobControl) sits directly on the panel gradient
// instead of punching a lighter (17,17,24) square through it.
const IVStyle volumKnobStyle =
  volumStyle.WithShowLabel(false).WithShowValue(false).WithDrawFrame(false).WithWidgetFrac(0.75f).WithColor(
    EVColor::kBG, COLOR_TRANSPARENT);
// Same vector-knob style, but with the X1/X3 colours retuned to teal so the rotating pointer
// dot on SUPPORT-lane knobs reads as "support" without changing any other knob geometry.
const IVStyle volumKnobStyleSupport =
  volumKnobStyle.WithColor(EVColor::kX1, kTeal).WithColor(EVColor::kX3, kTealBright);
// Pan knob style: transparent background and no frame so it sits flush on the hero art rather
// than punching a square dark patch through the lane fill.
const IVStyle volumPanKnobStyle = volumKnobStyle.WithColor(EVColor::kBG, COLOR_TRANSPARENT).WithDrawShadows(false);
const IVStyle volumPanKnobStyleSupport =
  volumKnobStyleSupport.WithColor(EVColor::kBG, COLOR_TRANSPARENT).WithDrawShadows(false);

// Hero-friendly knob: identical interaction to NAMKnobControl (keyboard nudge, value entry,
// selection ring) but skips the square knob bitmap. Lets the dial sit flush on the hero art.
class VoLumPanKnobControl : public NAMKnobControl
{
public:
  VoLumPanKnobControl(const IRECT& bounds, int paramIdx, const IVStyle& style)
  : NAMKnobControl(bounds, paramIdx, "", style, IBitmap())
  {
    SetTooltip(paramIdx == kSupportAmpPan ? "Pan the SUPPORT amp lane." : "Pan the MAIN amp lane.");
  }

  // Parent OnRescale would try to rescale a null bitmap — skip it for this transparent knob.
  void OnRescale() override {}

  void OnResize() override
  {
    SetTargetRECT(mRECT);
    mWidgetBounds = mRECT.GetCentredInside(26.f, 26.f);
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const int pan = static_cast<int>(std::round((GetValue() * 2. - 1.) * 100.));
    const std::string value = pan == 0 ? "C" : (pan < 0 ? "L" : "R") + std::to_string(std::abs(pan));
    const IText text(11.5f, GetColor(kX1), "Josefin-Bold");
    g.DrawText(text, "PAN", mRECT.GetFromLeft(35.f));
    g.DrawText(text, value.c_str(), mRECT.GetFromRight(35.f));
    DrawWidget(g);
  }

  void DrawWidget(IGraphics& g) override
  {
    const float widgetRadius = GetRadius() * 0.73f;
    const auto knobRect = mWidgetBounds.GetCentredInside(mWidgetBounds.W(), mWidgetBounds.W());
    const float cx = knobRect.MW(), cy = knobRect.MH();
    const float angle = mAngle1 + (static_cast<float>(GetValue()) * (mAngle2 - mAngle1));

    const IColor accent = GetColor(mMouseIsOver ? kX3 : kX1);

    if (mMouseIsOver)
      g.FillCircle(accent.WithOpacity(0.15f), cx, cy, widgetRadius + 3.f);

    // Subtle outer ring matches the lane accent without a heavy disc fill.
    g.DrawCircle(accent.WithOpacity(mMouseIsOver ? 0.85f : 0.35f), cx, cy, widgetRadius - 0.5f, nullptr,
                 mMouseIsOver ? 1.75f : 1.f);
    DrawIndicatorTrack(g, angle, cx + 0.5f, cy, widgetRadius);

    float data[2][2];
    RadialPoints(angle, cx, cy, mInnerPointerFrac * widgetRadius, mInnerPointerFrac * widgetRadius, 2, data);
    g.PathCircle(data[1][0], data[1][1], 3.f);
    g.PathFill(IPattern::CreateRadialGradient(
                 data[1][0], data[1][1], 4.0f, {{accent, 0.f}, {accent, 0.8f}, {COLOR_TRANSPARENT, 1.0f}}),
               {}, &mBlend);
    g.DrawCircle(COLOR_BLACK.WithOpacity(0.4f), data[1][0], data[1][1], 3.f, &mBlend);

    if (IsSelectedForKeyboard())
      g.DrawCircle(accent.WithOpacity(0.8f), cx, cy, widgetRadius + 5.f, nullptr, 1.5f);
  }
};
// Layered "modern amp-sim" dial: drop shadow, metallic top-lit body, a hugging
// value-arc ring with an active-lane glow, tick nubs, and an accent pointer.
// Drop-in for NAMKnobControl - same interaction, keyboard nudge, exact entry and
// selection ring; only the widget rendering changes. Lane identity rides on the
// style's kX1/kX3 colours (gold = MAIN, teal = SUPPORT).
class VoLumDialKnobControl : public NAMKnobControl
{
public:
  VoLumDialKnobControl(const IRECT& bounds, int paramIdx, const char* label, const IVStyle& style, IBitmap bitmap)
  : NAMKnobControl(bounds, paramIdx, label, style, bitmap)
  {
  }

  void DrawWidget(IGraphics& g) override
  {
    const auto knobRect = mWidgetBounds.GetCentredInside(mWidgetBounds.W(), mWidgetBounds.W());
    const float cx = knobRect.MW(), cy = knobRect.MH();
    const float R = knobRect.W() * 0.5f;
    const float bodyR = R - 5.f;
    const float arcR = R - 2.f;
    const float angle = mAngle1 + (static_cast<float>(GetValue()) * (mAngle2 - mAngle1));
    const bool active = mMouseIsOver || IsSelectedForKeyboard();
    const IColor accent = GetColor(kX1);
    const IColor accentHi = GetColor(kX3);

    // (1) Tick nubs around the travel range (longer/brighter at the cardinal marks).
    const int kTicks = 11;
    for (int i = 0; i < kTicks; ++i)
    {
      const float t = mAngle1 + (mAngle2 - mAngle1) * (static_cast<float>(i) / (kTicks - 1));
      const bool major = (i % 5 == 0);
      const bool passed = t <= angle + 0.5f;
      float pts[2][2];
      RadialPoints(t, cx, cy, R - (major ? 1.5f : 0.5f), R + (major ? 2.0f : 1.0f), 2, pts);
      g.DrawLine(passed ? accent.WithOpacity(0.9f) : IColor(70, 200, 162, 78), pts[0][0], pts[0][1], pts[1][0],
                 pts[1][1], &mBlend, major ? 1.4f : 1.0f);
    }

    // (2) Value-arc track + filled arc (soft glow behind it when the dial is active).
    g.DrawArc(IColor(46, 200, 162, 78), cx, cy, arcR, mAngle1, mAngle2, &mBlend, 2.0f);
    if (active)
      g.DrawArc(accentHi.WithOpacity(0.28f), cx, cy, arcR, mAngle1, angle, &mBlend, 6.0f);
    g.DrawArc(active ? accentHi : accent, cx, cy, arcR, mAngle1, angle, &mBlend, 2.6f);

    // (3) Metallic body cap: drop shadow, top-lit radial gradient, accent rim + inner sheen.
    // (The control's square kBG is transparent so this cap sits directly on the panel.)
    g.FillCircle(IColor(150, 0, 0, 0), cx, cy + 1.5f, bodyR);
    g.PathCircle(cx, cy, bodyR);
    g.PathFill(IPattern::CreateRadialGradient(
      cx, cy - bodyR * 0.45f, bodyR * 1.55f,
      {{IColor(255, 60, 60, 73), 0.f}, {IColor(255, 31, 31, 41), 0.55f}, {IColor(255, 15, 15, 21), 1.f}}));
    g.DrawCircle(accent.WithOpacity(active ? 0.7f : 0.4f), cx, cy, bodyR, &mBlend, 1.2f);
    g.DrawCircle(IColor(34, 255, 255, 255), cx, cy, bodyR - 1.5f, &mBlend, 1.f);

    // (4) Pointer: accent line from the cap centre out to a bright dot.
    float pdot[2][2];
    RadialPoints(angle, cx, cy, bodyR * 0.26f, bodyR * 0.86f, 2, pdot);
    g.DrawLine(active ? accentHi : accent, pdot[0][0], pdot[0][1], pdot[1][0], pdot[1][1], &mBlend, 2.4f);
    g.FillCircle(active ? accentHi : accent, pdot[1][0], pdot[1][1], 2.6f);
    g.DrawCircle(COLOR_BLACK.WithOpacity(0.4f), pdot[1][0], pdot[1][1], 2.6f, &mBlend);

    // (5) Keyboard selection ring.
    if (IsSelectedForKeyboard())
      g.DrawCircle(accent.WithOpacity(0.85f), cx, cy, R + 3.f, nullptr, 1.5f);
  }
};

// kBG transparent (same reason as volumKnobStyle): the slide-switch pill sits on the
// panel gradient instead of on a lighter (17,17,24) control-background square.
const IVStyle volumToggleStyle =
  volumStyle.WithShowLabel(false).WithShowValue(false).WithDrawFrame(false).WithWidgetFrac(1.0f).WithColor(
    EVColor::kBG, COLOR_TRANSPARENT);
/** Settings overlay: flat controls on top of VoLumSettingsBackdropControl (no “patch” panels). */
const IVStyle volumSettingsStyle = volumStyle.WithDrawFrame(false)
                                     .WithDrawShadows(false)
                                     .WithColor(EVColor::kBG, COLOR_TRANSPARENT)
                                     .WithColor(EVColor::kFR, kGold.WithOpacity(0.22f))
                                     .WithColor(EVColor::kHL, kGold.WithOpacity(0.12f));
const IVStyle volumSettingsRadioStyle =
  volumSettingsStyle.WithShowLabel(false)
    .WithColor(EVColor::kON, kGold)
    .WithColor(EVColor::kOFF, kGold.WithOpacity(0.14f))
    .WithColor(EVColor::kX1, kGoldBright.WithOpacity(0.95f))
    // IVRadioButtonControl / IVTabSwitchControl draw option text with valueText (not labelText).
    .WithValueText(IText(14.f, kGoldBright, "Josefin-Bold", EAlign::Near, EVAlign::Middle))
    // Short stack rect in NAMSettingsPageControl; use full rect so three rows stay tight.
    .WithWidgetFrac(1.0f);

EMsgBoxResult _ShowMessageBox(iplug::igraphics::IGraphics* pGraphics, const char* str, const char* caption,
                              EMsgBoxType type)
{
#ifdef OS_MAC
  // macOS is backwards?
  return pGraphics->ShowMessageBox(caption, str, type);
#else
  return pGraphics->ShowMessageBox(str, caption, type);
#endif
}

const std::string kCalibrateInputParamName = "CalibrateInput";
const bool kDefaultCalibrateInput = false;
const std::string kInputCalibrationLevelParamName = "InputCalibrationLevel";
const double kDefaultInputCalibrationLevel = 12.0;

// Support-amp dropdown row codes: factory amps use their 0-based index; custom
// amps are offset by this base so the select callback can tell them apart.
constexpr int kVolumCustomSupportBase = 10000;

// Which build wrote a diagnostic log line. Standalone and plugin instances share one
// log file, and "which one was running" is usually the first question.
#if defined(APP_API)
constexpr const char* kVolumDiagApiName = "standalone";
#elif defined(VST3_API)
constexpr const char* kVolumDiagApiName = "vst3";
#elif defined(AU_API) || defined(AUv3_API)
constexpr const char* kVolumDiagApiName = "au";
#else
constexpr const char* kVolumDiagApiName = "plugin";
#endif


NeuralAmpModeler::NeuralAmpModeler(const InstanceInfo& info)
: VolumHostBase(info, MakeConfig(kNumParams, kNumPresets))
{
  volum::diag::Log::Instance().Open(volum::VolumDiagLogFilePath());
  VOLUM_LOG("startup", std::string("VoLum ") + PLUG_VERSION_STR + " (" + kVolumDiagApiName + ") instance created");
  _InitToneStack();
  mDspGraveyard.reserve(volum::dsp_staging::kDspGraveyardCapacity);
  mIrGraveyard.reserve(volum::dsp_staging::kDspGraveyardCapacity);
  nam::activations::Activation::enable_fast_tanh();
  GetParam(kInputLevel)->InitGain("Input", 0.0, -20.0, 20.0, 0.1);
  GetParam(kToneBass)->InitDouble("Bass", 5.0, 0.0, 10.0, 0.1);
  GetParam(kToneMid)->InitDouble("Middle", 5.0, 0.0, 10.0, 0.1);
  GetParam(kToneTreble)->InitDouble("Treble", 5.0, 0.0, 10.0, 0.1);
  GetParam(kOutputLevel)->InitGain("Output", 0.0, -40.0, 10.0, 0.1);
  _SetMuteFloorDbDisplay(GetParam(kOutputLevel));
  GetParam(kNoiseGateThreshold)->InitGain("Threshold", -80.0, -100.0, 0.0, 0.1);
  GetParam(kNoiseGateActive)->InitBool("NoiseGateActive", true);
  GetParam(kEQActive)->InitBool("ToneStack", true);
  GetParam(kOutputMode)
    ->InitEnum("OutputMode", volum::kOutputModeDefault,
               {volum::kOutputModeLabels[0], volum::kOutputModeLabels[1], volum::kOutputModeLabels[2]});
#ifdef APP_API
  GetParam(kIRToggle)->InitBool("IRToggle", false);
#else
  GetParam(kIRToggle)->InitBool("IRToggle", true);
#endif

  // Delay (effect-staging order: Digital, Analog, Reverse)
  GetParam(kDelayActive)->InitBool("DelayActive", false);
  GetParam(kDelayTime)->InitDouble("DelayTime", 320.0, 10.0, 2000.0, 1.0, "ms");
  GetParam(kDelayFeedback)->InitDouble("DelayFeedback", 0.35, 0.0, 0.99, 0.01);
  GetParam(kDelayMix)->InitDouble("DelayMix", 0.28, 0.0, 1.0, 0.01);
  GetParam(kDelayMode)->InitEnum("DelayMode", volum::kVoLumDelayModeDigital, {"Digital", "Analog", "Reverse"});
  GetParam(kDelayTone)->InitDouble("DelayTone", 0.5, 0.0, 1.0, 0.01);
  GetParam(kDelayAge)->InitDouble("DelayAge", 0.0, 0.0, 1.0, 0.01);
  GetParam(kDelayPingPong)->InitBool("DelayPingPong", false);

  // Reverb (effect-staging order: Hall, Plate, Oktaverb)
  GetParam(kReverbActive)->InitBool("ReverbActive", false);
  GetParam(kReverbMix)->InitDouble("ReverbMix", 0.20, 0.0, 1.0, 0.01);
  GetParam(kReverbDecay)->InitDouble("ReverbDecay", 2.5, 0.1, 10.0, 0.1, "s");
  GetParam(kReverbTone)->InitDouble("ReverbTone", 5.0, 0.0, 10.0, 0.1);
  GetParam(kReverbPreDelay)->InitDouble("ReverbPreDelay", 10.0, 0.0, 200.0, 1.0, "ms");
  GetParam(kReverbShimmer)->InitDouble("ReverbShimmer", 0.0, 0.0, 1.0, 0.01);
  GetParam(kReverbMode)->InitEnum("ReverbMode", volum::kVoLumReverbModeHall, {"Hall", "Plate", "Oktaverb"});
  // Oktaverb-only sub-toggle.
  GetParam(kReverbSubMode)->InitEnum("ReverbSubMode", 1, {"Halo", "Shimmer", "Bloom"});

  // Tremolo (POST) - third POST pedal, runs last after Reverb. Defaults voice the
  // default voice: slow, deep Optical throb at a moderate wet blend.
  GetParam(kTremoloActive)->InitBool("TremoloActive", false);
  GetParam(kTremoloMode)->InitEnum("TremoloMode", volum::kVoLumTremoloModeOptical, {"Optical", "Bias", "Harmonic"});
  GetParam(kTremoloRate)->InitDouble("TremoloRate", 3.0, 0.1, 20.0, 0.1, "Hz");
  GetParam(kTremoloDepth)->InitDouble("TremoloDepth", 0.85, 0.0, 1.0, 0.01);
  GetParam(kTremoloShape)->InitDouble("TremoloShape", 0.0, 0.0, 1.0, 0.01);
  GetParam(kTremoloMix)->InitDouble("TremoloMix", 0.60, 0.0, 1.0, 0.01);
  GetParam(kTremoloCrossover)->InitDouble("TremoloCrossover", 800.0, 200.0, 2000.0, 10.0, "Hz");
  GetParam(kTremoloSync)->InitBool("TremoloSync", false);
  GetParam(kTremoloDivision)
    ->InitEnum("TremoloDivision", volum::kVoLumTremoloDivisionDefault,
               {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"});

  // Reserved legacy boost params. Keep them initialized for old chunks even though PRE captures replaced this block.
  GetParam(kBoostActive)->InitBool("BoostActive", false);
  GetParam(kBoostDrive)->InitDouble("BoostDrive", 4.5, 0.0, 10.0, 0.1);
  GetParam(kBoostTone)->InitDouble("BoostTone", 6.0, 0.0, 10.0, 0.1);
  GetParam(kBoostLevel)->InitDouble("BoostLevel", 0.0, -20.0, 20.0, 0.1, "dB");

  // PRE pedalboard
  GetParam(kPreCompActive)->InitBool("PreCompActive", false);
  GetParam(kPreCompAmount)->InitDouble("PreCompAmount", 3.0, 0.0, 10.0, 0.1);
  GetParam(kPreCompRatio)->InitDouble("PreCompRatio", 4.0, 1.0, 20.0, 0.1);
  GetParam(kPreCompAttack)->InitDouble("PreCompAttack", 4.0, 0.1, 30.0, 0.1, "ms");
  GetParam(kPreCompRelease)->InitDouble("PreCompRelease", 120.0, 20.0, 800.0, 1.0, "ms");
  GetParam(kPreCompMix)->InitDouble("PreCompMix", 1.0, 0.0, 1.0, 0.01);
  GetParam(kPreCompLevel)->InitDouble("PreCompLevel", 0.0, -20.0, 20.0, 0.1, "dB");
  _SetMuteFloorDbDisplay(GetParam(kPreCompLevel));
  // PRE Pitch pedal (Transpose / Octaver), inserted at the very front of the PRE chain.
  GetParam(kPrePitchActive)->InitBool("PrePitchActive", false);
  GetParam(kPrePitchMode)->InitEnum("PrePitchMode", volum::kVoLumPitchModeDefault, {"Transpose", "Octaver"});
  GetParam(kPrePitchSemitones)
    ->InitDouble("PrePitchSemitones", volum::kVoLumPitchSemitonesDefault, -12.0, 7.0, 1.0, "st");
  GetParam(kPrePitchMix)->InitDouble("PrePitchMix", 1.0, 0.0, 1.0, 0.01);
  GetParam(kPrePitchOctDown)->InitDouble("PrePitchOctDown", 0.8, 0.0, 1.0, 0.01);
  GetParam(kPrePitchOctUp)->InitDouble("PrePitchOctUp", 0.0, 0.0, 1.0, 0.01);
  GetParam(kPrePitchDry)->InitDouble("PrePitchDry", 1.0, 0.0, 1.0, 0.01);
  GetParam(kPrePitchVoicing)->InitEnum("PrePitchVoicing", volum::kVoLumPitchVoicingModern, {"Vintage", "Modern"});
  GetParam(kPrePitchLevel)->InitDouble("PrePitchLevel", 0.0, -20.0, 20.0, 0.1, "dB");
  _SetMuteFloorDbDisplay(GetParam(kPrePitchLevel));
  GetParam(kPrePitchTransChar)
    ->InitEnum("PrePitchTransChar", volum::kVoLumPitchCharacterInstant, {"Drop", "Instant", "Poly"});
  // Delay tempo sync (reuses the Tremolo division table so both pedals snap to
  // the same musical grid). When off, the free-running Time knob (ms) is used.
  GetParam(kDelaySync)->InitBool("DelaySync", false);
  GetParam(kDelayDivision)
    ->InitEnum("DelayDivision", volum::kVoLumTremoloDivisionDefault,
               {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"});

  // Chorus (POST) - first POST pedal, runs before Delay. Ships bypassed on the
  // default voice with that voice's knob row. All five knobs are 0..1;
  // VoLumChorus maps them per mode.
  const auto& chorusDefaults = volum::kVoLumChorusModeDefaults[volum::kVoLumChorusModeDefault];
  GetParam(kChorusActive)->InitBool("ChorusActive", false);
  GetParam(kChorusMode)
    ->InitEnum("ChorusMode", volum::kVoLumChorusModeDefault, {"Classic", "Warped", "Clear", "Ensemble"});
  GetParam(kChorusRate)->InitDouble("ChorusRate", chorusDefaults.rate, 0.0, 1.0, 0.01);
  GetParam(kChorusDepth)->InitDouble("ChorusDepth", chorusDefaults.depth, 0.0, 1.0, 0.01);
  GetParam(kChorusTone)->InitDouble("ChorusTone", chorusDefaults.tone, 0.0, 1.0, 0.01);
  GetParam(kChorusWidth)->InitDouble("ChorusWidth", chorusDefaults.width, 0.0, 1.0, 0.01);
  GetParam(kChorusMix)->InitDouble("ChorusMix", chorusDefaults.mix, 0.0, 1.0, 0.01);
  GetParam(kPreNam1Active)->InitBool("PreNam1Active", false);
  GetParam(kPreNam1Capture)->InitDouble("PreNam1Capture", 0.0, 0.0, 127.0, 1.0);
  GetParam(kPreNam1Gain)->InitDouble("PreNam1Gain", 0.0, -20.0, 20.0, 0.1, "dB");
  GetParam(kPreNam1Bass)->InitDouble("PreNam1Bass", 5.0, 0.0, 10.0, 0.1);
  GetParam(kPreNam1Mid)->InitDouble("PreNam1Mid", 5.0, 0.0, 10.0, 0.1);
  GetParam(kPreNam1MidFreq)->InitDouble("PreNam1MidFreq", 650.0, 150.0, 2500.0, 10.0, "Hz");
  GetParam(kPreNam1Treble)->InitDouble("PreNam1Treble", 5.0, 0.0, 10.0, 0.1);
  GetParam(kPreNam1Level)->InitDouble("PreNam1Level", 0.0, -20.0, 20.0, 0.1, "dB");
  _SetMuteFloorDbDisplay(GetParam(kPreNam1Level));
  GetParam(kPreNam2Active)->InitBool("PreNam2Active", false);
  GetParam(kPreNam2Capture)->InitDouble("PreNam2Capture", 0.0, 0.0, 127.0, 1.0);
  GetParam(kPreNam2Gain)->InitDouble("PreNam2Gain", 0.0, -20.0, 20.0, 0.1, "dB");
  GetParam(kPreNam2Bass)->InitDouble("PreNam2Bass", 5.0, 0.0, 10.0, 0.1);
  GetParam(kPreNam2Mid)->InitDouble("PreNam2Mid", 5.0, 0.0, 10.0, 0.1);
  GetParam(kPreNam2MidFreq)->InitDouble("PreNam2MidFreq", 650.0, 150.0, 2500.0, 10.0, "Hz");
  GetParam(kPreNam2Treble)->InitDouble("PreNam2Treble", 5.0, 0.0, 10.0, 0.1);
  GetParam(kPreNam2Level)->InitDouble("PreNam2Level", 0.0, -20.0, 20.0, 0.1, "dB");
  _SetMuteFloorDbDisplay(GetParam(kPreNam2Level));

  GetParam(kVoLumAmpeteRig)
    ->InitEnum("RigFile", 0,
               {volum::kAmpeteFiles[0], volum::kAmpeteFiles[1], volum::kAmpeteFiles[2], volum::kAmpeteFiles[3],
                volum::kAmpeteFiles[4], volum::kAmpeteFiles[5], volum::kAmpeteFiles[6], volum::kAmpeteFiles[7],
                volum::kAmpeteFiles[8], volum::kAmpeteFiles[9], volum::kAmpeteFiles[10], volum::kAmpeteFiles[11],
                volum::kAmpeteFiles[12], volum::kAmpeteFiles[13], volum::kAmpeteFiles[14], volum::kAmpeteFiles[15]});
  GetParam(kDualAmpActive)->InitBool("DualAmpActive", false);
  // Default to Custom (per-lane PAN) since the UI no longer surfaces STACK / L-R presets.
  // The enum + values are retained so existing chunks deserialise without migration.
  GetParam(kDualAmpRoute)->InitEnum("DualAmpRoute", 2, {"STACK", "L/R", "CUSTOM"});
  GetParam(kMainAmpPan)->InitDouble("MainAmpPan", 0.0, -1.0, 1.0, 0.01);
  GetParam(kSupportAmpIdx)->InitDouble("SupportAmp", -1.0, -1.0, static_cast<double>(volum::kAmpCount - 1), 1.0);
  GetParam(kSupportSpeakerIdx)->InitDouble("SupportSpeaker", 3.0, 0.0, 3.0, 1.0);
  GetParam(kSupportChannelIdx)->InitDouble("SupportChannel", 0.0, 0.0, 127.0, 1.0);
  GetParam(kSupportInputLevel)->InitGain("SupportInput", 0.0, -20.0, 20.0, 0.1);
  GetParam(kSupportNoiseGateThreshold)->InitGain("SupportThreshold", -80.0, -100.0, 0.0, 0.1);
  GetParam(kSupportToneBass)->InitDouble("SupportBass", 5.0, 0.0, 10.0, 0.1);
  GetParam(kSupportToneMid)->InitDouble("SupportMiddle", 5.0, 0.0, 10.0, 0.1);
  GetParam(kSupportToneTreble)->InitDouble("SupportTreble", 5.0, 0.0, 10.0, 0.1);
  GetParam(kSupportOutputLevel)->InitGain("SupportOutput", volum::kDualAmpDefaultLaneLevelDb, -40.0, 10.0, 0.1);
  _SetMuteFloorDbDisplay(GetParam(kSupportOutputLevel));
  GetParam(kSupportNoiseGateActive)->InitBool("SupportNoiseGateActive", true);
  GetParam(kSupportEQActive)->InitBool("SupportToneStack", true);
  GetParam(kSupportAmpPan)->InitDouble("SupportAmpPan", 0.0, -1.0, 1.0, 0.01);
#ifdef APP_API
  GetParam(kSupportIRToggle)->InitBool("SupportIRToggle", false);
#else
  GetParam(kSupportIRToggle)->InitBool("SupportIRToggle", true);
#endif
  GetParam(kCalibrateInput)->InitBool(kCalibrateInputParamName.c_str(), kDefaultCalibrateInput);
  GetParam(kInputCalibrationLevel)
    ->InitDouble(kInputCalibrationLevelParamName.c_str(), kDefaultInputCalibrationLevel, -60.0, 60.0, 0.1, "dBu");
  GetParam(kMasterVolume)
    ->InitGain(volum::kMasterVolumeParamName, volum::kMasterVolumeDefaultDb, volum::kMasterVolumeMinDb,
               volum::kMasterVolumeMaxDb, 0.1);
  _SetMuteFloorDbDisplay(GetParam(kMasterVolume));
  GetParam(kMasterMute)->InitBool(volum::kMasterMuteParamName, false);

  mNoiseGateTrigger.AddListener(&mNoiseGateGain);
  mSupportNoiseGateTrigger.AddListener(&mSupportNoiseGateGain);

  {
    auto root = volum::FindRigsRootDirectory();
    if (!root.empty())
      mVolumRigsRoot = volum::content::PathToUtf8(root);
    VOLUM_LOG("startup", mVolumRigsRoot.empty() ? std::string("rigs root: none found")
                                                : "rigs root: " + mVolumRigsRoot
                                                    + (volum::IsCompleteRigsRoot(root) ? "" : " (no pedal captures)"));
    mVolumFactoryPresets = volum::FactoryPresetsOrFallback(volum::LoadFactoryPresets(volum::FindFactoryPresetsFile()));
    // 1.2.0: bind + load the all-format custom-content library (F5-F8). The base
    // dir is VoLum-owned and writable from standalone/VST3/AU; fall back to a
    // content/ folder beside the rigs tree if the OS path cannot be resolved.
    {
      auto contentDir = volum::VolumContentDir();
      if (contentDir.empty() && !mVolumRigsRoot.empty())
        contentDir = volum::content::PathFromUtf8(mVolumRigsRoot) / "content";
#ifndef NDEBUG
      // Debug-only, opt-in screenshot/test seeding: VOLUM_SEED_CUSTOM_AMPS=N
      // sandboxes the content store in a fresh temp dir and seeds N custom amps
      // so the local screenshot harness (win-screenshot.ps1) can reach states
      // that only appear once the amp library overflows (custom rows + sidebar
      // scrollbar). It NEVER touches the user's real content store and is
      // compiled out of release builds. See backlog/Q4-screenshot-harness-*.
      int volumSeedCustomAmps = 0;
      if (const char* seed = std::getenv("VOLUM_SEED_CUSTOM_AMPS"); seed && seed[0])
        volumSeedCustomAmps = std::atoi(seed);
      if (volumSeedCustomAmps > 0)
      {
        std::error_code seedEc;
        const auto sandbox = std::filesystem::temp_directory_path(seedEc)
                             / ("volum-seed-"
                                + std::to_string(static_cast<unsigned long long>(
                                  std::chrono::steady_clock::now().time_since_epoch().count())));
        if (!seedEc)
        {
          std::filesystem::create_directories(sandbox, seedEc);
          contentDir = sandbox; // redirect the whole session to the sandbox
        }
      }
#endif
      if (!contentDir.empty())
      {
        volum::content::GlobalContentStore().SetBaseDir(contentDir);
        // EnsureLoaded, not Load: the store is process-global, so a second track's
        // constructor re-reading the file used to wipe a live sibling's unflushed
        // catalog - an import or a preset that had not reached disk yet simply
        // disappeared, and the next save persisted the version without it.
        volum::content::GlobalContentStore().EnsureLoaded();
        // One-time: a library that never stored a PLAY board starts with five
        // Factory Sounds. Whichever format opens the machine library first fills it.
        // Before any other save: every write stores the key, even as [].
        volum::content::GlobalContentStore().PrefillMidiSoundMapOnce(
          volum::PlayPrefillAssignments(mVolumFactoryPresets));
        // One-time: auto-normalize the trim of any pre-1.2.1 IR (no stored trim)
        // so previously-imported custom IRs stop landing ~18 dB below stock cabs.
        _VolumMigrateIrTrims();
      }
#ifndef NDEBUG
      if (volumSeedCustomAmps > 0)
        for (int i = 0; i < volumSeedCustomAmps; ++i)
          volum::custom::AddCustomAmp("Seed Amp " + std::to_string(i + 1), i);
#endif
    }
    // F5: let the preset bridge capture/apply real live settings and act on the
    // focused amp's bank.
    _VolumInstallPresetHooks();
    _VolumSyncPresetOwner();
    _VolumLoadSettingsFromFile();
    _VolumRestoreFromSettings(mVolumAmpIdx);
    _VolumApplyLiveLockSnapshots();
    _VolumRefreshPrePedalCaptures();
    _VolumRefreshChannels();
    _VolumRefreshSupportChannels();
    mVolumNeedsLoad.store(true);
    mVolumInitComplete = true;
    _VolumStartLoader();
  }

  mMakeGraphicsFunc = [&]() {

#ifdef OS_IOS
    auto scaleFactor = GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT) * 0.85f;
#else
    auto scaleFactor = 1.0f;
#endif

    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, scaleFactor);
  };

  mLayoutFunc = [this](IGraphics* pGraphics) { _BuildVoLumLayout(pGraphics); };
}

NeuralAmpModeler::~NeuralAmpModeler()
{
  _VolumStopLoader();

  // The preset bridge's capture/apply hooks are process-global and hold a raw
  // `this`. Every preset operation re-claims them (see _VolumClaimPresetOps), so a
  // live instance can never be routed through a dead one - but leaving a destroyed
  // object behind them is still a loaded gun for any future call site that forgets
  // to claim. A no-op if another instance has claimed them since.
  volum::custom::ClearPresetHooksIfOwnedBy(this);

  _VolumSaveCurrentToSettings();
#ifdef APP_API
  _VolumSaveSettingsToFile(volum::kMachineSettingsFinalLockMs);
  mVolumSettingsDirty = false;
  VolumDebounceFor(this).settings.markWritten(VolumWriteNowMs());
#else
  // Plugin formats deliberately don't rewrite the shared per-amp
  // volum-settings.json from every instance (instances would fight over it),
  // but a focused custom amp's scene lives in the content library, so flush it
  // on teardown too - covers a host quit that tears down instances without a
  // preceding SerializeState. No-op when no custom amp is focused / no base dir.
  if (mVolumCustomMainIdx >= 0)
    volum::content::GlobalContentStore().Save();
#endif
  // Calibration defaults were never flushed on quit before debouncing; keep them
  // synchronous here so a pending edit is not lost in the quiet window.
  if (mVolumCalibrationDefaultsDirty)
  {
    mVolumCalibrationDefaultsDirty = false;
    _VolumSaveCalibrationDefaults(volum::kMachineSettingsFinalLockMs);
  }
  // A Lite / Animate / calibration key an earlier busy lock left queued.
  _VolumFlushMachineKeys(volum::kMachineSettingsFinalLockMs);
  VolumForgetWriteDebounce(this);
  _DeallocateIOPointers();
}

void NeuralAmpModeler::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const size_t numChannelsExternalIn = (size_t)NInChansConnected();
  const size_t numChannelsExternalOut = (size_t)NOutChansConnected();
  const size_t numChannelsInternal = kNumChannelsInternal;
  const size_t numFrames = (size_t)nFrames;
  // VoLum: OnReset is re-preparing the chain on another thread (AUv2). Never wait for it.
  const auto resetLock = mResetExclusion.TryBeginBlock();
  if (!resetLock.owns_lock())
  {
    volum::process_io::ClearBuffers(outputs, numFrames, numChannelsExternalOut);
    return;
  }
  const double sampleRate = GetSampleRate();

  // Host grew past the off-thread reserve, or OnReset has not run yet.
  if (!volum::dsp_staging::AudioBlockFitsReserve(nFrames, mReservedAudioBlockSize))
  {
    volum::dsp_staging::CopyOrSilenceExternalBlock(
      inputs, outputs, nFrames, static_cast<int>(numChannelsExternalIn), static_cast<int>(numChannelsExternalOut));
    return;
  }

  // Disable floating point denormals
  std::fenv_t fe_state;
  std::feholdexcept(&fe_state);
  disable_denormals();

  _PrepareBuffers(numChannelsInternal, numFrames);
  // Input is collapsed to mono in preparation for the NAM.
  _ProcessInput(inputs, numFrames, numChannelsExternalIn, numChannelsInternal);

  // Tuner reads from mono input (post-gain, pre-NAM)
  mTunerDSP.Process(mInputPointers[0], nFrames);
  _ApplyDSPStaging();
  sample** preAmpPointers = mInputPointers;
  const bool haveMainModel = (mModel != nullptr);
  const bool noiseGateActive = GetParam(kNoiseGateActive)->Value();
  const bool toneStackActive = GetParam(kEQActive)->Value();
  const bool dualAmpActive = GetParam(kDualAmpActive)->Bool();
  // Not GetParam(kSupportAmpIdx) >= 0: a custom (library) SUPPORT partner has no
  // factory index and deliberately parks that param at -1, so testing it here made
  // the whole custom dual-amp lane silent - the model loaded and the UI showed it
  // while the plan refused to run it. mVolumSupportSelected is maintained by
  // _VolumRequestSupportModelLoad, which owns that decision for both lanes.
  const bool supportAmpSelected = mVolumSupportSelected.load(std::memory_order_relaxed);
  const bool haveSupportModel = volum::HaveSelectedSupportModel(supportAmpSelected, mSupportModel != nullptr);
  const bool supportToneStackActive = GetParam(kSupportEQActive)->Bool();
  const bool preNamActive[2] = {GetParam(kPreNam1Active)->Bool(), GetParam(kPreNam2Active)->Bool()};
  const bool havePreNam[2] = {mPreModel[0] != nullptr, mPreModel[1] != nullptr};
  // A lane whose IR removal is deferred keeps convolving until the replacement cab
  // capture goes live, even though its toggle is already off in the UI.
  const bool irActive = volum::dsp_staging::IrConvolutionActive(
    GetParam(kIRToggle)->Bool(), mVolumDeferredRemoveIR.load(std::memory_order_relaxed));
  const bool supportIrActive = volum::dsp_staging::IrConvolutionActive(
    GetParam(kSupportIRToggle)->Bool(), mVolumDeferredRemoveSupportIR.load(std::memory_order_relaxed));
  const auto processingPlan = volum::MakeProcessingPlan(
    haveMainModel, noiseGateActive, toneStackActive, irActive, mIR != nullptr, GetParam(kPreCompActive)->Bool(),
    preNamActive, havePreNam, GetParam(kDelayActive)->Bool(), GetParam(kReverbActive)->Bool(), mTunerDSP.IsActive(),
    dualAmpActive, haveSupportModel, supportToneStackActive, supportIrActive, mSupportIR != nullptr,
    GetParam(kPrePitchActive)->Bool(), GetParam(kTremoloActive)->Bool(), GetParam(kChorusActive)->Bool());
  // VoLum: an IR lane's cuts start from silence the next time it convolves.
  if (!processingPlan.runIR)
    mIrShaping.Reset();
  if (!processingPlan.runSupportIR)
    mSupportIrShaping.Reset();
  preAmpPointers = _VolumProcessPreChain(preAmpPointers, processingPlan, numChannelsInternal, nFrames, sampleRate);

  const bool dualScratchReady =
    processingPlan.runDualAmp && volum::dsp_staging::ResizeScratchNoAlloc(mDualMainLaneBuffer, numFrames);
  if (dualScratchReady)
    std::memcpy(mDualMainLaneBuffer.data(), preAmpPointers[0], numFrames * sizeof(sample));

  sample** hpfPointers =
    _VolumProcessMainAmpChain(preAmpPointers, processingPlan, numChannelsInternal, nFrames, sampleRate);
  sample* supportLane = dualScratchReady
                          ? _VolumProcessDualAmpSupportLane(processingPlan, numChannelsInternal, nFrames, sampleRate)
                          : nullptr;

  // Let's get outta here
  // This is where we exit mono for whatever the output requires.
  if (dualScratchReady && supportLane != nullptr
      && volum::dsp_staging::ResizeScratchNoAlloc(mDualMainAlignedBuffer, numFrames)
      && volum::dsp_staging::ResizeScratchNoAlloc(mDualSupportAlignedBuffer, numFrames))
  {
#if defined(APP_API)
    constexpr bool kAppApi = true;
#else
    constexpr bool kAppApi = false;
#endif
    // The route picker UI was removed in favour of per-lane PAN knobs; always use CUSTOM
    // routing regardless of `kDualAmpRoute`. Older user settings/presets shipped with
    // route=STACK (0) as the historical default, which would force constant-power-center for
    // both lanes and ignore PAN — hard-coding CUSTOM here makes the panning behave as the
    // visible knobs imply for every existing state file.
    const auto panGains = volum::MakeDualAmpPanGains(
      volum::DualAmpRoute::Custom, GetParam(kMainAmpPan)->Value(), GetParam(kSupportAmpPan)->Value());
    int mainLatency = 0;
    int supportLatency = 0;
    if (mModel)
      mainLatency = mModel->GetLatency();
    if (mSupportModel)
      supportLatency = mSupportModel->GetLatency();
    const auto latencyComp = volum::MakeDualAmpLatencyCompensation(mainLatency, supportLatency);
    const sample* mainLane = mDualMainLatencyDelay.Process(
      hpfPointers[0], mDualMainAlignedBuffer.data(), numFrames, latencyComp.mainDelaySamples);
    const sample* compensatedSupportLane = mDualSupportLatencyDelay.Process(
      supportLane, mDualSupportAlignedBuffer.data(), numFrames, latencyComp.supportDelaySamples);
    const double supportOutputGain = mSupportPolarityInvert.load() ? -mSupportOutputGain : mSupportOutputGain;
    volum::MergeDualAmpToStereo(mainLane, compensatedSupportLane, outputs, numFrames, numChannelsExternalOut,
                                mOutputGain, supportOutputGain, panGains, kAppApi);
  }
  else
  {
    mDualMainLatencyDelay.Reset();
    mDualSupportLatencyDelay.Reset();
    _ProcessOutput(hpfPointers, outputs, numFrames, numChannelsInternal, numChannelsExternalOut);
  }

  _VolumProcessPostChain(outputs, processingPlan, numChannelsExternalOut, nFrames, sampleRate);

  // Tuner mutes the guitar. The metronome click is summed after this so a
  // click track still plays while the tuner overlay is up.
  if (processingPlan.silenceForTuner)
  {
    for (size_t c = 0; c < numChannelsExternalOut; c++)
      std::memset(outputs[c], 0, numFrames * sizeof(iplug::sample));
  }

  // Global Master Volume & Mute: trims both amp lanes + wet POST tails right
  // before the metronome sum and safety soft-clipper so metronome keeps its
  // own volume and safety clip protects even at +6 dB boost.
  mMasterVolumeDsp.Process(outputs, numChannelsExternalOut, numFrames, GetParam(kMasterVolume)->Value(),
                           GetParam(kMasterMute)->Bool(), sampleRate);

  mMetronomeDSP.Process(outputs, nFrames, static_cast<int>(numChannelsExternalOut));

  const volum::MeterGateStep meterStep =
    volum::StepMeterGate(mVolumEditorOpen.load(std::memory_order_acquire), mVolumMetersRanLastBlock);
  const bool runMeters = meterStep != volum::MeterGateStep::Skip;
  if (meterStep == volum::MeterGateStep::RestartThenRun)
  {
    mInputSender.Restart();
  }

  if (runMeters && processingPlan.runDualAmp)
  {
    double peak = 0.0;
    for (size_t c = 0; c < numChannelsExternalOut; ++c)
      for (size_t s = 0; s < numFrames; ++s)
        peak = std::max(peak, std::abs(static_cast<double>(outputs[c][s])));
    mVolumDualAmpOutputHot.store(peak >= 0.95);
  }
  else
  {
    mVolumDualAmpOutputHot.store(false);
  }

  // Master safety stage: stateless soft clipper at the very end of the chain. Inert below
  // ~+2.9 dBFS knee so musical material is bit-identical; smooth tanh shoulder to ~+6 dBFS
  // ceiling above. Catches user-stacked runaway (hot model + Output gain + heavy POST mix)
  // without coloring normal use. See VoLumMasterSafety.h and design plan.
  bool safetyEngagedThisBlock = false;
  for (size_t c = 0; c < numChannelsExternalOut; ++c)
  {
    iplug::sample* ch = outputs[c];
    for (size_t s = 0; s < numFrames; ++s)
    {
      const double x = static_cast<double>(ch[s]);
      const double y = volum::SoftSafetyClip(x);
      if (!safetyEngagedThisBlock && std::fabs(x) >= 1.4)
        safetyEngagedThisBlock = true;
      ch[s] = static_cast<iplug::sample>(y);
    }
  }
  if (safetyEngagedThisBlock)
  {
    constexpr double kMasterSafetyUiHoldSeconds = 2.5;
    mMasterSafetyHoldSamples = static_cast<int>(std::max(1.0, sampleRate * kMasterSafetyUiHoldSeconds));
  }
  else if (mMasterSafetyHoldSamples > 0)
  {
    mMasterSafetyHoldSamples = std::max(0, mMasterSafetyHoldSamples - static_cast<int>(numFrames));
  }
  mMasterSafetyEngaged.store(mMasterSafetyHoldSamples > 0);

  // Denormals stay flushed through POST and the safety clip. Restoring the host
  // FP environment before the tails was leaving chorus, delay, and reverb to
  // decay in denormal land.
  std::feupdateenv(&fe_state);

  // * Output of input leveling (inputs -> mInputPointers),
  // * Output of output leveling (mOutputPointers -> outputs)
  if (runMeters)
    _UpdateMeters(mInputPointers, outputs, numFrames, numChannelsInternal, numChannelsExternalOut);
}

void NeuralAmpModeler::OnReset()
{
  const auto sampleRate = GetSampleRate();
  const int maxBlockSize = GetBlockSize();
  {
    // VoLum: ProcessBlock outputs silence until this scope ends. No host calls inside it.
    const auto resetLock = mResetExclusion.BeginReset();

    // Tail is because the HPF DC blocker has a decay.
    // 10 cycles should be enough to pass the VST3 tests checking tail behavior.
    // I'm ignoring the model & IR, but it's not the end of the world.
    const int tailCycles = 10;
    SetTailSize(tailCycles * (int)(sampleRate / kDCBlockerFrequency));
    mInputSender.Reset(sampleRate);
    const recursive_linear_filter::HighPassParams highPassParams(sampleRate, kDCBlockerFrequency);
    mHighPass.SetParams(highPassParams);
    mSupportHighPass.SetParams(highPassParams);
    mIrShaping.Reset();
    mSupportIrShaping.Reset();
    mMasterSafetyHoldSamples = 0;
    mMasterSafetyEngaged.store(false);
    mMasterVolumeDsp.Reset(sampleRate, GetParam(kMasterVolume)->Value(), GetParam(kMasterMute)->Bool());
    mVolumOutPeakL.store(0.f, std::memory_order_relaxed);
    mVolumOutPeakR.store(0.f, std::memory_order_relaxed);
    // Cap a deferred IR removal at ~2 seconds of audio, expressed in blocks so the
    // audio thread only has to count. A capture that never loads must not leave the
    // IR convolving forever - that would be a worse artifact than the gap it avoids.
    mVolumDeferredIrMaxBlocks.store(
      std::max(1, static_cast<int>(std::ceil(2.0 * sampleRate / std::max(1, maxBlockSize)))));
    // If there is a model or IR loaded, they need to be checked for resampling.
    const int reservedBlock = volum::dsp_staging::ReservedAudioBlockSize(maxBlockSize);
    _ResetModelAndIR(sampleRate, volum::dsp_staging::NamResetBlockSize(maxBlockSize));
    _VolumPublishLiveLatency();
    mToneStack->Reset(sampleRate, maxBlockSize);
    if (mSupportToneStack)
      mSupportToneStack->Reset(sampleRate, maxBlockSize);
    mDualMainLatencyDelay.Reset();
    mDualSupportLatencyDelay.Reset();
    mDualMainLatencyDelay.Reserve(volum::DualAmpDelayLine<sample>::kLatencyReserve);
    mDualSupportLatencyDelay.Reserve(volum::DualAmpDelayLine<sample>::kLatencyReserve);
    mPrePitchWasActive = false;
    mPreCompWasActive = false;
    for (int i = 0; i < 2; ++i)
      mPreEq[i].Reset(sampleRate, maxBlockSize);
    mPreCompressor.Reset();
    {
      std::lock_guard<std::mutex> lock(mPrePitchMutex);
      mPitch.Configure(sampleRate, maxBlockSize);
      mPitch.Reset();
    }
    const size_t postEffectChannels = std::max<size_t>(1, static_cast<size_t>(NOutChansConnected()));
    // Prepared for the reserve, not the host's reset size: the audio thread then resizes inside capacity.
    const size_t postEffectFrames = static_cast<size_t>(reservedBlock);
    mDelay.Prepare(postEffectChannels, postEffectFrames, sampleRate);
    mReverb.Prepare(postEffectChannels, postEffectFrames, sampleRate);
    mTremolo.Prepare(sampleRate, maxBlockSize, static_cast<int>(postEffectChannels));
    mChorus.Prepare(sampleRate, maxBlockSize, static_cast<int>(postEffectChannels));
    mDelay.Reset();
    mReverb.Reset();
    mTremolo.Reset();
    mChorus.Reset();
    mPostDelayWasActive = false;
    mPostReverbWasActive = false;
    mPostTremoloWasActive = false;
    mPostChorusWasActive = false;
    mPostEffectsClearedForMissingModel = false;
    // Hosts grow the callback without OnReset. Reserve the pitch-sized cap so
    // ProcessBlock can resize within capacity; past that it dry-passes.
    mReservedAudioBlockSize = reservedBlock;
    const size_t reservedT = static_cast<size_t>(reservedBlock);
    mDualMainLaneBuffer.assign(reservedT, 0.0);
    mDualSupportLaneBuffer.assign(reservedT, 0.0);
    mDualMainAlignedBuffer.assign(reservedT, 0.0);
    mDualSupportAlignedBuffer.assign(reservedT, 0.0);
    _PrepareBuffers(kNumChannelsInternal, reservedT);
    // Every DSP object's output buffers get their full-size allocation here, so a host block
    // that grows past the reset size (but inside the reserve) never allocates in ProcessBlock.
    mToneStack->Reserve(static_cast<int>(kNumChannelsInternal), reservedBlock);
    if (mSupportToneStack)
      mSupportToneStack->Reserve(static_cast<int>(kNumChannelsInternal), reservedBlock);
    for (int i = 0; i < 2; ++i)
    {
      mPreEq[i].Reserve(kNumChannelsInternal, reservedT);
      mPreInputGain[i].ReserveOutputs(kNumChannelsInternal, reservedT);
      mPreOutputGain[i].ReserveOutputs(kNumChannelsInternal, reservedT);
    }
    mNoiseGateTrigger.ReserveOutputs(kNumChannelsInternal, reservedT);
    mNoiseGateGain.ReserveOutputs(kNumChannelsInternal, reservedT);
    mNoiseGateGain.ReserveGainReduction(kNumChannelsInternal, reservedT);
    mSupportNoiseGateTrigger.ReserveOutputs(kNumChannelsInternal, reservedT);
    mSupportNoiseGateGain.ReserveOutputs(kNumChannelsInternal, reservedT);
    mSupportNoiseGateGain.ReserveGainReduction(kNumChannelsInternal, reservedT);
    mPreCompressor.ReserveOutputs(kNumChannelsInternal, reservedT);
    mHighPass.ReserveOutputs(kNumChannelsInternal, reservedT);
    mSupportHighPass.ReserveOutputs(kNumChannelsInternal, reservedT);
    mIrShaping.Reserve(kNumChannelsInternal, reservedT);
    mSupportIrShaping.Reserve(kNumChannelsInternal, reservedT);
    if (mIR)
      mIR->ReserveOutputs(kNumChannelsInternal, reservedT);
    if (mSupportIR)
      mSupportIR->ReserveOutputs(kNumChannelsInternal, reservedT);
    mTunerDSP.Reset(sampleRate);
    mMetronomeDSP.Reset(sampleRate);
  }
  _UpdateLatency();
  VOLUM_LOG("audio", "reset: " + std::to_string(static_cast<int>(sampleRate)) + " Hz, block "
                       + std::to_string(maxBlockSize) + ", in " + std::to_string(NInChansConnected()) + " / out "
                       + std::to_string(NOutChansConnected()) + ", plugin latency " + std::to_string(GetLatency())
                       + " samples");
}

void NeuralAmpModeler::ProcessMidiMsg(const IMidiMsg& msg)
{
  if (const auto slot = volum::DecodeMidiSoundRecall(
        msg, mVolumMidiChannel.load(std::memory_order_relaxed), mVolumMidiRecallCc.load(std::memory_order_relaxed)))
    mVolumMidiQueue.Enqueue(*slot);
}

void NeuralAmpModeler::OnIdle()
{
  _VolumApplyPendingModeChanges();

  // Host state restored into an open editor. Only consumed while an editor exists, so
  // a request that arrives with the window closed is still waiting for the OnUIOpen
  // that will run the same applier.
  if (GetUI() && mVolumUiSyncPending.exchange(false))
    _VolumResyncUi();
  _VolumRebindCustomSupportIdx();
  _VolumApplyPendingDualAmpChange();
  if (mVolumSupportChannelsDirty.exchange(false, std::memory_order_acquire))
    _VolumRefreshSupportChannels();
  // Not while a control holds the mouse: the box drops the capture without ending a
  // knob drag's host gesture. A capture that never ends waits only so long.
  if (mVolumPendingLibraryNotice.empty())
    mVolumNoticeDeferral.Reset();
  else if (auto* gfx = GetUI(); gfx && mVolumNoticeDeferral.ShouldShow(gfx->ControlIsCaptured()))
  {
    // Taken before the box opens: it is modal and pumps the timer that calls OnIdle.
    const std::string notice = std::move(mVolumPendingLibraryNotice);
    mVolumPendingLibraryNotice.clear();
    _ShowMessageBox(gfx, notice.c_str(), "VoLum", EMsgBoxType::kMB_OK);
  }

  // Take the audio thread's "a new main model is live" flag once per idle, with or
  // without an editor. It used to be cleared only under GetUI(), so with the window
  // closed every tick rebuilt the filename and wiped a load error before anyone
  // could read it. Taken before the reap below: the audio thread publishes the path
  // and then sets the flag, so the reap that follows commits the path this take
  // belongs to. The take is applied before this idle's failure handler, so a load
  // error reported in the same tick is not wiped, and the footer paints the name
  // that the reap just committed.
  const bool tookNewModel = mNewModelLoadedInDSP.exchange(false);

  // Runs after the sync above so the restore stays the first thing an idle does;
  // freeing a few megabytes can wait a tick, a stale editor cannot.
  _VolumReapAudioThreadRetirees();
  mLatencyRequests.Service(
    [this] { return _ReportedLatencySamples(); }, [this](int latency) { _ApplyReportedLatency(latency); });
  _VolumReanchorCustomMain();
  if (auto* ui = GetUI())
  {
    // The shared text control hides its bounds on commit/cancel but leaves its
    // cursor timer alive. Stop it only after editing, including outside clicks.
    if (auto* entry = ui->GetTextEntryControl(); entry && !entry->EditInProgress())
      entry->SetAnimation(nullptr);
    if (mVolumUiMode == volum::UiMode::Build)
      if (auto* scale = ui->GetControlWithTag(kCtrlTagVoLumAmpList))
        scale->As<VoLumAmpListControl>()->CommitSweep();
  }
  if (mVolumUiMode == volum::UiMode::Play)
  {
    _VolumRefreshPlaySurface();
    if (auto* pGfx = GetUI())
      if (auto* surface = pGfx->GetControlWithTag(kCtrlTagVoLumPlaySurface))
        surface->As<VoLumPlaySurfaceControl>()->Tick();
  }

#if defined(OS_WIN) && defined(APP_API)
  // Keeps the corner grip from growing the window past the monitor it is on.
  volum::ApplyWorkAreaScaleLimit(GetUI());
#endif

  _VolumConsumeUpdateResult();

  if (const auto slot = mVolumMidiQueue.Drain())
  {
    const auto sound = volum::content::ResolveMidiSound(volum::content::GlobalContentStore().reg(), *slot);
    if (sound && _VolumRecallSound(sound->ampId, sound->presetId))
    {
      mVolumLastRecalledPlaySlot = *slot;
      // An open MIDI tab moves its LIVE lamp with the footswitch.
      _VolumRefreshMidiSettingsChrome();
      VOLUM_LOG("midi", "recall slot=" + std::to_string(*slot) + " amp=" + sound->ampId + " preset=" + sound->presetId);
    }
    else
      VOLUM_LOG("midi", "slot=" + std::to_string(*slot) + " has no playable Sound; ignored");
  }

  mInputSender.TransmitData(*this);

  _VolumRefreshLatencyReport();
  _VolumFlushDeferredIrShaping();

  // Push tuner result to UI
  if (mTunerDSP.IsActive())
  {
    if (auto* pGfx = GetUI())
    {
      if (auto* tuner = pGfx->GetControlWithTag(kCtrlTagVoLumTuner))
        tuner->As<VoLumTunerControl>()->SetResult(mTunerDSP.GetResult());
    }
  }

  if (mVolumNeedsLoad.load() && !mVolumIsLoading.load())
  {
    mVolumNeedsLoad.store(false);
    // Consume any pending lite-mode force-reload request: a same-path reload is
    // normally skipped, but a Lite/Full switch must re-stage the main model.
    const bool forceMainReload = mVolumForceMainReload.exchange(false);

    // Capture path on main thread to avoid races with _VolumRefreshChannels
    std::string fileToLoad;
    bool customMainLoad = false;
    if (mVolumCustomMainIdx >= 0)
    {
      // F6: a custom MAIN amp is focused - resolve the manifest .nam for the
      // selected (slot, channel) and stage it from the content library.
      const auto amp = volum::custom::CustomAmpAt(mVolumCustomMainIdx);
      const std::string rel = volum::content::CaptureFileFor(amp, mVolumCustomMainSlot, mVolumCustomMainChannel);
      if (!rel.empty())
      {
        fileToLoad = volum::content::PathToUtf8(volum::content::GlobalContentStore().ResolveStored(rel));
        customMainLoad = true;
      }
      else
      {
        mVolumRequestedMainFile = amp.name;
        mVolumMainLoadError = "LOAD FAILED - custom capture path is missing";
        VOLUM_LOG("model", "MAIN load FAILED: no capture in '" + amp.name + "' for slot "
                             + std::to_string(mVolumCustomMainSlot) + " channel "
                             + std::to_string(mVolumCustomMainChannel));
      }
    }
    else if (mVolumChannelIdx >= 0 && mVolumChannelIdx < (int)mVolumChannelFiles.size())
    {
      namespace fs = std::filesystem;
      const auto rigPath = volum::content::PathFromUtf8(mVolumRigsRoot) / volum::kAmps[mVolumAmpIdx].folderName
                           / mVolumChannelFiles[mVolumChannelIdx];
      fileToLoad = volum::content::PathToUtf8(fs::weakly_canonical(rigPath));
    }

    if (!fileToLoad.empty())
    {
      mVolumRequestedMainFile = volum::content::PathToUtf8(volum::content::PathFromUtf8(fileToLoad).filename());
      if (customMainLoad)
      {
        std::error_code pathError;
        if (!std::filesystem::is_regular_file(volum::content::PathFromUtf8(fileToLoad), pathError) || pathError)
        {
          mVolumMainLoadError = "LOAD FAILED - copied custom capture is missing";
          // The registry still lists this capture, so only the log can say which
          // file went missing under the content library.
          VOLUM_LOG("model", "MAIN load FAILED: capture file missing " + fileToLoad);
          mVolumIsLoading.store(false);
          fileToLoad.clear();
        }
        else if (auto* ui = GetUI(); ui && mVolumUiMode == volum::UiMode::Build)
        {
          if (auto* scale = ui->GetControlWithTag(kCtrlTagVoLumAmpList);
              scale && !scale->As<VoLumAmpListControl>()->CanPreview(volum::content::PathFromUtf8(fileToLoad)))
          {
            mVolumMainLoadError = "LOAD FAILED - invalid custom capture";
            VOLUM_LOG("model", "BUILD preview rejected invalid capture " + fileToLoad);
            fileToLoad.clear();
          }
        }
      }

      if (!fileToLoad.empty())
      {
        mVolumMainLoadError.clear();
        // Custom amps live outside the factory rig tree, so disable the factory
        // sibling-prefetch by passing ampIdx = -1 (the loader skips its scan).
        const int ampIdx = customMainLoad ? -1 : mVolumAmpIdx;
        const std::string rigsRoot = customMainLoad ? std::string() : mVolumRigsRoot;
        if (fileToLoad == mNAMPaths.live.Get() && !forceMainReload)
        {
          mVolumIsLoading.store(false);
        }
        else
        {
          mVolumIsLoading.store(true);
          _VolumQueueMainModelLoad(fileToLoad, ampIdx, rigsRoot);
        }
      }
    }
    else
    {
      mVolumIsLoading.store(false);
    }
  }

  if (mVolumSupportNeedsLoad.load() && !mVolumSupportIsLoading.load())
  {
    mVolumSupportNeedsLoad.store(false);
    _VolumRequestSupportModelLoad();
  }

  for (int slot = 0; slot < 2; ++slot)
  {
    if (mVolumPreNeedsLoad[slot].load() && !mVolumPreIsLoading[slot].load())
    {
      mVolumPreNeedsLoad[slot].store(false);
      _VolumRequestPreNamLoad(slot);
    }
  }

  // Always keep in-memory settings current (OnIdle runs on main thread, params valid)
  if (mVolumInitComplete)
    _VolumSaveCurrentToSettings();

  if (mVolumInitComplete && (mVolumPreLocked || mVolumPostLocked))
  {
    const bool preDirty = mVolumPreLocked && _VolumIsPreDirty();
    const bool postDirty = mVolumPostLocked && _VolumIsPostDirty();
    if (preDirty != mVolumPreLockUiDirty || postDirty != mVolumPostLockUiDirty)
    {
      mVolumPreLockUiDirty = preDirty;
      mVolumPostLockUiDirty = postDirty;
      if (auto* pGfx = GetUI())
        if (auto* tripCtrl = pGfx->GetControlWithTag(kCtrlTagVoLumTriptych))
          tripCtrl->SetDirty(false);
    }
  }
  else
  {
    mVolumPreLockUiDirty = false;
    mVolumPostLockUiDirty = false;
  }

  if (tookNewModel)
  {
    mVolumLastLoadedFile = volum::content::PathToUtf8(volum::content::PathFromUtf8(mNAMPaths.live.Get()).filename());
    // Only the publish this take belongs to clears the error, and it does so
    // before this idle applies a newer failure. A load error that arrives with
    // the editor closed now stays until the editor opens.
    mVolumMainLoadError.clear();
    mVolumModelRefreshPending = true;
  }

  if (mVolumMainLoadFailed.exchange(false))
  {
    mVolumMainLoadError = "LOAD FAILED";
    if (!mVolumRequestedMainFile.empty())
      mVolumMainLoadError += " - " + mVolumRequestedMainFile;
    if (!mVolumLastLoadedFile.empty())
      mVolumMainLoadError += " (still playing " + mVolumLastLoadedFile + ")";
  }

  // Write settings file when dirty (knob/speaker/channel changed), coalesced:
  // 500 ms quiet, or at least every 2 s during a continuous drag.
#ifdef APP_API
  if (mVolumSettingsDirty)
  {
    auto& debounce = VolumDebounceFor(this).settings;
    const double nowMs = VolumWriteNowMs();
    // Paths that only flip the bool (selections outside OnParamChange) still need
    // a dirty timestamp; knob drags already called dirty() on every change.
    if (!debounce.isDirty())
      debounce.dirty(nowMs);
    if (debounce.shouldWrite(nowMs))
    {
      mVolumSettingsDirty = false;
      debounce.markWritten(nowMs);
      // A busy lock: stay dirty, so the debounce retries after the next quiet window.
      if (!_VolumSaveSettingsToFile(volum::kMachineSettingsIdleLockMs))
        mVolumSettingsDirty = true;
    }
  }
#endif
  if (mVolumCalibrationDefaultsDirty)
  {
    auto& debounce = VolumDebounceFor(this).calibration;
    const double nowMs = VolumWriteNowMs();
    if (!debounce.isDirty())
      debounce.dirty(nowMs);
    if (debounce.shouldWrite(nowMs))
    {
      mVolumCalibrationDefaultsDirty = false;
      debounce.markWritten(nowMs);
      _VolumSaveCalibrationDefaults(volum::kMachineSettingsIdleLockMs);
    }
  }
  else if (mVolumMachineSettings.HasPending() && mVolumMachineSettings.RetryDue(VolumWriteNowMs()))
    _VolumFlushMachineKeys(volum::kMachineSettingsIdleLockMs);

  if (auto* pGfx = GetUI())
  {
    const bool masterSafetyActive = mMasterSafetyEngaged.load();
    const float outPeakL = mVolumOutPeakL.exchange(0.f, std::memory_order_relaxed);
    const float outPeakR = mVolumOutPeakR.exchange(0.f, std::memory_order_relaxed);
    if (auto* masterFader = pGfx->GetControlWithTag(kCtrlTagVoLumMasterFader))
      masterFader->As<VoLumMasterFaderControl>()->UpdateMeters(outPeakL, outPeakR, masterSafetyActive);
    if (auto* playMasterFader = pGfx->GetControlWithTag(kCtrlTagVoLumPlayMasterFader))
    {
      float playL = outPeakL;
      float playR = outPeakR;
      if (auto* surface = pGfx->GetControlWithTag(kCtrlTagVoLumPlaySurface))
      {
        auto* ps = surface->As<VoLumPlaySurfaceControl>();
        if (ps->HasFakePeak())
        {
          playL = ps->EffectiveOutPeak();
          playR = std::clamp(playL * 0.94f, 0.f, 1.f);
        }
      }
      playMasterFader->As<VoLumMasterFaderControl>()->UpdateMeters(playL, playR, masterSafetyActive);
    }

    if (auto* footer = pGfx->GetControlWithTag(kCtrlTagVoLumFooter))
    {
      const bool dualActive = GetParam(kDualAmpActive)->Bool();
      if (masterSafetyActive)
      {
        // Master safety took priority because it indicates the actual final-bus is being
        // shaped, which is the louder problem regardless of dual-amp state.
        footer->As<VoLumFooterControl>()->SetStatus("Output safety active - lower output or wet mix", true);
      }
      else if (!mVolumMainLoadError.empty())
      {
        footer->As<VoLumFooterControl>()->SetStatus(mVolumMainLoadError.c_str(), true);
      }
      else if (mVolumUpdateFooterTicks > 0)
      {
        const std::string updateText = "VoLum " + mVolumUpdateState.latestKnownVersion + " is available in Settings";
        footer->As<VoLumFooterControl>()->SetText(updateText.c_str());
        --mVolumUpdateFooterTicks;
      }
      else if (dualActive && mVolumDualAmpOutputHot.load())
      {
        footer->As<VoLumFooterControl>()->SetStatus("Dual Amp output hot - lower lane or output levels", true);
      }
      else if (dualActive && !mVolumLastLoadedFile.empty() && !mVolumLastLoadedSupportFile.empty())
      {
        // Show both NAM filenames side-by-side so the user can see exactly which two captures
        // are stacked. Bullet separator keeps it scannable in the narrow footer strip.
        std::string both = mVolumLastLoadedFile + "  |  " + mVolumLastLoadedSupportFile;
        footer->As<VoLumFooterControl>()->SetText(both.c_str());
      }
      else if (!mVolumLastLoadedFile.empty())
      {
        footer->As<VoLumFooterControl>()->SetText(mVolumLastLoadedFile.c_str());
      }
      else
      {
        footer->As<VoLumFooterControl>()->SetText("(no rig loaded)");
      }
    }
  }

  if (mVolumModelRefreshPending)
  {
    if (auto* pGraphics = GetUI())
    {
      _UpdateControlsFromModel();
      mVolumModelRefreshPending = false;
    }
  }
  if (mModelCleared)
  {
    if (auto* pGraphics = GetUI())
    {
      static_cast<NAMSettingsPageControl*>(pGraphics->GetControlWithTag(kCtrlTagSettingsBox))->ClearModelInfo();
      mModelCleared = false;
    }
  }
}

bool NeuralAmpModeler::SerializeState(IByteChunk& chunk) const
{
  const_cast<NeuralAmpModeler*>(this)->_VolumApplyPendingModeChanges();

  // Flush current live params into the active per-amp scene before serializing.
  // The scene is otherwise only synced from OnIdle (line ~2253), which needs an
  // editor / idle pump. A host that sets parameters and immediately saves state
  // without idling - e.g. pluginval's "Plugin state restoration" test - would
  // otherwise persist a stale scene; on reload _VolumRestoreFromSettings then
  // clobbers the freshly-restored live params with that stale scene (seen as
  // "PrePitchDry/Semitones not restored"). const_cast mirrors the existing
  // pattern in this file's const dirty-checks (_VolumIsPreDirty/_VolumIsPostDirty).
  if (mVolumInitComplete)
  {
    // A focused custom amp's scene used to live in the shared content library, so
    // this had to flush the store to disk to keep live knob edits - and that write
    // was also what let one instance's catalog save move another's knobs. The scene
    // rides in the id tail below now (like a factory amp's per-amp block), so the
    // project carries it and the library is not touched by a host state-save.
    const_cast<NeuralAmpModeler*>(this)->_VolumSaveCurrentToSettings();
  }

  WDL_String header("###NeuralAmpModeler###"); // Don't change this!
  chunk.PutStr(header.Get());
  WDL_String version(PLUG_VERSION_STR);
  chunk.PutStr(version.Get());
  chunk.PutStr(mNAMPaths.live.Get());
  chunk.PutStr(mIRPaths.live.Get());
  // VoLum 1.3.0: freeze the param prefix at the 1.2.2 list (93 doubles). Extra
  // EParams are real automatable knobs but their saved values travel in id-tail
  // JSON so a shipped 1.2.2 reader still lands on the per-amp tail.
  bool ok = true;
  for (int i = 0; i < kVoLumChunkParamPrefixCount && ok; ++i)
  {
    double v = GetParam(i)->Value();
    ok &= (chunk.Put(&v) > 0);
  }

  // VoLum: append per-amp settings after params (see Unserialization.cpp)
  volum::PutCurrentVoLumChunkState(
    chunk, {mVolumAmpIdx, mVolumSpeakerIdx, mVolumChannelIdx}, mVolumAmpSettings.data(), volum::kAmpCount);
  volum::PutPrePostLockFlags(chunk, mVolumPreLocked, mVolumPostLocked);
  // Live PRE/POST lock snapshots: present iff the corresponding lock is on.
  // The detector in Unserialization.cpp uses the lock flags to compute the
  // expected tail size, so older chunks (no snapshots) remain readable.
  volum::PutPrePostLockSnapshots(chunk, mVolumPreLocked, mVolumPostLocked, mVolumLiveLockedPre, mVolumLiveLockedPost);

  // VoLum 1.2.0 id tail: project references into the shared content library
  // (custom MAIN/SUPPORT binding, active preset, per-amp custom IR / support
  // ids). Sentinel-guarded + appended last so older builds ignore it (see
  // VoLumChunkIdTail.h).
  volum::ChunkIdTail idTail;
  idTail.midiCh = mVolumMidiChannel.load();
  idTail.midiRecallCc = mVolumMidiRecallCc.load();
  idTail.customMainId = mVolumCustomMainIdx >= 0 ? mVolumCustomMainId : std::string();
  idTail.customSupportId = volum::custom::CustomAmpIdAt(mVolumCustomSupportIdx);
  idTail.activePresetId = mVolumActivePresetId;
  idTail.uiMode = volum::UiModeToString(mVolumUiMode);
  idTail.lastPlaySlot = mVolumLastRecalledPlaySlot;
  idTail.masterVolumeDb = GetParam(kMasterVolume)->Value();
  idTail.masterMute = GetParam(kMasterMute)->Bool();
  auto pitchTailFromSettings = [](const volum::VoLumAmpSettings& s) {
    volum::PitchTail p;
    p.present = true;
    p.active = s.prePitchActive;
    p.mode = s.prePitchMode;
    p.semitones = s.prePitchSemitones;
    p.mix = s.prePitchMix;
    p.octDown = s.prePitchOctDown;
    p.octUp = s.prePitchOctUp;
    p.dry = s.prePitchDry;
    p.voicing = s.prePitchVoicing;
    p.level = s.prePitchLevel;
    p.transChar = s.prePitchTransChar;
    for (int m = 0; m < volum::kVoLumPitchModeCount; ++m)
      p.modes[m] = s.prePitchModes[m];
    return p;
  };
  auto tremoloTailFromSettings = [](const volum::VoLumAmpSettings& s) {
    volum::TremoloTail t;
    t.present = true;
    t.active = s.postTremoloActive;
    t.mode = s.postTremoloMode;
    t.rate = s.postTremoloRate;
    t.depth = s.postTremoloDepth;
    t.shape = s.postTremoloShape;
    t.mix = s.postTremoloMix;
    t.crossover = s.postTremoloCrossover;
    t.sync = s.postTremoloSync;
    t.division = s.postTremoloDivision;
    for (int m = 0; m < volum::kVoLumTremoloModeCount; ++m)
      t.modes[m] = s.postTremoloModes[m];
    return t;
  };
  auto chorusTailFromSettings = [](const volum::VoLumAmpSettings& s) {
    volum::ChorusTail c;
    c.present = true;
    c.active = s.postChorusActive;
    c.mode = s.postChorusMode;
    c.rate = s.postChorusRate;
    c.depth = s.postChorusDepth;
    c.tone = s.postChorusTone;
    c.width = s.postChorusWidth;
    c.mix = s.postChorusMix;
    for (int m = 0; m < volum::kVoLumChorusModeCount; ++m)
      c.modes[m] = s.postChorusModes[m];
    return c;
  };
  auto delayTailFromSettings = [](const volum::VoLumAmpSettings& s) {
    volum::DelayTail d;
    d.present = true;
    d.sync = s.postDelaySync;
    d.division = s.postDelayDivision;
    return d;
  };
  for (int i = 0; i < volum::kAmpCount; ++i)
  {
    idTail.perAmpIrId[i] = mVolumAmpSettings[i].activeIrId;
    idTail.perAmpSupportIrId[i] = mVolumAmpSettings[i].supportActiveIrId;
    idTail.perAmpSupportId[i] = mVolumAmpSettings[i].supportCustomId;
    idTail.perAmpSupportSlot[i] = mVolumAmpSettings[i].supportCustomSlot;
    idTail.perAmpSupportChannel[i] = mVolumAmpSettings[i].supportCustomChannel;
    idTail.perAmpPitch[i] = pitchTailFromSettings(mVolumAmpSettings[i]);
    idTail.perAmpTremolo[i] = tremoloTailFromSettings(mVolumAmpSettings[i]);
    idTail.perAmpDelay[i] = delayTailFromSettings(mVolumAmpSettings[i]);
    idTail.perAmpChorus[i] = chorusTailFromSettings(mVolumAmpSettings[i]);
  }
  if (mVolumPreLocked)
    idTail.lockedPrePitch = pitchTailFromSettings(mVolumLiveLockedPre);
  if (mVolumPostLocked)
  {
    idTail.lockedPostTremolo = tremoloTailFromSettings(mVolumLiveLockedPost);
    idTail.lockedPostDelay = delayTailFromSettings(mVolumLiveLockedPost);
    idTail.lockedPostChorus = chorusTailFromSettings(mVolumLiveLockedPost);
  }
  // 1.3.0: the focused custom amp's live knobs travel with the project, not with
  // the shared library. Only ids this instance has actually touched are written.
  idTail.customScenes = mVolumCustomScenes;
  volum::PutChunkIdTail(chunk, idTail);

  return ok;
}

int NeuralAmpModeler::UnserializeState(const IByteChunk& chunk, int startPos)
{
  // Hosts call this across a C++ ABI boundary (see IPlugVST3_Common.h) with no
  // exception barrier of their own, so anything that escapes here takes the DAW
  // down while opening a project. The readers below are being made
  // non-throwing, but state parsing touches std::string, nlohmann::json and the
  // content registry, and a corrupt chunk is exactly the input most likely to
  // reach a path nobody predicted. Returning a parse failure lets the host
  // report a bad state; letting the exception out cannot be recovered from.
  //
  // The rig is applied synchronously, on the host's thread, so the next audio block
  // and an immediate offline render play the restored sound. The editor is hidden
  // from this thread for the duration (GetUI() returns null here, and iPlug's
  // Send*FromDelegate helpers skip their control walk): every applier takes its
  // headless path, and the controls are re-derived by _VolumResyncUi.
  const volum::HostRestoreGate::Scope uiHiddenFromHostThread(RestoreGate());
  try
  {
    // Look for the expected header. If it's there, then we'll know what to do.
    WDL_String header;
    int pos = volum::SafeGetStr(chunk, startPos, header);
    if (pos < 0)
      return -1;

    const char* kExpectedHeader = "###NeuralAmpModeler###";
    if (strcmp(header.Get(), kExpectedHeader) == 0)
    {
      return _UnserializeStateWithKnownVersion(chunk, pos);
    }
    else
    {
      return _UnserializeStateWithUnknownVersion(chunk, startPos);
    }
  }
  catch (const std::exception& e)
  {
    // Belt to the scope guard in _UnserializeStateWithKnownVersion: whatever the
    // reader was in the middle of, an instance that keeps running must not keep
    // this flag false, or it stops loading models and saving settings in silence.
    mVolumInitComplete = true;
    VOLUM_LOG("state", std::string("UnserializeState failed: ") + e.what());
    return -1;
  }
  catch (...)
  {
    mVolumInitComplete = true;
    VOLUM_LOG("state", "UnserializeState failed with a non-standard exception");
    return -1;
  }
}

void NeuralAmpModeler::OnUIOpen()
{
  Plugin::OnUIOpen();
  mVolumEditorOpen.store(true, std::memory_order_release);

  if (mModel != nullptr)
  {
    _UpdateControlsFromModel();
  }
  _UpdateLatency();
  // Shown from OnIdle: the standalone runs OnUIOpen inside WM_INITDIALOG, before its
  // window is shown, so a box raised here appeared alone with no VoLum behind it.
  if (std::string notice = volum::content::GlobalContentStore().TakeCorruptRecoveryNotice(); !notice.empty())
    mVolumPendingLibraryNotice = std::move(notice);
  _VolumRestoreSessionSelection();
  // The editor is rebuilt from constructor defaults on every open, so the last
  // step is always to re-derive the visible selection from backend state. Without
  // this a lane whose cab is a custom IR came back showing "No Cab". This also
  // satisfies any sync a state restore requested while the window was closed.
  mVolumUiSyncPending.store(false);
  _VolumSyncUiFromState();
  _VolumLoadUpdateState();
  _VolumRefreshUpdateUi();
  _VolumStartUpdateCheck(false);
}

// Standalone: re-focus the last custom MAIN amp and re-select the active preset
// once the UI exists (custom-amp focus needs the speaker row / cab controls). The
// dirty baseline must come from the PRESET BANK content, not the restored live
// scene -- the live scene may carry unsaved edits that were flushed to settings
// on the previous close, which would otherwise read as falsely clean.
void NeuralAmpModeler::_VolumRestoreSessionSelection()
{
  if (mVolumDidRestorePresetSelection)
    return;
  mVolumDidRestorePresetSelection = true;

  // Second resolution stage: drop references this machine's content store cannot
  // resolve. A deleted custom amp also invalidates the preset id, since the bank
  // belonged to that amp; restoring it would label the header with a preset that
  // has no owner.
  const int cmi = mVolumRestoreCustomMainId.empty() ? -1 : volum::custom::CustomAmpIndexById(mVolumRestoreCustomMainId);
  const volum::RestoreSelection sel =
    volum::ValidateRestoreSelection({mVolumRestoreCustomMainId, mVolumRestorePresetId},
                                    /*customMainIdKnown=*/cmi >= 0, /*presetIdKnown=*/true);
  mVolumRestorePresetId = sel.activePresetId;

  if (!sel.customMainId.empty() && cmi >= 0)
    _VolumSelectCustomAmp(cmi); // applies the custom scene + cabs; clears the recalled preset
  mVolumRestoreCustomMainId.clear();

  if (mVolumRestorePresetId.empty())
    return;
  volum::custom::SetActivePresetOwner(_VolumActiveOwnerKey());
  if (const auto* factory = volum::FindFactoryPresetById(mVolumFactoryPresets, mVolumRestorePresetId))
  {
    mVolumActivePresetId = factory->id;
    mVolumRecalledSnapshot = factory->settings;
    mVolumHasRecalledSnapshot = true;
    _VolumRememberActivePreset();
  }
  else
  {
    const auto& banks = volum::content::GlobalContentStore().reg().presetBanks;
    auto it = banks.find(_VolumActiveOwnerKey());
    if (it != banks.end())
      for (const auto& pr : it->second)
        if (pr.id == mVolumRestorePresetId)
        {
          mVolumActivePresetId = pr.id;
          // Baseline = the preset's stored content, so a reopen with unsaved edits
          // correctly reads dirty (see _VolumRefreshPresetBar -> _VolumRecomputePresetDirty).
          mVolumRecalledSnapshot = pr.settings;
          mVolumHasRecalledSnapshot = true;
          _VolumRememberActivePreset();
          break;
        }
  }
  mVolumRestorePresetId.clear();
  _VolumRefreshPresetBar();
}

void NeuralAmpModeler::OnUIClose()
{
  mVolumEditorOpen.store(false, std::memory_order_release);
  // An active tuner silences the entire output (see silenceForTuner in
  // ProcessBlock), and mTunerDSP outlives the editor while the only thing that
  // can clear it is a control that no longer exists. Closing the window with the
  // tuner up therefore muted the instance permanently, and the editor is rebuilt
  // with the tuner hidden, so nothing on screen explained the silence.
  // The metronome is the same shape: it keeps clicking with no window, and the
  // rebuilt editor draws its button as off. The tuner half was fixed and pinned
  // on its own, which is why the sibling stayed broken - they stop together now.
  volum::HaltEditorOwnedOverlayDsp(mTunerDSP, mMetronomeDSP);

  // Save while params are still valid (destructor may run after teardown)
  _VolumSaveCurrentToSettings();
#ifdef APP_API
  // If the lock stays busy the change stays pending for OnIdle and the destructor.
  mVolumSettingsDirty = !_VolumSaveSettingsToFile(volum::kMachineSettingsFinalLockMs);
  VolumDebounceFor(this).settings.markWritten(VolumWriteNowMs());
#endif
  // Calibration defaults were never flushed on close before debouncing them.
  if (mVolumCalibrationDefaultsDirty)
  {
    mVolumCalibrationDefaultsDirty = false;
    _VolumSaveCalibrationDefaults(volum::kMachineSettingsFinalLockMs);
  }
  VolumDebounceFor(this).calibration.markWritten(VolumWriteNowMs());
}

void NeuralAmpModeler::_VolumApplyPendingDualAmpChange()
{
  if (!mVolumDualAmpParamDirty.exchange(false, std::memory_order_acquire) || !mVolumInitComplete)
    return;

  const bool nowOn = GetParam(kDualAmpActive)->Bool();
  // Uncustomised-pan heuristic: when both lanes are still centered, split them
  // hard L/R. A user who has panned either lane keeps their layout.
  if (nowOn && std::abs(GetParam(kMainAmpPan)->Value()) < 1e-3 && std::abs(GetParam(kSupportAmpPan)->Value()) < 1e-3)
  {
    mSupportPolarityInvert.store(true);
    _VolumActiveScene().supportPolarityInvert = true;
    GetParam(kMainAmpPan)->Set(-1.0);
    SendParameterValueFromDelegate(kMainAmpPan, GetParam(kMainAmpPan)->GetNormalized(), true);
    GetParam(kSupportAmpPan)->Set(1.0);
    SendParameterValueFromDelegate(kSupportAmpPan, GetParam(kSupportAmpPan)->GetNormalized(), true);

    // Mirror MAIN's currently selected cab onto SUPPORT only when no support
    // partner is chosen yet (don't clobber an explicitly-picked support cab).
    if (GetParam(kSupportAmpIdx)->Int() < 0 && mVolumCustomSupportIdx < 0)
    {
      const int mainSpk = std::clamp(mVolumSpeakerIdx, 0, 3);
      GetParam(kSupportSpeakerIdx)->Set(mainSpk);
      SendParameterValueFromDelegate(kSupportSpeakerIdx, GetParam(kSupportSpeakerIdx)->GetNormalized(), true);
      mVolumSupportChannelsDirty.store(true, std::memory_order_release);
    }
    mVolumSettingsDirty = true;
  }

  // Force focus back to MAIN when dual amp is disabled.
  if (!nowOn)
    mVolumDualAmpFocusedSupport = false;
}

void NeuralAmpModeler::_VolumQueueModeParamChange(int paramIdx, EParamSource source)
{
  if (!mVolumInitComplete || (source != EParamSource::kUI && source != EParamSource::kHost))
    return;

  switch (paramIdx)
  {
    case kPrePitchMode: mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::PrePitch); break;
    case kDelayMode: mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::Delay); break;
    case kReverbMode: mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::Reverb); break;
    case kReverbSubMode: mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::Oktaverb); break;
    case kTremoloMode: mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::Tremolo); break;
    case kChorusMode: mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::Chorus); break;
    default: break;
  }
}

void NeuralAmpModeler::_VolumApplyPendingModeChanges()
{
  // A restore below sends parameter values, which re-enters here through
  // OnParamChangeUI. Leave what is queued for the next idle: taking marks mid-recall
  // would hide the host's late writes from the recall.
  if (mVolumModeTransactionActive)
    return;
  const unsigned pending = mVolumPendingModeChanges.Take();
  // The knobs the host wrote since the last transaction. They are consumed with the
  // window, whether or not a mode change is pending: a write that no mode change
  // followed does not carry into a later one (this also drops stale marks at OnIdle).
  const std::uint32_t hostKnobs = mVolumHostKnobMarks.Take();
  struct ActiveScope
  {
    bool& flag;
    explicit ActiveScope(bool& f)
    : flag(f)
    {
      flag = true;
    }
    ~ActiveScope() { flag = false; }
  } activeScope(mVolumModeTransactionActive);
  // Sample all current values before any restore below can change another mode
  // parameter (notably Reverb mode restore also restores its Oktaverb sub-mode).
  const int currentPitchMode = GetParam(kPrePitchMode)->Int();
  const int currentDelayMode = GetParam(kDelayMode)->Int();
  const int currentReverbMode = GetParam(kReverbMode)->Int();
  const int currentOktaverbMode = GetParam(kReverbSubMode)->Int();
  const int currentTremoloMode = GetParam(kTremoloMode)->Int();
  const int currentChorusMode = GetParam(kChorusMode)->Int();

  // Knob groups per target (same bits HostKnobBit assigns).
  auto knobsOf = [hostKnobs](std::initializer_list<int> params) {
    std::uint32_t mask = 0;
    for (const int idx : params)
      mask |= hostKnobs & volum::HostKnobBit(idx);
    return mask;
  };
  struct KeptScope
  {
    std::uint32_t& slot;
    std::uint32_t prev;
    KeptScope(std::uint32_t& s, std::uint32_t kept)
    : slot(s)
    , prev(s)
    {
      slot = kept;
    }
    ~KeptScope() { slot = prev; }
  };
  // The snapshot of the incoming mode adopts the kept knobs, so that save runs with
  // nothing excluded.
  auto saveIncoming = [this](auto&& save, int mode) {
    const std::uint32_t kept = mVolumKeptKnobs;
    mVolumKeptKnobs = 0;
    save(mode);
    mVolumKeptKnobs = kept;
  };
  std::uint32_t retryKnobs = 0;
  auto apply = [&](volum::ModeSnapshotTarget target, int currentMode, int modeCount, volum::PendingModeAction action,
                   int& trackedMode, std::uint32_t kept, auto&& saveOutgoing, auto&& restoreIncoming) {
    const KeptScope scope(mVolumKeptKnobs, kept);
    const auto result = volum::ApplyPendingModeSnapshotChangeKeepingHostKnobs(
      (pending & volum::ModeSnapshotBit(target)) != 0, currentMode, modeCount, action, trackedMode, kept,
      [&](int mode, std::uint32_t) { saveOutgoing(mode); }, [&](int mode, std::uint32_t) { restoreIncoming(mode); },
      [&](int mode) { saveIncoming(saveOutgoing, mode); });
    if (result == volum::PendingModeResult::Retry)
    {
      mVolumPendingModeChanges.Request(target);
      retryKnobs |= kept;
    }
    return result;
  };

  apply(
    volum::ModeSnapshotTarget::PrePitch, currentPitchMode, volum::kVoLumPitchModeCount,
    mVolumPreRestoreInProgress ? volum::PendingModeAction::Retry : volum::PendingModeAction::Apply, mVolumPrePitchMode,
    knobsOf({kPrePitchMix, kPrePitchDry, kPrePitchLevel, kPrePitchVoicing}),
    [this](int mode) { _VolumSavePrePitchModeSnapshot(mode); },
    [this](int mode) { _VolumRestorePrePitchModeSnapshot(mode); });
  apply(
    volum::ModeSnapshotTarget::Delay, currentDelayMode, volum::kVoLumDelayModeCount,
    mVolumPostRestoreInProgress ? volum::PendingModeAction::Retry : volum::PendingModeAction::Apply,
    mVolumEffectSettings.delayMode,
    knobsOf({kDelayTime, kDelayFeedback, kDelayMix, kDelayTone, kDelayAge, kDelayPingPong}),
    [this](int mode) { _VolumSaveDelayModeSnapshot(mode); },
    [this](int mode) { _VolumRestoreDelayModeSnapshot(mode); });
  const std::uint32_t reverbKnobs = knobsOf({kReverbMix, kReverbDecay, kReverbTone, kReverbPreDelay, kReverbShimmer});
  auto& oktaverbMode = mVolumEffectSettings.reverbModes[volum::kVoLumReverbModeOktaverb].subMode;
  // Host moved to Oktaverb, to a new sub-mode and wrote its knobs in one window: those
  // knobs belong to the new sub-mode, not to the sub-mode that was remembered.
  if (reverbKnobs != 0 && currentReverbMode == volum::kVoLumReverbModeOktaverb
      && (pending & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Reverb)) != 0
      && (pending & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Oktaverb)) != 0)
    oktaverbMode = std::clamp(currentOktaverbMode, 0, 2);
  apply(
    volum::ModeSnapshotTarget::Reverb, currentReverbMode, volum::kVoLumReverbModeCount,
    mVolumPostRestoreInProgress ? volum::PendingModeAction::Retry : volum::PendingModeAction::Apply,
    mVolumEffectSettings.reverbMode, reverbKnobs, [this](int mode) { _VolumSaveReverbModeSnapshot(mode); },
    [this](int mode) { _VolumRestoreReverbModeSnapshot(mode); });

  const auto oktaverbAction = volum::OktaverbPendingModeAction(
    currentReverbMode == volum::kVoLumReverbModeOktaverb, mVolumReverbRestoreInProgress || mVolumPostRestoreInProgress);
  {
    const KeptScope scope(mVolumKeptKnobs, reverbKnobs);
    const auto oktaverbResult = volum::ApplyPendingNestedModeSnapshotChange(
      (pending & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Oktaverb)) != 0, currentOktaverbMode, 3,
      oktaverbAction, oktaverbMode, [this](int mode) { _VolumSaveOktaverbSubModeSnapshot(mode); },
      [this, reverbKnobs](int mode) {
        _VolumRestoreOktaverbSubModeSnapshot(mode);
        if (reverbKnobs != 0)
        {
          mVolumKeptKnobs = 0;
          _VolumSaveOktaverbSubModeSnapshot(mode);
          mVolumKeptKnobs = reverbKnobs;
        }
      },
      [this](int mode) {
        GetParam(kReverbSubMode)->Set(static_cast<double>(mode));
        SendParameterValueFromDelegate(kReverbSubMode, GetParam(kReverbSubMode)->GetNormalized(), true);
      });
    if (oktaverbResult == volum::PendingModeResult::Retry)
    {
      mVolumPendingModeChanges.Request(volum::ModeSnapshotTarget::Oktaverb);
      retryKnobs |= reverbKnobs;
    }
  }
  apply(
    volum::ModeSnapshotTarget::Tremolo, currentTremoloMode, volum::kVoLumTremoloModeCount,
    mVolumTremoloRestoreInProgress || mVolumPostRestoreInProgress ? volum::PendingModeAction::Retry
                                                                  : volum::PendingModeAction::Apply,
    mVolumEffectSettings.tremoloMode,
    knobsOf({kTremoloRate, kTremoloDepth, kTremoloShape, kTremoloMix, kTremoloCrossover}),
    [this](int mode) { _VolumSaveTremoloModeSnapshot(mode); },
    [this](int mode) { _VolumRestoreTremoloModeSnapshot(mode); });
  apply(
    volum::ModeSnapshotTarget::Chorus, currentChorusMode, volum::kVoLumChorusModeCount,
    mVolumPostRestoreInProgress ? volum::PendingModeAction::Retry : volum::PendingModeAction::Apply,
    mVolumEffectSettings.chorusMode, knobsOf({kChorusRate, kChorusDepth, kChorusTone, kChorusWidth, kChorusMix}),
    [this](int mode) { _VolumSaveChorusModeSnapshot(mode); },
    [this](int mode) { _VolumRestoreChorusModeSnapshot(mode); });
  // A transaction that had to wait keeps its window; marks written during this one reach the next only for a mode
  // change that is still pending.
  mVolumHostKnobMarks.EndTransaction(retryKnobs, mVolumPendingModeChanges.Peek());
}
void NeuralAmpModeler::OnParamChange(int paramIdx)
{
  OnParamChange(paramIdx, EParamSource::kUnknown);
}

void NeuralAmpModeler::OnParamChange(int paramIdx, EParamSource source, int sampleOffset)
{
  (void)sampleOffset;
  _VolumQueueModeParamChange(paramIdx, source);
  // An explicit host write of a per-mode knob: a mode change in the same window keeps it.
  if (mVolumInitComplete && source == EParamSource::kHost)
    mVolumHostKnobMarks.Mark(paramIdx);

  // Host automation lands here on the audio thread: only ask, OnIdle reports.
  if (volum::ParamAffectsReportedLatency(paramIdx))
    mLatencyRequests.Request();
  switch (paramIdx)
  {
    // Changes to the input gain
    case kCalibrateInput:
    case kInputCalibrationLevel:
    case kInputLevel: _SetInputGain(); break;
    // Changes to the output gain
    case kOutputLevel: _SetOutputGain(); break;
    case kOutputMode:
      _SetOutputGain();
      _SetSupportOutputGain();
      // Standalone only acts on this (OnIdle under APP_API): the machine file is
      // where its Output mode survives a relaunch.
      if (mVolumInitComplete)
        mVolumSettingsDirty = true;
      break;
    case kSupportOutputLevel: _SetSupportOutputGain(); break;
    // Tone stack:
    case kToneBass: mToneStack->SetParam("bass", GetParam(paramIdx)->Value()); break;
    case kToneMid: mToneStack->SetParam("middle", GetParam(paramIdx)->Value()); break;
    case kToneTreble: mToneStack->SetParam("treble", GetParam(paramIdx)->Value()); break;
    case kSupportToneBass:
      if (mSupportToneStack)
        mSupportToneStack->SetParam("bass", GetParam(paramIdx)->Value());
      break;
    case kSupportToneMid:
      if (mSupportToneStack)
        mSupportToneStack->SetParam("middle", GetParam(paramIdx)->Value());
      break;
    case kSupportToneTreble:
      if (mSupportToneStack)
        mSupportToneStack->SetParam("treble", GetParam(paramIdx)->Value());
      break;
    case kDualAmpActive:
      if (mVolumInitComplete)
      {
        mVolumSupportNeedsLoad.store(true);
        mVolumDualAmpParamDirty.store(true, std::memory_order_release);
      }
      break;
    case kMainAmpPan:
    case kSupportAmpPan:
      if (mVolumInitComplete)
        mVolumSettingsDirty = true;
      break;
    case kSupportAmpIdx:
    case kSupportSpeakerIdx:
      if (mVolumInitComplete)
      {
        mVolumSupportNeedsLoad.store(true);
        mVolumSupportChannelsDirty.store(true, std::memory_order_release);
      }
      break;
    case kSupportChannelIdx:
      if (mVolumInitComplete)
        mVolumSupportNeedsLoad.store(true);
      break;
    case kDelayActive:
    case kDelayTime:
    case kDelayFeedback:
    case kDelayMix:
    case kDelayTone:
    case kDelayAge:
    case kDelayPingPong:
      if (mVolumInitComplete && !mVolumPostRestoreInProgress)
      {
        mVolumEffectSettings.delayActive = GetParam(kDelayActive)->Bool();
        _VolumSaveDelayModeSnapshot(std::clamp(mVolumEffectSettings.delayMode, 0, volum::kVoLumDelayModeCount - 1));
      }
      break;
    case kReverbActive:
    case kReverbMix:
    case kReverbDecay:
    case kReverbTone:
    case kReverbPreDelay:
    case kReverbShimmer:
      // Skip while restoring a snapshot: the setParam cascade would otherwise re-save
      // the partially-restored knob values back into the very snapshot we are loading.
      if (mVolumInitComplete && !mVolumReverbRestoreInProgress && !mVolumPostRestoreInProgress)
      {
        mVolumEffectSettings.reverbActive = GetParam(kReverbActive)->Bool();
        _VolumSaveReverbModeSnapshot(std::clamp(mVolumEffectSettings.reverbMode, 0, volum::kVoLumReverbModeCount - 1));
      }
      break;
    case kChorusActive:
      if (mVolumInitComplete && !mVolumPostRestoreInProgress)
        mVolumEffectSettings.chorusActive = GetParam(kChorusActive)->Bool();
      break;
    case kReverbSubMode:
      // The main-thread pending handoff performs this save/restore transaction.
      break;
    case kPreNam1Capture:
    case kPreNam1Active:
      if (mVolumInitComplete)
      {
        mVolumPreNeedsLoad[0].store(true);
      }
      break;
    case kPreNam2Capture:
    case kPreNam2Active:
      if (mVolumInitComplete)
      {
        mVolumPreNeedsLoad[1].store(true);
      }
      break;
    case kVoLumAmpeteRig: break; // handled by callback-based channel stepper
    default: break;
  }

  if (mVolumInitComplete)
  {
    mVolumSettingsDirty = true;
#ifdef APP_API
    VolumDebounceFor(this).settings.dirty(VolumWriteNowMs());
#endif
  }
}

namespace
{
bool IsPreBlockParam(int paramIdx)
{
  switch (paramIdx)
  {
    case kPreCompActive:
    case kPreCompAmount:
    case kPreCompRatio:
    case kPreCompAttack:
    case kPreCompRelease:
    case kPreCompMix:
    case kPreCompLevel:
    case kPreNam1Active:
    case kPreNam1Capture:
    case kPreNam1Gain:
    case kPreNam1Bass:
    case kPreNam1Mid:
    case kPreNam1MidFreq:
    case kPreNam1Treble:
    case kPreNam1Level:
    case kPreNam2Active:
    case kPreNam2Capture:
    case kPreNam2Gain:
    case kPreNam2Bass:
    case kPreNam2Mid:
    case kPreNam2MidFreq:
    case kPreNam2Treble:
    case kPreNam2Level:
    case kPrePitchActive:
    case kPrePitchMode:
    case kPrePitchSemitones:
    case kPrePitchMix:
    case kPrePitchOctDown:
    case kPrePitchOctUp:
    case kPrePitchDry:
    case kPrePitchVoicing:
    case kPrePitchLevel:
    case kPrePitchTransChar: return true;
    default: return false;
  }
}

bool IsPostBlockParam(int paramIdx)
{
  switch (paramIdx)
  {
    case kDelayActive:
    case kDelayTime:
    case kDelayFeedback:
    case kDelayMix:
    case kDelayMode:
    case kDelayTone:
    case kDelayAge:
    case kDelayPingPong:
    case kReverbActive:
    case kReverbMix:
    case kReverbDecay:
    case kReverbTone:
    case kReverbPreDelay:
    case kReverbShimmer:
    case kReverbMode:
    case kReverbSubMode:
    case kDelaySync:
    case kDelayDivision:
    case kChorusActive:
    case kChorusMode:
    case kChorusRate:
    case kChorusDepth:
    case kChorusTone:
    case kChorusWidth:
    case kChorusMix:
    case kTremoloActive:
    case kTremoloMode:
    case kTremoloRate:
    case kTremoloDepth:
    case kTremoloShape:
    case kTremoloMix:
    case kTremoloCrossover:
    case kTremoloSync:
    case kTremoloDivision: return true;
    default: return false;
  }
}
} // namespace

void NeuralAmpModeler::_VolumRefreshPrePostLockChrome(int paramIdx)
{
  if (!mVolumInitComplete)
    return;

  const bool affectsPre = mVolumPreLocked && IsPreBlockParam(paramIdx);
  const bool affectsPost = mVolumPostLocked && IsPostBlockParam(paramIdx);
  if (!affectsPre && !affectsPost)
    return;

  if (affectsPre)
    mVolumPreLockUiDirty = _VolumIsPreDirty();
  if (affectsPost)
    mVolumPostLockUiDirty = _VolumIsPostDirty();

  if (auto* pGfx = GetUI())
    if (auto* tripCtrl = pGfx->GetControlWithTag(kCtrlTagVoLumTriptych))
      tripCtrl->SetDirty(false);
}

void NeuralAmpModeler::OnParamChangeUI(int paramIdx, EParamSource source)
{
  _VolumApplyPendingModeChanges();
  if (paramIdx == kDualAmpActive)
    _VolumApplyPendingDualAmpChange();
  if (paramIdx == kSupportAmpIdx || paramIdx == kSupportSpeakerIdx)
  {
    mVolumSupportChannelsDirty.exchange(false, std::memory_order_acquire);
    _VolumRefreshSupportChannels();
  }

  if (source == EParamSource::kUI && (paramIdx == kCalibrateInput || paramIdx == kInputCalibrationLevel))
  {
    mVolumCalibrationEdits.Mark(/*toggleEdited=*/paramIdx == kCalibrateInput);
    mVolumCalibrationDefaultsDirty = true;
    VolumDebounceFor(this).calibration.dirty(VolumWriteNowMs());
  }

  if (auto pGraphics = GetUI())
  {
    bool active = GetParam(paramIdx)->Bool();

    switch (paramIdx)
    {
      case kNoiseGateActive: pGraphics->GetControlWithParamIdx(kNoiseGateThreshold)->SetDisabled(!active); break;
      case kDelayActive:
      case kReverbActive:
      case kPreCompActive:
      case kPreNam1Active:
      case kPreNam2Active:
      case kPreNam1Capture:
      case kPreNam2Capture:
      case kPrePitchActive:
      case kPrePitchVoicing:
      case kPrePitchTransChar:
      // kTremoloActive belongs here too: toggling it must re-run the layout pass so
      // the collapsed POST strip motif + focused card art refresh their active/dim
      // state immediately (previously they only updated on the next focus/card flip).
      case kTremoloActive:
      case kChorusActive:
      case kDualAmpActive:
      case kSupportAmpIdx:
      case kSupportSpeakerIdx:
      case kSupportChannelIdx: _UpdateVoLumLayout(pGraphics); break;
      case kPrePitchMode:
        // Snapshot work already ran through the main-thread pending handoff.
        _UpdateVoLumLayout(pGraphics);
        break;
      case kMainAmpPan:
      case kSupportAmpPan: break;
      case kSupportNoiseGateActive:
        if (auto* c = pGraphics->GetControlWithParamIdx(kSupportNoiseGateThreshold))
          c->SetDisabled(!active);
        break;
      case kSupportEQActive:
        if (auto* c = pGraphics->GetControlWithParamIdx(kSupportToneBass))
          c->SetDisabled(!active);
        if (auto* c = pGraphics->GetControlWithParamIdx(kSupportToneMid))
          c->SetDisabled(!active);
        if (auto* c = pGraphics->GetControlWithParamIdx(kSupportToneTreble))
          c->SetDisabled(!active);
        break;
      case kEQActive:
        pGraphics->ForControlInGroup("EQ_KNOBS", [active](IControl* pControl) { pControl->SetDisabled(!active); });
        if (auto* c = pGraphics->GetControlWithParamIdx(kToneBass))
          c->SetDisabled(!active);
        if (auto* c = pGraphics->GetControlWithParamIdx(kToneMid))
          c->SetDisabled(!active);
        if (auto* c = pGraphics->GetControlWithParamIdx(kToneTreble))
          c->SetDisabled(!active);
        break;
      case kDelayMode: _UpdateVoLumLayout(pGraphics); break;
      case kReverbMode: _UpdateVoLumLayout(pGraphics); break;
      case kReverbSubMode:
        if (GetParam(kReverbMode)->Int() != volum::kVoLumReverbModeOktaverb)
          break;
        _UpdateVoLumLayout(pGraphics);
        break;
      case kTremoloMode: _UpdateVoLumLayout(pGraphics); break;
      case kChorusMode: _UpdateVoLumLayout(pGraphics); break;
      case kTremoloSync:
      case kDelaySync:
        // Sync swaps the free-running knob (Rate/Time) for the tempo DIVISION
        // stepper; layout refresh.
        _UpdateVoLumLayout(pGraphics);
        break;
      case kMasterVolume:
      case kMasterMute:
        if (auto* f = pGraphics->GetControlWithTag(kCtrlTagVoLumMasterFader))
          f->As<VoLumMasterFaderControl>()->MarkDirtyIfVisible();
        if (auto* f = pGraphics->GetControlWithTag(kCtrlTagVoLumPlayMasterFader))
          f->As<VoLumMasterFaderControl>()->MarkDirtyIfVisible();
        break;
      default: break;
    }

    _VolumRefreshPrePostLockChrome(paramIdx);

    // After the mode switch. Recompute saves the live knobs into the current
    // mode slot; doing that first would stamp the outgoing knobs onto the mode
    // just selected. kDelegate/kReset stay out so a recall can finish before
    // the snapshot is compared. VST3 undo and automation arrive as kHost.
    // Global Master Volume & Mute never live inside a preset, so moving them
    // must never mark the active preset (unsaved).
    if ((source == EParamSource::kUI || source == EParamSource::kHost) && paramIdx != kMasterVolume
        && paramIdx != kMasterMute)
      _VolumRecomputePresetDirty();
  }
}

bool NeuralAmpModeler::OnMessage(int msgTag, int ctrlTag, int dataSize, const void* pData)
{
  switch (msgTag)
  {
    case kMsgTagClearModel: mShouldRemoveModel = true; return true;
    case kMsgTagClearIR: mShouldRemoveIR = true; return true;
    case kMsgTagHighlightColor:
    {
      mHighLightColor.Set((const char*)pData);

      if (GetUI())
      {
        GetUI()->ForStandardControlsFunc([&](IControl* pControl) {
          if (auto* pVectorBase = pControl->As<IVectorBase>())
          {
            IColor color = IColor::FromColorCodeStr(mHighLightColor.Get());

            pVectorBase->SetColor(kX1, color);
            pVectorBase->SetColor(kPR, color.WithOpacity(0.3f));
            pVectorBase->SetColor(kFR, color.WithOpacity(0.4f));
            pVectorBase->SetColor(kX3, color.WithContrast(0.1f));
          }
          pControl->GetUI()->SetAllControlsDirty();
        });
      }

      return true;
    }
    default: return false;
  }
}

// Private methods ============================================================

void NeuralAmpModeler::_AllocateIOPointers(const size_t nChans)
{
  if (mInputPointers != nullptr)
    throw std::runtime_error("Tried to re-allocate mInputPointers without freeing");
  mInputPointers = new sample*[nChans];
  if (mInputPointers == nullptr)
    throw std::runtime_error("Failed to allocate pointer to input buffer!\n");
  if (mOutputPointers != nullptr)
    throw std::runtime_error("Tried to re-allocate mOutputPointers without freeing");
  mOutputPointers = new sample*[nChans];
  if (mOutputPointers == nullptr)
    throw std::runtime_error("Failed to allocate pointer to output buffer!\n");
}

// Models, IRs and drained loader results the audio thread retired instead of
// destroying in the callback, and the live paths it published with each asset.
// ProcessBlock blocks on mStagingMutex, so nothing below allocates or frees while
// holding it: spares are reserved first, everything is swapped out, and the
// destructors and WDL_String work run after the lock is dropped.
void NeuralAmpModeler::_VolumReapAudioThreadRetirees()
{
  std::vector<std::unique_ptr<ResamplingNAM>> doomed;
  doomed.reserve(volum::dsp_staging::kDspGraveyardCapacity);
  std::vector<std::unique_ptr<dsp::ImpulseResponse>> doomedIrs;
  doomedIrs.reserve(volum::dsp_staging::kDspGraveyardCapacity);
  decltype(mVolumSpentLoadResults) doomedResults;

  struct PathLane
  {
    volum::dsp_staging::RtPublishedPath& slot;
    volum::dsp_staging::WdlStagedPathPair& paths;
    std::string text;
    volum::dsp_staging::PublishedPathAction action = volum::dsp_staging::PublishedPathAction::None;
  };
  PathLane lanes[] = {{mPublishedNamPath, mNAMPaths, {}},
                      {mPublishedIRPath, mIRPaths, {}},
                      {mPublishedSupportIRPath, mSupportIRPaths, {}}};
  for (auto& lane : lanes)
    if (lane.slot.dirty.load(std::memory_order_acquire))
      lane.text.reserve(volum::dsp_staging::kRtPathCapacity);
  // The SUPPORT capture file is a main-thread string, not a WDL path pair.
  std::string supportCaptureText;
  auto supportCaptureAction = volum::dsp_staging::PublishedPathAction::None;
  if (mPublishedSupportCapturePath.dirty.load(std::memory_order_acquire))
    supportCaptureText.reserve(volum::dsp_staging::kRtPathCapacity);

  {
    std::lock_guard<std::mutex> lock(mStagingMutex);
    if (!mDspGraveyard.empty())
      doomed.swap(mDspGraveyard);
    if (!mIrGraveyard.empty())
      doomedIrs.swap(mIrGraveyard);
    doomedResults.swap(mVolumSpentLoadResults);
    for (auto& lane : lanes)
      lane.action = volum::dsp_staging::TakePublishedPath(lane.slot, lane.text);
    supportCaptureAction = volum::dsp_staging::TakePublishedPath(mPublishedSupportCapturePath, supportCaptureText);
  }

  for (auto& lane : lanes)
    volum::dsp_staging::ApplyPublishedPath(lane.action, lane.text, lane.paths);
  volum::dsp_staging::CommitSupportLiveFile(supportCaptureAction, supportCaptureText, mVolumLiveSupportFile);
}

void NeuralAmpModeler::_ApplyDSPStaging()
{
  _VolumDrainLoaderResults();

  bool removedMainModel = false;
  bool removedSupportModel = false;
  bool removedPreModel[2] = {false, false};
  bool appliedMainModel = false;
  bool appliedSupportModel = false;
  bool appliedPreModel[2] = {false, false};

  {
    std::lock_guard<std::mutex> lock(mStagingMutex);

    // VoLum: the staged models below have not been moved yet, so stepping the
    // deferred swaps here lets a lane's IR change land on the same block as its
    // replacement cab capture - the switch the user hears as one clean move.
    bool holdMainIr = false;
    bool holdSupportIr = false;
    _VolumStepDeferredIrSwaps(holdMainIr, holdSupportIr);

    if (mShouldRemoveModel)
    {
      volum::dsp_staging::RetireLiveAndStaged(mModel, mStagedModel, mDspGraveyard);
      volum::dsp_staging::PublishPathClearNoAlloc(mPublishedNamPath);
      mPendingNamPath[0] = '\0';
      mShouldRemoveModel = false;
      mModelCleared = true;
      removedMainModel = true;
    }
    if (mShouldRemoveSupportModel)
    {
      volum::dsp_staging::RetireLiveAndStaged(mSupportModel, mStagedSupportModel, mDspGraveyard);
      volum::dsp_staging::PublishPathClearNoAlloc(mPublishedSupportCapturePath);
      mPendingSupportCapturePath[0] = '\0';
      mShouldRemoveSupportModel = false;
      removedSupportModel = true;
    }
    if (mShouldRemoveIR)
    {
      volum::dsp_staging::RetireLiveAndStaged(mIR, mStagedIR, mIrGraveyard);
      volum::dsp_staging::PublishPathClearNoAlloc(mPublishedIRPath);
      mPendingIRPath[0] = '\0';
      mShouldRemoveIR = false;
    }
    if (mShouldRemoveSupportIR)
    {
      volum::dsp_staging::RetireLiveAndStaged(mSupportIR, mStagedSupportIR, mIrGraveyard);
      volum::dsp_staging::PublishPathClearNoAlloc(mPublishedSupportIRPath);
      mPendingSupportIRPath[0] = '\0';
      mShouldRemoveSupportIR = false;
    }
    for (int i = 0; i < 2; ++i)
    {
      if (mShouldRemovePreModel[i])
      {
        volum::dsp_staging::RetireLiveAndStaged(mPreModel[i], mStagedPreModel[i], mDspGraveyard);
        mShouldRemovePreModel[i] = false;
        removedPreModel[i] = true;
      }
    }

    if (mStagedModel != nullptr)
    {
      volum::dsp_staging::PublishStagedModel(mModel, mStagedModel, mDspGraveyard);
      volum::dsp_staging::PublishPathNoAlloc(mPublishedNamPath, mPendingNamPath);
      mNewModelLoadedInDSP = true;
      appliedMainModel = true;
    }
    if (mStagedSupportModel != nullptr)
    {
      volum::dsp_staging::PublishStagedModel(mSupportModel, mStagedSupportModel, mDspGraveyard);
      volum::dsp_staging::PublishPathNoAlloc(mPublishedSupportCapturePath, mPendingSupportCapturePath);
      appliedSupportModel = true;
    }
    for (int i = 0; i < 2; ++i)
    {
      if (mStagedPreModel[i] != nullptr)
      {
        volum::dsp_staging::PublishStagedModel(mPreModel[i], mStagedPreModel[i], mDspGraveyard);
        appliedPreModel[i] = true;
      }
    }
    if (mStagedIR != nullptr && !holdMainIr)
    {
      volum::dsp_staging::PublishStagedModel(mIR, mStagedIR, mIrGraveyard);
      volum::dsp_staging::PublishPathNoAlloc(mPublishedIRPath, mPendingIRPath);
    }
    if (mStagedSupportIR != nullptr && !holdSupportIr)
    {
      volum::dsp_staging::PublishStagedModel(mSupportIR, mStagedSupportIR, mIrGraveyard);
      volum::dsp_staging::PublishPathNoAlloc(mPublishedSupportIRPath, mPendingSupportIRPath);
    }
  }

  if (removedMainModel || appliedMainModel || removedSupportModel || appliedSupportModel || removedPreModel[0]
      || appliedPreModel[0] || removedPreModel[1] || appliedPreModel[1])
    _VolumPublishLiveLatency();
  if (removedMainModel || appliedMainModel)
  {
    _SetInputGain();
    _SetOutputGain();
  }
  if (removedSupportModel || appliedSupportModel)
    _SetSupportOutputGain();
}

// Main thread: land the shaping push a deferred cab switch held back, once the audio
// thread has landed that switch. Until then the lane is still playing the sound it is
// leaving and needs the shaping that belongs to it.
void NeuralAmpModeler::_VolumFlushDeferredIrShaping()
{
  const bool pending[2] = {
    mVolumDeferredRemoveIR.load(std::memory_order_relaxed) || mVolumDeferredApplyIR.load(std::memory_order_relaxed),
    mVolumDeferredRemoveSupportIR.load(std::memory_order_relaxed)
      || mVolumDeferredApplySupportIR.load(std::memory_order_relaxed)};
  for (int lane = 0; lane < 2; ++lane)
  {
    if (!mVolumIrShapingPushPending[lane] || pending[lane])
      continue;
    mVolumIrShapingPushPending[lane] = false;
    _VolumPushIrShaping(lane == 1);
  }
}

void NeuralAmpModeler::_VolumStepDeferredIrSwaps(bool& holdMainIr, bool& holdSupportIr)
{
  const int maxBlocks = mVolumDeferredIrMaxBlocks.load(std::memory_order_relaxed);
  auto step = [maxBlocks](std::atomic<bool>& pending, std::atomic<int>& waited, bool replacementStaged) {
    const auto out = volum::dsp_staging::StepDeferredIrSwap(
      pending.load(std::memory_order_relaxed), waited.load(std::memory_order_relaxed), replacementStaged, maxBlocks);
    if (out.fire)
      pending.store(false, std::memory_order_relaxed);
    waited.store(out.waitedBlocks, std::memory_order_relaxed);
    return out;
  };

  const bool mainStaged = mStagedModel != nullptr;
  const bool supportStaged = mStagedSupportModel != nullptr;

  if (step(mVolumDeferredRemoveIR, mVolumDeferredRemoveIrBlocks, mainStaged).fire)
    mShouldRemoveIR.store(true, std::memory_order_relaxed);
  if (step(mVolumDeferredRemoveSupportIR, mVolumDeferredRemoveSupportIrBlocks, supportStaged).fire)
    mShouldRemoveSupportIR.store(true, std::memory_order_relaxed);

  // The addition waits the other way round: the staged IR stays parked until this
  // block, so the caller must leave it where it is.
  holdMainIr = step(mVolumDeferredApplyIR, mVolumDeferredApplyIrBlocks, mainStaged).stillPending;
  holdSupportIr = step(mVolumDeferredApplySupportIR, mVolumDeferredApplySupportIrBlocks, supportStaged).stillPending;
}

void NeuralAmpModeler::_DeallocateIOPointers()
{
  if (mInputPointers != nullptr)
  {
    delete[] mInputPointers;
    mInputPointers = nullptr;
  }
  if (mInputPointers != nullptr)
    throw std::runtime_error("Failed to deallocate pointer to input buffer!\n");
  if (mOutputPointers != nullptr)
  {
    delete[] mOutputPointers;
    mOutputPointers = nullptr;
  }
  if (mOutputPointers != nullptr)
    throw std::runtime_error("Failed to deallocate pointer to output buffer!\n");
}

void NeuralAmpModeler::_FallbackDSP(iplug::sample** inputs, iplug::sample** outputs, const size_t numChannels,
                                    const size_t numFrames)
{
  (void)inputs;
  volum::process_io::ClearBuffers(outputs, numFrames, numChannels);
}

void NeuralAmpModeler::_ResetModelAndIR(const double sampleRate, const int maxBlockSize)
{
  // Inspecting staged pointers needs the staging mutex because _StageModel /
  // _StageIR can write them from a non-audio thread (UnserializeState path).
  // Declared before the lock so the IRs a re-stage replaces die after unlocking.
  std::unique_ptr<dsp::ImpulseResponse> replacedIr;
  std::unique_ptr<dsp::ImpulseResponse> replacedSupportIr;
  std::lock_guard<std::mutex> lock(mStagingMutex);

  // Model
  if (mStagedModel != nullptr)
  {
    mStagedModel->Reset(sampleRate, maxBlockSize);
  }
  else if (mModel != nullptr)
  {
    mModel->Reset(sampleRate, maxBlockSize);
  }

  if (mStagedSupportModel != nullptr)
  {
    mStagedSupportModel->Reset(sampleRate, maxBlockSize);
  }
  else if (mSupportModel != nullptr)
  {
    mSupportModel->Reset(sampleRate, maxBlockSize);
  }

  for (int i = 0; i < 2; ++i)
  {
    if (mStagedPreModel[i] != nullptr)
      mStagedPreModel[i]->Reset(sampleRate, maxBlockSize);
    else if (mPreModel[i] != nullptr)
      mPreModel[i]->Reset(sampleRate, maxBlockSize);
  }

  // IR
  replacedIr = volum::dsp_staging::RestageIrForSampleRate(mStagedIR, mIR, sampleRate);
  replacedSupportIr = volum::dsp_staging::RestageIrForSampleRate(mStagedSupportIR, mSupportIR, sampleRate);
}

void NeuralAmpModeler::_SetInputGain()
{
  const bool hasInputLevel = (mModel != nullptr) && mModel->HasInputLevel();
  const iplug::sample inputGainDB =
    volum::ComputeInputGainDb(GetParam(kInputLevel)->Value(), GetParam(kCalibrateInput)->Bool(), hasInputLevel,
                              hasInputLevel ? mModel->GetInputLevel() : 0.0, GetParam(kInputCalibrationLevel)->Value());
  mInputGain = DBToAmp(inputGainDB);
}

void NeuralAmpModeler::_SetOutputGain()
{
  auto* outputParam = GetParam(kOutputLevel);
  double gainDB = outputParam->Value();
  if (volum::IsLevelMuteValue(gainDB, outputParam->GetMin()))
  {
    mOutputGain = 0.0;
    return;
  }
  if (mModel != nullptr)
  {
    volum::OutputModeModelInfo modelInfo;
    modelInfo.hasLoudness = mModel->HasLoudness();
    if (modelInfo.hasLoudness)
      modelInfo.loudness = mModel->GetLoudness();
    modelInfo.hasOutputLevel = mModel->HasOutputLevel();
    if (modelInfo.hasOutputLevel)
      modelInfo.outputLevel = mModel->GetOutputLevel();
    gainDB = volum::ComputeOutputModeGainDb(
      gainDB, GetParam(kOutputMode)->Int(), modelInfo, GetParam(kInputCalibrationLevel)->Value());
  }
  mOutputGain = DBToAmp(gainDB);
}

void NeuralAmpModeler::_SetSupportOutputGain()
{
  auto* outputParam = GetParam(kSupportOutputLevel);
  double gainDB = outputParam->Value();
  if (volum::IsLevelMuteValue(gainDB, outputParam->GetMin()))
  {
    mSupportOutputGain = 0.0;
    return;
  }
  if (mSupportModel != nullptr)
  {
    volum::OutputModeModelInfo modelInfo;
    modelInfo.hasLoudness = mSupportModel->HasLoudness();
    if (modelInfo.hasLoudness)
      modelInfo.loudness = mSupportModel->GetLoudness();
    modelInfo.hasOutputLevel = mSupportModel->HasOutputLevel();
    if (modelInfo.hasOutputLevel)
      modelInfo.outputLevel = mSupportModel->GetOutputLevel();
    gainDB = volum::ComputeOutputModeGainDb(
      gainDB, GetParam(kOutputMode)->Int(), modelInfo, GetParam(kInputCalibrationLevel)->Value());
  }
  mSupportOutputGain = DBToAmp(gainDB);
}

std::string NeuralAmpModeler::_StageModel(const WDL_String& modelPath)
{
  try
  {
    auto dspPath = std::filesystem::u8path(modelPath.Get());
    std::unique_ptr<nam::DSP> model = nam::get_dsp(dspPath);
    std::unique_ptr<ResamplingNAM> temp = std::make_unique<ResamplingNAM>(std::move(model), GetSampleRate());
    // VoLum: honor the machine-global A2 Lite/Full choice on the legacy sync
    // load path too (no-op on non-slimmable models). Selected before Reset so
    // only the chosen slice is prewarmed.
    temp->SetSlimmableSize(mVolumLiteMode.load() ? 0.0 : 1.0);
    temp->Reset(GetSampleRate(), volum::dsp_staging::NamResetBlockSize(GetBlockSize()));
    {
      // Serialize the staging assignment against the audio thread's read/move in
      // _ApplyDSPStaging. _StageModel is called from the host's UnserializeState
      // path and (in non-VoLum builds) from the file-browser completion handler,
      // both off the audio thread. mNAMPaths.live commits in OnIdle from the
      // published path buffer so ProcessBlock never WDL_String::Set's, and no
      // WDL_String is touched while the audio thread may wait on this lock.
      std::lock_guard<std::mutex> lock(mStagingMutex);
      volum::dsp_staging::StageIncomingModel(mStagedModel, temp, mDspGraveyard);
      volum::dsp_staging::CopyPathNoAlloc(mPendingNamPath, volum::dsp_staging::kRtPathCapacity, modelPath.Get());
    }
    VOLUM_LOG("model", std::string("staged ") + modelPath.Get());
  }
  catch (std::runtime_error& e)
  {
    std::unique_ptr<ResamplingNAM> replacedModel; // destroyed after the lock below
    {
      std::lock_guard<std::mutex> lock(mStagingMutex);
      replacedModel = volum::dsp_staging::ReplaceStaged(mStagedModel, nullptr);
    }
    std::cerr << "Failed to read DSP module" << std::endl;
    std::cerr << e.what() << std::endl;
    VOLUM_LOG("model", std::string("load FAILED ") + modelPath.Get() + " : " + e.what());
    return e.what();
  }
  return "";
}

namespace
{
template <size_t N>
bool SelectAdjacentFromList(NeuralAmpModeler* plugin, const std::array<int, N>& params, int currentParamIdx,
                            int direction)
{
  const auto it = std::find(params.begin(), params.end(), currentParamIdx);
  if (it == params.end())
    return false;

  const int idx = static_cast<int>(std::distance(params.begin(), it));
  const int count = static_cast<int>(params.size());
  const int nextIdx = (idx + direction + count) % count;
  plugin->_SelectVoLumKnob(params[nextIdx]);
  return true;
}

template <size_t N>
int RememberedOrFirst(const std::array<int, N>& params, int remembered)
{
  return volum::keyboard::Contains(params, remembered) ? remembered : params.front();
}

} // namespace

std::string NeuralAmpModeler::_GetVoLumKnobHintText(int paramIdx) const
{
  const IParam* pParam = GetParam(paramIdx);
  if (!pParam)
    return {};

  WDL_String line;
  line.SetFormatted(512,
                    "%s  |  Up/Down adjust  |  Left/Right knob\nTab target  |  Enter exact  |  Del reset  |  Esc clear",
                    pParam->GetName());
  return line.Get();
}

#include "VoLumKeyboard.inc.cpp"
#include "VoLumLayoutRuntime.inc.cpp"
#include "VoLumSceneRig.inc.cpp"
#include "VoLumAmpMenus.inc.cpp"
#include "VoLumPlayRuntime.inc.cpp"
#include "VoLumRigRepair.inc.cpp"
#include "VoLumPackActions.inc.cpp"

// VoLum ProcessBlock helpers + async-loader + per-amp settings persistence.
// Tail-included for file-size hygiene; all are part of this TU.
#include "VoLumProcessBlock.inc.cpp"
#include "VoLumLoader.inc.cpp"

#include "VoLumSettings.inc.cpp"

dsp::wav::LoadReturnCode NeuralAmpModeler::_StageIR(const WDL_String& irPath, bool support)
{
  const double sampleRate = GetSampleRate();
  dsp::wav::LoadReturnCode wavState = dsp::wav::LoadReturnCode::ERROR_OTHER;
  std::unique_ptr<dsp::ImpulseResponse> stagedIR;
  try
  {
    // irPath is UTF-8 (iPlug). Pass it straight into ImpulseResponse / wav::Load.
    // Do not go through filesystem::path::string() — that is the ANSI code page
    // on Windows and was the Unicode IR load bug (AudioDSPTools #25).
    stagedIR = std::make_unique<dsp::ImpulseResponse>(irPath.Get(), sampleRate);
    wavState = stagedIR->GetWavState();
    // Size the output for the reserved block here, off the audio thread; the first Process() then
    // never allocates.
    stagedIR->ReserveOutputs(kNumChannelsInternal, static_cast<size_t>(std::max(0, mReservedAudioBlockSize)));
  }
  catch (std::runtime_error& e)
  {
    wavState = dsp::wav::LoadReturnCode::ERROR_OTHER;
    std::cerr << "Caught unhandled exception while attempting to load IR:" << std::endl;
    std::cerr << e.what() << std::endl;
  }

  // Declared before the lock so the IR it replaces is destroyed after unlocking:
  // ProcessBlock blocks on mStagingMutex every block.
  std::unique_ptr<dsp::ImpulseResponse> replacedIR;
  {
    // Publish the staged IR (and its path) under the staging mutex so the audio thread
    // sees a fully-constructed object or none at all. _ApplyDSPStaging publishes the
    // pending path with the object and OnIdle commits it to m(Support)IRPaths.
    // The MAIN amp and the dual-amp SUPPORT lane stage into separate convolvers.
    std::lock_guard<std::mutex> lock(mStagingMutex);
    auto& stagedSlot = support ? mStagedSupportIR : mStagedIR;
    char* pendingPath = support ? mPendingSupportIRPath : mPendingIRPath;
    if (wavState == dsp::wav::LoadReturnCode::SUCCESS)
    {
      replacedIR = volum::dsp_staging::ReplaceStaged(stagedSlot, std::move(stagedIR));
      volum::dsp_staging::CopyPathNoAlloc(pendingPath, volum::dsp_staging::kRtPathCapacity, irPath.Get());
    }
    else
    {
      replacedIR = volum::dsp_staging::ReplaceStaged(stagedSlot, nullptr);
      pendingPath[0] = '\0';
    }
  }

  VOLUM_LOG("ir", std::string(wavState == dsp::wav::LoadReturnCode::SUCCESS ? "staged " : "load FAILED ")
                    + (support ? "[support] " : "[main] ") + irPath.Get()
                    + (wavState == dsp::wav::LoadReturnCode::SUCCESS
                         ? ""
                         : " (code " + std::to_string(static_cast<int>(wavState)) + ")"));
  return wavState;
}

size_t NeuralAmpModeler::_GetBufferNumChannels() const
{
  // Assumes input=output (no mono->stereo effects)
  return mInputArray.size();
}

size_t NeuralAmpModeler::_GetBufferNumFrames() const
{
  if (_GetBufferNumChannels() == 0)
    return 0;
  return mInputArray[0].size();
}

void NeuralAmpModeler::_InitToneStack()
{
  // If you want to customize the tone stack, then put it here!
  mToneStack = std::make_unique<dsp::tone_stack::BasicNamToneStack>();
  mSupportToneStack = std::make_unique<dsp::tone_stack::BasicNamToneStack>();
}
void NeuralAmpModeler::_PrepareBuffers(const size_t numChannels, const size_t numFrames)
{
  const bool updateChannels = numChannels != _GetBufferNumChannels();
  const bool updateFrames = updateChannels || (_GetBufferNumFrames() != numFrames);
  //  if (!updateChannels && !updateFrames)  // Could we do this?
  //    return;

  if (updateChannels)
  {
    _PrepareIOPointers(numChannels);
    mInputArray.resize(numChannels);
    mOutputArray.resize(numChannels);
  }
  if (updateFrames)
  {
    for (auto c = 0; c < mInputArray.size(); c++)
    {
      mInputArray[c].resize(numFrames);
      std::fill(mInputArray[c].begin(), mInputArray[c].end(), 0.0);
    }
    for (auto c = 0; c < mOutputArray.size(); c++)
    {
      mOutputArray[c].resize(numFrames);
      std::fill(mOutputArray[c].begin(), mOutputArray[c].end(), 0.0);
    }
  }
  // Would these ever get changed by something?
  for (auto c = 0; c < mInputArray.size(); c++)
    mInputPointers[c] = mInputArray[c].data();
  for (auto c = 0; c < mOutputArray.size(); c++)
    mOutputPointers[c] = mOutputArray[c].data();
}

void NeuralAmpModeler::_PrepareIOPointers(const size_t numChannels)
{
  _DeallocateIOPointers();
  _AllocateIOPointers(numChannels);
}

void NeuralAmpModeler::_ProcessInput(iplug::sample** inputs, const size_t nFrames, const size_t nChansIn,
                                     const size_t nChansOut)
{
  // We'll assume that the main processing is mono for now. We'll handle dual amps later.
  if (nChansOut != 1)
  {
    std::stringstream ss;
    ss << "Expected mono output, but " << nChansOut << " output channels are requested!";
    throw std::runtime_error(ss.str());
  }

#if defined(APP_API)
  constexpr bool kAppApi = true;
#else
  constexpr bool kAppApi = false;
#endif
  volum::process_io::MixExternalInputsToMono(inputs, nFrames, nChansIn, mInputGain, kAppApi, mInputArray[0].data());
}

void NeuralAmpModeler::_ProcessOutput(iplug::sample** inputs, iplug::sample** outputs, const size_t nFrames,
                                      const size_t nChansIn, const size_t nChansOut)
{
  const double gain = mOutputGain;
  // Assume _PrepareBuffers() was already called
  if (nChansIn != 1)
    throw std::runtime_error("Plugin is supposed to process in mono.");
  const size_t cin = 0;
#if defined(APP_API)
  constexpr bool kAppApi = true;
#else
  constexpr bool kAppApi = false;
#endif
  volum::process_io::ApplyOutputGainBroadcast(inputs[cin], outputs, nFrames, nChansOut, gain, kAppApi);
}

void NeuralAmpModeler::_UpdateControlsFromModel()
{
  if (mModel == nullptr)
    return;

  if (auto* pGraphics = GetUI())
  {
    ModelInfo modelInfo;
    modelInfo.sampleRate.known = true;
    modelInfo.sampleRate.value = mModel->GetEncapsulatedSampleRate();
    modelInfo.inputCalibrationLevel.known = mModel->HasInputLevel();
    modelInfo.inputCalibrationLevel.value = mModel->HasInputLevel() ? mModel->GetInputLevel() : 0.0;
    modelInfo.outputCalibrationLevel.known = mModel->HasOutputLevel();
    modelInfo.outputCalibrationLevel.value = mModel->HasOutputLevel() ? mModel->GetOutputLevel() : 0.0;

    auto* settings = static_cast<NAMSettingsPageControl*>(pGraphics->GetControlWithTag(kCtrlTagSettingsBox));
    settings->SetModelInfo(modelInfo);

    const bool canCalibrateInput = mModel->HasInputLevel();
    pGraphics->GetControlWithTag(kCtrlTagCalibrateInput)->SetDisabled(!canCalibrateInput);
    pGraphics->GetControlWithTag(kCtrlTagInputCalibrationLevel)->SetDisabled(!canCalibrateInput);
    settings->SetInputCalibrationAvailable(canCalibrateInput);
    {
      auto* c = static_cast<OutputModeControl*>(pGraphics->GetControlWithTag(kCtrlTagOutputMode));
      c->SetNormalizedDisable(!mModel->HasLoudness());
      c->SetCalibratedDisable(!mModel->HasOutputLevel());
    }
  }
}

void NeuralAmpModeler::_VolumPublishLiveLatency()
{
  volum::LaneLatencies lanes;
  if (mModel)
    lanes.main = mModel->GetLatency();
  if (mSupportModel)
    lanes.support = mSupportModel->GetLatency();
  for (int i = 0; i < 2; ++i)
    if (mPreModel[i])
      lanes.pre[i] = mPreModel[i]->GetLatency();
  mLiveLatency.Publish(lanes);
  mLatencyRequests.Request();
}

int NeuralAmpModeler::_ReportedLatencySamples() const
{
  const volum::LaneLatencies lanes = mLiveLatency.Read();
  constexpr int kNoModel = volum::LaneLatencies::kNoModel;
  int preLatency = 0;
  const bool preNam1ShouldLoad =
    volum::ShouldLoadPrePedalCapture(GetParam(kPreNam1Active)->Bool(), GetParam(kPreNam1Capture)->Int());
  const bool preNam2ShouldLoad =
    volum::ShouldLoadPrePedalCapture(GetParam(kPreNam2Active)->Bool(), GetParam(kPreNam2Capture)->Int());
  if (preNam1ShouldLoad && lanes.pre[0] != kNoModel)
    preLatency += lanes.pre[0];
  if (preNam2ShouldLoad && lanes.pre[1] != kNoModel)
    preLatency += lanes.pre[1];
  // PRE Pitch pedal reports the granular engine latency (dry is delayed to match)
  // so the host can compensate via PDC. Compute from the CURRENT params (mode +
  // character) rather than mPitch.Latency(): the live member is only refreshed on
  // the audio thread inside SetParams, so reading it here (main thread, right after
  // a param change) would lag by one change and could report the previous
  // character's latency (e.g. show FAST's value while INSTANT is selected).
  if (GetParam(kPrePitchActive)->Bool())
  {
    const auto pitchMode = static_cast<dsp::effect::VoLumPitch::Mode>(
      std::clamp(GetParam(kPrePitchMode)->Int(), 0, volum::kVoLumPitchModeCount - 1));
    const auto pitchChar = static_cast<dsp::effect::VoLumPitch::Character>(volum::VoLumEffectiveTransChar(
      std::clamp(GetParam(kPrePitchTransChar)->Int(), 0, volum::kVoLumPitchCharacterCount - 1)));
    preLatency += dsp::effect::VoLumPitch::LatencyFor(pitchMode, pitchChar, GetSampleRate());
  }

  const bool haveSupportModel =
    volum::HaveSelectedSupportModel(mVolumSupportSelected.load(std::memory_order_relaxed), lanes.support != kNoModel);
  const int ampLatency = volum::AmpLatencySamples(
    lanes.main != kNoModel, lanes.main, GetParam(kDualAmpActive)->Bool(), haveSupportModel, lanes.support);
  // Other things that add latency here...
  return preLatency + ampLatency;
}

void NeuralAmpModeler::_VolumSetSupportSelected(bool selected)
{
  if (mVolumSupportSelected.exchange(selected) != selected)
    mLatencyRequests.Request();
}

void NeuralAmpModeler::_UpdateLatency()
{
  _ApplyReportedLatency(_ReportedLatencySamples());
}

void NeuralAmpModeler::_ApplyReportedLatency(int latency)
{
  // Feels weird to have to do this.
  if (GetLatency() != latency)
  {
    SetLatency(latency);
  }

  // Force: our PDC just changed, and the editor may have been rebuilt with empty
  // labels, so an unchanged device-side report still has to be re-sent.
  _VolumRefreshLatencyReport(/*force=*/true);
}

// The standalone's numbers are only real once the audio stream is open. iPlug2's app
// host calls OnReset() at IPlugAPP_host.cpp:757 and openStream() at :761, so a report
// taken in OnReset always sees isStreamOpen() == false: no driver latency, and only
// the *requested* buffer size, since openStream can renegotiate it. Polling here means
// the readout corrects itself as soon as the stream is live and follows every device,
// rate or buffer change made in Preferences, instead of showing the pre-open guess
// until the editor happens to be reopened.
void NeuralAmpModeler::_VolumRefreshLatencyReport(bool force)
{
  const volum::LatencyReport report = _VolumLatencyReport();
  if (!force && report == mVolumLastLatencyReport)
    return;
  mVolumLastLatencyReport = report;

  if (auto* pGraphics = GetUI())
  {
    if (auto* settings = pGraphics->GetControlWithTag(kCtrlTagSettingsBox))
      settings->As<NAMSettingsPageControl>()->SetCurrentLatency(report);
  }
}

// Gather everything the Settings page needs to talk about latency honestly. In the
// standalone we own the audio device, so the buffer size and the driver's reported
// round trip are both reachable through the app host; in a plugin the host owns them
// and only our PDC is ours to report.
volum::LatencyReport NeuralAmpModeler::_VolumLatencyReport() const
{
  volum::LatencyReport r;
  r.pluginSamples = GetLatency();
  r.sampleRate = GetSampleRate();
  r.bufferFrames = GetBlockSize();
#if defined(APP_API)
  if (auto* host = iplug::IPlugAPPHost::sInstance.get())
  {
    r.bufferFrames = static_cast<int>(host->GetIOBufferSize());
    r.driverFrames = static_cast<int>(host->GetStreamLatencyFrames());
  }
#endif
  return r;
}

// Posted, not sent: Preferences is modal, and opening it from inside the click
// that asked for it would run its message loop under IGraphics' mouse handler.
// DialogBox eats the mouse-up, so drop the capture first. Otherwise the click
// stays on "Audio & MIDI devices..." and every later click reopens the dialog.
void NeuralAmpModeler::_VolumOpenAudioPreferences()
{
#if defined(APP_API)
  if (auto* ui = GetUI())
    ui->ReleaseMouseCapture();
  if (gHWND)
    PostMessage(gHWND, WM_COMMAND, ID_PREFERENCES, 0);
#endif
}

void NeuralAmpModeler::_UpdateMeters(sample** inputPointer, sample** outputPointer, const size_t nFrames,
                                     const size_t nChansIn, const size_t nChansOut)
{
  // Right now, we didn't specify MAXNC when we initialized these, so it's 1.
  const int nChansHack = 1;
  mInputSender.ProcessBlock(inputPointer, (int)nFrames, kCtrlTagInputMeter, nChansHack);
  {
    float peak = 0.f;
    if (inputPointer && nChansIn > 0 && inputPointer[0])
    {
      for (size_t i = 0; i < nFrames; ++i)
        peak = std::max(peak, std::fabs(static_cast<float>(inputPointer[0][i])));
    }
    mVolumPlayInPeak.store(volum::MeterNormFromLinear(peak), std::memory_order_relaxed);
  }
  {
    float peakL = 0.f;
    if (outputPointer && nChansOut > 0 && outputPointer[0])
    {
      for (size_t i = 0; i < nFrames; ++i)
        peakL = std::max(peakL, std::fabs(static_cast<float>(outputPointer[0][i])));
    }
    float peakR = peakL;
    if (outputPointer && nChansOut > 1 && outputPointer[1])
    {
      peakR = 0.f;
      for (size_t i = 0; i < nFrames; ++i)
        peakR = std::max(peakR, std::fabs(static_cast<float>(outputPointer[1][i])));
    }
    const float normL = volum::MeterNormFromLinear(peakL);
    const float normR = volum::MeterNormFromLinear(peakR);
    mVolumPlayOutPeak.store(std::max(normL, normR), std::memory_order_relaxed);
    auto accumMax = [](std::atomic<float>& slot, float v) {
      float cur = slot.load(std::memory_order_relaxed);
      while (v > cur && !slot.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
    };
    accumMax(mVolumOutPeakL, normL);
    accumMax(mVolumOutPeakR, normR);
  }
}

// Plugin-state unserialization (legacy + dual-amp + chunk-version helpers).
// Tail-included for file-size hygiene; part of this translation unit.
#include "Unserialization.cpp"

#include "VoLumLayoutBuild.inc.cpp"
#include "VoLumUpdateCheck.inc.cpp"
