// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// logind_test.cpp: Kodi's CLogindUPowerSyscall (xbmc/platform/linux/powermanagement/LogindUPowerSyscall.cpp of the
// Kodi tree, built with its DBusMessage.cpp, DBusUtil.cpp and Variant.cpp) on a bus of the test's own, against a
// logind and a systemd of test (fake_logind.py), which stops and starts again as systemd-logind does when it fails
// (Restart=always). The bus is the system bus for Kodi's code (DBUS_SYSTEM_BUS_ADDRESS); the test drives the fake
// through org.hades.Test. Kodi pumps its events every 500 ms (CApplication::ProcessSlow()); here every 50 ms.
//
// Each scenario with a client of its own, from a logind on the bus, awake, holding one lock:
// 1. logind comes back while Kodi is awake: Kodi's sleep delay lock taken again from it, one held after that and
//    never none in between; 1b. also where the new logind lost the locks of the one before;
// 2. logind stops during a sleep that systemd still carries out: Kodi wakes once the sleep is over, never while
//    sleep.target has a job or is active; 3. ... before the sleep started: at once;
// 4. the new logind starts a sleep of its own: its end is its signal, once;
// 5. the end of a sleep that Kodi did not see start: no resume, no second lock;
// 6. a PrepareForSleep of another program on the bus: nothing;
// 7. systemd silent: logind's answer alone;
// 8. Kodi started while logind is away: its lock once logind is there.
// Prints a line per failed check (FAIL) and ALL PASSED or FAILED (n) last; where the bus or the fake does not work,
// lines that start with BROKEN, and BROKEN last (status 2): nothing of Kodi's is judged then.
#include "platform/linux/powermanagement/LogindUPowerSyscall.h"
#include "platform/linux/powermanagement/UPowerSyscall.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include <dbus/dbus.h>

// no UPower on the test's bus (the battery is not what is tested)
bool CUPowerSyscall::HasUPower()
{
  return false;
}

static int failed = 0;
static int broken = 0;
static void expect(bool ok, const std::string& what)
{
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
  else
    std::printf("ok: %s\n", what.c_str());
}

struct Callback : IPowerEventsCallback
{
  int sleeps = 0;
  int wakes = 0;
  void OnSleep() override { ++sleeps; }
  void OnWake() override { ++wakes; }
  void OnLowBattery() override {}
};

static DBusConnection* g_control = nullptr;
static bool g_logindUp = false;

// a call to the fake: the method of org.hades.Test with up to two arguments, its reply
static DBusMessage* Call(const char* method, int type1 = DBUS_TYPE_INVALID, const void* arg1 = nullptr,
                         int type2 = DBUS_TYPE_INVALID, const void* arg2 = nullptr)
{
  DBusMessage* m = dbus_message_new_method_call("org.hades.Test", "/test", "org.hades.Test", method);
  if (type1 != DBUS_TYPE_INVALID)
    dbus_message_append_args(m, type1, arg1, type2, arg2, DBUS_TYPE_INVALID);
  DBusError e;
  dbus_error_init(&e);
  DBusMessage* r = dbus_connection_send_with_reply_and_block(g_control, m, 10000, &e);
  dbus_message_unref(m);
  if (!r)
  {
    std::printf("BROKEN: the fake did not answer %s: %s\n", method, e.message ? e.message : "?");
    ++broken;
    dbus_error_free(&e);
  }
  return r;
}
static void Do(const char* method, int type1 = DBUS_TYPE_INVALID, const void* arg1 = nullptr,
               int type2 = DBUS_TYPE_INVALID, const void* arg2 = nullptr)
{
  if (DBusMessage* r = Call(method, type1, arg1, type2, arg2))
    dbus_message_unref(r);
}
static void Start(bool keepLocks)
{
  dbus_bool_t keep = keepLocks;
  Do("Start", DBUS_TYPE_BOOLEAN, &keep);
  g_logindUp = true;
}
static void Crash()
{
  Do("Crash");
  g_logindUp = false;
}
static void Logind(const char* method, bool b)
{
  dbus_bool_t v = b;
  Do(method, DBUS_TYPE_BOOLEAN, &v);
}
static void SleepTarget(const char* state, unsigned job)
{
  dbus_uint32_t j = job;
  Do("SetSleepTarget", DBUS_TYPE_STRING, &state, DBUS_TYPE_UINT32, &j);
}
struct Locks
{
  int now = -1;
  int lowest = -1;
  int taken = -1;
};
static Locks GetLocks()
{
  Locks l;
  if (DBusMessage* r = Call("Locks"))
  {
    dbus_int32_t a, b, c;
    if (dbus_message_get_args(r, nullptr, DBUS_TYPE_INT32, &a, DBUS_TYPE_INT32, &b, DBUS_TYPE_INT32, &c,
                              DBUS_TYPE_INVALID))
      l = {a, b, c};
    dbus_message_unref(r);
  }
  return l;
}
// each scenario from the same start: logind and systemd on the bus, no sleep anywhere
static void Fresh()
{
  if (!g_logindUp)
    Start(true);
  Logind("Systemd", true);
  Logind("SetPreparing", false);
  SleepTarget("inactive", 0);
}

