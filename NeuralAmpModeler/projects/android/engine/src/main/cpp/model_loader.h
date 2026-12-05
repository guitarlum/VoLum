#pragma once

#include "ImpulseResponse.h"
#include "VoLumDspStaging.h"
#include "VoLumOutputMode.h"
#include "activations.h"
#include "dsp.h"
#include "get_dsp.h"
#include "slimmable.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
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

// Lightweight iPlug2-free resampling wrapper for NAM models whose capture rate
// differs from the Android AAudio host rate (e.g. 44.1 kHz or 96 kHz host with
// 48 kHz bundled captures). Zero overhead pass-through when rates match.
class ResampledNamModel
{
public:
  ResampledNamModel(std::unique_ptr<nam::DSP> model, double hostRate, int resetBlock)
  : mModel(std::move(model))
  , mHostRate(hostRate > 0.0 ? hostRate : 48000.0)
  , mResetBlock(NamResetBlockSize(resetBlock))
  {
    const double reported = mModel ? mModel->GetExpectedSampleRate() : 48000.0;
    mModelRate = (reported > 0.0) ? reported : 48000.0;
    mNeedsResample = std::fabs(mModelRate - mHostRate) > 1.0;

    if (mModel)
    {
      const double ratio = mModelRate / mHostRate;
      const int modelBlock =
        mNeedsResample ? NamResetBlockSize(static_cast<int>(std::ceil(mResetBlock * ratio)) + 8) : mResetBlock;
      mModelResetBlock = modelBlock;
      mModel->Reset(mModelRate, mModelResetBlock);
      if (mNeedsResample)
      {
        const size_t maxModelFrames = static_cast<size_t>(std::ceil(4096.0 * ratio)) + 16;
        mResampledIn.assign(maxModelFrames, 0.0);
        mResampledOut.assign(maxModelFrames, 0.0);
      }
    }
  }

  void Process(double* input, double* output, int numFrames) noexcept
  {
    if (!mModel || numFrames <= 0)
      return;
    if (!mNeedsResample)
    {
      ProcessNamInChunks(numFrames, mModelResetBlock, input, output,
                         [&](double** ip, double** op, int chunk) { mModel->process(ip, op, chunk); });
      return;
    }

    // Linear-phase ratio resampling into model domain, NAM inference, then resample back to host rate.
    const double ratio = mModelRate / mHostRate;
    const int modelFrames =
      std::clamp(static_cast<int>(std::lround(numFrames * ratio)), 1, static_cast<int>(mResampledIn.size()));
    const double inStep =
      (modelFrames > 1) ? static_cast<double>(numFrames - 1) / static_cast<double>(modelFrames - 1) : 0.0;
    for (int i = 0; i < modelFrames; ++i)
    {
      const double pos = i * inStep;
      const int idx0 = std::clamp(static_cast<int>(pos), 0, numFrames - 1);
      const int idx1 = std::min(idx0 + 1, numFrames - 1);
      const double frac = pos - idx0;
      mResampledIn[static_cast<size_t>(i)] = input[idx0] * (1.0 - frac) + input[idx1] * frac;
    }

    ProcessNamInChunks(modelFrames, mModelResetBlock, mResampledIn.data(), mResampledOut.data(),
                       [&](double** ip, double** op, int chunk) { mModel->process(ip, op, chunk); });

    const double outStep =
      (numFrames > 1) ? static_cast<double>(modelFrames - 1) / static_cast<double>(numFrames - 1) : 0.0;
    for (int i = 0; i < numFrames; ++i)
    {
      const double pos = i * outStep;
      const int idx0 = std::clamp(static_cast<int>(pos), 0, modelFrames - 1);
      const int idx1 = std::min(idx0 + 1, modelFrames - 1);
      const double frac = pos - idx0;
      output[i] =
        mResampledOut[static_cast<size_t>(idx0)] * (1.0 - frac) + mResampledOut[static_cast<size_t>(idx1)] * frac;
    }
  }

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
  std::unique_ptr<nam::DSP> mModel;
  double mHostRate = 48000.0;
  double mModelRate = 48000.0;
  int mResetBlock = 512;
  int mModelResetBlock = 512;
  bool mNeedsResample = false;
  std::vector<double> mResampledIn;
  std::vector<double> mResampledOut;
};

struct LoadedRigSlot
{
  std::unique_ptr<ResampledNamModel> model;
  char displayName[128] = {};
  bool valid = false;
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
    }
    mCv.notify_one();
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
        return slot;
      auto raw = nam::get_dsp(std::filesystem::path(path));
      if (!raw)
        return slot;
      if (auto* slim = dynamic_cast<nam::SlimmableModel*>(raw.get()))
        slim->SetSlimmableSize(lite ? 0.0 : 1.0);
      slot.model = std::make_unique<ResampledNamModel>(std::move(raw), sampleRate, resetBlock);
      CopyName(slot.displayName, path);
      slot.valid = true;
    }
    catch (...)
    {
      slot.model.reset();
      slot.valid = false;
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
      {
        std::unique_lock<std::mutex> lock(mMutex);
        mCv.wait_for(lock, std::chrono::milliseconds(50), [this]() { return mStop || mHasRequest; });
        if (mStop)
          break;
        if (!mHasRequest)
        {
          lock.unlock();
          ReapRetired();
          continue;
        }
        req = mNextRequest;
        mHasRequest = false;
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
        loadedMainNam = req.mainNamPath;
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
    }
  }

  std::mutex mMutex;
  std::condition_variable mCv;
  bool mStop = false;
  bool mHasRequest = false;
  bool mHasLastRequest = false;
  RigLoadRequest mLastRequest;
  RigLoadRequest mNextRequest;

  std::atomic<StagedRigSwap*> mPendingSwap{nullptr};
  std::atomic<StagedRigSwap*> mRetiredHead{nullptr};
  std::thread mWorker;
};

} // namespace volum::android::engine
