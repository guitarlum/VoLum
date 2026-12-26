#pragma once

// VoLumCustomOverlayControl: the full-window custom-content overlay (Manage CRUD
// list + file-first amp Builder). Extracted from VoLumCustomUi.h for file-size
// hygiene; include VoLumCustomUi.h (the umbrella) rather than this directly.

#include "VoLumArtPickerGrid.h"
#include "VoLumColorHelpers.h"
#include "VoLumCustomContentApi.h"
#include "VoLumFractalArt.h"
#include "VoLumHarnessEnv.h"
#include "VoLumImportNaming.h"
#include "VoLumPrePostLock.h"
#include "VoLumIrFileGuard.h"
#include "VoLumOverlayActionCodes.h"
#include "VoLumPresetBar.h"
#include "VoLumRigRepair.h" // LibraryKind for the delete-while-playing callbacks
#include "VoLumListMenu.h"
#include "VoLumConfirmDialog.h"
#include "VoLumScroll.h"
#include "VoLumStageArtCache.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// Overlay: Presets + Builder
// ---------------------------------------------------------------------------
class VoLumCustomOverlayControl : public IControl
{
public:
  // Which managed list the (shared) Manage screen is editing.
  enum class ManageKind
  {
    Presets,
    IR,
    Pedals
  };

  // editIdx is the custom-amp index being edited, or -1 for a brand-new amp.
  // The host updates that entry in place (no duplicate) when editIdx >= 0.
  // Empty return value means success. A non-empty error keeps the builder open
  // so a failed copy/NAM validation can never look like a successful save.
  using BuilderSavedCallback = std::function<std::string(const volum::custom::CustomAmp& amp, int editIdx)>;
  using ChangedCallback = std::function<void()>; // a managed list was mutated

  explicit VoLumCustomOverlayControl(const IRECT& fullBounds)
  : IControl(fullBounds)
  {
    mIgnoreMouse = false;
    mEntryText = IText(14.f, VoLumColors::TEXT_BRIGHT, "Josefin-Bold", EAlign::Near, EVAlign::Middle, 0.f,
                       IColor(245, 14, 16, 22), VoLumColors::TEXT_BRIGHT);
  }

  // changedCb fires whenever a managed list is mutated so the host can re-sync
  // dependent UI (e.g. the preset header bar).
  // Routes a destructive delete through the shared confirm modal:
  //   confirmCb(message, onConfirm) -> shows "Are you sure?"; onConfirm runs the
  //   actual delete if the user accepts.
  using ConfirmCallback =
    std::function<void(const std::string& message, std::function<void()> onConfirm, const std::string& confirmLabel)>;

  // Primary action for a double-clicked Manage row (recall preset / select IR /
  // load pedal). pedalSlot is the originating PRE NAM slot for Pedals (else -1).
  using PrimaryActionCallback = std::function<void(ManageKind kind, int ampIdx, int pedalSlot, int index)>;

  void SetCallbacks(BuilderSavedCallback builderCb, ChangedCallback changedCb = nullptr)
  {
    mBuilderSaved = std::move(builderCb);
    mChanged = std::move(changedCb);
  }

  void SetConfirmCallback(ConfirmCallback cb) { mConfirm = std::move(cb); }
  void SetPrimaryActionCallback(PrimaryActionCallback cb) { mPrimaryAction = std::move(cb); }

  // Asks for a name through the shared name dialog (VoLumNameDialog.h), so every
  // name field in VoLum edits the same way. onName runs only on confirm; a cancel
  // writes nothing. Unset (unit tests, no plugin) falls back to iPlug's text entry.
  using NamePromptCallback = std::function<void(
    const std::string& title, const std::string& message, const std::string& seed, std::size_t maxLen,
    const std::string& confirmLabel, std::function<void(const std::string&)> onName, std::function<void()> onCancel)>;
  void SetNamePromptCallback(NamePromptCallback cb) { mNamePrompt = std::move(cb); }

  // Delete of an id this instance is currently playing (VoLumRigRepair.h).
  //   planCb: asked before the delete; returns the confirm body, which names the
  //           in-use case and where the lane is going. Planning has to happen
  //           first, because a pedal's rig reference is its capture index and the
  //           delete takes that with it.
  //   applyCb: asked after the delete; moves the lane off the dead payload.
  // Unset (unit tests, no plugin) falls back to the plain "cannot be undone" copy
  // and no repair.
  using RigRepairPlanCallback =
    std::function<std::string(volum::rig::LibraryKind, const std::string& id, const std::string& displayName)>;
  using RigRepairApplyCallback = std::function<void()>;
  void SetRigRepairCallbacks(RigRepairPlanCallback planCb, RigRepairApplyCallback applyCb)
  {
    mPlanRigRepair = std::move(planCb);
    mApplyRigRepair = std::move(applyCb);
  }

  // F5 preset capture hooks (real backend). SaveCb captures the live settings
  // into a new named preset and returns its bank index; OverwriteCb replaces the
  // snapshot of preset `index`. When unset the bridge stores default settings.
  using SavePresetCallback = std::function<int(const std::string& name)>;
  using OverwritePresetCallback = std::function<void(int index)>;
  // Rename and delete go straight to the bridge rather than through the plugin, so
  // they need the owner key of the instance that owns this overlay. Resolving the
  // bank from an ambient process-global key meant the most recently active editor
  // decided which bank every editor acted on, and this editor's delete could land
  // in another instance's presets. The callback returns that key (and, on the
  // plugin side, still re-claims the capture/apply hooks).
  using ClaimPresetOpsCallback = std::function<std::string()>;
  void SetPresetCallbacks(SavePresetCallback saveCb, OverwritePresetCallback overwriteCb,
                          ClaimPresetOpsCallback claimCb = nullptr)
  {
    mSavePreset = std::move(saveCb);
    mOverwritePreset = std::move(overwriteCb);
    mClaimPresetOps = std::move(claimCb);
  }

  // ampIdx/ampName only matter for Presets; pedalSlot only for Pedals.
  void ShowManage(ManageKind kind, int ampIdx = 0, const char* ampName = nullptr, int pedalSlot = -1)
  {
    InvalidateArtTileLayers();
    mScreen = volum::custom::Screen::Presets; // "Presets" enum == the Manage list screen
    mManageKind = kind;
    mAmpIdx = ampIdx;
    mAmpName = ampName ? ampName : "";
    mPedalSlot = pedalSlot;
    ReloadList();
    mSel = -1;
    mManageScroll = 0.f;
    ResetTransient();
    Hide(false);
    SetDirty(false);
  }

  // editIdx >= 0 edits an existing custom amp (loads its real manifest so the
  // coverage grid shows that amp's actual files/cabs - not a fixed demo); -1
  // starts a fresh draft. ampName seeds the name field for a new amp.
  void ShowBuilder(bool editExisting, const char* ampName, int editIdx = -1)
  {
    mScreen = volum::custom::Screen::Builder;
    mBuilderEditIdx = editExisting ? editIdx : -1;
    mBuilderAmp = (editExisting && editIdx >= 0) ? volum::custom::CustomAmpAt(editIdx) : NewBuilderAmp(ampName);
    mBuilderFileScroll = 0.f;
    const int displayArt = volumart::art::NormalizeCustomArtStyle(mBuilderAmp.art);
    mBuilderArtScroll = volum::artpicker::ScrollToRevealTile(0.f, displayArt, volum::custom::kNumCustomArts);
    ResetTransient();
    Hide(false);
    SetDirty(false);
  }

  // Keyboard nav for the builder art picker (3-column scrollable grid). Called
  // by the global key handler while this overlay is the focused surface so
  // arrows move the art selection here instead of the amp list behind the
  // overlay. Returns true when it consumed the key.
  bool OnArrowKey(int vk)
  {
    if (mScreen != volum::custom::Screen::Builder)
      return false;
    const int n = volum::custom::kNumCustomArts;
    const int cur = volumart::art::NormalizeCustomArtStyle(mBuilderAmp.art);
    int dCol = 0;
    int dRow = 0;
    if (vk == kVK_LEFT)
      dCol = -1;
    else if (vk == kVK_RIGHT)
      dCol = 1;
    else if (vk == kVK_UP)
      dRow = -1;
    else if (vk == kVK_DOWN)
      dRow = 1;
    else
      return false;
    const int a = volum::artpicker::StepTile(cur, n, dCol, dRow);
    mBuilderAmp.art = a;
    mBuilderArtScroll = volum::artpicker::ScrollToRevealTile(mBuilderArtScroll, a, n);
    SetDirty(false);
    return true;
  }

  void Draw(IGraphics& g) override
  {
    ReleaseArtTileLayersInDraw();
    mHotspots.clear();
    mHotspotTips.clear();
    mPopupHotspots.clear();
    g.FillRect(IColor(185, 8, 10, 14), mRECT);

    const IRECT panel = PanelRect();
    DrawPanelDepth(g, panel);
    g.DrawRect(VoLumColors::FRAME, panel);
    g.DrawRect(IColor(90, 200, 180, 100), panel.GetPadded(2.f));
    const float cs = 18.f, m = 8.f;
    DrawCornerAccent(g, panel.L + m, panel.T + m, cs, false, false, VoLumColors::CORNER);
    DrawCornerAccent(g, panel.R - m, panel.T + m, cs, true, false, VoLumColors::CORNER);
    DrawCornerAccent(g, panel.L + m, panel.B - m, cs, false, true, VoLumColors::CORNER);
    DrawCornerAccent(g, panel.R - m, panel.B - m, cs, true, true, VoLumColors::CORNER);

    const IRECT head = panel.GetPadded(-20.f, -16.f, -20.f, 0.f).GetFromTop(34.f);
    g.DrawText(IText(18.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Near, EVAlign::Middle), TitleForScreen(), head);
    const IRECT closeR(panel.R - 36.f, panel.T + 12.f, panel.R - 12.f, panel.T + 36.f);
    DrawClose(g, closeR);
    AddHotspot(closeR, kClose, "Close");

    const IRECT body = panel.GetPadded(-22.f, -56.f, -22.f, -18.f);
    if (mScreen == volum::custom::Screen::Presets)
      DrawManage(g, body);
    else if (mScreen == volum::custom::Screen::Builder)
      DrawBuilder(g, body);

    // Hover affordance: subtle highlight on whichever interactive hotspot the
    // cursor is over (Manage overwrite/rename/trash icons, rows, and every
    // builder component). Drawn last so it reads as a button-hover glow.
    if (!mPopupOpen && mHoverAction >= 0)
      for (const auto& hs : mHotspots)
        if (hs.second == mHoverAction)
        {
          const IRECT hr = hs.first.GetPadded(-1.f);
          g.FillRoundRect(IColor(30, 230, 202, 120), hr, 3.f);
          g.DrawRoundRect(IColor(150, 230, 202, 120), hr, 3.f);
          break;
        }

    if (mPopupOpen)
      DrawPopup(g);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    // Records that this overlay owns the gesture in progress. See OnMouseDblClick.
    // A click outside the panel closes the overlay and claims nothing.
    mOwnsGesture = PanelRect().Contains(x, y);
    mGestureConfirmEpoch = VoLumConfirmClickEpoch();

    if (mPopupOpen)
    {
      for (const auto& hs : mPopupHotspots)
        if (hs.first.Contains(x, y))
        {
          HandlePopup(hs.second, hs.first);
          return;
        }
      // Only a click OUTSIDE dismisses. Clicking the popover's own chrome - its
      // title, the gaps between rows, a grayed-out stepper - used to close it,
      // which made the IR editor feel like it was fighting the user.
      if (mPopupRect.Contains(x, y))
        return;
      mPopupOpen = false;
      SetDirty(false);
      return;
    }
    if (!PanelRect().Contains(x, y))
    {
      Hide(true);
      return;
    }
    if (mScreen != volum::custom::Screen::Builder
        && mManageBar.OnDown(x, y, mManageTrack.L, mManageTrack.R, mManageScrollM))
    {
      mManageScroll =
        volum::scroll::ThumbYToScroll(y - mManageBar.grabDY, mManageScrollM.trackTop, mManageScrollM.trackH,
                                      mManageScrollM.thumbH, mManageScrollM.maxScroll);
      SetDirty(false);
      return;
    }
    if (mScreen == volum::custom::Screen::Builder
        && mBuilderArtBar.OnDown(x, y, mBuilderArtTrack.L, mBuilderArtTrack.R, mBuilderArtScrollM))
    {
      mBuilderArtScroll =
        volum::scroll::ThumbYToScroll(y - mBuilderArtBar.grabDY, mBuilderArtScrollM.trackTop, mBuilderArtScrollM.trackH,
                                      mBuilderArtScrollM.thumbH, mBuilderArtScrollM.maxScroll);
      SetDirty(false);
      return;
    }
    for (const auto& hs : mHotspots)
      if (hs.first.Contains(x, y))
      {
        HandleAction(hs.second, hs.first);
        return;
      }
  }

  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override
  {
    if (mManageBar.dragging)
    {
      const float next = mManageBar.OnDrag(y, mManageScrollM);
      if (next >= 0.f)
        mManageScroll = next;
      SetDirty(false);
    }
    else if (mBuilderArtBar.dragging)
    {
      const float next = mBuilderArtBar.OnDrag(y, mBuilderArtScrollM);
      if (next >= 0.f)
        mBuilderArtScroll = next;
      SetDirty(false);
    }
    (void)x;
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    mManageBar.OnUp();
    mBuilderArtBar.OnUp();
  }

