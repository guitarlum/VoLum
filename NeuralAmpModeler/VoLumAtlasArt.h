#pragma once

// What BUILD's star map draws from memory: the sky and the amps' pictures. Everything here
// is painted once and kept as a layer, so browsing only moves finished pictures around.
//
// Starting or ending a layer resets the clip region: fetch what a frame needs before the
// first clip is set.

#include "VoLumAtlasCustom.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"

#include <algorithm>
#include <array>
#include <functional>

namespace volum::atlas
{

class ArtLayers
{
public:
  // The backing scale changed: paint everything again at the new resolution.
  void Drop()
  {
    for (auto& layer : mSky)
      layer = nullptr;
    mDust = nullptr;
    mCurtain = nullptr;
    for (auto& set : mFactory)
      for (auto& layer : set)
        layer = nullptr;
    for (auto& set : mCustom)
      for (auto& layer : set)
        layer = nullptr;
    mWarmNext = 0;
  }

  ILayerPtr& Sky(IGraphics& g, IControl* owner, bool custom)
  {
    ILayerPtr& layer = mSky[custom ? 1 : 0];
    if (!g.CheckLayer(layer))
    {
      g.StartLayer(owner, owner->GetRECT());
      DrawSky(g, owner->GetRECT(), custom);
      layer = g.EndLayer();
    }
    return layer;
  }

  // The far stars of the custom sky on their own, so they can drift behind it. No star
  // crosses the edge: two copies side by side have no seam.
  ILayerPtr& Dust(IGraphics& g, IControl* owner)
  {
    if (!g.CheckLayer(mDust))
    {
      g.StartLayer(owner, owner->GetRECT());
      DrawDust(g, owner->GetRECT().GetPadded(-2.f));
      mDust = g.EndLayer();
    }
    return mDust;
  }

  // The left edge of the custom sky without its stars, thinning out to the right: a star that
  // pans away fades behind it instead of running into the Add amp ring.
  ILayerPtr& Curtain(IGraphics& g, IControl* owner)
  {
    if (!g.CheckLayer(mCurtain))
    {
      const IRECT all = owner->GetRECT();
      ILayerPtr& sky = Sky(g, owner, true);
      constexpr int kSteps = 8;
      const float edge = kSkyL - 20.f;
      g.StartLayer(owner, CurtainBox(all));
      for (int i = 0; i <= kSteps; ++i)
      {
        const IBlend thin(EBlend::Default, 1.f - static_cast<float>(i) / static_cast<float>(kSteps + 1));
        const float l = i == 0 ? all.L : edge + static_cast<float>(i - 1) * 3.f;
        g.PathClipRegion(IRECT(l, kCustomClipT, i == 0 ? edge : l + 3.f, all.B));
        g.DrawFittedLayer(sky, all, &thin);
      }
      mCurtain = g.EndLayer();
    }
    return mCurtain;
  }
  static IRECT CurtainBox(const IRECT& map) { return IRECT(map.L, kCustomClipT, kSkyL + 4.f, map.B); }

  ILayerPtr& Factory(IGraphics& g, IControl* owner, int amp, bool big)
  {
    ILayerPtr& layer = mFactory[big ? 1 : 0][static_cast<std::size_t>(amp)];
    if (!g.CheckLayer(layer))
      layer = Paint(g, owner, big, [&](const IRECT& r) {
        if (big)
          DrawHeroFractalArt(g, r, FractalCaseForAmp(amp));
        else
          DrawStarGlyph(g, r, amp);
      });
    return layer;
  }

  ILayerPtr& Custom(IGraphics& g, IControl* owner, int art, bool big)
  {
    const int slot = std::clamp(art, 0, volum::custom::kNumCustomArts - 1);
    ILayerPtr& layer = mCustom[big ? 1 : 0][static_cast<std::size_t>(slot)];
    if (!g.CheckLayer(layer))
      layer = Paint(g, owner, big, [&](const IRECT& r) { DrawCustomAmpArt(g, r, slot); });
    return layer;
  }

  // What is not on screen yet is prepared one picture per frame after opening, so neither the
  // first visit to an amp nor the first look at the user's own amps stalls.
  bool Warm(bool customs) const { return mWarmNext >= (customs ? kWarmAll : kFactoryCount); }
  void WarmOne(IGraphics& g, IControl* owner, bool customs)
  {
    if (Warm(customs))
      return;
    const int step = mWarmNext++ - kFactoryCount;
    if (step < 0)
      Factory(g, owner, step + kFactoryCount, true);
    else if (step < volum::custom::kNumCustomArts * 2)
      Custom(g, owner, step / 2, step % 2 == 1);
    else if (step == volum::custom::kNumCustomArts * 2)
      Curtain(g, owner);
    else
      Dust(g, owner);
  }

private:
  // PLAY's rail glyph in PLAY's inks, so one amp looks the same in both views. The glyphs
  // are drawn for a small icon with some strokes in fixed pixels: scale, do not redraw.
  static void DrawStarGlyph(IGraphics& g, const IRECT& r, int amp)
  {
    constexpr float kIcon = 24.f;
    const int fractal = FractalCaseForAmp(amp);
    const float grow = fractal == 8 ? 1.3f : 1.65f; // the Levy curve is half as wide again as the rest
    g.PathTransformSave();
    g.PathTransformTranslate(r.MW(), r.MH());
    g.PathTransformScale(grow);
    // Two of the glyphs are drawn nearly clear at their rim and get lost between the other
    // stars. Laying them over themselves lifts exactly the faint parts.
    const int passes = fractal == 10 ? 7 : (fractal == 12 ? 3 : 1); // Julia set, Burning Ship
    for (int pass = 0; pass < passes; ++pass)
      DrawSidebarMiniFractal(g, IRECT(-kIcon * 0.5f, -kIcon * 0.5f, kIcon * 0.5f, kIcon * 0.5f), fractal,
                             IColor(235, 120, 210, 220), IColor(135, 100, 180, 200));
    g.PathTransformRestore();
  }

