#pragma once

// BUILD's signal line: the band under the star map. Nine sections, one of them open.
// VoLumLineView.h has the shared state and the brackets, VoLumLineSection.h a section;
// here are the controls that work on all nine: the opening move, the hover card and the
// readout of a closed section's dot.

#include "VoLumLineSection.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

// The short move when another section opens. It lies above the settings, which are
// already in their final place, and takes itself away when it is done.
class VoLumLineMoveControl : public IControl
{
public:
  using Sections = std::array<VoLumLineSectionControl*, volum::line::kSectionCount>;

  VoLumLineMoveControl(const IRECT& bounds, volum::line::LineViewPtr view, const Sections& sections)
  : IControl(bounds)
  , mView(std::move(view))
  , mSections(sections)
  {
    mIgnoreMouse = true;
    mHide = true;
  }

  void Open(volum::line::Section to)
  {
    if (to == mView->open)
      return;
    mView->from = mView->open;
    mView->open = to;
    mView->moving = !mView->Covered();
    mView->movedAt = volum::line::LineView::Clock::now();
    if (mView->moving)
      Hide(false);
  }

  bool IsDirty() override
  {
    if (mView->moving)
    {
      if (volum::line::LineView::MsSince(mView->movedAt) >= volum::line::LineView::kMoveMs || mView->Covered())
      {
        mView->moving = false;
        mView->from = mView->open;
        Hide(true);
      }
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    DrawBandFill(g, mRECT);
    const auto boxes = mView->Boxes();
    for (int i = 0; i < kSectionCount; ++i)
    {
      const Box& box = boxes[static_cast<std::size_t>(i)];
      auto* section = mSections[static_cast<std::size_t>(i)];
      if (box.W() > kClosedW + 6.f)
        section->DrawGrowing(g, box);
      else
        section->DrawClosedAt(g, box);
    }
  }

private:
  volum::line::LineViewPtr mView;
  Sections mSections;
};

// Everything a closed effect is set to, shown while the pointer rests on it.
class VoLumLineCardControl : public IControl
{
public:
  VoLumLineCardControl(const IRECT& bounds, volum::line::LineViewPtr view)
  : IControl(bounds)
  , mView(std::move(view))
  {
    mIgnoreMouse = true;
    mHide = true;
  }

