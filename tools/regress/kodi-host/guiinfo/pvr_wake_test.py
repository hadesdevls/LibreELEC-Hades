#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Run the real PVR start and power methods with a joinable worker."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

root = Path(sys.argv[1]).resolve() / "xbmc"
gui = root / "pvr/guilib/guiinfo"
src = (gui / "PVRGUIInfo.cpp").read_text()
header = (gui / "PVRGUIInfo.h").read_text()
body = src[src.index("void CPVRGUIInfo::Start()"):src.index("void CPVRGUIInfo::Process()")]
declarations = re.findall(r"^  (?:void StartThread\(\);|std::mutex m_lifecycleMutex;|"
                          r"bool m_runRequested\{false\};)$", header, re.M)
app = (root / "application/Application.h").read_text()
flag, = re.findall(r"^  (.* m_bStop\{false\};)$", app, re.M)
code = r'''
#include "powermanagement/PowerState.h"
#include <cassert>
#include <cstdio>
#include <mutex>
#include <thread>
#include <type_traits>

enum class ThreadPriority { BELOW_NORMAL };

class CPVRGUIInfo : public CPowerState
{
public:
  @FLAG@
  @MEMBERS@
  std::thread worker;
  std::atomic<bool> quit{false};
  unsigned starts = 0, joins = 0, resets = 0, priorities = 0;
  void Create()
  {
    assert(!worker.joinable());
    quit = false;
    ++starts;
    worker = std::thread([this] { quit.wait(false); });
  }
  void StopThread()
  {
    if (!worker.joinable())
      return;
    quit = true;
    quit.notify_one();
    worker.join();
    ++joins;
  }
  void ResetProperties() { assert(!worker.joinable()); ++resets; }
  void SetPriority(ThreadPriority) { assert(worker.joinable()); ++priorities; }
  void Start();
  void Stop();
  void OnSleep() override;
  void OnWake() override;
  void Expect(bool active)
  {
    assert(starts == resets && starts == priorities);
    assert(worker.joinable() == active && starts == joins + unsigned(active));
  }
};

@BODY@

int main()
{
  CPVRGUIInfo cold;
  cold.OnSleep();
  cold.OnWake();
  if (cold.starts)
  {
    cold.Stop();
    std::puts("FAIL wake started a worker without a client");
    return 1;
  }
  cold.Expect(false);
  assert((std::is_same_v<decltype(cold.m_bStop), std::atomic<bool>>));
  for (int i = 0; i < 32; ++i)
  {
    CPVRGUIInfo tv;
    tv.Start();
    tv.Expect(true);
    tv.OnSleep();
    tv.Expect(false);
    tv.OnWake();
    tv.Expect(true);
    assert(tv.starts == 2);
    tv.OnWake();
    assert(tv.starts == 2);
    tv.OnSleep();
    tv.Stop();
    tv.OnWake();
    tv.Expect(false);
    tv.OnSleep();
    tv.Start();
    tv.Expect(false);
    tv.OnWake();
    tv.Expect(true);
    tv.OnSleep();
    std::thread waiter([&] { tv.OnWake(); });
    tv.Stop();
    waiter.join();
    tv.Expect(false);
  }
  std::puts("PASS no client, active client, power transitions, concurrent stop and wake");
}
'''
code = code.replace("@FLAG@", flag).replace("@MEMBERS@", "\n".join(declarations))
code = code.replace("@BODY@", body)
with tempfile.TemporaryDirectory() as work:
    src = Path(work) / "pvr.cpp"
    exe = Path(work) / "pvr"
    src.write_text(code)
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O1",
                    "-I", root, "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-pthread", src, "-o", exe], check=True)
    sys.exit(subprocess.run([exe], timeout=20).returncode)
