#pragma once

// Pulling the dots of BUILD's signal line: which one setting a pull, the wheel and a
// double-click mean, and where the readout and the hover card of a closed section go.
// Pure, so a doctest can pull and place without a window.

#include "VoLumSignalLineHandles.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace volum::line
{

// One pull changes one setting. A dot with two of them takes the direction the pull starts
// in and keeps it until the button is let go, so a long pull on TIME can drift as far as it
// likes without touching MIX.
struct AxisLock
{
  float dx = 0.f; // the whole way so far
  float dy = 0.f;
  bool x = false;
  bool y = false;

  bool Locked() const { return x || y; }

  // True on the step that decides.
  bool Move(float byX, float byY, bool hasX, bool hasY)
  {
    constexpr float kOnly = 3.f; // a dot with one setting has nothing to decide
    constexpr float kClear = 4.f; // clearly more one way than the other
    constexpr float kLean = 1.3f;
    constexpr float kFar = 9.f; // far enough: the larger one it is
    dx += byX;
    dy += byY;
    if (Locked())
      return false;
    const float ax = std::fabs(dx);
    const float ay = std::fabs(dy);
    if (hasX && hasY)
    {
      const float most = std::max(ax, ay);
      if (most >= kFar || (most >= kClear && most >= kLean * std::min(ax, ay)))
        (ax >= ay ? x : y) = true;
    }
    else
    {
      x = hasX && ax > kOnly;
      y = hasY && ay > kOnly;
    }
    return Locked();
  }

  // A pull along an axis the dot does not have is still a pull, not a click.
  bool Moved() const { return Locked() || std::hypot(dx, dy) > 5.f; }
};

// The setting of a dot that the wheel and a double-click act on, and the one drawn lit:
// what the keyboard has, else what was pulled last, else the sideways one.
inline int ActiveSetting(const Handle& h, int keyboard, int pulled)
{
  for (const int want : {keyboard, pulled})
    if (want >= 0 && (want == h.xi || want == h.yi))
      return want;
  return h.xi >= 0 ? h.xi : h.yi;
}

// The dot of a closed section under the pointer. Its readout stands below the section.
struct DotFocus
{
  Section section = kSectionCount;
  int xi = -1;
  int yi = -1;
  int active = -1; // table index
  bool pulling = false; // `active` is on the move, the other one is out of play

  bool operator==(const DotFocus& o) const
  {
    return section == o.section && xi == o.xi && yi == o.yi && active == o.active && pulling == o.pulling;
  }
  bool operator!=(const DotFocus& o) const { return !(*this == o); }
};

inline constexpr float kReadoutT = 559.f;
inline constexpr float kReadoutB = 577.f;
inline constexpr float kReadoutL = kLineL - 7.f; // the input meter ends just before
inline constexpr float kReadoutR = kLineR;

// Centred below its section, but not over the open one as long as there is room beside it.
inline float ReadoutLeft(const std::array<Box, kSectionCount>& boxes, Section section, Section open, float width)
{
  const bool before = section < open;
  const Box& big = boxes[static_cast<std::size_t>(open)];
  const float lo = before ? kReadoutL : big.R + 2.f;
  const float hi = before ? big.L - 2.f : kReadoutR;
  if (hi - lo < width)
    return before ? kReadoutL : kReadoutR - width;
  return std::clamp(boxes[static_cast<std::size_t>(section)].MW() - width * 0.5f, lo, hi - width);
}

// The hover card stands on the band, over the map. It moves sideways as far as it must to
// leave `keep` in sight: the pictures and name plates of the chosen amps.
inline Box PlaceCard(float cx, float width, float height, const std::vector<Box>& keep)
{
  constexpr float kEdgeL = 6.f;
  constexpr float kEdgeR = 894.f;
  constexpr float kStep = 4.f;
  constexpr float kAir = 3.f;
  const float bottom = kBandT + 2.f;
  const float home = std::clamp(cx - width * 0.5f, kEdgeL, kEdgeR - width);
  Box best;
  float bestCost = 1.0e12f;
  const auto consider = [&](float l) {
    if (l < kEdgeL || l + width > kEdgeR)
      return;
    const Box card{l, bottom - height, l + width, bottom};
    float hidden = 0.f;
    for (const Box& b : keep)
    {
      const Box k = b.Padded(kAir);
      const float w = std::min(card.R, k.R) - std::max(card.L, k.L);
      const float h = std::min(card.B, k.B) - std::max(card.T, k.T);
      if (w > 0.f && h > 0.f)
        hidden += w * h;
    }
    const float cost = std::fabs(l - home) + hidden * 1000.f;
    if (cost < bestCost)
    {
      bestCost = cost;
      best = card;
    }
  };
  for (float off = 0.f; off < kEdgeR; off += kStep)
  {
    consider(home + off);
    consider(home - off);
  }
  return best;
}

} // namespace volum::line