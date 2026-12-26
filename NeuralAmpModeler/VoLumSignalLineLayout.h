#pragma once

// Where everything lies in the lower half of BUILD: the amp strip, the PRE and POST
// brackets, and one column per pedal. Nothing here opens, closes or moves: a mode only
// fills rows that were free. Pure geometry, so a doctest can click it.

#include "VoLumSignalShapes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace volum::line
{

// --- Heights every part agrees on ----------------------------------------------------

inline constexpr float kStripT = 326.f;
inline constexpr float kStripB = 377.f;
inline constexpr float kBracketT = 378.f;
inline constexpr float kBracketB = 392.f;
inline constexpr float kColumnT = 392.f;
inline constexpr float kHeadB = 407.f; // name and power
inline constexpr float kLineY = 428.f; // the signal line itself
inline constexpr float kPictureB = 449.f;
inline constexpr float kModesT = 450.f;
inline constexpr float kModesB = 475.f;
inline constexpr float kRowsT = 475.f;
inline constexpr float kRowH = 18.f;
inline constexpr int kRowCount = 6;
inline constexpr float kColumnB = kRowsT + kRowH * static_cast<float>(kRowCount);

// --- A setting is a star on a thread --------------------------------------------------

// The horizontal line one setting lives on. Right is always more.
struct Thread
{
  float l = 0.f;
  float r = 0.f;
  float y = 0.f;

  float Length() const { return r - l; }
  float At(float value) const { return Lerp(l, r, std::clamp(value, 0.f, 1.f)); }
};

// The star keeps this far from the bottom of its row, which cuts off what reaches lower.
inline constexpr float kStarReach = 5.f;
inline Thread ThreadOf(const Box& row)
{
  return {row.L + 5.f, row.R - 5.f, row.B - kStarReach};
}

// Pixels of travel for the whole range, the same for every setting, so the hand learns one
// feel. A little longer than the threads are drawn: small moves stay easy to hit.
inline constexpr float kDragTravel = 120.f;

// --- Pedal columns --------------------------------------------------------------------

// Left edge of the PRE half, the gap where the line climbs into the amp, and the widths.
inline constexpr float kPreL = 36.f;
inline constexpr float kPostL = 411.f;

inline float ColumnWidth(Section s)
{
  switch (s)
  {
    case Comp: return 92.f;
    case Nam1:
    case Nam2: return 88.f;
    case Chorus: return 89.f;
    case Delay: return 102.f;
    case Reverb: return 105.f;
    case Trem: return 89.f;
    default: return 91.f;
  }
}

inline Box ColumnBox(Section s)
{
  const bool post = s > Amp;
  float x = post ? kPostL : kPreL;
  for (int i = post ? Chorus : Pitch; i < s; ++i)
    x += ColumnWidth(static_cast<Section>(i));
  return {x, kColumnT, x + ColumnWidth(s), kColumnB};
}

// Name, power pill and picture are one big switch, like stepping on the pedal.
inline Box HeadBox(const Box& column)
{
  return {column.L + 1.f, column.T, column.R - 1.f, kPictureB};
}

inline Box PowerPill(const Box& column)
{
  return {column.R - 22.f, column.T + 3.f, column.R - 4.f, column.T + 12.f};
}

// From edge to edge, so the pictures of neighbours meet on the line.
inline PicBox PictureBox(const Box& column)
{
  return {column.L, column.W(), kLineY, kPictureB - kLineY - 2.f};
}

// The modes as words, or the pedal of a NAM slot.
inline Box ModesBox(const Box& column)
{
  return {column.L + 3.f, kModesT, column.R - 3.f, kModesB - 1.f};
}

inline Box RowBox(const Box& column, int row)
{
  const float t = kRowsT + kRowH * static_cast<float>(row);
  return {column.L + 2.f, t, column.R - 2.f, t + kRowH};
}

enum class RowKind
{
  Setting, // `idx` is the row in TableFor(section)
  Flavour, // INSTANT POLY, VINTAGE MODERN, HALO SHIMMER BLOOM
  Switches // SYNC, PING-PONG
};

struct DeckRow
{
  int row;
  RowKind kind;
  int idx;
};

// Everything that does something in the current mode, and the row it lies in. A setting
// two modes share keeps its row in both, so changing the mode moves nothing.
inline std::vector<DeckRow> RowsFor(Section section, const EffectState& e)
{
  using K = RowKind;
  switch (section)
  {
    case Pitch:
      if (e.mode == 0)
        return {
          {0, K::Flavour, 0}, {1, K::Setting, kPitchSemi}, {2, K::Setting, kPitchMix}, {3, K::Setting, kPitchLevel}};
      return {{0, K::Flavour, 0},
              {1, K::Setting, kPitchDown},
              {2, K::Setting, kPitchUp},
              {4, K::Setting, kPitchDry},
              {3, K::Setting, kPitchLevel}};
    case Comp:
      return {{0, K::Setting, kCompInput},
              {1, K::Setting, kCompAttack},
              {2, K::Setting, kCompRelease},
              {3, K::Setting, kCompOutput}};
    case Nam1:
    case Nam2:
      if (e.empty)
        return {};
      return {{0, K::Setting, kNamGain},  {1, K::Setting, kNamBass},   {2, K::Setting, kNamMid},
              {3, K::Setting, kNamMidHz}, {4, K::Setting, kNamTreble}, {5, K::Setting, kNamLevel}};
    case Chorus:
      return {{0, K::Setting, kChoRate},
              {1, K::Setting, kChoDepth},
              {2, K::Setting, kChoTone},
              {3, K::Setting, kChoWidth},
              {4, K::Setting, kChoMix}};
    case Delay:
      return {{0, K::Setting, e.sync ? kDlyDivision : kDlyTime},
              {1, K::Setting, kDlyFeedback},
              {2, K::Setting, kDlyMix},
              {3, K::Setting, kDlyTone},
              {4, K::Setting, kDlyAge},
              {5, K::Switches, 0}};
    case Reverb:
    {
      std::vector<DeckRow> rows = {
        {0, K::Setting, kRevMix}, {1, K::Setting, kRevDecay}, {2, K::Setting, kRevTone}, {3, K::Setting, kRevPreDelay}};
      if (e.mode == kVoLumReverbModeOktaverb)
      {
        rows.push_back({4, K::Setting, kRevIntensity});
        rows.push_back({5, K::Flavour, 0});
      }
      return rows;
    }
    case Trem:
    {
      std::vector<DeckRow> rows = {{0, K::Setting, e.sync ? kTrmDivision : kTrmRate},
                                   {1, K::Setting, kTrmDepth},
                                   {2, K::Setting, kTrmShape},
                                   {3, K::Setting, kTrmMix},
                                   {5, K::Switches, 0}};
      if (e.mode == kVoLumTremoloModeHarmonic)
        rows.push_back({4, K::Setting, kTrmCrossover});
      return rows;
    }
    case Amp:
    case kSectionCount: break;
  }
  return {};
}

// --- Words to choose from ---------------------------------------------------------------

// How many of `count` words stand in the first of the two lines.
inline int WordsInFirstLine(int count, bool twoLines)
{
  return twoLines && count > 1 ? count / 2 + (count > 2 ? count % 2 : 0) : count;
}

// How wide a word in capitals runs, in ems of the label font.
inline float WordEms(const char* word)
{
  float ems = 0.f;
  for (const char* c = word; *c; ++c)
    ems += *c == 'I' ? 0.34f : (std::strchr("MW", *c) ? 0.98f : (std::strchr("EFLPST", *c) ? 0.62f : 0.74f));
  return ems;
}

// Each word gets room by its length, so none has to be cut to fit an even grid.
inline std::vector<Box> WordCells(const Box& box, const std::vector<const char*>& words, bool twoLines)
{
  std::vector<Box> cells;
  const int count = static_cast<int>(words.size());
  const int first = WordsInFirstLine(count, twoLines);
  const int lines = first < count ? 2 : 1;
  const float lineH = box.H() / static_cast<float>(lines);
  const auto weight = [&](int i) { return WordEms(words[static_cast<std::size_t>(i)]) + 0.5f; };
  for (int line = 0; line < lines; ++line)
  {
    const int from = line == 0 ? 0 : first;
    const int to = line == 0 ? first : count;
    float total = 0.f;
    for (int i = from; i < to; ++i)
      total += weight(i);
    float x = box.L;
    for (int i = from; i < to; ++i)
    {
      const float r = i == to - 1 ? box.R : x + box.W() * weight(i) / total;
      const float t = box.T + lineH * static_cast<float>(line);
      cells.push_back({x, t, r, t + lineH});
      x = r;
    }
  }
  return cells;
}

// Breaks a name at the last space whose first part still fits, so "PettyJohn Mash" stays
// whole in a narrow column.
template <typename Fits>
std::pair<std::string, std::string> TwoLines(const std::string& name, const Fits& fits)
{
  if (fits(name))
    return {name, {}};
  std::size_t best = std::string::npos;
  for (std::size_t at = name.find(' '); at != std::string::npos; at = name.find(' ', at + 1))
    if (fits(name.substr(0, at)))
      best = at;
  if (best == std::string::npos)
    return {name, {}};
  return {name.substr(0, best), name.substr(best + 1)};
}

inline constexpr float kSwitchLabelX = 10.f; // behind the lamp of a small switch
// SYNC and PING-PONG share the last row of DELAY; TREMOLO has SYNC alone.
inline Box SwitchBox(const Box& row, int index, int count)
{
  if (count == 1)
    return row;
  // SYNC and PING-PONG need every pixel, most of all in a window of 900 x 600.
  const float split = row.L + row.W() * 0.37f;
  return index == 0 ? Box{row.L - 0.5f, row.T, split, row.B} : Box{split, row.T, row.R + 0.5f, row.B};
}

// --- The amp strip --------------------------------------------------------------------

struct AmpStrip
{
  Box panel;
  Box title; // Single Amp
  Box mainTab; // Dual Amp, in the title's place
  Box supportTab;
  Box channels;
  Box cabs;
  Box input;
  Box gateSwitch;
  Box gate;
  Box eqSwitch;
  Box bass;
  Box mid;
  Box treble;
  Box output;
  Box dual;
  Box polarity;
  Box pan; // the stereo field: L and R with both flags between them
  float panL = 0.f;
  float panR = 0.f;
  float panY = 0.f;
};

// Everything keeps its place when Dual Amp comes on. Only the DUAL AMP button makes room,
// for the stereo field it brings along.
inline AmpStrip LayoutAmpStrip(bool dual, bool supportEmpty)
{
  AmpStrip l;
  l.panel = {kLineL, kStripT, kLineR, kStripB};
  constexpr float aT = kStripT + 4.f;
  constexpr float aB = kStripT + 25.f;
  constexpr float bT = kStripT + 28.f;
  constexpr float bB = kStripB - 2.f;
  l.title = {44.f, aT, 150.f, aB};
  l.mainTab = {40.f, aT, 88.f, aB};
  l.supportTab = {91.f, aT, supportEmpty ? 166.f : 160.f, aB};
  l.channels = {171.f, aT, 295.f, aB};
  l.cabs = {302.f, aT, 632.f, aB};
  l.input = {38.f, bT, 134.f, bB};
  l.gateSwitch = {143.f, bT, 167.f, bB};
  l.gate = {167.f, bT, 257.f, bB};
  l.eqSwitch = {266.f, bT, 308.f, bB};
  l.bass = {308.f, bT, 378.f, bB};
  l.mid = {380.f, bT, 446.f, bB};
  l.treble = {448.f, bT, 524.f, bB};
  l.output = {532.f, bT, 632.f, bB};
  l.dual = dual ? Box{641.f, aT, 757.f, aB} : Box{641.f, aT, 790.f, bB - 2.f};
  l.polarity = {762.f, aT, 790.f, aB};
  l.pan = {641.f, bT - 1.f, 792.f, bB + 1.f};
  l.panL = 662.f;
  l.panR = 770.f;
  l.panY = l.pan.MH();
  return l;
}

// Both amps ride one stereo line. MAIN hangs above it and SUPPORT below, so two amps
// panned to the same spot can still both be grabbed.
inline Box PanFlag(const AmpStrip& l, float pan01, bool support)
{
  const float x = Lerp(l.panL, l.panR, std::clamp(pan01, 0.f, 1.f));
  return support ? Box{x - 10.f, l.panY, x + 10.f, l.pan.B} : Box{x - 10.f, l.pan.T, x + 10.f, l.panY};
}

inline constexpr float kPanValueW = 30.f; // "R100"

// The value stands right of the flag, or left of it where the field ends.
inline Box PanValueBox(const Box& flag, const Box& field)
{
  if (flag.R + 3.f + kPanValueW <= field.R)
    return {flag.R + 3.f, flag.T, flag.R + 3.f + kPanValueW, flag.B};
  return {flag.L - 3.f - kPanValueW, flag.T, flag.L - 3.f, flag.B};
}

// Channel buttons keep their size until the lane runs out of room, then shrink evenly.
inline float ChannelButtonStep(float available, int count)
{
  return std::clamp(available / static_cast<float>(std::max(1, count)), 9.f, 25.f);
}

// --- PRE / POST brackets -------------------------------------------------------------

struct Bracket
{
  Box span;
  Box lock;
  Box store;
  float labelL = 0.f;
  float labelR = 0.f;
};

inline Bracket BracketFor(bool post, bool canStore)
{
  Bracket b;
  const Box first = ColumnBox(post ? Chorus : Pitch);
  const Box last = ColumnBox(post ? Trem : Nam2);
  b.span = {first.L + 2.f, kBracketT, last.R - 2.f, kBracketB};
  const float w = canStore ? 74.f : 54.f;
  b.labelL = b.span.MW() - w * 0.5f;
  b.labelR = b.labelL + 30.f;
  b.lock = {b.labelR + 2.f, kBracketT - 1.f, b.labelR + 24.f, kBracketB};
  b.store = canStore ? Box{b.lock.R, kBracketT - 1.f, b.lock.R + 20.f, kBracketB} : Box{};
  return b;
}

} // namespace volum::line
