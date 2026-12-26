#pragma once

// BUILD's signal line: the band under the star map. Nine sections, one of them open.
// VoLumLineView.h has the shared state and the brackets, VoLumLineSection.h a section;
// here are the two controls that work on all nine: the opening move and the hover card.

#include "VoLumLineSection.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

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
        {
          Hide(true);
          mShown = kSectionCount;
        }
        mState = next;
        SetDirty(false);
      }
    }
    return IControl::IsDirty();
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    if (mShown == kSectionCount)
      return;
    const bool on = mState.on && !mState.empty;
    const IRECT r = mRECT.GetPadded(-2.f);
    g.FillRoundRect(IColor(250, 20, 20, 27), r, 4.f);
    g.DrawRoundRect((on ? VoLumColors::GOLD : VoLumColors::CORNER).WithOpacity(0.7f), r, 4.f);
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

  void Show()
  {
    using namespace volum::line;
    mState = mView->hooks.effect(mShown);
    const float h = 48.f + kRow * static_cast<float>(RowsFor(mState));
    const float cx = mView->Resting(mShown).MW();
    const float w = mState.empty ? 210.f : kWidth;
    const float l = std::clamp(cx - w * 0.5f, 6.f, 894.f - w);
    SetTargetAndDrawRECTs(IRECT(l, kBandT + 2.f - h, l + w, kBandT + 2.f));
    Hide(false);
  }

  volum::line::LineViewPtr mView;
  volum::line::Section mShown = volum::line::kSectionCount;
  volum::line::EffectState mState;
};
