#pragma once

// The row above BUILD's star map: pages, KEEP PEDALS, A/B, what a star does right now, and
// the amps in use that are out of sight. Free functions; the map owns their state.

#include "VoLumAtlasPick.h"
#include "VoLumBuildGlyphs.h"
#include "VoLumColorHelpers.h"

#include <string>

namespace volum::atlas
{

inline void DrawMapButton(IGraphics& g, const Box& box, const char* label, bool on, bool hot, bool lock = false)
{
  const IRECT r = box.As<IRECT>();
  if (!on)
  {
    g.FillRoundRect(IColor(255, 21, 21, 29), r, 3.f);
    g.DrawRoundRect(VoLumColors::CORNER.WithOpacity(hot ? 0.7f : 0.34f), r, 3.f);
  }
  else
    g.FillRoundRect(IColor(255, 40, 34, 26), r, 3.f);
  DrawVoLumSelection(g, r, on, hot, VoLumSelectionStyle::Brass, 3.f, 0.f);
  IRECT text = r;
  if (lock)
  {
    glyph::DrawLock(g, IRECT(r.L + 8.f, r.MH() - 7.f, r.L + 22.f, r.MH() + 7.f), on, hot);
    text = r.GetReducedFromLeft(20.f);
  }
  g.DrawText(
    VoLumType::Label(11.5f, on ? VoLumColors::SEL_TEXT : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM)), label,
    text.GetVShifted(1.f));
}

// `previous` is the amp the next click brings back, empty while there is none.
inline void DrawCompareButton(IGraphics& g, const char* previous, const IColor& lane, bool hot)
{
  const bool ready = previous[0] != '\0';
  const IRECT r = (ready ? kCompare : kCompareIdle).As<IRECT>();
  g.FillRoundRect(IColor(255, 21, 21, 29), r, 3.f);
  g.DrawRoundRect(VoLumColors::CORNER.WithOpacity(!ready ? 0.2f : (hot ? 0.7f : 0.34f)), r, 3.f);
  DrawVoLumSelection(g, r, false, hot && ready, VoLumSelectionStyle::Brass, 3.f, 0.f);
  if (!ready)
  {
    g.DrawText(VoLumType::Label(11.5f, VoLumColors::CREAM_DIM.WithOpacity(0.7f)), "A/B", r.GetVShifted(1.f));
    return;
  }
  const IRECT ink = r.GetPadded(-8.f, 0.f, -6.f, 0.f).GetVShifted(1.f);
  g.DrawText(VoLumType::Label(11.5f, hot ? VoLumColors::TEXT_BRIGHT : lane, EAlign::Near), "A/B", ink);
  const IText name = VoLumType::Label(10.5f, hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM, EAlign::Near);
  const IRECT rest = ink.GetReducedFromLeft(28.f);
  g.DrawText(name, FitTextToWidth(g, name, previous, rest.W()).c_str(), rest);
}

// Which of the two amps the stars change, before the first click tells.
inline void DrawLaneSwitch(IGraphics& g, const MapView& view, bool hotMain, bool hotSupport)
{
  const IRECT r = kLaneSwitch.As<IRECT>();
  g.FillRoundRect(IColor(236, 12, 16, 22), r, 3.f);
  if (view.pickingSupport)
  {
    g.DrawRoundRect(VoLumColors::TEAL, r, 3.f);
    g.DrawText(VoLumType::Label(11.5f, VoLumColors::TEAL), "Pick a star for SUPPORT", r.GetVShifted(1.f));
    return;
  }
  g.DrawRoundRect((view.supportFocused ? VoLumColors::TEAL : VoLumColors::CORNER).WithOpacity(0.6f), r, 3.f);
  g.DrawText(VoLumType::Label(10.f, VoLumColors::CREAM_DIM), "CHANGE",
             IRECT(r.L + 3.f, r.T, kLaneMain.L + 1.f, r.B).GetVShifted(1.f));
  const auto half = [&](const Box& box, const char* label, const IColor& lane, bool on, bool hot) {
    const IRECT h = box.As<IRECT>().GetPadded(-2.f);
    if (on || hot)
      g.FillRoundRect(lane.WithOpacity(on ? 0.24f : 0.12f), h, 2.5f);
    if (on)
      g.DrawRoundRect(lane.WithOpacity(0.85f), h, 2.5f);
    g.DrawText(VoLumType::Label(10.5f, on ? lane : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM)), label,
               h.GetVShifted(1.f));
  };
  half(kLaneMain, "MAIN", VoLumColors::GOLD, !view.supportFocused, hotMain);
  half(kLaneSupport, "SUPPORT", VoLumColors::TEAL, view.supportFocused, hotSupport);
}

// An amp in use that is out of sight: its picture, its lane and what a click does.
inline void DrawChip(IGraphics& g, const Box& box, const ILayerPtr& art, const Chip& chip, const char* name, bool dual,
                     bool hot)
{
  const IRECT r = box.As<IRECT>();
  const IColor c = chip.support && !chip.both ? VoLumColors::TEAL : VoLumColors::GOLD;
  g.FillRoundRect(IColor(255, 14, 14, 20), r, 3.f);
  g.DrawRoundRect(c.WithOpacity(hot ? 1.f : 0.6f), r, 3.f);
  g.DrawFittedLayer(art, IRECT::MakeXYWH(r.L, r.MH() - 15.f, 30.f, 30.f), nullptr);

  const char* lane = !dual ? "PLAYING" : (chip.both ? "MAIN + SUPPORT" : (chip.support ? "SUPPORT" : "MAIN"));
  const IRECT ink(r.L + 32.f, r.T, r.R - 7.f, r.B);
  const IRECT top(ink.L, r.T + 1.f, ink.R, r.T + 14.f);
  g.DrawText(VoLumType::Label(9.5f, c, EAlign::Near), lane, top);
  g.DrawText(VoLumType::Label(9.5f, hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, EAlign::Far),
             chip.focused ? "Show" : "Edit", top);
  const IText text = VoLumType::Label(11.5f, VoLumColors::TEXT_BRIGHT, EAlign::Near);
  g.DrawText(text, FitTextToWidth(g, text, name, ink.W()).c_str(), IRECT(ink.L, r.T + 12.f, ink.R, r.B - 1.f));
}

} // namespace volum::atlas
