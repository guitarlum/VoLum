#pragma once

// The resampling wrapper every loaded NAM runs inside (main, support, PRE slots).
// Keep it free of the plugin class: test_volum_golden_render.cpp renders through it.

// ResamplingContainer uses iplug::PI and an unqualified DEFAULT_BLOCK_SIZE
// without including either; a conforming (two-phase) compile needs both first.
// In the plugin DEFAULT_BLOCK_SIZE is already IPlugMidi.h's macro.
#include "../iPlug2/IPlug/IPlugConstants.h"
#ifndef DEFAULT_BLOCK_SIZE
namespace dsp
{
using iplug::DEFAULT_BLOCK_SIZE;
}
#endif
#include "../AudioDSPTools/dsp/ResamplingContainer/ResamplingContainer.h"
#include "../NeuralAmpModelerCore/NAM/dsp.h"
#include "../NeuralAmpModelerCore/NAM/slimmable.h"

#include "VoLumDspStagingWdl.h"
#include "VoLumNamDspData.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <vector>

// Get the sample rate of a NAM model.
// Sometimes, the model doesn't know its own sample rate; this wrapper guesses 48k based on the way that most
// people have used NAM in the past.
inline double GetNAMSampleRate(const std::unique_ptr<nam::DSP>& model)
{
  // Some models are from when we didn't have sample rate in the model.
  // For those, this wraps with the assumption that they're 48k models, which is probably true.
  const double assumedSampleRate = 48000.0;
  const double reportedEncapsulatedSampleRate = model->GetExpectedSampleRate();
  const double encapsulatedSampleRate =
    reportedEncapsulatedSampleRate <= 0.0 ? assumedSampleRate : reportedEncapsulatedSampleRate;
  return encapsulatedSampleRate;
};

class ResamplingNAM : public nam::DSP
{
public:
  // Resampling wrapper around the NAM models.
  // Pass singlePrewarm=true when the encapsulated model is known to be
  // feed-forward (zero-initialized delay lines flushed by a single Reset()
  // prewarm); recurrent/unknown models keep ResetAndPrewarm().
  ResamplingNAM(std::unique_ptr<nam::DSP> encapsulated, const double expected_sample_rate,
                const bool singlePrewarm = false, volum::nam_cache::LegacyLstmPrewarmPlan legacyLstmPlan = {})
  : nam::DSP(1, 1, expected_sample_rate)
  , mEncapsulated(std::move(encapsulated))
  , mSinglePrewarm(singlePrewarm)
  , mLegacyLstmPlan(std::move(legacyLstmPlan))
  {
    // Assign the encapsulated object's processing function to this object's member so that the resampler can use it:
    auto ProcessBlockFunc = [&](NAM_SAMPLE** input, NAM_SAMPLE** output, int numFrames) {
      ProcessEncapsulated(input, output, numFrames);
    };
    mBlockProcessFunc = ProcessBlockFunc;

    // Get the other information from the encapsulated NAM so that we can tell the outside world about what we're
    // holding.
    if (mEncapsulated->HasLoudness())
    {
      SetLoudness(mEncapsulated->GetLoudness());
    }
    if (mEncapsulated->HasInputLevel())
    {
      SetInputLevel(mEncapsulated->GetInputLevel());
    }
    if (mEncapsulated->HasOutputLevel())
    {
      SetOutputLevel(mEncapsulated->GetOutputLevel());
    }

    // NOTE: prewarm samples doesn't mean anything--we can prewarm the encapsulated model as it likes and be good to
    // go.
    // _prewarm_samples = 0;

    // VoLum: no Reset here. Every caller selects the A2 slice with
    // SetSlimmableSize and then Resets at the host block; a Reset here prewarmed
    // the Full slice of a Lite load for nothing. Until Reset, process() copies dry.
  };

  ResamplingNAM(std::unique_ptr<nam::DSP> encapsulated, const double expected_sample_rate,
                volum::nam_cache::LegacyLstmPrewarmPlan legacyLstmPlan)
  : ResamplingNAM(std::move(encapsulated), expected_sample_rate, false, std::move(legacyLstmPlan))
  {
  }

  ~ResamplingNAM() = default;

