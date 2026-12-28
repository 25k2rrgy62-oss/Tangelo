# SPDX-License-Identifier: GPL-3.0-or-later
"""A queue's doorbell gets through while a call that waits for that queue has the ordered link.

A block's release (Free) is answered once the command buffers on its context's rings have run.
Where it holds the ordered connection and the doorbell of one of them waits for that connection,
neither ends: iOS's compositor hung for a minute and a half.
"""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

SOURCE = (Path(__file__).resolve().parents[2] / 'kernel/gpu.cpp').read_text(encoding='utf-8')


def part(first, after):
    start = SOURCE.index(first)
    return SOURCE[start:SOURCE.index(after, start)]


HARNESS = r'''
#include <pthread.h>
#include <time.h>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
''' + part('constexpr int64_t kDoorbellPatienceNs', '// Ensures all pending one-way') + r'''
std::mutex turn;

int main() {
  // A free link is taken in its turn, by a doorbell too.
  for (bool doorbell : {false, true}) {
    std::unique_lock<std::mutex> order(turn, std::defer_lock);
    assert(take_order(order, doorbell) && order.owns_lock());
    assert(!turn.try_lock());
  }
  assert(turn.try_lock());
  turn.unlock();

  // The release has the link until the queue has run, which its doorbell starts.
  std::mutex device;
  std::condition_variable rung;
  bool ran = false, held = false;
  std::thread release([&] {
    std::unique_lock<std::mutex> order(turn, std::defer_lock);
    assert(take_order(order, false));
    std::unique_lock<std::mutex> hold(device);
    held = true;
    rung.notify_all();
    assert(rung.wait_for(hold, std::chrono::seconds(5), [&] { return ran; }));
  });
  {
    std::unique_lock<std::mutex> hold(device);
    rung.wait(hold, [&] { return held; });
  }
  {
    std::unique_lock<std::mutex> order(turn, std::defer_lock);
    assert(!take_order(order, true) && !order.owns_lock());  // by a connection of its own
    std::lock_guard<std::mutex> hold(device);
    ran = true;
    rung.notify_all();
  }
  release.join();
}
'''


class DoorbellOrderTest(unittest.TestCase):
    def test_doorbell_passes_a_release_that_waits_for_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / 'doorbell-order'
            subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++20', '-pthread',
                            '-Wall', '-Wextra', '-Werror', '-Wno-unused-const-variable',
                            '-x', 'c++', '-', '-o', output],
                           input=HARNESS, text=True, check=True)
            subprocess.run([output], timeout=20, check=True)

    def test_doorbell_and_large_release_leave_the_ordered_link(self):
        call = part('int32_t host_method(', '\n}\n')
        self.assertIn('if (!pooled && take_order(order, doorbell)) {', call)
        self.assertIn('release_waits = it->second > kReleaseWaits;', call)
        self.assertRegex(call, r'const bool pooled = .*release_waits')
        # Asking the ordered link to empty first would wait for the same release.
        self.assertIn('selector != kRgfxSelWaitCompletions && !doorbell && !drain_ordered', call)

    def test_kernel_and_host_agree_on_the_size_that_waits(self):
        host = (Path(__file__).resolve().parents[2] / 'gpu/host/gpu-host.cpp').read_text(encoding='utf-8')
        self.assertIn('kDeferredBlock = 4 * 1024 * 1024;', host)
        self.assertIn('kReleaseWaits = 4ull << 20;', SOURCE)


if __name__ == '__main__':
    unittest.main()
