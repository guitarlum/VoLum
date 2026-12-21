#pragma once

// Custom fractal face: Portico (recursive Art Deco cathedral arches with
// suspended vertical pendants, central diamond keystones, and flanking
// colonnade piers). Silence returns to the exact rest still; sustain lifts the
// arch vaults and ripples the hanging pendants while picks cascade across the
// nested tiers and flash the keystone and crown flares.

#include "VoLumArtCustomCanvas.h"

#include <array>

namespace volumart::art
{
namespace portico_detail
{
using namespace customfractal;

inline void DrawPorticoBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 25.f}, 204.f, IColor(255, 97, 52, 48), 0.19f, 0.78f);
    cv.DustField(293u, 140, 197.f, 95.f);
  }
}

inline int BuildBowPath(float x, float y, float cy, float rad, int segs, std::array<Vec2, 32>& out)
{
  const int clampedSegs = std::clamp(segs, 2, 29);
  int count = 0;
  out[static_cast<size_t>(count++)] = {x - rad, y};
  for (int i = 0; i <= clampedSegs; ++i)
  {
    const float th = kPi - kPi * static_cast<float>(i) / static_cast<float>(clampedSegs);
    out[static_cast<size_t>(count++)] = {x + std::cos(th) * rad, cy - std::sin(th) * rad};
  }
  out[static_cast<size_t>(count++)] = {x + rad, y};
  return count;
}

inline void DrawArchRec(const Canvas& cv, float x, float y, float r, int k, int maxK, const FractalDrive& d,
                        const ArtMotion& m, bool live, std::array<Vec2, 32>& bowBuf)
{
  const float L = d.level;
  const float a = d.At(m, static_cast<float>(3 * k) / 30.f);
  const float rise = r * (0.64f + 0.072f * L + 0.04f * a);
  const float cy = y - rise;
  const IColor keys[5] = {kTeal, kGold, kTeal, kBrass, kTeal};
  const IColor& key = keys[k];
  const IColor metal = Mix(key, kPearl, std::min(1.f, 0.25f * L + 0.66f * a));

  const int segs = cv.thumb ? 14 : (k < 2 ? 28 : 16);
  const int bowCount = BuildBowPath(x, y, cy, r, segs, bowBuf);
  cv.GradFill(bowBuf.data(), bowCount, {x, cy - r}, {x, y}, Mix(kInkDeep, key, std::min(1.f, 0.22f + 0.16f * a)),
              kInkDeep, Mix(kInkDeep, kBlue, 0.11f), 1.f);

  struct Band
  {
    float wScale;
    float f;
    bool useGold;
    float alpha;
  };
  static constexpr Band kBands[5] = {{0.011f, 1.000f, true, 0.94f},
                                     {0.044f, 0.958f, false, 0.95f},
                                     {0.006f, 0.900f, true, 0.94f},
                                     {0.009f, 0.869f, false, 0.56f},
                                     {0.005f, 0.832f, false, 0.47f}};
  const int bandCount = cv.thumb ? 2 : 5;
  for (int b = 0; b < bandCount; ++b)
  {
    const int nPts = BuildBowPath(x, y, cy, r * kBands[b].f, segs, bowBuf);
    cv.Stroke(
      bowBuf.data(), nPts, kBands[b].useGold ? kGold : metal, 0.10f + r * kBands[b].wScale, kBands[b].alpha, false);
  }

  if (k < 3 && !cv.thumb)
  {
    const int step = cv.swatch ? 2 : 1;
    for (int i = -12; i <= 12; i += step)
    {
      const float t = kPi * static_cast<float>(i) / 26.f;
      const float ex = x + std::sin(t) * 0.79f * r;
      const float ey = cy - std::cos(t) * 0.79f * r;
      const float pulse = d.At(m, static_cast<float>(2 * k + std::abs(i)) / 30.f);
      const float ct = std::cos(t);
      const float sn = std::sin(3.f * t + L * 2.f);
      const float h = (ct * ct * ct) * r * (0.22f + 0.089f * sn * sn + 0.145f * pulse);
      cv.Line({ex, ey}, {ex, ey + h}, metal, 0.12f + r * 0.0026f, 0.77f);
      cv.Lozenge(ex, ey + h, 0.015f * r, 0.035f * r, Mix(metal, kPearl, pulse));
      if (live && pulse > 0.03f)
        cv.Flare({ex, ey + h}, (0.37f + r * 0.008f) * pulse, kGold, pulse, true);
    }
    for (int i = 0; i < 3; ++i)
    {
      const int nPts = BuildBowPath(x, y, cy, r * (0.69f - 0.046f * static_cast<float>(i) + 0.036f * L), segs, bowBuf);
      cv.Stroke(bowBuf.data(), nPts, metal, 0.13f + r * 0.003f, 0.35f, false);
    }
  }

  if (k < maxK)
  {
    for (int sign : {-1, 1})
      DrawArchRec(cv, x + static_cast<float>(sign) * r * 0.432f, y, r * 0.41f, k + 1, maxK, d, m, live, bowBuf);
  }

  if (k < 3)
  {
    cv.Line({x, cy - r * 0.43f}, {x, y}, kGold, 0.39f, 0.74f);
    cv.Lozenge(x, cy - r * 0.26f, 0.083f * r, 0.167f * r, kGold);
    cv.Lozenge(x, cy - r * 0.26f, 0.069f * r, 0.139f * r, kInkDeep);
    cv.Lozenge(x, cy - r * 0.26f, 0.042f * r, 0.109f * r, kTeal);
    if (!cv.thumb)
    {
      cv.Flare({x, cy - r * 0.26f}, 0.32f + r * 0.012f + a, kIce, 1.f, live && a > 0.05f);
      cv.Flare({x, cy - r * 0.96f}, r * 0.008f + 0.37f + 1.08f * a, metal, 1.f, live && a > 0.05f);
    }
  }
  else
  {
    cv.Line({x, y}, {x, cy - r * 0.34f}, metal, 0.44f, 0.80f);
    cv.Dot({x, cy - r * 0.34f}, 0.44f + 0.31f * a, kGold);
  }
}

