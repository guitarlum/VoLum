#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace volum::android::engine
{

// Lock-free SPSC full-duplex audio ring buffer between an AAudio input callback (producer)
// and output callback (consumer).
//
// Handles mismatched input/output callback sizes (e.g. SHARED USB input 480/960 frames vs
// EXCLUSIVE low-latency output 96/192 frames), startup priming, jitter, and clock drift
// with smooth crossfades on overflow drops or underruns so no hard clicks hit high-gain amps.
class DuplexRing
{
public:
  static constexpr uint32_t kCapacity = 16384; // power of two (~341 ms @ 48 kHz)
  static constexpr uint32_t kMask = kCapacity - 1;
  static constexpr uint32_t kFadeSamples = 32;

  struct ReadStats
  {
    uint32_t framesRead = 0;
    uint32_t framesZeroPadded = 0;
    uint32_t framesDropped = 0;
    bool primed = false;
  };

  DuplexRing()
  : mData(kCapacity, 0.0f)
  {
  }

  void Reset() noexcept
  {
    mWrite.store(0, std::memory_order_relaxed);
    mRead.store(0, std::memory_order_relaxed);
    mObservedInputChunk.store(0, std::memory_order_relaxed);
    mTotalDropped.store(0, std::memory_order_relaxed);
    mTotalUnderrunFrames.store(0, std::memory_order_relaxed);
    mPrimed = false;
    mLastOutputSample = 0.0f;
    mNeedFadeIn = false;
  }

  // Producer (input audio thread): extracts `selectedChannel` from interleaved input.
  uint32_t WriteInput(const float* interleavedIn, int numFrames, int numChannels, int selectedChannel) noexcept
  {
    if (!interleavedIn || numFrames <= 0)
      return 0;

    const uint32_t frames = static_cast<uint32_t>(numFrames);
    const uint32_t prevObs = mObservedInputChunk.load(std::memory_order_relaxed);
    const uint32_t cappedFrames = std::min<uint32_t>(frames, kCapacity / 4);
    if (cappedFrames > prevObs)
      mObservedInputChunk.store(cappedFrames, std::memory_order_relaxed);

    const int chans = std::max(1, numChannels);
    const int selChan = std::clamp(selectedChannel, 0, chans - 1);

    const uint32_t w = mWrite.load(std::memory_order_relaxed);
    const uint32_t r = mRead.load(std::memory_order_acquire);
    const uint32_t used = w - r;
    const uint32_t freeSpace = (used < kCapacity) ? (kCapacity - used) : 0;
    const uint32_t toWrite = std::min<uint32_t>(frames, freeSpace);

    for (uint32_t i = 0; i < toWrite; ++i)
      mData[(w + i) & kMask] = interleavedIn[static_cast<size_t>(i) * static_cast<size_t>(chans) + selChan];

    mWrite.store(w + toWrite, std::memory_order_release);
    if (toWrite < frames)
      mTotalDropped.fetch_add(frames - toWrite, std::memory_order_relaxed);
    return toWrite;
  }

  // Consumer (output audio thread): reads `numFrames` mono samples with bounded latency,
  // automatic startup priming for mismatched callback sizes, and click-free fade on drift events.
  ReadStats ReadOutput(float* outMono, int numFrames, uint32_t outputBurst) noexcept
  {
    ReadStats st{};
    if (!outMono || numFrames <= 0)
      return st;

    const uint32_t want = static_cast<uint32_t>(numFrames);
    const uint32_t outChunk = std::max<uint32_t>(std::max<uint32_t>(outputBurst, 32u), want);
    const uint32_t obsIn = mObservedInputChunk.load(std::memory_order_relaxed);
    const uint32_t inChunk = std::max<uint32_t>(outChunk, obsIn);

    // Worst-case phase oscillation between period `inChunk` and `outChunk` spans `inChunk`,
    // plus 1 `outChunk` of OS scheduling jitter.
    const uint32_t primeThreshold = inChunk + outChunk;
    // After reading `want`, retain `inChunk` frames of cushion on overflow so the next burst
    // does not immediately underrun.
    const uint32_t targetBeforeRead = inChunk + want;
    const uint32_t maxRingFill = std::min<uint32_t>(kCapacity - 1u, inChunk * 2u + outChunk * 2u);

    uint32_t r = mRead.load(std::memory_order_relaxed);
    const uint32_t w = mWrite.load(std::memory_order_acquire);
    uint32_t avail = w - r;

    if (!mPrimed)
    {
      if (obsIn == 0 || avail < primeThreshold)
      {
        std::fill_n(outMono, want, 0.0f);
        mLastOutputSample = 0.0f;
        st.framesZeroPadded = want;
        st.primed = false;
        return st;
      }
      mPrimed = true;
      mNeedFadeIn = true;
    }

    // Overflow / positive clock drift: drop excess backlog down to targetBeforeRead with crossfade.
    bool didDrop = false;
    float dropTail[kFadeSamples] = {};
    uint32_t dropFadeLen = 0;
    if (avail > maxRingFill && avail > targetBeforeRead)
    {
      const uint32_t drop = avail - targetBeforeRead;
      dropFadeLen = std::min<uint32_t>(kFadeSamples, std::min<uint32_t>(want, drop));
      for (uint32_t i = 0; i < dropFadeLen; ++i)
        dropTail[i] = mData[(r + i) & kMask];
      r += drop;
      avail -= drop;
      st.framesDropped = drop;
      mTotalDropped.fetch_add(drop, std::memory_order_relaxed);
      didDrop = true;
    }

    const uint32_t toRead = std::min<uint32_t>(want, avail);
    for (uint32_t i = 0; i < toRead; ++i)
      outMono[i] = mData[(r + i) & kMask];
    mRead.store(r + toRead, std::memory_order_release);

    if (didDrop && dropFadeLen > 0)
    {
      const uint32_t n = std::min<uint32_t>(dropFadeLen, toRead);
      for (uint32_t i = 0; i < n; ++i)
      {
        const float alpha = static_cast<float>(i + 1) / static_cast<float>(n + 1);
        outMono[i] = dropTail[i] * (1.0f - alpha) + outMono[i] * alpha;
      }
    }

    if (mNeedFadeIn && toRead > 0)
    {
      const uint32_t n = std::min<uint32_t>(kFadeSamples, toRead);
      for (uint32_t i = 0; i < n; ++i)
      {
        const float alpha = static_cast<float>(i + 1) / static_cast<float>(n + 1);
        outMono[i] = mLastOutputSample * (1.0f - alpha) + outMono[i] * alpha;
      }
      mNeedFadeIn = false;
    }

    if (toRead < want)
    {
      // Underrun / negative clock drift: ramp smoothly from last real sample to 0 and re-prime.
      const uint32_t pad = want - toRead;
      const float startVal = (toRead > 0) ? outMono[toRead - 1] : mLastOutputSample;
      const uint32_t fadeOut = std::min<uint32_t>(kFadeSamples, pad);
      for (uint32_t i = 0; i < fadeOut; ++i)
      {
        const float alpha = 1.0f - static_cast<float>(i + 1) / static_cast<float>(fadeOut + 1);
        outMono[toRead + i] = startVal * alpha;
      }
      for (uint32_t i = fadeOut; i < pad; ++i)
        outMono[toRead + i] = 0.0f;

      st.framesZeroPadded = pad;
      mTotalUnderrunFrames.fetch_add(pad, std::memory_order_relaxed);
      mPrimed = false;
      mNeedFadeIn = true;
    }

    mLastOutputSample = outMono[want - 1];
    st.framesRead = toRead;
    st.primed = mPrimed;
    return st;
  }

  uint32_t Available() const noexcept
  {
    return mWrite.load(std::memory_order_acquire) - mRead.load(std::memory_order_acquire);
  }

  uint64_t TotalDropped() const noexcept { return mTotalDropped.load(std::memory_order_relaxed); }
  uint64_t TotalUnderrunFrames() const noexcept { return mTotalUnderrunFrames.load(std::memory_order_relaxed); }

private:
  std::vector<float> mData;
  std::atomic<uint32_t> mWrite{0};
  std::atomic<uint32_t> mRead{0};
  std::atomic<uint32_t> mObservedInputChunk{0};
  std::atomic<uint64_t> mTotalDropped{0};
  std::atomic<uint64_t> mTotalUnderrunFrames{0};
  bool mPrimed = false;
  bool mNeedFadeIn = false;
  float mLastOutputSample = 0.0f;
};

} // namespace volum::android::engine
