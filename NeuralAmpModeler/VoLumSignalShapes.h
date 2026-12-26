#pragma once

// The shapes in BUILD's signal pictures as plain maths: what each setting does to the line.
// No IGraphics, so a doctest can check that every setting moves its picture.

#include "VoLumSignalLineModel.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace volum::line
{

// The horizontal strip a picture is drawn in: left edge, width, centre line and half height.
struct PicBox
{
  float x = 0.f;
  float w = 0.f;
  float cy = 0.f;
  float h = 0.f;
};

// Every picture starts and ends on the line, so eight of them read as one signal.
inline float Envelope(float u)
{
  const float s = std::sin(3.14159265f * std::clamp(u, 0.f, 1.f));
  return s <= 0.f ? 0.f : std::pow(s, 0.3f);
}

inline constexpr float kSemiMin = -12.f;
inline constexpr float kSemiRange = 19.f;

inline float Semitones(const EffectState& e)
{
  return kSemiMin + e.n[kPitchSemi] * kSemiRange;
}

// LEVEL and OUTPUT: how tall a picture stands, never less than two thirds.
inline float LevelScale(float level)
{
  return 0.66f + 0.34f * std::clamp(level, 0.f, 1.f);
}

struct CompShape
{
  float hit = 0.2f; // where the note starts
  float down = 0.f; // gain reduction fully reached
  float up = 0.f; // gain recovered
  float dip = 0.f; // depth 0..1

  float Gain(float u) const
  {
    if (u < hit)
      return 1.f;
    if (u < down)
      return 1.f - dip * (u - hit) / (down - hit);
    if (u < down + 0.06f)
      return 1.f - dip;
    if (u < up)
      return 1.f - dip * (1.f - (u - down - 0.06f) / (up - down - 0.06f));
    return 1.f;
  }
};

inline CompShape MakeCompShape(const EffectState& e)
{
  CompShape s;
  s.down = s.hit + 0.04f + e.n[kCompAttack] * 0.22f;
  s.up = s.down + 0.10f + e.n[kCompRelease] * 0.38f;
  s.dip = 0.15f + 0.75f * e.n[kCompInput];
  return s;
}

struct DelayShape
{
  float x0 = 0.f; // the played note
  float gap = 0.f; // distance between echoes
  float first = 0.f; // height of the first echo
  float decay = 0.f; // each echo's height relative to the one before
};

inline DelayShape MakeDelayShape(const EffectState& e, const PicBox& b)
{
  DelayShape s;
  s.x0 = b.x + b.w * 0.05f;
  s.gap = (0.13f + 0.34f * (e.sync ? e.n[kDlyDivision] : e.n[kDlyTime])) * b.w;
  s.first = b.h * (0.16f + 0.72f * e.n[kDlyMix]);
  s.decay = 0.25f + 0.74f * e.n[kDlyFeedback];
  return s;
}

struct ReverbShape
{
  float x0 = 0.f; // the played note
  float start = 0.f; // after PRE-DLY
  float length = 0.f;
  float top = 0.f;
};

inline ReverbShape MakeReverbShape(const EffectState& e, const PicBox& b)
{
  ReverbShape s;
  s.x0 = b.x + b.w * 0.06f;
  s.start = s.x0 + b.w * (0.03f + 0.20f * e.n[kRevPreDelay]);
  s.length = b.w * (0.10f + 0.60f * std::sqrt(std::max(0.f, e.n[kRevDecay])));
  s.top = b.h * (0.18f + 0.78f * e.n[kRevMix]);
  return s;
}

struct ChorusShape
{
  float period = 0.f; // of one sweep, as a fraction of the width
  float spread = 0.f; // how far the two voices sit from the dry line
  float sway = 0.f; // how far each voice moves

  float Sweep(float u) const { return -std::cos(6.2831853f * (u - 0.5f) / period); }
};

inline ChorusShape MakeChorusShape(const EffectState& e, const PicBox& b)
{
  return {0.84f - 0.6f * e.n[kChoRate], b.h * (0.10f + 0.40f * e.n[kChoWidth]), b.h * 0.44f * e.n[kChoDepth]};
}

// Length of one tremolo cycle as a fraction of the width.
inline float TremPeriod(const EffectState& e)
{
  const float speed = e.sync ? 1.f - e.n[kTrmDivision] : e.n[kTrmRate];
  return 0.5f - 0.4f * speed;
}

// Volume 0..1 at `u`; SHAPE morphs the sine toward a square chop, MIX fades it in.
inline float TremGain(const EffectState& e, float u)
{
  const float s = std::cos(6.2831853f * u / TremPeriod(e));
  const float hard = std::tanh(s * 6.f) / std::tanh(6.f);
  const float lfo = Lerp(s, hard, e.n[kTrmShape]);
  return 1.f - e.n[kTrmDepth] * e.n[kTrmMix] * (0.5f - 0.5f * lfo);
}

// Three-band tone curve in knob units around 5. `midAt` is the mid band's centre 0..1.
inline float ToneCurve(float u, float bass, float mid, float treble, float midAt)
{
  const float lo = 1.f / (1.f + std::exp((u - 0.2f) * 22.f));
  const float hi = 1.f / (1.f + std::exp((0.8f - u) * 22.f));
  const float t = (u - midAt) / 0.13f;
  const float peak = std::exp(-t * t);
  return ((bass - 5.f) * lo + (treble - 5.f) * hi + (mid - 5.f) * peak) / std::max(1.f, lo + hi + peak);
}

inline float NamMidAt(const EffectState& e)
{
  return 0.22f + e.n[kNamMidHz] * 0.56f;
}

// New normalized value after moving `delta` pixels along a thread that is `perRange` long.
// Fine moves are four times slower.
inline float DragValue(float value, float delta, float perRange, bool fine)
{
  if (perRange == 0.f)
    return value;
  return std::clamp(value + delta * (fine ? 0.25f : 1.f) / perRange, 0.f, 1.f);
}

// SEMI shows whole semitones, so the hand must not leave it between two: "-2 st" that is
// really -2.4 plays out of tune.
inline double HandValue(int param, double value)
{
  return param == kPrePitchSemitones ? std::round(value) : value;
}

} // namespace volum::line
