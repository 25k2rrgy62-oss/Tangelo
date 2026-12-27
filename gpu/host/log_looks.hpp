// SPDX-License-Identifier: GPL-3.0-or-later

// The log's looks at what threads did (thread_times.hpp), on a thread of their own. A look reads
// two files of /proc a thread, a millisecond or more for this process's: taken by the thread that
// presents, as they were, each held up the frame the log was to tell of or the next one. This
// thread gives way to all others, and those that carry a frame only leave it word.
#pragma once
#include <pthread.h>
#include <sys/resource.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "thread_times.hpp"

class LogLooks {
 public:
  using Say = void (*)(const char* fmt, ...);
  using Dump = void (*)(int tid);

  // `dump` writes the frames of a thread to the log.
  LogLooks(Say say, Dump dump) : say_(say), dump_(dump) {}
  ~LogLooks() {
    {
      std::lock_guard<std::mutex> hold(lock_);
      stop_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
  }
  LogLooks(const LogLooks&) = delete;
  LogLooks& operator=(const LogLooks&) = delete;

  // A second is over: say what iOS's threads and the host's did in it.
  void second(const std::vector<int32_t>& guests, const std::vector<int32_t>& own) {
    std::lock_guard<std::mutex> hold(lock_);
    guests_ = guests;
    own_ = own;
    second_ = true;
    wake_locked();
  }

  // A frame has waited `waited_ms`: watch what this process's threads do until it ends. Returns
  // what to end it by, 0 where one is watched already.
  uint64_t stalled(int waited_ms) {
    std::lock_guard<std::mutex> hold(lock_);
    if (watched_) return 0;
    waited_ms_ = waited_ms;
    stall_over_ = false;
    watched_ = ++stalls_;
    wake_locked();
    return watched_;
  }

  // The frame's picture is there, or was given up: its busiest thread is not asked after now.
  void answered(uint64_t stall) {
    std::lock_guard<std::mutex> hold(lock_);
    if (!stall || stall != watched_) return;
    stall_over_ = true;
    changed_.notify_all();
  }

  // The frame, `seqno`, is over: say what the threads did, where `log`.
  void ended(uint64_t stall, uint64_t seqno, bool log) {
    std::lock_guard<std::mutex> hold(lock_);
    if (!stall || stall != watched_) return;
    stall_over_ = true;
    ended_ = true;
    seqno_ = seqno;
    log_ = log;
    changed_.notify_all();
  }

 private:
  static constexpr int kDumps = 3, kDumpMs = 12, kDumpsMost = 300;

  void wake_locked() {
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    changed_.notify_all();
  }

  void run() {
    pthread_setname_np(pthread_self(), "log-looks");
    setpriority(PRIO_PROCESS, 0, 10);  // Linux: this thread's alone
    std::unique_lock<std::mutex> hold(lock_);
    while (!stop_) {
      if (watched_) {
        watch(hold);
      } else if (second_) {
        tell_second(hold);
      } else {
        changed_.wait(hold, [this] { return stop_ || second_ || watched_; });
      }
    }
  }

  void tell_second(std::unique_lock<std::mutex>& hold) {
    second_ = false;
    const std::vector<int32_t> guests = guests_, own = own_;
    hold.unlock();
    tell("iOS's threads", guests, &guests_look_);
    tell("the host's threads", own, &own_look_);
    hold.lock();
  }

  void tell(const char* whose, const std::vector<int32_t>& tids, ThreadTimes* last) {
    ThreadTimes look;
    look.look(tids);
    if (!last->empty() && !look.empty()) say_("%s: %s", whose, look.since(*last).c_str());
    *last = std::move(look);
  }

  void watch(std::unique_lock<std::mutex>& hold) {
    hold.unlock();
    ThreadTimes first;
    first.look();
    ThreadTimes before = first;
    hold.lock();
    // Where the graphics library's busiest thread is while the frame waits on: what the frame is
    // held by where a thread here runs all through it. A few to a stall, and to a session.
    for (int i = 0; i < kDumps && dumps_ < kDumpsMost && !over_within(hold); ++i) {
      hold.unlock();
      ThreadTimes now;
      now.look();
      const int tid = now.busiest(before, kDumpMs * 1000000ull / 2);
      if (tid) dump_(tid);
      before = std::move(now);
      hold.lock();
      if (tid) ++dumps_;
    }
    changed_.wait(hold, [this] { return stop_ || ended_; });
    const bool log = ended_ && log_;
    const uint64_t seqno = seqno_;
    const int waited_ms = waited_ms_;
    ended_ = false;
    watched_ = 0;
    if (!log) return;
    hold.unlock();
    ThreadTimes last;
    last.look();
    say_("frame: seq=%llu stalled, since %d ms into its wait: %s", static_cast<unsigned long long>(seqno), waited_ms,
         last.since(first).c_str());
    hold.lock();
  }

  bool over_within(std::unique_lock<std::mutex>& hold) {
    return changed_.wait_for(hold, std::chrono::milliseconds(kDumpMs), [this] { return stop_ || stall_over_; });
  }

  const Say say_;
  const Dump dump_;
  std::mutex lock_;  // all below, but the two looks: this thread's
  std::condition_variable changed_;
  std::thread thread_;
  bool stop_ = false, second_ = false;
  std::vector<int32_t> guests_, own_;
  uint64_t watched_ = 0, stalls_ = 0;  // the stall watched (0: none), and how many there were
  bool stall_over_ = false, ended_ = false, log_ = false;
  uint64_t seqno_ = 0;
  int waited_ms_ = 0;
  int dumps_ = 0;
  ThreadTimes guests_look_, own_look_;
};
