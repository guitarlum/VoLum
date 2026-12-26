#pragma once

#include "VoLumColorHelpers.h"
#include "VoLumDialTone.h"
#include "VoLumFractalArt.h"

namespace volum::dial
{
inline void DrawBands(IGraphics& g)
{
  for (const auto& band : kBands)
  {
    const float l = StationRect(band.first).L + 4, r = StationRect(band.last).R - 4;
    const IText font(11, VoLumColors::GOLD, "Josefin-Bold");
    IRECT measured;
    g.MeasureText(font, band.label, measured);
    const float half = measured.W() / 2 + 6, mid = (l + r) / 2;
    if (l < mid - half)
    {
      g.DrawLine(VoLumColors::FRAME, l, 65, mid - half, 65);
      g.DrawLine(VoLumColors::FRAME, mid + half, 65, r, 65);
    }
    g.DrawText(font, band.label, IRECT(l, 56, r, 74));
  }
}

inline void DrawNeedle(IGraphics& g, float x)
{
  g.DrawLine(VoLumColors::GOLD.WithOpacity(.3f), x, 78, x, 143, nullptr, 3.f);
  g.DrawLine(VoLumColors::GOLD, x, 78, x, 143, nullptr, 1.25f);
  DrawDiamond(g, x, 78, 3, VoLumColors::GOLD);
  DrawDiamond(g, x, 140, 4, VoLumColors::GOLD);
}

inline void DrawShelfActions(IGraphics& g, const IRECT& cell)
{
  const auto color = VoLumColors::CREAM_DIM;
  const float y = cell.MH(), pen = cell.R - 36, bin = cell.R - 12;
  g.DrawLine(color, pen - 5, y + 2, pen + 3, y - 6, nullptr, 1.4f);
  g.DrawLine(color, pen - 2, y + 5, pen + 6, y - 3, nullptr, 1.4f);
  g.DrawLine(color, pen + 3, y - 6, pen + 6, y - 3, nullptr, 1.4f);
  g.DrawLine(color, pen - 5, y + 2, pen - 6, y + 7, nullptr, 1.4f);
  g.DrawLine(color, pen - 2, y + 5, pen - 6, y + 7, nullptr, 1.4f);
  g.DrawRect(color, IRECT(bin - 5, y - 3, bin + 5, y + 6), nullptr, 1.3f);
  g.DrawLine(color, bin - 7, y - 3, bin + 7, y - 3, nullptr, 1.3f);
  g.DrawLine(color, bin - 2, y - 6, bin + 2, y - 6, nullptr, 1.3f);
}

// A single cached face sits above the normal hero only while the pointer
// is on a station. No rig callback, parameter, timer or file access.
struct StationPreview
{
  ILayerPtr art;
  int cached = -1;
  void Draw(IGraphics& g, IControl* owner, int index, bool support)
  {
    const auto& station = kStations[index];
    const IRECT panel(10, 155, 376, 325);
    const IRECT picture(16, 178, 370, 280);
    const IColor accent = support ? VoLumColors::TEAL : VoLumColors::GOLD;
    g.FillRect(VoLumColors::HERO_BG, panel);
    g.DrawRect(accent, panel);
    if (cached != index || !g.CheckLayer(art))
    {
      g.StartLayer(owner, picture);
      DrawHeroFractalArt(g, picture, FractalCaseForAmp(station.amp));
      art = g.EndLayer();
      cached = index;
    }
    if (art)
      g.DrawFittedLayer(art, picture, nullptr);
    const IText caption(11, accent, "Josefin-Bold", EAlign::Near);
    g.DrawText(caption, support ? "PREVIEW   /   SUPPORT" : "PREVIEW   /   MAIN", IRECT(22, 158, 242, 178));
    for (const auto& band : kBands)
      if (index >= band.first && index <= band.last)
        g.DrawText(IText(11, accent, "Josefin-Bold", EAlign::Far), band.label, IRECT(244, 158, 364, 178));
    g.DrawText(IText(17, accent, "Josefin-Bold"), kAmps[station.amp].folderName, IRECT(18, 281, 368, 305));
    g.DrawText(IText(12, VoLumColors::CREAM, "Josefin-Sans"), station.voice, IRECT(18, 304, 368, 322));
    DrawCornerAccent(g, panel.L + 6, panel.B - 6, 11, false, true, accent);
    DrawCornerAccent(g, panel.R - 6, panel.B - 6, 11, true, true, accent);
  }
};
} // namespace volum::dial
