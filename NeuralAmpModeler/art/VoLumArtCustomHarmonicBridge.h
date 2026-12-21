#pragma once

// Custom amp face: Harmonic Bridge.
// Horizontal tensioned golden guitar string spanned by five recursive levels of
// Farey/Cantor overtone semicircle arches (gold above, teal below) at harmonic
// ratios. Signal level vibrates the string as a multi-harmonic standing wave;
// each pick lights the nested arches from the fundamental outward. Returns to
// its exact rest still on silence.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomHarmonic.h"
#include "VoLumArtHarmonicMath.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace volumart::art
{
namespace bridge_detail
{
using namespace harmonicdraw;

inline const harmonic::HarmonicBridgeData& CachedData()
{
  static const harmonic::HarmonicBridgeData kData = harmonic::BuildHarmonicBridgeData();
  return kData;
}

inline void BuildHalfEllipsePath(IGraphics& g, float cx, float cy, float rx, float ry, bool isTop, int segs)
{
  g.PathClear();
  const float a0 = isTop ? harmonic::kPi : 0.f;
  const float a1 = isTop ? harmonic::kTau : harmonic::kPi;
  for (int i = 0; i <= segs; ++i)
  {
    const float u = static_cast<float>(i) / static_cast<float>(segs);
    const float a = a0 + (a1 - a0) * u;
    const float px = cx + std::cos(a) * rx;
    const float py = cy + std::sin(a) * ry;
    if (i == 0)
      g.PathMoveTo(px, py);
    else
      g.PathLineTo(px, py);
  }
}

inline void BuildStringPath(IGraphics& g, float cx, float cy, float halfW, float maxH, bool isRest, float E, float P,
                            float t, float ampScale, float phaseShift, int stringPts)
{
  g.PathClear();
  const float dispScale = (maxH / 220.f);
  for (int i = 0; i <= stringPts; ++i)
  {
    const float u = static_cast<float>(i) / static_cast<float>(stringPts);
    const float px = cx - halfW + u * halfW * 2.f;
    float disp = 0.f;
    if (!isRest)
    {
      const float envS = std::sin(harmonic::kPi * u);
      const float f1 = std::sin(harmonic::kPi * u) * std::sin(t * 22.f + phaseShift);
      const float f2 = 0.45f * std::sin(2.f * harmonic::kPi * u) * std::sin(t * 36.f + 0.7f + phaseShift);
      const float f3 = 0.25f * std::sin(3.f * harmonic::kPi * u) * std::sin(t * 51.f + 1.4f + phaseShift);
      disp = envS * (f1 + f2 + f3) * (10.f * E + 14.f * P) * ampScale * dispScale;
    }
    const float py = cy + disp;
    if (i == 0)
      g.PathMoveTo(px, py);
    else
      g.PathLineTo(px, py);
  }
}

inline void DrawHarmonicBridgeScene(IGraphics& g, const IRECT& rect, const ArtMotion& m)
{
  const float w = rect.W();
  const float h = rect.H();
  const float minDim = std::min(w, h);
  if (minDim <= 2.f)
    return;

  const float cx = rect.L + w * 0.5f;
  const float cy = rect.T + h * 0.51f;
  const float halfW = w * 0.43f;
  const float maxH = h * 0.40f;
  const bool thumb = minDim <= 40.f;
  const bool compact = minDim <= 95.f;
  const float sc = ScaleFromRadius(minDim * 0.445f);
  const auto& data = CachedData();

  const bool isRest = m.IsRest();
  const float E = isRest ? 0.f : m.energy;
  const float P = isRest ? 0.f : m.pick;
  const float t = static_cast<float>(m.clock);
  const auto pulses = harmonic::ExtractPickPulses(m, 1.25f, 1.35f);

  if (!thumb)
  {
    DrawBloom(g, cx, cy, minDim * 0.58f, kGold, 0.08f + 0.10f * E + 0.10f * P);
    DrawBloom(g, cx, cy + maxH * 0.25f, minDim * 0.48f, kTeal, 0.06f + 0.07f * E);
    if (!compact)
      DrawDust(g, cx, cy, halfW * 1.02f, maxH * 1.05f, 32, 505u, E, sc);
  }

  // Subtle vertical harmonic grid drop-lines at major nodes.
  if (!thumb)
  {
    for (float u : data.nodes)
    {
      const float px = cx + u * halfW;
      const bool major =
        std::abs(u) < 0.01f || std::abs(std::abs(u) - 0.5f) < 0.01f || std::abs(std::abs(u) - 1.f) < 0.01f;
      if (compact && !major)
        continue;
      const float len = maxH * (major ? 0.96f : 0.45f);
      g.DrawLine(WithA(major ? kBrass : kTealDim, std::clamp((major ? 0.22f : 0.14f) + 0.14f * E, 0.f, 1.f)), px,
                 cy - len, px, cy + len, nullptr, LineW(major ? 0.9f : 0.65f, sc, false));
    }
  }

  // Nested semicircular harmonic arches above (gold) and below (teal).
  const int maxDepth = thumb ? 2 : (compact ? 3 : 5);
  for (const auto& arch : data.arches)
  {
    if (arch.depth > maxDepth)
      continue;
    const float radX = (arch.span * 0.5f) * halfW;
    const float baseHeightRatio = arch.overtone ? 0.84f : 0.94f;
    const float radY = std::min(maxH * 0.96f, radX * baseHeightRatio * ((h / w) * 1.48f));
    const float acx = cx + arch.center * halfW;

    const float radialDist = std::abs(arch.center) * 0.65f + (static_cast<float>(arch.depth) / 4.f) * 0.45f;
    float flash = 0.f;
    for (int pi = 0; pi < pulses.count; ++pi)
    {
      const auto& pl = pulses.items[static_cast<size_t>(pi)];
      flash += pl.env * std::max(0.f, 1.f - std::abs(pl.u - radialDist) * 3.8f);
    }
    if (!isRest)
    {
      const float harmonicBreath =
        0.5f
        + 0.5f * std::cos(t * (1.8f + static_cast<float>(arch.depth) * 0.85f) - static_cast<float>(arch.depth) * 0.9f);
      flash += 0.42f * E * harmonicBreath;
    }
    flash = std::min(1.f, flash);

    const float swell =
      isRest ? 1.f : (1.f + (0.045f * E + 0.065f * flash) * (1.f - static_cast<float>(arch.depth) * 0.12f));
    const float ry = radY * swell;

    const bool isTop = arch.side < 0;
    const IColor col = isTop ? (arch.overtone ? kAmber : kGoldHi) : (arch.overtone ? kTealMid : kTealHi);
    const IColor halo = isTop ? kGold : kTeal;
    const float lw = LineW(std::max(0.65f, 2.0f - static_cast<float>(arch.depth) * 0.34f) + 0.55f * flash, sc, thumb);
    const float haloW = thumb ? 0.f : ((arch.depth <= 1 ? (4.0f + 4.5f * flash) : (1.8f + 3.0f * flash)) * sc);
    const float alpha = std::clamp((0.84f - static_cast<float>(arch.depth) * 0.13f) + 0.35f * flash, 0.22f, 0.98f);

    const int segs = std::clamp(static_cast<int>(radX * 0.45f) + 12, 12, 48);
    BuildHalfEllipsePath(g, acx, cy, radX, ry, isTop, segs);
    StrokeGlowCurrentPath(g, halo, Mix(col, kCreamBright, 0.65f * flash), lw, haloW, 0.18f + 0.24f * flash, alpha);
  }

  // Taut horizontal fundamental guitar string + vibrating ghost echoes.
  const int stringPts = thumb ? 16 : (compact ? 48 : 140);
  if (!isRest && (E > 0.02f || P > 0.02f))
  {
    BuildStringPath(g, cx, cy, halfW, maxH, isRest, E, P, t, 1.35f, 1.1f, stringPts);
    StrokeGlowCurrentPath(g, kTeal, kTealHi, LineW(1.0f, sc, false), 3.0f * sc, 0.22f * E, 0.55f * E);

    BuildStringPath(g, cx, cy, halfW, maxH, isRest, E, P, t, -1.15f, 2.3f, stringPts);
    StrokeGlowCurrentPath(g, kAmber, kGold, LineW(1.0f, sc, false), 3.0f * sc, 0.22f * E, 0.52f * E);
  }
  BuildStringPath(g, cx, cy, halfW, maxH, isRest, E, P, t, 1.f, 0.f, stringPts);
  StrokeGlowCurrentPath(g, kGold, Mix(kGoldHi, kCreamBright, 0.35f + 0.65f * P), LineW(2.1f + 0.9f * P, sc, thumb),
                        thumb ? 0.f : (6.0f + 6.0f * P) * sc, 0.32f + 0.30f * P, 0.96f);

  // Nodal harmonic beads sitting along the bridge string.
  if (!thumb)
  {
    for (float u : data.nodes)
    {
      const float dist = std::abs(u);
      const bool isBridge = dist > 0.99f;
      const bool isOctave = dist < 0.01f || std::abs(dist - 0.5f) < 0.01f;
      if (compact && !isBridge && !isOctave)
        continue;
      const float px = cx + u * halfW;
      float flash = 0.f;
      for (int pi = 0; pi < pulses.count; ++pi)
      {
        const auto& pl = pulses.items[static_cast<size_t>(pi)];
        flash += pl.env * std::max(0.f, 1.f - std::abs(pl.u - dist) * 5.0f);
      }
      const float fl = std::min(1.f, flash);
      const float r = std::max(0.75f, (isBridge ? 3.4f : (isOctave ? 2.4f : 1.45f)) * sc * (1.f + 0.45f * fl));
      DrawGlowDot(g, px, cy, r, (isOctave || isBridge) ? kGold : kTeal,
                  fl > 0.25f ? kCreamBright : ((isOctave || isBridge) ? kGoldHi : kTealHi),
                  ((isBridge ? 6.f : 3.8f) + 5.5f * fl) * sc, 0.85f + 0.15f * fl);
    }
  }
}
} // namespace bridge_detail

inline void DrawCustomHarmonicBridge(IGraphics& g, const IRECT& rect)
{
  bridge_detail::DrawHarmonicBridgeScene(g, rect, RestMotion(102u));
}

class CustomHarmonicBridgeAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomHarmonicBridge(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.DrawLit(g, r, m.bloom);
      return;
    }
    bridge_detail::DrawHarmonicBridgeScene(g, r, m);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  ArtLayer mFull;
};

inline std::unique_ptr<ArtAnimator> MakeCustomHarmonicBridgeAnimator()
{
  return std::make_unique<CustomHarmonicBridgeAnimator>();
}
} // namespace volumart::art
