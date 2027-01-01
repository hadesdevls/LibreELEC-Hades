# SPDX-License-Identifier: GPL-2.0-or-later
"""Run only the stack collector with a simulated clock and a stand-in for the debugger."""
import os
import subprocess
import tempfile
from pathlib import Path


def check(script, shell):
    head = script.index("single_stacktrace()\n")
    func = script[head:script.index("\ndetect_crash_loop()", head)]
    # Keep every path and every action confined to a fixture. No debugger, manager or unlink.
    assert func.count("/usr/bin/systemd-run") == 1
    assert func.count('/proc/uptime') == 2
    assert func.count('rm -f "$core"') == 1
    func = (func.replace('/usr/bin/systemd-run', 'manager')
            .replace('/storage/.config/debug.enhanced', 'enhanced')
            .replace('/proc/uptime', 'clock', 1)
            .replace('/proc/uptime', 'tick')
            .replace('rm -f "$core"', 'printf "%s\\n" "$core" >> done'))
    fake = r'''
FILE=log
manager() {
  printf '%s\n' "$SYSTEMD_BUS_TIMEOUT" "$@" >> args
  printf '118.00 0\n' > tick
  case "$1" in --quiet) ;; *) return 9;; esac
  if [ "$MODE" = partial ]; then
    printf '#0  simulated partial frame\n'
    return 1
  fi
  if [ "$MODE" = two ]; then
    printf '104.25 0\n' > tick
    if [ -f args.once ]; then return 5; fi
    : > args.once
  fi
  if [ "$MODE" != empty ]; then printf '#0  simulated frame\n'; fi
}
'''
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        cores = root / "inputs"
        cores.mkdir()
        (cores / "core.other.1.2").touch()
        (cores / "core.link.kodi.bin.1.2").symlink_to("core.other.1.2")
        (cores / "core.dir.kodi.bin.1.2").mkdir()

        def run(mode):
            for name in ("log", "args", "done"):
                (root / name).write_text('')
            for name in ("clock", "tick"):
                (root / name).write_text('100.12 0\n')
            proc = subprocess.run([*shell, '-eu', '-c', fake + func + '\nsingle_stacktrace inputs\n'],
                                  cwd=root, env={"PATH": "/usr/bin:/bin", "MODE": mode},
                                  capture_output=True, timeout=5, check=True)
            assert not proc.stdout and not proc.stderr
            return [(root / x).read_text().splitlines() for x in ("log", "args", "done")]

        assert run("none") == [[], [], []]
        first = "core.!usr!lib!kodi!kodi.bin.120.1"
        second = "core.a name$X.kodi.bin.135.1"
        (cores / first).touch()
        normal, args, removed = run('normal')
        assert removed == ["inputs/" + first] and normal[-1].startswith("#0 ")
        assert args[:5] == ['3s', '--quiet', '--wait', '--pipe', '--collect']
        for arg in ("DefaultDependencies=no", "PrivateDevices=yes", "PrivateNetwork=yes",
                    "NoNewPrivileges=yes", "ProtectSystem=strict", "LimitCORE=0",
                    "TimeoutStartSec=3s", "RuntimeMaxSec=18s", "TimeoutStopSec=2s"):
            assert arg in args and args.index(arg) > 0 and args[args.index(arg) - 1] == "-p", arg
        assert "--expand-environment=no" in args and "--setenv=DEBUGINFOD_URLS=" in args
        i = args.index('/usr/bin/gdb')
        assert args[i+1:] == ['-nx', '--batch', '-iex', 'set auto-load off', '/usr/lib/kodi/kodi.bin',
                             '--core=inputs/' + first, '-ex', 'bt', '-ex', 'thread apply all bt']
        assert run('empty')[0][-1].startswith("No stack frames")
        partial, _, _ = run("partial")
        assert partial[1].startswith('#0 ') and len(partial) == 3 and "status 1" in partial[2]
        (root / 'enhanced').touch()
        (cores / second).touch()
        log, args, removed = run('two')
        assert removed == ["inputs/" + first, "inputs/" + second]
        assert '--core=inputs/' + second in args and 'RuntimeMaxSec=14s' in args
        assert args[-8:] == ['-ex', 'thread apply all bt full', '-ex', 'info registers',
                             '-ex', 'set print asm-demangle on', '-ex', 'disassemble']
        assert "status 5" in log[-2] and log[-1].startswith("No stack frames")
        log, args, removed = run("limit")
        assert len(removed) == 2 and args.count('/usr/bin/gdb') == 1
        assert log[-1].endswith('time limit.')


if __name__ == '__main__':
    import sys
    check(Path(sys.argv[1]).read_text(), sys.argv[2:] or ['/bin/sh'])
    print("PASS stack collection, isolated device list, timing and reporting")
