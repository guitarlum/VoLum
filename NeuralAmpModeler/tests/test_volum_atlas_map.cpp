// Night Atlas star map: positions, hit-testing and stepping of BUILD's amp browser.

#include "third_party/doctest.h"

#include "../VoLumAmpeteCatalog.h"
#include "../VoLumAtlasNames.h"
#include "../VoLumAtlasModel.h"
#include "../VoLumAtlasPick.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <vector>

using namespace volum::atlas;

namespace
{

// The names under the stars as drawn at 1x, in catalog order: in one line and in two.
const std::vector<NameWidth> kNameWidths = {{63.1f, 38.7f}, {88.0f, 43.5f}, {67.8f, 40.5f}, {96.7f, 62.1f},
                                            {86.5f, 47.0f}, {88.7f, 61.6f}, {85.0f, 53.7f}, {72.1f, 44.0f},
                                            {96.1f, 48.6f}, {69.3f, 44.0f}, {75.2f, 38.4f}, {80.9f, 39.1f},
                                            {84.1f, 43.1f}, {82.3f, 40.3f}, {58.5f, 33.1f}};

std::vector<Pt> Factory(int chosen, int partner = kNoStar, float rowR = kCompare.R)
{
  return LayoutStars(false, kFactoryCount, chosen, partner, rowR);
}
std::vector<Pt> Custom(int count, int chosen, int partner = kNoStar)
{
  return LayoutStars(true, count, chosen, partner);
}

std::vector<float> ZoomsFor(std::size_t count, int chosen, int partner)
{
  std::vector<float> zooms(count, 0.f);
  if (partner >= 0)
    zooms[static_cast<std::size_t>(partner)] = kPartnerZoom;
  if (chosen >= 0)
    zooms[static_cast<std::size_t>(chosen)] = 1.f;
  return zooms;
}

float Apart(const Pt& a, const Pt& b)
{
  return std::hypot(a.x - b.x, a.y - b.y);
}

// The picture of a small star.
Box Art(const Pt& p)
{
  return {p.x - 19.f, p.y - 23.f, p.x + 19.f, p.y + 15.f};
}

// How far the middle of that picture stays from a box. It is round, about 17 px.
float ArtGap(const Pt& p, const Box& b)
{
  return std::hypot(p.x - std::clamp(p.x, b.L, b.R), p.y - 4.f - std::clamp(p.y - 4.f, b.T, b.B));
}

// How far the ring round `p` stays from a box.
float RingGap(const Pt& p, const Box& b)
{
  return std::hypot(std::clamp(p.x, b.L, b.R) - p.x, std::clamp(p.y - 2.f, b.T, b.B) - p.y + 2.f);
}

} // namespace

TEST_CASE("atlas: every bundled amp has a character and a star on the map")
{
  REQUIRE(kFactoryCount == volum::kAmpCount);
  for (const auto& c : kCharacters)
  {
    CHECK(c.gain >= 0.f);
    CHECK(c.gain <= 10.f);
    CHECK(c.era >= 0.f);
    CHECK(c.era <= 10.f);
    CHECK(c.tagline[0] != '\0');
    CHECK(std::strlen(c.tagline) <= 30); // fits the name plate, see kHomes
  }
  REQUIRE(static_cast<int>(FactoryBase().size()) == kFactoryCount);
}

TEST_CASE("atlas: across the map is clean to high gain, up is modern, and no amp ever passes another")
{
  // Every choice, every pair, and every length of the button row.
  int looked = 0;
  for (int chosen = -1; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
      for (const float rowR : {kCompare.R, kLaneHint.R, kMapR})
      {
        if (chosen >= 0 && partner == chosen)
          continue;
        const auto stars = Factory(chosen, partner, rowR);
        int swapped = 0;
        for (int a = 0; a < kFactoryCount; ++a)
          for (int b = 0; b < kFactoryCount; ++b)
          {
            if (kCharacters[a].gain < kCharacters[b].gain)
              swapped += stars[a].x < stars[b].x ? 0 : 1;
            if (kCharacters[a].era > kCharacters[b].era)
              swapped += stars[a].y < stars[b].y ? 0 : 1;
          }
        CAPTURE(chosen);
        CAPTURE(partner);
        CHECK(swapped == 0);
        ++looked;
      }
  CHECK(looked > 600);
  for (int a = 0; a < kFactoryCount; ++a)
    for (int b = a + 1; b < kFactoryCount; ++b)
    {
      // Two amps on one line would make the order a matter of luck.
      CHECK(kCharacters[a].gain != kCharacters[b].gain);
      CHECK(kCharacters[a].era != kCharacters[b].era);
    }
}

TEST_CASE("atlas: a choice only nudges the stars, so an amp is found where it was")
{
  const auto& home = FactoryBase();
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const auto stars = Factory(chosen, partner);
      float most = 0.f;
      for (int i = 0; i < kFactoryCount; ++i)
        most = std::max(most, Apart(stars[i], home[i]));
      CHECK(most <= (partner < 0 ? 34.f : 60.f));
      CHECK(Apart(stars[chosen], home[chosen]) <= 30.f);
    }
}

