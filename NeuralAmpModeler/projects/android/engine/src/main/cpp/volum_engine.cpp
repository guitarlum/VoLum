#include "volum_engine.h"

#include "VoLumAmpeteCatalog.h"
#include "VoLumDspStaging.h"
#include "VoLumLevelMute.h"
#include "VoLumMasterSafety.h"
#include "VoLumNanGuard.h"
#include "VoLumProcessingPlan.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace volum::android::engine
{
namespace
{
constexpr double kDcBlockerHz = 5.0;
constexpr double kTwoPi = 6.28318530717958647692;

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
  mSampleRate = (sampleRate > 0.0) ? sampleRate : 48000.0;
  mMaxBlockSize = std::clamp(maxBlockSize, 32, kMaxScratchFrames);

  const size_t reserveFrames = static_cast<size_t>(kMaxScratchFrames);
  mInBuf.assign(reserveFrames, 0.0);
  mPreOutBuf.assign(reserveFrames, 0.0);
  mMainBuf.assign(reserveFrames, 0.0);
  mSupportInBuf.assign(reserveFrames, 0.0);
  mSupportOutBuf.assign(reserveFrames, 0.0);
  mOutLeftBuf.assign(reserveFrames, 0.0);
  mOutRightBuf.assign(reserveFrames, 0.0);

  mPitch.Configure(mSampleRate, mMaxBlockSize);
  mPitch.Reset();
  mPreComp.Reset();
  for (int i = 0; i < 2; ++i)
  {
    mPreInGain[i].ReserveOutputs(1, reserveFrames);
    mPreEq[i].Reset(mSampleRate, mMaxBlockSize);
    mPreEq[i].Reserve(1, reserveFrames);
    mPreOutGain[i].ReserveOutputs(1, reserveFrames);
  }

  mMainGateTrigger.SetSampleRate(mSampleRate);
  mMainGateGain.ReserveGainReduction(1, reserveFrames);
  mMainToneStack.Reset(mSampleRate, mMaxBlockSize);
  mMainToneStack.Reserve(1, kMaxScratchFrames);
  mMainIrShaping.Reserve(1, reserveFrames);
  mMainIrShaping.Reset();
  mMainDcBlocker.SetParams(recursive_linear_filter::HighPassParams(mSampleRate, kDcBlockerHz));
  mMainDcBlocker.ReserveOutputs(1, reserveFrames);

  mSupportGateTrigger.SetSampleRate(mSampleRate);
  mSupportGateGain.ReserveGainReduction(1, reserveFrames);
  mSupportToneStack.Reset(mSampleRate, mMaxBlockSize);
  mSupportToneStack.Reserve(1, kMaxScratchFrames);
  mSupportIrShaping.Reserve(1, reserveFrames);
  mSupportIrShaping.Reset();
  mSupportDcBlocker.SetParams(recursive_linear_filter::HighPassParams(mSampleRate, kDcBlockerHz));
  mSupportDcBlocker.ReserveOutputs(1, reserveFrames);

  mChorus.Prepare(mSampleRate, mMaxBlockSize, 2);
  mDelay.Prepare(2, reserveFrames, mSampleRate);
  mReverb.Prepare(2, reserveFrames, mSampleRate);
  mTremolo.Prepare(mSampleRate, mMaxBlockSize, 2);
  mTuner.Reset(mSampleRate);
  mMetronome.Reset(mSampleRate);
}

void VoLumDspEngine::SyncParams(const EngineSnapshot& snap)
{
  const int nextIdx = 1 - mActiveSnap.load(std::memory_order_acquire);
  mSnapshots[nextIdx] = snap;
  mActiveSnap.store(nextIdx, std::memory_order_release);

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

void VoLumDspEngine::LoadRigImmediate(const RigLoadRequest& req)
{
  auto swap = AsyncRigLoader::LoadImmediate(req);
  if (swap->hasMainNam)
  {
    std::lock_guard<std::mutex> lock(mInfoMutex);
    mLoadedMainPath = swap->mainNam.valid ? std::filesystem::path(swap->mainNam.path).filename().string() : "";
  }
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
    std::swap(mMainModel, swap->mainNam.model);
    mMainModelLoaded.store(mMainModel != nullptr, std::memory_order_release);
    if (swap->mainNam.valid && mInfoMutex.try_lock())
    {
      mLoadedMainPath = std::filesystem::path(swap->mainNam.path).filename().string();
      mInfoMutex.unlock();
    }
  }
  if (swap->hasMainIr)
    std::swap(mMainIr, swap->mainIr.ir);
  if (swap->hasSupportNam)
    std::swap(mSupportModel, swap->supportNam.model);
  if (swap->hasSupportIr)
    std::swap(mSupportIr, swap->supportIr.ir);
  if (swap->hasPreNam1)
    std::swap(mPreModel[0], swap->preNam1.model);
  if (swap->hasPreNam2)
    std::swap(mPreModel[1], swap->preNam2.model);

  mLoader.RetireRT(swap);
}

void VoLumDspEngine::ProcessPreChainRT(double**& monoPtrs, const EngineSnapshot& p, int nFrames) noexcept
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
                       mSampleRate);
    monoPtrs = mPreComp.Process(monoPtrs, 1, static_cast<size_t>(nFrames));
  }

  auto runPreNam = [&](int slot, ParamIndex onIdx, ParamIndex gainIdx, ParamIndex bassIdx, ParamIndex midIdx,
                       ParamIndex midHzIdx, ParamIndex trebleIdx, ParamIndex levelIdx) {
    if (!On(p, onIdx) || !mPreModel[slot])
      return;
    mPreInGain[slot].SetParams(recursive_linear_filter::LevelParams(DbToLin(P(p, gainIdx))));
    monoPtrs = mPreInGain[slot].Process(monoPtrs, 1, static_cast<size_t>(nFrames));

    ProcessNamInChunks(nFrames, NamResetBlockSize(mMaxBlockSize), monoPtrs[0], mPreOutBuf.data(),
                       [&](double** ip, double** op, int chunk) { mPreModel[slot]->process(ip, op, chunk); });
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
                                        bool runDelay, bool runReverb, bool runTrem) noexcept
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
                      static_cast<int>(std::lround(P(p, ParamIndex::ChorusMode))), mSampleRate);
    mChorus.Process(postPtrs, 2, nFrames);
  }

  if (runDelay)
  {
    const bool sync = On(p, ParamIndex::DelaySync);
    const int divIdx = static_cast<int>(std::lround(P(p, ParamIndex::DelayDivision)));
    const double timeMs =
      sync ? std::clamp(volum::VoLumTremoloSyncMs(bpm, divIdx), 10.0, 2000.0) : P(p, ParamIndex::DelayTime);
    mDelay.SetParams(timeMs, P(p, ParamIndex::DelayFeedback), P(p, ParamIndex::DelayMix),
                     static_cast<int>(std::lround(P(p, ParamIndex::DelayMode))), mSampleRate,
                     P(p, ParamIndex::DelayTone), P(p, ParamIndex::DelayAge), On(p, ParamIndex::DelayPingPong));
    postPtrs = mDelay.Process(postPtrs, 2, static_cast<size_t>(nFrames));
  }

  if (runReverb)
  {
    mReverb.SetParams(P(p, ParamIndex::ReverbMix), P(p, ParamIndex::ReverbDecay), P(p, ParamIndex::ReverbTone),
                      P(p, ParamIndex::ReverbPreDelay), P(p, ParamIndex::ReverbShimmer),
                      static_cast<int>(std::lround(P(p, ParamIndex::ReverbMode))), mSampleRate,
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
                       static_cast<int>(std::lround(P(p, ParamIndex::TremMode))), mSampleRate);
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

  if (StagedRigSwap* swap = mLoader.TakePendingSwapRT())
    ApplySwapRT(swap);

  const EngineSnapshot& p = mSnapshots[mActiveSnap.load(std::memory_order_acquire)];
  const int nFrames = std::min(numFrames, kMaxScratchFrames);

  const double testFreq = mTestToneFreq.load(std::memory_order_relaxed);
  const double testAmp = mTestToneAmp.load(std::memory_order_relaxed);
  const double phaseInc = (testFreq > 0.0 && mSampleRate > 0.0) ? (kTwoPi * testFreq / mSampleRate) : 0.0;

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

  const double outLin = volum::DbToAmpWithMuteFloor(P(p, ParamIndex::Output), -40.0);
  const bool muted = plan.silenceForTuner || (outLin <= 0.0);

  if (plan.silenceForTuner)
  {
    std::fill_n(mOutLeftBuf.data(), nFrames, 0.0);
    std::fill_n(mOutRightBuf.data(), nFrames, 0.0);
  }
  else
  {
    double* preInPtr[1] = {mInBuf.data()};
    double** prePtrs = preInPtr;
    ProcessPreChainRT(prePtrs, p, nFrames);

    // Save pre-amp signal for dual-amp support lane before main input gain.
    if (plan.runDualAmp)
      std::memcpy(mSupportInBuf.data(), prePtrs[0], static_cast<size_t>(nFrames) * sizeof(double));

    // Main lane input gain
    const double mainInLin = DbToLin(P(p, ParamIndex::Input));
    for (int i = 0; i < nFrames; ++i)
      mMainBuf[static_cast<size_t>(i)] = prePtrs[0][i] * mainInLin;

    double* mainPtrArr[1] = {mMainBuf.data()};
    double** mainTrigger = mainPtrArr;
    if (plan.runNoiseGate)
    {
      mMainGateTrigger.SetParams(MakeGateParams(P(p, ParamIndex::Gate)));
      mMainGateTrigger.SetSampleRate(mSampleRate);
      mainTrigger = mMainGateTrigger.Process(mainPtrArr, 1, static_cast<size_t>(nFrames));
    }

    if (plan.runMainModel)
    {
      ProcessNamInChunks(nFrames, NamResetBlockSize(mMaxBlockSize), mainTrigger[0], mMainBuf.data(),
                         [&](double** ip, double** op, int chunk) { mMainModel->process(ip, op, chunk); });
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
        lanePtrs = mMainIrShaping.Process(lanePtrs, 1, nFrames, mSampleRate, DbToLin(p.mainIrLevelDb), p.mainIrLowCutHz,
                                          p.mainIrHighCutHz, mMainIr.get());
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
      const double supInLin = DbToLin(P(p, ParamIndex::SupportInput));
      for (int i = 0; i < nFrames; ++i)
        mSupportInBuf[static_cast<size_t>(i)] *= supInLin;

      double* supInArr[1] = {mSupportInBuf.data()};
      double** supTrig = supInArr;
      const bool supGate = On(p, ParamIndex::SupportGateOn);
      if (supGate)
      {
        mSupportGateTrigger.SetParams(MakeGateParams(P(p, ParamIndex::SupportGate)));
        mSupportGateTrigger.SetSampleRate(mSampleRate);
        supTrig = mSupportGateTrigger.Process(supInArr, 1, static_cast<size_t>(nFrames));
      }

      ProcessNamInChunks(nFrames, NamResetBlockSize(mMaxBlockSize), supTrig[0], mSupportOutBuf.data(),
                         [&](double** ip, double** op, int chunk) { mSupportModel->process(ip, op, chunk); });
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
        supPtrs = mSupportIrShaping.Process(supPtrs, 1, nFrames, mSampleRate, DbToLin(p.supportIrLevelDb),
                                            p.supportIrLowCutHz, p.supportIrHighCutHz, mSupportIr.get());
      }
      else
      {
        mSupportIrShaping.Reset();
      }
      supPtrs = mSupportDcBlocker.Process(supPtrs, 1, static_cast<size_t>(nFrames));

      const double polarity = On(p, ParamIndex::SupportPolarity) ? 1.0 : -1.0;
      const double supOutLin = volum::DbToAmpWithMuteFloor(P(p, ParamIndex::SupportOutput), -40.0) * polarity;
      const auto panGains = volum::MakeDualAmpPanGains(
        volum::DualAmpRoute::Custom, P(p, ParamIndex::MainPan), P(p, ParamIndex::SupportPan));
      volum::MergeDualAmpToStereo(
        mMainBuf.data(), supPtrs[0], stereoOut, static_cast<size_t>(nFrames), 2, outLin, supOutLin, panGains, true);
    }
    else
    {
      for (int i = 0; i < nFrames; ++i)
      {
        const double y = mMainBuf[static_cast<size_t>(i)] * outLin;
        mOutLeftBuf[static_cast<size_t>(i)] = y;
        mOutRightBuf[static_cast<size_t>(i)] = y;
      }
    }

    ProcessPostChainRT(stereoOut, p, nFrames, plan.runChorus, plan.runDelay, plan.runReverb, plan.runTremolo);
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

  UpdateTelemetryRT(mInBuf.data(), mOutLeftBuf.data(), mOutRightBuf.data(), nFrames, muted, p);
}

