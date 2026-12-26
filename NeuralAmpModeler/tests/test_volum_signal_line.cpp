// BUILD's signal line: section geometry, picture dots, drags and value labels.

#include "third_party/doctest.h"

#include "../VoLumAtlasNames.h"
#include "../VoLumLineDrag.h"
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

TEST_CASE("signal line: a pan value stands beside its marker, inside the panel and clear of the frame")
{
  const AmpLens l = LayoutAmpLens(OpenPanel(Amp), true, false);
  for (int step = 0; step <= 40; ++step)
    for (bool support : {false, true})
    {
      const float pan = static_cast<float>(step) / 40.f;
      CAPTURE(pan);
      const Box chip = PanBox(l, pan, support);
      const Box reach = PanReach(l, chip);
      const Box value = PanValueBox(chip, reach);
      CHECK(value.L >= reach.L - 0.01f); // never cut off
      CHECK(value.R <= reach.R + 0.01f);
      CHECK(value.W() >= 31.f); // "R100"
      CHECK_FALSE(value.Overlaps(chip.Padded(2.f)));
      if (pan <= 0.85f) // it changes sides only where the panel ends
        CHECK(value.L > chip.R);
    }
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

namespace
{

// One pull on a dot, the way the section carries it out: small steps, one lock.
EffectState PullDot(Section s, const EffectState& from, int dot, float toX, float toY, int steps = 20)
{
  const EffectLens l = LayoutEffectLens(s, from.mode, OpenPanel(s));
  const Handle h = HandlesFor(s, from, l.pic, true)[dot];
  EffectState e = from;
  AxisLock lock;
  for (int i = 0; i < steps; ++i)
  {
    const float dx = toX / static_cast<float>(steps);
    const float dy = toY / static_cast<float>(steps);
    const bool decided = lock.Move(dx, dy, h.xi >= 0, h.yi >= 0);
    if (lock.x)
      e.n[h.xi] = DragValue(e.n[h.xi], decided ? lock.dx : dx, h.perX, false);
    if (lock.y)
      e.n[h.yi] = DragValue(e.n[h.yi], -(decided ? lock.dy : dy), h.perY, false);
  }
  return e;
}

} // namespace

TEST_CASE("signal line: a long pull on TIME leaves MIX alone, however far it drifts")
{
  // Regression: the second setting joined after 14 px, so 110 px of TIME with 20 px of
  // drift took MIX from 32% to 9.8%.
  EffectState e = State(0, 0.3f);
  e.n[kDlyMix] = 0.32f;
  for (float drift : {20.f, -20.f, 80.f})
  {
    const EffectState after = PullDot(Delay, e, 0, 110.f, drift);
    CHECK(after.n[kDlyTime] > 0.8f);
    CHECK(after.n[kDlyMix] == 0.32f);
  }
  // And the other way round.
  const EffectState up = PullDot(Delay, e, 0, 20.f, -45.f);
  CHECK(up.n[kDlyMix] > 0.6f);
  CHECK(up.n[kDlyTime] == 0.3f);

  // Every dot with two settings, in every direction: exactly one of them moves.
  int pulls = 0;
  for (Section s : kEffects)
    for (int mode = 0; mode < ModeCount(s); ++mode)
    {
      const EffectState from = State(mode, 0.5f);
      const HandleList dots = HandlesFor(s, from, LayoutEffectLens(s, mode, OpenPanel(s)).pic, true);
      for (int i = 0; i < dots.count; ++i)
        for (int turn = 0; turn < 16; ++turn)
        {
          if (dots[i].xi < 0 || dots[i].yi < 0)
            continue;
          const float a = 6.2831853f * (static_cast<float>(turn) + 0.4f) / 16.f;
          const EffectState to = PullDot(s, from, i, 40.f * std::cos(a), 40.f * std::sin(a), 40);
          const bool x = to.n[dots[i].xi] != 0.5f;
          const bool y = to.n[dots[i].yi] != 0.5f;
          CHECK(x != y);
          CHECK(x == (std::fabs(std::cos(a)) > std::fabs(std::sin(a))));
          ++pulls;
        }
    }
  CHECK(pulls > 100);
}

TEST_CASE("signal line: the direction of a pull is settled once and for the whole gesture")
{
  AxisLock lock;
  CHECK_FALSE(lock.Move(2.f, 0.f, true, true));
  CHECK_FALSE(lock.Locked());
  CHECK(lock.Move(3.f, 1.f, true, true)); // true exactly once, that is where the host hears of it
  CHECK(lock.x);
  for (int i = 0; i < 100; ++i)
    CHECK_FALSE(lock.Move(0.f, -5.f, true, true));
  CHECK(lock.x);
  CHECK_FALSE(lock.y);

  // Straight up with a shaky hand.
  AxisLock up;
  for (int i = 0; i < 20; ++i)
    up.Move(i % 2 ? 2.f : -2.f, -5.f, true, true);
  CHECK(up.y);
  CHECK_FALSE(up.x);

  // A resting hand moves nothing, so a click on a dot stays a click.
  AxisLock still;
  still.Move(2.f, -2.f, true, true);
  CHECK_FALSE(still.Moved());

  AxisLock wrongWay; // DELAY's closed dot only moves sideways: pulling it up must not open the section
  wrongWay.Move(1.f, -20.f, true, false);
  CHECK_FALSE(wrongWay.Locked());
  CHECK(wrongWay.Moved());

  AxisLock one;
  one.Move(80.f, 4.f, false, true);
  CHECK_FALSE(one.x);
  CHECK(one.y);
}

TEST_CASE("signal line: wheel and double-click act on one setting of a dot, the lit one")
{
  Handle both;
  both.xi = kDlyTime;
  both.yi = kDlyMix;
  CHECK(ActiveSetting(both, -1, -1) == kDlyTime);
  CHECK(ActiveSetting(both, -1, kDlyMix) == kDlyMix); // pulled up or down last
  CHECK(ActiveSetting(both, kDlyTime, kDlyMix) == kDlyTime); // the keyboard's choice is what is lit
  CHECK(ActiveSetting(both, kDlyMix, kDlyTime) == kDlyMix);
  CHECK(ActiveSetting(both, kDlyTone, kDlyFeedback) == kDlyTime); // neither belongs to this dot
  Handle level;
  level.yi = kDlyFeedback;
  CHECK(ActiveSetting(level, -1, kDlyTime) == kDlyFeedback);
}

TEST_CASE("signal line: a value label holds its name and the longest value side by side")
{
  // Measured in the app's fonts: the name at 11 px, the longest value the parameter shows at
  // 12 px. The label pads 5 px at each end; two words closer than 6 px read as one.
  struct Widest
  {
    Section section;
    int idx;
    float name;
    float value;
  };
  const Widest rows[] = {
    {Delay, kDlyTime, 27.9f, 49.2f}, // TIME 2000 ms
    {Delay, kDlyMix, 22.1f, 31.4f}, // MIX 99.9%
    {Delay, kDlyFeedback, 59.9f, 31.4f}, {Reverb, kRevPreDelay, 48.7f, 42.4f}, // PRE-DLY 200 ms
    {Reverb, kRevDecay, 39.1f, 33.4f}, // DECAY 20.0 s
    {Comp, kCompRelease, 50.6f, 49.2f},  {Comp, kCompAttack, 43.6f, 49.2f},
    {Nam1, kNamMidHz, 40.8f, 48.7f}, // MID Hz 5000 Hz
    {Pitch, kPitchSemi, 27.6f, 28.8f}, // SEMI -12 st
    {Pitch, kPitchDown, 44.9f, 31.4f},   {Chorus, kChoDepth, 38.1f, 31.4f},
    {Chorus, kChoWidth, 38.8f, 31.4f},   {Trem, kTrmRate, 29.f, 42.f}, // RATE 20.0 Hz
    {Amp, kAmpTreble, 42.8f, 21.3f}, // TREBLE 10.0
  };
  for (const Widest& row : rows)
  {
    const LensParam& p = TableFor(row.section)[row.idx];
    const std::string name = p.label;
    CAPTURE(name);
    CHECK(RowWidth(p) >= row.name + row.value + 10.f + 6.f);
  }
}

TEST_CASE("signal line: the amp's tone labels keep clear of each other at any setting")
{
  std::mt19937 rng(5);
  std::uniform_real_distribution<float> pick(0.f, 1.f);
  for (bool dual : {false, true})
  {
    const AmpLens l = LayoutAmpLens(OpenPanel(Amp), dual, false);
    for (int run = 0; run < 400; ++run)
    {
      const float level = pick(rng);
      const bool same = run % 2 == 0; // all three in one row is the tight case
      const HandleList h = AmpHandles(l, level, same ? level : pick(rng), same ? level : pick(rng));
      const auto labels = LabelBoxes(h, TableFor(Amp), ToneLabelBounds(l));
      CAPTURE(level);
      for (int i = 0; i < h.count; ++i)
        for (int j = 0; j < h.count; ++j)
        {
          if (j < i)
            CHECK_FALSE(labels[i].Overlaps(labels[j]));
          CHECK_FALSE(labels[i].Contains(h[j].x, h[j].y));
        }
    }
    // Knobs at the same setting read as one line: every label right above its dot.
    for (float level : {0.3f, 0.5f, 0.7f})
    {
      const HandleList h = AmpHandles(l, level, level, level);
      const auto labels = LabelBoxes(h, TableFor(Amp), ToneLabelBounds(l));
      for (int i = 0; i < h.count; ++i)
      {
        CHECK(labels[i].T == doctest::Approx(labels[0].T));
        CHECK(labels[i].B <= h[i].y);
      }
    }
  }
}

TEST_CASE("signal line: INPUT and GATE carry their values below, right at their names")
{
  for (bool dual : {false, true})
  {
    const AmpLens l = LayoutAmpLens(OpenPanel(Amp), dual, false);
    // "-20.0 dB" and "-80.0 dB" are 47 px wide and stand side by side.
    CHECK(l.gateX - l.inputX >= 47.f + 10.f);
    CHECK(l.inputX - 23.5f >= l.panel.L + 4.f);
    CHECK(l.tone.L >= l.gateX + 23.5f + 8.f);
    const Box rail = RailBox(l.gateX, l.railT, l.railH);
    CHECK(rail.B - (l.railT + l.railH) == doctest::Approx(kRailBelow)); // value line, then name line
    CHECK(kRailBelow >= 2.f * 13.f);
    CHECK(rail.B <= l.panel.B);
    if (dual)
      for (float pan : {0.f, 0.1f, 0.2f, 1.f})
        for (float x : {l.inputX, l.gateX, l.outputX})
          CHECK_FALSE(PanBox(l, pan, false).Overlaps(RailBox(x, l.railT, l.railH).Padded(-0.01f)));
  }
}

TEST_CASE("signal line: the button of a closed section stands between its picture and its value")
{
  for (int i = 0; i < kSectionCount; ++i)
  {
    const Box s = SectionBoxes(Amp)[static_cast<std::size_t>(i)];
    const Box tile = ClosedMode(s);
    CHECK(tile.L > s.L);
    CHECK(tile.R < s.R);
    CHECK(tile.T >= kClosedClipB);
    CHECK(tile.H() >= 26.f); // a line of text and a caret
    CHECK(tile.B <= 541.f);
    CHECK_FALSE(ClosedPower(s).Overlaps(tile));
  }
  // The words that once ended in three dots.
  CHECK(std::string(ClosedModeName(Pitch, 1)) == "OCTAV.");
  CHECK(std::string(ClosedModeName(Trem, volum::kVoLumTremoloModeHarmonic)) == "HARM.");
}

TEST_CASE("signal line: a closed dot's readout stands at its section and off the open one")
{
  for (int open = 0; open < kSectionCount; ++open)
    for (int s = 0; s < kSectionCount; ++s)
      for (float width : {90.f, 150.f, 190.f})
      {
        if (s == open || s == Amp)
          continue;
        const auto boxes = SectionBoxes(static_cast<Section>(open));
        const float l = ReadoutLeft(boxes, static_cast<Section>(s), static_cast<Section>(open), width);
        const Box readout{l, kReadoutT, l + width, kReadoutB};
        CAPTURE(open);
        CAPTURE(s);
        CHECK(readout.L >= kReadoutL);
        CHECK(readout.R <= kReadoutR + 0.01f);
        CHECK(readout.L < boxes[s].R);
        CHECK(readout.R > boxes[s].L); // it touches its own section, not only a neighbour
        const float room = s < open ? boxes[open].L - kReadoutL : kReadoutR - boxes[open].R;
        if (room >= width + 2.f)
          CHECK_FALSE(readout.Overlaps(boxes[open]));
      }
  CHECK(kReadoutT >= 557.f); // below the value of the section
  CHECK(kReadoutB <= kStatusT);
}

TEST_CASE("signal line: the hover card never covers a chosen amp or its name")
{
  using namespace volum::atlas;
  const auto big = [](const std::vector<Pt>& stars, bool custom, int chosen, int partner, float scroll) {
    std::vector<Box> out;
    for (const int i : {chosen, partner})
    {
      if (i < 0)
        continue;
      const Pt at{stars[static_cast<std::size_t>(i)].x, stars[static_cast<std::size_t>(i)].y - scroll};
      const float ring = i == chosen ? kRingRadius : kPartnerRing;
      out.push_back({at.x - ring, at.y - ring, at.x + ring, at.y + ring});
      if (i == chosen)
        out.push_back(ChosenPlate(at, 101.f, custom));
      else
        out.push_back(custom ? PartnerPlate(at, 60.f) : PlacePartnerPlate(stars, chosen, partner, 52.f, {}));
    }
    return out;
  };
  int shifted = 0;
  const auto check = [&](const std::vector<Box>& keep) {
    for (int s = 0; s < kSectionCount; ++s)
      for (float height : {48.f, 108.f, 153.f}) // no pedal, four settings, DELAY
      {
        constexpr float width = 172.f;
        if (s == Amp)
          continue;
        const float cx = SectionBoxes(Amp)[static_cast<std::size_t>(s)].MW();
        const Box card = PlaceCard(cx, width, height, keep);
        CHECK(card.L >= 6.f);
        CHECK(card.R <= 894.f);
        CHECK(card.B == doctest::Approx(kBandT + 2.f));
        for (const Box& b : keep)
          CHECK_FALSE(card.Overlaps(b));
        if (cx < card.L || cx > card.R)
          ++shifted;
      }
  };
  for (int chosen = 0; chosen < kFactoryCount; ++chosen)
    for (int partner = -1; partner < kFactoryCount; ++partner)
      if (partner != chosen)
      {
        CAPTURE(chosen);
        CAPTURE(partner);
        check(big(LayoutStars(false, kFactoryCount, chosen, partner), false, chosen, partner, 0.f));
      }
  const std::vector<Pt> rows = LayoutStars(true, 12, 4, 9);
  check(big(rows, true, 4, 9, 40.f));
  CHECK(shifted > 0); // the test did meet cards that had to step aside
  // With nothing in the way the card stands right above its section.
  CHECK(PlaceCard(400.f, 172.f, 108.f, {}).MW() == doctest::Approx(400.f));
}
