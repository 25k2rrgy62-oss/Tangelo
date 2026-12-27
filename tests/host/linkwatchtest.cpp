// SPDX-License-Identifier: GPL-3.0-or-later

// What the log says of the processes' way to the device (gpu/host/link_watch.hpp): a call that
// does not come back, a ring nobody reads, a refusal, and nothing of calls that are well.
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../../gpu/host/link_watch.hpp"

namespace gpulink = idroid::gpulink;

static std::mutex lines_lock;
static std::vector<std::string> lines;
static std::vector<int> dumped;
static int failures;

static void say(const char* fmt, ...) {
  char line[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  std::lock_guard<std::mutex> hold(lines_lock);
  lines.emplace_back(line);
}
static void dump(int tid) { dumped.push_back(tid); }
static void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}
static int said(const char* part) {
  std::lock_guard<std::mutex> hold(lines_lock);
  int n = 0;
  for (const auto& line : lines) n += line.find(part) != std::string::npos;
  return n;
}

int main() {
  constexpr uint64_t kSecond = 1000000000;
  auto rpc = std::make_unique<gpulink::ShmRpc>();
  gpulink::shm_rpc_init(rpc.get());
  {
    LinkWatch watch(say, dump);
    LinkWatch::Conn conn(watch);
    conn.begin("Weather", gpulink::kMethod, 3);
    conn.end(0);
    const uint64_t now = gpulink::shm_rpc_now_ns();
    watch.look(now);
    check(lines.empty() && dumped.empty(), "a call that is well says nothing");

    conn.begin("Weather", gpulink::kMethod, 0x105);
    watch.look(now + kSecond);
    check(said("has not come back") == 0, "nor one of a second");
    watch.look(gpulink::shm_rpc_now_ns() + 3 * kSecond);
    watch.look(gpulink::shm_rpc_now_ns() + 4 * kSecond);
    check(said("Weather's call 6 selector 0x105 has not come back") + said("selector 0x105 has not come back") >= 1 &&
              said("has not come back") == 1 && dumped.size() == 1,
          "one of three is told of once, with its thread");
    conn.end(0);

    conn.begin("Weather", gpulink::kMethod, 0x107);
    watch.look(gpulink::shm_rpc_now_ns() + 9 * kSecond);
    check(said("has not come back") == 1, "a wait for completions may take as long as it does");
    conn.end(0);

    for (int i = 0; i < 5; ++i) {
      conn.begin("Weather", gpulink::kMethodNoReply, 5);
      conn.end(-1);
    }
    check(said("one-way call selector 0x5 was refused: 0xffffffff") == 2, "a refusal nobody hears of, twice of each");

    conn.ring(rpc.get());
    rpc->req_prod.store(64);
    const uint32_t wakes = rpc->host_wake_gen.load();
    watch.look(now + kSecond);
    check(said("unread for a second") == 0 && watch.sound(), "requests just sent are none left");
    watch.look(now + 2 * kSecond);
    check(said("unread for a second") == 1 && rpc->host_wake_gen.load() == wakes + 1, "those left wake the thread");
    check(watch.sound(), "one fault leaves the ring in use");
    watch.broken(conn, "a test", 64, 0);
    check(!watch.sound() && said("use sockets alone") == 1, "a second one does not");
    watch.tell();
    check(said("5 calls one-way") == 1 && said("5/") + said("0x5 0xffffffff x5") >= 1, "the counts");
    conn.ring(nullptr);
  }
  return failures ? 1 : 0;
}
