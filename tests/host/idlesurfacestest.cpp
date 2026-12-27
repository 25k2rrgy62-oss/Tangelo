// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../gpu/host/idle_surfaces.hpp"

#include <cassert>
#include <map>
#include <random>
#include <vector>

namespace {
using idroid::IdleSurfaces;
constexpr uint64_t kScreen = 12u << 20;

void test_age() {
  IdleSurfaces idle;
  assert(!idle.take(0) && !idle.due_in(0));
  idle.keep(1, kScreen, 100);
  idle.keep(2, kScreen, 200);
  assert(!idle.take(100 + IdleSurfaces::kAgeMs - 1));
  assert(idle.due_in(300) == IdleSurfaces::kAgeMs - 200);
  assert(idle.take(100 + IdleSurfaces::kAgeMs) == 1u);
  assert(!idle.take(100 + IdleSurfaces::kAgeMs));
  assert(idle.size() == 1 && idle.bytes() == kScreen);
}

void test_used_again() {
  IdleSurfaces idle;
  idle.keep(1, kScreen, 0);
  assert(idle.forget(1) && !idle.forget(1) && !idle.gone(1));
  assert(!idle.take(UINT64_MAX) && !idle.bytes());
  // Its age counts from its last use.
  idle.keep(1, kScreen, 0);
  idle.keep(1, kScreen, 5000);
  assert(idle.size() == 1 && idle.bytes() == kScreen);
  assert(!idle.take(IdleSurfaces::kAgeMs));
}

void test_gone_first() {
  IdleSurfaces idle;
  for (uint32_t id = 1; id <= 4; ++id) idle.keep(id, kScreen, 0);
  assert(idle.gone(3) && idle.gone(2) && idle.gone(3) && !idle.gone(9));
  assert(idle.any_gone() && idle.due_in(0) == 0u);
  const auto first = idle.take(0), second = idle.take(0);
  assert((first == 2u && second == 3u) || (first == 3u && second == 2u));
  assert(!idle.any_gone() && !idle.take(0) && idle.size() == 2);
  // One asked for again is dead no more.
  assert(idle.gone(1) && idle.forget(1) && !idle.any_gone() && !idle.take(0));
}

void test_bounds() {
  IdleSurfaces bytes;
  uint32_t id = 0;
  while (bytes.bytes() + kScreen <= IdleSurfaces::kMostBytes) bytes.keep(++id, kScreen, 0);
  assert(!bytes.take(0));
  bytes.keep(++id, kScreen, 0);
  assert(bytes.due_in(0) == 0u && bytes.take(0) == 1u && !bytes.take(0));
  IdleSurfaces count;
  for (id = 1; id <= IdleSurfaces::kMost; ++id) count.keep(id, 1, 0);
  assert(!count.take(0));
  count.keep(id, 1, 0);
  assert(count.take(0) == 1u && !count.take(0));
}

// Against a plain map: nothing is lost or given twice, and the sums hold.
void test_random() {
  std::mt19937 random(1);
  IdleSurfaces idle;
  std::map<uint32_t, uint64_t> kept;
  uint64_t now = 0;
  for (int i = 0; i < 200000; ++i) {
    now += random() % 50;
    const uint32_t id = random() % 400;
    switch (random() % 4) {
      case 0: {
        const uint64_t bytes = random() % (4u << 20);
        idle.keep(id, bytes, now);
        kept[id] = bytes;
        break;
      }
      case 1: assert(idle.forget(id) == (kept.erase(id) != 0)); break;
      case 2: assert(idle.gone(id) == (kept.count(id) != 0)); break;
      default:
        while (auto surface = idle.take(now)) assert(kept.erase(*surface) == 1);
        assert(!idle.any_gone() && idle.size() <= IdleSurfaces::kMost);
        assert(idle.bytes() <= IdleSurfaces::kMostBytes);
        assert(!idle.due_in(now) || *idle.due_in(now) > 0);
    }
    uint64_t sum = 0;
    if (i % 64 == 0) {
      for (const auto& [_, bytes] : kept) sum += bytes;
      assert(idle.size() == kept.size() && idle.bytes() == sum);
    }
  }
}
}  // namespace

int main() {
  test_age();
  test_used_again();
  test_gone_first();
  test_bounds();
  test_random();
}
