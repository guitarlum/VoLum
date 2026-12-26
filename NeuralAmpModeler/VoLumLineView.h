#pragma once

// What the controls of BUILD's signal line share (live state, hooks into the plugin, the
// glides of the stars) plus the two that lie around the pedals: the band and its brackets.
//
// Like the map, every control here pulls its state once per UI tick and repaints only
// when something changed, so a preset recall, host automation or a MIDI switch shows up
// without anyone pushing it, and a resting line costs nothing.

#include "VoLumBuildGlyphs.h"
#include "VoLumColorHelpers.h"
#include "VoLumSecondPress.h"
#include "VoLumSignalLineLayout.h"
#include "VoLumSignalPictures.h"
#include "VoLumStarGlide.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace volum::line
{

struct LockState
{
  bool locked = false;
  bool canStore = false; // locked and different from what the amp has saved
  bool operator==(const LockState& o) const { return locked == o.locked && canStore == o.canStore; }
  bool operator!=(const LockState& o) const { return !(*this == o); }
};

// What the amp strip shows besides its settings, for the lane being edited.
struct AmpState
{
  std::string name;
  bool dual = false;
  bool supportFocused = false;
  bool supportEmpty = true;

  bool operator==(const AmpState& o) const
  {
    return name == o.name && dual == o.dual && supportFocused == o.supportFocused && supportEmpty == o.supportEmpty;
  }
  bool operator!=(const AmpState& o) const { return !(*this == o); }
};

struct LineHooks
{
  std::function<float(int param)> value; // 0..1 along its thread
  std::function<EffectState(Section)> effect; // switches and modes; LineView::Effect adds the settings
  std::function<std::string(Section)> capture; // name of a NAM slot's pedal
  std::function<AmpState()> amp;
  std::function<Section()> focus; // what the keyboard works on
  std::function<void(Section)> focusOn;
  std::function<void(Section, const IRECT& anchor)> chooseCapture;
  std::function<void(bool dualChip, bool supportHalf, const IRECT& anchor)> ampClick;
  std::function<LockState(bool post)> lock;
  std::function<void(bool post)> toggleLock;
  std::function<void(bool post)> store;
  std::function<void()> dismissMenus;
  std::function<bool()> covered; // PLAY is on top
};

// Shared by all controls of the band.
class LineView
{
public:
  LineHooks hooks;

  bool Covered() const { return hooks.covered && hooks.covered(); }

  // Where a setting's star is right now. A row and the picture above it ask the same
  // glide, so both arrive together.
  float Shown(int param)
  {
    auto& glide = mGlides[static_cast<std::size_t>(param)];
    const double now = Now();
    glide.Aim(hooks.value(param), now);
    return glide.At(now);
  }

  // The pointer or a key moved the star itself: no glide.
  void Place(int param) { mGlides[static_cast<std::size_t>(param)].Place(hooks.value(param)); }

  // An effect as it looks right now, gliding stars included.
  EffectState Effect(Section section)
  {
    EffectState e = hooks.effect(section);
    const ParamTable table = TableFor(section);
    for (int i = 0; i < table.count; ++i)
      e.n[static_cast<std::size_t>(i)] = Shown(table[i].param);
    return e;
  }

private:
  static double Now()
  {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
  }

  std::array<Glide, kNumParams> mGlides{};
};

using LineViewPtr = std::shared_ptr<LineView>;

// Largest font between `size` and `least` that fits, then an ellipsis.
inline IText FittedLabel(IGraphics& g, float size, const IColor& color, const char* text, float width,
                         float least = 9.f, EAlign align = EAlign::Center)
{
  while (size > least && MeasureTextWidth(g, VoLumType::Label(size, color), text) > width)
    size -= 0.5f;
  return VoLumType::Label(size, color, align);
}

inline void DrawFitted(IGraphics& g, float size, const IColor& color, const char* text, const IRECT& r,
                       float least = 9.f, EAlign align = EAlign::Center)
{
  const IText style = FittedLabel(g, size, color, text, r.W(), least, align);
  g.DrawText(style, FitTextToWidth(g, style, text, r.W()).c_str(), r);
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

} // namespace volum::line

// The band itself: night sky, the brass edge, and the line where it is not a pedal's. All
// of it stands still, so it is painted once and kept.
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
    if (!g.CheckLayer(mLayer))
    {
      g.StartLayer(this, mRECT);
      DrawBackdrop(g);
      mLayer = g.EndLayer();
    }
    g.DrawLayer(mLayer);
  }

private:
  void DrawBackdrop(IGraphics& g) const
  {
    using namespace volum::line;
    FillVGradient(g, mRECT, IColor(255, 18, 19, 28), IColor(255, 9, 10, 15));
    // The map's sky goes on below its horizon, much fainter.
    unsigned seed = 7u;
    const auto next = [&seed] {
      seed = seed * 1664525u + 1013904223u;
      return static_cast<float>(seed >> 8) / 16777216.f;
    };
    for (int i = 0; i < 170; ++i)
    {
      const float x = mRECT.L + next() * mRECT.W();
      const float y = mRECT.T + next() * mRECT.H();
      const float size = next();
      g.FillCircle(IColor(255, 190, 205, 230).WithOpacity(0.05f + 0.13f * size), x, y, 0.4f + 0.5f * size);
    }
    g.DrawLine(VoLumColors::CORNER.WithOpacity(0.42f), mRECT.L, mRECT.T + 0.5f, mRECT.R, mRECT.T + 0.5f);

    // Between the pedals: a hairline that fades out before it reaches the line.
    for (int s = Pitch; s < kSectionCount; ++s)
    {
      if (s == Amp || s == Chorus || s == Pitch)
        continue;
      const float x = ColumnBox(static_cast<Section>(s)).L;
      g.DrawLine(VoLumColors::CORNER.WithOpacity(0.14f), x, kModesT, x, kColumnB - 4.f);
    }

    // IN, up into the amp and back down, OUT.
    const float amp = (ColumnBox(Nam2).R + kPostL) * 0.5f;
    const float preR = ColumnBox(Nam2).R;
    g.PathMoveTo(24.f, kLineY);
    g.PathLineTo(kPreL, kLineY);
    g.PathMoveTo(preR, kLineY);
    g.PathCubicBezierTo(amp - 2.f, kLineY, amp - 3.f, kLineY - 8.f, amp - 3.f, kStripB);
    g.PathMoveTo(amp + 3.f, kStripB);
    g.PathCubicBezierTo(amp + 3.f, kLineY - 8.f, amp + 2.f, kLineY, kPostL, kLineY);
    g.PathMoveTo(ColumnBox(Trem).R, kLineY);
    g.PathLineTo(803.f, kLineY);
    g.PathStroke(ink::kTeal.WithOpacity(0.85f), 1.5f, volum::glyph::RoundStroke());
    g.DrawText(VoLumType::Label(11.f, VoLumColors::GOLD_DIM), "IN", IRECT(4.f, 331.f, 34.f, 347.f));
  }

  ILayerPtr mLayer;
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
    if (state != mState)
    {
      mState = state;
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
    const float y = b.span.MH();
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
  volum::line::Bracket Shape() const { return volum::line::BracketFor(mPost, mState.canStore); }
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
  int mHovered = 0;
  volum::ui::SecondPressGate mSecondPress;
};
