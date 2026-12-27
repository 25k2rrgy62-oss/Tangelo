# SPDX-License-Identifier: GPL-3.0-or-later
"""gpu-host's own let-go, keep and release of surface blocks, against a device made up here."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / 'gpu/host/gpu-host.cpp').read_text()


def between(source, start, end):
    at = source.index(start)
    return source[at:source.index(end, at)]


PREAMBLE = r"""
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <pthread.h>
#include <random>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include "gpu/host/idle_surfaces.hpp"
#include "gpu/host/surface_writes.hpp"
using idroid::IdleSurfaces;
using idroid::SurfaceWrites;
#define VERBOSE(...) ((void)0)
#define say(...) ((void)0)
#define CHECK(x) do { if (!(x)) { printf("failed: %s\n", #x); fflush(stdout); _exit(1); } } while (0)
#ifndef KEEP
#define KEEP true
#endif
bool g_idle_surfaces = KEEP;
constexpr int32_t kIOReturnSuccess = 0, kIOReturnBadArgument = 1;
constexpr uint32_t RGFX_CMD_BLOCK_RELEASE = 1, RGFX_CMD_BLOCK_SHARE = 2, RGFX_CMD_BLOCK_UNSHARE = 3;
constexpr uint32_t RGFX_EVT_COMPLETE = 1, RGFX_STATUS_OK = 0, RGFX_STATUS_REFUSED = 1;
constexpr uint32_t RGFX_BLOCK_RELEASE_NO_CLIENT = 1, RGFX_BLOCK_RELEASE_UNHELD = 2;
constexpr uint64_t kSurfaceTotal = 64, kSurfaceTaken = 64, kSurfaceClientsAt = 12;
uint64_t record_now_ns() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t(t.tv_sec) * 1000000000 + t.tv_nsec) * 1000;  // a thousand times as fast
}
void store32(volatile uint8_t* p, uint32_t v) {
  __atomic_store_n(reinterpret_cast<volatile uint32_t*>(p), v, __ATOMIC_SEQ_CST);
}
uint32_t load32(volatile uint8_t* p) {
  return __atomic_load_n(reinterpret_cast<volatile uint32_t*>(p), __ATOMIC_SEQ_CST);
}
struct Header { uint32_t type; };
struct RgfxBlockGrant { Header header; uint32_t context; uint64_t offset, size; };
struct RgfxBlockRelease { Header header; uint32_t context, flags; uint64_t offset, size; };
struct Client { uint64_t id; uint32_t context; };
template <typename T> const T& bytes_of(const T& t) { return t; }
uint32_t status_of(const std::vector<uint8_t>& reply) { return reply.at(0); }
"""

# The device: who holds each block, whether its picture is newer than iOS's pages, and whether
# iOS still has a reference to the surface.
HOST = r"""
struct Host {
  static constexpr int kSurfaces = 40, kContexts = 6;
  alignas(8) uint8_t region_[kSurfaces * 64] = {};
  std::mutex surface_lock_, post_lock_, device_lock_;
  std::condition_variable surface_changed_, idle_changed_;
  size_t surface_retire_waiters_ = 0;
  std::map<uint32_t, SurfaceBlock> surfaces_;
  std::unordered_map<uint64_t, SurfaceBlock*> surfaces_by_offset_;
  SurfaceWrites surface_writes_;
  IdleSurfaces idle_;
  uint64_t idle_kept_ = 0, idle_again_ = 0, idle_aged_ = 0, idle_uncopied_ = 0, idle_uncopied_bytes_ = 0;
  struct Device { std::map<uint32_t, int> holders; bool made = false, newer = false, live = true; } device_[kSurfaces];
  bool open_[kContexts] = {};
  std::map<uint64_t, uint8_t> answers_;
  uint64_t seqno_ = 0;
  std::atomic<uint64_t> copied_{0}, uncopied_{0}, refused_{0};
  std::mt19937 random_{7};

