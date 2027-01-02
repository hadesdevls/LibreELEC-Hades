#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""The HDMI link of a converter around Dolby Vision on i915 (linux-9916), on a model of the converter."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
I915 = "drivers/gpu/drm/i915/display/"
DP, DDI, TYPES, POLICY = (I915 + n for n in ("intel_dp.c", "intel_ddi.c", "intel_display_types.h",
                                             "intel_dv_pcon_policy.h"))
HELPER, DPCD = "drivers/gpu/drm/display/drm_dp_helper.c", "include/drm/display/drm_dp.h"
FILES = (DP, DDI, TYPES, POLICY, HELPER, DPCD)
OWN = (POLICY,)     # not in Linux
HELPERS = ("drm_dp_pcon_frl_prepare", "drm_dp_pcon_is_frl_ready", "drm_dp_pcon_frl_configure_1",
           "drm_dp_pcon_frl_configure_2", "drm_dp_pcon_frl_enable", "drm_dp_pcon_hdmi_link_active",
           "drm_dp_pcon_hdmi_link_mode")
NAMES = ("intel_dp_pcon_get_frl_mask", "intel_dp_pcon_set_frl_mask", "intel_dp_hdmi_sink_max_frl",
         "intel_dp_pcon_is_frl_trained", "intel_dp_pcon_start_frl_training", "intel_dp_is_hdmi_2_1_sink",
         "intel_dp_pcon_set_tmds_mode", "intel_dp_check_frl_training", "intel_dp_pcon_dv_trains_frl",
         "intel_dp_pcon_dv_in_tmds", "intel_dp_pcon_set_hdmi_link", "intel_dp_handle_hdmi_link_status_change")


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def patched(tree, clean, work, names=FILES, patch="linux-9916-"):
    """The files with the diffs of the recipe for them, in its order, the patch among them"""
    for name in (n for n in names if n not in OWN):
        (work / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(clean / name, work / name)
    ours = False
    for directory in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for subdir in ("", "x86", "default"):
            for path in sorted((tree / directory / subdir).glob("*.patch")):
                for diff in re.split(rb"^(?=diff --git )", path.read_bytes(), flags=re.M):
                    if not any(b"\n+++ b/" + name.encode() + b"\n" in diff for name in names):
                        continue
                    ours |= path.name.startswith(patch)
                    subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1", "-s",
                                    "--no-backup-if-mismatch"], check=True, input=diff, cwd=work)
    require(ours, f"{patch} is missing")
    return {name: (work / name).read_text() for name in names}


def function(source, name):
    hits = re.findall(r"^(?:static(?: inline)?[ \n])?[a-z_ ]+[ \n]\*?" + name + r"\([^;{]*\)\n\{.*?^\}", source, re.M | re.S)
    require(len(hits) == 1, f"{name}: {len(hits)}")
    return hits[0]


def driver(files):
    return "\n\n".join([function(files[HELPER], n) for n in HELPERS] +
                       [function(files[POLICY], "intel_dv_pcon_trains_frl")] +
                       [function(files[DP], n) for n in NAMES]) + "\n"


def wired(files):
    """Who calls it, and what no included function shows"""
    calls = {n: ("intel_dp_pcon_set_hdmi_link(intel_dp, crtc_state);" in function(files[DDI], n),
                 "intel_dp_check_frl_training" in function(files[DDI], n))
             for n in ("mtl_ddi_pre_enable_dp", "tgl_ddi_pre_enable_dp", "hsw_ddi_pre_enable_dp")}
    require(calls == {"mtl_ddi_pre_enable_dp": (True, False), "tgl_ddi_pre_enable_dp": (True, False),
                      "hsw_ddi_pre_enable_dp": (False, False)}, f"Who trains the converter changed: {calls}")
    enable = function(files[DDI], "intel_ddi_pre_enable_dp")
    require(re.search(r"DISPLAY_VER\(display\) >= 14\)\n\t\tmtl_.*?DISPLAY_VER\(display\) >= 12\)\n\t\ttgl_.*?\n\telse\n\t\thsw_",
                      enable, re.S), "Which display trains the converter changed")
    require("\tif (intel_dp_pcon_dv_in_tmds(intel_dp, crtc_state))\n\t\treturn;\n" in
            function(files[DP], "intel_dp_pcon_dsc_configure"), "The converter is told to compress over TMDS")
    config = function(files[DP], "intel_dp_pcon_dv_compute_config")
    limit = re.search(r"if \(intel_dp_pcon_dv_trains_frl\(intel_dp\) &&\n\s+intel_dp_tmds_clock_valid\(intel_dp, "
                      r"mode->crtc_clock, 8, INTEL_OUTPUT_FORMAT_RGB,\n\s+true\) != MODE_OK\) \{.*?return -EINVAL;", config, re.S)
    require(limit and limit.end() < config.index("drm_hdmi_avi_infoframe_from_display_mode"), "A mode that TMDS does not take")
    require("intel_dp_pcon_dv_trains_frl(intel_dp)" in function(files[DP], "intel_dp_pcon_dv_verdict"),
            "The lists count for a converter that nobody has seen switch")


