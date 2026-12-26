#pragma once

// What each effect does to the signal, drawn as one bend in the line. The same function
// draws the small picture in a closed section and the big one in the open section, from
// the same shapes that place the dots (VoLumSignalLineLayout.h), so a dot always sits on
// the thing it changes.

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
const IColor kPlate(240, 14, 14, 20); // behind a value label
} // namespace ink

inline IRECT ToRect(const Box& b)
{
  return b.As<IRECT>();
}

class PicturePen
{
public:
  PicturePen(IGraphics& g, const PicBox& box, bool big, bool on, float fade)
  : mG(g)
  , mBox(box)
  , mBig(big)
  , mOn(on)
  , mFade(fade)
  {
    mStroke.mCapOption = ELineCap::Round;
    mStroke.mJoinOption = ELineJoin::Round;
  }

  IColor Ink(const IColor& c, float alpha = 1.f) const { return c.WithOpacity(std::clamp(alpha * mFade, 0.f, 1.f)); }
  // Bypassed effects keep their shape but lose their colour.
  IColor Lit(const IColor& c, float alpha = 1.f) const { return mOn ? Ink(c, alpha) : Ink(ink::kDim, alpha); }

  // `fn` maps 0..1 to pixels above the line.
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
    mG.PathStroke(c, thickness, mStroke);
  }

  template <typename Fn>
  void Plot(const Fn& fn, const IColor& c, float thickness, int points)
  {
    Plot(mBox.x, mBox.w, mBox.cy, fn, c, thickness, points);
  }

  void Line(float x0, float y0, float x1, float y1, const IColor& c, float thickness = 1.f)
  {
    mG.DrawLine(c, x0, y0, x1, y1, nullptr, thickness);
  }

  void Baseline() { Line(mBox.x, mBox.cy, mBox.x + mBox.w, mBox.cy, Ink(ink::kDim, 0.6f), 1.4f); }

  IGraphics& mG;
  const PicBox& mBox;
  const bool mBig;
  const bool mOn;
  const float mFade;
  IStrokeOptions mStroke;
};

inline constexpr float kTau = 6.2831853f;

inline void DrawPitchPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const float cycles = p.mBig ? 7.f : 3.5f;
  const int points = p.mBig ? 260 : 60;
  if (e.mode == 0)
  {
    const float semi = Semitones(e);
    const float mix = e.n[kPitchMix];
    const float ratio = std::pow(2.f, semi / 12.f);
    p.Plot([&](float u) { return std::sin(u * cycles * kTau) * b.h * 0.3f * Envelope(u) * (1.05f - mix * 0.6f); },
           p.Ink(ink::kDim, 0.8f), 1.3f, points);
    p.Plot(
      [&](float u) { return std::sin(u * cycles * ratio * kTau) * b.h * 0.46f * Envelope(u) * (0.25f + 0.75f * mix); },
      p.Lit(VoLumColors::GOLD), 2.2f, points);
    if (!p.mBig)
      return;
    const float x = b.x + b.w * 0.5f;
    const float step = b.h * 0.72f / 12.f;
    p.Line(x, b.cy - 7.f * step, x, b.cy + 12.f * step, p.Ink(ink::kBrass, 0.5f));
    for (int i = -12; i <= 7; ++i)
    {
      const float half = i % 12 == 0 || i == 7 ? 7.f : 3.f;
      const float y = b.cy - static_cast<float>(i) * step;
      p.Line(x - half, y, x + half, y, p.Ink(ink::kBrass, 0.5f));
    }
    return;
  }

  const struct
  {
    int idx;
    float offset;
    float ratio;
    IColor color;
  } kVoices[] = {{kPitchUp, -0.62f, 2.f, ink::kTeal},
                 {kPitchDry, 0.f, 1.f, VoLumColors::GOLD},
                 {kPitchDown, 0.62f, 0.5f, ink::kBlue}};
  for (const auto& voice : kVoices)
  {
    const float v = e.n[static_cast<std::size_t>(voice.idx)];
    const float y = b.cy + voice.offset * b.h * (p.mBig ? 1.f : 0.7f);
    p.Plot(
      b.x, b.w, y,
      [&](float u) {
        return std::sin(u * cycles * voice.ratio * kTau) * b.h * (p.mBig ? 0.26f : 0.2f) * v * Envelope(u);
      },
      p.mOn ? p.Ink(voice.color, 0.35f + 0.65f * v) : p.Ink(ink::kDim, 0.7f), 1.3f + v, points);
  }
}

