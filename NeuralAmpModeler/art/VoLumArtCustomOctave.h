#pragma once

// Custom fractal face: Octave (octaflake — recursive nested octagons and
// eight-point starbursts with flanking radial rays and diamond glints).
// Silence returns to the exact rest still; level & tail breathe and turn the
// central octaflake, pick flashes the core star, and afterglow ripples outward
// through the satellite octagon stars and side diamonds.

#include "VoLumArtCustomCanvas.h"

namespace volumart::art
{
namespace octave_detail
{
using namespace customfractal;

// Recursive octaflake in local coordinates (radius 100 at top level).
inline void DrawOctagonRec(const Canvas& cv, Vec2 origin, float localScale, float rot, int depth, int minDepth)
{
  const float r0 = 100.f * localScale;
  Vec2 iris[8];
  Vec2 innerIris[8];
  for (int i = 0; i < 8; ++i)
  {
    const Vec2 u = Polar(r0, kPi / 8.f + static_cast<float>(i) * (kPi / 4.f) + rot);
    iris[i] = origin + u;
    innerIris[i] = origin + u * 0.966f;
  }
  if (depth > 0)
  {
    cv.Fill(iris, 8, IColor(255, 22, 23, 29), 0.82f);
    cv.Stroke(iris, 8, kBrass, (depth == 2 ? 1.3f : 2.8f) * localScale, 0.85f, true);
    cv.Stroke(innerIris, 8, kGold, (depth == 2 ? 0.7f : 1.6f) * localScale, 0.90f, true);
  }
  const IColor col = (depth == 1) ? kTeal : kGold;
  for (int i = 0; i < 8; ++i)
  {
    const Vec2 u = Polar(1.f, static_cast<float>(i) * (kPi / 4.f) + rot);
    const Vec2 r = u * ((depth > 0 ? 43.f : 86.f) * localScale);
    const Vec2 mid = r * 0.43f;
    const Vec2 wing1 = CMul(mid, {1.f, 0.32f});
    const Vec2 wing2 = CMul(mid, {1.f, -0.32f});
    const Vec2 tri1[3] = {origin, origin + wing1, origin + r};
    const Vec2 tri2[3] = {origin, origin + wing2, origin + r};
    cv.Fill(tri1, 3, col, (i % 2) ? 0.87f : 0.57f);
    cv.Fill(tri2, 3, col, 0.25f);
    if (depth > 0)
    {
      const Vec2 rim[3] = {origin + wing1, origin + r, origin + wing2};
      cv.Stroke(rim, 3, depth == 2 ? kCream : kTeal, (depth == 2 ? 0.92f : 2.0f) * localScale, 1.f);
      if (depth > minDepth)
        DrawOctagonRec(cv, origin + u * (70.71f * localScale), localScale * 0.282f, rot, depth - 1, minDepth);
      cv.Dot(origin + (iris[i] - origin) * 0.815f, (depth == 2 ? 0.9f : 2.3f) * localScale, depth == 2 ? kTeal : kGold);
    }
  }
  if (depth > 0)
  {
    cv.Dot(origin, 10.f * localScale, kInk);
    cv.Dot(origin, 9.f * localScale, kBrass, 1.f, 1.2f * localScale);
    cv.Star4(origin, 8.2f * localScale, depth == 2 ? kIce : kGold, 1.f, rot);
  }
}

inline void DrawOctaveBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 868.f, 416.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 0.f}, 330.f, IColor(255, 103, 65, 40), 0.34f);
    cv.Haze({-254.f, 0.f}, 184.f, kDeep, 0.24f);
    cv.Haze({254.f, 0.f}, 184.f, kDeep, 0.24f);
    cv.DustField(709u, 150, 406.f, 185.f);
  }
  // Flanking radial ray fans.
  if (!cv.thumb)
  {
    for (int d : {-1, 1})
    {
      for (int i = -7; i <= 7; ++i)
      {
        const Vec2 end{
          static_cast<float>(d) * (392.f - static_cast<float>(std::abs(i)) * 19.f), static_cast<float>(i) * 15.f};
        cv.Line({static_cast<float>(d) * 70.f, 0.f}, end, i ? kTeal : kGold, i ? 0.77f : 1.3f, i ? 0.35f : 0.92f);
        if (i % 2 == 0)
          cv.Dot(end, 1.55f, kGold, 0.77f);
      }
    }
  }
}