void VoLumDspEngine::UpdateTelemetryRT(const double* inMono, const double* outL, const double* outR, int nFrames,
                                       bool muted, const EngineSnapshot& p) noexcept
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
  const int64_t pickMs = (mSamplesSincePick >= 0 && mSampleRate > 0.0)
                           ? static_cast<int64_t>((mSamplesSincePick * 1000.0) / mSampleRate)
                           : -1;
  mTelPickAgeMs.store(pickMs, std::memory_order_relaxed);

  if (p.metronomeOn)
  {
    const double phase = static_cast<double>(mMetronome.GetBeatPhase());
    const int beats = volum::MetronomeBeatsPerMeasure(MapTimeSig(p.metronomeTimeSig));
    mTelBeatPhase.store(phase, std::memory_order_relaxed);
    // Approximate beat index from processed frames + BPM for UI LED indicator.
    const double secPerBeat = 60.0 / std::max(30.0, p.metronomeBpm);
    const double elapsedSec = static_cast<double>(mTelFramesProcessed.load(std::memory_order_relaxed)) / mSampleRate;
    const int beatIdx = static_cast<int>(std::floor(elapsedSec / secPerBeat)) % std::max(1, beats);
    mTelBeat.store(beatIdx, std::memory_order_relaxed);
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

  const auto tr = mTuner.GetResult();
  t.tunerValid = tr.valid;
  if (tr.valid)
  {
    t.tunerNote = volum::TunerDSP::NoteName(tr.noteIndex);
    t.tunerOctave = tr.octave;
    t.tunerHz = static_cast<double>(tr.frequency);
    t.tunerCents = static_cast<double>(tr.cents);
  }

  std::lock_guard<std::mutex> lock(mInfoMutex);
  t.loadedMainModel = mLoadedMainPath;
  return t;
}

} // namespace volum::android::engine
