// VoLumNightAtlasDeck.inc.cpp: every setting of BUILD's signal line: which control it is,
// where it lies and which group it is shown with, plus the callbacks of the amp's channel,
// cabinet and polarity controls. Tail-#included into the NeuralAmpModeler TU; not a
// separate build target.

namespace
{
// The control group of a setting. _UpdateVoLumLayout shows and hides these by the mode of
// the pedal and the lane of the amp; everything else is always on screen.
const char* RowGroup(volum::line::Section section, int idx, bool support)
{
  using namespace volum::line;
  switch (section)
  {
    case Pitch:
      if (idx == kPitchLevel)
        return "PITCH_KNOBS"; // both modes use it
      return idx == kPitchSemi || idx == kPitchMix ? "PITCH_TRANSPOSE_KNOBS" : "PITCH_OCTAVER_KNOBS";
    case Comp: return "COMP_KNOBS";
    case Nam1: return "PRE_NAM1_KNOBS";
    case Nam2: return "PRE_NAM2_KNOBS";
    case Chorus: return "CHORUS_KNOBS";
    case Section::Delay: return idx == kDlyTime ? "DELAY_TIME" : (idx == kDlyDivision ? "DELAY_DIV" : "DELAY_KNOBS");
    case Reverb: return idx == kRevIntensity ? "REVERB_SHIMMER" : "REVERB_KNOBS";
    case Trem:
      if (idx == kTrmRate || idx == kTrmDivision)
        return idx == kTrmRate ? "TREMOLO_RATE" : "TREMOLO_DIV";
      return idx == kTrmCrossover ? "TREMOLO_XOVER" : "TREMOLO_KNOBS";
    case Amp:
    case kSectionCount: break;
  }
  if (idx == kAmpPan)
    return support ? "SUPPORT_PAN_KNOB" : "MAIN_PAN_KNOB";
  return support ? "SUPPORT_AMP_KNOBS" : "AMP_KNOBS";
}

const char* ModeGroup(volum::line::Section section)
{
  using namespace volum::line;
  switch (section)
  {
    case Pitch: return "PITCH_KNOBS";
    case Chorus: return "CHORUS_KNOBS";
    case Section::Delay: return "DELAY_KNOBS";
    case Reverb: return "REVERB_KNOBS";
    default: return "TREMOLO_KNOBS";
  }
}
} // namespace

// Everything below a pedal's picture: its modes and one row per setting. A row belongs to
// one place for the life of the editor; only which of them are shown changes.
void NeuralAmpModeler::_AttachPedalRows(IGraphics* pGraphics, int sectionIdx, const volum::line::LineViewPtr& view)
{
  using namespace volum::line;
  const auto section = static_cast<Section>(sectionIdx);
  const Box column = ColumnBox(section);
  const SectionParams switches = SwitchesFor(section);
  const ParamTable table = TableFor(section);

  const auto words = [&](const Box& box, int param, std::vector<const char*> names, bool twoLines, const char* group) {
    auto* picker = new VoLumWordPickerControl(ToRect(box), param, std::move(names), twoLines, switches.active, view);
    picker->SetTooltip(SettingTip(param));
    pGraphics->AttachControl(picker, kNoTag, group);
    return picker;
  };
  if (switches.mode >= 0)
    words(ModesBox(column), switches.mode, ModeNames(section), true, ModeGroup(section));

  // Which row a setting lies in follows from the modes that use it.
  std::array<bool, 8> placed{};
  const int modes = std::max(1, static_cast<int>(ModeNames(section).size()));
  for (int mode = 0; mode < modes; ++mode)
    for (const bool sync : {false, true})
    {
      EffectState state;
      state.mode = mode;
      state.sync = sync;
      for (const DeckRow& row : RowsFor(section, state))
      {
        auto& done = placed[static_cast<std::size_t>(row.idx)];
        if (row.kind != RowKind::Setting || done)
          continue;
        done = true;
        const Setting& setting = table[row.idx];
        const IRECT box = ToRect(RowBox(column, row.row));
        const char* group = RowGroup(section, row.idx, false);
        if (setting.param == kDelayDivision || setting.param == kTremoloDivision)
        {
          pGraphics->AttachControl(new VoLumNoteStarControl(box, setting.param, switches.active, view), kNoTag, group);
          continue;
        }
        auto* star = new VoLumStarRowControl(
          box, setting.param, setting.label, setting.suffix, switches.active, volumKnobStyle, view);
        star->SetTooltip(SettingTip(setting.param));
        star->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == setting.param);
        pGraphics->AttachControl(star, kNoTag, group);
        if (setting.param == kDelayAge)
          mVolumDelayAgeKnob = star;
      }
    }

  const Box first = RowBox(column, 0).Padded(-1.f);
  const Box last = RowBox(column, kRowCount - 1);
  switch (section)
  {
    case Pitch:
      words(first, kPrePitchVoicing, {"VINTAGE", "MODERN"}, false, "PITCH_VOICING");
      // Two modes only: INSTANT and POLY. The underlying enum is
      // {Drop=0, Instant=1, Poly=2} (serialization-frozen; Drop is retired from the
      // picker and any legacy Drop preset now plays as the improved INSTANT), so the
      // two words stand for param values {1, 2} via SetValueMap.
      words(first, kPrePitchTransChar, {"INSTANT", "POLY"}, false, "PITCH_TRANSCHAR")
        ->SetValueMap(
          {volum::kVoLumPitchCharacterInstant, volum::kVoLumPitchCharacterPoly}, volum::kVoLumPitchCharacterCount - 1);
      break;
    case Reverb:
      words({column.L, last.T + 1.f, column.R, last.B - 1.f}, kReverbSubMode, {"HALO", "SHIMMER", "BLOOM"}, false,
            "REVERB_SUBTOGGLE");
      break;
    case Section::Delay:
    {
      auto* sync = new VoLumLightSwitchControl(ToRect(SwitchBox(last, 0, 2)), kDelaySync, "SYNC");
      sync->SetTooltip(SettingTip(kDelaySync));
      pGraphics->AttachControl(sync, kNoTag, "DELAY_KNOBS");
      auto* pingPong = new VoLumLightSwitchControl(ToRect(SwitchBox(last, 1, 2)), kDelayPingPong, "PING-PONG");
      pingPong->SetTooltip(SettingTip(kDelayPingPong));
      pGraphics->AttachControl(pingPong, kNoTag, "DELAY_PINGPONG");
      break;
    }
    case Trem:
    {
      auto* sync = new VoLumLightSwitchControl(ToRect(SwitchBox(last, 0, 1)), kTremoloSync, "SYNC");
      sync->SetTooltip(SettingTip(kTremoloSync));
      pGraphics->AttachControl(sync, kNoTag, "TREMOLO_KNOBS");
      break;
    }
    default: break;
  }
}

