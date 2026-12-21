#pragma once

// Shared Art Deco Noir palette and NanoVG ink primitives for the five flat 2D
// harmonic fractal custom amp faces (Nodal Rose, Spiral Crown, Harmonic Bridge,
// Signal Labyrinth, Harmonic Weave).

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtHarmonicMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace volumart::art::harmonicdraw
{
// Exact palette from the verified harmonic face series.
inline const IColor kWell(255, 9, 10, 15);
inline const IColor kGoldHi(255, 252, 222, 145);
inline const IColor kGold(255, 200, 165, 87);
inline const IColor kBrass(255, 176, 142, 72);
inline const IColor kAmber(255, 232, 168, 92);
inline const IColor kCreamBright(255, 255, 249, 236);
inline const IColor kTealHi(255, 132, 222, 228);
inline const IColor kTeal(255, 91, 196, 196);
inline const IColor kTealMid(255, 76, 168, 176);
inline const IColor kTealDim(255, 52, 118, 134);

inline float ScaleFromRadius(float R)
{
  return std::clamp(R / 230.f, 0.22f, 1.5f);
}

inline float LineW(float baseW, float scale, bool thumb)
{
  return std::max(thumb ? 0.65f : 0.42f, baseW * scale);
}

inline void DrawBloom(IGraphics& g, float cx, float cy, float r, const IColor& col, float peak)
{
  if (r <= 0.5f || peak <= 0.002f)
    return;
  Bloom(g, cx, cy, r, col, std::clamp(peak, 0.f, 1.f));
}

inline void DrawGlowDot(IGraphics& g, float cx, float cy, float r, const IColor& haloCol, const IColor& coreCol,
                        float haloR, float alpha = 1.f, const IBlend* blend = nullptr)
{
  const float a = std::clamp(alpha, 0.f, 1.f);
  if (a <= 0.005f || r <= 0.05f)
    return;
  if (haloR > 0.1f)
  {
    g.FillCircle(WithA(haloCol, 0.22f * a), cx, cy, r + haloR, blend);
    g.FillCircle(WithA(haloCol, 0.42f * a), cx, cy, r + haloR * 0.48f, blend);
  }
  g.FillCircle(WithA(coreCol, 0.96f * a), cx, cy, r, blend);
}

inline void DrawDust(IGraphics& g, float cx, float cy, float rx, float ry, int count, uint32_t seed,
                     float energyBoost = 0.f, float scale = 1.f)
{
  uint32_t s = seed;
  auto next = [&]() -> float {
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(s) / 4294967296.f;
  };
  for (int i = 0; i < count; ++i)
  {
    const float a = next() * harmonic::kTau;
    const float rr = std::sqrt(next());
    const float x = cx + std::cos(a) * rx * rr;
    const float y = cy + std::sin(a) * ry * rr;
    const float sz = std::max(0.45f, (0.55f + next() * 1.15f) * scale);
    const bool isGold = next() > 0.58f;
    const float al = std::clamp((0.08f + next() * 0.24f) * (1.f + energyBoost * 0.6f), 0.f, 1.f);
    g.FillCircle(WithA(isGold ? kGoldHi : kTealHi, al), x, y, sz);
  }
}

// Strokes the currently constructed path on `g` with an optional wide translucent
// halo pass (preserving the path) followed by the crisp core stroke.
inline void StrokeGlowCurrentPath(IGraphics& g, const IColor& haloCol, const IColor& coreCol, float coreW, float haloW,
                                  float haloA, float coreA, const IBlend* blend = nullptr)
{
  if (haloW > 0.f && haloA > 0.005f)
  {
    IStrokeOptions keep = RoundStroke();
    keep.mPreserve = true;
    g.PathStroke(WithA(haloCol, std::clamp(haloA, 0.f, 1.f)), coreW + haloW, keep, blend);
  }
  g.PathStroke(WithA(coreCol, std::clamp(coreA, 0.f, 1.f)), coreW, RoundStroke(), blend);
}
} // namespace volumart::art::harmonicdraw
