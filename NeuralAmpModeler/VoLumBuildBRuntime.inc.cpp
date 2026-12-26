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
  mVolumExpandedRackFx = unit;
  mVolumBuildAtlasOpen = false;
  mVolumExpandedSection = volum::build_b::IsPreUnit(unit) ? EVoLumSection::PRE : EVoLumSection::POST;
  mVolumFocusedEffect = volum::build_b::EffectFocusForRackUnit(unit);
  _ClearVoLumKnobSelection();
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_VolumToggleCompareAB()
{
  const auto cur = _VolumCurrentAmpRef();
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
    mVolumCompareHistory.OnCustomDeleted(target.customId, volum::build_b::AmpRef::Factory(mVolumAmpIdx));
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

    mVolumCompareHistory.OnCustomDeleted(deleteId, volum::build_b::AmpRef::Factory(mVolumAmpIdx));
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
  if (!pGfx)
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

  // 2. Header A <-> B Compare Pill
  if (auto* cmp = pGfx->GetControlWithTag(kCtrlTagVoLumCompareAB))
  {
    int activeSlot = -1;
    if (curRef == mVolumCompareHistory.slotA)
      activeSlot = 0;
    else if (curRef == mVolumCompareHistory.slotB)
      activeSlot = 1;
    cmp->As<VoLumCompareABControl>()->SetState(activeSlot, _VolumDisplayNameForAmpRef(mVolumCompareHistory.slotA),
                                               _VolumDisplayNameForAmpRef(mVolumCompareHistory.slotB));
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

  // 5. Gain Compass
  if (auto* compass = pGfx->GetControlWithTag(kCtrlTagVoLumGainCompass))
  {
    const int pinA = mVolumCompareHistory.slotA.isCustom ? -1 : mVolumCompareHistory.slotA.factoryIdx;
    const int pinB = mVolumCompareHistory.slotB.isCustom ? -1 : mVolumCompareHistory.slotB.factoryIdx;
    std::string customNm;
    if (mVolumCustomMainIdx >= 0)
    {
      const auto& customAmps = volum::custom::MockCustomAmps();
      if (mVolumCustomMainIdx < static_cast<int>(customAmps.size()))
        customNm = customAmps[static_cast<size_t>(mVolumCustomMainIdx)];
    }
    compass->As<VoLumGainCompassControl>()->SetState(mVolumAmpIdx, mVolumCustomMainIdx >= 0, pinA, pinB, customNm);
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

  // 7. Right Signal Rail
  int preCount = 0;
  for (int i = 0; i < 4; ++i)
    if (rs.units[static_cast<size_t>(i)].active)
      ++preCount;
  int postCount = 0;
  for (int i = 4; i < 8; ++i)
    if (rs.units[static_cast<size_t>(i)].active)
      ++postCount;

  if (auto* rail = pGfx->GetControlWithTag(kCtrlTagVoLumSignalRail))
    rail->As<VoLumSignalRailControl>()->SetState(preCount, postCount, mVolumPreLocked, mVolumPostLocked, dualActive,
                                                 mVolumBuildAtlasOpen, IsPreUnit(mVolumExpandedRackFx));

  // 8. Sonic Atlas Snapshot
  if (auto* atlas = pGfx->GetControlWithTag(kCtrlTagVoLumSonicAtlas))
  {
    AtlasSnapshot as;
    as.activeFactoryIdx = mVolumAmpIdx;
    as.activeCustomIdx = mVolumCustomMainIdx;
    as.pinAFactoryIdx = mVolumCompareHistory.slotA.isCustom ? -1 : mVolumCompareHistory.slotA.factoryIdx;
    as.pinACustomId = mVolumCompareHistory.slotA.isCustom ? mVolumCompareHistory.slotA.customId : "";
    as.pinBFactoryIdx = mVolumCompareHistory.slotB.isCustom ? -1 : mVolumCompareHistory.slotB.factoryIdx;
    as.pinBCustomId = mVolumCompareHistory.slotB.isCustom ? mVolumCompareHistory.slotB.customId : "";
    as.customNames = volum::custom::MockCustomAmps();
    as.customArts = volum::custom::MockCustomAmpArts();
    as.customIds.reserve(as.customNames.size());
    for (int i = 0; i < static_cast<int>(as.customNames.size()); ++i)
      as.customIds.push_back(volum::custom::CustomAmpIdAt(i));
    as.preLocked = mVolumPreLocked;
    as.preDirty = mVolumPreLocked && mVolumPreLockUiDirty;
    as.postLocked = mVolumPostLocked;
    as.postDirty = mVolumPostLocked && mVolumPostLockUiDirty;
    for (int i = 0; i < kRackUnitCount; ++i)
    {
      const auto ru = static_cast<RackUnit>(i);
      as.fxActive[static_cast<size_t>(i)] = rs.units[static_cast<size_t>(i)].active;
      if (RackUnitModeCount(ru) > 0)
        as.fxSubTag[static_cast<size_t>(i)] = RackUnitModeShortLabel(ru, rs.units[static_cast<size_t>(i)].modeIdx);
      else if (RackUnitHasCapturePicker(ru))
      {
        const int capP = (ru == RackUnit::Nam1) ? kPreNam1Capture : kPreNam2Capture;
        const int capIdx = GetParam(capP)->Int();
        const char* fallback = (ru == RackUnit::Nam1) ? "NAM 1" : "NAM 2";
        as.fxSubTag[static_cast<size_t>(i)] = (capIdx > 0) ? _VolumGetPreCaptureShortLabel(capIdx, fallback) : "EMPTY";
      }
      else
      {
        as.fxSubTag[static_cast<size_t>(i)] = rs.units[static_cast<size_t>(i)].active ? "ON" : "OFF";
      }
    }
    atlas->As<VoLumSonicAtlasControl>()->SyncState(as);
  }
}
