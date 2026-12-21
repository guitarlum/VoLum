#pragma once

// Custom fractal face: Volute (branching counterwound logarithmic spirals in
// four-quadrant symmetry around a central brass/gold four-point star).
// Silence returns to the exact rest still; sustain breathes and turns the four
// volute quadrants while unfolding their nested sub-curls, and picks elongate
// and flash the central star.

#include "VoLumArtCustomCanvas.h"

#include <array>

namespace volumart::art
{
namespace volute_detail
{
using namespace customfractal;

// Logarithmic spiral k = -0.298 + i: pos(t) = 100 * (1 - exp(-0.298*t) * e^{it}).
inline Vec2 SpiralPos(float t)
{
  const float e = std::exp(-0.298f * t);
  return {100.f * (1.f - e * std::cos(t)), -100.f * e * std::sin(t)};
}

inline Vec2 SpiralTangent(float t)
{
  // -k / |k| * e^{it} where k = (-0.298, 1), |k| = sqrt(1 + 0.298^2) ~= 1.043458.
  constexpr float invAbsK = 1.f / 1.043457713565816f;
  const Vec2 nk{0.298f * invAbsK, -1.f * invAbsK};
  return CMul(nk, {std::cos(t), std::sin(t)});
}

struct ScrollGeo
{
  std::vector<Vec2> curve;
  std::vector<Vec2> edge;
  std::vector<Vec2> mid;
  std::vector<Vec2> ribbon; // curve + reversed edge
};

inline const ScrollGeo& UnitScroll(int depth)
{
  static const std::array<ScrollGeo, 4> kGeos = [] {
    std::array<ScrollGeo, 4> arr;
    constexpr int kSteps[4] = {10, 18, 32, 54};
    for (int d = 0; d < 4; ++d)
    {
      const int n = kSteps[d];
      auto& g = arr[static_cast<size_t>(d)];
      g.curve.reserve(static_cast<size_t>(n + 1));
      for (int i = 0; i <= n; ++i)
      {
        const float t = 9.55f * static_cast<float>(i) / static_cast<float>(n);
        g.curve.push_back(SpiralPos(t));
      }
      if (d >= 2)
      {
        g.edge.reserve(static_cast<size_t>(n + 1));
        g.mid.reserve(static_cast<size_t>(n + 1));
        for (int i = 0; i <= n; ++i)
        {
          const float t = 9.55f * static_cast<float>(i) / static_cast<float>(n);
          const Vec2 p = g.curve[static_cast<size_t>(i)];
          const Vec2 tan = SpiralTangent(t);
          const Vec2 nrm{-tan.y, tan.x}; // tan * i
          const Vec2 e = p + nrm * (std::exp(-0.275f * t) * (7.f + 5.f * std::sin(t * 0.85f)));
          g.edge.push_back(e);
          g.mid.push_back((p + e) * 0.5f);
        }
        g.ribbon.reserve(static_cast<size_t>(2 * (n + 1)));
        for (int i = 0; i <= n; ++i)
          g.ribbon.push_back(g.curve[static_cast<size_t>(i)]);
        for (int i = n; i >= 0; --i)
          g.ribbon.push_back(g.edge[static_cast<size_t>(i)]);
      }
    }
    return arr;
  }();
  return kGeos[static_cast<size_t>(std::clamp(depth, 0, 3))];
}

// 2D affine transform in design space (x, y).
struct Xform2
{
  float a = 1.f, b = 0.f, c = 0.f, d = 1.f;
  float tx = 0.f, ty = 0.f;
  float mag = 1.f;

  Vec2 Map(Vec2 p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }

  Xform2 Child(Vec2 p, float sc, float rot, float mirrorY) const
  {
    const float cs = std::cos(rot);
    const float sn = std::sin(rot);
    const float ca = sc * cs;
    const float cb = sc * sn;
    const float cc = -sc * mirrorY * sn;
    const float cd = sc * mirrorY * cs;
    Xform2 r;
    r.a = a * ca + c * cb;
    r.b = b * ca + d * cb;
    r.c = a * cc + c * cd;
    r.d = b * cc + d * cd;
    r.tx = a * p.x + c * p.y + tx;
    r.ty = b * p.x + d * p.y + ty;
    r.mag = mag * sc;
    return r;
  }
};

struct BatchedVolute
{
  std::vector<Vec2> tmp;
  std::vector<std::pair<Vec2, float>> goldDots;
  std::vector<std::pair<Vec2, float>> creamDots;
  std::vector<std::pair<Vec2, float>> tipHalos;
  std::vector<std::pair<Vec2, float>> tipRings;