def run(work, name, files, expected=()):
    (work / "driver.inc").write_text(driver(files))
    (work / "dpcd.inc").write_text("\n".join(re.findall(r"^# ?define DP_PCON_\w+[ \t].*$|^#define DP_PCON_\w+[ \t].*$",
                                                        files[DPCD], re.M)) + "\n")
    (work / "frl.inc").write_text(re.search(r"^struct intel_dp_pcon_frl \{.*?^\};", files[TYPES], re.M | re.S).group() + "\n")
    exe = work / "pcon-link-test"
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                    "-Wno-unused-variable", "-Wno-unused-but-set-variable",
                    "-Wno-sign-compare", "-O1", "-fsanitize=undefined",
                    "-fno-sanitize-recover=all", "-I", str(work), str(HERE / "pcon_link_test.c"), "-o", str(exe)], check=True)
    test = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
    lines = test.stdout.splitlines()
    require(lines and re.fullmatch(r"Checks [1-9][0-9]*", lines[-1]), f"{name}: incomplete, {test.returncode}")
    failures = [line[5:] for line in lines[:-1]]
    require(sorted(failures) == sorted(expected) and test.returncode == int(bool(expected)),
            f"{name}: caught {sorted(failures)}, expected {sorted(expected)}")
    print(f"{name}: {lines[-1]}" + (", caught by " + ", ".join(failures) if failures else ""), flush=True)


# What changes, in which file, and the groups of checks that catch it
MUTANTS = [
    ("the film in FRL", DP, "if (!intel_dp_pcon_dv_in_tmds(intel_dp, crtc_state)) {", "if (true) {",
     "film back first stays-frl no-answer no-frl-after another-display"),
    ("every output in TMDS", DP, "return crtc_state->infoframes.hdmi.vendor.any.oui == HDMI_DOLBY_IEEE_OUI && dv->signal &&\n",
     "return (crtc_state || dv) &&\n", "menus film back stays-frl no-answer once-more no-frl-after another-display as-before"),
    ("trained as if it still were", DP, "\tintel_dp->frl.is_trained = false;\n\tintel_dp->frl.tmds_for_dv = true;\n",
     "\tintel_dp->frl.tmds_for_dv = true;\n", "film back link-lost once-more no-frl-after"),
    ("the switch is not read back", DP, "mode == DP_PCON_HDMI_MODE_TMDS,", "true,", "stays-frl"),
    ("no way back where it does not switch", DP, "\tintel_dp_check_frl_training(intel_dp);\n\tdrm_warn(display->drm,\n\t\t "
     "\"[CONNECTOR:%d:%s] DVBRIDGE: the HDMI link of the converter did not go to TMDS",
     "\tdrm_warn(display->drm,\n\t\t \"[CONNECTOR:%d:%s] DVBRIDGE: the HDMI link of the converter did not go to TMDS", "stays-frl"),
    ("one try after the film", DP, "\t\t\treturn;\n\t\tintel_dp_check_frl_training(intel_dp);\n\t\tif (intel_dp->frl.is_trained)",
     "\t\t\treturn;\n\t\tif (intel_dp->frl.is_trained)", "once-more no-frl-after"),
    ("said after every output", DP, "\t\tintel_dp->frl.tmds_for_dv = false;\n", "", "back"),
    ("a display that takes no FRL blamed", DP, "\t\tif (!intel_dp_pcon_dv_trains_frl(intel_dp))\n\t\t\treturn;\n", "", "another-display"),
    ("before display version 12 too", POLICY, "return display_ver >= 12 && ", "return (display_ver || true) && ", "before-12"),
    ("a converter that keeps its link to itself", POLICY, "pcon_max_frl > 0 && source_ctl && sink_hdmi21;",
     "((void)source_ctl, pcon_max_frl > 0) && sink_hdmi21;", "left-alone"),
    ("a display of HDMI 2.0", POLICY, "source_ctl && sink_hdmi21;", "((void)sink_hdmi21, source_ctl);", "left-alone another-display"),
]


def main():
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} CLEAN_LINUX_TREE")
    tree = Path(os.environ["RG_TREE"]).resolve(strict=True)
    clean = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="pcon-link-", dir=clean) as scratch:
        work = Path(scratch)
        files = patched(tree, clean, work)
        wired(files)
        run(work, "Patched kernel", files)
        for why, name, old, new, expected in MUTANTS:
            require(files[name].count(old) == 1, f"Review the variant: {why} ({files[name].count(old)})")
            run(work, why, {**files, name: files[name].replace(old, new)}, expected.split())
    print(f"PASS: the HDMI link of a converter around Dolby Vision on i915, {len(MUTANTS)} variants caught")


if __name__ == "__main__":
    main()
