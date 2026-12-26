// BUILD's signal line: eight pedal columns and the amp strip, all of them always open. Where
// everything lies, which settings a mode shows, how a star moves and how it glides.

#include "third_party/doctest.h"

#include "../VoLumSignalLineLayout.h"
#include "../VoLumStarGlide.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace volum::line;

namespace
{

constexpr Section kPedals[] = {Pitch, Comp, Nam1, Nam2, Chorus, Section::Delay, Reverb, Trem};

int ModeCount(Section s)
{
  return std::max<int>(1, static_cast<int>(ModeNames(s).size()));
}

EffectState State(int mode, bool sync = false, float all = 0.5f)
{
  EffectState e;
  e.on = true;
  e.mode = mode;
  e.sync = sync;
  e.n.fill(all);
  return e;
}

// Every pedal in every mode, with and without SYNC.
template <typename Check>
void ForEveryState(const Check& check)
{
  for (const Section s : kPedals)
    for (int mode = 0; mode < ModeCount(s); ++mode)
      for (const bool sync : {false, true})
      {
        const std::string name = Title(s);
        CAPTURE(name);
        CAPTURE(mode);
        CAPTURE(sync);
        check(s, State(mode, sync));
      }
}

// Where the star of each visible setting lies, by its index in TableFor(s).
std::vector<std::pair<int, volum::geom::Pt>> StarsOf(Section s, const EffectState& e)
{
  std::vector<std::pair<int, volum::geom::Pt>> stars;
  for (const DeckRow& row : RowsFor(s, e))
    if (row.kind == RowKind::Setting)
    {
      const Thread t = ThreadOf(RowBox(ColumnBox(s), row.row));
      stars.push_back({row.idx, {t.At(e.n[static_cast<std::size_t>(row.idx)]), t.y}});
    }
  return stars;
}

void CheckApart(const std::vector<Box>& boxes)
{
  for (std::size_t i = 0; i < boxes.size(); ++i)
    for (std::size_t j = i + 1; j < boxes.size(); ++j)
    {
      CAPTURE(i);
      CAPTURE(j);
      CHECK_FALSE(boxes[i].Overlaps(boxes[j].Padded(-0.01f)));
    }
}

bool Inside(const Box& in, const Box& out)
{
  return in.L >= out.L - 0.01f && in.R <= out.R + 0.01f && in.T >= out.T - 0.01f && in.B <= out.B + 0.01f;
}

// Width of a word in the label font at 100 px, measured from the font file.
struct Word
{
  const char* text;
  float width;
};
constexpr Word kWords[] = {{"HALO", 301.f},      {"SHIMMER", 500.f},  {"BLOOM", 395.f},    {"INSTANT", 451.f},
                           {"POLY", 286.f},      {"VINTAGE", 466.f},  {"MODERN", 479.f},   {"CLASSIC", 425.f},
                           {"WARPED", 450.f},    {"CLEAR", 341.f},    {"ENSEMBLE", 569.f}, {"DIGITAL", 415.f},
                           {"ANALOG", 451.f},    {"REVERSE", 472.f},  {"HALL", 280.f},     {"PLATE", 325.f},
                           {"OPTICAL", 447.f},   {"OKTAVERB", 560.f}, {"BIAS", 228.f},     {"HARMONIC", 590.f},
                           {"TRANSPOSE", 616.f}, {"OCTAVER", 495.f}};

float WidthOf(const std::string& word)
{
  for (const Word& w : kWords)
    if (word == w.text)
      return w.width / 100.f;
  FAIL("not measured: " << word);
  return 0.f;
}

} // namespace

