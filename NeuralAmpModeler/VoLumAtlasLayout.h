#pragma once

// Night Atlas: where every star lies on BUILD's map, for any choice of amps.
//
// Every amp has a fixed home. The chosen amp and the Dual Amp partner grow there, and the
// stars next to them step aside by a few pixels. No star ever passes another one: further
// right is always the higher gain and further up always the more modern amp, so an amp is
// found where it was last seen. Pure geometry, pinned by test_volum_atlas_map.cpp.

#include "VoLumAtlasModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace volum::atlas
{

// --- The factory page ---------------------------------------------------------------

// Searched offline so that all 15 choices and all 210 pairs find room with the smallest
// steps. `plate` is half the width of the amp's name plate as drawn.
struct Home
{
  float x;
  float y;
  float plate;
};
inline constexpr Home kHomes[kFactoryCount] = {
  {474.f, 225.f, 83.f}, // Ampete One
  {205.f, 241.f, 87.f}, // Bad Cat Mini Cat
  {745.f, 207.f, 84.f}, // Brunetti XL 2
  {828.f, 120.f, 80.f}, // Diezel Herbert Mk1
  {757.f, 108.f, 84.f}, // Fryette Deliverance 120
  {636.f, 127.f, 78.f}, // H&K TriAmp Mk2
  {840.f, 202.f, 85.f}, // Lichtlaerm Prometheus
  {541.f, 237.f, 76.f}, // Marshall 2204
  {409.f, 253.f, 91.f}, // Marshall JMP 2203
  {678.f, 220.f, 76.f}, // Marshall JVM
  {342.f, 267.f, 78.f}, // Orange OD120
  {276.f, 249.f, 77.f}, // Orange ORS100
  {58.f, 233.f, 88.f}, // Sebago Texas Flood
  {611.f, 229.f, 79.f}, // Soldano SLO100
  {147.f, 216.f, 88.f}, // THC Sunset
};

inline const std::vector<Pt>& FactoryBase()
{
  static const std::vector<Pt> kBase = [] {
    std::vector<Pt> p;
    for (const Home& home : kHomes)
      p.push_back({home.x, home.y});
    return p;
  }();
  return kBase;
}

// Factory amps from modern to vintage, which is top to bottom.
inline const std::array<int, kFactoryCount>& EraOrder()
{
  static const std::array<int, kFactoryCount> kOrder = [] {
    std::array<int, kFactoryCount> order{};
    for (int i = 0; i < kFactoryCount; ++i)
      order[static_cast<std::size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [](int a, int b) { return kCharacters[a].era > kCharacters[b].era; });
    return order;
  }();
  return kOrder;
}

// The ends of the modern-to-vintage scale along the left edge. A word is left out while the
// ring or the plate of an amp in use stands on it: half a word looks like a mistake.
inline constexpr Box kModernWord = {5.f, 92.f, 23.f, 144.f};
inline constexpr Box kVintageWord = {5.f, 242.f, 23.f, 294.f};
inline bool WordShows(const Box& word, const std::vector<Box>& bigStars)
{
  return std::none_of(bigStars.begin(), bigStars.end(), [&](const Box& b) { return b.Overlaps(word); });
}

// The ends of the clean-to-high-gain scale along the bottom. No name plate covers them.
inline constexpr Box kCleanWord = {30.f, 305.f, 70.f, 318.f};
inline constexpr Box kHighGainWord = {812.f, 305.f, 880.f, 318.f};

// How far below a star's centre the name plate of the chosen amp begins and ends.
inline constexpr float kPlateT = 37.f;
inline constexpr float kPlateB = 75.f;
inline constexpr float kCustomPlateT = 41.f; // lower, so it clears the names beside it
inline constexpr float kCustomPlateB = 88.f; // with edit and delete

// The name plate as drawn. At the edge of the map it moves further in than its star.
inline Box ChosenPlate(const Pt& at, float half, bool custom)
{
  const float cx = std::clamp(at.x, kMapL + half + 4.f, kMapR - half - 12.f);
  return {cx - half, at.y + (custom ? kCustomPlateT : kPlateT), cx + half, at.y + (custom ? kCustomPlateB : kPlateB)};
}
// The two lines under the Dual Amp partner, where nothing is in their way. On the factory page
// PlaceNames may put them elsewhere.
inline Box PartnerPlate(const Pt& at, float half)
{
  return {at.x - half, at.y + 47.f, at.x + half, at.y + 74.f};
}

namespace detail
{
inline constexpr float kArtHalf = 20.f; // what a small star fills
inline constexpr float kStarGap = 58.f; // between two small stars
inline constexpr float kRingGap = 25.f; // between a small star's centre and the ring
inline constexpr float kPartnerHalf = kPartnerRing + 2.f;
inline constexpr float kPartnerPlateHalf = 48.f;
inline constexpr float kPartnerTop = 125.f; // its plate still fits above its ring
inline constexpr float kRowB = 77.f; // the button row and the chips end here

// From the pinned star outwards, everybody stays behind the one before.
template <typename Coordinate>
void KeepOrder(std::vector<Pt>& p, int pin, const std::array<int, kFactoryCount>& order, float gap, Coordinate of)
{
  const auto at = [&](int i) -> float& { return of(p[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])]); };
  const int from = static_cast<int>(std::find(order.begin(), order.end(), pin) - order.begin());
  for (int i = from + 1; i < kFactoryCount; ++i)
    at(i) = std::max(at(i), at(i - 1) + gap);
  for (int i = from - 1; i >= 0; --i)
    at(i) = std::min(at(i), at(i + 1) - gap);
}

