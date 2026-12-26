#include "third_party/doctest.h"
#include "../VoLumDialTone.h"
#include "../VoLumMasterVolume.h"
#include "../VoLumNumericEntry.h"
#include "../VoLumTextFit.h"

#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace volum::dial;
namespace layout = volum::triptych_layout;
namespace keys = volum::keyboard;

bool Inside(Rect a, Rect b)
{
  return a.W() > 0 && a.H() > 0 && a.L >= b.L && a.R <= b.R && a.T >= b.T && a.B <= b.B;
}

bool Apart(Rect a, Rect b)
{
  return a.R <= b.L || b.R <= a.L || a.B <= b.T || b.B <= a.T;
}

void CheckTargets(Rect bounds, const std::vector<Rect>& targets)
{
  for (size_t i = 0; i < targets.size(); ++i)
  {
    CAPTURE(i);
    CHECK(Inside(targets[i], bounds));
    for (size_t j = 0; j < i; ++j)
    {
      CAPTURE(j);
      CHECK(Apart(targets[i], targets[j]));
    }
  }
}

TEST_CASE("Receiver: every amplifier has a separate station, voice and gain region")
{
  std::set<int> catalogue;
  std::set<std::string> voices;
  std::vector<Rect> stations;
  for (int i = 0; i < kCount; ++i)
  {
    CHECK(catalogue.insert(kStations[i].amp).second);
    CHECK(voices.insert(kVoices[i]).second);
    CHECK(*kStations[i].voice != '\0');
    CHECK(std::count_if(kBands.begin(), kBands.end(), [i](Band b) { return b.first <= i && b.last >= i; }) == 1);
    stations.push_back(StationRect(i));
    for (int y : {75, 102, 127, 140})
      CHECK(StationAt(44.f + i * 50, float(y)) == i);
  }
  CheckTargets({10, 53, 774, 147}, stations);
}

TEST_CASE("Receiver: station edges cannot leak into the shelf or receiver")
{
  for (int x = 0; x < 900; ++x)
  {
    const int station = x < 19 || x >= 769 ? -1 : (x - 19) / 50;
    CHECK(StationAt(float(x), 115) == station);
    CHECK(StationAt(float(x), 74.99f) == -1);
    CHECK(StationAt(float(x), 141) == -1);
  }
}

TEST_CASE("Receiver: keys, gauges, switches and all drawbars clear the window")
{
  std::vector<Rect> controls{layout::Window(), layout::Channels(), layout::Switch(true), layout::Switch(false)};
  for (int i = 0; i < 6; ++i)
    controls.push_back(layout::Instrument(i));
  for (int i = 0; i < 5; ++i)
    controls.push_back(layout::Speaker(i));
  CheckTargets({10, 150, 890, 315}, controls);
  CHECK(layout::Instrument(0).Contains(83, 222));
  CHECK(layout::Instrument(5).Contains(832, 222));
  CHECK(layout::Speaker(4).Contains(845, 295));
}

TEST_CASE("Receiver: each of one to six available channels owns exactly one key")
{
  for (int count = 0; count <= 6; ++count)
    for (int i = 0; i < 6; ++i)
    {
      CHECK(ChannelAt(72.f + i * 32, count) == (i < count ? i : -1));
      CHECK(ChannelAt(103.9f + i * 32, count) == (i < count ? i : -1));
    }
  CHECK(ChannelAt(72, 7) == -1);
}

TEST_CASE("Receiver: Dual, polarity, artwork, independent pans and nameplates never share targets")
{
  CheckTargets(layout::Window(), {layout::Half(false), layout::Half(true)});
  CHECK(layout::DualKey(false).Contains(580, 166));
  for (bool support : {false, true})
  {
    const auto lane = layout::Half(support);
    const auto button = support ? layout::Phase() : layout::DualKey(true);
    const Rect art(lane.L + 10, lane.T + 32, lane.R - 10, lane.B - 59);
    const Rect name(lane.L + 8, lane.B - 30, lane.R - 8, lane.B - 8);
    CheckTargets(lane, {button, art, layout::Pan(support), name});
    CHECK(layout::Pan(support).Contains(support ? 539.f : 361.f, 270));
  }
}

