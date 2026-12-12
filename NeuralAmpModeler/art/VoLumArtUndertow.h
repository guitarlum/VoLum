#pragma once

#include "VoLumArtRibbons.h"

namespace volumart::art
{
namespace ribbons
{
struct Undertow : Field
{
  // Soldano ink, TriAmp blue and Bad Cat highlights.
  const IColor ink{255, 10, 20, 28}, blue{255, 60, 120, 150}, ice{255, 220, 248, 252};
  const IColor bright, dim;
  const float margin;

  Undertow(IGraphics& graphics, const IRECT& r, const IColor& hi, const IColor& lo, const ArtMotion& m)
  : Field(graphics, r, m)
  , bright(hi)
  , dim(lo)
  , margin(detail ? std::max(0.f, 447.f * r.W() / std::max(1.f, r.H()) - 480.f) : 0.f)
  {
  }

  void Horizon() const
  {
    Sky(blue, bright);
    if (detail)
    {
      Bloom(g, 516, 474, 160, kGoldHi, 0.22f + level * 0.15f);
      for (float radius : {70.f, 78.f, 104.f})
        g.DrawCircle(WithA(kGold, 0.5f), 516, 474, radius, nullptr, 1.6f);
      Point last;
      for (int i = 0; i < 6; ++i)
      {
        const Point p(706 + 42 * i, 125 + 41 * std::sin(i + phase * 0.14f));
        if (i)
          g.DrawLine(WithA(kGold, 0.5f), last.real(), last.imag(), p.real(), p.imag(), nullptr, 1.5f);
        Star(p, i % 2 ? 9 : 5, kGoldHi);
        last = p;
      }
      for (int j = 0; j < 3; ++j)
      {
        const int extra = 16 * static_cast<int>(std::ceil(margin / 16));
        Begin({-margin, 680});
        for (int x = -extra; x <= 960 + extra; x += 16)
        {
          const float peak = (x - 932 + 60 * j) / 81.f;
          To({float(x),
              584 + 22 * j + 21 * std::sin(x * .016f + j * 3) + 9 * Noise1(x * .09f, j) - 64 * std::exp(-peak * peak)});
        }
        To({960 + margin, 680});
        g.PathFill(Mix(ink, blue, 0.46f - 0.16f * j));
      }
      g.PathRect(IRECT(-margin, 643, 960 + margin, 894));
      g.PathFill(Gradient({0, 643}, {0, 820}, Mix(ink, blue, .72f), ink));
      g.DrawLine(kGold, 300, 643, 960 + margin, 643, nullptr, 2);
      for (unsigned i = 1; i <= 60; ++i)
      {
        const float h = Hash01(i) * Hash01(i) * 130;
        const float x = 512 + (Hash01(i + 80) - .5f) * (95 + h) + 7 * std::sin(phase * 3 + i);
        g.DrawLine(WithA(kGoldHi, 0.6f), x, 645 + h, x + 4 + 23 * Hash01(i + 160), 645 + h, nullptr, 2);
      }
    }
    Begin({506, 428});
    Bend({473, 473}, {525, 510}, {562, 475});
    Bend({559, 533}, {474, 536}, {469, 479});
    Bend({467, 450}, {484, 431}, {506, 428});
    g.PathFill(Gradient({516, 428}, {516, 524}, kGoldHi, kGold));
    Star({530, 454}, 15 + 6 * level, ice);
  }

