// VoLumNightAtlasLens.inc.cpp: the settings inside the open section of BUILD's signal
// line: which group each belongs to, how it looks, and the callbacks of the amp's channel,
// cabinet and polarity controls. Tail-#included into the NeuralAmpModeler TU; not a
// separate build target.

namespace
{
// The control group of a setting. _UpdateVoLumLayout shows and hides these by the open
// section and its mode.
const char* LensGroup(volum::line::Section section, int idx, bool support)
{
  using namespace volum::line;
  switch (section)
  {
    case Pitch:
      if (idx == kPitchLevel)
        return "PITCH_MODE_PICKER"; // both modes use it
      return idx == kPitchSemi || idx == kPitchMix ? "PITCH_TRANSPOSE_KNOBS" : "PITCH_OCTAVER_KNOBS";
    case Comp: return "COMP_KNOBS";
    case Nam1: return "PRE_NAM1_KNOBS";
    case Nam2: return "PRE_NAM2_KNOBS";
    case Chorus: return "CHORUS_KNOBS";
    case Section::Delay: return idx == kDlyTime ? "DELAY_TIME" : "DELAY_KNOBS";
    case Reverb:
      return idx == kRevPreDelay ? "REVERB_PREDELAY" : (idx == kRevIntensity ? "REVERB_SHIMMER" : "REVERB_KNOBS");
    case Trem: return idx == kTrmRate ? "TREMOLO_RATE" : (idx == kTrmCrossover ? "TREMOLO_XOVER" : "TREMOLO_KNOBS");
    case Amp:
    case kSectionCount: break;
  }
  if (idx == kAmpPan)
    return support ? "SUPPORT_PAN_KNOB" : "MAIN_PAN_KNOB";
  return support ? "SUPPORT_AMP_KNOBS" : "AMP_KNOBS";
}

const char* PowerGroup(volum::line::Section section)
{
  using namespace volum::line;
  switch (section)
  {
    case Pitch: return "PITCH_POWER";
    case Comp: return "COMP_POWER";
    case Nam1: return "PRE_NAM1_POWER";
    case Nam2: return "PRE_NAM2_POWER";
    case Chorus: return "CHORUS_POWER";
    case Section::Delay: return "DELAY_POWER";
    case Reverb: return "REVERB_POWER";
    case Trem: return "TREMOLO_POWER";
    case Amp:
    case kSectionCount: break;
  }
  return "";
}

const char* ModeGroup(volum::line::Section section)
{
  using namespace volum::line;
  switch (section)
  {
    case Pitch: return "PITCH_MODE_PICKER";
    case Chorus: return "CHORUS_KNOBS";
    case Section::Delay: return "DELAY_KNOBS";
    case Reverb: return "REVERB_KNOBS";
    default: return "TREMOLO_KNOBS";
  }
}

VoLumLensKnob::Kind LensKind(volum::line::Section section, int idx)
{
  using namespace volum::line;
  using Kind = VoLumLensKnob::Kind;
  switch (section)
  {
    case Amp: return idx == kAmpPan ? Kind::Pan : (idx >= kAmpBass && idx <= kAmpTreble ? Kind::Row : Kind::Rail);
    case Nam1:
    case Nam2: return idx == kNamGain || idx == kNamLevel ? Kind::Rail : Kind::Row;
    default: break;
  }
  // A setting on a rail in one mode is never beside a dot in another.
  for (int mode = 0; mode < static_cast<int>(std::max<std::size_t>(1, ModeNames(section).size())); ++mode)
  {
    const RailList rails = RailsFor(section, mode);
    for (int i = 0; i < rails.count; ++i)
      if (rails.idx[static_cast<std::size_t>(i)] == idx)
        return Kind::Rail;
  }
  return Kind::Row;
}
} // namespace

