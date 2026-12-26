#pragma once

// Night Atlas: BUILD's amp browser. Every amp is a star, clean to high gain across and
// vintage to modern up. The chosen amp grows in place and carries its name, its channel
// ring and, for custom amps, edit and delete.
//
// The control pulls its state from the plugin once per UI tick (MapHooks::view) instead
// of being pushed, so a preset recall, a MIDI change or a pack import can never leave the
// map behind. While nothing moves it draws nothing: a running flight or scroll is the
// only thing that keeps it dirty.
//
// How it is drawn is in VoLumAtlasMapDraw.h, included at the end.
//
// The stars are hit where they are drawn: the picture, the pointer and a sweep all read
// StarFlight::Now(). A click in the middle of a flight lands on the star it was aimed at.
//
// Sweeping (dragging across the sky, or the wheel) moves the selection at once but loads
// a capture only when the pointer rests, so browsing never queues a model per star.

#include "VoLumAmpListScroll.h"
#include "VoLumAmpeteCatalog.h"
#include "VoLumAtlasArt.h"
#include "VoLumAtlasButtons.h"
#include "VoLumAtlasNames.h"
#include "VoLumAtlasModel.h"
#include "VoLumAtlasPick.h"
#include "VoLumBuildGlyphs.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumKeyboardModel.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

static_assert(volum::atlas::kFactoryCount == volum::kAmpCount, "every bundled amp needs a character on the map");

namespace volum::atlas
{

struct MapHooks
{
  std::function<MapView()> view;
  std::function<void(int star)> pick; // load into the lane being edited (or SUPPORT while picking)
  std::function<void()> swapLane;
  std::function<void(int channel)> setChannel;
  std::function<void()> toggleKeepPedals;
  std::function<void()> dismissMenus;
  std::function<void()> addCustom;
  std::function<void(int customIdx)> editCustom;
  std::function<void(int customIdx)> deleteCustom;
};

} // namespace volum::atlas

class VoLumAtlasMapControl : public IControl
{
public:
  using Pt = volum::atlas::Pt;
  using Box = volum::atlas::Box;
  using MapView = volum::atlas::MapView;

  VoLumAtlasMapControl(const IRECT& bounds, volum::atlas::MapMemory& memory, volum::atlas::MapHooks hooks)
  : IControl(bounds)
  , mMemory(memory)
  , mHooks(std::move(hooks))
  {
    mView = mHooks.view();
    mShown = mView.Focus();
  }

  // Names and art of the custom amps, in library order.
  void SetCustomAmps(const std::vector<std::string>& names, const std::vector<int>& arts = {})
  {
    // Rows shift when one is deleted; A/B to the wrong amp is worse than none.
    for (int* previous : {&mMemory.previous, &mMemory.previousSupport})
    {
      if (!volum::atlas::IsCustomStar(*previous))
        continue;
      const auto at = static_cast<std::size_t>(*previous - volum::atlas::kCustomBase);
      if (at >= names.size() || (at < mCustomNames.size() && names[at] != mCustomNames[at]))
        *previous = volum::atlas::kNoStar;
    }
    mCustomNames = names;
    mCustomArts = arts;
    mCustomArts.resize(mCustomNames.size(), 0);
    mHover = {};
    Relayout(false); // at once: a click may come before the next tick
    mLayoutStale = true;
    SetDirty(false);
  }

  int GetCustomCount() const { return static_cast<int>(mCustomNames.size()); }

  // Drops a sweep that has not loaded its amp yet, so a recall is never undone by it.
  void CancelPendingPick() { mPending.Cancel(); }

  // Where the amps in use lie, rings and name plates, for a card that must not cover them.
  std::vector<Box> BigStars() const
  {
    std::vector<Box> out;
    for (const int id : {mShown, PartnerId()})
    {
      if (!InSight(id))
        continue;
      const auto i = static_cast<std::size_t>(OnPage(id));
      const Pt at{mFlight.Goal()[i].x, mFlight.Goal()[i].y - Scroll()};
      const float ring = id == mShown ? volum::atlas::kRingRadius : volum::atlas::kPartnerRing;
      out.push_back({at.x - ring, at.y - ring, at.x + ring, at.y + ring});
      out.push_back(PlateOf(id, at));
    }
    return out;
  }