TEST_CASE("atlas: whichever amp is chosen, no star hides another and all stay on the map")
{
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
  {
    CAPTURE(chosen);
    const auto stars = Factory(chosen);
    const auto zooms = ZoomsFor(stars.size(), chosen, -1);
    const Box plate = ChosenPlate(stars[chosen], kHomes[chosen].plate, false);
    CHECK(plate.L >= kMapL);
    CHECK(plate.R <= kMapR);
    CHECK(plate.B <= kMapB);
    CHECK(stars[chosen].x - kRingRadius >= kMapL + 8.f); // the whole ring, so every channel
    CHECK(stars[chosen].x + kRingRadius <= kMapR - 4.f);
    for (int i = 0; i < kFactoryCount; ++i)
    {
      CAPTURE(i);
      CHECK(HitStar(stars, zooms, {}, 0.f, stars[i].x, stars[i].y) == i);
      if (i != chosen)
      {
        CHECK(Art(stars[i]).L >= kMapL + 14.f);
        CHECK(Art(stars[i]).R <= kMapR);
        CHECK(Art(stars[i]).T >= kChips[0].B); // never behind the button row
        CHECK(Art(stars[i]).B <= 306.f); // nor in the gain scale
        CHECK(Apart(stars[chosen], stars[i]) >= kRingRadius + 19.f);
        CHECK(ArtGap(stars[i], plate) >= 17.f);
      }
      for (int j = i + 1; j < kFactoryCount; ++j)
        if (i != chosen && j != chosen)
        {
          CAPTURE(j);
          // The brackets round the previous amp never cut into a neighbour's picture.
          CHECK(Apart(stars[i], stars[j]) >= kPreviousRing + 24.f);
        }
    }
  }
}

TEST_CASE("atlas: MODERN and VINTAGE are whole or not there, never half behind an amp")
{
  int left = 0;
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
  {
    CAPTURE(chosen);
    const Pt at = Factory(chosen)[chosen];
    const Box ring = {at.x - kRingRadius, at.y - kRingRadius, at.x + kRingRadius, at.y + kRingRadius};
    const std::vector<Box> inUse = {ring, ChosenPlate(at, kHomes[chosen].plate, false)};
    CHECK(WordShows(kModernWord, inUse)); // no amp is both clean and modern enough to reach it
    if (WordShows(kVintageWord, inUse))
      continue;
    ++left;
    CHECK(chosen == 12); // Sebago, at the clean end
  }
  CHECK(left == 1);
}

TEST_CASE("atlas: with Dual Amp the partner star gets room too")
{
  int tight = 0;
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = 0; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const auto stars = Factory(chosen, partner, kLaneHint.R);
      const auto zooms = ZoomsFor(stars.size(), chosen, partner);
      CHECK(Apart(stars[partner], stars[chosen]) >= kRingRadius + kPartnerRing - 8.f);
      CHECK(stars[chosen].x - kRingRadius >= kMapL + 8.f);
      CHECK(stars[partner].x - kPartnerRing >= kMapL + 2.f);
      for (int i = 0; i < kFactoryCount; ++i)
      {
        CHECK(HitStar(stars, zooms, {}, 0.f, stars[i].x, stars[i].y) == i);
        if (i == chosen || i == partner)
          continue;
        CHECK(Apart(stars[chosen], stars[i]) >= kRingRadius + 11.f);
        CHECK(Apart(stars[partner], stars[i]) >= kPartnerRing + 11.f);
        CHECK(ArtGap(stars[i], ChosenPlate(stars[chosen], kHomes[chosen].plate, false)) >= 15.f);
        tight += Apart(stars[chosen], stars[i]) < kRingRadius + 17.f ? 1 : 0;
        tight += Apart(stars[partner], stars[i]) < kPartnerRing + 17.f ? 1 : 0;
      }
    }
  CHECK(tight <= 6); // of 5460: a ring that touches the edge of a picture
}

