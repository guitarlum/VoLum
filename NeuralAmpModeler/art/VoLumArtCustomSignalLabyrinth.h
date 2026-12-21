#pragma once

// Custom amp face: Signal Labyrinth.
// Order-4 chamfered space-filling Hilbert curve framed in an octagonal brass
// cartouche, layered over an order-2 teal scaffold and offset teal ghost echo.
// Signal level glides current bands along the continuous path; each pick
// launches dual spark packets racing outward from the midpoint. Returns to its
// exact rest still on silence.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomHarmonic.h"
#include "VoLumArtHarmonicMath.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace volumart::art
{
namespace labyrinth_detail
{
using namespace harmonicdraw;

inline const harmonic::HilbertData& CachedData()
{
  static const harmonic::HilbertData kData = harmonic::BuildHilbertData();
  return kData;
}

inline void DrawOctagon(IGraphics& g, float cx, float cy, float rad, const IColor& col, float lw, float al)
{
  const float k = rad * 0.19f;
  g.PathClear();
  g.PathMoveTo(cx - rad + k, cy - rad);
  g.PathLineTo(cx + rad - k, cy - rad);
  g.PathLineTo(cx + rad, cy - rad + k);
  g.PathLineTo(cx + rad, cy + rad - k);
  g.PathLineTo(cx + rad - k, cy + rad);
  g.PathLineTo(cx - rad + k, cy + rad);
  g.PathLineTo(cx - rad, cy + rad - k);
  g.PathLineTo(cx - rad, cy - rad + k);
  g.PathClose();
  g.PathStroke(WithA(col, std::clamp(al, 0.f, 1.f)), lw, RoundStroke());
}

inline void BuildCurvePath(IGraphics& g, const std::vector<harmonic::Pt2>& pts, float cx, float cy, float ox, float oy,
                           float scale, size_t i0, size_t i1)
{
  g.PathClear();
  for (size_t i = i0; i <= i1; ++i)
  {
    const float px = cx + ox + pts[i].x * scale;
    const float py = cy + oy + pts[i].y * scale;
    if (i == i0)
      g.PathMoveTo(px, py);
    else
      g.PathLineTo(px, py);
  }
}

inline void DrawSignalLabyrinthScene(IGraphics& g, const IRECT& rect, const ArtMotion& m)
{
  const float cx = rect.MW();
  const float cy = rect.MH();
  const float minDim = std::min(rect.W(), rect.H());
  const float S = minDim * 0.375f;
  if (S <= 1.f)
    return;

  const bool thumb = minDim <= 40.f;
  const bool compact = minDim <= 95.f;
  const float sc = ScaleFromRadius(minDim * 0.445f);
  const auto& data = CachedData();

  const bool isRest = m.IsRest();
  const float E = isRest ? 0.f : m.energy;
  const float P = isRest ? 0.f : m.pick;
  const float t = static_cast<float>(m.clock);
  const auto pulses = harmonic::ExtractPickPulses(m, 0.92f, 1.35f);

  if (!thumb)
  {
    DrawBloom(g, cx, cy, S * 1.48f, kGold, 0.08f + 0.09f * E + 0.09f * P);
    DrawBloom(g, cx, cy, S * 1.18f, kTeal, 0.06f + 0.07f * E);
    if (!compact)
      DrawDust(g, cx, cy, rect.W() * 0.44f, rect.H() * 0.44f, 28, 707u, E, sc);
  }

  // Octagonal Art Deco brass cartouche frame.
  if (!thumb)
    DrawOctagon(g, cx, cy, S * 1.19f, kBrass, LineW(1.0f, sc, false), 0.34f + 0.24f * E);
  DrawOctagon(g, cx, cy, S * 1.13f, kGold, LineW(1.5f, sc, thumb), 0.58f + 0.26f * E + 0.25f * P);

  // Underlying Order-2 teal harmonic scaffold.
  if (!data.coarseCurve.empty())
  {
    BuildCurvePath(g, data.coarseCurve, cx, cy, 0.f, 0.f, S * 0.98f, 0, data.coarseCurve.size() - 1);
    StrokeGlowCurrentPath(
      g, kTeal, kTealMid, LineW(2.2f, sc, thumb), thumb ? 0.f : 5.0f * sc, 0.16f + 0.16f * E, 0.32f + 0.25f * E);
  }

  // Offset teal ghost echo of the full Order-4 Hilbert trace.
  const auto& pts = data.mainCurve;
  if (!pts.empty())
  {
    if (!thumb)
    {
      const float echoOff = (2.6f + 2.2f * E + 2.0f * P) * sc;
      BuildCurvePath(g, pts, cx, cy, echoOff, echoOff, S * 0.96f, 0, pts.size() - 1);
      StrokeGlowCurrentPath(
        g, kTeal, kTealHi, LineW(0.95f, sc, false), 2.2f * sc, 0.14f + 0.16f * E, 0.44f + 0.24f * E);
    }

    // Primary crisp gold Order-4 chamfered Hilbert fractal circuit.
    BuildCurvePath(g, pts, cx, cy, 0.f, 0.f, S * 0.96f, 0, pts.size() - 1);
    StrokeGlowCurrentPath(g, kGold, kGoldHi, LineW(1.45f, sc, thumb), thumb ? 0.f : (3.8f + 2.5f * E) * sc,
                          0.22f + 0.20f * E, 0.86f + 0.12f * E);

    // Live harmonic signal bands & pick spark packets racing along the 1D curve.
    const size_t N = pts.size();
    if (!isRest && N >= 2)
    {
      const IBlend add(EBlend::Add, 1.f);
      if (E > 0.02f)
      {
        for (int b = 0; b < 3; ++b)
        {
          const float rawHead = t * 0.22f + static_cast<float>(b) / 3.f;
          const float head = rawHead - std::floor(rawHead);
          const float span = 0.095f;
          const int idx0 = std::max(0, static_cast<int>(std::floor((head - span) * static_cast<float>(N))));
          const int idx1 =
            std::min(static_cast<int>(N) - 1, static_cast<int>(std::floor(head * static_cast<float>(N))));
          if (idx1 > idx0)
          {
            BuildCurvePath(g, pts, cx, cy, 0.f, 0.f, S * 0.96f, static_cast<size_t>(idx0), static_cast<size_t>(idx1));
            StrokeGlowCurrentPath(g, (b % 2 == 0) ? kGoldHi : kTealHi, kCreamBright, LineW(1.6f, sc, false),
                                  LineW(2.6f, sc, false), 0.45f * E, 0.72f * E, &add);
          }
        }
      }

      // Each pick injects dual blazing packets racing outward from the midpoint.
      for (int pi = 0; pi < pulses.count; ++pi)
      {
        const auto& pl = pulses.items[static_cast<size_t>(pi)];
        const float dist = std::clamp(pl.u * 0.54f, 0.f, 0.50f);
        for (int dir : {-1, 1})
        {
          const float centerFrac = 0.5f + static_cast<float>(dir) * dist;
          const float tail = 0.075f;
          const float aF = std::clamp(centerFrac - static_cast<float>(dir) * tail, 0.f, 1.f);
          const float bF = std::clamp(centerFrac, 0.f, 1.f);
          const size_t i0 = static_cast<size_t>(std::floor(std::min(aF, bF) * static_cast<float>(N - 1)));
          const size_t i1 = static_cast<size_t>(std::floor(std::max(aF, bF) * static_cast<float>(N - 1)));
          if (i1 > i0)
          {
            BuildCurvePath(g, pts, cx, cy, 0.f, 0.f, S * 0.96f, i0, i1);
            StrokeGlowCurrentPath(g, kGoldHi, kCreamBright, LineW(2.0f, sc, false), LineW(4.5f, sc, false),
                                  0.55f * pl.env, 0.95f * pl.env, &add);
            const auto& headPt = pts[(dir > 0) ? i1 : i0];
            DrawGlowDot(g, cx + headPt.x * S * 0.96f, cy + headPt.y * S * 0.96f, std::max(1.2f, 3.0f * sc), kGoldHi,
                        kCreamBright, 7.5f * sc, pl.env, &add);
          }
        }
      }
    }

    // Start & end terminal jewel studs.
    if (!thumb)
    {
      for (const auto& endPt : {pts.front(), pts.back()})
      {
        DrawGlowDot(g, cx + endPt.x * S * 0.96f, cy + endPt.y * S * 0.96f, std::max(1.0f, (2.4f + 0.9f * P) * sc),
                    kGold, kCreamBright, (4.5f + 4.f * P) * sc, 0.9f);
      }
    }
  }

  // 4 quadrant diamond junction nodes + center jewel.
  const harmonic::Pt2 nodes[] = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}, {0.f, 0.f}};
  for (const auto& q : nodes)
  {
    const bool isCenter = (q.x == 0.f && q.y == 0.f);
    if (thumb && !isCenter)
      continue;
    const float px = cx + q.x * S * 0.96f;
    const float py = cy + q.y * S * 0.96f;
    const float d = std::max(1.8f, (isCenter ? 6.5f : 4.5f) * sc);
    g.PathClear();
    g.PathMoveTo(px, py - d);
    g.PathLineTo(px + d, py);
    g.PathLineTo(px, py + d);
    g.PathLineTo(px - d, py);
    g.PathClose();
    IFillOptions fillKeep;
    fillKeep.mPreserve = true;
    g.PathFill(WithA(kWell, 0.95f), fillKeep);
    g.PathStroke(WithA(isCenter ? kGoldHi : kTealHi, 0.85f), LineW(1.2f, sc, thumb), RoundStroke());
    DrawGlowDot(g, px, py, std::max(0.8f, (isCenter ? (2.2f + 1.2f * P) : 1.5f) * sc), isCenter ? kGold : kTeal,
                kCreamBright, ((isCenter ? 5.f : 3.f) + 5.f * P) * sc, 0.9f);
  }
}
} // namespace labyrinth_detail

inline void DrawCustomSignalLabyrinth(IGraphics& g, const IRECT& rect)
{
  labyrinth_detail::DrawSignalLabyrinthScene(g, rect, RestMotion(103u));
}

class CustomSignalLabyrinthAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomSignalLabyrinth(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.DrawLit(g, r, m.bloom);
      return;
    }
    labyrinth_detail::DrawSignalLabyrinthScene(g, r, m);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  ArtLayer mFull;
};

inline std::unique_ptr<ArtAnimator> MakeCustomSignalLabyrinthAnimator()
{
  return std::make_unique<CustomSignalLabyrinthAnimator>();
}
} // namespace volumart::art
