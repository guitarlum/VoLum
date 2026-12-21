#pragma once

// Shared vector-bench helpers for the eight custom fractal amp faces.
// Keeps the exact VoLum palette, 434:208 / 868:416 composition framing, and
// ArtMotion -> reactive drive mapping so static hero/swatch/thumb rendering
// and live PLAY animation stay in lockstep and return to the exact still on
// silence.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomDrive.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace volumart::art::customfractal
{
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTau = 6.28318530717958647692f;

// Palette shared by the fractal face series (inlay.py / ink.py).
inline const IColor kInk(255, 17, 17, 24);
inline const IColor kInkDeep(255, 11, 13, 21);
inline const IColor kGold(255, 252, 222, 145);
inline const IColor kBrass(255, 193, 139, 70);
inline const IColor kAmber(255, 251, 170, 78);
inline const IColor kCream(255, 255, 247, 210);
inline const IColor kPearl(255, 255, 244, 204);
inline const IColor kWhite(255, 255, 255, 240);
inline const IColor kTeal(255, 91, 196, 196);
inline const IColor kIce(255, 187, 255, 248);
inline const IColor kDeep(255, 27, 68, 78);
inline const IColor kBlue(255, 29, 83, 96);

struct Vec2
{
  float x = 0.f;
  float y = 0.f;
};

inline Vec2 operator+(Vec2 a, Vec2 b)
{
  return {a.x + b.x, a.y + b.y};
}
inline Vec2 operator-(Vec2 a, Vec2 b)
{
  return {a.x - b.x, a.y - b.y};
}
inline Vec2 operator*(Vec2 a, float s)
{
  return {a.x * s, a.y * s};
}
inline Vec2 operator*(float s, Vec2 a)
{
  return {a.x * s, a.y * s};
}

// Complex multiplication (for polar rotations and orthogonal offsets).
inline Vec2 CMul(Vec2 a, Vec2 b)
{
  return {a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x};
}
inline Vec2 Polar(float r, float rad)
{
  return {r * std::cos(rad), r * std::sin(rad)};
}

// Coordinate frame mapping a centred design box [-halfW, halfW] x [-halfH, halfH]
// into `rect`. On tiny square thumbnails (minDim <= 40px) we zoom in on the
// focal core so the motif stays unmistakable at 22x22 in the sidebar.
struct Canvas
{
  IGraphics& g;
  IRECT rect;
  float cx = 0.f;
  float cy = 0.f;
  float scale = 1.f;
  float minDim = 0.f;
  float alphaScale = 1.f;
  bool thumb = false;
  bool swatch = false;

  Canvas(IGraphics& gIn, const IRECT& r, float designW, float designH, float alpha = 1.f)
  : g(gIn)
  , rect(r)
  , cx(r.MW())
  , cy(r.MH())
  , minDim(std::min(r.W(), r.H()))
  , alphaScale(alpha)
  , thumb(minDim <= 40.f)
  , swatch(minDim > 40.f && minDim <= 90.f)
  {
    if (thumb)
    {
      // Zoom onto the central subject on 22-24px square icons (clipped by rect).
      scale = (minDim / designH) * 1.08f;
    }
    else
    {
      scale = std::min(r.W() / designW, r.H() / designH);
    }
  }

  float X(float u) const { return cx + u * scale; }
  float Y(float v) const { return cy + v * scale; }
  float S(float v) const { return v * scale; }
  float StrokeW(float w) const { return std::max(thumb ? 0.70f : 0.28f, w * scale); }

  IColor Col(const IColor& c, float a = 1.f) const { return WithA(c, std::clamp(a * alphaScale, 0.f, 1.f)); }

  void Line(Vec2 p0, Vec2 p1, const IColor& c, float w = 1.f, float a = 1.f, const IBlend* blend = nullptr) const
  {
    const float aa = a * alphaScale;
    if (aa <= 0.002f)
      return;
    g.DrawLine(WithA(c, std::clamp(aa, 0.f, 1.f)), X(p0.x), Y(p0.y), X(p1.x), Y(p1.y), blend, StrokeW(w));
  }

  void Stroke(const Vec2* pts, int n, const IColor& c, float w = 1.f, float a = 1.f, bool close = false,
              const IBlend* blend = nullptr) const
  {
    const float aa = a * alphaScale;
    if (n < 2 || aa <= 0.002f)
      return;
    g.PathClear();
    g.PathMoveTo(X(pts[0].x), Y(pts[0].y));
    for (int i = 1; i < n; ++i)
      g.PathLineTo(X(pts[i].x), Y(pts[i].y));
    if (close)
      g.PathClose();
    g.PathStroke(WithA(c, std::clamp(aa, 0.f, 1.f)), StrokeW(w), RoundStroke(), blend);
  }

  void Fill(const Vec2* pts, int n, const IColor& c, float a = 1.f, const IBlend* blend = nullptr) const
  {
    const float aa = a * alphaScale;
    if (n < 3 || aa <= 0.002f)
      return;
    g.PathClear();
    g.PathMoveTo(X(pts[0].x), Y(pts[0].y));
    for (int i = 1; i < n; ++i)
      g.PathLineTo(X(pts[i].x), Y(pts[i].y));
    g.PathClose();
    g.PathFill(WithA(c, std::clamp(aa, 0.f, 1.f)), IFillOptions(), blend);
  }

  void GradFill(const Vec2* pts, int n, Vec2 start, Vec2 end, const IColor& c0, const IColor& c1, const IColor& c2,
                float a = 1.f, const IBlend* blend = nullptr) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    if (n < 3 || aa <= 0.002f)
      return;
    g.PathClear();
    g.PathMoveTo(X(pts[0].x), Y(pts[0].y));
    for (int i = 1; i < n; ++i)
      g.PathLineTo(X(pts[i].x), Y(pts[i].y));
    g.PathClose();
    g.PathFill(IPattern::CreateLinearGradient(X(start.x), Y(start.y), X(end.x), Y(end.y),
                                              {{WithA(c0, aa), 0.f}, {WithA(c1, aa), 0.5f}, {WithA(c2, aa), 1.f}}),
               IFillOptions(), blend);
  }

  void GradFill2(const Vec2* pts, int n, Vec2 start, Vec2 end, const IColor& c0, const IColor& c1, float a = 1.f,
                 const IBlend* blend = nullptr) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    if (n < 3 || aa <= 0.002f)
      return;
    g.PathClear();
    g.PathMoveTo(X(pts[0].x), Y(pts[0].y));
    for (int i = 1; i < n; ++i)
      g.PathLineTo(X(pts[i].x), Y(pts[i].y));
    g.PathClose();
    g.PathFill(IPattern::CreateLinearGradient(
                 X(start.x), Y(start.y), X(end.x), Y(end.y), {{WithA(c0, aa), 0.f}, {WithA(c1, aa), 1.f}}),
               IFillOptions(), blend);
  }

  void GradStroke(const Vec2* pts, int n, Vec2 start, Vec2 end, const IColor& c0, const IColor& c1, const IColor& c2,
                  float w, float a = 1.f, const IBlend* blend = nullptr) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    if (n < 2 || aa <= 0.002f)
      return;
    g.PathClear();
    g.PathMoveTo(X(pts[0].x), Y(pts[0].y));
    for (int i = 1; i < n; ++i)
      g.PathLineTo(X(pts[i].x), Y(pts[i].y));
    g.PathStroke(IPattern::CreateLinearGradient(X(start.x), Y(start.y), X(end.x), Y(end.y),
                                                {{WithA(c0, aa), 0.f}, {WithA(c1, aa), 0.5f}, {WithA(c2, aa), 1.f}}),
                 StrokeW(w), RoundStroke(), blend);
  }

  void Dot(Vec2 p, float r, const IColor& c, float a = 1.f, float strokeW = 0.f, const IBlend* blend = nullptr) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    if (aa <= 0.002f)
      return;
    const float rr = std::max(0.45f, S(r));
    if (strokeW > 0.f)
      g.DrawCircle(WithA(c, aa), X(p.x), Y(p.y), rr, blend, StrokeW(strokeW));
    else
      g.FillCircle(WithA(c, aa), X(p.x), Y(p.y), rr, blend);
  }

  void Haze(Vec2 p, float r, const IColor& c, float a, float ratioY = 1.f, bool additive = false) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    const float rr = S(r);
    if (rr <= 0.5f || aa <= 0.002f)
      return;
    const IBlend add(EBlend::Add, 1.f);
    const IBlend* blend = additive ? &add : nullptr;
    const IPattern pat = IPattern::CreateRadialGradient(
      0.f, 0.f, rr,
      {{WithA(c, aa), 0.f}, {WithA(c, aa * 0.55f), 0.30f}, {WithA(c, aa * 0.20f), 0.60f}, {WithA(c, 0.f), 1.f}});
    g.PathTransformSave();
    IMatrix m;
    m.Translate(X(p.x), Y(p.y));
    if (ratioY != 1.f)
      m.Scale(1.f, ratioY);
    g.PathTransformMatrix(m);
    g.PathClear();
    g.PathCircle(0.f, 0.f, rr);
    g.PathFill(pat, IFillOptions(), blend);
    g.PathTransformRestore();
  }

  // Four-point diamond star (inlay.py `star`).
  void Star4(Vec2 p, float r, const IColor& c = kGold, float a = 1.f, float twist = 0.f, bool additive = false) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    if (r <= 0.f || aa <= 0.002f)
      return;
    const IBlend add(EBlend::Add, 1.f);
    const IBlend* blend = additive ? &add : nullptr;
    const Vec2 ray = Polar(r, twist);
    static constexpr Vec2 kK[8] = {{1.f, 0.f},  {0.13f, 0.13f},   {0.f, 1.f},  {-0.13f, 0.13f},
                                   {-1.f, 0.f}, {-0.13f, -0.13f}, {0.f, -1.f}, {0.13f, -0.13f}};
    Vec2 pts[8];
    for (int i = 0; i < 8; ++i)
      pts[i] = p + CMul(ray, kK[i]);
    Fill(pts, 8, c, a, blend);
    Dot(p, 0.145f * r, kCream, a, 0.f, blend);
  }

  // Horizontal anamorphic flare (ink.py `flare`).
  void Flare(Vec2 p, float r, const IColor& c = kGold, float a = 1.f, bool additive = false) const
  {
    const float aa = std::clamp(a * alphaScale, 0.f, 1.f);
    if (r <= 0.f || aa <= 0.002f)
      return;
    const IBlend add(EBlend::Add, 1.f);
    const IBlend* blend = additive ? &add : nullptr;
    Haze(p, r * 7.f, c, 0.24f * a, 1.f, additive);
    Haze(p, r * 4.f, c, 0.36f * a, 1.f, additive);
    const Vec2 pts[8] = {{p.x - r * 6.f, p.y},  {p.x - r * 0.5f, p.y - r * 0.36f},
                         {p.x, p.y - r * 2.8f}, {p.x + r * 0.5f, p.y - r * 0.36f},
                         {p.x + r * 6.f, p.y},  {p.x + r * 0.5f, p.y + r * 0.36f},
                         {p.x, p.y + r * 2.8f}, {p.x - r * 0.5f, p.y + r * 0.36f}};
    Fill(pts, 8, c, a * 0.79f, blend);
    Dot(p, r * 0.8f, kWhite, a, 0.f, blend);
  }

  void Lozenge(float x, float y, float w, float h, const IColor& c = kGold, float a = 1.f,
               const IBlend* blend = nullptr) const
  {
    const Vec2 pts[4] = {{x - w, y}, {x, y - h}, {x + w, y}, {x, y + h}};
    Fill(pts, 4, c, a, blend);
  }

  // Subtle deterministic starfield dust (skipped on tiny thumbnails).
  void DustField(unsigned seed, int count, float halfW, float halfH, float maxY = 1e9f, float lift = 0.f) const
  {
    if (thumb)
      return;
    const int n = swatch ? count / 3 : count;
    unsigned s = seed;
    for (int i = 0; i < n; ++i)
    {
      const float ux = Frand(s);
      const float uy = Frand(s);
      const float ur = Frand(s);
      const float ua = Frand(s);
      const float x = (ux - 0.5f) * 2.f * halfW;
      const float y = (uy - 0.5f) * 2.f * halfH;
      if (y > maxY)
        continue;
      const float r = 0.32f + ur * ur * ur * ur * 1.12f;
      const IColor& col = (ux > 0.5f) ? kGold : kTeal;
      Dot({x, y}, r, col, 0.08f + (0.36f + 0.25f * lift) * ua);
    }
  }
};
} // namespace volumart::art::customfractal
