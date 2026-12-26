#pragma once

// What the pointer does on VoLumAtlasMapControl: clicks, the sweep across the sky, the wheel,
// and what lies where. Where the stars are and which amp is meant is in VoLumAtlasMap.h, which
// includes this.

#include "VoLumAtlasMap.h"

inline void VoLumAtlasMapControl::OnMouseDown(float x, float y, const IMouseMod& mod)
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
    case Zone::LaneMain:
    case Zone::LaneSupport:
      mPending.Cancel();
      if (mHooks.editLane)
        mHooks.editLane(hit.zone == Zone::LaneSupport);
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
      mGrabDX = x >= thumb.L && x <= thumb.R ? x - thumb.L : thumb.W() * 0.5f;
      mDrag = Drag::Scrollbar;
      ScrollThumbTo(x);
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
inline void VoLumAtlasMapControl::OnMouseDblClick(float x, float y, const IMouseMod& mod)
{
  if (!mSecondPress.Take())
    return;
  const Zone zone = HitTest(x, y).zone;
  if (zone == Zone::FactoryTab || zone == Zone::CustomTab || zone == Zone::KeepPedals || zone == Zone::Compare
      || zone == Zone::Scrollbar)
    OnMouseDown(x, y, mod);
  mDrag = Drag::None;
}

inline void VoLumAtlasMapControl::OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod)
{
  (void)dX;
  (void)dY;
  (void)mod;
  mPointerX = x;
  mPointerY = y;
  if (mDrag == Drag::Scrollbar)
  {
    ScrollThumbTo(x);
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

inline void VoLumAtlasMapControl::OnMouseUp(float x, float y, const IMouseMod& mod)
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

inline void VoLumAtlasMapControl::OnMouseWheel(float x, float y, const IMouseMod& mod, float d)
{
  (void)mod;
  // The wheel pans the CUSTOM sky and walks the FACTORY one. A sky that is all in view
  // stays put instead of jumping to another amp.
  if (mMemory.customPage)
  {
    if (const auto range = Range(); range.scrolls)
    {
      // Touchpads stream fractions and track the finger 1:1, wheel notches glide.
      mPanTarget =
        std::clamp((mGliding ? mPanTarget : mMemory.pan) - d * (std::fabs(d) < 1.f ? 40.f : 150.f), range.lo, range.hi);
      if (std::fabs(d) < 1.f)
      {
        mMemory.pan = mPanTarget;
        mGliding = false;
      }
      else
        mGliding = true;
      SetDirty(false);
    }
  }
  else
  {
    const int steps = mWheel.OnDelta(d);
    for (int i = 0; i < std::abs(steps); ++i)
      Step(steps > 0 ? -1 : 1);
  }
  OnMouseOver(x, y, mod);
}

inline void VoLumAtlasMapControl::OnMouseOver(float x, float y, const IMouseMod& mod)
{
  (void)mod;
  mPointerX = x;
  mPointerY = y;
  Hover();
}

inline void VoLumAtlasMapControl::OnMouseOut()
{
  mHover = {};
  if (!mTip.empty())
  {
    mTip.clear();
    SetTooltip("");
  }
  SetDirty(false);
}

inline void VoLumAtlasMapControl::SweepOver()
{
  const int nearest = volum::atlas::NearestStar(Stars(), mPointerX + Pan(), mPointerY, OnPage(mShown));
  if (nearest >= 0)
    Preview(StarId(nearest));
}

inline void VoLumAtlasMapControl::ClickStar(int id)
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

inline VoLumAtlasMapControl::Hit VoLumAtlasMapControl::HitTest(float x, float y) const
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
  if (mView.dual && !mView.pickingSupport)
  {
    if (kLaneMain.Contains(x, y))
      return {Zone::LaneMain};
    if (kLaneSupport.Contains(x, y))
      return {Zone::LaneSupport};
  }
  const auto chips = Chips();
  for (std::size_t i = 0; i < chips.size(); ++i)
    if (ChipBox(i, chips.size()).Contains(x, y))
      return {Zone::Chip, static_cast<int>(i)};
  if (!mRECT.Contains(x, y))
    return {};
  if (mMemory.customPage)
  {
    if (AddAmpBox().Contains(x, y))
      return {Zone::Add};
    if (y < kCustomClipT || x < kSkyL - 6.f)
      return {Zone::Sky};
    if (y >= kMapB - 12.f && Range().scrolls)
      return {Zone::Scrollbar};
  }
  const float skyX = x + Pan();
  // A picture first: what looks like a star is that star, also in front of a bigger one.
  if (const int star = HitStarCore(Stars(), mFlight.Zooms(), skyX, y); star >= 0)
    return {Zone::Star, star};
  const int chosen = OnPage(mShown);
  if (chosen >= 0 && Zoom(chosen) > kNamesFrom)
  {
    const Pt& c = Stars()[static_cast<std::size_t>(chosen)];
    if (mMemory.customPage && Zoom(chosen) >= 0.9f)
    {
      if (EditButton(c).Contains(skyX, y))
        return {Zone::Edit};
      if (DeleteButton(c).Contains(skyX, y))
        return {Zone::Delete};
    }
    if (const int arc = HitChannelArc(c, mView.channelCount, skyX, y); arc >= 0)
      return {Zone::Channel, arc};
    if (PlateOf(mShown, OnScreen(c)).Contains(x, y))
      return {Zone::Star, chosen};
  }
  if (const int star = HitStar(Stars(), mFlight.Zooms(), NamesNow(), skyX, y); star >= 0)
    return {Zone::Star, star};
  return {Zone::Sky};
}

inline void VoLumAtlasMapControl::Hover()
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
      tip = Previous() != volum::atlas::kNoStar ? std::string("Back to ") + NameOf(Previous())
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
    case Zone::LaneMain: tip = "The stars you click change the MAIN amp"; break;
    case Zone::LaneSupport:
      tip = mView.support == volum::atlas::kNoStar ? "Choose the SUPPORT amp"
                                                   : "The stars you click change the SUPPORT amp";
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

inline void VoLumAtlasMapControl::ScrollGeometry(IRECT& track, IRECT& thumb) const
{
  const auto range = Range();
  const float l = volum::atlas::kSkyL;
  const float view = volum::atlas::kSkyR - l;
  const auto m = volum::amplist::ComputeScroll(l, l + view, view, view + range.hi - range.lo, mMemory.pan - range.lo);
  track = IRECT(m.trackTop, mRECT.B - 8.f, m.trackTop + m.trackH, mRECT.B - 4.f);
  thumb = IRECT(m.thumbY, track.T, m.thumbY + m.thumbH, track.B);
}

inline void VoLumAtlasMapControl::ScrollThumbTo(float x)
{
  IRECT track, thumb;
  ScrollGeometry(track, thumb);
  const float room = track.W() - thumb.W();
  if (room <= 0.f)
    return;
  const auto range = Range();
  mMemory.pan = range.lo + std::clamp((x - mGrabDX - track.L) / room, 0.f, 1.f) * (range.hi - range.lo);
  mGliding = false;
  SetDirty(false);
}
