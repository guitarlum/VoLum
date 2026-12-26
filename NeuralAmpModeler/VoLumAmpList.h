#pragma once

// Station scale and custom shelf share the same amp selection callbacks. The
// shelf scrolls independently; changing banks never changes the sounding rig.
#include "VoLumDialTone.h"
#include "VoLumCapturePreview.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumSecondPress.h"
#include "VoLumTuningFace.h"
#include <chrono>
#include <functional>
#include <vector>

class VoLumAmpListControl : public IControl
{
public:
  using SelectionCallback = std::function<void(int)>;
  using Action = std::function<void()>;
  VoLumAmpListControl(const IRECT& bounds, SelectionCallback select, SelectionCallback support, Action library)
  : IControl(bounds)
  , mCallback(std::move(select))
  , mSupportCallback(std::move(support))
  , mLibrary(std::move(library))
  {
    static_assert(volum::dial::kCount == volum::kAmpCount, "Every amp needs a station");
  }

  void SetCustomAmps(const std::vector<std::string>& names, const std::vector<int>& arts = {})
  {
    mCustomNames = names;
    mCustomArts = arts;
    mCustomArts.resize(names.size(), 0);
    Scroll(mScrollOffset);
    SetDirty(false);
  }
  void SetCustomCallbacks(SelectionCallback sel, Action add, SelectionCallback edit, SelectionCallback del)
  {
    mCustomSelectCb = std::move(sel);
    mCustomAddCb = std::move(add);
    mCustomEditCb = std::move(edit);
    mCustomDeleteCb = std::move(del);
  }
  void SetCustomSelected(int idx)
  {
    mSweep = {};
    mTuning.main.custom = idx;
    RevealCustom(idx);
    SetDirty(false);
  }
  void RevealCustom(int idx)
  {
    if (idx >= 0)
    {
      const auto row = volum::dial::ShelfCell(idx, mScrollOffset);
      if (row.T < volum::dial::kShelfTop)
        Scroll(mScrollOffset + row.T - volum::dial::kShelfTop);
      if (row.B > volum::dial::kShelfBottom)
        Scroll(mScrollOffset + row.B - volum::dial::kShelfBottom + 2.f);
    }
  }
  void SetSelected(int idx)
  {
    // A restored project or MIDI recall supersedes any pending pointer dwell.
    mSweep = {};
    mTuning.main = {idx, -1};
    SetDirty(false);
  }
  void SetLanes(bool dual, bool support, int factory, int custom)
  {
    if (mTuning.Retargets(dual, support))
    {
      mSweep = {};
      mScrubbing = false;
    }
    mTuning.dual = dual;
    mTuning.support = support;
    mTuning.partner = {factory, custom};
    SetDirty(false);
  }
  int GetSelected() const { return mTuning.main.factory; }
  int GetCustomSelected() const { return mTuning.main.custom; }
  int TargetCode() const { return mTuning.Target().Code(); }
  int GetCustomCount() const { return static_cast<int>(mCustomNames.size()); }
  bool CanPreview(const std::filesystem::path& file) { return mPreview.Readable(file); }

