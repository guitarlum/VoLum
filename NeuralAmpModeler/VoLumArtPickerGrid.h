#pragma once

// Pure scrollable grid geometry for the custom-amp Builder art picker.
//
// Keeps the 3-column swatch grid clipped and scrollable once custom-amp art
// styles grow past two visible rows, without touching IGraphics/IControl so it
// can be unit-tested headlessly (mirrors VoLumAmpListScroll.h / VoLumScroll.h).

#include "VoLumScroll.h"

#include <algorithm>

namespace volum
{
namespace artpicker
{

inline constexpr int kCols = 3;
inline constexpr float kGap = 8.f;
inline constexpr float kViewH = 150.f;
inline constexpr float kMinClickableH = 14.f;

inline int RowCount(int count, int cols = kCols)
{
  if (count <= 0 || cols <= 0)
    return 0;
  return (count + cols - 1) / cols;
}

inline float TileHeight(float viewH = kViewH, float gap = kGap)
{
  return (viewH - gap) * 0.5f;
}

inline float RowStride(float viewH = kViewH, float gap = kGap)
{
  return TileHeight(viewH, gap) + gap;
}

inline float ContentHeight(int count, int cols = kCols, float viewH = kViewH, float gap = kGap)
{
  const int rows = RowCount(count, cols);
  if (rows <= 0)
    return 0.f;
  const float th = TileHeight(viewH, gap);
  return static_cast<float>(rows) * th + static_cast<float>(rows - 1) * gap;
}

inline bool Scrollable(int count, int cols = kCols, float viewH = kViewH, float gap = kGap)
{
  return scroll::Scrollable(ContentHeight(count, cols, viewH, gap), viewH);
}

inline float MaxScroll(int count, int cols = kCols, float viewH = kViewH, float gap = kGap)
{
  return std::max(0.f, ContentHeight(count, cols, viewH, gap) - viewH);
}

inline float ContentWidth(float areaW, bool scrollable)
{
  return scrollable ? std::max(0.f, areaW - scroll::kScrollbarW - scroll::kScrollGutter) : areaW;
}

inline float TileWidth(float contentW, int cols = kCols, float gap = kGap)
{
  if (cols <= 0)
    return 0.f;
  return (contentW - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
}

struct TileBox
{
  float L = 0.f;
  float T = 0.f;
  float R = 0.f;
  float B = 0.f;
};

inline TileBox TileRect(int idx, float areaL, float areaT, float areaW, float scroll, int count, int cols = kCols,
                        float viewH = kViewH, float gap = kGap)
{
  const bool scrollable = Scrollable(count, cols, viewH, gap);
  const float cw = ContentWidth(areaW, scrollable);
  const float tw = TileWidth(cw, cols, gap);
  const float th = TileHeight(viewH, gap);
  const int col = idx % cols;
  const int row = idx / cols;
  const float l = areaL + static_cast<float>(col) * (tw + gap);
  const float t = areaT + static_cast<float>(row) * (th + gap) - scroll;
  return {l, t, l + tw, t + th};
}

// Clamped clickable box within the viewport. Returns false if the tile is
// scrolled outside the viewport (or only a tiny sliver remains).
inline bool ClippedHitBox(const TileBox& tile, float viewT, float viewB, TileBox& out)
{
  const float t = std::max(tile.T, viewT);
  const float b = std::min(tile.B, viewB);
  if (b - t < kMinClickableH)
    return false;
  out = {tile.L, t, tile.R, b};
  return true;
}

// Scroll offset that keeps `selectedIdx`'s row fully inside the viewport.
inline float ScrollToRevealTile(float curScroll, int selectedIdx, int count, int cols = kCols, float viewH = kViewH,
                                float gap = kGap)
{
  if (count <= 0 || cols <= 0)
    return 0.f;
  const int idx = std::clamp(selectedIdx, 0, count - 1);
  const int row = idx / cols;
  const float th = TileHeight(viewH, gap);
  const float itemTop = static_cast<float>(row) * (th + gap);
  const float itemBot = itemTop + th;
  return scroll::ScrollToReveal(curScroll, itemTop, itemBot, viewH, MaxScroll(count, cols, viewH, gap));
}

// Column-preserving keyboard stepping across a `cols`-column grid whose final
// row may be incomplete. Horizontal arrows wrap linearly across all `count`
// tiles; vertical arrows stay in the same column and wrap between row 0 and
// the bottom-most row that actually contains that column.
inline int StepTile(int current, int count, int dCol, int dRow, int cols = kCols)
{
  if (count <= 0 || cols <= 0)
    return 0;
  int idx = ((current % count) + count) % count;
  if (dCol != 0)
    return ((idx + dCol) % count + count) % count;
  if (dRow < 0)
  {
    if (idx >= cols)
      return idx - cols;
    const int col = idx % cols;
    const int lastRow = (count - 1) / cols;
    int cand = lastRow * cols + col;
    if (cand >= count)
      cand -= cols;
    return std::max(0, cand);
  }
  if (dRow > 0)
  {
    if (idx + cols < count)
      return idx + cols;
    return idx % cols;
  }
  return idx;
}

} // namespace artpicker
} // namespace volum
