#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the animation clock, its published milliseconds and x86-64 code generation."""
from pathlib import Path
import hashlib
import platform
import re
import subprocess
import sys
import tempfile

if not __debug__:
    sys.exit("Assertions must be enabled")

src = (Path(sys.argv[1]) / "xbmc/utils/TimeUtils.cpp").read_text()
clock = src[src.index("double CTimeUtils::NextFrameTime("):src.index("void CTimeUtils::UpdateFrameTime(")]
body = src[src.index("void CTimeUtils::UpdateFrameTime("):]
store = body[body.index("  frameTime"):body.index("\n}")]
read = body.split("unsigned int CTimeUtils::GetFrameTime()\n{\n")[1].split("\n}")[0]
decl, = re.findall(r"^(?:std::atomic<unsigned int> frameTime\{0\}|unsigned int CTimeUtils::frameTime = 0);$", src, re.M)
code = r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <type_traits>

namespace CTimeUtils
{
@DECL@
double NextFrameTime(double, double, double, double);
extern "C" void publish(double exactFrameTime)
{
@STORE@
}
extern "C" unsigned int snapshot()
{
@READ@
}
}
#ifndef ACCESS_ONLY
@CLOCK@
int main()
{
  using namespace CTimeUtils;
  static_assert(std::atomic<unsigned int>::is_always_lock_free);
  assert(snapshot() == 0);
  for (double rate : {23.976, 24., 25., 29.97, 50., 59.94, 60., 120.})
  {
    double frame = 4294960000., previous = frame;
    double period = 1000. / rate;
    for (int i = 1; i <= 65536; ++i)
    {
      double now = previous + ((i % 17 == 0) ? 3. : 1.) * period;
      if (i % 37 == 0) now = previous;
      auto next = NextFrameTime(frame, previous, now, period);
      assert(next >= frame && std::abs(next-now) <= period);
      frame = next;
      previous = now;
      publish(frame);
      unsigned int result = snapshot();
      assert(result == static_cast<unsigned int>(static_cast<uint64_t>(frame)));
      assert(std::fwrite(&result, sizeof(result), 1, stdout) == 1);
    }
  }
  return std::is_same_v<decltype(frameTime),std::atomic<unsigned int>> ? 0 : 1;
}
#endif
'''
code = code.replace("@STORE@", store).replace("@READ@", read).replace("@CLOCK@", clock)
actual = code.replace("@DECL@", decl.replace("CTimeUtils::", ""))
reference = code.replace("@DECL@", "unsigned int frameTime = 0;").replace(
    store, "  frameTime = static_cast<unsigned int>(static_cast<uint64_t>(exactFrameTime));"
).replace(read, "  return frameTime;")
with tempfile.TemporaryDirectory() as w:
    work = Path(w)
    samples, machine = [], []
    for label, unit in (("reference", reference), ("kodi", actual)):
        file = work / (label + ".cpp")
        binary = work / label
        file.write_text(unit)
        cmd = ["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O3", file, "-o", binary]
        subprocess.run(cmd, check=True)
        run = subprocess.run([binary], stdout=subprocess.PIPE, timeout=10)
        # The reference deliberately returns 1 for its non-atomic clock.
        expected = 1 if label == "reference" else 0
        if run.returncode != expected:
            sys.exit(f"FAIL {label} frame clock returned {run.returncode}, expected {expected}")
        assert len(run.stdout) == 524288 * 4
        samples.append(run.stdout)
        # Compare just the two memory accesses. With a double argument,
        # GCC can share or duplicate a store in the out-of-range branch
        # of the conversion to uint64_t at 2^63 milliseconds.
        conversion = "static_cast<unsigned int>(static_cast<uint64_t>(exactFrameTime))"
        assert unit.count(conversion) == 1
        file.write_text(unit.replace("publish(double exactFrameTime)", "publish(unsigned int ms)")
                            .replace(conversion, "ms"))
        subprocess.run(cmd + ["-c", "-DACCESS_ONLY"], check=True)
        raw = work / (label + ".bin")
        subprocess.run(["objcopy", "-O", "binary", "-j", ".text", binary, raw], check=True)
        machine.append(raw.read_bytes())
    assert samples[0] == samples[1]
    if platform.machine() == "x86_64":
        assert machine[0] and machine[0] == machine[1]
    print("samples", hashlib.sha256(samples[1]).hexdigest(), "code bytes", len(machine[1]))
    print("PASS 524288 timestamps including wraparound and skipped refreshes")