// Settings, power switches and mode pickers of the eight pedals, plus the knobs of both
// amp lanes. Knobs get their place from the open section; the rest never moves.
void NeuralAmpModeler::_AttachLens(IGraphics* pGraphics, std::array<class VoLumLensKnob*, kNumParams>& knobs)
{
  using namespace volum::line;
  const auto knob = [&](Section section, int idx, bool support) {
    const LensParam& row = TableFor(section, support)[idx];
    if (row.param == kDelayDivision || row.param == kTremoloDivision)
      return;
    auto* control =
      new VoLumLensKnob(IRECT(kLineL, kSectionT, kLineL + 46.f, kSectionT + 120.f), row.param, row.label, row.suffix,
                        LensKind(section, idx), support ? volumKnobStyleSupport : volumKnobStyle, support);
    if (const char* tip = LensTip(row.param); tip[0])
      control->SetTooltip(tip);
    control->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == row.param);
    pGraphics->AttachControl(control, kNoTag, LensGroup(section, idx, support));
    knobs[static_cast<std::size_t>(row.param)] = control;
  };

  for (int s = 0; s < kSectionCount; ++s)
  {
    const auto section = static_cast<Section>(s);
    for (const bool support : {false, true})
    {
      if (support && section != Amp)
        continue;
      for (int i = 0; i < TableFor(section, support).count; ++i)
        knob(section, i, support);
    }
    if (section == Amp)
      continue;

    const EffectLens l = LayoutEffectLens(section, 0, LensPanel(SectionBoxes(section)[static_cast<std::size_t>(s)]));
    const SectionParams switches = SwitchesFor(section);
    auto* power = new VoLumLensSwitchControl(ToRect(l.power), switches.active, "", ToRect(l.power));
    if (IsNam(section))
    {
      const int slot = section == Nam1 ? 0 : 1;
      const IRECT anchor = ToRect(l.capture);
      power->SetIntercept([this, slot, anchor]() {
        if (!_VolumPreSlotEmpty(slot))
          return false;
        _VolumShowPreCaptureMenu(slot, anchor);
        return true;
      });
    }
    pGraphics->AttachControl(power, kNoTag, PowerGroup(section));
    if (switches.mode >= 0)
    {
      const auto names = ModeNames(section);
      auto* modes = new VoLumSubModePillControl(
        ToRect(l.modes), switches.mode, std::vector<std::string>(names.begin(), names.end()));
      modes->SetFontSize(11.f);
      if (const char* tip = LensTip(switches.mode); tip[0])
        modes->SetTooltip(tip);
      pGraphics->AttachControl(modes, kNoTag, ModeGroup(section));
    }

    switch (section)
    {
      case Pitch:
      {
        auto* voicing = new VoLumSubModePillControl(ToRect(l.bottomA), kPrePitchVoicing, {"VINTAGE", "MODERN"});
        voicing->SetFontSize(10.5f);
        voicing->SetTooltip(LensTip(kPrePitchVoicing));
        pGraphics->AttachControl(voicing, kNoTag, "PITCH_VOICING");
        // Two modes only: INSTANT and POLY. The underlying enum is
        // {Drop=0, Instant=1, Poly=2} (serialization-frozen; Drop is retired from the
        // picker and any legacy Drop preset now plays as the improved INSTANT), so the
        // pill maps its two slots to param values {1, 2} via SetValueMap.
        auto* character = new VoLumSubModePillControl(ToRect(l.bottomA), kPrePitchTransChar, {"INSTANT", "POLY"});
        character->SetValueMap(
          {volum::kVoLumPitchCharacterInstant, volum::kVoLumPitchCharacterPoly}, volum::kVoLumPitchCharacterCount - 1);
        character->SetFontSize(10.5f);
        character->SetTooltip(LensTip(kPrePitchTransChar));
        pGraphics->AttachControl(character, kNoTag, "PITCH_TRANSCHAR");
        break;
      }
      case Reverb:
      {
        auto* flavour = new VoLumSubModePillControl(ToRect(l.bottomA), kReverbSubMode, {"HALO", "SHIMMER", "BLOOM"});
        flavour->SetFontSize(10.5f);
        pGraphics->AttachControl(flavour, kNoTag, "REVERB_SUBTOGGLE");
        break;
      }
      case Section::Delay:
      case Trem:
      {
        const bool delay = section == Section::Delay;
        const int division = delay ? kDelayDivision : kTremoloDivision;
        const auto pill = [](const Box& row) { return IRECT(row.L, row.MH() - 6.f, row.L + 24.f, row.MH() + 6.f); };
        pGraphics->AttachControl(new VoLumLensSwitchControl(
                                   ToRect(l.bottomA), delay ? kDelaySync : kTremoloSync, "TEMPO SYNC", pill(l.bottomA)),
                                 kNoTag, delay ? "DELAY_SYNC" : "TREMOLO_SYNC");
        if (delay)
          pGraphics->AttachControl(
            new VoLumLensSwitchControl(ToRect(l.bottomB), kDelayPingPong, "PING-PONG", pill(l.bottomB)), kNoTag,
            "DELAY_PINGPONG");
        // Takes the place of TIME / RATE while TEMPO SYNC is on.
        auto* step = new VoLumDivisionRowControl(
          ToRect(l.bottomB), [this, division](int newIdx) { _VolumSetDivision(division, newIdx); });
        step->SetChannels({std::begin(kDivisionNames), std::end(kDivisionNames)}, GetParam(division)->Int());
        pGraphics->AttachControl(step, kNoTag, delay ? "DELAY_DIV" : "TREMOLO_DIV");
        (delay ? mVolumDelayDivStep : mVolumTremoloDivStep) = step;
        break;
      }
      default: break;
    }
  }
  mVolumDelayAgeKnob = knobs[kDelayAge];
}

