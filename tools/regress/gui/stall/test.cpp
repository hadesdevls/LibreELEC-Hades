// SPDX-License-Identifier: GPL-2.0-or-later
// Exercise the production watcher in a process with known waiting threads.
#include "application/GUIStallWatch.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <latch>
#include <mutex>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

__attribute__((noinline)) void WaitForWindow(std::mutex& gate, int& id, std::latch& ready)
{
  id = gettid();
  ready.count_down();
  std::unique_lock lock(gate);
  std::puts("released");
}

int main()
{
  std::mutex gate;
  std::unique_lock hold(gate);
  std::latch ready(2);
  int first = -1, second = -1;
  std::thread a(WaitForWindow, std::ref(gate), std::ref(first), std::ref(ready));
  std::thread b(WaitForWindow, std::ref(gate), std::ref(second), std::ref(ready));
  ready.wait();
  std::printf("expected %d %d %d\n", gettid(), first, second);
  CGUIStallWatch watch;
  watch.Start();
  for (int i = 0; i < 55; ++i)
  {
    std::this_thread::sleep_for(100ms);
    watch.Mark();
  }
  std::puts("pause");
  std::this_thread::sleep_for(5700ms);
  watch.Stop();
  hold.unlock();
  a.join();
  b.join();
  std::puts("done");
}