  void Select(int code)
  {
    using namespace volum::dial;
    if (code < 0 || code >= kCount + GetCustomCount())
      return;
    ClearVoLumKnobSelection(this);
    const auto current = mTuning.Target();
    if (code != current.Code())
    {
      mHistory.Remember(mTuning, code, current.custom < 0 ? "" : volum::custom::CustomAmpIdAt(current.custom));
      if (mTuning.ToSupport())
        mSupportCallback(code);
      else if (code < kCount)
        mCallback(code);
      else
        mCustomSelectCb(code - kCount);
      // A recalled rig dirties disjoint channel, cab, key, pedal and footer
      // regions. Composite those once on audition, never per needle movement.
      if (mScrubbing)
        GetUI()->SetAllControlsDirty();
    }
    mHover = -1;
    mShelf = false;
    SetDirty(false);
    if (auto* ui = GetUI())
      if (auto* bar = ui->GetControlWithTag(kCtrlTagVoLumDialActions))
        bar->SetDirty(false);
  }
  void Step(int dir)
  {
    const auto target = mTuning.Target();
    const int next = volum::dial::Step(target.factory, target.custom, GetCustomCount(), dir);
    const bool keepOpen = mShelf && next >= volum::dial::kCount;
    Select(next);
    mShelf = keepOpen;
    if (mShelf)
      RevealCustom(mTuning.Target().custom);
  }
  int Previous() const
  {
    return mHistory.Previous(mTuning, [](const auto& id) { return volum::custom::CustomAmpIndexById(id); });
  }
  std::string PreviousName() const
  {
    const int p = Previous(), idx = p - volum::dial::kCount;
    if (idx >= 0 && idx < GetCustomCount())
      return mCustomNames[idx];
    const int station = volum::dial::Position(p);
    return station < 0 ? "" : volum::dial::kStations[station].name;
  }
  void CommitSweep(bool release = false)
  {
    if (mSweep.pending < 0)
      return;
    const int pos = mSweep.Take(Now(), release);
    if (pos >= 0)
      Select(volum::dial::kStations[pos].amp);
  }
  bool CloseShelf()
  {
    if (!mShelf)
      return false;
    mShelf = false;
    mHover = -1;
    SetDirty(false);
    return true;
  }
  bool IsHit(float x, float y) const override { return (mShelf || y < 147.f) && IControl::IsHit(x, y); }
  void Draw(IGraphics& g) override
  {
    const auto panel = mShelf ? mRECT : mRECT.GetFromTop(94);
    FillVGradient(g, panel, VoLumColors::PANEL_TOP, VoLumColors::PANEL_BOT);
    g.DrawRect(VoLumColors::FRAME, panel);
    DrawCornerAccent(g, panel.L + 4, panel.T + 4, 7, false, false);
    DrawCornerAccent(g, panel.R - 4, panel.B - 4, 7, true, true);
    if (mShelf)
      DrawShelf(g);
    else
    {
      DrawScale(g);
      const int preview = mTuning.Preview(mHover, mScrubbing);
      if (preview >= 0)
        mFace.Draw(g, this, preview, mTuning.support);
    }
  }
  void OnRescale() override
  {
    mFace.faces = {};
    mScale = nullptr;
    for (auto& l : mCustomArtLayers)
      l = nullptr;
  }
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    const auto pressed = mSecondPress.Press();
    using namespace volum::dial;
    ClearVoLumKnobSelection(this);
    if (!mShelf)
    {
      const int s = StationAt(x, y);
      if (s >= 0)
      {
        mScrubbing = true;
        mNeedleX = x;
        Select(kStations[s].amp);
      }
      else if (x >= 777.f)
      {
        if (y < 100.f)
          mLibrary();
        else if (x >= 851.f)
          mCustomAddCb();
        else
        {
          mHover = -1;
          mShelf = true;
          RevealCustom(mTuning.Target().custom);
          SetDirty(false);
        }
      }
      return;
    }
    if (y < kShelfTop)
    {
      if (x < 140.f)
        CloseShelf();
      else if (x >= 769.f)
        mCustomAddCb();
      return;
    }
    if (x >= 875.f && Scrollable())
    {
      IRECT track, thumb;
      ScrollbarGeometry(track, thumb);
      mDraggingScrollbar = true;
      mDragGrabDY = thumb.Contains(x, y) ? y - thumb.T : thumb.H() / 2.f;
      DragThumb(y);
      return;
    }
    const int i = ShelfAt(x, y, mScrollOffset, GetCustomCount());
    if (i < 0)
      return;
    const auto c = ShelfCell(i, mScrollOffset);
    if (x >= c.R - 24)
      mCustomDeleteCb(i);
    else if (x >= c.R - 48)
      mCustomEditCb(i);
    else
      Select(kCount + i);
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (mSecondPress.Take())
      OnMouseDown(x, y, mod);
  }
  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override
  {
    if (mDraggingScrollbar)
    {
      DragThumb(y);
      return;
    }
    if (!mScrubbing)
      return;
    const int i = volum::dial::StationAt(x, y);
    if (i >= 0 && (x != mNeedleX || i != mHover))
    {
      mNeedleX = x;
      mSweep.Cross(i, Now());
      mHover = i;
      SetDirty(false);
    }
  }
  void OnMouseUp(float, float, const IMouseMod&) override
  {
    if (mScrubbing)
    {
      mScrubbing = false;
      CommitSweep(true);
      SetDirty(false);
    }
    if (mDraggingScrollbar)
    {
      mDraggingScrollbar = false;
      SetDirty(false);
    }
  }
  void OnMouseWheel(float x, float y, const IMouseMod& mod, float d) override
  {
    if (mShelf)
    {
      Scroll(mScrollOffset - d * volum::dial::kRowHeight);
      OnMouseOver(x, y, mod);
    }
    else if (mod.S)
    {
      if (const int steps = mWheel.OnDelta(d))
        Step(steps > 0 ? -1 : 1);
    }
    else
      mWheel.Reset();
  }
  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    using namespace volum::dial;
    const int i = mShelf ? ShelfAt(x, y, mScrollOffset, GetCustomCount()) : StationAt(x, y);
    std::string tip;
    if (i >= 0)
    {
      if (mShelf)
      {
        const float right = ShelfCell(i, mScrollOffset).R;
        tip = (x >= right - 24 ? "Delete " : x >= right - 48 ? "Edit " : "") + mCustomNames[i];
      }
      else
      {
        const auto& s = kStations[i];
        tip = std::string(volum::kAmps[s.amp].folderName) + " | Drag or Shift+wheel to audition";
      }
    }
    else if (!mShelf && x >= 851.f && y >= 100.f)
      tip = "Add custom amp";
    if (tip != mTip)
    {
      mTip = tip;
      SetTooltip(mTip.c_str());
    }
    if (i != mHover)
    {
      mHover = i;
      SetDirty(false);
    }
  }
  void OnMouseOut() override
  {
    if (mHover != -1)
    {
      mHover = -1;
      SetDirty(false);
    }
  }

