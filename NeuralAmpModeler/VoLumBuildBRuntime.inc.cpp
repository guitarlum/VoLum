// VoLumBuildBRuntime.inc.cpp — Entry B (The Sonic Atlas & Live Rack) runtime
// glue, A/B compare, dynamic rack drawer placement, and equality-gated UI sync.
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

void NeuralAmpModeler::_VolumSetBuildAtlasOpen(bool open)
{
  if (mVolumBuildAtlasOpen == open)
    return;
  _ClearVoLumKnobSelection();
  mVolumBuildAtlasOpen = open;
  if (!open)
    mVolumAtlasPickingSupport = false;
  if (auto* pGfx = GetUI())
  {
    for (int tag : kVoLumDropdownTags)
      if (auto* menu = pGfx->GetControlWithTag(tag))
        menu->Hide(true);
  }
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_VolumSetExpandedRackFx(volum::build_b::RackUnit unit)
{
  mVolumExpandedRackFx = volum::build_b::IsValidRackUnit(unit) ? unit : volum::build_b::RackUnit::None;
  mVolumBuildAtlasOpen = false;
  mVolumAtlasPickingSupport = false;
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
  const bool targetSupport =
    dualActive && (mVolumDualAmpFocusedSupport || (mVolumBuildAtlasOpen && mVolumAtlasPickingSupport));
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
  const bool targetSupport =
    dualActive && (mVolumDualAmpFocusedSupport || (mVolumBuildAtlasOpen && mVolumAtlasPickingSupport));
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
      const IRECT sr(kr.MW() - 34.f, kr.MH() - stepH * 0.5f, kr.MW() + 34.f, kr.MH() + stepH * 0.5f);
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
  const bool supportFocus = dualActive && mVolumDualAmpFocusedSupport;

  // 1. Header View Pivot
  if (auto* pivot = pGfx->GetControlWithTag(kCtrlTagVoLumViewPivot))
    pivot->As<VoLumViewPivotControl>()->SetAtlasOpen(mVolumBuildAtlasOpen);

  // 2. Header A/B Compare Pill (strict current <-> previous or pinned pair, with explicit target name)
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
      tip = "Visit another amp (or pin A/B in Sonic Atlas) to enable A/B compare";
    else if (mVolumCompareHistory.hasPinA && mVolumCompareHistory.hasPinB)
      tip = "Pinned A (" + _VolumDisplayNameForAmpRef(mVolumCompareHistory.pinA) + ") <-> B ("
            + _VolumDisplayNameForAmpRef(mVolumCompareHistory.pinB) + ")  [Jump to " + targetName + "]";
    else
      tip = "Jump to " + targetName + " (A/B compare)";
    cmp->As<VoLumCompareABControl>()->SetState(canCompare, targetName, tip, pinned, activePinSlot);
  }

  // 3. Monolith Amp Identity Bar
  if (auto* ident = pGfx->GetControlWithTag(kCtrlTagVoLumAmpIdentity))
  {
    std::string ampName;
    std::string sub;
    bool isCustom = false;
    if (supportFocus)
    {
      const auto& customAmps = volum::custom::MockCustomAmps();
      const int supIdx = GetParam(kSupportAmpIdx)->Int();
      if (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < static_cast<int>(customAmps.size()))
      {
        ampName = customAmps[static_cast<size_t>(mVolumCustomSupportIdx)];
        isCustom = true;
      }
      else if (supIdx >= 0 && supIdx < volum::kAmpCount)
        ampName = volum::kAmps[supIdx].displayName;
      else
        ampName = "Choose support amp";
      sub = "DUAL AMP  |  SUPPORT LANE";
    }
    else if (mVolumCustomMainIdx >= 0)
    {
      const auto& customAmps = volum::custom::MockCustomAmps();
      ampName = (mVolumCustomMainIdx < static_cast<int>(customAmps.size()))
                  ? customAmps[static_cast<size_t>(mVolumCustomMainIdx)]
                  : "Custom Amp";
      sub = dualActive ? "DUAL MAIN  |  CUSTOM AMP" : "CUSTOM NAM AMP";
      isCustom = true;
    }
    else
    {
      ampName = volum::kAmps[mVolumAmpIdx].displayName;
      const auto& meta = volum::atlas::MetaForAmp(mVolumAmpIdx);
      sub = dualActive ? (std::string("DUAL MAIN  |  ") + meta.voice)
                       : (std::string(meta.familyLabel) + "  |  " + meta.voice);
    }
    ident->As<VoLumAmpIdentityControl>()->SetInfo(ampName, sub, supportFocus, isCustom);
  }

  // 4. Monolith Framed Panels (teal highlight on Dual SUPPORT)
  if (auto* panels = pGfx->GetControlWithTag(kCtrlTagVoLumAmpPanels))
    panels->As<VoLumAmpMonolithPanelControl>()->SetDualState(dualActive, supportFocus);

  // 5. Gain Compass (mirrors focused lane: MAIN gold or Dual SUPPORT teal)
  if (auto* compass = pGfx->GetControlWithTag(kCtrlTagVoLumGainCompass))
  {
    if (supportFocus)
    {
      const auto& customAmps = volum::custom::MockCustomAmps();
      const int supFactory = GetParam(kSupportAmpIdx)->Int();
      const bool supCustom =
        (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < static_cast<int>(customAmps.size()));
      const bool supEmpty = (!supCustom && (supFactory < 0 || supFactory >= volum::kAmpCount));
      const std::string supCustomNm = supCustom ? customAmps[static_cast<size_t>(mVolumCustomSupportIdx)] : "";
      compass->As<VoLumGainCompassControl>()->SetState(supFactory, supCustom, true, supEmpty, -1, -1, supCustomNm);
    }
    else
    {
      const int pinA = (mVolumCompareHistory.hasPinA && !mVolumCompareHistory.pinA.isCustom)
                         ? mVolumCompareHistory.pinA.factoryIdx
                         : -1;
      const int pinB = (mVolumCompareHistory.hasPinB && !mVolumCompareHistory.pinB.isCustom)
                         ? mVolumCompareHistory.pinB.factoryIdx
                         : -1;
      std::string customNm;
      if (mVolumCustomMainIdx >= 0)
      {
        const auto& customAmps = volum::custom::MockCustomAmps();
        if (mVolumCustomMainIdx < static_cast<int>(customAmps.size()))
          customNm = customAmps[static_cast<size_t>(mVolumCustomMainIdx)];
      }
      compass->As<VoLumGainCompassControl>()->SetState(
        mVolumAmpIdx, mVolumCustomMainIdx >= 0, false, false, pinA, pinB, customNm);
    }
  }

  // 6. Build Live Rack Snapshot
  RackSnapshot rs;
  rs.expanded = mVolumExpandedRackFx;
  rs.preLocked = mVolumPreLocked;
  rs.preDirty = mVolumPreLocked && mVolumPreLockUiDirty;
  rs.postLocked = mVolumPostLocked;
  rs.postDirty = mVolumPostLocked && mVolumPostLockUiDirty;

  char buf[64];

  // Pitch
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Pitch)];
    u.active = GetParam(kPrePitchActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kPrePitchMode)->Int(), 0, 1);
    if (u.modeIdx == volum::kVoLumPitchModeTranspose)
    {
      const int st = static_cast<int>(std::round(GetParam(kPrePitchSemitones)->Value()));
      const int mx = static_cast<int>(std::round(GetParam(kPrePitchMix)->Value() * 100.0));
      std::snprintf(buf, sizeof(buf), "%+d st | %d%%", st, mx);
    }
    else
    {
      const int dn = static_cast<int>(std::round(GetParam(kPrePitchOctDown)->Value() * 100.0));
      const int up = static_cast<int>(std::round(GetParam(kPrePitchOctUp)->Value() * 100.0));
      std::snprintf(buf, sizeof(buf), "Dn %d%% | Up %d%%", dn, up);
    }
    u.telemetry = buf;
  }

  // Comp
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Comp)];
    u.active = GetParam(kPreCompActive)->Bool();
    const double amt = GetParam(kPreCompAmount)->Value();
    const double out = GetParam(kPreCompLevel)->Value();
    std::snprintf(buf, sizeof(buf), "In %.1f | %+.1fdB", amt, out);
    u.telemetry = buf;
  }

  // NAM 1 & NAM 2
  auto fillNam = [&](RackUnit ru, int activeP, int capP, int gainP, int lvlP) {
    auto& u = rs.units[static_cast<size_t>(ru)];
    u.active = GetParam(activeP)->Bool();
    const int capIdx = GetParam(capP)->Int();
    u.captureLoaded = (capIdx > 0);
    u.captureName = u.captureLoaded ? _VolumGetPreCaptureLabel(capIdx) : "";
    const double gn = GetParam(gainP)->Value();
    const double lv = GetParam(lvlP)->Value();
    std::snprintf(buf, sizeof(buf), "%+.1f | %+.1fdB", gn, lv);
    u.telemetry = buf;
  };
  fillNam(RackUnit::Nam1, kPreNam1Active, kPreNam1Capture, kPreNam1Gain, kPreNam1Level);
  fillNam(RackUnit::Nam2, kPreNam2Active, kPreNam2Capture, kPreNam2Gain, kPreNam2Level);

  // Chorus
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Chorus)];
    u.active = GetParam(kChorusActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kChorusMode)->Int(), 0, 3);
    const int rt = static_cast<int>(std::round(GetParam(kChorusRate)->Value() * 100.0));
    const int mx = static_cast<int>(std::round(GetParam(kChorusMix)->Value() * 100.0));
    std::snprintf(buf, sizeof(buf), "Rt %d%% | Mx %d%%", rt, mx);
    u.telemetry = buf;
  }

  // Delay
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Delay)];
    u.active = GetParam(kDelayActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kDelayMode)->Int(), 0, 2);
    const int fb = static_cast<int>(std::round(GetParam(kDelayFeedback)->Value() * 100.0));
    if (GetParam(kDelaySync)->Bool())
      std::snprintf(buf, sizeof(buf), "%s | Fb %d%%", BuildBDivisionLabel(GetParam(kDelayDivision)->Int()), fb);
    else
      std::snprintf(
        buf, sizeof(buf), "%dms | Fb %d%%", static_cast<int>(std::round(GetParam(kDelayTime)->Value())), fb);
    u.telemetry = buf;
  }

  // Reverb
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Reverb)];
    u.active = GetParam(kReverbActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kReverbMode)->Int(), 0, 2);
    const int mx = static_cast<int>(std::round(GetParam(kReverbMix)->Value() * 100.0));
    const double dc = GetParam(kReverbDecay)->Value();
    std::snprintf(buf, sizeof(buf), "Mx %d%% | %.1fs", mx, dc);
    u.telemetry = buf;
  }

  // Tremolo
  {
    auto& u = rs.units[static_cast<size_t>(RackUnit::Tremolo)];
    u.active = GetParam(kTremoloActive)->Bool();
    u.modeIdx = std::clamp(GetParam(kTremoloMode)->Int(), 0, 2);
    const int dp = static_cast<int>(std::round(GetParam(kTremoloDepth)->Value() * 100.0));
    if (GetParam(kTremoloSync)->Bool())
      std::snprintf(buf, sizeof(buf), "%s | Dp %d%%", BuildBDivisionLabel(GetParam(kTremoloDivision)->Int()), dp);
    else
      std::snprintf(buf, sizeof(buf), "%.1fHz | %d%%", GetParam(kTremoloRate)->Value(), dp);
    u.telemetry = buf;
  }

  if (auto* rack = pGfx->GetControlWithTag(kCtrlTagVoLumLiveRack))
    rack->As<VoLumLiveRackControl>()->SyncState(rs);

  // 7. Right Signal Rail (count ONLY actually sounding pedals; armed-empty NAM excluded!)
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

  const int expSec = IsValidRackUnit(mVolumExpandedRackFx) ? (IsPreUnit(mVolumExpandedRackFx) ? 0 : 1) : -1;
  if (auto* rail = pGfx->GetControlWithTag(kCtrlTagVoLumSignalRail))
    rail->As<VoLumSignalRailControl>()->SetState(
      preCount, postCount, mVolumPreLocked, mVolumPostLocked, dualActive, mVolumBuildAtlasOpen, expSec);

  // 8. Sonic Atlas Snapshot
  if (auto* atlas = pGfx->GetControlWithTag(kCtrlTagVoLumSonicAtlas))
  {
    AtlasSnapshot as;
    as.activeFactoryIdx = mVolumAmpIdx;
    as.activeCustomIdx = mVolumCustomMainIdx;
    as.dualActive = dualActive;
    as.supportFocused = dualActive && (mVolumDualAmpFocusedSupport || mVolumAtlasPickingSupport);
    as.supportFactoryIdx = GetParam(kSupportAmpIdx)->Int();
    as.supportCustomIdx = mVolumCustomSupportIdx;
    as.hasPinA = mVolumCompareHistory.hasPinA;
    as.pinAFactoryIdx = (as.hasPinA && !mVolumCompareHistory.pinA.isCustom) ? mVolumCompareHistory.pinA.factoryIdx : -1;
    as.pinACustomId = (as.hasPinA && mVolumCompareHistory.pinA.isCustom) ? mVolumCompareHistory.pinA.customId : "";
    as.hasPinB = mVolumCompareHistory.hasPinB;
    as.pinBFactoryIdx = (as.hasPinB && !mVolumCompareHistory.pinB.isCustom) ? mVolumCompareHistory.pinB.factoryIdx : -1;
    as.pinBCustomId = (as.hasPinB && mVolumCompareHistory.pinB.isCustom) ? mVolumCompareHistory.pinB.customId : "";
    as.customNames = volum::custom::MockCustomAmps();
    as.customArts = volum::custom::MockCustomAmpArts();
    as.customIds.reserve(as.customNames.size());
    for (int i = 0; i < static_cast<int>(as.customNames.size()); ++i)
      as.customIds.push_back(volum::custom::CustomAmpIdAt(i));

    // Focused-lane channel labels & selection for Dossier inline CH buttons
    auto fillCustomChannels = [&](int cIdx, int curChan, bool isSupport) {
      const auto amp = volum::custom::CustomAmpAt(cIdx);
      const auto chans = volum::custom::AssignedChannels(amp);
      for (int c : chans)
        as.channelLabels.push_back(std::to_string(c));
      if (as.channelLabels.empty())
        as.channelLabels.push_back("1");
      as.selectedChannelIdx = isSupport ? volum::custom::ChannelStepIndex(chans, curChan) : mVolumChannelIdx;
    };
    if (as.supportFocused)
    {
      if (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < static_cast<int>(as.customNames.size()))
        fillCustomChannels(mVolumCustomSupportIdx, mVolumCustomSupportChannel, true);
      else if (as.supportFactoryIdx >= 0 && as.supportFactoryIdx < volum::kAmpCount)
      {
        as.channelLabels = mVolumSupportChannelLabels;
        as.selectedChannelIdx = GetParam(kSupportChannelIdx)->Int();
      }
    }
    else if (mVolumCustomMainIdx >= 0 && mVolumCustomMainIdx < static_cast<int>(as.customNames.size()))
    {
      fillCustomChannels(mVolumCustomMainIdx, mVolumCustomMainChannel, false);
    }
    else
    {
      as.channelLabels = mVolumChannelLabels;
      as.selectedChannelIdx = mVolumChannelIdx;
    }

    as.preLocked = mVolumPreLocked;
    as.preDirty = mVolumPreLocked && mVolumPreLockUiDirty;
    as.postLocked = mVolumPostLocked;
    as.postDirty = mVolumPostLocked && mVolumPostLockUiDirty;
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto ru = static_cast<RackUnit>(i);
      const auto& st = rs.units[static_cast<size_t>(i)];
      as.fxActive[static_cast<size_t>(i)] = st.active;
      as.fxArmedEmpty[static_cast<size_t>(i)] = RackUnitHasCapturePicker(ru) && st.active && !st.captureLoaded;
      if (RackUnitModeCount(ru) > 0)
        as.fxSubTag[static_cast<size_t>(i)] = RackUnitModeShortLabel(ru, st.modeIdx);
      else if (RackUnitHasCapturePicker(ru))
      {
        const int capP = (ru == RackUnit::Nam1) ? kPreNam1Capture : kPreNam2Capture;
        const int capIdx = GetParam(capP)->Int();
        const char* fallback = (ru == RackUnit::Nam1) ? "NAM 1" : "NAM 2";
        as.fxSubTag[static_cast<size_t>(i)] =
          (capIdx > 0) ? _VolumGetPreCaptureShortLabel(capIdx, fallback) : (st.active ? "ARMED" : "EMPTY");
      }
      else
      {
        as.fxSubTag[static_cast<size_t>(i)] = st.active ? "ON" : "OFF";
      }
    }
    atlas->As<VoLumSonicAtlasControl>()->SyncState(as);
  }
}
