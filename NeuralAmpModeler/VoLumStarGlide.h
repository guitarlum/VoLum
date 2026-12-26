#pragma once

// The one movement in BUILD's signal line. A setting that changes by itself (another amp,
// a preset, a new mode, the host) does not jump: its star glides to the new place. A star
// under the pointer never lags, because the hand places it directly.
//
// Pure: the caller brings the clock, so a doctest can fly it.

#include "VoLumUiGeometry.h"

#include <cmath>

namespace volum::line
{

inline constexpr double kGlideMs = 320.0;

class Glide
{
public:
  // 0..1 along the setting's thread at `now`. At rest this is exactly the goal, so a view
  // that compares what it painted with what it would paint finds nothing to do.
  float At(double now) const
  {
    if (!mMoving || now - mStart >= kGlideMs)
      return mGoal;
    return geom::Lerp(mFrom, mGoal, geom::EaseOut(static_cast<float>((now - mStart) / kGlideMs)));
  }

  float Goal() const { return mGoal; }

  // The setting now is `goal`, changed by something other than its own star. A new goal in
  // mid-flight continues from where the star is.
  void Aim(float goal, double now)
  {
    if (!mKnown)
      Place(goal);
    else if (std::fabs(goal - mGoal) > kSame)
    {
      mFrom = At(now);
      mGoal = goal;
      mStart = now;
      mMoving = true;
    }
  }

  // The hand put the star there.
  void Place(float value)
  {
    mFrom = mGoal = value;
    mMoving = false;
    mKnown = true;
  }

private:
  // A control and its parameter may round the same value differently in the last digits.
  static constexpr float kSame = 1.0e-4f;

  float mFrom = 0.f;
  float mGoal = 0.f;
  double mStart = 0.0;
  bool mMoving = false;
  bool mKnown = false;
};

} // namespace volum::line
