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
    if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumPreCaptureMenu))
      menu->Hide(true);
    if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumSupportAmpMenu))
      menu->Hide(true);

    // Before anything reads mVolumDualAmpFocusedSupport. Focus can be pointing at a
    // SUPPORT lane whose amp has just been set to (none), and this pass is what
    // repairs it - so a reader that runs first, like the choice between the two knob
    // groups below, would put the support knobs on screen beside a map, cab row and
    // hint bar that have all already moved back to MAIN.
    _VolumClampSupportFocus();

    // Every pedal and the amp are always on screen, bypassed or not, so a sound can be
    // prepared before it is switched on. Only what a mode does not use stays away.
    if (!GetParam(kDualAmpActive)->Bool())
      mVolumDualAmpFocusedSupport = false;
    const bool supportFocus = mVolumDualAmpFocusedSupport;
    _HideControlGroup(pGfx, "AMP_KNOBS", supportFocus);
    _HideControlGroup(pGfx, "SUPPORT_AMP_KNOBS", !supportFocus);
    _HideControlGroup(pGfx, "MAIN_LANE_TOGGLES", supportFocus);
    _HideControlGroup(pGfx, "SUPPORT_LANE_TOGGLES", !supportFocus);

    const bool isTranspose = GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose;
    _HideControlGroup(pGfx, "PITCH_TRANSPOSE_KNOBS", !isTranspose);
    _HideControlGroup(pGfx, "PITCH_OCTAVER_KNOBS", isTranspose);
    // Vintage/Modern voicing only applies to the Octaver engine; Instant/Poly
    // character only applies to Transpose (they share the same row).
    _HideControlGroup(pGfx, "PITCH_VOICING", isTranspose);
    _HideControlGroup(pGfx, "PITCH_TRANSCHAR", !isTranspose);

    _HideControlGroup(pGfx, "PRE_NAM1_KNOBS", _VolumPreSlotEmpty(0));
    _HideControlGroup(pGfx, "PRE_NAM2_KNOBS", _VolumPreSlotEmpty(1));

    // TIME / RATE and the note length share the first row: one shows at a time.
    const bool delaySync = GetParam(kDelaySync)->Bool();
    _HideControlGroup(pGfx, "DELAY_TIME", delaySync);
    _HideControlGroup(pGfx, "DELAY_DIV", !delaySync);
    // Ping-pong has no meaning for reversed taps.
    const int delayMode = GetParam(kDelayMode)->Int();
    _HideControlGroup(pGfx, "DELAY_PINGPONG", delayMode == volum::kVoLumDelayModeReverse);
    // The shared kDelayAge slot does meaningfully different things per mode. Swap the
    // visible label and the tooltip so the user can read what it does.
    if (mVolumDelayAgeKnob)
    {
      mVolumDelayAgeKnob->SetRowLabel(volum::line::DelayAgeLabel(delayMode));
      mVolumDelayAgeKnob->SetTooltip(volum::line::DelayAgeTip(delayMode));
    }

    // INTENSITY and its three flavours belong to OKTAVERB, X-OVER to HARMONIC.
    const bool isOktaverb = GetParam(kReverbMode)->Int() == volum::kVoLumReverbModeOktaverb;
    _HideControlGroup(pGfx, "REVERB_SHIMMER", !isOktaverb);
    _HideControlGroup(pGfx, "REVERB_SUBTOGGLE", !isOktaverb);
    const bool tremSync = GetParam(kTremoloSync)->Bool();
    _HideControlGroup(pGfx, "TREMOLO_RATE", tremSync);
    _HideControlGroup(pGfx, "TREMOLO_DIV", !tremSync);
    _HideControlGroup(pGfx, "TREMOLO_XOVER", GetParam(kTremoloMode)->Int() != volum::kVoLumTremoloModeHarmonic);

    _VolumApplyDualAmpFocus();
    _VolumRefreshSignalLine();
  }
}
