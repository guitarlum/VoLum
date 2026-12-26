#pragma once

// What each effect does to the signal, drawn as one bend in the line. A bypassed effect
// lets the line pass straight; its shape stays behind as a ghost, so it can be set up
// before it is switched on. The shapes come from VoLumSignalShapes.h.

#include "VoLumBuildGlyphs.h"
#include "VoLumColorHelpers.h"
#include "VoLumSignalLineLayout.h"

#include <algorithm>
#include <cmath>

namespace volum::line
{

namespace ink
{
const IColor kTeal(255, 120, 210, 220);
const IColor kBlue(255, 150, 205, 245);
const IColor kDim(255, 80, 150, 170);
const IColor kBrass(255, 200, 162, 78);
const IColor kNight(255, 14, 14, 20);
} // namespace ink

inline IRECT ToRect(const Box& b)
{
  return b.As<IRECT>();
}

inline IColor MixInk(const IColor& a, const IColor& b, float k)
{
  const auto mix = [k](int from, int to) {
    return static_cast<int>(std::lround(Lerp(static_cast<float>(from), static_cast<float>(to), k)));
  };
  return IColor(mix(a.A, b.A), mix(a.R, b.R), mix(a.G, b.G), mix(a.B, b.B));
}

// TONE as light: low settings glow warm and dark, high ones cold and bright.
inline IColor ToneInk(float tone)
{
  return MixInk(IColor(255, 170, 130, 90), IColor(255, 160, 235, 245), std::clamp(tone, 0.f, 1.f));
}

class PicturePen
{
public:
  PicturePen(IGraphics& g, const PicBox& box, bool on)
  : mG(g)
  , mBox(box)
  , mOn(on)
  {
  }

  // Bypassed effects keep their shape but lose their colour.
  IColor Ink(const IColor& c, float alpha = 1.f) const
  {
    return mOn ? c.WithOpacity(std::clamp(alpha, 0.f, 1.f))
               : ink::kDim.WithOpacity(0.34f * std::clamp(alpha, 0.f, 1.f));
  }

  // `fn` maps 0..1 to pixels above `cy`.
  template <typename Fn>
  void Plot(float x, float w, float cy, const Fn& fn, const IColor& c, float thickness, int points)
  {
    for (int i = 0; i <= points; ++i)
    {
      const float u = static_cast<float>(i) / static_cast<float>(points);
      const float py = cy - fn(u);
      if (i == 0)
        mG.PathMoveTo(x + u * w, py);
      else
        mG.PathLineTo(x + u * w, py);
    }
    mG.PathStroke(c, thickness, glyph::RoundStroke());
  }

  template <typename Fn>
  void Plot(const Fn& fn, const IColor& c, float thickness, int points)
  {
    Plot(mBox.x, mBox.w, mBox.cy, fn, c, thickness, points);
  }

  // The voice a picture is about: a soft halo under a crisp line.
  template <typename Fn>
  void Glow(const Fn& fn, const IColor& c, float thickness, int points)
  {
    if (mOn)
      Plot(fn, c.WithOpacity(0.16f), thickness + 4.5f, points / 2);
    Plot(fn, Ink(c), thickness, points);
  }

  IGraphics& mG;
  const PicBox& mBox;
  const bool mOn;
};

inline constexpr float kTau = 6.2831853f;

inline void DrawPitchPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  constexpr float kCycles = 4.f;
  const float level = LevelScale(e.n[kPitchLevel]);
  if (e.mode == 0)
  {
    const float mix = e.n[kPitchMix];
    const float ratio = std::pow(2.f, Semitones(e) / 12.f);
    p.Plot(
      [&](float u) { return std::sin(u * kCycles * kTau) * b.h * 0.42f * level * Envelope(u) * (1.05f - mix * 0.6f); },
      p.Ink(ink::kDim, 0.9f), 1.2f, 90);
    p.Glow(
      [&](float u) {
        return std::sin(u * kCycles * ratio * kTau) * b.h * 0.86f * level * Envelope(u) * (0.2f + 0.8f * mix);
      },
      VoLumColors::GOLD, 1.8f, 120);
    return;
  }

