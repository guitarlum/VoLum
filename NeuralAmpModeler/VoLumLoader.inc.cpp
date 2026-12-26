// VoLum async-loader thread implementation.
//
// This file is a tail-include (compiled as part of NeuralAmpModeler.cpp);
// it is NOT a separate translation unit. The intent is purely file-size
// hygiene - the loader queue, worker thread, and PRE/SUPPORT request
// dispatchers used to live at the bottom of NeuralAmpModeler.cpp.
//
// Owned class members (mVolum*Queue, mVolumLoaderThread, atomic flags) are
// declared in NeuralAmpModeler.h and accessed normally.

#include "VoLumNamDspData.h"
#include "VoLumSharedDspCache.h"

void NeuralAmpModeler::_VolumStartLoader()
{
  if (mVolumLoaderThread.joinable())
    return;

  mVolumLoaderStop.store(false);
  mVolumLoaderThread = std::thread([this]() { _VolumLoaderThreadMain(); });
}

void NeuralAmpModeler::_VolumStopLoader()
{
  {
    std::lock_guard<std::mutex> lock(mVolumLoaderMutex);
    mVolumLoaderStop.store(true);
    mVolumLoadRequests.clear();
    mVolumLoadingMainPath.clear();
    mVolumLoadingSupportPath.clear();
    mVolumLoadingPrePath[0].clear();
    mVolumLoadingPrePath[1].clear();
  }
  mVolumLoaderCv.notify_one();

  if (mVolumLoaderThread.joinable())
    mVolumLoaderThread.join();
}

void NeuralAmpModeler::_VolumQueueMainModelLoad(std::string fileToLoad, int ampIdx, std::string rigsRoot)
{
  if (fileToLoad.empty())
    return;

  VoLumLoadRequest request;
  request.kind = VoLumLoadKind::Main;
  request.ampIdx = ampIdx;
  request.fileToLoad = fileToLoad;
  request.rigsRoot = std::move(rigsRoot);
  request.sampleRate = GetSampleRate();
  request.blockSize = volum::dsp_staging::NamResetBlockSize(GetBlockSize());

  {
    std::lock_guard<std::mutex> lock(mVolumLoaderMutex);
    if (mVolumLoadingMainPath == fileToLoad)
      return;

    mVolumLoadingMainPath = fileToLoad;
    _VolumDropQueuedLoadRequests([](const VoLumLoadRequest& queued) {
      return queued.kind == VoLumLoadKind::Main || queued.kind == VoLumLoadKind::MainPrefetch;
    });
    mVolumLoadRequests.push_front(std::move(request));
  }
  mVolumLoaderCv.notify_one();
}

void NeuralAmpModeler::_VolumQueueMainPrefetch(std::string fileToLoad)
{
  if (fileToLoad.empty())
    return;

  // Loader thread only. Also rechecked when the request runs (PrefetchDspData),
  // since another instance may parse it meanwhile.
  if (volum::nam_cache::GlobalDspCache().Contains(volum::nam_cache::DspCacheKey(fileToLoad)))
    return;

  VoLumLoadRequest request;
  request.kind = VoLumLoadKind::MainPrefetch;
  request.fileToLoad = fileToLoad;

  {
    std::lock_guard<std::mutex> lock(mVolumLoaderMutex);
    const auto alreadyQueued =
      std::any_of(mVolumLoadRequests.begin(), mVolumLoadRequests.end(), [&](const VoLumLoadRequest& queued) {
        return queued.kind == VoLumLoadKind::MainPrefetch && queued.fileToLoad == fileToLoad;
      });
    if (alreadyQueued)
      return;
    mVolumLoadRequests.push_back(std::move(request));
  }
  mVolumLoaderCv.notify_one();
}

