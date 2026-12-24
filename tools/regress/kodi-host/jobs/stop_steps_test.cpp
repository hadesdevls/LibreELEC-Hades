// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Run the shutdown reporter on its own thread. Advance only its clock.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Seconds = std::chrono::seconds;

struct TestClock
{
  using time_point = std::chrono::steady_clock::time_point;
  static inline std::atomic<int> seconds{0};
  static time_point now() { return time_point{} + Seconds(seconds.load()); }
};

// Record whether the reporting thread holds the same mutex as Step().
struct StepMutex
{
  static inline thread_local bool held = false;
  std::mutex mutex;
  void lock()
  {
    mutex.lock();
    held = true;
  }
  void unlock()
  {
    held = false;
    mutex.unlock();
  }
};

struct Alarm
{
  static inline std::mutex audit;
  static inline std::condition_variable reached;
  static inline std::vector<int> deadlines;
  static inline std::atomic<unsigned> signals{0};
  static inline std::condition_variable_any event;
  static inline StepMutex* owner = nullptr;

  template<class Predicate>
  bool wait_until(std::unique_lock<StepMutex>& lock, TestClock::time_point due, Predicate changed)
  {
    {
      std::lock_guard guard(audit);
      if (!owner)
        owner = lock.mutex();
      deadlines.emplace_back(std::chrono::duration_cast<Seconds>(due.time_since_epoch()).count());
    }
    reached.notify_one();
    event.wait(lock, [&] { return changed() || TestClock::now() >= due; });
    return changed();
  }

  void notify_one()
  {
    ++signals;
    event.notify_one();
  }

  static void Expect(size_t count, int due)
  {
    std::unique_lock guard(audit);
    if (!reached.wait_for(guard, 5s, [=] { return deadlines.size() >= count; }))
      throw "missing deadline";
    if (deadlines.size() != count || deadlines.back() != due)
      throw "wrong deadline";
  }

  static void Advance(int now)
  {
    // The reporter must have entered its wait before the clock changes.
    std::lock_guard guard(*owner);
    TestClock::seconds = now;
    event.notify_one();
  }
};

enum { LOGWARNING };

struct CLog
{
  static inline std::vector<std::string> reports;
  static inline unsigned snapshots = 0;
  static inline bool held = false;

  static void Log(int, const char*, const char* name, int64_t elapsed)
  {
    held |= StepMutex::held;
    reports.emplace_back(std::string(name) + " " + std::to_string(elapsed));
  }

  static void Snapshot()
  {
    held |= StepMutex::held;
    ++snapshots;
  }
};

#include "stop_steps.h"

int main()
{
  try
  {
    {
      CStopSteps steps;
      Alarm::Expect(1, 5);
      Alarm::Advance(1);
      steps.Step("one");
      if (Alarm::signals != 0)
        throw "wake on fast shutdown";
      Alarm::Advance(5);
      Alarm::Expect(2, 6);
      Alarm::Advance(6);
      Alarm::Expect(3, 16);
      Alarm::Advance(7);
      steps.Step("two");
      if (Alarm::signals != 1)
        throw "missing wake";
      Alarm::Expect(4, 12);
      Alarm::Advance(12);
      Alarm::Expect(5, 22);
      Alarm::Advance(22);
      Alarm::Expect(6, 32);
      Alarm::Advance(23);
      steps.Step("three");
      Alarm::Expect(7, 28);
      Alarm::Advance(24);
      steps.Step("four");
      Alarm::Advance(28);
      Alarm::Expect(8, 29);
      Alarm::Advance(29);
      Alarm::Expect(9, 39);
    }
    if (CLog::held)
      throw "report held the step lock";
    if (CLog::snapshots != 3)
      throw "not one thread snapshot per slow step";
    if (CLog::reports != std::vector<std::string>{"one 5", "two 5", "two 15", "four 5"})
      throw "wrong step or elapsed time";
    puts("SHUTDOWN REPORT PASSED");
    return 0;
  }
  catch (const char* reason)
  {
    std::printf("FAIL: %s\n", reason);
    return 1;
  }
}
