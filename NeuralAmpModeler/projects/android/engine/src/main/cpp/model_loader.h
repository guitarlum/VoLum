#pragma once

#include "ImpulseResponse.h"
#include "VoLumDspStaging.h"
#include "VoLumOutputMode.h"
#include "activations.h"
#include "dsp.h"
#include "get_dsp.h"
#include "slimmable.h"

// Provide iplug::PI expected by AudioDSPTools' LanczosResampler without pulling in iPlug2 or WDL.
namespace iplug
{
inline constexpr double PI = 3.1415926535897932384626433832795;
}
#include "ResamplingContainer/Dependencies/LanczosResampler.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace volum::android::engine
{

inline int NamResetBlockSize(int hostBlockSize) noexcept
{
  return std::clamp(hostBlockSize, 64, 4096);
}

template <typename Sample, typename ProcessFn>
inline void ProcessNamInChunks(int numFrames, int maxBlock, Sample* input, Sample* output, ProcessFn&& process)
{
  const int chunkLimit = std::max(1, maxBlock);
  int offset = 0;
  while (offset < numFrames)
  {
    const int n = std::min(chunkLimit, numFrames - offset);
    Sample* inPtr = input + offset;
    Sample* outPtr = output + offset;
    process(&inPtr, &outPtr, n);
    offset += n;
  }
}

// Desktop-parity Lanczos-12 resampling wrapper for NAM models whose capture rate
// differs from the Android AAudio host rate (e.g. 44.1 kHz or 96 kHz host with
// 48 kHz bundled captures). Zero overhead pass-through when rates match, stateful
// phase-continuous Lanczos anti-aliasing and accurate latency reporting when resampling,
// plus desktop's constant-input idle skip optimization.
class ResampledNamModel
{
public:
  ResampledNamModel(std::unique_ptr<nam::DSP> model, double hostRate, int resetBlock)
  : mModel(std::move(model))
  , mHostRate(hostRate > 0.0 ? hostRate : 48000.0)
  , mResetBlock(std::max(256, NamResetBlockSize(resetBlock)))
  {
    const double reported = mModel ? mModel->GetExpectedSampleRate() : 48000.0;
    mModelRate = (reported > 0.0) ? reported : 48000.0;
    mNeedsResample = std::fabs(mModelRate - mHostRate) > 1.0;

    if (mModel)
    {
      const double upRatio = mHostRate / mModelRate;
      const int maxEncapsulated =
        mNeedsResample ? static_cast<int>(std::ceil(static_cast<double>(mResetBlock) / upRatio)) + 16 : mResetBlock;
      mMaxEncapsulatedBlockSize = std::max(64, maxEncapsulated);

      if (mNeedsResample)
      {
        mResamplerIn = std::make_unique<Lanczos>(mHostRate, mModelRate);
        mResamplerOut = std::make_unique<Lanczos>(mModelRate, mHostRate);
        const size_t midSamples = mResamplerOut->GetNumSamplesRequiredFor(1);
        mLatency = static_cast<int>(mResamplerIn->GetNumSamplesRequiredFor(midSamples));
        std::vector<double> silence(static_cast<size_t>(std::max(mLatency, 1)), 0.0);
        double* silPtr[1] = {silence.data()};
        mResamplerIn->PushBlock(silPtr, static_cast<size_t>(mLatency));

        const size_t encCap = std::max<size_t>(static_cast<size_t>(mMaxEncapsulatedBlockSize), midSamples + 16);
        mEncIn.assign(encCap, 0.0);
        mEncOut.assign(encCap, 0.0);
        double* encInPtr[1] = {mEncIn.data()};
        double* encOutPtr[1] = {mEncOut.data()};
        const size_t populated = mResamplerIn->PopBlock(encInPtr, midSamples);
        std::fill_n(mEncOut.data(), populated, 0.0);
        mResamplerOut->PushBlock(encOutPtr, populated);
      }

      // ResetAndPrewarm allocates internal buffers at model rate and prewarms state so first block has no pop.
      mModel->ResetAndPrewarm(mModelRate, mMaxEncapsulatedBlockSize);
      ResetConstantRun();
    }
  }

  void Process(double* input, double* output, int numFrames) noexcept
  {
    if (!mModel || numFrames <= 0)
      return;

    ProcessNamInChunks(numFrames, mResetBlock, input, output, [this](double** ip, double** op, int chunk) {
      if (!mNeedsResample || !mResamplerIn || !mResamplerOut)
      {
        ProcessEncapsulated(ip, op, chunk);
        return;
      }
      mResamplerIn->PushBlock(ip, static_cast<size_t>(chunk));
      double* encInPtr[1] = {mEncIn.data()};
      double* encOutPtr[1] = {mEncOut.data()};
      while (mResamplerIn->GetNumSamplesRequiredFor(1) == 0)
      {
        const size_t pop1 = mResamplerIn->PopBlock(encInPtr, static_cast<size_t>(mMaxEncapsulatedBlockSize));
        if (pop1 == 0)
          break;
        ProcessEncapsulated(encInPtr, encOutPtr, static_cast<int>(pop1));
        mResamplerOut->PushBlock(encOutPtr, pop1);
      }
      const size_t pop2 = mResamplerOut->PopBlock(op, static_cast<size_t>(chunk));
      if (pop2 < static_cast<size_t>(chunk))
      {
        const double last = (pop2 > 0) ? op[0][pop2 - 1] : 0.0;
        for (size_t i = pop2; i < static_cast<size_t>(chunk); ++i)
          op[0][i] = last;
      }
      mResamplerIn->RenormalizePhases();
      mResamplerOut->RenormalizePhases();
    });
  }

  int GetLatency() const noexcept { return mNeedsResample ? mLatency : 0; }

  volum::OutputModeModelInfo OutputInfo() const noexcept
  {
    volum::OutputModeModelInfo info;
    if (mModel)
    {
      info.hasLoudness = mModel->HasLoudness();
      info.loudness = mModel->HasLoudness() ? mModel->GetLoudness() : 0.0;
      info.hasOutputLevel = mModel->HasOutputLevel();
      info.outputLevel = mModel->HasOutputLevel() ? mModel->GetOutputLevel() : 0.0;
    }
    return info;
  }

  bool HasInputLevel() const noexcept { return mModel && mModel->HasInputLevel(); }
  double InputLevelDbu() const noexcept { return (mModel && mModel->HasInputLevel()) ? mModel->GetInputLevel() : 0.0; }

private:
  static uint64_t BitsOf(double v) noexcept
  {
    uint64_t b = 0;
    std::memcpy(&b, &v, sizeof(b));
    return b;
  }

  // Matches desktop VoLumResamplingNam.h constant-input idle skip optimization.
  void ProcessEncapsulated(double** input, double** output, int n)
  {
    const double* in = input[0];
    if (mSkipAfter <= 0 || n <= 0 || !std::isfinite(in[0]))
    {
      mModel->process(input, output, n);
      mConstantRun = 0;
      return;
    }
    const uint64_t c = BitsOf(in[0]);
    for (int i = 1; i < n; ++i)
    {
      if (BitsOf(in[i]) != c)
      {
        mModel->process(input, output, n);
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
    double* out = output[0];
    if (mConstantRun >= mSkipAfter && mOutputSettled)
    {
      std::fill(out, out + n, mSettledOutput);
      return;
    }
    mModel->process(input, output, n);
    mConstantRun = std::min(mConstantRun + n, mSkipAfter);
    if (mConstantRun >= mSkipAfter)
    {
      const uint64_t last = BitsOf(out[n - 1]);
      mOutputSettled = std::all_of(out, out + n, [last](double v) { return BitsOf(v) == last; });
      mSettledOutput = out[n - 1];
    }
  }

  void ResetConstantRun() noexcept
  {
    const bool mono = mModel && mModel->NumInputChannels() == 1 && mModel->NumOutputChannels() == 1;
    const int rf = mono ? mModel->FeedForwardReceptiveField() : 0;
    mSkipAfter = (rf > 0 && mMaxEncapsulatedBlockSize > 0) ? rf + mMaxEncapsulatedBlockSize : 0;
    mConstantRun = 0;
    mOutputSettled = false;
  }

  using Lanczos = dsp::LanczosResampler<double, 1, 12>;

  std::unique_ptr<nam::DSP> mModel;
  double mHostRate = 48000.0;
  double mModelRate = 48000.0;
  int mResetBlock = 512;
  int mMaxEncapsulatedBlockSize = 512;
  int mLatency = 0;
  bool mNeedsResample = false;
  std::unique_ptr<Lanczos> mResamplerIn;
  std::unique_ptr<Lanczos> mResamplerOut;
  std::vector<double> mEncIn;
  std::vector<double> mEncOut;

  int mSkipAfter = 0;
  int mConstantRun = 0;
  uint64_t mConstantBits = 0;
  bool mOutputSettled = false;
  double mSettledOutput = 0.0;
};

struct LoadedRigSlot
{
  std::unique_ptr<ResampledNamModel> model;
  char displayName[128] = {};
  bool valid = false;
  bool failed = false;
};

struct LoadedIrSlot
{
  std::unique_ptr<dsp::ImpulseResponse> ir;
  bool valid = false;
};

struct RigLoadRequest
{
  std::string mainNamPath;
  std::string mainIrPath;
  std::string supportNamPath;
  std::string supportIrPath;
  std::string preNam1Path;
  std::string preNam2Path;
  bool lite = false;
  double sampleRate = 48000.0;
  int blockSize = 512;
};

struct StagedRigSwap
{
  bool hasMainNam = false;
  LoadedRigSlot mainNam;
  bool hasMainIr = false;
  LoadedIrSlot mainIr;
  bool hasSupportNam = false;
  LoadedRigSlot supportNam;
  bool hasSupportIr = false;
  LoadedIrSlot supportIr;
  bool hasPreNam1 = false;
  LoadedRigSlot preNam1;
  bool hasPreNam2 = false;
  LoadedRigSlot preNam2;
  StagedRigSwap* nextRetired = nullptr;
};

class AsyncRigLoader
{
public:
  AsyncRigLoader()
  {
    nam::activations::Activation::enable_fast_tanh();
    mWorker = std::thread([this]() { RunLoop(); });
  }

  ~AsyncRigLoader()
  {
    {
      std::lock_guard<std::mutex> lock(mMutex);
      mStop = true;
    }
    mCv.notify_all();
    if (mWorker.joinable())
      mWorker.join();
    delete mPendingSwap.exchange(nullptr, std::memory_order_acq_rel);
    ReapRetired();
  }

  void RequestLoad(const RigLoadRequest& req)
  {
    {
      std::lock_guard<std::mutex> lock(mMutex);
      mLastRequest = req;
      mHasLastRequest = true;
      mNextRequest = req;
      mHasRequest = true;
      ++mSubmittedSeq;
    }
    mCv.notify_one();
  }

  // Re-loads the most recent rig request for a new audio sample rate / block size.
  void RequestReloadForFormat(double sampleRate, int blockSize)
  {
    {
      std::lock_guard<std::mutex> lock(mMutex);
      if (!mHasLastRequest)
        return;
      mLastRequest.sampleRate = sampleRate;
      mLastRequest.blockSize = blockSize;
      mNextRequest = mLastRequest;
      mHasRequest = true;
      ++mSubmittedSeq;
    }
    mCv.notify_one();
  }

  // Blocks until all submitted load requests up to the call point have finished staging.
  // Used by deterministic host/sanitizer tests instead of fragile sleep_for delays.
  void WaitForIdle()
  {
    std::unique_lock<std::mutex> lock(mMutex);
    const uint64_t target = mSubmittedSeq;
    mDoneCv.wait(lock, [this, target]() { return mStop || (!mHasRequest && !mBusy && mCompletedSeq >= target); });
  }

  // Synchronous load for offline/host tests (only call when audio thread is not running).
  static std::unique_ptr<StagedRigSwap> LoadImmediate(const RigLoadRequest& req)
  {
    nam::activations::Activation::enable_fast_tanh();
    auto swap = std::make_unique<StagedRigSwap>();
    const int resetBlock = NamResetBlockSize(req.blockSize);
    swap->hasMainNam = true;
    swap->mainNam = LoadNam(req.mainNamPath, req.lite, req.sampleRate, resetBlock);
    swap->hasMainIr = true;
    swap->mainIr = LoadIr(req.mainIrPath, req.sampleRate, req.blockSize);
    swap->hasSupportNam = true;
    swap->supportNam = LoadNam(req.supportNamPath, req.lite, req.sampleRate, resetBlock);
    swap->hasSupportIr = true;
    swap->supportIr = LoadIr(req.supportIrPath, req.sampleRate, req.blockSize);
    swap->hasPreNam1 = true;
    swap->preNam1 = LoadNam(req.preNam1Path, req.lite, req.sampleRate, resetBlock);
    swap->hasPreNam2 = true;
    swap->preNam2 = LoadNam(req.preNam2Path, req.lite, req.sampleRate, resetBlock);
    return swap;
  }

  StagedRigSwap* TakePendingSwapRT() noexcept { return mPendingSwap.exchange(nullptr, std::memory_order_acq_rel); }

  // Wait-free intrusive Treiber-stack push from RT thread: unbounded, zero leaks, zero allocations.
  void RetireRT(StagedRigSwap* retired) noexcept
  {
    if (!retired)
      return;
    StagedRigSwap* head = mRetiredHead.load(std::memory_order_relaxed);
    do
    {
      retired->nextRetired = head;
    } while (!mRetiredHead.compare_exchange_weak(head, retired, std::memory_order_release, std::memory_order_relaxed));
  }

private:
  static void CopyName(char (&dst)[128], const std::string& path)
  {
    std::memset(dst, 0, sizeof(dst));
    if (path.empty())
      return;
    const std::string leaf = std::filesystem::path(path).filename().string();
    const size_t n = std::min(leaf.size(), sizeof(dst) - 1);
    std::memcpy(dst, leaf.data(), n);
    dst[n] = '\0';
  }

  static LoadedRigSlot LoadNam(const std::string& path, bool lite, double sampleRate, int resetBlock)
  {
    LoadedRigSlot slot;
    if (path.empty())
      return slot;
    try
    {
      std::error_code ec;
      if (!std::filesystem::is_regular_file(path, ec))
      {
        slot.failed = true;
        return slot;
      }
      auto raw = nam::get_dsp(std::filesystem::path(path));
      if (!raw)
      {
        slot.failed = true;
        return slot;
      }
      if (auto* slim = dynamic_cast<nam::SlimmableModel*>(raw.get()))
        slim->SetSlimmableSize(lite ? 0.0 : 1.0);
      slot.model = std::make_unique<ResampledNamModel>(std::move(raw), sampleRate, resetBlock);
      CopyName(slot.displayName, path);
      slot.valid = true;
      slot.failed = false;
    }
    catch (...)
    {
      slot.model.reset();
      slot.valid = false;
      slot.failed = true;
    }
    return slot;
  }

  static LoadedIrSlot LoadIr(const std::string& path, double sampleRate, int blockSize)
  {
    LoadedIrSlot slot;
    if (path.empty())
      return slot;
    try
    {
      std::error_code ec;
      if (!std::filesystem::is_regular_file(path, ec))
        return slot;
      auto ir = std::make_unique<dsp::ImpulseResponse>(path.c_str(), sampleRate > 0.0 ? sampleRate : 48000.0);
      if (ir->GetWavState() != dsp::wav::LoadReturnCode::SUCCESS)
        return slot;
      ir->ReserveOutputs(1, static_cast<size_t>(std::max(blockSize, 512)));
      slot.ir = std::move(ir);
      slot.valid = true;
    }
    catch (...)
    {
      slot.ir.reset();
      slot.valid = false;
    }
    return slot;
  }

  void ReapRetired()
  {
    StagedRigSwap* node = mRetiredHead.exchange(nullptr, std::memory_order_acquire);
    while (node)
    {
      StagedRigSwap* next = node->nextRetired;
      delete node;
      node = next;
    }
  }

  // Merge any unconsumed pending swap into `dst` so earlier slot updates are never dropped
  // while audio is paused or stopped.
  static void MergeUnconsumed(StagedRigSwap& dst, std::unique_ptr<StagedRigSwap> prev)
  {
    if (!prev)
      return;
    if (!dst.hasMainNam && prev->hasMainNam)
    {
      dst.hasMainNam = true;
      dst.mainNam = std::move(prev->mainNam);
    }
    if (!dst.hasMainIr && prev->hasMainIr)
    {
      dst.hasMainIr = true;
      dst.mainIr = std::move(prev->mainIr);
    }
    if (!dst.hasSupportNam && prev->hasSupportNam)
    {
      dst.hasSupportNam = true;
      dst.supportNam = std::move(prev->supportNam);
    }
    if (!dst.hasSupportIr && prev->hasSupportIr)
    {
      dst.hasSupportIr = true;
      dst.supportIr = std::move(prev->supportIr);
    }
    if (!dst.hasPreNam1 && prev->hasPreNam1)
    {
      dst.hasPreNam1 = true;
      dst.preNam1 = std::move(prev->preNam1);
    }
    if (!dst.hasPreNam2 && prev->hasPreNam2)
    {
      dst.hasPreNam2 = true;
      dst.preNam2 = std::move(prev->preNam2);
    }
  }

  void RunLoop()
  {
    std::string loadedMainNam, loadedMainIr, loadedSupportNam, loadedSupportIr, loadedPre1, loadedPre2;
    bool loadedLite = false;
    double loadedRate = 0.0;
    int loadedBlock = 0;

    while (true)
    {
      RigLoadRequest req;
      uint64_t reqSeq = 0;
      {
        std::unique_lock<std::mutex> lock(mMutex);
        mCv.wait_for(lock, std::chrono::milliseconds(50), [this]() { return mStop || mHasRequest; });
        if (mStop)
        {
          mDoneCv.notify_all();
          break;
        }
        if (!mHasRequest)
        {
          lock.unlock();
          ReapRetired();
          continue;
        }
        req = mNextRequest;
        reqSeq = mSubmittedSeq;
        mHasRequest = false;
        mBusy = true;
      }

      ReapRetired();
      const int resetBlock = NamResetBlockSize(req.blockSize);
      const bool formatChanged = (req.sampleRate != loadedRate) || (resetBlock != loadedBlock);
      const bool namFormatChanged = formatChanged || (req.lite != loadedLite);

      auto swap = std::make_unique<StagedRigSwap>();
      bool anyChange = false;

      if (namFormatChanged || req.mainNamPath != loadedMainNam)
      {
        swap->hasMainNam = true;
        swap->mainNam = LoadNam(req.mainNamPath, req.lite, req.sampleRate, resetBlock);
        if (!swap->mainNam.failed)
          loadedMainNam = req.mainNamPath;
        else if (namFormatChanged && !loadedMainNam.empty())
        {
          // If the newly requested path failed during a format change, keep the previously
          // playing model resampled for the new rate rather than leaving it on the old rate.
          auto fallback = LoadNam(loadedMainNam, req.lite, req.sampleRate, resetBlock);
          if (fallback.valid)
          {
            swap->mainNam.model = std::move(fallback.model);
            std::memcpy(swap->mainNam.displayName, fallback.displayName, sizeof(swap->mainNam.displayName));
            swap->mainNam.valid = true;
            // Keep swap->mainNam.failed = true so the UI still reports the failed request.
          }
        }
        anyChange = true;
      }
      if (formatChanged || req.mainIrPath != loadedMainIr)
      {
        swap->hasMainIr = true;
        swap->mainIr = LoadIr(req.mainIrPath, req.sampleRate, resetBlock);
        loadedMainIr = req.mainIrPath;
        anyChange = true;
      }
      if (namFormatChanged || req.supportNamPath != loadedSupportNam)
      {
        swap->hasSupportNam = true;
        swap->supportNam = LoadNam(req.supportNamPath, req.lite, req.sampleRate, resetBlock);
        loadedSupportNam = req.supportNamPath;
        anyChange = true;
      }
      if (formatChanged || req.supportIrPath != loadedSupportIr)
      {
        swap->hasSupportIr = true;
        swap->supportIr = LoadIr(req.supportIrPath, req.sampleRate, resetBlock);
        loadedSupportIr = req.supportIrPath;
        anyChange = true;
      }
      if (namFormatChanged || req.preNam1Path != loadedPre1)
      {
        swap->hasPreNam1 = true;
        swap->preNam1 = LoadNam(req.preNam1Path, req.lite, req.sampleRate, resetBlock);
        loadedPre1 = req.preNam1Path;
        anyChange = true;
      }
      if (namFormatChanged || req.preNam2Path != loadedPre2)
      {
        swap->hasPreNam2 = true;
        swap->preNam2 = LoadNam(req.preNam2Path, req.lite, req.sampleRate, resetBlock);
        loadedPre2 = req.preNam2Path;
        anyChange = true;
      }

      loadedLite = req.lite;
      loadedRate = req.sampleRate;
      loadedBlock = resetBlock;

      if (anyChange)
      {
        // Preserve any unconsumed slots from a previous pending swap (e.g. while audio was paused).
        std::unique_ptr<StagedRigSwap> prev(mPendingSwap.exchange(nullptr, std::memory_order_acq_rel));
        MergeUnconsumed(*swap, std::move(prev));
        StagedRigSwap* superseded = mPendingSwap.exchange(swap.release(), std::memory_order_acq_rel);
        delete superseded;
      }
      ReapRetired();

      {
        std::lock_guard<std::mutex> lock(mMutex);
        mCompletedSeq = std::max(mCompletedSeq, reqSeq);
        mBusy = false;
      }
      mDoneCv.notify_all();
    }
  }

  std::mutex mMutex;
  std::condition_variable mCv;
  std::condition_variable mDoneCv;
  bool mStop = false;
  bool mHasRequest = false;
  bool mHasLastRequest = false;
  bool mBusy = false;
  uint64_t mSubmittedSeq = 0;
  uint64_t mCompletedSeq = 0;
  RigLoadRequest mLastRequest;
  RigLoadRequest mNextRequest;

  std::atomic<StagedRigSwap*> mPendingSwap{nullptr};
  std::atomic<StagedRigSwap*> mRetiredHead{nullptr};
  std::thread mWorker;
};

} // namespace volum::android::engine
