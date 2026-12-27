// SPDX-License-Identifier: GPL-3.0-or-later

// Display request failures must retain their identity without inventing later stages.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <sys/stat.h>

#include "../../gpu/host/frame_trace.hpp"
#include "../../gpu/host/gpu_work.hpp"
#include "../../gpu/host/log_looks.hpp"
#include "../../gpu/host/thread_times.hpp"
#include "../../kernel/gpu_link.h"

static uint64_t tick;
static std::vector<std::string> lines;
static int failures;
static uint64_t now() { return ++tick; }
static void say(const char* fmt, ...) {
  char line[512];
  va_list ap;
  va_start(ap, fmt);
  const int n = vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  if (n < 0 || n >= static_cast<int>(sizeof line)) ++failures;
  lines.emplace_back(line);
}
static void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

int main() {
  using Result = idroid::gpulink::SwapResult;
  struct Case { bool wait, present, copied, signal; Result result; const char* stamps; };
  const Case cases[] = {
      {false, true, true, true, Result::WaitFailed, "ns=1,2,0,0,0,0,3"},
      {true, false, true, true, Result::Panel, "ns=1,2,3,4,5,6,7"},
      {true, true, false, true, Result::Held, "ns=1,2,3,4,5,6,7"},
      {true, true, true, false, Result::Copied, "ns=1,2,3,4,5,6,7"},
      {true, true, true, true, Result::Released, "ns=1,2,3,4,5,6,7"},
  };
  for (const auto& c : cases) {
    tick = 0;
    lines.clear();
    FrameTrace trace(say, now, "swap", 42, 999, 17, 23, 18, 24);
    int signals = 0;
    const auto got = idroid::gpulink::run_swap(
        [&] { trace.mark(FrameTrace::Ready); return c.wait; },
        [&](uint64_t* copied) {
          PresentStage stage(&trace);
          stage.locked();
          stage.posted(123);
          trace.mark(FrameTrace::Notified);
          trace.state = !c.present ? "refused" : c.copied ? "drawn" : "pending";
          *copied = c.copied;
          trace.mark(FrameTrace::Returned);
          return c.present;
        },
        [&] { ++signals; return c.signal; });
    trace.finish(static_cast<uint64_t>(got));
    check(got == c.result, "ledger preserves swap result");
    check(signals == (c.wait && c.present && c.copied), "only copied pictures reach release");
    check(lines.size() == 1 && lines[0].find(c.stamps) != std::string::npos,
          "failed wait leaves all unvisited stages absent");
    check(lines[0].find("surface=42 swap_ns=999 wait=17:23 release=18:24") != std::string::npos,
          "request identity survives failures");
  }
  tick = 0;
  lines.clear();
  {
    FrameTrace refused(say, now, "present", 42, 999);
    refused.mark(FrameTrace::Ready);
    refused.mark(FrameTrace::Locked);
    refused.mark(FrameTrace::Returned);
    refused.finish(0xe00002c7);
    check(lines.back().find("seq=0 state=none result=0xe00002c7 ns=1,2,3,0,0,4,5") != std::string::npos,
          "early present refusal has no posted sequence or copy wait");
  }
  {
    tick = 0;
    lines.clear();
    FrameTrace clear(say, now, "present", 0, 0);
    clear.mark(FrameTrace::Ready);
    PresentStage stage(&clear);
    stage.locked();
    clear.mark(FrameTrace::Returned);
    clear.finish(0);
    check(lines.back().find("seq=0 state=none result=0 ns=1,2,3,0,0,4,5") != std::string::npos,
          "a clear with nothing shown records its lock and no post");
  }
  {
    tick = 0;
    lines.clear();
    FrameTrace clear(say, now, "present", 0, 0);
    clear.mark(FrameTrace::Ready);
    PresentStage stage(&clear);
    stage.locked();
    check(stage.posted(321) == 321, "a clear returns the posted present sequence");
    clear.mark(FrameTrace::Returned);
    clear.finish(0);
    check(lines.back().find("seq=321 state=none result=0 ns=1,2,3,4,0,5,6") != std::string::npos,
          "clearing the display records lock and post, with no copy wait");
    check(lines.back().find("wait=0:0 release=0:0") != std::string::npos,
          "a clear has no producer wait or release event");
  }
  {
    tick = 100;
    PresentStage stage(nullptr);
    stage.locked();
    stage.posted(9);
    check(tick == 100, "a present without --trace-frames reads no clock");
  }
  {
    tick = 1000;
    FrameTrace trace(say, now, "swap", 1, 990);
    trace.mark(FrameTrace::End);
    check(trace.took() == 12, "a frame's time counts from its swap");
    SlowFrames slow;
    const uint64_t second = SlowFrames::kSecondNs;
    check(!slow.logs(SlowFrames::kSlowNs - 1, 5 * second), "a quick frame is not logged");
    unsigned logged = 0;
    for (int i = 0; i < 100; ++i) logged += slow.logs(SlowFrames::kSlowNs, 5 * second + i);
    check(logged == SlowFrames::kMost, "a slow second logs its first slow frames");
    check(slow.logs(SlowFrames::kSlowNs, 6 * second), "the next second's are logged again");
  }
  {
    tick = UINT64_MAX - 16;
    FrameTrace trace(say, now, "present", UINT32_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX, UINT64_MAX);
    trace.seqno = UINT64_MAX;
    trace.gpu(UINT64_MAX, UINT64_MAX, UINT64_MAX, "a process whose name is longer than its field");
    for (int i = FrameTrace::Ready; i < FrameTrace::End; ++i)
      trace.mark(static_cast<FrameTrace::Stage>(i));
    trace.finish(UINT64_MAX);
    check(lines.back().find("seq=18446744073709551615") != std::string::npos,
          "full sequence identity fits the host log buffer");
    check(lines.back().find("ns=18446744073709551600,18446744073709551601") != std::string::npos,
          "absolute nanosecond stamps keep all 64 bits");
  }
  {
    GpuWork work;
    work.add(100, 200, "one");
    work.add(150, 260, "two");
    work.add(120, 180, "inside");
    work.add(0, 50, "no start");
    work.add(300, 300, "empty");
    const auto span = work.take();
    check(span.busy_ns == 160, "command buffers that overlap keep the GPU busy once");
    check(span.start_ns == 150 && span.end_ns == 260 && std::string(span.name) == "two",
          "the longest is named");
    const auto none = work.take();
    check(!none.busy_ns && !none.end_ns && !none.name[0], "a look takes what ran since the last");
    work.add(240, 280, "three");
    check(work.take().busy_ns == 20, "time counted before a look is not counted after it");
    FrameTrace trace(say, now, "swap", 1, 990);
    trace.finish(5);
    check(lines.back().find(" gpu=0 longest=0,0 -") != std::string::npos, "a frame the GPU ran nothing for says so");
  }
  {
    // Two looks at a process of three threads, one of them made between them.
    char dir[] = "/tmp/threadtimesXXXXXX";
    check(mkdtemp(dir) != nullptr, "a directory for the threads");
    const std::string tasks = dir;
    auto task = [&](const char* tid, const char* name, int faults, const char* times) {
      mkdir((tasks + "/" + tid).c_str(), 0700);
      FILE* f = fopen((tasks + "/" + tid + "/stat").c_str(), "w");
      fprintf(f, "%s (%s) S 1 1 1 0 -1 4194304 50 0 %d 0 7 3 0 0 20 0 1 0 5 6 7 8 9 1 2 3 4 5 6 7 8 9 1 2 17 6 0", tid, name, faults);
      fclose(f);
      f = fopen((tasks + "/" + tid + "/schedstat").c_str(), "w");
      fputs(times, f);
      fclose(f);
    };
    ThreadTimes before, after;
    check(before.empty(), "no look, no threads");
    task("11", "a (b) c", 4, "5000000 1000000 9");
    task("12", "idle", 2, "9000000 0 9");
    before.look(dir);
    task("11", "a (b) c", 7, "45000000 3000000 9");
    task("13", "new", 5, "8000000 90000000 9");
    after.look(dir);
    const std::string since = after.since(before);
    check(since == "8 faults, new ran 8 waited 90 cpu 6, a (b) c ran 40 waited 2 cpu 6", since.c_str());
    // The library's own thread that ran most, by its name: not another's, nor one that ran less.
    check(after.busiest(before, 1) == 0, "no thread of the library's, none busiest");
    task("14", "rvg-ring0-1", 0, "9000000 0 9");
    task("15", "m2v-submit", 0, "20000000 0 9");
    task("16", "rvg-lane-2", 0, "90000000 0 9");
    before.look(dir);
    task("14", "rvg-ring0-1", 0, "18000000 0 9");
    task("15", "m2v-submit", 0, "28000000 0 9");
    after.look(dir);
    check(after.busiest(before, 6000000) == 14, "the one that ran most between the looks");
    check(after.busiest(before, 9000001) == 0, "none that ran for as long");
    ThreadTimes named;
    named.look(std::vector<int32_t>{static_cast<int32_t>(getpid()), 0x7ffffff0});
    check(!named.empty() && named.since(ThreadTimes()).find("cpu -1") == std::string::npos, "a thread by its id");
    ThreadTimes own;
    own.look();
    check(!own.empty(), "this process's own threads are read");
    const int removed = system(("rm -r " + tasks).c_str());
    check(removed == 0, "the directory is gone");
  }
  {
    // The log's looks, on their own thread: a line for iOS's threads and one for the host's from
    // the second on, one for a stall that is to be logged, and none for one that is not.
    lines.clear();
    {
      LogLooks looks(say, [](int) {});
      const auto settle = [] { usleep(100000); };
      const std::vector<int32_t> self{static_cast<int32_t>(getpid())};
      looks.second(self, self);
      settle();
      looks.second(self, self);
      settle();
      const uint64_t first = looks.stalled(60);
      check(first != 0 && looks.stalled(60) == 0, "one stall is watched at a time");
      looks.answered(first);
      looks.ended(first, 7, true);
      settle();
      const uint64_t quiet = looks.stalled(60);
      check(quiet != 0, "a stall after one that ended is watched");
      looks.ended(quiet, 8, false);
      settle();
      check(looks.stalled(60) != 0, "a stall is watched as the looks end");
    }
    check(lines.size() == 3, "two lines of a second, one of a stall");
    check(lines.size() == 3 && lines[2].find("seq=7 stalled, since 60 ms") != std::string::npos, "the stall's own line");
  }
  return failures ? 1 : 0;
}
