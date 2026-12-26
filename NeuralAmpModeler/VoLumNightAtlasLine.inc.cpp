// VoLumNightAtlasLine.inc.cpp: the lower half of BUILD. Wires the signal line to the
// rig: what each section shows and what its pictures, pills and menus change. The settings
// inside the open section are in VoLumNightAtlasLens.inc.cpp. Tail-#included into the
// NeuralAmpModeler TU; not a separate build target.

bool NeuralAmpModeler::_VolumPreSlotEmpty(int slot)
{
  return GetParam(slot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int() <= volum::kPreCaptureEmptyIndex;
}

// A setting changed by something that is not its own control: a small dot, a power pill or
// a menu on the signal line. Goes through the control that is bound to it, so the host, the
// undo history, the preset's edited mark and the sound all follow the usual path.
void NeuralAmpModeler::_VolumSetFromLine(int paramIdx, double normalized)
{
  auto* pGfx = GetUI();
  auto* bound = pGfx ? pGfx->GetControlWithParamIdx(paramIdx) : nullptr;
  if (!bound)
    return;
  BeginInformHostOfParamChangeFromUI(paramIdx);
  bound->SetValueFromUserInput(normalized);
  EndInformHostOfParamChangeFromUI(paramIdx);
}

void NeuralAmpModeler::_VolumSetDivision(int paramIdx, int division)
{
  GetParam(paramIdx)->Set(static_cast<double>(division));
  SendParameterValueFromDelegate(paramIdx, GetParam(paramIdx)->GetNormalized(), true);
  OnParamChange(paramIdx);
  _VolumMarkPresetDirty();
}

// The amp section's DUAL button and its MAIN / SUPPORT tabs.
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
    case ClickAction::ToggleDual:
      _VolumUserToggleParam(kDualAmpActive);
      _UpdateVoLumKeyboardFocusHint();
      break;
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

void NeuralAmpModeler::_VolumShowModeMenu(int section, const IRECT& anchor)
{
  const auto which = static_cast<volum::line::Section>(section);
  const int param = volum::line::SwitchesFor(which).mode;
  auto* pGfx = GetUI();
  auto* raw = pGfx ? pGfx->GetControlWithTag(kCtrlTagVoLumModeMenu) : nullptr;
  if (!raw || param < 0)
    return;
  const auto names = volum::line::ModeNames(which);
  std::vector<VoLumListMenuControl::Row> rows;
  for (int i = 0; i < static_cast<int>(names.size()); ++i)
    rows.push_back({names[static_cast<size_t>(i)], i, false, false});

  auto* menu = raw->As<VoLumListMenuControl>();
  menu->SetCallback([this, param](int mode) { _VolumSetFromLine(param, GetParam(param)->ToNormalized(mode)); });
  const float w = 128.f;
  const float h = VoLumListMenuControl::MenuHeight(rows.size());
  const float left = std::clamp(anchor.MW() - w * 0.5f, 6.f, pGfx->GetBounds().R - 6.f - w);
  menu->SetMenuRect(IRECT(left, anchor.T - 4.f - h, left + w, anchor.T - 4.f));
  menu->SetRows(rows, GetParam(param)->Int());
  menu->Hide(false);
}

void NeuralAmpModeler::_VolumOpenSection(int section)
{
  const auto focus = volum::line::FocusForSection(static_cast<volum::line::Section>(section));
  mVolumFocusedEffect = focus;
  mVolumExpandedSection = volum::SectionForEffectFocus(focus);
  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
}

void NeuralAmpModeler::_AttachSignalLine(IGraphics* pGraphics)
{
  using namespace volum::line;
  auto view = std::make_shared<LineView>();
  view->open = view->from = SectionForFocus(mVolumFocusedEffect);
  // Filled by _AttachLens; every setting has exactly one knob for the life of the editor.
  auto knobs = std::make_shared<std::array<VoLumLensKnob*, kNumParams>>();
  knobs->fill(nullptr);

  auto& hooks = view->hooks;
  hooks.effect = [this](Section section) {
    EffectState e;
    const SectionParams switches = SwitchesFor(section);
    e.on = GetParam(switches.active)->Bool();
    e.mode = switches.mode >= 0 ? GetParam(switches.mode)->Int() : 0;
    const ParamTable table = TableFor(section);
    for (int i = 0; i < table.count; ++i)
    {
      const int param = table[i].param;
      e.n[static_cast<std::size_t>(i)] = param == kDelayDivision || param == kTremoloDivision
                                           ? DivisionToDrag(GetParam(param)->Int())
                                           : static_cast<float>(GetParam(param)->GetNormalized());
    }
    if (section == Pitch)
      e.subMode = GetParam(e.mode == volum::kVoLumPitchModeTranspose ? kPrePitchTransChar : kPrePitchVoicing)->Int();
    else if (section == Reverb)
      e.subMode = GetParam(kReverbSubMode)->Int();
    else if (section == Section::Delay)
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
  hooks.capture = [this](Section section, bool brief) -> std::string {
    const int slot = section == Nam1 ? 0 : 1;
    if (_VolumPreSlotEmpty(slot))
      return ShortTitle(section);
    const int capture = GetParam(slot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int();
    return brief ? _VolumGetPreCaptureShortLabel(capture, ShortTitle(section)) : _VolumGetPreCaptureLabel(capture);
  };
  hooks.amp = [this]() {
    AmpState a;
    a.dual = GetParam(kDualAmpActive)->Bool();
    a.supportEmpty = !_VolumHasSupportAmp();
    a.supportFocused = a.dual && !a.supportEmpty && mVolumDualAmpFocusedSupport;
    a.star = _VolumStarOfLane(a.supportFocused);
    if (volum::atlas::IsCustomStar(a.star))
      a.art = volum::custom::CustomAmpArt(a.star - volum::atlas::kCustomBase);
    if (auto* pGfx = GetUI())
    {
      if (auto* c =
            pGfx->GetControlWithTag(a.supportFocused ? kCtrlTagVoLumSupportChannelStep : kCtrlTagVoLumChannelStep))
      {
        auto* step = c->As<VoLumChannelStepControl>();
        a.channel = step->Label(step->GetSelected());
      }
      if (auto* c = pGfx->GetControlWithTag(kCtrlTagVoLumSpeakerRow))
        a.cab = c->As<VoLumSpeakerRowControl>()->SelectedName();
    }
    const auto norm = [this](int param) { return static_cast<float>(GetParam(param)->GetNormalized()); };
    const ParamTable table = TableFor(Amp, a.supportFocused);
    a.eq = GetParam(a.supportFocused ? kSupportEQActive : kEQActive)->Bool();
    a.bass = norm(table[kAmpBass].param);
    a.mid = norm(table[kAmpMid].param);
    a.treble = norm(table[kAmpTreble].param);
    a.panMain = norm(kMainAmpPan);
    a.panSupport = norm(kSupportAmpPan);
    return a;
  };
  hooks.open = [this](Section section) { _VolumOpenSection(section); };
  hooks.togglePower = [this](Section section) {
    const int param = SwitchesFor(section).active;
    _VolumSetFromLine(param, GetParam(param)->Bool() ? 0.0 : 1.0);
  };
  hooks.chooseMode = [this](Section section, const IRECT& anchor) { _VolumShowModeMenu(section, anchor); };
  hooks.chooseCapture = [this](Section section, const IRECT& anchor) {
    _VolumShowPreCaptureMenu(section == Nam1 ? 0 : 1, anchor);
  };
  hooks.setDivision = [this](Section section, int division) {
    _VolumSetDivision(section == Section::Delay ? kDelayDivision : kTremoloDivision, division);
    _UpdateVoLumLayout(); // the stepper beside the dot shows the new note length
  };
  hooks.knob = [knobs](int param) {
    return param >= 0 && param < kNumParams ? (*knobs)[static_cast<std::size_t>(param)] : nullptr;
  };
  hooks.select = [this](int param) {
    if (param == kNoParameter)
      _ClearVoLumKnobSelection();
    else
      _SelectVoLumKnob(param);
  };
  hooks.gesture = [this](int param, bool begin) {
    if (begin)
      BeginInformHostOfParamChangeFromUI(param);
    else
      EndInformHostOfParamChangeFromUI(param);
  };
  hooks.ampClick = [this](bool dualChip, bool supportHalf, const IRECT& anchor) {
    _VolumClickAmpLane(dualChip, supportHalf, anchor);
  };
  hooks.placeAmp = [this](const AmpLens& l) { _VolumPlaceAmpLens(l); };
  hooks.placeDivision = [this](Section section, const IRECT& row) {
    if (auto* step = section == Section::Delay ? mVolumDelayDivStep : mVolumTremoloDivStep)
      step->As<VoLumDivisionRowControl>()->Place(row);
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
  hooks.keepClear = [this]() {
    auto* pGfx = GetUI();
    auto* map = pGfx ? pGfx->GetControlWithTag(kCtrlTagVoLumAtlasMap) : nullptr;
    return map ? map->As<VoLumAtlasMapControl>()->BigStars() : std::vector<Box>{};
  };
  hooks.covered = [this]() { return mVolumUiMode == volum::UiMode::Play; };

  pGraphics->AttachControl(new VoLumLineBandControl(IRECT(0.f, kBandT, 900.f, kBandB)));
  VoLumLineMoveControl::Sections sections{};
  for (int i = 0; i < kSectionCount; ++i)
  {
    sections[static_cast<std::size_t>(i)] = new VoLumLineSectionControl(static_cast<Section>(i), view);
    pGraphics->AttachControl(sections[static_cast<std::size_t>(i)], kNoTag, "SIGNAL_LINE");
  }
  _AttachLens(pGraphics, *knobs);
  _AttachAmpLens(pGraphics);
  for (const bool post : {false, true})
    pGraphics->AttachControl(new VoLumLineBracketControl(IRECT(kLineL, 324.f, kLineR, kSectionT), post, view));
  pGraphics->AttachControl(
    new VoLumLineMoveControl(IRECT(kLineL, kSectionT, kLineR, kSectionB), view, sections), kCtrlTagVoLumLineMove);
  pGraphics->AttachControl(new VoLumLineCardControl(IRECT(kLineL, kBandT - 100.f, kLineL + 170.f, kBandT), view));
  pGraphics->AttachControl(new VoLumLineReadoutControl(view));
}
