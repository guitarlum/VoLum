// BUILD's signal line: section geometry, picture dots, drags and value labels.

#include "third_party/doctest.h"

#include "../VoLumSignalLineLayout.h"

#include <cmath>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace volum::line;

namespace
{

constexpr Section kEffects[] = {Pitch, Comp, Nam1, Nam2, Chorus, Delay, Reverb, Trem};

EffectState State(int mode, float all)
{
  EffectState e;
  e.on = true;
  e.mode = mode;
  e.n.fill(all);
  return e;
}

int ModeCount(Section s)
{
  return std::max<int>(1, static_cast<int>(ModeNames(s).size()));
}

Box OpenPanel(Section s)
{
  return LensPanel(SectionBoxes(s)[static_cast<std::size_t>(s)]);
}

} // namespace

TEST_CASE("signal line: sections keep the signal order and fill the line exactly")
{
  for (int open = 0; open < kSectionCount; ++open)
    for (float k : {0.f, 0.3f, 1.f})
    {
      const auto boxes = SectionBoxes(static_cast<Section>(open), Amp, k);
      CHECK(boxes.front().L == doctest::Approx(kLineL));
      CHECK(boxes.back().R == doctest::Approx(kLineR));
      for (int i = 1; i < kSectionCount; ++i)
        CHECK(boxes[i].L == doctest::Approx(boxes[i - 1].R));
      if (k == 1.f)
        CHECK(boxes[open].W() == doctest::Approx(kOpenW));
    }
  CHECK(Pitch < Comp);
  CHECK(Comp < Nam1);
  CHECK(Nam1 < Nam2);
  CHECK(Nam2 < Amp);
  CHECK(Amp < Chorus);
  CHECK(Chorus < Delay);
  CHECK(Delay < Reverb);
  CHECK(Reverb < Trem);
}

TEST_CASE("signal line: every effect focus has its own section and back")
{
  std::set<int> seen;
  for (int i = 0; i < kSectionCount; ++i)
  {
    const auto s = static_cast<Section>(i);
    CHECK(SectionForFocus(FocusForSection(s)) == s);
    seen.insert(static_cast<int>(FocusForSection(s)));
  }
  CHECK(seen.size() == kSectionCount);
}

TEST_CASE("signal line: tables carry each setting once and only settings of that effect")
{
  std::set<int> params;
  for (Section s : kEffects)
  {
    const ParamTable t = TableFor(s);
    REQUIRE(t.count <= static_cast<int>(EffectState{}.n.size()));
    for (int i = 0; i < t.count; ++i)
      CHECK(params.insert(t[i].param).second);
    CHECK(SwitchesFor(s).active >= 0);
  }
  for (bool support : {false, true})
    for (int i = 0; i < TableFor(Amp, support).count; ++i)
      CHECK(params.insert(TableFor(Amp, support)[i].param).second);
  CHECK(TableFor(Delay)[kDlyDivision].param == kDelayDivision);
  CHECK(TableFor(Trem)[kTrmDivision].param == kTremoloDivision);
}