// Channels, cabinet, gate, EQ and polarity. _VolumPlaceAmpLens puts them in place.
void NeuralAmpModeler::_AttachAmpLens(IGraphics* pGraphics)
{
  const IRECT anywhere(
    volum::line::kLineL, volum::line::kSectionT, volum::line::kLineL + 40.f, volum::line::kSectionT + 20.f);
  auto* channelStep = new VoLumChannelButtonsControl(
    anywhere,
    [this](int newIdx) {
      // When a custom MAIN amp is focused, the stepper lists the amp-WIDE gain
      // stages (channel-first). Selecting a channel snaps the cab to one that
      // carries it (No Cab last resort) and stages the .nam via the shared path.
      const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
      if (mVolumCustomMainIdx >= 0 && !supportFocus)
      {
        const auto amp = volum::custom::CustomAmpAt(mVolumCustomMainIdx);
        const auto chans = volum::custom::AssignedChannels(amp);
        // Clear an orphaned IR before the channel resolves to a non-DIRECT stage.
        if (newIdx >= 0 && newIdx < (int)chans.size() && !_VolumActiveScene().activeIrId.empty()
            && !volum::custom::ChannelHasDirect(amp, chans[(size_t)newIdx]))
          _VolumClearIR(false, /*deferToCabSwap=*/true); // the new channel's capture is about to load
        mVolumChannelIdx = std::clamp(newIdx, 0, std::max(0, (int)chans.size() - 1));
        _VolumApplyCustomMainCabs(mVolumCustomMainIdx, false);
        mVolumSettingsDirty = true;
        _VolumMarkPresetDirty();
        return;
      }
      mVolumChannelIdx = newIdx;
      mVolumAmpSettings[mVolumAmpIdx].channelIdx = newIdx;
      mVolumSettingsDirty = true;
      mVolumNeedsLoad.store(true);
      _VolumMarkPresetDirty();
    },
    false);
  channelStep->SetChannels(mVolumChannelLabels, mVolumChannelIdx);
  pGraphics->AttachControl(channelStep, kCtrlTagVoLumChannelStep, "AMP_KNOBS");

  auto* supChannelStep = new VoLumChannelButtonsControl(
    anywhere,
    [this](int newIdx) {
      // Custom SUPPORT partner: the stepper lists the amp-WIDE gain stages
      // (channel-first). Selecting a channel snaps the cab to one that carries
      // it and stages the .nam via the shared path. The custom support loader
      // resolves from mVolumCustomSupportChannel, set inside _VolumApplyCustomMainCabs.
      if (mVolumCustomSupportIdx >= 0)
      {
        const auto amp = volum::custom::CustomAmpAt(mVolumCustomSupportIdx);
        const auto chans = volum::custom::AssignedChannels(amp);
        if (newIdx >= 0 && newIdx < (int)chans.size())
        {
          const int chosen = chans[(size_t)newIdx];
          if (!_VolumActiveScene().supportActiveIrId.empty() && !volum::custom::ChannelHasDirect(amp, chosen))
            _VolumClearIR(true, /*deferToCabSwap=*/true); // the new channel's capture is about to load
          mVolumCustomSupportChannel = chosen; // resolver keeps this channel
        }
        _VolumApplyCustomMainCabs(mVolumCustomSupportIdx, true);
        mVolumSupportNeedsLoad.store(true);
        mVolumSettingsDirty = true;
        _VolumMarkPresetDirty();
        return;
      }
      GetParam(kSupportChannelIdx)->Set(newIdx);
      SendParameterValueFromDelegate(kSupportChannelIdx, GetParam(kSupportChannelIdx)->GetNormalized(), true);
      mVolumSupportNeedsLoad.store(true);
      mVolumSettingsDirty = true;
      _VolumMarkPresetDirty();
    },
    true);
  supChannelStep->SetChannels(mVolumSupportChannelLabels, GetParam(kSupportChannelIdx)->Int());
  pGraphics->AttachControl(supChannelStep, kCtrlTagVoLumSupportChannelStep, "SUPPORT_AMP_KNOBS");

  pGraphics->AttachControl(
    new VoLumSpeakerRowControl(
      anywhere,
      [this](int speakerIdx) {
        // Custom amp focused (MAIN or the custom SUPPORT partner): the cab row
        // is display-only. Switching cabs just retargets that lane's channel
        // stepper (no model load).
        const bool supportFocus = GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport;
        const int customLane = supportFocus ? mVolumCustomSupportIdx : mVolumCustomMainIdx;
        // Picking any baked cab retires the focused lane's active Custom IR: the
        // two cab sources are mutually exclusive. Without this the IR keeps forcing
        // the amp to DIRECT/No-Cab on the next reconcile, so the chosen cab looked
        // like it was never remembered (item: custom amp forgets its speaker).
        const std::string& laneIrId =
          supportFocus ? _VolumActiveScene().supportActiveIrId : _VolumActiveScene().activeIrId;
        if (!laneIrId.empty())
        {
          // Only wait for a capture that is actually coming. An active IR already
          // holds the lane on DIRECT, so picking No Cab reuses the live capture and
          // nothing gets staged - deferring there would hold the IR for the whole
          // bounded wait and make the switch feel stuck.
          const int newSlot = (speakerIdx == 0) ? volum::custom::kDirectSlot : (speakerIdx - 1);
          const bool captureChanges =
            customLane >= 0
              ? newSlot
                  != (supportFocus ? mVolumCustomSupportSlot
                                   : ((mVolumSpeakerIdx == 0) ? volum::custom::kDirectSlot : (mVolumSpeakerIdx - 1)))
              : speakerIdx != (supportFocus ? GetParam(kSupportSpeakerIdx)->Int() : mVolumSpeakerIdx);
          _VolumClearIR(supportFocus, /*deferToCabSwap=*/captureChanges);
        }
        if (customLane >= 0)
        {
          // Channel-first: the row only enables cabs that carry the current gain
          // stage, so a cab pick keeps the channel and just retargets the slot.
          // _VolumApplyCustomMainCabs re-gates the row/stepper and stages the .nam.
          const int slot = (speakerIdx == 0) ? volum::custom::kDirectSlot : (speakerIdx - 1);
          if (supportFocus)
            mVolumCustomSupportSlot = slot;
          else
            mVolumSpeakerIdx = speakerIdx; // gain stage (channelIdx) unchanged
          _VolumApplyCustomMainCabs(customLane, supportFocus);
          mVolumSettingsDirty = true;
          _VolumMarkPresetDirty();
          return;
        }
        // Per-amp cab: when SUPPORT lane is focused while Dual Amp is on, the speaker
        // row drives the support lane's cab; otherwise it drives the MAIN lane.
        if (GetParam(kDualAmpActive)->Bool() && mVolumDualAmpFocusedSupport)
        {
          GetParam(kSupportSpeakerIdx)->Set(speakerIdx);
          SendParameterValueFromDelegate(kSupportSpeakerIdx, GetParam(kSupportSpeakerIdx)->GetNormalized(), true);
          mVolumSettingsDirty = true;
          _VolumRefreshSupportChannels();
          mVolumSupportNeedsLoad.store(true);
        }
        else
        {
          mVolumSpeakerIdx = speakerIdx;
          mVolumAmpSettings[mVolumAmpIdx].speakerIdx = speakerIdx;
          mVolumSettingsDirty = true;
          _VolumRefreshChannels();
          mVolumNeedsLoad.store(true);
        }
        _VolumMarkPresetDirty();
      }),
    kCtrlTagVoLumSpeakerRow, "AMP_CAB_ROW");
  // F7: the speaker row's IR button opens the anchored Custom IR cab dropdown.
  if (auto* spkCtrl = pGraphics->GetControlWithTag(kCtrlTagVoLumSpeakerRow))
    spkCtrl->As<VoLumSpeakerRowControl>()->SetIrMenuCallback([this](const IRECT& anchor) {
      auto* pGfx = GetUI();
      if (!pGfx)
        return;
      auto* raw = pGfx->GetControlWithTag(kCtrlTagVoLumIrMenu);
      if (!raw)
        return;
      if (!raw->IsHidden())
      {
        raw->Hide(true);
        return;
      }
      auto* menu = raw->As<VoLumListMenuControl>();
      const auto& irs = volum::custom::MockIRLibrary();
      // Rows: each custom IR + a single "Manage custom IRs..." entry. Switching
      // back to a baked cab/DIRECT in the speaker row clears any custom IR, so
      // there is no explicit "no IR" row.
      std::vector<VoLumListMenuControl::Row> rows;
      for (int i = 0; i < (int)irs.size(); i++)
        rows.push_back({irs[(size_t)i], i, false, false});
      rows.push_back({"Manage custom IRs...", VoLumListMenuControl::kManage, true, false});

      const float w = 230.f;
      const auto bounds = pGfx->GetBounds();
      const float top = anchor.B + 4.f;
      const float h = std::min(VoLumListMenuControl::MenuHeight(rows.size()), std::max(110.f, bounds.B - top - 8.f));
      float l = anchor.L;
      if (l + w > bounds.R - 4.f)
        l = bounds.R - 4.f - w;
      menu->SetMenuRect(IRECT(l, top, l + w, top + h));
      // Highlight the focused lane's active IR from its scene id (the shared row
      // chip can lag behind the actual lane state, so trust the scene).
      int selectedIr = VoLumListMenuControl::kNone;
      const std::string& laneIrId =
        _VolumSupportFocused() ? _VolumActiveScene().supportActiveIrId : _VolumActiveScene().activeIrId;
      if (!laneIrId.empty())
      {
        const int idx = volum::custom::IRIndexById(laneIrId);
        if (idx >= 0 && idx < (int)irs.size())
          selectedIr = idx;
      }
      menu->SetRows(rows, selectedIr);
      menu->Hide(false);
    });

  const auto toggle = [&](int param, const char* label, int tag, const char* group) {
    pGraphics->AttachControl(new VoLumLensSwitchControl(anywhere, param, label, anywhere), tag, group);
  };
  toggle(kNoiseGateActive, "NOISE GATE", kCtrlTagVoLumNoiseGate, "MAIN_LANE_TOGGLES");
  toggle(kEQActive, "EQ", kCtrlTagVoLumEQ, "MAIN_LANE_TOGGLES");
  toggle(kSupportNoiseGateActive, "NOISE GATE", kCtrlTagVoLumSupportNoiseGate, "SUPPORT_LANE_TOGGLES");
  toggle(kSupportEQActive, "EQ", kCtrlTagVoLumSupportEQ, "SUPPORT_LANE_TOGGLES");

  pGraphics->AttachControl(new VoLumSupportPolarityControl(
                             anywhere, [this]() { return mSupportPolarityInvert.load(); },
                             [this]() {
                               const bool next = !mSupportPolarityInvert.load();
                               mSupportPolarityInvert.store(next);
                               // Active scene, not mVolumAmpSettings[mVolumAmpIdx]: while a custom
                               // MAIN is focused that index still names the parked factory amp, so
                               // writing it there handed the factory amp a polarity it never had.
                               _VolumActiveScene().supportPolarityInvert = next;
                               mVolumSettingsDirty = true;
                               _VolumMarkPresetDirty();
                               if (auto* pGfx = GetUI())
                                 pGfx->SetAllControlsDirty();
                             }),
                           kCtrlTagVoLumSupportPolarity, "SUPPORT_POLARITY_TOGGLE");
}

