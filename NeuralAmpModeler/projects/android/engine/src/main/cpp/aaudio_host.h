#pragma once

#include "duplex_ring.h"
#include "volum_engine.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

#ifdef __ANDROID__
  #include <aaudio/AAudio.h>
#endif

namespace volum::android::engine
{

struct AudioHostStats
{
  bool running = false;
  bool outputOpen = false;
  bool inputOpen = false;
  bool disconnected = false;
  int sampleRate = 48000;
  int framesPerBurst = 128;
  int xrunCount = 0;
};

class AAudioHost
{
public:
  explicit AAudioHost(VoLumDspEngine& engine);
  ~AAudioHost();

  bool Start(int inputDeviceId, int outputDeviceId, int sampleRate, int bufferFrames, bool enableInput,
             int inputChannelIndex = 0);
  void Stop();
  AudioHostStats Stats() const;

private:
  void StopLocked();

#ifdef __ANDROID__
  static aaudio_data_callback_result_t OutputCallback(AAudioStream* stream, void* userData, void* audioData,
                                                      int32_t numFrames);
  static aaudio_data_callback_result_t InputCallback(AAudioStream* stream, void* userData, void* audioData,
                                                     int32_t numFrames);
  static void ErrorCallback(AAudioStream* stream, void* userData, aaudio_result_t error);

  aaudio_data_callback_result_t HandleOutput(float* interleavedStereo, int32_t numFrames) noexcept;
  aaudio_data_callback_result_t HandleInput(const float* interleavedIn, int32_t numFrames) noexcept;

  AAudioStream* mOutputStream = nullptr;
  AAudioStream* mInputStream = nullptr;
  std::atomic<int> mInputChannels{1};
  std::atomic<int> mInputChannelIndex{0};
#endif

  DuplexRing mRing;

  // Preallocated per-callback float buffers (RT-safe, never grow in callback).
  std::vector<float> mCallbackIn;
  std::vector<float> mCallbackOutL;
  std::vector<float> mCallbackOutR;

  VoLumDspEngine& mEngine;
  mutable std::mutex mLifecycleMutex;
  std::atomic<bool> mRunning{false};
  std::atomic<bool> mOutputOpen{false};
  std::atomic<bool> mInputOpen{false};
  std::atomic<bool> mDisconnected{false};
  std::atomic<int> mActualSampleRate{48000};
  std::atomic<int> mActualFramesPerBurst{128};
  std::atomic<int> mXrunCount{0};
};

} // namespace volum::android::engine