  // One amp on, along the walk from clean to high gain and through the customs. The wheel
  // and the Up/Down keys: a held key glides over the names and loads where it stops.
  void Step(int direction)
  {
    Preview(volum::atlas::StepStar(mShown == volum::atlas::kNoStar ? mView.main : mShown, GetCustomCount(), direction));
  }

  bool IsDirty() override
  {
    Poll();
    return IControl::IsDirty();
  }

  void OnRescale() override { mArt.Drop(); }

  void Draw(IGraphics& g) override;

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    if (mHooks.dismissMenus)
      mHooks.dismissMenus();

    mDrag = Drag::None;
    mDownX = mPointerX = x;
    mDownY = mPointerY = y;
    mSweepFrom = mView.Focus();
    const Hit hit = HitTest(x, y);
    switch (hit.zone)
    {
      case Zone::FactoryTab: ShowPage(false); break;
      case Zone::CustomTab: ShowPage(true); break;
      case Zone::KeepPedals: Call(mHooks.toggleKeepPedals); break;
      case Zone::Compare:
        if (const int previous = Previous(); previous != volum::atlas::kNoStar && mHooks.pick)
        {
          mPending.Cancel();
          mHooks.pick(previous);
        }
        break;
      case Zone::Chip:
        if (Chips()[static_cast<std::size_t>(hit.index)].focused)
          ShowShown();
        else
          Call(mHooks.swapLane);
        break;
      case Zone::Channel:
        if (mHooks.setChannel && hit.index != mView.channel)
          mHooks.setChannel(hit.index);
        break;
      case Zone::Edit:
        if (mHooks.editCustom)
          mHooks.editCustom(mShown - volum::atlas::kCustomBase);
        break;
      case Zone::Delete:
        if (mHooks.deleteCustom)
          mHooks.deleteCustom(mShown - volum::atlas::kCustomBase);
        break;
      case Zone::Add: Call(mHooks.addCustom); break;
      case Zone::Scrollbar:
      {
        IRECT track, thumb;
        ScrollGeometry(track, thumb);
        mGrabDY = y >= thumb.T && y <= thumb.B ? y - thumb.T : thumb.H() * 0.5f;
        mDrag = Drag::Scrollbar;
        ScrollThumbTo(y);
        break;
      }
      case Zone::Star:
        mDrag = Drag::Armed;
        ClickStar(StarId(hit.index));
        break;
      case Zone::Sky: mDrag = Drag::Armed; break;
      case Zone::None: break;
    }
    Poll();
    SetDirty(false);
  }

  // Buttons repeat on a fast second press. Stars do not: the first press already moved
  // the sky, so whatever is under the pointer now was never aimed at. iPlug releases the
  // mouse after a double-click, so no drag may start here.
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (!mSecondPress.Take())
      return;
    const Zone zone = HitTest(x, y).zone;
    if (zone == Zone::FactoryTab || zone == Zone::CustomTab || zone == Zone::KeepPedals || zone == Zone::Compare
        || zone == Zone::Scrollbar)
      OnMouseDown(x, y, mod);
    mDrag = Drag::None;
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    (void)dX;
    (void)dY;
    (void)mod;
    mPointerX = x;
    mPointerY = y;
    if (mDrag == Drag::Scrollbar)
    {
      ScrollThumbTo(y);
      return;
    }
    if (mDrag == Drag::Armed && std::hypot(x - mDownX, y - mDownY) > 8.f)
    {
      mDrag = Drag::Sweep;
      mHover = {};
    }
    if (mDrag == Drag::Sweep)
      SweepOver();
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    if (mDrag == Drag::Sweep)
    {
      SweepOver(); // the star under the pointer now, wherever the others have moved to
      CommitPending();
    }
    if (mDrag != Drag::None)
      SetDirty(false);
    mDrag = Drag::None;
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    (void)mod;
    // The wheel scrolls the CUSTOM page and walks the FACTORY one. A page that has nothing to
    // scroll stays put instead of jumping to another amp.
    if (mMemory.customPage)
    {
      // Touchpads stream fractions and track the finger 1:1, wheel notches glide.
      mScrollTarget = std::clamp(
        (mGliding ? mScrollTarget : mMemory.scroll) - d * (std::fabs(d) < 1.f ? 40.f : 80.f), 0.f, MaxScroll());
      if (std::fabs(d) < 1.f)
      {
        mMemory.scroll = mScrollTarget;
        mGliding = false;
      }
      else
        mGliding = true;
      SetDirty(false);
    }
    else
    {
      const int steps = mWheel.OnDelta(d);
      for (int i = 0; i < std::abs(steps); ++i)
        Step(steps > 0 ? -1 : 1);
    }
    OnMouseOver(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    mPointerX = x;
    mPointerY = y;
    Hover();
  }

  void OnMouseOut() override
  {
    mHover = {};
    if (!mTip.empty())
    {
      mTip.clear();
      SetTooltip("");
    }
    SetDirty(false);
  }

