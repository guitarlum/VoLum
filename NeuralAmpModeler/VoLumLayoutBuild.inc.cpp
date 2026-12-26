// VoLumLayoutBuild.inc.cpp: _BuildVoLumLayout - the full one-time UI build/attach
// pass. Extracted verbatim from the constructor's mLayoutFunc lambda body for
// file-size hygiene; tail-#included into the NeuralAmpModeler TU (not a separate
// build target). Behaviour is identical: the lambda now just forwards here.

#include "VoLumFramePerf.h"
#include "VoLumSelfCapture.h"

void NeuralAmpModeler::_BuildVoLumLayout(IGraphics* pGraphics)
{
  // Diagonal, aspect-locked scaling via the bottom-right corner grip. This is
  // the only resize affordance (standalone and plugin alike): the standalone
  // window is intentionally a fixed, non-sizable frame (see main.rc), so there
  // is no native edge-resize and therefore no off-aspect letterbox/white-frame.
  pGraphics->AttachCornerResizer(EUIResizerMode::Scale, false);
  pGraphics->AttachTextEntryControl();
  pGraphics->EnableMouseOver(true);
  pGraphics->EnableTooltips(true);
  pGraphics->EnableMultiTouch(true);

  // Opt-in perf overlay (frame time / FPS) for profiling UI smoothness.
  // Launch the standalone with VOLUM_SHOW_FPS=1 to enable; off by default.
  if (const char* fps = std::getenv("VOLUM_SHOW_FPS"); fps && fps[0] && fps[0] != '0')
    pGraphics->ShowFPSDisplay(true);

  pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
  pGraphics->LoadFont("Michroma-Regular", MICHROMA_FN);
  pGraphics->LoadFont("Poiret-One", POIRETONE_FN);
#if defined(OS_WIN) || defined(OS_LINUX)
  // NanoVG/GL2 renders these small Josefin caps thinner than macOS/Metal,
  // so Windows and Linux (the same GL2 path) load one weight heavier.
  pGraphics->LoadFont("Josefin-Sans", JOSEFINSANS_BOLD_FN);
  pGraphics->LoadFont("Josefin-Bold", JOSEFINSANS_BOLD_HEAVY_FN);
#else
  pGraphics->LoadFont("Josefin-Sans", JOSEFINSANS_FN);
  pGraphics->LoadFont("Josefin-Bold", JOSEFINSANS_BOLD_FN);
#endif

  const auto knobBackgroundBitmap = pGraphics->LoadBitmap(KNOBBACKGROUND_FN);
  const auto switchHandleBitmap = pGraphics->LoadBitmap(SLIDESWITCHHANDLE_FN);
  const auto meterBackgroundBitmap = pGraphics->LoadBitmap(METERBACKGROUND_FN);

  const auto b = pGraphics->GetBounds();

  const float mainL = b.L, mainR = b.R;
  const auto header = volum::LayoutHeaderChrome(mainL, mainR, b.T);
  pGraphics->AttachControl(new VoLumBackgroundControl(b));
  const auto framePerf = volum::frameperf::AttachBeginIfRequested(pGraphics);
  pGraphics->AttachControl(new VoLumKnobSelectionClearControl(IRECT(mainL, b.T, mainR, b.B), [this]() {
    _ClearVoLumKnobSelection();
    if (auto* pGfx = GetUI())
      for (int tag : kVoLumDropdownTags)
        if (auto* menu = pGfx->GetControlWithTag(tag))
          menu->Hide(true);
  }));

  pGraphics->AttachControl(
    new VoLumBuildHeaderPlateControl(IRECT(header.plateL, header.plateT, header.plateR, header.plateB)),
    kCtrlTagVoLumHeaderPlate);
  pGraphics->AttachControl(new VoLumLogoControl(IRECT(10, 3, 96, 43)));
  auto* scale = new VoLumAmpListControl(
    IRECT(10, 53, 890, 325), [this](int ampIdx) { _VolumSelectFactoryAmp(ampIdx); },
    [this](int code) {
      if (code < volum::dial::kCount)
        _VolumSetSupportAmp(code);
      else
        _VolumSetSupportCustom(code - volum::dial::kCount);
    },
    [this]() {
      auto* ui = GetUI();
      if (!ui)
        return;
      auto* menu = ui->GetControlWithTag(kCtrlTagVoLumDialMenu)->As<VoLumListMenuControl>();
      auto* scale = ui->GetControlWithTag(kCtrlTagVoLumAmpList)->As<VoLumAmpListControl>();
      std::vector<VoLumListMenuControl::Row> rows;
      for (int i = 0; i < volum::kAmpCount; ++i)
        rows.push_back({volum::kAmps[i].displayName, i});
      const auto& custom = volum::custom::MockCustomAmps();
      if (!custom.empty())
        rows.push_back({"CUSTOM", -1, false, false, false, false, true});
      for (int i = 0; i < int(custom.size()); ++i)
        rows.push_back({custom[i], i + volum::kAmpCount, false, false, false, true});
      menu->SetRows(rows, scale->TargetCode());
      menu->SetSelectionStyle(VoLumSelectionStyle::ListTeal);
      menu->SetWholeRowMenuRect(
        IRECT(616, 96, 884, 96 + std::min(490.f, VoLumListMenuControl::MenuHeight(rows.size()))));
      menu->SetCallback([scale](int code) { scale->Select(code); });
      menu->Hide(false);
    });
  pGraphics->AttachControl(
    new VoLumDialActionsControl(scale, [this]() { _VolumPromptSaveAs(); }), kCtrlTagVoLumDialActions);
  {
    scale->SetCustomAmps(volum::custom::MockCustomAmps(), volum::custom::MockCustomAmpArts());
    scale->SetCustomCallbacks(
      // The shelf and keyboard select through the same scene transaction.
      [this](int customIdx) { _VolumSelectCustomAmp(customIdx); },
      // + add a custom amp -> open the free-form builder
      [this]() {
        if (auto* pGfx = GetUI())
          if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
            ov->As<VoLumCustomOverlayControl>()->ShowBuilder(false, nullptr);
      },
      // pen: edit an existing custom amp -> reopen the builder
      [this](int customIdx) {
        const auto& names = volum::custom::MockCustomAmps();
        const char* nm = (customIdx >= 0 && customIdx < (int)names.size()) ? names[customIdx].c_str() : nullptr;
        if (auto* pGfx = GetUI())
          if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
            ov->As<VoLumCustomOverlayControl>()->ShowBuilder(true, nm, customIdx);
      },
      // bin: confirm, then delete the custom amp from the live session list.
      [this](int customIdx) {
        auto* pGfx = GetUI();
        if (!pGfx)
          return;
        const auto& names = volum::custom::MockCustomAmps();
        const std::string nm =
          (customIdx >= 0 && customIdx < (int)names.size()) ? names[(size_t)customIdx] : std::string();
        // Planned before the delete, while the amp still exists to be described,
        // and applied after it so the rig lands on content that is really there.
        const std::string deleteId = volum::custom::CustomAmpIdAt(customIdx);
        const std::string confirmBody = _VolumPlanLibraryDelete(volum::rig::LibraryKind::CustomAmp, deleteId, nm);
        auto doDelete = [this, customIdx, deleteId]() {
          // Re-resolve by id at confirm time, the way the Manage panel already
          // does. The row index was captured before the dialog opened, and another
          // editor deleting an earlier row in the meantime shifts everything below
          // it - so a confirm that named one amp deleted its neighbour.
          const int target =
            volum::ResolveConfirmRowIndex(deleteId, customIdx, volum::custom::CustomAmpIndexById(deleteId));
          if (target < 0)
            return; // already gone; the confirm describes something that no longer exists
          volum::custom::RemoveCustomAmp(target);
          // The sidebar has nowhere to show a message, unlike the Manage panel. At
          // least record it, so a library that refused the write is diagnosable from
          // volum.log instead of only visible as an amp that comes back on relaunch.
          if (volum::custom::Store().TakeWriteFailure())
          {
            VOLUM_LOG("library", "custom amp deleted in the UI but the library write failed");
            if (auto* gfx = GetUI())
              _ShowMessageBox(
                gfx, "Your library could not be saved - this change will be lost.", "VoLum", EMsgBoxType::kMB_OK);
          }
          auto* pGfx2 = GetUI();
          if (!pGfx2)
            return;
          if (auto* al = pGfx2->GetControlWithTag(kCtrlTagVoLumAmpList))
          {
            auto* list = al->As<VoLumAmpListControl>();
            list->SetCustomAmps(volum::custom::MockCustomAmps(), volum::custom::MockCustomAmpArts());
            list->SetCustomSelected(-1);
          }
          // The deleted amp may have been the focused main and/or the dual SUPPORT
          // partner. Keep the row-index caches valid before the repair runs, since
          // the repair reads them (and the rows below the deleted one shifted up).
          if (mVolumCustomMainIdx == target)
          {
            mVolumCustomMainIdx = -1;
            mVolumCustomMainId.clear();
          }
          else if (mVolumCustomMainIdx > target)
            --mVolumCustomMainIdx;
          if (mVolumCustomSupportIdx == target)
            mVolumCustomSupportIdx = -1;
          else if (mVolumCustomSupportIdx > target)
            --mVolumCustomSupportIdx;
          // Move the sounding rig off the deleted capture: MAIN reverts to the
          // sidebar factory amp as if clicked (which reloads the model and rebuilds
          // the hero/name/cab chrome), SUPPORT drops. Doing this by hand here was
          // the delete-while-playing bug - the chrome changed and the audio thread
          // kept the dead capture.
          _VolumApplyPendingRigRepair();
          _VolumSyncPresetOwner();
          _VolumRefreshPresetBar();
        };
        if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumConfirm))
          dlg->As<VoLumConfirmDialogControl>()->Show("Delete?", confirmBody, doDelete);
        else
          doDelete();
      });
  }
  const IRECT speakerArea(388, 288, 888, 323);
  pGraphics->AttachControl(
    new VoLumSpeakerRowControl(
      speakerArea,
      [this](int speakerIdx) {
        // Custom amp focused (MAIN or the custom SUPPORT partner): the cab row
        // is display-only. Switching cabs just retargets that lane's channel
        // stepper (no model load).
        const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
        const int customLane = supportFocus ? mVolumCustomSupportIdx : mVolumCustomMainIdx;
        // Picking any baked cab retires the focused lane's active Custom IR: the
        // two cab sources are mutually exclusive. Without this the IR keeps forcing
        // the amp to DIRECT/No-Cab on the next reconcile, so the chosen cab looked
        // like it was never remembered (item: custom amp forgets its speaker).
        const std::string& laneIrId =
          supportFocus ? _VolumActiveScene().supportActiveIrId : _VolumActiveScene().activeIrId;
        if (!laneIrId.empty())
        {
          // Only wait for a capture that is actually coming. An active IR already
          // holds the lane on DIRECT, so picking No Cab reuses the live capture and
          // nothing gets staged - deferring there would hold the IR for the whole
          // bounded wait and make the switch feel stuck.
          const int newSlot = (speakerIdx == 0) ? volum::custom::kDirectSlot : (speakerIdx - 1);
          const bool captureChanges =
            customLane >= 0
              ? newSlot
                  != (supportFocus ? mVolumCustomSupportSlot
                                   : ((mVolumSpeakerIdx == 0) ? volum::custom::kDirectSlot : (mVolumSpeakerIdx - 1)))
              : speakerIdx != (supportFocus ? GetParam(kSupportSpeakerIdx)->Int() : mVolumSpeakerIdx);
          _VolumClearIR(supportFocus, /*deferToCabSwap=*/captureChanges);
        }
        if (customLane >= 0)
        {
          // Channel-first: the row only enables cabs that carry the current gain
          // stage, so a cab pick keeps the channel and just retargets the slot.
          // _VolumApplyCustomMainCabs re-gates the row/stepper and stages the .nam.
          const int slot = (speakerIdx == 0) ? volum::custom::kDirectSlot : (speakerIdx - 1);
          if (supportFocus)
            mVolumCustomSupportSlot = slot;
          else
            mVolumSpeakerIdx = speakerIdx; // gain stage (channelIdx) unchanged
          _VolumApplyCustomMainCabs(customLane, supportFocus);
          mVolumSettingsDirty = true;
          _VolumMarkPresetDirty();
          return;
        }
        // Per-amp cab: when SUPPORT lane is focused while Dual Amp is on, the speaker
        // row drives the support lane's cab; otherwise it drives the MAIN lane.
        if (GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport)
        {
          GetParam(kSupportSpeakerIdx)->Set(speakerIdx);
          SendParameterValueFromDelegate(kSupportSpeakerIdx, GetParam(kSupportSpeakerIdx)->GetNormalized(), true);
          mVolumSettingsDirty = true;
          _VolumRefreshSupportChannels();
          mVolumSupportNeedsLoad.store(true);
        }
        else
        {
          mVolumSpeakerIdx = speakerIdx;
          mVolumAmpSettings[mVolumAmpIdx].speakerIdx = speakerIdx;
          mVolumSettingsDirty = true;
          _VolumRefreshChannels();
          mVolumNeedsLoad.store(true);
        }
        _VolumMarkPresetDirty();
      }),
    kCtrlTagVoLumSpeakerRow);

  // F7: the speaker row's IR button opens the anchored Custom IR cab dropdown.
  if (auto* spkCtrl = pGraphics->GetControlWithTag(kCtrlTagVoLumSpeakerRow))
    spkCtrl->As<VoLumSpeakerRowControl>()->SetIrMenuCallback([this](const IRECT& anchor) {
      auto* pGfx = GetUI();
      if (!pGfx)
        return;
      auto* raw = pGfx->GetControlWithTag(kCtrlTagVoLumIrMenu);
      if (!raw)
        return;
      if (!raw->IsHidden())
      {
        raw->Hide(true);
        return;
      }
      auto* menu = raw->As<VoLumListMenuControl>();
      const auto& irs = volum::custom::MockIRLibrary();
      // Rows: each custom IR + a single "Manage custom IRs..." entry. Switching
      // back to a baked cab/DIRECT in the speaker row clears any custom IR, so
      // there is no explicit "no IR" row.
      std::vector<VoLumListMenuControl::Row> rows;
      for (int i = 0; i < (int)irs.size(); i++)
        rows.push_back({irs[(size_t)i], i, false, false});
      rows.push_back({"Manage custom IRs...", VoLumListMenuControl::kManage, true, false});

      const float w = 230.f;
      const auto bounds = pGfx->GetBounds();
      const float top = anchor.B + 4.f;
      const float h = std::min(VoLumListMenuControl::MenuHeight(rows.size()), std::max(110.f, bounds.B - top - 8.f));
      float l = anchor.L;
      if (l + w > bounds.R - 4.f)
        l = bounds.R - 4.f - w;
      menu->SetMenuRect(IRECT(l, top, l + w, top + h));
      // Highlight the focused lane's active IR from its scene id (the shared row
      // chip can lag behind the actual lane state, so trust the scene).
      int selectedIr = VoLumListMenuControl::kNone;
      const std::string& laneIrId =
        _VolumSupportFocused() ? _VolumActiveScene().supportActiveIrId : _VolumActiveScene().activeIrId;
      if (!laneIrId.empty())
      {
        const int idx = volum::custom::IRIndexById(laneIrId);
        if (idx >= 0 && idx < (int)irs.size())
          selectedIr = idx;
      }
      menu->SetRows(rows, selectedIr);
      menu->Hide(false);
    });
  auto* triptych =
    new VoLumTriptychControl(IRECT(9, 329, 799, 570), [this](EVoLumSection sec) { _SwitchVoLumKeyboardSection(sec); });
  pGraphics->AttachControl(triptych, kCtrlTagVoLumTriptych);
  const IRECT heroArea(10, 155, 376, 325);
  auto* hero = new VoLumHeroImageControl(
    heroArea,
    [this](bool supportFocused) {
      mVolumDualAmpFocusedSupport = supportFocused;
      // Before the cab row is reconciled, not after: focusing a SUPPORT lane with no
      // amp would otherwise point the row at a lane that does not exist.
      _VolumClampSupportFocus();
      mVolumExpandedSection = EVoLumSection::AMP;
      mVolumFocusedEffect = EVoLumEffectFocus::AMP;
      _VolumApplyFocusedLaneCabs();
      _UpdateVoLumLayout();
      _UpdateVoLumKeyboardFocusHint();
    },
    [this](const IRECT& anchor) {
      // Only allow the picker when Dual Amp is on; mono mode shouldn't surface a Support amp menu.
      if (GetParam(kDualAmpActive)->Bool())
        _VolumShowSupportAmpMenu(anchor);
    },
    // DUAL chip â€” toggle the global Dual Amp parameter through the shared funnel
    // (host notify + OnParamChange + mark dirty), then refresh the focus hint.
    [this]() {
      _VolumUserToggleParam(kDualAmpActive);
      _UpdateVoLumKeyboardFocusHint();
    },
    // Dismiss the support-amp dropdown when the user clicks elsewhere on the hero (e.g. on
    // the MAIN panel) so the menu doesn't stay floating after a focus change.
    [this]() { _VolumHideSupportAmpMenu(); },
    // Picker visibility check â€” lets the hero treat any support-panel click as "close" while
    // the menu is open, regardless of focus state.
    [this]() {
      if (auto* pGfx = GetUI())
        if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumSupportAmpMenu))
          return !menu->IsHidden();
      return false;
    });
  pGraphics->AttachControl(hero, kCtrlTagVoLumHeroImage);

  // PAN knobs live in the bottom-right of each lane's hero panel. Visibility is toggled in
  // _VolumApplyDualAmpFocus â€” mono mode hides both. They use volumPanKnobStyle which has a
  // transparent background so the knob blends into the hero art instead of punching a square
  // dark patch through it.
  pGraphics->AttachControl(
    new VoLumPanKnobControl(hero->GetMainPanKnobSlot(), kMainAmpPan, volumPanKnobStyle), -1, "MAIN_PAN_KNOB");
  pGraphics->AttachControl(
    new VoLumPanKnobControl(hero->GetSupportPanKnobSlot(), kSupportAmpPan, volumPanKnobStyleSupport), -1,
    "SUPPORT_PAN_KNOB");
  pGraphics->AttachControl(new VoLumSupportPolarityControl(
                             hero->GetSupportPolarityToggleSlot(), [this]() { return mSupportPolarityInvert.load(); },
                             [this]() {
                               const bool next = !mSupportPolarityInvert.load();
                               mSupportPolarityInvert.store(next);
                               // Active scene, not mVolumAmpSettings[mVolumAmpIdx]: while a custom
                               // MAIN is focused that index still names the parked factory amp, so
                               // writing it there handed the factory amp a polarity it never had.
                               _VolumActiveScene().supportPolarityInvert = next;
                               mVolumSettingsDirty = true;
                               _VolumMarkPresetDirty();
                               if (auto* pGfx = GetUI())
                                 pGfx->SetAllControlsDirty();
                             }),
                           -1, "SUPPORT_POLARITY_TOGGLE");

  auto onPedalClick = [this](VoLumPedalCardControl* card, bool isBypassClick) {
    const auto eff = card->GetEffect();
    if (isBypassClick)
    {
      const int paramIdx = volum::dial::kPower[volum::dial::Index(eff)];
      const double normalized = GetParam(paramIdx)->Bool() ? 0. : 1.;
      BeginInformHostOfParamChangeFromUI(paramIdx);
      SendParameterValueFromUI(paramIdx, normalized);
      EndInformHostOfParamChangeFromUI(paramIdx);
      if (auto* gfx = GetUI())
        gfx->ForControlWithParam(paramIdx, [normalized, paramIdx](IControl* pControl) {
          for (int v = 0; v < pControl->NVals(); ++v)
            if (pControl->GetParamIdx(v) == paramIdx)
              pControl->SetValueFromDelegate(normalized, v);
        });
    }
    else
    {
      mVolumFocusedEffect = eff;
      mVolumExpandedSection = volum::SectionForEffectFocus(eff);
      _UpdateVoLumKeyboardFocusHint();
    }
    _UpdateVoLumLayout();
  };
  volum::dial::AttachMixer(pGraphics, volumKnobStyle, onPedalClick);
  pGraphics->AttachControl(new VoLumSubRowTextControl(IRECT(24, 292, 362, 320)), kCtrlTagVoLumSubRowText);
  const auto drawKnobCol = [&](int slot, const char* label, int paramId, const char* suffix, const char* group) {
    const float cx = 430.f + (slot - 1) * 83.f;
    pGraphics->AttachControl(new VoLumKnobLabelControl(IRECT(cx - 40, 192, cx + 40, 211), label), -1, group);
    auto* knob =
      new VoLumDialKnobControl(IRECT(cx - 27, 211, cx + 27, 265), paramId, "", volumKnobStyle, knobBackgroundBitmap);
    pGraphics->AttachControl(knob, -1, group);
    knob->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == paramId);
    pGraphics->AttachControl(new VoLumParamValueControl(IRECT(cx - 38, 267, cx + 38, 286), paramId, suffix), -1, group);
  };
  pGraphics->AttachControl(new VoLumKnobLabelControl(IRECT(390, 159, 420, 189), "CH"));
  const IRECT channelRect(420, 161, 588, 188);
  {
    auto* channelStep = new VoLumChannelStepControl(channelRect, [this](int newIdx) {
      // When a custom MAIN amp is focused, the stepper lists the amp-WIDE gain
      // stages (channel-first). Selecting a channel snaps the cab to one that
      // carries it (No Cab last resort) and stages the .nam via the shared path.
      const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
      if (mVolumCustomMainIdx >= 0 && !supportFocus)
      {
        const auto amp = volum::custom::CustomAmpAt(mVolumCustomMainIdx);
        const auto chans = volum::custom::AssignedChannels(amp);
        // Clear an orphaned IR before the channel resolves to a non-DIRECT stage.
        if (newIdx >= 0 && newIdx < (int)chans.size() && !_VolumActiveScene().activeIrId.empty()
            && !volum::custom::ChannelHasDirect(amp, chans[(size_t)newIdx]))
          _VolumClearIR(false, /*deferToCabSwap=*/true); // the new channel's capture is about to load
        mVolumChannelIdx = std::clamp(newIdx, 0, std::max(0, (int)chans.size() - 1));
        _VolumApplyCustomMainCabs(mVolumCustomMainIdx, false);
        mVolumSettingsDirty = true;
        _VolumMarkPresetDirty();
        return;
      }
      mVolumChannelIdx = newIdx;
      mVolumAmpSettings[mVolumAmpIdx].channelIdx = newIdx;
      mVolumSettingsDirty = true;
      mVolumNeedsLoad.store(true);
      _VolumMarkPresetDirty();
    });
    channelStep->SetChannels(mVolumChannelLabels, mVolumChannelIdx);
    pGraphics->AttachControl(channelStep, kCtrlTagVoLumChannelStep, "AMP_KNOBS");
  }
  drawKnobCol(1, "INPUT", kInputLevel, "dB", "AMP_KNOBS");
  drawKnobCol(2, "GATE", kNoiseGateThreshold, "dB", "AMP_KNOBS");
  drawKnobCol(3, "BASS", kToneBass, "", "AMP_KNOBS");
  drawKnobCol(4, "MID", kToneMid, "", "AMP_KNOBS");
  drawKnobCol(5, "TREBLE", kToneTreble, "", "AMP_KNOBS");
  drawKnobCol(6, "OUTPUT", kOutputLevel, "dB", "AMP_KNOBS");
  {
    auto* supChannelStep = new VoLumChannelStepControl(channelRect, [this](int newIdx) {
      // Custom SUPPORT partner: the stepper lists the amp-WIDE gain stages
      // (channel-first). Selecting a channel snaps the cab to one that carries
      // it and stages the .nam via the shared path. The custom support loader
      // resolves from mVolumCustomSupportChannel, set inside _VolumApplyCustomMainCabs.
      if (mVolumCustomSupportIdx >= 0)
      {
        const auto amp = volum::custom::CustomAmpAt(mVolumCustomSupportIdx);
        const auto chans = volum::custom::AssignedChannels(amp);
        if (newIdx >= 0 && newIdx < (int)chans.size())
        {
          const int chosen = chans[(size_t)newIdx];
          if (!_VolumActiveScene().supportActiveIrId.empty() && !volum::custom::ChannelHasDirect(amp, chosen))
            _VolumClearIR(true, /*deferToCabSwap=*/true); // the new channel's capture is about to load
          mVolumCustomSupportChannel = chosen; // resolver keeps this channel
        }
        _VolumApplyCustomMainCabs(mVolumCustomSupportIdx, true);
        mVolumSupportNeedsLoad.store(true);
        mVolumSettingsDirty = true;
        _VolumMarkPresetDirty();
        return;
      }
      GetParam(kSupportChannelIdx)->Set(newIdx);
      SendParameterValueFromDelegate(kSupportChannelIdx, GetParam(kSupportChannelIdx)->GetNormalized(), true);
      mVolumSupportNeedsLoad.store(true);
      mVolumSettingsDirty = true;
      _VolumMarkPresetDirty();
    });
    supChannelStep->SetChannels(mVolumSupportChannelLabels, GetParam(kSupportChannelIdx)->Int());
    pGraphics->AttachControl(supChannelStep, kCtrlTagVoLumSupportChannelStep, "SUPPORT_AMP_KNOBS");
  }
  drawKnobCol(1, "INPUT", kSupportInputLevel, "dB", "SUPPORT_AMP_KNOBS");
  drawKnobCol(2, "GATE", kSupportNoiseGateThreshold, "dB", "SUPPORT_AMP_KNOBS");
  drawKnobCol(3, "BASS", kSupportToneBass, "", "SUPPORT_AMP_KNOBS");
  drawKnobCol(4, "MID", kSupportToneMid, "", "SUPPORT_AMP_KNOBS");
  drawKnobCol(5, "TREBLE", kSupportToneTreble, "", "SUPPORT_AMP_KNOBS");
  drawKnobCol(6, "OUTPUT", kSupportOutputLevel, "dB", "SUPPORT_AMP_KNOBS");
  pGraphics->AttachControl(
    new VoLumBuildInputControl(IRECT(9, 577, 144, 597), meterBackgroundBitmap, volumStyle), kCtrlTagInputMeter);
  pGraphics->AttachControl(
    new VoLumMasterFaderControl(volum::master_bay::BuildBayRect(890, 356, 568).As<IRECT>(), false),
    kCtrlTagVoLumMasterFader);
  const float ngX = 597, eqX = 765, toggleY = 158, switchW = 60, switchH = 34;
  // MAIN lane toggles (NOISE GATE / EQ bound to MAIN params)
  pGraphics->AttachControl(new NAMSwitchControl(IRECT(ngX, toggleY, ngX + switchW, toggleY + switchH), kNoiseGateActive,
                                                "", volumToggleStyle, switchHandleBitmap),
                           kCtrlTagVoLumNoiseGate, "MAIN_LANE_TOGGLES");
  pGraphics->AttachControl(
    new VoLumKnobLabelControl(
      IRECT(ngX + switchW + 4.f, toggleY, ngX + switchW + 90.f, toggleY + switchH), "NOISE GATE"),
    -1, "MAIN_LANE_TOGGLES");
  pGraphics->AttachControl(new NAMSwitchControl(IRECT(eqX, toggleY, eqX + switchW, toggleY + switchH), kEQActive, "",
                                                volumToggleStyle, switchHandleBitmap),
                           kCtrlTagVoLumEQ, "MAIN_LANE_TOGGLES");
  pGraphics->AttachControl(
    new VoLumKnobLabelControl(IRECT(eqX + switchW + 4.f, toggleY, eqX + switchW + 46.f, toggleY + switchH), "EQ"), -1,
    "MAIN_LANE_TOGGLES");

  // SUPPORT lane toggles (identical positions, bound to SUPPORT params).
  pGraphics->AttachControl(new NAMSwitchControl(IRECT(ngX, toggleY, ngX + switchW, toggleY + switchH),
                                                kSupportNoiseGateActive, "", volumToggleStyle, switchHandleBitmap),
                           -1, "SUPPORT_LANE_TOGGLES");
  pGraphics->AttachControl(
    new VoLumKnobLabelControl(
      IRECT(ngX + switchW + 4.f, toggleY, ngX + switchW + 90.f, toggleY + switchH), "NOISE GATE"),
    -1, "SUPPORT_LANE_TOGGLES");
  pGraphics->AttachControl(new NAMSwitchControl(IRECT(eqX, toggleY, eqX + switchW, toggleY + switchH), kSupportEQActive,
                                                "", volumToggleStyle, switchHandleBitmap),
                           -1, "SUPPORT_LANE_TOGGLES");
  pGraphics->AttachControl(
    new VoLumKnobLabelControl(IRECT(eqX + switchW + 4.f, toggleY, eqX + switchW + 46.f, toggleY + switchH), "EQ"), -1,
    "SUPPORT_LANE_TOGGLES");

  pGraphics->AttachControl(new VoLumFooterControl(IRECT(144, 575, 494, 599)), kCtrlTagVoLumFooter);
  pGraphics->AttachControl(new VoLumKeyboardHintControl(IRECT(494, 575, 881, 599)), kCtrlTagVoLumKeyboardHint);
  // The shelf and station preview paint above the amp bay but below all menus.
  pGraphics->AttachControl(scale, kCtrlTagVoLumAmpList);
  pGraphics->AttachControl(new VoLumListMenuControl(b), kCtrlTagVoLumDialMenu)->Hide(true);
  if (!mVolumLastLoadedFile.empty())
    pGraphics->GetControlWithTag(kCtrlTagVoLumFooter)->As<VoLumFooterControl>()->SetText(mVolumLastLoadedFile.c_str());

  pGraphics->AttachControl(new VoLumExactEntryControl(b, kInputLevel, "INPUT"), kCtrlTagVoLumExactEntry)->Hide(true);
  pGraphics->AttachControl(new VoLumPreCaptureMenuControl(b), kCtrlTagVoLumPreCaptureMenu)->Hide(true);
  // Dual-amp SUPPORT picker: scrollable list with "(none)" + factory amps.
  // Dual-amp SUPPORT picker: scrollable list with "(none)" + factory amps + a
  // "CUSTOM" group (shown only when custom amps exist). Picking a custom amp
  // makes it the support partner (display + session only). Custom rows are
  // offset by kVolumCustomSupportBase so the callback can tell them apart.
  {
    auto* supMenu = new VoLumListMenuControl(b);
    supMenu->SetCallback([this](int code) {
      if (code == VoLumListMenuControl::kNone)
        _VolumSetSupportAmp(-1);
      else if (code >= kVolumCustomSupportBase)
        _VolumSetSupportCustom(code - kVolumCustomSupportBase);
      else if (code >= 0 && code < volum::kAmpCount)
        _VolumSetSupportAmp(code);
    });
    pGraphics->AttachControl(supMenu, kCtrlTagVoLumSupportAmpMenu)->Hide(true);
  }

  // Lane belonging on the SUPPORT amp-row knobs is conveyed solely by the teal knob pointer
  // dot. Labels and value text stay bright/neutral so the row reads cleanly. Set once at attach
  // â€” SUPPORT_AMP_KNOBS is only ever visible while support is focused, so no retoggling.
  pGraphics->ForAllControlsFunc([](iplug::igraphics::IControl* c) {
    const char* g = c->GetGroup();
    if (!g || std::strcmp(g, "SUPPORT_AMP_KNOBS") != 0)
      return;
    if (auto* knob = dynamic_cast<NAMKnobControl*>(c))
      knob->SetStyle(volumKnobStyleSupport);
  });

  _UpdateVoLumLayout(pGraphics);

  // PLAY is a single opaque surface over BUILD. The compact top toolbar and
  // mode toggle are attached after it and deliberately remain reachable.
  pGraphics->AttachControl(
    new VoLumPlaySurfaceControl(
      b,
      [this](int slot, const volum::SoundChoice& sound) {
        if (VolumRecallSound(sound.ampId, sound.presetId))
        {
          mVolumLastRecalledPlaySlot = slot;
          _VolumRefreshPlaySurface();
        }
      },
      [this](int slot, const volum::SoundChoice& sound) { _VolumAssignPlaySound(slot, sound); },
      [this](int slot) { _VolumClearPlaySound(slot); },
      [this](const char* paramName) { _VolumTogglePlayBypass(paramName); },
      [this](int focus) { _VolumFocusBuildEffect(focus); }, [this]() { _VolumAddHeardPlaySound(); }),
    kCtrlTagVoLumPlaySurface);
  if (auto* surface = pGraphics->GetControlWithTag(kCtrlTagVoLumPlaySurface))
    surface->As<VoLumPlaySurfaceControl>()->SetReorderCallbacks(
      [this](int a, int b) { _VolumSwapPlaySounds(a, b); },
      [this](int from, int before) { _VolumInsertPlaySound(from, before); });
  // Compact PLAY Output Meter-Fader Bay (76x122): attached right above the PLAY
  // surface (flush with the SOUNDS rail right edge and matching the stompboard
  // height) and below all header/overlay controls so modals cover it cleanly.
  pGraphics->AttachControl(
    new VoLumMasterFaderControl(volum::master_bay::PlayBayRect(b.R, b.B - 130.f, b.B - 8.f).As<IRECT>(), true),
    kCtrlTagVoLumPlayMasterFader);

  auto* modeToggle = new VoLumModeToggleControl(IRECT(header.toggleL, header.inkT, header.toggleR, header.inkB),
                                                [this](volum::UiMode mode) { _VolumSetUiMode(mode); });
  modeToggle->SetMode(mVolumUiMode);
  pGraphics->AttachControl(modeToggle, kCtrlTagVoLumModeToggle);
  // PLAY hides the preset bar, so the tip has the header to the toggle's left.
  auto* buildTip = new VoLumBuildTipControl(
    IRECT(header.toggleL - 6.f - VoLumBuildTipControl::kWidth, header.inkT, header.toggleL - 6.f, header.inkB),
    [this]() { _VolumSetUiMode(volum::UiMode::Build); });
  pGraphics->AttachControl(buildTip, kCtrlTagVoLumBuildTip);
  buildTip->Hide(!volum::ShowBuildTip(mVolumUiMode, mVolumBuildTipSeen));

  // Toolbar buttons (top-right of main panel): Tuner | Metronome | Gear
  {
    const auto gearSVG = pGraphics->LoadSVG(GEAR_FN);
    const auto tunerSVG = pGraphics->LoadSVG(TUNER_FN);
    const auto metronomeSVG = pGraphics->LoadSVG(METRONOME_FN);
    const auto crossSVG = pGraphics->LoadSVG(CLOSE_BUTTON_FN);
    const auto backgroundBitmap = pGraphics->LoadBitmap(BACKGROUND_FN);
    const auto inputLevelBackgroundBitmap = pGraphics->LoadBitmap(INPUTLEVELBACKGROUND_FN);

    const IRECT gearArea(header.gearL, header.inkT, header.gearR, header.inkB);
    const IRECT metronomeArea(header.metroL, header.inkT, header.metroR, header.inkB);
    const IRECT tunerArea(header.tunerL, header.inkT, header.tunerR, header.inkB);

    // Tuner button
    auto* pPlugin = this;
    pGraphics->AttachControl(
      new NAMCircleButtonControl(tunerArea, [pPlugin](IControl*) { pPlugin->_ToggleVoLumTuner(); }, tunerSVG));

    // Metronome button
    pGraphics->AttachControl(
      new VoLumMetronomeButtonControl(
        metronomeArea, [pPlugin](IControl*) { pPlugin->_ToggleVoLumMetronomePanel(); }, metronomeSVG),
      kCtrlTagVoLumMetronomeButton);
    if (auto* btn = pGraphics->GetControlWithTag(kCtrlTagVoLumMetronomeButton))
      btn->As<VoLumMetronomeButtonControl>()->SetActive(mMetronomeDSP.IsActive());

    // Gear button
    pGraphics->AttachControl(new NAMCircleButtonControl(
      gearArea,
      [pGraphics, pPlugin](IControl* pCaller) {
        pPlugin->_VolumRefreshMidiSettingsChrome();
        for (int tag : kVoLumDropdownTags)
          if (auto* c = pGraphics->GetControlWithTag(tag))
            c->Hide(true);
        if (auto* surface = pGraphics->GetControlWithTag(kCtrlTagVoLumPlaySurface))
          surface->As<VoLumPlaySurfaceControl>()->ClosePicker();
        pGraphics->GetControlWithTag(kCtrlTagSettingsBox)->As<NAMSettingsPageControl>()->HideAnimated(false);
      },
      gearSVG));
    pGraphics
      ->AttachControl(
        new VoLumUpdateBadgeControl(IRECT(gearArea.R - 5.f, gearArea.T - 1.f, gearArea.R + 2.f, gearArea.T + 6.f)),
        kCtrlTagVoLumUpdateBadge)
      ->Hide(true);

    auto* settingsPage = new NAMSettingsPageControl(b, backgroundBitmap, inputLevelBackgroundBitmap, switchHandleBitmap,
                                                    crossSVG, volumSettingsStyle, volumSettingsRadioStyle);

    auto* tunerCtrl = new VoLumTunerControl(b);
    tunerCtrl->SetDismissAction([pPlugin]() { pPlugin->mTunerDSP.SetActive(false); });

    // F5 preset bar â€” centred in the top header band, above the AMP/triptych
    // column. Clicking opens the anchored preset dropdown; < > cycle presets.
    {
      const IRECT presetBarArea(header.presetL, header.inkT, header.presetR, header.inkB);
      pGraphics->AttachControl(
        new VoLumPresetBarControl(presetBarArea, [pPlugin]() { pPlugin->_VolumShowPresetMenu(); }),
        kCtrlTagVoLumPresetBar);
      if (auto* pb = pGraphics->GetControlWithTag(kCtrlTagVoLumPresetBar))
      {
        auto* bar = pb->As<VoLumPresetBarControl>();
        bar->SetRecallCallback([pPlugin](int index) { pPlugin->_VolumRecallPreset(index); });
        pPlugin->_VolumRefreshPresetBar();
      }
    }

    // F5: preset dropdown (anchored under the preset bar). Picking recalls;
    // "Manage presets..." opens the shared Manage panel.
    {
      auto* presetMenu = new VoLumListMenuControl(b);
      presetMenu->SetCallback([pPlugin](int code) {
        auto* pGfx = pPlugin->GetUI();
        if (!pGfx)
          return;
        if (code == VoLumListMenuControl::kManage)
        {
          if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
            ov->As<VoLumCustomOverlayControl>()->ShowManage(VoLumCustomOverlayControl::ManageKind::Presets,
                                                            pPlugin->mVolumAmpIdx, pPlugin->_VolumMainAmpDisplayName());
          return;
        }
        if (code == VoLumListMenuControl::kDefault)
        {
          pPlugin->_VolumResetAmpToFactory();
          return;
        }
        if (code == VoLumListMenuControl::kOverwrite)
        {
          auto* bar = pGfx->GetControlWithTag(kCtrlTagVoLumPresetBar);
          if (!bar)
            return;
          auto* presetBar = bar->As<VoLumPresetBarControl>();
          const int idx = presetBar->ActiveIndex();
          if (idx < 0 || presetBar->IsFactoryActive())
            return;
          const std::string name = presetBar->ActiveName();
          const int userIdx = idx - static_cast<int>(pPlugin->_VolumFocusedFactoryPresets().size());
          auto doOverwrite = [pPlugin, userIdx]() { pPlugin->_VolumOverwritePreset(userIdx, -1); };
          if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumConfirm))
            dlg->As<VoLumConfirmDialogControl>()->Show("Are you sure?",
                                                       "Overwrite preset \"" + name + "\" with the current settings?",
                                                       doOverwrite, "Overwrite");
          else
            doOverwrite();
          return;
        }
        if (code == VoLumListMenuControl::kSaveAsNew)
        {
          pPlugin->_VolumPromptSaveAs();
          return;
        }
        // Name the owner for the bounds check, not only inside _VolumRecallPreset:
        // validating a row against one instance's bank while recalling it from
        // another's is how a stale index recalls the wrong preset. The menu's rows
        // are this amp's Factory rows plus the User bank, so the bound has to count
        // both the way _VolumRecallPreset splits them.
        const auto presets = volum::custom::PresetsForOwner(pPlugin->_VolumClaimPresetOps());
        const int factoryCount = static_cast<int>(pPlugin->_VolumFocusedFactoryPresets().size());
        if (code >= 0 && code < static_cast<int>(presets.size()) + factoryCount)
          pPlugin->_VolumRecallPreset(code); // apply settings + drive the bar
      });
      pGraphics->AttachControl(presetMenu, kCtrlTagVoLumPresetMenu)->Hide(true);
    }

    // F7: Custom IR cab dropdown (anchored under the speaker-row IR button).
    {
      auto* irMenu = new VoLumListMenuControl(b);
      irMenu->SetCallback([pPlugin](int code) {
        auto* pGfx = pPlugin->GetUI();
        if (!pGfx)
          return;
        if (code == VoLumListMenuControl::kManage)
        {
          if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
            ov->As<VoLumCustomOverlayControl>()->ShowManage(VoLumCustomOverlayControl::ManageKind::IR);
          return;
        }
        const auto& irs = volum::custom::MockIRLibrary();
        const bool support = pPlugin->_VolumSupportFocused();
        if (code >= 0 && code < (int)irs.size())
          pPlugin->_VolumSelectIR(code, support); // stage IR into the focused lane + enable + persist
        else if (code == VoLumListMenuControl::kNone)
          pPlugin->_VolumClearIR(support); // back to baked cab
      });
      pGraphics->AttachControl(irMenu, kCtrlTagVoLumIrMenu)->Hide(true);
    }

    // Full-window overlays attach after BUILD chrome so they cover the preset bar
    // and every anchored dropdown (iPlug attach order is z-order).
    pGraphics->AttachControl(settingsPage, kCtrlTagSettingsBox)->Hide(true);
    // Children exist only after AttachControl â†’ OnAttached. Setting these
    // earlier left mAssign / mCallback null, so Add Sound and All did nothing.
    settingsPage->SetMidiCallbacks([pPlugin](int channel) { pPlugin->_VolumSetMidiChannel(channel); },
                                   [pPlugin](int cc) { pPlugin->_VolumSetMidiRecallCc(cc); });
    // Same two plugin methods the PLAY rail's Add/Clear call, so the MIDI tab and
    // PLAY are two views of one midiSoundMap rather than two stores.
    settingsPage->SetMidiSoundMapCallbacks(
      [pPlugin](int slot, const volum::SoundChoice& sound) { pPlugin->_VolumAssignPlaySound(slot, sound); },
      [pPlugin](int slot) { pPlugin->_VolumClearPlaySound(slot); });
    // A footswitch drag onto a free program moves, onto a taken one swaps; both
    // are SwapMidiSoundSlots. There is no insert: switch positions are the numbers.
    settingsPage->SetMidiSoundMapSwap([pPlugin](int a, int b) { pPlugin->_VolumSwapPlaySounds(a, b); });
    settingsPage->SetMidiPickerGroups(&pPlugin->mVolumPlayPickerGroups);
    pPlugin->_VolumRefreshMidiSettingsChrome();

    // Pack sits above Settings and below Manage / confirm / name / tuner /
    // metronome. Attach order is z-order; this matches volum::ui::kOverlayAttachNeedles.
    {
      auto* pack = new VoLumPackOverlayControl(b);
      pack->SetCallbacks([this](const volum::pack::ExportSelection& sel) { return _VolumExportPack(sel); },
                         [this]() { return _VolumPickPack(); },
                         [this, pack](volum::pack::ImportVerb verb, bool alsoSettings) {
                           return _VolumImportPack(pack->OpenedPack(), verb, alsoSettings);
                         });
#if defined(APP_API)
      pack->SetStandalone(true);
#endif
      pGraphics->AttachControl(pack, kCtrlTagVoLumPackOverlay)->Hide(true);
      settingsPage->SetPackCallbacks(
        [this, pack]() {
          pack->SetSoundingIds(_VolumSoundingLibraryIds());
          pack->ShowExport();
        },
        [this, pack]() {
          pack->SetSoundingIds(_VolumSoundingLibraryIds());
          pack->ShowImport();
        });
    }

    // Manage + Builder overlay (on top of everything; hidden until invoked).
    {
      auto* overlay = new VoLumCustomOverlayControl(b);
      overlay->SetCallbacks(
        // custom amp saved from the builder -> add to the live session list,
        // refresh the sidebar, and select the new amp (mock; no disk).
        [pPlugin](const volum::custom::CustomAmp& ampIn, int editIdxIn) -> std::string {
          // editIdx >= 0 -> the user edited an existing amp: mutate that entry
          // in place so we don't spawn a duplicate. Otherwise append a new one.
          auto& store = volum::content::GlobalContentStore();
          volum::custom::CustomAmp amp = ampIn;

          // Re-resolve the target by identity rather than trusting the list
          // position captured when the builder opened. The library is
          // process-global: a second plugin editor can delete an amp that sits
          // before this one while the builder is still up, after which the stale
          // index names a *different* amp - and UpdateCustomAmp adopts the id at
          // that index, so the draft would silently replace someone else's amp.
          int editIdx = editIdxIn;
          if (editIdx >= 0 && !ampIn.id.empty())
          {
            editIdx = volum::custom::CustomAmpIndexById(ampIn.id);
            if (editIdx < 0)
              return "Save failed: this amp is no longer in your library";
          }
          // F6 import: copy and parse every capture before mutating the registry.
          // A failed copy/parser check rolls back all files created by this Save
          // and returns an error to the still-open builder.
          std::string ampId = (editIdx >= 0) ? volum::custom::CustomAmpIdAt(editIdx) : std::string();
          if (ampId.empty())
          {
            amp.id = volum::content::MintId(store.reg(), "amp");
            ampId = amp.id;
          }
          auto prepared = volum::content::PrepareCustomNamImport(
            store, amp, ampId, [](const std::filesystem::path& path) -> std::string {
              try
              {
                nam::dspData config;
                auto model = nam::get_dsp(path, config);
                return model ? std::string() : std::string("NAM parser returned no model");
              }
              catch (const std::exception& e)
              {
                return e.what();
              }
            });
          if (!prepared)
            return "Save failed: " + prepared.error;
          amp = std::move(prepared.amp);

          const int idx =
            (editIdx >= 0) ? volum::custom::UpdateCustomAmp(editIdx, amp) : volum::custom::AddCustomAmp(amp);
          if (idx < 0)
          {
            for (const auto& rel : prepared.copiedPaths)
              store.RemoveStoredFile(rel);
            return "Save failed: the custom amp registry could not be updated";
          }
          auto* pGfx = pPlugin->GetUI();
          if (!pGfx)
            return {};
          const auto& amps = volum::custom::MockCustomAmps();
          if (auto* al = pGfx->GetControlWithTag(kCtrlTagVoLumAmpList))
            al->As<VoLumAmpListControl>()->SetCustomAmps(amps, volum::custom::MockCustomAmpArts());
          // Full refresh (hero art/name + cabinet row + sidebar highlight) so a
          // renamed amp / re-mapped cabs show immediately - and an edit lands on
          // the same entry instead of a stray duplicate.
          if (idx >= 0 && idx < (int)amps.size())
            pPlugin->_VolumSelectCustomAmp(idx);
          return {};
        },
        // Manage panel mutated (preset/IR/pedal CRUD) -> recover the live cab if
        // the active custom IR was just deleted, then re-sync the header strip
        // for the currently focused amp (factory or custom).
        [pPlugin]() {
          // Auto-normalize any freshly-imported IR (uncalibrated) so it lands at
          // stock-cab level immediately, then re-push the active IR's shaping to
          // both lanes so a live trim/cut edit in the panel is heard at once.
          pPlugin->_VolumMigrateIrTrims();
          pPlugin->_VolumReconcileActiveIr();
          pPlugin->_VolumPushIrShaping(false);
          pPlugin->_VolumPushIrShaping(true);
          pPlugin->_VolumRefreshPresetBar();
        });
      // F5 preset capture: save-as / overwrite snapshot the live scene. Manage edits
      // the bank only; no PLAY switch moves.
      overlay->SetPresetCallbacks([pPlugin](const std::string& name) { return pPlugin->_VolumSavePresetAs(name, -1); },
                                  [pPlugin](int index) { pPlugin->_VolumOverwritePreset(index, -1); },
                                  [pPlugin]() { return pPlugin->_VolumClaimPresetOps(); });
      // Deleting an IR, pedal or preset this instance is playing has to move the
      // sounding rig, not only the library row.
      overlay->SetRigRepairCallbacks(
        [pPlugin](volum::rig::LibraryKind kind, const std::string& id, const std::string& name) {
          return pPlugin->_VolumPlanLibraryDelete(kind, id, name);
        },
        [pPlugin]() { pPlugin->_VolumApplyPendingRigRepair(); });
      // Manage-panel destructive actions (delete / overwrite) go through the
      // shared confirm modal.
      overlay->SetConfirmCallback(
        [pPlugin](const std::string& msg, std::function<void()> onConfirm, const std::string& confirmLabel) {
          if (auto* pGfx = pPlugin->GetUI())
            if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumConfirm))
              dlg->As<VoLumConfirmDialogControl>()->Show("Are you sure?", msg, std::move(onConfirm), confirmLabel);
        });
      overlay->SetNamePromptCallback(
        [pPlugin](const std::string& title, const std::string& msg, const std::string& seed, std::size_t maxLen,
                  const std::string& confirmLabel, std::function<void(const std::string&)> onName,
                  std::function<void()> onCancel) {
          if (auto* pGfx = pPlugin->GetUI())
            if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumNameDialog))
              dlg->As<VoLumNameDialogControl>()->ShowName(
                title, msg, seed, maxLen, confirmLabel, std::move(onName), std::move(onCancel));
        });
      // Double-clicking a Manage row performs its primary action (mock):
      //   preset -> recall onto the header bar; IR -> use on the focused cab;
      //   pedal  -> load into the originating PRE NAM slot (backend wires DSP).
      overlay->SetPrimaryActionCallback(
        [pPlugin](VoLumCustomOverlayControl::ManageKind kind, int ampIdx, int pedalSlot, int index) {
          auto* pGfx = pPlugin->GetUI();
          if (!pGfx)
            return;
          using MK = VoLumCustomOverlayControl::ManageKind;
          if (kind == MK::Presets)
          {
            // The bounds check below reads the owner-keyed bank, so ask for this
            // instance's key rather than trusting the ambient one.
            const auto presets = volum::custom::PresetsForOwner(pPlugin->_VolumClaimPresetOps());
            if (index >= 0 && index < (int)presets.size())
              pPlugin->_VolumRecallUserPreset(index); // Manage contains User rows only
          }
          else if (kind == MK::IR)
          {
            const auto& irs = volum::custom::MockIRLibrary();
            if (index >= 0 && index < (int)irs.size())
              pPlugin->_VolumSelectIR(index, pPlugin->_VolumSupportFocused()); // DIRECT + convolve + persist + dirty
          }
          else // Pedals: load the imported capture into its originating PRE slot
          {
            const int legacy = volum::custom::PedalLegacyIndexAt(index);
            if (pedalSlot >= 0 && legacy >= volum::content::kCustomPedalIndexBase)
              pPlugin->_VolumSetPreNamCapture(pedalSlot, legacy); // stages the .nam + marks dirty
          }
        });
      pGraphics->AttachControl(overlay, kCtrlTagVoLumCustomOverlay)->Hide(true);

      // Shared "Are you sure?" modal, attached above the overlay.
      pGraphics->AttachControl(new VoLumConfirmDialogControl(b), kCtrlTagVoLumConfirm)->Hide(true);
      auto* nameScrim = new VoLumNameDialogScrimControl(b);
      pGraphics->AttachControl(nameScrim)->Hide(true);
      auto* nameDlg = new VoLumNameDialogControl(b);
      nameDlg->SetScrim(nameScrim);
      pGraphics->AttachControl(nameDlg, kCtrlTagVoLumNameDialog)->Hide(true);
      auto* tunerScrim = new VoLumTunerScrimControl(b);
      tunerCtrl->SetScrim(tunerScrim);
      pGraphics->AttachControl(tunerScrim)->Hide(true);
      pGraphics->AttachControl(tunerCtrl, kCtrlTagVoLumTuner)->Hide(true);
    }

    // Metronome config overlay
    {
      auto* metCtrl = new VoLumMetronomeControl(b);
      metCtrl->mOnActiveChanged = [pPlugin](bool active) {
        pPlugin->mMetronomeDSP.SetActive(active);
        if (auto* btn = pPlugin->GetUI()->GetControlWithTag(kCtrlTagVoLumMetronomeButton))
          btn->As<VoLumMetronomeButtonControl>()->SetActive(active);
      };
      metCtrl->mOnBPMChanged = [pPlugin](float bpm) { pPlugin->mMetronomeDSP.SetBPM(bpm); };
      metCtrl->mOnVolumeChanged = [pPlugin](float vol) { pPlugin->mMetronomeDSP.SetVolume(vol); };
      metCtrl->mOnTimeSigChanged = [pPlugin](volum::MetronomeTimeSig sig) { pPlugin->mMetronomeDSP.SetTimeSig(sig); };
      pGraphics->AttachControl(metCtrl, kCtrlTagVoLumMetronome)->Hide(true);
    }
  }

