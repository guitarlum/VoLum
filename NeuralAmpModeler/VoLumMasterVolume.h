#pragma once

// VoLum Master Volume: pure model, piecewise broadcast fader taper, readout
// formatting, RT-safe smoothed output-bus gain stage, and shared BUILD/PLAY
// Output Meter-Fader Bay geometry. Dependency-free (no IGraphics/iPlug) so
// every invariant is directly unit-testable in doctest.

#include "VoLumLevelMute.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace volum
{

inline constexpr double kMasterVolumeMinDb = -40.0;
inline constexpr double kMasterVolumeMaxDb = 6.0;
inline constexpr double kMasterVolumeDefaultDb = 0.0;
inline constexpr double kMasterVolumeUnityIndicatorEpsDb = 0.25;

inline constexpr const char* kMasterVolumeParamName = "MasterVolume";
inline constexpr const char* kMasterMuteParamName = "MasterMute";
inline constexpr const char* kMasterVolumeMachineKey = "masterVolume";
inline constexpr const char* kMasterMuteMachineKey = "masterMute";

// Piecewise broadcast fader taper matching the approved Output Meter-Fader Bay:
//   +6 dB -> 0.00 (top)
//    0 dB -> 0.22 (unity detent)
//  -12 dB -> 0.56
//  -24 dB -> 0.78
//  -40 dB / OFF -> 1.00 (bottom)
inline double MasterDbToFaderNorm(double db)
{
  if (db <= kMasterVolumeMinDb)
    return 1.0;
  if (db >= kMasterVolumeMaxDb)
    return 0.0;
  if (db >= 0.0)
    return 0.22 * (1.0 - db / 6.0);
  if (db >= -12.0)
    return 0.22 + 0.34 * (-db / 12.0);
  if (db >= -24.0)
    return 0.56 + 0.22 * ((-db - 12.0) / 12.0);
  return 0.78 + 0.22 * ((-db - 24.0) / 16.0);
}

inline double FaderNormToMasterDb(double norm)
{
  const double n = std::clamp(norm, 0.0, 1.0);
  if (n >= 0.995)
    return kMasterVolumeMinDb;
  if (n <= 0.22)
    return 6.0 * (1.0 - n / 0.22);
  if (n <= 0.56)
    return -12.0 * ((n - 0.22) / 0.34);
  if (n <= 0.78)
    return -12.0 - 12.0 * ((n - 0.56) / 0.22);
  return -24.0 - 16.0 * ((n - 0.78) / 0.22);
}

// Quantize to 0.1 dB param step, normalizing -0.0 to +0.0 and preserving the
// mute floor at -40.0 dB.
inline double QuantizeMasterDb(double db)
{
  if (!std::isfinite(db))
    return kMasterVolumeDefaultDb;
  const double clamped = std::clamp(db, kMasterVolumeMinDb, kMasterVolumeMaxDb);
  if (IsLevelMuteValue(clamped, kMasterVolumeMinDb))
    return kMasterVolumeMinDb;
  double rounded = std::round(clamped * 10.0) / 10.0;
  if (std::fabs(rounded) < 0.05)
    rounded = 0.0;
  return std::clamp(rounded, kMasterVolumeMinDb, kMasterVolumeMaxDb);
}

// Formatted readout shown below the fader track in Michroma-Regular.
inline std::string FormatMasterDb(double db, bool muted)
{
  if (muted)
    return "MUTED";
  if (!std::isfinite(db))
    return "\xE2\x88\x92\xE2\x88\x9E dB";
  double r = std::round(std::clamp(db, kMasterVolumeMinDb, kMasterVolumeMaxDb) * 10.0) / 10.0;
  if (IsLevelMuteValue(r, kMasterVolumeMinDb))
    return "\xE2\x88\x92\xE2\x88\x9E dB";
  if (std::fabs(r) < 0.05)
    r = 0.0;
  char buf[32];
  if (r > 0.0)
    std::snprintf(buf, sizeof(buf), "+%.1f dB", r);
  else
    std::snprintf(buf, sizeof(buf), "%.1f dB", r);
  return std::string(buf);
}

inline double MasterVolumeTargetGain(double masterDb, bool muted)
{
  if (muted)
    return 0.0;
  if (!std::isfinite(masterDb))
    return 1.0;
  const double clamped = std::clamp(masterDb, kMasterVolumeMinDb, kMasterVolumeMaxDb);
  if (std::fabs(clamped) < 1e-5)
    return 1.0;
  return DbToAmpWithMuteFloor(clamped, kMasterVolumeMinDb);
}

// RT-safe, click-free Master Volume gain stage applied after _VolumProcessPostChain
// and before mMetronomeDSP / SoftSafetyClip / final OUT meters.
// At steady unity (0.0 dB, unmuted), Process() is a bit-identical no-op so golden
// renders and bypass identity stay untouched.
class MasterVolumeDsp
{
public:
  static constexpr double kSmoothTauSeconds = 0.005; // 5 ms one-pole (~25 ms to 99.3%)

  void Reset(double sampleRate, double initialDb = kMasterVolumeDefaultDb, bool initialMuted = false)
  {
    UpdateSampleRate(sampleRate);
    mCurrentGain = MasterVolumeTargetGain(initialDb, initialMuted);
  }

  template <typename Sample>
  void Process(Sample** outputs, size_t numChannels, size_t numFrames, double masterDb, bool muted, double sampleRate)
  {
    if (!outputs || numChannels == 0 || numFrames == 0)
      return;

    if (sampleRate > 0.0 && sampleRate != mSampleRate)
      UpdateSampleRate(sampleRate);

    const double target = MasterVolumeTargetGain(masterDb, muted);

    if (mCurrentGain == target)
    {
      if (target == 1.0)
        return; // exact unity passthrough (bit-identical)
      if (target == 0.0)
      {
        for (size_t c = 0; c < numChannels; ++c)
          if (outputs[c])
            std::memset(outputs[c], 0, numFrames * sizeof(Sample));
        return;
      }
      for (size_t c = 0; c < numChannels; ++c)
      {
        Sample* ch = outputs[c];
        if (!ch)
          continue;
        for (size_t s = 0; s < numFrames; ++s)
          ch[s] = static_cast<Sample>(static_cast<double>(ch[s]) * target);
      }
      return;
    }

    const double coeff = mCoeff;
    double g = mCurrentGain;
    for (size_t s = 0; s < numFrames; ++s)
    {
      g += (target - g) * coeff;
      for (size_t c = 0; c < numChannels; ++c)
      {
        if (outputs[c])
          outputs[c][s] = static_cast<Sample>(static_cast<double>(outputs[c][s]) * g);
      }
    }
    if (std::fabs(g - target) < 1e-7)
      g = target;
    mCurrentGain = g;
  }

  double CurrentGain() const { return mCurrentGain; }

private:
  void UpdateSampleRate(double sampleRate)
  {
    mSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    mCoeff = 1.0 - std::exp(-1.0 / (kSmoothTauSeconds * mSampleRate));
  }

  double mSampleRate = 48000.0;
  double mCoeff = 1.0 - std::exp(-1.0 / (kSmoothTauSeconds * 48000.0));
  double mCurrentGain = 1.0;
};

// Pure geometry for the Output Meter-Fader Bay in both BUILD and PLAY views.
namespace master_bay
{
struct Rect
{
  float L = 0.f;
  float T = 0.f;
  float R = 0.f;
  float B = 0.f;

  float W() const { return R - L; }
  float H() const { return B - T; }
  float MW() const { return (L + R) * 0.5f; }
  float MH() const { return (T + B) * 0.5f; }

  bool Contains(float x, float y) const { return x >= L && x <= R && y >= T && y <= B; }

  template <typename TargetRect>
  TargetRect As() const
  {
    return TargetRect(L, T, R, B);
  }
};

// BUILD bay: 92x150 px, right-aligned pixel-flush with the triptych right edge (882),
// spanning from 4 px above knobRowTop (384) to 4 px below the toggle row (534).
inline constexpr float kBuildBayW = 92.f;
inline constexpr float kBuildBayPadV = 4.f;

inline Rect BuildBayRect(float triptychRight, float knobRowTop, float toggleBottom)
{
  return {triptychRight - kBuildBayW, knobRowTop - kBuildBayPadV, triptychRight, toggleBottom + kBuildBayPadV};
}

// PLAY bay: 76x122 px, right-aligned pixel-flush with the SOUNDS rail right edge
// (windowR - 12 = 888) and matching the stompboard vertical band (windowB - 130 .. windowB - 8).
inline constexpr float kPlayBayW = 76.f;
inline constexpr float kPlayBayRightInset = 12.f;
inline constexpr float kPlayBoardToBayGap = 8.f;
inline constexpr float kPlayBoardRightInset = kPlayBayRightInset + kPlayBayW + kPlayBoardToBayGap; // 96 px -> R = 804

inline Rect PlayBayRect(float windowR, float boardT, float boardB)
{
  const float r = windowR - kPlayBayRightInset;
  return {r - kPlayBayW, boardT, r, boardB};
}

struct BayParts
{
  Rect bay;
  Rect slot;
  Rect mute;
  float hdrY = 0.f;
  float hdrLineY = 0.f;
  float travelT = 0.f;
  float travelB = 0.f;
  float capW = 0.f;
  float capH = 0.f;
  float valY = 0.f;
  float tickStartX = 0.f;
  float leftTickX = 0.f;
  int segments = 20;
};

inline BayParts LayoutParts(const Rect& bay, bool compact)
{
  BayParts p;
  p.bay = bay;
  const float cx = bay.MW();
  p.hdrY = bay.T + (compact ? 10.f : 12.5f);
  p.hdrLineY = bay.T + (compact ? 17.5f : 21.f);

  const float slotW = compact ? 18.f : 20.f;
  const float slotX = std::round(cx - slotW * 0.5f) - (compact ? 9.f : 11.f);
  const float slotT = bay.T + (compact ? 22.f : 26.f);
  const float slotB = bay.B - (compact ? 37.f : 44.f);
  p.slot = {slotX, slotT, slotX + slotW, slotB};

  p.capH = compact ? 11.f : 13.f;
  p.capW = compact ? 28.f : 32.f;
  p.travelT = slotT + p.capH * 0.5f + 1.f;
  p.travelB = slotB - p.capH * 0.5f - 1.f;

  p.valY = slotB + (compact ? 9.5f : 12.5f);
  p.tickStartX = slotX + slotW + (compact ? 7.f : 9.f);
  p.leftTickX = slotX - (compact ? 6.5f : 8.f);
  p.segments = compact ? 16 : 20;

  const float muteW = compact ? 52.f : 60.f;
  const float muteH = compact ? 14.f : 16.f;
  const float muteX = cx - muteW * 0.5f;
  const float muteY = bay.B - muteH - (compact ? 4.5f : 6.5f);
  p.mute = {muteX, muteY, muteX + muteW, muteY + muteH};
  return p;
}

inline Rect CapRectForDb(const BayParts& p, double masterDb)
{
  const float norm = static_cast<float>(MasterDbToFaderNorm(masterDb));
  const float cy = p.travelT + norm * (p.travelB - p.travelT);
  const float cx = p.slot.MW();
  return {cx - p.capW * 0.5f, cy - p.capH * 0.5f, cx + p.capW * 0.5f, cy + p.capH * 0.5f};
}

inline double YToMasterDb(const BayParts& p, float y)
{
  const float span = std::max(1.f, p.travelB - p.travelT);
  const double norm = std::clamp(static_cast<double>((y - p.travelT) / span), 0.0, 1.0);
  return QuantizeMasterDb(FaderNormToMasterDb(norm));
}

// Quantized lit segment count for the dirty-gate: prevents idle repaints when
// no visible segment changes state.
inline int LitSegmentCount(float levelNorm, int totalSegments)
{
  const float clamped = std::clamp(levelNorm, 0.f, 1.f);
  if (clamped <= 0.f || totalSegments <= 0)
    return 0;
  const int count = static_cast<int>(std::floor(clamped * static_cast<float>(totalSegments) + 1e-4f));
  return std::clamp(count, 0, totalSegments);
}

// Smooth console-meter ballistics per ~60 Hz UI tick.
inline float StepMeterBallistic(float current, float target, float attack = 0.72f, float release = 0.10f)
{
  const float t = std::clamp(target, 0.f, 1.f);
  const float c = std::clamp(current, 0.f, 1.f);
  const float coeff = t > c ? attack : release;
  float next = c + (t - c) * coeff;
  if (next < 0.004f && t < 0.004f)
    next = 0.f;
  return std::clamp(next, 0.f, 1.f);
}

} // namespace master_bay

} // namespace volum