  // One octave down, the note itself and one octave up, each as tall as it is loud.
  const struct
  {
    int idx;
    float ratio;
    float height;
    IColor color;
  } kVoices[] = {{kPitchDown, 0.5f, 0.95f, ink::kBlue},
                 {kPitchUp, 2.f, 0.5f, ink::kTeal},
                 {kPitchDry, 1.f, 0.72f, VoLumColors::GOLD}};
  for (const auto& voice : kVoices)
  {
    const float v = e.n[static_cast<std::size_t>(voice.idx)];
    const auto wave = [&](float u) {
      return std::sin(u * kCycles * voice.ratio * kTau) * b.h * voice.height * level * v * Envelope(u);
    };
    p.Plot(wave, p.Ink(voice.color, 0.3f + 0.7f * v), 1.f + 0.8f * v, 110);
  }
}

inline void DrawCompPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const CompShape s = MakeCompShape(e);
  const float level = LevelScale(e.n[kCompOutput]);
  const auto env = [&](float u) { return u < s.hit ? 0.12f : std::exp(-(u - s.hit) * 1.9f); };
  const auto note = [&](float u) { return std::sin(u * 9.f * kTau) * env(u) * b.h * 0.92f * Envelope(u); };
  p.Plot(note, p.Ink(ink::kDim, 0.55f), 1.f, 130);
  p.Glow([&](float u) { return note(u) * s.Gain(u) * level; }, ink::kTeal, 1.4f, 130);
  p.Plot(
    b.x + 5.f, b.w - 10.f, b.cy - b.h * 0.92f, [&](float u) { return -(1.f - s.Gain(u)) * b.h * 0.8f; },
    p.Ink(VoLumColors::GOLD), 1.5f, 70);
}

inline void DrawNamPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const float drive = 1.f + e.n[kNamGain] * 9.f;
  const float level = LevelScale(e.n[kNamLevel]);
  p.Glow(
    [&](float u) {
      return std::clamp(std::sin(u * 4.f * kTau) * drive * 0.4f, -0.8f, 0.8f) * b.h * level * Envelope(u);
    },
    e.missing ? VoLumColors::DANGER : VoLumColors::AMBER, 1.7f, 130);
  // Bass, mid and treble as one bend across the wave.
  const float midAt = NamMidAt(e);
  p.Plot(
    [&](float u) {
      const float knobs = ToneCurve(u, e.n[kNamBass] * 10.f, e.n[kNamMid] * 10.f, e.n[kNamTreble] * 10.f, midAt);
      return knobs / 5.f * b.h * 0.95f * Envelope(u);
    },
    p.Ink(VoLumColors::TEXT_BRIGHT, 0.75f), 1.2f, 70);
}

inline void DrawChorusPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const ChorusShape s = MakeChorusShape(e, b);
  constexpr float kCarrier = 6.f;
  p.Plot([&](float u) { return std::sin(u * kCarrier * kTau) * b.h * 0.14f * Envelope(u); },
         p.Ink(VoLumColors::GOLD, 0.95f), 1.4f, 90);
  const float wet = 0.25f + 0.75f * e.n[kChoMix];
  const IColor bright = ToneInk(e.n[kChoTone]);
  for (const float side : {-1.f, 1.f})
    for (int copy = 0; copy < 2; ++copy)
      p.Plot(
        [&](float u) {
          const float shimmer = std::sin(u * kCarrier * kTau + static_cast<float>(copy) * 1.2f + side) * b.h * 0.07f;
          return side * (s.spread + s.sway * s.Sweep(u) + shimmer) * Envelope(u);
        },
        p.Ink(MixInk(side > 0.f ? ink::kTeal : ink::kBlue, bright, 0.5f), wet * (copy ? 0.4f : 1.f)), copy ? 1.f : 1.6f,
        90);
}

