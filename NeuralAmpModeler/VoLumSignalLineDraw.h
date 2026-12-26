#pragma once

// How one section of BUILD's signal line looks, open and closed. Free functions, so the
// section control and the short opening move draw exactly the same thing.

#include "VoLumBuildGlyphs.h"
#include "VoLumColorHelpers.h"
#include "VoLumFractalArt.h"
#include "VoLumAtlasModel.h"
#include "VoLumLensControls.h"
#include "VoLumLineDrag.h"
#include "VoLumSignalLineLayout.h"
#include "VoLumSignalPictures.h"

#include <algorithm>
#include <array>
#include <string>

namespace volum::line
{

// What the AMP section shows, for the lane being edited.
struct AmpState
{
  int star = 0; // catalog index, or atlas::kCustomBase + custom index
  int art = 0; // custom amps only
  std::string channel;
  std::string cab;
  bool dual = false;
  bool supportFocused = false;
  bool supportEmpty = true;
  bool eq = false;
  float bass = 0.5f;
  float mid = 0.5f;
  float treble = 0.5f;
  float panMain = 0.5f;
  float panSupport = 0.5f;

  bool operator==(const AmpState& o) const
  {
    return star == o.star && art == o.art && channel == o.channel && cab == o.cab && dual == o.dual
           && supportFocused == o.supportFocused && supportEmpty == o.supportEmpty && eq == o.eq && bass == o.bass
           && mid == o.mid && treble == o.treble && panMain == o.panMain && panSupport == o.panSupport;
  }
  bool operator!=(const AmpState& o) const { return !(*this == o); }
};

// Which part of a section the pointer is on.
enum class Spot
{
  None,
  Body,
  Power,
  Dot,
  Label,
  Capture,
  MainTab,
  SupportTab,
  Dual
};

struct SpotHit
{
  Spot spot = Spot::None;
  int index = -1; // of the dot
  bool operator==(const SpotHit& o) const { return spot == o.spot && index == o.index; }
  bool operator!=(const SpotHit& o) const { return !(*this == o); }
};

inline void DrawBandFill(IGraphics& g, const IRECT& r)
{
  const IColor top(255, 20, 20, 28);
  const IColor bottom(255, 11, 11, 16);
  g.PathRect(r);
  g.PathFill(IPattern::CreateLinearGradient(0.f, kBandT, 0.f, kBandB, {{top, 0.f}, {bottom, 1.f}}));
}

// Largest font between `size` and `least` that fits, then an ellipsis.
inline void DrawFitted(IGraphics& g, float size, const IColor& color, const char* text, const IRECT& r,
                       float least = 9.f)
{
  while (size > least && MeasureTextWidth(g, VoLumType::Label(size, color), text) > r.W())
    size -= 0.5f;
  const IText style = VoLumType::Label(size, color);
  g.DrawText(style, FitTextToWidth(g, style, text, r.W()).c_str(), r);
}

inline std::string HeadlineText(IGEditorDelegate& plugin, Section section, const EffectState& e)
{
  const int idx = HeadlineParam(section, e);
  const ParamTable table = TableFor(section);
  if (idx < 0 || idx >= table.count)
    return {};
  return VoLumFormatSetting(plugin.GetParam(table[idx].param), table[idx].suffix);
}

// What the mouse and the keyboard are doing with the dots of one section.
struct DotLook
{
  SpotHit hover;
  int keyboard = -1; // table index of the setting the arrow keys change
  int pulled = -1; // the one pulled last
  bool pulling = false; // it is on the move right now
};

// Chevrons on the ways a dot goes, lit for the setting the wheel and a double-click act on.
// In a pull only that way is left, with the line the dot runs on.
inline void DrawDotAxes(IGraphics& g, const Handle& h, bool big, int active, bool pulling, const Box& room)
{
  const float from = big ? 11.f : 7.5f;
  const float depth = big ? 3.f : 2.4f;
  const float arm = big ? 3.8f : 2.8f;
  const auto way = [&](bool sideways) {
    const bool lit = (sideways ? h.xi : h.yi) == active;
    if (pulling && !lit)
      return;
    const IColor c = lit ? VoLumColors::GOLD : VoLumColors::CREAM_DIM.WithOpacity(0.8f);
    if (pulling)
    {
      const IColor track = VoLumColors::GOLD.WithOpacity(0.32f);
      if (sideways)
        g.DrawLine(track, room.L, h.y, room.R, h.y);
      else
        g.DrawLine(track, h.x, room.T, h.x, room.B);
    }
    for (const float dir : {-1.f, 1.f})
    {
      const float base = dir * from;
      const float tip = dir * (from + depth);
      if (sideways ? (h.x + tip < room.L || h.x + tip > room.R) : (h.y + tip < room.T || h.y + tip > room.B))
        continue;
      if (sideways)
      {
        g.DrawLine(c, h.x + base, h.y - arm, h.x + tip, h.y, nullptr, 1.5f);
        g.DrawLine(c, h.x + tip, h.y, h.x + base, h.y + arm, nullptr, 1.5f);
      }
      else
      {
        g.DrawLine(c, h.x - arm, h.y + base, h.x, h.y + tip, nullptr, 1.5f);
        g.DrawLine(c, h.x, h.y + tip, h.x + arm, h.y + base, nullptr, 1.5f);
      }
    }
  };
  if (h.xi >= 0)
    way(true);
  if (h.yi >= 0)
    way(false);
}

inline void DrawDots(IGraphics& g, const HandleList& dots, bool big, const DotLook& look, bool lit, const Box& room)
{
  for (int i = 0; i < dots.count; ++i)
  {
    const Handle& h = dots[i];
    const bool hot = look.hover.spot == Spot::Dot && look.hover.index == i;
    const bool selected = look.keyboard >= 0 && (h.xi == look.keyboard || h.yi == look.keyboard);
    if (hot || selected)
      DrawDotAxes(g, h, big, ActiveSetting(h, look.keyboard, look.pulled), hot && look.pulling, room);
    DrawSignalDot(g, h.x, h.y, big, hot, selected, lit);
  }
}

struct ClosedLook
{
  const EffectState& state;
  const std::string& capture; // NAM slots
  const std::string& headline;
  DotLook dots;
};

// The mode or the pedal of a closed section. It opens a list, so it looks like a button
// at all times: an edge and a caret.
inline void DrawClosedMode(IGraphics& g, const Box& box, const char* text, const IColor& ink, bool hot)
{
  const IRECT r = ToRect(ClosedMode(box));
  g.FillRoundRect(IColor(255, 18, 18, 25), r, 3.f);
  g.DrawRoundRect(ink.WithOpacity(hot ? 0.95f : 0.45f), r.GetPadded(-0.5f), 3.f);
  DrawFitted(g, 10.5f, ink, text, IRECT(r.L + 1.f, r.T + 2.f, r.R - 1.f, r.T + 17.f), 8.5f);
  const float cx = r.MW();
  const float y = r.B - 9.f;
  g.DrawLine(ink, cx - 4.f, y, cx, y + 4.f, nullptr, 1.5f);
  g.DrawLine(ink, cx, y + 4.f, cx + 4.f, y, nullptr, 1.5f);
}

inline void DrawClosedEffect(IGraphics& g, Section section, const Box& box, const ClosedLook& look)
{
  const EffectState& e = look.state;
  const bool bright = e.on && !e.empty;
  const float cx = box.MW();
  const SpotHit hover = look.dots.hover;
  if (hover.spot != Spot::None)
    g.FillRoundRect(IColor(12, 255, 240, 210), IRECT(box.L + 1.f, box.T + 2.f, box.R - 1.f, box.B - 2.f), 3.f);

  const IColor name = bright ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM;
  DrawFitted(g, 11.f, name, ShortTitle(section), IRECT(box.L, 351.f, box.R, 367.f));
  DrawPowerPill(g, ToRect(ClosedPower(box)).GetCentredInside(20.f, 10.f), bright, hover.spot == Spot::Power);

  const PicBox pic = ClosedPicture(box);
  const IColor wire = bright ? ink::kTeal : ink::kDim.WithOpacity(0.7f);
  g.DrawLine(wire, box.L, kCenterY, pic.x + 1.f, kCenterY, nullptr, 1.5f);
  g.DrawLine(wire, pic.x + pic.w - 1.f, kCenterY, box.R, kCenterY, nullptr, 1.5f);
  if (!bright)
    g.DrawLine(wire, box.L, kCenterY, box.R, kCenterY, nullptr, 1.5f);
  g.PathClipRegion(IRECT(box.L, kClosedClipT, box.R, kClosedClipB));
  DrawEffectPicture(g, section, e, pic, false);
  g.PathClipRegion();

  if (e.empty)
  {
    const bool hot = hover.spot == Spot::Body || hover.spot == Spot::Label;
    const IColor c = hot ? VoLumColors::TEXT_BRIGHT : ink::kTeal;
    g.FillCircle(IColor(255, 18, 18, 26), cx, kCenterY, 12.f);
    for (int i = 0; i < 10; ++i)
      g.DrawArc(
        c, cx, kCenterY, 11.f, static_cast<float>(i) * 36.f, static_cast<float>(i) * 36.f + 21.f, nullptr, 1.3f);
    g.DrawLine(c, cx - 4.5f, kCenterY, cx + 4.5f, kCenterY, nullptr, 1.5f);
    g.DrawLine(c, cx, kCenterY - 4.5f, cx, kCenterY + 4.5f, nullptr, 1.5f);
  }
  DrawDots(g, HandlesFor(section, e, pic, false), false, look.dots, bright,
           {box.L + 1.f, kClosedClipT, box.R - 1.f, kClosedClipB});

  const bool labelHot = hover.spot == Spot::Label;
  const IColor modeInk =
    e.missing ? VoLumColors::DANGER
              : (labelHot ? VoLumColors::TEXT_BRIGHT : (bright ? VoLumColors::AMBER : VoLumColors::CREAM_DIM));
  if (IsNam(section))
    DrawClosedMode(g, box, e.missing ? "missing" : (e.empty ? "empty" : look.capture.c_str()), modeInk, labelHot);
  else if (section != Comp)
    DrawClosedMode(g, box, ClosedModeName(section, e.mode), modeInk, labelHot);
  else // one mode only: nothing to choose, so no button
    DrawFitted(g, 10.5f, modeInk, "INPUT", IRECT(box.L, 526.f, box.R, 541.f));
  DrawFitted(g, 11.f, bright ? VoLumColors::CREAM : VoLumColors::CREAM_DIM, e.empty ? "choose" : look.headline.c_str(),
             IRECT(box.L, 541.f, box.R, 557.f));
}

inline void DrawAmpArt(IGraphics& g, const IRECT& r, const AmpState& a)
{
  g.FillRect(VoLumColors::HERO_BG, r);
  if (atlas::IsCustomStar(a.star))
    DrawCustomAmpArt(g, r, a.art);
  else if (a.star >= 0)
    DrawHeroFractalArt(g, r, FractalCaseForAmp(a.star));
}

inline IRECT ClosedAmpArt(const Box& box)
{
  return IRECT(box.MW() - 20.f, kCenterY - 20.f, box.MW() + 20.f, kCenterY + 20.f);
}

// The picture itself comes from the caller, which keeps it as a layer.
template <typename DrawArt>
inline void DrawClosedAmp(IGraphics& g, const Box& box, const AmpState& a, bool hot, const DrawArt& drawArt)
{
  if (hot)
    g.FillRoundRect(IColor(12, 255, 240, 210), IRECT(box.L + 1.f, box.T + 2.f, box.R - 1.f, box.B - 2.f), 3.f);
  const IColor lane = a.supportFocused ? VoLumColors::TEAL : VoLumColors::GOLD;
  g.DrawText(VoLumType::Label(11.f, hot ? VoLumColors::TEXT_BRIGHT : lane), "AMP", IRECT(box.L, 351.f, box.R, 367.f));
  g.DrawLine(VoLumColors::GOLD, box.L, kCenterY, box.R, kCenterY, nullptr, 2.f);
  const IRECT art = ClosedAmpArt(box);
  drawArt(art);
  g.DrawRect(hot ? VoLumColors::TEXT_BRIGHT : lane, art.GetPadded(0.5f));
  DrawFitted(g, 11.f, VoLumColors::CREAM, a.channel.c_str(), IRECT(box.L, 488.f, box.R, 503.f));
  DrawFitted(g, 10.5f, VoLumColors::CREAM_DIM, a.cab.c_str(), IRECT(box.L, 503.f, box.R, 518.f));
  if (a.dual && !a.supportEmpty)
    DrawFitted(g, 10.5f, VoLumColors::TEAL, a.supportFocused ? "+ MAIN" : "+ SUP", IRECT(box.L, 518.f, box.R, 533.f));
}

// The frame every open section shares.
inline void DrawLensPanel(IGraphics& g, const Box& panelBox, const IColor& line, bool lit)
{
  const IRECT r = ToRect(panelBox);
  DrawPanelDepth(g, r, 3.f);
  if (lit)
  {
    g.PathRect(r);
    g.PathFill(IPattern::CreateRadialGradient(
      r.MW(), r.MH(), 180.f, {{ink::kDim.WithOpacity(0.13f), 0.f}, {ink::kDim.WithOpacity(0.f), 1.f}}));
  }
  g.DrawRoundRect(line, r.GetPadded(-0.5f), 3.f);
  const IColor tick = line.WithOpacity(0.9f);
  DrawCornerAccent(g, r.L + 5.f, r.T + 5.f, 8.f, false, false, tick);
  DrawCornerAccent(g, r.R - 5.f, r.T + 5.f, 8.f, true, false, tick);
  DrawCornerAccent(g, r.L + 5.f, r.B - 5.f, 8.f, false, true, tick);
  DrawCornerAccent(g, r.R - 5.f, r.B - 5.f, 8.f, true, true, tick);
}

// The line dips from the band's height to the picture's and back.
inline void DrawLensWire(IGraphics& g, const Box& section, const PicBox& pic, const IColor& c)
{
  const float mid = (section.L + pic.x) * 0.5f;
  g.PathMoveTo(section.L, kCenterY);
  g.PathCubicBezierTo(mid, kCenterY, mid, pic.cy, pic.x, pic.cy);
  g.PathStroke(c, 1.5f, glyph::RoundStroke());
  const float right = pic.x + pic.w;
  g.DrawLine(c.WithOpacity(0.25f), right, pic.cy, section.R - 14.f, pic.cy, nullptr, 1.5f);
  g.PathMoveTo(section.R - 14.f, pic.cy);
  g.PathCubicBezierTo(section.R - 7.f, pic.cy, section.R - 7.f, kCenterY, section.R, kCenterY);
  g.PathStroke(c.WithOpacity(0.6f), 1.5f, glyph::RoundStroke());
}

struct OpenLook
{
  const EffectState& state;
  const std::string& capture; // NAM slots: full name
  DotLook dots;
};

inline void DrawOpenEffect(IGraphics& g, Section section, const Box& box, const OpenLook& look)
{
  const EffectState& e = look.state;
  const bool bright = e.on && !e.empty;
  const EffectLens l = LayoutEffectLens(section, e.mode, LensPanel(box));
  DrawLensPanel(
    g, l.panel, bright ? VoLumColors::GOLD.WithOpacity(0.75f) : VoLumColors::CORNER.WithOpacity(0.4f), bright);
  g.DrawText(VoLumType::Display(22.f, bright ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, EAlign::Near),
             LongTitle(section), ToRect(l.title));

  if (IsNam(section))
  {
    const IRECT r = ToRect(l.capture);
    const bool hot = look.dots.hover.spot == Spot::Capture;
    const IColor c = e.missing ? VoLumColors::DANGER : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::AMBER);
    g.FillRoundRect(IColor(255, 18, 18, 25), r, 3.f);
    g.DrawRoundRect(c.WithOpacity(hot ? 0.95f : 0.55f), r, 3.f);
    const std::string text = e.empty ? "Choose a pedal" : (e.missing ? "File missing: " + look.capture : look.capture);
    const IText style = VoLumType::Label(12.5f, c);
    const IRECT ink = r.GetPadded(-8.f, 0.f, -22.f, 0.f);
    g.DrawText(style, FitTextToWidth(g, style, text.c_str(), ink.W()).c_str(), ink.GetVShifted(1.f));
    const float ax = r.R - 13.f;
    const float ay = r.MH();
    g.DrawLine(c, ax - 4.f, ay - 2.f, ax, ay + 2.f, nullptr, 1.5f);
    g.DrawLine(c, ax, ay + 2.f, ax + 4.f, ay - 2.f, nullptr, 1.5f);
  }

