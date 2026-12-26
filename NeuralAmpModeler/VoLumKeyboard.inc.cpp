// VoLumKeyboard.inc.cpp: on-screen keyboard navigation + exact-entry member functions
// Extracted from NeuralAmpModeler.cpp for file-size hygiene. Tail-#included
// into the NeuralAmpModeler translation unit; not a separate build target.

#include "VoLumDualAmpInput.h"

bool NeuralAmpModeler::_HandleVoLumKeyboardFocusKey(const IKeyPress& key)
{
  constexpr int kTabKey = '\t';
  if (key.VK == '1')
    return _SwitchVoLumKeyboardSection(EVoLumSection::PRE);
  if (key.VK == '2')
    return _SwitchVoLumKeyboardSection(EVoLumSection::AMP);
  if (key.VK == '3')
    return _SwitchVoLumKeyboardSection(EVoLumSection::POST);
  if (key.VK == 't' || key.VK == 'T')
  {
    _ToggleVoLumTuner();
    return true;
  }
  if (key.VK == 'm' || key.VK == 'M')
  {
    _ToggleVoLumMetronomePanel();
    return true;
  }
  if (key.VK == 'h' || key.VK == 'H')
  {
    _VolumRefreshMidiSettingsChrome();
    if (auto* pGfx = GetUI())
    {
      for (int tag : kVoLumDropdownTags)
        if (auto* c = pGfx->GetControlWithTag(tag))
          c->Hide(true);
      if (auto* surface = pGfx->GetControlWithTag(kCtrlTagVoLumPlaySurface))
        surface->As<VoLumPlaySurfaceControl>()->ClosePicker();
      if (auto* settings = pGfx->GetControlWithTag(kCtrlTagSettingsBox))
        settings->As<NAMSettingsPageControl>()->HideAnimated(false);
    }
    return true;
  }
  if (key.C && (key.VK == 's' || key.VK == 'S'))
    return _VolumHandleSaveShortcut();
  if (key.VK == 's' || key.VK == 'S')
    return _CycleVoLumKeyboardSpeaker(key.S ? -1 : 1);

  if (key.VK == kTabKey)
    return _CycleVoLumKeyboardTarget(key.S ? -1 : 1);

  if (mVolumSelectedKnobParamIdx != kNoParameter)
    return false;

  if (key.VK == kVK_RETURN)
    return _ActivateVoLumKeyboardTarget();
#ifdef APP_API
  // Standalone owns its keyboard, so Space remains the convenient on/off key.
  if (key.VK == ' ')
#else
  // Plug-ins must leave Space unhandled for the DAW transport. B = bypass.
  if (key.VK == 'b' || key.VK == 'B')
#endif
    return _ToggleVoLumKeyboardTarget();

  return false;
}

bool NeuralAmpModeler::_SwitchVoLumKeyboardSection(EVoLumSection section)
{
  _ClearVoLumKnobSelection();
  const bool previousFocus = mVolumDualAmpFocusedSupport;
  mVolumExpandedSection = section;

  switch (section)
  {
    case EVoLumSection::PRE:
      mVolumFocusedEffect = EVoLumEffectFocus::COMP;
      mVolumExpandedRackFx = volum::build_b::RackUnit::Comp;
      mVolumDualAmpFocusedSupport = false;
      break;
    case EVoLumSection::AMP:
      mVolumFocusedEffect = EVoLumEffectFocus::AMP;
      mVolumExpandedRackFx = volum::build_b::RackUnit::None;
      mVolumDualAmpFocusedSupport = false;
      break;
    case EVoLumSection::POST:
      // Same landing as a mouse click on the POST header: the first active
      // pedal, or CHORUS when the block is empty.
      if (GetParam(kChorusActive)->Bool())
        mVolumFocusedEffect = EVoLumEffectFocus::CHORUS;
      else if (GetParam(kDelayActive)->Bool())
        mVolumFocusedEffect = EVoLumEffectFocus::DELAY;
      else if (GetParam(kReverbActive)->Bool())
        mVolumFocusedEffect = EVoLumEffectFocus::REVERB;
      else if (GetParam(kTremoloActive)->Bool())
        mVolumFocusedEffect = EVoLumEffectFocus::TREMOLO;
      else
        mVolumFocusedEffect = EVoLumEffectFocus::CHORUS;
      mVolumExpandedRackFx = volum::build_b::RackUnitForEffectFocus(mVolumFocusedEffect);
      mVolumDualAmpFocusedSupport = false;
      break;
  }

  // The `2` key lands AMP with MAIN focused. If SUPPORT was focused, that is a
  // focus change, and the shared cab row has to follow it.
  const auto commit = volum::dualamp::CommitFocus(previousFocus, mVolumDualAmpFocusedSupport, _VolumHasSupportAmp());
  volum::dualamp::ApplyFocusCommit(
    commit, [this](bool f) { mVolumDualAmpFocusedSupport = f; }, [this] { _VolumApplyFocusedLaneCabs(); });

  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
  return true;
}

