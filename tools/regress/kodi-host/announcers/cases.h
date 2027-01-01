// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// cases.h: what the tests of threads here have in common: a case is a process of its own, as one that waits for ever or
// that touches what was freed cannot go on
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

namespace
{
constexpr auto LONG = 6s; // what never ends

int failed = 0;
void Check(bool ok, const std::string& what)
{
  failed += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "no", what.c_str());
  std::fflush(stdout);
}

template<typename F>
bool Until(F done, std::chrono::milliseconds most = LONG)
{
  for (const auto start = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - start < most;
       std::this_thread::sleep_for(2ms))
    if (done())
      return true;
  return done();
}

//! Somewhere that a thread of Kodi is held, until the test lets it go on
class Gate
{
public:
  void Pass()
  {
    std::unique_lock l(m_lock);
    ++m_came;
    m_wake.notify_all();
    m_wake.wait(l, [this] { return m_open; });
  }
  bool Came(int times = 1)
  {
    std::unique_lock l(m_lock);
    return m_wake.wait_for(l, LONG, [this, times] { return m_came >= times; });
  }
  void Open()
  {
    std::unique_lock l(m_lock);
    m_open = true;
    m_wake.notify_all();
  }

private:
  std::mutex m_lock;
  std::condition_variable m_wake;
  int m_came{0};
  bool m_open{false};
};

//! What a thread does, and whether it ended
class Doing
{
public:
  explicit Doing(std::function<void()> what)
    : m_thread(
          [this, what = std::move(what)]
          {
            what();
            m_done = true;
          })
  {
  }
  ~Doing()
  {
    if (m_done)
      m_thread.join();
    else
    {
      std::fflush(stdout);
      _exit(1); // (it waits for ever, as the check said)
    }
  }
  bool Ended(std::chrono::milliseconds most = LONG) { return Until([this] { return m_done.load(); }, most); }

private:
  std::atomic<bool> m_done{false};
  std::thread m_thread;
};

int cases = 0, bad = 0;
void Case(const char* name, const std::function<void()>& what)
{
  std::printf("== %s\n", name);
  std::fflush(stdout);
  ++cases;
  const pid_t child = fork();
  if (child == 0)
  {
    alarm(60);
    what();
    std::fflush(stdout);
    _exit(failed ? 1 : 0);
  }
  int status = 0;
  waitpid(child, &status, 0);
  if (status == 0)
    return;
  ++bad;
  std::printf("FAIL: %s\n", name);
  std::fflush(stdout);
}

int Result(const char* name)
{
  std::printf("%s %s: %d cases, %d failed\n", name, bad ? "FAILED" : "PASSED", cases, bad);
  return bad != 0;
}
} // unnamed namespace
