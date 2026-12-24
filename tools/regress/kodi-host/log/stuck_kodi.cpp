// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The kodi.bin of log_end_test.sh: it says 100 lines in its log, on a disk that stops after the first ones, and ends
// as STUCK_END says: "crash" (SIGSEGV), "abort", "kill" or "well" (then the disk answers again). With "name" it only
// says where its lines wait.
#include "platform/linux/LogQueue.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

#include <sys/resource.h>
#include <unistd.h>

int main()
{
  const std::string log = std::string(std::getenv("HOME")) + "/.kodi/temp/kodi.log", end = std::getenv("STUCK_END");
  if (end == "name")
  {
    puts(CLogQueue::MemoryFile(log).c_str());
    return 0;
  }
  CLogQueue::Finish(log);
  const rlimit none{0, 0};
  setrlimit(RLIMIT_CORE, &none);
  std::ofstream(log) << "\xEF\xBB\xBF";
  std::atomic<bool> stopped{false};
  const auto queue = CLogQueue::Create(log,
                                       [&stopped](int file, const void* data, size_t size)
                                       {
                                         while (stopped)
                                           std::this_thread::sleep_for(std::chrono::milliseconds(1));
                                         return ::write(file, data, size);
                                       });
  if (!queue)
    return 1;
  queue->Push("line 0\n");
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  stopped = true;
  for (int i = 1; i < 100; ++i)
    queue->Push("line " + std::to_string(i) + '\n');
  if (end == "crash")
    kill(getpid(), SIGSEGV);
  if (end == "abort")
    abort();
  if (end == "kill")
    kill(getpid(), SIGKILL);
  stopped = false;
  return 0;
}
