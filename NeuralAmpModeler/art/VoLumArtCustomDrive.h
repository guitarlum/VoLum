#pragma once

// Pure (IGraphics-free) audio-to-motion drive for the eight custom fractal
// amp faces. Maps ArtMotion (energy, pick, onsetAge, bloom, clock) into the
// four reactive envelopes (level, pick, tail, after) plus per-delay pick
// impulses. Guaranteed identically zero at ArtMotion::IsRest() so silence
// returns every face to its exact rest still.

#include "VoLumArtMotion.h"

#include <algorithm>
#include <cmath>

namespace volumart::art::customfractal
{
struct FractalDrive
{
  float level = 0.f; // sustained energy (0..1)
  float pick = 0.f; // attack transient (0..1)
  float tail = 0.f; // resonance following pick & sustain (0..1)
  float after = 0.f; // delayed afterglow following pick (0..1)
  float clock = 0.f; // motion clock (seconds, advances only while sounding)
  float bloom = 0.f; // PLAY bloom lift
  bool rest = true;

  // Delayed pick pulse at `delay` seconds behind each recent onset (0..1).
  float At(const ArtMotion& m, float delay) const
  {
    if (rest)
      return 0.f;
    float best = 0.f;
    for (int k = 0; k < kOnsetSlots; ++k)
    {
      const float age = m.onsetAge[k];
      if (age >= kMaxEventAge)
        continue;
      const float u = age - delay;
      if (u < -0.04f)
        continue;
      const float rise = Smoothstep(-0.04f, 0.03f, u);
      const float fall = std::exp(-4.5f * std::max(0.f, u)) * (1.f - Smoothstep(0.95f, 1.48f, age));
      best = std::max(best, rise * fall);
    }
    const float fallback = (delay <= 0.06f) ? pick : 0.f;
    return std::clamp(std::max(best, fallback), 0.f, 1.f);
  }
};

inline FractalDrive DriveFromMotion(const ArtMotion& m)
{
  FractalDrive d;
  if (m.IsRest())
    return d;
  d.rest = false;
  d.level = std::clamp(m.energy, 0.f, 1.f);
  d.pick = std::clamp(m.pick, 0.f, 1.f);
  d.clock = static_cast<float>(m.clock);
  d.bloom = m.bloom;

  float tailSum = 0.f;
  float afterSum = 0.f;
  for (int k = 0; k < kOnsetSlots; ++k)
  {
    const float age = m.onsetAge[k];
    if (age >= kMaxEventAge)
      continue;
    const float endFade = 1.f - Smoothstep(0.95f, 1.48f, age);
    tailSum += std::exp(-2.4f * age) * endFade;
    afterSum += std::clamp(age * 4.5f, 0.f, 1.f) * std::exp(-2.0f * age) * endFade;
  }
  d.tail = std::clamp(0.75f * d.level + 0.55f * std::min(1.f, tailSum), 0.f, 1.f);
  d.after = std::clamp(0.55f * d.level + 0.75f * std::min(1.f, afterSum), 0.f, 1.f);
  return d;
}

// Smooth, continuous Y-axis angle for Pyrite: bounded sinusoidal sway around
// the exact rest pose (0.41 rad) with no wrap discontinuity at any clock or
// partial wake, converging cleanly to 0.41 rad on silence.
inline float PyriteRotY(const ArtMotion& m)
{
  constexpr float kRestY = 0.41f;
  if (m.IsRest())
    return kRestY;
  return kRestY + 0.85f * std::sin(static_cast<float>(m.clock) * 0.70f) * m.Wake();
}
} // namespace volumart::art::customfractal