TEST_CASE("signal line: every setting of an open effect is on a dot or a rail")
{
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
      for (bool sync : {false, true})
      {
        const std::string name = LongTitle(s);
        CAPTURE(name);
        CAPTURE(mode);
        EffectState e = State(mode, 0.5f);
        e.sync = sync;
        const EffectLens l = LayoutEffectLens(s, mode, OpenPanel(s));
        std::multiset<int> reachable;
        const HandleList h = HandlesFor(s, e, l.pic, true);
        for (int i = 0; i < h.count; ++i)
        {
          if (h[i].xi >= 0)
            reachable.insert(h[i].xi);
          if (h[i].yi >= 0)
            reachable.insert(h[i].yi);
        }
        const RailList rails = RailsFor(s, mode);
        for (int i = 0; i < rails.count; ++i)
          reachable.insert(rails.idx[i]);
        if (IsNam(s))
          reachable.insert(kNamGain);

        std::set<int> expected;
        for (int i = 0; i < TableFor(s).count; ++i)
          expected.insert(i);
        if (s == Pitch && mode == 0)
          expected = {kPitchSemi, kPitchMix, kPitchLevel};
        if (s == Pitch && mode == 1)
          expected = {kPitchUp, kPitchDry, kPitchDown, kPitchLevel};
        if (s == Delay)
          expected.erase(sync ? kDlyTime : kDlyDivision);
        if (s == Trem)
          expected.erase(sync ? kTrmRate : kTrmDivision);
        if (s == Trem && mode != volum::kVoLumTremoloModeHarmonic)
          expected.erase(kTrmCrossover);
        if (s == Reverb && mode != volum::kVoLumReverbModeOktaverb)
          expected.erase(kRevIntensity);
        CHECK(reachable == std::multiset<int>(expected.begin(), expected.end()));
        // The hover card lists exactly what can be pulled.
        const std::vector<int> shown = ShownParams(s, e);
        CHECK(std::set<int>(shown.begin(), shown.end()) == expected);
        CHECK(shown.size() == expected.size());
      }
}

TEST_CASE("signal line: dots stay grabbable inside the picture at any setting")
{
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> pick(0.f, 1.f);
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
      for (int run = 0; run < 400; ++run)
      {
        EffectState e = State(mode, 0.f);
        e.sync = run % 2 == 1;
        for (float& v : e.n)
          v = run == 0 ? 0.f : run == 1 ? 1.f : pick(rng);
        const EffectLens l = LayoutEffectLens(s, mode, OpenPanel(s));
        const HandleList big = HandlesFor(s, e, l.pic, true);
        const std::string name = LongTitle(s);
        CAPTURE(name);
        CAPTURE(mode);
        CAPTURE(run);
        for (int i = 0; i < big.count; ++i)
        {
          CHECK(big[i].x >= l.picture.L);
          CHECK(big[i].x <= l.picture.R);
          CHECK(big[i].y >= l.picture.T);
          CHECK(big[i].y <= l.picture.B);
          CHECK(HitHandle(big, big[i].x, big[i].y, kBigDotReach) == i);
        }
        const Box closed = SectionBoxes(Amp)[static_cast<std::size_t>(s)];
        const HandleList small = HandlesFor(s, e, ClosedPicture(closed), false);
        REQUIRE(small.count == 1);
        CHECK(small[0].x >= closed.L);
        CHECK(small[0].x <= closed.R);
        CHECK(small[0].y >= kClosedClipT);
        CHECK(small[0].y <= kClosedClipB);
      }
}

TEST_CASE("signal line: a dragged dot follows the pointer")
{
  std::mt19937 rng(11);
  std::uniform_real_distribution<float> pick(0.35f, 0.65f);
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
      for (int run = 0; run < 60; ++run)
      {
        EffectState e = State(mode, 0.f);
        for (float& v : e.n)
          v = pick(rng);
        const EffectLens l = LayoutEffectLens(s, mode, OpenPanel(s));
        const HandleList before = HandlesFor(s, e, l.pic, true);
        for (int i = 0; i < before.count; ++i)
        {
          const std::string name = LongTitle(s);
          CAPTURE(name);
          CAPTURE(i);
          const Handle& h = before[i];
          if (h.xi >= 0)
          {
            EffectState moved = e;
            moved.n[h.xi] = DragValue(e.n[h.xi], 6.f, h.perX, false);
            CHECK(HandlesFor(s, moved, l.pic, true)[i].x > h.x);
          }
          if (h.yi >= 0)
          {
            EffectState moved = e;
            moved.n[h.yi] = DragValue(e.n[h.yi], 6.f, h.perY, false); // six pixels up
            CHECK(HandlesFor(s, moved, l.pic, true)[i].y < h.y);
          }
        }
      }
}

