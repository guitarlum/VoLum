// VoLumLayoutRuntime.inc.cpp: _HideControlGroup + _UpdateVoLumLayout runtime layout member functions
// Entry B Round 4 (The Sonic Atlas & Studio Board):
//   - Upper Stage is always visible in BUILD (Atlas | Rig Sheet | Vault).
//     Hero & Dossier stay live beside Atlas and Vault, and hide cleanly when Rig Sheet spans full width.
//   - Middle 9-Module Signal Board is ALWAYS visible & stationary (0px shift).
//   - Lower Studio Sculpt Console switches cleanly between AMP (CH + Cabs + NG/EQ + 6 knobs)
//     and whichever effect is focused (Identity/Motif/Modes + effect knobs).
// Tail-#included into the NeuralAmpModeler translation unit; not a separate build target.

void NeuralAmpModeler::_HideControlGroup(iplug::igraphics::IGraphics* pGfx, const char* group, bool hide)
{
  if (pGfx)
  {
    pGfx->ForAllControlsFunc([group, hide](iplug::igraphics::IControl* c) {
      if (c->GetGroup() && std::strcmp(c->GetGroup(), group) == 0)
      {
        c->Hide(hide);
      }
    });
  }
}

void NeuralAmpModeler::_UpdateVoLumLayout(iplug::igraphics::IGraphics* pGfx)
{
  if (!pGfx)
    pGfx = GetUI();
  if (!pGfx)
    return;

  _HideControlGroup(pGfx, "AMP_CONSOLE_CHROME", true);
  _HideControlGroup(pGfx, "AMP_KNOBS", true);
  _HideControlGroup(pGfx, "SUPPORT_AMP_KNOBS", true);
  _HideControlGroup(pGfx, "REVERB_KNOBS", true);
  _HideControlGroup(pGfx, "REVERB_SHIMMER", true);
  _HideControlGroup(pGfx, "REVERB_PREDELAY", true);
  _HideControlGroup(pGfx, "REVERB_SUBTOGGLE", true);
  _HideControlGroup(pGfx, "REVERB_POWER", true);
  _HideControlGroup(pGfx, "DELAY_KNOBS", true);
  _HideControlGroup(pGfx, "DELAY_TIME", true);
  _HideControlGroup(pGfx, "DELAY_DIV", true);
  _HideControlGroup(pGfx, "DELAY_SYNC", true);
  _HideControlGroup(pGfx, "DELAY_PINGPONG", true);
  _HideControlGroup(pGfx, "DELAY_POWER", true);
  _HideControlGroup(pGfx, "TREMOLO_KNOBS", true);
  _HideControlGroup(pGfx, "TREMOLO_RATE", true);
  _HideControlGroup(pGfx, "TREMOLO_DIV", true);
  _HideControlGroup(pGfx, "TREMOLO_XOVER", true);
  _HideControlGroup(pGfx, "TREMOLO_SYNC", true);
  _HideControlGroup(pGfx, "TREMOLO_POWER", true);
  _HideControlGroup(pGfx, "CHORUS_KNOBS", true);
  _HideControlGroup(pGfx, "CHORUS_POWER", true);
  _HideControlGroup(pGfx, "COMP_KNOBS", true);
  _HideControlGroup(pGfx, "COMP_POWER", true);
  _HideControlGroup(pGfx, "PRE_NAM1_KNOBS", true);
  _HideControlGroup(pGfx, "PRE_NAM1_POWER", true);
  _HideControlGroup(pGfx, "PRE_NAM2_KNOBS", true);
  _HideControlGroup(pGfx, "PRE_NAM2_POWER", true);
  _HideControlGroup(pGfx, "PITCH_POWER", true);
  _HideControlGroup(pGfx, "PITCH_MODE_PICKER", true);
  _HideControlGroup(pGfx, "PITCH_TRANSPOSE_KNOBS", true);
  _HideControlGroup(pGfx, "PITCH_OCTAVER_KNOBS", true);
  _HideControlGroup(pGfx, "PITCH_VOICING", true);
  _HideControlGroup(pGfx, "PITCH_TRANSCHAR", true);
  _HideControlGroup(pGfx, "MAIN_LANE_TOGGLES", true);
  _HideControlGroup(pGfx, "SUPPORT_LANE_TOGGLES", true);
  if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumPreCaptureMenu))
    menu->Hide(true);
  if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumSupportAmpMenu))
    menu->Hide(true);

  // Repair stale SUPPORT focus before anything reads mVolumDualAmpFocusedSupport.
  _VolumClampSupportFocus();
  const bool rigSheetOpen = (mVolumBuildStageMode == volum::build_b::StageMode::RigSheet);
  if (rigSheetOpen || !GetParam(kDualAmpActive)->Bool())
    mVolumAtlasPickingSupport = false;

  // Upper Stage & Stationary Signal Board + Sculpt Console are ALWAYS visible in BUILD.
  const auto stageGeom =
    volum::build_b::ComputeBuildBGeometry(volum::build_b::FromRect(pGfx->GetBounds()), mVolumExpandedRackFx);
  if (auto* atlas = pGfx->GetControlWithTag(kCtrlTagVoLumSonicAtlas))
  {
    atlas->As<VoLumSonicAtlasControl>()->SetActiveBounds(stageGeom.atlas.stageBounds.As<IRECT>(), rigSheetOpen);
    atlas->Hide(false);
  }
  if (auto* rack = pGfx->GetControlWithTag(kCtrlTagVoLumLiveRack))
    rack->Hide(false);
  if (auto* console = pGfx->GetControlWithTag(kCtrlTagVoLumSculptConsole))
    console->Hide(false);
  if (auto* dossier = pGfx->GetControlWithTag(kCtrlTagVoLumAmpDossier))
    dossier->Hide(rigSheetOpen);

  const bool ampFocused = !volum::build_b::IsValidRackUnit(mVolumExpandedRackFx);
  if (auto* spkRow = pGfx->GetControlWithTag(kCtrlTagVoLumSpeakerRow))
    spkRow->Hide(!ampFocused);

  if (ampFocused)
  {
    const bool dualActive = GetParam(kDualAmpActive)->Bool();
    if (!dualActive)
      mVolumDualAmpFocusedSupport = false;
    const bool supportFocus = dualActive && mVolumDualAmpFocusedSupport;
    _HideControlGroup(pGfx, "AMP_CONSOLE_CHROME", false);
    _HideControlGroup(pGfx, supportFocus ? "SUPPORT_AMP_KNOBS" : "AMP_KNOBS", false);
    _HideControlGroup(pGfx, supportFocus ? "SUPPORT_LANE_TOGGLES" : "MAIN_LANE_TOGGLES", false);
  }
  else
  {
    // Show ONLY the focused effect's real knobs / pills / toggles inside the Sculpt Console.
    // Pedal bypass affects DSP only: visible controls stay editable so users can
    // dial in settings before engaging the unit.
    using volum::build_b::RackUnit;
    switch (mVolumExpandedRackFx)
    {
      case RackUnit::Pitch:
      {
        const bool isTranspose = GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose;
        _HideControlGroup(pGfx, "PITCH_TRANSPOSE_KNOBS", !isTranspose);
        _HideControlGroup(pGfx, "PITCH_OCTAVER_KNOBS", isTranspose);
        _HideControlGroup(pGfx, "PITCH_VOICING", isTranspose);
        _HideControlGroup(pGfx, "PITCH_TRANSCHAR", !isTranspose);
        break;
      }
      case RackUnit::Comp: _HideControlGroup(pGfx, "COMP_KNOBS", false); break;
      case RackUnit::Nam1: _HideControlGroup(pGfx, "PRE_NAM1_KNOBS", false); break;
      case RackUnit::Nam2: _HideControlGroup(pGfx, "PRE_NAM2_KNOBS", false); break;
      case RackUnit::Chorus: _HideControlGroup(pGfx, "CHORUS_KNOBS", false); break;
      case RackUnit::Delay:
      {
        const int delayMode = GetParam(kDelayMode)->Int();
        const bool isReverse = delayMode == volum::kVoLumDelayModeReverse;
        const bool delaySync = GetParam(kDelaySync)->Bool();
        _HideControlGroup(pGfx, "DELAY_KNOBS", false);
        _HideControlGroup(pGfx, "DELAY_SYNC", false);
        _HideControlGroup(pGfx, "DELAY_TIME", delaySync);
        _HideControlGroup(pGfx, "DELAY_DIV", !delaySync);
        if (mVolumDelayDivStep)
          mVolumDelayDivStep->SetChannels(
            {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"}, GetParam(kDelayDivision)->Int());
        _HideControlGroup(pGfx, "DELAY_PINGPONG", isReverse);

        const char* ageLabel = "AGE";
        const char* ageTip = "Adds character to the delay tail (effect varies by mode).";
        switch (delayMode)
        {
          case volum::kVoLumDelayModeDigital:
            ageLabel = "GRIT";
            ageTip =
              "Digital mode: adds bit-crush quantisation and a tape-machine noise "
              "floor on top of the repeats. At 0 the wet signal is bit-perfect.";
            break;
          case volum::kVoLumDelayModeAnalog:
            ageLabel = "WEAR";
            ageTip =
              "Analog mode: increases BBD chorus depth, HF darkness and compander "
              "softness. 0.5 is classic Memory Man, 1.0 is heavy chorused wear.";
            break;
          case volum::kVoLumDelayModeReverse:
            ageLabel = "BLOOM";
            ageTip =
              "Reverse mode: softens the old edge-faded reverse slice toward a "
              "smooth sin^2 swell. Higher = more pad-like bloom.";
            break;
          default: break;
        }
        if (mVolumDelayAgeLabel)
          mVolumDelayAgeLabel->SetLabel(ageLabel);
        if (mVolumDelayAgeKnob)
          mVolumDelayAgeKnob->SetTooltip(ageTip);
        if (mVolumDelayAgeValue)
          mVolumDelayAgeValue->SetTooltip(ageTip);
        break;
      }
      case RackUnit::Reverb:
      {
        const int reverbMode = GetParam(kReverbMode)->Int();
        const bool isOktaverb = reverbMode == volum::kVoLumReverbModeOktaverb;
        _HideControlGroup(pGfx, "REVERB_KNOBS", false);
        _HideControlGroup(pGfx, "REVERB_PREDELAY", false);
        _HideControlGroup(pGfx, "REVERB_SHIMMER", !isOktaverb);
        _HideControlGroup(pGfx, "REVERB_SUBTOGGLE", !isOktaverb);
        if (mVolumReverbSubModePill && isOktaverb)
          mVolumReverbSubModePill->SetLabels({"HALO", "SHIMMER", "BLOOM"});
        break;
      }
      case RackUnit::Tremolo:
      {
        const bool sync = GetParam(kTremoloSync)->Bool();
        const bool harmonic = GetParam(kTremoloMode)->Int() == volum::kVoLumTremoloModeHarmonic;
        _HideControlGroup(pGfx, "TREMOLO_KNOBS", false);
        _HideControlGroup(pGfx, "TREMOLO_SYNC", false);
        _HideControlGroup(pGfx, "TREMOLO_RATE", sync);
        _HideControlGroup(pGfx, "TREMOLO_DIV", !sync);
        _HideControlGroup(pGfx, "TREMOLO_XOVER", !harmonic);
        if (mVolumTremoloDivStep)
          mVolumTremoloDivStep->SetChannels(
            {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"}, GetParam(kTremoloDivision)->Int());
        break;
      }
      default: break;
    }

    const auto geom =
      volum::build_b::ComputeBuildBGeometry(volum::build_b::FromRect(pGfx->GetBounds()), mVolumExpandedRackFx);
    _VolumPositionExpandedRackDrawer(pGfx, geom.rack.fxKnobDeck);
  }

  _VolumApplyDualAmpFocus();

  if (auto* hero = pGfx->GetControlWithTag(kCtrlTagVoLumHeroImage))
  {
    auto* heroImage = hero->As<VoLumHeroImageControl>();
    heroImage->SetDualAmpState(
      GetParam(kDualAmpActive)->Bool(), mVolumDualAmpFocusedSupport, GetParam(kSupportAmpIdx)->Int());
    const auto& customAmps = volum::custom::MockCustomAmps();
    if (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < static_cast<int>(customAmps.size()))
      heroImage->SetSupportCustom(
        true, volum::custom::CustomAmpArt(mVolumCustomSupportIdx), customAmps[(size_t)mVolumCustomSupportIdx].c_str());
    else
      heroImage->SetSupportCustom(false, 0, "");
    hero->Hide(rigSheetOpen);
  }

  _VolumSyncBuildBControls(pGfx);
}
