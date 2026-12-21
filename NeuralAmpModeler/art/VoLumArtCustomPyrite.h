#pragma once

// Custom fractal face: Pyrite (3D recursive regular-dodecahedron crystal flake
// with metallic gold/teal specular facets, nested pentagonal inlays, and
// flanking crystal clusters). Silence returns smoothly to the exact rest still;
// sustain turns the crystal cluster and expands its sub-dodecahedra along
// outward face normals while picks flash specular glints and crown flares.

#include "VoLumArtCustomCanvas.h"

#include <array>
#include <cmath>
#include <numeric>

namespace volumart::art
{
namespace pyrite_detail
{
using namespace customfractal;

struct Vec3
{
  float x = 0.f;
  float y = 0.f;
  float z = 0.f;
};

inline Vec3 operator+(Vec3 a, Vec3 b)
{
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 operator-(Vec3 a, Vec3 b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 operator*(Vec3 a, float s)
{
  return {a.x * s, a.y * s, a.z * s};
}
inline float Dot3(Vec3 a, Vec3 b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vec3 Cross3(Vec3 a, Vec3 b)
{
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float Len3(Vec3 a)
{
  return std::sqrt(Dot3(a, a));
}

struct DodecaFace
{
  std::array<int, 5> ids{};
  Vec3 normal{};
};

struct DodecaMesh
{
  std::array<Vec3, 20> verts{};
  std::array<DodecaFace, 12> faces{};
};

inline const DodecaMesh& UnitDodecahedron()
{
  static const DodecaMesh kMesh = [] {
    DodecaMesh m{};
    const float phi = (std::sqrt(5.f) + 1.f) * 0.5f;
    const float invSqrt3 = 1.f / std::sqrt(3.f);
    int idx = 0;
    for (int a : {-1, 1})
      for (int b : {-1, 1})
        for (int c : {-1, 1})
          m.verts[static_cast<size_t>(idx++)] = {a * invSqrt3, b * invSqrt3, c * invSqrt3};
    for (int a : {-1, 1})
    {
      for (int b : {-1, 1})
      {
        const float af = static_cast<float>(a);
        const float bf = static_cast<float>(b);
        m.verts[static_cast<size_t>(idx++)] = {0.f, (af / phi) * invSqrt3, (bf * phi) * invSqrt3};
        m.verts[static_cast<size_t>(idx++)] = {(bf * phi) * invSqrt3, 0.f, (af / phi) * invSqrt3};
        m.verts[static_cast<size_t>(idx++)] = {(af / phi) * invSqrt3, (bf * phi) * invSqrt3, 0.f};
      }
    }

    // Deduplicate the 12 pentagonal faces by sorted 5-vertex key.
    std::vector<std::array<int, 5>> seenKeys;
    int fCount = 0;
    for (int i = 0; i < 20; ++i)
    {
      std::array<int, 20> order{};
      std::iota(order.begin(), order.end(), 0);
      std::sort(order.begin(), order.end(), [&](int u, int v) {
        return Len3(m.verts[static_cast<size_t>(u)] - m.verts[static_cast<size_t>(i)])
               < Len3(m.verts[static_cast<size_t>(v)] - m.verts[static_cast<size_t>(i)]);
      });
      const int adj[3] = {order[1], order[2], order[3]};
      for (int t = 0; t < 3; ++t)
      {
        const int j = adj[t];
        const int k = adj[(t + 1) % 3];
        Vec3 n = Cross3(m.verts[static_cast<size_t>(j)] - m.verts[static_cast<size_t>(i)],
                        m.verts[static_cast<size_t>(k)] - m.verts[static_cast<size_t>(i)]);
        const float ln = Len3(n);
        if (ln < 1e-6f)
          continue;
        n = n * (1.f / ln);
        if (Dot3(n, m.verts[static_cast<size_t>(i)]) < 0.f)
          n = n * -1.f;
        const float dPlane = Dot3(n, m.verts[static_cast<size_t>(i)]);
        std::vector<int> mask;
        for (int q = 0; q < 20; ++q)
          if (std::abs(Dot3(m.verts[static_cast<size_t>(q)], n) - dPlane) < 1e-4f)
            mask.push_back(q);
        if (mask.size() != 5)
          continue;
        std::array<int, 5> key = {mask[0], mask[1], mask[2], mask[3], mask[4]};
        std::sort(key.begin(), key.end());
        bool dup = false;
        for (const auto& s : seenKeys)
          if (s == key)
          {
            dup = true;
            break;
          }
        if (dup)
          continue;
        seenKeys.push_back(key);

        Vec3 cent{};
        for (int q : mask)
          cent = cent + m.verts[static_cast<size_t>(q)];
        cent = cent * 0.2f;
        const Vec3 up = m.verts[static_cast<size_t>(i)] - cent;
        const Vec3 side = Cross3(up, n);
        std::sort(mask.begin(), mask.end(), [&](int u, int v) {
          const float au =
            std::atan2(Dot3(m.verts[static_cast<size_t>(u)], side), Dot3(m.verts[static_cast<size_t>(u)], up));
          const float av =
            std::atan2(Dot3(m.verts[static_cast<size_t>(v)], side), Dot3(m.verts[static_cast<size_t>(v)], up));
          return au < av;
        });
        DodecaFace df{};
        for (int s = 0; s < 5; ++s)
          df.ids[static_cast<size_t>(s)] = mask[static_cast<size_t>(s)];
        df.normal = n;
        if (fCount < 12)
          m.faces[static_cast<size_t>(fCount++)] = df;
      }
    }
    return m;
  }();
  return kMesh;
}

// Multiply row vector p by 3x3 matrix M = Rx(rx) * Ry(ry) * Rz(rz) (matches numpy V @ M).
struct Mat3
{
  float m[3][3]{};

  Vec3 MulRow(Vec3 p) const
  {
    return {p.x * m[0][0] + p.y * m[1][0] + p.z * m[2][0], p.x * m[0][1] + p.y * m[1][1] + p.z * m[2][1],
            p.x * m[0][2] + p.y * m[1][2] + p.z * m[2][2]};
  }
};

inline Mat3 MulMat3(const Mat3& A, const Mat3& B)
{
  Mat3 R{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < 3; ++k)
        R.m[i][j] += A.m[i][k] * B.m[k][j];
  return R;
}

inline Mat3 AxisRot(int axis, float t)
{
  Mat3 R{};
  R.m[0][0] = R.m[1][1] = R.m[2][2] = 1.f;
  const int j = (axis + 1) % 3;
  const int k = (axis + 2) % 3;
  R.m[j][j] = std::cos(t);
  R.m[k][k] = std::cos(t);
  R.m[j][k] = -std::sin(t);
  R.m[k][j] = std::sin(t);
  return R;
}

inline void DrawPyriteBackdrop(IGraphics& g, const IRECT& rect)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  if (!cv.thumb)
  {
    cv.Haze({0.f, 0.f}, 157.f, IColor(255, 25, 100, 111), 0.19f, 0.78f);
    cv.DustField(294u, 140, 197.f, 95.f);
    for (int sign : {-1, 1})
    {
      for (int i = 0; i < 3; ++i)
      {
        const float x = static_cast<float>(sign) * (195.f - static_cast<float>(i) * 12.f);
        const float y = static_cast<float>(i - 1) * 26.f;
        cv.Line({static_cast<float>(sign) * 68.f, 0.f}, {x, y}, kTeal, 0.39f, 0.40f);
        cv.Lozenge(x, y, 1.3f, 1.3f, kGold);
      }
    }
  }
}

struct CrystalCell
{
  Vec3 pos;
  float r;
  int k;
};

inline void DrawPyriteForeground(IGraphics& g, const IRECT& rect, const FractalDrive& d, const ArtMotion& m, bool live)
{
  const Canvas cv(g, rect, 434.f, 208.f);
  const float L = d.level;
  const float wake = m.Wake();
  // Shortest-arc spin blend so continuous playing rotates steadily while
  // silence glides seamlessly back to the exact rest angle (0.41 rad).
  float rawSpin = std::fmod(d.clock * 0.70f + kPi, kTau);
  if (rawSpin < 0.f)
    rawSpin += kTau;
  const float signedSpin = rawSpin - kPi;
  const float rotY = 0.41f + signedSpin * wake;

  const Mat3 M = MulMat3(MulMat3(AxisRot(0, 0.23f + L * 0.14f), AxisRot(1, rotY)), AxisRot(2, 0.16f - 0.07f * L));
  const auto& mesh = UnitDodecahedron();

  std::array<Vec3, 20> pts{};
  for (int i = 0; i < 20; ++i)
    pts[static_cast<size_t>(i)] = M.MulRow(mesh.verts[static_cast<size_t>(i)]);

  std::array<Vec3, 12> axes{};
  struct VisFace
  {
    std::array<int, 5> ids;
    Vec3 n;
  };
  std::vector<VisFace> visFaces;
  visFaces.reserve(12);
  for (int i = 0; i < 12; ++i)
  {
    const Vec3 rn = M.MulRow(mesh.faces[static_cast<size_t>(i)].normal);
    axes[static_cast<size_t>(i)] = rn;
    if (rn.z > 0.002f)
      visFaces.push_back({mesh.faces[static_cast<size_t>(i)].ids, rn});
  }

  std::vector<CrystalCell> cells;
  cells.reserve(160);
  auto cluster = [&](auto&& self, Vec3 origin, float r, int k) -> void {
    cells.push_back({origin, r, k});
    if (k > 0)
    {
      const float pulse = d.At(m, static_cast<float>(7 - 3 * k) / 30.f);
      const float dist = r * (1.246f + 0.091f * L + 0.107f * pulse);
      for (const Vec3& p : axes)
      {
        if (Dot3(p, origin) >= -0.05f || std::abs(origin.x) > 100.f)
          self(self, origin + p * dist, r * 0.397f, k - 1);
      }
    }
  };

  const int rootK = cv.thumb ? 1 : 2;
  cluster(cluster, {0.f, 0.f, 0.f}, 44.f, rootK);
  if (!cv.thumb)
  {
    static constexpr float kSideR[3] = {10.f, 7.f, 3.5f};
    for (int sign : {-1, 1})
    {
      for (int i = 0; i < 3; ++i)
      {
        const float vx =
          static_cast<float>(sign) * (119.f + 28.f * static_cast<float>(i) + L * (9.f - static_cast<float>(i)));
        cluster(cluster, {vx, 0.f, 0.f}, kSideR[i], (i == 0 && !cv.swatch) ? 1 : 0);
      }
    }
  }

  // Painter's order: farthest z first.
  std::sort(cells.begin(), cells.end(), [](const CrystalCell& a, const CrystalCell& b) { return a.pos.z < b.pos.z; });

  const Vec3 light{-0.5f, -0.74f, 0.45f};
  for (const CrystalCell& cell : cells)
  {
    const float depth = std::clamp(0.45f + cell.pos.z / 124.f, 0.f, 1.f);
    const float a = d.At(m, std::max(0.f, 6.f - depth * 6.f) / 30.f);
    for (const VisFace& vf : visFaces)
    {
      const float spec = std::max(0.f, Dot3(vf.n, light));
      const float spec3 = spec * spec * spec;
      const float hue = std::clamp(0.54f + 1.1f * vf.n.x - 0.17f * static_cast<float>(cell.k), 0.f, 1.f);
      const IColor bright = Mix(kGold, kTeal, hue);
      const IColor low = Mix(kBrass, kBlue, hue);
      const IColor col = Mix(kInkDeep, low, std::clamp(0.04f + 0.43f * depth + 0.12f * L, 0.f, 1.f));
      const IColor high =
        Mix(col, bright, std::clamp((0.38f + 0.62f * depth) * (0.09f + 1.13f * spec3 + 0.31f * a), 0.f, 1.f));

      Vec2 poly[5];
      Vec2 cent{};
      for (int j = 0; j < 5; ++j)
      {
        const Vec3& v3 = pts[static_cast<size_t>(vf.ids[static_cast<size_t>(j)])];
        poly[j] = {v3.x * cell.r + cell.pos.x, v3.y * cell.r + cell.pos.y};
        cent = cent + poly[j];
      }
      cent = cent * 0.2f;

      cv.GradFill(poly, 5, {cell.pos.x, cell.pos.y - cell.r},
                  {cell.pos.x + 0.54f * cell.r, cell.pos.y + 0.84f * cell.r}, high, Mix(col, high, 0.51f),
                  Mix(kInkDeep, col, 0.69f), 1.f);
      cv.Stroke(poly, 5, Mix(bright, kPearl, std::min(1.f, spec3 + 0.35f * a)), 0.21f + 0.019f * cell.r,
                0.28f + 0.67f * depth, true);

      if (cell.k > 0 && !cv.thumb)
      {
        static constexpr float kRingF[3] = {0.91f, 0.78f, 0.40f};
        Vec2 ring[5];
        for (float f : kRingF)
        {
          for (int j = 0; j < 5; ++j)
            ring[j] = cent + (poly[j] - cent) * f;
          cv.Stroke(ring, 5, bright, 0.11f + 0.007f * cell.r, 0.63f, true);
        }
        const IColor wedgeCols[5] = {bright, kInkDeep, kTeal, kInkDeep, kBrass};
        for (int j = 0; j < 5; ++j)
        {
          const Vec2 tri[3] = {cent, cent + (poly[j] - cent) * 0.77f, cent + (poly[(j + 4) % 5] - cent) * 0.77f};
          cv.Fill(tri, 3, wedgeCols[j], 0.22f);
        }
        for (int j = 0; j < 5; ++j)
          ring[j] = cent + (poly[j] - cent) * 0.29f;
        cv.Fill(ring, 5, bright, 0.68f);
      }
    }
    if (live && cell.pos.z > 38.f && cell.k == 0 && a > 0.02f)
      cv.Flare({cell.pos.x, cell.pos.y - cell.r * 0.7f}, 0.8f * a, kPearl, a, true);
  }

  if (!cv.thumb)
  {
    const float dist = 44.f * (1.246f + 0.091f * L + 0.107f * d.At(m, 1.f / 30.f));
    for (const Vec3& ax : axes)
    {
      if (ax.z > 0.17f)
        cv.Flare({ax.x * dist, ax.y * dist}, 0.73f + 1.47f * d.pick, kGold, 0.82f, live && d.pick > 0.05f);
    }
  }
}
} // namespace pyrite_detail

inline void DrawCustomPyrite(IGraphics& g, const IRECT& rect)
{
  pyrite_detail::DrawPyriteBackdrop(g, rect);
  const ArtMotion rest = RestMotion(0u);
  pyrite_detail::DrawPyriteForeground(g, rect, customfractal::FractalDrive{}, rest, false);
}

class CustomPyriteAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomPyrite(g, r); });
    if (!mBackdrop.Ok(g))
      mBackdrop.Build(g, owner, r, [&] { pyrite_detail::DrawPyriteBackdrop(g, r); });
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
    pyrite_detail::DrawPyriteForeground(g, r, d, m, true);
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

inline std::unique_ptr<ArtAnimator> MakeCustomPyriteAnimator()
{
  return std::make_unique<CustomPyriteAnimator>();
}
} // namespace volumart::art
