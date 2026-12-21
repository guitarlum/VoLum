#pragma once

// Pure (IGraphics-free) geometry and motion helpers for the five flat 2D
// harmonic fractal custom amp faces (Nodal Rose, Spiral Crown, Harmonic Bridge,
// Signal Labyrinth, Harmonic Weave). Doctested in test_volum_art_anim.cpp.

#include "VoLumArtMotion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace volumart::harmonic
{
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTau = 6.28318530717958647692f;

struct Pt2
{
  float x = 0.f;
  float y = 0.f;
};

struct ContourSeg
{
  float x0 = 0.f;
  float y0 = 0.f;
  float x1 = 0.f;
  float y1 = 0.f;
};

struct PickPulse
{
  float u = 0.f;
  float age = 0.f;
  float env = 0.f;
  uint32_t id = 0u;
};

struct PickPulseList
{
  std::array<PickPulse, kOnsetSlots> items{};
  int count = 0;
};

// Pick-wave impulses from ArtMotion::onsetAge[4]. Strictly empty on rest and
// smoothly faded to zero before maxAge so no animation pops on expiry.
inline PickPulseList ExtractPickPulses(const ArtMotion& m, float speed = 1.15f, float maxAge = 1.45f)
{
  PickPulseList out;
  if (m.IsRest())
    return out;
  for (int k = 0; k < kOnsetSlots; ++k)
  {
    const float age = m.onsetAge[k];
    if (age < 0.f || age >= maxAge)
      continue;
    const float env = std::exp(-1.55f * age) * (1.f - Smoothstep(maxAge * 0.65f, maxAge, age));
    if (env > 0.01f)
    {
      out.items[static_cast<size_t>(out.count++)] = {
        age * speed, age, env, (m.onsets >= static_cast<uint32_t>(k)) ? (m.onsets - static_cast<uint32_t>(k)) : 0u};
    }
  }
  return out;
}

// ============================================================================
// Nodal Rose: 3-scale polar-harmonic Chladni standing-wave contours
// ============================================================================

template <typename EvalFn>
inline std::vector<ContourSeg> ExtractChladniContours(int gridN, float rMaxNorm, EvalFn&& evalFn)
{
  std::vector<ContourSeg> segs;
  if (gridN < 4)
    return segs;
  const int stride = gridN + 1;
  std::vector<float> vals(static_cast<size_t>(stride * stride), 0.f);
  const float step = 2.f / static_cast<float>(gridN);
  for (int j = 0; j <= gridN; ++j)
  {
    const float y = -1.f + static_cast<float>(j) * step;
    for (int i = 0; i <= gridN; ++i)
    {
      const float x = -1.f + static_cast<float>(i) * step;
      vals[static_cast<size_t>(j * stride + i)] = evalFn(x, y);
    }
  }
  const float r2Max = rMaxNorm * rMaxNorm;
  for (int j = 0; j < gridN; ++j)
  {
    const float y0 = -1.f + static_cast<float>(j) * step;
    const float y1 = y0 + step;
    const float yc = 0.5f * (y0 + y1);
    for (int i = 0; i < gridN; ++i)
    {
      const float x0 = -1.f + static_cast<float>(i) * step;
      const float x1 = x0 + step;
      const float xc = 0.5f * (x0 + x1);
      if (xc * xc + yc * yc > r2Max)
        continue;
      const float v00 = vals[static_cast<size_t>(j * stride + i)];
      const float v10 = vals[static_cast<size_t>(j * stride + i + 1)];
      const float v11 = vals[static_cast<size_t>((j + 1) * stride + i + 1)];
      const float v01 = vals[static_cast<size_t>((j + 1) * stride + i)];
      Pt2 pts[4];
      int nPts = 0;
      if ((v00 > 0.f) != (v10 > 0.f))
        pts[nPts++] = {x0 + (v00 / (v00 - v10)) * step, y0};
      if ((v10 > 0.f) != (v11 > 0.f))
        pts[nPts++] = {x1, y0 + (v10 / (v10 - v11)) * step};
      if ((v11 > 0.f) != (v01 > 0.f))
        pts[nPts++] = {x1 - (v11 / (v11 - v01)) * step, y1};
      if ((v01 > 0.f) != (v00 > 0.f))
        pts[nPts++] = {x0, y1 - (v01 / (v01 - v00)) * step};
      if (nPts == 2)
      {
        segs.push_back({pts[0].x, pts[0].y, pts[1].x, pts[1].y});
      }
      else if (nPts == 4)
      {
        segs.push_back({pts[0].x, pts[0].y, pts[1].x, pts[1].y});
        segs.push_back({pts[2].x, pts[2].y, pts[3].x, pts[3].y});
      }
    }
  }
  return segs;
}

struct NodalRoseData
{
  std::vector<ContourSeg> tier1;
  std::vector<ContourSeg> tier2;
  std::vector<ContourSeg> tier3;
  std::vector<ContourSeg> liveOver;
};

inline NodalRoseData BuildNodalRoseData(bool compact = false)
{
  NodalRoseData d;
  const int g1 = compact ? 56 : 120;
  const int g2 = compact ? 58 : 124;
  const int g3 = compact ? 44 : 100;
  const int gLive = compact ? 44 : 96;

  d.tier1 = ExtractChladniContours(g1, 0.96f, [](float x, float y) {
    const float r = std::hypot(x, y);
    const float a = std::atan2(y, x);
    return std::cos(4.f * a) * std::sin(kPi * 2.5f * r) - 0.62f * std::cos(8.f * a) * std::sin(kPi * 1.5f * r);
  });
  d.tier2 = ExtractChladniContours(g2, 0.86f, [](float x, float y) {
    const float r = std::hypot(x, y);
    const float a = std::atan2(y, x);
    return std::cos(8.f * a) * std::sin(kPi * 4.0f * r) + 0.55f * std::cos(4.f * a) * std::cos(kPi * 3.0f * r);
  });
  d.tier3 = ExtractChladniContours(g3, 0.45f, [](float x, float y) {
    const float r = std::hypot(x, y);
    const float a = std::atan2(y, x);
    return std::cos(8.f * a) * std::sin(kPi * 6.5f * r) - 0.5f * std::sin(16.f * a) * std::sin(kPi * 4.5f * r);
  });
  d.liveOver = ExtractChladniContours(gLive, 0.94f, [](float x, float y) {
    const float r = std::hypot(x, y);
    const float a = std::atan2(y, x);
    return std::cos(12.f * a) * std::sin(kPi * 3.5f * r) - 0.55f * std::cos(4.f * a) * std::sin(kPi * 5.0f * r);
  });
  return d;
}

// ============================================================================
// Spiral Crown: Golden-angle Fibonacci phyllotaxis lattice
// ============================================================================

struct SpiralPoint
{
  int k = 0;
  float u = 0.f;
  float r = 0.f;
  float a = 0.f;
};

inline std::vector<SpiralPoint> BuildSpiralCrownPoints(int count = 260)
{
  std::vector<SpiralPoint> pts;
  pts.reserve(static_cast<size_t>(count));
  const float goldenAngle = kPi * (3.f - std::sqrt(5.f)); // 137.507764 deg
  for (int k = 1; k <= count; ++k)
  {
    const float u = std::sqrt(static_cast<float>(k) / static_cast<float>(count));
    const float r = 0.155f + 0.835f * u;
    const float a = static_cast<float>(k) * goldenAngle;
    pts.push_back({k, u, r, a});
  }
  return pts;
}

// ============================================================================
// Harmonic Bridge: Recursive Farey / Cantor overtone arches & nodal fractions
// ============================================================================

struct BridgeArch
{
  float u0 = 0.f;
  float u1 = 0.f;
  float center = 0.f;
  float span = 0.f;
  int depth = 0;
  int side = -1; // -1 = top (gold), +1 = bottom (teal)
  bool overtone = false;
};

struct HarmonicBridgeData
{
  std::vector<BridgeArch> arches;
  std::vector<float> nodes;
};

inline void SubdivideBridgeArches(std::vector<BridgeArch>& out, float u0, float u1, int depth, int side)
{
  const float span = u1 - u0;
  const float center = 0.5f * (u0 + u1);
  out.push_back({u0, u1, center, span, depth, side, false});
  if (depth >= 5 || span < 0.032f)
    return;
  if (depth == 0)
  {
    SubdivideBridgeArches(out, u0, center, depth + 1, side);
    SubdivideBridgeArches(out, center, u1, depth + 1, side);
    const float t1 = u0 + span / 3.f;
    const float t2 = u0 + (2.f * span) / 3.f;
    out.push_back({u0, t1, 0.5f * (u0 + t1), span / 3.f, depth + 1, side, true});
    out.push_back({t1, t2, 0.5f * (t1 + t2), span / 3.f, depth + 1, side, true});
    out.push_back({t2, u1, 0.5f * (t2 + u1), span / 3.f, depth + 1, side, true});
  }
  else
  {
    SubdivideBridgeArches(out, u0, center, depth + 1, side);
    SubdivideBridgeArches(out, center, u1, depth + 1, side);
  }
}

inline HarmonicBridgeData BuildHarmonicBridgeData()
{
  HarmonicBridgeData d;
  SubdivideBridgeArches(d.arches, -1.f, 1.f, 0, -1); // gold overtone arches above string
  SubdivideBridgeArches(d.arches, -1.f, 1.f, 0, 1); // teal undertone arches below string

  std::vector<int> milliNodes;
  for (int q : {1, 2, 3, 4, 6, 8})
  {
    for (int p = 0; p <= q; ++p)
    {
      const float u = -1.f + 2.f * (static_cast<float>(p) / static_cast<float>(q));
      milliNodes.push_back(static_cast<int>(std::lround(u * 1000.f)));
    }
  }
  std::sort(milliNodes.begin(), milliNodes.end());
  milliNodes.erase(std::unique(milliNodes.begin(), milliNodes.end()), milliNodes.end());
  d.nodes.reserve(milliNodes.size());
  for (int m : milliNodes)
    d.nodes.push_back(static_cast<float>(m) * 0.001f);
  return d;
}

// ============================================================================
// Signal Labyrinth: Order-4 & Order-2 chamfered space-filling Hilbert curves
// ============================================================================

inline void HilbertD2XY(int n, int d, int& outX, int& outY)
{
  int t = d;
  int x = 0;
  int y = 0;
  for (int s = 1; s < n; s <<= 1)
  {
    const int rx = 1 & (t >> 1);
    const int ry = 1 & (t ^ rx);
    if (ry == 0)
    {
      if (rx == 1)
      {
        x = s - 1 - x;
        y = s - 1 - y;
      }
      std::swap(x, y);
    }
    x += s * rx;
    y += s * ry;
    t >>= 2;
  }
  outX = x;
  outY = y;
}

inline std::vector<Pt2> BuildChamferedHilbert(int order)
{
  const int n = 1 << order;
  std::vector<Pt2> raw;
  raw.reserve(static_cast<size_t>(n * n));
  for (int i = 0; i < n * n; ++i)
  {
    int gx = 0, gy = 0;
    HilbertD2XY(n, i, gx, gy);
    raw.push_back({(static_cast<float>(gx) + 0.5f) / static_cast<float>(n) * 2.f - 1.f,
                   (static_cast<float>(gy) + 0.5f) / static_cast<float>(n) * 2.f - 1.f});
  }
  constexpr float kCham = 0.24f;
  std::vector<Pt2> pts;
  pts.reserve(raw.size() * 2);
  pts.push_back(raw.front());
  for (size_t i = 1; i + 1 < raw.size(); ++i)
  {
    const Pt2 p0 = raw[i - 1];
    const Pt2 p1 = raw[i];
    const Pt2 p2 = raw[i + 1];
    const float dx1 = p1.x - p0.x, dy1 = p1.y - p0.y;
    const float dx2 = p2.x - p1.x, dy2 = p2.y - p1.y;
    if (std::abs(dx1 * dy2 - dy1 * dx2) > 1e-6f)
    {
      pts.push_back({p1.x - dx1 * kCham, p1.y - dy1 * kCham});
      pts.push_back({p1.x + dx2 * kCham, p1.y + dy2 * kCham});
    }
    else
    {
      pts.push_back(p1);
    }
  }
  pts.push_back(raw.back());
  return pts;
}

struct HilbertData
{
  std::vector<Pt2> mainCurve;
  std::vector<Pt2> coarseCurve;
};

inline HilbertData BuildHilbertData()
{
  return {BuildChamferedHilbert(4), BuildChamferedHilbert(2)};
}

// ============================================================================
// Harmonic Weave: Bounded overtone phase drift (0 at rest, no large-clock unwind)
// ============================================================================

inline float HarmonicWeaveMicroDrift(const ArtMotion& m, float altSign)
{
  if (m.IsRest())
    return 0.f;
  const float livePhase = static_cast<float>(m.clock) * 0.55f;
  return std::sin(livePhase * 0.9f) * 0.75f * m.energy * altSign;
}
} // namespace volumart::harmonic
