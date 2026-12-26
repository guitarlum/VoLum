#pragma once

// Night Atlas: where every amp sits on BUILD's star map.
//
// Pure geometry and hit-testing, no IGraphics, so the doctests can pin it. Across is
// clean to high gain, up is vintage to modern. The chosen amp grows in place and its
// neighbours make room, so nothing on the map ever covers a name.

#include "VoLumUiGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace volum::atlas
{

using geom::Box;
using geom::EaseOut;
using geom::Lerp;
using geom::Pt;

inline constexpr float kMapL = 0.f;
inline constexpr float kMapT = 46.f;
inline constexpr float kMapR = 900.f;
inline constexpr float kMapB = 322.f;

inline constexpr Box kFactoryTab{10.f, 53.f, 76.f, 75.f};
inline constexpr Box kCustomTab{80.f, 53.f, 142.f, 75.f};
inline constexpr Box kKeepPedals{150.f, 53.f, 266.f, 75.f};
inline constexpr Box kLaneHint{330.f, 53.f, 570.f, 75.f};
inline constexpr Box kDockedChip{590.f, 53.f, 886.f, 75.f};
// The highest a star may sit: its art then ends just below the button row.
inline constexpr float kStarTop = 101.f;
// Custom rows scroll below the buttons, never behind them.
inline constexpr float kCustomClipT = 78.f;

inline constexpr int kFactoryCount = 15;
// Star ids: a factory amp is its catalog index, a custom amp is offset by this.
inline constexpr int kCustomBase = 1000;
inline constexpr int kNoStar = -1;

// Where the user left the map. Lives in the plugin so closing the editor keeps it, but is
// never saved: it is a view, not a sound.
struct MapMemory
{
  bool customPage = false;
  bool pageKnown = false;
  float scroll = 0.f;
  int previous = kNoStar; // the amp before this one, at the end of the dotted trail
};

inline constexpr bool IsCustomStar(int id)
{
  return id >= kCustomBase;
}

// Hand-placed character per bundled amp, in volum::kAmps order: gain 0..10 (clean to
// high gain), era 0..10 (vintage to modern) and one line on how it sounds.
struct AmpCharacter
{
  float gain;
  float era;
  const char* tagline;
};

inline constexpr AmpCharacter kCharacters[kFactoryCount] = {
  {5.4f, 5.6f, "American chime, British bark"}, // Ampete One
  {3.0f, 3.6f, "Small combo that growls back"}, // Bad Cat Mini Cat
  {7.9f, 6.6f, "Tight gain with a smooth top"}, // Brunetti XL 2
  {9.0f, 8.3f, "Huge, razor-tight, no mercy"}, // Diezel Herbert Mk1
  {8.5f, 9.4f, "Dry, fast and brutally honest"}, // Fryette Deliverance 120
  {7.2f, 7.8f, "Six channels, glass to roar"}, // H&K TriAmp Mk2
  {9.6f, 6.9f, "A thick modern wall with bite"}, // Lichtlaerm Prometheus
  {5.9f, 3.9f, "JCM800 crunch, mids first"}, // Marshall 2204
  {5.0f, 2.2f, "Wide-open seventies crunch"}, // Marshall JMP 2203
  {7.5f, 5.6f, "Every Marshall era in one"}, // Marshall JVM
  {4.4f, 1.2f, "Fat, furry seventies crunch"}, // Orange OD120
  {3.7f, 2.4f, "Woolly, warm, slow to bite"}, // Orange ORS100
  {1.0f, 4.2f, "Glassy clean that loves pedals"}, // Sebago Texas Flood
  {6.8f, 4.7f, "The singing, liquid lead"}, // Soldano SLO100
  {2.1f, 6.0f, "Sweet clean with a warm edge"}, // THC Sunset
};

// Faint constellation lines between amps that share a family or a sound.
struct Kin
{
  int a;
  int b;
};
inline constexpr Kin kKin[] = {{8, 7}, {7, 9}, {10, 11}, {12, 14}, {3, 4}, {5, 3}, {5, 6}, {1, 11}, {13, 9}, {2, 9}};

// Factory amps from clean to high gain. The mouse wheel and Up/Down walk this order,
// so a step always moves to the next star on the right or left.
inline const std::array<int, kFactoryCount>& GainOrder()
{
  static const std::array<int, kFactoryCount> kOrder = [] {
    std::array<int, kFactoryCount> order{};
    for (int i = 0; i < kFactoryCount; ++i)
      order[static_cast<std::size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [](int a, int b) { return kCharacters[a].gain < kCharacters[b].gain; });
    return order;
  }();
  return kOrder;
}

// One step through "clean to high gain, then the custom amps", wrapping at both ends.
inline int StepStar(int current, int customCount, int direction)
{
  const auto& order = GainOrder();
  const int total = kFactoryCount + std::max(0, customCount);
  int pos = 0;
  if (IsCustomStar(current))
    pos = kFactoryCount + (current - kCustomBase);
  else
    for (int i = 0; i < kFactoryCount; ++i)
      if (order[static_cast<std::size_t>(i)] == current)
        pos = i;
  const int next = ((pos + direction) % total + total) % total;
  return next < kFactoryCount ? order[static_cast<std::size_t>(next)] : kCustomBase + (next - kFactoryCount);
}

// Metadata position, then a gentle spread so no two stars or names touch.
inline const std::vector<Pt>& FactoryBase()
{
  static const std::vector<Pt> kBase = [] {
    std::vector<Pt> home(kFactoryCount);
    for (int i = 0; i < kFactoryCount; ++i)
    {
      home[static_cast<std::size_t>(i)].x = 62.f + (kCharacters[i].gain - 0.6f) / 9.2f * 770.f;
      home[static_cast<std::size_t>(i)].y = 286.f - kCharacters[i].era / 10.f * 210.f;
    }
    std::vector<Pt> p = home;
    constexpr float kMinDistance = 103.f;
    for (int pass = 0; pass < 160; ++pass)
    {
      for (std::size_t i = 0; i < p.size(); ++i)
      {
        p[i].x += (home[i].x - p[i].x) * 0.03f;
        p[i].y += (home[i].y - p[i].y) * 0.03f;
      }
      for (int ia : GainOrder())
        for (int ib : GainOrder())
        {
          if (ia == ib)
            continue;
          Pt& a = p[static_cast<std::size_t>(ia)];
          Pt& b = p[static_cast<std::size_t>(ib)];
          const float dx = b.x - a.x;
          const float dy = (b.y - a.y) * 1.25f;
          const float d = std::max(1.f, std::sqrt(dx * dx + dy * dy));
          if (d >= kMinDistance)
            continue;
          const float f = (kMinDistance - d) / d * 0.25f;
          b.x += dx * f;
          b.y += dy * f;
          a.x -= dx * f;
          a.y -= dy * f;
        }
      for (Pt& q : p)
      {
        q.x = std::clamp(q.x, 74.f, 838.f);
        q.y = std::clamp(q.y, kStarTop, 264.f);
      }
    }
    return p;
  }();
  return kBase;
}

inline constexpr int kCustomColumns = 8;
inline constexpr float kCustomStepX = 104.f;
inline constexpr float kCustomStepY = 82.f;

// Cell 0 is the "Add amp" ring; custom amps fill the cells after it. The ring sits a
// little further left, clear of the first amp when that one is chosen.
inline Pt CustomCell(int cell)
{
  constexpr float kFirstY = 118.f;
  if (cell == 0)
    return {54.f, kFirstY};
  const int col = cell % kCustomColumns;
  const int row = cell / kCustomColumns;
  return {70.f + static_cast<float>(col) * kCustomStepX + (row % 2 ? 16.f : 0.f),
          kFirstY + static_cast<float>(row) * kCustomStepY};
}

inline std::vector<Pt> CustomBase(int count)
{
  std::vector<Pt> base;
  base.reserve(static_cast<std::size_t>(std::max(0, count)));
  for (int i = 0; i < count; ++i)
    base.push_back(CustomCell(i + 1));
  return base;
}

// The custom page is a loose grid. The chosen amp and the partner each take a block of two
// by two cells where they are, and the others close up round it in order. So nothing can
// overlap, and only the stars between the old and the new choice move.
inline std::vector<Pt> LayoutCustom(int count, int chosen, int partner)
{
  const int rows = std::max(0, count + 7) / kCustomColumns + 6;
  std::vector<char> taken(static_cast<std::size_t>(rows * kCustomColumns), 0);
  std::vector<Pt> p(static_cast<std::size_t>(std::max(0, count)));
  std::vector<char> placed(p.size(), 0);
  const auto cell = [&](int row, int col) -> char& {
    return taken[static_cast<std::size_t>(row * kCustomColumns + col)];
  };
  cell(0, 0) = 1; // "Add amp"

  for (const int amp : {chosen, partner})
  {
    if (amp < 0 || amp >= count || placed[static_cast<std::size_t>(amp)])
      continue;
    const int homeRow = (amp + 1) / kCustomColumns;
    const int homeCol = (amp + 1) % kCustomColumns;
    int bestRow = 0;
    int bestCol = 0;
    int bestDistance = rows * kCustomColumns;
    for (int row = 0; row + 1 < rows; ++row)
      for (int col = 0; col + 1 < kCustomColumns; ++col)
      {
        if (cell(row, col) || cell(row, col + 1) || cell(row + 1, col) || cell(row + 1, col + 1))
          continue;
        const int distance = std::abs(row - homeRow) * 2 + std::abs(col - homeCol);
        if (distance >= bestDistance)
          continue;
        bestDistance = distance;
        bestRow = row;
        bestCol = col;
      }
    cell(bestRow, bestCol) = cell(bestRow, bestCol + 1) = 1;
    cell(bestRow + 1, bestCol) = cell(bestRow + 1, bestCol + 1) = 1;
    p[static_cast<std::size_t>(amp)] = {78.f + (static_cast<float>(bestCol) + 0.5f) * kCustomStepX,
                                        CustomCell(bestRow * kCustomColumns + 1).y + (amp == chosen ? 48.f : 40.f)};
    placed[static_cast<std::size_t>(amp)] = 1;
  }

  std::size_t next = 0;
  for (std::size_t i = 0; i < p.size(); ++i)
  {
    if (placed[i])
      continue;
    while (taken[next])
      ++next;
    p[i] = CustomCell(static_cast<int>(next++));
  }
  return p;
}

inline constexpr float kStarArt = 56.f;
inline constexpr float kChosenArt = 166.f;
inline constexpr float kPartnerZoom = 0.55f;
inline constexpr float kChosenRoom = 104.f;
inline constexpr float kPartnerRoom = 86.f;
inline constexpr float kStarRoom = 49.f;

// How far the worst pair is from the distance it needs; 0 when everybody has room.
inline float Crowding(const std::vector<Pt>& p, int chosen, int partner)
{
  float worst = 0.f;
  const int count = static_cast<int>(p.size());
  for (int i = 0; i < count; ++i)
    for (int j = i + 1; j < count; ++j)
    {
      const float dy = p[static_cast<std::size_t>(i)].y - p[static_cast<std::size_t>(j)].y;
      if (std::fabs(dy) > 140.f)
        continue;
      const bool big = i == chosen || j == chosen;
      const bool mid = i == partner || j == partner;
      const float need = big ? (mid ? 134.f : 109.f) : (mid ? 84.f : 53.f);
      const float d = std::hypot(p[static_cast<std::size_t>(i)].x - p[static_cast<std::size_t>(j)].x, dy);
      worst = std::max(worst, need - d);
    }
  return worst;
}

// One try: the chosen amp sits at its own place plus `shift`, the others move aside.
inline std::vector<Pt> SettleStars(const std::vector<Pt>& base, int chosen, int partner, Pt shift)
{
  std::vector<Pt> p = base;
  const int count = static_cast<int>(p.size());
  const bool has = chosen >= 0 && chosen < count;
  if (!has && (partner < 0 || partner >= count))
    return p;

  Pt c{-1000.f, -1000.f}; // off the page: only the partner needs room
  if (has)
  {
    Pt& at = p[static_cast<std::size_t>(chosen)];
    at.x = std::clamp(at.x + shift.x, 122.f, 800.f);
    at.y = std::clamp(at.y + shift.y, 168.f, 226.f); // its ring stays under the button row
    c = at;
  }

  const auto room = [&](int i) { return i == chosen ? kChosenRoom : (i == partner ? kPartnerRoom : kStarRoom); };

  for (int pass = 0; pass < 110; ++pass)
  {
    for (int ia : GainOrder())
    {
      if (ia >= count)
        continue;
      Pt& a = p[static_cast<std::size_t>(ia)];
      if (ia != chosen)
      {
        a.x += (base[static_cast<std::size_t>(ia)].x - a.x) * 0.04f;
        a.y += (base[static_cast<std::size_t>(ia)].y - a.y) * 0.04f;
      }
      for (int ib : GainOrder())
      {
        if (ib == ia || ib == chosen || ib >= count)
          continue;
        Pt& b = p[static_cast<std::size_t>(ib)];
        const float need = room(ia) + room(ib);
        const float dx = b.x - a.x;
        const float dy = (b.y - a.y) * (ia == chosen ? 1.02f : 1.2f);
        if (std::fabs(dx) > need || std::fabs(dy) > need)
          continue;
        const float d = std::max(1.f, std::sqrt(dx * dx + dy * dy));
        if (d >= need)
          continue;
        const float f = (need - d) / d * 0.5f;
        b.x += dx * f;
        b.y += dy * f;
      }
    }
    for (int i : GainOrder())
    {
      if (i == chosen || i >= count)
        continue;
      Pt& q = p[static_cast<std::size_t>(i)];
      q.x = std::clamp(q.x, 74.f, 838.f);
      if (i == partner)
        q.y = std::clamp(q.y, q.x < 330.f ? 142.f : 112.f, 236.f);
      else
        q.y = std::clamp(q.y, q.x >= 300.f ? kStarTop : 112.f, 256.f);

      // A star pinned against the edge of the map slides along it until it is clear.
      if (pass < 40)
        continue;
      const float need = room(chosen) + room(i);
      const float dx = q.x - c.x;
      const float dy = (q.y - c.y) * 1.02f;
      if (dx * dx + dy * dy >= need * need)
        continue;
      const float side = std::sqrt(std::max(0.f, need * need - dy * dy));
      const float right = c.x + side;
      const float left = c.x - side;
      if (left >= 74.f && (right > 838.f || dx < 0.f))
        q.x = Lerp(q.x, left, 0.3f);
      else if (right <= 838.f)
        q.x = Lerp(q.x, right, 0.3f);
    }
  }
  return p;
}

// The chosen amp keeps its place and everyone else moves aside. Only when a corner of the
// map is too full for that does the chosen amp give way a little. `chosen` and `partner`
// index into `base`; -1 means that amp is not on this page.
inline std::vector<Pt> LayoutStars(const std::vector<Pt>& base, bool customPage, int chosen, int partner)
{
  if (customPage)
    return LayoutCustom(static_cast<int>(base.size()), chosen, partner);

  constexpr Pt kShifts[] = {{0.f, 0.f},   {0.f, 30.f},  {0.f, -30.f}, {-34.f, 0.f}, {34.f, 0.f},   {-34.f, 34.f},
                            {34.f, 34.f}, {-68.f, 0.f}, {68.f, 0.f},  {0.f, 62.f},  {-68.f, 34.f}, {68.f, 34.f}};
  std::vector<Pt> best;
  float bestCrowding = 1.0e9f;
  for (const Pt& shift : kShifts)
  {
    std::vector<Pt> p = SettleStars(base, chosen, partner, shift);
    const float crowding = Crowding(p, chosen, partner);
    if (crowding < bestCrowding - 0.5f)
    {
      bestCrowding = crowding;
      best = std::move(p);
    }
    if (bestCrowding <= 0.f)
      break;
  }
  return best;
}

inline constexpr float kLabelH = 13.f;
inline constexpr float kRingRadius = 84.f; // the channels, round the chosen amp
inline constexpr float kPartnerRing = 60.f;
inline constexpr float kPlateHalf = 88.f; // name plate of a chosen amp; taglines are kept short enough

// How far a box stays from the middle of the ring round star `i`; far away without one.
inline float RingReach(const std::vector<Pt>& stars, int i, const Box& b)
{
  if (i < 0 || i >= static_cast<int>(stars.size()))
    return 1.0e6f;
  const Pt c{stars[static_cast<std::size_t>(i)].x, stars[static_cast<std::size_t>(i)].y - 2.f};
  return std::hypot(std::clamp(c.x, b.L, b.R) - c.x, std::clamp(c.y, b.T, b.B) - c.y);
}

// Where each factory amp's name goes: under its star when there is room, otherwise above
// or shifted aside, so names never run into each other, into the chosen amp or into its
// plate. `widths` are the names as drawn, `row` what is up in the button row right now:
// a name may use the rest of it. The chosen amp and the partner carry their own plates and
// get an empty box.
inline std::vector<Box> PlaceLabels(const std::vector<Pt>& stars, const std::vector<float>& widths, int chosen,
                                    int partner, const std::vector<Box>& row)
{
  struct Spot
  {
    float dx; // in half widths
    float dy;
  };
  constexpr Spot kSpots[] = {{0.f, 23.f},    {0.f, -36.f},  {-0.35f, 23.f},  {0.35f, 23.f},
                             {-0.7f, 23.f},  {0.7f, 23.f},  {-0.35f, -36.f}, {0.35f, -36.f},
                             {-1.25f, -6.f}, {1.25f, -6.f}, {-0.7f, -36.f},  {0.7f, -36.f}};
  constexpr int kSpotCount = 12;
  constexpr float kStarHalf = 17.f;
  const int count = static_cast<int>(stars.size());
  const auto at = [](int i) { return static_cast<std::size_t>(i); };
  const auto shared = [](const Box& a, const Box& b) {
    return std::max(0.f, std::min(a.R, b.R) - std::max(a.L, b.L))
           * std::max(0.f, std::min(a.B, b.B) - std::max(a.T, b.T));
  };

  std::vector<Box> plates;
  if (chosen >= 0 && chosen < count)
  {
    const Pt& c = stars[at(chosen)];
    plates.push_back({c.x - kPlateHalf, c.y + 44.f, c.x + kPlateHalf, c.y + 84.f});
  }
  if (partner >= 0 && partner < count && partner != chosen)
  {
    const Pt& p = stars[at(partner)];
    const float half = std::max(widths[at(partner)] * 0.5f, 30.f);
    plates.push_back({p.x - half, p.y + 58.f, p.x + half, p.y + 86.f});
  }

  std::vector<std::array<Box, kSpotCount>> boxes(at(count));
  std::vector<std::array<float, kSpotCount>> costs(at(count));
  std::vector<int> pick(at(count), 0);
  const auto carries = [&](int i) { return i != chosen && i != partner; };
  for (int i = 0; i < count; ++i)
  {
    if (!carries(i))
      continue;
    const float half = widths[at(i)] * 0.5f + 2.f;
    for (int s = 0; s < kSpotCount; ++s)
    {
      const float x = std::clamp(stars[at(i)].x + kSpots[s].dx * half, 26.f + half, kMapR - 4.f - half);
      const float y = stars[at(i)].y + kSpots[s].dy;
      const Box b{x - half, y, x + half, y + kLabelH};
      float cost = static_cast<float>(s) * 6.f;
      if (s > 0 && b.B > 306.f) // behind the gain scale
        cost += 1.0e5f;
      for (const Box& used : row)
        if (b.Padded(3.f).Overlaps(used))
          cost += 1.0e5f;
      for (const Box& plate : plates)
        cost += shared(b, plate) * 6.f;
      cost += std::max(0.f, kRingRadius + 4.f - RingReach(stars, chosen, b)) * 20.f;
      if (partner != chosen)
        cost += std::max(0.f, kPartnerRing + 4.f - RingReach(stars, partner, b)) * 20.f;
      for (int j = 0; j < count; ++j)
        if (j != i && carries(j))
          cost += shared(b, {stars[at(j)].x - kStarHalf, stars[at(j)].y - kStarHalf, stars[at(j)].x + kStarHalf,
                             stars[at(j)].y + kStarHalf})
                  * 1.5f;
      boxes[at(i)][at(s)] = b;
      costs[at(i)][at(s)] = cost;
    }
  }

  for (int round = 0; round < 6; ++round)
  {
    bool moved = false;
    for (int i = 0; i < count; ++i)
    {
      if (!carries(i))
        continue;
      const auto total = [&](int s) {
        float cost = costs[at(i)][at(s)];
        for (int j = 0; j < count; ++j)
          if (j != i && carries(j))
            cost += shared(boxes[at(i)][at(s)], boxes[at(j)][at(pick[at(j)])]) * 20.f;
        return cost;
      };
      int best = pick[at(i)];
      float bestCost = total(best);
      for (int s = 0; s < kSpotCount; ++s)
        if (const float cost = total(s); cost < bestCost - 0.01f)
        {
          best = s;
          bestCost = cost;
        }
      moved = moved || best != pick[at(i)];
      pick[at(i)] = best;
    }
    if (!moved)
      break;
  }

  std::vector<Box> out(at(count));
  for (int i = 0; i < count; ++i)
    if (carries(i))
      out[at(i)] = boxes[at(i)][at(pick[at(i)])];
  return out;
}

// How far the custom page scrolls. The chosen amp carries a name plate and the edit
// and delete buttons, so a chosen amp in the last row needs more room below it.
inline float CustomMaxScroll(const std::vector<Pt>& stars, int chosen)
{
  float bottom = 0.f;
  for (std::size_t i = 0; i < stars.size(); ++i)
    bottom = std::max(bottom, stars[i].y + (static_cast<int>(i) == chosen ? 100.f : 52.f));
  return std::max(0.f, bottom - kMapB);
}

inline float ScrollToShow(float starY, float scroll, float maxScroll)
{
  const float top = starY - 92.f - kCustomClipT;
  const float bottom = starY + 100.f - kMapB;
  if (scroll > top)
    scroll = top;
  if (scroll < bottom)
    scroll = bottom;
  return std::clamp(scroll, 0.f, std::max(0.f, maxScroll));
}

// Widest label that reaches neither its row neighbours nor an enlarged amp and its plate.
inline float CustomLabelWidth(const std::vector<Pt>& stars, int index, int chosen, int partner = kNoStar)
{
  float width = 138.f;
  const Pt& p = stars[static_cast<std::size_t>(index)];
  for (int i = 0; i < static_cast<int>(stars.size()); ++i)
  {
    if (i == index)
      continue;
    const Pt& q = stars[static_cast<std::size_t>(i)];
    const float dx = std::fabs(q.x - p.x);
    const float dy = p.y + 34.f - q.y; // middle of this label, seen from the other star
    if (i == chosen || i == partner)
    {
      if (dy < -86.f || dy > 92.f)
        continue;
      const float reach = i == partner ? 66.f : (dy > 36.f ? 101.f : 86.f);
      width = std::min(width, (dx - reach - 2.f) * 2.f);
    }
    else if (std::fabs(q.y - p.y) < 13.f)
      width = std::min(width, dx - 7.f);
  }
  return std::max(24.f, width);
}
inline Box StarHitBox(const Pt& p, float scroll)
{
  return {p.x - 42.f, p.y - scroll - 30.f, p.x + 42.f, p.y - scroll + 40.f};
}

// Index of the star under the pointer, -1 for open sky. A small star wins over the
// chosen one, whose big disc only catches what nobody else claims.
inline int HitStar(const std::vector<Pt>& stars, int chosen, float scroll, float x, float y)
{
  for (std::size_t i = 0; i < stars.size(); ++i)
    if (static_cast<int>(i) != chosen && StarHitBox(stars[i], scroll).Contains(x, y))
      return static_cast<int>(i);
  if (chosen >= 0 && chosen < static_cast<int>(stars.size()))
  {
    const float dx = x - stars[static_cast<std::size_t>(chosen)].x;
    const float dy = y - (stars[static_cast<std::size_t>(chosen)].y - scroll - 2.f);
    if (dx * dx + dy * dy < 72.f * 72.f)
      return chosen;
  }
  return -1;
}

// The star a drag across the sky is over. Measured from the resting positions, so the
// stars moving aside cannot make the pick flicker.
inline int NearestStar(const std::vector<Pt>& base, float scroll, float x, float y)
{
  int best = -1;
  float bestD = 1.0e12f;
  for (std::size_t i = 0; i < base.size(); ++i)
  {
    const float dx = x - base[i].x;
    const float dy = (y + scroll - base[i].y) * 1.2f;
    const float d = dx * dx + dy * dy;
    if (d < bestD)
    {
      bestD = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// --- Channel ring round the chosen amp --------------------------------------
// One arc per channel, left to right over the top. The lower part of the circle stays
// free because the name plate sits there. Degrees, 0 = up, clockwise.

inline constexpr float kRingStart = -112.f;
inline constexpr float kRingSpan = 224.f;

struct Arc
{
  float from;
  float to;
};

inline Arc ChannelArc(int index, int count)
{
  const float seg = kRingSpan / static_cast<float>(std::max(1, count));
  const float gap = std::min(3.5f, seg * 0.2f);
  const float from = kRingStart + static_cast<float>(index) * seg;
  return {from + gap, from + seg - gap};
}

inline int HitChannelArc(const Pt& chosen, float scroll, int count, float x, float y)
{
  if (count < 1)
    return -1;
  const float dx = x - chosen.x;
  const float dy = y - (chosen.y - scroll - 2.f);
  const float d = std::sqrt(dx * dx + dy * dy);
  if (d < kRingRadius - 11.f || d > kRingRadius + 13.f)
    return -1;
  const float angle = std::atan2(dx, -dy) * 57.29578f;
  if (angle < kRingStart || angle > kRingStart + kRingSpan)
    return -1;
  return std::clamp(static_cast<int>((angle - kRingStart) / (kRingSpan / static_cast<float>(count))), 0, count - 1);
}

inline Box EditButton(const Pt& chosen, float scroll)
{
  const float y = chosen.y - scroll + 74.f;
  return {chosen.x - 26.f, y - 11.f, chosen.x - 2.f, y + 11.f};
}

inline Box DeleteButton(const Pt& chosen, float scroll)
{
  const float y = chosen.y - scroll + 74.f;
  return {chosen.x + 2.f, y - 11.f, chosen.x + 26.f, y + 11.f};
}

inline Box AddAmpBox(float scroll)
{
  const Pt p = CustomCell(0);
  return {p.x - 32.f, p.y - scroll - 28.f, p.x + 32.f, p.y - scroll + 42.f};
}

// The stars on their way from one layout to the next.
class StarFlight
{
public:
  // Takes off from wherever the stars are now, so a new choice in mid-flight never jumps.
  void Go(std::vector<Pt> goal, std::vector<float> zoom, bool animate)
  {
    if (animate && goal.size() == mGoal.size())
    {
      std::vector<Pt> from(mGoal.size());
      std::vector<float> fromZoom(mGoal.size());
      for (std::size_t i = 0; i < mGoal.size(); ++i)
      {
        from[i] = At(static_cast<int>(i));
        fromZoom[i] = Zoom(static_cast<int>(i));
      }
      mFrom = std::move(from);
      mFromZoom = std::move(fromZoom);
      mDone = 0.f;
    }
    else
    {
      mFrom = goal;
      mFromZoom = zoom;
      mDone = 1.f;
    }
    mGoal = std::move(goal);
    mZoom = std::move(zoom);
  }
  void Advance(float done) { mDone = std::clamp(done, 0.f, 1.f); }
  bool Flying() const { return mDone < 1.f; }
  const std::vector<Pt>& Goal() const { return mGoal; }
  Pt At(int i) const
  {
    const auto at = static_cast<std::size_t>(i);
    const float k = EaseOut(mDone);
    return {Lerp(mFrom[at].x, mGoal[at].x, k), Lerp(mFrom[at].y, mGoal[at].y, k)};
  }
  float Zoom(int i) const
  {
    const auto at = static_cast<std::size_t>(i);
    return Lerp(mFromZoom[at], mZoom[at], EaseOut(mDone));
  }

private:
  std::vector<Pt> mGoal;
  std::vector<Pt> mFrom;
  std::vector<float> mZoom;
  std::vector<float> mFromZoom;
  float mDone = 1.f;
};
} // namespace volum::atlas