TEST_CASE("atlas: with Dual Amp both names can be read, whichever two amps are in use")
{
  const std::vector<Box> row{kFactoryTab, kCustomTab, kKeepPedals, kCompare, kLaneHint};
  int looked = 0;
  int below = 0;
  for (int chosen = -1; chosen < kFactoryCount; ++chosen)
    for (int partner = 0; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const auto stars = Factory(chosen, partner, kLaneHint.R);
      const float half = kNameWidths[static_cast<std::size_t>(partner)].line * 0.5f + 4.f;
      const Box second = PlacePartnerPlate(stars, chosen, partner, half, row);
      // What the page draws is what PlaceNames keeps the other names away from.
      const Box drawn = PlaceNames(stars, kNameWidths, chosen, partner, row)[static_cast<std::size_t>(partner)].box;
      CHECK(drawn.L == doctest::Approx(second.L));
      CHECK(drawn.T == doctest::Approx(second.T));
      CHECK(second.W() == doctest::Approx(half * 2.f));
      CHECK(second.L >= kMapL);
      CHECK(second.R <= kMapR);
      CHECK(second.T >= kMapT);
      CHECK(second.B <= kMapB);
      CHECK_FALSE(second.Overlaps(kCleanWord));
      CHECK_FALSE(second.Overlaps(kHighGainWord));
      for (const Box& used : row)
        CHECK_FALSE(second.Overlaps(used));
      if (chosen >= 0)
      {
        CHECK_FALSE(second.Overlaps(ChosenPlate(stars[chosen], kHomes[chosen].plate, false)));
        CHECK(RingReach(stars, chosen, second) >= kRingRadius);
      }
      CHECK(RingReach(stars, partner, second) >= 20.f); // its own picture stays in sight
      CHECK(RingReach(stars, partner, second) <= kPartnerRing + 12.f); // and the name belongs to it
      for (int i = 0; i < kFactoryCount; ++i)
        if (i != chosen && i != partner)
          CHECK(ArtGap(stars[i], second) >= 15.f);
      ++looked;
      below += second.T == doctest::Approx(stars[partner].y + 47.f) ? 1 : 0;
    }
  CHECK(looked == 225);
  CHECK(below > 110); // under its star is the rule, elsewhere the exception
}

TEST_CASE("atlas: the name plate of an amp in use leaves CLEAN and HIGH GAIN readable")
{
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const Box plate = ChosenPlate(Factory(chosen, partner)[chosen], kHomes[chosen].plate, false);
      CHECK_FALSE(plate.Overlaps(kCleanWord));
      CHECK_FALSE(plate.Overlaps(kHighGainWord));
    }
}

TEST_CASE("atlas: a click in the middle of a flight hits the star it was aimed at")
{
  int moved = 0;
  for (int from = 0; from < kFactoryCount; ++from)
    for (int to = 0; to < kFactoryCount; ++to)
    {
      if (from == to)
        continue;
      StarFlight flight;
      flight.Go(Factory(from), ZoomsFor(kFactoryCount, from, -1), false);
      flight.Go(Factory(to), ZoomsFor(kFactoryCount, to, -1), true);
      for (const float at : {0.f, 0.05f, 0.15f, 0.3f, 0.5f, 0.8f, 1.f})
      {
        flight.Advance(at);
        CAPTURE(from);
        CAPTURE(to);
        CAPTURE(at);
        for (int i = 0; i < kFactoryCount; ++i)
        {
          CAPTURE(i);
          const Pt& p = flight.Now()[i];
          CHECK(HitStar(flight.Now(), flight.Zooms(), {}, 0.f, p.x, p.y) == i);
          moved += Apart(p, flight.Goal()[i]) > 20.f ? 1 : 0;
        }
      }
    }
  CHECK(moved > 200); // stars really were elsewhere than where they were heading
}

TEST_CASE("atlas: the picture of a small star beats the ring and disc it passes")
{
  const std::vector<Pt> stars = {{400.f, 180.f}, {450.f, 180.f}};
  const std::vector<float> zooms = {1.f, 0.1f};
  CHECK(HitStarCore(stars, zooms, 0.f, 450.f, 178.f) == 1);
  CHECK(HitStar(stars, zooms, {}, 0.f, 450.f, 178.f) == 1);
  CHECK(HitStar(stars, zooms, {}, 0.f, 405.f, 178.f) == 0);
  CHECK(HitStarCore(stars, zooms, 0.f, 405.f, 178.f) == -1);
}

TEST_CASE("atlas: a name picks its own star, also where it stands closer to another one")
{
  const std::vector<Pt> stars = {{200.f, 200.f}, {262.f, 200.f}};
  const std::vector<float> zooms = {0.f, 0.f};
  const std::vector<Box> names = {{205.f, 223.f, 285.f, 236.f}, {}};
  CHECK(HitStar(stars, zooms, names, 0.f, 255.f, 230.f) == 0);
  CHECK(HitStar(stars, zooms, {}, 0.f, 255.f, 230.f) == 1);
  CHECK(HitStar(stars, zooms, names, 40.f, 255.f, 190.f) == 0); // scrolled
}