  void OnMouseWheel(float x, float y, const IMouseMod&, float d) override
  {
    // Popups consume their own wheel; otherwise scroll the active list (the
    // Builder's art gallery or file manifest, or the Manage list). Upper bound
    // is clamped in Draw.
    if (mPopupOpen || !PanelRect().Contains(x, y))
      return;
    if (mScreen == volum::custom::Screen::Builder)
    {
      if (mBuilderArtViewport.Contains(x, y))
      {
        const float maxS = volum::artpicker::MaxScroll(volum::custom::kNumCustomArts);
        mBuilderArtScroll = volum::scroll::ClampScroll(
          mBuilderArtScroll + volum::scroll::ListWheelDelta(d, volum::artpicker::RowStride() * 0.5f), maxS);
      }
      else
      {
        mBuilderFileScroll = std::max(0.f, mBuilderFileScroll - d * 38.f);
      }
    }
    else
      mManageScroll = std::max(0.f, mManageScroll - d * 38.f);
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const IMouseMod&) override
  {
    // Per-hotspot tooltips + hover highlight: find the hovered hotspot once and
    // surface both its hint and its action code (for the Draw hover glow).
    const char* tip = "";
    int hoverAction = -1;
    if (!mPopupOpen && PanelRect().Contains(x, y))
      for (size_t i = 0; i < mHotspots.size(); ++i)
        if (mHotspots[i].first.Contains(x, y))
        {
          hoverAction = mHotspots[i].second;
          if (i < mHotspotTips.size())
            tip = mHotspotTips[i].c_str();
          break;
        }
    if (mCurTip != tip || hoverAction != mHoverAction)
    {
      mCurTip = tip;
      mHoverAction = hoverAction;
      SetTooltip(tip);
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    if (!mCurTip.empty() || mHoverAction >= 0)
    {
      mCurTip.clear();
      mHoverAction = -1;
      SetTooltip("");
      SetDirty(false);
    }
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    // A double-click only counts if no confirmation modal has eaten a click since
    // this overlay's last mouse-down. Windows delivers down, up, dblclick, up - so
    // when a modal sits on top, takes the down and hides itself, the dblclick that
    // follows is hit-tested afresh and lands here, on whatever row happens to be
    // under the now-gone Delete button. At the default window size that is row five,
    // so double-clicking Delete both deleted the chosen item and recalled an
    // unrelated preset (or selected an unrelated IR, or loaded an unrelated pedal)
    // before closing Manage.
    //
    // The overlay's own events cannot tell the two apart: it sees its own down and
    // up before a modal opens either way, so clearing the claim on mouse-up rejects
    // every real row double-click along with the stray one. The modal's click
    // counter is the difference - it moves in exactly the case to reject.
    const bool ownsGesture = mOwnsGesture && mGestureConfirmEpoch == VoLumConfirmClickEpoch();
    mOwnsGesture = false;
    if (!ownsGesture)
      return;

    // Double-clicking a Manage row runs its primary action (recall preset /
    // select IR / load pedal) and closes. Icons behave like a single click.
    if (mPopupOpen || mScreen == volum::custom::Screen::Builder)
    {
      OnMouseDown(x, y, mod);
      return;
    }
    if (!PanelRect().Contains(x, y))
    {
      Hide(true);
      return;
    }
    for (const auto& hs : mHotspots)
      if (hs.first.Contains(x, y))
      {
        const int code = hs.second;
        if (code >= kRowBase && code < kRowBase + volum::custom::kActionStride)
        {
          const int idx = code - kRowBase;
          if (mPrimaryAction && idx >= 0 && idx < (int)mItems.size())
            mPrimaryAction(mManageKind, mAmpIdx, mPedalSlot, idx);
          Hide(true);
          return;
        }
        HandleAction(code, hs.first);
        return;
      }
  }

  void OnTextEntryCompletion(const char* str, int) override { ApplyTextResult(str ? str : ""); }

  void ApplyTextResult(const std::string& text)
  {
    using namespace volum::custom;
    if (IsIrValueTarget(mTextTarget))
    {
      ApplyIrValueEntry(text);
      return;
    }
    const std::string s = ClampName(text, (std::size_t)NameEntryCap(mTextTarget));
    switch (mTextTarget)
    {
      case TextTarget::NewItem: // presets only (IR/pedals add via file dialog)
        if (!s.empty() && mManageKind == ManageKind::Presets)
        {
          if (NameTaken(s, -1))
            SetNameError(s);
          else
          {
            mError.clear();
            // Only through the plugin: AddPreset() reaches the shared capture hook,
            // and calling it from here would use whichever instance last published
            // itself rather than this one. The layout always installs mSavePreset.
            const int i = mSavePreset ? mSavePreset(s) : -1;
            ReportLibraryWriteFailure();
            ReloadList();
            mSel = i;
            NotifyChanged();
          }
        }
        break;
      case TextTarget::RenameItem:
        if (mSel >= 0)
        {
          // Resolve the row again: mSel and mItems both date from before the field
          // opened. An entry with no id (only possible for a library written before
          // ids existed) keeps the old positional behaviour.
          const int target = volum::ResolveConfirmRowIndex(mRenameId, mSel, RowIndexById(mRenameId));
          if (target < 0)
          {
            mError = "\"" + mRenameName + "\" is no longer in your library.";
            ReloadList();
            mSel = -1;
          }
          else if (s.empty())
          {
            mError = "Enter a name.";
            SetDirty(false);
          }
          else if (NameTaken(s, target))
            SetNameError(s);
          else
          {
            mError.clear();
            ApplyRename(target, s);
            ReloadList();
            NotifyChanged();
          }
        }
        break;
      case TextTarget::ProfileName:
        if (!s.empty())
          mBuilderAmp.name = s;
        break;
      case TextTarget::CabName:
        if (mTextCabSlot >= 0 && mTextCabSlot < kNumCabSlots)
        {
          const std::string norm = NormalizeCabName(s);
          if (!norm.empty())
            mBuilderAmp.cabNames[(size_t)mTextCabSlot] = norm;
        }
        break;
      default: break;
    }
    mTextTarget = TextTarget::None;
    mTextCabSlot = -1;
    SetDirty(false);
  }

  void OnRescale() override { InvalidateArtTileLayers(); }

  void Hide(bool hide) override
  {
    IControl::Hide(hide);
    if (hide)
    {
      ResetTransient();
      InvalidateArtTileLayers();
    }
  }

private:
  enum Action
  {
    kClose = 0,
    kAdd, // Save current as new (presets) / Import (IR, pedals)
    kUpdate, // presets only
    kRename,
    kDelete,
    kAddFile,
    kBuilderSave,
    kEditName,
    kCabNameBase = 70, // [kCabNameBase, +kNumCabSlots) cab-slot rename chips
    kArtBase = 80, // [kArtBase, kArtBase + kNumCustomArts) art swatch picks
    // Row-indexed families, each "base + row index". Spaced by kActionStride
    // rather than by 100: a library has as many rows as the user made, and at 100
    // apart the families overlapped from the 101st row on, so an icon click ran a
    // different row's action. See VoLumOverlayActionCodes.h.
    kRowBase = volum::custom::ActionBase(volum::custom::ActionFamily::Row),
    kFileSpeakerBase = volum::custom::ActionBase(volum::custom::ActionFamily::FileSpeaker),
    kFileChannelBase = volum::custom::ActionBase(volum::custom::ActionFamily::FileChannel),
    kFileRemoveBase = volum::custom::ActionBase(volum::custom::ActionFamily::FileRemove),
    kRowOverwriteBase = volum::custom::ActionBase(volum::custom::ActionFamily::Overwrite),
    kRowRenameBase = volum::custom::ActionBase(volum::custom::ActionFamily::Rename),
    kRowDeleteBase = volum::custom::ActionBase(volum::custom::ActionFamily::Delete),
    kRowIrCfgBase = volum::custom::ActionBase(volum::custom::ActionFamily::IrCfg),
    kPopupBase = volum::custom::ActionBase(volum::custom::ActionFamily::Popup)
  };

  enum class TextTarget
  {
    None,
    NewItem,
    RenameItem,
    ProfileName,
    CabName,
    IrTrim,
    IrLowCut,
    IrHighCut
  };

  static bool IsIrValueTarget(TextTarget t)
  {
    return t == TextTarget::IrTrim || t == TextTarget::IrLowCut || t == TextTarget::IrHighCut;
  }

  enum class PopupKind
  {
    Speaker,
    Channel,
    IrSettings // per-IR trim + low/high cut editor (VoLum 1.2.1)
  };

  // Popup-local action codes for the IR-settings editor (offsets from kPopupBase).
  enum IrCfgPopupAction
  {
    kIrCfgTrimDown = 0,
    kIrCfgTrimUp,
    kIrCfgLowDown,
    kIrCfgLowUp,
    kIrCfgHighDown,
    kIrCfgHighUp,
    // Clicking a value field types the number directly instead of stepping to it.
    kIrCfgTrimEdit,
    kIrCfgLowEdit,
    kIrCfgHighEdit
  };

  // IR shaping popover geometry. The panel height is derived from these rather than
  // hardcoded, so rows always fill it exactly - the 1.2.1 build had 16 px of dead
  // space under the last row because the two numbers were maintained separately.
  static constexpr float kIrPopupW = 268.f;
  static constexpr float kIrPopupPad = 12.f;
  static constexpr float kIrPopupTitleH = 18.f;
  static constexpr float kIrPopupTitleGap = 10.f;
  static constexpr float kIrPopupRowH = 26.f;
  static constexpr float kIrPopupRowGap = 8.f;
  static constexpr int kIrPopupRows = 3;
  static constexpr float kIrPopupH = 2.f * kIrPopupPad + kIrPopupTitleH + kIrPopupTitleGap + kIrPopupRows * kIrPopupRowH
                                     + (kIrPopupRows - 1) * kIrPopupRowGap;
  static constexpr float kIrRowLabelW = 62.f;
  static constexpr float kIrRowBtnW = 24.f;
  static constexpr float kIrRowBtnGap = 5.f;

  static IRECT IrRowRect(const IRECT& inner, int row)
  {
    const float t = inner.T + kIrPopupTitleH + kIrPopupTitleGap + row * (kIrPopupRowH + kIrPopupRowGap);
    return IRECT(inner.L, t, inner.R, t + kIrPopupRowH);
  }

  IRECT PanelRect() const
  {
    // The Manage list is a compact dedicated panel; the builder keeps its larger
    // two-pane size.
    const bool builder = (mScreen == volum::custom::Screen::Builder);
    const float w = builder ? 780.f : 560.f;
    const float h = builder ? 524.f : 430.f;
    return IRECT(mRECT.MW() - w / 2.f, mRECT.MH() - h / 2.f, mRECT.MW() + w / 2.f, mRECT.MH() + h / 2.f);
  }

  const char* TitleForScreen() const
  {
    if (mScreen == volum::custom::Screen::Builder)
      return "Custom amp";
    switch (mManageKind)
    {
      case ManageKind::IR: return "Manage custom IRs";
      case ManageKind::Pedals: return "Manage custom pedals";
      default: return "Manage presets";
    }
  }

  void AddHotspot(const IRECT& r, int action, const char* tip = "")
  {
    mHotspots.emplace_back(r, action);
    mHotspotTips.emplace_back(tip ? tip : "");
  }

  void ResetTransient()
  {
    mPopupOpen = false;
    mTextTarget = TextTarget::None;
    mError.clear();
  }

  void ReloadList()
  {
    // The preset bank is resolved from a process-global key, so listing it needs the
    // same claim its rename and delete make. Without one this panel can show another
    // instance's presets, and then rename or delete the row the user clicked in it.
    ClaimPresetOpsIfNeeded();
    switch (mManageKind)
    {
      case ManageKind::IR: mItems = volum::custom::MockIRLibrary(); break;
      case ManageKind::Pedals: mItems = volum::custom::MockCustomPedals(); break;
      default: mItems = volum::custom::PresetsForOwner(PresetOwnerKey()); break;
    }
    if (mSel >= (int)mItems.size())
      mSel = mItems.empty() ? -1 : (int)mItems.size() - 1;
  }

  // Stable id of the item at a row, and the row an id is at now.
  //
  // A confirmation prompt names an item but used to remember only its row. The
  // library is process-global, so a second plugin editor can delete an earlier row
  // while the prompt is open; confirming then acted on whatever had shifted into
  // that position - deleting or overwriting an item the prompt never mentioned.
  std::string RowIdAt(int idx) const
  {
    switch (mManageKind)
    {
      case ManageKind::IR: return volum::custom::IRIdAt(idx);
      case ManageKind::Pedals: return volum::custom::PedalIdAt(idx);
      default: return volum::custom::PresetIdAtForOwner(PresetOwnerKey(), idx);
    }
  }

  int RowIndexById(const std::string& id) const
  {
    switch (mManageKind)
    {
      case ManageKind::IR: return volum::custom::IRIndexById(id);
      case ManageKind::Pedals: return volum::custom::PedalIndexById(id);
      default: return volum::custom::PresetIndexByIdForOwner(PresetOwnerKey(), id);
    }
  }

  // The library mutators are void: they change the in-memory registry and ask the
  // store to persist it, and until now a write that never reached the disk left
  // the list looking updated and the dialog closing as if all was well. The user
  // then lost the whole session's library work at exit with nothing said. Say it.
  void ReportLibraryWriteFailure()
  {
    if (!volum::custom::Store().TakeWriteFailure())
      return;
    mError = "Your library could not be saved - this change will be lost.";
  }

  // The owner key of the preset bank this overlay acts on, re-asked every time so
  // it cannot go stale while the panel is open (the user can switch amps behind
  // it). Empty when no plugin is wired up, i.e. in unit tests.
  std::string PresetOwnerKey() const { return mClaimPresetOps ? mClaimPresetOps() : std::string(); }

  void ClaimPresetOpsIfNeeded()
  {
    if (mManageKind == ManageKind::Presets && mClaimPresetOps)
      (void)mClaimPresetOps();
  }

  void ApplyRename(int idx, const std::string& name)
  {
    using namespace volum::custom;
    ClaimPresetOpsIfNeeded();
    switch (mManageKind)
    {
      case ManageKind::IR: RenameIR(idx, name); break;
      case ManageKind::Pedals: RenamePedal(idx, name); break;
      default: RenamePresetForOwner(PresetOwnerKey(), idx, name); break;
    }
    ReportLibraryWriteFailure();
  }

  volum::rig::LibraryKind RigKind() const
  {
    switch (mManageKind)
    {
      case ManageKind::IR: return volum::rig::LibraryKind::IR;
      case ManageKind::Pedals: return volum::rig::LibraryKind::Pedal;
      default: return volum::rig::LibraryKind::Preset;
    }
  }

  void ApplyDelete(int idx)
  {
    using namespace volum::custom;
    ClaimPresetOpsIfNeeded();
    switch (mManageKind)
    {
      case ManageKind::IR: DeleteIR(idx); break;
      case ManageKind::Pedals: DeletePedal(idx); break;
      default: DeletePresetForOwner(PresetOwnerKey(), idx); break;
    }
    ReportLibraryWriteFailure();
    // The entry is out of the catalog; now move this instance's rig off it. The
    // library row and the sounding rig are two different things, and only fixing
    // the first left the audio thread on a payload that no longer exists.
    if (mApplyRigRepair)
      mApplyRigRepair();
  }

  void NotifyChanged()
  {
    if (mChanged)
      mChanged();
  }

  static std::string BaseName(const char* full)
  {
    std::string s = full ? full : "";
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos)
      s = s.substr(slash + 1);
    const size_t dot = s.find_last_of('.');
    if (dot != std::string::npos && dot > 0)
      s = s.substr(0, dot);
    return s;
  }

