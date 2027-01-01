#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The HDMI-CEC and the light bar of the Steam Machine (linux-9990, linux-9992), on a model of its controller."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
CEC = Path("drivers/media/cec/platform/cros-ec/cros-ec-cec.c")
NOTIFIER = Path("drivers/media/cec/core/cec-notifier.c")
LIGHT = Path("drivers/leds/rgb/leds-steam-machine.c")
CONFIG = Path("projects/Generic/linux/linux.x86_64.conf")


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def patched(tree, clean, work):
    """The two drivers and the notifier as the recipe leaves them, each change applied with no fuzz"""
    for file in (CEC, NOTIFIER):
        (work / file).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(clean / file, work / file)
    for directory in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for subdir in ("", "x86", "default"):
            for path in sorted((tree / directory / subdir).glob("*.patch")):
                for diff in re.split(rb"^(?=diff --git )", path.read_bytes(), flags=re.M):
                    if any(diff.startswith(f"diff --git a/{f} b/{f}\n".encode()) for f in (CEC, NOTIFIER, LIGHT)):
                        print(f"Applying {path.name}", flush=True)
                        subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1", "--no-backup-if-mismatch"],
                                       check=True, input=diff, cwd=work)
    return {f: (work / f).read_text() for f in (CEC, NOTIFIER, LIGHT)}


def one(pattern, source, what):
    hits = re.findall(pattern, source, re.M | re.S)
    require(len(hits) == 1, f"{len(hits)} of {what}")
    return hits[0]


def parts(sources):
    cec = sources[CEC]
    out = [one(r"^#define CEC_MSGS_PER_EVENT\s+\d+$", cec, "CEC_MSGS_PER_EVENT") if "CEC_MSGS_PER_EVENT" in cec else "",
           '#define DRV_NAME "cros-ec-cec"',
           one(r"^struct cros_ec_cec_port \{.*?^\};", cec, "struct cros_ec_cec_port"),
           one(r"^struct cros_ec_cec \{.*?^\};", cec, "struct cros_ec_cec"),
           one(r"^static void cros_ec_cec_received_message\(.*?^\}", cec, "cros_ec_cec_received_message()"),
           one(r"^static void cros_ec_cec_read_message\(.*?^\}", cec, "cros_ec_cec_read_message()"),
           one(r"^struct cec_dmi_match \{.*?^#else$", cec, "the PCs that it knows")[:-len("#else")],
           one(r"^static int cros_ec_cec_init_port\(.*?^\}", cec, "cros_ec_cec_init_port()")]
    notifier = sources[NOTIFIER]
    begin = notifier.index("struct cec_notifier {")
    end = notifier.index("struct device *cec_notifier_parse_hdmi_phandle(")
    light = re.sub(r"^#include <linux/.*\n", "", sources[LIGHT], flags=re.M)
    return {"cec.inc": "\n\n".join(out) + "\n", "notifier.inc": notifier[begin:end],
            "light.inc": light + "\n#undef DRV_NAME\n"}


def run(work, name, files):
    for file, text in files.items():
        (work / file).write_text(text)
    exe = work / "test"
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-sign-compare", "-Wno-unused-parameter",
                    "-Wno-unused-function", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(work), "-I", str(HERE), str(HERE / "steam_machine_test.c"), "-o", str(exe)], check=True)
    test = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
    lines = test.stdout.splitlines()
    require(not test.stderr and lines and re.fullmatch(r"Checks [1-9][0-9]*", lines[-1]) and
            test.returncode == int(len(lines) > 1), f"{name}: incomplete test, {test.stdout}{test.stderr}")
    return lines[:-1], int(lines[-1].split()[1])


VARIANTS = (
    ("another PC", "light.inc", "\tif (!dmi_check_system(bar_machines))\n\t\treturn -ENODEV;\n", ""),
    ("a controller that is not there", "light.inc", "inb(REG_CONTROL) == 0xff)\n\t\treturn -ENODEV;",
     "inb(REG_CONTROL) == 0xff)\n\t\t(void)0;"),
    ("the color of the owner not read", "light.inc", "if (inb(REG_FIRMWARE) & BIT(0)) {", "if (0) {"),
    ("black taken for a color", "light.inc", "if (own[0] || own[1] || own[2])", "if (1)"),
    ("the light of the power button changed", "light.inc", "inb(REG_CONTROL) | CONTROL_SCALE", "CONTROL_SCALE"),
    ("off written over the colors", "light.inc", "\t\toutb(0, REG_ENABLE);\n\t\treturn;\n", "\t\toutb(0, REG_SCALE);\n\t\treturn;\n"),
    ("what it did read again each time", "light.inc", "\tif (!bar->ours) {\n", "\tif (1) {\n"),
    ("nothing after the sleep", "light.inc", "\t\tbar_show(bar, bar->wanted);\n", "\t\t(void)0;\n"),
    ("a brightness that waits comes after it is given back", "light.inc",
     "\tflush_work(&bar->mc.led_cdev.set_brightness_work);\n", ""),
    ("the LED class turns it off as it goes", "light.inc", "\tbar->mc.led_cdev.flags = LED_RETAIN_AT_SHUTDOWN;\n", ""),
    ("what its firmware keeps written", "light.inc", "#define REG_SCALE\t0xe79", "#define REG_SCALE\t0xde9"),
    ("a color past the end", "light.inc", "min(bar->rgb[i % 3].intensity, 255u)", "bar->rgb[i % 3].intensity"),
    ("the Steam Machine not known", "cec.inc", '\t{ "Valve", "Fremont", "0000:03:00.0", NULL },\n', ""),
    ("an output with a name that its card does not give", "cec.inc", "\tconst char *conn = NULL;\n",
     '\tconst char *conn = "Port C";\n'),
    ("a second port of a PC with one output", "cec.inc", "if (conns ? !conn : port_num) {", "if (conns && !conn) {"),
    ("one message for each event, as before", "cec.inc", "i < CEC_MSGS_PER_EVENT;", "i < 1;"),
    ("messages without an end", "cec.inc", "i < CEC_MSGS_PER_EVENT;", "1;"),
    ("the end of the messages said as an error", "cec.inc", "\t\t\tif (!i)\n", ""),
)


def main():
    require(len(sys.argv) == 2, "steam_machine.py <clean files of the kernel>")
    tree = Path(os.environ["RG_TREE"])
    config = (tree / CONFIG).read_text().splitlines()
    for line in ("CONFIG_CEC_CROS_EC=m", "CONFIG_LEDS_STEAM_MACHINE=m", "CONFIG_CROS_EC=m", "CONFIG_LEDS_CLASS_MULTICOLOR=m"):
        name = line[:-1]
        require(line in config or name + "y" in config, f"{CONFIG} does not have {line}")
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        files = parts(patched(tree, Path(sys.argv[1]), work))
        fails, checks = run(work, "the drivers", files)
        print("\n".join(fails + [f"the drivers: {checks} checks"]))
        require(not fails, "the drivers are wrong")
        for name, file, old, new in VARIANTS:
            require(files[file].count(old) == 1, f"{name}: {files[file].count(old)} places")
            fails, _ = run(work, name, {**files, file: files[file].replace(old, new)})
            require(fails, f"{name}: NOT caught")
            print(f"{name}: caught by {len(fails)} ({fails[0][6:]})")
    print("PASS: HDMI-CEC and light bar of the Steam Machine")


if __name__ == "__main__":
    main()
