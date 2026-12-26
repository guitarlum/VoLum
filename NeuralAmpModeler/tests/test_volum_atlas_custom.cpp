// Night Atlas: the sky of the user's own amps. Which of them form a constellation, where its
// stars lie, how they make room for the amps in use and how the sky pans.

#include "third_party/doctest.h"

#include "../VoLumAtlasCustom.h"
#include "../VoLumAtlasNames.h"
#include "../VoLumAtlasPick.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

using namespace volum::atlas;

namespace
{

const std::vector<std::string> kStudio = {"Mesa Clean",       "Mesa Crunch",       "Mesa Lead",      "Friedman BE-100",
                                          "Vox AC30",         "Mesa Rhythm Tight", "Friedman Dirty", "Fender Twin",
                                          "Two Rock Studio",  "Fender Deluxe",     "Hiwatt 100",     "Fender Bassman",
                                          "Friedman Smallbox"};

// A big library: families of every size and loners in between.
std::vector<std::string> Library(int count)
{
  const char* kFamilies[] = {"Mesa", "Friedman", "Fender", "Peavey 5150", "Soldano"};
  std::vector<std::string> names;
  for (int i = 0; i < count; ++i)
    names.push_back(i % 4 == 3 ? "Loner" + std::to_string(i)
                               : std::string(kFamilies[(i * i) % 5]) + " Take " + std::to_string(i));
  return names;
}

const std::vector<std::vector<std::string>>& Libraries()
{
  static const std::vector<std::vector<std::string>> kAll = [] {
    std::vector<std::vector<std::string>> all = {kStudio, Library(20), Library(50)};
    for (int count = 1; count <= 9; ++count)
    {
      std::vector<std::string> family;
      for (int i = 0; i < count; ++i)
        family.push_back("Mesa " + std::to_string(i));
      all.push_back(family);
    }
    return all;
  }();
  return kAll;
}

// Every amp chosen, alone and with some of the others as Dual Amp partner.
template <typename Check>
void ForEveryChoice(const Check& check)
{
  for (const auto& names : Libraries())
  {
    const CustomSky sky = MakeCustomSky(names);
    const int count = static_cast<int>(names.size());
    CAPTURE(count);
    for (int chosen = -1; chosen < count; ++chosen)
      for (int partner = -1; partner < count; partner += count > 20 ? 3 : 1)
      {
        if (partner == chosen && partner >= 0)
          continue;
        CAPTURE(chosen);
        CAPTURE(partner);
        check(sky, LayoutCustom(sky, chosen, partner), chosen, partner);
      }
  }
}

// The plates stay on screen, so ask for them in the middle of it: the sky is panned anyway.
Box PlateAt(const Pt& p, bool chosen)
{
  const Pt middle{450.f, p.y};
  Box b = chosen ? ChosenPlate(middle, kCustomPlateHalf, true) : PartnerPlate(middle, kCustomPartnerHalf);
  b.L += p.x - middle.x;
  b.R += p.x - middle.x;
  return b;
}

const Pt& At(const std::vector<Pt>& stars, int i)
{
  return stars[static_cast<std::size_t>(i)];
}

} // namespace

TEST_CASE("custom sky: amps that share their first word form a constellation with that name")
{
  const auto groups = GroupAmps(kStudio);
  REQUIRE(groups.size() == 4);
  CHECK(groups[0].label == "Mesa");
  CHECK(groups[0].members == std::vector<int>{0, 1, 2, 5}); // in library order, wherever they stand
  CHECK(groups[1].label == "Friedman");
  CHECK(groups[1].members == std::vector<int>{3, 6, 12});
  CHECK(groups[2].label == "Fender");
  CHECK(groups[2].members == std::vector<int>{7, 9, 11});
  CHECK(groups[3].label.empty()); // the rest share the sky without a name
  CHECK(groups[3].members == std::vector<int>{4, 8, 10});

  // The label is all the words they share, however they are written.
  CHECK(GroupAmps({"JCM800 Lead Bright", "jcm800  lead dark"})[0].label == "JCM800 Lead");
  // A word that says nothing about the amp is no family.
  CHECK(GroupAmps({"The Twin", "The Beast"})[0].label.empty());
  CHECK(GroupAmps({"My Clean", "My Lead"})[0].label.empty());
  CHECK(GroupAmps({"", " ", "Vox"}).size() == 1);
  CHECK(GroupAmps({}).empty());
}

