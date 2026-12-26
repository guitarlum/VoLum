// Night Atlas star map: positions, hit-testing and stepping of BUILD's amp browser.

#include "third_party/doctest.h"

#include "../VoLumAmpeteCatalog.h"
#include "../VoLumAtlasModel.h"
#include "../VoLumAtlasPick.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <vector>

using namespace volum::atlas;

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
    CHECK(std::strlen(c.tagline) <= 30); // fits the name plate, see kPlateHalf
  }
  REQUIRE(static_cast<int>(FactoryBase().size()) == kFactoryCount);
}

TEST_CASE("atlas: across the map is clean to high gain, up is modern")
{
  const auto& order = GainOrder();
  CHECK(kCharacters[order.front()].gain < 2.f);
  CHECK(kCharacters[order.back()].gain > 9.f);
  const auto& base = FactoryBase();
  // The spread may nudge neighbours, but a clearly dirtier amp is always further right.
  for (int a = 0; a < kFactoryCount; ++a)
    for (int b = 0; b < kFactoryCount; ++b)
      if (kCharacters[a].gain + 1.6f < kCharacters[b].gain)
        CHECK(base[a].x < base[b].x);
  CHECK(base[4].y < base[10].y); // Fryette (modern) above Orange OD120 (vintage)
}

TEST_CASE("atlas: whichever amp is chosen, no star hides another and all stay on the map")
{
  const auto& base = FactoryBase();
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
  {
    CAPTURE(chosen);
    const auto stars = LayoutStars(base, false, chosen, -1);
    for (int i = 0; i < kFactoryCount; ++i)
    {
      CAPTURE(i);
      const float half = i == chosen ? 0.f : 28.f;
      CHECK(stars[i].x - half >= kMapL);
      CHECK(stars[i].x + half <= kMapR);
      if (i != chosen)
        CHECK(stars[i].y - 25.f >= kDockedChip.B); // the art never touches the button row
      CHECK(stars[i].y + 40.f <= kMapB);
      CHECK(HitStar(stars, chosen, 0.f, stars[i].x, stars[i].y) == i);
      for (int j = i + 1; j < kFactoryCount; ++j)
      {
        CAPTURE(j);
        const bool big = i == chosen || j == chosen;
        const float d = std::hypot(stars[i].x - stars[j].x, stars[i].y - stars[j].y);
        CHECK(d > (big ? 104.f : 50.f));
      }
    }
    // Under the buttons in the top left corner nothing can be clicked by accident.
    for (const Box& button : {kFactoryTab, kCustomTab, kKeepPedals})
      for (int i = 0; i < kFactoryCount; ++i)
        if (i != chosen)
          CHECK_FALSE((std::fabs(stars[i].x - button.MW()) < 28.f && stars[i].y - 26.f < button.B));
  }
}

TEST_CASE("atlas: with Dual Amp the partner star gets room too")
{
  const auto& base = FactoryBase();
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = 0; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const auto stars = LayoutStars(base, false, chosen, partner);
      CHECK(std::hypot(stars[partner].x - stars[chosen].x, stars[partner].y - stars[chosen].y) > 125.f);
      CHECK(HitStar(stars, chosen, 0.f, stars[partner].x, stars[partner].y) == partner);
    }
}