TEST_CASE("signal line: eight pedals keep the signal order and none of them is ever closed")
{
  const auto wide = [](Section s) { return ColumnBox(s).W(); };
  CHECK(ColumnBox(Pitch).L == doctest::Approx(kPreL));
  CHECK(ColumnBox(Trem).R == doctest::Approx(kLineR));
  for (int i = Pitch + 1; i < kSectionCount; ++i)
  {
    const auto s = static_cast<Section>(i);
    if (s == Amp || s == Chorus)
      continue;
    CHECK(ColumnBox(s).L == doctest::Approx(ColumnBox(static_cast<Section>(i - 1)).R)); // the line has no gap
  }
  // Between PRE and POST the line climbs into the amp.
  CHECK(kPostL - ColumnBox(Nam2).R >= 12.f);
  CHECK(kPostL - ColumnBox(Nam2).R <= 24.f);
  // Round 3 closed seven of eight pedals to 44 px. A column is wide enough to be read and pulled.
  for (const Section s : kPedals)
  {
    CHECK(wide(s) >= 88.f);
    CHECK(ColumnBox(s).B <= kStatusT);
  }
  CHECK(Pitch < Comp);
  CHECK(Comp < Nam1);
  CHECK(Nam1 < Nam2);
  CHECK(Nam2 < Amp);
  CHECK(Amp < Chorus);
  CHECK(Chorus < Section::Delay);
  CHECK(Section::Delay < Reverb);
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
  for (const Section s : kPedals)
  {
    const ParamTable t = TableFor(s);
    REQUIRE(t.count <= static_cast<int>(EffectState{}.n.size()));
    for (int i = 0; i < t.count; ++i)
    {
      CHECK(params.insert(t[i].param).second);
      CHECK(SectionOfParam(t[i].param) == s);
    }
    CHECK(SwitchesFor(s).active >= 0);
  }
  for (const bool support : {false, true})
    for (int i = 0; i < TableFor(Amp, support).count; ++i)
    {
      CHECK(params.insert(TableFor(Amp, support)[i].param).second);
      CHECK(SectionOfParam(TableFor(Amp, support)[i].param) == Amp);
    }
  CHECK(TableFor(Section::Delay)[kDlyDivision].param == kDelayDivision);
  CHECK(TableFor(Trem)[kTrmDivision].param == kTremoloDivision);
  CHECK(SectionOfParam(kDualAmpActive) == kSectionCount);
}

TEST_CASE("signal line: every setting that does something in a mode has a row of its own, and no other has")
{
  ForEveryState([](Section s, const EffectState& e) {
    std::set<int> expected;
    for (int i = 0; i < TableFor(s).count; ++i)
      expected.insert(i);
    if (s == Pitch && e.mode == volum::kVoLumPitchModeTranspose)
      expected = {kPitchSemi, kPitchMix, kPitchLevel};
    else if (s == Pitch)
      expected = {kPitchUp, kPitchDry, kPitchDown, kPitchLevel};
    if (s == Section::Delay)
      expected.erase(e.sync ? kDlyTime : kDlyDivision);
    if (s == Trem)
      expected.erase(e.sync ? kTrmRate : kTrmDivision);
    if (s == Trem && e.mode != volum::kVoLumTremoloModeHarmonic)
      expected.erase(kTrmCrossover);
    if (s == Reverb && e.mode != volum::kVoLumReverbModeOktaverb)
      expected.erase(kRevIntensity);

    std::multiset<int> shown;
    std::set<int> rows;
    for (const DeckRow& row : RowsFor(s, e))
    {
      CHECK(row.row >= 0);
      CHECK(row.row < kRowCount);
      CHECK(rows.insert(row.row).second); // one row, one thing
      if (row.kind == RowKind::Setting)
        shown.insert(row.idx);
    }
    CHECK(shown == std::multiset<int>(expected.begin(), expected.end()));
  });
}

