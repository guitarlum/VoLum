#pragma once

// Maple custom-amp faces (styles 6 and 7) and their PLAY animators:
//   - Style 6: Apollonian Orbit — warm gold-and-brass nested tangent-circle
//              fractal with tangency-preserving Mobius hyperbolic drift,
//              tube-filament iris, and tangent-kiss pick flares. Returns to
//              the exact initial rest pose when the note ends.
//   - Style 7: Penrose Prism — teal-and-gold 10-fold aperiodic P3 rhombus
//              quasicrystal with rotating selective specular shimmer,
//              Ammann-bar energy trails, outer crystallization, sculpted dark
//              {10/3} decagram core, and 10-point geodesic pick shockwaves.
//              Preserves the dark noir ground even at peak sustain + pick.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustom.h"
#include "VoLumArtMapleMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace volumart::art
{
// ============================================================================
// Style 6: Apollonian Orbit
// ============================================================================

namespace detail
{
static const IColor kApolBronze(255, 148, 108, 52);
static const IColor kApolBrass(255, 200, 158, 82);
static const IColor kApolGold(255, 232, 192, 108);
static const IColor kApolChamp(255, 252, 226, 156);
static const IColor kApolFilament(255, 255, 184, 86);
static const IColor kApolChamber(255, 22, 16, 10);

inline float CustomAlphaScale(const IColor& bright)
{
  return (bright.A >= 200) ? 1.f : std::clamp(static_cast<float>(bright.A) / 215.f, 0.35f, 1.f);
}

inline void DrawApollonianScene(IGraphics& g, const IRECT& rect, const maple::ApollonianGasket& gasket,
                                maple::Complex2 drift, float wake, float energy, float pick, float bloom,
                                float alphaScale, const ArtMotion* liveMotion)
{
  const float cx = rect.MW(), cy = rect.MH();
  const float scale = std::min(rect.W(), rect.H());
  const float R = scale * 0.42f;
  if (R <= 1.f || gasket.circles.empty())
    return;

  const bool hero = scale > 85.f;
  const bool swatch = scale > 32.f && !hero;
  const float a = std::clamp(alphaScale, 0.35f, 1.f);
  const float glowLift = std::min(0.28f, bloom * 0.55f + 0.14f * pick);

  // Subtle warm brass ambient bloom behind the gasket (keeps dark ground).
  if (hero)
  {
    Bloom(g, cx, cy, R * 1.16f, kApolBrass, (0.11f + 0.05f * wake * energy + 0.04f * pick) * a);
    // Warm golden dust motes orbiting outside the main bezel.
    unsigned ds = 407u;
    for (int i = 0; i < 28; ++i)
    {
      const float ang = Frand(ds) * maple::kTau;
      const float rr = R * (0.94f + 0.24f * Frand(ds));
      const float al = (0.08f + 0.22f * Frand(ds)) * a;
      const IColor& dc = (Frand(ds) > 0.45f) ? kApolGold : kApolBrass;
      g.FillCircle(WithA(dc, al), cx + rr * std::cos(ang), cy + rr * std::sin(ang), 0.4f + 1.0f * Frand(ds));
    }
  }
  else if (swatch)
  {
    Bloom(g, cx, cy, R * 1.12f, kApolBrass, 0.11f * a);
  }

  // Transform circles once under the exact Mobius disk automorphism M_drift.
  std::vector<maple::DiskCircle> live;
  live.reserve(gasket.circles.size());
  for (const auto& c : gasket.circles)
    live.push_back(maple::MobiusCircle(c, drift.re, drift.im));

  // Recessed dark warm-obsidian chamber fills (batched in two depth tiers).
  if (hero || swatch)
  {
    g.PathClear();
    for (size_t i = 1; i < live.size(); ++i)
    {
      if (live[i].depth <= 1)
        g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
    }
    g.PathFill(WithA(kApolChamber, 0.52f * a));

    g.PathClear();
    for (size_t i = 1; i < live.size(); ++i)
    {
      if (live[i].depth >= 2 && live[i].r * R >= 2.2f)
        g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
    }
    g.PathFill(WithA(IColor(255, 32, 23, 13), 0.36f * a));
  }

  // Tube-filament iris inside the grand primary chamber (live[1]) and subtle
  // brass aperture rings in the secondary chambers (live[2], live[3]).
  if (live.size() >= 2 && (hero || swatch))
  {
    const auto& p1 = live[1];
    const float px = cx + p1.x * R;
    const float py = cy + p1.y * R;
    const float pr = p1.r * R;
    const float heat = std::min(1.f, (0.28f + 0.48f * wake * energy + 0.42f * pick));

    Bloom(g, px, py, pr * 0.90f, kApolFilament, (0.14f + 0.14f * heat) * a);

    // Concentric Art Deco aperture iris rings inside the primary chamber.
    const float breathe = 1.f + 0.045f * wake * energy + 0.04f * pick;
    const float rOuter = pr * std::min(0.84f, 0.72f * breathe);
    const float rMid = pr * std::min(0.56f, 0.44f * breathe);
    const float rCore = pr * 0.18f;
    g.DrawCircle(WithA(kApolBrass, (0.42f + 0.24f * heat) * a), px, py, rOuter, nullptr, hero ? 1.1f : 0.8f);
    g.DrawCircle(WithA(kApolGold, (0.55f + 0.28f * heat) * a), px, py, rMid, nullptr, hero ? 1.25f : 0.85f);
    if (hero)
    {
      // Delicate radial filament hairlines inside the iris.
      g.PathClear();
      const float spin = liveMotion ? static_cast<float>(liveMotion->clock) * 0.22f * wake : 0.f;
      for (int k = 0; k < 8; ++k)
      {
        const float ang = spin + static_cast<float>(k) * (maple::kTau / 8.f);
        const float cs = std::cos(ang), sn = std::sin(ang);
        g.PathMoveTo(px + rCore * 1.3f * cs, py + rCore * 1.3f * sn);
        g.PathLineTo(px + rMid * 0.92f * cs, py + rMid * 0.92f * sn);
      }
      g.PathStroke(WithA(kApolFilament, (0.28f + 0.34f * heat) * a), 0.9f);
    }
    GlowDot(g, kApolFilament, kApolChamp, px, py, hero ? (2.2f + 1.2f * heat) : 1.5f, hero ? (6.f + 4.f * heat) : 3.f);

    // Subtle brass iris rings inside chambers 2 and 3 (hero only).
    if (hero && live.size() >= 4)
    {
      for (size_t idx = 2; idx <= 3; ++idx)
      {
        const auto& pc = live[idx];
        const float bx = cx + pc.x * R;
        const float by = cy + pc.y * R;
        const float br = pc.r * R;
        Bloom(g, bx, by, br * 0.72f, kApolBrass, (0.08f + 0.07f * wake * energy) * a);
        g.DrawCircle(WithA(kApolBrass, (0.34f + 0.18f * wake * energy) * a), bx, by, br * 0.62f, nullptr, 0.9f);
        g.FillCircle(WithA(kApolGold, (0.55f + 0.25f * wake * energy) * a), bx, by, 1.5f);
      }
    }
  }

  // Batched tangent-circle rims by depth tier (4 strokes total -> very fast).
  const float baseLw = hero ? 1.85f : (swatch ? 1.25f : 1.05f);

  // Tier 1: Primary chambers (depth 1) — soft warm glow + crisp burnished gold.
  g.PathClear();
  for (size_t i = 1; i < live.size(); ++i)
  {
    if (live[i].depth == 1)
      g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
  }
  if (hero)
    g.PathStroke(WithA(kApolBrass, (0.24f + glowLift * 0.45f) * a), baseLw + 3.2f);
  g.PathStroke(WithA(kApolGold, std::min(1.f, (0.86f + glowLift * 0.35f) * a)), baseLw);

  // Tier 2: Secondary chambers (depth 2) — antique brass.
  g.PathClear();
  for (size_t i = 1; i < live.size(); ++i)
  {
    if (live[i].depth == 2)
      g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
  }
  g.PathStroke(WithA(kApolBrass, std::min(1.f, (0.78f + glowLift * 0.35f) * a)), baseLw * 0.78f);

  // Tier 3: Medium nested chambers (depth 3) — warm bronze.
  if (hero || swatch)
  {
    g.PathClear();
    for (size_t i = 1; i < live.size(); ++i)
    {
      if (live[i].depth == 3)
        g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
    }
    g.PathStroke(WithA(kApolBronze, std::min(1.f, (0.72f + glowLift * 0.35f) * a)), baseLw * 0.64f);
  }

  // Tier 4: Fine filigree circles (depth >= 4) — champagne gold glint.
  if (hero)
  {
    g.PathClear();
    for (size_t i = 1; i < live.size(); ++i)
    {
      if (live[i].depth >= 4 && live[i].r * R >= 1.4f)
        g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
    }
    g.PathStroke(WithA(kApolChamp, std::min(1.f, (0.52f + 0.30f * wake * energy + 0.25f * pick) * a)), 0.95f);
  }

  // Outer enclosing brass astrolabe bezel (invariant under M_drift).
  if (hero)
  {
    g.DrawCircle(WithA(kApolBrass, (0.24f + glowLift * 0.35f) * a), cx, cy, R, nullptr, 5.2f);
    g.DrawCircle(WithA(kApolGold, std::min(1.f, (0.92f + glowLift * 0.2f) * a)), cx, cy, R, nullptr, 2.0f);
    g.DrawCircle(WithA(kApolBronze, 0.45f * a), cx, cy, R * 1.032f, nullptr, 0.9f);
    // 12 Art Deco astrolabe dial ticks around the outer brass rim.
    g.PathClear();
    for (int i = 0; i < 12; ++i)
    {
      const float ang = static_cast<float>(i) * (maple::kTau / 12.f);
      const float cs = std::cos(ang), sn = std::sin(ang);
      const float rIn = R * 1.005f;
      const float rOut = R * ((i % 3 == 0) ? 1.062f : 1.040f);
      g.PathMoveTo(cx + rIn * cs, cy + rIn * sn);
      g.PathLineTo(cx + rOut * cs, cy + rOut * sn);
    }
    g.PathStroke(WithA(kApolGold, (0.56f + 0.22f * wake * energy) * a), 1.1f);
  }
  else
  {
    g.DrawCircle(WithA(kApolGold, 0.90f * a), cx, cy, R, nullptr, swatch ? 1.5f : 1.15f);
  }

  // Static golden pin-glints at the top major tangent kisses so even at rest the
  // tangent intersections read as watchmaker jewels; in PLAY they warm gently.
  if (hero && !gasket.kisses.empty())
  {
    const float t = liveMotion ? static_cast<float>(liveMotion->clock) : 0.f;
    const size_t pinCount = std::min<size_t>(gasket.kisses.size(), 10);
    g.PathClear();
    for (size_t i = 0; i < pinCount; ++i)
    {
      const auto kp = maple::MobiusPoint(gasket.kisses[i].x, gasket.kisses[i].y, drift.re, drift.im);
      const float pulse = liveMotion ? (0.5f + 0.5f * std::sin(t * 2.4f + static_cast<float>(i) * 1.3f)) : 0.f;
      const float pr = 1.4f + 1.2f * wake * energy * pulse;
      g.PathCircle(cx + kp.re * R, cy + kp.im * R, pr);
    }
    g.PathFill(WithA(kApolChamp, std::min(1.f, (0.48f + 0.42f * wake * energy) * a)));
  }

  // PLAY-only tangent-kiss pick flares: crisp champagne-gold sparks pinned to
  // exact moving tangent points where circles meet on each pick onset.
  if (hero && liveMotion && !gasket.kisses.empty())
  {
    const float kSparkDur = 0.78f;
    const size_t nk = gasket.kisses.size();
    std::vector<float> starSegs;
    starSegs.reserve(64 * 4);
    std::vector<float> coreDots;
    coreDots.reserve(32 * 3);

    for (int slot = 0; slot < kOnsetSlots; ++slot)
    {
      const float age = liveMotion->onsetAge[slot];
      if (age >= kSparkDur)
        continue;
      const float u = age / kSparkDur;
      const float env = Smoothstep(0.f, 0.035f, age) * (1.f - u) * (1.f - u);
      if (env <= 0.01f)
        continue;

      const uint32_t onsetId = liveMotion->onsets - static_cast<uint32_t>(slot);
      const int sparksPerPick = static_cast<int>(std::min<size_t>(nk, 9));
      for (int s = 0; s < sparksPerPick; ++s)
      {
        const uint32_t h = onsetId * 747796405u + liveMotion->seed * 97u + static_cast<uint32_t>(s) * 2654435761u;
        const size_t idx = static_cast<size_t>(Hash01(h) * static_cast<float>(nk)) % nk;
        const auto kp = maple::MobiusPoint(gasket.kisses[idx].x, gasket.kisses[idx].y, drift.re, drift.im);
        const float kx = cx + kp.re * R;
        const float ky = cy + kp.im * R;
        const float ray = (4.5f + 7.5f * gasket.kisses[idx].weight) * env;

        // Soft local warm halo (small radius, never washes the frame).
        BloomAdd(g, kx, ky, ray * 1.9f, kApolFilament, 0.36f, env);

        // 4-point diamond star flare at the kiss point.
        starSegs.push_back(kx - ray);
        starSegs.push_back(ky);
        starSegs.push_back(kx + ray);
        starSegs.push_back(ky);
        starSegs.push_back(kx);
        starSegs.push_back(ky - ray);
        starSegs.push_back(kx);
        starSegs.push_back(ky + ray);

        const float dRay = ray * 0.48f;
        starSegs.push_back(kx - dRay);
        starSegs.push_back(ky - dRay);
        starSegs.push_back(kx + dRay);
        starSegs.push_back(ky + dRay);
        starSegs.push_back(kx - dRay);
        starSegs.push_back(ky + dRay);
        starSegs.push_back(kx + dRay);
        starSegs.push_back(ky - dRay);

        coreDots.push_back(kx);
        coreDots.push_back(ky);
        coreDots.push_back(1.5f + 1.8f * env);
      }
    }

    if (!starSegs.empty())
    {
      const IBlend add(EBlend::Add, 0.85f);
      BatchLines(g, WithA(kApolGold, 0.55f), 2.4f, starSegs.data(), static_cast<int>(starSegs.size() / 4), &add);
      BatchLines(g, WithA(kApolChamp, 0.92f), 1.15f, starSegs.data(), static_cast<int>(starSegs.size() / 4), &add);
      BatchDots(g, WithA(kApolChamp, 0.95f), coreDots.data(), static_cast<int>(coreDots.size() / 3), &add);
    }
  }
}

inline const maple::ApollonianGasket& CachedApollonianHero()
{
  static const maple::ApollonianGasket kGasket = maple::BuildApollonianGasket(0.024f, 84);
  return kGasket;
}

inline const maple::ApollonianGasket& CachedApollonianSwatch()
{
  static const maple::ApollonianGasket kGasket = maple::BuildApollonianGasket(0.055f, 32);
  return kGasket;
}

inline const maple::ApollonianGasket& CachedApollonianMini()
{
  static const maple::ApollonianGasket kGasket = maple::BuildApollonianGasket(0.14f, 10);
  return kGasket;
}
} // namespace detail

inline void DrawApollonianOrbitCustom(IGraphics& g, const IRECT& rect, const IColor& bright, const IColor& dim)
{
  (void)dim;
  const float scale = std::min(rect.W(), rect.H());
  const auto& gasket = (scale > 85.f)
                         ? detail::CachedApollonianHero()
                         : ((scale > 32.f) ? detail::CachedApollonianSwatch() : detail::CachedApollonianMini());
  const float alphaScale = detail::CustomAlphaScale(bright);
  detail::DrawApollonianScene(g, rect, gasket, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, alphaScale, nullptr);
}

class ApollonianOrbitAnimator final : public ArtAnimator
{
public:
  explicit ApollonianOrbitAnimator(CustomArtPaint paint)
  : mPaint(std::move(paint))
  {
  }

  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { mPaint(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.Draw(g, r);
      return;
    }
    const float wake = m.Wake();
    const maple::Complex2 drift = maple::ApollonianDrift(m);
    const float scale = std::min(r.W(), r.H());
    const auto& gasket = (scale > 85.f) ? detail::CachedApollonianHero() : detail::CachedApollonianSwatch();
    detail::DrawApollonianScene(g, r, gasket, drift, wake, m.energy, m.pick, m.bloom, 1.f, &m);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  CustomArtPaint mPaint;
  ArtLayer mFull;
};

// ============================================================================
// Style 7: Penrose Prism
// ============================================================================

namespace detail
{
static const IColor kPenTealDeep(255, 13, 40, 50);
static const IColor kPenThinDark(255, 18, 25, 34);
static const IColor kPenTealRim(255, 104, 210, 222);
static const IColor kPenTealBright(255, 148, 236, 244);
static const IColor kPenGoldEdge(255, 212, 174, 96);
static const IColor kPenGoldStar(255, 246, 214, 134);
static const IColor kPenCoreObsidian(255, 9, 12, 17);

inline const maple::PenroseTiling& CachedPenroseHero()
{
  static const maple::PenroseTiling kTiling = maple::BuildPenroseP3Tiling(4);
  return kTiling;
}

inline const maple::PenroseTiling& CachedPenroseSwatch()
{
  static const maple::PenroseTiling kTiling = maple::BuildPenroseP3Tiling(3);
  return kTiling;
}

inline const maple::PenroseTiling& CachedPenroseMini()
{
  static const maple::PenroseTiling kTiling = maple::BuildPenroseP3Tiling(2);
  return kTiling;
}

inline void DrawDecagramStar(IGraphics& g, float cx, float cy, float radius, float rotRad, const IColor& col, float lw,
                             const IBlend* blend = nullptr)
{
  // {10/3} regular star polygon: step 3 around 10 vertices visits all 10 vertices
  // in one closed crisp decagram loop.
  g.PathClear();
  for (int step = 0; step <= 10; ++step)
  {
    const int v = (step * 3) % 10;
    const float ang = rotRad + static_cast<float>(v) * (maple::kTau / 10.f) - maple::kPi * 0.5f;
    const float px = cx + radius * std::cos(ang);
    const float py = cy + radius * std::sin(ang);
    if (step == 0)
      g.PathMoveTo(px, py);
    else
      g.PathLineTo(px, py);
  }
  g.PathStroke(col, lw, RoundStroke(), blend);
}

inline void DrawPenroseDecagramCore(IGraphics& g, float cx, float cy, float R, bool hero, bool swatch, float a,
                                    float breathScale, float heat, float rotRad)
{
  const float coreR = R * 0.225f * breathScale;

  // Dark obsidian core disc preserves crisp Art Deco contrast and prevents any
  // central white-out even at maximum sustain + pick.
  g.FillCircle(WithA(kPenCoreObsidian, (hero ? 0.90f : 0.85f) * a), cx, cy, coreR);
  g.DrawCircle(WithA(kPenTealRim, (0.42f + 0.22f * heat) * a), cx, cy, coreR, nullptr, hero ? 1.1f : 0.8f);

  // Outer champagne-gold {10/3} decagram + inner teal {10/3} star.
  const float goldLw = hero ? 1.45f : (swatch ? 1.05f : 0.9f);
  if (hero)
    DrawDecagramStar(g, cx, cy, coreR * 0.92f, rotRad, WithA(kPenGoldEdge, (0.22f + 0.14f * heat) * a), goldLw + 2.4f);
  DrawDecagramStar(
    g, cx, cy, coreR * 0.92f, rotRad, WithA(kPenGoldStar, std::min(1.f, (0.88f + 0.12f * heat) * a)), goldLw);
  if (hero || swatch)
    DrawDecagramStar(g, cx, cy, coreR * 0.54f, -rotRad * 0.6f, WithA(kPenTealBright, (0.68f + 0.22f * heat) * a),
                     hero ? 1.05f : 0.75f);

  // Small sculpted gold jewel heart (bounded radius, never a white blob).
  g.FillCircle(WithA(kPenGoldEdge, 0.35f * a), cx, cy, hero ? (3.8f + 1.2f * heat) : 2.1f);
  g.FillCircle(WithA(kPenGoldStar, 0.94f * a), cx, cy, hero ? (2.1f + 0.7f * heat) : 1.2f);
}
} // namespace detail

inline void DrawPenrosePrismCustom(IGraphics& g, const IRECT& rect, const IColor& bright, const IColor& dim)
{
  (void)dim;
  const float cx = rect.MW(), cy = rect.MH();
  const float scale = std::min(rect.W(), rect.H());
  const float R = scale * 0.43f;
  if (R <= 1.f)
    return;

  const bool hero = scale > 85.f;
  const bool swatch = scale > 32.f && !hero;
  const float a = detail::CustomAlphaScale(bright);
  const auto& tiling =
    hero ? detail::CachedPenroseHero() : (swatch ? detail::CachedPenroseSwatch() : detail::CachedPenroseMini());

  // Subtle dark-noir teal backing (strictly low alpha so dark ground dominates).
  if (hero)
  {
    Bloom(g, cx, cy, R * 1.12f, detail::kPenTealRim, 0.10f * a);
    Dust(g, 913u, cx, cy, R * 1.08f, 34);
  }
  else if (swatch)
  {
    Bloom(g, cx, cy, R * 1.08f, detail::kPenTealRim, 0.09f * a);
  }

  // Batched dark jewel fills for thick (midnight teal) and thin (obsidian-slate) rhombuses.
  if (hero || swatch)
  {
    g.PathClear();
    for (const auto& rh : tiling.rhombuses)
    {
      if (!rh.thick)
        continue;
      g.PathMoveTo(cx + rh.vx[0] * R, cy + rh.vy[0] * R);
      g.PathLineTo(cx + rh.vx[1] * R, cy + rh.vy[1] * R);
      g.PathLineTo(cx + rh.vx[2] * R, cy + rh.vy[2] * R);
      g.PathLineTo(cx + rh.vx[3] * R, cy + rh.vy[3] * R);
      g.PathClose();
    }
    g.PathFill(WithA(detail::kPenTealDeep, 0.48f * a));

    g.PathClear();
    for (const auto& rh : tiling.rhombuses)
    {
      if (rh.thick)
        continue;
      g.PathMoveTo(cx + rh.vx[0] * R, cy + rh.vy[0] * R);
      g.PathLineTo(cx + rh.vx[1] * R, cy + rh.vy[1] * R);
      g.PathLineTo(cx + rh.vx[2] * R, cy + rh.vy[2] * R);
      g.PathLineTo(cx + rh.vx[3] * R, cy + rh.vy[3] * R);
      g.PathClose();
    }
    g.PathFill(WithA(detail::kPenThinDark, 0.42f * a));
  }

  // Batched rhombus crystal edges: luminous teal on thick, warm antique gold on thin.
  const float edgeLw = hero ? 1.15f : (swatch ? 0.90f : 0.85f);

  g.PathClear();
  for (const auto& rh : tiling.rhombuses)
  {
    if (!rh.thick)
      continue;
    g.PathMoveTo(cx + rh.vx[0] * R, cy + rh.vy[0] * R);
    g.PathLineTo(cx + rh.vx[1] * R, cy + rh.vy[1] * R);
    g.PathLineTo(cx + rh.vx[2] * R, cy + rh.vy[2] * R);
    g.PathLineTo(cx + rh.vx[3] * R, cy + rh.vy[3] * R);
    g.PathClose();
  }
  g.PathStroke(WithA(detail::kPenTealRim, 0.68f * a), edgeLw);

  g.PathClear();
  for (const auto& rh : tiling.rhombuses)
  {
    if (rh.thick)
      continue;
    g.PathMoveTo(cx + rh.vx[0] * R, cy + rh.vy[0] * R);
    g.PathLineTo(cx + rh.vx[1] * R, cy + rh.vy[1] * R);
    g.PathLineTo(cx + rh.vx[2] * R, cy + rh.vy[2] * R);
    g.PathLineTo(cx + rh.vx[3] * R, cy + rh.vy[3] * R);
    g.PathClose();
  }
  g.PathStroke(WithA(detail::kPenGoldEdge, 0.56f * a), edgeLw * 0.92f);

  // Subtle Ammann-bar crystalline veins (hero only).
  if (hero)
  {
    g.PathClear();
    for (const auto& rh : tiling.rhombuses)
    {
      g.PathMoveTo(cx + rh.amX1 * R, cy + rh.amY1 * R);
      g.PathLineTo(cx + rh.amX2 * R, cy + rh.amY2 * R);
    }
    g.PathStroke(WithA(detail::kPenTealBright, 0.16f * a), 0.75f);

    // Crisp 10-fold outer crystallization crown vertices.
    g.PathClear();
    for (int i = 0; i < 10; ++i)
    {
      const float ang = static_cast<float>(i) * (maple::kTau / 10.f) - maple::kPi * 0.5f;
      const float cs = std::cos(ang), sn = std::sin(ang);
      const float tx = cx + R * 1.03f * cs;
      const float ty = cy + R * 1.03f * sn;
      const float lx = cx + R * 0.96f * std::cos(ang - 0.08f);
      const float ly = cy + R * 0.96f * std::sin(ang - 0.08f);
      const float rx = cx + R * 0.96f * std::cos(ang + 0.08f);
      const float ry = cy + R * 0.96f * std::sin(ang + 0.08f);
      g.PathMoveTo(lx, ly);
      g.PathLineTo(tx, ty);
      g.PathLineTo(rx, ry);
    }
    g.PathStroke(WithA(detail::kPenTealRim, 0.44f * a), 1.0f);
  }

  // Sculpted {10/3} decagram core at the center.
  detail::DrawPenroseDecagramCore(g, cx, cy, R, hero, swatch, a, 1.f, 0.f, 0.f);
}

class PenrosePrismAnimator final : public ArtAnimator
{
public:
  explicit PenrosePrismAnimator(CustomArtPaint paint)
  : mPaint(std::move(paint))
  {
  }

  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { mPaint(g, r); });
    return true;
  }

  void Draw(IGraphics& g, const IRECT& r, const ArtMotion& m) override
  {
    if (m.IsRest())
    {
      mFull.Draw(g, r);
      return;
    }

    const float wake = m.Wake();
    const float E = m.energy;
    const float P = m.pick;
    const float t = static_cast<float>(m.clock);
    const float cx = r.MW(), cy = r.MH();
    const float scale = std::min(r.W(), r.H());
    const float R = scale * 0.43f;
    const bool hero = scale > 85.f;
    const auto& tiling = hero ? detail::CachedPenroseHero() : detail::CachedPenroseSwatch();

    // Base static crystal + strictly capped bloom lift so dark ground never washes out.
    mFull.Draw(g, r);
    const float baseBloom = std::min(0.16f, m.bloom * 0.36f);
    if (baseBloom > 0.005f)
      mFull.DrawAdd(g, r, baseBloom);

    if (R <= 1.f)
      return;

    // 1. Rotating selective faceted specular shimmer (normal blend, capped alpha).
    // High cos^5 selectivity keeps ~75% of facets dark even at energy == 1.0.
    g.PathClear();
    bool hasTealFacet = false;
    for (const auto& rh : tiling.rhombuses)
    {
      if (!rh.thick)
        continue;
      const float s = maple::PenroseFacetShimmer(rh, m);
      if (s < 0.24f)
        continue;
      hasTealFacet = true;
      g.PathMoveTo(cx + rh.vx[0] * R, cy + rh.vy[0] * R);
      g.PathLineTo(cx + rh.vx[1] * R, cy + rh.vy[1] * R);
      g.PathLineTo(cx + rh.vx[2] * R, cy + rh.vy[2] * R);
      g.PathLineTo(cx + rh.vx[3] * R, cy + rh.vy[3] * R);
      g.PathClose();
    }
    if (hasTealFacet)
    {
      const float fAlpha = std::min(0.24f, (0.10f + 0.14f * E) * wake);
      g.PathFill(WithA(detail::kPenTealBright, fAlpha));
      g.PathStroke(WithA(detail::kPenTealBright, std::min(0.58f, (0.24f + 0.34f * E) * wake)), 1.25f);
    }

    g.PathClear();
    bool hasGoldFacet = false;
    for (const auto& rh : tiling.rhombuses)
    {
      if (rh.thick)
        continue;
      const float s = maple::PenroseFacetShimmer(rh, m);
      if (s < 0.24f)
        continue;
      hasGoldFacet = true;
      g.PathMoveTo(cx + rh.vx[0] * R, cy + rh.vy[0] * R);
      g.PathLineTo(cx + rh.vx[1] * R, cy + rh.vy[1] * R);
      g.PathLineTo(cx + rh.vx[2] * R, cy + rh.vy[2] * R);
      g.PathLineTo(cx + rh.vx[3] * R, cy + rh.vy[3] * R);
      g.PathClose();
    }
    if (hasGoldFacet)
    {
      const float fAlpha = std::min(0.22f, (0.09f + 0.13f * E) * wake);
      g.PathFill(WithA(detail::kPenGoldStar, fAlpha));
      g.PathStroke(WithA(detail::kPenGoldStar, std::min(0.54f, (0.22f + 0.32f * E) * wake)), 1.15f);
    }

    // 2. Ammann-bar energy trains gliding along the 5 golden-ratio grid families.
    std::vector<float> tealTrainSegs;
    std::vector<float> goldTrainSegs;
    tealTrainSegs.reserve(96 * 4);
    goldTrainSegs.reserve(64 * 4);
    const float trainAmp = wake * (0.28f + 0.72f * E);
    if (trainAmp > 0.01f)
    {
      // Two traveling wave fronts along rotating 5-fold Ammann projections.
      for (int fam = 0; fam < 5; ++fam)
      {
        const float axisAng = static_cast<float>(fam) * (maple::kPi / 5.f);
        const float ax = std::cos(axisAng), ay = std::sin(axisAng);
        const float wave = std::fmod(t * 0.58f + static_cast<float>(fam) * 0.37f, 2.2f) - 1.1f;
        for (const auto& rh : tiling.rhombuses)
        {
          const float proj = rh.cx * ax + rh.cy * ay;
          if (std::abs(proj - wave) < 0.085f)
          {
            auto& dst = rh.thick ? tealTrainSegs : goldTrainSegs;
            dst.push_back(cx + rh.amX1 * R);
            dst.push_back(cy + rh.amY1 * R);
            dst.push_back(cx + rh.amX2 * R);
            dst.push_back(cy + rh.amY2 * R);
          }
        }
      }
      if (!tealTrainSegs.empty())
      {
        const IBlend add(EBlend::Add, std::min(0.52f, 0.52f * trainAmp));
        BatchLines(g, WithA(detail::kPenTealBright, 0.85f), 1.6f, tealTrainSegs.data(),
                   static_cast<int>(tealTrainSegs.size() / 4), &add);
      }
      if (!goldTrainSegs.empty())
      {
        const IBlend add(EBlend::Add, std::min(0.48f, 0.48f * trainAmp));
        BatchLines(g, WithA(detail::kPenGoldStar, 0.82f), 1.45f, goldTrainSegs.data(),
                   static_cast<int>(goldTrainSegs.size() / 4), &add);
      }
    }

    // 3. Outer crystallization: crisp extending 10-fold crystal chevrons.
    if (hero && wake > 0.01f)
    {
      const float reach = 1.03f + (0.045f * E + 0.035f * P) * wake;
      g.PathClear();
      for (int i = 0; i < 10; ++i)
      {
        const float ang = static_cast<float>(i) * (maple::kTau / 10.f) - maple::kPi * 0.5f;
        const float cs = std::cos(ang), sn = std::sin(ang);
        const float tx = cx + R * reach * cs;
        const float ty = cy + R * reach * sn;
        const float lx = cx + R * 0.96f * std::cos(ang - 0.075f);
        const float ly = cy + R * 0.96f * std::sin(ang - 0.075f);
        const float rx = cx + R * 0.96f * std::cos(ang + 0.075f);
        const float ry = cy + R * 0.96f * std::sin(ang + 0.075f);
        g.PathMoveTo(lx, ly);
        g.PathLineTo(tx, ty);
        g.PathLineTo(rx, ry);
      }
      const IBlend add(EBlend::Add, std::min(0.55f, (0.25f + 0.30f * E + 0.25f * P) * wake));
      g.PathStroke(WithA(detail::kPenTealBright, 0.85f), 1.35f, RoundStroke(), &add);
    }

    // 4. 10-point geodesic pick shockwaves + soft hollow radial aurora.
    // Never fills the interior solid so the dark ground stays crisp on loud picks.
    const float kWaveDur = 0.86f;
    std::vector<float> waveSegs;
    waveSegs.reserve(40 * 4);
    std::vector<float> waveDots;
    waveDots.reserve(40 * 3);

    for (int slot = 0; slot < kOnsetSlots; ++slot)
    {
      const float age = m.onsetAge[slot];
      if (age >= kWaveDur)
        continue;
      const float u = age / kWaveDur;
      const float uEase = 1.f - (1.f - u) * (1.f - u);
      const float fade = Smoothstep(0.f, 0.025f, age) * (1.f - u) * (1.f - u);
      if (fade <= 0.01f)
        continue;

      const float rWave = R * (0.23f + 0.83f * uEase);
      // Soft hollow teal aurora band (bounded alpha <= 0.20, stroked ring only).
      const IBlend auroraAdd(EBlend::Add, std::min(0.45f, 0.45f * fade));
      g.DrawCircle(WithA(detail::kPenTealRim, 0.22f * fade), cx, cy, rWave, &auroraAdd, 8.f);
      g.DrawCircle(WithA(detail::kPenTealBright, 0.44f * fade), cx, cy, rWave, &auroraAdd, 1.4f);

      // 10 geodesic crystal bolts traveling outward along the 10-fold star rays.
      const float rTail = std::max(R * 0.22f, rWave - R * 0.16f);
      const float rMid = 0.5f * (rTail + rWave);
      for (int i = 0; i < 10; ++i)
      {
        const float ang = static_cast<float>(i) * (maple::kTau / 10.f) - maple::kPi * 0.5f;
        const float zig = ((i % 2 == 0) ? 1.f : -1.f) * 0.048f * std::sin(u * maple::kPi * 3.f);
        const float x0 = cx + rTail * std::cos(ang);
        const float y0 = cy + rTail * std::sin(ang);
        const float xm = cx + rMid * std::cos(ang + zig);
        const float ym = cy + rMid * std::sin(ang + zig);
        const float x1 = cx + rWave * std::cos(ang);
        const float y1 = cy + rWave * std::sin(ang);
        waveSegs.push_back(x0);
        waveSegs.push_back(y0);
        waveSegs.push_back(xm);
        waveSegs.push_back(ym);
        waveSegs.push_back(xm);
        waveSegs.push_back(ym);
        waveSegs.push_back(x1);
        waveSegs.push_back(y1);
        waveDots.push_back(x1);
        waveDots.push_back(y1);
        waveDots.push_back(1.8f + 1.6f * fade);
      }
    }

    if (!waveSegs.empty())
    {
      const IBlend add(EBlend::Add, 0.68f);
      BatchLines(
        g, WithA(detail::kPenTealBright, 0.50f), 2.4f, waveSegs.data(), static_cast<int>(waveSegs.size() / 4), &add);
      BatchLines(
        g, WithA(detail::kPenGoldStar, 0.88f), 1.25f, waveSegs.data(), static_cast<int>(waveSegs.size() / 4), &add);
      BatchDots(g, WithA(detail::kPenGoldStar, 0.90f), waveDots.data(), static_cast<int>(waveDots.size() / 3), &add);
    }

    // 5. Re-sculpt the dark-grounded {10/3} decagram core on top so the heart
    // always retains deep obsidian contrast and razor-sharp golden geometry.
    const float coreBreath = 1.f + (0.04f * E + 0.05f * P) * wake;
    const float coreHeat = std::min(1.f, (0.35f + 0.65f * E) * wake + 0.45f * P);
    const float coreRot = 0.14f * std::sin(t * 0.72f) * wake;
    detail::DrawPenroseDecagramCore(g, cx, cy, R, hero, !hero, 1.f, coreBreath, coreHeat, coreRot);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  CustomArtPaint mPaint;
  ArtLayer mFull;
};
} // namespace volumart::art
