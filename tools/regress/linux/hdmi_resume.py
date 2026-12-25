#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the Intel HDMI hotplug and blocking repair paths with a simulated receiver."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
DISPLAY = Path("drivers/gpu/drm/i915/display")
FILES = ("intel_ddi.c", "intel_hdmi.c", "intel_display_driver.c", "intel_display_types.h",
         "intel_hdmi_scdc_settle.h", "drm_hdmi_descrambling.h")
HEADERS = Path("include/drm")


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def restore(tree, clean, tmp):
    """Reconstruct the sources in Generic kernel recipe order."""
    dest = tmp / DISPLAY
    dest.mkdir(parents=True)
    (tmp / HEADERS / "display").mkdir(parents=True)
    # what the header takes from this one is in the test
    (tmp / HEADERS / "display/drm_scdc_helper.h").write_text("")
    for name in FILES[:-2]:
        shutil.copyfile(clean / DISPLAY / name, dest / name)
    for folder in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for arch in ("", "x86", "default"):
            for patch in sorted((tree / folder / arch).glob("*.patch")):
                parts = re.split(rb"^(?=--- (?:a/\S+|/dev/null)\n\+\+\+ b/)", patch.read_bytes(),
                                 flags=re.M)
                for part in parts[1:]:
                    change = re.split(rb"^diff --git ", part, maxsplit=1, flags=re.M)[0]
                    for name in FILES:
                        where = HEADERS if name.startswith("drm_") else DISPLAY
                        rel = str(where / name).encode()
                        if b"+++ b/" + rel + b"\n" not in change:
                            continue
                        check(change.startswith((b"--- a/" + rel + b"\n", b"--- /dev/null\n")),
                              f"Unexpected header in {patch}")
                        subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1",
                                        "--no-backup-if-mismatch", "--silent"], input=change,
                                       cwd=tmp, check=True)
    return dest


def one(source, pattern):
    matches = re.findall(pattern, source, re.M | re.S)
    check(len(matches) == 1, f"{len(matches)} matches for {pattern!r}")
    return matches[0]


def fn(src, name):
    return one(src, r"^(?:static )?(?:bool|int|void|long|enum drm_connector_status)\s+" +
               name + r"\([^;{}]*\)\n\{.*?^\}")


def extract(folder):
    ddi, hdmi, driver, types = [(folder / name).read_text() for name in FILES[:-2]]
    pm = "to_intel_atomic_state(state)->resume_outputs = true;"
    check(driver.count(pm) == 1 and pm in fn(driver, "intel_display_driver_pm_resume"),
          "Resume must be marked at system restore only")
    check("bool resume_outputs;" in types and "bool hdmi_resumed;" in types,
          "Missing resume state")
    check("module_param(hdmi_resume_relink, uint, 0644);" in ddi and "resume = intel_hdmi_resume_relink(READ_ONCE(hdmi_resume_relink)," in ddi,
          "Unexpected resume parameter")
    detect = fn(hdmi, "intel_hdmi_detect")
    check("WRITE_ONCE(connector->hdmi_resumed, false);" in detect,
          "A disconnect must end resume")
    rise = one(detect, r"^\tif \(connector->hpd_down\).*?^\tconnector->hpd_held = false;")
    check(detect.index(rise) < detect.index("intel_hdmi_set_edid(") <
          detect.index("intel_hdmi_hpd_high("), "Include only the low period, not the EDID read")
    en = fn(ddi, "intel_ddi_enable_hdmi")
    check(en.index("intel_hdmi_relink_off(") < en.index("intel_hdmi_handle_sink_scrambling("),
          "Keep the port off before programming the link")
    check(en.index("intel_hdmi_relink_off(") < en.index("intel_hdmi_mode_change_off(") <
          en.index("intel_hdmi_handle_sink_scrambling("),
          "A change of mode counts what a relink kept the port off")
    check(en.index("intel_hdmi_handle_sink_scrambling(") <
          en.index("intel_hdmi_descrambling_set_up("), "Ask the sink once the link is sent")
    check(ddi.count("drm_hdmi_descrambling_hotplug(&connector->hdmi_descrambling);") == 1,
          "A hotplug must be told to the descrambling")
    enable = one(en, r"^\tWRITE_ONCE\(to_intel_connector\(connector\)->hdmi_resumed,.*?"
                     r"output_set_up, true\);")
    disable = one(fn(ddi, "intel_ddi_post_disable_hdmi"),
                  r"^\t\tWRITE_ONCE\(connector->hdmi_resumed, false\);.*?output_off, true\);.*?"
                  r"^\t\tconnector->output_off_link\.vtotal = [^;]*;")
    parts = [one(ddi, r"^static unsigned int hdmi_resume_relink;"),
             one(ddi, r"^static unsigned int hdmi_relink_off_ms = \d+;"),
             one(ddi, r"^static int hdmi_change_off_ms = -?\d+;"),
             one(ddi, r"^static unsigned int scdc_settle_ms = \d+;"),
             one(ddi, r"^static bool scdc_recheck = true;"),
             one(ddi, r"^static unsigned int hdmi_descrambling = [^;]*;"),
             one(hdmi, r"^static unsigned int hpd_hold_ms = \d+;"),
             one(ddi, r"^#define HDMI_SCDC_LOOKS\s+\d+"),
             one(ddi, r"^#define HDMI_SCDC_DEFERRED_LOOKS\s+\d+")]
    parts.extend(fn(ddi, name) for name in
                 ("intel_hdmi_since_relink", "intel_hdmi_relink_off", "intel_hdmi_mode_change_off", "hdmi_scdc_look_again",
                  "intel_hdmi_scdc_settle", "intel_hdmi_relink_repair",
                  "intel_hdmi_descrambling_set_up", "intel_hdmi_descrambling_lost",
                  "intel_hdmi_reset_link"))
    parts.extend(fn(hdmi, name) for name in
                 ("intel_hdmi_hpd_low", "intel_hdmi_hpd_hold", "intel_hdmi_hpd_high"))
    parts.extend(("static void record_rise(struct intel_connector *connector)\n{\n" +
                  "\tstruct intel_display *display = to_intel_display(connector);\n" + rise + "\n}",
                  "static void record_disable(struct intel_connector *connector,\n"
                  "        const struct intel_crtc_state *old_crtc_state)\n{\n" +
                  disable + "\n}",
                  "static void record_enable(struct intel_connector *connector,\n"
                  "        const struct intel_atomic_state *state, const struct intel_crtc_state *crtc_state)"
                  "\n{\n" + enable + "\n}"))
    return "\n\n".join(parts) + "\n"