inline void DrawDelayPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const DelayShape s = MakeDelayShape(e, b);
  const bool reverse = e.mode == kVoLumDelayModeReverse;
  const bool pingPong = e.pingPong && !reverse;
  const float age = e.n[kDlyAge];
  const float grit = e.mode == kVoLumDelayModeDigital && age > 0.01f ? Lerp(16.f, 1.6f, std::sqrt(age)) : 0.f;
  const auto burst = [&](float x, float cy, float height, const IColor& c, bool echo) {
    p.Plot(
      x, 13.f, cy,
      [&](float u) {
        const float swell = reverse && echo ? std::pow(u, 1.f - 0.6f * age) : 1.f - u;
        const float y = std::sin(u * 3.f * kTau) * swell;
        return (echo && grit > 0.f ? std::round(y * grit) / grit : y) * height;
      },
      c, 1.5f, 40);
  };
  if (p.mOn)
    DrawSoftGlowCircle(p.mG, s.x0 + 4.f, b.cy, 15.f, VoLumColors::GOLD.WithOpacity(0.3f));
  burst(s.x0, b.cy, b.h * 0.9f, p.Ink(VoLumColors::GOLD), false);
  const IColor bright = ToneInk(e.n[kDlyTone]);
  float height = s.first;
  for (int i = 1; i < 16; ++i)
  {
    // WEAR: tape that does not run even.
    const float wobble = e.mode == kVoLumDelayModeAnalog ? std::sin(static_cast<float>(i) * 2.4f) * 3.f * age : 0.f;
    const float x = s.x0 + s.gap * static_cast<float>(i) + wobble;
    if (x > b.x + b.w - 6.f || height < 1.2f)
      break;
    // PING-PONG: left echoes ride above the line, right ones below.
    const bool left = i % 2 == 1;
    const float side = pingPong ? (left ? -0.3f : 0.3f) * b.h : 0.f;
    burst(x, b.cy + side, height * (pingPong ? 0.7f : 1.f),
          p.Ink(MixInk(pingPong && left ? ink::kBlue : ink::kTeal, bright, 0.6f), 0.4f + 0.6f * height / s.first),
          true);
    height *= s.decay;
  }
}

inline void DrawReverbPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const ReverbShape s = MakeReverbShape(e, b);
  const bool shimmer = e.mode == kVoLumReverbModeOktaverb;
  const float gold = shimmer ? 0.15f + 0.6f * e.n[kRevIntensity] : 0.f;
  const auto tail = [&](float u) { return std::pow(std::max(0.f, 1.f - u), 1.7f) * s.top; };
  const auto next = [](unsigned& seed) {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 16777216.f;
  };
  // Fixed seed: the same cloud every frame, stretched by the settings. One path for each
  // colour, because a fill of its own per grain costs far more than the grain.
  const struct
  {
    int part;
    IColor color;
    float alpha;
  } kParts[] = {{0, ink::kDim, 0.8f}, {1, ToneInk(e.n[kRevTone]), 0.85f}, {2, VoLumColors::GOLD, 1.f}};
  for (const auto& part : kParts)
  {
    unsigned seed = 91u;
    bool any = false;
    for (int i = 0; i < 110; ++i)
    {
      const float u = std::pow(next(seed), 0.8f);
      const float y = (next(seed) * 2.f - 1.f) * tail(u);
      const float size = next(seed);
      const float tint = next(seed);
      const int mine = tint < gold ? 2 : (size > 0.45f ? 1 : 0);
      if (mine != part.part)
        continue;
      p.mG.PathCircle(s.start + u * s.length, b.cy + y, 0.6f + size * 0.8f);
      any = true;
    }
    if (any)
      p.mG.PathFill(p.Ink(part.color, part.alpha));
  }
  p.Plot(
    s.x0 - 1.f, 11.f, b.cy, [&](float u) { return std::sin(u * 3.f * kTau) * b.h * 0.9f * (1.f - u); },
    p.Ink(VoLumColors::GOLD), 1.6f, 40);
}

