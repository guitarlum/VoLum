// VoLumNightAtlasMap.inc.cpp: the upper half of BUILD. Wires the star map to the rig:
// which amp a star loads, which lane it goes to, and the custom amps' add, edit and
// delete. Tail-#included into the NeuralAmpModeler TU; not a separate build target.

// The lane being edited, as the one star that stands for it.
int NeuralAmpModeler::_VolumStarOfLane(bool support)
{
  using namespace volum::atlas;
  if (support)
  {
    if (!_VolumHasSupportAmp())
      return kNoStar;
    return mVolumCustomSupportIdx >= 0 ? kCustomBase + mVolumCustomSupportIdx : GetParam(kSupportAmpIdx)->Int();
  }
  return mVolumCustomMainIdx >= 0 ? kCustomBase + mVolumCustomMainIdx : mVolumAmpIdx;
}

// Dual Amp is on, SUPPORT is empty and the user asked for a partner: the next star is it.
bool NeuralAmpModeler::_VolumPickingSupport()
{
  return mVolumPickSupportNext && GetParam(kDualAmpActive)->Bool() && !_VolumHasSupportAmp();
}

// Every way of choosing an amp in BUILD ends here: a star, the end of a sweep, Up/Down.
void NeuralAmpModeler::_VolumPickStar(int star)
{
  using namespace volum::atlas;
  const bool picking = _VolumPickingSupport();
  const bool custom = IsCustomStar(star);
  if (picking || _VolumSupportFocused())
  {
    mVolumPickSupportNext = false;
    if (custom)
      _VolumSetSupportCustom(star - kCustomBase);
    else
      _VolumSetSupportAmp(star);
    if (picking)
      _VolumFocusAmpLane(true); // the amp just chosen is the one to set up next
    return;
  }
  if (custom)
    _VolumSelectCustomAmp(star - kCustomBase);
  else
    _VolumSelectFactoryAmp(star);
}

