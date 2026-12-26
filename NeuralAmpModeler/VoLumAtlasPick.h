#pragma once

// Night Atlas: what a star click means and when a sweep loads its amp. No IGraphics, so
// the doctests can pin it.

#include "VoLumAtlasModel.h"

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