  void prewarm() override
  {
    mEncapsulated->prewarm();
    ResetConstantRun();
  };

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames) override
  {
    // Hosts grow the callback without OnReset. Throw would unwind ProcessBlock
    // (and leak the host FP env); allocate is also forbidden here. The model
    // stays Reset at the host block (see NamResetBlockSize), so a bigger block
    // is split rather than growing the model's buffers.
    volum::dsp_staging::ProcessNamInChunks(
      num_frames, mMaxExternalBlockSize, input[0], output[0], [this](NAM_SAMPLE** in, NAM_SAMPLE** out, int n) {
        if (!NeedToResample())
          ProcessEncapsulated(in, out, n);
        else
          mResampler->ProcessBlock(in, out, n, mBlockProcessFunc);
      });
  };

  void process(NAM_SAMPLE* input, NAM_SAMPLE* output, const int num_frames)
  {
    NAM_SAMPLE* inputPtrs[1] = {input};
    NAM_SAMPLE* outputPtrs[1] = {output};
    process(inputPtrs, outputPtrs, num_frames);
  };

  int GetLatency() const { return NeedToResample() && mResampler ? mResampler->GetLatency() : 0; };

  void Reset(const double sampleRate, const int maxBlockSize) override
  {
    const double previousRate = mExpectedSampleRate;
    const int previousBlock = mMaxExternalBlockSize;
    mExpectedSampleRate = sampleRate;
    mMaxExternalBlockSize = maxBlockSize;
    // VoLum: the Lanczos pair (2 MiB each with double samples) exists only
    // while the host rate differs from the model's. It is dropped at the
    // model's rate so that coming back rebuilds it, as the container Reset on
    // every rate did; a kept one would take its same-args ClearBuffers path
    // and keep its old phase.
    if (NeedToResample())
    {
      if (!mResampler)
      {
        // A failed allocation must not leave a resampling rate with no resampler to process through.
        try
        {
          mResampler.emplace(GetEncapsulatedSampleRate());
        }
        catch (...)
        {
          mExpectedSampleRate = previousRate;
          mMaxExternalBlockSize = previousBlock;
          throw;
        }
      }
      mResampler->Reset(sampleRate, maxBlockSize);
    }
    else
      mResampler.reset();

    // Allocations in the encapsulated model (HACK)
    // Stolen some code from the resampler; it'd be nice to have these exposed as methods? :)
    const double mUpRatio = sampleRate / GetEncapsulatedSampleRate();
    const int rawEncapsulatedBlockSize = static_cast<int>(std::ceil(static_cast<double>(maxBlockSize) / mUpRatio));
    const int maxEncapsulatedBlockSize =
      (mLegacyLstmPlan.maxEncapsulatedBlockSizeCap > 0)
        ? std::min(rawEncapsulatedBlockSize, mLegacyLstmPlan.maxEncapsulatedBlockSizeCap)
        : rawEncapsulatedBlockSize;
    mLegacyLstmPlan.BeforeReset(*mEncapsulated);
    // VoLum: feed-forward models (explicitly flagged by BuildDspFromData or
    // reporting a finite FeedForwardReceptiveField) are completely flushed by
    // DSP::Reset()'s single prewarm. Recurrent/unknown models (such as LSTM)
    // retain ResetAndPrewarm() so their hidden/cell warmup state is bit-exact.
    bool singlePrewarmReset = false;
    if (mSinglePrewarm || mEncapsulated->FeedForwardReceptiveField() > 0)
    {
      singlePrewarmReset = true;
      mEncapsulated->Reset(sampleRate, maxEncapsulatedBlockSize);
    }
    else
      mEncapsulated->ResetAndPrewarm(sampleRate, maxEncapsulatedBlockSize);
    // Off audio thread: if the encapsulated model is a SlimmableWavenet with a
    // staged slice swap from SetSlimmableSize(), promote it now via a 0-frame
    // process() so the old WaveNet is destroyed here rather than in ProcessBlock.
    FlushPendingSlimmableSwap();
    mLegacyLstmPlan.AfterReset(*mEncapsulated, rawEncapsulatedBlockSize, maxEncapsulatedBlockSize, singlePrewarmReset);
    mMaxEncapsulatedBlockSize = maxEncapsulatedBlockSize;
    ResetConstantRun();
  };

  // So that we can let the world know if we're resampling (useful for debugging)
  double GetEncapsulatedSampleRate() const { return GetNAMSampleRate(mEncapsulated); };

  // Whether the Lanczos resampler buffers are allocated (tests).
  bool HasResampler() const { return mResampler.has_value(); }

  // VoLum: if the encapsulated model is a slimmable container (A2), select its
  // Lite (val < 0.5) or Full (val >= 0.5) slice. Plain (non-slimmable) models
  // no-op gracefully. The container prepares the inactive slice under its own
  // mutex; call this off the audio thread (loader thread / staging), not in
  // ProcessBlock.
  void SetSlimmableSize(const double val)
  {
    if (auto* slim = dynamic_cast<nam::SlimmableModel*>(mEncapsulated.get()))
    {
      slim->SetSlimmableSize(val);
      mLegacyLstmPlan.OnSetSlimmableSize(*mEncapsulated, val, mMaxEncapsulatedBlockSize);
    }
    ResetConstantRun();
  };