void NeuralAmpModeler::_VolumQueueSupportModelLoad(std::string fileToLoad, int ampIdx)
{
  if (fileToLoad.empty())
    return;

  VoLumLoadRequest request;
  request.kind = VoLumLoadKind::Support;
  request.ampIdx = ampIdx;
  request.fileToLoad = fileToLoad;
  request.sampleRate = GetSampleRate();
  request.blockSize = volum::dsp_staging::NamResetBlockSize(GetBlockSize());

  {
    std::lock_guard<std::mutex> lock(mVolumLoaderMutex);
    if (mVolumLoadingSupportPath == fileToLoad)
      return;
    mVolumLoadingSupportPath = fileToLoad;
    _VolumDropQueuedLoadRequests([](const VoLumLoadRequest& queued) { return queued.kind == VoLumLoadKind::Support; });
    mVolumLoadRequests.push_back(std::move(request));
  }
  mVolumLoaderCv.notify_one();
}

void NeuralAmpModeler::_VolumQueuePreNamLoad(int slot, std::string fileToLoad)
{
  if (slot < 0 || slot >= 2 || fileToLoad.empty())
    return;

  VoLumLoadRequest request;
  request.kind = VoLumLoadKind::Pre;
  request.slot = slot;
  request.fileToLoad = fileToLoad;
  request.sampleRate = GetSampleRate();
  request.blockSize = volum::dsp_staging::NamResetBlockSize(GetBlockSize());

  {
    std::lock_guard<std::mutex> lock(mVolumLoaderMutex);
    if (mVolumLoadingPrePath[slot] == fileToLoad)
      return;
    mVolumLoadingPrePath[slot] = fileToLoad;
    _VolumDropQueuedLoadRequests(
      [&](const VoLumLoadRequest& queued) { return queued.kind == VoLumLoadKind::Pre && queued.slot == slot; });
    mVolumLoadRequests.push_back(std::move(request));
  }
  mVolumLoaderCv.notify_one();
}