inline void DrawTremPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  p.Plot([&](float u) { return std::sin(u * 17.f * kTau) * TremGain(e, u) * b.h * 0.8f * Envelope(u); },
         p.Ink(ink::kTeal, 0.85f), 1.1f, 220);
  if (e.mode == kVoLumTremoloModeHarmonic)
  {
    // The high band swells while the low band dips; X-OVER moves the border between them.
    const float half = TremPeriod(e) * 0.5f;
    const float share = 0.5f + 0.4f * (1.f - e.n[kTrmCrossover]);
    p.Plot([&](float u) { return -TremGain(e, u + half) * share * b.h * Envelope(u); }, p.Ink(ink::kBlue), 1.3f, 110);
  }
  p.Glow([&](float u) { return TremGain(e, u) * b.h * 0.86f * Envelope(u); }, VoLumColors::GOLD, 1.5f, 110);
}

// One pedal's stretch of the signal line.
inline void DrawEffectPicture(IGraphics& g, Section section, const EffectState& e, const PicBox& box)
{
  const bool lit = e.on && !e.empty;
  const bool waves = section == Delay || section == Reverb; // these two stand on the line
  if (!lit || waves)
    g.DrawLine(
      ink::kTeal.WithOpacity(lit ? 0.55f : 0.8f), box.x, box.cy, box.x + box.w, box.cy, nullptr, lit ? 1.2f : 1.5f);
  if (e.empty)
    return;
  PicturePen pen(g, box, lit);
  switch (section)
  {
    case Pitch: DrawPitchPicture(pen, e); break;
    case Comp: DrawCompPicture(pen, e); break;
    case Nam1:
    case Nam2: DrawNamPicture(pen, e); break;
    case Chorus: DrawChorusPicture(pen, e); break;
    case Delay: DrawDelayPicture(pen, e); break;
    case Reverb: DrawReverbPicture(pen, e); break;
    case Trem: DrawTremPicture(pen, e); break;
    case Amp:
    case kSectionCount: break;
  }
}

// A setting's star: four points, so it reads as one of the map's stars and not as a knob.
inline void DrawSettingStar(IGraphics& g, float x, float y, const IColor& color, bool lit, bool hot)
{
  const float outer = hot ? 5.6f : 4.6f;
  const float inner = outer * 0.36f;
  if (lit || hot)
  {
    // Its light runs along the thread, not into the rows above and below.
    g.PathTransformSave();
    g.PathTransformTranslate(x, y);
    g.PathTransformScale(outer * 2.4f / kStarReach, 1.f);
    DrawSoftGlowCircle(g, 0.f, 0.f, kStarReach, color.WithOpacity(hot ? 0.75f : 0.5f));
    g.PathTransformRestore();
  }
  g.PathClear();
  for (int i = 0; i < 8; ++i)
  {
    const float a = static_cast<float>(i) * kTau / 8.f;
    const float r = i % 2 == 0 ? outer : inner;
    const float px = x + std::cos(a) * r;
    const float py = y + std::sin(a) * r;
    if (i == 0)
      g.PathMoveTo(px, py);
    else
      g.PathLineTo(px, py);
  }
  g.PathClose();
  g.PathFill(hot ? VoLumColors::TEXT_BRIGHT : (lit ? color : MixInk(ink::kNight, color, 0.6f)));
}

// VoLum's slide switch at any size.
inline void DrawPowerPill(IGraphics& g, const IRECT& r, bool on, bool hot)
{
  const float round = r.H() * 0.5f;
  g.FillRoundRect(on ? VoLumColors::GOLD.WithOpacity(hot ? 1.f : 0.86f) : IColor(255, 35, 35, 44), r, round);
  g.DrawRoundRect(on ? VoLumColors::GOLD : VoLumColors::CREAM_DIM.WithOpacity(hot ? 0.95f : 0.5f), r, round);
  g.FillCircle(
    on ? IColor(255, 27, 23, 16) : VoLumColors::TEXT_DIM, on ? r.R - round : r.L + round, r.MH(), round - 2.2f);
}

} // namespace volum::line