private:
  using SampleBits = std::conditional_t<sizeof(NAM_SAMPLE) == 8, std::uint64_t, std::uint32_t>;
  static SampleBits BitsOf(const NAM_SAMPLE v)
  {
    SampleBits b;
    std::memcpy(&b, &v, sizeof(b));
    return b;
  }

  // VoLum: a feed-forward model that has been fed one constant value for longer
  // than its receptive field keeps a frozen state and outputs one constant, so
  // processing more of that value changes no bit. Skip it and repeat the last
  // output (idle DAW tracks; the amp behind a PRE NAM, which outputs a DC
  // constant on silence). Samples are compared as bits: +0 and -0 stay
  // distinct, and a NaN or Inf never starts a run because NaN payloads out of
  // the model are not guaranteed to repeat (the plugin scrubs them anyway).
  // Audio thread only: integer compares, no allocation.
  void ProcessEncapsulated(NAM_SAMPLE** input, NAM_SAMPLE** output, const int n)
  {
    if (mMaxEncapsulatedBlockSize > 0 && n > mMaxEncapsulatedBlockSize)
    {
      volum::dsp_staging::ProcessNamInChunks(
        n, mMaxEncapsulatedBlockSize, input[0], output[0],
        [this](NAM_SAMPLE** in, NAM_SAMPLE** out, int chunkFrames) { ProcessEncapsulatedChunk(in, out, chunkFrames); });
      return;
    }
    ProcessEncapsulatedChunk(input, output, n);
  }

  void ProcessEncapsulatedChunk(NAM_SAMPLE** input, NAM_SAMPLE** output, const int n)
  {
    const NAM_SAMPLE* in = input[0];
    if (mSkipAfter <= 0 || n <= 0 || !std::isfinite(in[0]))
    {
      mEncapsulated->process(input, output, n);
      mConstantRun = 0;
      return;
    }
    const SampleBits c = BitsOf(in[0]);
    for (int i = 1; i < n; ++i)
    {
      if (BitsOf(in[i]) != c)
      {
        mEncapsulated->process(input, output, n);
        mConstantRun = 0;
        return;
      }
    }
    if (mConstantRun == 0 || c != mConstantBits)
    {
      mConstantBits = c;
      mConstantRun = 0;
      mOutputSettled = false;
    }
    NAM_SAMPLE* out = output[0];
    if (mConstantRun >= mSkipAfter && mOutputSettled)
    {
      std::fill(out, out + n, mSettledOutput);
      return;
    }
    mEncapsulated->process(input, output, n);
    mConstantRun = std::min(mConstantRun + n, mSkipAfter);
    if (mConstantRun >= mSkipAfter)
    {
      const SampleBits last = BitsOf(out[n - 1]);
      mOutputSettled = std::all_of(out, out + n, [last](NAM_SAMPLE v) { return BitsOf(v) == last; });
      mSettledOutput = out[n - 1];
    }
  }

  // Run on every change of the model's state or slice outside process().
  void ResetConstantRun()
  {
    const bool mono = mEncapsulated->NumInputChannels() == 1 && mEncapsulated->NumOutputChannels() == 1;
    const int rf = mono ? mEncapsulated->FeedForwardReceptiveField() : 0;
    mSkipAfter = (rf > 0 && mMaxEncapsulatedBlockSize > 0) ? rf + mMaxEncapsulatedBlockSize : 0;
    mConstantRun = 0;
    mOutputSettled = false;
  }

  void FlushPendingSlimmableSwap()
  {
    if (dynamic_cast<nam::SlimmableModel*>(mEncapsulated.get()) == nullptr)
      return;
    const int inCh = std::max(1, mEncapsulated->NumInputChannels());
    const int outCh = std::max(1, mEncapsulated->NumOutputChannels());
    NAM_SAMPLE dummy = 0;
    std::vector<NAM_SAMPLE*> inPtrs(static_cast<size_t>(inCh), &dummy);
    std::vector<NAM_SAMPLE*> outPtrs(static_cast<size_t>(outCh), &dummy);
    mEncapsulated->process(inPtrs.data(), outPtrs.data(), 0);
  }

  bool NeedToResample() const { return GetExpectedSampleRate() != GetEncapsulatedSampleRate(); };
  // The encapsulated NAM
  std::unique_ptr<nam::DSP> mEncapsulated;
  bool mSinglePrewarm = false;
  volum::nam_cache::LegacyLstmPrewarmPlan mLegacyLstmPlan;

  // The resampling wrapper; engaged only after a Reset at a resampling rate.
  std::optional<dsp::ResamplingContainer<NAM_SAMPLE, 1, 12>> mResampler;

  // Used to check that we don't get too large a block to process.
  int mMaxExternalBlockSize = 0;
  int mMaxEncapsulatedBlockSize = 0;

  // VoLum: constant-input skip state (see ProcessEncapsulated). mSkipAfter is
  // receptive field + max block, 0 = never skip.
  int mSkipAfter = 0;
  int mConstantRun = 0;
  SampleBits mConstantBits = 0;
  bool mOutputSettled = false;
  NAM_SAMPLE mSettledOutput = 0;

  // This function is defined to conform to the interface expected by the iPlug2 resampler.
  std::function<void(NAM_SAMPLE**, NAM_SAMPLE**, int)> mBlockProcessFunc;
};