TEST_CASE("signal line: a setting two modes share stays in its row")
{
  int shared = 0;
  for (const Section s : kPedals)
  {
    std::vector<int> rowOf(static_cast<std::size_t>(TableFor(s).count), -1);
    for (int mode = 0; mode < ModeCount(s); ++mode)
      for (const bool sync : {false, true})
        for (const DeckRow& row : RowsFor(s, State(mode, sync)))
        {
          if (row.kind != RowKind::Setting)
            continue;
          int& known = rowOf[static_cast<std::size_t>(row.idx)];
          CHECK((known == -1 || known == row.row));
          shared += known >= 0 ? 1 : 0;
          known = row.row;
        }
  }
  CHECK(shared > 60);
  // TIME and NOTE, RATE and NOTE: two faces of one setting, in one place.
  const auto rowOf = [](Section s, bool sync, int idx) {
    for (const DeckRow& row : RowsFor(s, State(0, sync)))
      if (row.kind == RowKind::Setting && row.idx == idx)
        return row.row;
    return -1;
  };
  CHECK(rowOf(Section::Delay, false, kDlyTime) == rowOf(Section::Delay, true, kDlyDivision));
  CHECK(rowOf(Trem, false, kTrmRate) == rowOf(Trem, true, kTrmDivision));
}

TEST_CASE("signal line: a setting moves its own star, sideways, and nothing else")
{
  // Round 3's dots carried two settings on two axes. Here one pull can only ever mean one
  // setting: its star, along its thread, and right is always more.
  int stars = 0;
  ForEveryState([&](Section s, const EffectState& before) {
    for (int changed = 0; changed < TableFor(s).count; ++changed)
    {
      CAPTURE(changed);
      EffectState after = before;
      float& value = after.n[static_cast<std::size_t>(changed)];
      value = DragValue(value, 24.f, kDragTravel, false);
      const auto from = StarsOf(s, before);
      const auto to = StarsOf(s, after);
      REQUIRE(from.size() == to.size());
      for (std::size_t i = 0; i < from.size(); ++i)
      {
        CHECK(to[i].second.y == from[i].second.y);
        if (from[i].first == changed)
          CHECK(to[i].second.x > from[i].second.x + 10.f);
        else
          CHECK(to[i].second.x == from[i].second.x);
        ++stars;
      }
    }
  });
  CHECK(stars > 500);
}

TEST_CASE("signal line: a star stays inside its row at both ends, clear of the rows around it")
{
  ForEveryState([](Section s, const EffectState& e) {
    for (const float value : {0.f, 1.f, -3.f, 7.f}) // a host may send anything
      for (const DeckRow& row : RowsFor(s, e))
      {
        const Box box = RowBox(ColumnBox(s), row.row);
        const Thread t = ThreadOf(box);
        CHECK(t.At(value) - 4.6f >= box.L);
        CHECK(t.At(value) + 4.6f <= box.R);
        CHECK(t.y + 4.6f <= box.B);
        CHECK(t.y - 13.f >= box.T - 0.5f); // name and value above it
        CHECK(t.Length() >= 72.f);
      }
  });
}

TEST_CASE("signal line: nothing in a column covers anything else, whatever the mode")
{
  ForEveryState([](Section s, const EffectState& e) {
    const Box column = ColumnBox(s);
    std::vector<Box> boxes = {HeadBox(column), ModesBox(column)};
    for (const DeckRow& row : RowsFor(s, e))
    {
      const Box box = RowBox(column, row.row);
      if (row.kind != RowKind::Switches)
        boxes.push_back(box);
      else
        for (int i = 0, count = s == Section::Delay ? 2 : 1; i < count; ++i)
          boxes.push_back(SwitchBox(box, i, count));
    }
    for (const Box& box : boxes)
      CHECK(Inside(box, column));
    CheckApart(boxes);
    CHECK(Inside(PowerPill(column), HeadBox(column)));
    const PicBox pic = PictureBox(column);
    CHECK(pic.cy + pic.h <= HeadBox(column).B);
    CHECK(pic.cy - pic.h >= kHeadB - 0.01f); // clear of the name
  });
}

TEST_CASE("signal line: strip, brackets, pedals and status line lie one below the other")
{
  CHECK(kBandT < kStripT);
  CHECK(kStripB < kBracketT);
  CHECK(kBracketB <= kColumnT);
  CHECK(kPictureB < kModesT);
  CHECK(kModesB <= kRowsT);
  CHECK(kColumnB <= kStatusT);
  CHECK(kStatusB <= kBandB);
}