void NeuralAmpModeler::_VolumFocusAmpLane(bool support)
{
  mVolumDualAmpFocusedSupport = support;
  // Before the cab row is reconciled, not after: focusing a SUPPORT lane with no
  // amp would otherwise point the row at a lane that does not exist.
  _VolumClampSupportFocus();
  mVolumExpandedSection = EVoLumSection::AMP;
  mVolumFocusedEffect = EVoLumEffectFocus::AMP;
  _VolumApplyFocusedLaneCabs();
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

// KEEP PEDALS is both locks in one click. With only one of them set it completes the
// pair; the locks on the PRE and POST brackets still work one by one.
void NeuralAmpModeler::_VolumToggleKeepPedals()
{
  const bool keep = !(mVolumPreLocked && mVolumPostLocked);
  _VolumSetPreLocked(keep);
  _VolumSetPostLocked(keep);
}

void NeuralAmpModeler::_VolumHideDropdowns()
{
  if (auto* pGfx = GetUI())
    for (int tag : kVoLumDropdownTags)
      if (auto* menu = pGfx->GetControlWithTag(tag))
        if (!menu->IsHidden())
          menu->Hide(true);
}

// The rig changed behind BUILD's back (recall, host restore, delete). The view reads live
// state by itself; this drops what it still had in flight and what it had cached.
void NeuralAmpModeler::_VolumRefreshBuildView()
{
  auto* pGfx = GetUI();
  if (!pGfx)
    return;
  if (auto* map = pGfx->GetControlWithTag(kCtrlTagVoLumAtlasMap))
    map->As<VoLumAtlasMapControl>()->CancelPendingPick();
  _VolumRefreshSignalLine();
}

// For what no parameter tells, such as a renamed pedal or custom amp.
void NeuralAmpModeler::_VolumRefreshSignalLine()
{
  auto* pGfx = GetUI();
  if (!pGfx)
    return;
  pGfx->ForControlInGroup("SIGNAL_LINE", [](IControl* c) { c->As<VoLumPedalColumnControl>()->Refresh(); });
  if (auto* strip = pGfx->GetControlWithTag(kCtrlTagVoLumAmpStrip))
    strip->As<VoLumAmpStripControl>()->Refresh();
}

void NeuralAmpModeler::_AttachAtlasMap(IGraphics* pGraphics)
{
  volum::atlas::MapHooks hooks;
  hooks.view = [this]() {
    volum::atlas::MapView v;
    v.main = _VolumStarOfLane(false);
    v.support = _VolumStarOfLane(true);
    v.dual = GetParam(kDualAmpActive)->Bool();
    v.supportFocused = _VolumSupportFocused() && _VolumHasSupportAmp();
    v.pickingSupport = _VolumPickingSupport();
    v.keepPedals = mVolumPreLocked && mVolumPostLocked;
    v.covered = mVolumUiMode == volum::UiMode::Play;
    if (auto* pGfx = GetUI())
      if (auto* c =
            pGfx->GetControlWithTag(v.supportFocused ? kCtrlTagVoLumSupportChannelStep : kCtrlTagVoLumChannelStep))
      {
        auto* step = c->As<VoLumChannelStepControl>();
        v.channel = step->GetSelected();
        v.channelCount = step->GetNumChannels();
      }
    return v;
  };
  hooks.pick = [this](int star) { _VolumPickStar(star); };
  hooks.swapLane = [this]() { _VolumFocusAmpLane(!_VolumSupportFocused()); };
  // The lane switch above the map. An empty SUPPORT waits for the next star.
  hooks.editLane = [this](bool support) {
    mVolumPickSupportNext = support && !_VolumHasSupportAmp();
    if (!mVolumPickSupportNext && support != _VolumSupportFocused())
      _VolumFocusAmpLane(support);
  };
  hooks.setChannel = [this](int channel) {
    // Through the stepper, so the ring, the buttons and the arrow keys are one path.
    auto* pGfx = GetUI();
    if (!pGfx)
      return;
    const int tag = _VolumSupportFocused() ? kCtrlTagVoLumSupportChannelStep : kCtrlTagVoLumChannelStep;
    if (auto* c = pGfx->GetControlWithTag(tag))
    {
      auto* step = c->As<VoLumChannelStepControl>();
      step->StepKeyboard(channel - step->GetSelected());
    }
  };
  hooks.toggleKeepPedals = [this]() { _VolumToggleKeepPedals(); };
  hooks.dismissMenus = [this]() { _VolumHideDropdowns(); };
  // + add a custom amp -> open the free-form builder
  hooks.addCustom = [this]() {
    if (auto* pGfx = GetUI())
      if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
        ov->As<VoLumCustomOverlayControl>()->ShowBuilder(false, nullptr);
  };
  // pen: edit an existing custom amp -> reopen the builder
  hooks.editCustom = [this](int customIdx) {
    const auto& names = volum::custom::MockCustomAmps();
    const char* nm = (customIdx >= 0 && customIdx < (int)names.size()) ? names[customIdx].c_str() : nullptr;
    if (auto* pGfx = GetUI())
      if (auto* ov = pGfx->GetControlWithTag(kCtrlTagVoLumCustomOverlay))
        ov->As<VoLumCustomOverlayControl>()->ShowBuilder(true, nm, customIdx);
  };
  // bin: confirm, then delete the custom amp from the live session list.
  hooks.deleteCustom = [this](int customIdx) {
    auto* pGfx = GetUI();
    if (!pGfx)
      return;
    const auto& names = volum::custom::MockCustomAmps();
    const std::string nm = (customIdx >= 0 && customIdx < (int)names.size()) ? names[(size_t)customIdx] : std::string();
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
      // The map has nowhere to show a message, unlike the Manage panel. At
      // least record it, so a library that refused the write is diagnosable from
      // volum.log instead of only visible as an amp that comes back on relaunch.
      if (volum::custom::Store().TakeWriteFailure())
      {
        VOLUM_LOG("library", "custom amp deleted in the UI but the library write failed");
        if (auto* gfx = GetUI())
          _ShowMessageBox(
            gfx, "Your library could not be saved - this change will be lost.", "VoLum", EMsgBoxType::kMB_OK);
      }
      if (!GetUI())
        return;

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
      // factory amp under it as if clicked (which reloads the model and rebuilds
      // the cab chrome), SUPPORT drops. Doing this by hand here was
      // the delete-while-playing bug - the chrome changed and the audio thread
      // kept the dead capture.
      _VolumRefreshCustomAmpSidebar();
      _VolumApplyPendingRigRepair();
      _VolumSyncPresetOwner();
      _VolumRefreshPresetBar();
    };
    if (auto* dlg = pGfx->GetControlWithTag(kCtrlTagVoLumConfirm))
      dlg->As<VoLumConfirmDialogControl>()->Show("Delete?", confirmBody, doDelete);
    else
      doDelete();
  };

  auto* map = new VoLumAtlasMapControl(
    IRECT(0.f, volum::atlas::kMapT, volum::atlas::kMapR, volum::atlas::kMapB), mVolumMapMemory, hooks);
  map->SetCustomAmps(volum::custom::MockCustomAmps(), volum::custom::MockCustomAmpArts());
  pGraphics->AttachControl(map, kCtrlTagVoLumAtlasMap);
}

