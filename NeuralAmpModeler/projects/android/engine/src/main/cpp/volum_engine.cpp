#include "volum_engine.h"

#include "VoLumAmpeteCatalog.h"
#include "VoLumDspStaging.h"
#include "VoLumLevelMute.h"
#include "VoLumMasterSafety.h"
#include "VoLumNanGuard.h"
#include "VoLumOutputMode.h"
#include "VoLumProcessingPlan.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
  #include <xmmintrin.h>
#endif

namespace volum::android::engine
{
namespace
{
constexpr double kDcBlockerHz = 5.0;
constexpr double kTwoPi = 6.28318530717958647692;

// RAII flush-to-zero / denormals-are-zero guard for RT audio callbacks on x86_64 and ARM64.
// Prevents IIR/reverb subnormal CPU spikes while restoring the caller's FP control word on exit.
struct ScopedDisableDenormals
{
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
  unsigned int savedMxcsr = 0;
  ScopedDisableDenormals() noexcept
  {
    savedMxcsr = _mm_getcsr();
    // FTZ (bit 15 = 0x8000) | DAZ (bit 6 = 0x0040)
    _mm_setcsr(savedMxcsr | 0x8040u);
  }
  ~ScopedDisableDenormals() noexcept { _mm_setcsr(savedMxcsr); }
#elif defined(__aarch64__)
  uint64_t savedFpcr = 0;
  ScopedDisableDenormals() noexcept
  {
    asm volatile("mrs %0, fpcr" : "=r"(savedFpcr));
    const uint64_t next = savedFpcr | (1ULL << 24); // FZ bit
    asm volatile("msr fpcr, %0" : : "r"(next));
  }
  ~ScopedDisableDenormals() noexcept { asm volatile("msr fpcr, %0" : : "r"(savedFpcr)); }
#else
  ScopedDisableDenormals() noexcept = default;
  ~ScopedDisableDenormals() noexcept = default;
#endif
};

inline double P(const EngineSnapshot& s, ParamIndex idx) noexcept
{
  return s.params[static_cast<size_t>(idx)];
}

inline bool On(const EngineSnapshot& s, ParamIndex idx) noexcept
{
  return P(s, idx) >= 0.5;
}

inline double DbToLin(double db) noexcept
{
  return std::pow(10.0, db / 20.0);
}

inline double PeakToDb(double peak) noexcept
{
  if (!(peak > 1e-6))
    return -120.0;
  return 20.0 * std::log10(peak);
}

dsp::noise_gate::TriggerParams MakeGateParams(double thresholdDb) noexcept
{
  return dsp::noise_gate::TriggerParams(0.01, thresholdDb, 0.1, 0.005, 0.01, 0.05);
}

volum::MetronomeTimeSig MapTimeSig(int idx) noexcept
{
  switch (idx)
  {
    case 0: return volum::MetronomeTimeSig::Quarter_1_4;
    case 1: return volum::MetronomeTimeSig::Quarter_2_4;
    case 2: return volum::MetronomeTimeSig::Quarter_3_4;
    case 3: return volum::MetronomeTimeSig::Quarter_4_4;
    case 4: return volum::MetronomeTimeSig::Eighth_6_8;
    default: return volum::MetronomeTimeSig::Quarter_4_4;
  }
}
} // namespace

VoLumDspEngine::VoLumDspEngine(std::string rigsRoot)
: mRigsRoot(std::move(rigsRoot))
{
  mMainGateTrigger.AddListener(&mMainGateGain);
  mSupportGateTrigger.AddListener(&mSupportGateGain);
  Prepare(48000.0, 512);
}

VoLumDspEngine::~VoLumDspEngine() = default;

void VoLumDspEngine::Prepare(double sampleRate, int maxBlockSize)
{
  const double newRate = (sampleRate > 0.0) ? sampleRate : 48000.0;
  const int newBlock = std::clamp(maxBlockSize, 64, kMaxScratchFrames);
  const double prevRate = mSampleRate.load(std::memory_order_relaxed);
  const int prevBlock = mMaxBlockSize.load(std::memory_order_relaxed);
  const bool changed = (newRate != prevRate) || (newBlock != prevBlock);
  mSampleRate.store(newRate, std::memory_order_release);
  mMaxBlockSize.store(newBlock, std::memory_order_release);

  const size_t reserveFrames = static_cast<size_t>(kMaxScratchFrames);
  mInBuf.assign(reserveFrames, 0.0);
  mPreOutBuf.assign(reserveFrames, 0.0);
  mMainBuf.assign(reserveFrames, 0.0);
  mSupportInBuf.assign(reserveFrames, 0.0);
  mSupportOutBuf.assign(reserveFrames, 0.0);
  mDualMainAlignedBuf.assign(reserveFrames, 0.0);
  mDualSupportAlignedBuf.assign(reserveFrames, 0.0);
  mOutLeftBuf.assign(reserveFrames, 0.0);
  mOutRightBuf.assign(reserveFrames, 0.0);

  mDualMainDelayLine.Reserve(volum::DualAmpDelayLine<double>::kLatencyReserve);
  mDualMainDelayLine.Reset();
  mDualSupportDelayLine.Reserve(volum::DualAmpDelayLine<double>::kLatencyReserve);
  mDualSupportDelayLine.Reset();

  mPitch.Configure(newRate, newBlock);
  mPitch.Reset();
  mPreComp.Reset();
  for (int i = 0; i < 2; ++i)
  {
    mPreInGain[i].ReserveOutputs(1, reserveFrames);
    mPreEq[i].Reset(newRate, newBlock);
    mPreEq[i].Reserve(1, reserveFrames);
    mPreOutGain[i].ReserveOutputs(1, reserveFrames);
  }

  mMainGateTrigger.SetSampleRate(newRate);
  mMainGateGain.ReserveGainReduction(1, reserveFrames);
  mMainToneStack.Reset(newRate, newBlock);
  mMainToneStack.Reserve(1, kMaxScratchFrames);
  mMainIrShaping.Reserve(1, reserveFrames);
  mMainIrShaping.Reset();
  mMainDcBlocker.SetParams(recursive_linear_filter::HighPassParams(newRate, kDcBlockerHz));
  mMainDcBlocker.ReserveOutputs(1, reserveFrames);

  mSupportGateTrigger.SetSampleRate(newRate);
  mSupportGateGain.ReserveGainReduction(1, reserveFrames);
  mSupportToneStack.Reset(newRate, newBlock);
  mSupportToneStack.Reserve(1, kMaxScratchFrames);
  mSupportIrShaping.Reserve(1, reserveFrames);
  mSupportIrShaping.Reset();
  mSupportDcBlocker.SetParams(recursive_linear_filter::HighPassParams(newRate, kDcBlockerHz));
  mSupportDcBlocker.ReserveOutputs(1, reserveFrames);

  mChorus.Prepare(newRate, newBlock, 2);
  mDelay.Prepare(2, reserveFrames, newRate);
  mReverb.Prepare(2, reserveFrames, newRate);
  mTremolo.Prepare(newRate, newBlock, 2);
  mTuner.Reset(newRate);
  mMetronome.Reset(newRate);

  if (changed)
    mLoader.RequestReloadForFormat(newRate, newBlock);
}

void VoLumDspEngine::SyncParams(const EngineSnapshot& snap)
{
  // Writer-side mutex serializes concurrent UI/MIDI threads; RT audio thread remains wait-free.
  // Packing the dirty flag into `mReadySnap` ensures the RT reader can never revert to a stale snapshot.
  std::lock_guard<std::mutex> lock(mSyncMutex);
  mSnapshots[mWriteSnap] = snap;
  const int prev = mReadySnap.exchange(mWriteSnap | kReadyDirtyBit, std::memory_order_acq_rel);
  mWriteSnap = prev & kReadyIndexMask;

  mTuner.SetActive(snap.tunerOpen);
  mMetronome.SetActive(snap.metronomeOn);
  mMetronome.SetBPM(static_cast<float>(snap.metronomeBpm));
  mMetronome.SetVolume(static_cast<float>(snap.metronomeVolume));
  mMetronome.SetTimeSig(MapTimeSig(snap.metronomeTimeSig));
}

void VoLumDspEngine::RequestRigLoad(const RigLoadRequest& req)
{
  mLoader.RequestLoad(req);
}

void VoLumDspEngine::WaitForLoaderIdle()
{
  mLoader.WaitForIdle();
}

void VoLumDspEngine::LoadRigImmediate(const RigLoadRequest& req)
{
  auto swap = AsyncRigLoader::LoadImmediate(req);
  ApplySwapRT(swap.release());
}

void VoLumDspEngine::SetTestInputTone(double freqHz, double amplitude)
{
  mTestToneFreq.store(std::clamp(freqHz, 0.0, 20000.0), std::memory_order_relaxed);
  mTestToneAmp.store(std::clamp(amplitude, 0.0, 1.0), std::memory_order_relaxed);
}

void VoLumDspEngine::ApplySwapRT(StagedRigSwap* swap) noexcept
{
  if (!swap)
    return;
  if (swap->hasMainNam)
  {
    if (swap->mainNam.failed)
    {
      // Keep the previously loaded amp playing on load error (matches desktop contract).
      mMainLoadFailCount.fetch_add(1, std::memory_order_release);
      if (swap->mainNam.valid && swap->mainNam.model)
      {
        // Format-change fallback reload of the previously playing model.
        std::swap(mMainModel, swap->mainNam.model);
      }
    }
    else
    {
      std::swap(mMainModel, swap->mainNam.model);
      mMainModelLoaded.store(mMainModel != nullptr, std::memory_order_release);
      // Lock-free seqlock write of precomputed filename using atomic 64-bit words + explicit fences.
      const uint32_t seq = mLoadedNameSeq.load(std::memory_order_relaxed);
      mLoadedNameSeq.store(seq + 1u, std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_release);
      for (size_t w = 0; w < mLoadedMainNameWords.size(); ++w)
      {
        uint64_t word = 0;
        std::memcpy(&word, swap->mainNam.displayName + w * sizeof(uint64_t), sizeof(uint64_t));
        mLoadedMainNameWords[w].store(word, std::memory_order_relaxed);
      }
      mLoadedNameSeq.store(seq + 2u, std::memory_order_release);
    }
  }
  if (swap->hasMainIr)
    std::swap(mMainIr, swap->mainIr.ir);
  if (swap->hasSupportNam && !swap->supportNam.failed)
    std::swap(mSupportModel, swap->supportNam.model);
  if (swap->hasSupportIr)
    std::swap(mSupportIr, swap->supportIr.ir);
  if (swap->hasPreNam1 && !swap->preNam1.failed)
    std::swap(mPreModel[0], swap->preNam1.model);
  if (swap->hasPreNam2 && !swap->preNam2.failed)
    std::swap(mPreModel[1], swap->preNam2.model);

  mLoader.RetireRT(swap);
}

void VoLumDspEngine::ProcessPreChainRT(double**& monoPtrs, const EngineSnapshot& p, int nFrames, double sr) noexcept
{
  const bool runPitch = On(p, ParamIndex::PitchOn);
  const bool runComp = On(p, ParamIndex::CompOn);

  if (mPrePitchWasActive && !runPitch)
    mPitch.Reset();
  mPrePitchWasActive = runPitch;

  if (mPreCompWasActive && !runComp)
    mPreComp.Reset();
  mPreCompWasActive = runComp;

  if (runPitch && mPitch.Configured())
  {
    const int mode = std::clamp(static_cast<int>(std::lround(P(p, ParamIndex::PitchMode))), 0, 1);
    const int voicing = std::clamp(static_cast<int>(std::lround(P(p, ParamIndex::PitchVoicing))), 0, 1);
    const int transChar =
      volum::VoLumEffectiveTransChar(std::clamp(static_cast<int>(std::lround(P(p, ParamIndex::PitchChar))), 0, 2));
    mPitch.SetParams(static_cast<dsp::effect::VoLumPitch::Mode>(mode), P(p, ParamIndex::PitchSemi),
                     P(p, ParamIndex::PitchMix), P(p, ParamIndex::PitchOctDown), P(p, ParamIndex::PitchOctUp),
                     P(p, ParamIndex::PitchDry), static_cast<dsp::effect::VoLumPitch::Voicing>(voicing),
                     P(p, ParamIndex::PitchLevel), static_cast<dsp::effect::VoLumPitch::Character>(transChar));
    monoPtrs = mPitch.Process(monoPtrs, 1, static_cast<size_t>(nFrames));
  }

  if (runComp)
  {
    mPreComp.SetParams(P(p, ParamIndex::CompAmount), dsp::effect::VoLumCompressor::kFixedRatio,
                       P(p, ParamIndex::CompAttack), P(p, ParamIndex::CompRelease), 1.0, P(p, ParamIndex::CompLevel),
                       sr);
    monoPtrs = mPreComp.Process(monoPtrs, 1, static_cast<size_t>(nFrames));
  }

  auto runPreNam = [&](int slot, ParamIndex onIdx, ParamIndex gainIdx, ParamIndex bassIdx, ParamIndex midIdx,
                       ParamIndex midHzIdx, ParamIndex trebleIdx, ParamIndex levelIdx) {
    if (!On(p, onIdx) || !mPreModel[slot])
      return;
    mPreInGain[slot].SetParams(recursive_linear_filter::LevelParams(DbToLin(P(p, gainIdx))));
    monoPtrs = mPreInGain[slot].Process(monoPtrs, 1, static_cast<size_t>(nFrames));

    mPreModel[slot]->Process(monoPtrs[0], mPreOutBuf.data(), nFrames);
    volum::ScrubNonFiniteInPlace(mPreOutBuf.data(), static_cast<size_t>(nFrames));
    double* outPtr[1] = {mPreOutBuf.data()};
    monoPtrs = outPtr;

    mPreEq[slot].SetParams(P(p, bassIdx), P(p, midIdx), P(p, midHzIdx), P(p, trebleIdx));
    monoPtrs = mPreEq[slot].Process(monoPtrs, 1, static_cast<size_t>(nFrames));

    const double outLin = volum::DbToAmpWithMuteFloor(P(p, levelIdx), -20.0);
    mPreOutGain[slot].SetParams(recursive_linear_filter::LevelParams(outLin));
    monoPtrs = mPreOutGain[slot].Process(monoPtrs, 1, static_cast<size_t>(nFrames));
  };

  runPreNam(0, ParamIndex::Nam1On, ParamIndex::Nam1Gain, ParamIndex::Nam1Bass, ParamIndex::Nam1Mid,
            ParamIndex::Nam1MidHz, ParamIndex::Nam1Treble, ParamIndex::Nam1Level);
  runPreNam(1, ParamIndex::Nam2On, ParamIndex::Nam2Gain, ParamIndex::Nam2Bass, ParamIndex::Nam2Mid,
            ParamIndex::Nam2MidHz, ParamIndex::Nam2Treble, ParamIndex::Nam2Level);
}

void VoLumDspEngine::ProcessPostChainRT(double* outPtrs[2], const EngineSnapshot& p, int nFrames, bool runChorus,
                                        bool runDelay, bool runReverb, bool runTrem, double sr) noexcept
{
  if (mPostChorusWasActive && !runChorus)
    mChorus.Reset();
  if (mPostDelayWasActive && !runDelay)
    mDelay.Reset();
  if (mPostReverbWasActive && !runReverb)
    mReverb.Reset();
  if (mPostTremWasActive && !runTrem)
    mTremolo.Reset();
  mPostChorusWasActive = runChorus;
  mPostDelayWasActive = runDelay;
  mPostReverbWasActive = runReverb;
  mPostTremWasActive = runTrem;

  double bpm = p.metronomeBpm > 0.0 ? p.metronomeBpm : 120.0;
  double** postPtrs = outPtrs;

  if (runChorus)
  {
    mChorus.SetParams(P(p, ParamIndex::ChorusRate), P(p, ParamIndex::ChorusDepth), P(p, ParamIndex::ChorusTone),
                      P(p, ParamIndex::ChorusWidth), P(p, ParamIndex::ChorusMix),
                      static_cast<int>(std::lround(P(p, ParamIndex::ChorusMode))), sr);
    mChorus.Process(postPtrs, 2, nFrames);
  }

  if (runDelay)
  {
    const bool sync = On(p, ParamIndex::DelaySync);
    const int divIdx = static_cast<int>(std::lround(P(p, ParamIndex::DelayDivision)));
    const double timeMs =
      sync ? std::clamp(volum::VoLumTremoloSyncMs(bpm, divIdx), 10.0, 2000.0) : P(p, ParamIndex::DelayTime);
    mDelay.SetParams(timeMs, P(p, ParamIndex::DelayFeedback), P(p, ParamIndex::DelayMix),
                     static_cast<int>(std::lround(P(p, ParamIndex::DelayMode))), sr, P(p, ParamIndex::DelayTone),
                     P(p, ParamIndex::DelayAge), On(p, ParamIndex::DelayPingPong));
    postPtrs = mDelay.Process(postPtrs, 2, static_cast<size_t>(nFrames));
  }

  if (runReverb)
  {
    mReverb.SetParams(P(p, ParamIndex::ReverbMix), P(p, ParamIndex::ReverbDecay), P(p, ParamIndex::ReverbTone),
                      P(p, ParamIndex::ReverbPreDelay), P(p, ParamIndex::ReverbShimmer),
                      static_cast<int>(std::lround(P(p, ParamIndex::ReverbMode))), sr,
                      static_cast<int>(std::lround(P(p, ParamIndex::ReverbSub))));
    postPtrs = mReverb.Process(postPtrs, 2, static_cast<size_t>(nFrames));
  }

  if (runTrem)
  {
    const bool sync = On(p, ParamIndex::TremSync);
    const int divIdx = static_cast<int>(std::lround(P(p, ParamIndex::TremDivision)));
    const double rateHz = sync ? volum::VoLumTremoloSyncRateHz(bpm, divIdx) : P(p, ParamIndex::TremRate);
    mTremolo.SetParams(rateHz, volum::VoLumTremoloDepthKnobToInternal(P(p, ParamIndex::TremDepth)),
                       P(p, ParamIndex::TremShape), P(p, ParamIndex::TremMix), P(p, ParamIndex::TremXover),
                       static_cast<int>(std::lround(P(p, ParamIndex::TremMode))), sr);
    mTremolo.Process(postPtrs, 2, nFrames);
  }

  if (postPtrs != outPtrs)
  {
    std::memcpy(outPtrs[0], postPtrs[0], static_cast<size_t>(nFrames) * sizeof(double));
    std::memcpy(outPtrs[1], postPtrs[1], static_cast<size_t>(nFrames) * sizeof(double));
  }
}

void VoLumDspEngine::ProcessStereoBlock(const float* inMono, float* outLeft, float* outRight, int numFrames) noexcept
{
  if (numFrames <= 0 || !outLeft || !outRight)
    return;

  ScopedDisableDenormals denormalGuard;

  if (StagedRigSwap* swap = mLoader.TakePendingSwapRT())
    ApplySwapRT(swap);

  // Atomic dirty-bit triple-buffer read: swaps ONLY when writer set kReadyDirtyBit, never reverts.
  if (mReadySnap.load(std::memory_order_acquire) & kReadyDirtyBit)
  {
    const int prev = mReadySnap.exchange(mReadSnap, std::memory_order_acq_rel);
    mReadSnap = prev & kReadyIndexMask;
  }
  const EngineSnapshot& p = mSnapshots[mReadSnap];

  const int maxChunk = std::clamp(mMaxBlockSize.load(std::memory_order_relaxed), 64, kMaxScratchFrames);
  int offset = 0;
  while (offset < numFrames)
  {
    const int chunk = std::min(maxChunk, numFrames - offset);
    ProcessChunkRT(inMono ? (inMono + offset) : nullptr, outLeft + offset, outRight + offset, chunk, p);
    offset += chunk;
  }
}

void VoLumDspEngine::ProcessChunkRT(const float* inMono, float* outLeft, float* outRight, int nFrames,
                                    const EngineSnapshot& p) noexcept
{
  const double sr = mSampleRate.load(std::memory_order_relaxed);
  const double testFreq = mTestToneFreq.load(std::memory_order_relaxed);
  const double testAmp = mTestToneAmp.load(std::memory_order_relaxed);
  const double phaseInc = (testFreq > 0.0 && sr > 0.0) ? (kTwoPi * testFreq / sr) : 0.0;

  for (int i = 0; i < nFrames; ++i)
  {
    double sample = (inMono && !p.inputMuted) ? static_cast<double>(inMono[i]) : 0.0;
    if (testAmp > 0.0 && phaseInc > 0.0)
    {
      sample += testAmp * std::sin(mTestTonePhase);
      mTestTonePhase += phaseInc;
      if (mTestTonePhase >= kTwoPi)
        mTestTonePhase -= kTwoPi;
    }
    mInBuf[static_cast<size_t>(i)] = sample;
  }

  if (p.tunerOpen)
    mTuner.Process(mInBuf.data(), nFrames);

  const bool preNamActive[2] = {On(p, ParamIndex::Nam1On), On(p, ParamIndex::Nam2On)};
  const bool havePreNam[2] = {mPreModel[0] != nullptr, mPreModel[1] != nullptr};
  const auto plan = volum::MakeProcessingPlan(
    mMainModel != nullptr, On(p, ParamIndex::GateOn), On(p, ParamIndex::EqOn), p.mainIrEnabled, mMainIr != nullptr,
    On(p, ParamIndex::CompOn), preNamActive, havePreNam, On(p, ParamIndex::DelayOn), On(p, ParamIndex::ReverbOn),
    p.tunerOpen, On(p, ParamIndex::DualOn), mSupportModel != nullptr, On(p, ParamIndex::SupportEqOn),
    p.supportIrEnabled, mSupportIr != nullptr, On(p, ParamIndex::PitchOn), On(p, ParamIndex::TremOn),
    On(p, ParamIndex::ChorusOn));

  // Apply main INPUT gain + input calibration BEFORE PRE chain (matches desktop NeuralAmpModeler.cpp:2747).
  // While the tuner is open, feed silence into the amp/POST chain so existing Delay/Reverb tails
  // decay naturally instead of freezing, and tuning strings do not charge the delay lines.
  if (plan.silenceForTuner)
  {
    std::fill_n(mMainBuf.data(), nFrames, 0.0);
  }
  else
  {
    const double mainInGainDb =
      volum::ComputeInputGainDb(P(p, ParamIndex::Input), p.calibrateInput, mMainModel && mMainModel->HasInputLevel(),
                                mMainModel ? mMainModel->InputLevelDbu() : 0.0, p.calibrationDbu);
    const double mainInLin = DbToLin(mainInGainDb);
    for (int i = 0; i < nFrames; ++i)
      mMainBuf[static_cast<size_t>(i)] = mInBuf[static_cast<size_t>(i)] * mainInLin;
  }

  const double outKnobDb = P(p, ParamIndex::Output);
  const double mainOutEffectiveDb =
    mMainModel ? volum::ComputeOutputModeGainDb(outKnobDb, p.outputMode, mMainModel->OutputInfo(), p.calibrationDbu)
               : outKnobDb;
  const double outLin = (outKnobDb <= -40.0) ? 0.0 : DbToLin(mainOutEffectiveDb);
  const bool muted = plan.silenceForTuner || (outLin <= 0.0);

  double* preInPtr[1] = {mMainBuf.data()};
  double** prePtrs = preInPtr;
  ProcessPreChainRT(prePtrs, p, nFrames, sr);

  // Dual-amp support lane receives the post-INPUT, post-PRE signal (matches desktop).
  if (plan.runDualAmp)
    std::memcpy(mSupportInBuf.data(), prePtrs[0], static_cast<size_t>(nFrames) * sizeof(double));

  if (prePtrs[0] != mMainBuf.data())
    std::memcpy(mMainBuf.data(), prePtrs[0], static_cast<size_t>(nFrames) * sizeof(double));

  double* mainPtrArr[1] = {mMainBuf.data()};
  double** mainTrigger = mainPtrArr;
  if (plan.runNoiseGate)
  {
    mMainGateTrigger.SetParams(MakeGateParams(P(p, ParamIndex::Gate)));
    mMainGateTrigger.SetSampleRate(sr);
    mainTrigger = mMainGateTrigger.Process(mainPtrArr, 1, static_cast<size_t>(nFrames));
  }

  if (plan.runMainModel)
  {
    mMainModel->Process(mainTrigger[0], mMainBuf.data(), nFrames);
    if (volum::ScrubNonFiniteInPlace(mMainBuf.data(), static_cast<size_t>(nFrames)))
    {
      mChorus.Reset();
      mDelay.Reset();
      mReverb.Reset();
      mTremolo.Reset();
    }
    double* modelPtrArr[1] = {mMainBuf.data()};
    double** lanePtrs =
      plan.runNoiseGate ? mMainGateGain.Process(modelPtrArr, 1, static_cast<size_t>(nFrames)) : modelPtrArr;

    if (plan.runToneStack)
    {
      mMainToneStack.SetParam("bass", P(p, ParamIndex::Bass));
      mMainToneStack.SetParam("middle", P(p, ParamIndex::Mid));
      mMainToneStack.SetParam("treble", P(p, ParamIndex::Treble));
      lanePtrs = mMainToneStack.Process(lanePtrs, 1, nFrames);
    }

    if (plan.runIR)
    {
      lanePtrs = mMainIr->Process(lanePtrs, 1, static_cast<size_t>(nFrames));
      lanePtrs = mMainIrShaping.Process(
        lanePtrs, 1, nFrames, sr, DbToLin(p.mainIrLevelDb), p.mainIrLowCutHz, p.mainIrHighCutHz, mMainIr.get());
    }
    else
    {
      mMainIrShaping.Reset();
    }

    lanePtrs = mMainDcBlocker.Process(lanePtrs, 1, static_cast<size_t>(nFrames));
    if (lanePtrs[0] != mMainBuf.data())
      std::memcpy(mMainBuf.data(), lanePtrs[0], static_cast<size_t>(nFrames) * sizeof(double));
  }
  else
  {
    std::fill_n(mMainBuf.data(), nFrames, 0.0);
  }

  double* stereoOut[2] = {mOutLeftBuf.data(), mOutRightBuf.data()};
  if (plan.runDualAmp)
  {
    const double supInGainDb = volum::ComputeInputGainDb(
      P(p, ParamIndex::SupportInput), p.calibrateInput, mSupportModel && mSupportModel->HasInputLevel(),
      mSupportModel ? mSupportModel->InputLevelDbu() : 0.0, p.calibrationDbu);
    const double supInLin = DbToLin(supInGainDb);
    for (int i = 0; i < nFrames; ++i)
      mSupportInBuf[static_cast<size_t>(i)] *= supInLin;

    double* supInArr[1] = {mSupportInBuf.data()};
    double** supTrig = supInArr;
    const bool supGate = On(p, ParamIndex::SupportGateOn);
    if (supGate)
    {
      mSupportGateTrigger.SetParams(MakeGateParams(P(p, ParamIndex::SupportGate)));
      mSupportGateTrigger.SetSampleRate(sr);
      supTrig = mSupportGateTrigger.Process(supInArr, 1, static_cast<size_t>(nFrames));
    }

    mSupportModel->Process(supTrig[0], mSupportOutBuf.data(), nFrames);
    volum::ScrubNonFiniteInPlace(mSupportOutBuf.data(), static_cast<size_t>(nFrames));

    double* supPtrArr[1] = {mSupportOutBuf.data()};
    double** supPtrs = supGate ? mSupportGateGain.Process(supPtrArr, 1, static_cast<size_t>(nFrames)) : supPtrArr;
    if (plan.runSupportToneStack)
    {
      mSupportToneStack.SetParam("bass", P(p, ParamIndex::SupportBass));
      mSupportToneStack.SetParam("middle", P(p, ParamIndex::SupportMid));
      mSupportToneStack.SetParam("treble", P(p, ParamIndex::SupportTreble));
      supPtrs = mSupportToneStack.Process(supPtrs, 1, nFrames);
    }
    if (plan.runSupportIR)
    {
      supPtrs = mSupportIr->Process(supPtrs, 1, static_cast<size_t>(nFrames));
      supPtrs = mSupportIrShaping.Process(supPtrs, 1, nFrames, sr, DbToLin(p.supportIrLevelDb), p.supportIrLowCutHz,
                                          p.supportIrHighCutHz, mSupportIr.get());
    }
    else
    {
      mSupportIrShaping.Reset();
    }
    supPtrs = mSupportDcBlocker.Process(supPtrs, 1, static_cast<size_t>(nFrames));

    // Sample-align main and support lanes when resampling latencies differ (matches desktop).
    const int mainLat = mMainModel ? mMainModel->GetLatency() : 0;
    const int supLat = mSupportModel ? mSupportModel->GetLatency() : 0;
    const auto latComp = volum::MakeDualAmpLatencyCompensation(mainLat, supLat);
    const double* mainAligned = mDualMainDelayLine.Process(
      mMainBuf.data(), mDualMainAlignedBuf.data(), static_cast<size_t>(nFrames), latComp.mainDelaySamples);
    const double* supAligned = mDualSupportDelayLine.Process(
      supPtrs[0], mDualSupportAlignedBuf.data(), static_cast<size_t>(nFrames), latComp.supportDelaySamples);

    // Support polarity param means "invert" (desktop NeuralAmpModeler.cpp:757 negates when true).
    const double polarity = On(p, ParamIndex::SupportPolarity) ? -1.0 : 1.0;
    const double supOutKnobDb = P(p, ParamIndex::SupportOutput);
    const double supOutEffectiveDb =
      volum::ComputeOutputModeGainDb(supOutKnobDb, p.outputMode, mSupportModel->OutputInfo(), p.calibrationDbu);
    const double supOutLin = ((supOutKnobDb <= -40.0) ? 0.0 : DbToLin(supOutEffectiveDb)) * polarity;
    const auto panGains =
      volum::MakeDualAmpPanGains(volum::DualAmpRoute::Custom, P(p, ParamIndex::MainPan), P(p, ParamIndex::SupportPan));
    volum::MergeDualAmpToStereo(
      mainAligned, supAligned, stereoOut, static_cast<size_t>(nFrames), 2, outLin, supOutLin, panGains, true);
  }
  else
  {
    mDualMainDelayLine.Reset();
    mDualSupportDelayLine.Reset();
    for (int i = 0; i < nFrames; ++i)
    {
      const double y = mMainBuf[static_cast<size_t>(i)] * outLin;
      mOutLeftBuf[static_cast<size_t>(i)] = y;
      mOutRightBuf[static_cast<size_t>(i)] = y;
    }
  }

  ProcessPostChainRT(stereoOut, p, nFrames, plan.runChorus, plan.runDelay, plan.runReverb, plan.runTremolo, sr);

  // Tuner mutes the guitar output after POST processing so tails decay cleanly (desktop NeuralAmpModeler.cpp:772).
  if (plan.silenceForTuner)
  {
    std::fill_n(mOutLeftBuf.data(), nFrames, 0.0);
    std::fill_n(mOutRightBuf.data(), nFrames, 0.0);
  }

  double* finalStereo[2] = {mOutLeftBuf.data(), mOutRightBuf.data()};
  if (p.metronomeOn)
    mMetronome.Process(finalStereo, nFrames, 2);

  for (int i = 0; i < nFrames; ++i)
  {
    const double l = volum::SoftSafetyClip(mOutLeftBuf[static_cast<size_t>(i)]);
    const double r = volum::SoftSafetyClip(mOutRightBuf[static_cast<size_t>(i)]);
    mOutLeftBuf[static_cast<size_t>(i)] = l;
    mOutRightBuf[static_cast<size_t>(i)] = r;
    outLeft[i] = static_cast<float>(l);
    outRight[i] = static_cast<float>(r);
  }

  UpdateTelemetryRT(mInBuf.data(), mOutLeftBuf.data(), mOutRightBuf.data(), nFrames, muted, p, sr);
}

void VoLumDspEngine::UpdateTelemetryRT(const double* inMono, const double* outL, const double* outR, int nFrames,
                                       bool muted, const EngineSnapshot& p, double sr) noexcept
{
  double inPeak = 0.0, inSq = 0.0, outLPeak = 0.0, outRPeak = 0.0;
  for (int i = 0; i < nFrames; ++i)
  {
    const double a = std::fabs(inMono[i]);
    inPeak = std::max(inPeak, a);
    inSq += a * a;
    outLPeak = std::max(outLPeak, std::fabs(outL[i]));
    outRPeak = std::max(outRPeak, std::fabs(outR[i]));
  }
  const double rms = std::sqrt(inSq / static_cast<double>(std::max(1, nFrames)));
  const double targetEnergy = std::clamp((PeakToDb(rms) + 54.0) / 48.0, 0.0, 1.0);
  const double alpha = (targetEnergy > mEnergyEnv) ? 0.35 : 0.08;
  mEnergyEnv += alpha * (targetEnergy - mEnergyEnv);

  if (rms > 0.02 && rms > mPrevRms * 1.8)
    mSamplesSincePick = 0;
  else if (mSamplesSincePick >= 0)
    mSamplesSincePick += nFrames;
  mPrevRms = rms;

  mTelInDb.store(PeakToDb(inPeak), std::memory_order_relaxed);
  mTelOutLeftDb.store(PeakToDb(outLPeak), std::memory_order_relaxed);
  mTelOutRightDb.store(PeakToDb(outRPeak), std::memory_order_relaxed);
  mTelEnergy.store(mEnergyEnv, std::memory_order_relaxed);
  const int64_t pickMs =
    (mSamplesSincePick >= 0 && sr > 0.0) ? static_cast<int64_t>((mSamplesSincePick * 1000.0) / sr) : -1;
  mTelPickAgeMs.store(pickMs, std::memory_order_relaxed);

  if (p.metronomeOn)
  {
    mTelBeatPhase.store(static_cast<double>(mMetronome.GetBeatPhase()), std::memory_order_relaxed);
    mTelBeat.store(mMetronome.GetCurrentBeat(), std::memory_order_relaxed);
  }
  else
  {
    mTelBeat.store(-1, std::memory_order_relaxed);
    mTelBeatPhase.store(0.0, std::memory_order_relaxed);
  }

  mTelMuted.store(muted, std::memory_order_relaxed);
  mTelFramesProcessed.fetch_add(nFrames, std::memory_order_relaxed);
}

TelemetrySnapshot VoLumDspEngine::ReadTelemetry() const
{
  TelemetrySnapshot t;
  t.inDb = mTelInDb.load(std::memory_order_relaxed);
  t.outLeftDb = mTelOutLeftDb.load(std::memory_order_relaxed);
  t.outRightDb = mTelOutRightDb.load(std::memory_order_relaxed);
  t.energy = mTelEnergy.load(std::memory_order_relaxed);
  t.pickAgeMs = mTelPickAgeMs.load(std::memory_order_relaxed);
  t.beat = mTelBeat.load(std::memory_order_relaxed);
  t.beatPhase = mTelBeatPhase.load(std::memory_order_relaxed);
  t.muted = mTelMuted.load(std::memory_order_relaxed);
  t.framesProcessed = mTelFramesProcessed.load(std::memory_order_relaxed);
  t.mainModelLoaded = mMainModelLoaded.load(std::memory_order_acquire);
  t.mainLoadFailCount = mMainLoadFailCount.load(std::memory_order_acquire);

  const auto tr = mTuner.GetResult();
  t.tunerValid = tr.valid;
  if (tr.valid)
  {
    t.tunerNote = volum::TunerDSP::NoteName(tr.noteIndex);
    t.tunerOctave = tr.octave;
    t.tunerHz = static_cast<double>(tr.frequency);
    t.tunerCents = static_cast<double>(tr.cents);
  }

  // Seqlock read of the fixed-size main model filename using atomic words + acquire fence.
  char copyBuf[128] = {};
  for (int attempt = 0; attempt < 8; ++attempt)
  {
    const uint32_t s1 = mLoadedNameSeq.load(std::memory_order_acquire);
    if (s1 & 1u)
      continue;
    for (size_t w = 0; w < mLoadedMainNameWords.size(); ++w)
    {
      const uint64_t word = mLoadedMainNameWords[w].load(std::memory_order_relaxed);
      std::memcpy(copyBuf + w * sizeof(uint64_t), &word, sizeof(uint64_t));
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint32_t s2 = mLoadedNameSeq.load(std::memory_order_relaxed);
    if (s1 == s2)
    {
      copyBuf[sizeof(copyBuf) - 1] = '\0';
      t.loadedMainModel = copyBuf;
      break;
    }
  }
  return t;
}

} // namespace volum::android::engine
