// VoLumLinuxAppInit.cpp
//
// Process-wide startup initialization for the Linux standalone executable only
// (never linked into the VST3 plugin, which runs inside a host DAW process).

#include "VoLumLinuxGlPolicy.h"

#include <cstdlib>

namespace
{

// Runs single-threaded before main(), before SWELL/X11/GLX initialization and
// before any audio thread starts, so setenv() is safe and Mesa's llvmpipe
// screen creation observes LP_NUM_THREADS=1 when software OpenGL is active.
__attribute__((constructor)) void VoLumConfigureLinuxSoftwareGl()
{
  if (volum::linux_gl::ShouldSetDefaultLlvmpipeThreads(std::getenv(volum::linux_gl::kLlvmpipeThreadsEnvVar)))
  {
    ::setenv(volum::linux_gl::kLlvmpipeThreadsEnvVar, volum::linux_gl::kDefaultLlvmpipeThreads, 1);
  }
}

} // namespace