// BUILD, back to front: the map, the signal line with its settings, the meters and the
// status line, then the menus that open over all of it.
void NeuralAmpModeler::_BuildNightAtlas(IGraphics* pGraphics)
{
  const auto b = pGraphics->GetBounds();
  _AttachAtlasMap(pGraphics);
  _AttachSignalLine(pGraphics);

  pGraphics->AttachControl(
    new NAMMeterControl(IRECT(14.f, 352.f, 24.f, 572.f), pGraphics->LoadBitmap(METERBACKGROUND_FN), volumStyle),
    kCtrlTagInputMeter);
  // Global Master Volume Output Meter-Fader Bay, at the end of the line in every section.
  pGraphics->AttachControl(
    new VoLumMasterFaderControl(volum::master_bay::BuildBayRect(b.R - 6.f, 348.f, 584.f).As<IRECT>(), false),
    kCtrlTagVoLumMasterFader);

  using volum::line::kStatusB;
  using volum::line::kStatusT;
  auto* footer = new VoLumFooterControl(IRECT(volum::line::kLineL, kStatusT, 290.f, kStatusB));
  auto* hint = new VoLumKeyboardHintControl(IRECT(290.f, kStatusT, volum::line::kLineR, kStatusB));
  footer->SetAlertRoom(340.f, [hint](float right) { hint->SetLeft(right); });
  pGraphics->AttachControl(footer, kCtrlTagVoLumFooter);
  pGraphics->AttachControl(hint, kCtrlTagVoLumKeyboardHint);
  if (!mVolumLastLoadedFile.empty())
    footer->SetText(mVolumLastLoadedFile.c_str());

  pGraphics
    ->AttachControl(
      new VoLumPreCaptureMenuControl(IRECT(volum::line::kLineL, 160.f, volum::line::kLineL + 220.f, 320.f)),
      kCtrlTagVoLumPreCaptureMenu)
    ->Hide(true);
  // Dual-amp SUPPORT picker: scrollable list with "(none)" + factory amps + a
  // "CUSTOM" group (shown only when custom amps exist). Picking a custom amp
  // makes it the support partner (display + session only). Custom rows are
  // offset by kVolumCustomSupportBase so the callback can tell them apart.
  {
    auto* supMenu = new VoLumListMenuControl(b);
    supMenu->SetCallback([this](int code) {
      const bool picking = _VolumPickingSupport();
      mVolumPickSupportNext = false;
      if (code == VoLumListMenuControl::kNone)
        _VolumSetSupportAmp(-1);
      else if (code >= kVolumCustomSupportBase)
        _VolumSetSupportCustom(code - kVolumCustomSupportBase);
      else if (code >= 0 && code < volum::kAmpCount)
        _VolumSetSupportAmp(code);
      if (picking && _VolumHasSupportAmp())
        _VolumFocusAmpLane(true); // as after picking a star
    });
    pGraphics->AttachControl(supMenu, kCtrlTagVoLumSupportAmpMenu)->Hide(true);
  }
}