bool NeuralAmpModeler::_CycleVoLumKeyboardTarget(int direction)
{
  _ClearVoLumKnobSelection();
  const bool previousFocus = mVolumDualAmpFocusedSupport;

  auto wrap = [](int value, int count) { return (value + count) % count; };

  switch (mVolumExpandedSection)
  {
    case EVoLumSection::PRE:
    {
      constexpr EVoLumEffectFocus targets[4] = {
        EVoLumEffectFocus::PITCH,
        EVoLumEffectFocus::COMP,
        EVoLumEffectFocus::PRE_NAM1,
        EVoLumEffectFocus::PRE_NAM2,
      };
      int current = 0;
      for (int i = 0; i < 4; ++i)
        if (targets[i] == mVolumFocusedEffect)
          current = i;
      mVolumFocusedEffect = targets[wrap(current + direction, 4)];
      mVolumExpandedRackFx = volum::build_b::RackUnitForEffectFocus(mVolumFocusedEffect);
      mVolumDualAmpFocusedSupport = false;
      break;
    }
    case EVoLumSection::AMP:
    {
      mVolumFocusedEffect = EVoLumEffectFocus::AMP;
      mVolumExpandedRackFx = volum::build_b::RackUnit::None;
      mVolumDualAmpFocusedSupport = GetParam(kDualAmpActive)->Bool() ? !mVolumDualAmpFocusedSupport : false;
      break;
    }
    case EVoLumSection::POST:
    {
      constexpr EVoLumEffectFocus targets[4] = {
        EVoLumEffectFocus::CHORUS,
        EVoLumEffectFocus::DELAY,
        EVoLumEffectFocus::REVERB,
        EVoLumEffectFocus::TREMOLO,
      };
      int current = 0;
      for (int i = 0; i < 4; ++i)
        if (targets[i] == mVolumFocusedEffect)
          current = i;
      mVolumFocusedEffect = targets[wrap(current + direction, 4)];
      mVolumExpandedRackFx = volum::build_b::RackUnitForEffectFocus(mVolumFocusedEffect);
      mVolumDualAmpFocusedSupport = false;
      break;
    }
  }

  // Tab in AMP flips lane focus. PRE/POST force MAIN. Either way the shared cab
  // row is a derived consequence of the committed flag, not of whoever wrote it.
  const auto commit = volum::dualamp::CommitFocus(previousFocus, mVolumDualAmpFocusedSupport, _VolumHasSupportAmp());
  volum::dualamp::ApplyFocusCommit(
    commit, [this](bool f) { mVolumDualAmpFocusedSupport = f; }, [this] { _VolumApplyFocusedLaneCabs(); });

  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
  return true;
}

bool NeuralAmpModeler::_ActivateVoLumKeyboardTarget()
{
  const int paramIdx = _RememberedVoLumKeyboardKnobForFocus();
  if (paramIdx == kNoParameter)
    return false;

  _SelectVoLumKnob(paramIdx);
  return true;
}