  void post(const RgfxBlockGrant& m) {
    std::lock_guard<std::mutex> hold(device_lock_);
    auto& d = device_[m.offset / 64];
    CHECK(d.made && open_[m.context]);
    if (m.header.type == RGFX_CMD_BLOCK_SHARE) CHECK(d.holders[m.context]++ == 0);
    else CHECK(d.holders.erase(m.context) == 1);
  }
  uint64_t submit_control(const RgfxBlockRelease& m, uint32_t) {
    std::lock_guard<std::mutex> hold(device_lock_);
    auto& d = device_[m.offset / 64];
    CHECK(d.made && "released once");
    CHECK(m.context < kContexts && open_[m.context] && "a release names a context whose number is still its own");
    d.holders.erase(m.context);
    CHECK(d.holders.empty() && "nobody holds what is released");
    const bool refuse = random_() % 32 == 0;
    answers_[++seqno_] = refuse ? RGFX_STATUS_REFUSED : RGFX_STATUS_OK;
    if (refuse) { ++refused_; return seqno_; }
    const bool unheld = (m.flags & RGFX_BLOCK_RELEASE_UNHELD) && !load32(region_ + m.offset + kSurfaceClientsAt);
    CHECK(!(unheld && d.live) && "only a surface iOS is done with loses its picture");
    if (d.newer) ++(unheld ? uncopied_ : copied_);
    d.newer = d.made = false;
    return seqno_;
  }
  template <typename Gone>
  int32_t await_control(uint64_t seqno, std::vector<uint8_t>* reply, const std::atomic<bool>*, Gone gone) {
    if (seqno % 8 == 0) std::this_thread::sleep_for(std::chrono::microseconds(50));
    gone();
    std::lock_guard<std::mutex> hold(device_lock_);
    reply->push_back(answers_.at(seqno));
    answers_.erase(seqno);
    return 0;
  }
  bool present_none(const char*, uint64_t) { return true; }
  void reclaim_block(uint64_t, uint64_t) {}