  bool IsDirty() override
  {
    using namespace volum::line;
    const bool rested = mView->hovered != kSectionCount && LineView::MsSince(mView->hoveredAt) > kRestMs;
    const Section want = rested && !mView->moving && !mView->Covered() ? mView->hovered : kSectionCount;
    if (want != mShown)
    {
      // Off first: the old place has to be repainted before the card can move.
      if (!mHide)
        Hide(true);
      else
      {
        mShown = want;
        if (want != kSectionCount)
          Show();
      }
      if (want == kSectionCount)
        mShown = kSectionCount;
    }
    else if (mShown != kSectionCount)
    {
      const auto next = mView->hooks.effect(mShown);
      if (next != mState)
      {
        // New numbers repaint in place; another set of rows needs another size.
        if (RowsFor(next) != RowsFor(mState))
          Withdraw();
        mState = next;
        SetDirty(false);
      }
      // The amp was changed from the keyboard or by MIDI, and its star is elsewhere now.
      if (mShown != kSectionCount && Place() != mCard)
        Withdraw();
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    if (mShown == kSectionCount)
      return;
    const bool on = mState.on && !mState.empty;
    const IRECT r = mCard.GetPadded(-2.f);
    const IColor edge = (on ? VoLumColors::GOLD : VoLumColors::CORNER).WithOpacity(0.7f);
    g.FillRoundRect(IColor(250, 20, 20, 27), r, 4.f);
    g.DrawRoundRect(edge, r, 4.f);
    // A card that stepped aside still points at its section.
    const float cx = mView->Resting(mShown).MW();
    if (cx < r.L || cx > r.R)
    {
      const float y = r.B - 1.f;
      g.DrawLine(edge, cx < r.L ? r.L : r.R, y, cx, y, nullptr, 1.5f);
      g.FillTriangle(edge.WithOpacity(1.f), cx - 5.f, y, cx + 5.f, y, cx, y + 6.f);
    }
    const float l = r.L + 10.f;
    const float right = r.R - 10.f;
    const IColor head = on ? VoLumColors::GOLD : VoLumColors::CREAM_DIM;
    const IText title = VoLumType::Label(13.f, head, EAlign::Near);
    const std::string name = IsNam(mShown) && !mState.empty ? mView->hooks.capture(mShown, false) : LongTitle(mShown);
    g.DrawText(title, FitTextToWidth(g, title, name.c_str(), right - l - 34.f).c_str(),
               IRECT(l, r.T + 5.f, right - 30.f, r.T + 23.f));
    g.DrawText(VoLumType::Label(11.f, head, EAlign::Far), mState.empty ? "" : (on ? "ON" : "OFF"),
               IRECT(right - 40.f, r.T + 5.f, right, r.T + 23.f));

    std::string kind;
    if (mState.empty)
      kind = "Empty: click to choose";
    else if (mState.missing)
      kind = "File missing";
    else if (IsNam(mShown))
      kind = "Captured pedal";
    else if (mShown == Comp)
      kind = "Evens out your picking";
    else
    {
      kind = ModeNames(mShown)[static_cast<std::size_t>(mState.mode)];
      const std::string sub = SubModeName(mShown, mState.mode, mState.subMode);
      if (!sub.empty())
        kind += "  " + sub;
    }
    const IText line = VoLumType::Label(11.f, mState.missing ? VoLumColors::DANGER : VoLumColors::TEAL, EAlign::Near);
    g.DrawText(line, FitTextToWidth(g, line, kind.c_str(), right - l).c_str(), IRECT(l, r.T + 22.f, right, r.T + 37.f));

    float y = r.T + 39.f;
    const auto row = [&](const char* label, const std::string& value) {
      g.DrawText(VoLumType::Label(11.f, VoLumColors::CREAM_DIM, EAlign::Near), label, IRECT(l, y, right, y + kRow));
      g.DrawText(
        VoLumType::Label(12.f, VoLumColors::TEXT_BRIGHT, EAlign::Far), value.c_str(), IRECT(l, y, right, y + kRow));
      y += kRow;
    };
    if (mState.empty)
      return;
    const ParamTable table = TableFor(mShown);
    for (const int idx : ShownParams(mShown, mState))
    {
      const char* label = mShown == Section::Delay && idx == kDlyAge ? DelayAgeLabel(mState.mode) : table[idx].label;
      row(label, VoLumFormatSetting(GetDelegate()->GetParam(table[idx].param), table[idx].suffix));
    }
    if (mShown == Section::Delay || mShown == Trem)
      row("TEMPO SYNC", mState.sync ? "on" : "off");
    if (mShown == Section::Delay && mState.mode != volum::kVoLumDelayModeReverse)
      row("PING-PONG", mState.pingPong ? "on" : "off");
  }

private:
  static constexpr float kRestMs = 300.f;
  static constexpr float kRow = 15.f;
  static constexpr float kWidth = 172.f;

  int RowsFor(const volum::line::EffectState& e) const
  {
    using namespace volum::line;
    if (e.empty)
      return 0;
    return static_cast<int>(ShownParams(mShown, e).size()) + (mShown == Section::Delay || mShown == Trem ? 1 : 0)
           + (mShown == Section::Delay && e.mode != volum::kVoLumDelayModeReverse ? 1 : 0);
  }

  IRECT Place() const
  {
    using namespace volum::line;
    const float h = 48.f + kRow * static_cast<float>(RowsFor(mState));
    const std::vector<Box> keep = mView->hooks.keepClear ? mView->hooks.keepClear() : std::vector<Box>{};
    return ToRect(PlaceCard(mView->Resting(mShown).MW(), kWidth, h, keep));
  }

  void Show()
  {
    mState = mView->hooks.effect(mShown);
    mCard = Place();
    const float cx = mView->Resting(mShown).MW();
    SetTargetAndDrawRECTs(IRECT(std::min(mCard.L, cx - 7.f), mCard.T, std::max(mCard.R, cx + 7.f), mCard.B + 6.f));
    Hide(false);
  }

  // Comes back at the next tick, in its new place.
  void Withdraw()
  {
    Hide(true);
    mShown = volum::line::kSectionCount;
  }

  volum::line::LineViewPtr mView;
  volum::line::Section mShown = volum::line::kSectionCount;
  volum::line::EffectState mState;
  IRECT mCard;
};

// What the dot of a closed section does, the moment the pointer is on it: a two-way arrow,
// name and value for each of its settings. In a pull only the one that moves is left.
class VoLumLineReadoutControl : public IControl
{
public:
  VoLumLineReadoutControl(volum::line::LineViewPtr view)
  : IControl(IRECT(volum::line::kReadoutL, volum::line::kReadoutT, volum::line::kReadoutR, volum::line::kReadoutB))
  , mView(std::move(view))
  {
    mIgnoreMouse = true;
  }

