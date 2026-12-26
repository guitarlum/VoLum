#pragma once

// Cache key for a PLAY stage art layer. A layer is a bitmap of one rect, so it
// is only reusable while the art and its pixel size both match: the panel
// changes width between mono and dual, and a bitmap built for one width is
// stretched when blitted into the other.

#include <algorithm>
#include <cmath>

namespace volum
{

struct StageArtKey
{
  int art = -1;
  bool custom = false;
  bool reserved = false;
  int pixelW = 0;
  int pixelH = 0;
};

inline bool operator==(const StageArtKey& a, const StageArtKey& b)
{
  return a.art == b.art && a.custom == b.custom && a.reserved == b.reserved && a.pixelW == b.pixelW
         && a.pixelH == b.pixelH;
}

inline bool operator!=(const StageArtKey& a, const StageArtKey& b)
{
  return !(a == b);
}

// Same rounding as IGraphics::StartLayer: ceil(scale * ceil(logical)), on the
// pixel-aligned rect.
inline StageArtKey MakeStageArtKey(int art, bool custom, float alignedW, float alignedH, float backingScale,
                                   bool reserved = false)
{
  StageArtKey key;
  key.art = art;
  key.custom = custom;
  key.reserved = reserved;
  key.pixelW = static_cast<int>(std::ceil(backingScale * std::ceil(alignedW)));
  key.pixelH = static_cast<int>(std::ceil(backingScale * std::ceil(alignedH)));
  return key;
}

// An empty cache (no layer built yet) never matches.
inline bool StageArtLayerMatches(const StageArtKey& cached, const StageArtKey& wanted)
{
  return cached.pixelW > 0 && cached.pixelH > 0 && cached == wanted;
}

// Picks a whole-integer logical dimension >= minLogical so IGraphics::StartLayer's
// FBO size ceil(scale * ceil(aligned)) equals IGraphicsNanoVG::UpdateLayer's
// glViewport truncation floor(aligned * scale) across standard fractional scales
// (1.0, 1.25, 1.5, 1.75, 2.0, 2.25, 2.5, 3.0, and their dyadic products).
inline int AlignLayerLogicalExtent(float minLogical, float backingScale)
{
  const double s = std::max(static_cast<double>(backingScale), 1e-3);
  const int base = std::max(1, static_cast<int>(std::ceil(static_cast<double>(minLogical))));
  for (int delta = 0; delta <= 16; ++delta)
  {
    const int cand = base + delta;
    const float aligned = static_cast<float>(std::ceil(static_cast<double>(cand) * s) * (1.0 / s));
    const int fbo = static_cast<int>(std::ceil(s * std::ceil(static_cast<double>(aligned))));
    const int vp = static_cast<int>(static_cast<double>(aligned) * s);
    if (fbo == vp && aligned == static_cast<float>(cand))
      return cand;
  }
  return base;
}

// Destination rect for blitting a (0,0)-origin offscreen layer at (originX, originY).
// When fboH == vpH (guaranteed for all standard scales via AlignLayerLogicalExtent),
// topShift is 0 and the rect matches the layer bounds 1:1. On arbitrary non-dyadic
// drag-resize scales where StartLayer's rounded FBO height exceeds UpdateLayer's
// GL viewport height, shifts T up by (fboH - vpH) / scale so the top of the rendered
// viewport aligns with originY with no transparent top row.
struct LayerBlitRect
{
  float L = 0.f;
  float T = 0.f;
  float R = 0.f;
  float B = 0.f;
};

inline LayerBlitRect ComputeLayerBlitRect(float originX, float originY, float layerBoundsW, float layerBoundsH,
                                          int fboW, int fboH, float backingScale)
{
  const double s = std::max(static_cast<double>(backingScale), 1e-3);
  const double invS = 1.0 / s;
  const int vpH = static_cast<int>(static_cast<double>(layerBoundsH) * s);
  const int topPadPx = (fboH > 0) ? std::max(0, fboH - vpH) : 0;
  const float topShift = static_cast<float>(static_cast<double>(topPadPx) * invS);
  const float destW = (fboW > 0) ? static_cast<float>(static_cast<double>(fboW) * invS) : layerBoundsW;
  const float destH = (fboH > 0) ? static_cast<float>(static_cast<double>(fboH) * invS) : layerBoundsH;
  return {originX, originY - topShift, originX + destW, originY - topShift + destH};
}

// Cache key for one PLAY footswitch pedal motif layer. Captures every visual
// input that affects the cached well+motif pixels: effect slot, dimmed (!on),
// hover wash (hovered && !on), enclosing pixel-aligned rect, aligned logical
// layer dimensions, and backing scale.
struct StompLayerKey
{
  int stompIndex = -1;
  bool dimmed = false;
  bool hoverWash = false;
  int pixelL = 0;
  int pixelT = 0;
  int pixelR = 0;
  int pixelB = 0;
  int logicalW = 0;
  int logicalH = 0;
  int scaleMilli = 0;