  // The big pictures fade out at the rim, so they float in the sky instead of sitting in a box.
  static ILayerPtr Paint(IGraphics& g, IControl* owner, bool big, const std::function<void(const IRECT&)>& draw)
  {
    const float size = big ? kChosenArt : kStarArt;
    const IRECT at = owner->GetRECT();
    const IRECT r(at.L, at.T, at.L + size, at.T + size);
    g.StartLayer(owner, r);
    draw(r);
    if (!big)
      return g.EndLayer();
    const IBlend keep(EBlend::DstIn, 1.f);
    g.PathRect(r.GetPadded(1.f));
    g.PathFill(IPattern::CreateRadialGradient(
                 r.MW(), r.MH(), size * 0.5f, {{COLOR_WHITE, 0.f}, {COLOR_WHITE, 0.62f}, {COLOR_TRANSPARENT, 1.f}}),
               {}, &keep);
    return g.EndLayer();
  }
  static void DrawDust(IGraphics& g, const IRECT& r)
  {
    unsigned seed = 4242u;
    const auto next = [&seed] {
      seed = seed * 1664525u + 1013904223u;
      return static_cast<float>(seed >> 8) / 16777216.f;
    };
    for (int i = 0; i < 230; ++i)
    {
      const float x = r.L + next() * r.W();
      const float y = r.T + next() * r.H();
      const float size = next();
      g.FillCircle(VoLumColors::CREAM.WithOpacity(0.1f + next() * 0.5f), x, y, 0.35f + size * size * 1.1f);
    }
  }

  static void DrawSky(IGraphics& g, const IRECT& r, bool custom)
  {
    FillVGradient(g, r, IColor(255, 11, 13, 24), IColor(255, 16, 16, 25));
    const auto glow = [&](float x, float y, float radius, const IColor& c) {
      g.PathRect(r);
      g.PathFill(IPattern::CreateRadialGradient(x, y, radius, {{c, 0.f}, {c.WithOpacity(0.f), 1.f}}));
    };
    glow(700.f, 160.f, 520.f, IColor(33, 196, 122, 80));
    glow(120.f, 180.f, 420.f, IColor(26, 91, 196, 196));

    if (custom)
      return;
    DrawDust(g, r);

    const IColor grid(23, 120, 150, 170);
    for (const float u : {0.25f, 0.5f, 0.75f})
      g.DrawLine(grid, r.L + r.W() * u, r.T + 30.f, r.L + r.W() * u, r.B - 26.f);
    for (const float v : {0.33f, 0.66f})
      g.DrawLine(grid, r.L + 30.f, r.T + r.H() * v, r.R - 30.f, r.T + r.H() * v);

    g.DrawLine(VoLumColors::CREAM_DIM.WithOpacity(0.35f), 14.f, 150.f, 14.f, 234.f);

    const float y = 311.f;
    const auto bar = [&](float l, float w, const IColor& from, const IColor& to) {
      const IRECT line(l, y - 1.f, l + w, y + 1.f);
      g.PathRect(line);
      g.PathFill(IPattern::CreateLinearGradient(line.L, y, line.R, y, {{from, 0.f}, {to, 1.f}}));
    };
    const IColor hot(255, 232, 116, 79);
    g.DrawText(VoLumType::Label(10.f, VoLumColors::TEAL, EAlign::Near), "CLEAN", IRECT(34.f, y - 8.f, 90.f, y + 8.f));
    g.DrawText(VoLumType::Label(10.f, hot, EAlign::Far), "HIGH GAIN", IRECT(790.f, y - 8.f, 866.f, y + 8.f));
    bar(78.f, 160.f, VoLumColors::TEAL.WithOpacity(0.55f), VoLumColors::AMBER.WithOpacity(0.5f));
    bar(644.f, 150.f, VoLumColors::AMBER.WithOpacity(0.5f), hot.WithOpacity(0.7f));
  }

  std::array<ILayerPtr, 2> mSky;
  ILayerPtr mDust;
  ILayerPtr mCurtain;
  std::array<std::array<ILayerPtr, kFactoryCount>, 2> mFactory;
  std::array<std::array<ILayerPtr, volum::custom::kNumCustomArts>, 2> mCustom;
  static constexpr int kWarmAll = kFactoryCount + volum::custom::kNumCustomArts * 2 + 2;
  int mWarmNext = 0;
};

} // namespace volum::atlas
