#pragma once

// What the controls of BUILD's signal line share (state, hooks into the plugin, the
// opening move) plus the two that lie around the sections: the band and its brackets.
//
// Like the map, every control here pulls its state once per UI tick and repaints only
// when something changed, so a preset recall, host automation or a MIDI switch shows up
// without anyone pushing it, and a resting line costs nothing.

#include "VoLumLineDrag.h"
#include "VoLumSignalLineDraw.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace volum::line
{

struct LockState
{
  bool locked = false;
  bool canStore = false; // locked and different from what the amp has saved
  bool operator==(const LockState& o) const { return locked == o.locked && canStore == o.canStore; }
  bool operator!=(const LockState& o) const { return !(*this == o); }
};

struct LineHooks
{
  std::function<EffectState(Section)> effect;
  std::function<std::string(Section, bool brief)> capture; // name of a NAM slot's pedal
  std::function<AmpState()> amp;
  std::function<void(Section)> open;
  std::function<void(Section)> togglePower;
  std::function<void(Section, const IRECT& anchor)> chooseMode;
  std::function<void(Section, const IRECT& anchor)> chooseCapture;
  std::function<void(Section, int division)> setDivision;
  std::function<VoLumLensKnob*(int param)> knob;
  std::function<void(int param)> select; // for the keyboard; kNoParameter clears
  std::function<void(int param, bool begin)> gesture;
  std::function<void(bool dualChip, bool supportHalf, const IRECT& anchor)> ampClick;
  std::function<void(const AmpLens&)> placeAmp; // everything in the AMP lens that is not a knob
  std::function<void(Section, const IRECT& row)> placeDivision;
  std::function<LockState(bool post)> lock;
  std::function<void(bool post)> toggleLock;
  std::function<void(bool post)> store;
  std::function<void()> dismissMenus;
  std::function<std::vector<Box>()> keepClear; // what the hover card may not stand on
  std::function<bool()> covered; // PLAY is on top
};

// Shared by all controls of the band.
struct LineView
{
  using Clock = std::chrono::steady_clock;
  static constexpr float kMoveMs = 230.f;

  LineHooks hooks;
  Section open = Amp;
  Section from = Amp;
  bool moving = false;
  Clock::time_point movedAt{};
  Section hovered = kSectionCount; // a closed section under the pointer
  Clock::time_point hoveredAt{};
  DotFocus dot; // of a closed section, under the pointer or pulled

  static float MsSince(Clock::time_point t)
  {
    return std::chrono::duration<float, std::milli>(Clock::now() - t).count();
  }
  float Progress() const { return moving ? geom::EaseOut(MsSince(movedAt) / kMoveMs) : 1.f; }
  std::array<Box, kSectionCount> Boxes() const { return SectionBoxes(open, from, Progress()); }
  Box Resting(Section s) const { return SectionBoxes(open)[static_cast<std::size_t>(s)]; }
  bool Covered() const { return hooks.covered && hooks.covered(); }

  void Hover(Section s)
  {
    if (hovered == s)
      return;
    hovered = s;
    hoveredAt = Clock::now();
  }
};

using LineViewPtr = std::shared_ptr<LineView>;

} // namespace volum::line

// The band itself: gradient, brass edge and the line into and out of the sections.
class VoLumLineBandControl : public IControl
{
public:
  explicit VoLumLineBandControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    using namespace volum::line;
    DrawBandFill(g, mRECT);
    g.DrawLine(VoLumColors::CORNER.WithOpacity(0.42f), mRECT.L, mRECT.T + 0.5f, mRECT.R, mRECT.T + 0.5f);
    g.DrawLine(ink::kTeal, 26.f, kCenterY, kLineL + 0.5f, kCenterY, nullptr, 1.5f);
    g.DrawLine(ink::kTeal, kLineR - 0.5f, kCenterY, 802.f, kCenterY, nullptr, 1.5f);
    g.DrawText(VoLumType::Label(11.f, VoLumColors::GOLD_DIM), "IN", IRECT(4.f, 331.f, 34.f, 347.f));
  }
};

// PRE or POST: which sections belong together, the lock that keeps them while the amp
// changes, and the arrow that stores them into the amp.
class VoLumLineBracketControl : public IControl
{
public:
  VoLumLineBracketControl(const IRECT& bounds, bool post, volum::line::LineViewPtr view)
  : IControl(bounds)
  , mPost(post)
  , mView(std::move(view))
  {
  }

  bool IsDirty() override
  {
    const auto state = mView->hooks.lock(mPost);
    if (state != mState || mView->moving || mView->open != mOpen)
    {
      mState = state;
      mOpen = mView->moving ? volum::line::kSectionCount : mView->open; // one more paint at rest
      SetDirty(false);
    }
    return IControl::IsDirty();
  }

  bool IsHit(float x, float y) const override { return Button(x, y) != 0; }

  void Draw(IGraphics& g) override
  {
    if (mView->Covered())
      return;
    const auto b = Shape();
    const IColor line = mState.locked ? VoLumColors::GOLD : VoLumColors::CORNER.WithOpacity(0.5f);
    const float y = 334.f;
    g.DrawLine(line, b.span.L, y + 6.f, b.span.L, y);
    g.DrawLine(line, b.span.L, y, b.labelL - 5.f, y);
    g.DrawLine(line, (mState.canStore ? b.store.R : b.lock.R) + 3.f, y, b.span.R, y);
    g.DrawLine(line, b.span.R, y, b.span.R, y + 6.f);
    g.DrawText(VoLumType::Label(11.f, mState.locked ? VoLumColors::GOLD : VoLumColors::CREAM_DIM, EAlign::Near),
               mPost ? "POST" : "PRE", IRECT(b.labelL, y - 8.f, b.labelR + 4.f, y + 9.f));
    volum::glyph::DrawLock(g, volum::line::ToRect(b.lock).GetCentredInside(16.f, 16.f), mState.locked, mHovered == 1);
    if (mState.canStore)
      volum::glyph::DrawStore(g, volum::line::ToRect(b.store).GetCentredInside(16.f, 16.f), mHovered == 2);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    if (mView->hooks.dismissMenus)
      mView->hooks.dismissMenus();
    const int button = Button(x, y);
    if (button == 1)
      mView->hooks.toggleLock(mPost);
    else if (button == 2)
      mView->hooks.store(mPost);
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const int button = Button(x, y);
    if (button == mHovered)
      return;
    mHovered = button;
    const char* tip = "";
    if (button == 1)
      tip = mPost ? (mState.locked ? "POST stays while you change amps. Unlock to go back to this amp's own POST"
                                   : "Keep POST while you change amps")
                  : (mState.locked ? "PRE stays while you change amps. Unlock to go back to this amp's own PRE"
                                   : "Keep PRE while you change amps");
    else if (button == 2)
      tip = mPost ? "Store this POST in the current amp" : "Store this PRE in the current amp";
    SetTooltip(tip);
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHovered = 0;
    SetDirty(false);
  }

private:
  volum::line::Bracket Shape() const { return volum::line::BracketFor(mView->Boxes(), mPost, mState.canStore); }
  int Button(float x, float y) const
  {
    const auto b = Shape();
    if (b.lock.Contains(x, y))
      return 1;
    return mState.canStore && b.store.Contains(x, y) ? 2 : 0;
  }

  const bool mPost;
  volum::line::LineViewPtr mView;
  volum::line::LockState mState;
  volum::line::Section mOpen = volum::line::kSectionCount;
  int mHovered = 0;
  volum::ui::SecondPressGate mSecondPress;
};