bool NeuralAmpModeler::_ToggleVoLumKeyboardTarget()
{
  int paramIdx = kNoParameter;
  switch (mVolumFocusedEffect)
  {
    case EVoLumEffectFocus::AMP:
      if (mVolumExpandedSection == EVoLumSection::AMP)
        paramIdx = kDualAmpActive;
      break;
    case EVoLumEffectFocus::PITCH: paramIdx = kPrePitchActive; break;
    case EVoLumEffectFocus::COMP: paramIdx = kPreCompActive; break;
    case EVoLumEffectFocus::PRE_NAM1: paramIdx = kPreNam1Active; break;
    case EVoLumEffectFocus::PRE_NAM2: paramIdx = kPreNam2Active; break;
    case EVoLumEffectFocus::DELAY: paramIdx = kDelayActive; break;
    case EVoLumEffectFocus::REVERB: paramIdx = kReverbActive; break;
    case EVoLumEffectFocus::TREMOLO: paramIdx = kTremoloActive; break;
    case EVoLumEffectFocus::CHORUS: paramIdx = kChorusActive; break;
  }

  if (paramIdx == kNoParameter)
    return false;

  // Route through the shared funnel so the keyboard marks the preset dirty
  // exactly like the mouse chip/pill does (parity), then apply the keyboard's
  // own focus + layout updates.
  const bool next = _VolumUserToggleParam(paramIdx);

  if (paramIdx == kDualAmpActive)
  {
    // Only follow Dual Amp into the SUPPORT lane when that lane has an amp. The
    // default partner is "(none)", so pressing 2 then the toggle key focused an
    // empty lane: the cab row jumped to a phantom cab, the channel stepper read
    // "---", and S edited a parameter nothing was listening to. When empty, arm
    // Atlas SUPPORT picking so the next Atlas click picks SUPPORT without
    // replacing MAIN.
    const bool hasSupport = _VolumHasSupportAmp();
    const auto outcome = volum::build_b::DecideDualToggleFocus(next, hasSupport);
    const auto commit = volum::dualamp::CommitFocus(mVolumDualAmpFocusedSupport, outcome.focusSupport, hasSupport);
    volum::dualamp::ApplyFocusCommit(
      commit, [this](bool f) { mVolumDualAmpFocusedSupport = f; }, [this] { _VolumApplyFocusedLaneCabs(); });
    mVolumAtlasPickingSupport = outcome.atlasPickingSupport;
    if (outcome.closeRigSheet && mVolumBuildStageMode == volum::build_b::StageMode::RigSheet)
      mVolumBuildStageMode = volum::build_b::StageMode::Atlas;
  }

  _UpdateVoLumLayout();
  _UpdateVoLumKeyboardFocusHint();
  return true;
}

bool NeuralAmpModeler::_VolumUserToggleParam(int paramIdx)
{
  const bool next = !GetParam(paramIdx)->Bool();
  GetParam(paramIdx)->Set(next ? 1.0 : 0.0);
  SendParameterValueFromDelegate(paramIdx, GetParam(paramIdx)->GetNormalized(), true);
  OnParamChange(paramIdx);
  if (paramIdx == kDualAmpActive)
    _VolumApplyPendingDualAmpChange();
  // The mouse paths historically called this; the keyboard path skipped it,
  // which is exactly the dual/COMP/DELAY/REVERB "keyboard toggle doesn't mark
  // dirty" bug. Centralising it here keeps both inputs in lock-step.
  _VolumMarkPresetDirty();
  return next;
}