TEST_CASE("signal line: value labels never cover each other or another dot")
{
  std::mt19937 rng(23);
  std::uniform_real_distribution<float> pick(0.f, 1.f);
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
    {
      int covered = 0;
      for (int run = 0; run < 600; ++run)
      {
        EffectState e = State(mode, 0.f);
        e.sync = run % 2 == 1;
        for (float& v : e.n)
          v = pick(rng);
        const EffectLens l = LayoutEffectLens(s, mode, OpenPanel(s));
        const HandleList h = HandlesFor(s, e, l.pic, true);
        const auto labels = LabelBoxes(h, TableFor(s), l.picture);
        for (int i = 0; i < h.count; ++i)
        {
          CHECK(labels[i].L >= l.picture.L - 0.01f);
          CHECK(labels[i].R <= l.picture.R + 0.01f);
          CHECK(labels[i].T >= l.picture.T - 0.01f);
          CHECK(labels[i].B <= l.picture.B + 0.01f);
          for (int j = 0; j < h.count; ++j)
          {
            if (j < i && labels[i].Overlaps(labels[j]))
              ++covered;
            if (labels[i].Contains(h[j].x, h[j].y))
              ++covered;
          }
        }
      }
      const std::string name = LongTitle(s);
      CAPTURE(name);
      CAPTURE(mode);
      CHECK(covered == 0);
    }
}

TEST_CASE("signal line: dragging a tempo division right always means a longer note")
{
  // Beats of a quarter note, in the parameter's own order.
  constexpr float kBeats[kDivisionCount] = {2.f, 1.f, 1.5f, 2.f / 3.f, 0.5f, 0.75f, 1.f / 3.f, 0.25f};
  float last = 0.f;
  for (int step = 0; step < kDivisionCount; ++step)
  {
    const int division = DragToDivision(static_cast<float>(step) / static_cast<float>(kDivisionCount - 1));
    CHECK(kBeats[division] > last);
    last = kBeats[division];
    CHECK(DragToDivision(DivisionToDrag(division)) == division);
  }
}

TEST_CASE("signal line: Shift or Ctrl makes a drag four times finer, and values stay in range")
{
  CHECK(DragValue(0.5f, 20.f, 100.f, false) == doctest::Approx(0.7f));
  CHECK(DragValue(0.5f, 20.f, 100.f, true) == doctest::Approx(0.55f));
  CHECK(DragValue(0.5f, 20.f, -100.f, false) == doctest::Approx(0.3f));
  CHECK(DragValue(0.9f, 500.f, 100.f, false) == 1.f);
  CHECK(DragValue(0.1f, -500.f, 100.f, false) == 0.f);
  CHECK(DragValue(0.4f, 10.f, 0.f, false) == 0.4f);
}

TEST_CASE("signal line: an empty NAM slot has no dot to pull")
{
  EffectState e = State(0, 0.5f);
  e.empty = true;
  for (Section s : {Nam1, Nam2})
  {
    CHECK(HandlesFor(s, e, ClosedPicture(SectionBoxes(Amp)[s]), false).count == 0);
    CHECK(HandlesFor(s, e, LayoutEffectLens(s, 0, OpenPanel(s)).pic, true).count == 0);
  }
}

TEST_CASE("signal line: the note length label has room for its word, its value and both arrows")
{
  for (Section s : {Delay, Trem})
  {
    const ParamTable table = TableFor(s);
    int seen = 0;
    for (int i = 0; i < table.count; ++i)
      if (std::string(table[i].label) == "DIVISION")
      {
        ++seen;
        CHECK(RowWidth(table[i]) >= 53.f + 23.f + 2.f * 14.f + 6.f);
      }
    CHECK(seen == 1);
  }
}