// Channels, cabinet, gate, EQ, levels, PAN and polarity, once for each lane where the two
// amps have settings of their own.
void NeuralAmpModeler::_AttachAmpStrip(IGraphics* pGraphics, const volum::line::LineViewPtr& view)
{
  using namespace volum::line;
  const AmpStrip l = LayoutAmpStrip(true, false);
  for (const bool support : {false, true})
  {
    const ParamTable table = TableFor(Amp, support);
    const IVStyle& style = support ? volumKnobStyleSupport : volumKnobStyle;
    const Box boxes[] = {l.input, l.gate, l.bass, l.mid, l.treble, l.output};
    for (int i = kAmpInput; i <= kAmpOutput; ++i)
    {
      auto* star = new VoLumStarRowControl(
        ToRect(boxes[i]), table[i].param, table[i].label, table[i].suffix, kNoParameter, style, view, support);
      star->SetTooltip(SettingTip(table[i].param));
      star->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == table[i].param);
      pGraphics->AttachControl(star, kNoTag, RowGroup(Amp, i, support));
    }
    const Box half = support ? Box{l.pan.L, l.panY, l.pan.R, l.pan.B} : Box{l.pan.L, l.pan.T, l.pan.R, l.panY};
    auto* pan = new VoLumPanFlagControl(ToRect(half), table[kAmpPan].param, style, view, support);
    pan->SetTooltip(SettingTip(table[kAmpPan].param));
    pan->SetSelectedForKeyboard(mVolumSelectedKnobParamIdx == table[kAmpPan].param);
    pGraphics->AttachControl(pan, kNoTag, RowGroup(Amp, kAmpPan, support));

    const auto light = [&](const Box& box, int param, const char* label, int tag) {
      auto* control = new VoLumLightSwitchControl(ToRect(box), param, label);
      control->SetTooltip(SettingTip(param));
      pGraphics->AttachControl(control, tag, support ? "SUPPORT_LANE_TOGGLES" : "MAIN_LANE_TOGGLES");
    };
    light(l.gateSwitch, support ? kSupportNoiseGateActive : kNoiseGateActive, "",
          support ? kCtrlTagVoLumSupportNoiseGate : kCtrlTagVoLumNoiseGate);
    light(l.eqSwitch, support ? kSupportEQActive : kEQActive, "EQ", support ? kCtrlTagVoLumSupportEQ : kCtrlTagVoLumEQ);
  }

  auto* channelStep = new VoLumChannelButtonsControl(
    ToRect(l.channels),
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
    ToRect(l.channels),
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
      ToRect(l.cabs),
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
      const float h = VoLumListMenuControl::FitHeight(rows.size(), volum::line::kStatusT - 2.f - top);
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

  pGraphics->AttachControl(new VoLumSupportPolarityControl(
                             ToRect(l.polarity), [this]() { return mSupportPolarityInvert.load(); },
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
