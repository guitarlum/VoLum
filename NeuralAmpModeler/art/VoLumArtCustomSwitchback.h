#pragma once

// Custom fractal face: Switchback (isometric order-4 Hilbert space-filling
// rail in embossed brass-gold and teal, framed by nested isometric diamonds
// and glowing end terminals). Silence returns to the exact rest still; sustain
// ripples the 3D rail vertically while traveling ice flares and pick pulses
// race along the conductor.

#include "VoLumArtCustomCanvas.h"

#include <array>

namespace volumart::art
{
namespace switchback_detail
{
using namespace customfractal;

inline const std::vector<Vec2>& HilbertCurve(int order)
{
  auto build = [](int ord) {
    std::vector<Vec2> pts = {{0.f, 0.f}};
    for (int n = 0; n < ord; ++n)
    {
      const float side = static_cast<float>(1 << n);
      std::vector<Vec2> next;
      next.reserve(pts.size() * 4);
      for (const auto& p : pts)
        next.push_back({p.y, p.x});
      for (const auto& p : pts)
        next.push_back({p.x, p.y + side});
      for (const auto& p : pts)
        next.push_back({p.x + side, p.y + side});
      for (const auto& p : pts)
        next.push_back({2.f * side - 1.f - p.y, side - 1.f - p.x});
      pts = std::move(next);
    }
    const float half = (static_cast<float>(1 << ord) - 1.f) * 0.5f;
    for (auto& p : pts)
    {
      p.x -= half;
      p.y -= half;
    }
    return pts;
  };
  static const std::vector<Vec2> kOrder4 = build(4);
  static const std::vector<Vec2> kOrder2 = build(2);
  return (order <= 2) ? kOrder2 : kOrder4;
}

inline Vec2 ProjectIso(float x, float y, float z = 0.f, float mul = 1.f)
{
  return {10.26f * mul * (x - y), 4.94f * mul * (x + y) - z};
}

inline void DrawSwitchbackBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 1.f}, 180.f, IColor(255, 17, 107, 124), 0.19f, 0.78f);
    cv.DustField(292u, 140, 197.f, 95.f);
    // Isometric diamond frames under the Hilbert board.
    const IColor frameCols[3] = {kBrass, kTeal, kBrass};
    static constexpr float kFrameW[3] = {0.90f, 0.35f, 0.29f};
    for (int j = 0; j < 3; ++j)
    {
      const float r = 8.12f + 0.33f * static_cast<float>(j);
      const Vec2 diamond[4] = {
        ProjectIso(-r, -r, -6.f), ProjectIso(r, -r, -6.f), ProjectIso(r, r, -6.f), ProjectIso(-r, r, -6.f)};
      cv.Stroke(diamond, 4, frameCols[j], kFrameW[j], 0.68f - 0.13f * static_cast<float>(j), true);
    }
    // Side bus lines and diamond pins.
    for (int sign : {-1, 1})
    {
      for (int k = -3; k <= 3; ++k)
      {
        const float x = static_cast<float>(sign) * (198.f - static_cast<float>(std::abs(k)) * 5.f);
        const float y = static_cast<float>(k) * 5.f;
        const float x0 = static_cast<float>(sign) * (171.f - static_cast<float>(std::abs(k)) * 10.f);
        cv.Line({x0, y}, {x, y}, k == 0 ? kGold : kTeal, k == 0 ? 0.66f : 0.35f, 0.80f);
        cv.Lozenge(x, y, 1.65f, 1.05f, kGold);
      }
    }
  }
}

inline void StrokeRoundedRail(const Canvas& cv, const std::vector<Vec2>& pts, float yOffset, const IColor& col,
                              float width, float alpha = 1.f)
{
  const int n = static_cast<int>(pts.size());
  if (n < 2)
    return;
  IGraphics& g = cv.g;
  g.PathClear();
  float ax = pts[0].x;
  float ay = pts[0].y;
  g.PathMoveTo(cv.X(ax), cv.Y(ay + yOffset));
  for (int i = 1; i < n - 1; ++i)
  {
    const float x = pts[static_cast<size_t>(i)].x;
    const float y = pts[static_cast<size_t>(i)].y;
    const float u = pts[static_cast<size_t>(i + 1)].x;
    const float v = pts[static_cast<size_t>(i + 1)].y;
    g.PathLineTo(cv.X(x * 0.72f + ax * 0.28f), cv.Y(y * 0.72f + ay * 0.28f + yOffset));
    g.PathQuadraticBezierTo(
      cv.X(x), cv.Y(y + yOffset), cv.X(x * 0.72f + u * 0.28f), cv.Y(y * 0.72f + v * 0.28f + yOffset));
    ax = x;
    ay = y;
  }
  g.PathLineTo(cv.X(pts.back().x), cv.Y(pts.back().y + yOffset));
  g.PathStroke(cv.Col(col, alpha), cv.StrokeW(width), RoundStroke());
}

