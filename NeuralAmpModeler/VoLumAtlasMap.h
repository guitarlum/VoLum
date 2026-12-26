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
// Sweeping (dragging across the sky, or the wheel) moves the selection at once but loads
// a capture only when the pointer rests, so browsing never queues a model per star.

#include "VoLumAmpListScroll.h"
#include "VoLumAmpeteCatalog.h"
#include "VoLumAtlasArt.h"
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
    mCustomNames = names;
    mCustomArts = arts;
    mCustomArts.resize(mCustomNames.size(), 0);
    mCustomBase = volum::atlas::CustomBase(static_cast<int>(mCustomNames.size()));
    // Rows shift when one is deleted; a trail to the wrong amp is worse than none.
    if (volum::atlas::IsCustomStar(mMemory.previous))
      mMemory.previous = volum::atlas::kNoStar;
    mLayoutStale = true;
    SetDirty(false);
  }

  int GetCustomCount() const { return static_cast<int>(mCustomNames.size()); }

  // Drops a sweep that has not loaded its amp yet, so a recall is never undone by it.
  void CancelPendingPick() { mPending.Cancel(); }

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

  void Draw(IGraphics& g) override
  {
    if (mView.covered)
      return;
    const bool custom = mMemory.customPage;
    EnsureLayers(g);
    if (custom)
      mMemory.scroll = std::clamp(mMemory.scroll, 0.f, MaxScroll());

    g.DrawFittedLayer(mArt.Sky(g, this, custom), mRECT, nullptr);
    if (custom)
    {
      const float y = volum::atlas::kCustomClipT;
      g.DrawLine(VoLumColors::CORNER.WithOpacity(0.28f), mRECT.L, y, mRECT.R, y);
      g.PathClipRegion(IRECT(mRECT.L, y, mRECT.R, mRECT.B));
    }

    DrawPaths(g);
    const std::vector<int> order = DrawOrder();
    for (int i : order)
      DrawStar(g, i);
    if (custom)
    {
      DrawAddAmp(g);
      g.PathClipRegion();
      if (mCustomNames.empty())
        g.DrawText(VoLumType::Display(22.f, VoLumColors::CREAM), "Your own amps will live here",
                   IRECT(250.f, 164.f, 650.f, 200.f));
    }

    DrawDockedChip(g);
    DrawButtons(g);
    if (custom && MaxScroll() > 0.f)
    {
      IRECT track, thumb;
      ScrollGeometry(track, thumb);
      DrawVoLumScrollbar(g, track, thumb, mDrag == Drag::Scrollbar);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    const auto pressed = mSecondPress.Press();
    ClearVoLumKnobSelection(this);
    if (mHooks.dismissMenus)
      mHooks.dismissMenus();

    mDrag = Drag::None;
    mDownX = x;
    mDownY = y;
    const Hit hit = HitTest(x, y);
    switch (hit.zone)
    {
      case Zone::FactoryTab: ShowPage(false); break;
      case Zone::CustomTab: ShowPage(true); break;
      case Zone::KeepPedals: Call(mHooks.toggleKeepPedals); break;
      case Zone::Docked:
        if (OffPage().focused)
          ShowPage(!mMemory.customPage);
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
    if (zone == Zone::FactoryTab || zone == Zone::CustomTab || zone == Zone::KeepPedals || zone == Zone::Scrollbar)
      OnMouseDown(x, y, mod);
    mDrag = Drag::None;
  }

  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override
  {
    (void)dX;
    (void)dY;
    (void)mod;
    if (mDrag == Drag::Scrollbar)
    {
      ScrollThumbTo(y);
      return;
    }
    if (mDrag == Drag::Armed && std::hypot(x - mDownX, y - mDownY) > 8.f)
    {
      mDrag = Drag::Sweep;
      mSweepFrom = mView.main;
      mHover = {};
    }
    if (mDrag != Drag::Sweep)
      return;
    const int nearest = volum::atlas::NearestStar(Base(), Scroll(), x, y);
    if (nearest >= 0)
      Preview(StarId(nearest));
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)y;
    (void)mod;
    if (mDrag == Drag::Sweep)
      CommitPending();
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
    const Hit hit = HitTest(x, y);
    if (hit == mHover)
      return;
    mHover = hit;
    const char* tip = "";
    switch (hit.zone)
    {
      case Zone::KeepPedals:
        tip = mView.keepPedals ? "PRE and POST stay while you change amps. Unlock to go back to this amp's own pedals"
                               : "Keep PRE and POST while you try other amps";
        break;
      case Zone::Docked:
        tip = OffPage().focused ? "Show this amp on the map"
                                : (mView.supportFocused ? "Edit the MAIN amp" : "Edit the SUPPORT amp");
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
      SetTooltip(tip);
    }
    SetDirty(false);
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
    Docked,
    FactoryTab,
    CustomTab,
    KeepPedals,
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
  static constexpr float kFlightMs = 340.f;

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

  const std::vector<Pt>& Base() const { return mMemory.customPage ? mCustomBase : volum::atlas::FactoryBase(); }
  int StarId(int index) const { return mMemory.customPage ? volum::atlas::kCustomBase + index : index; }
  // Position of a star on the page being shown, -1 when it is on the other one.
  int OnPage(int id) const
  {
    if (id == volum::atlas::kNoStar || volum::atlas::IsCustomStar(id) != mMemory.customPage)
      return -1;
    const int index = mMemory.customPage ? id - volum::atlas::kCustomBase : id;
    return index < static_cast<int>(Base().size()) ? index : -1;
  }
  float Scroll() const { return mMemory.customPage ? mMemory.scroll : 0.f; }
  float MaxScroll() const { return volum::atlas::CustomMaxScroll(Stars(), OnPage(mShown)); }
  // One amp can fill both lanes; then there is no second star to draw.
  int PartnerId() const { return mView.Partner() == mShown ? volum::atlas::kNoStar : mView.Partner(); }

  void Poll()
  {
    const MapView view = mHooks.view();
    const bool first = !mMemory.pageKnown;
    if (view != mView || first || mLayoutStale)
    {
      // One long sweep that rests on the way still leads back to where it started.
      if (mView.main != view.main && !view.supportFocused && !first && !view.covered)
        mMemory.previous = mDrag == Drag::Sweep ? mSweepFrom : mView.main;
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
      if (moved || PartnerId() != partnerBefore)
        Relayout(!first && !view.covered && !mLayoutStale);
      mLabels.clear(); // the button row may have filled up or emptied
      SetDirty(false);
    }

    if (mPending.Rested(NowMs()))
      CommitPending();

    if (mFlight.Flying())
    {
      mFlight.Advance(mView.covered ? 1.f : MsSince(mFlightStart) / kFlightMs);
      if (!mFlight.Flying() && mHover.zone != Zone::None)
        mHover = HitTest(mPointerX, mPointerY); // the stars moved under a resting pointer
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
        mHover = HitTest(mPointerX, mPointerY); // so does scrolling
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
    std::vector<Pt> next = volum::atlas::LayoutStars(Base(), mMemory.customPage, chosen, partner);
    std::vector<float> zoom(next.size(), 0.f);
    if (partner >= 0)
      zoom[static_cast<std::size_t>(partner)] = volum::atlas::kPartnerZoom;
    if (chosen >= 0)
      zoom[static_cast<std::size_t>(chosen)] = 1.f;

    mFlight.Go(std::move(next), std::move(zoom), animate && mPageOfStars == mMemory.customPage);
    mFlightStart = Clock::now();
    mLabels.clear(); // placed again with the next frame, which can measure text
    mPageOfStars = mMemory.customPage;
    mLayoutStale = false;
    if (mReveal && mMemory.customPage && chosen >= 0)
    {
      const float to =
        volum::atlas::ScrollToShow(Stars()[static_cast<std::size_t>(chosen)].y, mMemory.scroll, MaxScroll());
      if (animate && mDrag != Drag::Sweep)
      {
        mScrollTarget = to;
        mGliding = true;
      }
      else if (mDrag != Drag::Sweep)
      {
        mMemory.scroll = to;
        mGliding = false;
      }
    }
    mReveal = false;
  }

  const std::vector<Pt>& Stars() const { return mFlight.Goal(); } // where the flight ends
  Pt Now(int i) const { return mFlight.At(i); }
  float NowZoom(int i) const { return mFlight.Zoom(i); }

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
    mReveal = OnPage(mShown) >= 0;
    Relayout(false);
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
    if (OffPage().id != kNoStar && kDockedChip.Contains(x, y))
      return {Zone::Docked};
    if (mMemory.customPage)
    {
      if (MaxScroll() > 0.f && x >= kMapR - 14.f)
        return {Zone::Scrollbar};
      if (y < kCustomClipT)
        return {Zone::Sky};
    }
    if (!mRECT.Contains(x, y))
      return {};
    const int chosen = OnPage(mShown);
    if (chosen >= 0)
    {
      const Pt& c = Stars()[static_cast<std::size_t>(chosen)];
      if (mMemory.customPage)
      {
        if (EditButton(c, Scroll()).Contains(x, y))
          return {Zone::Edit};
        if (DeleteButton(c, Scroll()).Contains(x, y))
          return {Zone::Delete};
      }
      const int arc = HitChannelArc(c, Scroll(), mView.channelCount, x, y);
      if (arc >= 0)
        return {Zone::Channel, arc};
    }
    const int star = HitStar(Stars(), chosen, Scroll(), x, y);
    if (star >= 0)
      return {Zone::Star, star};
    if (mMemory.customPage && AddAmpBox(Scroll()).Contains(x, y))
      return {Zone::Add};
    return {Zone::Sky};
  }

  // An amp in use that lives on the page not shown: the one being edited, else its partner.
  struct Visitor
  {
    int id = volum::atlas::kNoStar;
    bool focused = false;
  };
  Visitor OffPage() const
  {
    if (!mView.pickingSupport && mShown != volum::atlas::kNoStar && OnPage(mShown) < 0)
      return {mShown, true};
    if (mView.dual && PartnerId() != volum::atlas::kNoStar && OnPage(PartnerId()) < 0)
      return {PartnerId(), false};
    return {};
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

  bool ShowsLaneHint() const { return mView.pickingSupport || (mView.dual && mView.supportFocused); }

  // What stands in the button row right now; names of nearby stars use the rest of it.
  std::vector<Box> ButtonRow() const
  {
    using namespace volum::atlas;
    std::vector<Box> row{kFactoryTab, kCustomTab, kKeepPedals};
    if (ShowsLaneHint())
      row.push_back(kLaneHint);
    if (OffPage().id != kNoStar)
      row.push_back(kDockedChip);
    return row;
  }

  // Building a layer resets the clip region, so everything the page needs is built before
  // the first star is drawn.
  void EnsureLayers(IGraphics& g)
  {
    if (!mMemory.customPage && mLabels.size() != Stars().size())
    {
      std::vector<float> widths;
      for (int i = 0; i < static_cast<int>(Stars().size()); ++i)
        widths.push_back(MeasureTextWidth(g, VoLumType::Label(kNameFont, VoLumColors::CREAM), NameOf(i)));
      mLabels = volum::atlas::PlaceLabels(Stars(), widths, OnPage(mShown), OnPage(PartnerId()), ButtonRow());
    }
    mArt.Sky(g, this, mMemory.customPage);
    for (int i = 0; i < static_cast<int>(Stars().size()); ++i)
      if (Visible(i))
        ArtLayer(g, StarId(i), NowZoom(i) > 0.2f);
    if (const int id = OffPage().id; id != volum::atlas::kNoStar)
      ArtLayer(g, id, false);
    if (mPainted)
      mArt.WarmOne(g, this);
    mPainted = true;
  }

  bool Visible(int i) const
  {
    const float y = Now(i).y - Scroll();
    return y > mRECT.T - 100.f && y < mRECT.B + 100.f;
  }

  // --- Drawing ---------------------------------------------------------------------

  IColor LaneColor() const { return mView.dual && mView.supportFocused ? VoLumColors::TEAL : VoLumColors::GOLD; }
  IColor PartnerColor() const { return mView.supportFocused ? VoLumColors::GOLD : VoLumColors::TEAL; }
  const char* LaneName(bool support) const { return support ? "SUPPORT" : "MAIN"; }

  const char* NameOf(int id) const
  {
    if (volum::atlas::IsCustomStar(id))
    {
      const auto index = static_cast<std::size_t>(id - volum::atlas::kCustomBase);
      return index < mCustomNames.size() ? mCustomNames[index].c_str() : "";
    }
    return id >= 0 && id < volum::kAmpCount ? volum::kAmps[id].displayName : "";
  }

  void DrawPaths(IGraphics& g) const
  {
    if (!mMemory.customPage)
      for (const auto& kin : volum::atlas::kKin)
      {
        const Pt a = Now(kin.a);
        const Pt b = Now(kin.b);
        g.DrawLine(IColor(43, 150, 180, 205), a.x, a.y, b.x, b.y);
      }
    const int chosen = OnPage(mShown);
    if (chosen < 0)
      return;
    const Pt c = Now(chosen);
    const int before = OnPage(mMemory.previous);
    if (before >= 0 && before != chosen && !mView.supportFocused)
    {
      const Pt p = Now(before);
      const int dots = static_cast<int>(std::hypot(c.x - p.x, c.y - p.y) / 9.f);
      for (int i = 1; i < dots; ++i)
      {
        const float t = static_cast<float>(i) / static_cast<float>(dots);
        g.FillCircle(VoLumColors::GOLD.WithOpacity(0.55f), volum::atlas::Lerp(p.x, c.x, t),
                     volum::atlas::Lerp(p.y, c.y, t) - Scroll(), 1.2f);
      }
    }
    const int partner = OnPage(PartnerId());
    if (partner >= 0)
    {
      const Pt p = Now(partner);
      g.DrawLine(VoLumColors::TEAL.WithOpacity(0.6f), p.x, p.y - Scroll(), c.x, c.y - Scroll(), nullptr, 1.5f);
    }
  }

  // Small stars first, so the chosen amp always lies on top.
  std::vector<int> DrawOrder() const
  {
    std::vector<int> order;
    for (int i = 0; i < static_cast<int>(Stars().size()); ++i)
      if (Visible(i))
        order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return NowZoom(a) < NowZoom(b); });
    return order;
  }

  void DrawStar(IGraphics& g, int i)
  {
    const int id = StarId(i);
    const Pt p = Now(i);
    const float x = p.x;
    const float y = p.y - Scroll();
    const float z = NowZoom(i);
    const bool hot = mHover.zone == Zone::Star && mHover.index == i;
    const bool partner = id == PartnerId();
    const float size = volum::atlas::Lerp(volum::atlas::kStarArt, volum::atlas::kChosenArt, z);

    if (z > 0.02f)
      DrawSoftGlowCircle(
        g, x, y, size * 0.75f, (mView.supportFocused ? VoLumColors::TEAL : VoLumColors::AMBER).WithOpacity(0.2f * z));
    if (hot && z < 0.5f)
      DrawSoftGlowCircle(g, x, y, 46.f, VoLumColors::GOLD.WithOpacity(0.24f));

    const float shine = std::clamp(0.8f + 0.2f * z + (hot || partner ? 0.2f : 0.f), 0.f, 1.f);
    const IBlend blend(EBlend::SrcOver, shine);
    // The small glyphs sit a little higher: some of them reach down to their name.
    const IRECT art =
      IRECT(x - size * 0.5f, y - size * 0.5f, x + size * 0.5f, y + size * 0.5f).GetVShifted(-2.f - 3.f * (1.f - z));
    g.DrawFittedLayer(ArtLayer(g, id, z > 0.2f), art, &blend);

    if (partner)
      g.DrawCircle(PartnerColor(), x, y - 2.f, volum::atlas::kPartnerRing * size / PartnerArt(), nullptr, 1.4f);
    if (id == mMemory.previous && z < 0.5f && !mView.supportFocused)
      for (const float from : {45.f, 225.f}) // open where the name may stand
        g.DrawArc(VoLumColors::GOLD.WithOpacity(0.7f), x, y - 2.f, 31.f, from, from + 90.f, nullptr, 1.2f);

    if (z > 0.6f)
      DrawChosen(g, id, x, y, z);
    else
      DrawStarLabel(g, i, id, x, y, size, hot, partner);
  }

  static float PartnerArt()
  {
    using namespace volum::atlas;
    return Lerp(kStarArt, kChosenArt, kPartnerZoom);
  }

  void DrawChosen(IGraphics& g, int id, float x, float y, float z)
  {
    const IColor lane = LaneColor();
    for (int i = 0; i < mView.channelCount; ++i)
    {
      const auto arc = volum::atlas::ChannelArc(i, mView.channelCount);
      const bool lit = i == mView.channel;
      const bool hot = mHover.zone == Zone::Channel && mHover.index == i;
      g.DrawArc(lane.WithOpacity((lit ? 1.f : (hot ? 0.9f : 0.38f)) * z), x, y - 2.f, volum::atlas::kRingRadius,
                arc.from, arc.to, nullptr, lit ? 3.4f : (hot ? 2.4f : 1.5f));
    }

    if (mView.dual)
    {
      const bool both = mView.support == mView.main && mView.support != volum::atlas::kNoStar;
      const char* tag = both ? "MAIN + SUPPORT" : LaneName(mView.supportFocused);
      const IText text = VoLumType::Label(10.f, lane.WithOpacity(z));
      const float half = MeasureTextWidth(g, text, tag) * 0.5f + 8.f;
      const IRECT pill(x - half, y - 76.f, x + half, y - 60.f);
      g.FillRoundRect(IColor(210, 10, 11, 18).WithOpacity(0.82f * z), pill, 3.f);
      g.DrawText(text, tag, pill);
    }

    const bool custom = volum::atlas::IsCustomStar(id);
    const char* name = NameOf(id);
    float font = 22.f;
    while (font > 15.f && MeasureTextWidth(g, VoLumType::Display(font, VoLumColors::TEXT_BRIGHT), name) > 190.f)
      font -= 1.f;
    const IText title = VoLumType::Display(font, VoLumColors::TEXT_BRIGHT.WithOpacity(z));
    const std::string fitted = FitTextToWidth(g, title, name, 190.f);
    const char* tagline = custom ? "" : volum::atlas::kCharacters[id].tagline;
    const IText taglineText = VoLumType::Label(11.f, VoLumColors::TEAL.WithOpacity(z));
    const float inkW = std::max({MeasureTextWidth(g, title, fitted.c_str()), custom ? 60.f : 0.f,
                                 custom ? 0.f : MeasureTextWidth(g, taglineText, tagline)});
    // Kept on screen: a chosen amp at the edge shifts its plate inward, not its star.
    const float half = std::min(inkW * 0.5f + 8.f, 140.f);
    const float cx = std::clamp(x, mRECT.L + half + 4.f, mRECT.R - half - 12.f);
    const IRECT plate(cx - half, y + 45.f, cx + half, y + (custom ? 88.f : 83.f));
    g.FillRoundRect(IColor(210, 10, 11, 18).WithOpacity(0.84f * z), plate, 4.f);
    g.DrawText(title, fitted.c_str(), IRECT(plate.L, y + 46.f, plate.R, y + 68.f));
    if (!custom)
    {
      g.DrawText(taglineText, tagline, IRECT(plate.L, y + 66.f, plate.R, y + 82.f));
      return;
    }
    if (z < 0.9f)
      return;
    const Pt at{x, y};
    const auto button = [&](const Box& box, Zone zone, bool pen) {
      const IRECT r = box.As<IRECT>();
      const bool hot = mHover.zone == zone;
      DrawVoLumSelection(g, r, false, hot, VoLumSelectionStyle::Brass, 3.f, 0.f);
      const IColor c = hot ? (pen ? VoLumColors::TEXT_BRIGHT : VoLumColors::DANGER) : VoLumColors::CREAM;
      if (pen)
        volum::glyph::DrawPen(g, r, c);
      else
        volum::glyph::DrawBin(g, r, c);
    };
    button(volum::atlas::EditButton(at, 0.f), Zone::Edit, true);
    button(volum::atlas::DeleteButton(at, 0.f), Zone::Delete, false);
  }

  void DrawStarLabel(IGraphics& g, int i, int id, float x, float y, float size, bool hot, bool partner) const
  {
    const bool custom = volum::atlas::IsCustomStar(id);
    const float top = y + (partner ? size * 0.5f + 1.f : 27.f);
    const char* name = NameOf(id);
    if (hot && !custom)
    {
      // Hover: the name plus how the amp sounds.
      const IText title = VoLumType::Label(12.f, VoLumColors::GOLD);
      const IText line = VoLumType::Body(11.5f, VoLumColors::TEAL);
      const char* tagline = volum::atlas::kCharacters[id].tagline;
      const float half = std::max(MeasureTextWidth(g, title, name), MeasureTextWidth(g, line, tagline)) * 0.5f + 8.f;
      const float cx = std::clamp(x, mRECT.L + half + 3.f, mRECT.R - half - 3.f);
      const IRECT box(cx - half, top - 1.f, cx + half, top + 31.f);
      g.FillRoundRect(IColor(242, 12, 12, 18), box, 3.f);
      g.DrawText(title, name, IRECT(box.L, box.T + 1.f, box.R, box.T + 16.f));
      g.DrawText(line, tagline, IRECT(box.L, box.T + 15.f, box.R, box.B - 1.f));
      return;
    }
    if (!custom && !partner)
    {
      // Placed for where the stars come to rest; on the way there it travels along.
      const Box& home = mLabels[static_cast<std::size_t>(i)];
      const Pt& star = Stars()[static_cast<std::size_t>(i)];
      g.DrawText(VoLumType::Label(kNameFont, VoLumColors::CREAM.WithOpacity(0.9f)), name,
                 home.As<IRECT>().GetTranslated(x - star.x, y - star.y));
      return;
    }
    const float width =
      hot ? 190.f : (custom ? volum::atlas::CustomLabelWidth(Stars(), i, OnPage(mShown), OnPage(PartnerId())) : 116.f);
    const IText text =
      VoLumType::Label(kNameFont, hot || partner ? VoLumColors::GOLD : VoLumColors::CREAM.WithOpacity(0.86f));
    const std::string fitted = FitTextToWidth(g, text, name, width);
    const float half = MeasureTextWidth(g, text, fitted.c_str()) * 0.5f + 4.f;
    const float cx = std::clamp(x, mRECT.L + half, mRECT.R - half - (custom ? 12.f : 2.f));
    const IRECT box(cx - half, top, cx + half, top + 15.f);
    if (hot)
      g.FillRoundRect(IColor(242, 12, 12, 18), box, 3.f);
    else if (partner) // low on the page these two lines reach the clean-to-high-gain bar
      g.FillRoundRect(IColor(210, 10, 11, 18).WithOpacity(0.84f),
                      IRECT(cx - std::max(half, 30.f), top, cx + std::max(half, 30.f), top + 26.f), 3.f);
    g.DrawText(text, fitted.c_str(), box);
    if (partner && !hot)
      g.DrawText(VoLumType::Label(10.f, PartnerColor()), LaneName(!mView.supportFocused),
                 IRECT(cx - 40.f, top + 13.f, cx + 40.f, top + 26.f));
  }

  void DrawAddAmp(IGraphics& g) const
  {
    const Pt p = volum::atlas::CustomCell(0);
    const float y = p.y - Scroll();
    if (y < mRECT.T - 60.f)
      return;
    const IColor c = mHover.zone == Zone::Add ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL;
    for (int i = 0; i < 12; ++i)
      g.DrawArc(c, p.x, y, 21.f, static_cast<float>(i) * 30.f, static_cast<float>(i) * 30.f + 18.f, nullptr, 1.4f);
    g.DrawLine(c, p.x - 6.f, y, p.x + 6.f, y, nullptr, 1.6f);
    g.DrawLine(c, p.x, y - 6.f, p.x, y + 6.f, nullptr, 1.6f);
    g.DrawText(VoLumType::Label(11.5f, c), "Add amp", IRECT(p.x - 40.f, y + 26.f, p.x + 40.f, y + 42.f));
  }

  // An amp in use that lives on the other page stays in sight and one click away, up in
  // the button row where it covers no star.
  void DrawDockedChip(IGraphics& g)
  {
    const Visitor visitor = OffPage();
    if (visitor.id == volum::atlas::kNoStar)
      return;
    const IRECT r = volum::atlas::kDockedChip.As<IRECT>();
    const IColor c = visitor.focused ? LaneColor() : PartnerColor();
    const bool hot = mHover.zone == Zone::Docked;
    g.FillRoundRect(IColor(255, 14, 14, 20), r, 3.f);
    g.DrawRoundRect(c.WithOpacity(hot ? 1.f : 0.6f), r, 3.f);
    g.DrawFittedLayer(ArtLayer(g, visitor.id, false), IRECT::MakeXYWH(r.L - 1.f, r.MH() - 15.f, 30.f, 30.f), nullptr);

    const char* lane = mView.dual ? LaneName(visitor.focused == mView.supportFocused) : "PLAYING";
    const char* action = visitor.focused ? "Show" : "Edit this one";
    const IText tag = VoLumType::Label(10.f, c, EAlign::Near);
    const IText name = VoLumType::Display(15.f, VoLumColors::TEXT_BRIGHT, EAlign::Near);
    const IText verb = VoLumType::Label(10.5f, hot ? VoLumColors::TEXT_BRIGHT : c, EAlign::Far);
    const float nameL = r.L + 30.f + MeasureTextWidth(g, tag, lane) + 8.f;
    const float nameR = r.R - 8.f - MeasureTextWidth(g, verb, action) - 8.f;
    g.DrawText(tag, lane, IRECT(r.L + 30.f, r.T, nameL, r.B).GetVShifted(1.f));
    g.DrawText(name, FitTextToWidth(g, name, NameOf(visitor.id), nameR - nameL).c_str(), IRECT(nameL, r.T, nameR, r.B));
    g.DrawText(verb, action, IRECT(nameR, r.T, r.R - 8.f, r.B).GetVShifted(1.f));
  }

  void DrawButton(IGraphics& g, const Box& box, const char* label, bool on, bool hot, bool lock) const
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
      volum::glyph::DrawLock(g, IRECT(r.L + 8.f, r.MH() - 7.f, r.L + 22.f, r.MH() + 7.f), on, hot);
      text = r.GetReducedFromLeft(20.f);
    }
    g.DrawText(
      VoLumType::Label(11.5f, on ? VoLumColors::SEL_TEXT : (hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM)),
      label, text.GetVShifted(1.f));
  }

  void DrawButtons(IGraphics& g) const
  {
    using namespace volum::atlas;
    DrawButton(g, kFactoryTab, "FACTORY", !mMemory.customPage, mHover.zone == Zone::FactoryTab, false);
    DrawButton(g, kCustomTab, "CUSTOM", mMemory.customPage, mHover.zone == Zone::CustomTab, false);
    DrawButton(g, kKeepPedals, mView.keepPedals ? "PEDALS KEPT" : "KEEP PEDALS", mView.keepPedals,
               mHover.zone == Zone::KeepPedals, true);
    if (!ShowsLaneHint())
      return;
    const IRECT r = kLaneHint.As<IRECT>();
    g.FillRoundRect(IColor(236, 12, 20, 24), r, 3.f);
    g.DrawRoundRect(VoLumColors::TEAL, r, 3.f);
    g.DrawText(VoLumType::Label(12.f, VoLumColors::TEAL),
               mView.pickingSupport ? "Choose support amp: pick a star" : "SUPPORT follows the star you pick",
               r.GetVShifted(1.f));
  }

  volum::atlas::MapMemory& mMemory;
  volum::atlas::MapHooks mHooks;
  MapView mView;
  int mShown = 0; // the star drawn as chosen; ahead of the plugin while sweeping

  std::vector<std::string> mCustomNames;
  std::vector<int> mCustomArts;
  std::vector<Pt> mCustomBase;

  volum::atlas::StarFlight mFlight;
  Clock::time_point mFlightStart{};
  std::vector<Box> mLabels; // names on the factory page, for where the flight ends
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
