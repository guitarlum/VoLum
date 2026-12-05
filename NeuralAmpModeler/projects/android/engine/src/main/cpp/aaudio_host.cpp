#include "aaudio_host.h"

#include <algorithm>
#include <cstring>

#ifdef __ANDROID__
  #include <android/log.h>
  #define VOLUM_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "VoLumAudio", __VA_ARGS__)
  #define VOLUM_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "VoLumAudio", __VA_ARGS__)
#else
  #define VOLUM_LOGI(...) ((void)0)
  #define VOLUM_LOGW(...) ((void)0)
#endif

namespace volum::android::engine
{

AAudioHost::AAudioHost(VoLumDspEngine& engine)
: mRing(kRingSize, 0.0f)
, mCallbackIn(4096, 0.0f)
, mCallbackOutL(4096, 0.0f)
, mCallbackOutR(4096, 0.0f)
, mEngine(engine)
{
}

AAudioHost::~AAudioHost()
{
  Stop();
}

#ifdef __ANDROID__
aaudio_data_callback_result_t AAudioHost::InputCallback(AAudioStream*, void* userData, void* audioData,
                                                        int32_t numFrames)
{
  auto* self = static_cast<AAudioHost*>(userData);
  return self->HandleInput(static_cast<const float*>(audioData), numFrames);
}

aaudio_data_callback_result_t AAudioHost::OutputCallback(AAudioStream*, void* userData, void* audioData,
                                                         int32_t numFrames)
{
  auto* self = static_cast<AAudioHost*>(userData);
  return self->HandleOutput(static_cast<float*>(audioData), numFrames);
}

void AAudioHost::ErrorCallback(AAudioStream*, void* userData, aaudio_result_t error)
{
  auto* self = static_cast<AAudioHost*>(userData);
  VOLUM_LOGW("AAudio stream error: %s (%d)", AAudio_convertResultToText(error), error);
  if (error == AAUDIO_ERROR_DISCONNECTED)
    self->mDisconnected.store(true, std::memory_order_release);
}

aaudio_data_callback_result_t AAudioHost::HandleInput(const float* interleavedIn, int32_t numFrames) noexcept
{
  if (!interleavedIn || numFrames <= 0)
    return AAUDIO_CALLBACK_RESULT_CONTINUE;

  const int chans = std::max(1, mInputChannels);
  const int selChan = std::clamp(mInputChannelIndex, 0, chans - 1);
  uint32_t w = mRingWrite.load(std::memory_order_relaxed);
  const uint32_t r = mRingRead.load(std::memory_order_acquire);
  const uint32_t used = w - r;
  uint32_t freeSpace = (used < kRingSize) ? (kRingSize - used) : 0;
  const uint32_t toWrite = std::min<uint32_t>(static_cast<uint32_t>(numFrames), freeSpace);

  for (uint32_t i = 0; i < toWrite; ++i)
    mRing[(w + i) & kRingMask] = interleavedIn[static_cast<size_t>(i) * static_cast<size_t>(chans) + selChan];

  mRingWrite.store(w + toWrite, std::memory_order_release);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

aaudio_data_callback_result_t AAudioHost::HandleOutput(float* interleavedStereo, int32_t numFrames) noexcept
{
  if (!interleavedStereo || numFrames <= 0)
    return AAUDIO_CALLBACK_RESULT_CONTINUE;

  const int32_t engineChunkCap =
    std::clamp<int32_t>(mEngine.MaxBlockSize(), 64, static_cast<int32_t>(mCallbackIn.size()));
  const uint32_t burst = static_cast<uint32_t>(std::max(64, mActualFramesPerBurst.load(std::memory_order_relaxed)));
  // Cap ring backlog at 2 bursts (or 2x callback size) so clock drift or startup jitter
  // never accumulates into unbounded round-trip latency.
  const uint32_t maxRingFill = std::max<uint32_t>(burst * 2u, static_cast<uint32_t>(numFrames) * 2u);
  const uint32_t targetRingFill = std::max<uint32_t>(burst, static_cast<uint32_t>(numFrames));

  int32_t offset = 0;
  while (offset < numFrames)
  {
    const int32_t chunk = std::min<int32_t>(numFrames - offset, engineChunkCap);

    uint32_t r = mRingRead.load(std::memory_order_relaxed);
    const uint32_t w = mRingWrite.load(std::memory_order_acquire);
    uint32_t avail = w - r;
    if (avail > maxRingFill)
    {
      const uint32_t drop = avail - targetRingFill;
      r += drop;
      avail -= drop;
    }
    const uint32_t toRead = std::min<uint32_t>(static_cast<uint32_t>(chunk), avail);
    for (uint32_t i = 0; i < toRead; ++i)
      mCallbackIn[i] = mRing[(r + i) & kRingMask];
    if (toRead < static_cast<uint32_t>(chunk))
      std::fill(mCallbackIn.begin() + toRead, mCallbackIn.begin() + chunk, 0.0f);
    mRingRead.store(r + toRead, std::memory_order_release);

    mEngine.ProcessStereoBlock(mCallbackIn.data(), mCallbackOutL.data(), mCallbackOutR.data(), chunk);

    for (int32_t i = 0; i < chunk; ++i)
    {
      const size_t dst = static_cast<size_t>(offset + i) * 2u;
      interleavedStereo[dst] = mCallbackOutL[static_cast<size_t>(i)];
      interleavedStereo[dst + 1u] = mCallbackOutR[static_cast<size_t>(i)];
    }
    offset += chunk;
  }

  if (mOutputStream)
    mXrunCount.store(AAudioStream_getXRunCount(mOutputStream), std::memory_order_relaxed);
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
#endif

bool AAudioHost::Start(int inputDeviceId, int outputDeviceId, int sampleRate, int bufferFrames, bool enableInput,
                       int inputChannelIndex)
{
  std::lock_guard<std::mutex> lock(mLifecycleMutex);
  StopLocked();

  mRingWrite.store(0, std::memory_order_relaxed);
  mRingRead.store(0, std::memory_order_relaxed);
  mDisconnected.store(false, std::memory_order_relaxed);
  mXrunCount.store(0, std::memory_order_relaxed);

#ifdef __ANDROID__
  mInputChannelIndex = std::max(0, inputChannelIndex);

  auto openOutput = [&](aaudio_sharing_mode_t sharing, int32_t deviceId) -> aaudio_result_t {
    AAudioStreamBuilder* builder = nullptr;
    aaudio_result_t r = AAudio_createStreamBuilder(&builder);
    if (r != AAUDIO_OK || !builder)
      return r;

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder, sharing);
    if (sampleRate > 0)
      AAudioStreamBuilder_setSampleRate(builder, sampleRate);
    if (deviceId > 0)
      AAudioStreamBuilder_setDeviceId(builder, deviceId);
    AAudioStreamBuilder_setDataCallback(builder, OutputCallback, this);
    AAudioStreamBuilder_setErrorCallback(builder, ErrorCallback, this);

    r = AAudioStreamBuilder_openStream(builder, &mOutputStream);
    AAudioStreamBuilder_delete(builder);
    return r;
  };

  aaudio_result_t outRes = openOutput(AAUDIO_SHARING_MODE_EXCLUSIVE, outputDeviceId);
  if (outRes != AAUDIO_OK)
    outRes = openOutput(AAUDIO_SHARING_MODE_SHARED, outputDeviceId);
  if (outRes != AAUDIO_OK && outputDeviceId > 0)
    outRes = openOutput(AAUDIO_SHARING_MODE_SHARED, AAUDIO_UNSPECIFIED);

  if (outRes != AAUDIO_OK || !mOutputStream)
  {
    VOLUM_LOGW("AAudio output open failed: %s", AAudio_convertResultToText(outRes));
    return false;
  }

  const int32_t actualRate = AAudioStream_getSampleRate(mOutputStream);
  const int32_t burst = std::max<int32_t>(32, AAudioStream_getFramesPerBurst(mOutputStream));
  const int32_t desiredBuf = std::max<int32_t>(burst, bufferFrames);
  AAudioStream_setBufferSizeInFrames(mOutputStream, desiredBuf);

  mActualSampleRate.store(actualRate, std::memory_order_relaxed);
  mActualFramesPerBurst.store(burst, std::memory_order_relaxed);
  mEngine.Prepare(static_cast<double>(actualRate), std::clamp<int>(burst * 2, 512, 4096));
  mOutputOpen.store(true, std::memory_order_release);

  // Start OUTPUT first so the ring consumer is already draining before INPUT writes samples.
  aaudio_result_t startOut = AAudioStream_requestStart(mOutputStream);
  if (startOut != AAUDIO_OK)
  {
    VOLUM_LOGW("AAudio output start failed: %s", AAudio_convertResultToText(startOut));
    StopLocked();
    return false;
  }

  if (enableInput)
  {
    auto openInput = [&](int32_t deviceId) -> aaudio_result_t {
      AAudioStreamBuilder* builder = nullptr;
      aaudio_result_t r = AAudio_createStreamBuilder(&builder);
      if (r != AAUDIO_OK || !builder)
        return r;
      AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
      AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
      AAudioStreamBuilder_setSampleRate(builder, actualRate);
      AAudioStreamBuilder_setInputPreset(builder, AAUDIO_INPUT_PRESET_UNPROCESSED);
      AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
      AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
      if (deviceId > 0)
        AAudioStreamBuilder_setDeviceId(builder, deviceId);
      AAudioStreamBuilder_setDataCallback(builder, InputCallback, this);
      AAudioStreamBuilder_setErrorCallback(builder, ErrorCallback, this);
      r = AAudioStreamBuilder_openStream(builder, &mInputStream);
      AAudioStreamBuilder_delete(builder);
      return r;
    };

    aaudio_result_t inRes = openInput(inputDeviceId);
    if (inRes != AAUDIO_OK && inputDeviceId > 0)
      inRes = openInput(AAUDIO_UNSPECIFIED);

    if (inRes == AAUDIO_OK && mInputStream)
    {
      mInputChannels = std::max<int32_t>(1, AAudioStream_getChannelCount(mInputStream));
      aaudio_result_t startIn = AAudioStream_requestStart(mInputStream);
      if (startIn == AAUDIO_OK)
      {
        mInputOpen.store(true, std::memory_order_release);
      }
      else
      {
        VOLUM_LOGW("AAudio input start failed: %s (continuing output-only)", AAudio_convertResultToText(startIn));
        AAudioStream_close(mInputStream);
        mInputStream = nullptr;
      }
    }
    else
    {
      VOLUM_LOGW("AAudio input open failed: %s (continuing output-only)", AAudio_convertResultToText(inRes));
    }
  }

  mRunning.store(true, std::memory_order_release);
  VOLUM_LOGI("AAudio started: rate=%d burst=%d inputOpen=%d", actualRate, burst, mInputOpen.load() ? 1 : 0);
  return true;
#else
  (void)inputDeviceId;
  (void)outputDeviceId;
  (void)enableInput;
  (void)inputChannelIndex;
  mActualSampleRate.store(sampleRate > 0 ? sampleRate : 48000, std::memory_order_relaxed);
  mActualFramesPerBurst.store(bufferFrames > 0 ? bufferFrames : 128, std::memory_order_relaxed);
  mEngine.Prepare(static_cast<double>(mActualSampleRate.load()), std::max(512, bufferFrames));
  mRunning.store(true, std::memory_order_release);
  return true;
#endif
}

void AAudioHost::Stop()
{
  std::lock_guard<std::mutex> lock(mLifecycleMutex);
  StopLocked();
}

void AAudioHost::StopLocked()
{
  mRunning.store(false, std::memory_order_release);
  mOutputOpen.store(false, std::memory_order_release);
  mInputOpen.store(false, std::memory_order_release);
#ifdef __ANDROID__
  if (mInputStream)
  {
    AAudioStream_requestStop(mInputStream);
    AAudioStream_close(mInputStream);
    mInputStream = nullptr;
  }
  if (mOutputStream)
  {
    AAudioStream_requestStop(mOutputStream);
    AAudioStream_close(mOutputStream);
    mOutputStream = nullptr;
  }
#endif
}

AudioHostStats AAudioHost::Stats() const
{
  AudioHostStats s;
  s.running = mRunning.load(std::memory_order_acquire);
  s.outputOpen = mOutputOpen.load(std::memory_order_acquire);
  s.inputOpen = mInputOpen.load(std::memory_order_acquire);
  s.disconnected = mDisconnected.load(std::memory_order_acquire);
  s.sampleRate = mActualSampleRate.load(std::memory_order_relaxed);
  s.framesPerBurst = mActualFramesPerBurst.load(std::memory_order_relaxed);
  s.xrunCount = mXrunCount.load(std::memory_order_relaxed);
  return s;
}

} // namespace volum::android::engine
