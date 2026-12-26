#pragma once

// One pedal of BUILD's signal line: its name and switch, what it does to the signal, and
// the constellation its settings form. The settings themselves are star rows that lie on
// top (VoLumStarRow.h); this control draws the lines between their stars.
//
// Name, switch and picture are one big button. A NAM slot also shows which pedal is in it,
// and an empty one is a single button from top to bottom.

#include "VoLumLineView.h"

#include <string>
#include <utility>

class VoLumPedalColumnControl : public IControl
{
public:
  using Section = volum::line::Section;
  using Box = volum::line::Box;

  VoLumPedalColumnControl(Section section, volum::line::LineViewPtr view)
  : IControl(volum::line::ToRect(volum::line::ColumnBox(section)), volum::line::SwitchesFor(section).active)
  , mSection(section)
  , mBox(volum::line::ColumnBox(section))
  , mView(std::move(view))
  {
  }

  // Something changed that no parameter tells, such as a renamed pedal.
  void Refresh() { mStale = true; }

  bool IsDirty() override
  {
    if (!mView->Covered())
      Poll();
    return IControl::IsDirty();
  }

  bool IsHit(float x, float y) const override { return PartAt(x, y) != Part::None; }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    const bool lit = mEffect.on && !mEffect.empty;
    const bool hot = mHover != Part::None;
    if (mHover == Part::Switch)
      g.FillRoundRect(IColor(14, 255, 240, 210), ToRect(HeadBox(mBox)), 3.f);
    if (mFocused)
      DrawFocus(g);

    const Box pill = PowerPill(mBox);
    DrawFitted(g, 11.5f, lit || hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM, Title(mSection),
               IRECT(mBox.L + 6.f, mBox.T + 1.f, pill.L - 3.f, kHeadB + 1.f), 9.f, EAlign::Near);
    if (!mEffect.empty)
      DrawPowerPill(g, ToRect(pill), lit, mHover == Part::Switch);

    g.PathClipRegion(IRECT(mBox.L, kHeadB, mBox.R, kPictureB + 1.f));
    DrawEffectPicture(g, mSection, mEffect, PictureBox(mBox));
    g.PathClipRegion();

    if (mEffect.empty)
    {
      DrawEmpty(g);
      return;
    }
    if (IsNam(mSection))
      DrawPedalName(g);
    DrawConstellation(g, lit);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    const Part part = PartAt(x, y);
    if (part != Part::Pedal && mView->hooks.dismissMenus)
      mView->hooks.dismissMenus();
    mView->hooks.focusOn(mSection);
    if (part == Part::Pedal)
      mView->hooks.chooseCapture(mSection, volum::line::ToRect(volum::line::ModesBox(mBox)));
    else if (part == Part::Switch)
      SetValueFromUserInput(GetValue() > 0.5 ? 0.0 : 1.0);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      volum::ui::PressAgain(*this, x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const Part part = PartAt(x, y);
    if (part == mHover)
      return;
    mHover = part;
    TellTip();
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHover = Part::None;
    TellTip();
    SetDirty(false);
  }

private:
  enum class Part
  {
    None,
    Switch, // name, power pill and picture
    Pedal // the name of a NAM slot's pedal, or all of an empty slot
  };

  Part PartAt(float x, float y) const
  {
    using namespace volum::line;
    if (mEffect.empty)
      return mBox.Contains(x, y) ? Part::Pedal : Part::None;
    if (HeadBox(mBox).Contains(x, y))
      return Part::Switch;
    return IsNam(mSection) && ModesBox(mBox).Contains(x, y) ? Part::Pedal : Part::None;
  }

  void Poll()
  {
    const auto next = mView->Effect(mSection);
    const bool focused = mView->hooks.focus() == mSection;
    if (next == mEffect && focused == mFocused && !mStale)
      return;
    mEffect = next;
    mFocused = focused;
    mStale = false;
    if (volum::line::IsNam(mSection))
      mPedal = mView->hooks.capture(mSection);
    SetDirty(false);
  }

  void TellTip()
  {
    if (mHover == Part::Switch)
      mTip =
        std::string(mEffect.on ? "Switch " : "Switch on ") + volum::line::Title(mSection) + (mEffect.on ? " off" : "");
    else if (mHover == Part::Pedal)
      mTip = mEffect.empty ? "Choose a pedal for this slot"
                           : (mEffect.missing ? mPedal + ": file missing. Click to choose another pedal"
                                              : mPedal + ". Click to choose another pedal");
    else
      mTip.clear();
    SetTooltip(mTip.c_str());
  }

