#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""Another list of a display's sound after a hotplug, without a mode set, on i915 (linux-9917)."""

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from pcon_link import function, patched, require  # noqa: E402

DDI, DISPLAY = ("drivers/gpu/drm/i915/display/" + n for n in ("intel_ddi.c", "intel_display.c"))


def wired(files):
    """Where it is called, and that i915 turns the sound off and on for another ELD without a mode set"""
    plug = function(files[DDI], "intel_ddi_hotplug")
    require(re.search(r"intel_hdmi_reset_link\(encoder, &ctx\);.*?intel_dp_check_link_state\(intel_dp\);\n\t\t\}\n\n[^}]*?"
                      r"ret = intel_ddi_refresh_eld\(encoder, connector, &ctx\);\n\t\}\n", plug, re.S), "Not after the link")
    for name in ("audio_enabling", "audio_disabling"):
        require("memcmp(old_crtc_state->eld, new_crtc_state->eld, MAX_ELD_BYTES) != 0" in function(files[DISPLAY], name),
                f"{name}() does not look at the ELD")
    require(re.search(r"if \(!fastset\) \{\n\t\tPIPE_CONF_CHECK_BOOL\(has_audio\);\n\t\tPIPE_CONF_CHECK_BUFFER\(eld, ",
                      files[DISPLAY]), "Another ELD needs a mode set")


def run(work, name, source, expected=()):
    (work / "driver.inc").write_text(function(source, "intel_ddi_refresh_eld") + "\n")
    exe = work / "eld-refresh-test"
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-variable",
                    "-Wno-unused-but-set-variable", "-Wno-unused-function", "-include", "stddef.h", "-O1", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-I", str(work), str(HERE / "eld_refresh_test.c"), "-o", str(exe)], check=True)
    test = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60,
                          env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})       # the test counts what is left
    lines = test.stdout.splitlines()
    require(lines and re.fullmatch(r"Checks [1-9][0-9]*", lines[-1]), f"{name}: incomplete, {test.returncode} {test.stderr[-300:]}")
    failures = [line[5:] for line in lines[:-1]]
    require(sorted(failures) == sorted(expected) and test.returncode == int(bool(expected)),
            f"{name}: caught {sorted(failures)}, expected {sorted(expected)}")
    print(f"{name}: {lines[-1]}" + (", caught by " + ", ".join(failures) if failures else ""), flush=True)


MUTANTS = [
    ("a mode set for it", "\tstate->allow_modeset = false;\n", "", "picture needs-a-mode-set"),
    ("the link made again", "crtc_state->uapi.mode_changed = true;", "crtc_state->uapi.connectors_changed = true;",
     "new-list same-list locks"),
    ("the output not computed again", "\t\tcrtc_state->uapi.mode_changed = true;\n", "", "new-list same-list locks"),
    ("every hotplug", "\t\tmemcmp(now->eld, crtc_state->eld, sizeof(now->eld));\n", "\t\ttrue;\n", "new-list same-list"),
    ("a display that waits", "\t\tdrm_eld_sad_count(now->eld) &&\n", "", "waits"),
    ("an output without sound", " || !crtc_state->has_audio)", ")", "waits"),
    ("while the hotplug is held", " || connector->hpd_held)", ")", "waits"),
    ("the copy not freed", "\tkfree(now);\n", "", "memory"),
    ("the state not freed", "\tdrm_atomic_commit_put(state);\n", "", "memory"),
]


def main():
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} CLEAN_LINUX_TREE")
    tree = Path(os.environ["RG_TREE"]).resolve(strict=True)
    clean = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="eld-refresh-", dir=clean) as scratch:
        work = Path(scratch)
        files = patched(tree, clean, work, (DDI, DISPLAY), "linux-9917-")
        wired(files)
        run(work, "Patched kernel", files[DDI])
        for why, old, new, expected in MUTANTS:
            body = function(files[DDI], "intel_ddi_refresh_eld")
            require(body.count(old) == 1, f"Review the variant: {why} ({body.count(old)})")
            run(work, why, files[DDI].replace(body, body.replace(old, new)), expected.split())
    print(f"PASS: another list of a display's sound without a mode set on i915, {len(MUTANTS)} variants caught")


if __name__ == "__main__":
    main()
