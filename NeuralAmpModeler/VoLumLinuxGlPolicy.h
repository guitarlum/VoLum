#pragma once

// VoLum Linux standalone software-OpenGL thread policy.
//
// When a Linux desktop, VM, or headless Xvfb session falls back to Mesa's
// llvmpipe software rasterizer, Mesa defaults LP_NUM_THREADS to every CPU core
// on the machine. Repainting VoLum's 60 Hz UI then saturates all cores with
// llvmpipe worker threads, starving the SCHED_FIFO JACK audio thread and
// triggering callback stalls and xruns. Hardware OpenGL drivers ignore
// LP_NUM_THREADS completely.

namespace volum::linux_gl
{

inline constexpr const char* kLlvmpipeThreadsEnvVar = "LP_NUM_THREADS";
inline constexpr const char* kDefaultLlvmpipeThreads = "1";

// Only apply the default when the caller has not explicitly configured
// LP_NUM_THREADS (unset or empty).
inline bool ShouldSetDefaultLlvmpipeThreads(const char* currentValue)
{
  return currentValue == nullptr || currentValue[0] == '\0';
}

} // namespace volum::linux_gl