TEST_CASE("atlas: a sweep settles on one star wherever the pointer rests, and it is the one below it")
{
  const auto settles = [](const std::vector<std::vector<Pt>>& layouts, float bottom) {
    const int count = static_cast<int>(layouts.size());
    int restless = 0;
    int elsewhere = 0;
    for (float x = 12.f; x < 890.f; x += 11.f)
      for (float y = 82.f; y < bottom; y += 9.f)
        for (int start = 0; start < count; start += count > 20 ? 7 : 1)
        {
          // As the control does it: every frame of the flight may light another star.
          StarFlight flight;
          int lit = start;
          flight.Go(layouts[static_cast<std::size_t>(lit)], ZoomsFor(layouts[0].size(), lit, -1), false);
          int changes = 0;
          float done = 1.f;
          for (int frame = 0; frame < 200; ++frame)
          {
            const int next = NearestStar(flight.Now(), 0.f, x, y, lit);
            if (next != lit)
            {
              lit = next;
              ++changes;
              flight.Go(layouts[static_cast<std::size_t>(lit)], ZoomsFor(layouts[0].size(), lit, -1), true);
              done = 0.f;
            }
            if (done >= 1.f)
              break;
            done += 0.12f;
            flight.Advance(done);
          }
          restless += flight.Flying() || changes > 4 ? 1 : 0;
          for (int i = 0; i < count; ++i)
            if (i != lit && Apart(flight.Now()[static_cast<std::size_t>(i)], {x, y}) < 20.f)
              ++elsewhere;
        }
    CHECK(restless == 0);
    CHECK(elsewhere == 0);
  };

  std::vector<std::vector<Pt>> factory;
  for (int i = 0; i < kFactoryCount; ++i)
    factory.push_back(Factory(i));
  settles(factory, 318.f);

  std::vector<std::vector<Pt>> custom;
  for (int i = 0; i < 30; ++i)
    custom.push_back(Custom(30, i));
  settles(custom, 500.f);
}

TEST_CASE("atlas: a drag across the sky passes star after star")
{
  const auto& base = FactoryBase();
  for (int i = 0; i < kFactoryCount; ++i)
    CHECK(NearestStar(base, 0.f, base[i].x, base[i].y, (i + 1) % kFactoryCount) == i);
  CHECK(NearestStar({}, 0.f, 10.f, 10.f, -1) == -1);

  std::set<int> seen;
  int lit = -1;
  for (float x = 40.f; x < 880.f; x += 4.f)
  {
    lit = NearestStar(Factory(lit), 0.f, x, 220.f, lit);
    seen.insert(lit);
  }
  CHECK(seen.size() >= 10);
}

TEST_CASE("atlas: stepping walks clean to high gain, then the custom amps, and wraps")
{
  const auto& order = GainOrder();
  for (int i = 0; i + 1 < kFactoryCount; ++i)
    CHECK(StepStar(order[i], 3, 1) == order[i + 1]);
  CHECK(StepStar(order[kFactoryCount - 1], 3, 1) == kCustomBase);
  CHECK(StepStar(kCustomBase + 2, 3, 1) == order[0]);
  CHECK(StepStar(order[0], 3, -1) == kCustomBase + 2);
  CHECK(StepStar(order[0], 0, -1) == order[kFactoryCount - 1]);

  std::set<int> all;
  int at = order[0];
  for (int i = 0; i < kFactoryCount + 50; ++i)
  {
    all.insert(at);
    at = StepStar(at, 50, 1);
  }
  CHECK(all.size() == static_cast<std::size_t>(kFactoryCount + 50));
  CHECK(at == order[0]);
}

TEST_CASE("atlas: a library of 50 custom amps scrolls fully into view without overlap")
{
  constexpr int kCount = 50;
  const auto base = CustomBase(kCount);
  for (int chosen = -1; chosen < kCount; ++chosen)
    for (int partner : {-1, 0, 6, 7, 8, 24, 48, 49})
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const auto stars = Custom(kCount, chosen, partner);
      REQUIRE(stars.size() == base.size());
      const float max = CustomMaxScroll(stars, chosen, partner);
      CHECK(max > 200.f);
      if (chosen >= 0)
      {
        const float shown = ScrollToShow(stars[chosen].y, 0.f, max);
        CHECK(stars[chosen].y - shown + kCustomPlateB <= kMapB); // edit and delete buttons included
        CHECK(stars[chosen].y - shown - 2.f - kRingRadius >= kCustomClipT); // and the whole ring
        CHECK(std::fabs(stars[chosen].x - base[chosen].x) < kCustomStepX);
      }

      // What each amp covers: its art, and the ring, plate and buttons of the enlarged ones.
      const auto covers = [&](int i) {
        const Pt& p = stars[i];
        if (i == chosen)
          return std::vector<Box>{{p.x - 72.f, p.y - 34.f, p.x + 72.f, p.y + 30.f},
                                  {p.x - 52.f, p.y - 54.f, p.x + 52.f, p.y + 40.f},
                                  {p.x - 26.f, p.y - 73.f, p.x + 26.f, p.y + kCustomPlateB}};
        if (i == partner)
          return std::vector<Box>{
            {p.x - 50.f, p.y - 26.f, p.x + 50.f, p.y + 74.f}, {p.x - 26.f, p.y - 51.f, p.x + 26.f, p.y + 74.f}};
        return std::vector<Box>{Art(p)};
      };
      const auto label = [&](int i) {
        const float half = CustomLabelWidth(stars, i, chosen, partner) * 0.5f;
        const float cx = std::clamp(stars[i].x, half, kMapR - half - 12.f);
        return Box{cx - half, stars[i].y + 28.f, cx + half, stars[i].y + 40.f};
      };
      const auto hits = [](const std::vector<Box>& a, const std::vector<Box>& b) {
        int n = 0;
        for (const Box& p : a)
          for (const Box& q : b)
            n += p.Overlaps(q) ? 1 : 0;
        return n;
      };
      int clashes = 0;
      for (int i = 0; i < kCount; ++i)
      {
        CHECK(stars[i].y - max + 40.f <= kMapB);
        const bool plain = i != chosen && i != partner;
        if (plain)
        {
          CHECK(CustomLabelWidth(stars, i, chosen, partner) >= 84.f);
          CHECK(label(i).L >= kMapL);
          CHECK(label(i).R <= kMapR - 8.f); // clear of the scrollbar
        }
        for (int j = 0; j < kCount; ++j)
        {
          if (j == i)
            continue;
          clashes += j > i ? hits(covers(i), covers(j)) : 0;
          clashes += plain ? hits({label(i)}, covers(j)) : 0;
          clashes += plain && j != chosen && j != partner && label(i).Overlaps(label(j)) ? 1 : 0;
        }
        clashes += hits(covers(i), {AddAmpBox(0.f)});
      }
      CHECK(clashes == 0);
    }
  CHECK(CustomMaxScroll(CustomBase(3), -1) == 0.f);
  CHECK(ScrollToShow(500.f, 0.f, 0.f) == 0.f);
}