  if (e.empty)
  {
    const bool hot = look.dots.hover.spot == Spot::Capture;
    const IColor c = hot ? VoLumColors::TEXT_BRIGHT : ink::kTeal;
    const float cx = l.panel.MW();
    const float cy = l.picture.MH() - 12.f;
    g.DrawLine(ink::kDim.WithOpacity(0.7f), box.L, kCenterY, box.R, kCenterY, nullptr, 1.5f);
    g.FillCircle(IColor(255, 18, 18, 26), cx, cy, 25.f);
    for (int i = 0; i < 14; ++i)
    {
      const float at = static_cast<float>(i) * 360.f / 14.f;
      g.DrawArc(c, cx, cy, 24.f, at, at + 15.f, nullptr, 1.6f);
    }
    g.DrawLine(c, cx - 9.f, cy, cx + 9.f, cy, nullptr, 1.8f);
    g.DrawLine(c, cx, cy - 9.f, cx, cy + 9.f, nullptr, 1.8f);
    g.DrawText(VoLumType::Body(14.f, hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM),
               "Empty slot. Click to choose a pedal.", IRECT(l.panel.L, cy + 36.f, l.panel.R, cy + 56.f));
    return;
  }

  DrawLensWire(g, box, l.pic, bright ? ink::kTeal : ink::kDim.WithOpacity(0.7f));
  g.PathClipRegion(ToRect(l.picture.Padded(2.f)));
  DrawEffectPicture(g, section, e, l.pic, true);
  g.PathClipRegion();
  DrawDots(g, HandlesFor(section, e, l.pic, true), true, look.dots, bright, l.picture);
}