TEST_CASE("signal line: controls of an open effect do not overlap")
{
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
    {
      const std::string name = LongTitle(s);
      CAPTURE(name);
      const Box panel = OpenPanel(s);
      const EffectLens l = LayoutEffectLens(s, mode, panel);
      std::vector<Box> boxes = {l.power, l.picture, l.bottomA};
      if (IsNam(s))
      {
        boxes.push_back(l.capture);
        boxes.push_back(RailBox(l.gainRailX, l.railT, l.railH));
      }
      else
        boxes.push_back(l.modes);
      if (s == Delay)
        boxes.push_back(l.bottomB);
      const RailList rails = RailsFor(s, mode);
      for (int i = 0; i < rails.count; ++i)
        boxes.push_back(RailBox(l.railX[i], l.railT, l.railH, l.railHalf));
      for (std::size_t i = 0; i < boxes.size(); ++i)
      {
        CAPTURE(i);
        CHECK(boxes[i].L >= panel.L);
        CHECK(boxes[i].R <= panel.R + 0.01f);
        CHECK(boxes[i].T >= panel.T);
        CHECK(boxes[i].B <= panel.B);
        for (std::size_t j = i + 1; j < boxes.size(); ++j)
        {
          CAPTURE(j);
          CHECK_FALSE(boxes[i].Overlaps(boxes[j].Padded(-0.01f)));
        }
      }
    }
}

TEST_CASE("signal line: the amp section fits both lanes, and equal pans stay grabbable")
{
  const Box panel = OpenPanel(Amp);
  for (bool dual : {false, true})
    for (bool empty : {false, true})
    {
      const AmpLens l = LayoutAmpLens(panel, dual, empty);
      std::vector<Box> boxes = {l.channels,
                                l.dual,
                                l.cabs,
                                l.tone,
                                l.gateSwitch,
                                l.eqSwitch,
                                RailBox(l.inputX, l.railT, l.railH),
                                RailBox(l.gateX, l.railT, l.railH),
                                RailBox(l.outputX, l.railT, l.railH)};
      if (dual)
      {
        boxes.insert(boxes.end(), {l.mainTab, l.supportTab, l.polarity});
        for (float pan : {0.f, 0.5f, 1.f})
        {
          CHECK_FALSE(PanBox(l, pan, false).Overlaps(PanBox(l, pan, true)));
          CHECK(PanBox(l, pan, true).B <= panel.B);
          CHECK(PanBox(l, pan, false).T >= l.gateSwitch.B - 0.01f);
          CHECK(PanBox(l, pan, false).L >= panel.L);
          CHECK(PanBox(l, pan, false).R <= panel.R);
        }
      }
      for (std::size_t i = 0; i < boxes.size(); ++i)
        for (std::size_t j = i + 1; j < boxes.size(); ++j)
        {
          CAPTURE(dual);
          CAPTURE(i);
          CAPTURE(j);
          CHECK_FALSE(boxes[i].Overlaps(boxes[j].Padded(-0.01f)));
        }
    }
  const AmpLens l = LayoutAmpLens(panel, true, false);
  CHECK(ChannelButtonStep(l.channels.W() - 20.f, 6) == doctest::Approx(25.f));
  CHECK(ChannelButtonStep(l.channels.W() - 20.f, 16) * 16.f <= l.channels.W());
}

TEST_CASE("signal line: brackets span their half and keep lock and store apart")
{
  for (int open = 0; open < kSectionCount; ++open)
    for (bool post : {false, true})
      for (bool store : {false, true})
      {
        const auto boxes = SectionBoxes(static_cast<Section>(open));
        const Bracket b = BracketFor(boxes, post, store);
        CHECK(b.span.L >= boxes[post ? Chorus : Pitch].L);
        CHECK(b.span.R <= boxes[post ? Trem : Nam2].R);
        CHECK(b.lock.W() >= 20.f);
        CHECK(b.lock.B <= kSectionT);
        if (store)
          CHECK_FALSE(b.lock.Overlaps(b.store.Padded(-0.01f)));
      }
}