// Runs on the audio thread, from _ApplyDSPStaging inside ProcessBlock. Nothing
// here may do file I/O, Reset/prewarm a NAM, WDL_String::Set, or destroy a
// ResamplingNAM - load outcomes are logged by _VolumLoaderThreadMain, stale
// rate/block results re-queue via mVolumNeedsLoad, and outgoing models go to
// the OnIdle graveyard. The drained batch itself (its heap strings and deque
// blocks) is handed to OnIdle too, via mVolumSpentLoadResults.
void NeuralAmpModeler::_VolumDrainLoaderResults()
{
  // A batch still parked from an earlier drain: every spent slot was waiting for
  // OnIdle. New results stay queued on the loader side until it can go.
  if (!mVolumDrainBatch.empty())
  {
    std::lock_guard<std::mutex> lock(mStagingMutex);
    if (!volum::dsp_staging::HandOffSpentBatch(mVolumDrainBatch, mVolumSpentLoadResults))
      return;
  }

  auto& results = mVolumDrainBatch;
  {
    std::unique_lock<std::mutex> lock(mVolumLoaderMutex, std::try_to_lock);
    if (!lock.owns_lock())
      return;
    results.swap(mVolumLoadResults);
    // Path bookkeeping stays inside this one try_lock. A later blocking lock
    // used to stall the audio thread behind the loader thread.
    for (auto& result : results)
    {
      if (result.kind == VoLumLoadKind::Main)
      {
        if (mVolumLoadingMainPath == result.path)
          mVolumLoadingMainPath.clear();
        else if (!mVolumLoadingMainPath.empty())
          result.superseded = true;
      }
      else if (result.kind == VoLumLoadKind::Support)
      {
        if (mVolumLoadingSupportPath == result.path)
          mVolumLoadingSupportPath.clear();
      }
      else if (result.slot >= 0 && result.slot < 2)
      {
        if (mVolumLoadingPrePath[result.slot] == result.path)
          mVolumLoadingPrePath[result.slot].clear();
      }
    }
  }
  if (results.empty())
    return;

  const double liveRate = GetSampleRate();
  const int liveBlock = volum::dsp_staging::NamResetBlockSize(GetBlockSize());

  for (auto& result : results)
  {
    const bool rateMismatch =
      result.model != nullptr && (result.sampleRate != liveRate || result.blockSize != liveBlock);

    if (result.kind == VoLumLoadKind::Main)
    {
      bool superseded = result.superseded;
      if (!superseded)
        mVolumIsLoading.store(false);

      const auto action = volum::dsp_staging::DecideLoaderResult(
        result.model != nullptr, superseded, mVolumNeedsLoad.load(), rateMismatch, !result.error.empty());
      if (action == volum::dsp_staging::LoaderResultAction::RetireAndReload)
        mVolumNeedsLoad.store(true);
      else if (action == volum::dsp_staging::LoaderResultAction::Ignore && !result.error.empty())
      {
        // Keep the last known-good model for uninterrupted audio, but tell the
        // main/UI thread to make the fallback explicit in the footer.
        mVolumMainLoadFailed.store(true);
      }
      else if (action == volum::dsp_staging::LoaderResultAction::Stage)
      {
        std::lock_guard<std::mutex> lock(mStagingMutex);
        volum::dsp_staging::StageIncomingModel(mStagedModel, result.model, mDspGraveyard);
        volum::dsp_staging::CopyPathNoAlloc(mPendingNamPath, volum::dsp_staging::kRtPathCapacity, result.path.c_str());
      }
      continue;
    }

    if (result.kind == VoLumLoadKind::Support)
    {
      mVolumSupportIsLoading.store(false);

      const auto action = volum::dsp_staging::DecideLoaderResult(
        result.model != nullptr, false, mVolumSupportNeedsLoad.load(), rateMismatch, !result.error.empty());
      if (action == volum::dsp_staging::LoaderResultAction::RetireAndReload)
        mVolumSupportNeedsLoad.store(true);
      else if (action == volum::dsp_staging::LoaderResultAction::Ignore && !result.error.empty())
        mShouldRemoveSupportModel.store(true); // _ApplyDSPStaging publishes the clear for OnIdle
      else if (action == volum::dsp_staging::LoaderResultAction::Stage)
      {
        std::lock_guard<std::mutex> lock(mStagingMutex);
        volum::dsp_staging::StageIncomingModel(mStagedSupportModel, result.model, mDspGraveyard);
        volum::dsp_staging::CopyPathNoAlloc(
          mPendingSupportCapturePath, volum::dsp_staging::kRtPathCapacity, result.path.c_str());
      }
      continue;
    }

    const int slot = result.slot;
    if (slot < 0 || slot >= 2)
      continue;

    mVolumPreIsLoading[slot].store(false);

    const auto action = volum::dsp_staging::DecideLoaderResult(
      result.model != nullptr, false, mVolumPreNeedsLoad[slot].load(), rateMismatch, !result.error.empty());
    if (action == volum::dsp_staging::LoaderResultAction::RetireAndReload)
      mVolumPreNeedsLoad[slot].store(true);
    else if (action == volum::dsp_staging::LoaderResultAction::Ignore && !result.error.empty())
      mShouldRemovePreModel[slot].store(true);
    else if (action == volum::dsp_staging::LoaderResultAction::Stage)
    {
      std::lock_guard<std::mutex> lock(mStagingMutex);
      volum::dsp_staging::StageIncomingModel(mStagedPreModel[slot], result.model, mDspGraveyard);
    }
  }

  {
    std::lock_guard<std::mutex> lock(mStagingMutex);
    for (auto& result : results)
      volum::dsp_staging::RetireToGraveyard(result.model, mDspGraveyard);
    // False parks the batch; the next drain retries before taking new results.
    volum::dsp_staging::HandOffSpentBatch(results, mVolumSpentLoadResults);
  }
}

