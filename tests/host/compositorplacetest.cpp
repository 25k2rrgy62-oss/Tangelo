// SPDX-License-Identifier: GPL-3.0-or-later

// Host test of the compositor thread's CPUs and niceness (kernel/compositor_place.h).
//   scripts/test-host.sh
#include <stdio.h>

#include "../../kernel/compositor_place.h"

namespace cp = idroid::compositor_place;

namespace {
int failures, nice_now, sets;
cpu_set_t cpus;
void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  failures += !ok;
}
cpu_set_t range(int from, int to) {
  cpu_set_t s;
  CPU_ZERO(&s);
  for (int c = from; c <= to; ++c) CPU_SET(c, &s);
  return s;
}
bool on(int from, int to) {
  const cpu_set_t s = range(from, to);
  return CPU_EQUAL(&cpus, &s);
}
}  // namespace

int main() {
  cp::seams.get_nice = [] { return nice_now; };
  cp::seams.set_nice = [](int n) { return ++sets, nice_now = n, 0; };
  cp::seams.get_cpus = [](cpu_set_t* s) { return *s = cpus, 0; };
  cp::seams.set_cpus = [](const cpu_set_t* s) { return ++sets, cpus = *s, 0; };
  const cpu_set_t fast = range(4, 7);
  cpus = range(0, 7);
  nice_now = -4;
  cp::keep(fast, 1000);
  check(nice_now == cp::kNice && on(4, 7), "the first swap puts the thread first, on the fast CPUs");
  sets = 0;
  cp::keep(fast, 1001);
  cp::keep(fast, 2000);
  check(sets == 0, "nothing is set again while both stay");
  {
    cp::CloneGuard guard;
    check(on(0, 7), "a new thread gets every CPU");
  }
  check(on(4, 7), "and its maker is back on the fast ones");
  nice_now = -4;
  cp::keep(fast, 2100);
  check(nice_now == -4, "another niceness is not looked for at every swap");
  cp::keep(fast, 2300);
  check(nice_now == cp::kNice, "but soon");
  cpus = range(0, 3);
  cp::keep(fast, 3000);
  check(on(0, 3), "with none of the fast CPUs allowed, it stays where Android has it");
  cpus = range(0, 7);
  cp::keep(fast, 4000);
  check(on(4, 7), "and is placed again once they are");
  {
    cp::CloneGuard guard;
    guard.after_fork(true);
  }
  check(on(0, 7) && !cp::t_state.placed, "a child keeps every CPU");
  cp::t_state = {};
  cpus = range(0, 7);
  cp::keep(range(6, 7), 5000);
  check(on(0, 7), "two fast CPUs are left to the scheduler");
  cp::t_state = {};
  cp::keep(range(0, 7), 6000);
  check(on(0, 7) && !cp::t_state.placed, "CPUs all alike need no placement");
  cp::g_on = false;
  cp::t_state = {};
  nice_now = -4;
  cp::keep(fast, 7000);
  check(nice_now == -4 && on(0, 7), "--no-compositor-first leaves both");
  printf(failures ? "FAILED\n" : "done\n");
  return failures != 0;
}