  // Leaf filename WITH extension (e.g. "Mesa_4x12_sm57.wav").
  static std::string LeafName(const char* full)
  {
    std::string s = full ? full : "";
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos)
      s = s.substr(slash + 1);
    return s;
  }

  // IR/pedal "add" = OS file picker (.wav / .nam). The chosen filename seeds the
  // mock entry name; real loading lands with the backend.
  void StartImport()
  {
    auto* ui = GetUI();
    if (!ui)
      return;
    const char* ext = (mManageKind == ManageKind::IR) ? "wav" : "nam";
    WDL_String path;
    std::vector<WDL_String> files;
    const auto harnessPaths = volum::SplitHarnessPaths(volum::HarnessEnv("VOLUM_IMPORT_OPEN_PATHS"));
    if (!harnessPaths.empty())
    {
      for (const auto& p : harnessPaths)
        files.emplace_back(p.c_str());
    }
    else
    {
#if defined(OS_LINUX)
      if (!mLinuxPendingManage.empty())
      {
        for (const auto& pending : mLinuxPendingManage)
          files.emplace_back(pending.c_str());
        mLinuxPendingManage.clear();
      }
      else
      {
        ui->ReleaseMouseCapture();
        static_cast<iplug::igraphics::IGraphicsLinux*>(ui)->PromptForOpenFiles(
          ext, [this](const std::vector<std::string>& paths) {
            if (paths.empty())
              return;
            mLinuxPendingManage = paths;
            StartImport();
          });
        return;
      }
#else
      // The macOS panel swallows the mouse-up, which would leave this press captured.
      ui->ReleaseMouseCapture();
      ui->PromptForFiles(path, files, ext); // multi-select; each entry is a full path
#endif
    }
    if (files.empty())
      return;

    // Each file's display name defaults to its filename (minus extension), cut in
    // the middle when long; the exact filename is stored alongside. A name already
    // in the list (case-insensitive) gets a number - within the same batch too,
    // since the library grows as we add. Only a byte-identical file is skipped.
    std::vector<std::pair<std::string, std::string>> renamed; // wanted, given
    std::vector<std::pair<std::string, std::string>> duplicates; // file, library name
    std::vector<std::string> tooLarge;
    std::vector<std::string> failed;
    std::vector<std::pair<std::string, std::string>> invalidIrs; // name, reason
    bool pedalSlotsFull = false;
    int added = 0;
    for (const auto& fn : files)
    {
      if (!fn.GetLength())
        continue;
      const std::string wanted = volum::custom::MiddleEllipsize(BaseName(fn.Get()), volum::custom::kMaxCustomNameLen);
      if (wanted.empty())
        continue;
      const std::string identical = IdenticalLibraryItemName(fn.Get());
      if (!identical.empty())
      {
        duplicates.emplace_back(wanted, identical);
        continue;
      }
      const std::string base =
        volum::custom::UniqueImportName(BaseName(fn.Get()), volum::custom::kMaxCustomNameLen,
                                        [this](const std::string& n) { return NameTaken(n, -1); });
      if (base.empty())
      {
        failed.push_back(wanted);
        continue;
      }
      // Parse IRs before copying them into the owned library. The same WAV loader
      // used by the convolver catches renamed junk, empty/truncated files and
      // unsupported WAV encodings at the import boundary.
      if (mManageKind == ManageKind::IR)
      {
        std::string why;
        if (!volum::IrFileValidForImport(fn.Get(), why))
        {
          if (why.find("too large") != std::string::npos)
            tooLarge.push_back(base);
          else
            invalidIrs.emplace_back(base, why);
          continue;
        }
      }
      const std::string leaf = LeafName(fn.Get());
      // Copy the picked file into the VoLum-owned content library and store the
      // resolvable registry-relative path. When no base dir is set (unit tests),
      // ImportFileCopy returns "" and we fall back to the bare filename.
      auto& store = volum::content::GlobalContentStore();
      const char* const subDir = (mManageKind == ManageKind::IR) ? "ir" : "pedals";
      const char* const idPrefix = (mManageKind == ManageKind::IR) ? "ir" : "pedal";
      const std::string idp = volum::content::MintId(store.reg(), idPrefix);
      std::string rel = store.ImportFileCopy(volum::content::PathFromUtf8(fn.Get()), subDir, idp);
      if (rel.empty())
      {
        // With a base dir configured, an empty result means the copy itself failed
        // - unreadable source, full or read-only disk. Recording the bare filename
        // instead used to make that look like a successful import and left an entry
        // in the library that could never load.
        if (store.HasBaseDir())
        {
          failed.push_back(base);
          continue;
        }
        rel = leaf; // unconfigured store (unit tests): nothing was copied anywhere
      }

      if (mManageKind == ManageKind::IR)
      {
        if (volum::custom::AddIR(base, rel) < 0)
        {
          store.RemoveStoredFile(rel);
          failed.push_back(base);
          continue;
        }
      }
      else
      {
        // Ask before adding, because -1 has two causes and the user needs to know
        // which: a full capture pool is fixed by deleting a pedal, a library that
        // will not write is not.
        const bool slotsFull = volum::custom::PedalSlotsFull();
        if (volum::custom::AddPedal(base, rel) < 0)
        {
          store.RemoveStoredFile(rel);
          if (slotsFull)
            pedalSlotsFull = true;
          else
            failed.push_back(base);
          continue;
        }
      }
      if (base != wanted)
        renamed.emplace_back(wanted, base);
      ++added;
    }

    ReloadList();
    if (added > 0)
    {
      mSel = (int)mItems.size() - 1;
      NotifyChanged();
    }
    if (!failed.empty())
      mError = failed.size() == 1 ? ("\"" + failed.front() + "\" could not be added to your library.")
                                  : (std::to_string(failed.size()) + " files could not be added to your library.");
    else if (pedalSlotsFull)
      mError = "Custom pedal slots are full - delete a pedal first.";
    else if (!tooLarge.empty() || !invalidIrs.empty())
      mError = volum::IrImportRejectionSummary(tooLarge, invalidIrs);
    else
      mError = volum::custom::ImportOutcomeSummary(renamed, duplicates);
    SetDirty(false);
  }

  volum::custom::CustomAmp NewBuilderAmp(const char* name)
  {
    volum::custom::CustomAmp a;
    a.name = (name && *name) ? name : "New custom amp";
    a.files = {}; // start empty; Add .nam seeds DIRECT/Ch1
    return a;
  }

  // Max characters for a custom name, by what is being named. Caps keep long
  // names from overflowing the hero/sub-row/list labels (cab names are already
  // capped to 3 by NormalizeCabName).
  int NameEntryCap(TextTarget target) const
  {
    switch (target)
    {
      case TextTarget::IrTrim:
      case TextTarget::IrLowCut:
      case TextTarget::IrHighCut: return 12; // "-12.5 dB", "16.0 kHz", "Off"
      case TextTarget::CabName: return 3;
      case TextTarget::ProfileName: return (int)volum::custom::kMaxCustomNameLen; // amp name
      case TextTarget::NewItem: return (int)volum::custom::kMaxPresetNameLen; // new preset
      case TextTarget::RenameItem:
        return (int)(mManageKind == ManageKind::Presets ? volum::custom::kMaxPresetNameLen
                                                        : volum::custom::kMaxCustomNameLen);
      default: return (int)volum::custom::kMaxCustomNameLen;
    }
  }

  // Typed entry inside the IR popover. The field is grown a little past the value
  // rect so a caret plus "-12.5 dB" is comfortably readable, and the popover stays
  // open underneath so the result is visible the moment the entry commits.
  void StartIrValueEntry(TextTarget target, const IRECT& valueRect, const std::string& current)
  {
    IRECT box = valueRect.GetPadded(2.f);
    if (box.W() < 90.f)
      box = IRECT(box.R - 90.f, box.T, box.R, box.B);
    // Centred, unlike the left-aligned name fields: these rows read as values and
    // the entry sits exactly where the value was, so left-aligning it makes the
    // text jump sideways the moment the field opens.
    IText centred = mEntryText;
    centred.mAlign = EAlign::Center;
    StartTextEntry(target, box, current, &centred);
  }

  void StartTextEntry(TextTarget target, const IRECT& bounds, const std::string& current, const IText* style = nullptr)
  {
    auto* ui = GetUI();
    if (!ui)
      return;
    mTextTarget = target;
    if (!IsIrValueTarget(target) && mNamePrompt)
    {
      const NamePrompt p = NamePromptFor(target);
      mNamePrompt(
        p.title, p.message, current, (std::size_t)NameEntryCap(target), p.confirm,
        [this, target](const std::string& name) {
          mTextTarget = target;
          ApplyTextResult(name);
        },
        [this]() {
          mTextTarget = TextTarget::None;
          mTextCabSlot = -1;
          SetDirty(false);
        });
      return;
    }
    SetTextEntryLength(NameEntryCap(target));
    ui->CreateTextEntry(*this, style ? *style : mEntryText, bounds, current.c_str());
  }

  struct NamePrompt
  {
    std::string title, message, confirm;
  };

  NamePrompt NamePromptFor(TextTarget target) const
  {
    const char* item = mManageKind == ManageKind::Presets ? "preset" : mManageKind == ManageKind::IR ? "IR" : "pedal";
    switch (target)
    {
      case TextTarget::NewItem: return {"New preset", "Name the new User preset.", "Save"};
      case TextTarget::RenameItem:
        return {std::string("Rename ") + item, "New name for \"" + mRenameName + "\".", "Rename"};
      case TextTarget::ProfileName: return {"Amp name", "Name this custom amp.", "OK"};
      case TextTarget::CabName: return {"Cab label", "Up to 3 characters, shown on the cab button.", "OK"};
      default: return {"Name", "", "OK"};
    }
  }

  /* ---------------- action handling ---------------- */

  void HandleAction(int action, const IRECT& rect)
  {
    using namespace volum::custom;
    if (action == kClose)
    {
      Hide(true);
      return;
    }
    if (mScreen == Screen::Presets)
    {
      HandleManageAction(action, rect);
      return;
    }
    HandleBuilderAction(action, rect);
  }

  void HandleManageAction(int action, const IRECT& rect)
  {
    // Inline per-row icons select that row, then run overwrite / rename / delete.
    if (action >= kRowOverwriteBase && action < kRowOverwriteBase + volum::custom::kActionStride)
    {
      mSel = action - kRowOverwriteBase;
      HandleManageAction(kUpdate, rect);
      return;
    }
    if (action >= kRowRenameBase && action < kRowRenameBase + volum::custom::kActionStride)
    {
      mSel = action - kRowRenameBase;
      HandleManageAction(kRename, rect);
      return;
    }
    if (action >= kRowDeleteBase && action < kRowDeleteBase + volum::custom::kActionStride)
    {
      mSel = action - kRowDeleteBase;
      HandleManageAction(kDelete, rect);
      return;
    }
    if (action >= kRowIrCfgBase && action < kRowIrCfgBase + volum::custom::kActionStride)
    {
      OpenIrSettingsPopup(action - kRowIrCfgBase, rect);
      return;
    }
    if (action >= kRowBase && action < kRowBase + volum::custom::kActionStride)
    {
      mSel = action - kRowBase;
      SetDirty(false);
      return;
    }
    switch (action)
    {
      case kAdd:
        if (mManageKind == ManageKind::Presets)
        {
          char def[24];
          std::snprintf(def, sizeof(def), "My preset %d", (int)mItems.size() + 1);
          StartTextEntry(TextTarget::NewItem, NameEntryRect(rect), def);
        }
        else
        {
          StartImport();
        }
        break;
      case kUpdate:
        // presets: overwrite snapshot with live state (no-op in shell), gated by
        // an "are you sure" confirm so a stray click can't clobber a saved preset.
        if (mSel >= 0 && mSel < (int)mItems.size())
        {
          const int idx = mSel;
          const std::string nm = mItems[(size_t)idx];
          // Remembered by id, not by row: see RowIdAt. A registry entry with no id
          // at all (only possible for a library written before ids existed) keeps
          // the old positional behaviour rather than becoming unusable.
          const std::string id = RowIdAt(idx);
          auto doOverwrite = [this, id, idx, nm]() {
            const int now = volum::ResolveConfirmRowIndex(id, idx, RowIndexById(id));
            if (now < 0)
            {
              mError = "\"" + nm + "\" is no longer in your library.";
              ReloadList();
              mSel = -1;
              SetDirty(false);
              return;
            }
            if (mOverwritePreset)
              mOverwritePreset(now);
            ReportLibraryWriteFailure();
            NotifyChanged();
            SetDirty(false);
          };
          if (mConfirm)
            mConfirm("Overwrite preset \"" + nm + "\" with the current settings?", doOverwrite, "Overwrite");
          else
            doOverwrite();
        }
        break;
      case kRename:
        if (mSel >= 0 && mSel < (int)mItems.size())
        {
          // Remembered by id, like delete and overwrite: a text field can stay open
          // for as long as the user is typing, and a deletion in another editor
          // during that time shifts every row below it.
          mRenameId = RowIdAt(mSel);
          mRenameName = mItems[(size_t)mSel];
          StartTextEntry(TextTarget::RenameItem, NameEntryRect(rect), mItems[(size_t)mSel]);
        }
        break;
      case kDelete:
        if (mSel >= 0 && mSel < (int)mItems.size())
        {
          const int idx = mSel;
          const std::string nm = mItems[(size_t)idx];
          // Remembered by id, not by row: see RowIdAt. Deleting the wrong item here
          // is unrecoverable, which is exactly what the prompt promises it is not.
          // An entry with no id keeps the old positional behaviour.
          const std::string id = RowIdAt(idx);
          auto doDelete = [this, id, idx, nm]() {
            const int now = volum::ResolveConfirmRowIndex(id, idx, RowIndexById(id));
            if (now < 0)
            {
              mError = "\"" + nm + "\" is no longer in your library.";
              ReloadList();
              mSel = -1;
              SetDirty(false);
              return;
            }
            ApplyDelete(now);
            ReloadList();
            mSel = -1;
            NotifyChanged();
            SetDirty(false);
          };
          // Asked before the delete so the copy can name the in-use case and the
          // destination ("PRE 1 will be empty", "MAIN will fall back to ...").
          const std::string body = mPlanRigRepair
                                     ? mPlanRigRepair(RigKind(), id, nm)
                                     : "Delete " + std::string(ItemNoun()) + " \"" + nm + "\"? This cannot be undone.";
          if (mConfirm)
            mConfirm(body, doDelete, "Delete");
          else
            doDelete();
        }
        break;
      default: break;
    }
  }

  void HandleBuilderAction(int action, const IRECT& rect)
  {
    using namespace volum::custom;
    if (action != kBuilderSave)
      mError.clear();
    if (action == kEditName)
    {
      StartTextEntry(TextTarget::ProfileName, rect.GetPadded(-2.f), mBuilderAmp.name);
      return;
    }
    if (action == kAddFile)
    {
      auto* ui = GetUI();
      if (!ui)
        return;
      WDL_String path;
      std::vector<WDL_String> files;
#if defined(OS_LINUX)
      if (!mLinuxPendingBuilder.empty())
      {
        for (const auto& pending : mLinuxPendingBuilder)
          files.emplace_back(pending.c_str());
        mLinuxPendingBuilder.clear();
      }
      else
      {
        ui->ReleaseMouseCapture();
        static_cast<iplug::igraphics::IGraphicsLinux*>(ui)->PromptForOpenFiles(
          "nam", [this, rect](const std::vector<std::string>& paths) {
            if (paths.empty())
              return;
            mLinuxPendingBuilder = paths;
            HandleBuilderAction(kAddFile, rect);
          });
        return;
      }
#else
      // The macOS panel swallows the mouse-up, which would leave this press captured.
      ui->ReleaseMouseCapture();
      ui->PromptForFiles(path, files, "nam"); // multi-select .nam captures
#endif
      int added = 0;
      for (const auto& fn : files)
      {
        if (!fn.GetLength())
          continue;
        std::string base = fn.Get();
        const size_t slash = base.find_last_of("/\\");
        if (slash != std::string::npos)
          base = base.substr(slash + 1);
        // Re-importing a file already in this amp's manifest is a no-op (matched
        // by filename, case-insensitive) so the same capture never stacks up as
        // duplicate rows - whether re-picked alone or within a multi-select batch.
        if (volum::custom::ManifestHasFile(mBuilderAmp, base))
          continue;
        // Factory naming convention (PREFIX-CODE-CHANNEL.nam) auto-fills the cab
        // slot, channel, and cab name; other names are added unassigned for
        // manual mapping.
        const auto parsed = volum::custom::ParseNamFileName(base);
        const int slot = parsed.matched ? parsed.slot : volum::custom::kUnassignedSlot;
        // ParseNamFileName already drops a last-token number outside 1..kMaxChannels
        // (G65-2204 is a model code). Re-check so a draft row is never "assigned"
        // to a channel the loader will ignore.
        const int channel = volum::custom::ChannelAssigned(parsed.channel) ? parsed.channel : 0;
        // Keep the absolute source path so Save can copy the capture into the
        // VoLum-owned content library (F6 import). storedPath is filled on save.
        volum::custom::CustomNamFile nf;
        nf.file = base;
        nf.slot = slot;
        nf.channel = channel;
        nf.sourcePath = fn.Get();
        mBuilderAmp.files.push_back(nf);
        if (parsed.matched && slot >= 0 && slot < volum::custom::kNumCabSlots && !parsed.cabName.empty())
          mBuilderAmp.cabNames[(size_t)slot] = volum::custom::NormalizeCabName(parsed.cabName);
        ++added;
      }
      if (added > 0)
        mBuilderFileScroll = 1e9f; // jump to the newly appended rows (clamped in Draw)
      SetDirty(false);
      return;
    }
    if (action >= kArtBase && action < kArtBase + kNumCustomArts)
    {
      mBuilderAmp.art = action - kArtBase;
      SetDirty(false);
      return;
    }
    if (action == kBuilderSave)
    {
      if (SaveDisabledReason(mBuilderAmp).empty())
      {
        if (mBuilderSaved)
        {
          mError = mBuilderSaved(mBuilderAmp, mBuilderEditIdx);
          if (!mError.empty())
          {
            SetDirty(false);
            return;
          }
        }
        Hide(true);
      }
      return;
    }
    if (action >= kCabNameBase && action < kCabNameBase + kNumCabSlots)
    {
      mTextCabSlot = action - kCabNameBase;
      StartTextEntry(TextTarget::CabName, rect.GetPadded(-1.f), mBuilderAmp.cabNames[(size_t)mTextCabSlot]);
      return;
    }
    // Per-file action ranges are 100 apart, so each span must stay < 100 to
    // avoid one branch swallowing another's codes.
    if (action >= kFileRemoveBase && action < kFileRemoveBase + volum::custom::kActionStride)
    {
      const int i = action - kFileRemoveBase;
      if (i >= 0 && i < (int)mBuilderAmp.files.size())
        mBuilderAmp.files.erase(mBuilderAmp.files.begin() + i);
      SetDirty(false);
      return;
    }
    if (action >= kFileChannelBase && action < kFileChannelBase + volum::custom::kActionStride)
    {
      OpenChannelPopup(action - kFileChannelBase, rect);
      return;
    }
    if (action >= kFileSpeakerBase && action < kFileSpeakerBase + volum::custom::kActionStride)
    {
      OpenSpeakerPopup(action - kFileSpeakerBase, rect);
      return;
    }
  }

  /* ---------------- in-overlay popup (speaker / channel) ---------------- */

  void OpenSpeakerPopup(int fileIdx, const IRECT& anchor)
  {
    if (fileIdx < 0 || fileIdx >= (int)mBuilderAmp.files.size())
      return;
    mPopupKind = PopupKind::Speaker;
    mPopupFileIdx = fileIdx;
    mPopupItems.clear();
    // DIRECT (amp-only) + this amp's three renameable cab slots.
    mPopupItems.push_back("DIRECT");
    for (int s = 0; s < volum::custom::kNumCabSlots; s++)
      mPopupItems.push_back(mBuilderAmp.cabNames[(size_t)s]);
    LayoutPopup(anchor);
  }

  void OpenChannelPopup(int fileIdx, const IRECT& anchor)
  {
    if (fileIdx < 0 || fileIdx >= (int)mBuilderAmp.files.size())
      return;
    mPopupKind = PopupKind::Channel;
    mPopupFileIdx = fileIdx;
    mPopupItems.clear();
    for (int c = 1; c <= volum::custom::kMaxChannels; c++)
      mPopupItems.push_back("Ch " + std::to_string(c));
    LayoutPopup(anchor);
  }

  // IR shaping editor: a compact fixed-size popover (trim + low/high cut), anchored
  // to the row's gear icon. Distinct from the list popups (Speaker/Channel).
  void OpenIrSettingsPopup(int irIdx, const IRECT& anchor)
  {
    if (mManageKind != ManageKind::IR || irIdx < 0 || irIdx >= (int)mItems.size())
      return;
    mPopupKind = PopupKind::IrSettings;
    mPopupIrIdx = irIdx;
    const float w = kIrPopupW, h = kIrPopupH;
    const IRECT panel = PanelRect();
    float left = anchor.R - w; // hang left from the gear so it stays on-panel
    if (left < panel.L + 6.f)
      left = panel.L + 6.f;
    float top = anchor.B + 2.f;
    if (top + h > panel.B - 6.f)
      top = std::max(panel.T + 6.f, anchor.T - 2.f - h);
    mPopupRect = IRECT(left, top, left + w, top + h);
    mPopupOpen = true;
    SetDirty(false);
  }

  void LayoutPopup(const IRECT& anchor)
  {
    const float rowH = 20.f;
    const float w = std::max(anchor.W(), 150.f);
    float top = anchor.B + 2.f;
    const float h = 6.f + (float)mPopupItems.size() * rowH;
    const IRECT panel = PanelRect();
    if (top + h > panel.B - 6.f)
      top = std::max(panel.T + 6.f, anchor.T - 2.f - h); // flip up if no room below
    float left = anchor.L;
    if (left + w > panel.R - 6.f)
      left = panel.R - 6.f - w;
    mPopupRect = IRECT(left, top, left + w, top + h);
    mPopupOpen = true;
    SetDirty(false);
  }

  void HandlePopup(int code, const IRECT& rect)
  {
    using namespace volum::custom;
    if (mPopupKind == PopupKind::IrSettings)
    {
      HandleIrSettingsPopup(code - kPopupBase, rect);
      return;
    }
    const int j = code - kPopupBase;
    if (j < 0 || j >= (int)mPopupItems.size())
    {
      mPopupOpen = false;
      return;
    }
    if (mPopupFileIdx < 0 || mPopupFileIdx >= (int)mBuilderAmp.files.size())
    {
      mPopupOpen = false;
      return;
    }
    auto& f = mBuilderAmp.files[(size_t)mPopupFileIdx];
    if (mPopupKind == PopupKind::Speaker)
    {
      // Popup row 0 == DIRECT; rows 1..N map to cab slots 0..N-1.
      f.slot = (j == 0) ? kDirectSlot : (j - 1);
      if (f.channel < 1)
        f.channel = 1;
    }
    else // Channel
    {
      f.channel = j + 1;
      if (!SlotAssigned(f.slot))
        f.slot = kDirectSlot; // a channel implies at least a DIRECT capture
    }
    mPopupOpen = false;
    SetDirty(false);
  }

  // One +/- click on the IR editor: step the value, persist, and re-push live so the
  // audible level/tone change is immediate. The popover stays open for further tweaks.
  void HandleIrSettingsPopup(int act, const IRECT& rect)
  {
    using namespace volum::custom;
    if (mPopupIrIdx < 0 || mPopupIrIdx >= (int)mItems.size())
    {
      mPopupOpen = false;
      SetDirty(false);
      return;
    }
    IRShaping s = IRShapingAt(mPopupIrIdx);
    switch (act)
    {
      // Prefilled with the formatted value on purpose: it doubles as a hint that
      // "1.5 kHz", "-3 dB" and "Off" are all accepted spellings.
      case kIrCfgTrimEdit: StartIrValueEntry(TextTarget::IrTrim, rect, FmtIrTrim(s.trimDb)); return;
      case kIrCfgLowEdit: StartIrValueEntry(TextTarget::IrLowCut, rect, FmtIrCut(s.lowCutHz)); return;
      case kIrCfgHighEdit: StartIrValueEntry(TextTarget::IrHighCut, rect, FmtIrCut(s.highCutHz)); return;
      case kIrCfgTrimDown: s.trimDb = volum::content::StepIrTrimDb(s.trimDb, -1); break;
      case kIrCfgTrimUp: s.trimDb = volum::content::StepIrTrimDb(s.trimDb, +1); break;
      case kIrCfgLowDown: s.lowCutHz = volum::content::StepIrLowCutHz(s.lowCutHz, -1); break;
      case kIrCfgLowUp: s.lowCutHz = volum::content::StepIrLowCutHz(s.lowCutHz, +1); break;
      case kIrCfgHighDown: s.highCutHz = volum::content::StepIrHighCutHz(s.highCutHz, -1); break;
      case kIrCfgHighUp: s.highCutHz = volum::content::StepIrHighCutHz(s.highCutHz, +1); break;
      default: return; // click on the panel chrome: keep it open
    }
    SetIRShaping(mPopupIrIdx, s.trimDb, s.lowCutHz, s.highCutHz);
    ReportLibraryWriteFailure();
    NotifyChanged(); // plugin migrates/re-pushes shaping to the live IR lanes
    SetDirty(false);
  }

  // Commit a typed IR value. Typed numbers are continuous within the control's
  // range rather than snapped to the stepper ladder - someone who types 137 Hz
  // means 137 Hz. Unparseable text leaves the value alone instead of resetting it.
  void ApplyIrValueEntry(const std::string& text)
  {
    using namespace volum::custom;
    const TextTarget target = mTextTarget;
    mTextTarget = TextTarget::None;
    if (mPopupIrIdx < 0 || mPopupIrIdx >= (int)mItems.size())
    {
      SetDirty(false);
      return;
    }
    IRShaping s = IRShapingAt(mPopupIrIdx);
    switch (target)
    {
      case TextTarget::IrTrim: s.trimDb = volum::content::ApplyTypedIrTrimDb(text, s.trimDb); break;
      case TextTarget::IrLowCut: s.lowCutHz = volum::content::ApplyTypedIrLowCutHz(text, s.lowCutHz); break;
      case TextTarget::IrHighCut: s.highCutHz = volum::content::ApplyTypedIrHighCutHz(text, s.highCutHz); break;
      default: SetDirty(false); return;
    }
    SetIRShaping(mPopupIrIdx, s.trimDb, s.lowCutHz, s.highCutHz);
    ReportLibraryWriteFailure();
    NotifyChanged();
    SetDirty(false);
  }

  void DrawPopup(IGraphics& g)
  {
    if (mPopupKind == PopupKind::IrSettings)
    {
      DrawIrSettingsPopup(g);
      return;
    }
    g.FillRoundRect(VoLumColors::HERO_BG, mPopupRect, 4.f);
    g.DrawRoundRect(VoLumColors::TEAL_DIM, mPopupRect, 4.f, nullptr, 1.5f);
    const float rowH = 20.f;
    float rowT = mPopupRect.T + 3.f;
    for (int j = 0; j < (int)mPopupItems.size(); j++)
    {
      const IRECT row(mPopupRect.L + 4.f, rowT, mPopupRect.R - 4.f, rowT + rowH);
      rowT += rowH;
      g.DrawText(IText(11.f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Near, EVAlign::Middle),
                 mPopupItems[(size_t)j].c_str(), row.GetPadded(-8.f, 0.f, -4.f, 0.f));
      mPopupHotspots.emplace_back(row, kPopupBase + j);
    }
  }

  static std::string FmtIrTrim(double db)
  {
    char b[24];
    std::snprintf(b, sizeof(b), "%+.1f dB", db);
    return b;
  }
  static std::string FmtIrCut(double hz)
  {
    if (!(hz > 0.0))
      return "Off";
    char b[24];
    if (hz >= 1000.0)
      std::snprintf(b, sizeof(b), "%.1f kHz", hz / 1000.0);
    else
      std::snprintf(b, sizeof(b), "%.0f Hz", hz);
    return b;
  }

  // One label / value / [-] [+] line inside the IR editor. `downAct`/`upAct` are
  // popup action offsets registered as hotspots for the steppers, `editAct` makes the
  // value field itself clickable for typed entry. A stepper at its rail is drawn dim
  // and registers no hotspot, so it neither reacts nor dismisses the popover.
  void DrawIrStepperRow(IGraphics& g, const IRECT& row, const char* label, const std::string& value, int downAct,
                        int upAct, int editAct, volum::content::IrStepAvail avail)
  {
    g.DrawText(IText(12.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle), label,
               IRECT(row.L, row.T, row.L + kIrRowLabelW, row.B));

    const IRECT plus(row.R - kIrRowBtnW, row.T, row.R, row.B);
    const IRECT minus(plus.L - kIrRowBtnGap - kIrRowBtnW, row.T, plus.L - kIrRowBtnGap, row.B);
    const IRECT valueR(row.L + kIrRowLabelW, row.T, minus.L - 8.f, row.B);

    // The value reads as an editable field so the typed-entry affordance is visible
    // without a hover, matching how the rest of the overlay marks click targets.
    g.FillRoundRect(VoLumColors::BTN_OFF_BG, valueR, 3.f);
    g.DrawRoundRect(VoLumColors::TEAL_DIM, valueR, 3.f, nullptr, 1.f);
    g.DrawText(IText(12.f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), value.c_str(), valueR);
    mPopupHotspots.emplace_back(valueR, kPopupBase + editAct);

    const std::pair<IRECT, bool> btns[] = {{minus, false}, {plus, true}};
    const bool enabled[] = {avail.canDown, avail.canUp};
    for (int i = 0; i < 2; ++i)
    {
      const IRECT& r = btns[i].first;
      const bool on = enabled[i];
      g.FillRoundRect(on ? VoLumColors::BTN_OFF_BG : IColor(8, 200, 162, 78), r, 3.f);
      g.DrawRoundRect(on ? VoLumColors::TEAL_DIM : IColor(60, 120, 140, 120), r, 3.f, nullptr, 1.f);
      const IColor glyph = on ? VoLumColors::CREAM : IColor(70, 220, 214, 190);
      const float cx = r.MW(), cy = r.MH();
      g.DrawLine(glyph, cx - 4.f, cy, cx + 4.f, cy, nullptr, 1.4f);
      if (btns[i].second)
        g.DrawLine(glyph, cx, cy - 4.f, cx, cy + 4.f, nullptr, 1.4f);
      if (on)
        mPopupHotspots.emplace_back(r, kPopupBase + (btns[i].second ? upAct : downAct));
    }
  }

  void DrawIrSettingsPopup(IGraphics& g)
  {
    using namespace volum::custom;
    g.FillRoundRect(VoLumColors::HERO_BG, mPopupRect, 4.f);
    g.DrawRoundRect(VoLumColors::TEAL_DIM, mPopupRect, 4.f, nullptr, 1.5f);
    const IRShaping s = IRShapingAt(mPopupIrIdx);
    const IRECT inner = mPopupRect.GetPadded(-kIrPopupPad);
    const IRECT title(inner.L, inner.T, inner.R, inner.T + kIrPopupTitleH);
    g.DrawText(IText(12.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "IR SHAPING", title);
    g.DrawText(IText(9.f, VoLumColors::CREAM_DIM, "Josefin-Regular", EAlign::Far, EVAlign::Middle),
               "click a value to type", title);

    DrawIrStepperRow(g, IrRowRect(inner, 0), "Level", FmtIrTrim(s.trimDb), kIrCfgTrimDown, kIrCfgTrimUp, kIrCfgTrimEdit,
                     volum::content::IrTrimStepAvail(s.trimDb));
    DrawIrStepperRow(g, IrRowRect(inner, 1), "Low cut", FmtIrCut(s.lowCutHz), kIrCfgLowDown, kIrCfgLowUp, kIrCfgLowEdit,
                     volum::content::IrLowCutStepAvail(s.lowCutHz));
    DrawIrStepperRow(g, IrRowRect(inner, 2), "High cut", FmtIrCut(s.highCutHz), kIrCfgHighDown, kIrCfgHighUp,
                     kIrCfgHighEdit, volum::content::IrHighCutStepAvail(s.highCutHz));
  }

  /* ---------------- shared draw helpers ---------------- */

  IRECT NameEntryRect(const IRECT& anchor) const
  {
    // a readable entry box near the triggering button, clamped inside the panel
    const IRECT panel = PanelRect();
    const float w = 280.f, h = 30.f;
    const float l = std::min(anchor.L, panel.R - 16.f - w);
    const float t = std::min(anchor.B + 4.f, panel.B - 16.f - h);
    return IRECT(l, t, l + w, t + h);
  }

  void DrawClose(IGraphics& g, const IRECT& r)
  {
    const IColor c = VoLumColors::GOLD_DIM;
    g.DrawLine(c, r.L + 7.f, r.T + 7.f, r.R - 7.f, r.B - 7.f, nullptr, 1.8f);
    g.DrawLine(c, r.R - 7.f, r.T + 7.f, r.L + 7.f, r.B - 7.f, nullptr, 1.8f);
  }

  void DrawButton(IGraphics& g, const IRECT& r, const char* label, int action, bool primary = false, bool on = false,
                  bool disabled = false, const char* tip = "")
  {
    const IColor bg =
      disabled ? IColor(8, 200, 162, 78)
               : (primary ? IColor(70, 232, 168, 92) : (on ? VoLumColors::ITEM_SEL_BG : VoLumColors::BTN_OFF_BG));
    const IColor border = disabled
                            ? VoLumColors::FRAME
                            : (primary ? VoLumColors::AMBER : (on ? VoLumColors::ITEM_SEL_BORDER : VoLumColors::FRAME));
    g.FillRect(bg, r);
    g.DrawRect(border, r);
    const IColor txt =
      disabled ? VoLumColors::CREAM_DIM : ((on || primary) ? VoLumColors::TEXT_BRIGHT : VoLumColors::CREAM);
    g.DrawText(IText(11.f, txt, "Josefin-Bold", EAlign::Center, EVAlign::Middle), label, r);
    if (action >= 0 && !disabled)
      AddHotspot(r, action, tip);
  }

  // Footer hint clipped to the panel so long copy can never bleed past the frame.
  void DrawFooter(IGraphics& g, const IRECT& r, const char* line1, const char* line2)
  {
    g.PathClipRegion(r);
    const IText t(9.5f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Middle);
    g.DrawText(t, line1, r.GetFromTop(r.H() * 0.5f));
    g.DrawText(t, line2, r.GetReducedFromTop(r.H() * 0.5f));
    g.PathClipRegion(); // reset to full
  }

  /* ---------------- Manage screen (presets / IR / pedals) ---------------- */

  const char* ItemNoun() const
  {
    switch (mManageKind)
    {
      case ManageKind::IR: return "Custom IR";
      case ManageKind::Pedals: return "custom pedal";
      default: return "preset";
    }
  }

  // Within-list name uniqueness (case-insensitive). exceptIdx skips the row being
  // renamed so re-confirming its own name is allowed.
  bool NameTaken(const std::string& name, int exceptIdx) const
  {
    using namespace volum::custom;
    switch (mManageKind)
    {
      case ManageKind::IR: return IRNameExists(name, exceptIdx);
      case ManageKind::Pedals: return PedalNameExists(name, exceptIdx);
      default: return NameExistsCI(PresetsForOwner(PresetOwnerKey()), name, exceptIdx);
    }
  }

  // Name of the IR / pedal in the library whose stored file has the same bytes as
  // `src`, or "" when there is none.
  std::string IdenticalLibraryItemName(const char* src) const
  {
    auto& store = volum::content::GlobalContentStore();
    std::vector<std::filesystem::path> stored;
    std::vector<std::string> names;
    const auto collect = [&](const auto& items) {
      for (const auto& it : items)
      {
        stored.push_back(store.ResolveStored(it.file));
        names.push_back(it.name);
      }
    };
    if (mManageKind == ManageKind::IR)
      collect(store.reg().irs);
    else if (mManageKind == ManageKind::Pedals)
      collect(store.reg().pedals);
    const int at = volum::custom::FindIdenticalFile(volum::content::PathFromUtf8(src), stored);
    return at < 0 ? std::string() : names[(size_t)at];
  }

  void SetNameError(const std::string& name)
  {
    mError = "\"" + name + "\" already exists - names must be unique.";
    SetDirty(false);
  }

  void DrawManage(IGraphics& g, const IRECT& body)
  {
    const bool presets = (mManageKind == ManageKind::Presets);
    const std::string deleteTip = std::string("Delete ") + ItemNoun();
    const std::string renameTip = std::string("Rename ") + ItemNoun();
    const char* rowTip = presets ? "Double-click to recall this preset"
                                 : (mManageKind == ManageKind::IR ? "Double-click to use on the focused cab"
                                                                  : "Double-click to load this pedal");

    char sub[160];
    if (presets)
      std::snprintf(sub, sizeof(sub), "for  %s   -   double-click a row to recall", mAmpName.c_str());
    else if (mManageKind == ManageKind::IR)
      std::snprintf(sub, sizeof(sub), "shared across amps   -   double-click to use on the focused cab");
    else
      std::snprintf(sub, sizeof(sub), "shown under CUSTOM in the PRE pedal menu");
    g.DrawText(IText(11.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Near, EVAlign::Top), sub, body.GetFromTop(14.f));

    // Single top action button: save-as-new (presets) or import (IR / pedals).
    const char* addLabel = presets ? "+  Save current as new"
                                   : (mManageKind == ManageKind::IR ? "+  Import IR (.wav)" : "+  Import pedal (.nam)");
    const IRECT addBtn(body.L, body.T + 20.f, body.R, body.T + 48.f);
    const char* addTip =
      presets ? "Save the current settings as a new preset"
              : (mManageKind == ManageKind::IR ? "Import a .wav impulse response" : "Import a .nam pedal capture");
    DrawButton(g, addBtn, addLabel, kAdd, true, false, false, addTip);

    // Scrollable list filling the rest of the panel; per-row inline icons.
    const IRECT listArea(body.L, addBtn.B + 10.f, body.R, body.B - 26.f);
    DrawInsetWell(g, listArea, 2.f);
    g.DrawRect(IColor(89, 200, 162, 78), listArea);

    if (mItems.empty())
    {
      char empty[120];
      std::snprintf(empty, sizeof(empty), "No %ss yet.", ItemNoun());
      g.DrawText(IText(12.f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Center, EVAlign::Middle), empty, listArea);
    }
    else
    {
      const float rowH = 32.f;
      const float contentH = (float)mItems.size() * rowH + 8.f;
      const bool scrollable = contentH > listArea.H();
      const float sbW = scrollable ? 6.f : 0.f;
      ClampManageScroll(contentH, listArea.H());

      g.PathClipRegion(listArea);
      const float iconW = 24.f;
      float y = listArea.T + 4.f - mManageScroll;
      for (int i = 0; i < (int)mItems.size(); i++)
      {
        const IRECT row(listArea.L + 4.f, y, listArea.R - 4.f - sbW, y + rowH - 4.f);
        y += rowH;
        if (row.B < listArea.T || row.T > listArea.B)
          continue;
        // Same rule as the builder file list: a row that runs into the footer
        // still paints under the clip, but it does not take a click.
        const bool rowVisible = (row.T >= listArea.T - 0.5f && row.B <= listArea.B + 0.5f);

        const bool sel = (i == mSel);
        if (sel)
        {
          g.FillRect(VoLumColors::ITEM_SEL_BG, row);
          g.DrawRect(VoLumColors::ITEM_SEL_BORDER, row);
          g.FillCircle(VoLumColors::GOLD, row.L + 10.f, row.MH(), 3.f);
        }

        // Inline icons, right-aligned: [overwrite?] [pen] [trash]. Added to the
        // hotspot list BEFORE the row body so an icon click wins over "select".
        float ix = row.R - iconW;
        const IRECT trash(ix, row.T, ix + iconW, row.B);
        DrawBinGlyph(g, trash, VoLumColors::CREAM_DIM);
        if (rowVisible)
          AddHotspot(trash, kRowDeleteBase + i, deleteTip.c_str());
        ix -= iconW;
        const IRECT pen(ix, row.T, ix + iconW, row.B);
        DrawPenGlyph(g, pen, VoLumColors::CREAM_DIM);
        if (rowVisible)
          AddHotspot(pen, kRowRenameBase + i, renameTip.c_str());
        if (mManageKind == ManageKind::IR)
        {
          ix -= iconW;
          const IRECT gear(ix, row.T, ix + iconW, row.B);
          // A tinted gear when this IR carries a non-default trim/cut, so a shaped
          // IR reads as edited at a glance.
          const volum::custom::IRShaping s = volum::custom::IRShapingAt(i);
          const bool shaped = (s.trimDb != 0.0) || (s.lowCutHz > 0.0) || (s.highCutHz > 0.0);
          DrawGearGlyph(g, gear, shaped ? VoLumColors::GOLD : VoLumColors::CREAM_DIM);
          if (rowVisible)
            AddHotspot(gear, kRowIrCfgBase + i, "Level, low-cut & high-cut for this IR");
        }
        ix -= iconW;
        if (presets)
        {
          const IRECT ovr(ix, row.T, ix + iconW, row.B);
          DrawOverwriteGlyph(g, ovr, VoLumColors::CREAM_DIM);
          if (rowVisible)
            AddHotspot(ovr, kRowOverwriteBase + i, "Overwrite this preset with the current settings");
          ix -= iconW;
        }

        const IRECT nameR(row.L + (sel ? 20.f : 12.f), row.T, ix - 6.f, row.B);
        g.PathClipRegion(nameR);
        // IR / pedal rows show the exact source filename as a dim subtitle so
        // people can see where the entry was imported from (rename never touches
        // it). Presets have no source file, so the name stays vertically centred.
        std::string fileSub;
        if (mManageKind == ManageKind::IR)
          fileSub = volum::custom::IRFileAt(i);
        else if (mManageKind == ManageKind::Pedals)
          fileSub = volum::custom::PedalFileAt(i);
        const IColor nameCol = sel ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEXT_MED;
        if (!fileSub.empty())
        {
          g.DrawText(IText(12.5f, nameCol, "Josefin-Bold", EAlign::Near, EVAlign::Bottom), mItems[(size_t)i].c_str(),
                     nameR.GetFromTop(nameR.H() * 0.56f));
          g.DrawText(IText(9.f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Top), fileSub.c_str(),
                     nameR.GetFromBottom(nameR.H() * 0.44f));
        }
        else
        {
          g.DrawText(
            IText(13.f, nameCol, "Josefin-Bold", EAlign::Near, EVAlign::Middle), mItems[(size_t)i].c_str(), nameR);
        }
        g.PathClipRegion(listArea);

        if (rowVisible)
          AddHotspot(row, kRowBase + i, rowTip);
      }
      g.PathClipRegion();

      if (scrollable)
      {
        mManageScrollM = volum::scroll::ComputeScroll(listArea.T, listArea.B, listArea.H(), contentH, mManageScroll);
        mManageTrack = IRECT(listArea.R - sbW - 1.f, listArea.T + 2.f, listArea.R - 1.f, listArea.B - 2.f);
        DrawVoLumScrollbar(
          g, mManageTrack,
          IRECT(mManageTrack.L, mManageScrollM.thumbY, mManageTrack.R, mManageScrollM.thumbY + mManageScrollM.thumbH),
          mManageBar.dragging);
      }
    }

    const IRECT hintR(body.L, body.B - 22.f, body.R, body.B);
    g.PathClipRegion(hintR); // safety net: long copy can never bleed past the panel
    if (!mError.empty())
    {
      g.DrawText(IText(10.f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Near, EVAlign::Middle), mError.c_str(), hintR);
    }
    else
    {
      const char* hint = presets
                           ? "Double-click a row to recall. Icons: overwrite / rename / delete."
                           : (mManageKind == ManageKind::IR
                                ? "Import a .wav, then double-click to convolve it with the focused DIRECT capture."
                                : "Import a .nam capture of your pre-amp gear. Appears under CUSTOM in the PRE menu.");
      g.DrawText(IText(9.5f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Middle), hint, hintR);
    }
    g.PathClipRegion();
  }

  void ClampManageScroll(float contentH, float viewH)
  {
    const float maxScroll = std::max(0.f, contentH - viewH);
    mManageScroll = std::clamp(mManageScroll, 0.f, maxScroll);
  }

  /* ---------------- Builder screen ---------------- */

  void DrawBuilder(IGraphics& g, const IRECT& body)
  {
    using namespace volum::custom;
    const IRECT left(body.L, body.T, body.L + body.W() * 0.53f, body.B);
    const IRECT right(left.R + 22.f, body.T, body.R, body.B);

    // Hairline column divider for an editorial two-pane structure.
    const float divX = left.R + 11.f;
    g.DrawLine(IColor(60, 200, 180, 110), divX, body.T + 2.f, divX, body.B - 2.f, nullptr, 1.f);

    // ---- LEFT: profile name + file manifest -------------------------------
    g.DrawText(IText(10.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Top), "PROFILE NAME",
               left.GetFromTop(12.f));
    const IRECT nameBox(left.L, left.T + 16.f, left.R, left.T + 42.f);
    g.FillRoundRect(VoLumColors::BTN_OFF_BG, nameBox, 4.f);
    g.DrawRoundRect(VoLumColors::TEAL_DIM, nameBox, 4.f); // looks like an editable input
    const IRECT nameTextR = nameBox.GetPadded(-10.f, 0.f, -10.f, 0.f);
    g.PathClipRegion(nameTextR);
    g.DrawText(IText(13.f, VoLumColors::TEXT_BRIGHT, "Josefin-Sans", EAlign::Near, EVAlign::Middle),
               mBuilderAmp.name.c_str(), nameTextR);
    g.PathClipRegion();
    AddHotspot(nameBox, kEditName, "Edit profile name");

    const IRECT drop(left.L, nameBox.B + 12.f, left.R, nameBox.B + 40.f);
    g.DrawDottedRect(VoLumColors::TEAL_DIM, drop, nullptr, 1.f, 4.f);
    g.DrawText(
      IText(11.f, VoLumColors::TEAL, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "+ Add .nam files", drop);
    AddHotspot(drop, kAddFile, "Add .nam captures - PREFIX-CODE-CHANNEL names auto-fill cab + channel");

    // file rows: filename | speaker | channel | remove (scrollable - a long
    // import must not spill past the panel onto the footer/help text).
    const float rowH = 26.f;
    const float rowStride = rowH + 4.f;
    const IRECT listArea(left.L, drop.B + 10.f, left.R, left.B - 36.f);
    const float contentH = (float)mBuilderAmp.files.size() * rowStride;
    const bool scrollable = contentH > listArea.H() + 0.5f;
    const float sbW = scrollable ? 6.f : 0.f;
    const float maxScroll = std::max(0.f, contentH - listArea.H());
    mBuilderFileScroll = std::clamp(mBuilderFileScroll, 0.f, maxScroll);

    g.PathClipRegion(listArea);
    float y = listArea.T - mBuilderFileScroll;
    for (int i = 0; i < (int)mBuilderAmp.files.size(); i++)
    {
      const IRECT row(left.L, y, left.R - sbW, y + rowH);
      y += rowStride;
      // Cull rows fully outside the viewport. Only fully-visible rows register
      // hotspots, so a partially clipped row can't be clicked through the footer.
      if (row.B < listArea.T || row.T > listArea.B)
        continue;
      const bool rowVisible = (row.T >= listArea.T - 0.5f && row.B <= listArea.B + 0.5f);

      auto& f = mBuilderAmp.files[(size_t)i];
      const bool unassigned = !FileAssigned(f);
      const bool dup = FileIsDuplicate(mBuilderAmp, (size_t)i);
      // The manifest rows are not selectable, so a normal row stays flat (no
      // button-like fill/border). Only the validation states paint: duplicate
      // (slot,channel) -> red, unassigned -> amber.
      const bool flagged = dup || unassigned;
      if (flagged)
      {
        g.FillRect(dup ? IColor(34, 235, 70, 70) : IColor(28, 232, 168, 92), row);
        g.DrawRect(dup ? IColor(220, 235, 90, 90) : VoLumColors::AMBER, row);
      }

      const IRECT rem(row.R - 22.f, row.T + 3.f, row.R - 4.f, row.B - 3.f);
      const IRECT ch(rem.L - 52.f, row.T + 3.f, rem.L - 4.f, row.B - 3.f);
      const IRECT spk(ch.L - 64.f, row.T + 3.f, ch.L - 6.f, row.B - 3.f);

      g.DrawText(IText(10.5f, VoLumColors::TEXT_MED, "Josefin-Sans", EAlign::Near, EVAlign::Middle), f.file.c_str(),
                 IRECT(row.L + 8.f, row.T, spk.L - 6.f, row.B));

      // slot (cab) chip
      const bool slotOk = SlotAssigned(f.slot);
      const std::string spkLabel = slotOk ? SlotLabel(mBuilderAmp, f.slot) : "cab";
      g.FillRect(VoLumColors::HERO_BG, spk);
      g.DrawRect(slotOk ? VoLumColors::TEAL_DIM : VoLumColors::AMBER, spk);
      g.DrawText(
        IText(10.f, slotOk ? VoLumColors::GOLD : VoLumColors::AMBER, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
        spkLabel.c_str(), spk);
      if (rowVisible)
        AddHotspot(spk, kFileSpeakerBase + i, "Assign this capture to a cabinet (or DIRECT)");

      // channel chip
      char chLabel[12];
      const bool chOk = ChannelAssigned(f.channel);
      if (chOk)
        std::snprintf(chLabel, sizeof(chLabel), "Ch %d", f.channel);
      else
        std::snprintf(chLabel, sizeof(chLabel), "Ch -");
      g.FillRect(VoLumColors::HERO_BG, ch);
      g.DrawRect(chOk ? VoLumColors::TEAL_DIM : VoLumColors::AMBER, ch);
      g.DrawText(
        IText(10.f, chOk ? VoLumColors::TEXT_MED : VoLumColors::AMBER, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
        chLabel, ch);
      if (rowVisible)
        AddHotspot(ch, kFileChannelBase + i, "Assign this capture to a channel");

      // remove
      g.DrawText(IText(13.f, VoLumColors::GOLD_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle), "x", rem);
      if (rowVisible)
        AddHotspot(rem, kFileRemoveBase + i, "Remove this file");
    }
    g.PathClipRegion();

    if (mBuilderAmp.files.empty())
    {
      g.DrawText(IText(11.f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Top),
                 "No files yet. Add a .nam, then pick its speaker + channel.",
                 IRECT(left.L, listArea.T, left.R, listArea.T + 18.f));
      // Explain the auto-fill convention so users can name files to skip manual
      // mapping. PREFIX = G12 / G65 / V30 / AMP (DI / DIRECT), last number = channel.
      // Split across two lines (break after "and") so it never overflows the
      // ~53%-width left pane into the art gallery on the right.
      const IText tipText(10.f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Near, EVAlign::Top);
      g.DrawText(tipText, "Tip: name files CAB-NAME-CHANNEL (e.g. G65-Plexi-3.nam) and",
                 IRECT(left.L, listArea.T + 20.f, left.R, listArea.T + 34.f));
      g.DrawText(tipText, "the cab + channel auto-fill. Use AMP- or DI- for a DIRECT capture.",
                 IRECT(left.L, listArea.T + 34.f, left.R, listArea.T + 50.f));
    }

    // Scrollbar for the file manifest (matches the Manage list styling).
    if (scrollable)
    {
      IRECT track(listArea.R - sbW + 1.f, listArea.T + 2.f, listArea.R - 1.f, listArea.B - 2.f);
      g.FillRect(IColor(40, 200, 162, 78), track);
      const float thumbH = std::max(18.f, track.H() * (listArea.H() / contentH));
      const float t = (maxScroll > 0.f) ? (mBuilderFileScroll / maxScroll) : 0.f;
      const float thumbY = track.T + (track.H() - thumbH) * t;
      g.FillRect(VoLumColors::GOLD_DIM, IRECT(track.L, thumbY, track.R, thumbY + thumbH));
    }

    const IRECT builderFooter(left.L, left.B - 30.f, left.R, left.B);
    if (!mError.empty())
    {
      g.PathClipRegion(builderFooter);
      g.DrawText(
        IText(10.f, VoLumColors::AMBER, "Josefin-Bold", EAlign::Near, EVAlign::Middle), mError.c_str(), builderFooter);
      g.PathClipRegion();
    }
    else
    {
      DrawFooter(g, builderFooter, "Pick a speaker (DIRECT = amp-only, pair with a custom IR) and channel per file.",
                 "Sparse coverage is fine. Stored as a per-amp manifest - your files are never renamed.");
    }

    // ---- RIGHT (top): art picker as a clipped, scrollable 3-column gallery -
    {
      const IRECT artHdr(right.L, right.T, right.R, right.T + 13.f);
      g.DrawText(IText(10.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "ART", artHdr);
      g.DrawLine(IColor(70, 198, 162, 90), right.L + 30.f, artHdr.MH(), right.R, artHdr.MH(), nullptr, 1.f);
    }
    const float gTop = right.T + 20.f;
    const float artGridH = volum::artpicker::kViewH;
    const IRECT artViewport(right.L, gTop, right.R, gTop + artGridH);
    mBuilderArtViewport = artViewport;
    const float artContentH = volum::artpicker::ContentHeight(kNumCustomArts);
    const bool artScrollable = volum::artpicker::Scrollable(kNumCustomArts);
    const float artMaxScroll = volum::artpicker::MaxScroll(kNumCustomArts);
    mBuilderArtScroll = volum::scroll::ClampScroll(mBuilderArtScroll, artMaxScroll);

    const int selectedArt = volumart::art::NormalizeCustomArtStyle(mBuilderAmp.art);
    const IRECT artClip = artViewport.GetPadded(3.f);
    const float backingScale = g.GetScreenScale() * g.GetDrawScale();
    const float invScale = static_cast<float>(1.0 / std::max(static_cast<double>(backingScale), 1e-3));
    std::array<BuilderArtTileLayout, kNumCustomArts> tileLayouts{};
    for (int a = 0; a < kNumCustomArts; a++)
      tileLayouts[(size_t)a] = LayoutBuilderArtTile(a, artViewport, artClip);

    // Build missing visible tile layers before PathClipRegion(artClip): StartLayer/EndLayer
    // mutates the clip region. AlignLayerLogicalExtent keeps FBO and GL viewport sizes
    // identical at fractional scales (1.25x, 1.5x), and filling HERO_BG keeps every texel
    // opaque (alpha == 1) so NanoVG FBO blits avoid double-premultiplication darkening.
    for (int a = 0; a < kNumCustomArts; a++)
    {
      const auto& tl = tileLayouts[(size_t)a];
      if (!tl.swatchVisible)
        continue;
      const volum::CustomArtTileKey want = volum::MakeCustomArtTileKey(
        a, tl.swatchArt.L, tl.swatchArt.T, tl.swatchArt.W(), tl.swatchArt.H(), backingScale);
      auto& layer = mArtTileLayers[(size_t)a];
      auto& cachedKey = mArtTileKeys[(size_t)a];
      if (!g.CheckLayer(layer) || !volum::CustomArtTileMatches(cachedKey, want))
      {
        const float dx = static_cast<float>(want.subXMilli) * 0.001f * invScale;
        const float dy = static_cast<float>(want.subYMilli) * 0.001f * invScale;
        const IRECT layerBounds(0.f, 0.f, static_cast<float>(want.logicalW), static_cast<float>(want.logicalH));
        const IRECT localSwatch(dx, dy, dx + tl.swatchArt.W(), dy + tl.swatchArt.H());
        g.StartLayer(this, layerBounds);
        g.FillRect(VoLumColors::HERO_BG, layerBounds);
        DrawCustomAmpArt(g, localSwatch, a);
        layer = g.EndLayer();
        cachedKey = want;
      }
    }

    g.PathClipRegion(artClip);
    for (int a = 0; a < kNumCustomArts; a++)
    {
      const auto& tl = tileLayouts[(size_t)a];
      if (!tl.visible)
        continue;
      const IRECT& t = tl.tile;
      const bool selArt = (selectedArt == a);
      if (selArt)
        g.FillRoundRect(IColor(60, 232, 196, 96), t.GetPadded(2.5f), 8.f); // soft gold glow
      g.FillRoundRect(VoLumColors::HERO_BG, t, 6.f);
      if (tl.swatchVisible)
      {
        g.PathClipRegion(tl.swatchClip);
        const auto& layer = mArtTileLayers[(size_t)a];
        if (layer && g.CheckLayer(layer))
        {
          const float dx = static_cast<float>(mArtTileKeys[(size_t)a].subXMilli) * 0.001f * invScale;
          const float dy = static_cast<float>(mArtTileKeys[(size_t)a].subYMilli) * 0.001f * invScale;
          const IRECT lb = layer->Bounds();
          const auto* apiBmp = layer->GetBitmap().GetAPIBitmap();
          const int fboW = apiBmp ? apiBmp->GetWidth() : 0;
          const int fboH = apiBmp ? apiBmp->GetHeight() : 0;
          const auto dest = volum::ComputeLayerBlitRect(
            tl.swatchArt.L - dx, tl.swatchArt.T - dy, lb.W(), lb.H(), fboW, fboH, backingScale);
          g.DrawBitmap(layer->GetBitmap(), IRECT(dest.L, dest.T, dest.R, dest.B), 0, 0, nullptr);
        }
        else
        {
          DrawCustomAmpArt(g, tl.swatchArt, a);
        }
        g.PathClipRegion(artClip);
      }
      g.DrawRoundRect(selArt ? VoLumColors::GOLD : VoLumColors::TEAL_DIM, t, 6.f, nullptr, selArt ? 1.8f : 1.f);
      if (selArt)
      {
        const float bx = t.R - 9.f, by = t.T + 9.f;
        g.FillCircle(VoLumColors::GOLD, bx, by, 6.f);
        g.DrawLine(IColor(255, 22, 22, 30), bx - 2.6f, by + 0.2f, bx - 0.7f, by + 2.4f, nullptr, 1.6f);
        g.DrawLine(IColor(255, 22, 22, 30), bx - 0.7f, by + 2.4f, bx + 3.f, by - 2.4f, nullptr, 1.6f);
      }
      volum::artpicker::TileBox hit{};
      if (volum::artpicker::ClippedHitBox(tl.box, artViewport.T, artViewport.B, hit))
        AddHotspot(IRECT(hit.L, hit.T, hit.R, hit.B), kArtBase + a, volumart::kCustomArtSpecs[a].tooltip);
    }
    g.PathClipRegion();

    if (artScrollable)
    {
      mBuilderArtScrollM =
        volum::scroll::ComputeScroll(artViewport.T, artViewport.B, artViewport.H(), artContentH, mBuilderArtScroll);
      mBuilderArtTrack = VoLumScrollTrackRect(artViewport);
      DrawVoLumScrollbar(g, mBuilderArtTrack,
                         IRECT(mBuilderArtTrack.L, mBuilderArtScrollM.thumbY, mBuilderArtTrack.R,
                               mBuilderArtScrollM.thumbY + mBuilderArtScrollM.thumbH),
                         mBuilderArtBar.dragging);
    }
    else
    {
      mBuilderArtScrollM = {};
      mBuilderArtTrack = IRECT();
    }

    // ---- RIGHT (bottom): fixed 4-row coverage grid (DIRECT + 3 cab slots) ---
    const float covTop = gTop + artGridH + 16.f;
    {
      const IRECT covHdr(right.L, covTop, right.R, covTop + 13.f);
      g.DrawText(
        IText(10.f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "COVERAGE", covHdr);
      g.DrawLine(IColor(70, 198, 162, 90), right.L + 64.f, covHdr.MH(), right.R, covHdr.MH(), nullptr, 1.f);
      g.DrawText(IText(8.5f, VoLumColors::CREAM_DIM, "Josefin-Sans", EAlign::Far, EVAlign::Middle),
                 "tap a cab name to rename", covHdr);
    }

    // Columns: only the channels (gain stages) actually present, labeled with
    // their real numbers. A brand-new amp with nothing assigned shows a single
    // "1" placeholder so the grid never collapses to zero width.
    std::vector<int> channels = volum::custom::AssignedChannels(mBuilderAmp);
    if (channels.empty())
      channels.push_back(1);
    const int nCols = (int)channels.size();
    const float labelW = 64.f;
    const float gridL = right.L + labelW;
    const float cw = std::min(26.f, (right.R - gridL) / (float)nCols);

    // channel header numbers
    float gy = covTop + 20.f;
    {
      const IRECT hrow(right.L, gy, right.R, gy + 14.f);
      for (int ci = 0; ci < nCols; ci++)
      {
        const IRECT cell(gridL + ci * cw, hrow.T, gridL + ci * cw + cw, hrow.B);
        g.DrawText(IText(8.5f, VoLumColors::CREAM_DIM, "Josefin-Bold", EAlign::Center, EVAlign::Middle),
                   std::to_string(channels[(size_t)ci]).c_str(), cell);
      }
      gy += 16.f;
    }

    const int slots[1 + volum::custom::kNumCabSlots] = {volum::custom::kDirectSlot, 0, 1, 2};
    const float covRowH = 26.f;
    for (int row = 0; row < (int)(sizeof(slots) / sizeof(slots[0])); row++)
    {
      const int slot = slots[row];
      const IRECT srow(right.L, gy, right.R, gy + covRowH);
      if (slot == volum::custom::kDirectSlot)
      {
        g.DrawText(IText(10.f, VoLumColors::GOLD, "Josefin-Bold", EAlign::Near, EVAlign::Middle), "DIRECT",
                   IRECT(srow.L, srow.T, srow.L + labelW, srow.B));
      }
      else
      {
        // Editable cab-name chip with a pen glyph.
        const IRECT chip(srow.L, srow.MH() - 10.f, srow.L + labelW - 6.f, srow.MH() + 10.f);
        g.FillRoundRect(VoLumColors::HERO_BG, chip, 3.f);
        g.DrawRoundRect(VoLumColors::TEAL_DIM, chip, 3.f);
        g.DrawText(IText(10.f, VoLumColors::CREAM, "Josefin-Bold", EAlign::Near, EVAlign::Middle),
                   mBuilderAmp.cabNames[(size_t)slot].c_str(), chip.GetPadded(-7.f, 0.f, -16.f, 0.f));
        DrawPenGlyph(g, IRECT(chip.R - 15.f, chip.T, chip.R - 1.f, chip.B), VoLumColors::CREAM_DIM);
        AddHotspot(chip, kCabNameBase + slot, "Rename this cab (max 3 chars)");
      }
      for (int ci = 0; ci < nCols; ci++)
      {
        const int c = channels[(size_t)ci];
        const IRECT cell(gridL + ci * cw + 1.f, srow.T + 3.f, gridL + ci * cw + cw - 1.f, srow.B - 3.f);
        const int n = CellFileCount(mBuilderAmp, slot, c);
        if (n >= 2)
        {
          g.FillRect(IColor(40, 235, 70, 70), cell);
          g.DrawRect(IColor(230, 235, 90, 90), cell);
          char badge[6];
          std::snprintf(badge, sizeof(badge), "x%d", n);
          g.DrawText(
            IText(9.f, IColor(255, 255, 150, 150), "Josefin-Bold", EAlign::Center, EVAlign::Middle), badge, cell);
        }
        else if (n == 1)
        {
          g.FillRect(VoLumColors::ITEM_SEL_BG, cell);
          g.DrawRect(VoLumColors::ITEM_SEL_BORDER, cell);
          g.FillCircle(VoLumColors::GOLD, cell.MW(), cell.MH(), 2.5f);
        }
        else
        {
          g.DrawRect(VoLumColors::FRAME, cell);
        }
      }
      gy += covRowH + 2.f;
    }

    const std::string reason = SaveDisabledReason(mBuilderAmp);
    const std::string saveLabel = reason.empty() ? "Save amp" : reason;
    DrawButton(g, IRECT(right.L, right.B - 32.f, right.R, right.B - 4.f), saveLabel.c_str(), kBuilderSave, true, false,
               !reason.empty(), "Save this custom amp");
  }

  // Diagonal pencil glyph (mirrors VoLumAmpListControl::DrawPenGlyph) for the
  // editable cab-name chips.
  static void DrawPenGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH();
    const float t = 1.3f;
    g.DrawLine(col, cx - 4.f, cy + 3.f, cx + 3.f, cy - 4.f, nullptr, t);
    g.DrawLine(col, cx - 1.f, cy + 5.f, cx + 5.f, cy - 1.f, nullptr, t);
    g.DrawLine(col, cx + 3.f, cy - 4.f, cx + 5.f, cy - 1.f, nullptr, t);
    g.DrawLine(col, cx - 4.f, cy + 3.f, cx - 5.f, cy + 6.f, nullptr, t);
    g.DrawLine(col, cx - 1.f, cy + 5.f, cx - 5.f, cy + 6.f, nullptr, t);
  }

  // Trash bin (mirrors VoLumAmpListControl::DrawBinGlyph).
  static void DrawBinGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH();
    const IRECT body(cx - 5.f, cy - 3.f, cx + 5.f, cy + 6.f);
    g.DrawRect(col, body, nullptr, 1.3f);
    g.DrawLine(col, cx - 7.f, cy - 3.f, cx + 7.f, cy - 3.f, nullptr, 1.3f); // lid
    g.DrawLine(col, cx - 2.f, cy - 6.f, cx + 2.f, cy - 6.f, nullptr, 1.3f); // handle
  }

  // "Overwrite with current": a down arrow dropping into an open tray.
  static void DrawOverwriteGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH();
    const float t = 1.3f;
    g.DrawLine(col, cx, cy - 6.f, cx, cy + 1.f, nullptr, t); // shaft
    g.DrawLine(col, cx - 3.f, cy - 2.f, cx, cy + 1.f, nullptr, t); // arrow head
    g.DrawLine(col, cx + 3.f, cy - 2.f, cx, cy + 1.f, nullptr, t);
    g.DrawLine(col, cx - 6.f, cy + 3.f, cx - 6.f, cy + 6.f, nullptr, t); // tray
    g.DrawLine(col, cx + 6.f, cy + 3.f, cx + 6.f, cy + 6.f, nullptr, t);
    g.DrawLine(col, cx - 6.f, cy + 6.f, cx + 6.f, cy + 6.f, nullptr, t);
  }

  // Gear / cog: a ring of short teeth around a hollow hub. Opens the IR shaping editor.
  static void DrawGearGlyph(IGraphics& g, const IRECT& r, const IColor& col)
  {
    const float cx = r.MW(), cy = r.MH();
    const float t = 1.2f;
    const float rIn = 3.2f, rOut = 6.0f;
    for (int k = 0; k < 8; ++k)
    {
      const float a = (float)k * (3.14159265f / 4.f);
      const float ca = std::cos(a), sa = std::sin(a);
      g.DrawLine(col, cx + ca * rIn, cy + sa * rIn, cx + ca * rOut, cy + sa * rOut, nullptr, t);
    }
    g.DrawCircle(col, cx, cy, rIn, nullptr, t);
  }

  volum::custom::Screen mScreen = volum::custom::Screen::Presets;
  ManageKind mManageKind = ManageKind::Presets;
  int mAmpIdx = 0;
  std::string mAmpName;
  std::vector<std::string> mItems;
  int mSel = -1;
  std::string mError; // transient validation/name banner (Manage + Builder)
#if defined(OS_LINUX)
  // PromptForOpenFiles finishes after StartImport / HandleBuilderAction returned.
  // The completion stashes the paths and re-enters the same function.
  std::vector<std::string> mLinuxPendingManage;
  std::vector<std::string> mLinuxPendingBuilder;
#endif
  volum::custom::CustomAmp mBuilderAmp;
  std::vector<std::pair<IRECT, int>> mHotspots;
  std::vector<std::string> mHotspotTips; // parallel to mHotspots; hover tooltip text
  int mHoverAction = -1; // hotspot action under the cursor (-1 = none)
  bool mOwnsGesture = false; // this overlay received the mouse-down of the current click
  unsigned mGestureConfirmEpoch = 0; // VoLumConfirmClickEpoch() at that mouse-down
  std::string mCurTip; // last tooltip pushed via SetTooltip (de-dupe)

  // in-overlay popup (builder speaker/channel pickers)
  bool mPopupOpen = false;
  PopupKind mPopupKind = PopupKind::Speaker;
  int mPopupFileIdx = -1;
  int mPopupIrIdx = -1; // IR library index for PopupKind::IrSettings
  IRECT mPopupRect;
  std::vector<std::string> mPopupItems;
  std::vector<std::pair<IRECT, int>> mPopupHotspots;

  // pending text entry target
  TextTarget mTextTarget = TextTarget::None;
  int mTextCabSlot = -1; // cab slot being renamed (TextTarget::CabName)
  // The row a rename is for, remembered by identity because the field can stay open
  // across another editor's deletion (TextTarget::RenameItem).
  std::string mRenameId;
  std::string mRenameName;
  IText mEntryText;

  int mPedalSlot = -1; // originating PRE NAM slot for ManageKind::Pedals
  int mBuilderEditIdx = -1; // custom-amp index being edited (-1 = new draft)
  float mManageScroll = 0.f; // Manage list scroll offset (px)
  IRECT mManageTrack;
  volum::scroll::ScrollMetrics mManageScrollM;
  volum::scroll::Interaction mManageBar;
  struct BuilderArtTileLayout
  {
    volum::artpicker::TileBox box{};
    IRECT tile;
    IRECT swatchArt;
    IRECT swatchClip;
    bool visible = false;
    bool swatchVisible = false;
  };

  BuilderArtTileLayout LayoutBuilderArtTile(int style, const IRECT& artViewport, const IRECT& artClip) const
  {
    BuilderArtTileLayout out;
    out.box = volum::artpicker::TileRect(
      style, artViewport.L, artViewport.T, artViewport.W(), mBuilderArtScroll, volum::custom::kNumCustomArts);
    out.tile = IRECT(out.box.L, out.box.T, out.box.R, out.box.B);
    if (out.tile.B < artClip.T || out.tile.T > artClip.B)
      return out;
    out.visible = true;
    out.swatchArt = out.tile.GetPadded(-7.f);
    out.swatchClip = IRECT(std::max(out.swatchArt.L, artClip.L), std::max(out.swatchArt.T, artClip.T),
                           std::min(out.swatchArt.R, artClip.R), std::min(out.swatchArt.B, artClip.B));
    out.swatchVisible = out.swatchClip.W() > 0.5f && out.swatchClip.H() > 0.5f;
    return out;
  }

  // Never destroy ILayerPtrs outside Draw(): on Windows, IGraphicsNanoVG::DeleteFBO
  // calls glDeleteFramebuffers immediately when !mInDraw without activating VoLum's
  // GL context. Invalidate keys here and release FBOs on the next context-bound
  // Draw() (or during IGraphicsNanoVG::OnViewDestroyed -> RemoveAllControls).
  void InvalidateArtTileLayers()
  {
    mArtTileKeys = {};
    mReleaseArtTileLayers = true;
  }

  void ReleaseArtTileLayersInDraw()
  {
    if (!mReleaseArtTileLayers)
      return;
    for (auto& layer : mArtTileLayers)
      layer = nullptr;
    mArtTileKeys = {};
    mReleaseArtTileLayers = false;
  }

  float mBuilderFileScroll = 0.f; // builder file-manifest scroll offset (px)
  float mBuilderArtScroll = 0.f; // builder art-gallery scroll offset (px)
  IRECT mBuilderArtViewport;
  IRECT mBuilderArtTrack;
  volum::scroll::ScrollMetrics mBuilderArtScrollM;
  volum::scroll::Interaction mBuilderArtBar;
  std::array<ILayerPtr, volum::custom::kNumCustomArts> mArtTileLayers{};
  std::array<volum::CustomArtTileKey, volum::custom::kNumCustomArts> mArtTileKeys{};
  bool mReleaseArtTileLayers = false;

  BuilderSavedCallback mBuilderSaved;
  ChangedCallback mChanged;
  ConfirmCallback mConfirm;
  NamePromptCallback mNamePrompt;
  RigRepairPlanCallback mPlanRigRepair; // see VoLumRigRepair.h
  RigRepairApplyCallback mApplyRigRepair;
  PrimaryActionCallback mPrimaryAction;
  SavePresetCallback mSavePreset;
  OverwritePresetCallback mOverwritePreset;
  ClaimPresetOpsCallback mClaimPresetOps;
};