TEST_CASE("custom sky: a big family becomes several constellations, numbered like stars")
{
  std::vector<std::string> names;
  for (int i = 0; i < 17; ++i)
    names.push_back("Mesa " + std::to_string(i));
  const auto groups = GroupAmps(names);
  REQUIRE(groups.size() == 3);
  CHECK(groups[0].label == "Mesa I");
  CHECK(groups[1].label == "Mesa II");
  CHECK(groups[2].label == "Mesa III");
  for (const auto& group : groups)
  {
    CHECK(group.members.size() >= 5); // about equally large, no lone leftover
    CHECK(group.members.size() <= static_cast<std::size_t>(kMostStars));
  }
}

TEST_CASE("custom sky: every amp has one star, and the same library shows the same sky")
{
  for (const auto& names : Libraries())
  {
    const CustomSky sky = MakeCustomSky(names);
    CHECK(std::set<int>(sky.order.begin(), sky.order.end()).size() == names.size());
    CHECK(sky.order.size() == names.size());
    const CustomSky again = MakeCustomSky(names);
    for (std::size_t i = 0; i < names.size(); ++i)
    {
      CHECK(sky.base[i].x == again.base[i].x);
      CHECK(sky.base[i].y == again.base[i].y);
      const auto& members = sky.groups[static_cast<std::size_t>(sky.groupOf[i])].members;
      CHECK(std::count(members.begin(), members.end(), static_cast<int>(i)) == 1);
    }
    for (const auto& [a, b] : sky.lines) // no line joins two families
      CHECK(sky.groupOf[static_cast<std::size_t>(a)] == sky.groupOf[static_cast<std::size_t>(b)]);
  }
}

TEST_CASE("custom sky: every shape joins all its stars and lies between the buttons and its name")
{
  for (int count = 1; count <= kMostStars; ++count)
  {
    CAPTURE(count);
    const Shape& shape = ShapeFor(count);
    REQUIRE(shape.stars.size() == static_cast<std::size_t>(count));
    std::set<int> joined;
    for (const auto& [a, b] : shape.lines)
    {
      joined.insert(a);
      joined.insert(b);
    }
    CHECK(joined.size() == (count == 1 ? 0u : static_cast<std::size_t>(count)));
    for (std::size_t i = 0; i < shape.stars.size(); ++i)
    {
      const Pt& p = shape.stars[i];
      CHECK(p.y - 28.f >= kCustomClipT);
      CHECK(p.y + 40.f <= kConstellationNameT); // its own name ends above the constellation's
      if (i > 0)
        CHECK(p.x >= shape.stars[i - 1].x); // the wheel walks left to right
      for (std::size_t j = 0; j < i; ++j)
        CHECK((p.x - shape.stars[j].x >= kNameStep || std::fabs(p.y - shape.stars[j].y) >= kRowStep));
    }
  }
}

TEST_CASE("custom sky: no star comes near another, whichever amps are in use")
{
  ForEveryChoice([](const CustomSky&, const std::vector<Pt>& stars, int chosen, int partner) {
    const auto reach = [&](int i) { return i == chosen ? kRingRadius : (i == partner ? kPartnerRing : 19.f); };
    float tightest = 1.0e6f;
    for (int i = 0; i < static_cast<int>(stars.size()); ++i)
      for (int j = 0; j < i; ++j)
        tightest = std::min(
          tightest, std::hypot(At(stars, i).x - At(stars, j).x, At(stars, i).y - At(stars, j).y) - reach(i) - reach(j));
    CHECK(tightest >= 6.f);
  });
}

TEST_CASE("custom sky: a choice moves nobody past anybody, and the chosen amp stays where it was clicked")
{
  ForEveryChoice([](const CustomSky& sky, const std::vector<Pt>& stars, int chosen, int partner) {
    if (chosen >= 0)
      CHECK(At(stars, chosen).x == At(sky.base, chosen).x);
    else if (partner >= 0)
      CHECK(At(stars, partner).x == At(sky.base, partner).x);
    bool inOrder = true;
    for (std::size_t k = 1; k < sky.order.size(); ++k)
      inOrder = inOrder && At(stars, sky.order[k]).x >= At(stars, sky.order[k - 1]).x;
    CHECK(inOrder);
    for (int i = 0; i < static_cast<int>(stars.size()); ++i)
      if (i != chosen && i != partner)
        CHECK(At(stars, i).y == At(sky.base, i).y);
  });
}

