#pragma once

#include <cstdint>

namespace volum_test
{
// Tracks net and peak heap bytes allocated through global operator new/delete
// (owned by test_volum_rt_alloc.cpp) for the lifetime of the scope.
class ScopedNewBytesTracker
{
public:
  ScopedNewBytesTracker();
  ~ScopedNewBytesTracker();
  ScopedNewBytesTracker(const ScopedNewBytesTracker&) = delete;
  ScopedNewBytesTracker& operator=(const ScopedNewBytesTracker&) = delete;

  int64_t RetainedBytes() const;
  int64_t PeakBytes() const;
};
} // namespace volum_test