TEST_CASE("signal line: an empty NAM slot offers no setting, only a pedal to choose")
{
  EffectState e = State(0);
  e.empty = true;
  for (const Section s : {Nam1, Nam2})
  {
    for (const bool on : {false, true})
    {
      e.on = on;
      CHECK(RowsFor(s, e).empty());
    }
    CHECK(RowsFor(s, State(0)).size() == 6);
  }
}

TEST_CASE("signal line: every mode is a word of its own that can be read and hit with one click")
{
  std::vector<std::pair<Box, std::vector<const char*>>> pickers;
  for (const Section s : kPedals)
    if (!ModeNames(s).empty())
      pickers.push_back({ModesBox(ColumnBox(s)), ModeNames(s)});
  const std::size_t twoLiners = pickers.size();
  const Box flavour = RowBox(ColumnBox(Pitch), 0);
  pickers.push_back({flavour, {"INSTANT", "POLY"}});
  pickers.push_back({flavour, {"VINTAGE", "MODERN"}});
  const Box last = RowBox(ColumnBox(Reverb), kRowCount - 1);
  pickers.push_back({{ColumnBox(Reverb).L, last.T, ColumnBox(Reverb).R, last.B}, {"HALO", "SHIMMER", "BLOOM"}});

  for (std::size_t p = 0; p < pickers.size(); ++p)
  {
    const auto& [box, words] = pickers[p];
    const auto cells = WordCells(box, words, p < twoLiners);
    REQUIRE(cells.size() == words.size());
    float area = 0.f;
    for (std::size_t i = 0; i < words.size(); ++i)
    {
      const std::string word = words[i];
      CAPTURE(word);
      CHECK(Inside(cells[i], box));
      CHECK(cells[i].H() >= 11.f);
      // Never "HAL..." again: at the smallest font of the picker the word still fits.
      CHECK(WidthOf(word) * 8.f <= cells[i].W() - 2.5f);
      area += cells[i].W() * cells[i].H();
    }
    CheckApart(cells);
    CHECK(area == doctest::Approx(box.W() * box.H())); // no dead pixel between two words
  }
}

TEST_CASE("signal line: SYNC and PING-PONG are whole words in the smallest window too")
{
  // At 900 x 600 every letter takes whole pixels, so the words are wider there than at any
  // other size: 24 and 48 px in the smallest font the switch goes down to. It read "SYN...".
  const Box last = RowBox(ColumnBox(Section::Delay), kRowCount - 1);
  CHECK(SwitchBox(last, 0, 2).W() - kSwitchLabelX >= 24.f + 2.f);
  CHECK(SwitchBox(last, 1, 2).W() - kSwitchLabelX >= 48.f + 2.f);
}

TEST_CASE("signal line: the name of a setting and its longest value fit side by side")
{
  // Digits are about 0.57 em wide in the label font at 10.5 px.
  const auto digits = [](const char* value) { return static_cast<float>(std::string(value).size()) * 0.57f * 10.5f; };
  struct Widest
  {
    Section section;
    int idx;
    const char* value; // without its unit, which goes first when space is short
  };
  const Widest rows[] = {
    {Pitch, kPitchSemi, "-12"},    {Pitch, kPitchDown, "100%"},       {Pitch, kPitchLevel, "-20.0"},
    {Comp, kCompRelease, "800"},   {Comp, kCompAttack, "30.0"},       {Comp, kCompOutput, "-20.0"},
    {Nam1, kNamMidHz, "2500"},     {Nam1, kNamTreble, "10.0"},        {Nam1, kNamLevel, "-20.0"},
    {Chorus, kChoWidth, "100%"},   {Chorus, kChoDepth, "99.9%"},      {Section::Delay, kDlyFeedback, "99.9%"},
    {Reverb, kRevDecay, "10.0"},   {Reverb, kRevIntensity, "100%"},   {Reverb, kRevPreDelay, "200"},
    {Trem, kTrmCrossover, "2000"}, {Section::Delay, kDlyTime, "2000"}};
  for (const Widest& row : rows)
  {
    const std::string name = TableFor(row.section)[row.idx].label;
    CAPTURE(name);
    const float room = RowBox(ColumnBox(row.section), 0).W() - 6.f;
    CHECK(WordEms(name.c_str()) * 8.5f + 3.f + digits(row.value) <= room);
  }
}

