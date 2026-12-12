#pragma once

#include "VoLumArtRibbons.h"

namespace volumart::art
{
namespace ribbons
{
struct Firebird : Field
{
  using Field::Field;
  // Sunset orange and magenta, Lichtlaerm ember and Soldano's hot highlights.
  const IColor orange{255, 233, 138, 90}, magenta{255, 201, 74, 140}, ember{255, 178, 74, 34};
  const IColor cream{255, 255, 246, 214}, ink{255, 7, 8, 12};

  void Burst(float pick) const
  {
    Sky(magenta, kGoldHi);
    if (!detail)
      return;
    Bloom(g, 480, 426, 390, ember, .28f + .35f * level);
    for (float radius : {231.f, 255.f, 307.f})
      g.DrawCircle(WithA(orange, .43f), 480, 426, radius, nullptr, 1.8f);
    for (int i = 0; i < 100; ++i)
    {
      const Point ray = Direction(6.2831853f * i / 100);
      const float length =
        (i % 5 ? 12.f : 80.f) + 14 * std::sin(i * 17 + phase * 2) + level * (18 + 17 * std::sin(float(i))) + pick * 22;
      Begin(Point(480, 426) + ray * 259.f);
      To(Point(480, 426) + ray * (263 + length));
    }
    g.PathStroke(WithA(kGoldHi, .42f), 1.6f);
    for (unsigned i = 1; i <= 72; ++i)
    {
      const float age = std::fmod(Hash01(i) + phase * (.16f + .18f * Hash01(i + 100)), 1.f);
      const float x = 73 + 814 * Hash01(i + 200) + 18 * std::sin(age * 7 + i), y = 885 - age * 810;
      const IColor c = WithA(kGoldHi, std::sin(age * 3.14159f));
      if (i % 8 == 0)
        Star({x, y}, 7 + 5 * level, c);
      else
        g.DrawLine(c, x, y, x + 1, y - 6, nullptr, 2.7f);
    }
  }

  // Two tapered vanes share a curved shaft. Grow a second generation only
  // from the third barb, so the cost per primary is bounded at nine vanes.
  void Plume(const Curve& shaft, float width, int depth, float side, float heat) const
  {
    const Point normal(0, width * side);
    const Point u = shaft.Tangent(.30f) * normal, d = shaft.Tangent(.69f) * normal;
    const Point z = shaft.start, end = shaft.end;
    const Curve leading{z, shaft.a - u * .92f, shaft.b - d * .75f, end};
    const Curve trailing{z, shaft.a + u * 1.32f, shaft.b + d * .42f, end};
    const IColor base = Mix(ink, Mix(magenta, ember, heat), .36f + .46f * heat);
    const IColor mid = Mix(ember, orange, heat + .15f * level);
    const IColor tip = Mix(orange, kGoldHi, heat + .3f * level);
    Band(leading, trailing, Gradient(z, end, base, tip));
    if (!detail)
      return;
    if (width > 12)
    {
      Band(leading, shaft, Gradient(z, end, mid, tip));
      Stroke(leading, Gradient(z, end, mid, cream), width * .065f);
      Stroke(trailing, base, 2);
    }
    Stroke(shaft, Gradient(z, end, kGoldHi, cream), std::max(1.2f, width * .05f));
    if (!depth)
      return;
    for (int j = 0; j < 4; ++j)
    {
      const float t = .15f + .15f * j;
      const Point start = shaft.At(t);
      const Point stop = trailing.At(t + .234f) + shaft.Tangent(t + .234f) * (width * .46f) + d * (.71f - .09f * j);
      const Point h = stop - start;
      Plume({start, start + h * .46f + u * .64f, stop - h * .35f + d * .29f, stop}, width * .24f,
            j == 2 ? depth - 1 : 0, side, heat * .74f);
    }
    if (width > 15)
    {
      for (int j = 0; j < 8; ++j)
      {
        const float t = .12f + j * .079f;
        const Point a = leading.At(t + .02f), b = leading.At(t + .13f);
        Begin(shaft.At(t));
        g.PathQuadraticBezierTo(a.real(), a.imag(), b.real(), b.imag());
      }
      g.PathStroke(WithA(kGoldHi, .67f), 1.3f);
    }
  }