TEST_CASE("atlas: every custom amp keeps its row and its place in it, whatever is chosen")
{
  constexpr int kCount = 37;
  const auto base = CustomBase(kCount);
  for (int chosen = -1; chosen < kCount; ++chosen)
    for (int partner = -1; partner < kCount; ++partner)
    {
      if (chosen >= 0 && partner == chosen)
        continue;
      const auto stars = Custom(kCount, chosen, partner);
      int wrong = 0;
      for (int i = 0; i < kCount; ++i)
      {
        wrong += std::fabs(stars[i].x - base[i].x) < kCustomStepX ? 0 : 1;
        if (i == 0)
          continue;
        if (CustomRow(i) == CustomRow(i - 1))
          wrong += stars[i].x > stars[i - 1].x + 90.f ? 0 : 1;
        // Row by row further down, by the amps that did not grow.
        for (int j = 0; j < i; ++j)
          if (CustomRow(j) < CustomRow(i) && i != chosen && j != chosen && i != partner && j != partner)
            wrong += stars[j].y < stars[i].y ? 0 : 1;
      }
      CAPTURE(chosen);
      CAPTURE(partner);
      CHECK(wrong == 0);
    }

  // Rows above the choice do not move at all, and beside it only sideways.
  const auto stars = Custom(kCount, 20);
  for (int i = 0; i < kCount; ++i)
    if (CustomRow(i) <= CustomRow(20) && i != 20)
      CHECK(stars[i].y == doctest::Approx(base[i].y));
}

TEST_CASE("atlas: the Add amp ring never sits under a custom star")
{
  const auto stars = Custom(12, 0);
  const Box add = AddAmpBox(0.f);
  for (const Pt& p : stars)
    CHECK_FALSE(add.Padded(-4.f).Contains(p.x, p.y));
  CHECK(add.R <= stars[0].x - kRingRadius); // clear of the first amp's channel ring
}

TEST_CASE("atlas: channel arcs are hit where they are drawn, for one to many channels")
{
  const Pt c{450.f, 180.f};
  for (int count : {1, 2, 4, 6, 9, 16})
    for (int i = 0; i < count; ++i)
    {
      CAPTURE(count);
      CAPTURE(i);
      const Arc arc = ChannelArc(i, count);
      CHECK(arc.from < arc.to);
      const float mid = (arc.from + arc.to) * 0.5f / 57.29578f;
      const float x = c.x + std::sin(mid) * kRingRadius;
      const float y = c.y - 2.f - std::cos(mid) * kRingRadius;
      CHECK(HitChannelArc(c, 0.f, count, x, y) == i);
      CHECK(HitChannelArc(c, 30.f, count, x, y - 30.f) == i);
    }
  CHECK(HitChannelArc(c, 0.f, 4, c.x, c.y) == -1);
  CHECK(HitChannelArc(c, 0.f, 4, c.x, c.y + kRingRadius - 2.f) == -1); // the name plate side
  CHECK(HitChannelArc(c, 0.f, 0, c.x, c.y - kRingRadius) == -1);
}

TEST_CASE("atlas: edit and delete sit side by side below the name plate")
{
  const Pt c{450.f, 180.f};
  CHECK_FALSE(EditButton(c, 0.f).Overlaps(DeleteButton(c, 0.f)));
  CHECK(EditButton(c, 0.f).T >= c.y + 60.f);
  CHECK(EditButton(c, 25.f).T == doctest::Approx(EditButton(c, 0.f).T - 25.f));
}

