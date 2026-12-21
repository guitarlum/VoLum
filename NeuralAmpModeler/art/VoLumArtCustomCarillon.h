#pragma once

// Custom fractal face: Carillon (recursive faceted gold & teal crystalline
// spires above a perspective teal grid with horizon mirror reflection).
// Silence returns to the exact rest still; level, tail, after, and pick lift
// each spire depth tier independently, stretch the chime verticals, and sweep
// glints along the gold horizon.

#include "VoLumArtCustomCanvas.h"

namespace volumart::art
{
namespace carillon_detail
{
using namespace customfractal;

inline void DrawSpireRec(const Canvas& cv, Vec2 basePos, float h, float w, int depth, int minDepth,
                         const float levels[4], bool reflect)
{
  const float f = levels[3 - depth];
  const float ySign = reflect ? 0.39f : -1.f;
  const Vec2 tip{0.f, ySign * h * (1.f + f * 0.114f)};
  const bool warm = (depth % 2) == 1;
  const IColor& tint = warm ? kGold : kTeal;
  const IColor& flash = warm ? kCream : kIce;
  const IColor& baseCol = warm ? kBrass : kDeep;

  for (int dir : {-1, 1})
  {
    const Vec2 a{static_cast<float>(dir) * w, 0.f};
    const Vec2 b = a * 0.33f + tip * 0.58f;
    const Vec2 z = a * 0.58f + tip * 0.39f;
    const Vec2 v[8] = {basePos,
                       basePos + tip,
                       basePos + b,
                       basePos + a * 0.33f + tip * 0.32f,
                       basePos + z,
                       basePos + a * 0.58f + tip * 0.21f,
                       basePos + a + tip * 0.32f,
                       basePos + a};
    cv.GradFill(v, 8, basePos, basePos + tip, Mix(kInk, baseCol, 0.12f), Mix(kInk, baseCol, 0.58f), tint,
                dir == 1 ? 0.89f : 0.46f);
    cv.Stroke(v, 8, tint, depth < 2 ? 0.9f : 1.42f, 0.95f, false);

    const Vec2 facet[3] = {basePos + tip, basePos + b, basePos + tip * 0.39f};
    cv.Fill(facet, 3, tint, dir == 1 ? 0.25f : 0.62f);
    cv.Line(basePos + tip * 0.39f, basePos + b, flash, 1.f, 0.72f);

    if (!cv.thumb)
    {
      const int flutes = depth ? 3 : 1;
      for (int j = 1; j <= flutes; ++j)
      {
        const Vec2 x = a * (static_cast<float>(j) * 0.071f);
        cv.Line(basePos + x, basePos + x + tip * (0.85f - static_cast<float>(j) * 0.119f), tint, 0.7f, 0.57f);
      }
      if (depth > 0)
      {
        cv.Line(basePos + a * 0.44f, basePos + a * 0.44f + tip * 0.32f, tint, 1.25f, 0.82f);
        if (!reflect)
          cv.Star4(basePos + b, 1.8f + static_cast<float>(depth) * 0.83f, flash);
      }
    }
  }

  cv.Line(basePos, basePos + tip, flash, depth > 1 ? 1.3f : 0.76f, 1.f);
  if (!reflect)
  {
    cv.Star4(basePos + tip, (2.f + static_cast<float>(depth) * 1.65f) * (1.f + 0.65f * f), flash);
    if (!cv.thumb)
      cv.Haze(basePos + tip, 8.f + static_cast<float>(depth) * 7.f, tint, 0.22f + 0.48f * f);
  }
  if (depth > minDepth)
  {
    for (int dir : {-1, 1})
      DrawSpireRec(cv, basePos + Vec2{static_cast<float>(dir) * w * 1.265f, 0.f}, h * 0.555f, w * 0.54f, depth - 1,
                   minDepth, levels, reflect);
  }
}

inline void DrawCarillonBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 868.f, 416.f);
  if (!cv.thumb)
  {
    // Subtle warm dusk bloom near horizon, transparent edges so VoLum panel
    // framing shows cleanly through.
    cv.Haze({0.f, 88.f}, 370.f, IColor(255, 135, 75, 33), 0.26f, 0.75f);
    cv.DustField(711u, 140, 406.f, 185.f, 80.f);
  }
  const Vec2 horizon{0.f, 83.f};
  if (!cv.thumb)
  {
    // Perspective teal ground grid below the horizon.
    for (int i = -17; i <= 17; ++i)
      cv.Line(horizon, {static_cast<float>(i) * 34.f, 208.f}, kTeal, 0.81f, 0.26f);
    float step = 6.f;
    for (int i = 0; i < 8; ++i)
    {
      const float hy = horizon.y + step;
      cv.Line({-420.f, hy}, {420.f, hy}, kTeal, 0.75f, 0.21f);
      step *= 1.51f;
    }
  }
}

