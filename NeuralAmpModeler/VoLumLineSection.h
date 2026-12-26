#pragma once

// One section of BUILD's signal line, open or closed.
//
// The sections draw pictures and dots and own the dragging. The settings themselves are
// VoLumLensKnob controls that the open section moves to where their dots are; a dot edits
// through them, so host gestures, undo and dirty marks have a single path.

#include "VoLumLineView.h"
#include "VoLumPrePedalCaptures.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

class VoLumLineSectionControl : public IControl
{
public:
  using Section = volum::line::Section;
  using Spot = volum::line::Spot;
  using SpotHit = volum::line::SpotHit;
  using Box = volum::line::Box;

  VoLumLineSectionControl(Section section, volum::line::LineViewPtr view)
  : IControl(volum::line::ToRect(view->Resting(section)))
  , mSection(section)
  , mView(std::move(view))
  {
  }

  Section GetSection() const { return mSection; }
  bool IsOpen() const { return mView->open == mSection; }

  // Called by the plugin's layout pass: the open section moved, or something changed that
  // no parameter tells (a renamed pedal, a new cab name).
  void Refresh()
  {
    const IRECT r = volum::line::ToRect(mView->Resting(mSection));
    if (r != mRECT)
    {
      SetTargetAndDrawRECTs(r);
      mHover = {};
      if (mView->hovered == mSection)
        mView->Hover(volum::line::kSectionCount);
    }
    mStale = true;
    Poll();
    SetDirty(false);
  }

  bool IsDirty() override
  {
    Poll();
    return IControl::IsDirty();
  }

  void OnRescale() override { mArtLayer = nullptr; }

  void Draw(IGraphics& g) override
  {
    if (mView->moving || mView->Covered())
      return;
    const Box box = MyBox();
    if (mSection == volum::line::Amp)
    {
      if (IsOpen())
        volum::line::DrawOpenAmp(g, box, mAmp, mHover, mSelectedDot);
      else
        DrawClosedAmpTo(g, box);
      return;
    }
    if (IsOpen())
      volum::line::DrawOpenEffect(g, mSection, box, {mEffect, mCapture, mHover, mSelectedDot});
    else
      volum::line::DrawClosedEffect(g, mSection, box, {mEffect, mCaptureShort, mHeadline, mHover});
  }

  // Also used by the opening move, at a position between closed and open.
  void DrawClosedAt(IGraphics& g, const Box& box)
  {
    if (mSection == volum::line::Amp)
      DrawClosedAmpTo(g, box);
    else
      volum::line::DrawClosedEffect(g, mSection, box, {mEffect, mCaptureShort, mHeadline, {}});
  }

