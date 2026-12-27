// SPDX-License-Identifier: GPL-3.0-or-later

// Display request ledger. CLOCK_MONOTONIC stamps; zero means an absent stage. --trace-frames
// logs every request, and without it only the slow ones are (SlowFrames), a few a second.
#pragma once
#include <cstdint>
#include <cstdio>

#include "thread_times.hpp"

class FrameTrace {
 public:
  enum Stage { Start, Ready, Locked, Posted, Notified, Returned, End, Count };
  using Now = uint64_t (*)();
  using Say = void (*)(const char*, ...);

  FrameTrace(Say say, Now now, const char* op, uint32_t surface, uint64_t swap_ns,
             uint64_t wait_name = 0, uint64_t wait_value = 0,
             uint64_t release_name = 0, uint64_t release_value = 0)
      : say_(say), now_(now), op_(op), surface_(surface), swap_ns_(swap_ns),
        wait_name_(wait_name), wait_value_(wait_value),
        release_name_(release_name), release_value_(release_value) {
    mark(Start);
  }

  void mark(Stage stage) { stamps_[stage] = now_(); }

  // From the frame's swap, where it is known, to `End` or now.
  uint64_t took() const {
    const uint64_t from = swap_ns_ && swap_ns_ < stamps_[Start] ? swap_ns_ : stamps_[Start];
    return (stamps_[End] ? stamps_[End] : now_()) - from;
  }

  // The GPU's part since the frame before (gpu_work.hpp): how long it was busy, and its longest
  // command buffer's start and end on the stamps' clock.
  void gpu(uint64_t busy_ns, uint64_t start_ns, uint64_t end_ns, const char* name) {
    gpu_busy_ns_ = busy_ns, gpu_start_ns_ = start_ns, gpu_end_ns_ = end_ns;
    snprintf(gpu_name_, sizeof gpu_name_, "%s", name);
  }

  void finish(uint64_t result) {
    if (!stamps_[End]) mark(End);
    say_("frame: op=%s surface=%u swap_ns=%llu wait=%llu:%llu release=%llu:%llu "
         "seq=%llu state=%s result=%#llx ns=%llu,%llu,%llu,%llu,%llu,%llu,%llu "
         "gpu=%llu longest=%llu,%llu %s",
         op_, surface_, number(swap_ns_), number(wait_name_), number(wait_value_),
         number(release_name_), number(release_value_), number(seqno), state, number(result),
         number(stamps_[Start]), number(stamps_[Ready]), number(stamps_[Locked]),
         number(stamps_[Posted]), number(stamps_[Notified]), number(stamps_[Returned]), number(stamps_[End]),
         number(gpu_busy_ns_), number(gpu_start_ns_), number(gpu_end_ns_), gpu_name_[0] ? gpu_name_ : "-");
  }

  uint64_t seqno = 0;  // control-ring present sequence; surface IDs can be reused
  ThreadTimes stalled;  // this process's threads once the frame had waited long, empty where it did not
  const char* state = "none";  // none, pending (timed out), drawn, refused

 private:
  static unsigned long long number(uint64_t n) { return static_cast<unsigned long long>(n); }
  Say say_;
  Now now_;
  uint64_t gpu_busy_ns_ = 0, gpu_start_ns_ = 0, gpu_end_ns_ = 0;
  char gpu_name_[32] = {};
  const char* op_;
  uint32_t surface_;
  uint64_t swap_ns_, wait_name_, wait_value_, release_name_, release_value_;
  uint64_t stamps_[Count]{};
};

// Which requests' lines a log without --trace-frames has: those of eight frames at 120 Hz or
// more, the first kMost of each second. One connection's thread alone uses one.
class SlowFrames {
 public:
  static constexpr uint64_t kSlowNs = 66000000, kSecondNs = 1000000000;
  static constexpr unsigned kMost = 4;

  bool logs(uint64_t took_ns, uint64_t now_ns) {
    if (took_ns < kSlowNs) return false;
    if (now_ns - since_ >= kSecondNs) since_ = now_ns, count_ = 0;
    return ++count_ <= kMost;
  }

 private:
  uint64_t since_ = 0;
  unsigned count_ = 0;
};

// The two stages a present request shares with the display's clear (surface 0):
// the present mutex is taken, then the present is posted to the control ring.
// Host::present and Host::present_none record them here, so both paths stamp the
// same stages in the same order.
class PresentStage {
 public:
  explicit PresentStage(FrameTrace* frame) : frame_(frame) {}

  void locked() {
    if (frame_) frame_->mark(FrameTrace::Locked);
  }

  uint64_t posted(uint64_t seqno) {
    if (frame_) {
      frame_->seqno = seqno;
      frame_->mark(FrameTrace::Posted);
    }
    return seqno;
  }

 private:
  FrameTrace* frame_;
};
