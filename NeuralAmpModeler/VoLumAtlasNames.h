#pragma once

// Night Atlas: where the names stand on BUILD's map, once VoLumAtlasLayout.h has placed the
// stars: the plate of the Dual Amp partner, the names of the small stars and the card of the
// star under the pointer. Pure geometry, pinned by test_volum_atlas_map.cpp.

#include "VoLumAtlasLayout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace volum::atlas
{

inline constexpr float kLabelH = 13.f;

// The parts of a line between two stars that no name stands on, from 0 to 1 along the line.
inline std::vector<std::pair<float, float>> ClearParts(const Pt& a, const Pt& b, const std::vector<Box>& names)
{
  std::vector<std::pair<float, float>> covered;
  for (const Box& name : names)
  {
    float in = 0.f;
    float out = 1.f;
    const auto clip = [&](float from, float way, float lo, float hi) {
      if (std::fabs(way) < 1.0e-3f)
      {
        if (from < lo || from > hi)
          out = -1.f;
        return;
      }
      in = std::max(in, std::min((lo - from) / way, (hi - from) / way));
      out = std::min(out, std::max((lo - from) / way, (hi - from) / way));
    };
    clip(a.x, b.x - a.x, name.L, name.R);
    clip(a.y, b.y - a.y, name.T, name.B);
    if (out > in)
      covered.push_back({in, out});
  }
  std::sort(covered.begin(), covered.end());
  std::vector<std::pair<float, float>> clear;
  float at = 0.f;
  for (const auto& [in, out] : covered)
  {
    if (in > at)
      clear.push_back({at, in});
    at = std::max(at, out);
  }
  if (at < 1.f)
    clear.push_back({at, 1.f});
  return clear;
}

inline float SharedArea(const Box& a, const Box& b)
{
  return std::max(0.f, std::min(a.R, b.R) - std::max(a.L, b.L))
         * std::max(0.f, std::min(a.B, b.B) - std::max(a.T, b.T));
}

// How far a box stays from the middle of the ring round star `i`; far away without one.
inline float RingReach(const std::vector<Pt>& stars, int i, const Box& b)
{
  if (i < 0 || i >= static_cast<int>(stars.size()))
    return 1.0e6f;
  const Pt c{stars[static_cast<std::size_t>(i)].x, stars[static_cast<std::size_t>(i)].y - 2.f};
  return std::hypot(std::clamp(c.x, b.L, b.R) - c.x, std::clamp(c.y, b.T, b.B) - c.y);
}

// Where a name breaks into two lines of about the same width, npos for a single word.
template <typename Measure>
std::size_t NameBreak(const std::string& name, const Measure& measure)
{
  std::size_t best = std::string::npos;
  float bestWidth = 1.0e9f;
  for (std::size_t at = name.find(' '); at != std::string::npos; at = name.find(' ', at + 1))
  {
    const float width = std::max(measure(name.substr(0, at)), measure(name.substr(at + 1)));
    if (width < bestWidth)
    {
      bestWidth = width;
      best = at;
    }
  }
  return best;
}

struct NameWidth
{
  float line = 0.f; // in one line
  float wrapped = 0.f; // the wider of two
};
struct NamePlace
{
  Box box;
  bool twoLines = false;
};

// Where the two lines of the Dual Amp partner go on the factory page. Both amps in use must be
// readable: under the partner's star when there is room, otherwise the nearest side where they
// cover neither the chosen amp, its ring and plate nor a small star.
inline Box PlacePartnerPlate(const std::vector<Pt>& stars, int chosen, int partner, float half,
                             const std::vector<Box>& row)
{
  struct Spot
  {
    float halves; // sideways, in half widths ...
    float dx; // ... and pixels
    float dy;
  };
  // In order of preference.
  constexpr Spot kSpots[] = {
    {0.f, 0.f, 47.f},     {0.f, 0.f, -78.f},   {-0.3f, 0.f, 47.f},   {0.3f, 0.f, 47.f},    {-0.3f, 0.f, -78.f},
    {0.3f, 0.f, -78.f},   {-0.6f, 0.f, 47.f},  {0.6f, 0.f, 47.f},    {-0.6f, 0.f, -78.f},  {0.6f, 0.f, -78.f},
    {-0.9f, 0.f, 47.f},   {0.9f, 0.f, 47.f},   {-1.f, -52.f, -15.f}, {1.f, 52.f, -15.f},   {-1.f, -52.f, -38.f},
    {1.f, 52.f, -38.f},   {-1.f, -52.f, 8.f},  {1.f, 52.f, 8.f},     {-1.f, -36.f, 34.f},  {1.f, 36.f, 34.f},
    {-1.f, -36.f, -65.f}, {1.f, 36.f, -65.f},  {-1.f, -49.f, -3.f},  {1.f, 49.f, -3.f},    {-1.f, -49.f, -27.f},
    {1.f, 49.f, -27.f},   {-1.f, -46.f, 18.f}, {1.f, 46.f, 18.f},    {-1.f, -46.f, -47.f}, {1.f, 46.f, -47.f}};
  constexpr float kHeight = 27.f;
  constexpr float kNever = 1.0e5f;
  const Pt& star = stars[static_cast<std::size_t>(partner)];
  const bool both = chosen >= 0 && chosen != partner;
  const Box plate = both ? ChosenPlate(stars[static_cast<std::size_t>(chosen)], kHomes[chosen].plate, false) : Box{};
  Box best = PartnerPlate(star, half);
  float bestCost = 1.0e12f;
  float order = 0.f;
  for (const Spot& spot : kSpots)
  {
    const float x = std::clamp(star.x + spot.halves * half + spot.dx, kMapL + 4.f + half, kMapR - 4.f - half);
    const float y = std::max(kMapT, star.y + spot.dy);
    const Box b{x - half, y, x + half, y + kHeight};
    float cost = order;
    order += 3.f;
    if (b.B > kMapB - 2.f)
      cost += kNever;
    for (const Box& used : row)
      if (b.Padded(3.f).Overlaps(used))
        cost += kNever;
    if (b.Overlaps(kCleanWord) || b.Overlaps(kHighGainWord))
      cost += 1000.f;
    if (both)
      cost +=
        SharedArea(b.Padded(3.f), plate) * 10.f + std::max(0.f, kRingRadius + 3.f - RingReach(stars, chosen, b)) * 30.f;
    cost += std::max(0.f, kPartnerRing + 1.f - RingReach(stars, partner, b)) * 60.f;
    for (int i = 0; i < static_cast<int>(stars.size()); ++i)
      if (i != chosen && i != partner)
      {
        const Pt& p = stars[static_cast<std::size_t>(i)];
        const float gap = std::hypot(p.x - std::clamp(p.x, b.L, b.R), p.y - 4.f - std::clamp(p.y - 4.f, b.T, b.B));
        cost += std::max(0.f, 17.f - gap) * 30.f;
      }
    if (cost < bestCost)
    {
      bestCost = cost;
      best = b;
    }
  }
  return best;
}

// Where each factory amp's name goes: under its star when there is room, otherwise above,
// shifted aside or in two lines, so names never run into each other, into the chosen amp or
// into its plate. `row` is what is up in the button row right now: a name may use the rest
// of it. The partner gets the box of its plate, the chosen amp (see ChosenPlate) an empty one.
inline std::vector<NamePlace> PlaceNames(const std::vector<Pt>& stars, const std::vector<NameWidth>& widths, int chosen,
                                         int partner, const std::vector<Box>& row)
{
  struct Spot
  {
    float halves; // sideways, in half widths ...
    float dx; // ... and pixels
    float dy;
    bool twoLines;
  };
  // In order of preference.
  constexpr Spot kSpots[] = {
    {0.f, 0.f, 23.f, false},    {0.f, 0.f, -45.f, false}, {-0.35f, 0.f, 23.f, false},  {0.35f, 0.f, 23.f, false},
    {-0.7f, 0.f, 23.f, false},  {0.7f, 0.f, 23.f, false}, {-0.35f, 0.f, -45.f, false}, {0.35f, 0.f, -45.f, false},
    {-1.f, -20.f, -8.f, false}, {1.f, 20.f, -8.f, false}, {-0.7f, 0.f, -45.f, false},  {0.7f, 0.f, -45.f, false},
    {0.f, 0.f, 22.f, true},     {0.f, 0.f, -55.f, true},  {-0.5f, 0.f, 22.f, true},    {0.5f, 0.f, 22.f, true},
    {-0.5f, 0.f, -55.f, true},  {0.5f, 0.f, -55.f, true}, {-1.f, -20.f, -14.f, true},  {1.f, 20.f, -14.f, true},
    {-0.5f, 0.f, 36.f, false},  {0.5f, 0.f, 36.f, false}, {-0.5f, 0.f, -53.f, false},  {0.5f, 0.f, -53.f, false},
    {-1.f, -14.f, 22.f, true},  {1.f, 14.f, 22.f, true},  {-1.f, -14.f, -54.f, true},  {1.f, 14.f, -54.f, true}};
  constexpr int kSpotCount = 28;
  constexpr int kOneLineSpots = 12;
  constexpr float kNever = 1.0e5f;
  const int count = static_cast<int>(stars.size());
  const auto at = [](int i) { return static_cast<std::size_t>(i); };
  const auto carries = [&](int i) { return i != chosen && i != partner; };
  const auto picture = [&](int i) {
    const Pt& p = stars[at(i)];
    return Box{p.x - 17.f, p.y - 27.f, p.x + 17.f, p.y + 14.f};
  };

  // A name must read as its own star's: how far the middle of a picture is from a name.
  const auto away = [&](int i, const Box& b) {
    const Pt& p = stars[at(i)];
    return std::hypot(p.x - std::clamp(p.x, b.L, b.R), p.y - 6.f - std::clamp(p.y - 6.f, b.T, b.B));
  };

  std::vector<Box> plates;
  if (chosen >= 0 && chosen < count)
    plates.push_back(ChosenPlate(stars[at(chosen)], kHomes[chosen].plate, false));
  Box second;
  if (partner >= 0 && partner < count && partner != chosen)
  {
    second = PlacePartnerPlate(stars, chosen, partner, std::max(widths[at(partner)].line * 0.5f + 4.f, 32.f), row);
    plates.push_back(second);
  }

  std::vector<std::array<Box, kSpotCount>> boxes(at(count));
  std::vector<std::array<float, kSpotCount>> costs(at(count));
  for (int i = 0; i < count; ++i)
  {
    if (!carries(i))
      continue;
    for (int s = 0; s < kSpotCount; ++s)
    {
      const Spot& spot = kSpots[s];
      const float half = (spot.twoLines ? widths[at(i)].wrapped : widths[at(i)].line) * 0.5f + 2.f;
      const float x = std::clamp(stars[at(i)].x + spot.halves * half + spot.dx, 26.f + half, kMapR - 4.f - half);
      const float y = stars[at(i)].y + spot.dy;
      const Box b{x - half, y, x + half, y + (spot.twoLines ? 25.f : kLabelH)};
      float cost = static_cast<float>(s) * 6.f + (s >= kOneLineSpots ? 24.f : 0.f);
      if (b.B > (s > 0 ? 306.f : kMapB - 1.f)) // behind the gain scale
        cost += kNever;
      for (const Box& used : row)
        if (b.Padded(3.f).Overlaps(used))
          cost += kNever;
      for (const Box& plate : plates)
        if (const float area = SharedArea(b.Padded(1.f), plate); area > 0.f)
          cost += 300.f + area * 6.f;
      cost += std::max(0.f, kRingRadius + 4.f - RingReach(stars, chosen, b)) * 40.f;
      if (partner != chosen)
        cost += std::max(0.f, kPartnerRing + 4.f - RingReach(stars, partner, b)) * 40.f;
      const float own = away(i, b);
      for (int j = 0; j < count; ++j)
        if (carries(j))
          cost += SharedArea(b, picture(j)) * (j == i ? 1.5f : 4.f)
                  + (j == i ? 0.f : std::max(0.f, own + 10.f - away(j, b)) * 8.f);
      boxes[at(i)][at(s)] = b;
      costs[at(i)][at(s)] = cost;
    }
  }

  // Every name takes its best spot given the others, from four different starts.
  std::vector<int> best(at(count), 0);
  float bestTotal = 1.0e12f;
  for (int start = 0; start < 4; ++start)
  {
    std::vector<int> pick(at(count), 0);
    const auto shared = [&](int i, int s, int j) {
      return SharedArea(boxes[at(i)][at(s)], boxes[at(j)][at(pick[at(j)])]) * 20.f;
    };
    for (int i = 0; i < count; ++i)
      if (start == 1 && carries(i))
        pick[at(i)] =
          static_cast<int>(std::min_element(costs[at(i)].begin(), costs[at(i)].end()) - costs[at(i)].begin());
      else if (start > 1)
        pick[at(i)] = start == 2 ? 1 : i % 2;
    for (int round = 0; round < 8; ++round)
    {
      bool moved = false;
      for (int i = 0; i < count; ++i)
      {
        if (!carries(i))
          continue;
        int to = pick[at(i)];
        float toCost = 1.0e12f;
        for (int k = -1; k < kSpotCount; ++k)
        {
          const int s = k < 0 ? pick[at(i)] : k; // the present spot first: it wins a tie
          float cost = costs[at(i)][at(s)];
          for (int j = 0; j < count; ++j)
            if (j != i && carries(j))
              cost += shared(i, s, j);
          if (cost < toCost - 0.01f)
          {
            toCost = cost;
            to = s;
          }
        }
        moved = moved || to != pick[at(i)];
        pick[at(i)] = to;
      }
      if (!moved)
        break;
    }
    float total = 0.f;
    for (int i = 0; i < count; ++i)
      if (carries(i))
      {
        total += costs[at(i)][at(pick[at(i)])];
        for (int j = 0; j < i; ++j)
          if (carries(j))
            total += shared(i, pick[at(i)], j);
      }
    if (total < bestTotal - 0.01f)
    {
      bestTotal = total;
      best = pick;
    }
  }

  std::vector<NamePlace> out(at(count));
  for (int i = 0; i < count; ++i)
    if (carries(i))
      out[at(i)] = {boxes[at(i)][at(best[at(i)])], kSpots[best[at(i)]].twoLines};
    else if (i == partner && i != chosen)
      out[at(i)] = {second, false};
  return out;
}

// The card of a star under the pointer: just below it, else the nearest place where it
// covers neither the star nor any of `keep` (the plates of the amps in use).
inline Box PlaceStarCard(const Pt& at, float width, float height, const std::vector<Box>& keep)
{
  const Box star{at.x - 16.f, at.y - 20.f, at.x + 16.f, at.y + 14.f};
  Box best;
  float bestCost = 1.0e9f;
  for (float dy = 26.f; dy > -100.f; dy -= 6.f)
    for (float dx = 0.f; dx < 190.f; dx = dx > 0.f ? -dx : 15.f - dx)
    {
      const float l = std::clamp(at.x + dx - width * 0.5f, kMapL + 3.f, kMapR - 3.f - width);
      const float t = std::clamp(at.y + dy, kCustomClipT, kMapB - 2.f - height);
      const Box b{l, t, l + width, t + height};
      float cost = std::fabs(dx) * 0.6f + (26.f - dy) * 0.5f + SharedArea(b, star) * 2.f;
      for (const Box& other : keep)
        cost += SharedArea(b.Padded(2.f), other) * 40.f;
      if (cost < bestCost)
      {
        bestCost = cost;
        best = b;
      }
    }
  return best;
}

} // namespace volum::atlas
