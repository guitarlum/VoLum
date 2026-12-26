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
// What the pointer does is in VoLumAtlasMapInput.h, how it is drawn in VoLumAtlasMapDraw.h; both
// are included at the end.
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
#include "VoLumAtlasCustom.h"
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
  std::function<void(bool support)> editLane;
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
    mSky = volum::atlas::MakeCustomSky(mCustomNames);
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
      const Pt at{mFlight.Goal()[i].x - Pan(), mFlight.Goal()[i].y};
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
    Preview(volum::atlas::StepStar(mShown == volum::atlas::kNoStar ? mView.main : mShown, mSky.order, direction));
  }

  bool IsDirty() override
  {
    Poll();
    return IControl::IsDirty();
  }

  void OnRescale() override { mArt.Drop(); }

  void Draw(IGraphics& g) override;

  void OnMouseDown(float x, float y, const IMouseMod& mod) override;
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override;
  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override;
  void OnMouseUp(float x, float y, const IMouseMod& mod) override;
  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override;
  void OnMouseOver(float x, float y, const IMouseMod& mod) override;
  void OnMouseOut() override;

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
    LaneMain,
    LaneSupport,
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
  // A star at x stands at x - Pan() on the screen.
  float Pan() const { return mMemory.customPage ? mMemory.pan : 0.f; }
  Pt OnScreen(const Pt& p) const { return {p.x - Pan(), p.y}; }
  volum::atlas::PanRange Range() const
  {
    return volum::atlas::CustomPan(mFlight.Goal(), OnPage(mShown), OnPage(PartnerId()));
  }
  // One amp can fill both lanes; then there is no second star to draw.
  int PartnerId() const { return mView.Partner() == mShown ? volum::atlas::kNoStar : mView.Partner(); }
  // The amp A/B goes back to.
  int Previous() const
  {
    const int id = volum::atlas::PreviousStar(mMemory, mView);
    return id - volum::atlas::kCustomBase < GetCustomCount() ? id : volum::atlas::kNoStar;
  }

  // On this page and not panned away. A glide counts as done, so nothing blinks.
  bool InSight(int id) const
  {
    const int i = OnPage(id);
    if (i < 0 || !mMemory.customPage)
      return i >= 0;
    const float x = mFlight.Goal()[static_cast<std::size_t>(i)].x - (mGliding ? mPanTarget : mMemory.pan);
    return x > volum::atlas::kSkyL && x < volum::atlas::kSkyR - 4.f;
  }
  std::vector<volum::atlas::Chip> Chips() const
  {
    return volum::atlas::ChipsFor(mView, mShown, [this](int id) { return InSight(id); });
  }
  // How far the button row reaches, for the factory stars that would like to stand behind it.
  float RowRight() const
  {
    using namespace volum::atlas;
    if (!mMemory.customPage && !Chips().empty())
      return kMapR;
    return mView.dual ? kLaneSwitch.R : kCompare.R;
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
      const float gap = mPanTarget - mMemory.pan;
      if (std::fabs(gap) < 0.6f)
      {
        mMemory.pan = mPanTarget;
        mGliding = false;
      }
      else
        mMemory.pan += gap * 0.3f;
      if (mHover.zone != Zone::None)
        Hover();
      SetDirty(false);
    }
    // After opening, the big star pictures are prepared one per frame so the first visit
    // to an amp does not stall. Then this stops for good.
    if (mPainted && !mView.covered && !mFlight.Flying() && !mArt.Warm(!mCustomNames.empty()))
      SetDirty(false);
  }

  void Relayout(bool animate)
  {
    const int chosen = OnPage(mShown);
    const int partner = OnPage(PartnerId());
    mRowRight = RowRight();
    std::vector<Pt> next = mMemory.customPage ? volum::atlas::LayoutCustom(mSky, chosen, partner)
                                              : volum::atlas::LayoutFactory(chosen, partner, mRowRight);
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
    if (mMemory.customPage)
      Settle(mReveal && mDrag != Drag::Sweep ? chosen : -1, animate);
    mReveal = false;
  }

  // Pans the custom sky no further than it goes, and to a star when one is given.
  void Settle(int show, bool glide)
  {
    const auto range = Range();
    if (!mMemory.panKnown)
      mMemory.pan = range.scrolls ? range.lo : (range.lo + range.hi) * 0.5f;
    mMemory.panKnown = true;
    const float from = mGliding ? mPanTarget : mMemory.pan;
    mPanTarget = show >= 0 ? volum::atlas::PanToShow(mFlight.Goal()[static_cast<std::size_t>(show)].x, from, range)
                           : std::clamp(from, range.lo, range.hi);
    mGliding = glide && mPanTarget != mMemory.pan;
    if (!mGliding)
      mMemory.pan = mPanTarget;
    SetDirty(false);
  }

  // The amp being edited, from wherever it is.
  void ShowShown()
  {
    if (const int here = OnPage(mShown); here >= 0)
      Settle(mMemory.customPage ? here : -1, true);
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

  void SweepOver();

  void ClickStar(int id);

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

  Hit HitTest(float x, float y) const;

  // What the pointer is on, with the tooltip that goes with it.
  void Hover();

  // The names travel with their stars.
  Box NameNow(int i) const;
  std::vector<Box> NamesNow() const;

  // The name plate of an amp in use, for a star at `at` on the screen.
  Box PlateOf(int id, const Pt& at) const;

  // Along the bottom of the custom sky.
  void ScrollGeometry(IRECT& track, IRECT& thumb) const;

  void ScrollThumbTo(float x);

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
    if (mView.dual)
      row.push_back(kLaneSwitch);
    const std::size_t chips = Chips().size();
    for (std::size_t i = 0; i < chips; ++i)
      row.push_back(ChipBox(i, chips));
    return row;
  }

  // Fits every name of the page once per layout.
  void FitNames(IGraphics& g);

  // Building a layer resets the clip region, so everything the page needs is built before
  // the first star is drawn.
  void EnsureLayers(IGraphics& g);

  bool Visible(int i) const
  {
    const float x = OnScreen(Stars()[static_cast<std::size_t>(i)]).x;
    return x > mRECT.L - 40.f && x < mRECT.R + 100.f;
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
  std::vector<int> DrawOrder() const;

  void DrawStar(IGraphics& g, int i);

  void DrawChosen(IGraphics& g, int id, float x, float y, float z);

  void DrawName(IGraphics& g, int i, bool hot, bool partner) const;

  // The star under the pointer: its whole name and how the amp sounds. On top of everything
  // except the names of the amps in use.
  void DrawStarCard(IGraphics& g) const;

  void DrawAddAmp(IGraphics& g);
  void DrawConstellationNames(IGraphics& g) const;

  void DrawRow(IGraphics& g);

  volum::atlas::MapMemory& mMemory;
  volum::atlas::MapHooks mHooks;
  MapView mView;
  int mShown = 0; // the star drawn as chosen; ahead of the plugin while sweeping

  std::vector<std::string> mCustomNames;
  std::vector<int> mCustomArts;
  volum::atlas::CustomSky mSky;

  volum::atlas::StarFlight mFlight;
  Clock::time_point mFlightStart{};
  std::vector<NameTag> mNames; // empty until the next frame has measured them
  Title mTitle;
  float mRowRight = 0.f;
  bool mPageOfStars = false;
  bool mLayoutStale = true;
  bool mReveal = false;

  bool mGliding = false;
  float mPanTarget = 0.f;
  float mGrabDX = 0.f;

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

#include "VoLumAtlasMapInput.h"
#include "VoLumAtlasMapDraw.h"