  bool operator==(const StompLayerKey& o) const
  {
    return stompIndex == o.stompIndex && dimmed == o.dimmed && hoverWash == o.hoverWash && pixelL == o.pixelL
           && pixelT == o.pixelT && pixelR == o.pixelR && pixelB == o.pixelB && logicalW == o.logicalW
           && logicalH == o.logicalH && scaleMilli == o.scaleMilli;
  }
  bool operator!=(const StompLayerKey& o) const { return !(*this == o); }
};

inline StompLayerKey MakeStompLayerKey(int stompIndex, bool dimmed, bool hoverWash, float motifL, float motifT,
                                       float motifR, float motifB, float backingScale)
{
  StompLayerKey key;
  const float s = std::max(backingScale, 1e-3f);
  const float invS = static_cast<float>(1.0 / static_cast<double>(s));
  key.stompIndex = stompIndex;
  key.dimmed = dimmed;
  key.hoverWash = hoverWash;
  key.pixelL = static_cast<int>(std::floor(motifL * s));
  key.pixelT = static_cast<int>(std::floor(motifT * s));
  key.pixelR = static_cast<int>(std::ceil(motifR * s));
  key.pixelB = static_cast<int>(std::ceil(motifB * s));
  const float originX = static_cast<float>(key.pixelL) * invS;
  const float originY = static_cast<float>(key.pixelT) * invS;
  key.logicalW = AlignLayerLogicalExtent(std::max(0.f, motifR - originX), s);
  key.logicalH = AlignLayerLogicalExtent(std::max(0.f, motifB - originY), s);
  key.scaleMilli = static_cast<int>(std::lround(s * 1000.f));
  return key;
}

inline bool StompLayerMatches(const StompLayerKey& cached, const StompLayerKey& wanted)
{
  return cached.scaleMilli > 0 && cached.logicalW > 0 && cached.logicalH > 0 && cached.pixelR > cached.pixelL
         && cached.pixelB > cached.pixelT && cached == wanted;
}

// Cache key for one Custom-Amp Builder art gallery tile layer. Preserves both
// horizontal and vertical subpixel phase (subXMilli, subYMilli) plus aligned
// logical FBO dimensions so integer-pixel blits stay crisp across fractional
// scales (1.25x, 1.5x) while avoiding rebuilds on integer-pixel scroll steps
// and every non-scroll repaint.
struct CustomArtTileKey
{
  int style = -1;
  int pixelW = 0;
  int pixelH = 0;
  int logicalW = 0;
  int logicalH = 0;
  int subXMilli = 0;
  int subYMilli = 0;
  int scaleMilli = 0;

  bool operator==(const CustomArtTileKey& o) const
  {
    return style == o.style && pixelW == o.pixelW && pixelH == o.pixelH && logicalW == o.logicalW
           && logicalH == o.logicalH && subXMilli == o.subXMilli && subYMilli == o.subYMilli
           && scaleMilli == o.scaleMilli;
  }
  bool operator!=(const CustomArtTileKey& o) const { return !(*this == o); }
};

inline CustomArtTileKey MakeCustomArtTileKey(int style, float swatchL, float swatchT, float swatchW, float swatchH,
                                             float backingScale)
{
  CustomArtTileKey key;
  const float s = std::max(backingScale, 1e-3f);
  const float invS = static_cast<float>(1.0 / static_cast<double>(s));
  const float fracX = (swatchL * s) - std::floor(swatchL * s);
  const float fracY = (swatchT * s) - std::floor(swatchT * s);
  key.style = style;
  key.subXMilli = static_cast<int>(std::lround(fracX * 1000.f));
  key.subYMilli = static_cast<int>(std::lround(fracY * 1000.f));
  key.pixelW = static_cast<int>(std::ceil(fracX + swatchW * s));
  key.pixelH = static_cast<int>(std::ceil(fracY + swatchH * s));
  const float dx = static_cast<float>(key.subXMilli) * 0.001f * invS;
  const float dy = static_cast<float>(key.subYMilli) * 0.001f * invS;
  key.logicalW = AlignLayerLogicalExtent(dx + std::max(0.f, swatchW), s);
  key.logicalH = AlignLayerLogicalExtent(dy + std::max(0.f, swatchH), s);
  key.scaleMilli = static_cast<int>(std::lround(s * 1000.f));
  return key;
}

inline bool CustomArtTileMatches(const CustomArtTileKey& cached, const CustomArtTileKey& wanted)
{
  return cached.scaleMilli > 0 && cached.logicalW > 0 && cached.logicalH > 0 && cached.pixelW > 0 && cached.pixelH > 0
         && cached == wanted;
}

} // namespace volum
