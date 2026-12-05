#pragma once

#include "Delay.h"
#include "NoiseGate.h"
#include "RecursiveLinearFilter.h"
#include "Reverb.h"
#include "ToneStack.h"
#include "VoLumChorus.h"
#include "VoLumDualAmpPlan.h"
#include "VoLumIrShapingDsp.h"
#include "VoLumMetronomeDSP.h"
#include "VoLumOutputMode.h"
#include "VoLumPitchShifter.h"
#include "VoLumPreEffects.h"
#include "VoLumTremolo.h"
#include "VoLumTunerDSP.h"
#include "model_loader.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace volum::android::engine
{

// Parameter indices matching Kotlin `com.volum.core.Param.entries` ordinals (0..84).
enum class ParamIndex : int
{
  Input = 0,
  Gate = 1,
  Bass = 2,
  Mid = 3,
  Treble = 4,
  Output = 5,
  GateOn = 6,
  EqOn = 7,

  SupportInput = 8,
  SupportGate = 9,
  SupportBass = 10,
  SupportMid = 11,
  SupportTreble = 12,
  SupportOutput = 13,
  SupportGateOn = 14,
  SupportEqOn = 15,
  SupportPolarity = 16,

  DualOn = 17,
  MainPan = 18,
  SupportPan = 19,

  PitchOn = 20,
  PitchMode = 21,
  PitchSemi = 22,
  PitchMix = 23,
  PitchOctDown = 24,
  PitchOctUp = 25,
  PitchDry = 26,
  PitchVoicing = 27,
  PitchLevel = 28,
  PitchChar = 29,

  CompOn = 30,
  CompAmount = 31,
  CompAttack = 32,
  CompRelease = 33,
  CompLevel = 34,

  Nam1On = 35,
  Nam1Capture = 36,
  Nam1Gain = 37,
  Nam1Bass = 38,
  Nam1Mid = 39,
  Nam1MidHz = 40,
  Nam1Treble = 41,
  Nam1Level = 42,

  Nam2On = 43,
  Nam2Capture = 44,
  Nam2Gain = 45,
  Nam2Bass = 46,
  Nam2Mid = 47,
  Nam2MidHz = 48,
  Nam2Treble = 49,
  Nam2Level = 50,

  ChorusOn = 51,
  ChorusMode = 52,
  ChorusRate = 53,
  ChorusDepth = 54,
  ChorusTone = 55,
  ChorusWidth = 56,
  ChorusMix = 57,

  DelayOn = 58,
  DelayMode = 59,
  DelayTime = 60,
  DelayFeedback = 61,
  DelayMix = 62,
  DelayTone = 63,
  DelayAge = 64,
  DelayPingPong = 65,
  DelaySync = 66,
  DelayDivision = 67,

  ReverbOn = 68,
  ReverbMode = 69,
  ReverbSub = 70,
  ReverbMix = 71,
  ReverbDecay = 72,
  ReverbTone = 73,
  ReverbPreDelay = 74,
  ReverbShimmer = 75,

  TremOn = 76,
  TremMode = 77,
  TremRate = 78,
  TremDepth = 79,
  TremShape = 80,
  TremMix = 81,
  TremXover = 82,
  TremSync = 83,
  TremDivision = 84,

  Count = 85
};

struct EngineSnapshot
{
  std::array<double, static_cast<size_t>(ParamIndex::Count)> params{};
  bool mainIrEnabled = false;
  bool supportIrEnabled = false;
  double mainIrLevelDb = 0.0;
  double mainIrLowCutHz = 0.0;
  double mainIrHighCutHz = 0.0;
  double supportIrLevelDb = 0.0;
  double supportIrLowCutHz = 0.0;
  double supportIrHighCutHz = 0.0;
  int outputMode = volum::kOutputModeDefault;
  bool calibrateInput = false;
  double calibrationDbu = 12.0;
  bool tunerOpen = false;
  bool lite = false;
  bool metronomeOn = false;
  double metronomeBpm = 120.0;
  double metronomeVolume = 0.7;
  int metronomeTimeSig = 3; // 4/4
  bool inputMuted = false;
};

struct TelemetrySnapshot
{
  double inDb = -120.0;
  double outLeftDb = -120.0;
  double outRightDb = -120.0;
  double energy = 0.0;
  int64_t pickAgeMs = -1;
  std::string tunerNote = "E";
  int tunerOctave = 2;
  double tunerHz = 0.0;
  double tunerCents = 0.0;
  bool tunerValid = false;
  int beat = -1;
  double beatPhase = 0.0;
  bool muted = false;
  int64_t framesProcessed = 0;
  std::string loadedMainModel;
  bool mainModelLoaded = false;
  uint64_t mainLoadFailCount = 0;
};

class VoLumDspEngine
{
public:
  explicit VoLumDspEngine(std::string rigsRoot = {});
  ~VoLumDspEngine();

  void Prepare(double sampleRate, int maxBlockSize);
  void SyncParams(const EngineSnapshot& snap);
  void RequestRigLoad(const RigLoadRequest& req);
  void WaitForLoaderIdle();
  // Offline/host-test helper only (caller guarantees audio thread is not running).
  void LoadRigImmediate(const RigLoadRequest& req);

  // Optional test-signal generator for headless emulator verification (amplitude == 0 => off).
  void SetTestInputTone(double freqHz, double amplitude);

  // Real-time audio-thread DSP callback (zero heap allocations, zero blocking locks).
  void ProcessStereoBlock(const float* inMono, float* outLeft, float* outRight, int numFrames) noexcept;

  TelemetrySnapshot ReadTelemetry() const;
  double SampleRate() const noexcept { return mSampleRate.load(std::memory_order_acquire); }
  int MaxBlockSize() const noexcept { return mMaxBlockSize.load(std::memory_order_acquire); }

  // Read-only test inspection helper for snapshot monotonicity stress tests.
  double LastObservedParamRT(ParamIndex idx) const noexcept
  {
    return mSnapshots[mReadSnap].params[static_cast<size_t>(idx)];
  }

private:
  void ProcessChunkRT(const float* inMono, float* outLeft, float* outRight, int nFrames,
                      const EngineSnapshot& p) noexcept;
  void ApplySwapRT(StagedRigSwap* swap) noexcept;
  void ProcessPreChainRT(double**& monoPtrs, const EngineSnapshot& p, int nFrames, double sr) noexcept;
  void ProcessPostChainRT(double* outPtrs[2], const EngineSnapshot& p, int nFrames, bool runChorus, bool runDelay,
                          bool runReverb, bool runTrem, double sr) noexcept;
  void UpdateTelemetryRT(const double* inMono, const double* outL, const double* outR, int nFrames, bool muted,
                         const EngineSnapshot& p, double sr) noexcept;

  std::string mRigsRoot;
  std::atomic<double> mSampleRate{48000.0};
  std::atomic<int> mMaxBlockSize{512};
  static constexpr int kMaxScratchFrames = 4096;

  // Packed wait-free triple buffer for parameter snapshots.
  // Low 2 bits = buffer index (0..2); bit 2 = dirty flag set atomically by writer.
  // Writer-side mutex serializes concurrent UI/MIDI SyncParams callers while RT reader stays wait-free.
  static constexpr int kReadyIndexMask = 3;
  static constexpr int kReadyDirtyBit = 4;
  std::mutex mSyncMutex;
  EngineSnapshot mSnapshots[3];
  int mWriteSnap = 1;
  int mReadSnap = 0;
  std::atomic<int> mReadySnap{2};

  AsyncRigLoader mLoader;

  // Active DSP objects owned exclusively by the audio thread once swapped in.
  std::unique_ptr<ResampledNamModel> mMainModel;
  std::unique_ptr<dsp::ImpulseResponse> mMainIr;
  std::unique_ptr<ResampledNamModel> mSupportModel;
  std::unique_ptr<dsp::ImpulseResponse> mSupportIr;
  std::unique_ptr<ResampledNamModel> mPreModel[2];

  // Lock-free seqlock-protected published model name using atomic words (C++20 race-free on ARM64 & x86_64).
  std::atomic<uint32_t> mLoadedNameSeq{0};
  std::array<std::atomic<uint64_t>, 16> mLoadedMainNameWords{};
  std::atomic<bool> mMainModelLoaded{false};
  std::atomic<uint64_t> mMainLoadFailCount{0};

  // Pre-allocated VoLum DSP modules.
  dsp::effect::VoLumPitch mPitch;
  dsp::effect::VoLumCompressor mPreComp;
  recursive_linear_filter::Level mPreInGain[2];
  dsp::effect::VoLumPreEq mPreEq[2];
  recursive_linear_filter::Level mPreOutGain[2];

  dsp::noise_gate::Trigger mMainGateTrigger;
  dsp::noise_gate::Gain mMainGateGain;
  dsp::tone_stack::BasicNamToneStack mMainToneStack;
  volum::IrShapingLane mMainIrShaping;
  recursive_linear_filter::HighPass mMainDcBlocker;

  dsp::noise_gate::Trigger mSupportGateTrigger;
  dsp::noise_gate::Gain mSupportGateGain;
  dsp::tone_stack::BasicNamToneStack mSupportToneStack;
  volum::IrShapingLane mSupportIrShaping;
  recursive_linear_filter::HighPass mSupportDcBlocker;

  volum::DualAmpDelayLine<double> mDualMainDelayLine;
  volum::DualAmpDelayLine<double> mDualSupportDelayLine;

  volum::ChorusDSP mChorus;
  dsp::effect::Delay mDelay;
  dsp::effect::Reverb mReverb;
  volum::TremoloDSP mTremolo;
  volum::TunerDSP mTuner;
  volum::MetronomeDSP mMetronome;

  // Falling-edge bypass tracking (matches neural-amp-modeler-native.mdc invariants).
  bool mPrePitchWasActive = false;
  bool mPreCompWasActive = false;
  bool mPostChorusWasActive = false;
  bool mPostDelayWasActive = false;
  bool mPostReverbWasActive = false;
  bool mPostTremWasActive = false;

  // Pre-allocated RT scratch buffers (never resized in ProcessStereoBlock).
  std::vector<double> mInBuf;
  std::vector<double> mPreOutBuf;
  std::vector<double> mMainBuf;
  std::vector<double> mSupportInBuf;
  std::vector<double> mSupportOutBuf;
  std::vector<double> mDualMainAlignedBuf;
  std::vector<double> mDualSupportAlignedBuf;
  std::vector<double> mOutLeftBuf;
  std::vector<double> mOutRightBuf;

  // Optional test-input oscillator (for headless emulator E2E/audio tests; amplitude=0 normally).
  std::atomic<double> mTestToneFreq{0.0};
  std::atomic<double> mTestToneAmp{0.0};
  double mTestTonePhase = 0.0;

  // Envelope / pick-transient / telemetry atomics.
  double mEnergyEnv = 0.0;
  double mPrevRms = 0.0;
  int64_t mSamplesSincePick = -1;
  std::atomic<double> mTelInDb{-120.0};
  std::atomic<double> mTelOutLeftDb{-120.0};
  std::atomic<double> mTelOutRightDb{-120.0};
  std::atomic<double> mTelEnergy{0.0};
  std::atomic<int64_t> mTelPickAgeMs{-1};
  std::atomic<int> mTelBeat{-1};
  std::atomic<double> mTelBeatPhase{0.0};
  std::atomic<bool> mTelMuted{false};
  std::atomic<int64_t> mTelFramesProcessed{0};
};

} // namespace volum::android::engine
