#!/usr/bin/env python3
"""Restarting once into another system of the PC, on the side of Kodi (xbmc/platform/linux/HadesFirmwareBoot.cpp).

The file of the tree under test is built as it is, but for the four paths of the image that it holds, and run against
the real hades-bootnext with the shell and the applets of the busybox of the image, on a firmware made in a folder (the
one of boot/bootnext_test.py). Checked: the systems that it offers and which of them must be allowed at the PC first,
the request or the BootNext that it leaves, that the restart which follows does not take the choice back, and each way
in which it must say no. Then the tests of HadesBootState.cpp of the tree, and that they notice each of 14 changes of it.

usage: othersystem_test.py <Kodi tree> <hades-bootnext> <boot/bootnext_test.py> <busybox> <googletest, built> <work>
"""
import os
import runpy
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

KODI, HELPER, FIRMWARE, BUSYBOX, GTEST, WORK = (Path(a).resolve() for a in sys.argv[1:7])
LINUX = KODI / "xbmc/platform/linux"
sys.argv = [str(FIRMWARE), str(BUSYBOX), str(HELPER), str(WORK)]
F = runpy.run_path(str(FIRMWARE), run_name="firmware")
VARIABLE = "%s-" + F["GLOBAL"]

LOG = """#pragma once
#include <cstdio>
#include <format>
enum { LOGINFO, LOGWARNING, LOGERROR };
struct CLog
{
  template<typename... A>
  static void Log(int level, std::format_string<A...> text, A&&... a)
  {
    std::fprintf(stderr, "%d %s\\n", level, std::format(text, std::forward<A>(a)...).c_str());
  }
};
"""
MAIN = """#include "platform/linux/HadesFirmwareBoot.h"
#include <cstdio>
#include <cstdlib>
using namespace KODI::PLATFORM::LINUX::HADESBOOT;
int main(int argc, char** argv)
{
  std::printf("windows %d\\n", CanRebootToWindows());
  const auto& systems = OtherSystems();
  for (const auto& s : systems)
    std::printf("system %s %d %s\\n", s.number.c_str(), s.allowed, s.name.c_str());
  if (argc > 1)
    std::printf("prepared %d\\n", PrepareOtherSystem(systems.at(std::atoi(argv[1]))));
  if (argc > 2)
    KeepThisStartForReboot();
}
"""

# (name, a text of HadesBootState.cpp found once, what takes its place)
MUTATIONS = [
    ("K1", "!IsEntrySum(sum) || (state", "(state"),
    ("K2", '(state != "yes" && state != "ask")', "state.empty()"),
    ("K3", "if (!IsEntryNumber(number) || !IsEntrySum(sum) ||", "if (!IsEntrySum(sum) ||"),
    ("K4", "      s.name.empty())\n", "      false)\n"),
    ("K5", "  std::replace(s.name.begin(), s.name.end(), '[', '(');\n", ""),
    ("K6", "state.uefi && state.writable && !state.others.empty()", "!state.others.empty()"),
    ("K7", '  if (!IsEntryNumber(system.number) || !IsEntrySum(system.sum))\n    return "";\n', ""),
    ("K8", 'system.allowed ? "other " : "allow "', 'true ? "other " : "allow "'),
    ("K9", 'system.allowed ? "bootnext" : "request"', '"bootnext"'),
    ("K10", "if (r.done && r.bootNext != system.number)", "if (false)"),
    ("K11", "value.size() == 64 &&\n         ", ""),
    ("K12", "(c >= 'a' && c <= 'f')", "(c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')"),
    ("K13", 'state == "yes", Value(value)', 'state != "no", Value(value)'),
    ("K14", '(other.allowed ? "" : " (allowed at the PC first)")', '""'),
]
ENV = {"PATH": str(WORK / "bin"), "LC_ALL": "C", "TMPDIR": str(WORK / "tmp"), "HADES_EFIVARS": str(WORK / "vars"),
       "HADES_BOOTNEXT_STATE": str(WORK / "state"), "HADES_SEAL": str(WORK / "seal"),
       "HADES_REQUESTS": str(WORK / "requests"), "HADES_TEST_KMSG": str(WORK / "kmsg"),
       "HADES_TEST_MOUNTS": str(WORK / "mounts"), "OWN_PARTITION": F["ESP_HADES"]}
