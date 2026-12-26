#pragma once

// BUILD geometry and navigation in logical pixels. Catalogue indices are stable;
// the tuning scale is a presentation permutation, never a new preset index.
#include "VoLumKeyboardModel.h"
#include "VoLumTriptychLayout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace volum::dial
{
using triptych_layout::Card;
using triptych_layout::Rect;
using triptych_layout::Row;
using triptych_layout::Stomp;
using triptych_layout::Strip;
using Focus = EVoLumEffectFocus;

// A trim forwards one vertical delta to the existing knob gesture, even on
// diagonals. Accumulate the first two pixels so a shaky start doesn't pick an axis.
struct TrimDrag
{
  static double Gearing(float height) { return 152. / height; }
  enum class Axis
  {
    Undecided,
    Across,
    Upright
  };
  Axis axis = Axis::Undecided;
  float x = 0.f, y = 0.f;
  float VerticalDelta(float dx, float dy)
  {
    if (axis == Axis::Undecided)
    {
      x += dx;
      y += dy;
      if (std::max(std::abs(x), std::abs(y)) < 2.f)
        return 0.f;
      axis = std::abs(x) >= std::abs(y) ? Axis::Across : Axis::Upright;
      return axis == Axis::Across ? -x : y;
    }
    return axis == Axis::Across ? -dx : dy;
  }
};

struct Station
{
  int amp;
  const char* name;
  const char* voice;
};

inline constexpr std::array<Station, 15> kStations{{{12, "Sebago", "Glassy pedal platform"},
                                                    {14, "Sunset", "Warm blues, soft breakup"},
                                                    {1, "Mini Cat", "Chime at the edge"},
                                                    {0, "Ampete", "American or British"},
                                                    {11, "ORS100", "Loose vintage growl"},
                                                    {10, "OD120", "Woolly overdrive"},
                                                    {8, "JMP", "Open British grind"},
                                                    {7, "2204", "Barking mids"},
                                                    {9, "JVM", "Compressed roar"},
                                                    {5, "TriAmp", "Bright, wide rhythm"},
                                                    {2, "XL 2", "Singing upper mids"},
                                                    {4, "Fryette", "Dry, percussive bite"},
                                                    {13, "SLO100", "Liquid lead sustain"},
                                                    {3, "Herbert", "Heavy lows, tight attack"},
                                                    {6, "Prom.", "Modern saturation"}}};
inline constexpr int kCount = static_cast<int>(kStations.size());
// Listening cues, not measured frequency responses.
inline constexpr std::array<const char*, kCount> kVoices = {"Glass",  "Warm", "Chime",  "Hybrid", "Loose",
                                                            "Woolly", "Open", "Bark",   "Roar",   "Wide",
                                                            "Sing",   "Dry",  "Liquid", "Tight",  "Dense"};
struct Band
{
  int first, last;
  const char* label;
};
inline constexpr std::array<Band, 4> kBands{{{0, 2, "CLEAN"}, {3, 3, "EDGE"}, {4, 7, "CRUNCH"}, {8, 14, "HIGH GAIN"}}};

struct Lane
{
  int factory = -1, custom = -1;
  int Code() const { return custom < 0 ? factory : kCount + custom; }
};

struct Tuning
{
  Lane main, partner;
  bool dual = false, support = false;
  bool ToSupport() const { return dual && support; }
  // Recalling a pair while sweeping MAIN changes the number of panels,
  // not the gesture owner. Only crossing from one lane to the other cancels.
  bool Retargets(bool nextDual, bool nextSupport) const { return ToSupport() != (nextDual && nextSupport); }
  Lane Target() const { return ToSupport() ? partner : main; }
  int Preview(int hover, bool scrubbing) const
  {
    return !scrubbing && hover >= 0 && hover < kCount && kStations[hover].amp != Target().Code() ? hover : -1;
  }
};
// A deleted custom amp must never silently resolve to its old shelf index.
struct History
{
  struct Entry
  {
    int factory = -1;
    std::string custom;
  };
  std::array<Entry, 2> previous;
  void Remember(const Tuning& tuning, int next, const std::string& id)
  {
    const Lane current = tuning.Target();
    if (next != current.Code())
      previous[tuning.ToSupport()] = current.custom < 0 ? Entry{current.factory, {}} : Entry{-1, id};
  }
  template <typename Resolve>
  int Previous(const Tuning& tuning, Resolve resolve) const
  {
    const auto& entry = previous[tuning.ToSupport()];
    const int i = entry.custom.empty() ? -1 : resolve(entry.custom);
    return i < 0 ? entry.factory : kCount + i;
  }
};
// The name opens the complete picker; its wings step directly. Division
// and voice pickers use the whole compact touch target for their list.
inline int ChoiceStep(float x, float width)
{
  if (width < 100 || x < 0 || x >= width)
    return 0;
  return x < 22 ? -1 : x >= width - 22 ? 1 : 0;
}
inline int StepChoice(int current, int first, int count, int delta)
{
  return first + (current - first + count + delta) % count;
}
inline int Position(int amp)
{
  for (int i = 0; i < kCount; ++i)
    if (kStations[i].amp == amp)
      return i;
  return -1;
}
inline int Step(int amp, int custom, int customCount, int direction)
{
  const int n = kCount + customCount;
  const int current = custom >= 0 && custom < customCount ? kCount + custom : Position(amp);
  const int pos = (current + direction + n) % n;
  return pos < kCount ? kStations[pos].amp : pos;
}
inline Rect StationRect(int i)
{
  const float l = 19.f + 50.f * i;
  return {l, 75.f, l + 50.f, 141.f};
}
inline int StationAt(float x, float y)
{
  if (x < StationRect(0).L || x >= StationRect(kCount - 1).R || y < 75.f || y >= 141.f)
    return -1;
  return static_cast<int>((x - 19.f) / 50.f);
}

// A fast pass over intermediate stations costs no model loads. Pausing auditions
// the last crossed station, releasing commits it even before the dwell expires.
struct Sweep
{
  int pending = -1;
  double due = 0.;
  void Cross(int station, double nowMs)
  {
    if (station >= 0 && pending != station)
    {
      pending = station;
      due = nowMs + 85.;
    }
  }
  int Take(double nowMs, bool release)
  {
    if (!release && nowMs < due)
      return -1;
    const int result = pending;
    pending = -1;
    return result;
  }
};
inline constexpr int kColumns = 4, kShelfRows = 8;
inline constexpr float kShelfTop = 82.f, kRowHeight = 30.f;
inline constexpr float kShelfHeight = kShelfRows * kRowHeight, kShelfBottom = kShelfTop + kShelfHeight;
inline float ShelfHeight(int count)
{
  return ((count + kColumns - 1) / kColumns) * kRowHeight;
}
inline Rect ShelfCell(int index, float scroll)
{
  const float x = 19.f + (index % kColumns) * 214.f;
  const float y = kShelfTop + (index / kColumns) * kRowHeight - scroll;
  return {x, y, x + 210.f, y + 28.f};
}
inline int ShelfAt(float x, float y, float scroll, int count)
{
  if (x < 19.f || x >= 875.f || y < kShelfTop || y >= kShelfBottom)
    return -1;
  const int row = static_cast<int>((y - kShelfTop + scroll) / kRowHeight);
  const int i = row * kColumns + static_cast<int>((x - 19.f) / 214.f);
  const auto cell = ShelfCell(i, scroll);
  return i < count && x < cell.R && y < cell.B ? i : -1;
}

inline constexpr std::array<Focus, 8> kOrder = {Focus::PITCH,  Focus::COMP,  Focus::PRE_NAM1, Focus::PRE_NAM2,
                                                Focus::CHORUS, Focus::DELAY, Focus::REVERB,   Focus::TREMOLO};
inline constexpr std::array<int, 8> kPower = {kPrePitchActive, kPreCompActive, kPreNam1Active, kPreNam2Active,
                                              kChorusActive,   kDelayActive,   kReverbActive,  kTremoloActive};
inline constexpr std::array<const char*, 8> kNames = {
  "Pitch", "Comp", "NAM 1", "NAM 2", "Chorus", "Delay", "Reverb", "Tremolo"};
inline int Index(Focus focus)
{
  for (int i = 0; i < 8; ++i)
    if (kOrder[i] == focus)
      return i;
  return -1;
}
inline Focus FocusForParam(int param)
{
  using namespace keyboard;
  const auto has = [param](const auto& params) {
    return std::find(params.begin(), params.end(), param) != params.end();
  };
  if (has(kPitchTransposeParams) || has(kPitchOctaverParams))
    return Focus::PITCH;
  if (has(kCompParams))
    return Focus::COMP;
  if (has(kPreNam1Params))
    return Focus::PRE_NAM1;
  if (has(kPreNam2Params))
    return Focus::PRE_NAM2;
  if (has(kChorusParams))
    return Focus::CHORUS;
  if (has(kDelayParams))
    return Focus::DELAY;
  if (has(kOktaverbParams))
    return Focus::REVERB;
  if (has(kTremoloHarmonicParams))
    return Focus::TREMOLO;
  return Focus::AMP;
}
inline Focus Adjacent(Focus focus, int step)
{
  const int i = Index(focus);
  if (i < 0)
    return Focus::AMP;
  return kOrder[(i / 4) * 4 + (i + 4 + step) % 4];
}
inline bool KeepBoth(bool pre, bool post)
{
  return !(pre && post);
}
inline int ChannelAt(float x, int count)
{
  const auto keys = triptych_layout::Channels();
  if (count < 1 || count > 6 || x < keys.L || x >= keys.L + count * 32.f)
    return -1;
  return static_cast<int>((x - keys.L) / 32.f);
}
} // namespace volum::dial