  void Wing(Point axis, float lift, float pick) const
  {
    for (int j = 0; j < 5; ++j)
    {
      const float v = j / 4.f;
      const Point end(480 + (222 - 179 * v) * (1 + .25f * level) + 13 * std::sin(phase * 2 + j),
                      684 + 135 * v - lift * .63f + 19 * std::sin(phase * 2 + v * 4));
      Plume({axis + Point(0, 16), axis + Point(32 + 70 * (1 - v), 124), end + Point(-104 + 165 * v, -75), end},
            28 - 7 * v, 1, -1, .15f + .51f * v);
    }
    for (int j = 7; j >= 0; --j)
    {
      const float v = j / 7.f;
      const float flare = std::sin(phase * 2.2f + v * 5);
      const Point end(480 + 239 + 129 * std::sin(v * 2.35f) + level * (83 - 59 * v) + flare * 10,
                      286 + 364 * v - (192 - 40 * v) * level + flare * 12);
      const Point base = axis + Point(14 + v * 8, 19 - 10 * v);
      const Curve shaft{base, base + Point(155 - 18 * v, -24 + 149 * v), end + Point(-79 - 34 * v, 175 - 171 * v), end};
      Plume(shaft, 39 - 15 * v, 2, 1, .47f - .43f * v);
      if (detail)
      {
        const float q = std::fmod(phase * .55f + .58f - v * .45f, 1.f);
        const Point p = shaft.At(q);
        const float a = std::sin(3.14159f * q);
        Bloom(g, p.real(), p.imag(), 32, kGoldHi, a * a * (.42f + .4f * pick));
        Star(p, 10 + level * 9, WithA(cream, a * a));
      }
    }
    for (int j = 4; j >= 0; --j)
    {
      const float v = j / 4.f;
      const Point end = axis
                        + Point(140 + 78 * std::sin(v * 2.30f) + level * 20,
                                -205 + 289 * v - 74 * level + std::sin(phase * 2 + v * 7) * 14);
      Plume({axis + Point(0, 26), axis + Point(106, 13 + 80 * v), end + Point(-76, 59 - v * 59), end}, 25 - 7 * v, 1, 1,
            .83f - .34f * v);
    }
  }

  void Head(Point axis) const
  {
    const Point top = axis - Point(0, 205);
    for (int i = 0; i < 3; ++i)
    {
      const Point end = top + Point(-133 + 22 * i + std::sin(phase * 1.6f) * 12, -29 - 34 * i);
      Plume({top + Point(0, 4), top + Point(-62, 14), end + Point(19, 76), end}, 20 - 2 * i, 1, -1, .66f);
    }
    const Point breast = axis + Point(0, 87);
    auto silhouette = [&] {
      Begin(breast);
      Bend(axis - Point(96, 14), top + Point(-49, 85), top + Point(-20, 33));
      Bend(top - Point(38, 6), top + Point(-87, 30), top - Point(115, 40));
      Bend(top + Point(-56, 6), top + Point(3, -49), top + Point(42, -4));
      Bend(top + Point(63, -3), top + Point(80, 12), top + Point(82, 36));
      Bend(top + Point(62, 23), top + Point(47, 21), top + Point(33, 29));
      Bend(top + Point(-5, 77), axis + Point(115, -112), breast);
    };
    silhouette();
    g.PathFill(Gradient(top, axis, kGoldHi, ember));
    if (!detail)
      return;
    silhouette();
    g.PathStroke(cream, 3);
    Begin(top + Point(-24, 8));
    Bend(top + Point(6, 12), top + Point(31, 12), top + Point(43, 3));
    To(top + Point(32, 18));
    Bend(top + Point(11, 18), top + Point(2, 27), top + Point(4, 50));
    Bend(top + Point(1, 32), top + Point(-7, 16), top + Point(-24, 8));
    g.PathFill(Mix(ink, ember, .35f));
    g.FillCircle(cream, top.real() + 21, top.imag() + 14, 4);
    for (int j = 0; j < 4; ++j)
      Stroke({top + Point(-19 + 10 * j, 49), top + Point(-67 + 19 * j, 132), axis + Point(-35 + 13 * j, -67),
              axis + Point(0, 63)},
             kGoldHi, 2);
  }

  void Draw(float pick) const
  {
    Burst(pick);
    const float lift = level * 62 + 8 * std::sin(phase * 1.55f);
    const Point axis(480, 535 - lift), tail(480, 856 - lift * .43f);
    for (float side : {1.f, -1.f})
    {
      Stroke({axis, axis + Point(side * 66, 143), tail + Point(side * 18, -99), tail}, orange, 2.6f);
      g.PathTransformSave();
      if (side < 0)
      {
        g.PathTransformTranslate(960, 0);
        g.PathTransformScale(-1, 1);
      }
      Wing(axis, lift, pick);
      g.PathTransformRestore();
    }
    Band({axis, axis + Point(75, 156), tail - Point(28, 159), tail},
         {axis, axis + Point(-75, 156), tail + Point(28, -159), tail}, Gradient(axis, tail, ember, kGoldHi));
    Head(axis);
    for (float side : {1.f, -1.f})
      for (int j = 0; j < 3; ++j)
      {
        const float d = side * (38 + j * 15);
        Plume({axis + Point(0, 116 - j * 36), axis + Point(d, 43 - j * 32), axis + Point(d, -20 - j * 31),
               axis + Point(d * 1.58f, -48 - j * 27)},
              14, 1, side, .88f);
      }
    if (detail)
    {
      g.DrawLine(kGoldHi, 480, 151, 480, 202, nullptr, 2);
      for (Point p : {axis - Point(0, 11), Point(480, 122)})
      {
        const float radius = (p.imag() > 200 ? 41.f : 22.f) * (1 + .29f * level);
        Bloom(g, p.real(), p.imag(), radius * 3, orange, .56f + .35f * pick);
        const Point x(radius * .4f, 0), y(0, radius);
        Begin(p - y);
        To(p + x);
        To(p + y);
        To(p - x);
        g.PathClose();
        g.PathStroke(kGoldHi, 2.6f);
        Star(p, radius * .78f, cream);
      }
    }
  }
};
} // namespace ribbons

inline void DrawFirebird(IGraphics& g, const IRECT& r, const ArtMotion& m)
{
  ribbons::Firebird(g, r, m).Draw(m.pick);
}
} // namespace volumart::art