inline void DrawCarillonForeground(IGraphics& g, const IRECT& rect, const FractalDrive& d, bool live)
{
  const Canvas cv(g, rect, 868.f, 416.f);
  const float horizonY = cv.thumb ? 72.f : 83.f;
  const Vec2 horizon{0.f, horizonY};

  // Vertical brass chime lines rising behind the spires.
  if (!cv.thumb)
  {
    const int step = cv.swatch ? 2 : 1;
    for (int i = -21; i <= 21; i += step)
    {
      const float x = static_cast<float>(i) * 18.f;
      const float h = (209.f - std::abs(x) * 0.47f) * (1.f + 0.12f * d.tail);
      cv.Line({x, horizonY}, {x, horizonY - h}, kBrass, 0.75f, 0.29f);
      cv.Dot({x, horizonY - h}, 1.12f, kGold, 0.84f);
    }
  }

  const float levels[4] = {d.level, d.tail, d.after, d.pick};
  const int minDepth = cv.thumb ? 2 : 0;

  // Mirrored water reflection below the horizon.
  if (!cv.thumb)
  {
    const Canvas refl(g, rect, 868.f, 416.f, 59.f / 255.f);
    DrawSpireRec(refl, {0.f, horizonY + 4.f}, 243.f, 151.f, 3, cv.swatch ? 1 : 0, levels, true);
  }

  // Main crystalline spires.
  DrawSpireRec(cv, horizon, 243.f, 151.f, 3, minDepth, levels, false);

  // Horizon line and traveling glints.
  cv.Haze(horizon, 152.f, kBrass, 0.22f + 0.36f * d.level, 0.65f, live && d.level > 0.05f);
  for (int dir : {-1, 1})
  {
    const Vec2 seg[2] = {horizon, {static_cast<float>(dir) * 419.f, horizonY}};
    cv.GradStroke(seg, 2, seg[0], seg[1], kCream, kGold, kBrass, 2.3f, 1.f);
    if (!cv.thumb)
      cv.Star4({static_cast<float>(dir) * (170.f + 90.f * d.after), horizonY}, 6.f + 5.f * d.after, kCream, 1.f, 0.f,
               live && d.after > 0.05f);
  }
  cv.Line({-419.f, horizonY + 4.f}, {419.f, horizonY + 4.f}, kGold, 0.8f, 0.69f);
}
} // namespace carillon_detail

inline void DrawCustomCarillon(IGraphics& g, const IRECT& rect)
{
  carillon_detail::DrawCarillonBackdrop(g, rect);
  carillon_detail::DrawCarillonForeground(g, rect, customfractal::FractalDrive{}, false);
}

class CustomCarillonAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomCarillon(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { carillon_detail::DrawCarillonBackdrop(g, r); });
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
    carillon_detail::DrawCarillonForeground(g, r, d, true);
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

inline std::unique_ptr<ArtAnimator> MakeCustomCarillonAnimator()
{
  return std::make_unique<CustomCarillonAnimator>();
}
} // namespace volumart::art
