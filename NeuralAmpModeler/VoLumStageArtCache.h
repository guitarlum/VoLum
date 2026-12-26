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

// Cache key for one PLAY footswitch pedal motif layer. Captures every visual
// input that affects the cached well+motif pixels: effect slot, dimmed (!on),
// hover wash (hovered && !on), enclosing pixel-aligned rect, and backing scale.
struct StompLayerKey
{
  int stompIndex = -1;
  bool dimmed = false;
  bool hoverWash = false;
  int pixelL = 0;
  int pixelT = 0;
  int pixelR = 0;
  int pixelB = 0;
  int scaleMilli = 0;

  bool operator==(const StompLayerKey& o) const
  {
    return stompIndex == o.stompIndex && dimmed == o.dimmed && hoverWash == o.hoverWash && pixelL == o.pixelL
           && pixelT == o.pixelT && pixelR == o.pixelR && pixelB == o.pixelB && scaleMilli == o.scaleMilli;
  }
  bool operator!=(const StompLayerKey& o) const { return !(*this == o); }
};

inline StompLayerKey MakeStompLayerKey(int stompIndex, bool dimmed, bool hoverWash, float motifL, float motifT,
                                       float motifR, float motifB, float backingScale)
{
  StompLayerKey key;
  const float s = std::max(backingScale, 1e-3f);
  key.stompIndex = stompIndex;
  key.dimmed = dimmed;
  key.hoverWash = hoverWash;
  key.pixelL = static_cast<int>(std::floor(motifL * s));
  key.pixelT = static_cast<int>(std::floor(motifT * s));
  key.pixelR = static_cast<int>(std::ceil(motifR * s));
  key.pixelB = static_cast<int>(std::ceil(motifB * s));
  key.scaleMilli = static_cast<int>(std::lround(s * 1000.f));
  return key;
}

inline bool StompLayerMatches(const StompLayerKey& cached, const StompLayerKey& wanted)
{
  return cached.scaleMilli > 0 && cached.pixelR > cached.pixelL && cached.pixelB > cached.pixelT && cached == wanted;
}

// Cache key for one Custom-Amp Builder art gallery tile layer. Position-independent
// vertically so scrolling never rebuilds cached tiles, while preserving the column's
// horizontal subpixel phase (subXMilli) and invalidating on style, tile size, or DPI.
struct CustomArtTileKey
{
  int style = -1;
  int pixelW = 0;
  int pixelH = 0;
  int subXMilli = 0;
  int scaleMilli = 0;

  bool operator==(const CustomArtTileKey& o) const
  {
    return style == o.style && pixelW == o.pixelW && pixelH == o.pixelH && subXMilli == o.subXMilli
           && scaleMilli == o.scaleMilli;
  }
  bool operator!=(const CustomArtTileKey& o) const { return !(*this == o); }
};

inline CustomArtTileKey MakeCustomArtTileKey(int style, float swatchL, float swatchW, float swatchH, float backingScale)
{
  CustomArtTileKey key;
  const float s = std::max(backingScale, 1e-3f);
  const float fracX = (swatchL * s) - std::floor(swatchL * s);
  key.style = style;
  key.subXMilli = static_cast<int>(std::lround(fracX * 1000.f));
  key.pixelW = static_cast<int>(std::ceil(fracX + swatchW * s));
  key.pixelH = static_cast<int>(std::ceil(swatchH * s));
  key.scaleMilli = static_cast<int>(std::lround(s * 1000.f));
  return key;
}

inline bool CustomArtTileMatches(const CustomArtTileKey& cached, const CustomArtTileKey& wanted)
{
  return cached.scaleMilli > 0 && cached.pixelW > 0 && cached.pixelH > 0 && cached == wanted;
}

} // namespace volum
