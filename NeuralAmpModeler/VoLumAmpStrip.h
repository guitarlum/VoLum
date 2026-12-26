#pragma once

// The amp in BUILD's signal line: the strip under the map that never closes. It says which
// amp the settings on it belong to, holds the DUAL AMP button and, with two amps, the
// MAIN / SUPPORT tabs and the stereo field their PAN flags ride on. The settings, channels
// and cabinets are controls of their own that lie on top.

#include "VoLumLineView.h"

#include <utility>

class VoLumAmpStripControl : public IControl
{
public:
  explicit VoLumAmpStripControl(volum::line::LineViewPtr view)
  : IControl(volum::line::ToRect(volum::line::LayoutAmpStrip(false, true).panel))
  , mView(std::move(view))
  {
  }

  void Refresh() { mStale = true; }

  bool IsDirty() override
  {
    if (!mView->Covered())
      Poll();
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    const AmpStrip l = Layout();
    const IColor lane = mAmp.supportFocused ? VoLumColors::TEAL : VoLumColors::GOLD;
    const IRECT panel = ToRect(l.panel);
    DrawPanelDepth(g, panel, 4.f);
    g.DrawRoundRect(lane.WithOpacity(mFocused ? 0.7f : 0.38f), panel.GetPadded(-0.5f), 4.f);

    if (mAmp.dual)
    {
      DrawTab(g, l.mainTab, "MAIN", !mAmp.supportFocused, mHover == Part::Main, VoLumColors::GOLD);
      if (mAmp.supportEmpty)
      {
        const IColor c = mHover == Part::Support ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL;
        DrawDashedRect(g, ToRect(l.supportTab), c.WithOpacity(0.8f));
        g.DrawText(VoLumType::Label(10.5f, c), "+ SUPPORT", ToRect(l.supportTab).GetVShifted(1.f));
      }
      else
        DrawTab(g, l.supportTab, "SUPPORT", mAmp.supportFocused, mHover == Part::Support, VoLumColors::TEAL);
      DrawField(g, l);
    }
    else
    {
      const IRECT r = ToRect(l.title);
      float size = 19.f;
      while (size > 13.f && MeasureTextWidth(g, VoLumType::Display(size, lane), mAmp.name.c_str()) > r.W())
        size -= 0.5f;
      const IText style = VoLumType::Display(size, lane, EAlign::Near);
      g.DrawText(style, FitTextToWidth(g, style, mAmp.name.c_str(), r.W()).c_str(), r.GetVShifted(1.f));
    }
    DrawDualButton(g, l);
  }

  bool IsHit(float x, float y) const override { return PartAt(x, y) != Part::None; }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    const Part part = PartAt(x, y);
    if (part != Part::Support && mView->hooks.dismissMenus)
      mView->hooks.dismissMenus();
    if (part == Part::Dual)
      mView->hooks.ampClick(true, false, mRECT);
    else if (part == Part::Main)
      mView->hooks.ampClick(false, false, mRECT);
    else if (part == Part::Support)
      mView->hooks.ampClick(false, true, volum::line::ToRect(Layout().supportTab));
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const Part part = PartAt(x, y);
    if (part == mHover)
      return;
    mHover = part;
    const char* tip = "";
    if (part == Part::Dual)
      tip = mAmp.dual ? "Back to one amp" : "Play a second amp beside this one";
    else if (part == Part::Main)
      tip = "These settings, and the stars above, are the MAIN amp's";
    else if (part == Part::Support)
      tip = mAmp.supportEmpty ? "Choose the second amp: click a star, or take it from this list"
                              : (mAmp.supportFocused ? "Choose another SUPPORT amp" : "Set up the SUPPORT amp");
    SetTooltip(tip);
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHover = Part::None;
    SetTooltip("");
    SetDirty(false);
  }

