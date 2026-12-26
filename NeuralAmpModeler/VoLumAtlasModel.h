#pragma once

// Night Atlas: the amps as stars on BUILD's map, how they fly and what the pointer hits.
//
// Pure geometry and hit-testing, no IGraphics, so the doctests can pin it. Across is
// clean to high gain, up is vintage to modern. Where the stars lie for a given choice is
// VoLumAtlasLayout.h. Everything the pointer does here takes the positions the stars are
// drawn at right now (StarFlight::Now), never where they are heading.

#include "VoLumUiGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace volum::atlas
{

using geom::Box;
using geom::EaseOut;
using geom::Lerp;
using geom::Pt;

inline constexpr float kMapL = 0.f;
inline constexpr float kMapT = 46.f;
inline constexpr float kMapR = 900.f;
inline constexpr float kMapB = 322.f;

inline constexpr Box kFactoryTab{10.f, 53.f, 76.f, 75.f};
inline constexpr Box kCustomTab{80.f, 53.f, 142.f, 75.f};
inline constexpr Box kKeepPedals{150.f, 53.f, 266.f, 75.f};
// A/B, back to the amp before this one; the narrow box stands there while there is none.
inline constexpr Box kCompare{274.f, 53.f, 414.f, 75.f};
inline constexpr Box kCompareIdle{274.f, 53.f, 312.f, 75.f};
// Which lane a star changes. Only there with Dual Amp, and always there then.
inline constexpr Box kLaneSwitch{418.f, 53.f, 576.f, 75.f};
inline constexpr Box kLaneMain{469.f, 53.f, 511.f, 75.f};
inline constexpr Box kLaneSupport{511.f, 53.f, 576.f, 75.f};
// Amps in use that are not in sight. One alone takes the right slot.
inline constexpr Box kChips[2] = {{582.f, 50.f, 734.f, 77.f}, {738.f, 50.f, 890.f, 77.f}};
// Custom stars stay below the buttons.
inline constexpr float kCustomClipT = 78.f;

inline constexpr int kFactoryCount = 15;
// Star ids: a factory amp is its catalog index, a custom amp is offset by this.
inline constexpr int kCustomBase = 1000;
inline constexpr int kNoStar = -1;

// Where the user left the map. Lives in the plugin so closing the editor keeps it, but is
// never saved: it is a view, not a sound.
struct MapMemory
{
  bool customPage = false;
  bool pageKnown = false;
  float pan = 0.f; // of the custom sky
  bool panKnown = false;
  // The amp before this one, per lane: where A/B goes and where the dotted trail ends.
  int previous = kNoStar;
  int previousSupport = kNoStar;
};

inline constexpr bool IsCustomStar(int id)
{
  return id >= kCustomBase;
}

// Hand-placed character per bundled amp, in volum::kAmps order: gain 0..10 (clean to
// high gain), era 0..10 (vintage to modern) and one line on how it sounds.
struct AmpCharacter
{
  float gain;
  float era;
  const char* tagline;
};

inline constexpr AmpCharacter kCharacters[kFactoryCount] = {
  {5.4f, 5.6f, "American chime, British bark"}, // Ampete One
  {3.0f, 3.6f, "Small combo that growls back"}, // Bad Cat Mini Cat
  {7.9f, 6.6f, "Tight gain with a smooth top"}, // Brunetti XL 2
  {9.0f, 8.3f, "Huge, razor-tight, no mercy"}, // Diezel Herbert Mk1
  {8.5f, 9.4f, "Dry, fast and brutally honest"}, // Fryette Deliverance 120
  {7.2f, 7.8f, "Six channels, glass to roar"}, // H&K TriAmp Mk2
  {9.6f, 6.9f, "A thick modern wall with bite"}, // Lichtlaerm Prometheus
  {5.9f, 3.9f, "JCM800 crunch, mids first"}, // Marshall 2204
  {5.0f, 2.2f, "Wide-open seventies crunch"}, // Marshall JMP 2203
  {7.5f, 5.8f, "Every Marshall era in one"}, // Marshall JVM
  {4.4f, 1.2f, "Fat, furry seventies crunch"}, // Orange OD120
  {3.7f, 2.4f, "Woolly, warm, slow to bite"}, // Orange ORS100
  {1.0f, 4.2f, "Glassy clean that loves pedals"}, // Sebago Texas Flood
  {6.8f, 4.7f, "The singing, liquid lead"}, // Soldano SLO100
  {2.1f, 6.0f, "Sweet clean with a warm edge"}, // THC Sunset
};

// Faint constellation lines between amps that share a family or a sound.
struct Kin
{
  int a;
  int b;
};
inline constexpr Kin kKin[] = {{8, 7}, {7, 9}, {10, 11}, {12, 14}, {3, 4}, {5, 3}, {5, 6}, {1, 11}, {13, 9}, {2, 9}};

// Factory amps from clean to high gain. The mouse wheel and Up/Down walk this order,
// so a step always moves to the next star on the right or left.
inline const std::array<int, kFactoryCount>& GainOrder()
{
  static const std::array<int, kFactoryCount> kOrder = [] {
    std::array<int, kFactoryCount> order{};
    for (int i = 0; i < kFactoryCount; ++i)
      order[static_cast<std::size_t>(i)] = i;
    std::sort(order.begin(), order.end(), [](int a, int b) { return kCharacters[a].gain < kCharacters[b].gain; });
    return order;
  }();
  return kOrder;
}

// One step to the next star on the right or left: clean to high gain, then the custom sky,
// whose amps `customOrder` lists from left to right. Wraps at both ends.
inline int StepStar(int current, const std::vector<int>& customOrder, int direction)
{
  std::vector<int> walk(GainOrder().begin(), GainOrder().end());
  for (const int custom : customOrder)
    walk.push_back(kCustomBase + custom);
  const int total = static_cast<int>(walk.size());
  const auto at = std::find(walk.begin(), walk.end(), current);
  const int pos = at == walk.end() ? 0 : static_cast<int>(at - walk.begin());
  return walk[static_cast<std::size_t>(((pos + direction) % total + total) % total)];
}

inline constexpr float kStarArt = 56.f;
inline constexpr float kCustomStarArt = 46.f; // these pictures fill their square
inline constexpr float kChosenArt = 140.f;
inline constexpr float kPartnerZoom = 0.45f; // between a small star and the chosen one
inline constexpr float kRingRadius = 70.f; // the channels, round the chosen amp
inline constexpr float kPartnerRing = 48.f;
inline constexpr float kPreviousRing = 27.f; // brackets round the amp A/B goes back to

// The ring of the Dual Amp partner grows and shrinks with its picture.
inline float PartnerRingNow(float zoom)
{
  return kPartnerRing * Lerp(kStarArt, kChosenArt, zoom) / Lerp(kStarArt, kChosenArt, kPartnerZoom);
}

// --- What the pointer is on ---------------------------------------------------------
// All of it in the coordinates of the stars; on the custom sky the caller adds the pan.

inline constexpr float kStarCore = 22.f; // the picture of a small star itself
inline constexpr float kBigFrom = 0.3f; // from this zoom on a star is a disc, not a small one

inline Box StarHitBox(const Pt& p)
{
  return {p.x - 42.f, p.y - 30.f, p.x + 42.f, p.y + 40.f};
}

// The small star whose picture is under the pointer. It beats everything else on the map:
// what looks like a star is that star, also while it passes a bigger one.
inline int HitStarCore(const std::vector<Pt>& stars, const std::vector<float>& zooms, float x, float y)
{
  int best = -1;
  float bestD = kStarCore;
  for (std::size_t i = 0; i < stars.size(); ++i)
  {
    const float d = std::hypot(x - stars[i].x, y - (stars[i].y - 2.f));
    if (zooms[i] < kBigFrom && d < bestD)
    {
      bestD = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// Index of the star under the pointer, -1 for open sky: a small star's picture, then the
// disc of an enlarged one, then a name, then the nearest star that is close. `names` are
// where the names stand at the moment; it may be empty.
inline int HitStar(const std::vector<Pt>& stars, const std::vector<float>& zooms, const std::vector<Box>& names,
                   float x, float y)
{
  if (const int core = HitStarCore(stars, zooms, x, y); core >= 0)
    return core;
  int disc = -1;
  int close = -1;
  float discD = 1.0e6f;
  float closeD = 1.0e6f;
  for (std::size_t i = 0; i < stars.size(); ++i)
  {
    const float d = std::hypot(x - stars[i].x, y - (stars[i].y - 2.f));
    if (zooms[i] >= kBigFrom && d < Lerp(kStarCore, kRingRadius, zooms[i]) && d < discD)
    {
      discD = d;
      disc = static_cast<int>(i);
    }
    if (d < closeD && StarHitBox(stars[i]).Contains(x, y))
    {
      closeD = d;
      close = static_cast<int>(i);
    }
  }
  if (disc >= 0)
    return disc;
  for (std::size_t i = 0; i < names.size(); ++i)
    if (names[i].Contains(x, y))
      return static_cast<int>(i);
  return close;
}

// The star already lit keeps the pointer until another one is this much closer, so the
// stars making room for it cannot make a drag flicker between two of them.
inline constexpr float kSweepHold = 26.f;

// The star a drag across the sky is over.
inline int NearestStar(const std::vector<Pt>& stars, float x, float y, int current)
{
  int best = -1;
  float bestD = 1.0e12f;
  for (std::size_t i = 0; i < stars.size(); ++i)
  {
    const float d =
      std::hypot(x - stars[i].x, (y - stars[i].y) * 1.2f) - (static_cast<int>(i) == current ? kSweepHold : 0.f);
    if (d < bestD)
    {
      bestD = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// --- Channel ring round the chosen amp --------------------------------------
// One arc per channel, left to right over the top. The lower part of the circle stays
// free because the name plate sits there. Degrees, 0 = up, clockwise.

inline constexpr float kRingStart = -112.f;
inline constexpr float kRingSpan = 224.f;

struct Arc
{
  float from;
  float to;
};

inline Arc ChannelArc(int index, int count)
{
  const float seg = kRingSpan / static_cast<float>(std::max(1, count));
  const float gap = std::min(3.5f, seg * 0.2f);
  const float from = kRingStart + static_cast<float>(index) * seg;
  return {from + gap, from + seg - gap};
}

inline int HitChannelArc(const Pt& chosen, int count, float x, float y)
{
  if (count < 1)
    return -1;
  const float dx = x - chosen.x;
  const float dy = y - (chosen.y - 2.f);
  const float d = std::sqrt(dx * dx + dy * dy);
  if (d < kRingRadius - 10.f || d > kRingRadius + 12.f)
    return -1;
  const float angle = std::atan2(dx, -dy) * 57.29578f;
  if (angle < kRingStart || angle > kRingStart + kRingSpan)
    return -1;
  return std::clamp(static_cast<int>((angle - kRingStart) / (kRingSpan / static_cast<float>(count))), 0, count - 1);
}

inline Box EditButton(const Pt& chosen)
{
  const float y = chosen.y + 75.f;
  return {chosen.x - 26.f, y - 11.f, chosen.x - 2.f, y + 11.f};
}

inline Box DeleteButton(const Pt& chosen)
{
  const float y = chosen.y + 75.f;
  return {chosen.x + 2.f, y - 11.f, chosen.x + 26.f, y + 11.f};
}

// The stars on their way from one layout to the next. Now() and Zooms() are the one source
// of where they are: the picture is drawn from them and the pointer is tested against them.
class StarFlight
{
public:
  // Takes off from wherever the stars are now, so a new choice in mid-flight never jumps.
  void Go(std::vector<Pt> goal, std::vector<float> zoom, bool animate)
  {
    const bool fly = animate && goal.size() == mGoal.size();
    mGoal = std::move(goal);
    mGoalZoom = std::move(zoom);
    mFrom = fly ? mNow : mGoal;
    mFromZoom = fly ? mNowZoom : mGoalZoom;
    Advance(fly ? 0.f : 1.f);
  }
  void Advance(float done)
  {
    mDone = std::clamp(done, 0.f, 1.f);
    const float k = EaseOut(mDone);
    mNow.resize(mGoal.size());
    mNowZoom.resize(mGoal.size());
    for (std::size_t i = 0; i < mGoal.size(); ++i)
    {
      mNow[i] = {Lerp(mFrom[i].x, mGoal[i].x, k), Lerp(mFrom[i].y, mGoal[i].y, k)};
      mNowZoom[i] = Lerp(mFromZoom[i], mGoalZoom[i], k);
    }
  }
  bool Flying() const { return mDone < 1.f; }
  const std::vector<Pt>& Now() const { return mNow; }
  const std::vector<float>& Zooms() const { return mNowZoom; }
  // Where the flight ends. For placing names and scrolling, not for the pointer.
  const std::vector<Pt>& Goal() const { return mGoal; }

private:
  std::vector<Pt> mGoal;
  std::vector<Pt> mFrom;
  std::vector<Pt> mNow;
  std::vector<float> mGoalZoom;
  std::vector<float> mFromZoom;
  std::vector<float> mNowZoom;
  float mDone = 1.f;
};
} // namespace volum::atlas