  void DrawFocus(IGraphics& g) const
  {
    const IColor c = VoLumColors::GOLD.WithOpacity(0.55f);
    const IRECT r = volum::line::ToRect(mBox).GetPadded(-2.f, -1.f, -2.f, -1.f);
    DrawCornerAccent(g, r.L, r.T, 6.f, false, false, c);
    DrawCornerAccent(g, r.R, r.T, 6.f, true, false, c);
    DrawCornerAccent(g, r.L, r.B, 6.f, false, true, c);
    DrawCornerAccent(g, r.R, r.B, 6.f, true, true, c);
  }

  // From star to star, the way the map joins the two amps of Dual Amp.
  void DrawConstellation(IGraphics& g, bool lit) const
  {
    using namespace volum::line;
    bool first = true;
    for (int row = 0; row < kRowCount; ++row)
      for (const auto& r : RowsFor(mSection, mEffect))
      {
        if (r.row != row || r.kind != RowKind::Setting)
          continue;
        const Thread t = ThreadOf(RowBox(mBox, row));
        const float x = t.At(mEffect.n[static_cast<std::size_t>(r.idx)]);
        if (first)
          g.PathMoveTo(x, t.y);
        else
          g.PathLineTo(x, t.y);
        first = false;
      }
    g.PathStroke(VoLumColors::GOLD.WithOpacity(lit ? 0.3f : 0.12f), 1.f, volum::glyph::RoundStroke());
  }

  void DrawPedalName(IGraphics& g) const
  {
    using namespace volum::line;
    const IRECT r = ToRect(ModesBox(mBox)).GetPadded(0.f, 0.f, 0.f, -2.f); // clear of the first row
    const bool hot = mHover == Part::Pedal;
    const IColor c = mEffect.missing ? VoLumColors::DANGER : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::AMBER);
    g.FillRoundRect(IColor(170, 14, 16, 22), r, 3.f);
    g.DrawRoundRect(c.WithOpacity(hot ? 0.95f : 0.45f), r, 3.f);
    const float ax = r.R - 7.f;
    g.DrawLine(c, ax - 3.f, r.MH() - 1.5f, ax, r.MH() + 1.5f, nullptr, 1.4f);
    g.DrawLine(c, ax, r.MH() + 1.5f, ax + 3.f, r.MH() - 1.5f, nullptr, 1.4f);

    const IRECT ink(r.L + 4.f, r.T + 1.f, r.R - 12.f, r.B + 1.f);
    const IText style = VoLumType::Label(10.f, c, EAlign::Near);
    const auto lines =
      TwoLines(mPedal, [&](const std::string& s) { return MeasureTextWidth(g, style, s.c_str()) <= ink.W(); });
    if (lines.second.empty())
      DrawFitted(g, 10.f, c, lines.first.c_str(), ink, 8.5f, EAlign::Near);
    else
    {
      DrawFitted(g, 10.f, c, lines.first.c_str(), ink.FracRectVertical(0.5f, true), 8.5f, EAlign::Near);
      DrawFitted(g, 10.f, c, lines.second.c_str(), ink.FracRectVertical(0.5f, false), 8.5f, EAlign::Near);
    }
  }

  void DrawEmpty(IGraphics& g) const
  {
    const bool hot = mHover != Part::None;
    const IColor c = hot ? VoLumColors::TEXT_BRIGHT : volum::line::ink::kTeal.WithOpacity(0.8f);
    const float cx = mBox.MW();
    const float cy = 500.f;
    for (int i = 0; i < 12; ++i)
      g.DrawArc(c, cx, cy, 15.f, static_cast<float>(i) * 30.f, static_cast<float>(i) * 30.f + 16.f, nullptr, 1.3f);
    g.DrawLine(c, cx - 5.f, cy, cx + 5.f, cy, nullptr, 1.5f);
    g.DrawLine(c, cx, cy - 5.f, cx, cy + 5.f, nullptr, 1.5f);
    const IColor ink = hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM;
    g.DrawText(VoLumType::Label(11.f, ink), "Choose", IRECT(mBox.L, cy + 22.f, mBox.R, cy + 35.f));
    g.DrawText(VoLumType::Label(11.f, ink), "a pedal", IRECT(mBox.L, cy + 35.f, mBox.R, cy + 48.f));
  }

  const Section mSection;
  const Box mBox;
  volum::line::LineViewPtr mView;
  volum::line::EffectState mEffect;
  std::string mPedal;
  std::string mTip; // SetTooltip copies, but the text is built from parts
  bool mStale = true;
  bool mFocused = false;
  Part mHover = Part::None;
  volum::ui::SecondPressGate mSecondPress;
};
