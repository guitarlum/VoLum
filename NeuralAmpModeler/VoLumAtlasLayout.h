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

  for (int pass = 0; pass < 90; ++pass)
  {
    if (chosen >= 0)
      draw(chosen, 0.25f);
    for (int i = 0; i < kFactoryCount; ++i)
    {
      if (i == chosen)
        continue;
      draw(i, 0.08f);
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
        const float room = big ? kPartnerHalf : kArtHalf + 3.f;
        const Box plate = ChosenPlate(c, kHomes[chosen].plate, false);
        dx = q.x - std::clamp(q.x, plate.L, plate.R);
        dy = q.y - 4.f - std::clamp(q.y - 4.f, plate.T, plate.B);
        d = std::hypot(dx, dy);
        if (d < 0.5f)
          q.x += q.x < c.x ? -4.f : 4.f;
        else if (d < room)
          Push(q, c, dx * (room - d) / d, dy * (room - d) / d, share);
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
        const bool byClean = ChosenPlate(q, kHomes[chosen].plate, false).L < kCleanWord.R;
        q.y = std::clamp(q.y, highest(q.x, kRingRadius), (byClean ? kCleanWord.T : 318.f) - kPlateB);
      }
      else if (i == partner)
      {
        q.x = std::clamp(q.x, 52.f, 846.f);
        q.y = std::clamp(q.y, highest(q.x, kPartnerHalf), 244.f);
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

// --- The custom page ------------------------------------------------------------------
// A loose grid in library order. A row opens up for the chosen amp and the partner: the
// rows below move down and the stars beside them move apart. Every amp keeps its row and
// its place in it, so nothing has to be found again after a choice.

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
inline Box AddAmpBox(float scroll)
{
  const Pt p = CustomCell(0);
  return {p.x - 32.f, p.y - scroll - 28.f, p.x + 32.f, p.y - scroll + 42.f};
}
inline int CustomRow(int index)
{
  return (index + 1) / kCustomColumns;
}

inline std::vector<Pt> CustomBase(int count)
{
  std::vector<Pt> base;
  base.reserve(static_cast<std::size_t>(std::max(0, count)));
  for (int i = 0; i < count; ++i)
    base.push_back(CustomCell(i + 1));
  return base;
}

inline std::vector<Pt> LayoutCustom(int count, int chosen, int partner)
{
  std::vector<Pt> p = CustomBase(count);
  if (chosen == partner || partner >= count)
    partner = -1;
  if (chosen >= count)
    chosen = -1;

  enum class Size
  {
    Star,
    Partner,
    Chosen
  };
  const auto size = [&](int i) { return i == chosen ? Size::Chosen : (i == partner ? Size::Partner : Size::Star); };
  // Between two neighbours: rings, plates and names of both stay apart.
  const auto gap = [&](int a, int b) {
    const Size s = std::max(size(a), size(b));
    const Size t = std::min(size(a), size(b));
    if (s == Size::Chosen)
      return t == Size::Partner ? 166.f : 120.f;
    // Eight in a row with both enlarged amps among them: every pixel counts.
    return s == Size::Partner ? 98.f : 94.f;
  };
  const auto leftmost = [&](int i) { return i == 0 ? 168.f : (size(i) == Size::Star ? 54.f : 78.f); };
  const auto rightmost = [&](int i) { return size(i) == Size::Star ? 836.f : 812.f; };

  float down = 0.f;
  for (int row = 0; row <= CustomRow(count - 1) && count > 0; ++row)
  {
    const int first = std::max(0, row * kCustomColumns - 1);
    const int last = std::min(count, (row + 1) * kCustomColumns - 1) - 1;
    const auto here = [&](int i) { return i >= first && i <= last; };
    for (int i = first; i <= last; ++i)
      p[static_cast<std::size_t>(i)].y += down;
    if (!here(chosen) && !here(partner))
      continue;

    // An enlarged star hangs a little lower: its ring clears the row above.
    if (here(partner))
      p[static_cast<std::size_t>(partner)].y += 20.f;
    if (here(chosen))
      p[static_cast<std::size_t>(chosen)].y += 36.f;
    down += here(chosen) ? 75.f : 50.f;

    const auto x = [&](int i) -> float& { return p[static_cast<std::size_t>(i)].x; };
    const int pin = here(chosen) ? chosen : partner;
    x(pin) = std::clamp(x(pin), leftmost(pin), rightmost(pin));
    for (int i = pin + 1; i <= last; ++i)
      x(i) = std::max(x(i), x(i - 1) + gap(i - 1, i));
    for (int i = pin - 1; i >= first; --i)
      x(i) = std::min(x(i), x(i + 1) - gap(i, i + 1));
    for (int i = last; i >= first; --i)
      x(i) = std::min(x(i), i == last ? rightmost(i) : std::min(rightmost(i), x(i + 1) - gap(i, i + 1)));
    for (int i = first; i <= last; ++i)
      x(i) = std::max(x(i), i == first ? leftmost(i) : std::max(leftmost(i), x(i - 1) + gap(i - 1, i)));
  }
  return p;
}

// Where the stars of a page lie. `chosen` and `partner` index into the page, -1 means
// that amp is not on it.
inline std::vector<Pt> LayoutStars(bool customPage, int count, int chosen, int partner, float rowR = kCompare.R)
{
  return customPage ? LayoutCustom(count, chosen, partner) : LayoutFactory(chosen, partner, rowR);
}

// How far the custom page scrolls: names, plates and buttons of the last rows included.
inline float CustomMaxScroll(const std::vector<Pt>& stars, int chosen, int partner = kNoStar)
{
  float bottom = 0.f;
  for (std::size_t i = 0; i < stars.size(); ++i)
  {
    const bool big = static_cast<int>(i) == chosen;
    const bool mid = static_cast<int>(i) == partner;
    bottom = std::max(bottom, stars[i].y + (big ? kCustomPlateB + 8.f : (mid ? 80.f : 52.f)));
  }
  return std::max(0.f, bottom - kMapB);
}

inline float ScrollToShow(float starY, float scroll, float maxScroll)
{
  const float top = starY - kRingRadius - 8.f - kCustomClipT;
  const float bottom = starY + kCustomPlateB + 8.f - kMapB;
  if (scroll > top)
    scroll = top;
  if (scroll < bottom)
    scroll = bottom;
  return std::clamp(scroll, 0.f, std::max(0.f, maxScroll));
}

} // namespace volum::atlas
