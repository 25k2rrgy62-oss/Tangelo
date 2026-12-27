// SPDX-License-Identifier: GPL-3.0-or-later
// When touches that nothing drawn answers have the threads written to the log (kernel/freeze_watch.h).
#include "../../kernel/freeze_watch.h"

#include <cstdio>

using idroid::FreezeWatch;

static int failures = 0;
static void check(bool ok, const char* what) {
  printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  failures += !ok;
}

int main() {
  {
    FreezeWatch w;
    int said = 0;
    for (int64_t t = 0; t < 60000; t += 500) said += w.touched(t), w.drew();
    check(said == 0, "touches that are answered say nothing");
  }
  {
    FreezeWatch w;
    int said = 0;
    for (int64_t t = 0; t < 7900; t += 100) said += w.touched(t);
    check(said == 0, "many quick touches are not a freeze yet");
    check(w.touched(8000), "nothing drawn for the whole time is one");
    check(!w.touched(8100) && !w.touched(100000), "it is said once");
    check(w.touched(8000 + FreezeWatch::kAgainMs), "and again where it goes on");
  }
  {
    FreezeWatch w;
    int said = 0;
    for (int i = 0; i < 5; ++i) said += w.touched(i * 5000);
    check(said == 0, "a few slow touches of something that does not answer are none");
  }
  {
    FreezeWatch w;
    for (int64_t t = 0; t < 7000; t += 500) w.touched(t);
    w.drew();
    check(!w.touched(9000), "a picture starts the count again");
    int said = 0;
    for (int64_t t = 9500; t < 17000; t += 500) said += w.touched(t);
    check(said == 0 && w.touched(17000), "from the first touch after it");
  }
  puts(failures ? "FAILED" : "all passed");
  return failures != 0;
}
