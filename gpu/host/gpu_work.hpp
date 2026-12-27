// SPDX-License-Identifier: GPL-3.0-or-later

// What the GPU ran between two frames, from the completion records of every client's command
// buffers: how long it was busy, and its longest command buffer. A frame that waits for the GPU
// waits for all of it, whichever process posted it, so it is one account for the host.
#pragma once
#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <mutex>

class GpuWork {
 public:
  struct Span {
    uint64_t busy_ns = 0;  // the time at least one of them ran
    uint64_t start_ns = 0, end_ns = 0;  // the longest's, 0 for none
    char name[32] = {};                 // whose it was
  };

  // A command buffer that ran from `start_ns` to `end_ns` (CLOCK_MONOTONIC). Two that overlap
  // count once; what one record finds already counted past its own end counts for nothing.
  void add(uint64_t start_ns, uint64_t end_ns, const char* name) {
    if (!start_ns || end_ns <= start_ns || end_ns - start_ns >= kMostNs) return;
    std::lock_guard<std::mutex> hold(lock_);
    if (end_ns > counted_ns_) {
      span_.busy_ns += end_ns - std::max(start_ns, counted_ns_);
      counted_ns_ = end_ns;
    }
    if (end_ns - start_ns > span_.end_ns - span_.start_ns) {
      span_.start_ns = start_ns;
      span_.end_ns = end_ns;
      strncpy(span_.name, name, sizeof span_.name - 1);
    }
  }

  // What ran since the last look.
  Span take() {
    std::lock_guard<std::mutex> hold(lock_);
    const Span taken = span_;
    span_ = {};
    return taken;
  }

 private:
  static constexpr uint64_t kMostNs = 10000000000;  // longer is a record that is not a time
  std::mutex lock_;
  Span span_;
  uint64_t counted_ns_ = 0;
};
