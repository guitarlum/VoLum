#pragma once

// The dots of BUILD's effect pictures: where each one sits for a given setting, how far it
// travels per parameter range, and where the value labels go so they never cover each
// other. Shared by the drawing code, the mouse and the doctests.

#include "VoLumSignalLineModel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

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

enum class Side
{
  Top,
  Right,
  Bottom,
  Left
};

// One dot that can be pulled. `xi` / `yi` index into the section's table, -1 when that
// direction does nothing. `perX` / `perY` are the pixels for the full parameter range;
// a negative value means the setting falls as the dot moves right (or up).
struct Handle
{
  int xi = -1;
  int yi = -1;
  float x = 0.f;
  float y = 0.f;
  float perX = 1.f;
  float perY = 1.f;
  Side side = Side::Top;
};

struct HandleList
{
  std::array<Handle, 4> h{};
  int count = 0;
  void Add(const Handle& handle)
  {
    if (count < static_cast<int>(h.size()))
      h[static_cast<std::size_t>(count++)] = handle;
  }
  const Handle& operator[](int i) const { return h[static_cast<std::size_t>(i)]; }
};

// --- Shapes shared by the drawing code and the dots -------------------------------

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

struct CompShape
{
  float hit = 0.27f; // where the note starts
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
  s.up = s.down + 0.10f + e.n[kCompRelease] * 0.34f;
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
  s.gap = (0.10f + 0.36f * (e.sync ? e.n[kDlyDivision] : e.n[kDlyTime])) * b.w;
  s.first = b.h * (0.16f + 0.66f * e.n[kDlyMix]);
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
  s.top = b.h * (0.14f + 0.72f * e.n[kRevMix]);
  return s;
}

struct ChorusShape
{
  float period = 0.f; // of one sweep, as a fraction of the width
  float spread = 0.f; // how far the two voices sit from the dry line
  float sway = 0.f; // how far each voice moves

  // The sweep is anchored in the middle, so its left crest glides right as RATE rises.
  float Sweep(float u) const { return -std::cos(6.2831853f * (u - 0.5f) / period); }
  float LeftCrest() const { return 0.5f - period * 0.5f; }
};

inline ChorusShape MakeChorusShape(const EffectState& e, const PicBox& b)
{
  return {0.84f - 0.6f * e.n[kChoRate], b.h * (0.08f + 0.34f * e.n[kChoWidth]), b.h * 0.46f * e.n[kChoDepth]};
}

// Length of one tremolo cycle as a fraction of the width.
inline float TremPeriod(const EffectState& e)
{
  const float speed = e.sync ? 1.f - e.n[kTrmDivision] : e.n[kTrmRate];
  return 0.5f - 0.4f * speed;
}