#if defined(APP_API) && VOLUM_OPEN_SETTINGS_AT_LAUNCH
  if (auto* settings = pGraphics->GetControlWithTag(kCtrlTagSettingsBox))
    settings->As<NAMSettingsPageControl>()->HideAnimated(false);
#endif

  // Selection state (sidebar, cab row, IR chip, channel stepper, hero) is not
  // applied here. OnUIOpen calls _VolumSyncUiFromState once the whole editor
  // exists, which re-derives all of it from backend state through the shared
  // planner. Setting a partial selection here is what used to leave a lane with
  // an active custom IR reading as "No Cab".

  _SyncVoLumExactEntry();
  if (auto* surface = pGraphics->GetControlWithTag(kCtrlTagVoLumPlaySurface))
    surface->Hide(mVolumUiMode != volum::UiMode::Play);
  if (auto* playMaster = pGraphics->GetControlWithTag(kCtrlTagVoLumPlayMasterFader))
    playMaster->Hide(mVolumUiMode != volum::UiMode::Play);
  if (auto* plate = pGraphics->GetControlWithTag(kCtrlTagVoLumHeaderPlate))
    plate->Hide(mVolumUiMode == volum::UiMode::Play);
  if (auto* preset = pGraphics->GetControlWithTag(kCtrlTagVoLumPresetBar))
    preset->Hide(mVolumUiMode == volum::UiMode::Play);
  if (mVolumUiMode == volum::UiMode::Play)
    _VolumRefreshPlaySurface();
  pGraphics->SetAllControlsDirty();

  // Keyboard: keep the original arrows, add a shallow PRE/AMP/POST focus layer.
  pGraphics->SetKeyHandlerFunc([this](const IKeyPress& key, bool isUp) {
    if (auto* ui = GetUI())
      if (auto* entry = ui->GetControlWithTag(kCtrlTagVoLumExactEntry))
        if (entry->As<VoLumExactEntryControl>()->TakeCompletion() && !isUp && key.VK == kVK_RETURN)
          return true;
    if (isUp)
      return false;
    // PLAY swallows digits, S, Space, Backspace and Enter below; a name being typed
    // into the Save dialog needs every one of them.
    bool nameDialogOpen = false;
    if (auto* pGfx = GetUI())
      if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumNameDialog))
        nameDialogOpen = !dlg->IsHidden();
    if (volum::keyboard::IsUiModeToggleKey(key.VK, key.C, key.A) && !nameDialogOpen)
    {
      bool overlayOpen = false;
      if (auto* pGfx = GetUI())
      {
        auto isOpen = [&](int tag) {
          auto* c = pGfx->GetControlWithTag(tag);
          return c && !c->IsHidden();
        };
        overlayOpen =
          volum::ui::AnyOverlayOpen({kCtrlTagSettingsBox, kCtrlTagVoLumPackOverlay, kCtrlTagVoLumCustomOverlay,
                                     kCtrlTagVoLumConfirm, kCtrlTagVoLumTuner, kCtrlTagVoLumMetronome},
                                    isOpen)
          || volum::ui::AnyTagOpen(kVoLumDropdownTags, isOpen);
      }
      if (!overlayOpen)
      {
        _VolumSetUiMode(mVolumUiMode == volum::UiMode::Play ? volum::UiMode::Build : volum::UiMode::Play);
        return true;
      }
    }
    if (mVolumUiMode == volum::UiMode::Play && !nameDialogOpen)
    {
      bool overlayOpen = false;
      if (auto* pGfx = GetUI())
      {
        overlayOpen = volum::ui::AnyOverlayOpen(
          {kCtrlTagSettingsBox, kCtrlTagVoLumPackOverlay, kCtrlTagVoLumCustomOverlay, kCtrlTagVoLumConfirm,
           kCtrlTagVoLumNameDialog, kCtrlTagVoLumTuner, kCtrlTagVoLumMetronome},
          [&](int tag) {
            auto* c = pGfx->GetControlWithTag(tag);
            return c && !c->IsHidden();
          });
        if (!overlayOpen)
          if (auto* surface = pGfx->GetControlWithTag(kCtrlTagVoLumPlaySurface))
            if (surface->As<VoLumPlaySurfaceControl>()->ConsumePlayKey(key))
              return true;
      }
      // PLAY owns the arrows and 1..8. Up/Down and Left/Right both step the Sound
      // rail: Left/Right used to fall through to BUILD's channel stepper, so a
      // player changing "channel" in PLAY moved the hidden amp and left LIVE put.
      // 1/2/3 stay swallowed so they cannot retarget PRE/AMP/POST behind the board.
      const bool railStep = key.VK == kVK_UP || key.VK == kVK_DOWN || key.VK == kVK_LEFT || key.VK == kVK_RIGHT;
      const int stomp = (key.VK >= '1' && key.VK <= '8') ? key.VK - '1' : -1;
      if (volum::PlayBranchConsumes(key.C, railStep, stomp >= 0))
      {
        if (overlayOpen)
          return true;
        if (stomp >= 0)
        {
          if (volum::PlayStompCanBypass(stomp, GetParam(kPreNam1Capture)->Int(), GetParam(kPreNam2Capture)->Int()))
            _VolumTogglePlayBypass(volum::kPlayBypassParamNames[static_cast<size_t>(stomp)]);
        }
        else
          _VolumStepPlaySlot((key.VK == kVK_UP || key.VK == kVK_LEFT) ? -1 : 1);
        return true;
      }
      // T / M / H / Ctrl+S fall through to the shared handler.
      if (volum::PlaySwallowsHiddenBuildEdit(key.C, key.VK))
        return true;
    }

    if (auto* pGfx = GetUI())
    {
      using volum::keyboard::KeyConsumer;
      using volum::keyboard::KeyKind;
      using volum::keyboard::OverlayId;

      volum::keyboard::OverlayStack stack;
      if (auto* entry = pGfx->GetControlWithTag(kCtrlTagVoLumExactEntry))
        stack.exactEntry = !entry->As<VoLumExactEntryControl>()->IsHidden();
      stack.textEntry = pGfx->GetControlInTextEntry() != nullptr;
      auto isOpen = [&](int tag) {
        auto* c = pGfx->GetControlWithTag(tag);
        return c && !c->IsHidden();
      };
      stack.metronome = isOpen(kCtrlTagVoLumMetronome);
      stack.tuner = isOpen(kCtrlTagVoLumTuner);
      stack.nameDialog = isOpen(kCtrlTagVoLumNameDialog);
      stack.confirm = isOpen(kCtrlTagVoLumConfirm);
      stack.custom = isOpen(kCtrlTagVoLumCustomOverlay);
      stack.pack = isOpen(kCtrlTagVoLumPackOverlay);
      stack.settings = isOpen(kCtrlTagSettingsBox);
      if (stack.settings)
        if (auto* settings = pGfx->GetControlWithTag(kCtrlTagSettingsBox))
          stack.settingsMidiBoard = settings->As<NAMSettingsPageControl>()->MidiBanksPageable();
      stack.dropdown = volum::ui::AnyTagOpen(kVoLumDropdownTags, isOpen);
      stack.knobSelected = mVolumSelectedKnobParamIdx != kNoParameter;

      const KeyKind kind = volum::keyboard::ClassifyVk(key.VK);
      const KeyConsumer consumer = volum::keyboard::RouteKey(stack, kind);
      const OverlayId top = volum::keyboard::TopOverlay(stack);
      if (top == OverlayId::None && kind == KeyKind::Escape && !stack.textEntry)
        if (auto* al = pGfx->GetControlWithTag(kCtrlTagVoLumAmpList); al && al->As<VoLumAmpListControl>()->CloseShelf())
          return true;

      auto hideTag = [&](int tag) {
        if (auto* c = pGfx->GetControlWithTag(tag))
        {
          if (!c->IsHidden())
          {
            c->Hide(true);
            pGfx->SetAllControlsDirty();
            return true;
          }
        }
        return false;
      };

      switch (consumer)
      {
        case KeyConsumer::PassToTextEntry: return false;
        case KeyConsumer::CancelExactEntry:
          if (auto* entry = pGfx->GetControlWithTag(kCtrlTagVoLumExactEntry))
          {
            auto* exact = entry->As<VoLumExactEntryControl>();
            exact->CancelEntry();
          }
          return true;
        case KeyConsumer::PeelSettingsMidi:
          if (auto* settings = pGfx->GetControlWithTag(kCtrlTagSettingsBox))
            if (settings->As<NAMSettingsPageControl>()->ConsumeEscape())
              return true;
          return true;
        case KeyConsumer::CloseOverlay:
        {
          switch (top)
          {
            case OverlayId::Metronome:
              if (auto* met = pGfx->GetControlWithTag(kCtrlTagVoLumMetronome))
                met->As<VoLumMetronomeControl>()->Dismiss();
              pGfx->SetAllControlsDirty();
              return true;
            case OverlayId::Tuner:
              if (auto* tuner = pGfx->GetControlWithTag(kCtrlTagVoLumTuner))
                tuner->As<VoLumTunerControl>()->Dismiss();
              pGfx->SetAllControlsDirty();
              return true;
            case OverlayId::NameDialog:
              if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumNameDialog))
                dlg->As<VoLumNameDialogControl>()->Dismiss();
              return true;
            case OverlayId::Confirm: hideTag(kCtrlTagVoLumConfirm); return true;
            case OverlayId::Custom: hideTag(kCtrlTagVoLumCustomOverlay); return true;
            case OverlayId::Pack: hideTag(kCtrlTagVoLumPackOverlay); return true;
            case OverlayId::Settings:
              if (auto* settings = pGfx->GetControlWithTag(kCtrlTagSettingsBox))
              {
                auto* page = settings->As<NAMSettingsPageControl>();
                if (kind == KeyKind::Escape && page->ConsumeEscape())
                  return true;
                page->HideAnimated(true);
              }
              return true;
            case OverlayId::Dropdown:
            {
              for (int tag : kVoLumDropdownTags)
                if (hideTag(tag))
                  return true;
              return true;
            }
            case OverlayId::None: break;
          }
          return true;
        }
        case KeyConsumer::OverlayNav:
          if (auto* overlay = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
            overlay->As<VoLumCustomOverlayControl>()->OnArrowKey(key.VK);
          return true;
        case KeyConsumer::Swallow: return true;
        case KeyConsumer::ConfirmEnter:
          if (auto* confirm = pGfx->GetControlWithTag(kCtrlTagVoLumConfirm))
            confirm->OnKeyDown(0.f, 0.f, key);
          return true;
        case KeyConsumer::NameDialogKey:
          if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumNameDialog))
            dlg->OnKeyDown(0.f, 0.f, key);
          return true;
        case KeyConsumer::SettingsMidiPage:
          if (auto* settings = pGfx->GetControlWithTag(kCtrlTagSettingsBox))
            settings->As<NAMSettingsPageControl>()->PageMidiBanks(key.VK);
          return true;
        case KeyConsumer::FallThrough: return false;
        case KeyConsumer::Knob:
          if (_HandleVoLumSelectedKnobKey(key))
            return true;
          if (kind == KeyKind::Arrow)
            return true;
          return false;
        case KeyConsumer::Rig: break;
      }
    }

    if (_HandleVoLumKeyboardFocusKey(key))
      return true;

    if (_HandleVoLumSelectedKnobKey(key))
      return true;

    if (key.VK == kVK_UP || key.VK == kVK_DOWN)
    {
      if (auto* ui = GetUI())
        if (auto* al = ui->GetControlWithTag(kCtrlTagVoLumAmpList))
          al->As<VoLumAmpListControl>()->Step(key.VK == kVK_UP ? -1 : 1);
      return true;
    }
    if (key.VK == kVK_LEFT || key.VK == kVK_RIGHT)
    {
      if (mVolumSelectedKnobParamIdx != kNoParameter)
        return false;

      if (mVolumExpandedSection == EVoLumSection::PRE || mVolumExpandedSection == EVoLumSection::POST)
        return _CycleVoLumKeyboardTarget(key.VK == kVK_LEFT ? -1 : 1);

      if (mVolumExpandedSection == EVoLumSection::AMP)
      {
        // Drive the focused lane's stepper through the SAME callback a click
        // uses (StepKeyboard). This keeps the keyboard and mouse paths in sync
        // for both factory and custom amps - previously the keyboard updated
        // only the index/label and never staged the new channel's .nam.
        const int delta = (key.VK == kVK_LEFT) ? -1 : 1;
        const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
        const int tag = supportFocus ? kCtrlTagVoLumSupportChannelStep : kCtrlTagVoLumChannelStep;
        if (auto* pGfx = GetUI())
          if (auto* stepper = pGfx->GetControlWithTag(tag))
            stepper->As<VoLumChannelStepControl>()->StepKeyboard(delta);
        return true;
      }
      return false;
    }
    if (key.VK == kVK_ESCAPE)
    {
      _ClearVoLumKnobSelection();
      return false;
    }
    return false;
  });

  pGraphics->ForAllControlsFunc([](IControl* pControl) {
    pControl->SetMouseOverWhenDisabled(volum::DisabledPointerPolicy::kMouseOverWhenDisabled);
    pControl->SetMouseEventsWhenDisabled(volum::DisabledPointerPolicy::kMouseEventsWhenDisabled);
  });

  // Debug only, and only with VOLUM_FRAME_PERF / VOLUM_SELF_CAPTURE_DIR set. Must stay last.
  volum::frameperf::AttachEnd(pGraphics, framePerf);
  volum::selfcapture::AttachIfRequested(pGraphics);
}