TEST_CASE("signal line: a closed section spells out the setting its small dot changes")
{
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
      for (bool sync : {false, true})
      {
        const std::string name = LongTitle(s);
        CAPTURE(name);
        CAPTURE(mode);
        EffectState e = State(mode, 0.5f);
        e.sync = sync;
        const HandleList h = HandlesFor(s, e, ClosedPicture(SectionBoxes(Amp)[static_cast<std::size_t>(s)]), false);
        REQUIRE(h.count == 1);
        const int headline = HeadlineParam(s, e);
        CHECK((h[0].xi == headline || h[0].yi == headline));
      }
}

TEST_CASE("signal line: mode names on a closed section are the full ones or an obvious cut")
{
  for (Section s : kEffects)
  {
    const auto names = ModeNames(s);
    for (int mode = 0; mode < static_cast<int>(names.size()); ++mode)
    {
      std::string closed = ClosedModeName(s, mode);
      REQUIRE_FALSE(closed.empty());
      CHECK(closed.size() <= 8);
      if (closed.back() == '.')
        closed.pop_back();
      CHECK(std::string(names[static_cast<std::size_t>(mode)]).rfind(closed, 0) == 0);
    }
    // A mode index from a damaged preset shows nothing instead of reading past the list.
    CHECK(std::string(ClosedModeName(s, -1)).empty());
    CHECK(std::string(ClosedModeName(s, 99)).empty());
  }
}

TEST_CASE("signal line: second choices appear only in the modes that have them")
{
  using std::string;
  CHECK(string(SubModeName(Reverb, volum::kVoLumReverbModeOktaverb, 1)) == "SHIMMER");
  CHECK(string(SubModeName(Reverb, volum::kVoLumReverbModeOktaverb, 9)) == "BLOOM");
  CHECK(string(SubModeName(Reverb, 0, 1)).empty());
  CHECK(string(SubModeName(Pitch, volum::kVoLumPitchModeTranspose, volum::kVoLumPitchCharacterPoly)) == "POLY");
  CHECK(string(SubModeName(Pitch, 1, 0)) == "VINTAGE");
  CHECK(string(SubModeName(Delay, 0, 1)).empty());
  // GRIT / WEAR / BLOOM are one parameter under three names.
  CHECK(string(DelayAgeLabel(volum::kVoLumDelayModeDigital)) == "GRIT");
  CHECK(string(DelayAgeLabel(volum::kVoLumDelayModeAnalog)) == "WEAR");
  CHECK(string(DelayAgeLabel(volum::kVoLumDelayModeReverse)) == "BLOOM");
}

TEST_CASE("signal line: a pull along one setting does not smear into the other")
{
  // Straight up with a shaky hand: only the up/down setting moves.
  AxisGate up;
  for (int i = 0; i < 20; ++i)
    up.Move(i % 2 ? 2.f : -2.f, -5.f, true, true);
  CHECK(up.y);
  CHECK_FALSE(up.x);

  // A resting hand moves nothing, so a click on a dot stays a click.
  AxisGate still;
  still.Move(2.f, -2.f, true, true);
  CHECK_FALSE(still.Moved());

  AxisGate wrongWay; // DELAY's closed dot only moves sideways: pulling it up must not open the section
  wrongWay.Move(1.f, -20.f, true, false);
  CHECK_FALSE(wrongWay.x);
  CHECK_FALSE(wrongWay.y);
  CHECK(wrongWay.Moved());

  // A clear diagonal moves both.
  AxisGate both;
  for (int i = 0; i < 10; ++i)
    both.Move(4.f, -4.f, true, true);
  CHECK(both.x);
  CHECK(both.y);

  // A dot with one setting ignores the other direction completely.
  AxisGate one;
  one.Move(80.f, 4.f, false, true);
  CHECK_FALSE(one.x);
}