void NeuralAmpModeler::_VolumLoaderThreadMain()
{
  namespace fs = std::filesystem;

  // VoLum: parsed captures live in the process-wide cache shared with every
  // other instance's loader (VoLumSharedDspCache.h).
  auto& dspCache = volum::nam_cache::GlobalDspCache();

  auto makeModel = [&](const std::string& path, const double slimmableSize) {
    // Parse without the double build in get_dsp(path, conf), or reuse another
    // load's parse. BuildDspFromData takes const nam::dspData& and never
    // mutates the shared entry, building only the requested A2 slice without
    // create_dsp's redundant prewarm. No lock is held here.
    const auto shared = volum::nam_cache::AcquireDspData(dspCache, path);
    return volum::nam_cache::BuildDspFromData(*shared, slimmableSize);
  };

  for (;;)
  {
    VoLumLoadRequest request;
    {
      std::unique_lock<std::mutex> lock(mVolumLoaderMutex);
      mVolumLoaderCv.wait(lock, [&]() { return mVolumLoaderStop.load() || !mVolumLoadRequests.empty(); });

      if (mVolumLoaderStop.load() && mVolumLoadRequests.empty())
        break;

      request = std::move(mVolumLoadRequests.front());
      mVolumLoadRequests.pop_front();
    }

    VoLumLoadResult result;
    result.kind = request.kind;
    result.slot = request.slot;
    result.path = request.fileToLoad;
    result.sampleRate = request.sampleRate;
    result.blockSize = request.blockSize;

    try
    {
      if (request.kind == VoLumLoadKind::Main)
      {
        const double slimSize = mVolumLiteMode.load() ? 0.0 : 1.0;
        auto model = makeModel(request.fileToLoad, slimSize);
        result.model = std::make_unique<ResamplingNAM>(std::move(model), request.sampleRate);
        // VoLum: select the A2 Lite/Full slice (no-op when BuildDspFromData
        // already selected the slice, or on non-slimmable models) before Reset
        // so only the chosen slice is prewarmed.
        result.model->SetSlimmableSize(slimSize);
        result.model->Reset(request.sampleRate, request.blockSize);
      }
      else if (request.kind == VoLumLoadKind::MainPrefetch)
      {
        // VoLum: parse only — do not build/prewarm a DSP that would be discarded.
        // Skipped when cached or being parsed by another instance's loader.
        if (!mVolumNeedsLoad.load() && !mVolumLoaderStop.load())
          volum::nam_cache::PrefetchDspData(dspCache, request.fileToLoad);
      }
      else
      {
        const double slimSize = mVolumLiteMode.load() ? 0.0 : 1.0;
        auto model = makeModel(request.fileToLoad, slimSize);
        result.model = std::make_unique<ResamplingNAM>(std::move(model), request.sampleRate);
        // VoLum: select the A2 Lite/Full slice (no-op when BuildDspFromData
        // already selected the slice, or on non-slimmable models) before Reset
        // so only the chosen slice is prewarmed. Covers the SUPPORT amp and both
        // PRE NAM pedal slots.
        result.model->SetSlimmableSize(slimSize);
        result.model->Reset(request.sampleRate, request.blockSize);
      }
    }
    catch (const std::runtime_error& e)
    {
      result.error = e.what();
      if (request.kind == VoLumLoadKind::Main)
        std::cerr << "VoLum load failed: " << result.error << std::endl;
      else if (request.kind == VoLumLoadKind::Support)
        std::cerr << "VoLum support load failed: " << result.error << std::endl;
      else if (request.kind == VoLumLoadKind::MainPrefetch)
        std::cerr << "VoLum prefetch failed: " << result.error << std::endl;
      else
        std::cerr << "VoLum PRE load failed: " << result.error << std::endl;
    }

    if (request.kind == VoLumLoadKind::MainPrefetch)
      continue;

    const bool loadSucceeded = result.error.empty();
    const std::string logPath = result.path;
    const std::string logError = result.error;

    // VoLum: publish the ready model to the audio thread BEFORE logging and
    // before scanning sibling files for prefetch so filesystem I/O never delays
    // the audible model swap.
    {
      std::lock_guard<std::mutex> lock(mVolumLoaderMutex);
      mVolumLoadResults.push_back(std::move(result));
    }

    // Load outcomes are logged here, on the loader thread, and never from
    // _VolumDrainLoaderResults: the drain runs inside ProcessBlock, and every log
    // entry stats a file, may rename it, and opens an ofstream under a mutex.
    // Doing that from the audio thread meant every model load - so every amp,
    // channel or cab switch - did blocking file I/O in the realtime callback.
    // This also reports loads the drain later discards as superseded, which is
    // the more honest record of what was actually read from disk.
    {
      std::string kindLabel;
      switch (request.kind)
      {
        case VoLumLoadKind::Main: kindLabel = "MAIN"; break;
        case VoLumLoadKind::Support: kindLabel = "SUPPORT"; break;
        default: kindLabel = "PRE slot " + std::to_string(request.slot); break;
      }
      if (!logError.empty())
        VOLUM_LOG("model", kindLabel + " load FAILED " + logPath + " : " + logError);
      else
        // "read", not "loaded": this runs on the worker as soon as the file is
        // parsed. Whether the model reaches the audio graph is decided later, when
        // the audio thread drains the queue and may discard it as superseded. The
        // logging moved here to keep file I/O off that thread, and a line claiming
        // a model was in use when it never was made the log misleading.
        VOLUM_LOG("model", kindLabel + " read " + logPath);
    }

    // ampIdx < 0 marks a custom-amp load (files live in the content library,
    // not the factory rig tree), so skip the factory sibling-prefetch scan.
    // Cap at one instance's working set minus one and order by likely next
    // pick, so this prefetch never evicts the model just loaded (other
    // instances' loads can, once the shared cache is full).
    if (request.kind == VoLumLoadKind::Main && loadSucceeded && !mVolumNeedsLoad.load() && !mVolumLoaderStop.load()
        && request.ampIdx >= 0 && !request.rigsRoot.empty())
    {
      try
      {
        const fs::path ampDir = fs::path(request.rigsRoot) / volum::kAmps[request.ampIdx].folderName;
        std::error_code ec;
        if (fs::is_directory(ampDir, ec))
        {
          std::vector<std::string> siblings;
          for (const auto& entry : fs::directory_iterator(ampDir, ec))
          {
            if (mVolumNeedsLoad.load() || mVolumLoaderStop.load())
              break;
            if (!entry.is_regular_file(ec))
              continue;
            if (entry.path().extension() != ".nam")
              continue;

            std::error_code pathEc;
            const std::string prefetchPath = fs::weakly_canonical(entry.path(), pathEc).string();
            if (pathEc || prefetchPath.empty() || prefetchPath == request.fileToLoad)
              continue;
            siblings.push_back(prefetchPath);
          }

          const auto toPrefetch = volum::nam_cache::SelectPrefetchPaths(
            request.fileToLoad, siblings, volum::nam_cache::kPrefetchMaxEntries);
          // Already-cached picks are moved to the front (lowest priority
          // first). Skipping them left the previous channel at the back, so
          // one step on the same cab evicted it.
          std::unordered_map<std::string, std::string> keys;
          for (const auto& path : toPrefetch)
            keys[path] = volum::nam_cache::DspCacheKey(path);
          const auto plan = volum::nam_cache::PlanPrefetchActions(
            toPrefetch, [&](const std::string& path) { return dspCache.Contains(keys[path]); });
          for (const auto& cachedPath : plan.promote)
            dspCache.Touch(keys[cachedPath]);
          for (const auto& prefetchPath : plan.fetch)
          {
            if (mVolumNeedsLoad.load() || mVolumLoaderStop.load())
              break;
            _VolumQueueMainPrefetch(prefetchPath);
          }
        }
      }
      catch (const std::runtime_error&)
      {
      }
    }
  }
}