bool NeuralAmpModeler::_CycleVoLumKeyboardSpeaker(int direction)
{
  if (mVolumExpandedSection != EVoLumSection::AMP)
    return false;

  // Drive the cab row's own step, which fires the SAME callback a click fires. The
  // keyboard used to carry a second copy of the cab logic, and that copy had no
  // custom-amp branch: pressing S with a custom amp focused wrote the *underlying
  // factory* amp's saved cab, rescanned the factory rig folder for channel labels,
  // and left the custom lane's routing untouched - so the stepper relabelled itself
  // under the custom amp's name, the row could highlight a slot with no capture, the
  // audio did not change, and the custom amp's persisted gain stage was corrupted for
  // the next open. Clearing an active custom IR, skipping unavailable slots and
  // retiring the IR all come for free from the shared path.
  auto* pGfx = GetUI();
  if (!pGfx)
    return false;
  auto* spkCtrl = pGfx->GetControlWithTag(kCtrlTagVoLumSpeakerRow);
  if (!spkCtrl)
    return false;
  if (!spkCtrl->As<VoLumSpeakerRowControl>()->StepKeyboard(direction))
    return false;

  _UpdateVoLumLayout(pGfx);
  _UpdateVoLumKeyboardFocusHint();
  return true;
}

void NeuralAmpModeler::_UpdateVoLumKeyboardFocusHint()
{
  if (mVolumSelectedKnobParamIdx != kNoParameter)
    return;

#ifdef APP_API
  constexpr const char* kToggleOnOffHint = "Space on/off";
  constexpr const char* kToggleDualHint = "Space dual amp";
#else
  constexpr const char* kToggleOnOffHint = "B on/off";
  constexpr const char* kToggleDualHint = "B dual amp";
#endif

  const char* target = "Main amp";
  const char* action = kToggleDualHint;
  const char* nav = "Up/Down amp  |  Left/Right channel  |  Tab target";
  switch (mVolumFocusedEffect)
  {
    case EVoLumEffectFocus::AMP:
      target = (GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport) ? "Support amp" : "Main amp";
      action = kToggleDualHint;
      nav = "Up/Down amp  |  Left/Right channel  |  S cab  |  Tab target";
      break;
    case EVoLumEffectFocus::PITCH:
      target = "Pitch";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::COMP:
      target = "Compressor";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::PRE_NAM1:
      target = "NAM 1";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::PRE_NAM2:
      target = "NAM 2";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::DELAY:
      target = "Delay";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::REVERB:
      target = "Reverb";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::TREMOLO:
      target = "Tremolo";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
    case EVoLumEffectFocus::CHORUS:
      target = "Chorus";
      action = kToggleOnOffHint;
      nav = "Left/Right or Tab target";
      break;
  }

  WDL_String line;
  line.SetFormatted(512, "%s  |  %s  |  Enter edit  |  %s", target, nav, action);

  if (auto* pGfx = GetUI())
    if (auto* hint = pGfx->GetControlWithTag(kCtrlTagVoLumKeyboardHint))
      hint->As<VoLumKeyboardHintControl>()->SetHintText(line.Get());
}

int NeuralAmpModeler::_DefaultVoLumKeyboardKnobForFocus() const
{
  switch (mVolumFocusedEffect)
  {
    case EVoLumEffectFocus::AMP:
      return (GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport) ? kSupportInputLevel : kInputLevel;
    case EVoLumEffectFocus::PITCH:
      return GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose ? kPrePitchSemitones : kPrePitchOctDown;
    case EVoLumEffectFocus::COMP: return kPreCompAmount;
    case EVoLumEffectFocus::PRE_NAM1: return kPreNam1Gain;
    case EVoLumEffectFocus::PRE_NAM2: return kPreNam2Gain;
    case EVoLumEffectFocus::DELAY: return volum::keyboard::DefaultDelayKnob(GetParam(kDelaySync)->Bool());
    case EVoLumEffectFocus::REVERB: return kReverbMix;
    case EVoLumEffectFocus::TREMOLO: return volum::keyboard::DefaultTremoloKnob(GetParam(kTremoloSync)->Bool());
    case EVoLumEffectFocus::CHORUS: return kChorusRate;
  }
  return kNoParameter;
}