inline void DrawCompPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const CompShape s = MakeCompShape(e);
  const float cycles = p.mBig ? 26.f : 6.f;
  const int points = p.mBig ? 380 : 70;
  const auto env = [&](float u) { return u < s.hit ? 0.12f : 0.95f * std::exp(-(u - s.hit) * 1.9f); };
  const auto note = [&](float u) { return std::sin(u * cycles * kTau) * env(u) * b.h * 0.8f * Envelope(u); };
  p.Plot(note, p.Ink(ink::kDim, p.mBig ? 0.55f : 0.5f), 1.1f, points);
  const float makeup = 1.f + e.n[kCompInput] * 0.25f;
  p.Plot([&](float u) { return note(u) * s.Gain(u) * makeup; }, p.Lit(ink::kTeal), p.mBig ? 1.7f : 1.5f, points);
  const float top = b.cy - b.h * 0.82f;
  p.Plot(
    b.x, b.w, top, [&](float u) { return -(1.f - s.Gain(u)) * b.h * 0.74f; }, p.Lit(VoLumColors::GOLD),
    p.mBig ? 2.2f : 1.4f, p.mBig ? 200 : 60);
}

// Bass, mid and treble as one bend; `yFor` maps a knob value 0..10 to a pixel row.
template <typename YFor>
inline void DrawToneCurve(PicturePen& p, const YFor& yFor, float bass, float mid, float treble, float midAt)
{
  const PicBox& b = p.mBox;
  const float zero = yFor(5.f);
  const auto y = [&](float u) { return yFor(5.f + ToneCurve(u, bass, mid, treble, midAt)); };
  constexpr int kPoints = 90;
  p.Line(b.x, zero, b.x + b.w, zero, p.Ink(VoLumColors::CREAM_DIM, 0.22f));
  p.mG.PathMoveTo(b.x, zero);
  for (int i = 0; i <= kPoints; ++i)
  {
    const float u = static_cast<float>(i) / static_cast<float>(kPoints);
    p.mG.PathLineTo(b.x + u * b.w, y(u));
  }
  p.mG.PathLineTo(b.x + b.w, zero);
  p.mG.PathClose();
  p.mG.PathFill(p.Ink(VoLumColors::GOLD, p.mOn ? 0.10f : 0.04f));
  p.Plot(
    b.x, b.w, 0.f, [&](float u) { return -y(u); }, p.mOn ? p.Ink(VoLumColors::GOLD) : p.Ink(ink::kBrass, 0.6f), 2.2f,
    kPoints);
}

inline void DrawNamPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  if (e.empty)
  {
    p.Line(b.x, b.cy, b.x + b.w, b.cy, p.Ink(ink::kDim, 0.7f), 1.5f);
    return;
  }
  const float drive = 1.f + e.n[kNamGain] * 9.f;
  const float cycles = p.mBig ? 9.f : 3.f;
  const IColor c = e.missing ? VoLumColors::DANGER : (p.mOn ? VoLumColors::AMBER : ink::kDim);
  if (p.mBig)
  {
    p.Line(b.x, b.cy - b.h * 0.62f, b.x + b.w, b.cy - b.h * 0.62f, p.Ink(c, 0.22f));
    p.Line(b.x, b.cy + b.h * 0.62f, b.x + b.w, b.cy + b.h * 0.62f, p.Ink(c, 0.22f));
  }
  p.Plot(
    [&](float u) { return std::clamp(std::sin(u * cycles * kTau) * drive * 0.42f, -0.62f, 0.62f) * b.h * Envelope(u); },
    p.Ink(c, p.mBig ? 0.5f : 0.95f), p.mBig ? 1.5f : 2.f, p.mBig ? 420 : 100);
  if (p.mBig)
    DrawToneCurve(
      p, [&](float knob) { return NamToneY(b, knob); }, e.n[kNamBass] * 10.f, e.n[kNamMid] * 10.f,
      e.n[kNamTreble] * 10.f, NamMidAt(e));
}