TEST_CASE("Receiver: the PRE and POST rails each own four pedals, lock and store")
{
  std::vector<Rect> surface{layout::Window(), {798, 352, 890, 572}, {0, 574, 900, 600}};
  for (bool pre : {true, false})
  {
    const auto rail = layout::Rail(pre);
    surface.push_back(rail);
    CheckTargets(rail, {layout::Lock(pre), layout::Store(pre)});
    for (int n = 0; n < 4; ++n)
    {
      const auto pedal = Strip((pre ? 0 : 4) + n);
      CHECK(pedal.T > rail.B);
      CHECK(pedal.L == Strip(n).L);
      surface.push_back(pedal);
    }
  }
  CheckTargets({0, 0, 900, 600}, surface);
}

TEST_CASE("Receiver: the largest control set of every pedal fits, including every mode-specific replacement")
{
  // Counts by mode, including the voice or sync cell. Division replaces the
  // first time/rate control in place; Ping Pong and Sync split the final cell.
  const std::vector<int> cells[] = {{4, 5}, {4}, {6}, {6}, {5, 5, 5, 5}, {6, 6, 6}, {4, 4, 6}, {6, 6, 6}};
  for (int i = 0; i < 8; ++i)
    for (int count : cells[i])
    {
      CAPTURE(i);
      std::vector<Rect> targets{Card(i), Row(i, -1)};
      for (int j = 0; j < count; ++j)
      {
        const auto knob = Row(i, j);
        CHECK(knob.W() >= 48);
        CHECK(knob.H() >= 36);
        if (i == 5 && j == 5)
        {
          targets.emplace_back(knob.L, knob.T, knob.R, knob.T + 18);
          targets.emplace_back(knob.L, knob.B - 18, knob.R, knob.B);
        }
        else
          targets.push_back(knob);
      }
      CheckTargets(Strip(i), targets);
    }
}

TEST_CASE("Receiver: switches accept the centre of the foot, not the motif or trim")
{
  for (int i = 0; i < 8; ++i)
  {
    const auto pedal = Strip(i);
    CHECK(Inside(Stomp(i), Card(i)));
    CHECK(Stomp(i).Contains(pedal.L + 23, pedal.T + 79));
    CHECK_FALSE(Stomp(i).Contains(pedal.L + 23, pedal.T + 35));
    CHECK_FALSE(Stomp(i).Contains(Row(i, 0).MW(), Row(i, 0).MH()));
  }
}

TEST_CASE("Receiver: one step selects Plate and both arrows wrap every mode ring")
{
  const auto mode = Row(6, -1);
  CHECK(StepChoice(0, 0, 3, ChoiceStep(582 - mode.L, mode.W())) == 1);
  for (int n : {2, 3, 4})
    for (int first : {0, 1})
    {
      CHECK(StepChoice(first, first, n, -1) == first + n - 1);
      CHECK(StepChoice(first + n - 1, first, n, 1) == first);
    }
}

TEST_CASE("Receiver: the mode name still opens the list and compact choices never step by accident")
{
  const float w = Row(0, -1).W();
  CHECK(ChoiceStep(21, w) == -1);
  CHECK(ChoiceStep(22, w) == 0);
  CHECK(ChoiceStep(w - 23, w) == 0);
  CHECK(ChoiceStep(w - 22, w) == 1);
  CHECK(ChoiceStep(w, w) == 0);
  for (int x = 0; x < 48; ++x)
    CHECK(ChoiceStep(float(x), Row(5, 0).W()) == 0);
}

TEST_CASE("Receiver: horizontal, vertical and diagonal time drags agree to a millisecond")
{
  for (auto dx : {0.f, 40.f})
    for (auto dy : {0.f, -40.f})
    {
      if (dx == dy)
        continue;
      TrimDrag gesture;
      const float height = Row(5, 0).H();
      const double fraction = -gesture.VerticalDelta(dx, dy) / (height * TrimDrag::Gearing(height));
      CHECK(std::round(320 + fraction * 1990) == 844);
      CHECK(std::round(320 + fraction * 1990 / 10) == 372);
    }
}