int NeuralAmpModeler::_RememberedVoLumKeyboardKnobForFocus() const
{
  using namespace volum::keyboard;
  const int target = TargetIndex(mVolumFocusedEffect, mVolumDualAmpFocusedSupport);
  const int remembered = (target >= 0 && target < static_cast<int>(mVolumLastKeyboardKnobByTarget.size()))
                           ? mVolumLastKeyboardKnobByTarget[static_cast<size_t>(target)]
                           : kNoParameter;
  switch (mVolumFocusedEffect)
  {
    case EVoLumEffectFocus::AMP:
      return GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport
               ? RememberedOrFirst(kSupportAmpParams, remembered)
               : (GetParam(kDualAmpActive)->Bool() ? RememberedOrFirst(kMainAmpDualParams, remembered)
                                                   : RememberedOrFirst(kMainAmpMonoParams, remembered));
    case EVoLumEffectFocus::PITCH:
      return GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose
               ? RememberedOrFirst(kPitchTransposeParams, remembered)
               : RememberedOrFirst(kPitchOctaverParams, remembered);
    case EVoLumEffectFocus::COMP: return RememberedOrFirst(kCompParams, remembered);
    case EVoLumEffectFocus::PRE_NAM1: return RememberedOrFirst(kPreNam1Params, remembered);
    case EVoLumEffectFocus::PRE_NAM2: return RememberedOrFirst(kPreNam2Params, remembered);
    case EVoLumEffectFocus::DELAY:
      return GetParam(kDelaySync)->Bool() ? RememberedOrFirst(kDelaySyncedParams, remembered)
                                          : RememberedOrFirst(kDelayParams, remembered);
    case EVoLumEffectFocus::REVERB:
      return GetParam(kReverbMode)->Int() == volum::kVoLumReverbModeOktaverb
               ? RememberedOrFirst(kOktaverbParams, remembered)
               : RememberedOrFirst(kReverbParams, remembered);
    case EVoLumEffectFocus::TREMOLO:
    {
      const bool sync = GetParam(kTremoloSync)->Bool();
      if (GetParam(kTremoloMode)->Int() == volum::kVoLumTremoloModeHarmonic)
        return sync ? RememberedOrFirst(kTremoloHarmonicSyncedParams, remembered)
                    : RememberedOrFirst(kTremoloHarmonicParams, remembered);
      return sync ? RememberedOrFirst(kTremoloSyncedParams, remembered) : RememberedOrFirst(kTremoloParams, remembered);
    }
    case EVoLumEffectFocus::CHORUS: return RememberedOrFirst(kChorusParams, remembered);
  }
  return _DefaultVoLumKeyboardKnobForFocus();
}

void NeuralAmpModeler::_RememberVoLumKeyboardKnob(int paramIdx)
{
  const int target = volum::keyboard::TargetIndex(mVolumFocusedEffect, mVolumDualAmpFocusedSupport);
  if (target >= 0 && target < static_cast<int>(mVolumLastKeyboardKnobByTarget.size()))
    mVolumLastKeyboardKnobByTarget[target] = paramIdx;
}

