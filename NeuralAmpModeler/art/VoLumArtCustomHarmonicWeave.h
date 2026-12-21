#pragma once

// Custom amp face: Harmonic Weave.
// Five-fold multi-harmonic Fourier epicycle and engine-turned guilloche rosette
// locked to five outer watch-dial jewel ticks. Signal level shimmers the
// overtone weave; each pick blooms radially across the nested ribbons from the
// jewel eye. Returns to its exact rest still on silence.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomHarmonic.h"
#include "VoLumArtHarmonicMath.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace volumart::art
{
namespace weave_detail
{
using namespace harmonicdraw;

inline void DrawEpicycle(IGraphics& g, float cx, float cy, float r1, float r2, float k2, float r3, float k3,
                         float phase, const IColor& col, const IColor& halo, float lw, float haloW, float haloA,
                         float al, int steps)
{
  g.PathClear();
  for (int s = 0; s <= steps; ++s)
  {
    const float phi = (static_cast<float>(s) / static_cast<float>(steps)) * harmonic::kTau;
    const float ux = r1 * std::cos(phi) + r2 * std::cos(k2 * phi + phase) + r3 * std::cos(k3 * phi - phase);
    const float uy = r1 * std::sin(phi) + r2 * std::sin(k2 * phi + phase) + r3 * std::sin(k3 * phi - phase);
    const float px = cx + uy;
    const float py = cy - ux;
    if (s == 0)
      g.PathMoveTo(px, py);
    else
      g.PathLineTo(px, py);
  }
  g.PathClose();
  StrokeGlowCurrentPath(g, halo, col, lw, haloW, haloA, al);
}

inline void DrawHarmonicWeaveScene(IGraphics& g, const IRECT& rect, const ArtMotion& m)
{
  const float cx = rect.MW();
  const float cy = rect.MH();
  const float minDim = std::min(rect.W(), rect.H());
  const float R = minDim * 0.445f;
  if (R <= 1.f)
    return;

  const bool thumb = minDim <= 40.f;
  const bool compact = minDim <= 95.f;
  const float sc = ScaleFromRadius(R);

  const bool isRest = m.IsRest();
  const float E = isRest ? 0.f : m.energy;
  const float P = isRest ? 0.f : m.pick;
  const float t = static_cast<float>(m.clock);
  const auto pulses = harmonic::ExtractPickPulses(m, 1.15f, 1.35f);

  if (!thumb)
  {
    DrawBloom(g, cx, cy, R * 1.28f, kGold, 0.09f + 0.10f * E + 0.10f * P);
    DrawBloom(g, cx, cy, R * 0.88f, kTeal, 0.06f + 0.07f * E);
    if (!compact)
      DrawDust(g, cx, cy, rect.W() * 0.44f, rect.H() * 0.44f, 30, 808u, E, sc);
  }

  // Outer watch-dial brass bezel rings + 20 harmonic index ticks.
  if (!thumb)
    g.DrawCircle(
      WithA(kBrass, std::clamp(0.36f + 0.22f * E, 0.f, 1.f)), cx, cy, R * 1.02f, nullptr, LineW(1.0f, sc, false));
  g.DrawCircle(WithA(kGold, std::clamp(0.52f + 0.28f * E + 0.20f * P, 0.f, 1.f)), cx, cy, R * 0.975f, nullptr,
               LineW(1.3f, sc, thumb));
  if (!thumb)
  {
    g.DrawCircle(
      WithA(kTealDim, std::clamp(0.30f + 0.22f * E, 0.f, 1.f)), cx, cy, R * 0.54f, nullptr, LineW(0.85f, sc, false));
    for (int i = 0; i < 20; ++i)
    {
      const float a = (static_cast<float>(i) / 20.f) * harmonic::kTau - harmonic::kPi * 0.5f;
      const bool major = (i % 4 == 0);
      const float r0 = R * (major ? 0.93f : 0.975f);
      const float r1 = R * (major ? 1.06f : 1.025f);
      g.DrawLine(WithA(major ? kGoldHi : kBrass, std::clamp((major ? 0.80f : 0.40f) + 0.20f * E, 0.f, 1.f)),
                 cx + std::cos(a) * r0, cy + std::sin(a) * r0, cx + std::cos(a) * r1, cy + std::sin(a) * r1, nullptr,
                 LineW(major ? 1.35f : 0.75f, sc, false));
    }
  }

  // Layer A: 12 nested coherent engine-turned guilloche waves (5 / 15 / 30-fold).
  const int steps = thumb ? 120 : (compact ? 240 : 480);
  const float livePhase = isRest ? 0.f : (t * 0.55f);
  const float overtoneLift = 1.f + 0.22f * E + 0.25f * P;
  constexpr int kLayers = 12;

  for (int li = 0; li < kLayers; ++li)
  {
    if (thumb && (li % 3 != 2))
      continue;
    const float frac = static_cast<float>(li) / static_cast<float>(kLayers - 1);
    const bool isTeal = (li % 3 == 1);
    const bool isOuter = (li == kLayers - 1);
    const bool isMidHero = (li == 5);

    float rFlash = 0.f;
    for (int pi = 0; pi < pulses.count; ++pi)
    {
      const auto& pl = pulses.items[static_cast<size_t>(pi)];
      rFlash += pl.env * std::max(0.f, 1.f - std::abs(pl.u - frac) * 4.0f);
    }
    rFlash = std::min(1.f, rFlash);

    const float baseR = (0.28f + 0.52f * frac) * R;
    const float amp5 = (0.145f * (0.45f + 0.55f * frac)) * R * (0.92f + 0.08f * overtoneLift);
    const float amp15 = (0.042f * (0.35f + 0.65f * frac)) * R * (0.85f + 0.15f * overtoneLift);
    const float amp30 = (0.014f * (0.30f + 0.70f * frac)) * R * (0.80f + 0.20f * overtoneLift);

    const float altSign = (li % 2 == 0) ? 1.f : -1.f;
    const float rotShift = (static_cast<float>(li) - static_cast<float>(kLayers - 1) * 0.5f) * 0.012f
                           + (isRest ? 0.f : std::sin(livePhase) * 0.032f * E * altSign);
    const float microDrift = harmonic::HarmonicWeaveMicroDrift(m, altSign);

    g.PathClear();
    for (int s = 0; s <= steps; ++s)
    {
      const float phi = (static_cast<float>(s) / static_cast<float>(steps)) * harmonic::kTau;
      const float th = phi - harmonic::kPi * 0.5f;
      const float pR = phi + rotShift;
      const float rad = baseR + amp5 * std::cos(5.f * pR) + amp15 * altSign * std::cos(15.f * pR + microDrift)
                        + amp30 * std::cos(30.f * pR - microDrift * 1.5f);
      const float px = cx + std::cos(th) * rad;
      const float py = cy + std::sin(th) * rad;
      if (s == 0)
        g.PathMoveTo(px, py);
      else
        g.PathLineTo(px, py);
    }
    g.PathClose();

    const IColor col = isTeal ? kTealHi : ((isOuter || isMidHero) ? kGoldHi : Mix(kBrass, kGoldHi, frac));
    const IColor litCol = Mix(col, kCreamBright, 0.72f * rFlash);
    const float baseLw = isOuter ? 1.65f : (isMidHero ? 1.3f : (isTeal ? 0.95f : 0.85f));
    const float baseAl = isOuter ? 0.90f : (isMidHero ? 0.78f : (isTeal ? 0.58f : 0.46f + 0.28f * frac));
    const float coreW = LineW(baseLw + 0.45f * rFlash, sc, thumb);
    const float haloW = (!thumb && (isOuter || isMidHero || rFlash > 0.20f)) ? ((3.6f + 4.0f * rFlash) * sc) : 0.f;

    StrokeGlowCurrentPath(g, isTeal ? kTeal : kGold, litCol, coreW, haloW, 0.20f + 0.26f * rFlash + 0.14f * E,
                          std::clamp(baseAl + 0.34f * rFlash + 0.14f * E, 0.22f, 0.98f));
  }

  // Layer B: Dual Fourier epicycle star-rosettes locked cleanly to -PI/2.
  const int epiSteps = thumb ? 120 : (compact ? 240 : 420);
  const float epiShift = isRest ? 0.f : std::sin(livePhase * 0.8f) * 0.08f * E;
  const float epiHaloW = thumb ? 0.f : (3.6f + 3.5f * P) * sc;
  const float epiHaloA = 0.22f + 0.22f * E + 0.24f * P;

  DrawEpicycle(g, cx, cy, R * 0.55f, R * 0.17f, -4.f, R * 0.044f, 16.f, epiShift, kTealHi, kTeal,
               LineW(1.15f, sc, thumb), epiHaloW, epiHaloA, 0.76f + 0.20f * E, epiSteps);
  DrawEpicycle(g, cx, cy, R * 0.69f, R * 0.19f, -4.f, R * 0.038f, 16.f, -epiShift * 0.6f,
               Mix(kGoldHi, kCreamBright, 0.45f * P), kGold, LineW(1.5f, sc, thumb), epiHaloW, epiHaloA,
               0.90f + 0.10f * E, epiSteps);

  // 5 primary outer cusp star-jewels aligned with the 5 macro petals.
  if (!thumb)
  {
    for (int i = 0; i < 5; ++i)
    {
      const float a = (static_cast<float>(i) / 5.f) * harmonic::kTau - harmonic::kPi * 0.5f;
      const float rr = R * 0.945f;
      float cFl = 0.f;
      for (int pi = 0; pi < pulses.count; ++pi)
      {
        const auto& pl = pulses.items[static_cast<size_t>(pi)];
        cFl += pl.env * std::max(0.f, 1.f - std::abs(pl.u - 0.94f) * 4.0f);
      }
      const float fl = std::min(1.f, cFl);
      DrawGlowDot(g, cx + std::cos(a) * rr, cy + std::sin(a) * rr, std::max(0.9f, (2.1f + 1.2f * fl) * sc), kGold,
                  fl > 0.25f ? kCreamBright : kGoldHi, (4.5f + 5.5f * fl) * sc, 0.88f);
    }
  }

  // Dark obsidian center watch jewel + concentric brass halo.
  g.FillCircle(WithA(kWell, 0.97f), cx, cy, R * 0.13f);
  g.DrawCircle(
    WithA(Mix(kGoldHi, kCreamBright, P), 0.90f), cx, cy, R * 0.13f, nullptr, LineW(1.6f + 1.1f * P, sc, thumb));
  if (!thumb)
    g.DrawCircle(
      WithA(kTealHi, std::clamp(0.52f + 0.35f * E, 0.f, 1.f)), cx, cy, R * 0.085f, nullptr, LineW(0.9f, sc, false));
  DrawGlowDot(g, cx, cy, std::max(1.0f, (2.3f + 1.5f * P) * sc), kGold, kCreamBright, (5.f + 7.f * P) * sc, 0.92f);
}
} // namespace weave_detail

inline void DrawCustomHarmonicWeave(IGraphics& g, const IRECT& rect)
{
  weave_detail::DrawHarmonicWeaveScene(g, rect, RestMotion(104u));
}

class CustomHarmonicWeaveAnimator final : public ArtAnimator
{
public:
  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { DrawCustomHarmonicWeave(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.DrawLit(g, r, m.bloom);
      return;
    }
    weave_detail::DrawHarmonicWeaveScene(g, r, m);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  ArtLayer mFull;
};

inline std::unique_ptr<ArtAnimator> MakeCustomHarmonicWeaveAnimator()
{
  return std::make_unique<CustomHarmonicWeaveAnimator>();
}
} // namespace volumart::art
