#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The Intel sound controller whose display codec does not answer (linux-9843, linux-9844), on a model of it."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FILE = Path("sound/hda/controllers/intel.c")
NAMES = ("azx_display_codec_missing", "azx_ml_power_down", "azx_wake_display_codec", "azx_reset_link_at_shutdown")


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def patched(tree, clean, work):
    (work / FILE).parent.mkdir(parents=True)
    shutil.copyfile(clean / FILE, work / FILE)
    target = str(FILE).encode()
    for directory in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for subdir in ("", "x86", "default"):
            for path in sorted((tree / directory / subdir).glob("*.patch")):
                for diff in re.split(rb"^(?=diff --git )", path.read_bytes(), flags=re.M):
                    if diff.startswith(b"diff --git a/" + target + b" b/" + target + b"\n"):
                        print(f"Applying {path.name}", flush=True)
                        subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1", "--no-backup-if-mismatch"],
                                       check=True, input=diff, cwd=work)
    return (work / FILE).read_text()


def function(source, name):
    hits = re.findall(r"^static (?:void|bool) " + name + r"\([^;{]*\)\n\{.*?^\}", source, re.M | re.S)
    require(len(hits) == 1, f"{len(hits)} functions {name}")
    return hits[0]


def run(work, name, body):
    (work / "driver.inc").write_text("#define AZX_DISPLAY_CODEC\t2\n" + body)
    exe = work / "test"
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-sign-compare",
                    "-Wno-unused-variable", "-Wno-unused-function", "-O1",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all", "-I", str(work),
                    str(HERE / "hda_display_codec_test.c"), "-o", str(exe)], check=True)
    test = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
    require(not test.stderr, test.stderr)
    lines = test.stdout.splitlines()
    require(lines and re.fullmatch(r"Checks [1-9][0-9]*", lines[-1]) and test.returncode == int(len(lines) > 1),
            f"{name}: incomplete test, {test.stdout}")
    return lines[:-1], int(lines[-1].split()[1])


def main():
    require(len(sys.argv) == 2, f"Usage: {sys.argv[0]} CLEAN_LINUX_TREE (RG_TREE: the tree of LibreELEC)")
    tree, clean = Path(os.environ["RG_TREE"]).resolve(strict=True), Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="hda-display-", dir=clean) as scratch:
        work = Path(scratch)
        source = patched(tree, clean, work)
        # the callers: the first start of the controller, before its codecs are counted, and its shutdown
        first = source[source.index("\nstatic int azx_first_init("):]
        order = [first.index(s) for s in ("hda_intel_init_chip(chip, (probe_only[dev] & 2) == 0);",
                                          "if (!(probe_only[dev] & 2) && azx_display_codec_missing(chip))\n"
                                          "\t\tazx_wake_display_codec(chip);", "/* codec detection */")]
        require(order == sorted(order), "the display codec is not looked for where the codecs are counted")
        require("__azx_shutdown_chip(chip, !azx_reset_link_at_shutdown(chip));" in function(source, "azx_shutdown"),
                "the shutdown does not ask about the link")
        require(source.count("#define AZX_DISPLAY_CODEC\t2\n") == 1, "the address of the display codec changed")
        body = "\n\n".join(function(source, n) for n in NAMES) + "\n"
        failed, checks = run(work, "the driver", body)
        require(not failed and checks >= 150, f"{checks} checks, " + "; ".join(failed))
        print(f"The driver: {checks} checks", flush=True)
        for name, old, new, own in (
                ("a codec that answered at first is lost", "bus->codec_mask |= found;", "", "analog lost on the way"),
                ("the display is left without power", "display_power(chip, true);", "", "power"),
                ("the links are never powered down", "if (i >= 1)", "if (0)", "link"),
                ("the links are powered down in reset", "azx_ml_power_down(chip);\n\t\tazx_enter_link_reset(chip);",
                 "azx_enter_link_reset(chip);\n\t\tazx_ml_power_down(chip);", "link"),
                ("no D3", "if (i >= 2)", "if (0)", "D3"),
                ("the old mask is kept", "bus->codec_mask = 0;", "", "analog"),
                ("any controller", "chip->driver_type != AZX_DRIVER_SKL || ", "", "another controller"),
                ("links of another kind too", "& AZX_ML_HDA_LCAP_ALT)", "& 0)", "link"),
                ("a shutdown outside of a virtual machine", "\t\tboot_cpu_has(X86_FEATURE_HYPERVISOR) &&\n", "",
                 "shutdown"),
                ("a shutdown with a codec awake", " &&\n\t\t!azx_bus(chip)->codec_powered", "", "shutdown")):
            require(old in body, f"{name}: the variant is not made")
            failed, _ = run(work, name, body.replace(old, new))
            require(any(line.startswith(f"FAIL {own}:") for line in failed), f"{name}: not caught")
            print(f"{name}: caught by {len(failed)}", flush=True)
    print("PASS: display codec of an Intel controller")


if __name__ == "__main__":
    main()