bool NeuralAmpModeler::_SelectAdjacentVoLumKnob(int currentParamIdx, int direction)
{
  using namespace volum::keyboard;
  switch (mVolumFocusedEffect)
  {
    case EVoLumEffectFocus::DELAY:
      return GetParam(kDelaySync)->Bool() ? SelectAdjacentFromList(this, kDelaySyncedParams, currentParamIdx, direction)
                                          : SelectAdjacentFromList(this, kDelayParams, currentParamIdx, direction);
    case EVoLumEffectFocus::REVERB:
    {
      const int reverbMode = GetParam(kReverbMode)->Int();
      if (reverbMode == volum::kVoLumReverbModeOktaverb)
        return SelectAdjacentFromList(this, kOktaverbParams, currentParamIdx, direction);
      return SelectAdjacentFromList(this, kReverbParams, currentParamIdx, direction);
    }
    case EVoLumEffectFocus::AMP:
      if (GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport)
        return SelectAdjacentFromList(this, kSupportAmpParams, currentParamIdx, direction);
      if (GetParam(kDualAmpActive)->Bool())
        return SelectAdjacentFromList(this, kMainAmpDualParams, currentParamIdx, direction);
      return SelectAdjacentFromList(this, kMainAmpMonoParams, currentParamIdx, direction);
    case EVoLumEffectFocus::PITCH:
      return GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose
               ? SelectAdjacentFromList(this, kPitchTransposeParams, currentParamIdx, direction)
               : SelectAdjacentFromList(this, kPitchOctaverParams, currentParamIdx, direction);
    case EVoLumEffectFocus::COMP: return SelectAdjacentFromList(this, kCompParams, currentParamIdx, direction);
    case EVoLumEffectFocus::PRE_NAM1: return SelectAdjacentFromList(this, kPreNam1Params, currentParamIdx, direction);
    case EVoLumEffectFocus::PRE_NAM2: return SelectAdjacentFromList(this, kPreNam2Params, currentParamIdx, direction);
    case EVoLumEffectFocus::TREMOLO:
    {
      const bool sync = GetParam(kTremoloSync)->Bool();
      if (GetParam(kTremoloMode)->Int() == volum::kVoLumTremoloModeHarmonic)
        return sync ? SelectAdjacentFromList(this, kTremoloHarmonicSyncedParams, currentParamIdx, direction)
                    : SelectAdjacentFromList(this, kTremoloHarmonicParams, currentParamIdx, direction);
      return sync ? SelectAdjacentFromList(this, kTremoloSyncedParams, currentParamIdx, direction)
                  : SelectAdjacentFromList(this, kTremoloParams, currentParamIdx, direction);
    }
    case EVoLumEffectFocus::CHORUS: return SelectAdjacentFromList(this, kChorusParams, currentParamIdx, direction);
  }
  return false;
}

void NeuralAmpModeler::_SelectVoLumKnob(int paramIdx)
{
  mVolumSelectedKnobParamIdx = paramIdx;
  mVolumSelectedKnobHintText.clear();
  _RememberVoLumKeyboardKnob(paramIdx);

  if (auto* pGfx = GetUI())
  {
    pGfx->ForAllControlsFunc([paramIdx](IControl* pControl) {
      if (auto* pKnob = dynamic_cast<NAMKnobControl*>(pControl))
      {
        pKnob->SetSelectedForKeyboard(pKnob->GetParamIdx() == paramIdx);
      }
    });

    mVolumSelectedKnobHintText = _GetVoLumKnobHintText(paramIdx);

    if (auto* hint = pGfx->GetControlWithTag(kCtrlTagVoLumKeyboardHint))
      hint->As<VoLumKeyboardHintControl>()->SetHintText(mVolumSelectedKnobHintText.c_str());

    _SyncVoLumExactEntry();
  }
}

void NeuralAmpModeler::_ClearVoLumKnobSelection()
{
  mVolumSelectedKnobParamIdx = kNoParameter;
  mVolumSelectedKnobHintText.clear();

  if (auto* pGfx = GetUI())
  {
    pGfx->ForAllControlsFunc([](IControl* pControl) {
      if (auto* pKnob = dynamic_cast<NAMKnobControl*>(pControl))
        pKnob->SetSelectedForKeyboard(false);
    });

    if (auto* hint = pGfx->GetControlWithTag(kCtrlTagVoLumKeyboardHint))
      hint->As<VoLumKeyboardHintControl>()->SetHintText(nullptr);

    _HideVoLumExactEntry();
  }
}

void NeuralAmpModeler::_PromptVoLumKnobExactEntry(int paramIdx, const char* label)
{
  _SelectVoLumKnob(paramIdx);

  if (auto* pGfx = GetUI())
  {
    if (auto* entry = pGfx->GetControlWithTag(kCtrlTagVoLumExactEntry))
    {
      auto* exact = entry->As<VoLumExactEntryControl>();
      exact->ShowForParam(paramIdx, label);
      exact->StartEntry();
    }
  }
}

