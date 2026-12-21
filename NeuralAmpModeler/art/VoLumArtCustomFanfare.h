#pragma once

// Custom fractal face: Fanfare (recursive Art Deco scalloped fans in gold and
// teal radiating from a central brass/gold/ice keystone over horizontal step
// bars). Silence returns to the exact rest still; sustain opens and lifts the
// fans while pick attacks ripple outward through each nested fan tier.

#include "VoLumArtCustomCanvas.h"

namespace volumart::art
{
namespace fanfare_detail
{
using namespace customfractal;

inline void DrawFanfareBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 43.f}, 195.f, IColor(255, 147, 80, 46), 0.19f, 0.78f);
    cv.DustField(291u, 140, 197.f, 95.f);
  }
}

inline void DrawFanRec(const Canvas& cv, float x, float y, float t, float r, float half, int k, int maxK,
                       const FractalDrive& d, const ArtMotion& m, bool live)
{
  const float L = d.level;
  const float a = d.At(m, static_cast<float>(2 * k) / 30.f);
  static constexpr int kPleats[4] = {10, 6, 4, 3};
  const int n = kPleats[k];
  const bool main = (k % 2) == 0;
  const IColor& bright = main ? kGold : kTeal;
  const IColor& hot = main ? kPearl : kIce;
  const IColor& baseCol = main ? kBrass : kBlue;
  const IColor blend = Mix(bright, hot, std::min(1.f, 0.2f * L + 0.85f * a));

  auto point = [&](
                 float u, float f = 1.f) -> Vec2 { return {x + std::sin(t + u) * r * f, y - std::cos(t + u) * r * f}; };

  if (k < maxK)
  {
    const int count = (k == 0) ? 5 : 3;
    for (int j = 0; j < count; ++j)
    {
      const float u = half * static_cast<float>(2 * j + 1 - count) / static_cast<float>(count);
      const Vec2 c = point(u, 0.982f);
      const float childR = r * (k == 0 ? (0.428f + 0.02f * L) : 0.403f);
      const float childHalf = (k == 0 ? 0.83f : 0.76f) + 0.11f * a + 0.08f * L;
      DrawFanRec(cv, c.x, c.y, t + u, childR, childHalf, k + 1, maxK, d, m, live);
    }
  }

  const int arcSegs = cv.thumb ? (n * 2) : (n * 4);
  std::vector<Vec2> fanPoly;
  fanPoly.reserve(static_cast<size_t>(arcSegs + 2));
  fanPoly.push_back({x, y});
  for (int i = 0; i <= arcSegs; ++i)
    fanPoly.push_back(point(half * (2.f * static_cast<float>(i) / static_cast<float>(arcSegs) - 1.f), 1.f));
  cv.Fill(fanPoly.data(), static_cast<int>(fanPoly.size()), kInkDeep, 1.f);

  for (int j = 0; j < n; ++j)
  {
    const float b = half * (2.f * static_cast<float>(j) / static_cast<float>(n) - 1.f);
    const float mid = b + half / static_cast<float>(n);
    const float c = b + 2.f * half / static_cast<float>(n);
    const Vec2 A = point(b);
    const Vec2 B = point(mid);
    const Vec2 C = point(c);
    const float illum = 0.41f + 0.29f * std::cos((mid + t) * 3.f + L * 2.5f) + a * 0.2f;
    const Vec2 triL[3] = {{x, y}, A, B};
    const Vec2 triR[3] = {{x, y}, B, C};
    cv.GradFill(triL, 3, {x, y}, B, Mix(kInk, baseCol, 0.32f), Mix(kInkDeep, baseCol, 0.18f),
                Mix(kInkDeep, bright, std::clamp(illum, 0.f, 1.f)), 1.f);
    cv.GradFill(triR, 3, {x, y}, B, Mix(kInkDeep, baseCol, 0.62f), kInkDeep, Mix(kInkDeep, baseCol, 0.26f), 1.f);
    cv.Line({x, y}, B, blend, 0.18f + r * 0.0065f, 0.81f);

    if (k < 2 && !cv.thumb)
    {
      cv.Line(point(mid + 0.018f, 0.15f), point(mid + 0.018f, 0.95f), bright, 0.25f, 0.54f);
      cv.Line(point(mid - 0.020f, 0.24f), point(mid - 0.020f, 0.94f), bright, 0.32f, 0.36f);
      const Vec2 petal[4] = {point(b, 0.48f), point(b + 0.036f, 0.74f), point(b, 0.96f), point(b - 0.036f, 0.74f)};
      cv.Fill(petal, 4, bright, 0.67f);
      cv.Dot(point(mid, 0.85f), r * 0.011f, hot, 0.87f);
    }
    if (k == 2 || (k == 3 && j == 1))
      cv.Dot(B, 0.33f + 0.48f * a, blend, 1.f);
  }

  // Rim arcs.
  std::vector<Vec2> rim(static_cast<size_t>(arcSegs + 1));
  auto drawArc = [&](float f, const IColor& col, float w, float alpha) {
    for (int i = 0; i <= arcSegs; ++i)
      rim[static_cast<size_t>(i)] = point(half * (2.f * static_cast<float>(i) / static_cast<float>(arcSegs) - 1.f), f);
    cv.Stroke(rim.data(), static_cast<int>(rim.size()), col, w, alpha, false);
  };
  drawArc(1.f, blend, 0.13f + r * 0.011f, 0.95f);
  if (!cv.thumb)
  {
    drawArc(0.955f, blend, 0.13f + r * 0.024f, 0.68f);
    drawArc(0.900f, blend, 0.13f + r * 0.005f, 0.68f);
  }
  for (int side : {-1, 1})
    cv.Line({x, y}, point(static_cast<float>(side) * half), bright, 0.24f + r * 0.014f, 0.94f);

  if (k < 3)
  {
    if (!cv.thumb)
      drawArc(0.64f + 0.19f * L + 0.03f * a, hot, 0.21f + r * 0.003f, 0.44f + 0.52f * a);
    cv.Dot({x, y}, 0.54f + r * 0.026f, kPearl, 1.f);
  }
  if (!cv.thumb && (k == 1 || (k == 2 && a > 0.04f)))
    cv.Flare(point(0.f), (k == 1 ? 0.69f : 0.38f) + 0.92f * a, blend, 0.69f + 0.31f * a, live && a > 0.05f);
}