inline void DrawPorticoForeground(IGraphics& g, const IRECT& rect, const FractalDrive& d, const ArtMotion& m, bool live)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  const float L = d.level;
  const float base = 74.f;

  // Flanking colonnade piers.
  if (!cv.thumb)
  {
    for (int side : {-1, 1})
    {
      for (int i = 0; i < 7; ++i)
      {
        const float x = static_cast<float>(side) * (108.f + 10.f * static_cast<float>(i));
        const float top =
          34.f - 94.f * std::exp(-0.38f * static_cast<float>(i)) - L * 17.f * d.At(m, static_cast<float>(i) / 30.f);
        const Vec2 pier[4] = {{x, base},
                              {x, top},
                              {x + 7.f * static_cast<float>(side), top + 7.f},
                              {x + 7.f * static_cast<float>(side), base}};
        cv.Stroke(pier, 4, kBrass, 0.48f, 0.61f, false);
        cv.Line({x + 2.f * static_cast<float>(side), top + 6.f}, {x + 2.f * static_cast<float>(side), base}, kTeal,
                1.05f, 0.50f);
        cv.Lozenge(x, top, 1.0f, 2.2f, kGold);
      }
    }
  }

  std::array<Vec2, 32> bowBuf{};
  const int maxK = cv.thumb ? 2 : (cv.swatch ? 3 : 4);
  DrawArchRec(cv, 0.f, base, 96.f, 0, maxK, d, m, live, bowBuf);

  // Ground plinth steps.
  const IColor stepCols[5] = {kGold, kBrass, kTeal, kBrass, kGold};
  const int steps = cv.thumb ? 1 : 5;
  for (int i = 0; i < steps; ++i)
  {
    const float x = 194.f - static_cast<float>(i) * 18.f;
    const float y = base + 2.7f * static_cast<float>(i);
    cv.Line({-x, y}, {x, y}, stepCols[i], i == 0 ? 1.17f : 0.39f, 0.90f - static_cast<float>(i) * 0.12f);
    if (!cv.thumb)
    {
      cv.Lozenge(-x, y, 1.4f, 1.0f, kGold);
      cv.Lozenge(x, y, 1.4f, 1.0f, kGold);
    }
  }
  if (!cv.thumb)
    cv.Haze({0.f, base}, 154.f, kAmber, 0.19f + 0.13f * L, 0.074f, live && L > 0.05f);
}
} // namespace portico_detail

inline void DrawCustomPortico(IGraphics& g, const IRECT& rect)
{
  portico_detail::DrawPorticoBackdrop(g, rect);
  const ArtMotion rest = RestMotion(0u);
  portico_detail::DrawPorticoForeground(g, rect, customfractal::FractalDrive{}, rest, false);
}

class CustomPorticoAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomPortico(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { portico_detail::DrawPorticoBackdrop(g, r); });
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
    portico_detail::DrawPorticoForeground(g, r, d, m, true);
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

inline std::unique_ptr<ArtAnimator> MakeCustomPorticoAnimator()
{
  return std::make_unique<CustomPorticoAnimator>();
}
} // namespace volumart::art
