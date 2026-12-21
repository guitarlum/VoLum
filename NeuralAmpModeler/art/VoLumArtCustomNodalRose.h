#pragma once

// Custom amp face: Nodal Rose.
// Three-scale polar-harmonic Chladni standing-wave nodal plate inside a
// compass-ticked Art Deco brass bezel. Signal level blends secondary teal
// overtones; each pick fires an expanding standing-wave ring that flashes the
// nodal crossing beads. Returns to its exact rest still on silence.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomHarmonic.h"
#include "VoLumArtHarmonicMath.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace volumart::art
{
namespace nodal_detail
{
using namespace harmonicdraw;

inline const harmonic::NodalRoseData& CachedHeroData()
{
  static const harmonic::NodalRoseData kData = harmonic::BuildNodalRoseData(false);
  return kData;
}

inline const harmonic::NodalRoseData& CachedCompactData()
{
  static const harmonic::NodalRoseData kData = harmonic::BuildNodalRoseData(true);
  return kData;
}

inline void StrokeContours(IGraphics& g, float cx, float cy, float R, const std::vector<harmonic::ContourSeg>& segs,
                           const IColor& haloCol, float haloW, float haloA, const IColor& coreCol, float coreW,
                           float coreA, float rotRad, float scale)
{
  if (segs.empty() || (coreA <= 0.008f && haloA <= 0.008f))
    return;
  const float sc = R * scale;
  const float cs = std::cos(rotRad);
  const float sn = std::sin(rotRad);
  g.PathClear();
  for (const auto& s : segs)
  {
    const float x0 = cx + (s.x0 * cs - s.y0 * sn) * sc;
    const float y0 = cy + (s.x0 * sn + s.y0 * cs) * sc;
    const float x1 = cx + (s.x1 * cs - s.y1 * sn) * sc;
    const float y1 = cy + (s.x1 * sn + s.y1 * cs) * sc;
    g.PathMoveTo(x0, y0);
    g.PathLineTo(x1, y1);
  }
  if (haloW > 0.f && haloA > 0.008f)
  {
    IStrokeOptions keep = RoundStroke();
    keep.mPreserve = true;
    g.PathStroke(WithA(haloCol, std::clamp(haloA, 0.f, 1.f)), haloW, keep);
  }
  if (coreA > 0.008f)
    g.PathStroke(WithA(coreCol, std::clamp(coreA, 0.f, 1.f)), coreW, RoundStroke());
}

inline void DrawNodalRoseScene(IGraphics& g, const IRECT& rect, const ArtMotion& m)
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
  const auto& data = compact ? CachedCompactData() : CachedHeroData();

  const bool isRest = m.IsRest();
  const float E = isRest ? 0.f : m.energy;
  const float P = isRest ? 0.f : m.pick;
  const float t = static_cast<float>(m.clock);
  const auto pulses = harmonic::ExtractPickPulses(m, 1.15f, 1.35f);

  if (!thumb)
  {
    DrawBloom(g, cx, cy, R * 1.28f, kGold, 0.08f + 0.09f * E + 0.08f * P);
    DrawBloom(g, cx, cy, R * 0.85f, kTeal, 0.05f + 0.06f * E);
    if (!compact)
      DrawDust(g, cx, cy, rect.W() * 0.44f, rect.H() * 0.44f, 34, 101u, E, sc);
  }

  // Engraved outer Art Deco astrolabe rings.
  struct RingSpec
  {
    float rr;
    IColor col;
    float lw;
    float al;
  };
  const RingSpec rings[] = {
    {1.02f, kBrass, 1.0f, 0.34f + 0.25f * E},   {0.98f, kGold, 1.6f, 0.65f + 0.30f * E + 0.25f * P},
    {0.86f, kTealMid, 0.9f, 0.36f + 0.25f * E}, {0.45f, kGold, 1.1f, 0.48f + 0.25f * E},
    {0.14f, kGoldHi, 1.2f, 0.62f + 0.30f * E},
  };
  for (const auto& rg : rings)
  {
    if (thumb && rg.rr == 1.02f)
      continue;
    g.DrawCircle(WithA(rg.col, std::clamp(rg.al, 0.f, 1.f)), cx, cy, R * rg.rr, nullptr, LineW(rg.lw, sc, thumb));
  }

  // 32 harmonic dial ticks around rim.
  if (!thumb)
  {
    for (int i = 0; i < 32; ++i)
    {
      const float a = (static_cast<float>(i) / 32.f) * harmonic::kTau;
      const bool major = (i % 4 == 0);
      const float r0 = R * (major ? 0.94f : 0.985f);
      const float r1 = R * (major ? 1.06f : 1.025f);
      g.DrawLine(WithA(major ? kGoldHi : kBrass, std::clamp((major ? 0.72f : 0.38f) + 0.22f * E, 0.f, 1.f)),
                 cx + std::cos(a) * r0, cy + std::sin(a) * r0, cx + std::cos(a) * r1, cy + std::sin(a) * r1, nullptr,
                 LineW(major ? 1.3f : 0.8f, sc, false));
    }

    // Fine 8-fold symmetry axis hairlines.
    for (int i = 0; i < 8; ++i)
    {
      const float a = (static_cast<float>(i) / 8.f) * harmonic::kTau;
      g.DrawLine(WithA((i % 2 == 0) ? kGold : kTeal, std::clamp(0.16f + 0.12f * E, 0.f, 1.f)),
                 cx + std::cos(a) * R * 0.14f, cy + std::sin(a) * R * 0.14f, cx + std::cos(a) * R * 0.98f,
                 cy + std::sin(a) * R * 0.98f, nullptr, LineW(0.75f, sc, false));
    }
  }

  const float drift1 = isRest ? 0.f : std::sin(t * 0.65f) * 0.045f * E;
  const float drift2 = isRest ? 0.f : -std::sin(t * 0.95f) * 0.065f * E;
  const float pulseScale = 1.f + 0.018f * P;

  // Tier 2 (teal harmonic overtone lace).
  StrokeContours(g, cx, cy, R, data.tier2, kTeal, thumb ? 0.f : LineW(2.8f, sc, false), 0.14f + 0.18f * E, kTealHi,
                 LineW(0.95f, sc, thumb), 0.56f + 0.34f * E, drift2, 1.f);

  // Live harmonic overtone interference lace (fades in strictly with energy).
  if (!isRest && E > 0.02f)
  {
    const float liveA = 0.42f * E * (0.65f + 0.35f * std::sin(t * 3.2f));
    StrokeContours(
      g, cx, cy, R, data.liveOver, kTeal, 0.f, 0.f, kTealHi, LineW(1.0f, sc, thumb), liveA, -drift1 * 1.4f, 1.f);
  }

  // Tier 1 (primary gold standing-wave Chladni contours).
  StrokeContours(g, cx, cy, R, data.tier1, kGold, thumb ? 0.f : LineW(4.4f, sc, false), 0.20f + 0.24f * E + 0.22f * P,
                 Mix(kGoldHi, kCreamBright, 0.4f * P), LineW(1.55f, sc, thumb), 0.88f + 0.12f * E, drift1, pulseScale);

  // Tier 3 (inner self-similar micro-fractal medallion).
  if (!thumb)
  {
    StrokeContours(g, cx, cy, R, data.tier3, kAmber, LineW(2.4f, sc, false), 0.18f + 0.22f * E, kGoldHi,
                   LineW(0.85f, sc, false), 0.72f + 0.25f * E, -drift1 * 1.5f, 1.f);
  }

  // Standing-wave pick ripples expanding cleanly from center to rim.
  const IBlend add(EBlend::Add, 1.f);
  for (int pi = 0; pi < pulses.count; ++pi)
  {
    const auto& pl = pulses.items[static_cast<size_t>(pi)];
    const float rr = std::clamp(pl.u, 0.f, 1.06f) * R;
    if (rr > R * 1.04f || rr <= 0.5f)
      continue;
    g.DrawCircle(WithA(kGoldHi, 0.32f * pl.env), cx, cy, rr, &add, LineW(6.5f, sc, false));
    g.DrawCircle(WithA(kCreamBright, 0.85f * pl.env), cx, cy, rr, &add, LineW(1.4f, sc, false));
  }

  // Glowing nodal crossing beads at exact harmonic radii.
  if (!thumb)
  {
    struct BeadRing
    {
      float r;
      int n;
      float offset;
      bool gold;
    };
    const BeadRing beadRings[] = {
      {0.45f, 8, 0.f, true},
      {0.68f, 16, harmonic::kPi / 16.f, false},
      {0.98f, 8, 0.f, true},
    };
    for (const auto& rg : beadRings)
    {
      float flash = 0.f;
      for (int pi = 0; pi < pulses.count; ++pi)
      {
        const auto& pl = pulses.items[static_cast<size_t>(pi)];
        flash += pl.env * std::max(0.f, 1.f - std::abs(pl.u - rg.r) * 7.5f);
      }
      const float fl = std::min(1.f, flash);
      for (int i = 0; i < rg.n; ++i)
      {
        const float a =
          rg.offset + (static_cast<float>(i) / static_cast<float>(rg.n)) * harmonic::kTau + (rg.gold ? drift1 : drift2);
        const float px = cx + std::cos(a) * R * rg.r;
        const float py = cy + std::sin(a) * R * rg.r;
        const float br = std::max(0.8f, (rg.gold ? 2.1f : 1.5f) * sc * (1.f + 0.65f * fl));
        const float glowR = ((rg.gold ? 4.5f : 3.2f) + 5.0f * fl) * sc;
        DrawGlowDot(g, px, py, br, rg.gold ? kGold : kTeal, fl > 0.25f ? kCreamBright : (rg.gold ? kGoldHi : kTealHi),
                    glowR, 0.78f + 0.22f * std::min(1.f, E + fl));
      }
    }
  }

  // Center dark obsidian jewel with bright gold rim.
  g.FillCircle(WithA(kWell, 0.96f), cx, cy, R * 0.085f);
  DrawGlowDot(
    g, cx, cy, std::max(1.2f, (2.8f + 1.4f * P) * sc), kGold, kCreamBright, (6.f + 7.f * P) * sc, 0.85f + 0.15f * E);
}
} // namespace nodal_detail

inline void DrawCustomNodalRose(IGraphics& g, const IRECT& rect)
{
  nodal_detail::DrawNodalRoseScene(g, rect, RestMotion(100u));
}

class CustomNodalRoseAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomNodalRose(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.DrawLit(g, r, m.bloom);
      return;
    }
    nodal_detail::DrawNodalRoseScene(g, r, m);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  ArtLayer mFull;
};

inline std::unique_ptr<ArtAnimator> MakeCustomNodalRoseAnimator()
{
  return std::make_unique<CustomNodalRoseAnimator>();
}
} // namespace volumart::art
