#pragma once

// Custom fractal face: Black Opal (isometric level-2 Menger sponge with gold,
// brass, and teal inlaid apertures plus flanking guide lines and mini-cubes).
// Silence returns to the exact rest still; sustain turns and tilts the sponge
// and brightens interior vents, afterglow pushes out the flanking cubes, and
// picks flash the four top crown corners.

#include "VoLumArtCustomCanvas.h"

#include <array>
#include <cstdint>

namespace volumart::art
{
namespace opal_detail
{
using namespace customfractal;

struct SpongeCube
{
  int8_t p[3]; // each in [-4..+4] for depth 2, [-1..+1] for depth 1
  uint8_t visMask; // bit i set when face +axis i is exposed
  uint8_t outerMask; // bit i set when p[i] == maxCoord
  uint8_t boundaryMask[3]; // 4 edge bits per face i (1 = boundary edge)
  bool hasCornerStar; // all(|p[k]| % 3 != 0)
};

inline const std::vector<SpongeCube>& SpongeMesh(bool depth2)
{
  auto build = [](int initScale) {
    const int half = initScale == 3 ? 4 : 1;
    const int side = half * 2 + 1;
    std::vector<uint8_t> grid(static_cast<size_t>(side * side * side), 0);
    auto idx = [half, side](int x, int y, int z) -> int {
      if (x < -half || x > half || y < -half || y > half || z < -half || z > half)
        return -1;
      return ((x + half) * side + (y + half)) * side + (z + half);
    };
    std::vector<std::array<int, 3>> cells;
    auto sub = [&](auto&& self, int cx, int cy, int cz, int sc) -> void {
      if (sc == 0)
      {
        cells.push_back({cx, cy, cz});
        grid[static_cast<size_t>(idx(cx, cy, cz))] = 1;
        return;
      }
      for (int i = -1; i <= 1; ++i)
        for (int j = -1; j <= 1; ++j)
          for (int k = -1; k <= 1; ++k)
            if ((i == 0) + (j == 0) + (k == 0) <= 1)
              self(self, cx + i * sc, cy + j * sc, cz + k * sc, sc / 3);
    };
    sub(sub, 0, 0, 0, initScale);

    // Painter's order for positive (+x, +y, +z) orthographic camera: sort by x + y + z ascending.
    std::sort(cells.begin(), cells.end(), [](const auto& a, const auto& b) {
      const int sa = a[0] + a[1] + a[2];
      const int sb = b[0] + b[1] + b[2];
      if (sa != sb)
        return sa < sb;
      return a < b;
    });

    auto present = [&](int x, int y, int z) -> bool {
      const int k = idx(x, y, z);
      return k >= 0 && grid[static_cast<size_t>(k)] != 0;
    };

    static constexpr int kEdgeAxis[4] = {2, 1, 2, 1};
    static constexpr int kEdgeSign[4] = {1, -1, -1, 1};

    std::vector<SpongeCube> out;
    out.reserve(cells.size());
    for (const auto& c : cells)
    {
      SpongeCube sc{};
      sc.p[0] = static_cast<int8_t>(c[0]);
      sc.p[1] = static_cast<int8_t>(c[1]);
      sc.p[2] = static_cast<int8_t>(c[2]);
      sc.hasCornerStar = (std::abs(c[0]) % 3 != 0) && (std::abs(c[1]) % 3 != 0) && (std::abs(c[2]) % 3 != 0);
      for (int i = 0; i < 3; ++i)
      {
        int n[3] = {c[0], c[1], c[2]};
        n[i] += 1;
        if (present(n[0], n[1], n[2]))
          continue;
        sc.visMask |= static_cast<uint8_t>(1u << i);
        if (c[i] == half)
          sc.outerMask |= static_cast<uint8_t>(1u << i);
        uint8_t bm = 0;
        for (int j = 0; j < 4; ++j)
        {
          int e[3] = {c[0], c[1], c[2]};
          e[(i + kEdgeAxis[j]) % 3] += kEdgeSign[j];
          int ef[3] = {e[0], e[1], e[2]};
          ef[i] += 1;
          const bool boundary = !present(e[0], e[1], e[2]) || present(ef[0], ef[1], ef[2]);
          if (boundary)
            bm |= static_cast<uint8_t>(1u << j);
        }
        sc.boundaryMask[i] = bm;
      }
      if (sc.visMask != 0)
        out.push_back(sc);
    }
    return out;
  };

  static const std::vector<SpongeCube> kMesh2 = build(3);
  static const std::vector<SpongeCube> kMesh1 = build(1);
  return depth2 ? kMesh2 : kMesh1;
}

inline void DrawOpalBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 868.f, 416.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 0.f}, 318.f, IColor(255, 30, 62, 77), 0.48f);
    cv.Haze({-80.f, -100.f}, 240.f, IColor(255, 131, 86, 48), 0.20f);
    cv.DustField(712u, 150, 406.f, 185.f);
    for (int dir : {-1, 1})
    {
      for (int j = 0; j < 9; ++j)
      {
        const float py = static_cast<float>(j - 4) * 22.f;
        const float endX = static_cast<float>(dir) * (390.f - static_cast<float>(std::abs(j - 4)) * 20.f);
        cv.Line({static_cast<float>(dir) * 65.f, py}, {endX, py}, kTeal, 0.81f, 0.44f);
        cv.Dot({endX, py}, 1.35f, kGold, 0.87f);
      }
    }
  }
}