failed = 0


def check(good, text, *more):
    global failed
    failed += not good
    print(("ok: " if good else "FAIL: ") + text, *(() if good else more), flush=True)


def build():
    """HadesFirmwareBoot.cpp with the paths of this folder, and a program that asks it"""
    for d in ("bin", "src/utils", "tmp", "ut"):
        (WORK / d).mkdir(parents=True)
    for applet in F["APPLETS"]:
        (WORK / "bin" / applet).symlink_to(BUSYBOX)
    # (blkid is a program of its own in the image, and it would read a disk)
    (WORK / "bin/blkid").write_text('#!%s sh\necho "$OWN_PARTITION"\n' % BUSYBOX)
    (WORK / "bin/blkid").chmod(0o755)
    text = (LINUX / "HadesFirmwareBoot.cpp").read_text(encoding="utf-8")
    for old, new in (('"/run/hades-bootnext"', '"%s/state"' % WORK),
                     ('HELPER = "/usr/lib/libreelec/hades-bootnext"', 'HELPER = "%s/script"' % WORK),
                     ('"/bin/sh /usr/lib/libreelec/hades-bootnext windows 2>&1"', '"%s/bin/sh %s/script windows 2>&1"' % (WORK, WORK)),
                     ("/usr/lib/libreelec/hades-bootnext again", "%s/script again" % WORK),
                     ('("/bin/sh " + ', '("%s/bin/sh " + ' % WORK)):
        if text.count(old) != 1:
            sys.exit("FAIL: HadesFirmwareBoot.cpp holds %s %d times" % (old, text.count(old)))
        text = text.replace(old, new)
    (WORK / "src/boot.cpp").write_text(text)
    (WORK / "src/utils/log.h").write_text(LOG)
    (WORK / "src/main.cpp").write_text(MAIN)
    (WORK / "script").write_text(F["prepare"](HELPER.read_text(encoding="utf-8")))
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I%s/src" % WORK, "-I%s/xbmc" % KODI,
                    "-I%s" % LINUX, WORK / "src/main.cpp", WORK / "src/boot.cpp", LINUX / "HadesBootState.cpp",
                    "-o", WORK / "run"], check=True)


def variable(name):
    return WORK / "vars" / (VARIABLE % name)


def start(seal, entries=None):
    """a firmware, and what the start of the system leaves for Kodi"""
    entries = entries or F["BASE"]
    for d in ("vars", "requests", "tmp"):
        shutil.rmtree(WORK / d, ignore_errors=True)
    for d in ("vars", "tmp"):
        (WORK / d).mkdir()
    for n, blob in entries.items():
        variable("Boot%04X" % n).write_bytes(blob)
    variable("BootOrder").write_bytes(F["numbers"](*sorted(entries)))
    variable("BootCurrent").write_bytes(F["numbers"](3))
    (WORK / "mounts").write_text("root / squashfs ro 0 0\n/dev/sdx1 /flash vfat ro 0 0\n/dev/sdx2 /storage ext4 rw 0 0\n"
                                 "efivarfs %s/vars efivarfs rw 0 0\n" % WORK)
    (WORK / "seal").write_text(seal)
    subprocess.run([BUSYBOX, "sh", WORK / "script", "status", "--save"], env=ENV, stdout=subprocess.DEVNULL, check=True)


def kodi(*words):
    r = subprocess.run([WORK / "run", *words], env=ENV, capture_output=True, text=True, timeout=60)
    return r.stdout.splitlines() + ([] if r.returncode == 0 else ["exit %d" % r.returncode]), r.stderr


def next_start():
    f = variable("BootNext")
    return int.from_bytes(f.read_bytes()[4:], "little") if f.exists() else None


def request():
    f = WORK / "requests/boot"
    return f.read_text() if f.exists() else None