private:
  static double Now()
  {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  void DrawScale(IGraphics& g)
  {
    using namespace volum::dial;
    const auto accent = mTuning.support ? VoLumColors::TEAL : VoLumColors::GOLD;
    const auto style = mTuning.support ? VoLumSelectionStyle::ListTeal : VoLumSelectionStyle::Brass;
    if (!g.CheckLayer(mScale))
    {
      g.StartLayer(this, mRECT.GetFromTop(94));
      DrawBands(g);
      for (int i = 0; i < kCount; ++i)
      {
        const auto r = StationRect(i).As<IRECT>();
        const IRECT iconArea(r.MW() - 13, 76, r.MW() + 13, 102);
        DrawSidebarMiniFractal(
          g, iconArea, FractalCaseForAmp(kStations[i].amp), VoLumColors::TEAL, VoLumColors::GOLD_DIM);
        g.DrawText(IText(10.5f, VoLumColors::TEAL, "Josefin-Sans"), kVoices[i], IRECT(r.L, 117, r.R, 132));
        for (int j = -4; j <= 5; ++j)
        {
          const float x = r.MW() + j * 5;
          g.DrawLine(VoLumColors::GOLD_DIM.WithOpacity(.7f), x, j == 0 ? 132 : 137, x, 140);
        }
      }
      mScale = g.EndLayer();
    }
    g.DrawLayer(mScale);
    for (int i = 0; i < kCount; ++i)
    {
      const auto& s = kStations[i];
      const auto r = StationRect(i).As<IRECT>();
      const bool selected = s.amp == TargetCode();
      DrawVoLumSelection(g, r.GetPadded(-1), selected, mHover == i, style);
      const IText name(11.5f, SelectionInkColor(style, selected), "Josefin-Bold");
      g.DrawText(name, s.name, IRECT(r.L, 101, r.R, 118));
      if (selected)
        g.DrawLine(accent, r.MW(), 132, r.MW(), 140, nullptr, 2.5f);
      if (mTuning.dual && !selected && s.amp == (mTuning.support ? mTuning.main : mTuning.partner).Code())
        DrawDiamond(g, r.MW(), 136, 3, mTuning.support ? VoLumColors::GOLD : VoLumColors::TEAL);
    }
    if (mScrubbing)
      DrawNeedle(g, mNeedleX);
    g.DrawLine(VoLumColors::FRAME, 774, 62, 774, 138);
    if (mTuning.dual)
      g.DrawText(
        IText(10, accent, "Josefin-Bold"), mTuning.support ? "TO SUPPORT" : "TO MAIN", IRECT(778, 55, 883, 72));
    g.DrawText(IText(13, VoLumColors::GOLD, "Josefin-Bold"), "All amps", IRECT(778, mTuning.dual ? 72 : 63, 883, 97));
    g.DrawText(IText(13, VoLumColors::TEAL, "Josefin-Bold"), "Custom", IRECT(778, 101, 851, 135));
    DrawPlusGlyph(g, IRECT(851, 101, 882, 135), VoLumColors::TEAL);
  }
  float ContentHeight() const { return volum::dial::ShelfHeight(GetCustomCount()); }
  bool Scrollable() const { return volum::amplist::Scrollable(ContentHeight(), volum::dial::kShelfHeight); }
  void Scroll(float offset)
  {
    mScrollOffset = std::clamp(offset, 0.f, std::max(0.f, ContentHeight() - volum::dial::kShelfHeight));
    SetDirty(false);
  }
  void ScrollbarGeometry(IRECT& track, IRECT& thumb) const
  {
    using namespace volum::dial;
    const auto metrics =
      volum::amplist::ComputeScroll(kShelfTop, kShelfBottom, kShelfHeight, ContentHeight(), mScrollOffset);
    const float x = volum::dial::ShelfCell(3, 0).R + volum::amplist::kScrollGutter;
    track = IRECT(x, metrics.trackTop, x + 5, metrics.trackTop + metrics.trackH);
    thumb = IRECT(x, metrics.thumbY, x + 5, metrics.thumbY + metrics.thumbH);
  }
  void DragThumb(float y)
  {
    IRECT track, thumb;
    ScrollbarGeometry(track, thumb);
    Scroll(volum::amplist::ThumbYToScroll(
      y - mDragGrabDY, track.T, track.H(), thumb.H(), ContentHeight() - volum::dial::kShelfHeight));
  }
  void DrawShelf(IGraphics& g)
  {
    using namespace volum::dial;
    const IText title(13, VoLumColors::GOLD, "Josefin-Bold");
    g.DrawText(title, "<  Factory", IRECT(18, 55, 115, 81));
    const auto count = std::string("CUSTOM   /   ") + std::to_string(GetCustomCount())
                       + (mTuning.dual ? (mTuning.support ? "   /   SUPPORT" : "   /   MAIN") : "");
    g.DrawText(title, count.c_str(), IRECT(310, 55, 590, 81));
    g.DrawText(IText(13, VoLumColors::TEAL, "Josefin-Bold"), "+  Add amp", IRECT(769, 55, 883, 81));
    const int start = static_cast<int>(mScrollOffset / kRowHeight) * kColumns;
    const int end = std::min(GetCustomCount(), start + (kShelfRows + 1) * kColumns);
    if (end == 0)
      g.DrawText(title, "Add your first .nam capture", IRECT(30, 84, 870, 140));
    for (int i = start; i < end; ++i)
    {
      const int art = std::clamp(mCustomArts[i], 0, (int)mCustomArtLayers.size() - 1);
      if (!g.CheckLayer(mCustomArtLayers[art]))
      {
        const IRECT box(20, 85, 42, 107);
        g.StartLayer(this, box);
        DrawCustomAmpArt(g, box, art);
        mCustomArtLayers[art] = g.EndLayer();
      }
    }
    g.PathClipRegion(IRECT(16, kShelfTop, 875, kShelfBottom));
    for (int i = start; i < end; ++i)
    {
      const auto cell = ShelfCell(i, mScrollOffset).As<IRECT>();
      const int art = std::clamp(mCustomArts[i], 0, (int)mCustomArtLayers.size() - 1);
      const auto style = VoLumSelectionStyle::ListTeal;
      const bool selected = mTuning.Target().custom == i;
      DrawVoLumSelection(g, cell, selected, i == mHover, style);
      const IRECT iconArea(cell.L + 3, cell.T + 3, cell.L + 25, cell.B - 3);
      if (mCustomArtLayers[art])
        g.DrawFittedLayer(mCustomArtLayers[art], iconArea, nullptr);
      const IText font(12, SelectionInkColor(style, selected), "Josefin-Bold", EAlign::Near);
      const IRECT name(cell.L + 30, cell.T, cell.R - 50, cell.B);
      g.DrawText(font, FitTextToWidth(g, font, mCustomNames[i].c_str(), name.W()).c_str(), name);
      DrawShelfActions(g, cell);
    }
    g.PathClipRegion();
    if (Scrollable())
    {
      IRECT track, thumb;
      ScrollbarGeometry(track, thumb);
      DrawVoLumScrollbar(g, track, thumb, mDraggingScrollbar);
    }
  }
  static void DrawPlusGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH(), s = 6.f;
    g.DrawLine(col, cx - s, cy, cx + s, cy, nullptr, 1.6f);
    g.DrawLine(col, cx, cy - s, cx, cy + s, nullptr, 1.6f);
  }

  SelectionCallback mCallback, mSupportCallback, mCustomSelectCb, mCustomEditCb, mCustomDeleteCb;
  Action mLibrary, mCustomAddCb;
  volum::dial::Tuning mTuning;
  volum::dial::StationPreview mFace;
  volum::dial::History mHistory;
  int mHover = -1;
  bool mShelf = false, mDraggingScrollbar = false, mScrubbing = false;
  float mScrollOffset = 0, mDragGrabDY = 0, mNeedleX = 0;
  std::string mTip;
  std::vector<std::string> mCustomNames;
  std::vector<int> mCustomArts;
  ILayerPtr mScale;
  std::array<ILayerPtr, volum::custom::kNumCustomArts> mCustomArtLayers;
  volum::dial::Sweep mSweep;
  volum::ui::CapturePreview mPreview;
  volum::keyboard::WheelAccumulator mWheel;
  volum::ui::SecondPressGate mSecondPress;
};