TEST_CASE("atlas: a drag across the sky picks from resting positions, so it cannot flicker")
{
  const auto& base = FactoryBase();
  for (int i = 0; i < kFactoryCount; ++i)
    CHECK(NearestStar(base, 0.f, base[i].x, base[i].y) == i);
  CHECK(NearestStar({}, 0.f, 10.f, 10.f) == -1);

  std::set<int> seen;
  for (float x = 40.f; x < 880.f; x += 4.f)
    seen.insert(NearestStar(base, 0.f, x, 190.f));
  CHECK(seen.size() >= 8);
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
      const auto stars = LayoutStars(base, true, chosen, partner);
      REQUIRE(stars.size() == base.size());
      const float max = CustomMaxScroll(stars, chosen);
      CHECK(max > 200.f);
      if (chosen >= 0)
      {
        const float shown = ScrollToShow(stars[chosen].y, 0.f, max);
        CHECK(stars[chosen].y - shown + 85.f <= kMapB); // edit and delete buttons included
        CHECK(stars[chosen].y - shown - 86.f >= kCustomClipT); // and the whole ring
        // It opens where it was, give or take one cell.
        CHECK(std::fabs(stars[chosen].x - base[chosen].x) < kCustomStepX);
        CHECK(std::fabs(stars[chosen].y - base[chosen].y) < kCustomStepY);
      }

      // What each amp covers: its art, and the ring, plate and buttons of the enlarged ones.
      const auto art = [&](int i) {
        const Pt& p = stars[i];
        if (i == chosen)
          return Box{p.x - 86.f, p.y - 86.f, p.x + 86.f, p.y + 85.f};
        if (i == partner)
          return Box{p.x - 52.f, p.y - 54.f, p.x + 52.f, p.y + 86.f};
        return Box{p.x - 28.f, p.y - 31.f, p.x + 28.f, p.y + 25.f};
      };
      const auto label = [&](int i) {
        const float half = CustomLabelWidth(stars, i, chosen, partner) * 0.5f;
        return Box{stars[i].x - half, stars[i].y + 28.f, stars[i].x + half, stars[i].y + 39.f};
      };
      int clashes = 0;
      for (int i = 0; i < kCount; ++i)
      {
        CHECK(stars[i].y - max + 40.f <= kMapB);
        const bool plain = i != chosen && i != partner;
        if (plain)
        {
          CHECK(CustomLabelWidth(stars, i, chosen, partner) >= 90.f);
          CHECK(label(i).L >= kMapL);
          CHECK(label(i).R <= kMapR - 8.f); // clear of the scrollbar
        }
        for (int j = 0; j < kCount; ++j)
        {
          if (j == i)
            continue;
          clashes += art(i).Overlaps(art(j)) ? 1 : 0;
          clashes += plain && label(i).Overlaps(art(j)) ? 1 : 0;
          clashes += plain && j != chosen && j != partner && label(i).Overlaps(label(j)) ? 1 : 0;
        }
        clashes += art(i).Overlaps(AddAmpBox(0.f)) ? 1 : 0;
      }
      CHECK(clashes == 0);
    }
  CHECK(CustomMaxScroll(CustomBase(3), -1) == 0.f);
  CHECK(ScrollToShow(500.f, 0.f, 0.f) == 0.f);
}

TEST_CASE("atlas: only the custom amps between two choices move")
{
  const auto base = CustomBase(50);
  const auto before = LayoutStars(base, true, 20, -1);
  const auto after = LayoutStars(base, true, 23, -1);
  for (int i = 0; i < 50; ++i)
  {
    CAPTURE(i);
    if (i < 18 || i > 36)
    {
      CHECK(before[i].x == doctest::Approx(after[i].x));
      CHECK(before[i].y == doctest::Approx(after[i].y));
    }
  }
}
TEST_CASE("atlas: the Add amp ring never sits under a custom star")
{
  const auto stars = LayoutStars(CustomBase(12), true, 0, -1);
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
  CHECK(f.At(0).x == doctest::Approx(0.f));
  f.Advance(0.5f);
  const Pt mid = f.At(1);
  CHECK(mid.y > 0.f);
  CHECK(mid.y < 80.f);

  f.Go({{0.f, 0.f}, {100.f, 0.f}}, {1.f, 0.f}, true);
  CHECK(f.At(1).y == doctest::Approx(mid.y));

  // Later than the end is the end. Anything still flying here would repaint for ever.
  f.Advance(7.f);
  CHECK_FALSE(f.Flying());
  CHECK(f.At(1).y == doctest::Approx(0.f));
  CHECK(f.Zoom(0) == doctest::Approx(1.f));

  // A deleted amp changes the number of stars: no flight, and no stale index.
  f.Go({{5.f, 5.f}}, {1.f}, true);
  CHECK_FALSE(f.Flying());
  CHECK(f.At(0).x == doctest::Approx(5.f));
}

