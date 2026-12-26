// VoLumLayoutRuntime.inc.cpp: _HideControlGroup + _UpdateVoLumLayout runtime layout member functions
// Extracted from NeuralAmpModeler.cpp for file-size hygiene. Tail-#included
// into the NeuralAmpModeler translation unit; not a separate build target.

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
  if (pGfx)
  {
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
    if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumModeMenu))
      menu->Hide(true);

    // Before anything reads mVolumDualAmpFocusedSupport. Focus can be pointing at a
    // SUPPORT lane whose amp has just been set to (none), and this pass is what
    // repairs it - so a reader that runs first, like the AMP case below choosing
    // between the two knob groups, would put the support knobs on screen beside a
    // map, cab row and hint bar that have all already moved back to MAIN.
    _VolumClampSupportFocus();

    // Hide/show the correct group based on focused effect. Pedal bypass affects
    // DSP only: visible controls stay editable so users can prepare settings
    // (including by mouse wheel) before engaging the block.
    switch (mVolumFocusedEffect)
    {
      case EVoLumEffectFocus::AMP:
      {
        const bool dualActive = GetParam(kDualAmpActive)->Bool();
        if (!dualActive)
          mVolumDualAmpFocusedSupport = false;
        const bool supportFocus = dualActive && mVolumDualAmpFocusedSupport;
        _HideControlGroup(pGfx, supportFocus ? "SUPPORT_AMP_KNOBS" : "AMP_KNOBS", false);
        break;
      }
      case EVoLumEffectFocus::REVERB:
      {
        const int reverbMode = GetParam(kReverbMode)->Int();
        const bool isOktaverb = reverbMode == volum::kVoLumReverbModeOktaverb;
        _HideControlGroup(pGfx, "REVERB_POWER", false);
        _HideControlGroup(pGfx, "REVERB_KNOBS", false);
        _HideControlGroup(pGfx, "REVERB_PREDELAY", false);
        _HideControlGroup(pGfx, "REVERB_SHIMMER", !isOktaverb);
        // 3-way sub-mode pill is only visible for Oktaverb modes.
        _HideControlGroup(pGfx, "REVERB_SUBTOGGLE", !isOktaverb);
        break;
      }
      case EVoLumEffectFocus::DELAY:
      {
        const int delayMode = GetParam(kDelayMode)->Int();
        const bool isReverse = delayMode == volum::kVoLumDelayModeReverse;
        const bool delaySync = GetParam(kDelaySync)->Bool();
        _HideControlGroup(pGfx, "DELAY_POWER", false);
        _HideControlGroup(pGfx, "DELAY_KNOBS", false);
        _HideControlGroup(pGfx, "DELAY_SYNC", false);
        // TIME knob and the DIVISION stepper share slot 1: one shows at a time.
        _HideControlGroup(pGfx, "DELAY_TIME", delaySync);
        _HideControlGroup(pGfx, "DELAY_DIV", !delaySync);
        if (mVolumDelayDivStep)
          mVolumDelayDivStep->SetChannels(
            {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"}, GetParam(kDelayDivision)->Int());
        // Ping-pong has no meaning for reversed taps; hide that control row when Reverse.
        _HideControlGroup(pGfx, "DELAY_PINGPONG", isReverse);
        // The shared kDelayAge slot does meaningfully different things per mode. Swap the
        // visible label and the knob/value tooltip so the user can read what the knob does
        // without having to consult the design guide.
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
        if (mVolumDelayAgeKnob)
        {
          mVolumDelayAgeKnob->SetLensLabel(ageLabel);
          mVolumDelayAgeKnob->SetTooltip(ageTip);
        }
        break;
      }
      case EVoLumEffectFocus::PITCH:
      {
        const bool isTranspose = GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose;
        _HideControlGroup(pGfx, "PITCH_POWER", false);
        _HideControlGroup(pGfx, "PITCH_MODE_PICKER", false);
        _HideControlGroup(pGfx, "PITCH_TRANSPOSE_KNOBS", !isTranspose);
        _HideControlGroup(pGfx, "PITCH_OCTAVER_KNOBS", isTranspose);
        // Vintage/Modern voicing only applies to the Octaver engine; Drop/Instant
        // character only applies to Transpose (they share the same slot).
        _HideControlGroup(pGfx, "PITCH_VOICING", isTranspose);
        _HideControlGroup(pGfx, "PITCH_TRANSCHAR", !isTranspose);
        break;
      }
      case EVoLumEffectFocus::COMP:
        _HideControlGroup(pGfx, "COMP_POWER", false);
        _HideControlGroup(pGfx, "COMP_KNOBS", false);
        break;
      case EVoLumEffectFocus::PRE_NAM1:
        _HideControlGroup(pGfx, "PRE_NAM1_POWER", false);
        _HideControlGroup(pGfx, "PRE_NAM1_KNOBS", _VolumPreSlotEmpty(0));
        break;
      case EVoLumEffectFocus::PRE_NAM2:
        _HideControlGroup(pGfx, "PRE_NAM2_POWER", false);
        _HideControlGroup(pGfx, "PRE_NAM2_KNOBS", _VolumPreSlotEmpty(1));
        break;
      case EVoLumEffectFocus::CHORUS:
        // Every voice uses the same five knobs, so there is no per-mode swap here.
        _HideControlGroup(pGfx, "CHORUS_POWER", false);
        _HideControlGroup(pGfx, "CHORUS_KNOBS", false);
        break;
      case EVoLumEffectFocus::TREMOLO:
      {
        const bool sync = GetParam(kTremoloSync)->Bool();
        const bool harmonic = GetParam(kTremoloMode)->Int() == volum::kVoLumTremoloModeHarmonic;
        _HideControlGroup(pGfx, "TREMOLO_POWER", false);
        _HideControlGroup(pGfx, "TREMOLO_KNOBS", false);
        _HideControlGroup(pGfx, "TREMOLO_SYNC", false);
        // RATE knob and the DIVISION stepper share slot 1: one shows at a time.
        _HideControlGroup(pGfx, "TREMOLO_RATE", sync);
        _HideControlGroup(pGfx, "TREMOLO_DIV", !sync);
        // Band-split CROSSOVER knob only matters in Harmonic mode.
        _HideControlGroup(pGfx, "TREMOLO_XOVER", !harmonic);
        if (mVolumTremoloDivStep)
          mVolumTremoloDivStep->SetChannels(
            {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"}, GetParam(kTremoloDivision)->Int());
        break;
      }
    }

    bool ampExpanded = (mVolumExpandedSection == EVoLumSection::AMP);
    const bool dualActiveNow = GetParam(kDualAmpActive)->Bool();
    const bool supportFocusNow = dualActiveNow && mVolumDualAmpFocusedSupport;
    _HideControlGroup(pGfx, "MAIN_LANE_TOGGLES", !ampExpanded || supportFocusNow);
    _HideControlGroup(pGfx, "SUPPORT_LANE_TOGGLES", !ampExpanded || !supportFocusNow);
    _HideControlGroup(pGfx, "AMP_CAB_ROW", !ampExpanded);

    _VolumApplyDualAmpFocus();

    // The section that holds the focus is the open one. The move draws over the
    // settings, which take their final places right away.
    if (auto* move = pGfx->GetControlWithTag(kCtrlTagVoLumLineMove))
      move->As<VoLumLineMoveControl>()->Open(volum::line::SectionForFocus(mVolumFocusedEffect));
    pGfx->ForControlInGroup("SIGNAL_LINE", [](IControl* c) { c->As<VoLumLineSectionControl>()->Refresh(); });
  }
}