  // surface_block's part, its SURFACE_PAGES answered at once.
  void ask(Client& c, uint32_t surface) {
    std::unique_lock<std::mutex> hold(surface_lock_);
    for (;;) {
      auto it = surfaces_.find(surface);
      if (it == surfaces_.end() || !it->second.releasing) break;
      surface_changed_.wait(hold);
    }
    const uint64_t offset = surface * 64;
    SurfaceBlock& b = surfaces_[surface];
    if (b.making) {
      b.surface = surface, b.offset = offset, b.size = 64, b.length = 12 << 20, b.making = false;
      surfaces_by_offset_.emplace(offset, &b);
      std::lock_guard<std::mutex> device(device_lock_);
      CHECK(!device_[surface].made);
      device_[surface].made = true;
    }
    if (idle_.forget(surface)) ++idle_again_;
    if (b.holds[c.id]++ == 0) {
      RgfxBlockGrant share = {};
      share.header.type = RGFX_CMD_BLOCK_SHARE;
      share.context = c.context, share.offset = offset;
      post(share);
      store32(region_ + offset + kSurfaceClientsAt, uint32_t(b.holds.size()));
    }
    b.written = true;
    std::lock_guard<std::mutex> device(device_lock_);
    device_[surface].newer = true;
  }
  // iOS's last reference goes; true once no block names the pages.
  bool drop_reference(uint32_t surface) {
    { std::lock_guard<std::mutex> device(device_lock_); device_[surface].live = false; }
    std::lock_guard<std::mutex> hold(surface_lock_);
    return !surface_unreferenced(surface);
  }
  bool named(uint32_t surface) {
    std::lock_guard<std::mutex> hold(surface_lock_);
    return surface_unreferenced(surface);
  }
"""
TESTS = r"""
};
int main() {
  Host& h = *new Host;
  if (g_idle_surfaces) std::thread([&] { h.idle_loop(); }).detach();
  std::mutex use[Host::kSurfaces];  // the kernel's word on a surface's references, against its uses
  std::vector<std::thread> processes;
  for (uint32_t p = 0; p < Host::kContexts; ++p)
    processes.emplace_back([&, p] {
      std::mt19937 random(p + 1);
      std::vector<uint32_t> waiting;
      for (int life = 0; life < 40; ++life) {
        Client c{uint64_t(life) * 100 + p + 1, p};
        { std::lock_guard<std::mutex> device(h.device_lock_); h.open_[p] = true; }
        for (size_t i = 0; i < waiting.size();) {
          const uint32_t surface = waiting[i];
          if (h.named(surface)) { ++i; continue; }
          { std::lock_guard<std::mutex> device(h.device_lock_); h.device_[surface].live = true; }
          use[surface].unlock();
          waiting.erase(waiting.begin() + i);
        }
        std::map<uint32_t, int> mine;
        for (int i = 0; i < 500; ++i) {
          const uint32_t surface = random() % Host::kSurfaces;
          if (mine[surface] && random() % 3) {
            --mine[surface];
            CHECK(h.surface_let_go(c, surface * 64) == kIOReturnSuccess);
            if (random() % 2 == 0 && use[surface].try_lock()) {
              // Its references go once its last holder has, as a scroll's surfaces.
              bool held;
              { std::lock_guard<std::mutex> hold(h.surface_lock_);
                auto it = h.surfaces_.find(surface);
                held = it != h.surfaces_.end() && !it->second.holds.empty(); }
              if (!held && !h.drop_reference(surface)) {
                for (int polls = 0; h.named(surface) && polls < 400; ++polls)
                  std::this_thread::sleep_for(std::chrono::microseconds(100));
              }
              bool still = !held && h.named(surface);
              if (!held && !still) {  // its number is a new surface's
                std::lock_guard<std::mutex> device(h.device_lock_);
                h.device_[surface].live = true;
              }
              if (held || !still) use[surface].unlock();
              else waiting.push_back(surface);  // the device refused it: until a context's close
            }
          } else if (use[surface].try_lock()) {
            h.ask(c, surface);
            ++mine[surface];
            use[surface].unlock();
          }
        }
        h.surface_let_go_all(c);
        h.surfaces_release_unheld(c);
        std::lock_guard<std::mutex> device(h.device_lock_);
        h.open_[p] = false;
      }
      for (uint32_t surface : waiting) use[surface].unlock();
    });
  for (auto& t : processes) t.join();
  std::lock_guard<std::mutex> hold(h.surface_lock_);
  for (auto& [id, b] : h.surfaces_) CHECK(b.holds.empty() && !b.releasing);
  printf("%llu kept, %llu again, %llu copied, %llu uncopied, %llu refused\n", (unsigned long long)h.idle_kept_,
         (unsigned long long)h.idle_again_, (unsigned long long)h.copied_, (unsigned long long)h.uncopied_,
         (unsigned long long)h.refused_);
  if (g_idle_surfaces) CHECK(h.idle_again_ && h.uncopied_ && h.copied_ && h.refused_);
  fflush(stdout);
  _exit(0);
}
"""


class IdleSurfacesTest(unittest.TestCase):
    def run_harness(self, source, *flags):
        code = (PREAMBLE + between(source, 'struct SurfaceBlock {', "// A shared event's port")
                + HOST + between(source, "  // The kext's selector 8: the client lets go",
                                 "  // A CPU's lock of a surface (IOSurface's lock")
                + TESTS)
        with tempfile.TemporaryDirectory() as temporary:
            binary = str(Path(temporary) / 'idle-surfaces')
            subprocess.run([os.environ.get('CXX', 'c++'), '-x', 'c++', '-std=c++17', '-O1', '-g',
                            '-UNDEBUG', '-pthread', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-parameter', *flags, '-I', str(ROOT), '-', '-o', binary],
                           input=code, text=True, check=True, timeout=90)
            return subprocess.run([binary], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, timeout=60)

    def test_many_processes(self):
        result = self.run_harness(SOURCE, *os.environ.get('IDLE_SURFACES_CXXFLAGS', '').split())
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_switched_off(self):
        result = self.run_harness(SOURCE, '-DKEEP=false')
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn(' 0 kept, 0 again', ' ' + result.stdout)

    def test_a_picture_still_wanted_is_not_dropped(self):
        old = 'if (!g_idle_surfaces || !b.unreferenced) return 0;'
        self.assertEqual(SOURCE.count(old), 1)
        result = self.run_harness(SOURCE.replace(old, 'if (!g_idle_surfaces) return 0;'))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('only a surface iOS is done with', result.stdout)


if __name__ == '__main__':
    unittest.main()
