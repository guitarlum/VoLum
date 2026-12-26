#pragma once

// Where everything lies inside a closed section, inside the open one, and in the PRE and
// POST brackets above them. Pure geometry, so a doctest can click it.

#include "VoLumSignalLineHandles.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace volum::line
{

// --- Closed section ------------------------------------------------------------------

inline PicBox ClosedPicture(const Box& section)
{
  return {section.L + 2.f, section.W() - 4.f, kCenterY, 46.f};
}
inline Box ClosedPower(const Box& s)
{
  return {s.MW() - 14.f, 367.f, s.MW() + 14.f, 387.f};
}
// The button with the mode, or the pedal of a NAM slot. It opens the list of choices.
inline Box ClosedMode(const Box& s)
{
  return {s.L + 1.f, 512.f, s.R - 1.f, 540.f};
}
inline constexpr float kSmallDotReach = 10.f;
inline constexpr float kBigDotReach = 15.f;

inline int HitHandle(const HandleList& handles, float x, float y, float reach)
{
  int best = -1;
  float bestD = reach * reach;
  for (int i = 0; i < handles.count; ++i)
  {
    const float dx = x - handles[i].x;
    const float dy = y - handles[i].y;
    if (dx * dx + dy * dy <= bestD)
    {
      bestD = dx * dx + dy * dy;
      best = i;
    }
  }
  return best;
}

// --- Open section --------------------------------------------------------------------

inline Box LensPanel(const Box& section)
{
  return {section.L + 4.f, section.T + 2.f, section.R - 4.f, section.B - 2.f};
}

struct RailList
{
  std::array<int, 3> idx{{-1, -1, -1}};
  int count = 0;
};

// Settings with no shape of their own sit on brass rails right of the picture.
inline RailList RailsFor(Section section, int mode)
{
  const auto make = [](std::initializer_list<int> ids) {
    RailList r;
    for (int id : ids)
      r.idx[static_cast<std::size_t>(r.count++)] = id;
    return r;
  };
  switch (section)
  {
    case Pitch: return mode == 0 ? make({kPitchMix, kPitchLevel}) : make({kPitchLevel});
    case Comp: return make({kCompOutput});
    case Nam1:
    case Nam2: return make({kNamLevel});
    case Chorus: return make({kChoTone, kChoMix});
    case Delay: return make({kDlyTone, kDlyAge});
    case Reverb: return mode == kVoLumReverbModeOktaverb ? make({kRevTone, kRevIntensity}) : make({kRevTone});
    case Trem:
      return mode == kVoLumTremoloModeHarmonic ? make({kTrmShape, kTrmCrossover, kTrmMix}) : make({kTrmShape, kTrmMix});
    case Amp:
    case kSectionCount: break;
  }
  return {};
}

inline constexpr float kRailStep = 48.f;

// The control rect of a rail: the bar with its value and its name below, one right above
// the other. The cap needs some room above the bar.
inline constexpr float kRailHalf = 23.f;
inline constexpr float kRailAbove = 10.f;
inline constexpr float kRailBelow = 34.f;

inline Box RailBox(float centerX, float top, float height, float half = kRailHalf)
{
  return {centerX - half, top - kRailAbove, centerX + half, top + height + kRailBelow};
}

struct EffectLens
{
  Box panel;
  Box power;
  Box title;
  Box modes;
  Box capture; // NAM only
  Box picture;
  PicBox pic;
  float railT = 0.f;
  float railH = 0.f;
  float gainRailX = 0.f; // NAM only, left of the picture
  std::array<float, 3> railX{};
  float railHalf = kRailHalf;
  Box bottomA; // first control on the bottom row
  Box bottomB; // second one
};

inline EffectLens LayoutEffectLens(Section section, int mode, const Box& panel)
{
  EffectLens l;
  l.panel = panel;
  l.power = {panel.L + 10.f, panel.T + 10.f, panel.L + 44.f, panel.T + 31.f};
  l.title = {panel.L + 52.f, panel.T + 8.f, panel.L + 170.f, panel.T + 34.f};
  const std::size_t modeCount = ModeNames(section).size();
  const float modeW = (modeCount > 3 ? 70.f : (modeCount > 2 ? 78.f : 84.f)) * static_cast<float>(modeCount);
  l.modes = {panel.R - 10.f - modeW, panel.T + 10.f, panel.R - 10.f, panel.T + 32.f};
  if (IsNam(section))
    l.capture = {panel.L + 122.f, panel.T + 9.f, panel.R - 12.f, panel.T + 33.f};

  const RailList rails = RailsFor(section, mode);
  const float left = IsNam(section) ? 48.f : 0.f;
  const bool wide = section == Reverb && rails.count > 1; // INTENSITY is a long word
  const float step = wide ? 62.f : kRailStep;
  const float railsW = step * static_cast<float>(rails.count);
  l.picture = {panel.L + 10.f + left, panel.T + 40.f, panel.R - 10.f - railsW, panel.B - 32.f};
  l.pic = {l.picture.L, l.picture.W(), l.picture.MH() + 4.f, l.picture.H() * 0.5f - 10.f};
  l.railT = l.picture.T + 8.f;
  l.railH = l.picture.H() - 38.f;
  l.gainRailX = panel.L + 32.f;
  l.railHalf = wide ? 31.f : kRailHalf;
  for (int i = 0; i < rails.count; ++i)
    l.railX[static_cast<std::size_t>(i)] = l.picture.R + (wide ? 31.f : 30.f) + step * static_cast<float>(i);

  const float y = panel.B - 25.f;
  if (section == Reverb)
    l.bottomA = {panel.L + 12.f, y - 1.f, panel.L + 216.f, y + 19.f};
  else if (section == Pitch)
    l.bottomA = {panel.L + 12.f, y - 1.f, panel.L + 160.f, y + 19.f};
  else
    l.bottomA = {panel.L + 12.f, y, panel.L + 124.f, y + 18.f};
  l.bottomB = {panel.L + 136.f, y, panel.L + 242.f, y + 18.f};
  return l;
}

struct AmpLens
{
  Box panel;
  Box title; // Single Amp only
  Box mainTab;
  Box supportTab;
  Box dual;
  Box polarity;
  Box channels;
  Box cabs;
  float railT = 0.f;
  float railH = 0.f;
  float inputX = 0.f;
  float gateX = 0.f;
  float outputX = 0.f;
  Box tone;
  Box gateSwitch;
  Box eqSwitch;
  float panY = 0.f; // the stereo line both PAN dots ride on
  float panL = 0.f;
  float panR = 0.f;
};

inline AmpLens LayoutAmpLens(const Box& panel, bool dual, bool supportEmpty)
{
  AmpLens l;
  l.panel = panel;
  const float x = panel.L;
  const float y = panel.T;
  l.title = {x + 14.f, y + 8.f, x + 60.f, y + 34.f};
  l.mainTab = {x + 10.f, y + 9.f, x + 54.f, y + 30.f};
  l.supportTab = {x + 57.f, y + 9.f, x + (supportEmpty ? 171.f : 121.f), y + 30.f};
  l.dual = {panel.R - 38.f, y + 9.f, panel.R - 10.f, y + 30.f};
  l.polarity = {panel.R - 70.f, y + 9.f, panel.R - 44.f, y + 30.f};
  l.channels = {dual ? l.supportTab.R + 6.f : x + 62.f, y + 9.f, (dual ? l.polarity.L : l.dual.L) - 6.f, y + 30.f};
  l.cabs = {x + 12.f, y + 37.f, panel.R - 12.f, y + 58.f};
  l.railT = y + 76.f;
  l.railH = dual ? 84.f : 106.f;
  l.inputX = x + 34.f;
  l.gateX = x + 92.f; // "-80.0 dB" beside "-20.0 dB"
  l.outputX = panel.R - 34.f;
  l.tone = {x + 126.f, l.railT - 12.f, panel.R - 68.f, l.railT + l.railH + 10.f};
  const float sw = l.railT + l.railH + (dual ? 17.f : 18.f);
  l.gateSwitch = {x + 126.f, sw, x + 234.f, sw + 18.f};
  l.eqSwitch = {x + 246.f, sw, x + 304.f, sw + 18.f};
  l.panY = panel.B - 17.f;
  l.panL = x + 34.f;
  l.panR = panel.R - 34.f;
  return l;
}

inline constexpr float kToneAt[3] = {0.13f, 0.5f, 0.87f};

inline PicBox TonePicture(const AmpLens& l)
{
  return {l.tone.L, l.tone.W(), l.railT + l.railH * 0.5f, l.railH * 0.5f};
}

// The free strips beside the curve belong to its labels, so all three fit in one row.
inline Box ToneLabelBounds(const AmpLens& l)
{
  return {l.tone.L - 10.f, l.tone.T, l.tone.R + 19.f, l.tone.B};
}

inline float ToneY(const AmpLens& l, float knob)
{
  return l.railT + l.railH - knob / 10.f * l.railH;
}

inline HandleList AmpHandles(const AmpLens& l, float bass, float mid, float treble)
{
  HandleList out;
  const float v[3] = {bass, mid, treble};
  const int idx[3] = {kAmpBass, kAmpMid, kAmpTreble};
  for (int i = 0; i < 3; ++i)
    out.Add({-1, idx[i], l.tone.L + l.tone.W() * kToneAt[i], ToneY(l, v[i] * 10.f), 1.f, l.railH, Side::Top});
  return out;
}

// Both lanes ride one stereo line. MAIN hangs above it and SUPPORT below, so two lanes
// panned to the same spot can still both be grabbed.
inline Box PanBox(const AmpLens& l, float pan01, bool support)
{
  const float x = Lerp(l.panL, l.panR, std::clamp(pan01, 0.f, 1.f));
  return support ? Box{x - 12.f, l.panY, x + 12.f, l.panY + 16.f} : Box{x - 12.f, l.panY - 16.f, x + 12.f, l.panY};
}

inline constexpr float kPanValueReach = 3.f + 32.f; // a gap past the selection frame, then "R100"

// All a pan marker may draw on: itself and its value on either side.
inline Box PanReach(const AmpLens& l, const Box& chip)
{
  return {std::max(l.panel.L + 2.f, chip.L - kPanValueReach), chip.T,
          std::min(l.panel.R - 2.f, chip.R + kPanValueReach), chip.B};
}

// The value stands right of the marker, or left of it where the panel ends.
inline Box PanValueBox(const Box& chip, const Box& reach)
{
  if (chip.R + kPanValueReach <= reach.R + 0.01f)
    return {chip.R + 3.f, chip.T, chip.R + kPanValueReach, chip.B};
  return {chip.L - kPanValueReach, chip.T, chip.L - 3.f, chip.B};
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

inline Bracket BracketFor(const std::array<Box, kSectionCount>& boxes, bool post, bool canStore)
{
  Bracket b;
  const Box& first = boxes[static_cast<std::size_t>(post ? Chorus : Pitch)];
  const Box& last = boxes[static_cast<std::size_t>(post ? Trem : Nam2)];
  b.span = {first.L + 2.f, 330.f, last.R - 2.f, 342.f};
  const float w = canStore ? 74.f : 54.f;
  b.labelL = b.span.MW() - w * 0.5f;
  b.labelR = b.labelL + 30.f;
  b.lock = {b.labelR + 2.f, 325.f, b.labelR + 24.f, 343.f};
  b.store = canStore ? Box{b.lock.R, 325.f, b.lock.R + 20.f, 343.f} : Box{};
  return b;
}

} // namespace volum::line