TEST_CASE("custom sky: names, plates and pictures never cover each other")
{
  ForEveryChoice([](const CustomSky&, const std::vector<Pt>& stars, int chosen, int partner) {
    std::vector<Box> names;
    for (int i = 0; i < static_cast<int>(stars.size()); ++i)
    {
      const Pt& p = At(stars, i);
      if (i == chosen || i == partner)
        names.push_back(PlateAt(p, i == chosen));
      else
      {
        const float half = CustomLabelWidth(stars, i, chosen, partner) * 0.5f;
        CHECK(half * 2.f >= 88.f); // room for about twelve letters
        names.push_back({p.x - half, p.y + 27.f, p.x + half, p.y + 42.f});
      }
    }
    int covered = 0;
    for (std::size_t i = 0; i < names.size(); ++i)
      for (std::size_t j = 0; j < names.size(); ++j)
      {
        if (i == j)
          continue;
        const Pt& p = stars[j];
        covered += names[i].Overlaps(names[j]) ? 1 : 0;
        covered += names[i].Overlaps({p.x - 17.f, p.y - 24.f, p.x + 17.f, p.y + 17.f}) ? 1 : 0;
      }
    CHECK(covered == 0);
    // An amp in use stays between the buttons and the scrollbar.
    for (const int used : {chosen, partner})
      if (used >= 0)
      {
        const float ring = used == chosen ? kRingRadius : kPartnerRing;
        CHECK(At(stars, used).y - 2.f - ring >= kCustomClipT);
        CHECK(names[static_cast<std::size_t>(used)].B <= kMapB - 12.f);
      }
  });
}

TEST_CASE("custom sky: a name takes a second line only where no star is below it")
{
  const std::vector<Pt> stars = {{100.f, 110.f}, {120.f, 176.f}, {300.f, 110.f}, {390.f, 176.f}};
  CHECK_FALSE(SecondLineFree(stars, 0, 40.f)); // straight below
  CHECK(SecondLineFree(stars, 2, 40.f));
  CHECK_FALSE(SecondLineFree(stars, 2, 70.f)); // so wide that it reaches the next one
  CHECK(SecondLineFree(stars, 3, 90.f)); // stars above do not matter
}

TEST_CASE("custom sky: a star says what its constellation does not say yet")
{
  const std::vector<std::string> names = {
    "Mesa Clean", "Mesa Lead Bright", "MESA", "Vox AC30", "Mesa 7", "Mesa Take 12"};
  const CustomSky sky = MakeCustomSky(names);
  REQUIRE(sky.groups[0].label == "Mesa");
  const auto rest = [&](int i) { return RestOfName(sky, i, names[static_cast<std::size_t>(i)]); };
  CHECK(rest(0) == "Clean");
  CHECK(rest(1) == "Lead Bright");
  CHECK(rest(2) == "MESA"); // never without a name
  CHECK(rest(3) == "Vox AC30"); // under no constellation
  CHECK(rest(4) == "Mesa 7"); // a bare number is no name
  CHECK(rest(5) == "Take 12");
  CHECK(Capitals("Friedman be") == "FRIEDMAN BE");
  CHECK(Capitals("K\xC3\xB6nig") == "K\xC3\xB6nig"); // rather as written than half raised
}

TEST_CASE("custom sky: a constellation's name steps aside for the plate of an amp in use")
{
  const Box low{180.f, 270.f, 340.f, 310.f};
  CHECK(ConstellationNameX(100.f, 400.f, 60.f, {}, kConstellationNameT) == doctest::Approx(250.f));
  for (const float l : {100.f, 170.f})
  {
    const float x = ConstellationNameX(l, 400.f, 60.f, {low}, kConstellationNameT);
    CHECK((x + 30.f <= low.L - 4.f || x - 30.f >= low.R + 4.f));
  }
  const Box high{180.f, 200.f, 340.f, 260.f};
  CHECK(ConstellationNameX(100.f, 400.f, 60.f, {high}, kConstellationNameT) == doctest::Approx(250.f));
}