inline void DrawLaneTab(IGraphics& g, const Box& box, const char* label, bool active, bool hot, const IColor& lane)
{
  const IRECT r = ToRect(box);
  if (active)
  {
    g.FillRoundRect(lane.WithOpacity(0.18f), r, 3.f);
    g.DrawRoundRect(lane.WithOpacity(0.75f), r, 3.f);
  }
  else if (hot)
    g.FillRoundRect(lane.WithOpacity(0.10f), r, 3.f);
  g.DrawText(VoLumType::Label(11.f, active ? lane : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM)), label,
             r.GetVShifted(1.f));
}

inline void DrawDashedRect(IGraphics& g, const IRECT& r, const IColor& c)
{
  for (float x = r.L; x < r.R; x += 7.f)
  {
    const float to = std::min(x + 4.f, r.R);
    g.DrawLine(c, x, r.T, to, r.T);
    g.DrawLine(c, x, r.B, to, r.B);
  }
  for (float y = r.T; y < r.B; y += 7.f)
  {
    const float to = std::min(y + 4.f, r.B);
    g.DrawLine(c, r.L, y, r.L, to);
    g.DrawLine(c, r.R, y, r.R, to);
  }
}

inline void DrawOpenAmp(IGraphics& g, const Box& box, const AmpState& a, const DotLook& look)
{
  const AmpLens l = LayoutAmpLens(LensPanel(box), a.dual, a.supportEmpty);
  const SpotHit hover = look.hover;
  const IColor lane = a.supportFocused ? VoLumColors::TEAL : VoLumColors::GOLD;
  DrawLensPanel(g, l.panel, lane.WithOpacity(0.72f), true);

  if (!a.dual)
    g.DrawText(VoLumType::Display(22.f, VoLumColors::GOLD, EAlign::Near), "Amp", ToRect(l.title));
  else
  {
    DrawLaneTab(g, l.mainTab, "MAIN", !a.supportFocused, hover.spot == Spot::MainTab, VoLumColors::GOLD);
    if (a.supportEmpty)
    {
      const IColor c = hover.spot == Spot::SupportTab ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL;
      DrawDashedRect(g, ToRect(l.supportTab), c.WithOpacity(0.8f));
      g.DrawText(VoLumType::Label(11.f, c), "CHOOSE SUPPORT", ToRect(l.supportTab).GetVShifted(1.f));
    }
    else
      DrawLaneTab(g, l.supportTab, "SUPPORT", a.supportFocused, hover.spot == Spot::SupportTab, VoLumColors::TEAL);
  }

  {
    const IRECT r = ToRect(l.dual);
    const bool hot = hover.spot == Spot::Dual;
    const IColor c = a.dual ? VoLumColors::SEL_BORDER : VoLumColors::GOLD_DIM;
    g.FillRoundRect(IColor(255, 18, 18, 25), r, 3.f);
    g.DrawRoundRect(c.WithOpacity(hot ? 1.f : 0.6f), r, 3.f, nullptr, 1.2f);
    glyph::DrawDualAmps(g, r, hot ? VoLumColors::TEXT_BRIGHT : c, a.dual);
  }

  for (int i = 0; i <= 4; ++i)
  {
    const float y = l.railT + l.railH * static_cast<float>(i) / 4.f;
    g.DrawLine(IColor(22, 140, 160, 180), l.tone.L, y, l.tone.R, y);
  }
  const PicBox tone = TonePicture(l);
  PicturePen pen(g, tone, true, a.eq, a.eq ? 1.f : 0.45f);
  DrawToneCurve(pen, [&](float knob) { return ToneY(l, knob); }, a.bass * 10.f, a.mid * 10.f, a.treble * 10.f, 0.5f);
  DrawDots(g, AmpHandles(l, a.bass, a.mid, a.treble), true, look, a.eq, l.tone);

  if (!a.dual)
    return;
  const IColor rail = VoLumColors::CORNER.WithOpacity(0.5f);
  g.DrawText(VoLumType::Label(11.f, VoLumColors::CREAM_DIM), "L",
             IRECT(l.panL - 24.f, l.panY - 8.f, l.panL - 10.f, l.panY + 8.f));
  g.DrawText(VoLumType::Label(11.f, VoLumColors::CREAM_DIM), "R",
             IRECT(l.panR + 10.f, l.panY - 8.f, l.panR + 24.f, l.panY + 8.f));
  g.DrawLine(rail, l.panL, l.panY, l.panR, l.panY, nullptr, 1.5f);
  const float center = (l.panL + l.panR) * 0.5f;
  g.DrawLine(rail, center, l.panY - 5.f, center, l.panY + 5.f);
}

} // namespace volum::line