// Volume 0..1 at `u`; SHAPE morphs the sine toward a square chop.
inline float TremGain(const EffectState& e, float u)
{
  const float s = std::cos(6.2831853f * u / TremPeriod(e));
  const float hard = std::tanh(s * 6.f) / std::tanh(6.f);
  const float lfo = Lerp(s, hard, e.n[kTrmShape]);
  return 1.f - e.n[kTrmDepth] * (0.5f - 0.5f * lfo);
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

inline float NamToneY(const PicBox& b, float knob)
{
  return b.cy - (knob - 5.f) / 5.f * b.h * 0.72f;
}

// Every dot of one effect. The open picture shows them all, a closed section only its
// most used one.
inline HandleList HandlesFor(Section section, const EffectState& e, const PicBox& b, bool big)
{
  HandleList out;
  const auto& n = e.n;
  switch (section)
  {
    case Pitch:
      if (e.mode == 0)
      {
        const float travel = big ? b.h * 0.72f : b.h * 0.50f;
        out.Add({-1, kPitchSemi, b.x + b.w * 0.5f, b.cy - Semitones(e) / 12.f * travel, 1.f, travel * kSemiRange / 12.f,
                 Side::Right});
      }
      else if (big)
      {
        out.Add({-1, kPitchUp, b.x + b.w * 0.30f, b.cy - 0.62f * b.h - b.h * 0.26f * n[kPitchUp], 1.f, b.h * 0.5f,
                 Side::Right});
        out.Add({-1, kPitchDry, b.x + b.w * 0.50f, b.cy - b.h * 0.26f * n[kPitchDry], 1.f, b.h * 0.5f, Side::Right});
        out.Add({-1, kPitchDown, b.x + b.w * 0.70f, b.cy + 0.62f * b.h - b.h * 0.26f * n[kPitchDown], 1.f, b.h * 0.5f,
                 Side::Right});
      }
      else
        out.Add({-1, kPitchDown, b.x + b.w * 0.5f, b.cy + b.h * 0.44f - b.h * 0.2f * n[kPitchDown], 1.f, b.h * 0.7f,
                 Side::Top});
      break;

    case Comp:
    {
      const CompShape s = MakeCompShape(e);
      const float top = b.cy - b.h * 0.82f;
      const float depth = s.dip * b.h * 0.74f;
      out.Add({-1, kCompInput, b.x + (s.down + 0.03f) * b.w, top + depth, 1.f, -b.h * 0.555f, Side::Bottom});
      if (big)
      {
        out.Add(
          {kCompAttack, -1, b.x + Lerp(s.hit, s.down, 0.45f) * b.w, top + depth * 0.45f, b.w * 0.22f, 1.f, Side::Left});
        out.Add({kCompRelease, -1, b.x + s.up * b.w, top, b.w * 0.34f, 1.f, Side::Top});
      }
      break;
    }

    case Nam1:
    case Nam2:
      if (e.empty)
        break;
      if (big)
      {
        out.Add({-1, kNamBass, b.x + b.w * 0.08f, NamToneY(b, n[kNamBass] * 10.f), 1.f, b.h * 1.44f, Side::Right});
        out.Add({kNamMidHz, kNamMid, b.x + NamMidAt(e) * b.w, NamToneY(b, n[kNamMid] * 10.f), b.w * 0.56f, b.h * 1.44f,
                 Side::Top});
        out.Add({-1, kNamTreble, b.x + b.w * 0.92f, NamToneY(b, n[kNamTreble] * 10.f), 1.f, b.h * 1.44f, Side::Left});
      }
      else
        out.Add(
          {-1, kNamGain, b.x + b.w * 0.5f, b.cy - (0.10f + n[kNamGain] * 0.52f) * b.h, 1.f, b.h * 0.9f, Side::Top});
      break;

    case Chorus:
    {
      const ChorusShape s = MakeChorusShape(e, b);
      if (big)
      {
        const float at = s.LeftCrest();
        out.Add({kChoRate, kChoDepth, b.x + at * b.w, b.cy - (s.spread + s.sway) * Envelope(at), b.w * 0.3f,
                 b.h * 0.46f, Side::Top});
        out.Add({-1, kChoWidth, b.x + b.w * 0.8f, b.cy + s.spread, 1.f, -b.h * 0.34f, Side::Bottom});
      }
      else
        out.Add({-1, kChoDepth, b.x + b.w * 0.5f, b.cy - s.spread - s.sway, 1.f, b.h * 0.46f, Side::Top});
      break;
    }

    case Delay:
    {
      const DelayShape s = MakeDelayShape(e, b);
      const int time = e.sync ? kDlyDivision : kDlyTime;
      if (!big)
      {
        out.Add({time, -1, s.x0 + s.gap, b.cy - b.h * 0.5f, b.w * 0.36f, 1.f, Side::Top});
        break;
      }
      out.Add({time, kDlyMix, s.x0 + s.gap, b.cy - s.first, b.w * 0.36f, b.h * 0.66f, Side::Top});
      const float second = s.x0 + s.gap * 2.f;
      const bool fits = second < b.x + b.w - 8.f;
      out.Add({-1, kDlyFeedback, fits ? second : b.x + b.w * 0.95f, b.cy - s.first * s.decay, 1.f,
               s.first * 0.75f + 14.f, fits ? Side::Right : Side::Left});
      break;
    }

    case Reverb:
    {
      const ReverbShape s = MakeReverbShape(e, b);
      if (!big)
      {
        out.Add({kRevDecay, kRevMix, std::clamp(s.start + s.length * 0.35f, b.x + 6.f, b.x + b.w - 6.f),
                 b.cy - s.top * 0.5f, b.w * 0.8f, b.h * 1.1f, Side::Top});
        break;
      }
      out.Add({kRevPreDelay, kRevMix, s.start, b.cy - s.top, b.w * 0.2f, b.h * 0.72f, Side::Top});
      out.Add({kRevDecay, -1, s.start + s.length, b.cy, b.w * 0.75f, 1.f, Side::Top});
      break;
    }

    case Trem:
    {
      const int rate = e.sync ? kTrmDivision : kTrmRate;
      const float dir = e.sync ? 1.f : -1.f; // to the right is always slower
      if (!big)
      {
        const float slow = e.sync ? n[kTrmDivision] : 1.f - n[kTrmRate];
        out.Add({rate, -1, b.x + b.w * (0.15f + 0.7f * slow), b.cy - b.h * 0.62f, dir * b.w * 0.7f, 1.f, Side::Top});
        break;
      }
      const float period = TremPeriod(e);
      out.Add({rate, -1, b.x + period * b.w, b.cy - b.h * 0.78f, dir * b.w * 0.4f, 1.f, Side::Top});
      // A trough in the right third, so the two dots stay apart at any speed.
      const float trough = (std::floor(0.72f / period) + 0.5f) * period;
      const float at = trough > 0.96f ? trough - period : trough;
      out.Add(
        {-1, kTrmDepth, b.x + at * b.w, b.cy - (1.f - n[kTrmDepth]) * b.h * 0.78f, 1.f, -b.h * 0.78f, Side::Bottom});
      break;
    }

    case Amp:
    case kSectionCount: break;
  }
  // A picture may only have a few pixels for a whole range. One pixel never jumps more
  // than about a percent, even if the dot then trails the pointer.
  const float least = big ? 90.f : 120.f;
  const auto slowed = [&](float per) { return std::fabs(per) >= least ? per : std::copysign(least, per); };
  for (int i = 0; i < out.count; ++i)
  {
    Handle& handle = out.h[static_cast<std::size_t>(i)];
    handle.perX = slowed(handle.perX);
    handle.perY = slowed(handle.perY);
  }
  return out;
}

// New normalized value after moving `delta` pixels along a dot's axis (screen y is down,
// so callers pass -dY for the vertical axis). Fine moves are four times slower.
inline float DragValue(float value, float delta, float perRange, bool fine)
{
  if (perRange == 0.f)
    return value;
  return std::clamp(value + delta * (fine ? 0.25f : 1.f) / perRange, 0.f, 1.f);
}

// --- Value labels -------------------------------------------------------------------

inline constexpr float kRowH = 15.f;

// Fixed widths, not measured ones: a label that resizes while a value changes would
// jitter under the pointer.
inline float RowWidth(const LensParam& p)
{
  if (p.param == kDelayDivision || p.param == kTremoloDivision)
    return 114.f; // has an arrow at each end
  float chars = 0.f;
  for (const char* c = p.label; *c; ++c)
    chars += 1.f;
  const char s0 = p.suffix[0];
  const char s1 = s0 ? p.suffix[1] : '\0';
  float value = 26.f;
  if (s0 == '%' || (s0 == 's' && !s1))
    value = 34.f;
  else if (s0)
    value = 46.f;
  return chars * 6.6f + value + 14.f;
}

inline float HandleLabelWidth(const Handle& h, const ParamTable& table)
{
  float w = 0.f;
  if (h.xi >= 0)
    w = std::max(w, RowWidth(table[h.xi]));
  if (h.yi >= 0)
    w = std::max(w, RowWidth(table[h.yi]));
  return w;
}

inline Box PlaceBeside(const Handle& h, Side side, float w, float height, const Box& bounds)
{
  float l = h.x - w * 0.5f;
  float t = h.y - height * 0.5f;
  switch (side)
  {
    case Side::Top: t = h.y - 13.f - height; break;
    case Side::Bottom: t = h.y + 13.f; break;
    case Side::Right: l = h.x + 14.f; break;
    case Side::Left: l = h.x - 14.f - w; break;
  }
  l = std::clamp(l, bounds.L, std::max(bounds.L, bounds.R - w));
  t = std::clamp(t, bounds.T, std::max(bounds.T, bounds.B - height));
  return {l, t, l + w, t + height};
}

inline constexpr int kLabelSpots = 11;

// Spot 0 is the preferred side, then the four sides, then off one of the four corners,
// then a step further out to the right or left.
inline Box LabelSpot(const Handle& h, int spot, float w, float height, const Box& bounds)
{
  constexpr Side kOrder[4] = {Side::Top, Side::Right, Side::Left, Side::Bottom};
  if (spot == 0)
    return PlaceBeside(h, h.side, w, height, bounds);
  if (spot < 5)
    return PlaceBeside(h, kOrder[spot - 1], w, height, bounds);
  if (spot >= 9)
  {
    Handle away = h;
    away.x += spot == 9 ? 24.f : -24.f;
    return PlaceBeside(away, spot == 9 ? Side::Right : Side::Left, w, height, bounds);
  }
  Handle corner = h;
  corner.x += (spot % 2 ? 0.5f : -0.5f) * w;
  corner.y += spot < 7 ? 4.f : -4.f;
  return PlaceBeside(corner, spot < 7 ? Side::Top : Side::Bottom, w, height, bounds);
}

// Labels take their preferred side unless that covers another label or a dot; then the
// combination with the fewest moves wins. At most three dots carry labels, so trying
// every combination is cheap.
inline std::array<Box, 4> LabelBoxes(const HandleList& handles, const ParamTable& table, const Box& bounds)
{
  constexpr int kMaxLabels = 3;
  const int count = std::min(handles.count, kMaxLabels);
  Box spots[kMaxLabels][kLabelSpots];
  float cost[kMaxLabels][kLabelSpots] = {};
  for (int i = 0; i < count; ++i)
  {
    const Handle& h = handles[i];
    const float w = HandleLabelWidth(h, table);
    const float height = kRowH * static_cast<float>((h.xi >= 0 ? 1 : 0) + (h.yi >= 0 ? 1 : 0)) + 2.f;
    for (int s = 0; s < kLabelSpots; ++s)
    {
      spots[i][s] = LabelSpot(h, s, w, height, bounds);
      cost[i][s] = static_cast<float>(s) * 0.01f;
      for (int j = 0; j < count; ++j)
      {
        const Box dot = Box{handles[j].x, handles[j].y, handles[j].x, handles[j].y};
        if (spots[i][s].Contains(dot.L, dot.T))
          cost[i][s] += 4.f;
        else if (dot.Padded(9.f).Overlaps(spots[i][s]))
          cost[i][s] += 1.f;
      }
    }
  }

  int combos = 1;
  for (int i = 0; i < count; ++i)
    combos *= kLabelSpots;
  std::array<int, kMaxLabels> best{};
  float bestCost = 1.0e9f;
  for (int c = 0; c < combos; ++c)
  {
    std::array<int, kMaxLabels> pick{};
    float total = 0.f;
    for (int i = 0, rest = c; i < count; ++i, rest /= kLabelSpots)
    {
      const auto at = static_cast<std::size_t>(i);
      pick[at] = rest % kLabelSpots;
      total += cost[i][pick[at]];
      for (int j = 0; j < i; ++j)
        if (spots[i][pick[at]].Overlaps(spots[j][pick[static_cast<std::size_t>(j)]]))
          total += 8.f;
    }
    if (total < bestCost)
    {
      bestCost = total;
      best = pick;
    }
  }
  std::array<Box, 4> out{};
  for (int i = 0; i < count; ++i)
    out[static_cast<std::size_t>(i)] = spots[i][best[static_cast<std::size_t>(i)]];
  return out;
}

// A dot may change two settings at once. The second one only joins when the pointer
// clearly goes that way, so a level pull on TIME does not smear into MIX.
struct AxisGate
{
  float dx = 0.f;
  float dy = 0.f;
  bool x = false;
  bool y = false;

  void Move(float byX, float byY, bool hasX, bool hasY)
  {
    constexpr float kFirst = 3.f;
    constexpr float kSecond = 14.f;
    dx += byX;
    dy += byY;
    const auto tryX = [&] { x = x || (hasX && std::fabs(dx) > (y ? kSecond : kFirst)); };
    const auto tryY = [&] { y = y || (hasY && std::fabs(dy) > (x ? kSecond : kFirst)); };
    if (std::fabs(dx) >= std::fabs(dy))
    {
      tryX();
      tryY();
    }
    else
    {
      tryY();
      tryX();
    }
  }
  // A pull along an axis the dot does not have is still a pull, not a click.
  bool Moved() const { return x || y || std::hypot(dx, dy) > 5.f; }
};

// Every setting that does something in the current mode, in table order.
inline std::vector<int> ShownParams(Section section, const EffectState& e)
{
  switch (section)
  {
    case Pitch:
      return e.mode == 0 ? std::vector<int>{kPitchSemi, kPitchMix, kPitchLevel}
                         : std::vector<int>{kPitchDown, kPitchUp, kPitchDry, kPitchLevel};
    case Comp: return {kCompInput, kCompAttack, kCompRelease, kCompOutput};
    case Nam1:
    case Nam2: return {kNamGain, kNamBass, kNamMid, kNamMidHz, kNamTreble, kNamLevel};
    case Chorus: return {kChoRate, kChoDepth, kChoTone, kChoWidth, kChoMix};
    case Delay: return {e.sync ? kDlyDivision : kDlyTime, kDlyFeedback, kDlyMix, kDlyTone, kDlyAge};
    case Reverb:
      if (e.mode == kVoLumReverbModeOktaverb)
        return {kRevMix, kRevDecay, kRevTone, kRevPreDelay, kRevIntensity};
      return {kRevMix, kRevDecay, kRevTone, kRevPreDelay};
    case Trem:
      if (e.mode == kVoLumTremoloModeHarmonic)
        return {e.sync ? kTrmDivision : kTrmRate, kTrmDepth, kTrmShape, kTrmMix, kTrmCrossover};
      return {e.sync ? kTrmDivision : kTrmRate, kTrmDepth, kTrmShape, kTrmMix};
    case Amp:
    case kSectionCount: break;
  }
  return {};
}

// The one value a closed section spells out: what its small dot changes.
inline int HeadlineParam(Section section, const EffectState& e)
{
  switch (section)
  {
    case Pitch: return e.mode == 0 ? kPitchSemi : kPitchDown;
    case Comp: return kCompInput;
    case Nam1:
    case Nam2: return kNamGain;
    case Chorus: return kChoDepth;
    case Delay: return e.sync ? kDlyDivision : kDlyTime;
    case Reverb: return kRevDecay;
    case Trem: return e.sync ? kTrmDivision : kTrmRate;
    case Amp:
    case kSectionCount: break;
  }
  return -1;
}

} // namespace volum::line