TEST_CASE("custom sky: a small library is all in view, a big one pans to every amp")
{
  int scrolling = 0;
  for (const auto& names : Libraries())
  {
    const CustomSky sky = MakeCustomSky(names);
    const int count = static_cast<int>(names.size());
    CAPTURE(count);
    for (int chosen = 0; chosen < count; ++chosen)
    {
      CAPTURE(chosen);
      const auto stars = LayoutCustom(sky, chosen, kNoStar);
      const PanRange range = CustomPan(stars, chosen);
      scrolling += range.scrolls ? 1 : 0;
      CHECK(range.lo <= range.hi);
      // From either end the sky pans until ring and plate of the chosen amp are in view.
      for (const float from : {range.lo, range.hi})
      {
        const float pan = PanToShow(At(stars, chosen).x, from, range);
        const float x = At(stars, chosen).x - pan;
        CHECK(pan >= range.lo);
        CHECK(pan <= range.hi);
        CHECK(x - kCustomPlateHalf >= kSkyL);
        CHECK(x + kCustomPlateHalf <= kSkyR);
        // In view already: nothing moves under the pointer.
        CHECK(PanToShow(At(stars, chosen).x, pan, range) == doctest::Approx(pan));
      }
      for (int i = 0; i < count; ++i) // the ends of the sky are really its ends
      {
        CHECK(At(stars, i).x - range.lo >= kSkyL + kNameHalf);
        CHECK(At(stars, i).x - range.hi <= kSkyR - kNameHalf);
      }
    }
  }
  CHECK(scrolling > 50);
  CHECK_FALSE(CustomPan(LayoutCustom(MakeCustomSky(Library(7)), 2, kNoStar), 2).scrolls);
  CHECK_FALSE(CustomPan({}, kNoStar).scrolls);
}

TEST_CASE("custom sky: Add amp stands still, clear of the buttons and of the sky that pans")
{
  const Box add = AddAmpBox();
  CHECK(add.T > kCustomClipT);
  CHECK(add.B < kMapB);
  CHECK(add.L > kMapL);
  CHECK(add.R <= kSkyL);
}

TEST_CASE("custom sky: a sweep settles on one star wherever the pointer rests, and it is the one below it")
{
  for (const auto& names : {kStudio, Library(20)})
  {
    const CustomSky sky = MakeCustomSky(names);
    const int count = static_cast<int>(names.size());
    std::vector<std::vector<Pt>> layouts;
    for (int i = 0; i < count; ++i)
      layouts.push_back(LayoutCustom(sky, i, kNoStar));
    const auto zooms = [&](int lit) {
      std::vector<float> z(static_cast<std::size_t>(count), 0.f);
      z[static_cast<std::size_t>(lit)] = 1.f;
      return z;
    };
    int restless = 0;
    int elsewhere = 0;
    const float right = At(sky.base, sky.order.back()).x + 60.f;
    for (float x = -60.f; x < right; x += 17.f)
      for (float y = 84.f; y < 306.f; y += 13.f)
        for (int start = 0; start < count; start += 3)
        {
          StarFlight flight;
          int lit = start;
          flight.Go(layouts[static_cast<std::size_t>(lit)], zooms(lit), false);
          int changes = 0;
          float done = 1.f;
          for (int frame = 0; frame < 300; ++frame)
          {
            if (const int next = NearestStar(flight.Now(), x, y, lit); next != lit)
            {
              lit = next;
              ++changes;
              flight.Go(layouts[static_cast<std::size_t>(lit)], zooms(lit), true);
              done = 0.f;
            }
            if (done >= 1.f)
              break;
            done += 0.12f;
            flight.Advance(done);
          }
          restless += flight.Flying() || changes > 8 ? 1 : 0;
          for (int i = 0; i < count; ++i)
            elsewhere += i != lit && std::hypot(At(flight.Now(), i).x - x, At(flight.Now(), i).y - y) < 20.f ? 1 : 0;
        }
    CHECK(restless == 0);
    CHECK(elsewhere == 0);
  }
}

TEST_CASE("custom sky: with 50 amps the lane that is panned away keeps a chip, wherever the sky stands")
{
  const CustomSky sky = MakeCustomSky(Library(50));
  const int left = sky.order[2];
  const int right = sky.order[47];
  MapView v;
  v.dual = true;
  v.main = kCustomBase + left;
  v.support = kCustomBase + right;
  const auto stars = LayoutCustom(sky, left, right);
  const PanRange range = CustomPan(stars, left, right);
  REQUIRE(range.scrolls);
  int two = 0;
  for (float pan = range.lo; pan <= range.hi; pan += 25.f)
  {
    CAPTURE(pan);
    const auto inSight = [&](int id) {
      const float x = At(stars, id - kCustomBase).x - pan;
      return x > kSkyL && x < kSkyR - 4.f;
    };
    const auto chips = ChipsFor(v, v.main, inSight);
    CHECK(chips.size() == static_cast<std::size_t>((inSight(v.main) ? 0 : 1) + (inSight(v.support) ? 0 : 1)));
    CHECK(chips.size() >= 1); // too far apart to be seen together
    two += chips.size() == 2 ? 1 : 0;
  }
  CHECK(two > 5);
}
