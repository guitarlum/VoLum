// VoLumLayoutBuild.inc.cpp: _BuildVoLumLayout - the full one-time UI build/attach
// pass for Entry B (The Sonic Atlas & Live Rack).
// Tail-#included into the NeuralAmpModeler TU (not a separate build target).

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
  mVolumBuildBDrawerRefs = {};

  // Entry B (The Sonic Atlas & Live Rack): full-canvas Art Deco Noir layout.
  // Keeps right-rail chrome aligned with LayoutHeaderChrome for PLAY parity.
  const float mainL = 178.f;
  const float mainR = b.R;
  const auto header = volum::LayoutHeaderChrome(mainL, mainR, b.T);
  const auto geom = volum::build_b::ComputeBuildBGeometry(volum::build_b::FromRect(b), mVolumExpandedRackFx);

  pGraphics->AttachControl(new VoLumBuildBBackgroundControl(b));
  const auto framePerf = volum::frameperf::AttachBeginIfRequested(pGraphics);
  pGraphics->AttachControl(new VoLumKnobSelectionClearControl(b, [this]() {
    _ClearVoLumKnobSelection();
    if (auto* pGfx = GetUI())
      for (int tag : kVoLumDropdownTags)
        if (auto* menu = pGfx->GetControlWithTag(tag))
          menu->Hide(true);
  }));

  // =========================================================================
  // 1. UPPER CENTERPIECE STAGE (Always-Live 2D Sonic Atlas | Rig Sheet | Vault)
  //    + LIVE HERO & INTERACTIVE DOSSIER COLUMN
  // =========================================================================
  auto toggleRackUnitBypass = [this](volum::build_b::RackUnit unit) {
    using volum::build_b::RackUnit;
    int paramIdx = -1;
    switch (unit)
    {
      case RackUnit::Pitch: paramIdx = kPrePitchActive; break;
      case RackUnit::Comp: paramIdx = kPreCompActive; break;
      case RackUnit::Nam1: paramIdx = kPreNam1Active; break;
      case RackUnit::Nam2: paramIdx = kPreNam2Active; break;
      case RackUnit::Chorus: paramIdx = kChorusActive; break;
      case RackUnit::Delay: paramIdx = kDelayActive; break;
      case RackUnit::Reverb: paramIdx = kReverbActive; break;
      case RackUnit::Tremolo: paramIdx = kTremoloActive; break;
      default: break;
    }
    if (paramIdx < 0)
      return;
    const double next = GetParam(paramIdx)->Bool() ? 0.0 : 1.0;
    BeginInformHostOfParamChangeFromUI(paramIdx);
    SendParameterValueFromUI(paramIdx, next);
    EndInformHostOfParamChangeFromUI(paramIdx);
  };

  auto selectRackUnitMode = [this](volum::build_b::RackUnit u, int modeIdx) {
    using volum::build_b::RackUnit;
    int modeParam = -1;
    switch (u)
    {
      case RackUnit::Pitch: modeParam = kPrePitchMode; break;
      case RackUnit::Chorus: modeParam = kChorusMode; break;
      case RackUnit::Delay: modeParam = kDelayMode; break;
      case RackUnit::Reverb: modeParam = kReverbMode; break;
      case RackUnit::Tremolo: modeParam = kTremoloMode; break;
      default: break;
    }
    if (modeParam < 0)
      return;
    const double norm = GetParam(modeParam)->ToNormalized(static_cast<double>(modeIdx));
    BeginInformHostOfParamChangeFromUI(modeParam);
    SendParameterValueFromUI(modeParam, norm);
    EndInformHostOfParamChangeFromUI(modeParam);
  };

  {
    VoLumSonicAtlasControl::Callbacks atlasCbs;
    atlasCbs.onSelectFactory = [this](int factoryIdx) { _VolumSelectFactoryAmpForFocusedLane(factoryIdx); };
    atlasCbs.onSelectCustom = [this](int customIdx) { _VolumSelectCustomAmpForFocusedLane(customIdx); };
    atlasCbs.onAddCustom = [this]() { _VolumOpenCustomAmpBuilder(); };
    atlasCbs.onEditCustom = [this](int customIdx) { _VolumEditCustomAmp(customIdx); };
    atlasCbs.onDeleteCustom = [this](int customIdx) { _VolumDeleteCustomAmp(customIdx); };
    atlasCbs.onHoverAmpChanged = [this](const volum::build_b::DossierHoverInfo& hover) {
      if (auto* pGfx = GetUI())
        if (auto* dossier = pGfx->GetControlWithTag(kCtrlTagVoLumAmpDossier))
          dossier->As<VoLumAmpDossierControl>()->SetHoverPreview(hover);
    };
    atlasCbs.onToggleFxBypass = toggleRackUnitBypass;
    atlasCbs.onSelectFxMode = [this, selectRackUnitMode](volum::build_b::RackUnit u, int modeIdx) {
      selectRackUnitMode(u, modeIdx);
      _VolumSetExpandedRackFx(u);
    };
    atlasCbs.onOpenFxCapture = [this](volum::build_b::RackUnit u, const IRECT& anchor) {
      const int slot = (u == volum::build_b::RackUnit::Nam1) ? 0 : 1;
      _VolumShowPreCaptureMenu(slot, anchor);
    };
    atlasCbs.onFocusFxUnit = [this](volum::build_b::RackUnit u) { _VolumSetExpandedRackFx(u); };
    atlasCbs.onCloseRigSheet = [this]() { _VolumSetBuildStageMode(volum::build_b::StageMode::Atlas); };
    atlasCbs.onSheetParamDrag = [this](int paramIdx, float deltaNorm, int phase) {
      _VolumAdjustSheetParam(paramIdx, deltaNorm, phase);
    };
    atlasCbs.onSheetParamWheel = [this](int paramIdx, bool isDelayRouting, int steps, bool fine) {
      _VolumWheelSheetParam(paramIdx, isDelayRouting, steps, fine);
    };
    atlasCbs.onSheetParamReset = [this](int paramIdx, bool isDelayRouting) {
      _VolumResetSheetParam(paramIdx, isDelayRouting);
    };
    atlasCbs.onSheetCellClick = [this](int paramIdx, bool isDelayRouting) {
      _VolumCycleSheetDiscreteCell(paramIdx, isDelayRouting, 1);
    };

    pGraphics->AttachControl(
      new VoLumSonicAtlasControl(geom.atlas.stageBounds.As<IRECT>(), std::move(atlasCbs)), kCtrlTagVoLumSonicAtlas);
  }

  auto* hero = new VoLumHeroImageControl(
    geom.atlas.heroRect.As<IRECT>(),
    [this](bool supportFocused) {
      mVolumDualAmpFocusedSupport = supportFocused;
      _VolumClampSupportFocus();
      mVolumExpandedRackFx = volum::build_b::RackUnit::None;
      mVolumExpandedSection = EVoLumSection::AMP;
      mVolumFocusedEffect = EVoLumEffectFocus::AMP;
      _VolumApplyFocusedLaneCabs();
      _UpdateVoLumLayout();
      _UpdateVoLumKeyboardFocusHint();
    },
    [this](const IRECT& anchor) {
      if (GetParam(kDualAmpActive)->Bool())
        _VolumShowSupportAmpMenu(anchor);
    },
    [this]() {
      const bool next = _VolumUserToggleParam(kDualAmpActive);
      const bool hasSupport = _VolumHasSupportAmp();
      const auto outcome = volum::build_b::DecideDualToggleFocus(next, hasSupport);
      const auto commit = volum::dualamp::CommitFocus(mVolumDualAmpFocusedSupport, outcome.focusSupport, hasSupport);
      volum::dualamp::ApplyFocusCommit(
        commit, [this](bool f) { mVolumDualAmpFocusedSupport = f; }, [this] { _VolumApplyFocusedLaneCabs(); });
      mVolumAtlasPickingSupport = outcome.atlasPickingSupport;
      if (next)
      {
        mVolumExpandedRackFx = volum::build_b::RackUnit::None;
        mVolumExpandedSection = EVoLumSection::AMP;
        mVolumFocusedEffect = EVoLumEffectFocus::AMP;
        if (outcome.closeRigSheet && mVolumBuildStageMode == volum::build_b::StageMode::RigSheet)
          mVolumBuildStageMode = volum::build_b::StageMode::Atlas;
      }
      _UpdateVoLumLayout();
      _UpdateVoLumKeyboardFocusHint();
    },
    [this]() { _VolumHideSupportAmpMenu(); },
    [this]() {
      if (auto* pGfx = GetUI())
        if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumSupportAmpMenu))
          return !menu->IsHidden();
      return false;
    });
  pGraphics->AttachControl(hero, kCtrlTagVoLumHeroImage);

  // Dual-Amp PAN knobs & polarity toggle on the hero floor strip.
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
                               _VolumActiveScene().supportPolarityInvert = next;
                               mVolumSettingsDirty = true;
                               _VolumMarkPresetDirty();
                               if (auto* pGfx = GetUI())
                                 pGfx->SetAllControlsDirty();
                             }),
                           -1, "SUPPORT_POLARITY_TOGGLE");

  // Live Interactive Amp Dossier & 5-Pip Gain/Voice Band under Hero
  {
    const IRECT dossierSpan(
      geom.atlas.dossierRect.L, geom.atlas.dualBlendRect.T, geom.atlas.dossierRect.R, geom.atlas.dossierRect.B);
    VoLumAmpDossierControl::Callbacks dossierCbs;
    dossierCbs.onPinAB = [this](
                           bool isSlotA, const volum::build_b::AmpRef& ref) { _VolumPinCompareSlot(isSlotA, ref); };
    dossierCbs.onToggleVault = [this]() {
      const auto next = (mVolumBuildStageMode == volum::build_b::StageMode::Vault) ? volum::build_b::StageMode::Atlas
                                                                                   : volum::build_b::StageMode::Vault;
      _VolumSetBuildStageMode(next);
    };
    dossierCbs.onAddCustom = [this]() { _VolumOpenCustomAmpBuilder(); };
    dossierCbs.onSetDualFocus = [this](bool supportFocused) { _VolumSetAtlasDualFocus(supportFocused); };
    pGraphics->AttachControl(new VoLumAmpDossierControl(dossierSpan, geom.atlas.dualBlendRect.As<IRECT>(),
                                                        geom.atlas.dossierRect.As<IRECT>(), std::move(dossierCbs)),
                             kCtrlTagVoLumAmpDossier);
  }

  // =========================================================================
  // 2. STATIONARY 9-MODULE SIGNAL BOARD + STATIONARY STUDIO SCULPT CONSOLE
  // =========================================================================
  {
    VoLumLiveRackControl::Callbacks rackCbs;
    rackCbs.onToggleBypass = toggleRackUnitBypass;
    rackCbs.onSelectMode = selectRackUnitMode;
    rackCbs.onOpenCapture = [this](volum::build_b::RackUnit u, const IRECT& anchor) {
      const int slot = (u == volum::build_b::RackUnit::Nam1) ? 0 : 1;
      _VolumShowPreCaptureMenu(slot, anchor);
    };
    rackCbs.onFocusUnit = [this](volum::build_b::RackUnit u) { _VolumSetExpandedRackFx(u); };
    rackCbs.onToggleLock = [this](bool isPre) {
      if (isPre)
        _VolumSetPreLocked(!mVolumPreLocked);
      else
        _VolumSetPostLocked(!mVolumPostLocked);
      _VolumSyncBuildBControls();
    };
    rackCbs.onStoreSection = [this](bool isPre) {
      if (isPre)
        _VolumStorePreToCurrentAmp();
      else
        _VolumStorePostToCurrentAmp();
      _VolumSyncBuildBControls();
    };
    rackCbs.onDragHeadline = [this](volum::build_b::RackUnit unit, float deltaNorm, int phase) {
      _VolumAdjustRackHeadlineParam(unit, deltaNorm, phase);
    };
    rackCbs.onResetHeadline = [this](volum::build_b::RackUnit unit) { _VolumResetRackHeadlineParam(unit); };
    rackCbs.onWheelHeadline = [this](volum::build_b::RackUnit unit, int steps, bool fine) {
      _VolumWheelRackHeadlineParam(unit, steps, fine);
    };
    pGraphics->AttachControl(new VoLumLiveRackControl(geom.rack.boardBounds.As<IRECT>(), geom.rack, std::move(rackCbs)),
                             kCtrlTagVoLumLiveRack);

    VoLumSculptConsoleControl::Callbacks consoleCbs;
    consoleCbs.onToggleBypass = toggleRackUnitBypass;
    consoleCbs.onSelectMode = selectRackUnitMode;
    consoleCbs.onOpenCapture = [this](volum::build_b::RackUnit u, const IRECT& anchor) {
      const int slot = (u == volum::build_b::RackUnit::Nam1) ? 0 : 1;
      _VolumShowPreCaptureMenu(slot, anchor);
    };
    pGraphics->AttachControl(
      new VoLumSculptConsoleControl(geom.rack.consoleBounds.As<IRECT>(), geom.rack, std::move(consoleCbs)),
      kCtrlTagVoLumSculptConsole);
  }

  // AMP Sculpt Console controls (sit on top of VoLumLiveRackControl's consoleBounds when AMP focused)
  pGraphics->AttachControl(new VoLumKnobLabelControl(geom.chLabel.As<IRECT>(), "CH", true), -1, "AMP_CONSOLE_CHROME");

  {
    auto* channelStep = new VoLumChannelStepControl(geom.chStepper.As<IRECT>(), [this](int newIdx) {
      const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
      if (mVolumCustomMainIdx >= 0 && !supportFocus)
      {
        const auto amp = volum::custom::CustomAmpAt(mVolumCustomMainIdx);
        const auto chans = volum::custom::AssignedChannels(amp);
        if (newIdx >= 0 && newIdx < (int)chans.size() && !_VolumActiveScene().activeIrId.empty()
            && !volum::custom::ChannelHasDirect(amp, chans[(size_t)newIdx]))
          _VolumClearIR(false, /*deferToCabSwap=*/true);
        mVolumChannelIdx = std::clamp(newIdx, 0, std::max(0, (int)chans.size() - 1));
        _VolumApplyCustomMainCabs(mVolumCustomMainIdx, false);
        mVolumSettingsDirty = true;
        _VolumMarkPresetDirty();
        _VolumSyncBuildBControls();
        return;
      }
      mVolumChannelIdx = newIdx;
      mVolumAmpSettings[mVolumAmpIdx].channelIdx = newIdx;
      mVolumSettingsDirty = true;
      mVolumNeedsLoad.store(true);
      _VolumMarkPresetDirty();
      _VolumSyncBuildBControls();
    });
    channelStep->SetChannels(mVolumChannelLabels, mVolumChannelIdx);
    pGraphics->AttachControl(channelStep, kCtrlTagVoLumChannelStep, "AMP_KNOBS");
  }
  {
    auto* supChannelStep = new VoLumChannelStepControl(geom.chStepper.As<IRECT>(), [this](int newIdx) {
      if (mVolumCustomSupportIdx >= 0)
      {
        const auto amp = volum::custom::CustomAmpAt(mVolumCustomSupportIdx);
        const auto chans = volum::custom::AssignedChannels(amp);
        if (newIdx >= 0 && newIdx < (int)chans.size())
        {
          const int chosen = chans[(size_t)newIdx];
          if (!_VolumActiveScene().supportActiveIrId.empty() && !volum::custom::ChannelHasDirect(amp, chosen))
            _VolumClearIR(true, /*deferToCabSwap=*/true);
          mVolumCustomSupportChannel = chosen;
        }
        _VolumApplyCustomMainCabs(mVolumCustomSupportIdx, true);
        mVolumSupportNeedsLoad.store(true);
        mVolumSettingsDirty = true;
        _VolumMarkPresetDirty();
        _VolumSyncBuildBControls();
        return;
      }
      GetParam(kSupportChannelIdx)->Set(newIdx);
      SendParameterValueFromDelegate(kSupportChannelIdx, GetParam(kSupportChannelIdx)->GetNormalized(), true);
      mVolumSupportNeedsLoad.store(true);
      mVolumSettingsDirty = true;
      _VolumMarkPresetDirty();
      _VolumSyncBuildBControls();
    });
    supChannelStep->SetChannels(mVolumSupportChannelLabels, GetParam(kSupportChannelIdx)->Int());
    pGraphics->AttachControl(supChannelStep, kCtrlTagVoLumSupportChannelStep, "SUPPORT_AMP_KNOBS");
  }

  // Speaker Cabinet + Custom IR row inside the AMP Sculpt Console
  pGraphics->AttachControl(
    new VoLumSpeakerRowControl(
      geom.speakerRow.As<IRECT>(),
      [this](int speakerIdx) {
        const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
        const int customLane = supportFocus ? mVolumCustomSupportIdx : mVolumCustomMainIdx;
        const std::string& laneIrId =
          supportFocus ? _VolumActiveScene().supportActiveIrId : _VolumActiveScene().activeIrId;
        if (!laneIrId.empty())
        {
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
          const int slot = (speakerIdx == 0) ? volum::custom::kDirectSlot : (speakerIdx - 1);
          if (supportFocus)
            mVolumCustomSupportSlot = slot;
          else
            mVolumSpeakerIdx = speakerIdx;
          _VolumApplyCustomMainCabs(customLane, supportFocus);
          mVolumSettingsDirty = true;
          _VolumMarkPresetDirty();
          _VolumSyncBuildBControls();
          return;
        }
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
        _VolumSyncBuildBControls();
      }),
    kCtrlTagVoLumSpeakerRow);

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
      std::vector<VoLumListMenuControl::Row> rows;
      for (int i = 0; i < (int)irs.size(); i++)
        rows.push_back({irs[(size_t)i], i, false, false});
      rows.push_back({"Manage custom IRs...", VoLumListMenuControl::kManage, true, false});

      const float w = 230.f;
      const auto bounds = pGfx->GetBounds();
      const float menuH = std::min(VoLumListMenuControl::MenuHeight(rows.size()), 220.f);
      float top = anchor.B + 4.f;
      if (top + menuH > bounds.B - 8.f)
        top = std::max(50.f, anchor.T - menuH - 4.f);
      float l = anchor.L;
      if (l + w > bounds.R - 4.f)
        l = bounds.R - 4.f - w;
      menu->SetMenuRect(IRECT(l, top, l + w, top + menuH));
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

  // 6 Horizontal Studio Console AMP Knobs (MAIN + SUPPORT lanes)
  auto attachConsoleAmpKnob = [&](int slotIdx, const char* label, int paramId, const char* suffix, const char* group) {
    const size_t s = static_cast<size_t>(slotIdx);
    pGraphics->AttachControl(new VoLumKnobLabelControl(geom.ampKnobLabels[s].As<IRECT>(), label), -1, group);
    auto* knob =
      new VoLumDialKnobControl(geom.ampKnobRects[s].As<IRECT>(), paramId, "", volumKnobStyle, knobBackgroundBitmap);
    pGraphics->AttachControl(knob, -1, group);
    knob->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == paramId);
    pGraphics->AttachControl(new VoLumParamValueControl(geom.ampKnobValues[s].As<IRECT>(), paramId, suffix), -1, group);
  };

  attachConsoleAmpKnob(0, "INPUT", kInputLevel, "dB", "AMP_KNOBS");
  attachConsoleAmpKnob(1, "GATE", kNoiseGateThreshold, "dB", "AMP_KNOBS");
  attachConsoleAmpKnob(2, "BASS", kToneBass, "", "AMP_KNOBS");
  attachConsoleAmpKnob(3, "MID", kToneMid, "", "AMP_KNOBS");
  attachConsoleAmpKnob(4, "TREBLE", kToneTreble, "", "AMP_KNOBS");
  attachConsoleAmpKnob(5, "OUTPUT", kOutputLevel, "dB", "AMP_KNOBS");

  attachConsoleAmpKnob(0, "INPUT", kSupportInputLevel, "dB", "SUPPORT_AMP_KNOBS");
  attachConsoleAmpKnob(1, "GATE", kSupportNoiseGateThreshold, "dB", "SUPPORT_AMP_KNOBS");
  attachConsoleAmpKnob(2, "BASS", kSupportToneBass, "", "SUPPORT_AMP_KNOBS");
  attachConsoleAmpKnob(3, "MID", kSupportToneMid, "", "SUPPORT_AMP_KNOBS");
  attachConsoleAmpKnob(4, "TREBLE", kSupportToneTreble, "", "SUPPORT_AMP_KNOBS");
  attachConsoleAmpKnob(5, "OUTPUT", kSupportOutputLevel, "dB", "SUPPORT_AMP_KNOBS");

  // MAIN / SUPPORT Noise Gate & EQ switches inside the AMP Sculpt Console
  pGraphics->AttachControl(new NAMSwitchControl(geom.ampNoiseGateSwitch.As<IRECT>(), kNoiseGateActive, "",
                                                volumToggleStyle, switchHandleBitmap),
                           kCtrlTagVoLumNoiseGate, "MAIN_LANE_TOGGLES");
  pGraphics->AttachControl(
    new VoLumKnobLabelControl(geom.ampNoiseGateLabel.As<IRECT>(), "NOISE GATE"), -1, "MAIN_LANE_TOGGLES");
  pGraphics->AttachControl(
    new NAMSwitchControl(geom.ampEqSwitch.As<IRECT>(), kEQActive, "", volumToggleStyle, switchHandleBitmap),
    kCtrlTagVoLumEQ, "MAIN_LANE_TOGGLES");
  pGraphics->AttachControl(new VoLumKnobLabelControl(geom.ampEqLabel.As<IRECT>(), "EQ"), -1, "MAIN_LANE_TOGGLES");

  pGraphics->AttachControl(new NAMSwitchControl(geom.ampNoiseGateSwitch.As<IRECT>(), kSupportNoiseGateActive, "",
                                                volumToggleStyle, switchHandleBitmap),
                           -1, "SUPPORT_LANE_TOGGLES");
  pGraphics->AttachControl(
    new VoLumKnobLabelControl(geom.ampNoiseGateLabel.As<IRECT>(), "NOISE GATE"), -1, "SUPPORT_LANE_TOGGLES");
  pGraphics->AttachControl(
    new NAMSwitchControl(geom.ampEqSwitch.As<IRECT>(), kSupportEQActive, "", volumToggleStyle, switchHandleBitmap), -1,
    "SUPPORT_LANE_TOGGLES");
  pGraphics->AttachControl(new VoLumKnobLabelControl(geom.ampEqLabel.As<IRECT>(), "EQ"), -1, "SUPPORT_LANE_TOGGLES");

  // Real effect drawer controls sit on top of VoLumLiveRackControl's fxKnobDeck
  // and are positioned dynamically by _UpdateVoLumLayout.
  const IRECT seedRect = geom.rack.fxKnobDeck.As<IRECT>();
  auto attachDrawerTriplet = [&](const char* label, int paramId, const char* suffix, const char* group,
                                 const char* tooltip = nullptr) -> VoLumBuildBKnobTriplet {
    VoLumBuildBKnobTriplet t;
    t.label = new VoLumKnobLabelControl(IRECT(seedRect.L, seedRect.T, seedRect.L + 72.f, seedRect.T + 16.f), label);
    pGraphics->AttachControl(t.label, -1, group);
    auto* knob = new VoLumDialKnobControl(IRECT(seedRect.L, seedRect.T + 16.f, seedRect.L + 56.f, seedRect.T + 72.f),
                                          paramId, "", volumKnobStyle, knobBackgroundBitmap);
    pGraphics->AttachControl(knob, -1, group);
    if (tooltip)
      knob->SetTooltip(tooltip);
    knob->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == paramId);
    t.knob = knob;
    t.value = new VoLumParamValueControl(
      IRECT(seedRect.L, seedRect.T + 74.f, seedRect.L + 64.f, seedRect.T + 90.f), paramId, suffix);
    pGraphics->AttachControl(t.value, -1, group);
    return t;
  };

  // PITCH (Transpose + Octaver)
  mVolumBuildBDrawerRefs.pitchTrans[0] =
    attachDrawerTriplet("SEMI", kPrePitchSemitones, "st", "PITCH_TRANSPOSE_KNOBS",
                        "Transpose the whole signal in half-steps (-12..+7). Tuned tightest for drop tuning; "
                        "pick INSTANT (mono) or POLY (chords) below.");
  mVolumBuildBDrawerRefs.pitchTrans[1] =
    attachDrawerTriplet("MIX", kPrePitchMix, "%", "PITCH_TRANSPOSE_KNOBS",
                        "Blend between dry and the shifted signal. 100% = fully retuned.");
  mVolumBuildBDrawerRefs.pitchTrans[2] = attachDrawerTriplet(
    "LEVEL", kPrePitchLevel, "dB", "PITCH_TRANSPOSE_KNOBS", "Output level of the Pitch pedal (dB). 0 = unity gain.");

  mVolumBuildBDrawerRefs.pitchOct[0] =
    attachDrawerTriplet("OCT DN", kPrePitchOctDown, "%", "PITCH_OCTAVER_KNOBS",
                        "Level of the octave-down (sub) voice. Stacks independently with OCT UP and DRY.");
  mVolumBuildBDrawerRefs.pitchOct[1] =
    attachDrawerTriplet("OCT UP", kPrePitchOctUp, "%", "PITCH_OCTAVER_KNOBS",
                        "Level of the octave-up voice. Stacks independently with OCT DN and DRY.");
  mVolumBuildBDrawerRefs.pitchOct[2] = attachDrawerTriplet(
    "DRY", kPrePitchDry, "%", "PITCH_OCTAVER_KNOBS",
    "Level of the unshifted (dry) voice. The Octaver blends three independent voices (OCT DN / OCT UP / "
    "DRY), so there is no single wet/dry MIX like the other effects.");
  mVolumBuildBDrawerRefs.pitchOct[3] = attachDrawerTriplet(
    "LEVEL", kPrePitchLevel, "dB", "PITCH_OCTAVER_KNOBS", "Output level of the Pitch pedal (dB). 0 = unity gain.");

  {
    const IRECT pillSeed(seedRect.L + 40.f, seedRect.B - 34.f, seedRect.L + 240.f, seedRect.B - 8.f);
    auto* pitchVoicingPill = new VoLumSubModePillControl(pillSeed, kPrePitchVoicing, {"VINTAGE", "MODERN"});
    pitchVoicingPill->SetTooltip(
      "Octaver voice colour. VINTAGE = warmer octave voices (tanh drive + low-pass) | "
      "MODERN = clean. Shapes the wet voices only, so raise OCT DN/UP to hear it.");
    pGraphics->AttachControl(pitchVoicingPill, -1, "PITCH_VOICING");
    mVolumBuildBDrawerRefs.pitchVoicingPill = pitchVoicingPill;

    auto* pitchTransCharPill = new VoLumSubModePillControl(pillSeed, kPrePitchTransChar, {"INSTANT", "POLY"});
    pitchTransCharPill->SetValueMap(
      {volum::kVoLumPitchCharacterInstant, volum::kVoLumPitchCharacterPoly}, volum::kVoLumPitchCharacterCount - 1);
    pitchTransCharPill->SetTooltip(
      "Transpose engine. INSTANT = lowest latency (~8.6 ms), tightest attack, single "
      "notes / lead lines - use for fast live tracking | POLY = tracks CHORDS, not just "
      "single notes (~14 ms) - use for riffs, dyads and full chords. Both hold pitch on "
      "low drop-tuned strings.");
    pGraphics->AttachControl(pitchTransCharPill, -1, "PITCH_TRANSCHAR");
    mVolumBuildBDrawerRefs.pitchTransCharPill = pitchTransCharPill;
  }

  // COMP (1176-style FET compressor)
  mVolumBuildBDrawerRefs.comp[0] = attachDrawerTriplet("INPUT", kPreCompAmount, "", "COMP_KNOBS");
  mVolumBuildBDrawerRefs.comp[1] = attachDrawerTriplet("ATTACK", kPreCompAttack, "ms", "COMP_KNOBS");
  mVolumBuildBDrawerRefs.comp[2] = attachDrawerTriplet("RELEASE", kPreCompRelease, "ms", "COMP_KNOBS");
  mVolumBuildBDrawerRefs.comp[3] = attachDrawerTriplet("OUTPUT", kPreCompLevel, "dB", "COMP_KNOBS");

  // PRE NAM 1 & PRE NAM 2
  mVolumBuildBDrawerRefs.nam1[0] = attachDrawerTriplet("GAIN", kPreNam1Gain, "dB", "PRE_NAM1_KNOBS");
  mVolumBuildBDrawerRefs.nam1[1] = attachDrawerTriplet("BASS", kPreNam1Bass, "", "PRE_NAM1_KNOBS");
  mVolumBuildBDrawerRefs.nam1[2] = attachDrawerTriplet("MID", kPreNam1Mid, "", "PRE_NAM1_KNOBS");
  mVolumBuildBDrawerRefs.nam1[3] = attachDrawerTriplet("MID Hz", kPreNam1MidFreq, "Hz", "PRE_NAM1_KNOBS");
  mVolumBuildBDrawerRefs.nam1[4] = attachDrawerTriplet("TREBLE", kPreNam1Treble, "", "PRE_NAM1_KNOBS");
  mVolumBuildBDrawerRefs.nam1[5] = attachDrawerTriplet("LEVEL", kPreNam1Level, "dB", "PRE_NAM1_KNOBS");

  mVolumBuildBDrawerRefs.nam2[0] = attachDrawerTriplet("GAIN", kPreNam2Gain, "dB", "PRE_NAM2_KNOBS");
  mVolumBuildBDrawerRefs.nam2[1] = attachDrawerTriplet("BASS", kPreNam2Bass, "", "PRE_NAM2_KNOBS");
  mVolumBuildBDrawerRefs.nam2[2] = attachDrawerTriplet("MID", kPreNam2Mid, "", "PRE_NAM2_KNOBS");
  mVolumBuildBDrawerRefs.nam2[3] = attachDrawerTriplet("MID Hz", kPreNam2MidFreq, "Hz", "PRE_NAM2_KNOBS");
  mVolumBuildBDrawerRefs.nam2[4] = attachDrawerTriplet("TREBLE", kPreNam2Treble, "", "PRE_NAM2_KNOBS");
  mVolumBuildBDrawerRefs.nam2[5] = attachDrawerTriplet("LEVEL", kPreNam2Level, "dB", "PRE_NAM2_KNOBS");

  // CHORUS
  mVolumBuildBDrawerRefs.chorus[0] =
    attachDrawerTriplet("RATE", kChorusRate, "%", "CHORUS_KNOBS",
                        "LFO speed. Each voice has its own range: CLASSIC 0.1-10 Hz, WARPED 0.2-6, CLEAR "
                        "0.1-2, ENSEMBLE 0.15-3.");
  mVolumBuildBDrawerRefs.chorus[1] =
    attachDrawerTriplet("DEPTH", kChorusDepth, "%", "CHORUS_KNOBS",
                        "Detune in cents, the same strength at any RATE (CLASSIC: the Juno delay sweep, "
                        "0-6 ms). High values go seasick; at the slowest rates the deepest settings are capped.");
  mVolumBuildBDrawerRefs.chorus[2] =
    attachDrawerTriplet("TONE", kChorusTone, "%", "CHORUS_KNOBS",
                        "Low-pass on the wet voice only (3-12 kHz). Counter-clockwise darkens the chorus "
                        "without dulling the dry amp.");
  mVolumBuildBDrawerRefs.chorus[3] =
    attachDrawerTriplet("WIDTH", kChorusWidth, "%", "CHORUS_KNOBS",
                        "How far apart the left and right modulation runs. 0% is mono-safe, 100% is the "
                        "widest image. ENSEMBLE: spreads the L/C/R voices; CLEAR: stereo cross-mix.");
  mVolumBuildBDrawerRefs.chorus[4] =
    attachDrawerTriplet("MIX", kChorusMix, "%", "CHORUS_KNOBS",
                        "Dry/wet blend. 0% is bit-perfect bypass; on WARPED, 100% is full vibrato with no dry left.");

  // DELAY
  mVolumBuildBDrawerRefs.delay[0] =
    attachDrawerTriplet("TIME", kDelayTime, "ms", "DELAY_TIME",
                        "Delay time in ms. With TEMPO SYNC on it becomes a musical DIVISION locked to the song tempo.");
  mVolumBuildBDrawerRefs.delay[1] = attachDrawerTriplet("FEEDBACK", kDelayFeedback, "%", "DELAY_KNOBS");
  mVolumBuildBDrawerRefs.delay[2] = attachDrawerTriplet("MIX", kDelayMix, "%", "DELAY_KNOBS");
  mVolumBuildBDrawerRefs.delay[3] = attachDrawerTriplet("TONE", kDelayTone, "", "DELAY_KNOBS");
  mVolumBuildBDrawerRefs.delay[4] = attachDrawerTriplet("AGE", kDelayAge, "", "DELAY_KNOBS");
  mVolumDelayAgeLabel = static_cast<VoLumKnobLabelControl*>(mVolumBuildBDrawerRefs.delay[4].label);
  mVolumDelayAgeKnob = mVolumBuildBDrawerRefs.delay[4].knob;
  mVolumDelayAgeValue = mVolumBuildBDrawerRefs.delay[4].value;

  {
    auto* divLbl =
      new VoLumKnobLabelControl(IRECT(seedRect.L, seedRect.T, seedRect.L + 72.f, seedRect.T + 16.f), "DIVISION");
    pGraphics->AttachControl(divLbl, -1, "DELAY_DIV");
    mVolumBuildBDrawerRefs.delayDivLabel = divLbl;

    auto* divStep = new VoLumChannelStepControl(
      IRECT(seedRect.L, seedRect.T + 20.f, seedRect.L + 68.f, seedRect.T + 48.f), [this](int newIdx) {
        GetParam(kDelayDivision)->Set(static_cast<double>(newIdx));
        SendParameterValueFromDelegate(kDelayDivision, GetParam(kDelayDivision)->GetNormalized(), true);
        OnParamChange(kDelayDivision);
        _VolumMarkPresetDirty();
      });
    divStep->SetChannels(
      {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"}, GetParam(kDelayDivision)->Int());
    pGraphics->AttachControl(divStep, -1, "DELAY_DIV");
    mVolumDelayDivStep = divStep;

    auto* ppSw = new NAMSwitchControl(IRECT(seedRect.L, seedRect.B - 34.f, seedRect.L + 60.f, seedRect.B),
                                      kDelayPingPong, "", volumToggleStyle, switchHandleBitmap);
    auto* ppLbl = new VoLumKnobLabelControl(
      IRECT(seedRect.L + 64.f, seedRect.B - 34.f, seedRect.L + 154.f, seedRect.B), "PING-PONG");
    pGraphics->AttachControl(ppSw, -1, "DELAY_PINGPONG");
    pGraphics->AttachControl(ppLbl, -1, "DELAY_PINGPONG");
    mVolumBuildBDrawerRefs.delayPingPong = {ppSw, ppLbl};

    auto* syncSw = new NAMSwitchControl(IRECT(seedRect.L + 180.f, seedRect.B - 34.f, seedRect.L + 240.f, seedRect.B),
                                        kDelaySync, "", volumToggleStyle, switchHandleBitmap);
    auto* syncLbl = new VoLumKnobLabelControl(
      IRECT(seedRect.L + 244.f, seedRect.B - 34.f, seedRect.L + 336.f, seedRect.B), "TEMPO SYNC");
    pGraphics->AttachControl(syncSw, -1, "DELAY_SYNC");
    pGraphics->AttachControl(syncLbl, -1, "DELAY_SYNC");
    mVolumBuildBDrawerRefs.delaySync = {syncSw, syncLbl};
  }

  // REVERB
  mVolumBuildBDrawerRefs.reverb[0] = attachDrawerTriplet("MIX", kReverbMix, "%", "REVERB_KNOBS");
  mVolumBuildBDrawerRefs.reverb[1] = attachDrawerTriplet("DECAY", kReverbDecay, "s", "REVERB_KNOBS");
  mVolumBuildBDrawerRefs.reverb[2] = attachDrawerTriplet("TONE", kReverbTone, "", "REVERB_KNOBS");
  mVolumBuildBDrawerRefs.reverb[3] = attachDrawerTriplet("PRE-DLY", kReverbPreDelay, "ms", "REVERB_PREDELAY");
  mVolumBuildBDrawerRefs.reverb[4] = attachDrawerTriplet("INTENSITY", kReverbShimmer, "%", "REVERB_SHIMMER");
  {
    auto* reverbSubPill =
      new VoLumSubModePillControl(IRECT(seedRect.L + 40.f, seedRect.B - 34.f, seedRect.L + 280.f, seedRect.B - 8.f),
                                  kReverbSubMode, {"HALO", "SHIMMER", "BLOOM"});
    pGraphics->AttachControl(reverbSubPill, -1, "REVERB_SUBTOGGLE");
    mVolumReverbSubModePill = reverbSubPill;
  }

  // TREMOLO
  mVolumBuildBDrawerRefs.tremolo[0] = attachDrawerTriplet(
    "RATE", kTremoloRate, "Hz", "TREMOLO_RATE",
    "Tremolo speed in Hz. With TEMPO SYNC on it becomes a musical DIVISION locked to the song tempo.");
  mVolumBuildBDrawerRefs.tremolo[1] =
    attachDrawerTriplet("DEPTH", kTremoloDepth, "%", "TREMOLO_KNOBS",
                        "How far the volume dips each cycle. 100% = full silence at the trough.");
  mVolumBuildBDrawerRefs.tremolo[2] =
    attachDrawerTriplet("SHAPE", kTremoloShape, "%", "TREMOLO_KNOBS",
                        "Morphs the LFO from a smooth sine (0%) toward a hard square-wave chop (100%).");
  mVolumBuildBDrawerRefs.tremolo[3] = attachDrawerTriplet(
    "MIX", kTremoloMix, "%", "TREMOLO_KNOBS", "Blend between dry and the tremolo'd signal. 100% = fully modulated.");
  mVolumBuildBDrawerRefs.tremolo[4] =
    attachDrawerTriplet("X-OVER", kTremoloCrossover, "Hz", "TREMOLO_XOVER",
                        "HARMONIC mode only: the split frequency where the low and high bands pulse out of phase.");

  {
    auto* divLbl =
      new VoLumKnobLabelControl(IRECT(seedRect.L, seedRect.T, seedRect.L + 72.f, seedRect.T + 16.f), "DIVISION");
    pGraphics->AttachControl(divLbl, -1, "TREMOLO_DIV");
    mVolumBuildBDrawerRefs.tremoloDivLabel = divLbl;

    auto* divStep = new VoLumChannelStepControl(
      IRECT(seedRect.L, seedRect.T + 20.f, seedRect.L + 68.f, seedRect.T + 48.f), [this](int newIdx) {
        GetParam(kTremoloDivision)->Set(static_cast<double>(newIdx));
        SendParameterValueFromDelegate(kTremoloDivision, GetParam(kTremoloDivision)->GetNormalized(), true);
        OnParamChange(kTremoloDivision);
        _VolumMarkPresetDirty();
      });
    divStep->SetChannels(
      {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"}, GetParam(kTremoloDivision)->Int());
    pGraphics->AttachControl(divStep, -1, "TREMOLO_DIV");
    mVolumTremoloDivStep = divStep;

    auto* syncSw = new NAMSwitchControl(IRECT(seedRect.L + 80.f, seedRect.B - 34.f, seedRect.L + 140.f, seedRect.B),
                                        kTremoloSync, "", volumToggleStyle, switchHandleBitmap);
    auto* syncLbl = new VoLumKnobLabelControl(
      IRECT(seedRect.L + 144.f, seedRect.B - 34.f, seedRect.L + 236.f, seedRect.B), "TEMPO SYNC");
    pGraphics->AttachControl(syncSw, -1, "TREMOLO_SYNC");
    pGraphics->AttachControl(syncLbl, -1, "TREMOLO_SYNC");
    mVolumBuildBDrawerRefs.tremoloSync = {syncSw, syncLbl};
  }

  // =========================================================================
  // 4. FAR-RIGHT SIGNAL FLOW & MASTER OUTPUT RAIL (always visible in BUILD)
  // =========================================================================
  {
    VoLumSignalRailControl::Callbacks railCbs;
    railCbs.onClickPre = [this]() { _SwitchVoLumKeyboardSection(EVoLumSection::PRE); };
    railCbs.onClickAmp = [this]() { _SwitchVoLumKeyboardSection(EVoLumSection::AMP); };
    railCbs.onClickPost = [this]() { _SwitchVoLumKeyboardSection(EVoLumSection::POST); };
    railCbs.onToggleHoldPedals = [this]() { _VolumToggleHoldPedals(); };
    pGraphics->AttachControl(
      new VoLumSignalRailControl(geom.signalCard.As<IRECT>(), geom, std::move(railCbs)), kCtrlTagVoLumSignalRail);
  }

  pGraphics->AttachControl(
    new NAMMeterControl(geom.inMeter.As<IRECT>(), meterBackgroundBitmap, volumStyle), kCtrlTagInputMeter);

  pGraphics->AttachControl(new VoLumMasterFaderControl(geom.masterFader.As<IRECT>(), false), kCtrlTagVoLumMasterFader);

  // =========================================================================
  // 5. BOTTOM FOOTER, KEYBOARD HINT, EXACT ENTRY & WORKSPACE DROPDOWNS
  // =========================================================================
  pGraphics->AttachControl(new VoLumFooterControl(geom.footer.As<IRECT>()), kCtrlTagVoLumFooter);
  pGraphics->AttachControl(new VoLumKeyboardHintControl(geom.hint.As<IRECT>()), kCtrlTagVoLumKeyboardHint);
  if (!mVolumLastLoadedFile.empty())
    pGraphics->GetControlWithTag(kCtrlTagVoLumFooter)->As<VoLumFooterControl>()->SetText(mVolumLastLoadedFile.c_str());

  pGraphics->AttachControl(new VoLumExactEntryControl(b, kInputLevel, "INPUT"), kCtrlTagVoLumExactEntry)->Hide(true);
  pGraphics
    ->AttachControl(new VoLumPreCaptureMenuControl(IRECT(
                      geom.rack.bounds.L, geom.rack.bounds.T, geom.rack.bounds.L + 220.f, geom.rack.bounds.T + 160.f)),
                    kCtrlTagVoLumPreCaptureMenu)
    ->Hide(true);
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

  // SUPPORT lane knobs carry teal pointer accents; set once at attach time.
  pGraphics->ForAllControlsFunc([](iplug::igraphics::IControl* c) {
    const char* g = c->GetGroup();
    if (!g || std::strcmp(g, "SUPPORT_AMP_KNOBS") != 0)
      return;
    if (auto* knob = dynamic_cast<NAMKnobControl*>(c))
      knob->SetStyle(volumKnobStyleSupport);
  });

  _UpdateVoLumLayout(pGraphics);

  // =========================================================================
  // 6. PLAY SURFACE & PLAY MASTER FADER (untouched, opaque over BUILD)
  // =========================================================================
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
  pGraphics->AttachControl(
    new VoLumMasterFaderControl(volum::master_bay::PlayBayRect(b.R, b.B - 130.f, b.B - 8.f).As<IRECT>(), true),
    kCtrlTagVoLumPlayMasterFader);

  // =========================================================================
  // 7. HEADER CHROME (above PLAY surface so right rail stays reachable in PLAY)
  // =========================================================================
  pGraphics->AttachControl(new VoLumBuildHeaderPlateControl(geom.headerPlate.As<IRECT>()), kCtrlTagVoLumHeaderPlate);
  pGraphics->AttachControl(new VoLumBuildBLogoControl(geom.logo.As<IRECT>()), kCtrlTagVoLumBuildLogo);
  pGraphics->AttachControl(
    new VoLumViewPivotControl(
      geom.pivot.As<IRECT>(), [this](volum::build_b::StageMode mode) { _VolumSetBuildStageMode(mode); }),
    kCtrlTagVoLumViewPivot);
  pGraphics->AttachControl(new VoLumCompareABControl(geom.compareAB.As<IRECT>(), [this]() { _VolumToggleCompareAB(); }),
                           kCtrlTagVoLumCompareAB);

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

  // Toolbar buttons (top-right): Tuner | Metronome | Gear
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

    auto* pPlugin = this;
    pGraphics->AttachControl(
      new NAMCircleButtonControl(tunerArea, [pPlugin](IControl*) { pPlugin->_ToggleVoLumTuner(); }, tunerSVG));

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

    // Preset bar with inline 1-click Save disk button
    {
      const IRECT presetBarArea = geom.presetBar.As<IRECT>();
      pGraphics->AttachControl(
        new VoLumPresetBarControl(presetBarArea, [pPlugin]() { pPlugin->_VolumShowPresetMenu(); }),
        kCtrlTagVoLumPresetBar);
      if (auto* pb = pGraphics->GetControlWithTag(kCtrlTagVoLumPresetBar))
      {
        auto* bar = pb->As<VoLumPresetBarControl>();
        bar->SetRecallCallback([pPlugin](int index) { pPlugin->_VolumRecallPreset(index); });
        bar->SetQuickSaveCallback([pPlugin]() { pPlugin->_VolumHandleSaveShortcut(); });
        pPlugin->_VolumRefreshPresetBar();
      }
    }

    // Preset dropdown (anchored under the preset bar)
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
        const auto presets = volum::custom::PresetsForOwner(pPlugin->_VolumClaimPresetOps());
        const int factoryCount = static_cast<int>(pPlugin->_VolumFocusedFactoryPresets().size());
        if (code >= 0 && code < static_cast<int>(presets.size()) + factoryCount)
          pPlugin->_VolumRecallPreset(code);
      });
      pGraphics->AttachControl(presetMenu, kCtrlTagVoLumPresetMenu)->Hide(true);
    }

    // Custom IR cab dropdown (anchored under the speaker-row IR button)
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
          pPlugin->_VolumSelectIR(code, support);
        else if (code == VoLumListMenuControl::kNone)
          pPlugin->_VolumClearIR(support);
      });
      pGraphics->AttachControl(irMenu, kCtrlTagVoLumIrMenu)->Hide(true);
    }

    // =========================================================================
    // 8. FULL-WINDOW OVERLAYS (exact volum::ui::kOverlayAttachNeedles order)
    // =========================================================================
    pGraphics->AttachControl(settingsPage, kCtrlTagSettingsBox)->Hide(true);
    settingsPage->SetMidiCallbacks([pPlugin](int channel) { pPlugin->_VolumSetMidiChannel(channel); },
                                   [pPlugin](int cc) { pPlugin->_VolumSetMidiRecallCc(cc); });
    settingsPage->SetMidiSoundMapCallbacks(
      [pPlugin](int slot, const volum::SoundChoice& sound) { pPlugin->_VolumAssignPlaySound(slot, sound); },
      [pPlugin](int slot) { pPlugin->_VolumClearPlaySound(slot); });
    settingsPage->SetMidiSoundMapSwap([pPlugin](int a, int b) { pPlugin->_VolumSwapPlaySounds(a, b); });
    settingsPage->SetMidiPickerGroups(&pPlugin->mVolumPlayPickerGroups);
    pPlugin->_VolumRefreshMidiSettingsChrome();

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

    // Manage + Builder overlay
    {
      auto* overlay = new VoLumCustomOverlayControl(b);
      overlay->SetCallbacks(
        [pPlugin](const volum::custom::CustomAmp& ampIn, int editIdxIn) -> std::string {
          auto& store = volum::content::GlobalContentStore();
          volum::custom::CustomAmp amp = ampIn;

          int editIdx = editIdxIn;
          if (editIdx >= 0 && !ampIn.id.empty())
          {
            editIdx = volum::custom::CustomAmpIndexById(ampIn.id);
            if (editIdx < 0)
              return "Save failed: this amp is no longer in your library";
          }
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
          if (idx >= 0 && idx < (int)amps.size())
            pPlugin->_VolumSelectCustomAmp(idx);
          pPlugin->_VolumSyncBuildBControls(pGfx);
          return {};
        },
        [pPlugin]() {
          pPlugin->_VolumMigrateIrTrims();
          pPlugin->_VolumReconcileActiveIr();
          pPlugin->_VolumPushIrShaping(false);
          pPlugin->_VolumPushIrShaping(true);
          pPlugin->_VolumRefreshPresetBar();
          pPlugin->_VolumSyncBuildBControls();
        });
      overlay->SetPresetCallbacks([pPlugin](const std::string& name) { return pPlugin->_VolumSavePresetAs(name, -1); },
                                  [pPlugin](int index) { pPlugin->_VolumOverwritePreset(index, -1); },
                                  [pPlugin]() { return pPlugin->_VolumClaimPresetOps(); });
      overlay->SetRigRepairCallbacks(
        [pPlugin](volum::rig::LibraryKind kind, const std::string& id, const std::string& name) {
          return pPlugin->_VolumPlanLibraryDelete(kind, id, name);
        },
        [pPlugin]() { pPlugin->_VolumApplyPendingRigRepair(); });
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
      overlay->SetPrimaryActionCallback(
        [pPlugin](VoLumCustomOverlayControl::ManageKind kind, int ampIdx, int pedalSlot, int index) {
          auto* pGfx = pPlugin->GetUI();
          if (!pGfx)
            return;
          using MK = VoLumCustomOverlayControl::ManageKind;
          if (kind == MK::Presets)
          {
            const auto presets = volum::custom::PresetsForOwner(pPlugin->_VolumClaimPresetOps());
            if (index >= 0 && index < (int)presets.size())
              pPlugin->_VolumRecallUserPreset(index);
          }
          else if (kind == MK::IR)
          {
            const auto& irs = volum::custom::MockIRLibrary();
            if (index >= 0 && index < (int)irs.size())
              pPlugin->_VolumSelectIR(index, pPlugin->_VolumSupportFocused());
          }
          else
          {
            const int legacy = volum::custom::PedalLegacyIndexAt(index);
            if (pedalSlot >= 0 && legacy >= volum::content::kCustomPedalIndexBase)
              pPlugin->_VolumSetPreNamCapture(pedalSlot, legacy);
          }
        });
      pGraphics->AttachControl(overlay, kCtrlTagVoLumCustomOverlay)->Hide(true);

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

  _SyncVoLumExactEntry();
  if (auto* surface = pGraphics->GetControlWithTag(kCtrlTagVoLumPlaySurface))
    surface->Hide(mVolumUiMode != volum::UiMode::Play);
  if (auto* playMaster = pGraphics->GetControlWithTag(kCtrlTagVoLumPlayMasterFader))
    playMaster->Hide(mVolumUiMode != volum::UiMode::Play);
  if (auto* plate = pGraphics->GetControlWithTag(kCtrlTagVoLumHeaderPlate))
    plate->Hide(mVolumUiMode == volum::UiMode::Play);
  for (int bTag : {kCtrlTagVoLumBuildLogo, kCtrlTagVoLumViewPivot, kCtrlTagVoLumCompareAB})
    if (auto* c = pGraphics->GetControlWithTag(bTag))
      c->Hide(mVolumUiMode == volum::UiMode::Play);
  if (auto* preset = pGraphics->GetControlWithTag(kCtrlTagVoLumPresetBar))
    preset->Hide(mVolumUiMode == volum::UiMode::Play);
  if (mVolumUiMode == volum::UiMode::Play)
    _VolumRefreshPlaySurface();
  _VolumSyncBuildBControls(pGraphics);
  pGraphics->SetAllControlsDirty();

  // Keyboard: preserve all PLAY/overlay/PRE/AMP/POST shortcuts and extend arrows + Esc cleanly.
  pGraphics->SetKeyHandlerFunc([this](const IKeyPress& key, bool isUp) {
    if (isUp)
      return false;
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
      // Navigate one combined list: factory amps [0..N-1] then custom amps [N..N+C-1].
      // When Dual Amp SUPPORT is focused, route Up/Down to SUPPORT without touching MAIN!
      const int N = volum::kAmpCount;
      const int C = static_cast<int>(volum::custom::MockCustomAmps().size());
      const int total = N + C;
      const bool targetSupport =
        GetParam(kDualAmpActive)->Bool() && (mVolumDualAmpFocusedSupport || mVolumAtlasPickingSupport);
      int cur = 0;
      if (targetSupport)
      {
        const int supFactory = GetParam(kSupportAmpIdx)->Int();
        cur = (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < C)
                ? (N + mVolumCustomSupportIdx)
                : ((supFactory >= 0 && supFactory < N) ? supFactory : 0);
      }
      else
      {
        cur = (mVolumCustomMainIdx >= 0 && mVolumCustomMainIdx < C) ? (N + mVolumCustomMainIdx) : mVolumAmpIdx;
      }
      const int dir = (key.VK == kVK_UP) ? -1 : 1;
      const int newPos = ((cur + dir) % total + total) % total;

      _ClearVoLumKnobSelection();
      if (!targetSupport)
        _VolumSaveCurrentToSettings();

      if (newPos >= N)
      {
        const int cIdx = newPos - N;
        _VolumSelectCustomAmpForFocusedLane(cIdx);
        if (auto* pGfx = GetUI())
          if (auto* atlas = pGfx->GetControlWithTag(kCtrlTagVoLumSonicAtlas))
            atlas->As<VoLumSonicAtlasControl>()->ScrollToRevealCustom(cIdx);
        return true;
      }

      _VolumSelectFactoryAmpForFocusedLane(newPos);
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
      if (mVolumBuildStageMode != volum::build_b::StageMode::Atlas)
      {
        _VolumSetBuildStageMode(volum::build_b::StageMode::Atlas);
        return true;
      }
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
