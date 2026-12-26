// VoLumNightAtlasLine.inc.cpp: the lower half of BUILD. Wires the signal line to the rig:
// what every pedal and the amp strip show, and what their switches and menus change. The
// settings are attached in VoLumNightAtlasDeck.inc.cpp. Tail-#included into the
// NeuralAmpModeler TU; not a separate build target.

bool NeuralAmpModeler::_VolumPreSlotEmpty(int slot)
{
  return GetParam(slot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int() <= volum::kPreCaptureEmptyIndex;
}

// The amp strip's DUAL AMP button and its MAIN / SUPPORT tabs.
void NeuralAmpModeler::_VolumClickAmpLane(bool dualChip, bool supportHalf, const IRECT& anchor)
{
  using volum::dualamp::ClickAction;
  volum::dualamp::LaneState state;
  state.dualActive = GetParam(kDualAmpActive)->Bool();
  state.supportFocused = _VolumSupportFocused();
  state.hasSupportAmp = _VolumHasSupportAmp();
  if (auto* pGfx = GetUI())
    if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumSupportAmpMenu))
      state.pickerOpen = !menu->IsHidden();

  const auto click = volum::dualamp::DecideHeroClick(state, dualChip, supportHalf);
  switch (click.action)
  {
    case ClickAction::ToggleDual: _VolumToggleDualAmp(); break;
    case ClickAction::FocusMain:
      mVolumPickSupportNext = false;
      _VolumFocusAmpLane(false);
      break;
    case ClickAction::FocusSupport: _VolumFocusAmpLane(true); break;
    case ClickAction::OpenPicker:
      // The list and the map both work: a star is a choice as well.
      mVolumPickSupportNext = !state.hasSupportAmp;
      _VolumShowSupportAmpMenu(anchor);
      break;
    case ClickAction::DismissPicker: _VolumHideSupportAmpMenu(); break;
    case ClickAction::None: break;
  }
}

// DUAL AMP by button, Space or B. A partner this amp remembers becomes the one being
// edited: the press asked for a second amp, so the next star must not replace the first.
// Without one, the next star is it (_VolumUserToggleParam). Off leads back to MAIN.
void NeuralAmpModeler::_VolumToggleDualAmp()
{
  const bool on = _VolumUserToggleParam(kDualAmpActive);
  const auto commit = volum::dualamp::CommitFocus(mVolumDualAmpFocusedSupport, on, _VolumHasSupportAmp());
  volum::dualamp::ApplyFocusCommit(
    commit, [this](bool f) { mVolumDualAmpFocusedSupport = f; }, [this] { _VolumApplyFocusedLaneCabs(); });
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

// The pedal or the amp the keyboard works on. Nothing opens or closes; the corner marks move.
void NeuralAmpModeler::_VolumFocusSection(int section)
{
  const auto focus = volum::line::FocusForSection(static_cast<volum::line::Section>(section));
  if (focus == mVolumFocusedEffect)
    return;
  mVolumFocusedEffect = focus;
  mVolumExpandedSection = volum::SectionForEffectFocus(focus);
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_AttachSignalLine(IGraphics* pGraphics)
{
  using namespace volum::line;
  auto view = std::make_shared<LineView>();
  auto& hooks = view->hooks;
  hooks.value = [this](int param) {
    return param == kDelayDivision || param == kTremoloDivision ? DivisionToDrag(GetParam(param)->Int())
                                                                : static_cast<float>(GetParam(param)->GetNormalized());
  };
  hooks.effect = [this](Section section) {
    EffectState e;
    const SectionParams switches = SwitchesFor(section);
    e.on = GetParam(switches.active)->Bool();
    e.mode = switches.mode >= 0 ? GetParam(switches.mode)->Int() : 0;
    if (section == Section::Delay)
    {
      e.sync = GetParam(kDelaySync)->Bool();
      e.pingPong = GetParam(kDelayPingPong)->Bool();
    }
    else if (section == Trem)
      e.sync = GetParam(kTremoloSync)->Bool();
    else if (IsNam(section))
    {
      const int slot = section == Nam1 ? 0 : 1;
      e.capture = GetParam(slot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int();
      e.empty = _VolumPreSlotEmpty(slot);
      e.missing = e.on && !e.empty && mVolumPreLoadFailed[slot].load(std::memory_order_relaxed);
    }
    return e;
  };
  hooks.capture = [this](Section section) -> std::string {
    const int slot = section == Nam1 ? 0 : 1;
    if (_VolumPreSlotEmpty(slot))
      return {};
    return _VolumGetPreCaptureLabel(GetParam(slot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int());
  };
  hooks.amp = [this]() {
    AmpState a;
    a.dual = GetParam(kDualAmpActive)->Bool();
    a.supportEmpty = !_VolumHasSupportAmp();
    a.supportFocused = a.dual && !a.supportEmpty && mVolumDualAmpFocusedSupport;
    const int star = _VolumStarOfLane(a.supportFocused);
    const auto& customs = volum::custom::MockCustomAmps();
    if (volum::atlas::IsCustomStar(star))
    {
      const auto idx = static_cast<std::size_t>(star - volum::atlas::kCustomBase);
      a.name = idx < customs.size() ? customs[idx] : std::string();
    }
    else if (star >= 0 && star < volum::kAmpCount)
      a.name = volum::kAmps[star].displayName;
    return a;
  };
  hooks.focus = [this]() { return SectionForFocus(mVolumFocusedEffect); };
  hooks.focusOn = [this](Section section) { _VolumFocusSection(section); };
  hooks.chooseCapture = [this](Section section, const IRECT& anchor) {
    _VolumShowPreCaptureMenu(section == Nam1 ? 0 : 1, anchor);
  };
  hooks.ampClick = [this](bool dualChip, bool supportHalf, const IRECT& anchor) {
    _VolumClickAmpLane(dualChip, supportHalf, anchor);
  };
  hooks.lock = [this](bool post) {
    return post ? LockState{mVolumPostLocked, mVolumPostLocked && mVolumPostLockUiDirty}
                : LockState{mVolumPreLocked, mVolumPreLocked && mVolumPreLockUiDirty};
  };
  hooks.toggleLock = [this](bool post) {
    if (post)
      _VolumSetPostLocked(!_VolumIsPostLocked());
    else
      _VolumSetPreLocked(!_VolumIsPreLocked());
  };
  hooks.store = [this](bool post) {
    if (post)
      _VolumStorePostToCurrentAmp();
    else
      _VolumStorePreToCurrentAmp();
  };
  hooks.dismissMenus = [this]() { _VolumHideDropdowns(); };
  hooks.covered = [this]() { return mVolumUiMode == volum::UiMode::Play; };

  pGraphics->AttachControl(new VoLumLineBandControl(IRECT(0.f, kBandT, 900.f, kBandB)));
  pGraphics->AttachControl(new VoLumAmpStripControl(view), kCtrlTagVoLumAmpStrip);
  _AttachAmpStrip(pGraphics, view);
  for (const bool post : {false, true})
    pGraphics->AttachControl(
      new VoLumLineBracketControl(IRECT(kLineL, kBracketT - 1.f, kLineR, kBracketB), post, view));
  for (int s = 0; s < kSectionCount; ++s)
    if (s != Amp)
    {
      pGraphics->AttachControl(new VoLumPedalColumnControl(static_cast<Section>(s), view), kNoTag, "SIGNAL_LINE");
      _AttachPedalRows(pGraphics, s, view);
    }
}
