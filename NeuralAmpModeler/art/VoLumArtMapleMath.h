#pragma once

// Pure geometry and motion math for the Maple custom-amp faces:
//   - Style 6: Apollonian Orbit (asymmetric Complex Descartes circle packing +
//              tangency-preserving Mobius hyperbolic drift)
//   - Style 7: Penrose Prism (10-fold Robinson-triangle P3 rhombus deflation +
//              Ammann-bar segments + {10/3} decagram core)
//
// No IGraphics dependency so test_volum_art_anim.cpp can verify every invariant
// directly (tangency preservation, exact rest-pose return, golden-ratio tiling,
// and bounded specular/aurora budgets).

#include "VoLumArtMotion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace volumart::maple
{
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTau = 2.f * kPi;
inline constexpr float kPhi = 1.6180339887498948482f;
inline constexpr float kInvPhi = 0.6180339887498948482f;

// ============================================================================
// Style 6: Apollonian Orbit (unit-disk Complex Descartes packing + Mobius)
// ============================================================================

struct DiskCircle
{
  float x = 0.f;
  float y = 0.f;
  float r = 1.f;
  float k = -1.f; // signed curvature (-1 for outer enclosing unit circle)
  int depth = 0; // 0 = outer boundary, 1 = primary chambers, 2+ = nested filigree
};

struct KissPoint
{
  float x = 0.f;
  float y = 0.f;
  float weight = 1.f; // larger for kisses between larger chambers
};

struct ApollonianGasket
{
  std::vector<DiskCircle> circles; // circles[0] is outer enclosing circle (0, 0, 1)
  std::vector<KissPoint> kisses;
};

struct Complex2
{
  float re = 0.f;
  float im = 0.f;
};

// Exact Mobius disk automorphism M_a(z) = (z + a) / (1 + conj(a) * z) on a
// point inside or on the unit disk (|a| < 1). Preserves the unit circle and
// every circle tangency. M_0(z) == z identically.
inline Complex2 MobiusPoint(float zx, float zy, float ax, float ay)
{
  if (ax == 0.f && ay == 0.f)
    return {zx, zy};
  const float nr = zx + ax;
  const float ni = zy + ay;
  // 1 + conj(a) * z = 1 + (ax - i ay)(zx + i zy)
  const float dr = 1.f + ax * zx + ay * zy;
  const float di = ax * zy - ay * zx;
  const float denom = dr * dr + di * di;
  if (denom <= 1e-12f)
    return {zx, zy};
  return {(nr * dr + ni * di) / denom, (ni * dr - nr * di) / denom};
}

// Exact image of circle (z0, r) in the unit disk under M_a(z) = (z + a)/(1 + conj(a)*z).
// Algebraic identity:
//   u = 1 + conj(a)*z0, v = a + z0, A = |u|^2 - r^2 |a|^2
//   w0 = (conj(u)*v - r^2*a) / A,  r' = r*(1 - |a|^2) / A.
// Exact identity when a == 0.
inline DiskCircle MobiusCircle(const DiskCircle& c, float ax, float ay)
{
  if (c.depth == 0 || (ax == 0.f && ay == 0.f))
    return c;
  const float a2 = ax * ax + ay * ay;
  if (a2 >= 0.98f)
    return c;
  const float ur = 1.f + ax * c.x + ay * c.y;
  const float ui = ax * c.y - ay * c.x;
  const float vr = ax + c.x;
  const float vi = ay + c.y;
  const float r2 = c.r * c.r;
  const float A = ur * ur + ui * ui - r2 * a2;
  if (A <= 1e-9f)
    return c;
  // conj(u) * v = (ur - i ui)(vr + i vi)
  const float br = (ur * vr + ui * vi) - r2 * ax;
  const float bi = (ur * vi - ui * vr) - r2 * ay;
  DiskCircle out = c;
  out.x = br / A;
  out.y = bi / A;
  out.r = c.r * (1.f - a2) / A;
  out.k = out.r > 1e-6f ? (1.f / out.r) : c.k;
  return out;
}

// Hyperbolic Mobius drift parameter for Apollonian Orbit.
// Strictly (0, 0) whenever m.IsRest() or m.Wake() <= 0, for ANY m.clock value,
// so the fractal returns to the exact same rest pose it started from.
inline Complex2 ApollonianDrift(const ArtMotion& m)
{
  const float wake = m.Wake();
  if (m.IsRest() || wake <= 0.f)
    return {0.f, 0.f};
  const float t = static_cast<float>(m.clock);
  const float mag = std::min(0.185f, wake * (0.045f + 0.105f * m.energy + 0.035f * m.pick));
  const float px = std::cos(t * 0.78f + 0.35f * std::sin(t * 0.33f));
  const float py = std::sin(t * 0.64f - 0.28f * std::cos(t * 0.45f));
  const float norm = std::sqrt(px * px + py * py);
  if (norm <= 1e-6f)
    return {0.f, 0.f};
  return {mag * (px / norm), mag * (py / norm)};
}

// Generates the deterministic asymmetric Apollonian gasket inside the unit disk.
// minRadius controls detail (e.g. 0.022f for hero, 0.055f for swatch, 0.14f for mini).
inline ApollonianGasket BuildApollonianGasket(float minRadius, int maxCircles = 96)
{
  ApollonianGasket out;
  out.circles.reserve(static_cast<size_t>(maxCircles));

  // Outer enclosing unit circle (curvature -1).
  const DiskCircle c0{0.f, 0.f, 1.f, -1.f, 0};
  out.circles.push_back(c0);

  // Asymmetric initial triple internally tangent to C0 and mutually tangent:
  //   r1 = 0.52, r2 = 0.40 => cos(dAlpha) = 1 - 2*r1*r2 / ((1-r1)*(1-r2)).
  // Tilted at -22 deg for an architectural Art Deco astrolabe composition.
  const double r1 = 0.52;
  const double r2 = 0.40;
  const double d1 = 1.0 - r1;
  const double d2 = 1.0 - r2;
  const double cosDelta = std::clamp(1.0 - (2.0 * r1 * r2) / (d1 * d2), -1.0, 1.0);
  const double delta = std::acos(cosDelta);
  const double a1 = -0.38; // ~ -21.8 deg (upper-right grand primary chamber)
  const double a2 = a1 + delta; // lower-left secondary brass chamber

  using Cplx = std::complex<double>;
  const Cplx z0(0.0, 0.0);
  const Cplx z1(d1 * std::cos(a1), d1 * std::sin(a1));
  const Cplx z2(d2 * std::cos(a2), d2 * std::sin(a2));
  const double k0 = -1.0;
  const double k1 = 1.0 / r1;
  const double k2 = 1.0 / r2;

  // Complex Descartes theorem for the two Soddy circles tangent to (C0, C1, C2):
  //   k3 = k0 + k1 + k2 +/- 2*sqrt(k0*k1 + k1*k2 + k2*k0)
  //   k3*z3 = k0*z0 + k1*z1 + k2*z2 +/- 2*sqrt(k0*z0*k1*z1 + k1*z1*k2*z2 + k2*z2*k0*z0)
  const double kDisc = std::max(0.0, k0 * k1 + k1 * k2 + k2 * k0);
  const double k3Minus = k0 + k1 + k2 - 2.0 * std::sqrt(kDisc); // larger 3rd chamber (~0.458)
  const double k3Plus = k0 + k1 + k2 + 2.0 * std::sqrt(kDisc); // jewel 4th chamber (~0.214)

  const Cplx kzSum = k1 * z1 + k2 * z2; // k0*z0 == 0
  const Cplx kzRad = 2.0 * std::sqrt((k1 * z1) * (k2 * z2));

  auto pickCenter = [&](double k3) -> Cplx {
    const Cplx candA = (kzSum + kzRad) / k3;
    const Cplx candB = (kzSum - kzRad) / k3;
    const double r3 = 1.0 / k3;
    auto err = [&](const Cplx& z) {
      return std::abs(std::abs(z) + r3 - 1.0) + std::abs(std::abs(z - z1) - (r1 + r3))
             + std::abs(std::abs(z - z2) - (r2 + r3));
    };
    return err(candA) <= err(candB) ? candA : candB;
  };

  const Cplx z3Minus = pickCenter(k3Minus);
  const Cplx z3Plus = pickCenter(k3Plus);

  const DiskCircle c1{
    static_cast<float>(z1.real()), static_cast<float>(z1.imag()), static_cast<float>(r1), static_cast<float>(k1), 1};
  const DiskCircle c2{
    static_cast<float>(z2.real()), static_cast<float>(z2.imag()), static_cast<float>(r2), static_cast<float>(k2), 1};
  const DiskCircle c3{static_cast<float>(z3Minus.real()), static_cast<float>(z3Minus.imag()),
                      static_cast<float>(1.0 / k3Minus), static_cast<float>(k3Minus), 1};
  const DiskCircle c4{static_cast<float>(z3Plus.real()), static_cast<float>(z3Plus.imag()),
                      static_cast<float>(1.0 / k3Plus), static_cast<float>(k3Plus), 2};

  out.circles.push_back(c1);
  out.circles.push_back(c2);
  out.circles.push_back(c3);
  if (c4.r >= minRadius && static_cast<int>(out.circles.size()) < maxCircles)
    out.circles.push_back(c4);

  struct Quad
  {
    int a, b, c, oldIdx;
    int depth;
  };
  std::vector<Quad> queue;
  queue.reserve(256);

  // Seed all 4 curvilinear gaps around the initial quadruple (0, 1, 2, 3), plus
  // the 3 sub-gaps around c4 (index 4).
  if (out.circles.size() >= 5)
  {
    queue.push_back({0, 1, 3, 2, 2});
    queue.push_back({0, 2, 3, 1, 2});
    queue.push_back({1, 2, 3, 0, 2});
    queue.push_back({0, 1, 4, 2, 3});
    queue.push_back({0, 2, 4, 1, 3});
    queue.push_back({1, 2, 4, 0, 3});
  }

  auto exists = [&](float x, float y, float r) {
    for (const auto& e : out.circles)
    {
      const float dx = e.x - x;
      const float dy = e.y - y;
      if (dx * dx + dy * dy < 1e-6f && std::abs(e.r - r) < 1e-3f)
        return true;
    }
    return false;
  };

  // Breadth-first expansion prioritizes larger, higher-impact chambers first.
  size_t head = 0;
  while (head < queue.size() && static_cast<int>(out.circles.size()) < maxCircles)
  {
    const Quad q = queue[head++];
    if (q.depth > 6)
      continue;
    const DiskCircle& ca = out.circles[static_cast<size_t>(q.a)];
    const DiskCircle& cb = out.circles[static_cast<size_t>(q.b)];
    const DiskCircle& cc = out.circles[static_cast<size_t>(q.c)];
    const DiskCircle& co = out.circles[static_cast<size_t>(q.oldIdx)];

    const double ka = ca.k, kb = cb.k, kc = cc.k, ko = co.k;
    const double kn = 2.0 * (ka + kb + kc) - ko;
    if (kn <= 0.0 || !std::isfinite(kn))
      continue;
    const double rn = 1.0 / kn;
    if (rn < static_cast<double>(minRadius))
      continue;

    const double kzx = 2.0 * (ka * ca.x + kb * cb.x + kc * cc.x) - ko * co.x;
    const double kzy = 2.0 * (ka * ca.y + kb * cb.y + kc * cc.y) - ko * co.y;
    const float nx = static_cast<float>(kzx / kn);
    const float ny = static_cast<float>(kzy / kn);
    const float nr = static_cast<float>(rn);

    // Must lie strictly inside the unit disk and not duplicate an existing chamber.
    if (std::hypot(nx, ny) + nr > 1.005f)
      continue;
    if (exists(nx, ny, nr))
      continue;

    const int newIdx = static_cast<int>(out.circles.size());
    out.circles.push_back({nx, ny, nr, static_cast<float>(kn), q.depth});
    if (static_cast<int>(out.circles.size()) >= maxCircles)
      break;

    queue.push_back({q.a, q.b, newIdx, q.c, q.depth + 1});
    queue.push_back({q.a, q.c, newIdx, q.b, q.depth + 1});
    queue.push_back({q.b, q.c, newIdx, q.a, q.depth + 1});
  }

  // Collect exact tangent kiss points between mutually tangent circles (for pick sparks).
  auto addKiss = [&](float x, float y, float w) {
    for (const auto& p : out.kisses)
    {
      const float dx = p.x - x;
      const float dy = p.y - y;
      if (dx * dx + dy * dy < 0.0016f) // deduplicate within ~0.04 unit radius
        return;
    }
    out.kisses.push_back({x, y, w});
  };

  const size_t n = out.circles.size();
  for (size_t i = 1; i < n; ++i)
  {
    const DiskCircle& a = out.circles[i];
    // Kiss with outer enclosing unit circle C0: |z_a| + r_a == 1
    const float dist0 = std::hypot(a.x, a.y);
    if (dist0 > 1e-4f && std::abs((dist0 + a.r) - 1.f) < 0.012f && a.r >= 0.045f)
      addKiss(a.x / dist0, a.y / dist0, std::min(1.f, a.r * 1.9f));

    for (size_t j = i + 1; j < n; ++j)
    {
      const DiskCircle& b = out.circles[j];
      const float d = std::hypot(a.x - b.x, a.y - b.y);
      const float rSum = a.r + b.r;
      if (std::abs(d - rSum) < 0.012f && std::min(a.r, b.r) >= 0.032f)
      {
        const float t = a.r / rSum;
        addKiss(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, std::min(1.f, std::sqrt(a.r * b.r) * 2.2f));
      }
    }
  }

  return out;
}

// ============================================================================
// Style 7: Penrose Prism (10-fold P3 Robinson-triangle deflation)
// ============================================================================

struct PenroseRhombus
{
  bool thick = false; // true = 72/108 thick rhombus, false = 36/144 thin rhombus
  std::array<float, 4> vx{}; // 4 vertices in unit-disk coords: A, B, A', C
  std::array<float, 4> vy{};
  float cx = 0.f;
  float cy = 0.f;
  float radius = 0.f; // distance from origin (0..1)
  float angle = 0.f; // orientation angle of long diagonal (radians)
  // Ammann-bar chord across this rhombus (unit-disk coords).
  float amX1 = 0.f, amY1 = 0.f, amX2 = 0.f, amY2 = 0.f;
};

struct PenroseTiling
{
  std::vector<PenroseRhombus> rhombuses;
};

// Deflates a 10-fold wheel of acute Robinson triangles `generations` times and
// pairs shared bases into complete P3 thick & thin rhombuses.
inline PenroseTiling BuildPenroseP3Tiling(int generations)
{
  struct RobTri
  {
    int type = 0; // 0 = Acute (half-Thin, 36-72-72), 1 = Obtuse (half-Thick, 108-36-36)
    float ax = 0.f, ay = 0.f;
    float bx = 0.f, by = 0.f;
    float cx = 0.f, cy = 0.f;
  };

  std::vector<RobTri> tris;
  tris.reserve(10);
  for (int i = 0; i < 10; ++i)
  {
    const float a0 = (static_cast<float>(i) * kTau / 10.f) - kPi * 0.5f;
    const float a1 = (static_cast<float>(i + 1) * kTau / 10.f) - kPi * 0.5f;
    const float x0 = std::cos(a0), y0 = std::sin(a0);
    const float x1 = std::cos(a1), y1 = std::sin(a1);
    if (i % 2 == 0)
      tris.push_back({0, 0.f, 0.f, x0, y0, x1, y1});
    else
      tris.push_back({0, 0.f, 0.f, x1, y1, x0, y0});
  }

  for (int gen = 0; gen < generations; ++gen)
  {
    std::vector<RobTri> next;
    next.reserve(tris.size() * 3);
    for (const auto& t : tris)
    {
      if (t.type == 0)
      {
        // Acute (A, B, C): P = A + (B - A) / phi
        const float px = t.ax + (t.bx - t.ax) * kInvPhi;
        const float py = t.ay + (t.by - t.ay) * kInvPhi;
        next.push_back({0, t.cx, t.cy, px, py, t.bx, t.by});
        next.push_back({1, px, py, t.cx, t.cy, t.ax, t.ay});
      }
      else
      {
        // Obtuse (A, B, C): Q = B + (A - B) / phi, R = B + (C - B) / phi
        const float qx = t.bx + (t.ax - t.bx) * kInvPhi;
        const float qy = t.by + (t.ay - t.by) * kInvPhi;
        const float rx = t.bx + (t.cx - t.bx) * kInvPhi;
        const float ry = t.by + (t.cy - t.by) * kInvPhi;
        next.push_back({1, rx, ry, t.cx, t.cy, t.ax, t.ay});
        next.push_back({1, qx, qy, rx, ry, t.bx, t.by});
        next.push_back({0, rx, ry, qx, qy, t.ax, t.ay});
      }
    }
    tris = std::move(next);
  }

  // Pair triangles sharing the same base BC (same type + same base midpoint)
  // into complete P3 rhombuses (A, B, A', C). Unpaired rim triangles stay out
  // so the silhouette forms a crisp 10-fold crystalline star.
  PenroseTiling out;
  out.rhombuses.reserve(tris.size() / 2);
  std::vector<uint8_t> used(tris.size(), 0);
  for (size_t i = 0; i < tris.size(); ++i)
  {
    if (used[i])
      continue;
    const auto& t1 = tris[i];
    const float m1x = 0.5f * (t1.bx + t1.cx);
    const float m1y = 0.5f * (t1.by + t1.cy);

    size_t match = tris.size();
    for (size_t j = i + 1; j < tris.size(); ++j)
    {
      if (used[j] || tris[j].type != t1.type)
        continue;
      const float m2x = 0.5f * (tris[j].bx + tris[j].cx);
      const float m2y = 0.5f * (tris[j].by + tris[j].cy);
      const float dx = m1x - m2x;
      const float dy = m1y - m2y;
      if (dx * dx + dy * dy < 1e-6f)
      {
        match = j;
        break;
      }
    }
    if (match == tris.size())
      continue;

    used[i] = 1;
    used[match] = 1;
    const auto& t2 = tris[match];

    PenroseRhombus r;
    r.thick = (t1.type == 1);
    r.vx = {t1.ax, t1.bx, t2.ax, t1.cx};
    r.vy = {t1.ay, t1.by, t2.ay, t1.cy};
    r.cx = 0.25f * (r.vx[0] + r.vx[1] + r.vx[2] + r.vx[3]);
    r.cy = 0.25f * (r.vy[0] + r.vy[1] + r.vy[2] + r.vy[3]);
    r.radius = std::hypot(r.cx, r.cy);
    // Long diagonal: A-A' for thin (36 deg apexes), B-C for thick (72 deg corners).
    if (r.thick)
      r.angle = std::atan2(r.vy[3] - r.vy[1], r.vx[3] - r.vx[1]);
    else
      r.angle = std::atan2(r.vy[2] - r.vy[0], r.vx[2] - r.vx[0]);

    // Ammann-bar decoration chord linking two opposite golden-ratio edge points.
    const float u = r.thick ? kInvPhi : (1.f - kInvPhi);
    r.amX1 = r.vx[0] + (r.vx[1] - r.vx[0]) * u;
    r.amY1 = r.vy[0] + (r.vy[1] - r.vy[0]) * u;
    r.amX2 = r.vx[2] + (r.vx[3] - r.vx[2]) * u;
    r.amY2 = r.vy[2] + (r.vy[3] - r.vy[2]) * u;

    out.rhombuses.push_back(r);
  }

  return out;
}

// Selective specular glint weight in [0, 1] for a Penrose facet under a rotating
// directional sheen. Returns 0 at rest so silence draws the exact static crystal.
// High exponent (5) keeps ~75% of facets dark even at energy == 1.0.
inline float PenroseFacetShimmer(const PenroseRhombus& rh, const ArtMotion& m)
{
  const float wake = m.Wake();
  if (m.IsRest() || wake <= 0.f)
    return 0.f;
  const float t = static_cast<float>(m.clock);
  const float lightAngle = t * 0.85f + rh.radius * 1.4f;
  const float c = std::max(0.f, std::cos(2.f * (rh.angle - lightAngle)));
  const float c2 = c * c;
  const float spec = c2 * c2 * c; // cos^5: sharp crystalline glint, never washes out
  return spec * wake * (0.28f + 0.72f * m.energy);
}
} // namespace volumart::maple