# The other way (issue #78): what the off time at a change of mode must not be, each caught by a scenario
MUTANTS = {
    "never": ("link.inc", "\tmsleep(off - since);\n", ""),
    "whole-again": ("link.inc", "\tmsleep(off - since);\n", "\tmsleep(off);\n"),
    "any-display": ("intel_hdmi_scdc_settle.h",
                    "phys_addr == INTEL_HDMI_NO_PHYS_ADDR || !(phys_addr & 0x0fff)", "phys_addr > 0x20000"),
    "no-address": ("intel_hdmi_scdc_settle.h", "phys_addr == INTEL_HDMI_NO_PHYS_ADDR || ", ""),
    "same-timing": ("intel_hdmi_scdc_settle.h", "same_timing || from_khz", "from_khz"),
    "any-clock": ("intel_hdmi_scdc_settle.h", " || apart >= to_khz / 100", ""),
    "off-long-ago": ("link.inc", "!READ_ONCE(connector->output_off) ||\n"
                     "\t    time_after_eq(jiffies, off_at + msecs_to_jiffies(off))", "0"),
    "clock-not-kept": ("link.inc", "output_off_link.port_clock = old_crtc_state->port_clock",
                       "output_off_link.port_clock = 594000 + 0 * old_crtc_state->port_clock"),
}


def build(tmp, folder, out, warnings=("-Wall", "-Wextra", "-Werror")):
    subprocess.run(["gcc", "-std=c11", *warnings, "-O2", "-I", str(tmp),
                    "-I", str(folder), "-I", str(tmp / "include"),
                    str(HERE / "hdmi_resume_test.c"), "-o", str(out)], check=True)


def main():
    with tempfile.TemporaryDirectory() as path:
        tmp = Path(path)
        folder = restore(Path(os.environ["RG_TREE"]), Path(sys.argv[1]), tmp)
        (tmp / "link.inc").write_text(extract(folder))
        binary = tmp / "hdmi"
        build(tmp, folder, binary)
        subprocess.run([str(binary)], check=True, timeout=10)
        for name, (path, old, new) in MUTANTS.items():
            path = (tmp if path == "link.inc" else folder) / path
            text = path.read_text()
            check(text.count(old) == 1, f"mutant {name} does not apply")
            path.write_text(text.replace(old, new))
            build(tmp, folder, binary, ("-w",))
            run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
            path.write_text(text)
            check(run.returncode < 0 and "Assertion" in run.stderr and "change:" in run.stdout,
                  f"mutant {name} not caught by the changes of mode")
        print(f"{len(MUTANTS)} mutants of the off time at a change of mode caught")
    print("PASS: Intel HDMI resume")


if __name__ == "__main__":
    main()