TEST_CASE("Receiver: subpixel motion is retained and the selected axis survives a direction reversal")
{
  TrimDrag gesture;
  CHECK(gesture.VerticalDelta(.75f, .5f) == 0);
  CHECK(gesture.VerticalDelta(.75f, -.25f) == 0);
  CHECK(gesture.VerticalDelta(.5f, .25f) == -2);
  CHECK(gesture.VerticalDelta(-1, 9) == 1);
  CHECK(gesture.VerticalDelta(0, -50) == 0);
}

TEST_CASE("Receiver: preview excludes only the sounding station on the targeted lane")
{
  for (const auto& main : kStations)
    for (const auto& partner : kStations)
      for (bool support : {false, true})
      {
        const Tuning t{{main.amp, -1}, {partner.amp, -1}, true, support};
        const auto id = support ? partner.amp : main.amp;
        CHECK(t.Preview(Position(id), false) == -1);
        const int other = (Position(id) + 1) % kCount;
        CHECK(t.Preview(other, false) == other);
        CHECK(t.Preview(other, true) == -1);
        CHECK(t.Target().Code() == id);
      }
}

TEST_CASE("Receiver: hovering cannot steal an audition and release commits only once")
{
  Sweep s;
  s.Cross(1, 100);
  s.Cross(12, 178);
  CHECK(s.Take(262.99, false) == -1);
  CHECK(s.Take(263, false) == 12);
  CHECK(s.Take(300, true) == -1);
  s.Cross(7, 350);
  s.Cross(8, 351);
  CHECK(s.Take(352, true) == 8);
  CHECK(s.Take(500, false) == -1);
}

TEST_CASE("Receiver: A/B is independent for MAIN and SUPPORT even when Dual disengages")
{
  History h;
  Tuning t{{14, -1}, {7, -1}, true, false};
  const auto previous = [&] { return h.Previous(t, [](const std::string&) { return -1; }); };
  CHECK(previous() == -1);
  h.Remember(t, 3, "");
  t.main.factory = 3;
  h.Remember(t, 3, "");
  CHECK(previous() == 14);
  t.support = true;
  CHECK(previous() == -1);
  h.Remember(t, 13, "");
  t.partner.factory = 13;
  CHECK(previous() == 7);
  t.dual = false;
  CHECK(previous() == 14);
  CHECK(t.Target().Code() == 3);
  h.Remember(t, previous(), "");
  t.main.factory = 14;
  CHECK(previous() == 3);
}

TEST_CASE("Receiver: custom A/B follows identity across reorder and goes empty on delete")
{
  History h;
  Tuning t{{14, -1}, {-1, 34}, true, true};
  h.Remember(t, 7, "ribbon");
  t.partner = {7, -1};
  CHECK(h.Previous(t, [](const std::string& id) { return id == "ribbon" ? 33 : -1; }) == kCount + 33);
  CHECK(h.Previous(t, [](const std::string&) { return -1; }) == -1);
}

TEST_CASE("Receiver: keyboard walks all factory and fifty custom profiles in both directions")
{
  for (int start : {-1, 1})
  {
    Lane current{kStations.front().amp, -1};
    std::set<int> visited;
    for (int n = 0; n < 65; ++n)
    {
      CHECK(visited.insert(current.Code()).second);
      const int next = Step(current.factory, current.custom, 50, start);
      const auto lane = next < kCount ? Lane{next, -1} : Lane{-1, next - kCount};
      CHECK(Step(lane.factory, lane.custom, 50, -start) == current.Code());
      current = lane;
    }
    CHECK(current.Code() == 12);
  }
}

TEST_CASE("Receiver: keyboard focus follows each mode and stays in its physical pedal row")
{
  for (int i = 0; i < 8; ++i)
  {
    CHECK(Adjacent(kOrder[i], 1) == kOrder[(i / 4) * 4 + (i + 1) % 4]);
    CHECK(Adjacent(kOrder[i], -1) == kOrder[(i / 4) * 4 + (i + 3) % 4]);
  }
  for (int p : keys::kPitchOctaverParams)
    CHECK(FocusForParam(p) == Focus::PITCH);
  for (int p : keys::kOktaverbParams)
    CHECK(FocusForParam(p) == Focus::REVERB);
  for (int p : keys::kTremoloHarmonicSyncedParams)
    CHECK(FocusForParam(p) == Focus::TREMOLO);
  for (int p : keys::kDelaySyncedParams)
    CHECK(FocusForParam(p) == Focus::DELAY);
}

