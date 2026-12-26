#pragma once

// VoLumPresetBarControl: F5 preset strip in the AMP header.
// Extracted from VoLumCustomUi.h for file-size hygiene.

#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumIrFileGuard.h"
#include "VoLumPresetStep.h"
#include "VoLumAmpSettingsJson.h"
#include "VoLumSecondPress.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// F5: preset bar (AMP header strip)
// ---------------------------------------------------------------------------
class VoLumPresetBarControl : public IControl
{
public:
  using OpenCallback = std::function<void()>;
  // Fired when the user steps presets with the < / > arrows; the host applies
  // that preset (settings recall) and drives the bar back via SelectName.
  using RecallCallback = std::function<void(int index)>;
  using QuickSaveCallback = std::function<void()>;

  VoLumPresetBarControl(const IRECT& bounds, OpenCallback openCb)
  : IControl(bounds)
  , mOpen(std::move(openCb))
  {
  }

  void SetRecallCallback(RecallCallback cb) { mRecall = std::move(cb); }
  void SetQuickSaveCallback(QuickSaveCallback cb) { mQuickSave = std::move(cb); }

  // Set the active amp's preset bank. Clears selection (the caller re-selects).
  // Empty list => "No Preset"; dirty is preserved so a follow-up recompute
  // (or a Manage-delete that already marked dirty) cannot paint a clean bar
  // over a live sound whose name was just forgotten.
  void SetList(const std::vector<std::string>& names)
  {
    mList = names;
    mIdx = -1;
    mName.clear();
    mEmpty = true;
    mFactory = false;
    if (!volum::PresetBarSetListPreservesDirty())
      mDirtyEdit = false;
    SetDirty(false);
  }

  // Mark a preset (by name) as the active one, e.g. after a recall from the
  // browser. A fresh recall is clean (matches the stored snapshot).
  void SelectName(const char* name)
  {
    mName = name ? name : "";
    mEmpty = mName.empty();
    mDirtyEdit = false;
    mFactory = false;
    mIdx = -1;
    for (int i = 0; i < (int)mList.size(); i++)
      if (mList[(size_t)i] == mName)
        mIdx = i;
    SetDirty(false);
  }

  void SelectAt(int index, const char* name, bool factory)
  {
    mName = name ? name : "";
    mEmpty = mName.empty();
    mDirtyEdit = false;
    mIdx = (index >= 0 && index < static_cast<int>(mList.size())) ? index : -1;
    mFactory = factory;
    SetDirty(false);
  }

  void SetName(const char* name)
  {
    mName = name ? name : "";
    SetDirty(false);
  }
  void SetEmpty(bool empty)
  {
    mEmpty = empty;
    SetDirty(false);
  }

  // The live signal chain diverged from (or matches) the recalled snapshot.
  // Drives the "(unsaved)" suffix. Cleared on recall / save.
  void SetDirtyState(bool dirty)
  {
    if (mDirtyEdit != dirty)
    {
      mDirtyEdit = dirty;
      SetDirty(false);
    }
  }

  // Active preset index in the current bank, or -1 when none is selected.
  int ActiveIndex() const { return mIdx; }
  // Active preset name (empty when none selected).
  const std::string& ActiveName() const { return mName; }
  // Whether the live rig has diverged from the recalled snapshot.
  bool IsEditDirty() const { return mDirtyEdit; }
  bool IsFactoryActive() const { return mFactory; }

  void Draw(IGraphics& g) override
  {
    g.FillRect(mMouseIsOver ? VoLumColors::ITEM_SEL_BG : VoLumColors::BTN_OFF_BG, mRECT);
    g.DrawRect(VoLumColors::FRAME, mRECT);

    const IText arrow(15.f, mList.empty() ? VoLumColors::CREAM_DIM : VoLumColors::GOLD, "Josefin-Bold", EAlign::Center,
                      EVAlign::Middle);
    g.DrawText(arrow, "<", PrevRect());
    g.DrawText(arrow, ">", NextRect());

    const bool hasSave = HasQuickSave();
    if (hasSave)
    {
      const IRECT sr = SaveRect();
      if (mHoverPart == 3)
        g.FillRect(VoLumColors::SEL_BG_SOFT, sr.GetPadded(-1.f));
      else if (mDirtyEdit)
        g.FillRect(IColor(32, 232, 168, 92), sr.GetPadded(-1.f));
      g.DrawLine(VoLumColors::DIVIDER, sr.L, mRECT.T + 3.f, sr.L, mRECT.B - 3.f);
      g.DrawLine(VoLumColors::DIVIDER, sr.R, mRECT.T + 3.f, sr.R, mRECT.B - 3.f);
      const IColor saveCol =
        mDirtyEdit ? VoLumColors::GOLD : (mHoverPart == 3 ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM_DIM);
      DrawQuickSaveGlyph(g, sr.GetPadded(-5.f), saveCol);
    }

    // No caret / no "PRESET" caption: only the cycle arrows (and optional save
    // button) reserve side space. Empty -> "No Preset". Clean -> name.
    // Dirty -> "<name>  (unsaved)", ALWAYS reserving the "(unsaved)" suffix
    // width first so a long preset name never clips the dirty marker away.
    const IRECT mid = mRECT.GetReducedFromLeft(22.f).GetReducedFromRight(hasSave ? 46.f : 22.f);
    const IRECT nameR = mid.GetPadded(-2.f, 0.f, -2.f, 0.f);
    const bool isEmpty = (mEmpty || mName.empty());
    const IColor col = mDirtyEdit ? VoLumColors::AMBER : (isEmpty ? VoLumColors::CREAM_DIM : VoLumColors::TEXT_BRIGHT);
    const IText nameTxt(13.f, col, "Josefin-Bold", EAlign::Center, EVAlign::Middle);
    const std::string baseName = isEmpty ? "No Preset" : mName;

    std::string finalLbl;
    if (mDirtyEdit)
    {
      static constexpr const char* kUnsavedSuffix = "  (unsaved)";
      const float suffixW = MeasureTextWidth(g, nameTxt, kUnsavedSuffix);
      const float availBaseW = std::max(0.f, (nameR.W() - 2.f) - suffixW);
      finalLbl = FitTextToWidth(mNameMemo, g, nameTxt, baseName.c_str(), availBaseW) + kUnsavedSuffix;
    }
    else
    {
      finalLbl = FitTextToWidth(mNameMemo, g, nameTxt, baseName.c_str(), nameR.W() - 2.f);
    }
    g.PathClipRegion(nameR);
    g.DrawText(nameTxt, finalLbl.c_str(), nameR);
    g.PathClipRegion();
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto pressed = mSecondPress.Press();
    (void)pressed;
    if (!mList.empty() && PrevRect().Contains(x, y))
    {
      Step(-1);
      return;
    }
    if (!mList.empty() && NextRect().Contains(x, y))
    {
      Step(1);
      return;
    }
    if (HasQuickSave() && SaveRect().Contains(x, y))
    {
      mQuickSave();
      return;
    }
    if (mOpen)
      mOpen();
  }