TEST_CASE("atlas: a star flight comes to rest, and a new choice in mid-flight never jumps")
{
  StarFlight f;
  f.Go({{0.f, 0.f}, {100.f, 0.f}}, {1.f, 0.f}, true);
  CHECK_FALSE(f.Flying()); // nothing to fly from: the first layout is simply there

  f.Go({{40.f, 0.f}, {100.f, 80.f}}, {0.f, 1.f}, true);
  REQUIRE(f.Flying());
  CHECK(f.Now()[0].x == doctest::Approx(0.f));
  f.Advance(0.5f);
  const Pt mid = f.Now()[1];
  CHECK(mid.y > 0.f);
  CHECK(mid.y < 80.f);

  f.Go({{0.f, 0.f}, {100.f, 0.f}}, {1.f, 0.f}, true);
  CHECK(f.Now()[1].y == doctest::Approx(mid.y));

  // Later than the end is the end. Anything still flying here would repaint for ever.
  f.Advance(7.f);
  CHECK_FALSE(f.Flying());
  CHECK(f.Now()[1].y == doctest::Approx(0.f));
  CHECK(f.Zooms()[0] == doctest::Approx(1.f));

  // A deleted amp changes the number of stars: no flight, and no stale index.
  f.Go({{5.f, 5.f}}, {1.f}, true);
  CHECK_FALSE(f.Flying());
  CHECK(f.Now()[0].x == doctest::Approx(5.f));
}

TEST_CASE("atlas: amp names never cover each other, whichever amps are chosen")
{
  REQUIRE(static_cast<int>(kNameWidths.size()) == kFactoryCount);
  int touching = 0; // names on a ring, over all 210 pairs
  int covering = 0; // names on a picture, over all 2940 names
  int misread = 0; // names closer to another star than to their own
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      std::vector<Box> row{kFactoryTab, kCustomTab, kKeepPedals, kCompare};
      if (partner >= 0)
        row.push_back(kLaneHint); // SUPPORT is the lane being edited
      const auto stars = Factory(chosen, partner, row.back().R);
      const auto labels = PlaceNames(stars, kNameWidths, chosen, partner, row);
      REQUIRE(labels.size() == stars.size());
      const Box plate = ChosenPlate(stars[chosen], kHomes[chosen].plate, false);
      const Box second = partner >= 0 ? labels[static_cast<std::size_t>(partner)].box : Box{};
      for (int i = 0; i < kFactoryCount; ++i)
      {
        if (i == chosen || i == partner)
          continue;
        CAPTURE(i);
        const Box& a = labels[static_cast<std::size_t>(i)].box;
        CHECK(a.L >= kMapL);
        CHECK(a.R <= kMapR);
        CHECK(a.B <= kMapB);
        CHECK(a.T >= kMapT);
        CHECK(SharedArea(a, plate) <= (partner < 0 ? 0.f : 40.f));
        CHECK(SharedArea(a, second) == 0.f);
        for (const Box& used : row)
          CHECK_FALSE(a.Overlaps(used));
        CHECK(RingReach(stars, chosen, a) >= (partner < 0 ? kRingRadius : kRingRadius - 12.f));
        CHECK(RingReach(stars, partner, a) >= kPartnerRing - 14.f);
        touching += RingReach(stars, partner, a) < kPartnerRing || RingReach(stars, chosen, a) < kRingRadius ? 1 : 0;
        const auto away = [&](int star) {
          const Pt& p = stars[static_cast<std::size_t>(star)];
          return std::hypot(p.x - std::clamp(p.x, a.L, a.R), p.y - 6.f - std::clamp(p.y - 6.f, a.T, a.B));
        };
        bool other = false;
        for (int j = 0; j < kFactoryCount; ++j)
          if (j != chosen && j != partner)
          {
            const Pt& p = stars[static_cast<std::size_t>(j)];
            other = other || away(j) < away(i);
            covering += SharedArea(a, {p.x - 17.f, p.y - 27.f, p.x + 17.f, p.y + 14.f}) > 12.f ? 1 : 0;
          }
        if (partner < 0)
          CHECK_FALSE(other);
        misread += other ? 1 : 0;
        for (int j = i + 1; j < kFactoryCount; ++j)
          if (j != chosen && j != partner)
            CHECK_FALSE(a.Padded(-0.5f).Overlaps(labels[static_cast<std::size_t>(j)].box.Padded(-0.5f)));
      }
    }
  CHECK(touching <= 24);
  CHECK(covering <= 60);
  CHECK(misread <= 24);
}