  void Reserve()
  {
    tmp.reserve(128);
    goldDots.reserve(512);
    creamDots.reserve(1024);
    tipHalos.reserve(512);
    tipRings.reserve(512);
  }

  void Clear()
  {
    tmp.clear();
    goldDots.clear();
    creamDots.clear();
    tipHalos.clear();
    tipRings.clear();
  }
};

inline void DrawScrollRec(const Canvas& cv, const Xform2& xf, int depth, int minDepth, float phase, BatchedVolute& b)
{
  const ScrollGeo& geo = UnitScroll(depth);
  const IColor& col = (depth % 2 == 0) ? kGold : kTeal;
  static constexpr float kLineW[4] = {8.f, 3.9f, 1.85f, 1.6f};
  static constexpr float kChildT[7] = {1.14f, 2.14f, 3.14f, 4.14f, 5.14f, 6.14f, 7.14f};
  static constexpr float kPhaseDecay[4] = {1.f, 0.86f, 0.7396f, 0.636056f};

  if (depth >= 2)
  {
    b.tmp.resize(geo.ribbon.size());
    for (size_t i = 0; i < geo.ribbon.size(); ++i)
      b.tmp[i] = xf.Map(geo.ribbon[i]);
    cv.GradFill(
      b.tmp.data(), static_cast<int>(b.tmp.size()), xf.Map({0.f, -58.f}), xf.Map({0.f, 42.f}), col, kDeep, col, 0.55f);

    b.tmp.resize(geo.edge.size());
    for (size_t i = 0; i < geo.edge.size(); ++i)
      b.tmp[i] = xf.Map(geo.edge[i]);
    cv.Stroke(b.tmp.data(), static_cast<int>(b.tmp.size()), col, 1.0f * xf.mag, 0.80f);

    if (!cv.thumb)
    {
      b.tmp.resize(geo.mid.size());
      for (size_t i = 0; i < geo.mid.size(); ++i)
        b.tmp[i] = xf.Map(geo.mid[i]);
      cv.Stroke(b.tmp.data(), static_cast<int>(b.tmp.size()), kGold, 0.66f * xf.mag, 0.72f);
    }
  }

  b.tmp.resize(geo.curve.size());
  for (size_t i = 0; i < geo.curve.size(); ++i)
    b.tmp[i] = xf.Map(geo.curve[i]);
  cv.Stroke(b.tmp.data(), static_cast<int>(b.tmp.size()), col, kLineW[depth] * xf.mag, 0.94f);

  if (depth > minDepth)
  {
    const float childPhase = phase * kPhaseDecay[depth];
    const int childCount = (depth == 1 && cv.swatch) ? 5 : 7;
    for (int i = 0; i < childCount; ++i)
    {
      const float t = kChildT[i];
      const float rad = std::exp(-0.298f * t);
      const Vec2 anchor = SpiralPos(t);
      const Xform2 cxf = xf.Child(anchor, 0.454f * rad, t - 2.56f + childPhase, -1.f);
      DrawScrollRec(cv, cxf, depth - 1, minDepth, phase, b);
      b.goldDots.push_back({xf.Map(anchor), rad * (depth == 3 ? 2.3f : 5.f) * xf.mag});
      if (depth > 1 && !cv.thumb && !cv.swatch)
      {
        for (int j = 1; j <= 5; ++j)
        {
          const float a = t + 0.13f * static_cast<float>(j);
          const Vec2 pa = SpiralPos(a);
          const Vec2 tan = SpiralTangent(a);
          const Vec2 nrm{-tan.y, tan.x};
          const Vec2 dp = pa - nrm * (rad * 5.f);
          b.creamDots.push_back(
            {xf.Map(dp), (0.5f + static_cast<float>(j) * 0.11f) * rad * static_cast<float>(4 - depth) * xf.mag});
        }
      }
    }
  }

  const Vec2 tip = xf.Map(geo.curve.back());
  static constexpr float kTipHaze[4] = {0.f, 23.f, 15.f, 10.f};
  static constexpr float kTipRing[4] = {0.f, 13.f, 7.f, 4.7f};
  static constexpr float kTipCore[4] = {8.f, 5.f, 3.f, 2.5f};
  if (depth > 0)
  {
    if (!cv.thumb && kTipHaze[depth] * xf.mag > 2.f)
      b.tipHalos.push_back({tip, kTipHaze[depth] * xf.mag});
    if (kTipRing[depth] * xf.mag > 1.2f)
      b.tipRings.push_back({tip, kTipRing[depth] * xf.mag});
  }
  b.creamDots.push_back({tip, kTipCore[depth] * xf.mag});
}

inline void DrawVoluteBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 868.f, 416.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 0.f}, 380.f, IColor(255, 28, 74, 78), 0.44f);
    cv.Haze({0.f, 0.f}, 205.f, IColor(255, 19, 20, 27), 0.72f);
    cv.DustField(710u, 140, 406.f, 185.f);
    for (int sx : {-1, 1})
    {
      cv.Line({static_cast<float>(sx) * 331.f, 0.f}, {static_cast<float>(sx) * 396.f, 0.f}, kBrass, 1.1f, 0.59f);
      cv.Star4({static_cast<float>(sx) * 384.f, 0.f}, 6.8f, kGold);
    }
  }
}