static void Pump(CLogindUPowerSyscall& s, Callback& cb, int ms)
{
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end)
  {
    s.PumpPowerEvents(&cb);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}
static std::string N(int n)
{
  return "(" + std::to_string(n) + ")";
}

int main()
{
  const char* control = std::getenv("HADES_TEST_BUS");
  if (!control || !std::getenv("DBUS_SYSTEM_BUS_ADDRESS"))
  {
    std::printf("BROKEN: no bus (HADES_TEST_BUS, DBUS_SYSTEM_BUS_ADDRESS)\nBROKEN\n");
    return 2;
  }
  DBusError e;
  dbus_error_init(&e);
  g_control = dbus_connection_open_private(control, &e);
  if (!g_control || !dbus_bus_register(g_control, &e))
  {
    std::printf("BROKEN: the test's connection: %s\nBROKEN\n", e.message ? e.message : "?");
    return 2;
  }

  {
    // 1. logind stops and starts again while Kodi is awake, and keeps the locks
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    const Locks l = GetLocks();
    expect(l.now == 1, "at the start: one sleep delay lock " + N(l.now));
    Do("Mark");
    Crash();
    Pump(s, cb, 300);
    Start(true);
    Pump(s, cb, 1000);
    const Locks a = GetLocks();
    expect(a.now == 1, "a restart while awake: one lock held after it " + N(a.now));
    expect(a.lowest >= 1, "a restart while awake: never a moment without a lock (fewest " +
                              std::to_string(a.lowest) + ")");
    expect(a.taken == l.taken + 1, "a restart while awake: the lock taken again from the new logind " +
                                       N(a.taken - l.taken));

    // 1b. ... and the new logind lost them
    Crash();
    Pump(s, cb, 300);
    Start(false);
    Pump(s, cb, 1000);
    const Locks b = GetLocks();
    expect(b.now == 1, "a restart that lost the locks: one lock held after it " + N(b.now));
    expect(cb.sleeps == 0 && cb.wakes == 0, "a restart while awake: no sleep, no wake");
  }
  {
    // 2. logind stops during a sleep that systemd still carries out
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    Logind("Sleep", true);
    Pump(s, cb, 300);
    expect(cb.sleeps == 1, "a sleep: Kodi goes to sleep");
    expect(GetLocks().now == 0, "a sleep: the lock let go");
    SleepTarget("inactive", 42); // the job of the sleep queued
    Crash();
    Pump(s, cb, 300);
    Start(true);
    Pump(s, cb, 2500);
    expect(cb.wakes == 0, "a restart during a sleep: no wake while the job of sleep.target waits");
    SleepTarget("activating", 42);
    Pump(s, cb, 1500);
    expect(cb.wakes == 0, "... nor while sleep.target is activating");
    SleepTarget("active", 0);
    Pump(s, cb, 1500);
    expect(cb.wakes == 0, "... nor while it is active");
    SleepTarget("inactive", 0);
    Pump(s, cb, 2500);
    expect(cb.wakes == 1, "a restart during a sleep: Kodi wakes once it is over " + N(cb.wakes));
    expect(GetLocks().now == 1, "... and takes its lock from the new logind");
  }
  {
    // 3. logind stops before the sleep started: nothing for systemd to carry out
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    Logind("Sleep", true);
    Pump(s, cb, 300);
    Crash();
    Pump(s, cb, 300);
    Start(true);
    Pump(s, cb, 2500);
    expect(cb.sleeps == 1 && cb.wakes == 1, "a restart before the sleep started: Kodi wakes at once " + N(cb.wakes));
    expect(GetLocks().now == 1, "... and takes its lock");
  }
  {
    // 4. the new logind starts a sleep of its own: its end is its signal, once (as logind does: PreparingForSleep
    // true during the delay only, false while systemd sleeps, and the signal of the end once systemd is done)
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    Logind("Sleep", true);
    Pump(s, cb, 300);
    SleepTarget("activating", 7);
    Crash();
    Pump(s, cb, 300);
    Start(true);
    Pump(s, cb, 1500);
    Logind("Sleep", true);
    Pump(s, cb, 500);
    Logind("SetPreparing", false);
    SleepTarget("active", 0);
    Pump(s, cb, 1500);
    SleepTarget("inactive", 0);
    Pump(s, cb, 2500);
    expect(cb.wakes == 0, "a sleep of the new logind: no wake before its signal " + N(cb.wakes));
    Logind("Sleep", false);
    Pump(s, cb, 1500);
    expect(cb.sleeps == 1 && cb.wakes == 1, "... and one at it " + N(cb.wakes));
    expect(GetLocks().now == 1, "... and one lock");
  }
  {
    // 5. the end of a sleep that Kodi did not see start
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    const Locks c = GetLocks();
    Logind("Sleep", false);
    Pump(s, cb, 500);
    const Locks d = GetLocks();
    expect(cb.wakes == 0, "an end of a sleep not started: no resume");
    expect(d.now == 1 && d.taken == c.taken, "an end of a sleep not started: no second lock (" +
                                                 std::to_string(d.now) + " held, " +
                                                 std::to_string(d.taken - c.taken) + " taken)");
  }
  {
    // 6. a signal of logind's name from another program
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    Logind("StrangerSleep", true);
    Pump(s, cb, 500);
    expect(cb.sleeps == 0, "a PrepareForSleep of another program: nothing");
  }
  {
    // 7. systemd does not answer: logind's answer alone
    Fresh();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    Logind("Sleep", true);
    Pump(s, cb, 300);
    Logind("Systemd", false);
    Crash();
    Pump(s, cb, 300);
    Start(true);
    Pump(s, cb, 2500);
    expect(cb.sleeps == 1 && cb.wakes == 1, "a restart during a sleep, systemd silent: Kodi wakes " + N(cb.wakes));
  }
  {
    // 8. Kodi starts while logind is away: its lock once logind is there
    Fresh();
    Crash();
    Callback cb;
    CLogindUPowerSyscall s;
    Pump(s, cb, 300);
    expect(GetLocks().now == 0, "Kodi started without logind: no lock");
    Start(true);
    Pump(s, cb, 1000);
    expect(GetLocks().now == 1, "... and one once logind is on the bus");
    expect(cb.sleeps == 0 && cb.wakes == 0, "... with no sleep, no wake");
  }
  Do("Quit");
  dbus_connection_close(g_control);
  dbus_connection_unref(g_control);
  if (broken)
  {
    std::printf("BROKEN\n");
    return 2;
  }
  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("ALL PASSED\n");
  return failed ? 1 : 0;
}