inline void DrawFanfareForeground(IGraphics& g, const IRECT& rect, const FractalDrive& d, const ArtMotion& m, bool live)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  const float L = d.level;
  const float y0 = 71.f + 3.f * L;
  if (!cv.thumb)
  {
    cv.Haze({0.f, y0}, 130.f, kAmber, 0.12f + 0.16f * L, 0.63f, live && L > 0.05f);
    const IColor barCols[4] = {kGold, kBrass, kTeal, kBrass};
    for (int sign : {-1, 1})
    {
      for (int j = 0; j < 4; ++j)
      {
        const float x = 182.f - 14.f * static_cast<float>(j);
        const float y = y0 + 2.3f * static_cast<float>(j);
        cv.Line({static_cast<float>(sign) * x, y}, {static_cast<float>(sign) * 4.f, y}, barCols[j],
                j != 1 ? 0.43f : 1.0f, 0.60f - 0.07f * static_cast<float>(j));
        cv.Lozenge(static_cast<float>(sign) * x, y, 1.4f, 0.76f, kPearl, 0.85f);
      }
      cv.Flare(
        {static_cast<float>(sign) * (110.f + 59.f * L), y0}, 0.65f + d.pick, kAmber, 1.f, live && d.pick > 0.05f);
    }
  }

  const int maxK = cv.thumb ? 1 : (cv.swatch ? 2 : 3);
  DrawFanRec(cv, 0.f, y0, 0.f, 91.f + 2.f * L, 1.29f + 0.195f * L + 0.035f * d.pick, 0, maxK, d, m, live);

  // Central layered keystone lozenge.
  cv.Lozenge(0.f, y0 - 3.f, 15.f, 21.f, kBrass);
  cv.Lozenge(0.f, y0 - 3.f, 13.8f, 19.6f, kInkDeep);
  cv.Lozenge(0.f, y0 - 3.f, 9.f, 16.f, kGold);
  cv.Lozenge(0.f, y0 - 3.f, 7.f, 14.f, kBlue);
  cv.Lozenge(0.f, y0 - 3.f, 3.f, 10.f, kIce);
  cv.Flare({0.f, y0 - 3.f}, 1.56f + 1.5f * d.pick, kGold, 1.f, live && d.pick > 0.05f);
}
} // namespace fanfare_detail

inline void DrawCustomFanfare(IGraphics& g, const IRECT& rect)
{
  fanfare_detail::DrawFanfareBackdrop(g, rect);
  const ArtMotion rest = RestMotion(0u);
  fanfare_detail::DrawFanfareForeground(g, rect, customfractal::FractalDrive{}, rest, false);
}

class CustomFanfareAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomFanfare(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { fanfare_detail::DrawFanfareBackdrop(g, r); });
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
    fanfare_detail::DrawFanfareForeground(g, r, d, m, true);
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

inline std::unique_ptr<ArtAnimator> MakeCustomFanfareAnimator()
{
  return std::make_unique<CustomFanfareAnimator>();
}
} // namespace volumart::art
