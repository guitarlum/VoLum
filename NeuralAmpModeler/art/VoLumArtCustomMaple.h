#pragma once

// Reserved Maple pair faces and their PLAY animators (held for the upcoming
// 1993 Mesa Trem-O-Verb Rectifier and 80s Pearce G2r profiles; split TBD,
// excluded from the ordinary custom-amp art picker):
//   - Apollonian Orbit — warm gold-and-brass nested tangent-circle fractal
//     with smooth singularity-free tangency-preserving Mobius hyperbolic drift,
//     tube-filament iris, and tangent-kiss pick flares. Returns to the exact
//     initial rest pose when the note ends.
//   - Penrose Prism — teal-and-gold 10-fold aperiodic P3 rhombus quasicrystal
//     with rotating selective specular shimmer, continuous Fibonacci-spaced
//     Ammann-bar energy trails, outer crystallization, sculpted dark {10/3}
//     decagram core, and 10-point geodesic pick shockwaves. Preserves the dark
//     noir ground even at peak level.

#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtMapleMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace volumart::art
{
using MapleArtPaint = std::function<void(IGraphics&, const IRECT&)>;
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

struct ApollonianScratch
{
  std::vector<maple::DiskCircle> live;
  std::vector<float> starSegs;
  std::vector<float> coreDots;

  void Reserve()
  {
    live.reserve(96);
    starSegs.reserve(64 * 4);
    coreDots.reserve(16 * 3);
  }
};

inline void DrawApollonianScene(IGraphics& g, const IRECT& rect, const maple::ApollonianGasket& gasket,
                                maple::Complex2 drift, float wake, float energy, float pick, float bloom,
                                float alphaScale, const ArtMotion* liveMotion, ApollonianScratch& scratch)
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
  scratch.live.clear();
  for (const auto& c : gasket.circles)
    scratch.live.push_back(maple::MobiusCircle(c, drift.re, drift.im));
  const auto& live = scratch.live;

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

    const float breathe = 1.f + 0.045f * wake * energy + 0.04f * pick;
    const float rOuter = pr * std::min(0.84f, 0.72f * breathe);
    const float rMid = pr * std::min(0.56f, 0.44f * breathe);
    const float rCore = pr * 0.18f;
    g.DrawCircle(WithA(kApolBrass, (0.42f + 0.24f * heat) * a), px, py, rOuter, nullptr, hero ? 1.1f : 0.8f);
    g.DrawCircle(WithA(kApolGold, (0.55f + 0.28f * heat) * a), px, py, rMid, nullptr, hero ? 1.25f : 0.85f);
    if (hero)
    {
      g.PathClear();
      const float spin = liveMotion ? maple::ApollonianIrisSpin(*liveMotion) : 0.f;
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

  // Batched tangent-circle rims by depth tier.
  const float baseLw = hero ? 1.85f : (swatch ? 1.25f : 1.05f);

  // Tier 1: Primary chambers (depth 1) — preserve path across glow + core stroke.
  g.PathClear();
  for (size_t i = 1; i < live.size(); ++i)
  {
    if (live[i].depth == 1)
      g.PathCircle(cx + live[i].x * R, cy + live[i].y * R, live[i].r * R);
  }
  if (hero)
  {
    IStrokeOptions keepPath;
    keepPath.mPreserve = true;
    g.PathStroke(WithA(kApolBrass, (0.24f + glowLift * 0.45f) * a), baseLw + 3.2f, keepPath);
  }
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

  // Subtle watchmaker pin-glints at major tangent kisses.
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

  // PLAY-only tangent-kiss pick flares: drawn per onset slot with its own
  // envelope-weighted blend and dot radius so each pick fades smoothly to 0
  // and overlapping picks keep independent brightnesses.
  if (hero && liveMotion && !gasket.kisses.empty())
  {
    const size_t nk = gasket.kisses.size();
    for (int slot = 0; slot < kOnsetSlots; ++slot)
    {
      const float env = maple::ApollonianPickEnv(liveMotion->onsetAge[slot]);
      if (env <= 0.002f)
        continue;

      scratch.starSegs.clear();
      scratch.coreDots.clear();
      const uint32_t onsetId = liveMotion->onsets - static_cast<uint32_t>(slot);
      const int sparksPerPick = static_cast<int>(std::min<size_t>(nk, 9));
      const float dotScale = Smoothstep(0.f, 0.25f, env);
      for (int s = 0; s < sparksPerPick; ++s)
      {
        const uint32_t h = onsetId * 747796405u + liveMotion->seed * 97u + static_cast<uint32_t>(s) * 2654435761u;
        const size_t idx = static_cast<size_t>(Hash01(h) * static_cast<float>(nk)) % nk;
        const auto kp = maple::MobiusPoint(gasket.kisses[idx].x, gasket.kisses[idx].y, drift.re, drift.im);
        const float kx = cx + kp.re * R;
        const float ky = cy + kp.im * R;
        const float ray = (4.5f + 7.5f * gasket.kisses[idx].weight) * env;

        BloomAdd(g, kx, ky, ray * 1.9f, kApolFilament, 0.36f, env);

        scratch.starSegs.push_back(kx - ray);
        scratch.starSegs.push_back(ky);
        scratch.starSegs.push_back(kx + ray);
        scratch.starSegs.push_back(ky);
        scratch.starSegs.push_back(kx);
        scratch.starSegs.push_back(ky - ray);
        scratch.starSegs.push_back(kx);
        scratch.starSegs.push_back(ky + ray);

        const float dRay = ray * 0.48f;
        scratch.starSegs.push_back(kx - dRay);
        scratch.starSegs.push_back(ky - dRay);
        scratch.starSegs.push_back(kx + dRay);
        scratch.starSegs.push_back(ky + dRay);
        scratch.starSegs.push_back(kx - dRay);
        scratch.starSegs.push_back(ky + dRay);
        scratch.starSegs.push_back(kx + dRay);
        scratch.starSegs.push_back(ky - dRay);

        scratch.coreDots.push_back(kx);
        scratch.coreDots.push_back(ky);
        scratch.coreDots.push_back((1.5f + 1.8f * env) * dotScale);
      }

      if (!scratch.starSegs.empty())
      {
        const IBlend add(EBlend::Add, std::min(0.90f, 0.90f * env));
        BatchLines(g, WithA(kApolGold, 0.55f), 2.4f, scratch.starSegs.data(),
                   static_cast<int>(scratch.starSegs.size() / 4), &add);
        BatchLines(g, WithA(kApolChamp, 0.92f), 1.15f, scratch.starSegs.data(),
                   static_cast<int>(scratch.starSegs.size() / 4), &add);
        BatchDots(
          g, WithA(kApolChamp, 0.95f), scratch.coreDots.data(), static_cast<int>(scratch.coreDots.size() / 3), &add);
      }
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
  detail::ApollonianScratch scratch;
  scratch.Reserve();
  detail::DrawApollonianScene(g, rect, gasket, {0.f, 0.f}, 0.f, 0.f, 0.f, 0.f, alphaScale, nullptr, scratch);
}

class ApollonianOrbitAnimator final : public ArtAnimator
{
public:
  explicit ApollonianOrbitAnimator(MapleArtPaint paint)
  : mPaint(std::move(paint))
  {
    mScratch.Reserve();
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
    detail::DrawApollonianScene(g, r, gasket, drift, wake, m.energy, m.pick, m.bloom, 1.f, &m, mScratch);
  }

  void DropLayers() override { mFull.Reset(); }

private:
  MapleArtPaint mPaint;
  ArtLayer mFull;
  detail::ApollonianScratch mScratch;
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

struct PenroseScratch
{
  std::vector<float> tealTrainSegs;
  std::vector<float> goldTrainSegs;
  std::vector<float> waveSegs;
  std::vector<float> waveDots;

  void Reserve()
  {
    tealTrainSegs.reserve(128 * 4);
    goldTrainSegs.reserve(128 * 4);
    waveSegs.reserve(24 * 4);
    waveDots.reserve(16 * 3);
  }
};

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

// Draws the entire Penrose crystal WITHOUT the central {10/3} decagram core.
// Shared by static DrawPenrosePrismCustom and PenrosePrismAnimator's cached body
// layer so live frames draw the core exactly once (no double-draw boundary jump).
inline void DrawPenroseBody(IGraphics& g, const IRECT& rect, float a)
{
  const float cx = rect.MW(), cy = rect.MH();
  const float scale = std::min(rect.W(), rect.H());
  const float R = scale * 0.43f;
  if (R <= 1.f)
    return;

  const bool hero = scale > 85.f;
  const bool swatch = scale > 32.f && !hero;
  const auto& tiling = hero ? CachedPenroseHero() : (swatch ? CachedPenroseSwatch() : CachedPenroseMini());

  // Subtle dark-noir teal backing (strictly low alpha so dark ground dominates).
  if (hero)
  {
    Bloom(g, cx, cy, R * 1.12f, kPenTealRim, 0.10f * a);
    Dust(g, 913u, cx, cy, R * 1.08f, 34);
  }
  else if (swatch)
  {
    Bloom(g, cx, cy, R * 1.08f, kPenTealRim, 0.09f * a);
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
    g.PathFill(WithA(kPenTealDeep, 0.48f * a));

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
    g.PathFill(WithA(kPenThinDark, 0.42f * a));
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
  g.PathStroke(WithA(kPenTealRim, 0.68f * a), edgeLw);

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
  g.PathStroke(WithA(kPenGoldEdge, 0.56f * a), edgeLw * 0.92f);

  // Continuous 5-fold Fibonacci-spaced Ammann bars etched across the crystal (hero only).
  if (hero && !tiling.ammannBars.empty())
  {
    g.PathClear();
    for (const auto& bar : tiling.ammannBars)
    {
      g.PathMoveTo(cx + bar.x1 * R, cy + bar.y1 * R);
      g.PathLineTo(cx + bar.x2 * R, cy + bar.y2 * R);
    }
    g.PathStroke(WithA(kPenTealBright, 0.14f * a), 0.70f);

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
    g.PathStroke(WithA(kPenTealRim, 0.44f * a), 1.0f);
  }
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

  detail::DrawPenroseBody(g, rect, a);
  detail::DrawPenroseDecagramCore(g, cx, cy, R, hero, swatch, a, 1.f, 0.f, 0.f);
}

class PenrosePrismAnimator final : public ArtAnimator
{
public:
  explicit PenrosePrismAnimator(MapleArtPaint paint)
  : mPaint(std::move(paint))
  {
    mScratch.Reserve();
  }

  bool Prepare(IGraphics& g, IControl* owner, const IRECT& r) override
  {
    if (!mFull.Ok(g))
      mFull.Build(g, owner, r, [&] { mPaint(g, r); });
    if (!mBody.Ok(g))
      mBody.Build(g, owner, r, [&] { detail::DrawPenroseBody(g, r, 1.f); });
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

    // Draw the coreless cached crystal body + restrained bloom lift so the core
    // is painted exactly once below and the dark ground never washes out.
    mBody.Draw(g, r);
    const float baseBloom = std::min(0.16f, m.bloom * 0.36f);
    if (baseBloom > 0.005f)
      mBody.DrawAdd(g, r, baseBloom);

    if (R <= 1.f)
      return;

    // 1. Rotating selective faceted specular shimmer (preserve path across fill + edge stroke).
    if (wake > 0.002f)
    {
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
        g.PathFill(WithA(detail::kPenTealBright, fAlpha), IFillOptions(true));
        g.PathStroke(WithA(detail::kPenTealBright, std::min(0.56f, (0.22f + 0.34f * E) * wake)), 1.25f);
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
        g.PathFill(WithA(detail::kPenGoldStar, fAlpha), IFillOptions(true));
        g.PathStroke(WithA(detail::kPenGoldStar, std::min(0.52f, (0.20f + 0.32f * E) * wake)), 1.15f);
      }
    }

    // 2. Continuous Ammann-bar energy trains gliding straight along the 5-fold bars.
    const float trainAmp = wake * (0.28f + 0.72f * E);
    if (trainAmp > 0.01f && !tiling.ammannBars.empty())
    {
      mScratch.tealTrainSegs.clear();
      mScratch.goldTrainSegs.clear();
      for (size_t bi = 0; bi < tiling.ammannBars.size(); ++bi)
      {
        const auto& bar = tiling.ammannBars[bi];
        if (bar.length < 0.12f)
          continue;
        const float phase =
          std::fmod(
            t * (0.48f + 0.06f * static_cast<float>(bar.family)) + Hash01(static_cast<uint32_t>(bi) * 97u + 19u), 1.32f)
          - 0.16f;
        const float halfLen = 0.09f + 0.08f * E;
        const float u0 = std::clamp(phase - halfLen, 0.f, 1.f);
        const float u1 = std::clamp(phase + halfLen, 0.f, 1.f);
        if (u1 - u0 <= 0.01f)
          continue;
        const float sx0 = cx + (bar.x1 + (bar.x2 - bar.x1) * u0) * R;
        const float sy0 = cy + (bar.y1 + (bar.y2 - bar.y1) * u0) * R;
        const float sx1 = cx + (bar.x1 + (bar.x2 - bar.x1) * u1) * R;
        const float sy1 = cy + (bar.y1 + (bar.y2 - bar.y1) * u1) * R;
        auto& dst = ((bar.family & 1) == 0) ? mScratch.tealTrainSegs : mScratch.goldTrainSegs;
        dst.push_back(sx0);
        dst.push_back(sy0);
        dst.push_back(sx1);
        dst.push_back(sy1);
      }
      if (!mScratch.tealTrainSegs.empty())
      {
        const IBlend add(EBlend::Add, std::min(0.50f, 0.50f * trainAmp));
        BatchLines(g, WithA(detail::kPenTealBright, 0.85f), 1.55f, mScratch.tealTrainSegs.data(),
                   static_cast<int>(mScratch.tealTrainSegs.size() / 4), &add);
      }
      if (!mScratch.goldTrainSegs.empty())
      {
        const IBlend add(EBlend::Add, std::min(0.46f, 0.46f * trainAmp));
        BatchLines(g, WithA(detail::kPenGoldStar, 0.82f), 1.40f, mScratch.goldTrainSegs.data(),
                   static_cast<int>(mScratch.goldTrainSegs.size() / 4), &add);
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
      const IBlend add(EBlend::Add, std::min(0.52f, (0.24f + 0.28f * E + 0.22f * P) * wake));
      g.PathStroke(WithA(detail::kPenTealBright, 0.85f), 1.35f, RoundStroke(), &add);
    }

    // 4. 10-point geodesic pick shockwaves + soft hollow radial aurora,
    // rendered per onset slot so each pick fades smoothly to 0 and overlapping
    // picks keep independent ages and brightnesses.
    for (int slot = 0; slot < kOnsetSlots; ++slot)
    {
      const float age = m.onsetAge[slot];
      const float fade = maple::PenroseWaveEnv(age);
      if (fade <= 0.002f)
        continue;

      const float u = age / maple::kPenroseWaveDur;
      const float uEase = 1.f - (1.f - u) * (1.f - u);
      const float rWave = R * (0.23f + 0.83f * uEase);

      const IBlend auroraAdd(EBlend::Add, std::min(0.45f, 0.45f * fade));
      g.DrawCircle(WithA(detail::kPenTealRim, 0.22f * fade), cx, cy, rWave, &auroraAdd, 8.f);
      g.DrawCircle(WithA(detail::kPenTealBright, 0.44f * fade), cx, cy, rWave, &auroraAdd, 1.4f);

      mScratch.waveSegs.clear();
      mScratch.waveDots.clear();
      const float boltLen = R * 0.16f * Smoothstep(0.f, 0.25f, fade);
      const float rTail = std::max(R * 0.22f, rWave - boltLen);
      const float rMid = 0.5f * (rTail + rWave);
      const float dotRad = (1.8f + 1.6f * fade) * Smoothstep(0.f, 0.25f, fade);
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
        mScratch.waveSegs.push_back(x0);
        mScratch.waveSegs.push_back(y0);
        mScratch.waveSegs.push_back(xm);
        mScratch.waveSegs.push_back(ym);
        mScratch.waveSegs.push_back(xm);
        mScratch.waveSegs.push_back(ym);
        mScratch.waveSegs.push_back(x1);
        mScratch.waveSegs.push_back(y1);
        mScratch.waveDots.push_back(x1);
        mScratch.waveDots.push_back(y1);
        mScratch.waveDots.push_back(dotRad);
      }

      const IBlend boltAdd(EBlend::Add, std::min(0.70f, 0.70f * fade));
      BatchLines(g, WithA(detail::kPenTealBright, 0.50f), 2.4f, mScratch.waveSegs.data(),
                 static_cast<int>(mScratch.waveSegs.size() / 4), &boltAdd);
      BatchLines(g, WithA(detail::kPenGoldStar, 0.88f), 1.25f, mScratch.waveSegs.data(),
                 static_cast<int>(mScratch.waveSegs.size() / 4), &boltAdd);
      BatchDots(g, WithA(detail::kPenGoldStar, 0.90f), mScratch.waveDots.data(),
                static_cast<int>(mScratch.waveDots.size() / 3), &boltAdd);
    }

    // 5. Draw the sculpted dark-grounded {10/3} decagram core ONCE on top.
    // Converges smoothly to the exact static core as wake -> 0 (zero jump at silence).
    const float coreBreath = 1.f + (0.04f * E + 0.05f * P) * wake;
    const float coreHeat = std::min(1.f, (0.35f + 0.65f * E) * wake + 0.45f * P * wake);
    const float coreRot = 0.14f * std::sin(t * 0.72f) * wake;
    detail::DrawPenroseDecagramCore(g, cx, cy, R, hero, !hero, 1.f, coreBreath, coreHeat, coreRot);
  }

  void DropLayers() override
  {
    mFull.Reset();
    mBody.Reset();
  }

private:
  MapleArtPaint mPaint;
  ArtLayer mFull;
  ArtLayer mBody;
  detail::PenroseScratch mScratch;
};
} // namespace volumart::art