TEST_CASE("atlas: the button row is one line, and neither a ring nor a name stands behind it")
{
  const std::vector<Box> full{kFactoryTab, kCustomTab, kKeepPedals, kCompare, kLaneHint, kChips[0], kChips[1]};
  for (std::size_t i = 0; i + 1 < full.size(); ++i)
    CHECK(full[i].R + 3.f <= full[i + 1].L);
  CHECK(full.back().R <= kMapR);
  CHECK(kChips[0].B <= kCustomClipT); // the custom page scrolls underneath
  CHECK(kCompareIdle.L == kCompare.L);

  for (int chosen = -1; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
      for (std::size_t used = 4; used <= full.size(); ++used)
      {
        // With both amps in sight there is no chip.
        if (partner == chosen || (used > 5 && chosen >= 0 && partner >= 0))
          continue;
        CAPTURE(chosen);
        CAPTURE(partner);
        CAPTURE(used);
        const std::vector<Box> row(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(used));
        const auto stars = Factory(chosen, partner, used > 5 ? kMapR : row.back().R);
        const auto labels = PlaceNames(stars, kNameWidths, chosen, partner, row);
        for (const Box& box : row)
        {
          if (chosen >= 0)
            CHECK(RingGap(stars[chosen], box) >= kRingRadius + 1.f);
          if (partner >= 0)
            CHECK(RingGap(stars[partner], box) >= kPartnerRing + 1.f);
          for (int i = 0; i < kFactoryCount; ++i)
            if (i != chosen && i != partner)
              CHECK_FALSE(labels[static_cast<std::size_t>(i)].box.Overlaps(box));
        }
      }
}

TEST_CASE("atlas: the card of a star never covers the name of an amp in use")
{
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      const auto stars = Factory(chosen, partner);
      std::vector<Box> keep{ChosenPlate(stars[chosen], kHomes[chosen].plate, false)};
      if (partner >= 0)
        keep.push_back(PlacePartnerPlate(
          stars, chosen, partner, kNameWidths[static_cast<std::size_t>(partner)].line * 0.5f + 4.f, {}));
      for (int i = 0; i < kFactoryCount; ++i)
      {
        if (i == chosen || i == partner)
          continue;
        CAPTURE(chosen);
        CAPTURE(partner);
        CAPTURE(i);
        const Box card = PlaceStarCard(stars[i], 172.f, 32.f, keep);
        CHECK(card.L >= kMapL);
        CHECK(card.R <= kMapR);
        CHECK(card.T >= kChips[0].B);
        CHECK(card.B <= kMapB);
        for (const Box& plate : keep)
          CHECK_FALSE(card.Overlaps(plate));
        CHECK_FALSE(card.Contains(stars[i].x, stars[i].y - 2.f));
      }
    }
}

TEST_CASE("atlas: a custom name uses the room it has and stops before its neighbours")
{
  CHECK(CustomLabelWidth(CustomBase(1), 0, -1) == doctest::Approx(138.f));
  // The last amp of a row and the first of the next are neighbours in the list only.
  CHECK(CustomLabelWidth(CustomBase(8), 7, -1) == doctest::Approx(138.f));
  const auto row = CustomBase(3);
  for (int i = 0; i < 3; ++i)
    CHECK(CustomLabelWidth(row, i, -1) < row[1].x - row[0].x);
}

TEST_CASE("atlas: a sweep over many amps loads only the one it rests on")
{
  RestingPick pick;
  CHECK_FALSE(pick.Rested(1.0e9));
  double now = 5.0e8; // days after boot: the clock must still tell 10 ms apart
  for (int star = 0; star < kFactoryCount; ++star)
  {
    pick.Rest(star, now);
    now += 90.0; // a held arrow key or a quick drag never waits this long
    CHECK_FALSE(pick.Rested(now));
  }
  CHECK_FALSE(pick.Rested(now + 25.0));
  CHECK(pick.Rested(now + 35.0));
  CHECK(pick.Take() == kFactoryCount - 1);
  // Taken once: nothing is left to load again or to undo a recall that comes later.
  CHECK_FALSE(pick.Active());
  CHECK(pick.Take() == kNoStar);

  pick.Rest(3, now);
  pick.Cancel();
  CHECK_FALSE(pick.Rested(now + 1000.0));
}

TEST_CASE("atlas: what a star click means depends on the lane being edited")
{
  MapView v;
  v.main = 7;
  CHECK(v.Partner() == kNoStar);
  CHECK(ClickMeans(v, 7, 7) == StarClick::Nothing); // never reloads the amp that plays
  CHECK(ClickMeans(v, 7, 8) == StarClick::Pick);

  // SUPPORT is empty and wanted: any star will do, the MAIN amp included.
  v.dual = true;
  v.pickingSupport = true;
  CHECK(ClickMeans(v, 7, 7) == StarClick::Pick);
  CHECK(ClickMeans(v, 7, kCustomBase + 2) == StarClick::Pick);

  // Both lanes filled: the other lane's star switches lanes instead of replacing an amp.
  v.pickingSupport = false;
  v.support = 8;
  CHECK(v.Focus() == 7);
  CHECK(v.Partner() == 8);
  CHECK(ClickMeans(v, 7, 8) == StarClick::SwapLane);
  CHECK(ClickMeans(v, 7, 9) == StarClick::Pick);
  v.supportFocused = true;
  CHECK(v.Focus() == 8);
  CHECK(v.Partner() == 7);
  CHECK(ClickMeans(v, 8, 7) == StarClick::SwapLane);
  CHECK(ClickMeans(v, 8, 8) == StarClick::Nothing);

  // One amp in both lanes has one star; a click on it changes nothing.
  v.main = 8;
  CHECK(ClickMeans(v, 8, 8) == StarClick::Nothing);
}

