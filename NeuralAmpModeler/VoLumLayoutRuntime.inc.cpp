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
        if (c->IsHidden() != hide)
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

    _VolumClampSupportFocus();
    const bool dualActive = GetParam(kDualAmpActive)->Bool();
    if (!dualActive)
      mVolumDualAmpFocusedSupport = false;
    const bool supportFocus = dualActive && mVolumDualAmpFocusedSupport;
    if (auto* scale = pGfx->GetControlWithTag(kCtrlTagVoLumAmpList))
      scale->As<VoLumAmpListControl>()->SetLanes(
        dualActive, supportFocus, GetParam(kSupportAmpIdx)->Int(), mVolumCustomSupportIdx);
    _HideControlGroup(pGfx, "AMP_KNOBS", supportFocus);
    _HideControlGroup(pGfx, "SUPPORT_AMP_KNOBS", !supportFocus);
    _HideControlGroup(pGfx, "MAIN_LANE_TOGGLES", supportFocus);
    _HideControlGroup(pGfx, "SUPPORT_LANE_TOGGLES", !supportFocus);
    // Focus is keyboard routing, not visibility. Only a mode can hide a trim.
    const bool transpose = GetParam(kPrePitchMode)->Int() == volum::kVoLumPitchModeTranspose;
    if (auto* level = pGfx->GetControlWithParamIdx(kPrePitchLevel))
    {
      const auto row = volum::dial::Row(0, transpose ? 2 : 3).As<IRECT>();
      if (level->GetRECT().T != row.T)
        level->SetTargetAndDrawRECTs(row);
    }
    _HideControlGroup(pGfx, "PITCH_TRANSPOSE_KNOBS", !transpose);
    _HideControlGroup(pGfx, "PITCH_OCTAVER_KNOBS", transpose);
    _HideControlGroup(pGfx, "REVERB_SHIMMER", GetParam(kReverbMode)->Int() != volum::kVoLumReverbModeOktaverb);
    const bool delaySync = GetParam(kDelaySync)->Bool();
    _HideControlGroup(pGfx, "DELAY_TIME", delaySync);
    _HideControlGroup(pGfx, "DELAY_DIV", !delaySync);
    _HideControlGroup(pGfx, "DELAY_PINGPONG", GetParam(kDelayMode)->Int() == volum::kVoLumDelayModeReverse);
    const bool sync = GetParam(kTremoloSync)->Bool();
    _HideControlGroup(pGfx, "TREMOLO_RATE", sync);
    _HideControlGroup(pGfx, "TREMOLO_DIV", !sync);
    _HideControlGroup(pGfx, "TREMOLO_XOVER", GetParam(kTremoloMode)->Int() != volum::kVoLumTremoloModeHarmonic);
    if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumPreCaptureMenu))
      menu->Hide(true);
    if (auto* menu = pGfx->GetControlWithTag(kCtrlTagVoLumSupportAmpMenu))
      menu->Hide(true);
    _VolumApplyDualAmpFocus();

    if (auto* hero = pGfx->GetControlWithTag(kCtrlTagVoLumHeroImage))
    {
      auto* heroImage = hero->As<VoLumHeroImageControl>();
      heroImage->SetDualAmpState(
        GetParam(kDualAmpActive)->Bool(), mVolumDualAmpFocusedSupport, GetParam(kSupportAmpIdx)->Int());
      const auto& customAmps = volum::custom::MockCustomAmps();
      if (mVolumCustomSupportIdx >= 0 && mVolumCustomSupportIdx < static_cast<int>(customAmps.size()))
        heroImage->SetSupportCustom(true, volum::custom::CustomAmpArt(mVolumCustomSupportIdx),
                                    customAmps[(size_t)mVolumCustomSupportIdx].c_str());
      else
        heroImage->SetSupportCustom(false, 0, "");
    }
    if (auto* title = pGfx->GetControlWithTag(kCtrlTagVoLumSubRowText))
    {
      title->Hide(dualActive);
      title->As<VoLumSubRowTextControl>()->SetName(_VolumMainAmpDisplayName(), true);
    }
    if (auto* bus = pGfx->GetControlWithTag(kCtrlTagVoLumTriptych))
    {
      bus->As<VoLumTriptychControl>()->SetFocus(mVolumFocusedEffect);
      bus->SetDirty(false);
    }
    if (auto* bar = pGfx->GetControlWithTag(kCtrlTagVoLumDialActions))
      bar->SetDirty(false);
    for (int i = 0; i < 8; ++i)
    {
      if (auto* c = pGfx->GetControlWithTag(volum::dial::kCardTags[i]))
      {
        auto* card = c->As<VoLumPedalCardControl>();
        card->SetFocused(mVolumFocusedEffect == volum::dial::kOrder[i]);
        card->SetActiveState(GetParam(volum::dial::kPower[i])->Bool());
      }
    }
  }
}
