#pragma once

// Small line icons shared by BUILD's star map and signal line, all drawn from paths so
// they stay crisp at any window size.

#include "VoLumColorHelpers.h"

#include <algorithm>

namespace volum::glyph
{

inline IStrokeOptions RoundStroke()
{
  IStrokeOptions s;
  s.mCapOption = ELineCap::Round;
  s.mJoinOption = ELineJoin::Round;
  return s;
}

// Padlock: closed shackle when locked, swung open when not.
inline void DrawLock(IGraphics& g, const IRECT& r, bool locked, bool hovered)
{
  const float cx = r.MW();
  const float cy = r.MH();
  // Keep the unlocked rest state opaque so shackle/body overlaps do not double-composite into speckles.
  const IColor unlockedRest(255, 150, 140, 124);
  const IColor col = locked ? (hovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD)
                            : (hovered ? VoLumColors::TEXT_BRIGHT : unlockedRest);
  const float bodyW = r.W() * 0.58f;
  const float bodyH = r.H() * 0.38f;
  const float stroke = std::max(1.4f, r.W() * 0.12f);
  const float rise = r.H() * 0.34f;
  const float bodyTop = cy - (bodyH + rise) * 0.5f + rise;
  const IRECT body(cx - bodyW * 0.5f, bodyTop, cx + bodyW * 0.5f, bodyTop + bodyH);
  g.FillRoundRect(col, body, std::min(2.f, bodyW * 0.12f));

  g.PathClear();
  if (locked)
  {
    const float left = body.L + bodyW * 0.18f;
    const float right = body.R - bodyW * 0.18f;
    const float shoulder = bodyTop - rise * 0.4f;
    const float top = bodyTop - rise * 1.12f;
    g.PathMoveTo(left, bodyTop + 0.4f);
    g.PathLineTo(left, shoulder);
    g.PathCubicBezierTo(left, top, right, top, right, shoulder);
    g.PathLineTo(right, bodyTop + 0.4f);
  }
  else
  {
    // Right-hinged open shackle: attached to the body, then swinging up-left.
    const float hingeX = body.R - bodyW * 0.18f;
    const float looseX = body.L + bodyW * 0.10f;
    const float top = bodyTop - rise * 1.16f;
    g.PathMoveTo(hingeX, bodyTop + 0.4f);
    g.PathLineTo(hingeX, bodyTop - rise * 0.45f);
    g.PathCubicBezierTo(hingeX - bodyW * 0.04f, top, looseX + bodyW * 0.34f, top, looseX, bodyTop - rise * 0.54f);
  }
  g.PathStroke(col, stroke, RoundStroke(), nullptr);
}

// Down arrow: store the locked section into the current amp.
inline void DrawStore(IGraphics& g, const IRECT& r, bool hovered)
{
  const float cx = r.MW();
  const float cy = r.MH();
  if (hovered)
    g.FillCircle(VoLumColors::TEAL.WithOpacity(0.18f), cx, cy, r.W() * 0.5f);
  const float half = r.W() * 0.24f;
  const float tip = cy + r.H() * 0.28f;
  g.PathClear();
  g.PathMoveTo(cx, cy - r.H() * 0.30f);
  g.PathLineTo(cx, tip);
  g.PathMoveTo(cx - half, tip - half);
  g.PathLineTo(cx, tip);
  g.PathLineTo(cx + half, tip - half);
  g.PathStroke(hovered ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL, hovered ? 2.2f : 1.8f, RoundStroke(), nullptr);
}

// A diagonal pencil: two parallel body lines, an end cap and a nib at the bottom left.
inline void DrawPen(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float cx = r.MW(), cy = r.MH();
  constexpr float t = 1.4f;
  g.DrawLine(col, cx - 5.f, cy + 4.f, cx + 3.f, cy - 4.f, nullptr, t);
  g.DrawLine(col, cx - 2.f, cy + 6.f, cx + 5.f, cy - 1.f, nullptr, t);
  g.DrawLine(col, cx + 3.f, cy - 4.f, cx + 5.f, cy - 1.f, nullptr, t);
  g.DrawLine(col, cx - 5.f, cy + 4.f, cx - 6.f, cy + 7.f, nullptr, t);
  g.DrawLine(col, cx - 2.f, cy + 6.f, cx - 6.f, cy + 7.f, nullptr, t);
}

inline void DrawBin(IGraphics& g, const IRECT& r, const IColor& col)
{
  const float cx = r.MW(), cy = r.MH();
  g.DrawRect(col, IRECT(cx - 5.f, cy - 3.f, cx + 5.f, cy + 6.f), nullptr, 1.3f);
  g.DrawLine(col, cx - 7.f, cy - 3.f, cx + 7.f, cy - 3.f, nullptr, 1.3f); // lid
  g.DrawLine(col, cx - 2.f, cy - 6.f, cx + 2.f, cy - 6.f, nullptr, 1.3f); // handle
}

// Two amps side by side; filled when Dual Amp runs.
inline void DrawDualAmps(IGraphics& g, const IRECT& r, const IColor& col, bool active)
{
  const IRECT ink = r.GetCentredInside(18.f, 12.f);
  for (int i = 0; i < 2; ++i)
  {
    const float l = ink.L + static_cast<float>(i) * 10.f;
    const IRECT amp(l, ink.T, l + 8.f, ink.B);
    if (active)
      g.FillRect(col.WithOpacity(0.35f), amp);
    g.DrawRect(col, amp, nullptr, 1.3f);
    g.FillCircle(col, amp.MW(), amp.MH() + 1.f, 1.8f);
  }
}

} // namespace volum::glyph
