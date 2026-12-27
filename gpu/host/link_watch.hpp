// SPDX-License-Identifier: GPL-3.0-or-later

// What the log says of the way iOS's processes reach the device: the one-way calls, the ring in
// shared memory (kernel/gpu_shm_rpc.h) and the sockets beside it. A call that does not come back
// freezes an app, or all of iOS, and leaves nothing in a log that only ends, nor does a one-way
// call that is refused: its caller never hears of it. So each connection notes the call it is in,
// and a thread looks at them once a second:
//  - a call that has run kStuckMs, with the frames of the thread it is in;
//  - a ring with requests its thread sleeps on (a wake that was lost): it is woken;
//  - a ring whose records make no sense;
//  - the refusals, the first of each kind and then their count;
//  - once a minute, how many calls went which way and how long the longest took.
// Lines start with "link watch:". Where the ring itself failed twice, processes opened from then
// on are offered sockets alone, as before there was a ring.
#pragma once
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "../../kernel/gpu_shm_rpc.h"

class LinkWatch {
 public:
  using Say = void (*)(const char* fmt, ...);
  using Dump = void (*)(int tid);
  static constexpr uint64_t kStuckMs = 2000;
  static constexpr unsigned kFaultsMost = 2;

  // A connection's thread, from its first call to its end.
  class Conn {
   public:
    explicit Conn(LinkWatch& watch) : watch_(watch) {}
    ~Conn() {
      if (known_) watch_.leave(this);
    }
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    void begin(const std::string& client, uint32_t op, uint32_t selector) {
      if (!known_) {
        name_ = client;
        tid_ = static_cast<int>(syscall(SYS_gettid));
        known_ = true;
        watch_.join(this);
      }
      op_.store(op, std::memory_order_relaxed);
      selector_.store(selector, std::memory_order_relaxed);
      since_.store(idroid::gpulink::shm_rpc_now_ns(), std::memory_order_release);
    }

    void end(int32_t result) {
      const uint64_t took = idroid::gpulink::shm_rpc_now_ns() - since_.exchange(0, std::memory_order_acq_rel);
      watch_.ended(*this, took, result);
    }

    // The connection is served from `rpc` from now on, or no longer (null).
    void ring(idroid::gpulink::ShmRpc* rpc) { watch_.set_ring(this, rpc); }

   private:
    friend class LinkWatch;
    LinkWatch& watch_;
    bool known_ = false;
    std::string name_;
    int tid_ = 0;
    std::atomic<uint64_t> since_{0};  // when its call began, 0 between calls
    std::atomic<uint32_t> op_{0}, selector_{0};
    std::atomic<bool> by_ring_{false};
    // The looking thread's, under lock_.
    idroid::gpulink::ShmRpc* rpc_ = nullptr;
    uint64_t told_ = 0;  // the `since_` of the call already told of
    uint32_t left_at_ = 0;
    bool left_ = false;  // requests lay unread at `left_at_` a look ago
  };