void NeuralAmpModeler::_VolumPlaceAmpLens(const volum::line::AmpLens& l)
{
  using volum::line::ToRect;
  auto* pGfx = GetUI();
  if (!pGfx)
    return;
  const auto place = [pGfx](int tag, const IRECT& r) {
    auto* c = pGfx->GetControlWithTag(tag);
    if (c && c->GetRECT() != r)
      c->SetTargetAndDrawRECTs(r);
  };
  place(kCtrlTagVoLumChannelStep, ToRect(l.channels));
  place(kCtrlTagVoLumSupportChannelStep, ToRect(l.channels));
  place(kCtrlTagVoLumSpeakerRow, ToRect(l.cabs));
  place(kCtrlTagVoLumSupportPolarity, ToRect(l.polarity));
  const auto placeSwitch = [pGfx](int tag, const IRECT& r) {
    if (auto* c = pGfx->GetControlWithTag(tag))
      c->As<VoLumLensSwitchControl>()->Place(r, IRECT(r.L, r.MH() - 6.f, r.L + 24.f, r.MH() + 6.f));
  };
  placeSwitch(kCtrlTagVoLumNoiseGate, ToRect(l.gateSwitch));
  placeSwitch(kCtrlTagVoLumEQ, ToRect(l.eqSwitch));
  placeSwitch(kCtrlTagVoLumSupportNoiseGate, ToRect(l.gateSwitch));
  placeSwitch(kCtrlTagVoLumSupportEQ, ToRect(l.eqSwitch));
}
