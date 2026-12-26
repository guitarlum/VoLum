#pragma once

// Plain geometry shared by BUILD's star map and signal line. No IGraphics, so the
// layout headers that use it stay testable on their own.

#include <algorithm>

namespace volum::geom
{

struct Pt
{
  float x = 0.f;
  float y = 0.f;
};

struct Box
{
  float L = 0.f;
  float T = 0.f;
  float R = 0.f;
  float B = 0.f;

  float W() const { return R - L; }
  float H() const { return B - T; }
  float MW() const { return (L + R) * 0.5f; }
  float MH() const { return (T + B) * 0.5f; }
  bool Contains(float x, float y) const { return x >= L && x < R && y >= T && y < B; }
  bool Overlaps(const Box& o) const { return L < o.R && o.L < R && T < o.B && o.T < B; }
  Box Padded(float by) const { return {L - by, T - by, R + by, B + by}; }

  template <typename TargetRect>
  TargetRect As() const
  {
    return TargetRect(L, T, R, B);
  }
};

inline float Lerp(float a, float b, float t)
{
  return a + (b - a) * t;
}

inline float EaseOut(float t)
{
  const float u = 1.f - std::clamp(t, 0.f, 1.f);
  return 1.f - u * u * u;
}

} // namespace volum::geom
