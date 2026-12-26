#pragma once

// The captured-pedal menu of BUILD's NAM 1 and NAM 2 sections.
//
// - VoLumPreCaptureMenuItem: row-model struct describing each PRE-capture
//   pick (label + capture index + optional group header).
// - VoLumPreCaptureMenuControl: drop-down picker for the PRE-NAM-1 and
//   PRE-NAM-2 slots.
//
// The control renders itself with VoLumColors and DrawCornerAccent and routes
// selection back to the plugin via PLUG_CLASS_NAME helpers. The Dual Amp support
// picker uses the shared VoLumListMenuControl.

#include "VoLumColorHelpers.h"
#include "VoLumScroll.h"
#include "VoLumTriptychState.h"
#include "NeuralAmpModeler.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

using namespace iplug;
using namespace igraphics;

// The PRE dropdown hosts a single "Manage custom pedals..." entry that opens the
// shared Manage panel (CRUD + import via file dialog). No inline import row.
enum class PreMenuAction
{
  None = 0,
  Manage
};

struct VoLumPreCaptureMenuItem
{
  std::string label;
  int captureIdx = 0;
  bool isHeader = false;
  volum::PrePedalCaptureGroup group = volum::PrePedalCaptureGroup::None;
  PreMenuAction action = PreMenuAction::None; // Manage row (opens the Manage panel)
  bool custom = false; // imported capture row (dismiss-only in the shell)
};

