#pragma once

// Station scale and custom shelf share the same amp selection callbacks. The
// shelf scrolls independently; changing banks never changes the sounding rig.
#include "VoLumDialTone.h"
#include "VoLumCapturePreview.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumSecondPress.h"
#include <chrono>
#include <functional>
#include <vector>

class VoLumAmpListControl : public IControl
{
public:
  using SelectionCallback = std::function<void(int)>;
  using Action = std::function<void()>;
  VoLumAmpListControl(const IRECT& bounds, SelectionCallback select, Action library)
  : IControl(bounds)
  , mCallback(std::move(select))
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
    mCustomSelected = idx;
    if (idx >= 0)
    {
      const auto row = volum::dial::ShelfCell(idx, mScrollOffset);
      if (row.T < volum::dial::kShelfTop)
        Scroll(mScrollOffset + row.T - volum::dial::kShelfTop);
      if (row.B > volum::dial::kShelfBottom)
        Scroll(mScrollOffset + row.B - volum::dial::kShelfBottom + 2.f);
    }
    SetDirty(false);
  }
  void SetSelected(int idx)
  {
    // A restored project or MIDI recall supersedes any pending pointer dwell.
    mSweep = {};
    mSelected = idx;
    mCustomSelected = -1;
    SetDirty(false);
  }
  int GetSelected() const { return mSelected; }
  int GetCustomSelected() const { return mCustomSelected; }
  int GetCustomCount() const { return static_cast<int>(mCustomNames.size()); }
  bool CanPreview(const std::filesystem::path& file) { return mPreview.Readable(file); }

  void Select(int code)
  {
    using namespace volum::dial;
    const int current = mCustomSelected < 0 ? mSelected : kCount + mCustomSelected;
    if (code < 0 || code >= kCount + GetCustomCount())
      return;
    ClearVoLumKnobSelection(this);
    if (code != current)
    {
      mPrevious = mSelected;
      mPreviousCustom = mCustomSelected < 0 ? "" : volum::custom::CustomAmpIdAt(mCustomSelected);
      if (code < kCount)
        mCallback(code);
      else
        mCustomSelectCb(code - kCount);
    }
    mShelf = false;
    SetDirty(false);
    if (auto* ui = GetUI())
      if (auto* bar = ui->GetControlWithTag(kCtrlTagVoLumDialActions))
        bar->SetDirty(false);
  }
  void Step(int dir)
  {
    const int next = volum::dial::Step(mSelected, mCustomSelected, GetCustomCount(), dir);
    Select(next);
    mShelf = next >= volum::dial::kCount;
  }
  int Previous() const
  {
    const int i = mPreviousCustom.empty() ? -1 : volum::custom::CustomAmpIndexById(mPreviousCustom);
    return i >= 0 ? volum::dial::kCount + i : mPrevious;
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
  void Draw(IGraphics& g) override
  {
    FillVGradient(g, mRECT, VoLumColors::PANEL_TOP, VoLumColors::PANEL_BOT);
    g.DrawRect(VoLumColors::FRAME, mRECT);
    DrawCornerAccent(g, mRECT.L + 4, mRECT.T + 4, 7, false, false);
    DrawCornerAccent(g, mRECT.R - 4, mRECT.B - 4, 7, true, true);
    if (mShelf)
      DrawShelf(g);
    else
      DrawScale(g);
  }
  void OnRescale() override
  {
    for (auto& l : mIconLayers)
      l = nullptr;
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
          mShelf = true;
          SetDirty(false);
        }
      }
      return;
    }
    if (y < kShelfTop)
    {
      if (x < 140.f)
      {
        mShelf = false;
        SetDirty(false);
      }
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
    if (i >= 0 && mSweep.pending != i)
    {
      mSweep.Cross(i, Now());
      mHover = i;
      SetDirty(false);
    }
  }
  void OnMouseUp(float, float, const IMouseMod&) override
  {
    mScrubbing = false;
    CommitSweep(true);
    if (mDraggingScrollbar)
    {
      mDraggingScrollbar = false;
      SetDirty(false);
    }
  }
  void OnMouseWheel(float, float, const IMouseMod&, float d) override
  {
    if (mShelf)
      Scroll(mScrollOffset - d * volum::dial::kRowHeight);
    else if (const int steps = mWheel.OnDelta(d))
      Step(steps > 0 ? -1 : 1);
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
        tip = std::string(volum::kAmps[s.amp].displayName) + " - " + s.voice + " | Drag to audition";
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
    const auto band = [&](int first, int last, const char* label) {
      const float l = StationRect(first).L + 4, r = StationRect(last).R - 4;
      const IText font(11, VoLumColors::GOLD, "Josefin-Bold");
      IRECT measured;
      g.MeasureText(font, label, measured);
      const float half = measured.W() / 2 + 6, mid = (l + r) / 2;
      if (l < mid - half)
      {
        g.DrawLine(VoLumColors::FRAME, l, 65, mid - half, 65);
        g.DrawLine(VoLumColors::FRAME, mid + half, 65, r, 65);
      }
      g.DrawText(font, label, IRECT(l, 56, r, 74));
    };
    band(0, 2, "CLEAN");
    band(3, 3, "BOTH");
    band(4, 7, "CRUNCH");
    band(8, 14, "HIGH GAIN");
    for (int i = 0; i < kCount; ++i)
    {
      const auto& s = kStations[i];
      const auto r = StationRect(i).As<IRECT>();
      const IRECT iconArea(r.L + 7, 77, r.R - 7, 113);
      const bool selected = mCustomSelected < 0 && s.amp == mSelected;
      const auto style = VoLumSelectionStyle::Brass;
      DrawVoLumSelection(g, r.GetPadded(-1), selected, mHover == i, style);
      if (!g.CheckLayer(mIconLayers[i]))
      {
        g.StartLayer(this, iconArea);
        DrawSidebarMiniFractal(g, iconArea, FractalCaseForAmp(s.amp), VoLumColors::TEAL, VoLumColors::GOLD_DIM);
        mIconLayers[i] = g.EndLayer();
      }
      if (mIconLayers[i])
        g.DrawFittedLayer(mIconLayers[i], iconArea, nullptr);
      const IText name(11.5f, SelectionInkColor(style, selected), "Josefin-Bold");
      g.DrawText(name, s.name, IRECT(r.L, 112, r.R, 131));
      for (int j = -4; j <= 5; ++j)
      {
        const float x = r.MW() + j * 5;
        g.DrawLine(j == 0 && selected ? VoLumColors::GOLD : VoLumColors::GOLD_DIM.WithOpacity(.63f), x,
                   j == 0 ? 131 : 136, x, 140, nullptr, j == 0 && selected ? 2.5f : 1.f);
      }
    }
    g.DrawLine(VoLumColors::FRAME, 774, 62, 774, 138);
    g.DrawText(IText(13, VoLumColors::GOLD, "Josefin-Bold"), "All amps", IRECT(778, 63, 883, 97));
    g.DrawText(IText(13, VoLumColors::TEAL, "Josefin-Bold"), "Custom", IRECT(778, 101, 851, 135));
    DrawPlusGlyph(g, IRECT(851, 101, 882, 135), VoLumColors::TEAL);
  }
  float ContentHeight() const { return volum::dial::ShelfHeight(GetCustomCount()); }
  bool Scrollable() const { return volum::amplist::Scrollable(ContentHeight(), 60.f); }
  void Scroll(float offset)
  {
    mScrollOffset = std::clamp(offset, 0.f, std::max(0.f, ContentHeight() - 60.f));
    SetDirty(false);
  }
  void ScrollbarGeometry(IRECT& track, IRECT& thumb) const
  {
    const auto metrics = volum::amplist::ComputeScroll(82, 142, 60, ContentHeight(), mScrollOffset);
    const float x = volum::dial::ShelfCell(3, 0).R + volum::amplist::kScrollGutter;
    track = IRECT(x, metrics.trackTop, x + 5, metrics.trackTop + metrics.trackH);
    thumb = IRECT(x, metrics.thumbY, x + 5, metrics.thumbY + metrics.thumbH);
  }
  void DragThumb(float y)
  {
    IRECT track, thumb;
    ScrollbarGeometry(track, thumb);
    Scroll(volum::amplist::ThumbYToScroll(y - mDragGrabDY, track.T, track.H(), thumb.H(), ContentHeight() - 60.f));
  }
  void DrawShelf(IGraphics& g)
  {
    using namespace volum::dial;
    const IText title(13, VoLumColors::GOLD, "Josefin-Bold");
    g.DrawText(title, "<  Factory", IRECT(18, 55, 115, 81));
    const auto count = std::string("CUSTOM   /   ") + std::to_string(GetCustomCount());
    g.DrawText(title, count.c_str(), IRECT(310, 55, 590, 81));
    g.DrawText(IText(13, VoLumColors::TEAL, "Josefin-Bold"), "+  Add amp", IRECT(769, 55, 883, 81));
    const int start = static_cast<int>(mScrollOffset / kRowHeight) * kColumns;
    const int end = std::min(GetCustomCount(), start + 3 * kColumns);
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
      DrawVoLumSelection(g, cell, mCustomSelected == i, i == mHover, style);
      const IRECT iconArea(cell.L + 3, cell.T + 3, cell.L + 25, cell.B - 3);
      if (mCustomArtLayers[art])
        g.DrawFittedLayer(mCustomArtLayers[art], iconArea, nullptr);
      const IText font(12, SelectionInkColor(style, mCustomSelected == i), "Josefin-Bold", EAlign::Near);
      const IRECT name(cell.L + 30, cell.T, cell.R - 50, cell.B);
      g.DrawText(font, FitTextToWidth(g, font, mCustomNames[i].c_str(), name.W()).c_str(), name);
      DrawPenGlyph(g, cell.GetFromRight(48).GetFromLeft(24), VoLumColors::CREAM_DIM);
      DrawBinGlyph(g, cell.GetFromRight(24), VoLumColors::CREAM_DIM);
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

  // A diagonal pencil: two parallel body lines, an end cap, and a converging
  // nib at the bottom-left so it reads as a pencil even at ~14px.
  static void DrawPenGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH();
    const float t = 1.4f;
    // body (two parallels, bottom-left -> top-right)
    g.DrawLine(col, cx - 5.f, cy + 4.f, cx + 3.f, cy - 4.f, nullptr, t);
    g.DrawLine(col, cx - 2.f, cy + 6.f, cx + 5.f, cy - 1.f, nullptr, t);
    // eraser end cap (top-right)
    g.DrawLine(col, cx + 3.f, cy - 4.f, cx + 5.f, cy - 1.f, nullptr, t);
    // nib converging to a point (bottom-left)
    g.DrawLine(col, cx - 5.f, cy + 4.f, cx - 6.f, cy + 7.f, nullptr, t);
    g.DrawLine(col, cx - 2.f, cy + 6.f, cx - 6.f, cy + 7.f, nullptr, t);
  }

  static void DrawBinGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH();
    const IRECT body(cx - 5.f, cy - 3.f, cx + 5.f, cy + 6.f);
    g.DrawRect(col, body, nullptr, 1.3f);
    g.DrawLine(col, cx - 7.f, cy - 3.f, cx + 7.f, cy - 3.f, nullptr, 1.3f); // lid
    g.DrawLine(col, cx - 2.f, cy - 6.f, cx + 2.f, cy - 6.f, nullptr, 1.3f); // handle
  }

  SelectionCallback mCallback, mCustomSelectCb, mCustomEditCb, mCustomDeleteCb;
  Action mLibrary, mCustomAddCb;
  int mSelected = 0, mCustomSelected = -1, mHover = -1, mPrevious = -1;
  bool mShelf = false, mDraggingScrollbar = false, mScrubbing = false;
  float mScrollOffset = 0, mDragGrabDY = 0;
  std::string mTip, mPreviousCustom;
  std::vector<std::string> mCustomNames;
  std::vector<int> mCustomArts;
  std::array<ILayerPtr, volum::dial::kCount> mIconLayers;
  std::array<ILayerPtr, volum::custom::kNumCustomArts> mCustomArtLayers;
  volum::dial::Sweep mSweep;
  volum::ui::CapturePreview mPreview;
  volum::keyboard::WheelAccumulator mWheel;
  volum::ui::SecondPressGate mSecondPress;
};