inline void DrawOctaveAccents(const Canvas& cv, const FractalDrive& d, float r, float rot, bool additiveBoost)
{
  // Side diamond markers.
  if (!cv.thumb)
  {
    for (int dir : {-1, 1})
    {
      for (int i = 0; i < 3; ++i)
      {
        const float x = static_cast<float>(dir) * (208.f + static_cast<float>(i) * 31.f + d.after * 14.f);
        cv.Star4(
          {x, 0.f}, (10.f - static_cast<float>(i) * 2.f) * (1.f + d.after * 0.55f), kCream, 1.f, 0.f, additiveBoost);
        const Vec2 dia[4] = {{x - 12.f, 0.f}, {x, 13.f}, {x + 12.f, 0.f}, {x, -13.f}};
        cv.Stroke(dia, 4, kBrass, 1.f, 0.85f, true);
      }
    }
  }
  // Satellite teal halos, stars, and outer diagonal spikes.
  for (int i = 0; i < 8; ++i)
  {
    const Vec2 u = Polar(1.f, static_cast<float>(i) * (kPi / 4.f) + rot);
    const Vec2 p = u * (r * 0.7071f);
    if (!cv.thumb)
      cv.Haze(p, 39.f, kTeal, 0.12f + 0.65f * d.tail, 1.f, additiveBoost);
    cv.Star4(p, 4.7f + 10.f * d.after, kCream, 1.f, static_cast<float>(i) * (kPi / 4.f) + rot, additiveBoost);
    const Vec2 v = CMul(u, Polar(1.f, kPi / 8.f));
    cv.Line(v * (r * 0.84f), v * (r * 1.06f), kGold, 1.16f, 1.f);
    cv.Star4(v * (r * 1.055f), 4.f + 5.f * d.after, kGold, 1.f, kPi / 8.f + rot, additiveBoost);
  }
  cv.Haze({0.f, 0.f}, 69.f, kGold, 0.16f + 0.58f * d.pick, 1.f, additiveBoost);
  cv.Star4({0.f, 0.f}, 11.f + 17.f * d.pick, kCream, 1.f, rot * 0.5f, additiveBoost);
}
} // namespace octave_detail

inline void DrawCustomOctave(IGraphics& g, const IRECT& rect)
{
  using namespace octave_detail;
  DrawOctaveBackdrop(g, rect);
  const Canvas cv(g, rect, 868.f, 416.f);
  const int minDepth = cv.thumb ? 1 : 0;
  const float r = 174.f;
  DrawOctagonRec(cv, {0.f, 0.f}, r / 100.f, 0.f, 2, minDepth);
  DrawOctaveAccents(cv, FractalDrive{}, r, 0.f, false);
}

class CustomOctaveAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomOctave(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { octave_detail::DrawOctaveBackdrop(g, r); });
    if (!mOctagon.Ok(g))
      mOctagon.Build(g, owner, r, [&] {
        const customfractal::Canvas cv(g, r, 868.f, 416.f);
        octave_detail::DrawOctagonRec(cv, {0.f, 0.f}, 1.74f, 0.f, 2, 0);
      });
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
    const float rad = 174.f + 5.f * d.level + 4.f * d.tail;
    const float rot = d.tail * 0.13f - d.level * 0.055f;
    const float relScale = rad / 174.f;
    const float rotDeg = rot * (180.f / customfractal::kPi);
    const IMatrix xf = AboutPoint(r.MW(), r.MH(), rotDeg, relScale, relScale);

    mBackdrop.DrawLit(g, r, m.bloom * 0.65f);
    mOctagon.DrawXform(g, r, xf, 1.f, false);
    const float lift = std::min(1.f, m.bloom + 0.22f * d.level + 0.25f * d.pick);
    if (lift > 0.f)
      mOctagon.DrawXform(g, r, xf, lift, true);

    const customfractal::Canvas cv(g, r, 868.f, 416.f);
    octave_detail::DrawOctaveAccents(cv, d, rad, rot, false);
    if (d.pick > 0.05f)
      cv.Haze({0.f, 0.f}, 84.f, customfractal::kGold, 0.35f * d.pick, 1.f, true);
  }

  void DropLayers() override
  {
    mFull.Reset();
    mBackdrop.Reset();
    mOctagon.Reset();
  }

private:
  ArtLayer mFull;
  ArtLayer mBackdrop;
  ArtLayer mOctagon;
};

inline std::unique_ptr<ArtAnimator> MakeCustomOctaveAnimator()
{
  return std::make_unique<CustomOctaveAnimator>();
}
} // namespace volumart::art