  // A panel between closed and open, with only the picture in it.
  void DrawGrowing(IGraphics& g, const Box& box)
  {
    using namespace volum::line;
    const Box panel{box.L + 2.f, box.T + 2.f, box.R - 2.f, box.B - 2.f};
    const bool lit = mSection == Amp || (mEffect.on && !mEffect.empty);
    DrawLensPanel(g, panel, lit ? VoLumColors::GOLD.WithOpacity(0.7f) : VoLumColors::CORNER.WithOpacity(0.4f), lit);
    g.DrawLine(ink::kDim.WithOpacity(0.7f), box.L, kCenterY, box.R, kCenterY, nullptr, 1.5f);
    if (mSection == Amp)
      return;
    const float k = std::clamp((box.W() - kClosedW) / (kOpenW - kClosedW), 0.f, 1.f);
    const PicBox pic{panel.L + 6.f, panel.W() - 12.f - 90.f * k, Lerp(kCenterY, 468.f, k), Lerp(46.f, 68.f, k)};
    if (pic.w < 8.f)
      return;
    g.PathClipRegion(IRECT(panel.L, panel.T + 34.f, panel.R, panel.B - 24.f));
    DrawEffectPicture(g, mSection, mEffect, pic, k > 0.35f);
    g.PathClipRegion();
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const auto pressed = mSecondPress.Press();
    mDrag = {};
    const SpotHit hit = HitTest(x, y);
    if (hit.spot != Spot::Dot) // the card stays up while a small dot is pulled: it shows the values
      mView->Hover(volum::line::kSectionCount);
    if (mView->hooks.dismissMenus && hit.spot != Spot::Capture && hit.spot != Spot::Label
        && hit.spot != Spot::SupportTab)
      mView->hooks.dismissMenus();
    if (hit.spot != Spot::Dot)
      mView->hooks.select(kNoParameter);

    switch (hit.spot)
    {
      case Spot::Power:
        if (mEffect.empty)
          mView->hooks.chooseCapture(mSection, mRECT);
        else
          mView->hooks.togglePower(mSection);
        break;
      case Spot::Label:
        if (volum::line::IsNam(mSection))
          mView->hooks.chooseCapture(mSection, mRECT);
        else
          mView->hooks.chooseMode(mSection, LabelRect());
        break;
      case Spot::Capture: mView->hooks.chooseCapture(mSection, CaptureAnchor()); break;
      case Spot::Dot: PressDot(hit.index); break;
      case Spot::MainTab: mView->hooks.ampClick(false, false, mRECT); break;
      case Spot::SupportTab: mView->hooks.ampClick(false, true, SupportAnchor()); break;
      case Spot::Dual: mView->hooks.ampClick(true, false, mRECT); break;
      case Spot::Body:
        if (!IsOpen())
          Open();
        break;
      case Spot::None: break;
    }
    (void)mod;
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!mSecondPress.Take())
      return;
    const SpotHit hit = HitTest(x, y);
    if (hit.spot == Spot::Dot)
      ResetDot(hit.index);
    else if (hit.spot != Spot::Body)
      OnMouseDown(x, y, mod);
    mDrag = {}; // iPlug lets go of the mouse after a double-click
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    if (!mDrag.active)
      return;
    const auto& h = mDrag.handle;
    const volum::line::AxisGate before = mDrag.gate;
    mDrag.gate.Move(dX, dY, h.xi >= 0, h.yi >= 0);
    const bool fine = mod.S || mod.C;
    if (mDrag.gate.x)
      Pull(h.xi, mDrag.valueX, before.x ? dX : mDrag.gate.dx, h.perX, fine);
    if (mDrag.gate.y)
      Pull(h.yi, mDrag.valueY, before.y ? -dY : -mDrag.gate.dy, h.perY, fine);
    Poll();
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    if (!mDrag.active)
      return;
    const Drag drag = mDrag;
    mDrag = {};
    Gesture(drag.handle, false);
    if (!drag.gate.Moved())
    {
      if (!IsOpen())
        Open();
      else if (drag.wasSelected && drag.handle.xi >= 0 && drag.handle.yi >= 0)
      {
        // A second click on a dot with two settings hands the keyboard the other one.
        const int x0 = KnobParam(drag.handle.xi);
        const int y0 = KnobParam(drag.handle.yi);
        if (x0 != kNoParameter && y0 != kNoParameter)
          mView->hooks.select(IsSelected(x0) ? y0 : x0);
      }
    }
    SetDirty(false);
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    const SpotHit hit = HitTest(x, y);
    if (hit.spot != Spot::Dot)
      return;
    const auto dots = Dots();
    const auto& h = dots[hit.index];
    const int steps = mWheel.OnDelta(d);
    if (steps == 0)
      return;
    const int idx = h.xi >= 0 ? h.xi : h.yi;
    if (const int division = DivisionParam(idx); division >= 0)
    {
      const int rank = volum::line::DivisionRank(CurrentDivision(idx)) + (steps > 0 ? 1 : -1);
      mView->hooks.setDivision(
        mSection, volum::line::kDivisionByLength[std::clamp(rank, 0, volum::line::kDivisionCount - 1)]);
    }
    else if (auto* knob = UsableKnob(idx))
      for (int i = 0; i < std::abs(steps); ++i)
        knob->Nudge(steps > 0, mod.S || mod.C);
    Poll();
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const SpotHit hit = HitTest(x, y);
    if (!IsOpen() && mSection != volum::line::Amp)
      mView->Hover(mSection);
    if (hit == mHover)
      return;
    mHover = hit;
    const char* tip = "";
    if (hit.spot == Spot::Dual)
      tip = mAmp.dual ? "Back to one amp" : "Dual Amp: play a second amp beside this one";
    else if (hit.spot == Spot::SupportTab)
      tip = mAmp.supportEmpty ? "Pick a star, or choose from the list"
                              : (mAmp.supportFocused ? "Choose another SUPPORT amp" : "Edit the SUPPORT amp");
    else if (hit.spot == Spot::MainTab && mAmp.supportFocused)
      tip = "Edit the MAIN amp";
    else if (hit.spot == Spot::Capture && !mCapture.empty())
      tip = mCapture.c_str();
    else if (mSection == volum::line::Amp && !IsOpen())
      tip = "Amp controls";
    SetTooltip(tip);
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    mHover = {};
    if (mView->hovered == mSection)
      mView->Hover(volum::line::kSectionCount);
    SetTooltip("");
    SetDirty(false);
  }