inline void DrawChorusPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const ChorusShape s = MakeChorusShape(e, b);
  const float carrier = p.mBig ? 12.f : 4.f;
  const int points = p.mBig ? 300 : 70;
  p.Plot([&](float u) { return std::sin(u * carrier * kTau) * b.h * 0.14f * Envelope(u); },
         p.mOn ? p.Ink(VoLumColors::GOLD, 0.9f) : p.Ink(ink::kBrass, 0.5f), 1.6f, points);
  const float wet = 0.3f + 0.7f * e.n[kChoMix];
  for (const float side : {-1.f, 1.f})
    for (int copy = 0; copy < 2; ++copy)
      p.Plot(
        [&](float u) {
          const float shimmer = std::sin(u * carrier * kTau + static_cast<float>(copy) * 1.2f + side) * b.h * 0.07f;
          return side * (s.spread + s.sway * s.Sweep(u) + shimmer) * Envelope(u);
        },
        p.mOn ? p.Ink(side > 0.f ? ink::kTeal : ink::kBlue, wet * (copy ? 0.45f : 1.f)) : p.Ink(ink::kDim, 0.6f),
        copy ? 1.f : 1.9f, points);
}

inline void DrawDelayPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const DelayShape s = MakeDelayShape(e, b);
  const bool reverse = e.mode == kVoLumDelayModeReverse;
  const float width = p.mBig ? 42.f : 11.f;
  p.Baseline();
  const auto burst = [&](float x, float height, const IColor& c, bool echo) {
    p.Plot(
      x, width, b.cy, [&](float u) { return std::sin(u * 5.f * kTau) * height * (reverse && echo ? u : 1.f - u); }, c,
      p.mBig ? 2.2f : 1.5f, 50);
  };
  if (p.mOn)
    DrawSoftGlowCircle(p.mG, s.x0 + 8.f, b.cy, p.mBig ? 40.f : 16.f, p.Ink(VoLumColors::GOLD, 0.3f));
  burst(s.x0, b.h * 0.82f, p.Lit(VoLumColors::GOLD), false);
  float height = s.first;
  const bool pingPong = e.pingPong && !reverse;
  for (int i = 1; i < 16; ++i)
  {
    const float x = s.x0 + s.gap * static_cast<float>(i);
    if (x > b.x + b.w - 4.f || height < 1.2f)
      break;
    const bool left = i % 2 == 1;
    burst(x, height,
          p.mOn ? p.Ink(pingPong && left ? ink::kBlue : ink::kTeal, 0.45f + 0.55f * height / s.first)
                : p.Ink(ink::kDim, 0.9f),
          true);
    if (pingPong && p.mBig && x + 16.f < b.x + b.w)
      p.mG.DrawText(VoLumType::Caption(10.f, p.Ink(ink::kTeal, 0.85f)), left ? "L" : "R",
                    IRECT(x, b.cy + height + 5.f, x + 16.f, b.cy + height + 17.f));
    height *= s.decay;
  }
}