  bool IsDirty() override
  {
    using namespace volum::line;
    const DotFocus dot = mView->moving || mView->Covered() ? DotFocus{} : mView->dot;
    std::array<std::string, 2> values;
    if (dot.section != kSectionCount)
      for (const bool sideways : {true, false})
        if (const int idx = sideways ? dot.xi : dot.yi; idx >= 0)
        {
          const LensParam& p = TableFor(dot.section)[idx];
          values[sideways ? 0 : 1] = VoLumFormatSetting(GetDelegate()->GetParam(p.param), p.suffix);
        }
    if (dot != mDot || values != mValues)
    {
      mDot = dot;
      mValues = values;
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    if (mDot.section == kSectionCount)
      return;
    const ParamTable table = TableFor(mDot.section);
    const IText value = VoLumType::Label(12.f, VoLumColors::TEXT_BRIGHT, EAlign::Near);
    const auto name = [](bool lit) {
      return VoLumType::Label(11.f, lit ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, EAlign::Near);
    };
    std::array<float, 2> nameW{};
    std::array<float, 2> partW{};
    float total = 0.f;
    for (int i = 0; i < 2; ++i)
    {
      const int idx = i == 0 ? mDot.xi : mDot.yi;
      if (idx < 0 || (mDot.pulling && idx != mDot.active))
        continue;
      const auto at = static_cast<std::size_t>(i);
      nameW[at] = MeasureTextWidth(g, name(true), table[idx].label);
      partW[at] = kArrow + nameW[at] + kGap + MeasureTextWidth(g, value, mValues[at].c_str());
      total += partW[at] + (total > 0.f ? kBetween : 0.f);
    }
    const float width = total + 2.f * kEdge;
    const float left = ReadoutLeft(SectionBoxes(mView->open), mDot.section, mView->open, width);
    const IRECT r(left, mRECT.T, left + width, mRECT.B);
    g.FillRoundRect(IColor(250, 20, 20, 27), r, 3.f);
    g.DrawRoundRect(VoLumColors::GOLD.WithOpacity(mDot.pulling ? 0.95f : 0.6f), r.GetPadded(-0.5f), 3.f);
    float x = left + kEdge;
    for (int i = 0; i < 2; ++i)
    {
      const auto at = static_cast<std::size_t>(i);
      if (partW[at] <= 0.f)
        continue;
      const int idx = i == 0 ? mDot.xi : mDot.yi;
      const bool lit = idx == mDot.active;
      DrawArrow(g, x + 5.f, r.MH(), i == 0, lit ? VoLumColors::GOLD : VoLumColors::CREAM_DIM);
      const IRECT ink = IRECT(x + kArrow, r.T, r.R, r.B).GetVShifted(1.f);
      g.DrawText(name(lit), table[idx].label, ink);
      g.DrawText(value, mValues[at].c_str(), ink.GetReducedFromLeft(nameW[at] + kGap));
      x += partW[at] + kBetween;
    }
  }

private:
  static constexpr float kEdge = 7.f;
  static constexpr float kArrow = 15.f;
  static constexpr float kGap = 5.f;
  static constexpr float kBetween = 11.f;

  static void DrawArrow(IGraphics& g, float x, float y, bool sideways, const IColor& c)
  {
    const auto line = [&](float x0, float y0, float x1, float y1) {
      if (sideways)
        g.DrawLine(c, x + x0, y + y0, x + x1, y + y1, nullptr, 1.4f);
      else
        g.DrawLine(c, x + y0, y + x0, x + y1, y + x1, nullptr, 1.4f);
    };
    line(-5.f, 0.f, 5.f, 0.f);
    for (const float dir : {-1.f, 1.f})
      for (const float side : {-1.f, 1.f})
        line(dir * 5.f, 0.f, dir * 2.f, side * 3.f);
  }

  volum::line::LineViewPtr mView;
  volum::line::DotFocus mDot;
  std::array<std::string, 2> mValues; // sideways, up and down
};
