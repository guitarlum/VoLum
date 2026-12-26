// VoLumBuildBRuntime.inc.cpp -- Entry B Round 4 (The Sonic Atlas & Studio Board)
// runtime glue, A/B compare, stationary Sculpt Console drawer placement,
// full 38-parameter Rig Sheet telemetry, and equality-gated UI sync.
// Tail-#included into NeuralAmpModeler.cpp; not a separate build target.

namespace
{

inline void MoveBuildBControl(iplug::igraphics::IControl* c, const iplug::igraphics::IRECT& r)
{
  if (!c)
    return;
  const auto cur = c->GetRECT();
  if (std::fabs(cur.L - r.L) > 0.25f || std::fabs(cur.T - r.T) > 0.25f || std::fabs(cur.R - r.R) > 0.25f
      || std::fabs(cur.B - r.B) > 0.25f)
    c->SetTargetAndDrawRECTs(r);
}

inline const char* BuildBDivisionLabel(int idx)
{
  static constexpr const char* kDivs[8] = {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"};
  return kDivs[std::clamp(idx, 0, 7)];
}

inline const char* BuildBOktaverbVoiceLabel(int subMode)
{
  static constexpr const char* kVoices[3] = {"HALO", "SHIMMER", "BLOOM"};
  return kVoices[std::clamp(subMode, 0, 2)];
}

inline const char* BuildBDelayAgeLabel(int delayMode)
{
  switch (delayMode)
  {
    case volum::kVoLumDelayModeDigital: return "GRIT";
    case volum::kVoLumDelayModeAnalog: return "WEAR";
    case volum::kVoLumDelayModeReverse: return "BLOOM";
    default: return "AGE";
  }
}

inline void SetSheetCell(volum::build_b::RackUnitState& u, int idx, const char* label, const char* value, float norm,
                         bool hasBar = true)
{
  if (idx < 0 || idx >= 6)
    return;
  auto& cell = u.sheetParams[static_cast<size_t>(idx)];
  cell.label = label;
  cell.value = value;
  cell.norm = std::clamp(norm, 0.f, 1.f);
  cell.hasBar = hasBar;
  if (idx + 1 > u.sheetParamCount)
    u.sheetParamCount = idx + 1;
}

} // namespace

volum::build_b::AmpRef NeuralAmpModeler::_VolumCurrentAmpRef() const
{
  if (mVolumCustomMainIdx >= 0 && !mVolumCustomMainId.empty())
    return volum::build_b::AmpRef::Custom(mVolumCustomMainId);
  return volum::build_b::AmpRef::Factory(mVolumAmpIdx);
}

std::string NeuralAmpModeler::_VolumDisplayNameForAmpRef(const volum::build_b::AmpRef& ref) const
{
  if (ref.isCustom)
  {
    const int idx = volum::custom::CustomAmpIndexById(ref.customId);
    const auto& names = volum::custom::MockCustomAmps();
    if (idx >= 0 && idx < static_cast<int>(names.size()))
      return names[static_cast<size_t>(idx)];
    return "Custom Amp";
  }
  return volum::atlas::MetaForAmp(ref.factoryIdx).shortName;
}

void NeuralAmpModeler::_VolumSetBuildStageMode(volum::build_b::StageMode mode)
{
  if (mVolumBuildStageMode == mode)
    return;
  _ClearVoLumKnobSelection();
  mVolumBuildStageMode = mode;
  if (mode == volum::build_b::StageMode::RigSheet)
    mVolumAtlasPickingSupport = false;
  if (auto* pGfx = GetUI())
  {
    for (int tag : kVoLumDropdownTags)
      if (auto* menu = pGfx->GetControlWithTag(tag))
        menu->Hide(true);
    if (auto* dossier = pGfx->GetControlWithTag(kCtrlTagVoLumAmpDossier))
      dossier->As<VoLumAmpDossierControl>()->SetHoverPreview({});
  }
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_VolumSetExpandedRackFx(volum::build_b::RackUnit unit)
{
  mVolumExpandedRackFx = volum::build_b::IsValidRackUnit(unit) ? unit : volum::build_b::RackUnit::None;
  if (volum::build_b::IsValidRackUnit(mVolumExpandedRackFx))
  {
    mVolumExpandedSection = volum::build_b::IsPreUnit(mVolumExpandedRackFx) ? EVoLumSection::PRE : EVoLumSection::POST;
    mVolumFocusedEffect = volum::build_b::EffectFocusForRackUnit(mVolumExpandedRackFx);
  }
  else
  {
    mVolumExpandedSection = EVoLumSection::AMP;
    mVolumFocusedEffect = EVoLumEffectFocus::AMP;
  }
  _ClearVoLumKnobSelection();
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_VolumSelectFactoryAmpForFocusedLane(int ampIdx)
{
  if (ampIdx < 0 || ampIdx >= volum::kAmpCount)
    return;
  const bool dualActive = GetParam(kDualAmpActive)->Bool();
  const bool targetSupport = dualActive && (mVolumDualAmpFocusedSupport || mVolumAtlasPickingSupport);
  if (targetSupport)
  {
    _VolumSetSupportAmp(ampIdx);
    mVolumDualAmpFocusedSupport = true;
    mVolumAtlasPickingSupport = false;
    _VolumApplyFocusedLaneCabs();
    _UpdateVoLumLayout();
    _UpdateVoLumKeyboardFocusHint();
    return;
  }
  _VolumSelectFactoryAmp(ampIdx);
}

void NeuralAmpModeler::_VolumSelectCustomAmpForFocusedLane(int customIdx)
{
  const auto& names = volum::custom::MockCustomAmps();
  if (customIdx < 0 || customIdx >= static_cast<int>(names.size()))
    return;
  const bool dualActive = GetParam(kDualAmpActive)->Bool();
  const bool targetSupport = dualActive && (mVolumDualAmpFocusedSupport || mVolumAtlasPickingSupport);
  if (targetSupport)
  {
    _VolumSetSupportCustom(customIdx);
    mVolumDualAmpFocusedSupport = true;
    mVolumAtlasPickingSupport = false;
    _VolumApplyFocusedLaneCabs();
    _UpdateVoLumLayout();
    _UpdateVoLumKeyboardFocusHint();
    return;
  }
  _VolumSelectCustomAmp(customIdx);
}

void NeuralAmpModeler::_VolumSelectFocusedLaneChannel(int newIdx)
{
  if (newIdx < 0)
    return;
  const bool supportFocus = _VolumSupportFocused();
  if (supportFocus)
  {
    if (mVolumCustomSupportIdx >= 0)
    {
      const auto amp = volum::custom::CustomAmpAt(mVolumCustomSupportIdx);
      const auto chans = volum::custom::AssignedChannels(amp);
      if (newIdx < static_cast<int>(chans.size()))
      {
        const int chosen = chans[static_cast<size_t>(newIdx)];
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
    if (newIdx < static_cast<int>(mVolumSupportChannelLabels.size()))
    {
      GetParam(kSupportChannelIdx)->Set(newIdx);
      SendParameterValueFromDelegate(kSupportChannelIdx, GetParam(kSupportChannelIdx)->GetNormalized(), true);
      if (auto* pGfx = GetUI())
        if (auto* stepper = pGfx->GetControlWithTag(kCtrlTagVoLumSupportChannelStep))
          stepper->As<VoLumChannelStepControl>()->SetChannels(mVolumSupportChannelLabels, newIdx);
      mVolumSupportNeedsLoad.store(true);
      mVolumSettingsDirty = true;
      _VolumMarkPresetDirty();
      _VolumSyncBuildBControls();
    }
    return;
  }

  if (mVolumCustomMainIdx >= 0)
  {
    const auto amp = volum::custom::CustomAmpAt(mVolumCustomMainIdx);
    const auto chans = volum::custom::AssignedChannels(amp);
    if (newIdx < static_cast<int>(chans.size()) && !_VolumActiveScene().activeIrId.empty()
        && !volum::custom::ChannelHasDirect(amp, chans[static_cast<size_t>(newIdx)]))
      _VolumClearIR(false, /*deferToCabSwap=*/true);
    mVolumChannelIdx = std::clamp(newIdx, 0, std::max(0, static_cast<int>(chans.size()) - 1));
    _VolumApplyCustomMainCabs(mVolumCustomMainIdx, false);
    mVolumSettingsDirty = true;
    _VolumMarkPresetDirty();
    _VolumSyncBuildBControls();
    return;
  }

  if (newIdx < static_cast<int>(mVolumChannelLabels.size()))
  {
    mVolumChannelIdx = newIdx;
    mVolumAmpSettings[mVolumAmpIdx].channelIdx = newIdx;
    if (auto* pGfx = GetUI())
      if (auto* stepper = pGfx->GetControlWithTag(kCtrlTagVoLumChannelStep))
        stepper->As<VoLumChannelStepControl>()->SetChannels(mVolumChannelLabels, newIdx);
    mVolumSettingsDirty = true;
    mVolumNeedsLoad.store(true);
    _VolumMarkPresetDirty();
    _VolumSyncBuildBControls();
  }
}

void NeuralAmpModeler::_VolumSetAtlasDualFocus(bool supportFocused)
{
  if (!GetParam(kDualAmpActive)->Bool())
    return;
  if (supportFocused)
  {
    if (_VolumHasSupportAmp())
    {
      mVolumDualAmpFocusedSupport = true;
      mVolumAtlasPickingSupport = false;
      _VolumApplyFocusedLaneCabs();
      _UpdateVoLumLayout();
    }
    else
    {
      mVolumAtlasPickingSupport = true;
      _VolumSyncBuildBControls();
    }
  }
  else
  {
    mVolumAtlasPickingSupport = false;
    mVolumDualAmpFocusedSupport = false;
    _VolumApplyFocusedLaneCabs();
    _UpdateVoLumLayout();
  }
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_VolumAdjustRackHeadlineParam(volum::build_b::RackUnit unit, float deltaNorm, int phase)
{
  using volum::build_b::RackUnit;
  auto paramForUnit = [this](RackUnit u) -> int {
    switch (u)
    {
      case RackUnit::Pitch:
        return (GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose) ? kPrePitchSemitones
                                                                                   : kPrePitchOctDown;
      case RackUnit::Comp: return kPreCompAmount;
      case RackUnit::Nam1: return kPreNam1Gain;
      case RackUnit::Nam2: return kPreNam2Gain;
      case RackUnit::Chorus: return kChorusMix;
      case RackUnit::Delay: return GetParam(kDelaySync)->Bool() ? kDelayDivision : kDelayTime;
      case RackUnit::Reverb: return kReverbMix;
      case RackUnit::Tremolo: return GetParam(kTremoloSync)->Bool() ? kTremoloDivision : kTremoloDepth;
      default: return -1;
    }
  };

  if (phase == 0)
  {
    const int pIdx = paramForUnit(unit);
    if (pIdx < 0)
      return;
    mVolumRackDragParam = pIdx;
    mVolumRackDragNorm = GetParam(pIdx)->GetNormalized();
    BeginInformHostOfParamChangeFromUI(pIdx);
    return;
  }
  if (phase == 1)
  {
    if (mVolumRackDragParam < 0)
      return;
    mVolumRackDragNorm = std::clamp(mVolumRackDragNorm + static_cast<double>(deltaNorm), 0.0, 1.0);
    SendParameterValueFromUI(mVolumRackDragParam, mVolumRackDragNorm);
    return;
  }
  if (phase == 2 && mVolumRackDragParam >= 0)
  {
    EndInformHostOfParamChangeFromUI(mVolumRackDragParam);
    mVolumRackDragParam = -1;
  }
}

void NeuralAmpModeler::_VolumToggleCompareAB()
{
  const auto cur = _VolumCurrentAmpRef();
  if (!mVolumCompareHistory.CanCompare(cur))
    return;
  const auto target = mVolumCompareHistory.ToggleTarget(cur);
  if (target == cur)
    return;

  if (target.isCustom)
  {
    const int idx = volum::custom::CustomAmpIndexById(target.customId);
    if (idx >= 0)
    {
      _VolumSelectCustomAmp(idx);
      return;
    }
    mVolumCompareHistory.OnCustomDeleted(target.customId);
    _VolumSyncBuildBControls();
    return;
  }
  _VolumSelectFactoryAmp(target.factoryIdx);
}

void NeuralAmpModeler::_VolumPinCompareSlot(bool isSlotA, const volum::build_b::AmpRef& ref)
{
  mVolumCompareHistory.PinSlot(isSlotA, ref);
  _VolumSyncBuildBControls();
}

void NeuralAmpModeler::_VolumToggleHoldPedals()
{
  const bool next = !(mVolumPreLocked && mVolumPostLocked);
  _VolumSetPreLocked(next);
  _VolumSetPostLocked(next);
  _VolumSyncBuildBControls();
}

void NeuralAmpModeler::_VolumOpenCustomAmpBuilder()
{
  if (auto* pGfx = GetUI())
    if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
      ov->As<VoLumCustomOverlayControl>()->ShowBuilder(false, nullptr);
}

void NeuralAmpModeler::_VolumEditCustomAmp(int customIdx)
{
  const auto& names = volum::custom::MockCustomAmps();
  const char* nm = (customIdx >= 0 && customIdx < static_cast<int>(names.size()))
                     ? names[static_cast<size_t>(customIdx)].c_str()
                     : nullptr;
  if (auto* pGfx = GetUI())
    if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
      ov->As<VoLumCustomOverlayControl>()->ShowBuilder(true, nm, customIdx);
}

void NeuralAmpModeler::_VolumDeleteCustomAmp(int customIdx)
{
  auto* pGfx = GetUI();
  if (!pGfx)
    return;
  const auto& names = volum::custom::MockCustomAmps();
  const std::string nm =
    (customIdx >= 0 && customIdx < static_cast<int>(names.size())) ? names[static_cast<size_t>(customIdx)] : "";
  const std::string deleteId = volum::custom::CustomAmpIdAt(customIdx);
  const std::string confirmBody = _VolumPlanLibraryDelete(volum::rig::LibraryKind::CustomAmp, deleteId, nm);

  auto doDelete = [this, customIdx, deleteId]() {
    const int target = volum::ResolveConfirmRowIndex(deleteId, customIdx, volum::custom::CustomAmpIndexById(deleteId));
    if (target < 0)
      return;
    volum::custom::RemoveCustomAmp(target);
    if (volum::custom::Store().TakeWriteFailure())
    {
      VOLUM_LOG("library", "custom amp deleted in the UI but the library write failed");
      if (auto* gfx = GetUI())
        _ShowMessageBox(
          gfx, "Your library could not be saved - this change will be lost.", "VoLum", EMsgBoxType::kMB_OK);
    }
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

    mVolumCompareHistory.OnCustomDeleted(deleteId);
    _VolumApplyPendingRigRepair();
    _VolumSyncPresetOwner();
    _VolumRefreshPresetBar();
    _VolumSyncBuildBControls();
  };

  if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumConfirm))
    dlg->As<VoLumConfirmDialogControl>()->Show("Delete?", confirmBody, doDelete);
  else
    doDelete();
}

void NeuralAmpModeler::_VolumPositionExpandedRackDrawer(IGraphics* pGfx, const volum::build_b::Rect& drawer)
{
  using namespace volum::build_b;
  if (!pGfx || !IsValidRackUnit(mVolumExpandedRackFx) || drawer.Empty())
    return;

  const auto& refs = mVolumBuildBDrawerRefs;
  auto placeTriplet = [&](const VoLumBuildBKnobTriplet& t, const DrawerSlots& s, int slotIdx) {
    MoveBuildBControl(t.label, s.labelRects[static_cast<size_t>(slotIdx)].As<IRECT>());
    MoveBuildBControl(t.knob, s.knobRects[static_cast<size_t>(slotIdx)].As<IRECT>());
    MoveBuildBControl(t.value, s.valueRects[static_cast<size_t>(slotIdx)].As<IRECT>());
  };
  auto placeStepperInSlot = [&](IControl* lbl, IControl* step, const DrawerSlots& s, int slotIdx) {
    MoveBuildBControl(lbl, s.labelRects[static_cast<size_t>(slotIdx)].As<IRECT>());
    if (step)
    {
      const Rect& kr = s.knobRects[static_cast<size_t>(slotIdx)];
      const float stepH = 28.f;
      const IRECT sr(kr.MW() - 36.f, kr.MH() - stepH * 0.5f, kr.MW() + 36.f, kr.MH() + stepH * 0.5f);
      MoveBuildBControl(step, sr);
    }
  };
  auto placeToggle = [&](const VoLumBuildBTogglePair& p, const Rect& swR, const Rect& lblR) {
    MoveBuildBControl(p.sw, swR.As<IRECT>());
    MoveBuildBControl(p.label, lblR.As<IRECT>());
  };

  switch (mVolumExpandedRackFx)
  {
    case RackUnit::Pitch:
    {
      const bool isTrans = (GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose);
      const DrawerSlots s = ComputeDrawerSlots(drawer, isTrans ? 3 : 4, true);
      if (isTrans)
      {
        for (int i = 0; i < 3; ++i)
          placeTriplet(refs.pitchTrans[static_cast<size_t>(i)], s, i);
        MoveBuildBControl(refs.pitchTransCharPill, s.subPillRect.As<IRECT>());
      }
      else
      {
        for (int i = 0; i < 4; ++i)
          placeTriplet(refs.pitchOct[static_cast<size_t>(i)], s, i);
        MoveBuildBControl(refs.pitchVoicingPill, s.subPillRect.As<IRECT>());
      }
      break;
    }
    case RackUnit::Comp:
    {
      const DrawerSlots s = ComputeDrawerSlots(drawer, 4, false);
      for (int i = 0; i < 4; ++i)
        placeTriplet(refs.comp[static_cast<size_t>(i)], s, i);
      break;
    }
    case RackUnit::Nam1:
    {
      const DrawerSlots s = ComputeDrawerSlots(drawer, 6, false);
      for (int i = 0; i < 6; ++i)
        placeTriplet(refs.nam1[static_cast<size_t>(i)], s, i);
      break;
    }
    case RackUnit::Nam2:
    {
      const DrawerSlots s = ComputeDrawerSlots(drawer, 6, false);
      for (int i = 0; i < 6; ++i)
        placeTriplet(refs.nam2[static_cast<size_t>(i)], s, i);
      break;
    }
    case RackUnit::Chorus:
    {
      const DrawerSlots s = ComputeDrawerSlots(drawer, 5, false);
      for (int i = 0; i < 5; ++i)
        placeTriplet(refs.chorus[static_cast<size_t>(i)], s, i);
      break;
    }
    case RackUnit::Delay:
    {
      const bool isReverse = (GetParam(kDelayMode)->Int() == volum::kVoLumDelayModeReverse);
      const DrawerSlots s = ComputeDrawerSlots(drawer, 5, true);
      placeTriplet(refs.delay[0], s, 0);
      placeStepperInSlot(refs.delayDivLabel, mVolumDelayDivStep, s, 0);
      for (int i = 1; i < 5; ++i)
        placeTriplet(refs.delay[static_cast<size_t>(i)], s, i);
      if (isReverse)
      {
        placeToggle(refs.delaySync, s.subToggleSingleSwitch, s.subToggleSingleLabel);
      }
      else
      {
        placeToggle(refs.delayPingPong, s.subToggleLeftSwitch, s.subToggleLeftLabel);
        placeToggle(refs.delaySync, s.subToggleRightSwitch, s.subToggleRightLabel);
      }
      break;
    }
    case RackUnit::Reverb:
    {
      const bool isOkta = (GetParam(kReverbMode)->Int() == volum::kVoLumReverbModeOktaverb);
      const DrawerSlots s = ComputeDrawerSlots(drawer, isOkta ? 5 : 4, isOkta);
      const int n = isOkta ? 5 : 4;
      for (int i = 0; i < n; ++i)
        placeTriplet(refs.reverb[static_cast<size_t>(i)], s, i);
      if (isOkta)
        MoveBuildBControl(mVolumReverbSubModePill, s.subPillRect.As<IRECT>());
      break;
    }
    case RackUnit::Tremolo:
    {
      const bool isHarm = (GetParam(kTremoloMode)->Int() == volum::kVoLumTremoloModeHarmonic);
      const DrawerSlots s = ComputeDrawerSlots(drawer, isHarm ? 5 : 4, true);
      placeTriplet(refs.tremolo[0], s, 0);
      placeStepperInSlot(refs.tremoloDivLabel, mVolumTremoloDivStep, s, 0);
      const int n = isHarm ? 5 : 4;
      for (int i = 1; i < n; ++i)
        placeTriplet(refs.tremolo[static_cast<size_t>(i)], s, i);
      placeToggle(refs.tremoloSync, s.subToggleSingleSwitch, s.subToggleSingleLabel);
      break;
    }
    default: break;
  }
}

void NeuralAmpModeler::_VolumSyncBuildBControls(IGraphics* pGfx)
{
  using namespace volum::build_b;
  if (!pGfx)
    pGfx = GetUI();
  if (!pGfx)
    return;

  const auto curRef = _VolumCurrentAmpRef();
  const bool dualActive = GetParam(kDualAmpActive)->Bool();
  const bool supportFocus = dualActive && (mVolumDualAmpFocusedSupport || mVolumAtlasPickingSupport);
  const auto& customNames = volum::custom::MockCustomAmps();
  const auto& customArts = volum::custom::MockCustomAmpArts();
  const int customCount = static_cast<int>(customNames.size());

  // 1. Header 3-Segment Stage Switcher [ ATLAS | RIG SHEET | VAULT (N) ]
  if (auto* pivot = pGfx->GetControlWithTag(kCtrlTagVoLumViewPivot))
    pivot->As<VoLumViewPivotControl>()->SetState(mVolumBuildStageMode, customCount);

  // 2. Header A/B Compare Pill (strict current <-> previous or pinned pair)
  if (auto* cmp = pGfx->GetControlWithTag(kCtrlTagVoLumCompareAB))
  {
    const bool canCompare = mVolumCompareHistory.CanCompare(curRef);
    const auto targetRef = mVolumCompareHistory.ToggleTarget(curRef);
    const std::string targetName = canCompare ? _VolumDisplayNameForAmpRef(targetRef) : "";
    const bool pinned = mVolumCompareHistory.AnyPinned();
    int activePinSlot = -1;
    if (mVolumCompareHistory.IsPinnedA(curRef))
      activePinSlot = 0;
    else if (mVolumCompareHistory.IsPinnedB(curRef))
      activePinSlot = 1;
    std::string tip;
    if (!canCompare)
      tip = "Visit another amp (or click PIN A / PIN B) to enable A/B compare";
    else if (mVolumCompareHistory.hasPinA && mVolumCompareHistory.hasPinB)
      tip = "Pinned A (" + _VolumDisplayNameForAmpRef(mVolumCompareHistory.pinA) + ") <-> B ("
            + _VolumDisplayNameForAmpRef(mVolumCompareHistory.pinB) + ")  [Jump to " + targetName + "]";
    else
      tip = "Jump to " + targetName + " (A/B compare)";
    cmp->As<VoLumCompareABControl>()->SetState(canCompare, targetName, tip, pinned, activePinSlot);
  }

  // 3. Live Interactive Amp Dossier (under Hero on right side of Upper Stage)
  if (auto* dossier = pGfx->GetControlWithTag(kCtrlTagVoLumAmpDossier))
  {
    DossierSnapshot ds;
    ds.dualActive = dualActive;
    ds.supportFocused = supportFocus;
    ds.customCount = customCount;
    ds.stageMode = mVolumBuildStageMode;

    const int supFactory = GetParam(kSupportAmpIdx)->Int();
    const bool supIsCustom = (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < customCount);
    const bool supEmpty = (!supIsCustom && (supFactory < 0 || supFactory >= volum::kAmpCount));
    ds.supportEmpty = supEmpty;

    AmpRef dossierRef = curRef;
    if (supportFocus)
    {
      if (supIsCustom)
      {
        ds.isCustom = true;
        ds.customArtId = (mVolumCustomSupportIdx < static_cast<int>(customArts.size()))
                           ? customArts[static_cast<size_t>(mVolumCustomSupportIdx)]
                           : 0;
        ds.ampName = customNames[static_cast<size_t>(mVolumCustomSupportIdx)];
        ds.ampId = volum::custom::CustomAmpIdAt(mVolumCustomSupportIdx);
        dossierRef = AmpRef::Custom(ds.ampId);
      }
      else if (!supEmpty)
      {
        ds.isCustom = false;
        ds.factoryIdx = supFactory;
        ds.ampName = volum::kAmps[supFactory].displayName;
        dossierRef = AmpRef::Factory(supFactory);
      }
      else
      {
        ds.isCustom = false;
        ds.factoryIdx = mVolumAmpIdx;
        ds.ampName = "Pick Support Amp";
      }
    }
    else if (mVolumCustomMainIdx >= 0 && mVolumCustomMainIdx < customCount)
    {
      ds.isCustom = true;
      ds.customArtId = (mVolumCustomMainIdx < static_cast<int>(customArts.size()))
                         ? customArts[static_cast<size_t>(mVolumCustomMainIdx)]
                         : 0;
      ds.ampName = customNames[static_cast<size_t>(mVolumCustomMainIdx)];
      ds.ampId = mVolumCustomMainId;
      dossierRef = AmpRef::Custom(mVolumCustomMainId);
    }
    else
    {
      ds.isCustom = false;
      ds.factoryIdx = mVolumAmpIdx;
      ds.ampName = volum::kAmps[mVolumAmpIdx].displayName;
      dossierRef = AmpRef::Factory(mVolumAmpIdx);
    }

    ds.pinnedA = mVolumCompareHistory.IsPinnedA(dossierRef);
    ds.pinnedB = mVolumCompareHistory.IsPinnedB(dossierRef);
    dossier->As<VoLumAmpDossierControl>()->SetSnapshot(ds);
  }

  // 4. Build Stationary 9-Module Signal Board & Full 38-Param Rig Sheet Snapshot
  RackSnapshot rs;
  rs.expanded = mVolumExpandedRackFx;
  rs.preLocked = mVolumPreLocked;
  rs.preDirty = mVolumPreLocked && mVolumPreLockUiDirty;
  rs.postLocked = mVolumPostLocked;
  rs.postDirty = mVolumPostLocked && mVolumPostLockUiDirty;
  rs.dualActive = dualActive;
  rs.supportFocused = dualActive && mVolumDualAmpFocusedSupport;

  // AMP core tile summary (short name + CH & Cab/IR tag)
  {
    const bool laneSup = rs.supportFocused;
    const int laneCustom = laneSup ? mVolumCustomSupportIdx : mVolumCustomMainIdx;
    const int laneFactory = laneSup ? GetParam(kSupportAmpIdx)->Int() : mVolumAmpIdx;
    if (laneCustom >= 0 && laneCustom < customCount)
      rs.ampShortName = customNames[static_cast<size_t>(laneCustom)];
    else if (laneFactory >= 0 && laneFactory < volum::kAmpCount)
      rs.ampShortName = volum::atlas::MetaForAmp(laneFactory).shortName;
    else
      rs.ampShortName = "Pick Sup";

    std::string chStr = "CH1";
    if (laneCustom >= 0 && laneCustom < customCount)
    {
      const int chNum = laneSup ? mVolumCustomSupportChannel : mVolumCustomMainChannel;
      chStr = "CH" + std::to_string(std::max(1, chNum));
    }
    else
    {
      const auto& labels = laneSup ? mVolumSupportChannelLabels : mVolumChannelLabels;
      const int chIdx = laneSup ? GetParam(kSupportChannelIdx)->Int() : mVolumChannelIdx;
      if (chIdx >= 0 && chIdx < static_cast<int>(labels.size()) && !labels[static_cast<size_t>(chIdx)].empty())
        chStr = labels[static_cast<size_t>(chIdx)];
    }

    const std::string& irId = laneSup ? _VolumActiveScene().supportActiveIrId : _VolumActiveScene().activeIrId;
    std::string cabStr;
    if (!irId.empty())
      cabStr = "IR";
    else
    {
      static constexpr const char* kSpkShort[4] = {"No Cab", "G12", "G65", "V30"};
      const int spk =
        laneSup ? std::clamp(GetParam(kSupportSpeakerIdx)->Int(), 0, 3) : std::clamp(mVolumSpeakerIdx, 0, 3);
      cabStr = kSpkShort[spk];
    }
    rs.ampChCabSummary = chStr + " \xC2\xB7 " + cabStr;
  }

  char buf[64];

  // Pitch (4 params in Transpose, 5 params in Octaver)
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Pitch)];
    u.active = GetParam(kPrePitchActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kPrePitchMode)->Int(), 0, 1);
    if (u.modeIdx == volum::kVoLumPitchModeTranspose)
    {
      const int st = static_cast<int>(std::round(GetParam(kPrePitchSemitones)->Value()));
      const int mx = static_cast<int>(std::round(GetParam(kPrePitchMix)->Value() * 100.0));
      const double lv = GetParam(kPrePitchLevel)->Value();
      const int ch = GetParam(kPrePitchTransChar)->Int();
      std::snprintf(buf, sizeof(buf), "%+d st", st);
      u.faderValue = buf;
      u.faderNorm = static_cast<float>(GetParam(kPrePitchSemitones)->GetNormalized());

      SetSheetCell(u, 0, "SEMI", buf, u.faderNorm);
      std::snprintf(buf, sizeof(buf), "%d%%", mx);
      SetSheetCell(u, 1, "MIX", buf, static_cast<float>(GetParam(kPrePitchMix)->GetNormalized()));
      std::snprintf(buf, sizeof(buf), "%+.1fdB", lv);
      SetSheetCell(u, 2, "LEVEL", buf, static_cast<float>(GetParam(kPrePitchLevel)->GetNormalized()));
      SetSheetCell(u, 3, "TRACK", (ch == volum::kVoLumPitchCharacterPoly) ? "POLY" : "INSTANT",
                   (ch == volum::kVoLumPitchCharacterPoly) ? 1.f : 0.f, false);
    }
    else
    {
      const int dn = static_cast<int>(std::round(GetParam(kPrePitchOctDown)->Value() * 100.0));
      const int up = static_cast<int>(std::round(GetParam(kPrePitchOctUp)->Value() * 100.0));
      const int dr = static_cast<int>(std::round(GetParam(kPrePitchDry)->Value() * 100.0));
      const double lv = GetParam(kPrePitchLevel)->Value();
      const int vc = GetParam(kPrePitchVoicing)->Int();
      std::snprintf(buf, sizeof(buf), "Dn %d%%", dn);
      u.faderValue = buf;
      u.faderNorm = static_cast<float>(GetParam(kPrePitchOctDown)->GetNormalized());

      std::snprintf(buf, sizeof(buf), "%d%%", dn);
      SetSheetCell(u, 0, "OCT DN", buf, u.faderNorm);
      std::snprintf(buf, sizeof(buf), "%d%%", up);
      SetSheetCell(u, 1, "OCT UP", buf, static_cast<float>(GetParam(kPrePitchOctUp)->GetNormalized()));
      std::snprintf(buf, sizeof(buf), "%d%%", dr);
      SetSheetCell(u, 2, "DRY", buf, static_cast<float>(GetParam(kPrePitchDry)->GetNormalized()));
      std::snprintf(buf, sizeof(buf), "%+.1fdB", lv);
      SetSheetCell(u, 3, "LEVEL", buf, static_cast<float>(GetParam(kPrePitchLevel)->GetNormalized()));
      SetSheetCell(u, 4, "VOICE", (vc == 0) ? "VINTAGE" : "MODERN", vc == 0 ? 0.f : 1.f, false);
    }
  }

