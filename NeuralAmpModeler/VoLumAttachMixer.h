#pragma once

#include "VoLumMixerControls.h"

namespace volum::dial
{
inline constexpr std::array<int, 8> kCardTags = {
  kCtrlTagVoLumPitchCard,  kCtrlTagVoLumCompCard,  kCtrlTagVoLumPreNam1Card, kCtrlTagVoLumPreNam2Card,
  kCtrlTagVoLumChorusCard, kCtrlTagVoLumDelayCard, kCtrlTagVoLumReverbCard,  kCtrlTagVoLumTremoloCard};

inline void AttachMixer(IGraphics* ui, const IVStyle& style, const VoLumPedalCardControl::ClickCallback& click)
{
  for (int i = 0; i < 8; i++)
  {
    auto* card = new VoLumPedalCardControl(Card(i).As<IRECT>(), kOrder[i], click);
    ui->AttachControl(card, kCardTags[i]);
    static const char* const tips[] = {"Shift notes or blend octaves", "Even out the pick attack",
                                       "Drive the amp with a capture", "Stack a second capture",
                                       "Spread the stereo image",      "Space the repeats",
                                       "Shape the room tail",          "Pulse the rig"};
    card->SetTooltip(tips[i]);
  }
  const auto trim = [&](int strip, int index, int param, const char* label, const char* unit = "",
                        const char* group = "") {
    ui->AttachControl(new VoLumTrimControl(Row(strip, index).As<IRECT>(), param, label, unit, style), -1, group);
  };
  const auto choice = [&](int strip, int index, int param, const std::vector<std::string>& labels,
                          const char* group = "", int first = 0) {
    ui->AttachControl(new VoLumMixerChoiceControl(Row(strip, index).As<IRECT>(), param, labels, first), -1, group);
  };
  choice(0, -1, kPrePitchMode, {"Transpose", "Octaver"});
  trim(0, 0, kPrePitchSemitones, "Semi", "st", "PITCH_TRANSPOSE_KNOBS");
  trim(0, 1, kPrePitchMix, "Mix", "%", "PITCH_TRANSPOSE_KNOBS");
  trim(0, 0, kPrePitchOctDown, "Oct dn", "%", "PITCH_OCTAVER_KNOBS");
  trim(0, 1, kPrePitchOctUp, "Oct up", "%", "PITCH_OCTAVER_KNOBS");
  trim(0, 2, kPrePitchDry, "Dry", "%", "PITCH_OCTAVER_KNOBS");
  // LEVEL is shared. Two controls bound to it made exact entry find a hidden knob.
  trim(0, 3, kPrePitchLevel, "Level", "dB");
  choice(0, 4, kPrePitchVoicing, {"Vintage", "Modern"}, "PITCH_OCTAVER_KNOBS");
  choice(0, 3, kPrePitchTransChar, {"Instant", "Poly"}, "PITCH_TRANSPOSE_KNOBS", kVoLumPitchCharacterInstant);
  trim(1, 0, kPreCompAmount, "Input");
  trim(1, 1, kPreCompAttack, "Attack", "ms");
  trim(1, 2, kPreCompRelease, "Release", "ms");
  trim(1, 3, kPreCompLevel, "Output", "dB");
  for (int i : {2, 3})
  {
    const auto& params = i == 2 ? keyboard::kPreNam1Params : keyboard::kPreNam2Params;
    trim(i, 0, params[0], "Gain", "dB");
    trim(i, 1, params[1], "Bass");
    trim(i, 2, params[2], "Mid");
    trim(i, 3, params[3], "Mid Hz", "Hz");
    trim(i, 4, params[4], "Treble");
    trim(i, 5, params[5], "Level", "dB");
  }
  choice(4, -1, kChorusMode, {"Classic", "Warped", "Clear", "Ensemble"});
  trim(4, 0, kChorusRate, "Rate", "%");
  trim(4, 1, kChorusDepth, "Depth", "%");
  trim(4, 2, kChorusTone, "Tone", "%");
  trim(4, 3, kChorusWidth, "Width", "%");
  trim(4, 4, kChorusMix, "Mix", "%");

  const std::vector<std::string> divisions = {"1/2", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"};
  choice(5, -1, kDelayMode, {"Digital", "Analog", "Reverse"});
  trim(5, 0, kDelayTime, "Time", "ms", "DELAY_TIME");
  choice(5, 0, kDelayDivision, divisions, "DELAY_DIV");
  trim(5, 1, kDelayFeedback, "Feedback", "%");
  trim(5, 2, kDelayMix, "Mix", "%");
  trim(5, 3, kDelayTone, "Tone");
  trim(5, 4, kDelayAge, "Grit");
  const auto taps = Row(5, 5).As<IRECT>();
  ui->AttachControl(
    new VoLumMixerSwitchControl(taps.GetFromLeft(51), kDelayPingPong, "Ping Pong", "Ping-Pong"), -1, "DELAY_PINGPONG");
  ui->AttachControl(new VoLumMixerSwitchControl(taps.GetFromRight(31), kDelaySync, "Sync", "Tempo Sync"));
  choice(6, -1, kReverbMode, {"Hall", "Plate", "Oktaverb"});
  trim(6, 0, kReverbMix, "Mix", "%");
  trim(6, 1, kReverbDecay, "Decay", "s");
  trim(6, 2, kReverbTone, "Tone");
  trim(6, 3, kReverbPreDelay, "Pre-delay", "ms");
  trim(6, 4, kReverbShimmer, "Intensity", "%", "REVERB_SHIMMER");
  choice(6, 5, kReverbSubMode, {"Halo", "Shimmer", "Bloom"}, "REVERB_SHIMMER");
  choice(7, -1, kTremoloMode, {"Optical", "Bias", "Harmonic"});
  trim(7, 0, kTremoloRate, "Rate", "Hz", "TREMOLO_RATE");
  choice(7, 0, kTremoloDivision, divisions, "TREMOLO_DIV");
  trim(7, 1, kTremoloDepth, "Depth", "%");
  trim(7, 2, kTremoloShape, "Shape", "%");
  trim(7, 3, kTremoloMix, "Mix", "%");
  trim(7, 4, kTremoloCrossover, "X-over", "Hz", "TREMOLO_XOVER");
  ui->AttachControl(new VoLumMixerSwitchControl(Row(7, 5).As<IRECT>(), kTremoloSync, "Sync", "Tempo Sync"));
}
} // namespace volum::dial
