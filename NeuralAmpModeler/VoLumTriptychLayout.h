#pragma once

#include "VoLumTriptychState.h"

namespace volum::triptych_layout
{
struct Rect
{
  float L = 0.f;
  float T = 0.f;
  float R = 0.f;
  float B = 0.f;

  Rect() = default;
  Rect(float left, float top, float right, float bottom)
  : L(left)
  , T(top)
  , R(right)
  , B(bottom)
  {
  }

  float W() const { return R - L; }
  float H() const { return B - T; }
  float MW() const { return (L + R) / 2.f; }
  float MH() const { return (T + B) / 2.f; }

  template <typename TargetRect>
  TargetRect As() const
  {
    return TargetRect(L, T, R, B);
  }
};

inline Rect Strip(int i)
{
  const float l = 10.f + i * 97.f + (i >= 4 ? 12.f : 0.f);
  return {l, 356.f, l + 93.f, 568.f};
}
inline Rect Card(int i)
{
  auto r = Strip(i);
  r.B = 417.f;
  return r;
}
inline Rect Row(int i, int row)
{
  const auto r = Strip(i);
  const float top = row < 0 ? 419.f : 442.f + row * 20.f;
  return {r.L + 4.f, top, r.R - 4.f, top + (row < 0 ? 21.f : 19.f)};
}
} // namespace volum::triptych_layout