TEST_CASE("signal line: a name breaks at a space, and only when it must")
{
  const auto fits = [](const std::string& s) { return s.size() <= 11; };
  using Pair = std::pair<std::string, std::string>;
  CHECK(TwoLines("Klon", fits) == Pair{"Klon", ""});
  CHECK(TwoLines("PettyJohn Mash", fits) == Pair{"PettyJohn", "Mash"});
  CHECK(TwoLines("My Old Fuzz Box", fits) == Pair{"My Old Fuzz", "Box"});
  CHECK(TwoLines("Unbreakablename", fits) == Pair{"Unbreakablename", ""}); // cut with dots by the caller
}

TEST_CASE("signal line: second choices and the shared knob go by the mode")
{
  using std::string;
  const auto flavour = [](Section s, int mode) {
    for (const DeckRow& row : RowsFor(s, State(mode)))
      if (row.kind == RowKind::Flavour)
        return row.row;
    return -1;
  };
  CHECK(flavour(Pitch, 0) == 0);
  CHECK(flavour(Pitch, 1) == 0);
  CHECK(flavour(Reverb, volum::kVoLumReverbModeOktaverb) == kRowCount - 1);
  CHECK(flavour(Reverb, 0) == -1);
  CHECK(flavour(Section::Delay, 0) == -1);
  // GRIT / WEAR / BLOOM are one parameter under three names.
  CHECK(string(DelayAgeLabel(volum::kVoLumDelayModeDigital)) == "GRIT");
  CHECK(string(DelayAgeLabel(volum::kVoLumDelayModeAnalog)) == "WEAR");
  CHECK(string(DelayAgeLabel(volum::kVoLumDelayModeReverse)) == "BLOOM");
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
  CHECK(DragValue(0.5f, -20.f, 100.f, false) == doctest::Approx(0.3f));
  CHECK(DragValue(0.9f, 500.f, 100.f, false) == 1.f);
  CHECK(DragValue(0.1f, -500.f, 100.f, false) == 0.f);
  CHECK(DragValue(0.4f, 10.f, 0.f, false) == 0.4f);
}

TEST_CASE("signal line: SEMI lands on whole semitones, everything else where the hand is")
{
  // Regression: SEMI showed "-2 st" and played -2.4, because its drag kept the fraction.
  CHECK(HandValue(kPrePitchSemitones, -2.4) == -2.0);
  CHECK(HandValue(kPrePitchSemitones, 4.1167) == 4.0);
  CHECK(HandValue(kPrePitchSemitones, -11.6) == -12.0);
  for (const Section s : kPedals)
    for (int i = 0; i < TableFor(s).count; ++i)
      if (const int param = TableFor(s)[i].param; param != kPrePitchSemitones)
        CHECK(HandValue(param, 4.1167) == 4.1167);
}