def contract():
    out, log = kodi()
    check(out == ["windows 0"] and "nor any other system" in log, "no file of the helper: nothing offered", out, log)
    start(F["SEALED"])
    out, log = kodi("0", "restart")
    check(out == ["windows 1", "system 0001 0 SteamOS", "system 0002 0 Fedora", "prepared 1"],
          "sealed: both offered, to be allowed first", out, log)
    check(request() == "allow 0001 %s\n" % F["STEAM_SUM"] and next_start() == 3,
          "sealed: the request is left, and the restart comes back to this system", request(), next_start(), log)
    start(F["SEALED_STEAM"])
    out, log = kodi("0", "restart")
    check(out[1] == "system 0001 1 SteamOS" and out[-1] == "prepared 1" and request() is None and next_start() == 1 and
          "chosen already (BootNext=0001)" in log,
          "allowed: BootNext is set, no request, and the restart leaves it as it is", out, log, next_start())
    start(F["OPEN"])
    out, log = kodi("1")
    check(out[-1] == "prepared 1" and next_start() == 2 and request() is None, "not sealed: set at once", out, log)
    start(F["SEALED_STEAM"])
    variable("Boot0001").write_bytes(F["CHANGED"])
    out, log = kodi("0")
    check(out[-1] == "prepared 0" and next_start() is None and "(no-such-entry)" in log,
          "the entry changed since the start: not done", out, log)
    start(F["SEALED_STEAM"])
    (WORK / "seal").write_text(F["SEALED"])
    out, log = kodi("0")
    check(out[-1] == "prepared 0" and next_start() is None and "(not-allowed)" in log,
          "the seal does not name it after all: not done", out, log)
    (WORK / "script").rename(WORK / "gone")
    out, log = kodi("0")
    check(out[-1] == "prepared 0" and "not done" in log, "no helper: not done", out, log)
    (WORK / "gone").rename(WORK / "script")
    start(F["SEALED"], {0: F["WINDOWS"], 3: F["HADES"]})
    out, log = kodi()
    check(out == ["windows 1"] and "'Restart into another system' is not shown" in log, "no other system: not offered", out, log)


def units(name, text):
    """the tests of the tree with this HadesBootState.cpp: the names of those that fail, and whether the run is sound"""
    source, program = WORK / "ut" / (name + ".cpp"), WORK / "ut" / name
    source.write_text(text.replace('#include "HadesBootState.h"', '#include "platform/linux/HadesBootState.h"'))
    headers = (GTEST / "from").read_text().strip()
    r = subprocess.run(["g++", "-std=c++20", "-w", "-I%s/xbmc" % KODI, "-isystem", headers, "-isystem", headers + "/include",
                        source, LINUX / "test/TestHadesBootState.cpp", GTEST / "gtest-all.o", GTEST / "main.o", "-pthread",
                        "-o", program], capture_output=True, text=True)
    if r.returncode:
        return ["does not compile: " + r.stderr[:200]], False
    r = subprocess.run([program], capture_output=True, text=True, timeout=60)
    names = {line.split()[3].rstrip(",") for line in r.stdout.splitlines() if line.startswith("[  FAILED  ] TestHades")}
    # (a run that ends in another way, by a signal for one, says nothing of the tests)
    sound = "[  PASSED  ]" in r.stdout if r.returncode == 0 else r.returncode == 1 and bool(names)
    return sorted(names), sound


def main():
    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)
    build()
    contract()
    text = (LINUX / "HadesBootState.cpp").read_text(encoding="utf-8")
    wrong, sound = units("tree", text)
    check(sound and not wrong, "the tests of HadesBootState.cpp", wrong)
    jobs = []
    for name, old, new in MUTATIONS:
        check(text.count(old) == 1, "mutation %s applies" % name, "%d places" % text.count(old))
        jobs.append((name, text.replace(old, new)))
    with ThreadPoolExecutor(int(os.environ.get("REGRESS_JOBS", "4"))) as pool:
        for (name, _), (wrong, sound) in zip(jobs, pool.map(lambda j: units(*j), jobs)):
            check(sound and wrong, "mutation %s caught" % name, "nothing fails" if sound else "", *wrong)
    shutil.rmtree(WORK, ignore_errors=True)
    print("ALL PASSED" if not failed else "%d FAILED" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
