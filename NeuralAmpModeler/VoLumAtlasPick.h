#pragma once

// Night Atlas: what a star click means and when a sweep loads its amp. No IGraphics, so
// the doctests can pin it.

#include "VoLumAtlasModel.h"

#include <utility>
#include <vector>

namespace volum::atlas
{

// What the plugin tells the map. Star ids: catalog index, or kCustomBase + custom index.
struct MapView
{
  int main = 0;
  int support = kNoStar;
  bool dual = false;
  bool supportFocused = false;
  bool pickingSupport = false; // the next star becomes the SUPPORT amp
  int channel = 0; // of the lane being edited
  int channelCount = 0;
  bool keepPedals = false;
  bool covered = false; // PLAY is on top

  int Focus() const { return supportFocused ? support : main; }
  int Partner() const { return !dual ? kNoStar : (supportFocused ? main : support); }
  bool operator==(const MapView& o) const
  {
    return main == o.main && support == o.support && dual == o.dual && supportFocused == o.supportFocused
           && pickingSupport == o.pickingSupport && channel == o.channel && channelCount == o.channelCount
           && keepPedals == o.keepPedals && covered == o.covered;
  }
  bool operator!=(const MapView& o) const { return !(*this == o); }
};

enum class StarClick
{
  Nothing,
  SwapLane, // the other lane's amp: edit that lane
  Pick
};

// `shown` is the star drawn as chosen, which runs ahead of the plugin while sweeping.
inline StarClick ClickMeans(const MapView& view, int shown, int id)
{
  if (view.pickingSupport)
    return StarClick::Pick; // also the MAIN amp itself: one amp may fill both lanes
  if (view.dual && id == view.Partner() && id != shown)
    return StarClick::SwapLane;
  return id == shown ? StarClick::Nothing : StarClick::Pick;
}

// The amp A/B goes back to, in the lane being edited.
inline int PreviousStar(const MapMemory& memory, const MapView& view)
{
  if (view.pickingSupport)
    return kNoStar;
  const int id = view.supportFocused ? memory.previousSupport : memory.previous;
  return id == view.Focus() ? kNoStar : id;
}

// The rig went from `before` to `now`: keeps the amp it left. A sweep that rested on the
// way still leads back to where it started (`sweptFrom`, else kNoStar).
inline void RememberPrevious(MapMemory& memory, const MapView& before, const MapView& now, int sweptFrom)
{
  const auto left = [sweptFrom](
                      int from, int to) { return sweptFrom != kNoStar && sweptFrom != to ? sweptFrom : from; };
  if (before.main != now.main)
  {
    memory.previous = left(before.main, now.main);
    memory.previousSupport = kNoStar; // the new amp may have brought its own partner
  }
  else if (before.support != now.support && before.support != kNoStar && now.support != kNoStar)
    memory.previousSupport = left(before.support, now.support);
}

// An amp in use that is not in sight: on the other page, or scrolled away. It stands in the
// button row with its picture and name.
struct Chip
{
  int id = kNoStar;
  bool focused = false; // of the lane being edited: a click shows it. Else a click edits it
  bool support = false;
  bool both = false; // one amp in both lanes
};

// MAIN first. `shown` as in ClickMeans; `inSight(id)` tells whether a star can be seen.
template <typename InSight>
std::vector<Chip> ChipsFor(const MapView& view, int shown, const InSight& inSight)
{
  std::vector<Chip> chips;
  const int partner = view.Partner();
  const bool both = view.dual && partner == shown && shown != kNoStar;
  if (shown != kNoStar && !inSight(shown))
    chips.push_back({shown, true, view.supportFocused, both});
  if (view.dual && !both && partner != kNoStar && !inSight(partner))
    chips.push_back({partner, false, !view.supportFocused, false});
  if (chips.size() == 2 && chips[0].support)
    std::swap(chips[0], chips[1]);
  return chips;
}

inline const Box& ChipBox(std::size_t index, std::size_t count)
{
  return kChips[count > 1 ? index : 1];
}

// A sweep moves the selection from star to star but loads only the amp it rests on, so
// browsing never queues a capture per star. Times are milliseconds on any steady clock.
class RestingPick
{
public:
  static constexpr double kRestMs = 120.0;

  void Rest(int star, double nowMs)
  {
    mStar = star;
    mSince = nowMs;
  }
  bool Active() const { return mStar != kNoStar; }
  bool Rested(double nowMs) const { return Active() && nowMs - mSince > kRestMs; }
  int Take() { return std::exchange(mStar, kNoStar); }
  void Cancel() { mStar = kNoStar; }

private:
  int mStar = kNoStar;
  double mSince = 0.0;
};

} // namespace volum::atlas