TEST_CASE("signal line: a pull that shapes the sound shapes the picture")
{
  const PicBox b{100.f, 100.f, 428.f, 19.f};
  const auto with = [](int idx, float value) {
    EffectState e = State(0);
    e.n[static_cast<std::size_t>(idx)] = value;
    return e;
  };
  CHECK(Semitones(with(kPitchSemi, 0.f)) == doctest::Approx(-12.f));
  CHECK(Semitones(with(kPitchSemi, 1.f)) == doctest::Approx(7.f));
  CHECK(MakeCompShape(with(kCompInput, 0.9f)).dip > MakeCompShape(with(kCompInput, 0.1f)).dip + 0.3f);
  CHECK(MakeCompShape(with(kCompAttack, 0.9f)).down > MakeCompShape(with(kCompAttack, 0.1f)).down + 0.1f);
  CHECK(MakeCompShape(with(kCompRelease, 0.9f)).up > MakeCompShape(with(kCompRelease, 0.1f)).up + 0.2f);
  CHECK(MakeCompShape(State(0, false, 1.f)).up < 1.f); // the note recovers before the picture ends
  CHECK(MakeDelayShape(with(kDlyTime, 0.9f), b).gap > MakeDelayShape(with(kDlyTime, 0.1f), b).gap + 20.f);
  CHECK(MakeDelayShape(with(kDlyMix, 0.9f), b).first > MakeDelayShape(with(kDlyMix, 0.1f), b).first + 8.f);
  CHECK(MakeDelayShape(with(kDlyFeedback, 0.9f), b).decay > MakeDelayShape(with(kDlyFeedback, 0.1f), b).decay + 0.4f);
  CHECK(MakeReverbShape(with(kRevDecay, 0.9f), b).length > MakeReverbShape(with(kRevDecay, 0.1f), b).length + 20.f);
  CHECK(MakeReverbShape(with(kRevPreDelay, 0.9f), b).start > MakeReverbShape(with(kRevPreDelay, 0.1f), b).start + 10.f);
  CHECK(MakeReverbShape(with(kRevMix, 0.9f), b).top > MakeReverbShape(with(kRevMix, 0.1f), b).top + 8.f);
  CHECK(MakeChorusShape(with(kChoRate, 0.9f), b).period < MakeChorusShape(with(kChoRate, 0.1f), b).period - 0.3f);
  CHECK(MakeChorusShape(with(kChoWidth, 0.9f), b).spread > MakeChorusShape(with(kChoWidth, 0.1f), b).spread + 4.f);
  CHECK(TremPeriod(with(kTrmRate, 0.9f)) < TremPeriod(with(kTrmRate, 0.1f)) - 0.2f);
  EffectState synced = State(0, true);
  synced.n[kTrmDivision] = 0.f; // the shortest note is the fastest pulse
  CHECK(TremPeriod(synced) == doctest::Approx(0.1f));
  CHECK(TremGain(with(kTrmDepth, 0.f), 0.2f) == doctest::Approx(1.f));
}

TEST_CASE("signal line: a star glides to a value it was given and stands still afterwards")
{
  Glide g;
  g.Aim(0.3f, 1000.0); // the first look at a setting is no movement
  CHECK(g.At(1000.0) == 0.3f);

  g.Aim(0.9f, 2000.0); // a preset, another amp, the host
  CHECK(g.At(2000.0) == doctest::Approx(0.3f));
  float last = 0.3f;
  for (double t = 2016.0; t < 2000.0 + kGlideMs; t += 16.0)
  {
    const float at = g.At(t);
    CHECK(at > last);
    CHECK(at < 0.9f);
    last = at;
  }
  // Exactly the goal, not almost: a view compares what it drew and would repaint for ever.
  CHECK(g.At(2000.0 + kGlideMs) == 0.9f);
  CHECK(g.At(1.0e9) == 0.9f);

  // Asked again with the same value, up to rounding, it does not take off again.
  g.Aim(0.90001f, 5000.0);
  CHECK(g.At(5016.0) == 0.9f);
}

TEST_CASE("signal line: a new value in mid-glide goes on from where the star is, and a hand never waits")
{
  Glide g;
  g.Place(0.2f);
  g.Aim(1.f, 0.0);
  const float mid = g.At(100.0);
  CHECK(mid > 0.3f);
  g.Aim(0.f, 100.0);
  CHECK(g.At(100.0) == doctest::Approx(mid));
  CHECK(g.At(100.0 + kGlideMs) == 0.f);

  // Under the pointer the star is where the pointer put it, at once.
  g.Aim(1.f, 1000.0);
  g.Place(0.61f);
  CHECK(g.At(1001.0) == 0.61f);
  g.Aim(0.61f, 1002.0);
  CHECK(g.At(1010.0) == 0.61f);
}