TEST_CASE("atlas: amps in use that are out of sight stand in the button row, both of them")
{
  const auto nothing = [](int) { return false; };
  const auto all = [](int) { return true; };
  MapView v;
  v.main = 4;
  auto chips = ChipsFor(v, 4, nothing);
  REQUIRE(chips.size() == 1);
  CHECK(chips[0].id == 4);
  CHECK(chips[0].focused);
  CHECK(ChipsFor(v, 4, all).empty());

  // FACTORY is open and both lanes play custom amps.
  v.dual = true;
  v.main = kCustomBase + 1;
  v.support = kCustomBase + 40;
  chips = ChipsFor(v, v.main, nothing);
  REQUIRE(chips.size() == 2);
  CHECK(chips[0].id == v.main);
  CHECK(chips[0].focused); // a click shows it
  CHECK_FALSE(chips[0].support);
  CHECK(chips[1].id == v.support);
  CHECK_FALSE(chips[1].focused); // a click edits it
  CHECK(chips[1].support);

  // MAIN stays first while SUPPORT is edited.
  v.supportFocused = true;
  chips = ChipsFor(v, v.support, nothing);
  REQUIRE(chips.size() == 2);
  CHECK(chips[0].id == v.main);
  CHECK_FALSE(chips[0].focused);
  CHECK(chips[1].focused);
  CHECK_FALSE(ChipBox(0, 2).Overlaps(ChipBox(1, 2)));
  CHECK(ChipBox(0, 1).L == ChipBox(1, 2).L); // one chip alone keeps to the right

  // One amp in both lanes is one chip.
  v.main = v.support;
  chips = ChipsFor(v, v.support, nothing);
  REQUIRE(chips.size() == 1);
  CHECK(chips[0].both);

  // SUPPORT is still to be picked: only MAIN is in use.
  v.supportFocused = false;
  v.support = kNoStar;
  v.pickingSupport = true;
  CHECK(ChipsFor(v, v.main, nothing).size() == 1);
}

TEST_CASE("atlas: with 50 custom amps the lane that is rows away keeps a chip, wherever the page is scrolled")
{
  constexpr int kCount = 50;
  MapView v;
  v.dual = true;
  v.main = kCustomBase + 1;
  v.support = kCustomBase + 47;
  const auto stars = Custom(kCount, 1, 47);
  const float max = CustomMaxScroll(stars, 1, 47);
  int two = 0;
  for (float scroll = 0.f; scroll <= max; scroll += 10.f)
  {
    CAPTURE(scroll);
    const auto inSight = [&](int id) {
      const float y = stars[static_cast<std::size_t>(id - kCustomBase)].y - scroll;
      return y > kCustomClipT + 4.f && y < kMapB - 4.f;
    };
    const auto chips = ChipsFor(v, v.main, inSight);
    CHECK(chips.size() == static_cast<std::size_t>((inSight(v.main) ? 0 : 1) + (inSight(v.support) ? 0 : 1)));
    CHECK(chips.size() >= 1); // they are too far apart to be seen together
    two += chips.size() == 2 ? 1 : 0;
  }
  CHECK(two > 5);
}

TEST_CASE("atlas: A/B goes back and forth between the last two amps, in either lane")
{
  MapMemory memory;
  MapView v;
  v.main = 3;
  CHECK(PreviousStar(memory, v) == kNoStar);

  const auto pick = [&](int star, int sweptFrom = kNoStar) {
    const MapView before = v;
    (v.supportFocused ? v.support : v.main) = star;
    RememberPrevious(memory, before, v, sweptFrom);
  };
  pick(kCustomBase + 2); // factory to custom
  for (int i = 0; i < 5; ++i)
  {
    const int here = v.Focus();
    const int back = PreviousStar(memory, v);
    REQUIRE(back != kNoStar);
    pick(back);
    CHECK(PreviousStar(memory, v) == here);
  }
  CHECK(v.main == 3);

  // A sweep that rested twice on its way still leads back to where it started ...
  pick(5, 3);
  pick(8, 3);
  CHECK(PreviousStar(memory, v) == 3);
  // ... unless it ended there.
  pick(3, 3);
  CHECK(PreviousStar(memory, v) == 8);

  // SUPPORT has its own two amps.
  v.dual = true;
  MapView before = v;
  v.support = 6;
  RememberPrevious(memory, before, v, kNoStar);
  v.supportFocused = true;
  CHECK(PreviousStar(memory, v) == kNoStar); // nothing before the first one
  pick(9);
  CHECK(PreviousStar(memory, v) == 6);
  v.supportFocused = false;
  CHECK(PreviousStar(memory, v) == 8);

  // While a star is wanted for SUPPORT there is nothing to go back to.
  v.support = kNoStar;
  v.pickingSupport = true;
  CHECK(PreviousStar(memory, v) == kNoStar);
}

TEST_CASE("atlas: a name breaks where both lines come out about equally long")
{
  const auto measure = [](const std::string& s) { return static_cast<float>(s.size()); };
  CHECK(NameBreak("Orange", measure) == std::string::npos);
  CHECK(NameBreak("Marshall 2204", measure) == 8);
  CHECK(NameBreak("Bad Cat Mini Cat", measure) == 7);
}
