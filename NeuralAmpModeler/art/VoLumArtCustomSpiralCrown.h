#pragma once

// Custom amp face: Spiral Crown.
// Interlocking golden-angle Fibonacci parastichy spirals (8, 13, 21, 34 arms)
// with self-similar miniature ring and teal diamond glyphs around a dark
// obsidian eye. Signal level drives counter-turning waves along gold and teal
// arms; each pick ripples outward from the eye. Returns to its exact rest still
// on silence.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomHarmonic.h"
#include "VoLumArtHarmonicMath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace volumart::art
{
namespace spiral_detail
{
using namespace harmonicdraw;

inline const std::vector<harmonic::SpiralPoint>& CachedPoints()
{
  static const std::vector<harmonic::SpiralPoint> kPts = harmonic::BuildSpiralCrownPoints(260);
  return kPts;
}

struct SpiralCoord
{
  float x = 0.f;
  float y = 0.f;
  float u = 0.f;
};

struct SpiralScratch
{
  std::vector<SpiralCoord> coords;

  void Reserve() { coords.reserve(40); }
};

inline void DrawSpiralCrownScene(IGraphics& g, const IRECT& rect, const ArtMotion& m, SpiralScratch& scratch)
{
  const float cx = rect.MW();
  const float cy = rect.MH();
  const float minDim = std::min(rect.W(), rect.H());
  const float R = minDim * 0.445f;
  if (R <= 1.f)
    return;

  const bool thumb = minDim <= 40.f;
  const bool compact = minDim <= 95.f;
  const float sc = ScaleFromRadius(R);
  const auto& pts = CachedPoints();

  const bool isRest = m.IsRest();
  const float E = isRest ? 0.f : m.energy;
  const float P = isRest ? 0.f : m.pick;
  const float t = static_cast<float>(m.clock);
  const auto pulses = harmonic::ExtractPickPulses(m, 1.10f, 1.35f);

  if (!thumb)
  {
    DrawBloom(g, cx, cy, R * 1.25f, kGold, 0.09f + 0.10f * E + 0.09f * P);
    DrawBloom(g, cx, cy, R * 0.72f, kTeal, 0.06f + 0.07f * E);
    if (!compact)
      DrawDust(g, cx, cy, rect.W() * 0.44f, rect.H() * 0.44f, 30, 202u, E, sc);
  }

  // Outer precision rings.
  struct RingSpec
  {
    float rr;
    IColor col;
    float lw;
    float al;
  };
  const RingSpec rings[] = {
    {1.03f, kBrass, 0.9f, 0.30f + 0.22f * E},
    {0.995f, kGold, 1.3f, 0.52f + 0.28f * E},
    {0.155f, kGoldHi, 1.6f, 0.78f + 0.22f * E},
    {0.115f, kTeal, 0.9f, 0.48f + 0.28f * E},
  };
  for (const auto& rg : rings)
  {
    if (thumb && (rg.rr == 1.03f || rg.rr == 0.115f))
      continue;
    g.DrawCircle(WithA(rg.col, std::clamp(rg.al, 0.f, 1.f)), cx, cy, R * rg.rr, nullptr, LineW(rg.lw, sc, thumb));
  }

  // Subtle counter-rotation breathing only while sounding (0 at rest).
  const float rot = isRest ? 0.f : std::sin(t * 0.45f) * 0.055f * E;
  auto ptPos = [&](const harmonic::SpiralPoint& p, float& outX, float& outY) {
    const float aa = p.a + rot * (0.4f + 0.6f * p.u);
    const float rr = p.r * R * (1.f + 0.015f * P * p.u);
    outX = cx + std::cos(aa) * rr;
    outY = cy + std::sin(aa) * rr;
  };

  struct Family
  {
    int step;
    IColor col;
    IColor halo;
    float lw;
    float haloW;
    float baseA;
    float dir;
    float speed;
    float maxU;
  };
  const Family families[] = {
    {8, kBrass, kGold, 0.95f, 1.8f, 0.44f, -1.f, 1.1f, 0.52f},
    {34, kBrass, kGold, 0.80f, 0.f, 0.36f, 1.f, 2.2f, 1.01f},
    {21, kTealHi, kTeal, 1.10f, 2.6f, 0.62f, -1.f, 1.7f, 1.01f},
    {13, kGoldHi, kGold, 1.45f, 3.8f, 0.84f, 1.f, 1.3f, 1.01f},
  };

  for (const auto& fam : families)
  {
    if (thumb && (fam.step == 8 || fam.step == 34))
      continue;
    for (int start = 0; start < fam.step; ++start)
    {
      scratch.coords.clear();
      bool addedAnchor = false;
      for (size_t idx = static_cast<size_t>(start); idx < pts.size(); idx += static_cast<size_t>(fam.step))
      {
        const auto& p = pts[idx];
        if (p.u > fam.maxU)
          continue;
        if (!addedAnchor && fam.step <= 13)
        {
          const float a0 = p.a - (fam.dir > 0.f ? 0.36f : -0.36f) + rot * 0.4f;
          scratch.coords.push_back({cx + std::cos(a0) * R * 0.155f, cy + std::sin(a0) * R * 0.155f, 0.f});
          addedAnchor = true;
        }
        float px = 0.f, py = 0.f;
        ptPos(p, px, py);
        scratch.coords.push_back({px, py, p.u});
      }
      if (scratch.coords.size() < 2)
        continue;

      const size_t nC = scratch.coords.size();
      if (thumb)
      {
        // Fast single polyline path for tiny sidebar thumbnail.
        g.PathClear();
        g.PathMoveTo(scratch.coords[0].x, scratch.coords[0].y);
        for (size_t j = 1; j < nC; ++j)
          g.PathLineTo(scratch.coords[j].x, scratch.coords[j].y);
        g.PathStroke(WithA(fam.col, fam.baseA), LineW(fam.lw, sc, true), RoundStroke());
        continue;
      }

      // Smooth quadratic midpoint spline segments so spirals flow like silk.
      for (size_t j = 0; j + 1 < nC; ++j)
      {
        const auto& c0 = scratch.coords[j];
        const auto& c1 = scratch.coords[j + 1];
        const auto& prev = (j > 0) ? scratch.coords[j - 1] : c0;
        const float sx = (j == 0) ? c0.x : 0.5f * (prev.x + c0.x);
        const float sy = (j == 0) ? c0.y : 0.5f * (prev.y + c0.y);
        const float ex = (j + 2 == nC) ? c1.x : 0.5f * (c0.x + c1.x);
        const float ey = (j + 2 == nC) ? c1.y : 0.5f * (c0.y + c1.y);
        const float uMid = 0.5f * (c0.u + c1.u);

        float wave = 0.f;
        if (!isRest)
        {
          const float ph = fam.dir * uMid * 3.f - t * fam.speed
                           + (static_cast<float>(start) / static_cast<float>(fam.step)) * harmonic::kTau * 0.25f;
          const float w = 0.5f + 0.5f * std::cos(ph);
          wave = E * w * w * w;
          for (int pi = 0; pi < pulses.count; ++pi)
          {
            const auto& pl = pulses.items[static_cast<size_t>(pi)];
            wave += 0.9f * pl.env * std::max(0.f, 1.f - std::abs(pl.u - uMid) * 5.0f);
          }
        }
        const float taper = 0.46f + 0.54f * std::sin(std::clamp(uMid, 0.05f, 0.98f) * harmonic::kPi * 0.92f);
        const float al = std::clamp(fam.baseA * taper + 0.55f * wave, 0.08f, 0.98f);
        const float coreW = LineW(fam.lw * (0.68f + 0.52f * taper), sc, false);
        const float haloW = (fam.haloW > 0.f && !compact) ? (fam.haloW * sc) : 0.f;
        const IColor coreCol = (wave > 0.35f) ? Mix(fam.col, kCreamBright, std::min(0.85f, wave)) : fam.col;

        g.PathClear();
        g.PathMoveTo(sx, sy);
        g.PathQuadraticBezierTo(c0.x, c0.y, ex, ey);
        StrokeGlowCurrentPath(g, fam.halo, coreCol, coreW, haloW, al * (0.22f + 0.24f * std::min(1.f, wave)), al);
      }
    }
  }

  // Self-similar nested miniature ring-or-diamond glyphs at Fibonacci nodes.
  if (!thumb)
  {
    for (const auto& p : pts)
    {
      if (compact && (p.k % 2 != 0))
        continue;
      float px = 0.f, py = 0.f;
      ptPos(p, px, py);
      float flash = 0.f;
      if (!isRest)
      {
        const float wv = 0.5f + 0.5f * std::cos(p.u * 6.5f - t * 2.8f);
        flash = 0.45f * E * wv * wv;
        for (int pi = 0; pi < pulses.count; ++pi)
        {
          const auto& pl = pulses.items[static_cast<size_t>(pi)];
          flash += pl.env * std::max(0.f, 1.f - std::abs(pl.u - p.u) * 6.5f);
        }
      }
      const float fl = std::min(1.f, flash);
      const bool isMajor = (p.k % 5 == 0);
      const bool isTeal = (p.k % 3 == 0) && !isMajor;
      const float sz = (1.1f + 3.4f * std::pow(p.u, 0.85f)) * (isMajor ? 1.25f : 0.82f) * sc;

      if (isMajor && p.u > 0.28f)
      {
        g.DrawCircle(WithA(fl > 0.2f ? kCreamBright : kGoldHi, std::clamp(0.55f + 0.4f * fl, 0.f, 1.f)), px, py,
                     sz * 1.35f, nullptr, LineW(0.9f, sc, false));
        DrawGlowDot(g, px, py, std::max(0.6f, sz * 0.45f), kGold, fl > 0.25f ? kCreamBright : kGoldHi,
                    (2.5f + 4.5f * fl) * sc, 0.78f + 0.22f * fl);
      }
      else if (isTeal)
      {
        const float d = sz * 1.05f;
        g.PathClear();
        g.PathMoveTo(px, py - d);
        g.PathLineTo(px + d, py);
        g.PathLineTo(px, py + d);
        g.PathLineTo(px - d, py);
        g.PathClose();
        g.PathStroke(WithA(fl > 0.25f ? kCreamBright : kTealHi, std::clamp(0.52f + 0.42f * fl, 0.f, 1.f)),
                     LineW(0.85f, sc, false), RoundStroke());
      }
      else
      {
        DrawGlowDot(g, px, py, std::max(0.5f, sz * 0.34f), kGold, kGoldHi, (1.6f + 2.8f * fl) * sc, 0.46f + 0.48f * fl);
      }
    }
  }

  // Dark obsidian central eye with luminous pick-reactive eclipse rim.
  g.FillCircle(WithA(kWell, 0.98f), cx, cy, R * 0.145f);
  if (!thumb)
    DrawBloom(g, cx, cy, R * (0.14f + 0.08f * P), kGoldHi, 0.16f + 0.28f * E + 0.45f * P);
  g.DrawCircle(
    WithA(Mix(kGoldHi, kCreamBright, P), 0.90f), cx, cy, R * 0.145f, nullptr, LineW(1.8f + 1.2f * P, sc, thumb));
}
} // namespace spiral_detail

inline void DrawCustomSpiralCrown(IGraphics& g, const IRECT& rect)
{
  spiral_detail::SpiralScratch scratch;
  scratch.Reserve();
  spiral_detail::DrawSpiralCrownScene(g, rect, RestMotion(101u), scratch);
}

class CustomSpiralCrownAnimator final : public ArtAnimator
{
public:
  CustomSpiralCrownAnimator() { mScratch.Reserve(); }

  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomSpiralCrown(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.DrawLit(g, r, m.bloom);
      return;
    }
    spiral_detail::DrawSpiralCrownScene(g, r, m, mScratch);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  ArtLayer mFull;
  spiral_detail::SpiralScratch mScratch;
};

inline std::unique_ptr<ArtAnimator> MakeCustomSpiralCrownAnimator()
{
  return std::make_unique<CustomSpiralCrownAnimator>();
}
} // namespace volumart::art
