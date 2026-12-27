// SPDX-License-Identifier: GPL-3.0-or-later

// The CPU for the compositor's thread, the one of backboardd that draws and gives every frame.
// iOS runs it ahead of all apps. Here it had an app thread's niceness, behind the GPU host's
// frame threads, which are held to the fast CPUs: on a Poco X6 Pro it waited for a CPU 220 ms of
// each second beside the 270 ms it ran, and one time in five was last on a slow CPU. It now goes
// before those threads (kNice), on the fast CPUs, for as long as it gives swaps.
#pragma once

#include <errno.h>
#include <sched.h>
#include <stdint.h>
#include <sys/resource.h>

namespace idroid::compositor_place {

inline bool g_on = true;           // --no-compositor-first: off
constexpr int kNice = -10;         // the GPU host's frame threads have -8 (gpu/host/gpu_perf.hpp)
constexpr int kFewestCpus = 3;     // fewer fast CPUs than this are left to the scheduler
constexpr int64_t kLookMs = 250;   // how often another change (a QoS, a cpuset) is looked for

struct Seams {
  int (*get_nice)() = [] { return getpriority(PRIO_PROCESS, 0); };
  int (*set_nice)(int) = [](int nice) { return setpriority(PRIO_PROCESS, 0, nice); };
  int (*get_cpus)(cpu_set_t*) = [](cpu_set_t* cpus) { return sched_getaffinity(0, sizeof *cpus, cpus); };
  int (*set_cpus)(const cpu_set_t*) = [](const cpu_set_t* cpus) { return sched_setaffinity(0, sizeof *cpus, cpus); };
};
inline Seams seams;

struct State {
  bool placed = false;
  int64_t looked_ms = 0;
  cpu_set_t all, fast;  // what it had, and what it was given
};
inline thread_local State t_state;

// At each swap, on the thread that gives it. `fast` is empty where the CPUs are all alike.
inline void keep(const cpu_set_t& fast, int64_t now_ms) {
  State& s = t_state;
  if (!g_on || (s.looked_ms && now_ms - s.looked_ms < kLookMs)) return;
  s.looked_ms = now_ms;
  const int saved = errno;
  if (seams.get_nice() > kNice) (void)seams.set_nice(kNice);
  cpu_set_t now, want;
  if (seams.get_cpus(&now) == 0) {
    if (s.placed && !CPU_EQUAL(&now, &s.fast)) s.placed = false;  // Android gave it others since
    CPU_AND(&want, &now, &fast);
    if (!s.placed && CPU_COUNT(&want) >= kFewestCpus && !CPU_EQUAL(&want, &now) && seams.set_cpus(&want) == 0) {
      s.all = now;
      s.fast = want;
      s.placed = true;
    }
  }
  errno = saved;
}

// Around the making of a thread or a process, which has its maker's CPUs: it gets all of them.
class CloneGuard {
 public:
  CloneGuard() {
    if (t_state.placed && seams.set_cpus(&t_state.all) == 0) again_ = true;
  }
  ~CloneGuard() {
    if (again_) t_state.placed = seams.set_cpus(&t_state.fast) == 0;
  }
  CloneGuard(const CloneGuard&) = delete;
  CloneGuard& operator=(const CloneGuard&) = delete;
  void after_fork(bool child) {
    if (!child) return;
    again_ = false;
    t_state = {};
  }

 private:
  bool again_ = false;
};

}  // namespace idroid::compositor_place
