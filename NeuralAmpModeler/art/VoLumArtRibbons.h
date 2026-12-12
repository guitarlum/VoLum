#pragma once

#include "VoLumArtCommon.h"
#include "VoLumArtMotion.h"

#include <complex>

namespace volumart::art::ribbons
{
// Multiplication rotates a local offset into the frame of a quill or crest.
using Point = std::complex<float>;
inline Point Direction(float radians)
{
  return {std::cos(radians), std::sin(radians)};
}

struct Curve
{
  Point start, a, b, end;

  Point At(float t) const
  {
    const float u = 1.f - t;
    return start * (u * u * u) + a * (3 * u * u * t) + b * (3 * u * t * t) + end * (t * t * t);
  }

  Point Tangent(float t) const
  {
    const float u = 1.f - t;
    const Point d = (a - start) * (u * u) + (b - a) * (2 * u * t) + (end - b) * (t * t);
    return d / std::max(0.001f, std::abs(d));
  }

  Curve Reverse() const { return {end, b, a, start}; }

  Curve Towards(const Curve& other, float t) const
  {
    const float u = 1.f - t;
    return {start * u + other.start * t, a * u + other.a * t, b * u + other.b * t, end * u + other.end * t};
  }
};

inline IPattern Gradient(Point p, Point q, IColor from, IColor to)
{
  return IPattern::CreateLinearGradient(p.real(), p.imag(), q.real(), q.imag(), {{from, 0.f}, {to, 1.f}});
}

// A common 960 x 894 field keeps the moon round and both wings in view even
// in a narrow support lane. The caller owns the clip (IGraphics has no clip stack).
struct Field
{
  IGraphics& g;
  const bool detail;
  const float wake, level, phase, glow;

  Field(IGraphics& graphics, const IRECT& r, const ArtMotion& m)
  : g(graphics)
  , detail(std::min(r.W(), r.H()) > 100.f)
  , wake(m.Wake())
  , level(wake * std::min(1.f, m.energy + 0.23f * m.pick))
  , phase(static_cast<float>(m.clock))
  , glow(m.bloom * m.bloom)
  {
    const float scale = std::min(r.W() / 960.f, r.H() / 894.f);
    g.PathTransformSave();
    g.PathTransformTranslate(r.MW() - 480.f * scale, r.MH() - 447.f * scale);
    g.PathTransformScale(scale);
  }

  ~Field() { g.PathTransformRestore(); }

  // The clock survives silence. Fade the displacement, not the clock itself:
  // scaling elapsed time would race through every previous note on attack.
  float Drift(float rate, float offset = 0.f) const
  {
    const float live = std::sin(phase * rate + offset);
    return wake == 1.f ? live : (1.f - wake) * std::sin(offset) + wake * live;
  }

  // Particle ages wrap, so crossfade the two populations instead of
  // interpolating positions across a wrap.
  template <class Paint>
  void Particles(float start, float rate, Paint paint) const
  {
    if (wake < 1.f)
      paint(start, 1.f - wake);
    if (wake > 0.f)
      paint(std::fmod(start + phase * rate, 1.f), wake);
  }

  void Begin(Point p) const { g.PathMoveTo(p.real(), p.imag()); }
  void To(Point p) const { g.PathLineTo(p.real(), p.imag()); }
  void Bend(Point a, Point b, Point end) const
  {
    g.PathCubicBezierTo(a.real(), a.imag(), b.real(), b.imag(), end.real(), end.imag());
  }
  void Follow(const Curve& c) const { Bend(c.a, c.b, c.end); }
  void Stroke(const Curve& c, const IPattern& ink, float width) const
  {
    Begin(c.start);
    Follow(c);
    g.PathStroke(ink, width);
  }
  void Band(const Curve& c, const Curve& d, const IPattern& ink) const
  {
    Begin(c.start);
    Follow(c);
    To(d.end);
    Follow(d.Reverse());
    g.PathClose();
    g.PathFill(ink);
  }
  void Star(Point p, float r, const IColor& ink) const
  {
    const Point x(r * 0.58f, 0), y(0, r);
    Begin(p - y);
    for (Point v : {x, y, -x, -y})
      g.PathQuadraticBezierTo(p.real(), p.imag(), (p + v).real(), (p + v).imag());
    g.PathFill(ink);
  }
  void Sky(const IColor& tint, const IColor& light) const
  {
    if (!detail)
      return;
    Bloom(g, 480, 445, 480, tint, 0.21f + 0.15f * level + glow * .3f);
    for (unsigned i = 1; i <= 90; ++i)
    {
      const Point p(960 * Hash01(i), 885 * Hash01(i + 100));
      const auto c = WithA(light, 0.36f + 0.25f * Drift(1.9f, i * 42.f));
      if (i % 12 == 0)
        Star(p, 7, c);
      else
        g.FillCircle(c, p.real(), p.imag(), 1.5f);
    }
  }
};
} // namespace volumart::art::ribbons
