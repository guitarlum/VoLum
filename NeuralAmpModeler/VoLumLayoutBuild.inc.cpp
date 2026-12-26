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

  const auto switchHandleBitmap = pGraphics->LoadBitmap(SLIDESWITCHHANDLE_FN);

  const auto b = pGraphics->GetBounds();

  // The header strip: logo on the left, preset bar, mode toggle and tools on the right.
  const float logoW = 178.f;
  const float mainL = b.L + logoW;
  const float mainR = b.R;
  const auto header = volum::LayoutHeaderChrome(mainL, mainR, b.T);

  pGraphics->AttachControl(new VoLumBackgroundControl(b, volum::atlas::kMapT));
  const auto framePerf = volum::frameperf::AttachBeginIfRequested(pGraphics);
  pGraphics->AttachControl(new VoLumKnobSelectionClearControl(b, [this]() {
    _ClearVoLumKnobSelection();
    if (auto* pGfx = GetUI())
      for (int tag : kVoLumDropdownTags)
        if (auto* menu = pGfx->GetControlWithTag(tag))
          menu->Hide(true);
  }));
  pGraphics->AttachControl(new VoLumLogoControl(IRECT(b.L, b.T, b.L + logoW, volum::atlas::kMapT)));

  _BuildNightAtlas(pGraphics);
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

  // Plate first (under the ink), then the right-rail cluster and the name.
  // The cluster sits above the PLAY surface so it stays clickable in PLAY, and
  // below the overlays attached after this point.
  pGraphics->AttachControl(
    new VoLumBuildHeaderPlateControl(IRECT(header.plateL, header.plateT, header.plateR, header.plateB)),
    kCtrlTagVoLumHeaderPlate);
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

    // F5 preset bar â€” centred in the top header band, above the star
    // map. Clicking opens the anchored preset dropdown; < > cycle presets.
    {
      const IRECT presetBarArea(header.presetL, header.inkT, header.presetR, header.inkB);
      pGraphics->AttachControl(
        new VoLumPresetBarControl(presetBarArea, [pPlugin]() { pPlugin->_VolumShowPresetMenu(); }),
        kCtrlTagVoLumPresetBar);
      if (auto* pb = pGraphics->GetControlWithTag(kCtrlTagVoLumPresetBar))
      {
        auto* bar = pb->As<VoLumPresetBarControl>();
        bar->SetRecallCallback([pPlugin](int index) { pPlugin->_VolumRecallPreset(index); });
        bar->SetSaveButton(pGraphics->AttachControl(
          new VoLumPresetSaveControl(IRECT(header.saveL, header.inkT, header.saveR, header.inkB), bar,
                                     [pPlugin]() { pPlugin->_VolumHandleSaveShortcut(); })));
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
    pGraphics->AttachControl(new VoLumExactEntryControl(b, kInputLevel, "INPUT"), kCtrlTagVoLumExactEntry)->Hide(true);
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
        // refresh the star map, and select the new amp (mock; no disk).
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
          pPlugin->_VolumRefreshCustomAmpSidebar();
          // Then select it, so a renamed amp or re-mapped cabs show at once and an
          // edit lands on the same entry instead of a stray duplicate.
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

  // Selection state (cab row, IR chip, channel stepper) is not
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
      // One walk over every amp for the lane being edited: clean to high gain across
      // the map, then the customs, and around again.
      _ClearVoLumKnobSelection();
      if (auto* pGfx = GetUI())
        if (auto* map = pGfx->GetControlWithTag(kCtrlTagVoLumAtlasMap))
          map->As<VoLumAtlasMapControl>()->Step(key.VK == kVK_UP ? -1 : 1);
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
      mVolumPickSupportNext = false;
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
