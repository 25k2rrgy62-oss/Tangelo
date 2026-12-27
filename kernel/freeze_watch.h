// SPDX-License-Identifier: GPL-3.0-or-later
// Touches that nothing drawn answers. An iOS that hangs says nothing: its log only ends. The
// process that has the touches gives the swaps too (backboardd), so it can tell, and has the
// threads that carry them written to the log (kDumpSignal), for who reads it afterwards.
#pragma once

#include <atomic>
#include <cstdint>

namespace idroid {

class FreezeWatch {
 public:
  // More than a page whose blank parts are tapped gets, and well past a slow start of an app.
  static constexpr uint32_t kTouches = 6;
  static constexpr int64_t kSilentMs = 8000;
  static constexpr int64_t kAgainMs = 120000;  // the dump holds the threads up for seconds

  void drew() { swaps_.fetch_add(1, std::memory_order_relaxed); }

  // A finger came down (calls one at a time). Whether to have the threads written now.
  bool touched(int64_t now_ms) {
    const uint64_t swaps = swaps_.load(std::memory_order_relaxed);
    if (!count_ || swaps != seen_) seen_ = swaps, first_ms_ = now_ms, count_ = 0;
    if (++count_ < kTouches || now_ms - first_ms_ < kSilentMs) return false;
    if (said_ && now_ms - said_ms_ < kAgainMs) return false;
    said_ = true, said_ms_ = now_ms;
    return true;
  }

 private:
  std::atomic<uint64_t> swaps_{0};
  uint64_t seen_ = 0;
  int64_t first_ms_ = 0, said_ms_ = 0;
  uint32_t count_ = 0;
  bool said_ = false;
};

}  // namespace idroid