inline void DrawSwitchbackForeground(IGraphics& g, const IRECT& rect, const FractalDrive& d, const ArtMotion& m,
                                     bool live)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  const float L = d.level;
  const float phase = d.clock * 0.55f;

  // Use order-2 Hilbert (16 pts) on 22px square thumbs so the iconic meander reads bold;
  // full order-4 (256 pts) on swatches, hero, and PLAY.
  const bool useSmall = cv.thumb;
  const auto& curve = HilbertCurve(useSmall ? 2 : 4);
  const float coordMul = useSmall ? 4.2f : 1.f;
  const int n = static_cast<int>(curve.size());
  const float invLast = 1.f / static_cast<float>(std::max(1, n - 1));

  std::vector<Vec2> pts;
  pts.reserve(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i)
  {
    const float t = static_cast<float>(i) * invLast;
    const float pulse = d.At(m, (10.f * std::abs(t * 2.f - 1.f)) / 30.f);
    const float z = 1.8f + L * (3.8f + 2.5f * std::sin(t * 8.f * kPi - phase * 4.f)) + 2.3f * pulse;
    pts.push_back(ProjectIso(curve[static_cast<size_t>(i)].x, curve[static_cast<size_t>(i)].y, z, coordMul));
  }

  // Embossed 3D layered rail strokes.
  struct RailPass
  {
    float offset;
    float w;
    IColor col;
  };
  static const RailPass kPasses[9] = {{5.0f, 5.9f, kInkDeep},
                                      {4.5f, 4.95f, kBlue},
                                      {3.0f, 5.1f, IColor(255, 27, 60, 72)},
                                      {1.62f, 5.3f, IColor(255, 45, 119, 124)},
                                      {0.64f, 5.15f, kTeal},
                                      {0.0f, 4.91f, kInkDeep},
                                      {0.0f, 3.68f, IColor(255, 95, 62, 34)},
                                      {-0.67f, 2.96f, kBrass},
                                      {-1.08f, 1.44f, kGold}};
  if (useSmall)
  {
    StrokeRoundedRail(cv, pts, 3.0f, kTeal, 12.f);
    StrokeRoundedRail(cv, pts, 0.f, kBrass, 7.5f);
    StrokeRoundedRail(cv, pts, -1.5f, kGold, 4.0f);
  }
  else
  {
    for (const auto& pass : kPasses)
      StrokeRoundedRail(cv, pts, pass.offset, pass.col, pass.w);
    StrokeRoundedRail(cv, pts, -1.22f, kPearl, 0.58f, 0.78f + 0.21f * L);
  }

  // Travelling highlight sparkles & node studs along the curve.
  if (!useSmall)
  {
    for (int i = 0; i < n; ++i)
    {
      const Vec2 p = pts[static_cast<size_t>(i)];
      if (live)
      {
        const float q = static_cast<float>(i) * invLast;
        const float pulse = d.At(m, (12.f * std::abs(q * 2.f - 1.f)) / 30.f);
        const float cs = std::max(0.f, std::cos(kTau * (4.f * q - phase)));
        const float cs2 = cs * cs;
        const float cs4 = cs2 * cs2;
        const float shine = (cs4 * cs4 * cs2) * L;
        if (shine + pulse > 0.05f)
        {
          cv.Haze(p, 10.f, kTeal, 0.28f * pulse + 0.31f * shine, 1.f, true);
          cv.Dot({p.x, p.y - 1.f}, 0.67f + 0.9f * shine + 0.6f * pulse, kWhite, std::min(1.f, 0.9f * pulse + shine));
        }
      }
      if ((i & 15) == 7 || (i & 15) == 8)
        cv.Dot({p.x, p.y - 1.f}, 0.7f, kPearl);
    }
    if (live && (L > 0.02f || d.pick > 0.02f))
    {
      for (int i = 0; i < 8; ++i)
      {
        float q = std::fmod((static_cast<float>(i) + phase * 2.f) / 8.f, 1.f);
        if (q < 0.f)
          q += 1.f;
        const float pos = q * static_cast<float>(n - 1);
        const int a = std::clamp(static_cast<int>(pos), 0, n - 2);
        const float frac = pos - static_cast<float>(a);
        const Vec2 fp =
          pts[static_cast<size_t>(a)] + (pts[static_cast<size_t>(a + 1)] - pts[static_cast<size_t>(a)]) * frac;
        cv.Flare({fp.x, fp.y - 1.f}, 1.93f * L + 0.98f * d.pick, kIce, std::clamp(L + 0.4f * d.pick, 0.f, 1.f), true);
      }
    }
    // Side flares.
    for (int sign : {-1, 1})
      cv.Flare(
        {static_cast<float>(sign) * (171.f + 23.f * L), 0.f}, 0.77f + d.pick, kGold, 1.f, live && d.pick > 0.05f);
  }

  // Start and end terminal lozenges.
  const Vec2 ends[2] = {pts.front(), pts.back()};
  for (const Vec2& e : ends)
  {
    cv.Lozenge(e.x, e.y, 7.7f, 4.4f, kGold);
    cv.Lozenge(e.x, e.y, 6.3f, 3.55f, kInkDeep);
    cv.Lozenge(e.x, e.y, 4.0f, 2.25f, kTeal);
    if (!useSmall)
      cv.Flare(e, 1.22f + 1.28f * d.pick, kIce, 1.f, live && d.pick > 0.05f);
  }
}
} // namespace switchback_detail

inline void DrawCustomSwitchback(IGraphics& g, const IRECT& rect)
{
  switchback_detail::DrawSwitchbackBackdrop(g, rect);
  const ArtMotion rest = RestMotion(0u);
  switchback_detail::DrawSwitchbackForeground(g, rect, customfractal::FractalDrive{}, rest, false);
}

class CustomSwitchbackAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomSwitchback(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { switchback_detail::DrawSwitchbackBackdrop(g, r); });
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
    switchback_detail::DrawSwitchbackForeground(g, r, d, m, true);
  }

  void DropLayers() override
  {
    mFull.Reset();
    mBackdrop.Reset();
  }

private:
  ArtLayer mFull;
  ArtLayer mBackdrop;
};

inline std::unique_ptr<ArtAnimator> MakeCustomSwitchbackAnimator()
{
  return std::make_unique<CustomSwitchbackAnimator>();
}
} // namespace volumart::art
