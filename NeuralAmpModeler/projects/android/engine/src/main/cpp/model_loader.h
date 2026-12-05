#pragma once

#include "ImpulseResponse.h"
#include "VoLumDspStaging.h"
#include "activations.h"
#include "dsp.h"
#include "get_dsp.h"
#include "slimmable.h"

#include <atomic>
#include <condition_variable>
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

// Background loader for NAM models and WAV impulse responses.
// The audio thread only does lock-free atomic pointer/slot swaps via try-lock-free
// staging slots and pushes replaced objects into the retiree graveyard freed here.
struct LoadedRigSlot
{
  std::unique_ptr<nam::DSP> model;
  std::string path;
  bool valid = false;
};

struct LoadedIrSlot
{
  std::unique_ptr<dsp::ImpulseResponse> ir;
  std::string path;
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
    // Free any remaining staged or retired objects safely after audio stopped.
    delete mPendingSwap.exchange(nullptr, std::memory_order_acq_rel);
    ReapRetired();
  }

  void RequestLoad(const RigLoadRequest& req)
  {
    {
      std::lock_guard<std::mutex> lock(mMutex);
      mNextRequest = req;
      mHasRequest = true;
      ++mRequestGen;
    }
    mCv.notify_one();
  }

  // Synchronous load for offline/test paths: loads directly and returns swap payload.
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

  // Audio-thread lock-free poll for newly loaded rig objects.
  StagedRigSwap* TakePendingSwapRT() noexcept { return mPendingSwap.exchange(nullptr, std::memory_order_acq_rel); }

  // Audio-thread lock-free retirement of outgoing DSP objects (never freed on RT thread).
  void RetireRT(StagedRigSwap* retired) noexcept
  {
    if (!retired)
      return;
    // Lock-free push onto intrusive single-slot / bounded array; wait-free for RT thread.
    for (auto& slot : mRetiredSlots)
    {
      StagedRigSwap* expected = nullptr;
      if (slot.compare_exchange_strong(expected, retired, std::memory_order_acq_rel))
        return;
    }
    // Fallback if worker fell behind: keep latest in overflow slot (unlikely with 32 slots).
    // Wake worker outside RT if needed; worker always reaps on next cycle.
    StagedRigSwap* prev = mRetiredOverflow.exchange(retired, std::memory_order_acq_rel);
    (void)prev;
  }

  void NotifyReap() { mCv.notify_one(); }

private:
  static LoadedRigSlot LoadNam(const std::string& path, bool lite, double sampleRate, int resetBlock)
  {
    LoadedRigSlot slot;
    slot.path = path;
    if (path.empty())
      return slot;
    try
    {
      std::error_code ec;
      if (!std::filesystem::is_regular_file(path, ec))
        return slot;
      auto model = nam::get_dsp(std::filesystem::path(path));
      if (!model)
        return slot;
      if (auto* slim = dynamic_cast<nam::SlimmableModel*>(model.get()))
        slim->SetSlimmableSize(lite ? 0.0 : 1.0);
      model->Reset(sampleRate > 0.0 ? sampleRate : 48000.0, resetBlock);
      slot.model = std::move(model);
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
    slot.path = path;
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
    for (auto& slot : mRetiredSlots)
    {
      if (StagedRigSwap* old = slot.exchange(nullptr, std::memory_order_acq_rel))
        delete old;
    }
    if (StagedRigSwap* old = mRetiredOverflow.exchange(nullptr, std::memory_order_acq_rel))
      delete old;
  }

  void RunLoop()
  {
    std::string loadedMainNam, loadedMainIr, loadedSupportNam, loadedSupportIr, loadedPre1, loadedPre2;
    bool loadedLite = false;
    double loadedRate = 0.0;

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
      const bool rateOrLiteChanged = (req.lite != loadedLite) || (req.sampleRate != loadedRate);
      const int resetBlock = NamResetBlockSize(req.blockSize);
      auto swap = std::make_unique<StagedRigSwap>();
      bool anyChange = false;

      if (rateOrLiteChanged || req.mainNamPath != loadedMainNam)
      {
        swap->hasMainNam = true;
        swap->mainNam = LoadNam(req.mainNamPath, req.lite, req.sampleRate, resetBlock);
        loadedMainNam = req.mainNamPath;
        anyChange = true;
      }
      if ((req.sampleRate != loadedRate) || req.mainIrPath != loadedMainIr)
      {
        swap->hasMainIr = true;
        swap->mainIr = LoadIr(req.mainIrPath, req.sampleRate, req.blockSize);
        loadedMainIr = req.mainIrPath;
        anyChange = true;
      }
      if (rateOrLiteChanged || req.supportNamPath != loadedSupportNam)
      {
        swap->hasSupportNam = true;
        swap->supportNam = LoadNam(req.supportNamPath, req.lite, req.sampleRate, resetBlock);
        loadedSupportNam = req.supportNamPath;
        anyChange = true;
      }
      if ((req.sampleRate != loadedRate) || req.supportIrPath != loadedSupportIr)
      {
        swap->hasSupportIr = true;
        swap->supportIr = LoadIr(req.supportIrPath, req.sampleRate, req.blockSize);
        loadedSupportIr = req.supportIrPath;
        anyChange = true;
      }
      if (rateOrLiteChanged || req.preNam1Path != loadedPre1)
      {
        swap->hasPreNam1 = true;
        swap->preNam1 = LoadNam(req.preNam1Path, req.lite, req.sampleRate, resetBlock);
        loadedPre1 = req.preNam1Path;
        anyChange = true;
      }
      if (rateOrLiteChanged || req.preNam2Path != loadedPre2)
      {
        swap->hasPreNam2 = true;
        swap->preNam2 = LoadNam(req.preNam2Path, req.lite, req.sampleRate, resetBlock);
        loadedPre2 = req.preNam2Path;
        anyChange = true;
      }

      loadedLite = req.lite;
      loadedRate = req.sampleRate;

      if (anyChange)
      {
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
  uint64_t mRequestGen = 0;
  RigLoadRequest mNextRequest;

  std::atomic<StagedRigSwap*> mPendingSwap{nullptr};
  std::atomic<StagedRigSwap*> mRetiredSlots[32]{};
  std::atomic<StagedRigSwap*> mRetiredOverflow{nullptr};
  std::thread mWorker;
};

} // namespace volum::android::engine