TEST_CASE("atlas: amp names never cover each other, whichever amps are chosen")
{
  // The names as drawn at 1x, in catalog order.
  const std::vector<float> widths = {
    65.f, 90.f, 69.f, 98.f, 88.f, 90.f, 87.f, 74.f, 98.f, 71.f, 77.f, 82.f, 86.f, 84.f, 60.f};
  REQUIRE(static_cast<int>(widths.size()) == kFactoryCount);
  int touching = 0; // names on a partner's ring, over all 210 pairs
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
    {
      if (partner == chosen)
        continue;
      CAPTURE(chosen);
      CAPTURE(partner);
      const auto stars = LayoutStars(FactoryBase(), false, chosen, partner);
      std::vector<Box> row{kFactoryTab, kCustomTab, kKeepPedals};
      if (partner >= 0)
        row.push_back(kLaneHint); // SUPPORT is the lane being edited
      const auto labels = PlaceLabels(stars, widths, chosen, partner, row);
      REQUIRE(labels.size() == stars.size());
      const Pt& c = stars[static_cast<std::size_t>(chosen)];
      const Box plate{c.x - kPlateHalf + 3.f, c.y + 45.f, c.x + kPlateHalf - 3.f, c.y + 83.f};
      for (int i = 0; i < kFactoryCount; ++i)
      {
        if (i == chosen || i == partner)
          continue;
        const Box& a = labels[static_cast<std::size_t>(i)];
        CHECK(a.L >= kMapL);
        CHECK(a.R <= kMapR);
        CHECK(a.B <= kMapB);
        CHECK(a.T >= kMapT);
        CHECK_FALSE(a.Padded(-0.5f).Overlaps(plate));
        for (const Box& used : row)
          CHECK_FALSE(a.Overlaps(used));
        // Clear of both rings; with two amps on the page the tip of a name may touch one.
        CHECK(RingReach(stars, chosen, a) >= (partner < 0 ? kRingRadius : kRingRadius - 22.f));
        CHECK(RingReach(stars, partner, a) >= kPartnerRing - 16.f);
        touching += RingReach(stars, partner, a) < kPartnerRing ? 1 : 0;
        for (int j = i + 1; j < kFactoryCount; ++j)
          if (j != chosen && j != partner)
            CHECK_FALSE(a.Padded(-0.5f).Overlaps(labels[static_cast<std::size_t>(j)].Padded(-0.5f)));
      }
    }
  CHECK(touching <= 12);
}

TEST_CASE("atlas: a name moves out of the way of the chip in the button row")
{
  const std::vector<float> widths(static_cast<std::size_t>(kFactoryCount), 84.f);
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
  {
    CAPTURE(chosen);
    const auto stars = LayoutStars(FactoryBase(), false, chosen, -1);
    const auto labels = PlaceLabels(stars, widths, chosen, -1, {kFactoryTab, kCustomTab, kKeepPedals, kDockedChip});
    for (int i = 0; i < kFactoryCount; ++i)
      if (i != chosen)
        CHECK_FALSE(labels[static_cast<std::size_t>(i)].Overlaps(kDockedChip));
  }
}

TEST_CASE("atlas: the chip of an amp on the other page covers neither the buttons nor a chosen amp")
{
  CHECK(kDockedChip.L > kLaneHint.R);
  CHECK(kDockedChip.R <= kMapR);
  CHECK(kDockedChip.B < kCustomClipT); // the custom page scrolls underneath the button row
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
  {
    CAPTURE(chosen);
    const auto stars = LayoutStars(FactoryBase(), false, chosen, -1);
    CHECK(stars[static_cast<std::size_t>(chosen)].y - 2.f - kRingRadius > kDockedChip.B);
  }
}

TEST_CASE("atlas: a custom name uses the room it has and stops before its neighbours")
{
  CHECK(CustomLabelWidth(CustomBase(1), 0, -1) == doctest::Approx(138.f));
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