  // Only the arrows repeat: the name opens the preset menu, save triggers once.
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take() && !mList.empty() && (PrevRect().Contains(x, y) || NextRect().Contains(x, y)))
      OnMouseDown(x, y, mod);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    mMouseIsOver = true;
    int part = 2;
    const char* tip = "Open presets";
    if (!mList.empty() && PrevRect().Contains(x, y))
    {
      part = 1;
      tip = "Previous preset";
    }
    else if (!mList.empty() && NextRect().Contains(x, y))
    {
      part = 4;
      tip = "Next preset";
    }
    else if (HasQuickSave() && SaveRect().Contains(x, y))
    {
      part = 3;
      tip = "Save preset (Ctrl+S)";
    }
    if (part != mHoverPart)
    {
      mHoverPart = part;
      SetTooltip(tip);
      SetDirty(false);
    }
  }
  void OnMouseOut() override
  {
    mMouseIsOver = false;
    mHoverPart = 0;
    SetTooltip("");
    SetDirty(false);
  }

private:
  void Step(int dir)
  {
    if (mList.empty())
      return;
    const int idx = volum::StepPresetIndex(mIdx, dir, (int)mList.size());
    if (idx < 0)
      return;
    if (mRecall)
    {
      // The host applies the preset and calls SelectName() back, so we don't
      // touch the visible state here (keeps recall logic in one place).
      mRecall(idx);
      return;
    }
    mIdx = idx;
    mName = mList[(size_t)mIdx];
    mEmpty = false;
    mDirtyEdit = false; // cycling to a stored preset is a clean recall
    mFactory = false;
    SetDirty(false);
  }

  bool HasQuickSave() const { return static_cast<bool>(mQuickSave) && mRECT.W() >= 180.f; }
  IRECT PrevRect() const { return mRECT.GetFromLeft(22.f); }
  IRECT NextRect() const { return mRECT.GetFromRight(22.f); }
  IRECT SaveRect() const { return IRECT(mRECT.R - 46.f, mRECT.T, mRECT.R - 22.f, mRECT.B); }

  static void DrawQuickSaveGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float s = std::min(r.W(), r.H());
    const float cx = r.MW();
    const float cy = r.MH();
    const float l = cx - s * 0.5f;
    const float t = cy - s * 0.5f;
    const float rr = cx + s * 0.5f;
    const float b = cy + s * 0.5f;
    const float notch = s * 0.24f;
    g.PathClear();
    g.PathMoveTo(l, t);
    g.PathLineTo(rr - notch, t);
    g.PathLineTo(rr, t + notch);
    g.PathLineTo(rr, b);
    g.PathLineTo(l, b);
    g.PathClose();
    g.PathStroke(IPattern(col), 1.25f);
    g.DrawRect(col, IRECT(l + s * 0.22f, t, rr - s * 0.28f, t + s * 0.34f), nullptr, 1.0f);
    g.DrawRect(col, IRECT(l + s * 0.18f, b - s * 0.36f, rr - s * 0.18f, b), nullptr, 1.0f);
  }

  std::string mName;
  bool mEmpty = true;
  bool mDirtyEdit = false;
  bool mFactory = false;
  int mHoverPart = 0;
  std::vector<std::string> mList;
  int mIdx = -1;
  OpenCallback mOpen;
  RecallCallback mRecall;
  QuickSaveCallback mQuickSave;
  volum::textfit::Memo mNameMemo;
  volum::ui::SecondPressGate mSecondPress;
};