TEST_CASE("Receiver: clipped shelf cells, pen and bin stay indexed through fractional scrolling")
{
  CHECK(ShelfHeight(50) - kShelfHeight == 150);
  for (float scroll : {0.f, .5f, 29.5f, 75.f, 149.5f, 150.f})
  {
    for (int i = 0; i < 50; ++i)
    {
      const auto r = ShelfCell(i, scroll);
      for (float y : {r.T, r.MH(), r.B - .5f})
      {
        const int expected = y < 82 || y >= 322 ? -1 : i;
        for (float x : {r.L, r.MW(), r.R - 36, r.R - 12})
          CHECK(ShelfAt(x, y, scroll, 50) == expected);
        CHECK(ShelfAt(r.R, y, scroll, 50) == -1);
      }
      CHECK(ShelfAt(r.MW(), r.B, scroll, 50) == -1);
    }
    CHECK(ShelfAt(881, 160, scroll, 50) == -1);
  }
  CHECK(ShelfAt(499, 186, 150, 50) == 34);
  CHECK(ShelfAt(499, 306, 150, 50) == -1);
}

TEST_CASE("Receiver: long rig labels fit before the pen, adjacent key and list chevron")
{
  const std::string name = "Midnight Special California Sessions - Cabinet Room Mix #42";
  const auto measure = [](const char* s) { return float(std::string(s).size()) * 7.f; };
  for (float width : {ShelfCell(0, 0).W() - 80, layout::Speaker(1).W() - 4, Row(2, -1).W() - 17,
                      layout::Half(false).W() - 22, layout::Window().W() - 20})
  {
    const auto text = volum::textfit::Fit(name.c_str(), width, measure);
    CHECK(measure(text.c_str()) <= width);
    CHECK(text.find("\xE2\x80\xA6") != std::string::npos);
    CHECK(volum::textfit::Fit("V30", width, measure) == "V30");
  }
}

TEST_CASE("Receiver: exact entry accepts decimal commas and units but malformed input leaves the trim alone")
{
  double value = 320;
  CHECK(volum::ParseNumericEntry("475 ms", value));
  CHECK(value == 475);
  for (const auto* bad : {"", "-", "3.4.2", "1e", "nan", "1e500"})
  {
    CHECK_FALSE(volum::ParseNumericEntry(bad, value));
    CHECK(value == 475);
  }
  CHECK(volum::ParseNumericEntry("-2,5 dB", value));
  CHECK(value == -2.5);
}

TEST_CASE("Receiver: E2E fader probes sample unobstructed ladder pixels and the unity diamond")
{
  namespace bay = volum::master_bay;
  const auto parts = bay::LayoutParts(bay::BuildBayRect(890, 356, 568), false);
  const auto cap = bay::CapRectForDb(parts, 0);
  CHECK(cap.Contains(833, 416));
  CHECK(parts.leftTickX - 1.5f == 813.5f);
  CHECK(parts.mute.Contains(844, 558));
  CHECK(parts.slot.Contains(826, 427));
  CHECK(parts.slot.Contains(840, 524));
  CHECK(cap.B < 427);
  CHECK(bay::CapRectForDb(parts, -40).T > 510);
  CHECK(bay::YToMasterDb(parts, 524) == -40);
  CHECK(bay::YToMasterDb(parts, 384) == 6);
  CHECK(bay::YToMasterDb(parts, 460) == doctest::Approx(-11.7));
}

TEST_CASE("Receiver: sweeping MAIN survives a stored Dual pair but cannot spill onto SUPPORT")
{
  Tuning t{{8, -1}, {7, -1}, false, false};
  CHECK_FALSE(t.Retargets(true, false));
  t.dual = true;
  CHECK_FALSE(t.Retargets(false, false));
  CHECK(t.Retargets(true, true));
  t.support = true;
  CHECK_FALSE(t.Retargets(true, true));
  CHECK(t.Retargets(false, true));
  CHECK(t.Retargets(true, false));
}
} // namespace
