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
  bool Contains(float x, float y) const { return x >= L && x < R && y >= T && y < B; }

  template <typename TargetRect>
  TargetRect As() const
  {
    return TargetRect(L, T, R, B);
  }
};

inline Rect Strip(int i)
{
  const float l = 10.f + (i % 4) * 198.f;
  const float t = i < 4 ? 340.f : 466.f;
  return {l, t, l + 190.f, t + 102.f};
}
inline Rect Card(int i)
{
  const auto r = Strip(i);
  return {r.L + 2, r.T + 2, r.L + 44, r.B - 2};
}
inline Rect Stomp(int i)
{
  const auto r = Card(i);
  return {r.L, r.B - 43, r.R, r.B};
}
// -1 is the mode/capture. Pitch has a fifth position in Octaver, so
// it shares the six-position plate; Comp has four wider controls.
inline Rect Row(int i, int row)
{
  const auto r = Strip(i);
  if (row < 0)
    return {r.L + 71, r.T + 3, r.R - 4, r.T + 25};
  const int columns = i == 1 ? 2 : 3;
  const float w = 144.f / columns;
  const float l = r.L + 44 + w * (row % columns);
  const float t = r.T + 26 + 37 * (row / columns);
  return {l, t, l + w, t + 36};
}
inline Rect Rail(bool pre)
{
  const float t = Strip(pre ? 0 : 4).T - 23;
  return {10, t, 794, t + 22};
}
inline Rect Lock(bool pre)
{
  const auto r = Rail(pre);
  return {r.L, r.T, r.L + 70, r.B};
}
inline Rect Store(bool pre)
{
  const auto r = Rail(pre);
  return {r.L + 74, r.T, r.L + 140, r.B};
}
inline Rect Window()
{
  return {276, 150, 624, 315};
}
inline Rect Half(bool support)
{
  auto r = Window();
  if (support)
    r.L = r.MW() + 4;
  else
    r.R = r.MW() - 4;
  return r;
}
inline Rect Pan(bool support)
{
  const auto lane = Half(support);
  return {lane.MW() - 50, lane.B - 58, lane.MW() + 50, lane.B - 31};
}
inline Rect Phase()
{
  const auto lane = Half(true);
  return {lane.R - 32, lane.T + 8, lane.R - 8, lane.T + 32};
}
inline Rect DualKey(bool dual)
{
  const auto r = dual ? Half(false) : Window();
  return {r.R - 88, r.T + 6, r.R - 6, r.T + 28};
}
inline Rect Channels()
{
  return {72, 281, 264, 309};
}
inline Rect Speaker(int i)
{
  constexpr int edges[] = {632, 690, 728, 766, 804, 886};
  return {float(edges[i]), 281, float(edges[i + 1] - 2), 309};
}
inline Rect Instrument(int i)
{
  // Input / threshold, three tone drawbars, output
  constexpr int edges[] = {18, 150, 268, 630, 680, 730, 780, 884};
  const int j = i < 2 ? i : i + 1;
  return {float(edges[j]), i == 0 || i == 5 ? 156.f : 180.f, float(edges[j + 1] - 2), 275};
}
inline Rect Switch(bool gate)
{
  return gate ? Rect(154, 155, 262, 178) : Rect(640, 155, 768, 178);
}
} // namespace volum::triptych_layout