inline void DrawOpalForeground(const Canvas& cv, const FractalDrive& d, bool live)
{
  const float az = 0.65f + 0.39f * d.tail - 0.08f * d.after;
  const float tilt = 0.47f + 0.12f * d.level;
  const float r = 112.f + 6.f * d.level;
  const Vec2 axes[3] = {{r * std::cos(az), r * std::sin(az) * std::sin(tilt)},
                        {-r * std::sin(az), r * std::cos(az) * std::sin(tilt)},
                        {0.f, -r * std::cos(tilt)}};
  const Vec2 center{0.f, -3.f};

  // Flanking floating mini-cubes.
  if (!cv.thumb)
  {
    const IColor sideCols[3] = {kGold, kBrass, kTeal};
    for (int dir : {-1, 1})
    {
      for (int j = 0; j < 3; ++j)
      {
        const Vec2 p{static_cast<float>(dir) * (208.f + static_cast<float>(j) * 64.f + d.after * 10.f), 0.f};
        const float s = 22.f - static_cast<float>(j) * 5.f + d.after * 2.f;
        const float f = s / r;
        for (int i = 0; i < 3; ++i)
        {
          const Vec2 u = axes[i] * f;
          const Vec2 v = axes[(i + 1) % 3] * f;
          const Vec2 w = axes[(i + 2) % 3] * f;
          const Vec2 faceC = p + w;
          const Vec2 pts[4] = {faceC + u + v, faceC - u + v, faceC - u - v, faceC + u - v};
          cv.Fill(pts, 4, Mix(kInk, sideCols[i], 0.17f + 0.10f * d.level));
          cv.Stroke(pts, 4, sideCols[i], 1.18f, 0.94f, true);
          const Vec2 vent[4] = {faceC + (pts[0] - faceC) * (1.f / 3.f), faceC + (pts[1] - faceC) * (1.f / 3.f),
                                faceC + (pts[2] - faceC) * (1.f / 3.f), faceC + (pts[3] - faceC) * (1.f / 3.f)};
          cv.Fill(vent, 4, kInk);
          cv.Stroke(vent, 4, sideCols[i], 0.90f, 0.92f, true);
        }
        cv.Star4(p + (axes[0] + axes[1] + axes[2]) * f, 3.f + d.after * 6.f, kCream, 1.f, 0.f, live && d.after > 0.05f);
      }
    }
  }

  // Menger sponge core: depth 2 on hero/swatch, depth 1 on 22px thumbnail.
  const bool depth2 = !cv.thumb;
  const float invDiv = depth2 ? (1.f / 9.f) : (1.f / 3.f);
  const Vec2 stepA = axes[0] * invDiv;
  const Vec2 stepB = axes[1] * invDiv;
  const Vec2 stepG = axes[2] * invDiv;
  const Vec2 faceAxes[3][3] = {{stepB, stepG, stepA}, {stepG, stepA, stepB}, {stepA, stepB, stepG}};
  const IColor outerCols[3] = {kTeal, kBrass, kGold};
  const IColor starCols[3] = {kTeal, kGold, kCream};
  static constexpr float kOuterT[3] = {0.20f, 0.21f, 0.36f};

  const auto& mesh = SpongeMesh(depth2);
  for (const SpongeCube& cube : mesh)
  {
    const Vec2 p = center + axes[0] * (2.f * static_cast<float>(cube.p[0]) * invDiv)
                   + axes[1] * (2.f * static_cast<float>(cube.p[1]) * invDiv)
                   + axes[2] * (2.f * static_cast<float>(cube.p[2]) * invDiv);
    for (int i = 0; i < 3; ++i)
    {
      if ((cube.visMask & (1u << i)) == 0)
        continue;
      const Vec2 u = faceAxes[i][0];
      const Vec2 v = faceAxes[i][1];
      const Vec2 w = faceAxes[i][2];
      const Vec2 z = p + w;
      const Vec2 pts[4] = {z + u + v, z - u + v, z - u - v, z + u - v};
      const bool outer = (cube.outerMask & (1u << i)) != 0;
      const IColor& col = outer ? outerCols[i] : kTeal;
      const float t = (outer ? (kOuterT[i] + 0.10f * d.level) : (0.08f + 0.17f * d.tail)) - p.y * 0.00075f;
      cv.Fill(pts, 4, Mix(kInk, col, std::clamp(t, 0.02f, 0.92f)));

      const uint8_t bm = cube.boundaryMask[i];
      for (int j = 0; j < 4; ++j)
      {
        const bool boundary = (bm & (1u << j)) != 0;
        if (!boundary && (cv.thumb || cv.swatch))
          continue;
        const IColor& eCol = boundary ? (outer ? (i == 0 ? kIce : kGold) : kTeal) : col;
        const float ew = (boundary && outer) ? 1.68f : 0.95f;
        cv.Line(pts[j], pts[(j + 1) & 3], eCol, ew, boundary ? 1.f : 0.12f);
      }
      if (outer && depth2 && cube.hasCornerStar && !cv.swatch)
        cv.Star4(z, 2.8f + 3.f * d.tail, starCols[i], 0.95f);
    }
  }

  // Four top crown stars that flash on pick.
  static constexpr float kCorners[4][2] = {{1.f, 1.f}, {-1.f, 1.f}, {1.f, -1.f}, {-1.f, -1.f}};
  for (const auto& c : kCorners)
  {
    const Vec2 p = center + axes[0] * c[0] + axes[1] * c[1] + axes[2];
    cv.Star4(p, 4.f + 9.f * d.pick, kCream, 1.f, 0.f, live && d.pick > 0.05f);
    if (!cv.thumb)
      cv.Haze(p, 23.f, kGold, 0.23f + d.pick * 0.52f, 1.f, live && d.pick > 0.05f);
  }
}
} // namespace opal_detail

inline void DrawCustomBlackOpal(IGraphics& g, const IRECT& rect)
{
  opal_detail::DrawOpalBackdrop(g, rect);
  const customfractal::Canvas cv(g, rect, 868.f, 416.f);
  opal_detail::DrawOpalForeground(cv, customfractal::FractalDrive{}, false);
}

class CustomBlackOpalAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomBlackOpal(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { opal_detail::DrawOpalBackdrop(g, r); });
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
    opal_detail::DrawOpalForeground(cv, d, true);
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

inline std::unique_ptr<ArtAnimator> MakeCustomBlackOpalAnimator()
{
  return std::make_unique<CustomBlackOpalAnimator>();
}
} // namespace volumart::art