class VoLumPreCaptureMenuControl : public IControl
{
public:
  VoLumPreCaptureMenuControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = false;
  }

  void SetItems(int slot, const std::vector<VoLumPreCaptureMenuItem>& items, int selectedIdx)
  {
    mSlot = slot;
    mItems = items;
    mSelectedIdx = selectedIdx;
    mHovered = -1;
    ShowSelected();
    SetDirty(false);
  }

  int GetSlot() const { return mSlot; }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(VoLumColors::HERO_BG, mRECT, 4.f);
    g.DrawRoundRect(VoLumColors::TEAL_DIM, mRECT, 4.f, nullptr, 1.5f);
    DrawCornerAccent(g, mRECT.L + 5.f, mRECT.T + 5.f, 8.f, false, false, VoLumColors::TEAL_DIM);
    DrawCornerAccent(g, mRECT.R - 5.f, mRECT.B - 5.f, 8.f, true, true, VoLumColors::TEAL_DIM);

    const IText text(12.f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const IText dimText(12.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle);
    const IText headerText(10.f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Near, EVAlign::Middle);

    // The pedal list grows with imported (CUSTOM) captures, so clip + scroll
    // when it's taller than the (screen-capped) menu rect - otherwise rows would
    // spill past the window with no way to reach "Manage custom pedals...".
    const float contentH = MenuHeight(mItems);
    const bool scrollable = contentH > mRECT.H() + 0.5f;
    const float sbW = scrollable ? 5.f : 0.f;
    ClampScroll();

    g.PathClipRegion(mRECT);
    float rowT = mRECT.T + 6.f - mScroll;
    for (int i = 0; i < static_cast<int>(mItems.size()); ++i)
    {
      const auto& item = mItems[static_cast<size_t>(i)];
      const float rowH = RowHeight(item);
      const IRECT row(mRECT.L + 8.f, rowT, mRECT.R - 8.f - sbW, rowT + rowH);
      rowT += rowH;
      if (row.B < mRECT.T || row.T > mRECT.B)
        continue;
      if (item.isHeader)
      {
        const IRECT line(row.L, row.MH(), row.L + 10.f, row.MH() + 1.f);
        g.FillRect(GroupColor(item.group).WithOpacity(0.75f), line);
        g.DrawText(headerText, item.label.c_str(), IRECT(row.L + 14.f, row.T, row.R, row.B));
        continue;
      }

      const bool selected = item.captureIdx == mSelectedIdx;
      if (selected)
      {
        g.FillRoundRect(VoLumColors::ITEM_SEL_BG, row.GetPadded(0.f, -2.f, 0.f, -2.f), 2.f);
        g.DrawRoundRect(VoLumColors::ITEM_SEL_BORDER, row.GetPadded(0.f, -2.f, 0.f, -2.f), 2.f);
      }
      else if (i == mHovered)
      {
        g.FillRoundRect(VoLumColors::ITEM_HOVER, row.GetPadded(0.f, -2.f, 0.f, -2.f), 2.f);
        g.DrawRoundRect(IColor(20, 200, 162, 78), row.GetPadded(0.f, -2.f, 0.f, -2.f), 2.f);
      }
      if (item.action != PreMenuAction::None)
      {
        // Import/Manage affordance: teal, left-aligned, no selection dot.
        g.DrawText(IText(12.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Near, EVAlign::Middle), item.label.c_str(),
                   IRECT(row.L + 14.f, row.T, row.R, row.B));
        continue;
      }
      if (item.group != volum::PrePedalCaptureGroup::None)
        g.FillRoundRect(
          GroupColor(item.group).WithOpacity(0.32f), IRECT(row.L, row.T + 4.f, row.L + 4.f, row.B - 4.f), 2.f);
      if (selected)
        g.FillCircle(VoLumColors::TEAL, row.L + 8.f, row.MH(), 3.f);
      const IText& rowText = selected ? text : dimText;
      g.DrawText(rowText, FitTextToWidth(g, rowText, item.label.c_str(), row.W() - 24.f).c_str(),
                 IRECT(row.L + 20.f, row.T, row.R, row.B));
    }
    g.PathClipRegion();

    if (scrollable)
    {
      IRECT track(mRECT.R - sbW - 1.f, mRECT.T + 4.f, mRECT.R - 2.f, mRECT.B - 4.f);
      g.FillRect(IColor(40, 200, 162, 78), track);
      const float maxScroll = contentH - mRECT.H();
      const float thumbH = std::max(18.f, track.H() * (mRECT.H() / contentH));
      const float t = (maxScroll > 0.f) ? (mScroll / maxScroll) : 0.f;
      const float thumbY = track.T + (track.H() - thumbH) * t;
      g.FillRect(VoLumColors::GOLD_DIM, IRECT(track.L, thumbY, track.R, thumbY + thumbH));
    }
  }

  void OnMouseWheel(float x, float y, const IMouseMod&, float d) override
  {
    if (MenuHeight(mItems) <= mRECT.H() + 0.5f)
      return;
    mScroll -= d * ItemHeight() * 1.5f;
    ClampScroll();
    SetDirty(false);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    (void)mod;
    (void)x;
    const int idx = ItemIndexAtY(y);
    if (idx < 0 || idx >= static_cast<int>(mItems.size()) || mItems[static_cast<size_t>(idx)].isHeader)
      return;

    auto* plugin = dynamic_cast<PLUG_CLASS_NAME*>(GetDelegate());
    if (!plugin)
      return;

    const auto& item = mItems[static_cast<size_t>(idx)];
    // "Manage custom pedals..." opens the shared Manage panel; imported pedal
    // rows are dismiss-only in the shell (selecting/applying lands with backend).
    if (item.action == PreMenuAction::Manage)
    {
      plugin->_VolumHidePreCaptureMenu();
      plugin->_VolumShowManageCustomPedals(mSlot);
      return;
    }
    // Factory and custom (F8 imported) pedal rows both select by captureIdx -
    // custom rows carry the pedal's stable legacy index (>= kCustomPedalIndexBase),
    // which the loader resolves to the imported .nam in the content library.
    plugin->_VolumSetPreNamCapture(mSlot, item.captureIdx);
    plugin->_VolumHidePreCaptureMenu();
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    (void)x;
    (void)mod;
    const int idx = ItemIndexAtY(y);
    const int next =
      (idx >= 0 && idx < static_cast<int>(mItems.size()) && !mItems[static_cast<size_t>(idx)].isHeader) ? idx : -1;
    if (next != mHovered)
    {
      mHovered = next;
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (mHovered != -1)
    {
      mHovered = -1;
      SetDirty(false);
    }
  }

  static constexpr float ItemHeight() { return 21.f; }
  static constexpr float HeaderHeight() { return 15.f; }

  static float MenuHeight(const std::vector<VoLumPreCaptureMenuItem>& items)
  {
    float height = 12.f;
    for (const auto& item : items)
      height += RowHeight(item);
    return height;
  }

  // As much of the list as `room` holds, cut between two rows.
  static float FitHeight(const std::vector<VoLumPreCaptureMenuItem>& items, float room)
  {
    float height = 12.f;
    for (const auto& item : items)
    {
      if (height + RowHeight(item) > room)
        break;
      height += RowHeight(item);
    }
    return height;
  }

private:
  // A long list opens at the pedal in use, not at its top.
  void ShowSelected()
  {
    mScroll = 0.f;
    float top = 0.f;
    for (const auto& item : mItems)
    {
      if (!item.isHeader && item.action == PreMenuAction::None && item.captureIdx == mSelectedIdx)
        mScroll = volum::scroll::ScrollToReveal(
          0.f, top, top + RowHeight(item), mRECT.H() - 12.f, MenuHeight(mItems) - mRECT.H());
      top += RowHeight(item);
    }
  }

  static float RowHeight(const VoLumPreCaptureMenuItem& item) { return item.isHeader ? HeaderHeight() : ItemHeight(); }

  int ItemIndexAtY(float y) const
  {
    if (y < mRECT.T || y > mRECT.B)
      return -1;
    float rowT = mRECT.T + 6.f - mScroll;
    for (int i = 0; i < static_cast<int>(mItems.size()); ++i)
    {
      const float rowB = rowT + RowHeight(mItems[static_cast<size_t>(i)]);
      if (y >= rowT && y < rowB)
        return i;
      rowT = rowB;
    }
    return -1;
  }

  void ClampScroll()
  {
    const float maxScroll = std::max(0.f, MenuHeight(mItems) - mRECT.H());
    mScroll = std::clamp(mScroll, 0.f, maxScroll);
  }

  static IColor GroupColor(volum::PrePedalCaptureGroup group)
  {
    switch (group)
    {
      case volum::PrePedalCaptureGroup::Klon: return IColor(255, 235, 181, 78);
      case volum::PrePedalCaptureGroup::TsBoost: return IColor(255, 80, 210, 150);
      case volum::PrePedalCaptureGroup::Distortion: return IColor(255, 230, 120, 72);
      case volum::PrePedalCaptureGroup::Fuzz: return IColor(255, 190, 100, 230);
      default: return VoLumColors::TEAL_DIM;
    }
  }

  int mSlot = 0;
  int mSelectedIdx = 0;
  int mHovered = -1;
  float mScroll = 0.f; // vertical scroll offset (px) for long pedal lists
  std::vector<VoLumPreCaptureMenuItem> mItems;
};