private:
  struct Drag
  {
    bool active = false;
    bool wasSelected = false;
    volum::line::Handle handle;
    volum::line::AxisGate gate;
    double valueX = 0.0;
    double valueY = 0.0;
  };

  Box MyBox() const { return {mRECT.L, mRECT.T, mRECT.R, mRECT.B}; }
  Box Panel() const { return volum::line::LensPanel(MyBox()); }
  volum::line::ParamTable Table() const { return volum::line::TableFor(mSection, mAmp.supportFocused); }

  volum::line::HandleList Dots() const
  {
    using namespace volum::line;
    if (mSection == Amp)
      return IsOpen()
               ? AmpHandles(LayoutAmpLens(Panel(), mAmp.dual, mAmp.supportEmpty), mAmp.bass, mAmp.mid, mAmp.treble)
               : HandleList{};
    if (IsOpen())
      return HandlesFor(mSection, mEffect, LayoutEffectLens(mSection, mEffect.mode, Panel()).pic, true);
    return HandlesFor(mSection, mEffect, ClosedPicture(MyBox()), false);
  }

  // --- State -------------------------------------------------------------------------

  void Poll()
  {
    if (mView->Covered())
      return;
    bool changed = mStale;
    if (mSection == volum::line::Amp)
    {
      auto next = mView->hooks.amp();
      if (next.star != mAmp.star || next.art != mAmp.art)
        mArtLayer = nullptr;
      if (next != mAmp)
      {
        mAmp = std::move(next);
        changed = true;
      }
    }
    else
    {
      const auto next = mView->hooks.effect(mSection);
      if (next != mEffect || mStale)
      {
        mEffect = next;
        changed = true;
        if (volum::line::IsNam(mSection))
        {
          mCapture = mView->hooks.capture(mSection, false);
          mCaptureShort = mView->hooks.capture(mSection, true);
        }
        mHeadline = volum::line::HeadlineText(*GetDelegate(), mSection, mEffect);
      }
    }
    const int selected = IsOpen() ? SelectedDot() : -1;
    if (selected != mSelectedDot)
    {
      mSelectedDot = selected;
      SetDirty(false);
    }
    if (!changed)
      return;
    mStale = false;
    if (IsOpen())
      PlaceChildren();
    SetDirty(false);
  }

  // Puts the settings of this section where their dots and rails are.
  void PlaceChildren()
  {
    using namespace volum::line;
    const auto place = [&](int idx, const Box& box) {
      if (auto* knob = Knob(idx))
        knob->Place(ToRect(box), ToRect(box));
    };
    const auto rows = [&](const HandleList& dots, const Box& bounds) {
      const auto boxes = LabelBoxes(dots, Table(), bounds);
      for (int i = 0; i < dots.count; ++i)
      {
        Box row = boxes[static_cast<std::size_t>(i)];
        row.T += 1.f;
        for (const int idx : {dots[i].xi, dots[i].yi})
        {
          if (idx < 0)
            continue;
          row.B = row.T + kRowH;
          if (DivisionParam(idx) >= 0)
            mView->hooks.placeDivision(mSection, ToRect(row));
          else
            place(idx, row);
          row.T = row.B;
        }
      }
    };

    if (mSection == Amp)
    {
      const AmpLens l = LayoutAmpLens(Panel(), mAmp.dual, mAmp.supportEmpty);
      place(kAmpInput, RailBox(l.inputX, l.railT, l.railH));
      place(kAmpGate, RailBox(l.gateX, l.railT, l.railH));
      place(kAmpOutput, RailBox(l.outputX, l.railT, l.railH));
      rows(AmpHandles(l, mAmp.bass, mAmp.mid, mAmp.treble), ToneLabelBounds(l));
      for (const bool support : {false, true})
      {
        auto* pan = mView->hooks.knob(TableFor(Amp, support)[kAmpPan].param);
        if (!pan)
          continue;
        const Box chip = PanBox(l, support ? mAmp.panSupport : mAmp.panMain, support);
        pan->SetPanTravel(l.panR - l.panL);
        pan->Place(ToRect(Box{std::max(l.panel.L + 2.f, chip.L - 34.f), chip.T,
                              std::min(l.panel.R - 2.f, chip.R + 34.f), chip.B}),
                   ToRect(chip));
      }
      mView->hooks.placeAmp(l);
      return;
    }

    const EffectLens l = LayoutEffectLens(mSection, mEffect.mode, Panel());
    rows(HandlesFor(mSection, mEffect, l.pic, true), l.picture);
    const RailList rails = RailsFor(mSection, mEffect.mode);
    for (int i = 0; i < rails.count; ++i)
      place(rails.idx[static_cast<std::size_t>(i)],
            RailBox(l.railX[static_cast<std::size_t>(i)], l.railT, l.railH, l.railHalf));
    if (IsNam(mSection))
      place(kNamGain, RailBox(l.gainRailX, l.railT, l.railH));
  }

  // --- Hit-testing --------------------------------------------------------------------

  SpotHit HitTest(float x, float y) const
  {
    using namespace volum::line;
    const HandleList dots = Dots();
    if (!IsOpen())
    {
      if (mSection == Amp)
        return {Spot::Body};
      if (ClosedPower(MyBox()).Contains(x, y))
        return {Spot::Power};
      if (const int dot = HitHandle(dots, x, y, kSmallDotReach); dot >= 0)
        return {Spot::Dot, dot};
      if (mSection != Comp && ClosedMode(MyBox()).Contains(x, y))
        return {Spot::Label};
      return {Spot::Body};
    }
    if (mSection == Amp)
    {
      const AmpLens l = LayoutAmpLens(Panel(), mAmp.dual, mAmp.supportEmpty);
      if (l.dual.Padded(2.f).Contains(x, y))
        return {Spot::Dual};
      if (mAmp.dual && l.mainTab.Padded(1.f).Contains(x, y))
        return {Spot::MainTab};
      if (mAmp.dual && l.supportTab.Padded(1.f).Contains(x, y))
        return {Spot::SupportTab};
    }
    else if (IsNam(mSection))
    {
      const EffectLens l = LayoutEffectLens(mSection, mEffect.mode, Panel());
      if (l.capture.Contains(x, y) || (mEffect.empty && y > l.picture.T))
        return {Spot::Capture};
    }
    if (const int dot = HitHandle(dots, x, y, kBigDotReach); dot >= 0)
      return {Spot::Dot, dot};
    return {Spot::Body};
  }

  IRECT LabelRect() const { return volum::line::ToRect(volum::line::ClosedMode(MyBox())); }
  IRECT CaptureAnchor() const
  {
    return volum::line::ToRect(volum::line::LayoutEffectLens(mSection, mEffect.mode, Panel()).capture);
  }
  IRECT SupportAnchor() const
  {
    return volum::line::ToRect(volum::line::LayoutAmpLens(Panel(), mAmp.dual, mAmp.supportEmpty).supportTab);
  }

  // --- Dots ---------------------------------------------------------------------------

  VoLumLensKnob* Knob(int idx) const { return idx < 0 ? nullptr : mView->hooks.knob(Table()[idx].param); }
  // The same knob, unless its switch (EQ, NOISE GATE) has taken it out of use.
  VoLumLensKnob* UsableKnob(int idx) const
  {
    auto* knob = Knob(idx);
    return knob && !knob->IsDisabled() ? knob : nullptr;
  }
  bool IsSelected(int param) const
  {
    const auto* knob = mView->hooks.knob(param);
    return knob && knob->IsSelectedForKeyboard();
  }
  // The parameter a dot hands to the keyboard. A division has no knob to select.
  int KnobParam(int idx) const { return Knob(idx) ? Table()[idx].param : kNoParameter; }

  int DivisionParam(int idx) const
  {
    using namespace volum::line;
    if ((mSection == Section::Delay && idx == kDlyDivision) || (mSection == Trem && idx == kTrmDivision))
      return Table()[idx].param;
    return -1;
  }
  int CurrentDivision(int idx) const { return volum::line::DragToDivision(mEffect.n[static_cast<std::size_t>(idx)]); }

  int SelectedDot() const
  {
    const auto dots = Dots();
    for (int i = 0; i < dots.count; ++i)
      for (const int idx : {dots[i].xi, dots[i].yi})
        if (const auto* knob = Knob(idx); knob && knob->IsSelectedForKeyboard())
          return i;
    return -1;
  }

  double ValueOf(int idx) const
  {
    if (idx < 0)
      return 0.0;
    if (DivisionParam(idx) >= 0)
      return mEffect.n[static_cast<std::size_t>(idx)];
    const auto* knob = Knob(idx);
    return knob ? knob->GetValue() : 0.0;
  }

  void Gesture(const volum::line::Handle& h, bool begin)
  {
    for (const int idx : {h.xi, h.yi})
      if (idx >= 0)
        mView->hooks.gesture(Table()[idx].param, begin);
  }

  void PressDot(int index)
  {
    const auto dots = Dots();
    mDrag.active = true;
    mDrag.handle = dots[index];
    mDrag.valueX = ValueOf(mDrag.handle.xi);
    mDrag.valueY = ValueOf(mDrag.handle.yi);
    if (IsOpen())
    {
      const int x = KnobParam(mDrag.handle.xi);
      const int y = KnobParam(mDrag.handle.yi);
      mDrag.wasSelected = (x != kNoParameter && IsSelected(x)) || (y != kNoParameter && IsSelected(y));
      if (!mDrag.wasSelected)
        mView->hooks.select(x != kNoParameter ? x : y);
    }
    else
      mView->hooks.select(kNoParameter); // the keyboard only works on what is on screen
    Gesture(mDrag.handle, true);
  }

  void Pull(int idx, double& value, float delta, float travel, bool fine)
  {
    if (DivisionParam(idx) >= 0)
    {
      value = volum::line::DragValue(static_cast<float>(value), delta, travel, fine);
      const int next = volum::line::DragToDivision(static_cast<float>(value));
      if (next != CurrentDivision(idx))
        mView->hooks.setDivision(mSection, next);
      return;
    }
    if (auto* knob = UsableKnob(idx))
      knob->DragBy(value, delta, travel, fine);
  }

  void ResetDot(int index)
  {
    const auto h = Dots()[index];
    Gesture(h, true);
    for (const int idx : {h.xi, h.yi})
    {
      if (idx < 0)
        continue;
      if (const int division = DivisionParam(idx); division >= 0)
        mView->hooks.setDivision(mSection, static_cast<int>(GetDelegate()->GetParam(division)->GetDefault()));
      else if (auto* knob = UsableKnob(idx))
        knob->SetValueToDefault();
    }
    Gesture(h, false);
    Poll();
  }

  void Open()
  {
    mView->hooks.open(mSection);
    // An empty slot offers one thing, so the first click already offers it.
    if (volum::line::IsNam(mSection)
        && volum::DecideCaptureCardClick(false, !mEffect.empty) == volum::CaptureCardClick::FocusThenOpenPicker)
      mView->hooks.chooseCapture(mSection, CaptureAnchor());
  }
  void DrawClosedAmpTo(IGraphics& g, const Box& box)
  {
    volum::line::DrawClosedAmp(g, box, mAmp, mHover.spot != Spot::None && !mView->moving, [&](const IRECT& art) {
      if (!g.CheckLayer(mArtLayer))
      {
        g.StartLayer(this, art);
        volum::line::DrawAmpArt(g, art, mAmp);
        mArtLayer = g.EndLayer();
      }
      g.DrawFittedLayer(mArtLayer, art, nullptr);
    });
  }

  const Section mSection;
  volum::line::LineViewPtr mView;
  volum::line::EffectState mEffect;
  volum::line::AmpState mAmp;
  std::string mCapture;
  std::string mCaptureShort;
  std::string mHeadline;
  bool mStale = true;
  SpotHit mHover;
  int mSelectedDot = -1;
  Drag mDrag;
  ILayerPtr mArtLayer;
  volum::keyboard::WheelAccumulator mWheel;
  volum::ui::SecondPressGate mSecondPress;
};