inline void DrawReverbPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const ReverbShape s = MakeReverbShape(e, b);
  const auto tail = [&](float u) { return std::pow(std::max(0.f, 1.f - u), 1.7f) * s.top; };
  p.Baseline();
  // Fixed seed: the same cloud every frame, stretched by the settings.
  unsigned seed = 91u;
  const auto next = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 16777216.f;
  };
  const int grains = p.mBig ? 460 : 70;
  const bool shimmer = e.mode == kVoLumReverbModeOktaverb;
  for (int i = 0; i < grains; ++i)
  {
    const float u = std::pow(next(), 0.8f);
    const float y = (next() * 2.f - 1.f) * tail(u);
    const float size = next();
    const float tint = next();
    const float r = (p.mBig ? 1.f : 0.8f) + size * (p.mBig ? 1.6f : 1.f);
    const IColor c = shimmer && tint > 0.72f ? VoLumColors::GOLD : (tint > 0.5f ? ink::kTeal : ink::kDim);
    p.mG.FillCircle(
      p.mOn ? p.Ink(c, 0.25f + 0.6f * (1.f - u)) : p.Ink(ink::kDim, 0.6f), s.start + u * s.length, b.cy + y, r);
  }
  p.Plot(
    s.x0 - 2.f, p.mBig ? 22.f : 9.f, b.cy, [&](float u) { return std::sin(u * 4.f * kTau) * b.h * 0.85f * (1.f - u); },
    p.Lit(VoLumColors::GOLD), p.mBig ? 2.2f : 1.5f, 40);
  if (p.mBig)
    for (const float side : {-1.f, 1.f})
      p.Plot(s.start, s.length, b.cy, [&](float u) { return side * tail(u); }, p.Ink(ink::kTeal, 0.7f), 1.3f, 70);
}

inline void DrawTremPicture(PicturePen& p, const EffectState& e)
{
  const PicBox& b = p.mBox;
  const float carrier = p.mBig ? 46.f : 9.f;
  p.Plot([&](float u) { return std::sin(u * carrier * kTau) * TremGain(e, u) * b.h * 0.74f * Envelope(u); },
         p.Lit(ink::kTeal), p.mBig ? 1.3f : 1.2f, p.mBig ? 620 : 120);
  if (e.mode == kVoLumTremoloModeHarmonic && p.mBig)
  {
    // The high band swells while the low band dips.
    const float half = TremPeriod(e) * 0.5f;
    p.Plot([&](float u) { return -(0.02f + TremGain(e, u + half) * 0.74f) * b.h * Envelope(u); },
           p.Ink(ink::kBlue, 0.8f), 1.5f, 200);
  }
  for (const float side : {1.f, -1.f})
  {
    if (side < 0.f && !p.mBig)
      break;
    p.Plot([&](float u) { return side * TremGain(e, u) * b.h * 0.78f * Envelope(u); },
           p.mOn ? p.Ink(VoLumColors::GOLD, side > 0.f ? 1.f : 0.35f) : p.Ink(ink::kDim, 0.9f), p.mBig ? 2.2f : 1.4f,
           200);
  }
}

inline void DrawEffectPicture(IGraphics& g, Section section, const EffectState& e, const PicBox& box, bool big)
{
  const float fade = e.on || e.empty ? 1.f : (big ? 0.6f : 0.45f);
  PicturePen pen(g, box, big, e.on, fade);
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

// The gold dot. Big ones ring up when hovered or selected for the keyboard.
inline void DrawSignalDot(IGraphics& g, float x, float y, bool big, bool hot, bool selected, bool lit)
{
  const IColor gold = lit ? VoLumColors::GOLD : VoLumColors::GOLD_DIM.WithOpacity(0.7f);
  if (hot || selected)
    DrawSoftGlowCircle(g, x, y, big ? 22.f : 13.f, VoLumColors::GOLD.WithOpacity(0.5f));
  g.FillCircle(IColor(255, 23, 18, 10), x, y, big ? 6.5f : 3.8f);
  g.FillCircle(hot ? VoLumColors::TEXT_BRIGHT : gold, x, y, big ? 5.f : 2.8f);
  g.DrawCircle(gold.WithOpacity(hot || selected ? 1.f : 0.6f), x, y, big ? 8.5f : 5.2f, nullptr, 1.2f);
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