void NeuralAmpModeler::_VolumRequestPreNamLoad(int slot)
{
  if (slot < 0 || slot >= 2)
    return;

  const int activeParam = slot == 0 ? kPreNam1Active : kPreNam2Active;
  const int captureParam = slot == 0 ? kPreNam1Capture : kPreNam2Capture;
  if (!volum::ShouldLoadPrePedalCapture(GetParam(activeParam)->Bool(), GetParam(captureParam)->Int()))
  {
    mShouldRemovePreModel[slot].store(true);
    mVolumPreIsLoading[slot].store(false);
    return;
  }

  // Resolve to an absolute path: factory captures under rigs/PrePedals, custom
  // imported pedals (index >= kCustomPedalIndexBase) from the content library.
  const std::string fileToLoad = _VolumGetPreCaptureLoadPath(GetParam(captureParam)->Int());
  if (fileToLoad.empty())
  {
    mShouldRemovePreModel[slot].store(true);
    mVolumPreIsLoading[slot].store(false);
    return;
  }

  mVolumPreIsLoading[slot].store(true);
  _VolumQueuePreNamLoad(slot, fileToLoad);
}

std::string NeuralAmpModeler::_VolumCustomSupportCapturePath()
{
  const auto amp = volum::custom::CustomAmpAt(mVolumCustomSupportIdx);
  std::string rel = volum::content::CaptureFileFor(amp, mVolumCustomSupportSlot, mVolumCustomSupportChannel);
  if (rel.empty())
  {
    int s = volum::custom::kDirectSlot, c = 1;
    if (volum::content::DefaultCaptureSelection(amp, s, c))
      rel = volum::content::CaptureFileFor(amp, s, c);
  }
  return rel.empty() ? std::string()
                     : volum::content::PathToUtf8(volum::content::GlobalContentStore().ResolveStored(rel));
}