private:
  enum class Part
  {
    None,
    Main,
    Support,
    Dual
  };

  volum::line::AmpStrip Layout() const { return volum::line::LayoutAmpStrip(mAmp.dual, mAmp.supportEmpty); }

  Part PartAt(float x, float y) const
  {
    const auto l = Layout();
    if (l.dual.Contains(x, y))
      return Part::Dual;
    if (!mAmp.dual)
      return Part::None;
    return l.mainTab.Contains(x, y) ? Part::Main : (l.supportTab.Contains(x, y) ? Part::Support : Part::None);
  }

  void Poll()
  {
    auto next = mView->hooks.amp();
    const bool focused = mView->hooks.focus() == volum::line::Amp;
    if (next == mAmp && focused == mFocused && !mStale)
      return;
    mAmp = std::move(next);
    mFocused = focused;
    mStale = false;
    SetDirty(false);
  }

  static void DrawTab(IGraphics& g, const volum::line::Box& box, const char* label, bool active, bool hot,
                      const IColor& lane)
  {
    const IRECT r = volum::line::ToRect(box);
    g.FillRoundRect(lane.WithOpacity(active ? 0.2f : (hot ? 0.12f : 0.f)), r, 3.f);
    g.DrawRoundRect(lane.WithOpacity(active ? 0.8f : 0.25f), r, 3.f);
    g.DrawText(VoLumType::Label(10.5f, active ? lane : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM)),
               label, r.GetVShifted(1.f));
  }

  void DrawDualButton(IGraphics& g, const volum::line::AmpStrip& l) const
  {
    const IRECT r = volum::line::ToRect(l.dual);
    const bool hot = mHover == Part::Dual;
    const IColor c = hot ? VoLumColors::TEXT_BRIGHT : (mAmp.dual ? VoLumColors::SEL_BORDER : VoLumColors::GOLD_DIM);
    g.FillRoundRect(
      mAmp.dual ? VoLumColors::SEL_BG : (hot ? VoLumColors::SEL_BG_SOFT : IColor(255, 18, 18, 25)), r, 3.f);
    g.DrawRoundRect(c.WithOpacity(hot || mAmp.dual ? 1.f : 0.6f), r, 3.f, nullptr, 1.2f);
    volum::glyph::DrawDualAmps(g, IRECT(r.L + 8.f, r.T, r.L + 28.f, r.B), c, mAmp.dual);
    const IRECT text(r.L + 34.f, r.T + 1.f, r.R - 4.f, r.B);
    if (mAmp.dual)
    {
      g.DrawText(VoLumType::Label(11.5f, VoLumColors::SEL_TEXT, EAlign::Near), "DUAL AMP", text);
      return;
    }
    g.DrawText(VoLumType::Label(12.5f, hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD, EAlign::Near), "DUAL AMP",
               text.FracRectVertical(0.5f, true).GetVShifted(4.f));
    g.DrawText(VoLumType::Label(10.f, VoLumColors::CREAM_DIM, EAlign::Near), "Add a second amp",
               text.FracRectVertical(0.5f, false).GetVShifted(-3.f));
  }

  static void DrawField(IGraphics& g, const volum::line::AmpStrip& l)
  {
    const IColor rail = VoLumColors::CORNER.WithOpacity(0.55f);
    const auto end = [&](const char* side, float x) {
      g.DrawText(
        VoLumType::Label(10.5f, VoLumColors::CREAM_DIM), side, IRECT(x - 7.f, l.panY - 7.f, x + 7.f, l.panY + 8.f));
    };
    end("L", l.panL - 12.f);
    end("R", l.panR + 12.f);
    g.DrawLine(rail, l.panL, l.panY, l.panR, l.panY, nullptr, 1.5f);
    const float center = (l.panL + l.panR) * 0.5f;
    g.DrawLine(rail, center, l.panY - 4.f, center, l.panY + 4.f);
  }

  volum::line::LineViewPtr mView;
  volum::line::AmpState mAmp;
  bool mStale = true;
  bool mFocused = false;
  Part mHover = Part::None;
  volum::ui::SecondPressGate mSecondPress;
};