TEST_CASE("signal line: the amp strip keeps every part in its place when Dual Amp comes on")
{
  const AmpStrip one = LayoutAmpStrip(false, true);
  const AmpStrip two = LayoutAmpStrip(true, false);
  const auto same = [](const Box& a, const Box& b) { return a.L == b.L && a.T == b.T && a.R == b.R && a.B == b.B; };
  const std::pair<Box, Box> parts[] = {{one.channels, two.channels}, {one.cabs, two.cabs},
                                       {one.input, two.input},       {one.gateSwitch, two.gateSwitch},
                                       {one.gate, two.gate},         {one.eqSwitch, two.eqSwitch},
                                       {one.bass, two.bass},         {one.mid, two.mid},
                                       {one.treble, two.treble},     {one.output, two.output}};
  for (const auto& [a, b] : parts)
    CHECK(same(a, b));
  CHECK(one.dual.L == two.dual.L);
  CHECK(one.dual.T == two.dual.T);

  for (const bool dual : {false, true})
    for (const bool empty : {false, true})
    {
      const AmpStrip l = LayoutAmpStrip(dual, empty);
      std::vector<Box> boxes = {
        l.channels, l.cabs, l.input, l.gateSwitch, l.gate, l.eqSwitch, l.bass, l.mid, l.treble, l.output, l.dual};
      if (dual)
        boxes.insert(boxes.end(), {l.mainTab, l.supportTab, l.polarity, l.pan});
      else
        boxes.push_back(l.title);
      CAPTURE(dual);
      CAPTURE(empty);
      for (const Box& box : boxes)
        CHECK(Inside(box, l.panel));
      CheckApart(boxes);
    }
}

TEST_CASE("signal line: both amps stay grabbable on the stereo line, and their values readable")
{
  const AmpStrip l = LayoutAmpStrip(true, false);
  for (int step = 0; step <= 40; ++step)
    for (const bool support : {false, true})
    {
      const float pan = static_cast<float>(step) / 40.f;
      CAPTURE(pan);
      CAPTURE(support);
      const Box flag = PanFlag(l, pan, support);
      CHECK(Inside(flag, l.pan));
      CHECK_FALSE(flag.Overlaps(PanFlag(l, pan, !support))); // two amps in one spot
      const Box value = PanValueBox(flag, l.pan);
      CHECK(Inside(value, l.pan));
      CHECK(value.W() >= 27.f); // "R100"
      CHECK_FALSE(value.Overlaps(flag.Padded(2.f)));
      if (pan <= 0.6f) // it changes sides only where the field ends
        CHECK(value.L > flag.R);
    }
}

TEST_CASE("signal line: channel buttons keep their size until there are too many")
{
  const float room = LayoutAmpStrip(true, false).channels.W() - 20.f;
  CHECK(ChannelButtonStep(room, 4) == doctest::Approx(25.f));
  CHECK(ChannelButtonStep(room, 6) >= 17.f); // the H&K TriAmp
  CHECK(ChannelButtonStep(room, 11) * 11.f <= room);
}

TEST_CASE("signal line: brackets span their half and keep lock and store apart")
{
  for (const bool post : {false, true})
    for (const bool store : {false, true})
    {
      const Bracket b = BracketFor(post, store);
      CHECK(b.span.L >= ColumnBox(post ? Chorus : Pitch).L);
      CHECK(b.span.R <= ColumnBox(post ? Trem : Nam2).R);
      CHECK(b.labelL > b.span.L);
      CHECK(b.lock.L >= b.labelR);
      CHECK(b.lock.W() >= 20.f);
      CHECK(b.lock.B <= kColumnT);
      if (store)
        CHECK_FALSE(b.lock.Overlaps(b.store.Padded(-0.01f)));
    }
}