  LinkWatch(Say say, Dump dump) : say_(say), dump_(dump) {}
  ~LinkWatch() {
    {
      std::lock_guard<std::mutex> hold(lock_);
      stop_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
  }

  // Whether a process opened now may use the ring and the one-way calls.
  bool sound() const { return faults_.load(std::memory_order_relaxed) < kFaultsMost; }

  // The records of `conn`'s ring make no sense: its connection ends.
  void broken(const Conn& conn, const char* what, uint32_t sent, uint32_t read) {
    say_("link watch: %s's ring is broken: %s (sent %u, read %u); its connection ends", conn.name_.c_str(), what,
         sent, read);
    fault();
  }

  // The calls in progress and the counts, now: for an iOS that hangs.
  void tell() {
    std::lock_guard<std::mutex> hold(lock_);
    const uint64_t now = idroid::gpulink::shm_rpc_now_ns();
    for (const Conn* c : conns_) {
      const uint64_t since = c->since_.load(std::memory_order_acquire);
      if (since)
        say_("link watch: %s is in call %u selector %#x since %llu ms, by %s, thread %d", c->name_.c_str(),
             c->op_.load(), c->selector_.load(), number((now - std::min(now, since)) / 1000000),
             c->by_ring_ ? "ring" : "socket", c->tid_);
      if (c->rpc_ && c->rpc_->req_prod.load() != c->rpc_->req_cons.load())
        say_("link watch: %s's ring has requests unread: sent %u, read %u, its thread %s", c->name_.c_str(),
             c->rpc_->req_prod.load(), c->rpc_->req_cons.load(), c->rpc_->host_sleeping.load() ? "asleep" : "awake");
    }
    counts_locked();
  }

  // One look, `now` on CLOCK_MONOTONIC (the thread's, and a test's).
  void look(uint64_t now) {
    std::vector<int> stuck;
    {
      std::lock_guard<std::mutex> hold(lock_);
      for (Conn* c : conns_) look_locked(*c, now, &stuck);
      if (!counted_at_) counted_at_ = now;
      if (now - counted_at_ >= 60000000000ull) {
        counted_at_ = now;
        counts_locked();
      }
    }
    for (const int tid : stuck) dump_(tid);
  }

 private:
  static unsigned long long number(uint64_t n) { return static_cast<unsigned long long>(n); }

  // The calls that wait for as long as it takes: for completions, answers, another's event.
  static bool waits(uint32_t op, uint32_t selector) {
    using namespace idroid::gpulink;
    if (op != kMethod && op != kMethodNoReply) return true;
    return selector == 0x107 || selector == 7;
  }

  void join(Conn* c) {
    std::lock_guard<std::mutex> hold(lock_);
    conns_.push_back(c);
    if (!thread_.joinable() && !stop_) thread_ = std::thread([this] { run(); });
    changed_.notify_all();
  }

  void leave(Conn* c) {
    std::lock_guard<std::mutex> hold(lock_);
    conns_.erase(std::remove(conns_.begin(), conns_.end(), c), conns_.end());
  }

  void set_ring(Conn* c, idroid::gpulink::ShmRpc* rpc) {
    std::lock_guard<std::mutex> hold(lock_);
    c->rpc_ = rpc;
    c->left_ = false;
    c->by_ring_ = rpc != nullptr;
    if (rpc) ++rings_;
  }

  void ended(const Conn& c, uint64_t took, int32_t result) {
    const uint32_t op = c.op_.load(std::memory_order_relaxed), selector = c.selector_.load(std::memory_order_relaxed);
    const bool ring = c.by_ring_.load(std::memory_order_relaxed);
    const bool one_way = op == idroid::gpulink::kMethodNoReply;
    (one_way ? one_ways_ : ring ? by_ring_ : by_socket_).fetch_add(1, std::memory_order_relaxed);
    if (ring && took > longest_.load(std::memory_order_relaxed)) {
      longest_.store(took, std::memory_order_relaxed);
      longest_selector_.store(selector, std::memory_order_relaxed);
    }
    if (took >= kStuckMs * 1000000 && !waits(op, selector))
      say_("link watch: %s's call %u selector %#x came back after %llu ms", c.name_.c_str(), op, selector,
           number(took / 1000000));
    if (!result) return;
    std::lock_guard<std::mutex> hold(lock_);
    ++refused_;
    if (refusals_.size() >= kKinds && !refusals_.count({op, selector, result})) return;
    if (++refusals_[{op, selector, result}] <= 2)
      say_("link watch: %s's %s selector %#x was refused: %#x", c.name_.c_str(), one_way ? "one-way call" : "call",
           selector, static_cast<unsigned>(result));
  }

  void look_locked(Conn& c, uint64_t now, std::vector<int>* stuck) {
    const uint64_t since = c.since_.load(std::memory_order_acquire);
    if (since) {
      c.left_ = false;
      const uint32_t op = c.op_.load(std::memory_order_relaxed), selector = c.selector_.load(std::memory_order_relaxed);
      if (now < since || now - since < kStuckMs * 1000000 || c.told_ == since || waits(op, selector)) return;
      c.told_ = since;
      ++stuck_;
      say_("link watch: %s's call %u selector %#x has not come back for %llu ms, by %s; its thread %d follows",
           c.name_.c_str(), op, selector, number((now - since) / 1000000), c.by_ring_ ? "ring" : "socket", c.tid_);
      stuck->push_back(c.tid_);
      return;
    }
    if (!c.rpc_) return;
    const uint32_t read = c.rpc_->req_cons.load(std::memory_order_seq_cst);
    if (c.rpc_->req_prod.load(std::memory_order_seq_cst) == read) {
      c.left_ = false;
      return;
    }
    if (c.left_ && c.left_at_ == read) {
      say_("link watch: %s's ring had requests unread for a second (sent %u, read %u, its thread %s): woken",
           c.name_.c_str(), c.rpc_->req_prod.load(), read, c.rpc_->host_sleeping.load() ? "asleep" : "awake");
      c.left_ = false;
      fault();
      idroid::gpulink::shm_rpc_wake_host(c.rpc_);
      return;
    }
    c.left_ = true;
    c.left_at_ = read;
  }

  void fault() {
    if (faults_.fetch_add(1) + 1 == kFaultsMost)
      say_("link watch: the ring failed %u times: processes opened from now on use sockets alone", kFaultsMost);
  }

  void counts_locked() {
    const uint64_t ring = by_ring_.load(), one_way = one_ways_.load(), socket = by_socket_.load();
    if (ring + one_way + socket == said_) return;
    said_ = ring + one_way + socket;
    say_("link watch: %llu calls one-way, %llu by ring, %llu by socket; %llu rings made, the longest call by ring "
         "%.1f ms (selector %#x); %u stuck, %u ring faults, %llu refused",
         number(one_way), number(ring), number(socket), number(rings_), longest_.load() / 1e6, longest_selector_.load(),
         stuck_, faults_.load(), number(refused_));
    longest_ = 0;
    std::string text;
    for (const auto& [what, count] : refusals_) {
      char part[64];
      snprintf(part, sizeof part, " %u/%#x %#x x%llu", std::get<0>(what), std::get<1>(what),
               static_cast<unsigned>(std::get<2>(what)), number(count));
      if (text.size() + sizeof part > 400) break;
      text += part;
    }
    if (!text.empty()) say_("link watch: refused, call/selector result:%s", text.c_str());
  }

  void run() {
    pthread_setname_np(pthread_self(), "link-watch");
    std::unique_lock<std::mutex> hold(lock_);
    while (!stop_) {
      if (conns_.empty()) {
        changed_.wait(hold, [this] { return stop_ || !conns_.empty(); });
        continue;
      }
      if (changed_.wait_for(hold, std::chrono::seconds(1), [this] { return stop_; })) return;
      hold.unlock();
      look(idroid::gpulink::shm_rpc_now_ns());
      hold.lock();
    }
  }

  static constexpr size_t kKinds = 64;
  const Say say_;
  const Dump dump_;
  std::atomic<uint64_t> one_ways_{0}, by_ring_{0}, by_socket_{0}, longest_{0};
  std::atomic<uint32_t> longest_selector_{0};
  std::atomic<unsigned> faults_{0};
  std::mutex lock_;  // all below, and what a Conn has of the looking thread's
  std::condition_variable changed_;
  std::thread thread_;
  bool stop_ = false;
  std::vector<Conn*> conns_;
  std::map<std::tuple<uint32_t, uint32_t, int32_t>, uint64_t> refusals_;
  uint64_t refused_ = 0, rings_ = 0, said_ = 0, counted_at_ = 0;
  unsigned stuck_ = 0;
};