bool NeuralAmpModeler::_HandleVoLumSelectedKnobKey(const IKeyPress& key)
{
  if (mVolumSelectedKnobParamIdx == kNoParameter)
    return false;

  if (auto* pGfx = GetUI())
  {
    if (auto* pControl = pGfx->GetControlWithParamIdx(mVolumSelectedKnobParamIdx))
    {
      // A mode switch can hide the selected knob out from under the selection - the
      // Tremolo CROSSOVER knob exists only in Harmonic, DELAY TIME is swapped for the
      // DIVISION stepper under Sync, and the pitch modes each own their own knobs.
      // The mode pills do not clear the selection the way the sidebar and the cab row
      // do, so arrows kept editing a parameter that was no longer on screen while the
      // hint bar named it. Drop the selection instead - and report the key as handled,
      // because the handlers below this one take Up/Down to mean "switch amp" and
      // Left/Right to mean "step channel". Both stage a model load and are instantly
      // audible, so letting the key through would trade a silent edit for a loud one.
      if (pControl->IsHidden())
      {
        // The whole selection, not just the index: hand-clearing two fields left the
        // knob wearing its keyboard ring (so it came back looking selected but no
        // longer answering arrows the next time its mode was chosen) and left an open
        // exact-value box with nothing driving it.
        _ClearVoLumKnobSelection();
        _UpdateVoLumKeyboardFocusHint();

        // _HandleVoLumKeyboardFocusKey already ran and declined these two, because it
        // suppresses them whenever a knob is selected. The selection it deferred to
        // was the stale one just dropped, so swallowing them here as well would cost
        // the user a press: Enter would not open the knob that replaced the hidden
        // one, and the on/off key would not toggle the focused block.
        if (key.VK == kVK_RETURN)
          return _ActivateVoLumKeyboardTarget();
#ifdef APP_API
        if (key.VK == ' ')
#else
        if (key.VK == 'b' || key.VK == 'B')
#endif
          return _ToggleVoLumKeyboardTarget();

        return true;
      }

      if (auto* pKnob = dynamic_cast<NAMKnobControl*>(pControl))
      {
        const bool handled = pKnob->HandleKeyboardInput(key);

        if (handled && key.VK == kVK_ESCAPE)
        {
          mVolumSelectedKnobParamIdx = kNoParameter;
          _UpdateVoLumKeyboardFocusHint();
        }

        if (handled)
          _SyncVoLumExactEntry();

        // Nudge returns false at the rail. Up/Down must still be consumed so they
        // cannot fall through to amp load. PAN hits that rail in one coarse step
        // of 1.0; any param at min/max is the same leak.
        return volum::keyboard::SelectedKnobConsumesKind(volum::keyboard::ClassifyVk(key.VK), handled);
      }
    }
  }

  mVolumSelectedKnobParamIdx = kNoParameter;
  return false;
}

void NeuralAmpModeler::_SyncVoLumExactEntry()
{
  if (auto* pGfx = GetUI())
  {
    if (auto* entry = pGfx->GetControlWithTag(kCtrlTagVoLumExactEntry))
    {
      auto* exact = entry->As<VoLumExactEntryControl>();
      if (!exact)
        return;

      exact->SyncTextEntryState();

      if (mVolumSelectedKnobParamIdx == kNoParameter)
      {
        exact->Hide(true);
        return;
      }

      if (exact->IsHidden())
        return;

      if (auto* pControl = pGfx->GetControlWithParamIdx(mVolumSelectedKnobParamIdx))
      {
        if (auto* pKnob = dynamic_cast<NAMKnobControl*>(pControl))
          exact->ShowForParam(mVolumSelectedKnobParamIdx, pKnob->GetKeyboardLabel());
      }
    }
  }
}

void NeuralAmpModeler::_HideVoLumExactEntry()
{
  if (auto* pGfx = GetUI())
  {
    if (auto* entry = pGfx->GetControlWithTag(kCtrlTagVoLumExactEntry))
    {
      if (auto* exact = entry->As<VoLumExactEntryControl>())
        exact->Hide(true);
    }
  }
}