void NeuralAmpModeler::_VolumRequestSupportModelLoad()
{
  const bool dualActive = GetParam(kDualAmpActive)->Bool();

  // Custom SUPPORT partner (F6 dual amp): resolve the .nam from the custom amp's
  // manifest (content library) for the focused (slot, channel) rather than the
  // factory rig tree. supportAmpIdx is -1 while a custom partner is active.
  if (mVolumCustomSupportIdx >= 0)
  {
    if (!dualActive)
    {
      _VolumSetSupportSelected(false);
      mShouldRemoveSupportModel.store(true);
      mVolumSupportIsLoading.store(false);
      mVolumLastLoadedSupportFile.clear();
      return;
    }
    const std::string fileToLoad = _VolumCustomSupportCapturePath();
    if (fileToLoad.empty())
    {
      _VolumSetSupportSelected(false);
      mShouldRemoveSupportModel.store(true);
      mVolumSupportIsLoading.store(false);
      mVolumLastLoadedSupportFile.clear();
      return;
    }
    _VolumSetSupportSelected(true);
    mVolumSupportIsLoading.store(true);
    mVolumLastLoadedSupportFile = volum::content::PathToUtf8(volum::content::PathFromUtf8(fileToLoad).filename());
    _VolumQueueSupportModelLoad(fileToLoad, -1); // -1 = custom: skip factory prefetch
    return;
  }

  const int supportAmpIdx = GetParam(kSupportAmpIdx)->Int();
  if (!dualActive || supportAmpIdx < 0 || supportAmpIdx >= volum::kAmpCount || mVolumRigsRoot.empty())
  {
    _VolumSetSupportSelected(false);
    mShouldRemoveSupportModel.store(true);
    mVolumSupportIsLoading.store(false);
    mVolumLastLoadedSupportFile.clear();
    return;
  }

  namespace fs = std::filesystem;
  const int speakerIdx = std::clamp(GetParam(kSupportSpeakerIdx)->Int(), 0, 3);
  auto channels = volum::DiscoverChannels(volum::content::PathFromUtf8(mVolumRigsRoot),
                                          volum::kAmps[supportAmpIdx].folderName, volum::kSpeakerPrefixes[speakerIdx]);
  if (channels.empty())
  {
    _VolumSetSupportSelected(false);
    mShouldRemoveSupportModel.store(true);
    mVolumSupportIsLoading.store(false);
    mVolumLastLoadedSupportFile.clear();
    return;
  }

  // Clamp at the use site only: an AU host requires a parameter to keep the value
  // it set (auval fails "Parameter did not retain set value when Initialized").
  const int channelIdx = std::clamp(GetParam(kSupportChannelIdx)->Int(), 0, static_cast<int>(channels.size()) - 1);

  const auto rigPath = volum::content::PathFromUtf8(mVolumRigsRoot) / volum::kAmps[supportAmpIdx].folderName
                       / channels[channelIdx].filename;
  std::error_code ec;
  const std::string fileToLoad = volum::content::PathToUtf8(fs::weakly_canonical(rigPath, ec));
  if (fileToLoad.empty())
  {
    _VolumSetSupportSelected(false);
    mShouldRemoveSupportModel.store(true);
    mVolumSupportIsLoading.store(false);
    mVolumLastLoadedSupportFile.clear();
    return;
  }

  _VolumSetSupportSelected(true);
  mVolumSupportIsLoading.store(true);
  mVolumLastLoadedSupportFile = volum::content::PathToUtf8(volum::content::PathFromUtf8(fileToLoad).filename());
  _VolumQueueSupportModelLoad(fileToLoad, supportAmpIdx);
}