#pragma once

#include "VoLumColorHelpers.h"
#include "VoLumDialTone.h"
#include "VoLumFractalArt.h"

namespace volum::dial
{
// BUILD's 78/123 px glass needs fewer samples than the full PLAY artwork.
// Bound first-visit path counts as well as caching the finished portrait.
inline void ReceiverPortrait(IGraphics& g, const IRECT& r, int art)
{
  switch (art)
  {
    case 2: // Brunetti: same seeded fronds and tip colours, without 26,000 overlapping circles.
      volumart::Bloom(g, r.MW(), r.T + r.H() * .86f, r.H() * .8f, volumart::kTeal, .13f);
      for (int pass : {0, 2})
      {
        auto fern = volumart::art::BrunettiFernAt(r, pass);
        fern.n = pass == 0 ? 220 : 800;
        volumart::art::DrawBrunettiFernBand(g, r, fern, -1);
      }
      break;
    case 11: // Sebago: the same Clifford orbit in the station's lighter point style.
      volumart::Bloom(g, r.MW(), r.MH(), r.H() * .5f, volumart::kTeal, .16f);
      DrawSidebarMiniFractal(g, r, art, VoLumColors::TEAL, VoLumColors::GOLD);
      break;
    case 9: // OD120, ORS100 and SLO100: halve the escape-time grid on each axis.
    case 10:
    case 12:
      g.PathTransformSave();
      g.PathTransformMatrix(IMatrix(2., 0., 0., 2., r.L, r.T));
      DrawHeroFractalArt(g, IRECT(0, 0, r.W() / 2, r.H() / 2), art);
      g.PathTransformRestore();
      break;
    default: DrawHeroFractalArt(g, r, art); break;
  }
}

inline void ReceiverCase(IGraphics& g)
{
  const IRECT cabinet(10, 150, 890, 315);
  FillVGradient(g, cabinet, IColor(255, 45, 36, 33), IColor(255, 20, 17, 22));
  g.DrawRect(VoLumColors::GOLD_DIM, cabinet);
  for (int side : {-1, 1})
  {
    for (int i = 0; i < 4; ++i)
    {
      const float x = 450 + side * (176 + 2 * i);
      g.DrawLine(VoLumColors::GOLD_DIM, x, 153 + 5 * i, x, 312 - 5 * i);
    }
    for (float y : {153.f, 278.f, 312.f})
      g.DrawLine(VoLumColors::GOLD_DIM.WithOpacity(.45f), 450 + side * 436, y, 450 + side * 182, y);
  }
  g.DrawText(IText(11, VoLumColors::GOLD, "Josefin-Bold"), "CHANNEL", IRECT(16, 281, 70, 309));
}

// A stepped proscenium cut into the art itself. A rectangular image can be
// cached with its surround without a second mask texture or animated shader.
inline void Crown(IGraphics& g, const IRECT& r)
{
  for (int side : {-1, 1})
  {
    const float x = side < 0 ? r.L : r.R;
    auto trace = [&](float inset) {
      g.PathMoveTo(x + side, r.T + 58 + inset);
      for (int j = 0; j < 5; ++j)
      {
        const float xx = x - side * (10.f + j * j * 4 + inset);
        g.PathLineTo(xx, r.T + 58 - j * 11 + inset);
        g.PathLineTo(xx, r.T + 47 - j * 11 + inset);
      }
      g.PathLineTo(r.MW(), r.T + 3 + inset);
    };
    g.PathClear();
    trace(0);
    g.PathLineTo(r.MW(), r.T);
    g.PathLineTo(x, r.T);
    g.PathFill(VoLumColors::HERO_BG);
    for (float offset : {0.f, 3.f})
    {
      g.PathClear();
      trace(offset);
      g.PathStroke(offset ? VoLumColors::GOLD_DIM.WithOpacity(.52f) : VoLumColors::GOLD_DIM, 1);
    }
    for (int j = 0; j < 5; ++j)
    {
      const float y = r.B - 3.f - j * 4;
      g.DrawLine(VoLumColors::GOLD_DIM, x, y, x - side * (40 - 7 * j), y);
    }
  }
}

inline void Keytop(IGraphics& g, const IRECT& r, const char* label, bool selected, bool hover, bool enabled = true,
                   bool copper = false)
{
  const auto style = VoLumSelectionStyle::Brass;
  const auto light = copper ? VoLumColors::AMBER : VoLumColors::GOLD;
  FillVGradient(g, r, IColor(255, 55, 49, 47), VoLumColors::HERO_BG);
  DrawVoLumSelection(g, r, selected, enabled && hover, style);
  g.FillRect(selected ? light : VoLumColors::GOLD_DIM.WithOpacity(.32f), r.GetFromBottom(3));
  const auto ink = enabled ? SelectionInkColor(style, selected) : VoLumColors::CREAM_DIM.WithOpacity(.5f);
  const IText text(12.5f, selected && copper ? light : ink, "Josefin-Bold");
  g.DrawText(text, FitTextToWidth(g, text, label, r.W() - 4).c_str(), r.GetReducedFromBottom(2));
}

inline void GaugeScale(IGraphics& g, const IRECT& r)
{
  const float x = r.MW(), y = r.B - 35, radius = std::min(64.f, r.W() * .5f - 4);
  g.PathClear();
  g.PathMoveTo(x, y);
  for (int i = -15; i <= 15; ++i)
  {
    const float a = i * .07854f;
    g.PathLineTo(x + radius * std::sin(a), y - radius * std::cos(a));
  }
  g.PathFill(
    IPattern::CreateRadialGradient(x, y, radius, {{IColor(0, 0, 0, 0), 0.f}, {IColor(92, 223, 154, 64), 1.f}}));
  for (float d : {0.f, 4.f, 18.f})
    g.DrawArc(VoLumColors::GOLD_DIM, x, y, radius - d, -68, 68);
  for (int i = 0; i <= 30; ++i)
  {
    const float a = (i - 15) * .07854f;
    const float l = (i % 5 == 0) ? radius - 17 : radius - 10;
    g.DrawLine(i % 5 == 0 ? VoLumColors::GOLD : VoLumColors::GOLD_DIM, x + l * std::sin(a), y - l * std::cos(a),
               x + (radius - 5) * std::sin(a), y - (radius - 5) * std::cos(a));
  }
  for (int side : {-1, 1})
  {
    g.DrawLine(VoLumColors::GOLD_DIM, x + side * 8, y - 3, x + side * radius * .924f, y - radius * .383f);
    for (int j = 0; j < 3; ++j)
      g.DrawLine(VoLumColors::GOLD_DIM, x + side * 10, y - 4 + j * 4, x + side * (radius - j * 9), y - 4 + j * 4);
  }
}

inline void GaugeNeedle(IGraphics& g, const IRECT& r, float value, IColor accent)
{
  const float x = r.MW(), y = r.B - 35, radius = std::min(64.f, r.W() * .5f - 4);
  const float a = (value - .5f) * 2.3562f;
  const float tipX = x + (radius - 5) * std::sin(a), tipY = y - (radius - 5) * std::cos(a);
  g.DrawLine(accent.WithOpacity(.25f), x, y, tipX, tipY, nullptr, 5);
  g.DrawLine(accent, x, y, tipX, tipY, nullptr, 1.8f);
  g.FillCircle(VoLumColors::HERO_BG, x, y, 7);
  g.DrawCircle(accent, x, y, 6);
  g.FillCircle(accent, x, y, 3);
}

inline void Drawbar(IGraphics& g, const IRECT& r, float value, IColor accent)
{
  const float x = r.MW(), y = r.B - 31 - value * 38;
  if (r.W() > 90)
  {
    const IText scale(10, VoLumColors::CREAM_DIM, "Josefin-Bold");
    for (int i = 0; i <= 2; ++i)
    {
      const float py = r.B - 69 + 19 * i;
      g.DrawText(scale, i == 0 ? "0" : i == 1 ? "-50" : "-100", IRECT(r.L + 5, py - 8, x - 16, py + 8));
      g.DrawLine(VoLumColors::GOLD_DIM.WithOpacity(.6f), x + 16, py, r.R - 8, py);
    }
  }
  g.FillRoundRect(VoLumColors::HERO_BG, IRECT(x - 3, r.T + 20, x + 3, r.B - 25), 3);
  for (int i = -2; i <= 2; ++i)
    for (int side : {-1, 1})
      g.DrawLine(VoLumColors::GOLD_DIM, x + side * 5, r.MH() - 2.5f + i * 9.5f, x + side * (i ? 10 : 15),
                 r.MH() - 2.5f + i * 9.5f);
  g.DrawLine(accent, x, r.B - 31, x, y, nullptr, 2);
  const IRECT cap(x - 12, y - 5, x + 12, y + 5);
  FillVGradient(g, cap, IColor(255, 127, 103, 70), VoLumColors::HERO_BG);
  g.DrawRoundRect(accent, cap, 2);
  g.DrawLine(accent, x - 9, y, x + 9, y);
}
} // namespace volum::dial