// Pushes `q` away from `c`; the enlarged star `c` gives way by its small share.
inline void Push(Pt& q, Pt& c, float dx, float dy, float share)
{
  q.x += dx * (1.f - share);
  q.y += dy * (1.f - share);
  c.x -= dx * share;
  c.y -= dy * share;
}
} // namespace detail

// `chosen` and `partner` are catalog indices, -1 when that amp is not on this page. `rowR` is
// how far the button row reaches right now; the ring of an enlarged star stays clear of it.
inline std::vector<Pt> LayoutFactory(int chosen, int partner, float rowR)
{
  using namespace detail;
  const std::vector<Pt>& home = FactoryBase();
  std::vector<Pt> p = home;
  const int pin = chosen >= 0 ? chosen : partner;
  if (pin < 0)
    return p;

  const auto of = [](int i) { return static_cast<std::size_t>(i); };
  constexpr float kChosenGives = 0.25f; // the share of a push the chosen amp takes itself
  constexpr float kChosenGivesPartner = 0.35f;
  const auto highest = [&](float x, float ring) {
    const float aside = std::clamp((x - rowR) / ring, 0.f, 1.f);
    return std::max(kMapT + ring + 4.f, kRowB + ring * std::sqrt(1.f - aside * aside) + 4.f);
  };
  // Everybody is drawn back home all the time, which is what keeps a choice a mere nudge.
  const auto draw = [&](int i, float share) {
    p[of(i)].x += (home[of(i)].x - p[of(i)].x) * share;
    p[of(i)].y += (home[of(i)].y - p[of(i)].y) * share;
  };

  constexpr int kSettle = 70; // the last passes only make room
  for (int pass = 0; pass < 90; ++pass)
  {
    if (chosen >= 0)
      draw(chosen, pass < kSettle ? 0.25f : 0.f);
    for (int i = 0; i < kFactoryCount; ++i)
    {
      if (i == chosen)
        continue;
      draw(i, pass < kSettle ? 0.08f : 0.f);
      Pt& q = p[of(i)];
      const bool big = i == partner;
      if (chosen >= 0)
      {
        Pt& c = p[of(chosen)];
        const float share = big ? kChosenGivesPartner : kChosenGives;
        // Clear of the ring ...
        const float need = kRingRadius + (big ? kPartnerHalf + 4.f : kRingGap);
        float dx = q.x - c.x;
        float dy = q.y - c.y;
        float d = std::max(1.f, std::hypot(dx, dy));
        if (d < need)
          Push(q, c, dx * (need - d) / d, dy * (need - d) / d, share);
        // ... and of the name plate.
        const float room = big ? kPartnerHalf + 6.f : kArtHalf + 3.f;
        const Box plate = ChosenPlate(c, kHomes[chosen].plate, false);
        dx = q.x - std::clamp(q.x, plate.L, plate.R);
        dy = q.y - 4.f - std::clamp(q.y - 4.f, plate.T, plate.B);
        d = std::hypot(dx, dy);
        if (d < 0.5f)
          q.x += q.x < c.x ? -4.f : 4.f;
        else if (d < room)
          Push(q, c, dx * (room - d) / d, dy * (room - d) / d, share);
        // The partner's own plate goes under its star: beside the chosen amp's, not on it.
        if (big)
        {
          const Box own = PartnerPlate(q, kPartnerPlateHalf);
          const float into = std::min(own.R, plate.R) - std::max(own.L, plate.L) + 4.f;
          if (into > 0.f && into < kPartnerPlateHalf && own.T < plate.B && plate.T < own.B)
            Push(q, c, q.x < c.x ? -into : into, 0.f, share);
        }
      }
      for (int j = 0; j < kFactoryCount; ++j)
      {
        if (j == i || j == chosen)
          continue;
        Pt& o = p[of(j)];
        const float need = big || j == partner ? kPartnerHalf + kRingGap - 3.f : kStarGap;
        const float dx = o.x - q.x;
        const float dy = o.y - q.y;
        const float d = std::max(1.f, std::hypot(dx, dy));
        if (d < need)
          Push(o, q, dx * (need - d) / d, dy * (need - d) / d, 0.5f);
      }
    }
    for (int i = 0; i < kFactoryCount; ++i)
    {
      Pt& q = p[of(i)];
      if (i == chosen)
      {
        q.x = std::clamp(q.x, kMapL + kRingRadius + 9.f, kMapR - kRingRadius - 6.f);
        const Box plate = ChosenPlate(q, kHomes[chosen].plate, false);
        const bool byWord = plate.L < kCleanWord.R || plate.R > kHighGainWord.L;
        q.y = std::clamp(q.y, highest(q.x, kRingRadius), (byWord ? kCleanWord.T : 318.f) - kPlateB);
      }
      else if (i == partner)
      {
        q.x = std::clamp(q.x, 52.f, 846.f);
        // Right above the chosen amp there is no height to spare, and its plate goes beside it.
        const bool above = chosen >= 0 && std::fabs(q.x - p[of(chosen)].x) < kPartnerHalf * 0.5f;
        q.y = std::clamp(q.y, std::max(highest(q.x, kPartnerHalf), above ? kPartnerTop - 10.f : kPartnerTop), 246.f);
      }
      else
      {
        q.x = std::clamp(q.x, 58.f, 848.f);
        q.y = std::clamp(q.y, 104.f, 270.f);
      }
    }
    KeepOrder(p, pin, GainOrder(), 4.f, [](Pt& q) -> float& { return q.x; });
    KeepOrder(p, pin, EraOrder(), 2.f, [](Pt& q) -> float& { return q.y; });
  }
  return p;
}

} // namespace volum::atlas