  // Comp (4 params: INPUT, ATTACK, RELEASE, OUTPUT)
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Comp)];
    u.active = GetParam(kPreCompActive)->Bool();
    const double amt = GetParam(kPreCompAmount)->Value();
    const double atk = GetParam(kPreCompAttack)->Value();
    const double rel = GetParam(kPreCompRelease)->Value();
    const double out = GetParam(kPreCompLevel)->Value();
    std::snprintf(buf, sizeof(buf), "In %.1f", amt);
    u.faderValue = buf;
    u.faderNorm = static_cast<float>(GetParam(kPreCompAmount)->GetNormalized());

    std::snprintf(buf, sizeof(buf), "%.1f", amt);
    SetSheetCell(u, 0, "INPUT", buf, u.faderNorm);
    std::snprintf(buf, sizeof(buf), "%.1fms", atk);
    SetSheetCell(u, 1, "ATTACK", buf, static_cast<float>(GetParam(kPreCompAttack)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.0fms", rel);
    SetSheetCell(u, 2, "RELEASE", buf, static_cast<float>(GetParam(kPreCompRelease)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%+.1fdB", out);
    SetSheetCell(u, 3, "OUTPUT", buf, static_cast<float>(GetParam(kPreCompLevel)->GetNormalized()));
  }

  // NAM 1 & NAM 2 (6 params each: GAIN, BASS, MID, MID Hz, TREBLE, LEVEL)
  auto fillNam = [&](RackUnit ru, int activeP, int capP, int gainP, int bassP, int midP, int midFreqP, int trebleP,
                     int lvlP) {
    auto& u = rs.units[static_cast<size_t>(ru)];
    u.active = GetParam(activeP)->Bool();
    const int capIdx = GetParam(capP)->Int();
    u.captureLoaded = (capIdx > 0);
    const char* fallback = (ru == RackUnit::Nam1) ? "NAM 1" : "NAM 2";
    u.captureName = u.captureLoaded ? _VolumGetPreCaptureShortLabel(capIdx, fallback) : "";
    const double gn = GetParam(gainP)->Value();
    std::snprintf(buf, sizeof(buf), "%+.1fdB", gn);
    u.faderValue = buf;
    u.faderNorm = static_cast<float>(GetParam(gainP)->GetNormalized());

    SetSheetCell(u, 0, "GAIN", buf, u.faderNorm);
    std::snprintf(buf, sizeof(buf), "%.1f", GetParam(bassP)->Value());
    SetSheetCell(u, 1, "BASS", buf, static_cast<float>(GetParam(bassP)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.1f", GetParam(midP)->Value());
    SetSheetCell(u, 2, "MID", buf, static_cast<float>(GetParam(midP)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.0fHz", GetParam(midFreqP)->Value());
    SetSheetCell(u, 3, "MID Hz", buf, static_cast<float>(GetParam(midFreqP)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.1f", GetParam(trebleP)->Value());
    SetSheetCell(u, 4, "TREBLE", buf, static_cast<float>(GetParam(trebleP)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%+.1fdB", GetParam(lvlP)->Value());
    SetSheetCell(u, 5, "LEVEL", buf, static_cast<float>(GetParam(lvlP)->GetNormalized()));
  };
  fillNam(RackUnit::Nam1, kPreNam1Active, kPreNam1Capture, kPreNam1Gain, kPreNam1Bass, kPreNam1Mid, kPreNam1MidFreq,
          kPreNam1Treble, kPreNam1Level);
  fillNam(RackUnit::Nam2, kPreNam2Active, kPreNam2Capture, kPreNam2Gain, kPreNam2Bass, kPreNam2Mid, kPreNam2MidFreq,
          kPreNam2Treble, kPreNam2Level);

  // Chorus (5 params: RATE, DEPTH, TONE, WIDTH, MIX)
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Chorus)];
    u.active = GetParam(kChorusActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kChorusMode)->Int(), 0, 3);
    const int rt = static_cast<int>(std::round(GetParam(kChorusRate)->Value() * 100.0));
    const int dp = static_cast<int>(std::round(GetParam(kChorusDepth)->Value() * 100.0));
    const int tn = static_cast<int>(std::round(GetParam(kChorusTone)->Value() * 100.0));
    const int wd = static_cast<int>(std::round(GetParam(kChorusWidth)->Value() * 100.0));
    const int mx = static_cast<int>(std::round(GetParam(kChorusMix)->Value() * 100.0));
    std::snprintf(buf, sizeof(buf), "Mix %d%%", mx);
    u.faderValue = buf;
    u.faderNorm = static_cast<float>(GetParam(kChorusMix)->GetNormalized());

    std::snprintf(buf, sizeof(buf), "%d%%", rt);
    SetSheetCell(u, 0, "RATE", buf, static_cast<float>(GetParam(kChorusRate)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", dp);
    SetSheetCell(u, 1, "DEPTH", buf, static_cast<float>(GetParam(kChorusDepth)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", tn);
    SetSheetCell(u, 2, "TONE", buf, static_cast<float>(GetParam(kChorusTone)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", wd);
    SetSheetCell(u, 3, "WIDTH", buf, static_cast<float>(GetParam(kChorusWidth)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", mx);
    SetSheetCell(u, 4, "MIX", buf, u.faderNorm);
  }

  // Delay (all 6 slots: TIME/DIV, FDBK, MIX, TONE, GRIT/WEAR/BLOOM, PP+SYNC)
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Delay)];
    u.active = GetParam(kDelayActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kDelayMode)->Int(), 0, 2);
    const bool sync = GetParam(kDelaySync)->Bool();
    const bool pp = GetParam(kDelayPingPong)->Bool();
    const bool isRev = (u.modeIdx == volum::kVoLumDelayModeReverse);
    if (sync)
    {
      const int divIdx = GetParam(kDelayDivision)->Int();
      u.faderValue = BuildBDivisionLabel(divIdx);
      u.faderNorm = static_cast<float>(GetParam(kDelayDivision)->GetNormalized());
      SetSheetCell(u, 0, "DIV", u.faderValue.c_str(), u.faderNorm);
    }
    else
    {
      std::snprintf(buf, sizeof(buf), "%dms", static_cast<int>(std::round(GetParam(kDelayTime)->Value())));
      u.faderValue = buf;
      u.faderNorm = static_cast<float>(GetParam(kDelayTime)->GetNormalized());
      SetSheetCell(u, 0, "TIME", buf, u.faderNorm);
    }
    std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::round(GetParam(kDelayFeedback)->Value() * 100.0)));
    SetSheetCell(u, 1, "FDBK", buf, static_cast<float>(GetParam(kDelayFeedback)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::round(GetParam(kDelayMix)->Value() * 100.0)));
    SetSheetCell(u, 2, "MIX", buf, static_cast<float>(GetParam(kDelayMix)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.1f", GetParam(kDelayTone)->Value());
    SetSheetCell(u, 3, "TONE", buf, static_cast<float>(GetParam(kDelayTone)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.1f", GetParam(kDelayAge)->Value());
    SetSheetCell(u, 4, BuildBDelayAgeLabel(u.modeIdx), buf, static_cast<float>(GetParam(kDelayAge)->GetNormalized()));

    std::string flags;
    if (!isRev)
      flags = pp ? "PP" : "MONO";
    else
      flags = "REV";
    flags += sync ? " \xC2\xB7 SYNC" : " \xC2\xB7 FREE";
    SetSheetCell(u, 5, "ROUTING", flags.c_str(), (pp || sync) ? 1.f : 0.f, false);
  }

  // Reverb (4 params Hall/Plate; 6 params Oktaverb)
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Reverb)];
    u.active = GetParam(kReverbActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kReverbMode)->Int(), 0, 2);
    const int mx = static_cast<int>(std::round(GetParam(kReverbMix)->Value() * 100.0));
    const double dc = GetParam(kReverbDecay)->Value();
    const double tn = GetParam(kReverbTone)->Value();
    const double pd = GetParam(kReverbPreDelay)->Value();
    std::snprintf(buf, sizeof(buf), "Mix %d%%", mx);
    u.faderValue = buf;
    u.faderNorm = static_cast<float>(GetParam(kReverbMix)->GetNormalized());

    std::snprintf(buf, sizeof(buf), "%d%%", mx);
    SetSheetCell(u, 0, "MIX", buf, u.faderNorm);
    std::snprintf(buf, sizeof(buf), "%.1fs", dc);
    SetSheetCell(u, 1, "DECAY", buf, static_cast<float>(GetParam(kReverbDecay)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.1f", tn);
    SetSheetCell(u, 2, "TONE", buf, static_cast<float>(GetParam(kReverbTone)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%.0fms", pd);
    SetSheetCell(u, 3, "PRE-DLY", buf, static_cast<float>(GetParam(kReverbPreDelay)->GetNormalized()));
    if (u.modeIdx == volum::kVoLumReverbModeOktaverb)
    {
      std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::round(GetParam(kReverbShimmer)->Value() * 100.0)));
      SetSheetCell(u, 4, "INTENS", buf, static_cast<float>(GetParam(kReverbShimmer)->GetNormalized()));
      SetSheetCell(u, 5, "VOICE", BuildBOktaverbVoiceLabel(GetParam(kReverbSubMode)->Int()), 1.f, false);
    }
  }

  // Tremolo (5 params Optical/Bias; 6 params Harmonic)
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Tremolo)];
    u.active = GetParam(kTremoloActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kTremoloMode)->Int(), 0, 2);
    const bool sync = GetParam(kTremoloSync)->Bool();
    const int dp = static_cast<int>(std::round(GetParam(kTremoloDepth)->Value() * 100.0));
    const int sh = static_cast<int>(std::round(GetParam(kTremoloShape)->Value() * 100.0));
    const int mx = static_cast<int>(std::round(GetParam(kTremoloMix)->Value() * 100.0));
    if (sync)
    {
      const int divIdx = GetParam(kTremoloDivision)->Int();
      u.faderValue = BuildBDivisionLabel(divIdx);
      u.faderNorm = static_cast<float>(GetParam(kTremoloDivision)->GetNormalized());
      SetSheetCell(u, 0, "DIV", u.faderValue.c_str(), u.faderNorm);
    }
    else
    {
      std::snprintf(buf, sizeof(buf), "Dp %d%%", dp);
      u.faderValue = buf;
      u.faderNorm = static_cast<float>(GetParam(kTremoloDepth)->GetNormalized());
      std::snprintf(buf, sizeof(buf), "%.1fHz", GetParam(kTremoloRate)->Value());
      SetSheetCell(u, 0, "RATE", buf, static_cast<float>(GetParam(kTremoloRate)->GetNormalized()));
    }
    std::snprintf(buf, sizeof(buf), "%d%%", dp);
    SetSheetCell(u, 1, "DEPTH", buf, static_cast<float>(GetParam(kTremoloDepth)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", sh);
    SetSheetCell(u, 2, "SHAPE", buf, static_cast<float>(GetParam(kTremoloShape)->GetNormalized()));
    std::snprintf(buf, sizeof(buf), "%d%%", mx);
    SetSheetCell(u, 3, "MIX", buf, static_cast<float>(GetParam(kTremoloMix)->GetNormalized()));
    SetSheetCell(u, 4, "SYNC", sync ? "TEMPO" : "FREE", sync ? 1.f : 0.f, false);
    if (u.modeIdx == volum::kVoLumTremoloModeHarmonic)
    {
      std::snprintf(buf, sizeof(buf), "%.0fHz", GetParam(kTremoloCrossover)->Value());
      SetSheetCell(u, 5, "X-OVER", buf, static_cast<float>(GetParam(kTremoloCrossover)->GetNormalized()));
    }
  }

  if (auto* rack = pGfx->GetControlWithTag(kCtrlTagVoLumLiveRack))
    rack->As<VoLumLiveRackControl>()->SyncState(rs);

  // 5. Far-Right Signal Rail (counts ONLY actually sounding pedals; armed-empty NAM excluded!)
  int preCount = 0;
  for (int i = 0; i < 4; ++i)
  {
    const auto ru = static_cast<RackUnit>(i);
    const auto& st = rs.units[static_cast<size_t>(i)];
    const bool sounding = RackUnitHasCapturePicker(ru) ? (st.active && st.captureLoaded) : st.active;
    if (sounding)
      ++preCount;
  }
  int postCount = 0;
  for (int i = 4; i < 8; ++i)
    if (rs.units[static_cast<size_t>(i)].active)
      ++postCount;

  const int focusedSection = IsValidRackUnit(mVolumExpandedRackFx) ? (IsPreUnit(mVolumExpandedRackFx) ? 0 : 2) : 1;
  if (auto* rail = pGfx->GetControlWithTag(kCtrlTagVoLumSignalRail))
    rail->As<VoLumSignalRailControl>()->SetState(preCount, postCount, mVolumPreLocked, mVolumPostLocked, dualActive,
                                                 mVolumBuildStageMode == StageMode::RigSheet, focusedSection);

  // 6. Upper Centerpiece Stage (2D Sonic Atlas / Full Rig Sheet / Custom Vault)
  if (auto* atlas = pGfx->GetControlWithTag(kCtrlTagVoLumSonicAtlas))
  {
    AtlasSnapshot as;
    as.stageMode = mVolumBuildStageMode;
    as.activeFactoryIdx = mVolumAmpIdx;
    as.activeCustomIdx = mVolumCustomMainIdx;
    as.dualActive = dualActive;
    as.supportFocused = supportFocus;
    as.supportFactoryIdx = GetParam(kSupportAmpIdx)->Int();
    as.supportCustomIdx = mVolumCustomSupportIdx;
    as.hasPinA = mVolumCompareHistory.hasPinA;
    as.pinAFactoryIdx = (as.hasPinA && !mVolumCompareHistory.pinA.isCustom) ? mVolumCompareHistory.pinA.factoryIdx : -1;
    as.pinACustomId = (as.hasPinA && mVolumCompareHistory.pinA.isCustom) ? mVolumCompareHistory.pinA.customId : "";
    as.hasPinB = mVolumCompareHistory.hasPinB;
    as.pinBFactoryIdx = (as.hasPinB && !mVolumCompareHistory.pinB.isCustom) ? mVolumCompareHistory.pinB.factoryIdx : -1;
    as.pinBCustomId = (as.hasPinB && mVolumCompareHistory.pinB.isCustom) ? mVolumCompareHistory.pinB.customId : "";
    as.customNames = customNames;
    as.customArts = customArts;
    as.customIds.reserve(customNames.size());
    for (int i = 0; i < customCount; ++i)
      as.customIds.push_back(volum::custom::CustomAmpIdAt(i));
    as.rack = rs;
    atlas->As<VoLumSonicAtlasControl>()->SyncState(as);
  }
}