  void Breaker(Point root, Point axis, float size, int depth, float seed) const
  {
    const float wave = std::sin(phase * 2.2f + seed);
    const Point d = axis * size;
    const Point tip = root + d * Point(.97f, -.18f - .12f * level + .06f * wave);
    const Point start = root + d * Point(-.42f, -.04f);
    const Curve outer{start, root + d * Point(.41f, -.05f), root + d * Point(.73f, -.89f - .12f * level), tip};
    const Curve inner{start, root + d * Point(.59f, .24f), root + d * Point(.75f, -.49f), tip};
    Band(outer, inner, Gradient(start, tip, blue, Mix(bright, ice, .48f + .32f * level)));
    Stroke(outer, ice, size * .037f);
    if (depth > 0)
    {
      Stroke(outer.Towards(inner, .43f), bright, size * .02f);
      Breaker(outer.At(.46f), outer.Tangent(.46f) * Direction(.10f), size * .44f, depth - 1, seed * 3);
      Breaker(outer.At(.70f), outer.Tangent(.70f) * Direction(.36f), size * .34f, depth - 1, seed * 3 + 1);
    }
    const Point curl = d * Direction(.2f * wave + .28f * level);
    const Point end = tip + curl * Point(-.07f, .20f);
    Begin(tip);
    Bend(tip + curl * Point(.175f, .25f), tip + curl * Point(-.16f, .43f), tip + curl * Point(-.175f, .21f));
    Bend(tip + curl * Point(-.185f, .055f), tip + curl * Point(.03f, .09f), end);
    g.PathStroke(ice, std::max(2.f, size * .056f));
    g.FillCircle(ice, end.real(), end.imag(), size * .044f);
    const Point spray = tip + curl * Point(.19f, -.18f - .21f * level);
    g.FillCircle(kGoldHi, spray.real(), spray.imag(), size * .042f);
  }

  // Continue the surf to the edges of wide mono panels without stretching
  // the central curl. Keep the same tangents where the extensions meet it.
  void Surf(const Curve& c) const
  {
    if (margin > 120)
    {
      Begin({-std::max(480.f, margin), c.start.imag() - 30});
      Bend(c.start + Point(-220, 40), c.start + (c.start - c.a) * .25f, c.start);
    }
    else
      Begin(c.start);
    Follow(c);
    if (margin > 90)
      Bend(c.end + (c.end - c.b) * .19f, c.end + Point(230, -40), {960 + std::max(480.f, margin), c.end.imag() + 60});
  }