inline void DrawVoluteForeground(const Canvas& cv, const FractalDrive& d, bool live, BatchedVolute& batch)
{
  const float phase = 0.13f + 0.36f * d.tail - 0.14f * d.after;
  const float sc = 1.64f + 0.085f * d.level;
  const float rot = 0.46f + d.tail * 0.13f - d.pick * 0.029f;
  const int minDepth = cv.thumb ? 2 : 1;

  batch.Clear();
  for (int sx : {-1, 1})
  {
    for (int sy : {-1, 1})
    {
      Xform2 root;
      root.a = static_cast<float>(sx);
      root.d = static_cast<float>(sy);
      const Xform2 q = root.Child({13.f, 0.f}, sc, rot, 1.f);
      DrawScrollRec(cv, q, 3, minDepth, phase, batch);
    }
  }

  for (const auto& h : batch.tipHalos)
    cv.Haze(h.first, h.second, kGold, 0.52f + 0.25f * d.level);
  for (const auto& r : batch.tipRings)
    cv.Dot(r.first, r.second, kGold, 0.63f, 1.0f);
  for (const auto& gd : batch.goldDots)
    cv.Dot(gd.first, gd.second, kGold, 1.f);
  for (const auto& cd : batch.creamDots)
    cv.Dot(cd.first, cd.second, kCream, 0.85f);

  // Central four-point brass/gold compass star.
  for (int i = 0; i < 4; ++i)
  {
    const Vec2 u = Polar(1.f, static_cast<float>(i) * (kPi * 0.5f));
    const Vec2 p1 = CMul(u, {8.f, 6.f});
    const Vec2 p2 = CMul(u, {43.f + 19.f * d.pick, 0.f});
    const Vec2 p3 = CMul(u, {8.f, -6.f});
    const Vec2 poly[4] = {{0.f, 0.f}, p1, p2, p3};
    cv.Fill(poly, 4, kBrass, 0.77f);
    const Vec2 rim[3] = {p1, p2, p3};
    cv.Stroke(rim, 3, kGold, 1.24f, 1.f);
  }
  cv.Haze({0.f, 0.f}, 57.f, kGold, 0.32f + d.pick * 0.60f, 1.f, live && d.pick > 0.05f);
  cv.Star4({0.f, 0.f}, 15.f + 7.f * d.level, kCream, 1.f, 0.f, live && d.pick > 0.05f);
}
} // namespace volute_detail

inline void DrawCustomVolute(IGraphics& g, const IRECT& rect)
{
  volute_detail::DrawVoluteBackdrop(g, rect);
  const customfractal::Canvas cv(g, rect, 868.f, 416.f);
  volute_detail::BatchedVolute batch;
  batch.Reserve();
  volute_detail::DrawVoluteForeground(cv, customfractal::FractalDrive{}, false, batch);
}

class CustomVoluteAnimator final : public ArtAnimator
{
public:
  CustomVoluteAnimator() { mBatch.Reserve(); }

  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomVolute(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { volute_detail::DrawVoluteBackdrop(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.DrawLit(g, r, m.bloom);
      return;
    }
    const customfractal::FractalDrive d = customfractal::DriveFromMotion(m);
    mBackdrop.DrawLit(g, r, m.bloom * 0.65f);
    const customfractal::Canvas cv(g, r, 868.f, 416.f);
    volute_detail::DrawVoluteForeground(cv, d, true, mBatch);
    if (d.bloom > 0.04f || d.pick > 0.05f)
      cv.Haze({0.f, 0.f}, 96.f + 40.f * d.pick, customfractal::kGold, 0.22f * d.level + 0.35f * d.pick, 1.f, true);
  }

  void DropLayers() override
  {
    mFull.Reset();
    mBackdrop.Reset();
  }

private:
  ArtLayer mFull;
  ArtLayer mBackdrop;
  volute_detail::BatchedVolute mBatch;
};

inline std::unique_ptr<ArtAnimator> MakeCustomVoluteAnimator()
{
  return std::make_unique<CustomVoluteAnimator>();
}
} // namespace volumart::art