private:
  enum class Zone
  {
    None,
    Sky,
    Star,
    Channel,
    Edit,
    Delete,
    Add,
    Chip,
    FactoryTab,
    CustomTab,
    KeepPedals,
    Compare,
    Scrollbar
  };
  struct Hit
  {
    Zone zone = Zone::None;
    int index = -1;
    bool operator==(const Hit& o) const { return zone == o.zone && index == o.index; }
  };
  enum class Drag
  {
    None,
    Armed,
    Sweep,
    Scrollbar
  };
  using Clock = std::chrono::steady_clock;

  static constexpr float kNameFont = 10.5f;
  static constexpr float kFlightMs = 300.f;
  static constexpr float kNamesFrom = 0.6f; // from this zoom on a star has its ring and plate

  // A name as it stands under its star, for where the flight ends.
  struct NameTag
  {
    Box box;
    std::string text;
    std::string second; // a name in two lines
  };
  struct Title // of the chosen amp
  {
    std::string text;
    float font = 22.f;
    float half = 80.f; // of the plate
  };

  static float MsSince(Clock::time_point t)
  {
    return std::chrono::duration<float, std::milli>(Clock::now() - t).count();
  }
  static double NowMs() { return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count(); }
  static void Call(const std::function<void()>& fn)
  {
    if (fn)
      fn();
  }

  // --- State -------------------------------------------------------------------

  int StarId(int index) const { return mMemory.customPage ? volum::atlas::kCustomBase + index : index; }
  int PageCount() const { return mMemory.customPage ? GetCustomCount() : volum::atlas::kFactoryCount; }
  // Position of a star on the page being shown, -1 when it is on the other one.
  int OnPage(int id) const
  {
    if (id == volum::atlas::kNoStar || volum::atlas::IsCustomStar(id) != mMemory.customPage)
      return -1;
    const int index = mMemory.customPage ? id - volum::atlas::kCustomBase : id;
    return index < PageCount() ? index : -1;
  }
  float Scroll() const { return mMemory.customPage ? mMemory.scroll : 0.f; }
  float MaxScroll() const { return volum::atlas::CustomMaxScroll(mFlight.Goal(), OnPage(mShown), OnPage(PartnerId())); }
  // One amp can fill both lanes; then there is no second star to draw.
  int PartnerId() const { return mView.Partner() == mShown ? volum::atlas::kNoStar : mView.Partner(); }
  // The amp A/B goes back to.
  int Previous() const
  {
    const int id = volum::atlas::PreviousStar(mMemory, mView);
    return id - volum::atlas::kCustomBase < GetCustomCount() ? id : volum::atlas::kNoStar;
  }

  // On this page and not scrolled away. A glide counts as done, so nothing blinks.
  bool InSight(int id) const
  {
    const int i = OnPage(id);
    if (i < 0 || !mMemory.customPage)
      return i >= 0;
    const float y = mFlight.Goal()[static_cast<std::size_t>(i)].y - (mGliding ? mScrollTarget : mMemory.scroll);
    return y > volum::atlas::kCustomClipT + 4.f && y < mRECT.B - 4.f;
  }
  std::vector<volum::atlas::Chip> Chips() const
  {
    return volum::atlas::ChipsFor(mView, mShown, [this](int id) { return InSight(id); });
  }
  bool ShowsLaneHint() const { return mView.pickingSupport || (mView.dual && mView.supportFocused); }
  // How far the button row reaches, for the factory stars that would like to stand behind it.
  float RowRight() const
  {
    using namespace volum::atlas;
    if (!mMemory.customPage && !Chips().empty())
      return kMapR;
    return ShowsLaneHint() ? kLaneHint.R : kCompare.R;
  }

  void Poll()
  {
    const MapView view = mHooks.view();
    const bool first = !mMemory.pageKnown;
    if (view != mView || first || mLayoutStale)
    {
      volum::atlas::RememberPrevious(mMemory, mView, view, mDrag == Drag::Sweep ? mSweepFrom : volum::atlas::kNoStar);
      const int partnerBefore = PartnerId();
      mView = view;
      bool moved = first || mLayoutStale;
      const int focus = view.Focus();
      if (!mPending.Active() && (focus != mShown || first))
      {
        mShown = focus;
        if (volum::atlas::IsCustomStar(focus) != mMemory.customPage)
          SwitchPage(volum::atlas::IsCustomStar(focus));
        mReveal = true;
        moved = true;
      }
      mMemory.pageKnown = true;
      if (moved || PartnerId() != partnerBefore || RowRight() != mRowRight)
        Relayout(!first && !view.covered && !mLayoutStale);
      mNames.clear(); // the button row may have filled up or emptied
      SetDirty(false);
    }

    if (mPending.Rested(NowMs()))
      CommitPending();

    if (mFlight.Flying())
    {
      mFlight.Advance(mView.covered ? 1.f : MsSince(mFlightStart) / kFlightMs);
      // The stars move under a resting pointer.
      if (mDrag == Drag::Sweep)
        SweepOver();
      else if (mHover.zone != Zone::None)
        Hover();
      SetDirty(false);
    }
    if (mGliding)
    {
      const float gap = mScrollTarget - mMemory.scroll;
      if (std::fabs(gap) < 0.6f)
      {
        mMemory.scroll = mScrollTarget;
        mGliding = false;
      }
      else
        mMemory.scroll += gap * 0.35f;
      if (mHover.zone != Zone::None)
        Hover();
      SetDirty(false);
    }
    // After opening, the big star pictures are prepared one per frame so the first visit
    // to an amp does not stall. Then this stops for good.
    if (mPainted && !mView.covered && !mFlight.Flying() && !mArt.Warm())
      SetDirty(false);
  }

  void Relayout(bool animate)
  {
    const int chosen = OnPage(mShown);
    const int partner = OnPage(PartnerId());
    mRowRight = RowRight();
    std::vector<Pt> next = volum::atlas::LayoutStars(mMemory.customPage, PageCount(), chosen, partner, mRowRight);
    std::vector<float> zoom(next.size(), 0.f);
    if (partner >= 0)
      zoom[static_cast<std::size_t>(partner)] = volum::atlas::kPartnerZoom;
    if (chosen >= 0)
      zoom[static_cast<std::size_t>(chosen)] = 1.f;

    mFlight.Go(std::move(next), std::move(zoom), animate && mPageOfStars == mMemory.customPage);
    mFlightStart = Clock::now();
    mNames.clear(); // placed again with the next frame, which can measure text
    mPageOfStars = mMemory.customPage;
    mLayoutStale = false;
    if (mReveal && mMemory.customPage && chosen >= 0 && mDrag != Drag::Sweep)
      Reveal(chosen, animate);
    mReveal = false;
  }

  void Reveal(int index, bool glide)
  {
    mScrollTarget =
      volum::atlas::ScrollToShow(mFlight.Goal()[static_cast<std::size_t>(index)].y, mMemory.scroll, MaxScroll());
    mGliding = glide;
    if (!glide)
      mMemory.scroll = mScrollTarget;
    SetDirty(false);
  }

  // The amp being edited, from wherever it is.
  void ShowShown()
  {
    if (const int here = OnPage(mShown); here >= 0)
      Reveal(here, true);
    else
      ShowPage(!mMemory.customPage);
  }

  // Where the stars are drawn at this moment. Everything the pointer does reads this.
  const std::vector<Pt>& Stars() const { return mFlight.Now(); }
  float Zoom(int i) const { return mFlight.Zooms()[static_cast<std::size_t>(i)]; }

  void SwitchPage(bool custom)
  {
    mMemory.customPage = custom;
    mGliding = false;
    mLayoutStale = true;
    mHover = {};
  }

  void ShowPage(bool custom)
  {
    if (mMemory.customPage == custom)
      return;
    CommitPending();
    SwitchPage(custom);
    mReveal = true;
    Relayout(false);
  }

  void SweepOver()
  {
    const int nearest = volum::atlas::NearestStar(Stars(), Scroll(), mPointerX, mPointerY, OnPage(mShown));
    if (nearest >= 0)
      Preview(StarId(nearest));
  }

  void ClickStar(int id)
  {
    using volum::atlas::StarClick;
    mPending.Cancel();
    switch (volum::atlas::ClickMeans(mView, mShown, id))
    {
      case StarClick::Nothing: break;
      case StarClick::SwapLane: Call(mHooks.swapLane); break;
      case StarClick::Pick:
        if (mHooks.pick)
          mHooks.pick(id);
        break;
    }
  }

  // The selection moves now, the capture loads when the pointer rests.
  void Preview(int id)
  {
    if (id == mShown || id == volum::atlas::kNoStar)
      return;
    mPending.Rest(id, NowMs());
    mShown = id;
    if (volum::atlas::IsCustomStar(id) != mMemory.customPage)
      SwitchPage(volum::atlas::IsCustomStar(id));
    mReveal = true;
    Relayout(true);
    SetDirty(false);
  }

  void CommitPending()
  {
    const int id = mPending.Take();
    if (id == volum::atlas::kNoStar)
      return;
    if ((id != mView.Focus() || mView.pickingSupport) && mHooks.pick)
      mHooks.pick(id);
    Poll(); // settles on what the plugin really loaded
  }

  // --- Hit-testing ---------------------------------------------------------------

  Hit HitTest(float x, float y) const
  {
    using namespace volum::atlas;
    if (kFactoryTab.Contains(x, y))
      return {Zone::FactoryTab};
    if (kCustomTab.Contains(x, y))
      return {Zone::CustomTab};
    if (kKeepPedals.Contains(x, y))
      return {Zone::KeepPedals};
    if ((Previous() != kNoStar ? kCompare : kCompareIdle).Contains(x, y))
      return {Zone::Compare};
    const auto chips = Chips();
    for (std::size_t i = 0; i < chips.size(); ++i)
      if (ChipBox(i, chips.size()).Contains(x, y))
        return {Zone::Chip, static_cast<int>(i)};
    if (mMemory.customPage)
    {
      if (MaxScroll() > 0.f && x >= kMapR - 14.f)
        return {Zone::Scrollbar};
      if (y < kCustomClipT)
        return {Zone::Sky};
    }
    if (!mRECT.Contains(x, y))
      return {};
    // A picture first: what looks like a star is that star, also in front of a bigger one.
    if (const int star = HitStarCore(Stars(), mFlight.Zooms(), Scroll(), x, y); star >= 0)
      return {Zone::Star, star};
    const int chosen = OnPage(mShown);
    if (chosen >= 0 && Zoom(chosen) > kNamesFrom)
    {
      const Pt& c = Stars()[static_cast<std::size_t>(chosen)];
      if (mMemory.customPage && Zoom(chosen) >= 0.9f)
      {
        if (EditButton(c, Scroll()).Contains(x, y))
          return {Zone::Edit};
        if (DeleteButton(c, Scroll()).Contains(x, y))
          return {Zone::Delete};
      }
      if (const int arc = HitChannelArc(c, Scroll(), mView.channelCount, x, y); arc >= 0)
        return {Zone::Channel, arc};
      if (PlateOf(mShown, {c.x, c.y - Scroll()}).Contains(x, y))
        return {Zone::Star, chosen};
    }
    if (const int star = HitStar(Stars(), mFlight.Zooms(), NamesNow(), Scroll(), x, y); star >= 0)
      return {Zone::Star, star};
    if (mMemory.customPage && AddAmpBox(Scroll()).Contains(x, y))
      return {Zone::Add};
    return {Zone::Sky};
  }

  // What the pointer is on, with the tooltip that goes with it.
  void Hover()
  {
    const Hit hit = HitTest(mPointerX, mPointerY);
    if (hit == mHover)
      return;
    mHover = hit;
    std::string tip;
    switch (hit.zone)
    {
      case Zone::KeepPedals:
        tip = mView.keepPedals ? "PRE and POST stay while you change amps. Unlock to go back to this amp's own pedals"
                               : "Keep PRE and POST while you try other amps";
        break;
      case Zone::Compare:
        tip = Previous() != volum::atlas::kNoStar
                ? std::string("Back to ") + NameOf(Previous())
                : "Back and forth between two amps, once you have picked a second one";
        break;
      case Zone::Chip:
      {
        const auto chip = Chips()[static_cast<std::size_t>(hit.index)];
        tip = chip.focused ? "Show this amp on the map" : (chip.support ? "Edit the SUPPORT amp" : "Edit the MAIN amp");
        break;
      }
      case Zone::Star:
        if (StarId(hit.index) == PartnerId() && !mView.pickingSupport)
          tip = mView.supportFocused ? "Edit the MAIN amp" : "Edit the SUPPORT amp";
        break;
      case Zone::Channel: tip = "Channel"; break;
      case Zone::Edit: tip = "Edit custom amp"; break;
      case Zone::Delete: tip = "Delete custom amp"; break;
      case Zone::Add: tip = "Create a custom amp"; break;
      default: break;
    }
    if (mTip != tip)
    {
      mTip = tip;
      SetTooltip(mTip.c_str());
    }
    SetDirty(false);
  }

  // The names travel with their stars.
  Box NameNow(int i) const
  {
    const auto at = static_cast<std::size_t>(i);
    if (at >= mNames.size() || mNames[at].box.W() <= 0.f)
      return {};
    const float dx = Stars()[at].x - mFlight.Goal()[at].x;
    const float dy = Stars()[at].y - mFlight.Goal()[at].y;
    const Box& b = mNames[at].box;
    return {b.L + dx, b.T + dy, b.R + dx, b.B + dy};
  }
  std::vector<Box> NamesNow() const
  {
    std::vector<Box> names;
    for (int i = 0; i < static_cast<int>(mNames.size()); ++i)
      names.push_back(NameNow(i));
    return names;
  }

  // The name plate of an amp in use, for a star at `at` on the screen.
  Box PlateOf(int id, const Pt& at) const
  {
    if (id == mShown)
      return volum::atlas::ChosenPlate(at, mTitle.half, volum::atlas::IsCustomStar(id));
    const int i = OnPage(id);
    if (i < 0 || i >= static_cast<int>(std::min(mNames.size(), mFlight.Goal().size())))
      return volum::atlas::PartnerPlate(at, 58.f); // not measured yet
    const Box& b = mNames[static_cast<std::size_t>(i)].box;
    const float dx = at.x - mFlight.Goal()[static_cast<std::size_t>(i)].x;
    const float dy = at.y - mFlight.Goal()[static_cast<std::size_t>(i)].y;
    return {b.L + dx, b.T + dy, b.R + dx, b.B + dy};
  }

  void ScrollGeometry(IRECT& track, IRECT& thumb) const
  {
    const float view = mRECT.H();
    const auto m =
      volum::amplist::ComputeScroll(mRECT.T + 2.f, mRECT.B - 2.f, view - 4.f, view - 4.f + MaxScroll(), Scroll());
    track = IRECT(mRECT.R - 8.f, m.trackTop, mRECT.R - 4.f, m.trackTop + m.trackH);
    thumb = IRECT(track.L, m.thumbY, track.R, m.thumbY + m.thumbH);
  }

  void ScrollThumbTo(float y)
  {
    IRECT track, thumb;
    ScrollGeometry(track, thumb);
    const float room = track.H() - thumb.H();
    if (room <= 0.f)
      return;
    mMemory.scroll = std::clamp((y - mGrabDY - track.T) / room, 0.f, 1.f) * MaxScroll();
    mGliding = false;
    SetDirty(false);
  }

  // --- Layers --------------------------------------------------------------------

  ILayerPtr& ArtLayer(IGraphics& g, int id, bool big)
  {
    if (!volum::atlas::IsCustomStar(id))
      return mArt.Factory(g, this, id, big);
    const auto index = static_cast<std::size_t>(id - volum::atlas::kCustomBase);
    return mArt.Custom(g, this, index < mCustomArts.size() ? mCustomArts[index] : 0, big);
  }

  // What stands in the button row right now; names of nearby stars use the rest of it.
  std::vector<Box> ButtonRow() const
  {
    using namespace volum::atlas;
    std::vector<Box> row{kFactoryTab, kCustomTab, kKeepPedals, Previous() != kNoStar ? kCompare : kCompareIdle};
    if (ShowsLaneHint())
      row.push_back(kLaneHint);
    const std::size_t chips = Chips().size();
    for (std::size_t i = 0; i < chips; ++i)
      row.push_back(ChipBox(i, chips));
    return row;
  }

  // Fits every name of the page once per layout.
  void FitNames(IGraphics& g);

  // Building a layer resets the clip region, so everything the page needs is built before
  // the first star is drawn.
  void EnsureLayers(IGraphics& g)
  {
    if (mNames.size() != Stars().size())
      FitNames(g);
    mArt.Sky(g, this, mMemory.customPage);
    for (int i = 0; i < static_cast<int>(Stars().size()); ++i)
      if (Visible(i))
        ArtLayer(g, StarId(i), Zoom(i) > 0.2f);
    for (const auto& chip : Chips())
      ArtLayer(g, chip.id, false);
    if (mPainted)
      mArt.WarmOne(g, this);
    mPainted = true;
  }

  bool Visible(int i) const
  {
    const float y = Stars()[static_cast<std::size_t>(i)].y - Scroll();
    return y > mRECT.T - 100.f && y < mRECT.B + 100.f;
  }

  // --- Drawing ---------------------------------------------------------------------

  IColor LaneColor() const { return mView.dual && mView.supportFocused ? VoLumColors::TEAL : VoLumColors::GOLD; }
  IColor PartnerColor() const { return mView.supportFocused ? VoLumColors::GOLD : VoLumColors::TEAL; }
  static const char* LaneName(bool support) { return support ? "SUPPORT" : "MAIN"; }

  const char* NameOf(int id) const
  {
    if (volum::atlas::IsCustomStar(id))
    {
      const auto index = static_cast<std::size_t>(id - volum::atlas::kCustomBase);
      return index < mCustomNames.size() ? mCustomNames[index].c_str() : "";
    }
    return id >= 0 && id < volum::kAmpCount ? volum::kAmps[id].displayName : "";
  }

  // The words MODERN and VINTAGE; the rest of the scales is part of the sky.
  void DrawSideWords(IGraphics& g) const;
  void DrawPaths(IGraphics& g) const;

  // Small stars first, so the chosen amp always lies on top.
  std::vector<int> DrawOrder() const
  {
    std::vector<int> order;
    for (int i = 0; i < static_cast<int>(Stars().size()); ++i)
      if (Visible(i))
        order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return Zoom(a) < Zoom(b); });
    return order;
  }

  void DrawStar(IGraphics& g, int i);

  void DrawChosen(IGraphics& g, int id, float x, float y, float z);

  void DrawName(IGraphics& g, int i, bool hot, bool partner) const;

  // The star under the pointer: its whole name and how the amp sounds. On top of everything
  // except the names of the amps in use.
  void DrawStarCard(IGraphics& g) const;

  void DrawAddAmp(IGraphics& g) const;

  void DrawRow(IGraphics& g);

  volum::atlas::MapMemory& mMemory;
  volum::atlas::MapHooks mHooks;
  MapView mView;
  int mShown = 0; // the star drawn as chosen; ahead of the plugin while sweeping

  std::vector<std::string> mCustomNames;
  std::vector<int> mCustomArts;

  volum::atlas::StarFlight mFlight;
  Clock::time_point mFlightStart{};
  std::vector<NameTag> mNames; // empty until the next frame has measured them
  Title mTitle;
  float mRowRight = 0.f;
  bool mPageOfStars = false;
  bool mLayoutStale = true;
  bool mReveal = false;

  bool mGliding = false;
  float mScrollTarget = 0.f;
  float mGrabDY = 0.f;

  volum::atlas::RestingPick mPending;
  int mSweepFrom = volum::atlas::kNoStar;

  Drag mDrag = Drag::None;
  float mDownX = 0.f;
  float mDownY = 0.f;
  float mPointerX = 0.f;
  float mPointerY = 0.f;
  Hit mHover;
  std::string mTip;
  volum::keyboard::WheelAccumulator mWheel;
  volum::ui::SecondPressGate mSecondPress;

  volum::atlas::ArtLayers mArt;
  bool mPainted = false;
};

#include "VoLumAtlasMapDraw.h"