  void Draw(float pick) const
  {
    Horizon();
    const float lift = level * 90 + 12 * std::sin(phase * 1.35f);
    const float shift = level * 72 + 17 * std::sin(phase * 1.4f);
    const Point crest(507 + shift, 254 - lift), root(464 + shift * .57f, 387 - lift * .59f);
    const Point fall = crest + Point(143 + 21 * level, 173 + lift * .38f + std::sin(phase * 2) * 20);
    const Curve top{{-70, 661}, {213, 613 - lift * .9f}, crest + Point(-327, 19), crest};
    const Curve inside{{666, 806}, {276, 812}, root + Point(-239, 81), root};
    const Curve lip{crest, crest + Point(129, 0), fall + Point(99, -98), fall};
    const Curve under{root, root + Point(111, -39), fall - Point(43, 74), fall};
    Begin(top.start);
    Follow(top);
    Follow(lip);
    Follow(under.Reverse());
    Follow(inside.Reverse());
    To({800, 921});
    To({-90, 921});
    g.PathFill(Gradient(crest, {325, 785}, blue, ink));

    const int lines = detail ? 40 : 6;
    for (int i = 0; i < lines; ++i)
    {
      const float u = float(i) / lines;
      const float k = std::pow(u, 1.48f);
      const Curve back = top.Towards(inside, k), front = lip.Towards(under, k);
      if (i % 5 == 0)
      {
        const float next = std::pow(std::min(1.f, u + 3.f / lines), 1.48f);
        const IColor shade = Mix(ink, dim, .14f + .74f * std::abs(2 * u - 1));
        Band(back, top.Towards(inside, next), Gradient(back.start, back.end, ink, shade));
        Band(front, lip.Towards(under, next), Gradient(front.start, fall, shade, blue));
      }
      const float light = .72f + .27f * std::sin(u * 26 - phase * 3);
      const IColor c = WithA(i == 9 || i == 35 ? kGoldHi : bright, light * (i % 3 ? .44f : .94f));
      const float w = detail ? (i % 5 ? 1.6f : 3.f) : 7.f;
      Stroke(back, c, w);
      Stroke(front, Gradient(front.start, fall, c, ice), w);
      if (detail)
      {
        const float q = std::fmod(Hash01(i) + phase * .28f, 1.f);
        const Point a = back.At(q), b = back.At(q + .01f);
        g.DrawLine(WithA(ice, (.4f + .58f * level) * std::sin(q * 3.14159f)), a.real(), a.imag(), b.real(), b.imag(),
                   nullptr, 3);
      }
    }

    constexpr float positions[] = {
      .14f, .23f, .25f, .39f, .49f, .53f, .685f, .76f, .79f, .94f, 1.18f, 1.43f, 1.67f, 1.82f};
    constexpr float sizes[] = {47, 153, 92, 63, 147, 105, 88, 143, 92, 59, 150, 116, 145, 110};
    for (int i = 0; i < 14; ++i)
    {
      if (!detail && sizes[i] < 110)
        continue;
      const Curve& c = positions[i] < 1 ? top : lip;
      const float u = std::fmod(positions[i], 1.f);
      Breaker(c.At(u), c.Tangent(u) * Direction(.22f + .14f * std::sin(i * 8.f)), sizes[i] * (.91f + .12f * level),
              detail ? (sizes[i] > 120 ? 2 : 1) : 0, float(i));
    }
    if (detail)
    {
      for (int i = 0; i < 4; ++i)
      {
        const float u = .84f - i * .108f;
        Breaker(under.At(u), under.Tangent(u) * Direction(.55f), 89 - 13 * i, 1, 41 + i);
      }
      for (unsigned i = 0; i < 115; ++i)
      {
        const float at = .24f + Hash01(i) * 1.5f, u = std::fmod(at, 1.f);
        const Curve& c = at < 1 ? top : lip;
        const float age = std::fmod(phase * .48f + Hash01(i + 125), 1.f);
        const float height = (25 + 235 * Hash01(i + 250)) * (1 + .36f * level + .25f * pick);
        const Point z = c.At(u) + c.Tangent(u) * Point(age * (8 + 131 * Hash01(i + 375)), age * (120 * age - height));
        const auto color = WithA(i % 4 ? ice : kGoldHi, std::sin(age * 3.14159f));
        if (i % 17 == 0)
          Star(z, 9, color);
        else
          g.FillCircle(color, z.real(), z.imag(), 3.5f - 2 * age);
      }
    }

    for (int i = 0; i < 3; ++i)
    {
      const float q = (i + .5f) * 2.4f, h = 30 * std::sin(phase * 1.6f + q);
      const Curve swell{{-120, 640 + 79 * i + h},
                        {214, 395 + 165 * i - h - lift * .44f},
                        {363, 1092 - 97 * i + h},
                        {1050, 532 + 145 * i - h - 81 * level}};
      Surf(swell);
      To({960 + std::max(480.f, margin), 935});
      To({-std::max(480.f, margin), 935});
      g.PathFill(Gradient({0, 580}, {0, 920}, blue, ink));
      for (int j = 0; j < (detail ? 13 : 1); ++j)
      {
        auto offset = [&](int n) { return Point(0, j * (4 + 2 * std::sin(j * .36f + q + n * 2 + phase))); };
        const Curve thread{swell.start + offset(0), swell.a + offset(1), swell.b + offset(2), swell.end + offset(3)};
        Surf(thread);
        g.PathStroke(
          j == 0 ? ice : (j == 1 && i == 1 ? kGoldHi : WithA(bright, .55f)), detail ? (j % 4 ? 2.f : 3.f) : 8.f);
      }
      if (detail)
        for (float u : {.12f, .17f, .25f, .71f, .818f, .859f})
          if (i == 1 || (i == 0 && u > .5f))
            Breaker(swell.At(u), swell.Tangent(u), 69 + 29 * std::sin(phase + u * 18), 1, 23 * u);
    }
  }
};
} // namespace ribbons

inline void DrawUndertow(IGraphics& g, const IRECT& r, const IColor& bright, const IColor& dim, const ArtMotion& m)
{
  ribbons::Undertow(g, r, bright, dim, m).Draw(m.pick);
}
} // namespace volumart::art
