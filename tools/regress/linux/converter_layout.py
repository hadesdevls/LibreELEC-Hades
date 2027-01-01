#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The sound of a port of Tiger Lake's display through a converter to HDMI (linux-9845), on a model of the display."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
I915 = "drivers/gpu/drm/i915/display/intel_audio.c"
HDMI = "sound/hda/codecs/hdmi/hdmi.c"
INTEL = "sound/hda/codecs/hdmi/intelhdmi.c"
DDI = "drivers/gpu/drm/i915/display/intel_ddi.c"
FILES = (I915, HDMI, INTEL, DDI)
I915_NAMES = ("tgl_backend_stopped", "intel_audio_component_hold_output", "intel_audio_output_enabled",
              "intel_audio_component_output_stuck", "intel_audio_component_restart_output", "hsw_audio_codec_disable")
HDMI_NAMES = ("snd_hda_hdmi_pin_hbr_setup", "snd_hda_hdmi_setup_stream", "snd_hda_hdmi_generic_pcm_prepare")
INTEL_NAMES = ("intel_dev_selected", "intel_pin_hbr_setup", "intel_pin_checked", "tgl_codec", "tgl_layout_changes",
               "tgl_hold_output", "tgl_pin_hbr_setup", "tgl_let_go", "tgl_before_open", "i915_hsw_prepare",
               "i915_hsw_setup_stream", "intel_hsw_common_init")


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def patched(tree, clean, work):
    """The files with the diffs of the recipe for them, in its order"""
    for name in FILES:
        (work / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(clean / name, work / name)
    ours = False
    for directory in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for subdir in ("", "x86", "default"):
            for path in sorted((tree / directory / subdir).glob("*.patch")):
                for diff in re.split(rb"^(?=diff --git )", path.read_bytes(), flags=re.M):
                    if not any(b"\n+++ b/" + name.encode() + b"\n" in diff for name in FILES):
                        continue
                    ours |= path.name.startswith("linux-9845-")
                    subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1", "-s",
                                    "--no-backup-if-mismatch"], check=True, input=diff, cwd=work)
    require(ours, "linux-9845 is missing")
    return {name: (work / name).read_text() for name in FILES}


def function(source, name):
    hits = re.findall(r"^(?:static )?(?:int|bool|void|struct intel_crtc \*|struct intel_crtc) ?\*?" + name +
                      r"\([^;{]*\)\n\{.*?^\}", source, re.M | re.S)
    require(len(hits) == 1, f"{name}: {len(hits)}")
    return hits[0]


def driver(files):
    times = re.findall(r"^#define TGL_CONVERTER_\w+_MS\t+\d+", files[I915], re.M)
    require(len(times) == 3, f"Times: {times}")
    hbr = re.findall(r"^#define is_hbr_format\(format\) \\\n[^\n]+", files[HDMI], re.M)
    require(len(hbr) == 1, f"is_hbr_format: {hbr}")
    return "\n\n".join(times + hbr + [function(files[I915], "tgl_converter_crtc")] +
                       [function(files[I915], n) for n in I915_NAMES] +
                       [function(files[HDMI], n) for n in HDMI_NAMES] +
                       [function(files[INTEL], n) for n in INTEL_NAMES]) + "\n"


def wired(files):
    """What no included function shows: the lock of the first hook, what is offered, and who asks for the state"""
    body = re.search(r"^static int hdmi_pcm_open\(.*?^\}", files[HDMI], re.M | re.S).group()
    order = [body.find("spec->ops.before_open(codec);"), body.find("guard(mutex)(&spec->pcm_lock);")]
    require(0 < order[0] < order[1], f"hdmi_pcm_open: {order}")
    require("return intel_audio_output_enabled(display, cpu_transcoder);" in
            function(files[DDI], "intel_ddi_is_audio_enabled"), "The check of the state reads the register alone")
    for op in ("hold_output", "output_stuck", "restart_output"):
        require(files[I915].count(f"\t.{op} = intel_audio_component_{op},\n") == 1, f"{op} is not offered")


def run(work, name, code, expected=()):
    (work / "driver.inc").write_text(code)
    exe = work / "converter-layout-test"
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                    "-Wno-unused-variable", "-Wno-unused-but-set-variable", "-Wno-sign-compare", "-O1", "-fsanitize=undefined",
                    "-fno-sanitize-recover=all", "-I", str(work), str(HERE / "converter_layout_test.c"),
                    "-o", str(exe)], check=True)
    test = subprocess.run([str(exe)], capture_output=True, text=True)
    if "aborted" in expected:
        require(test.returncode < 0, f"{name}: not stopped, {test.stdout}")
        print(f"{name}: stopped")
        return
    lines = test.stdout.splitlines()
    require(lines and re.fullmatch(r"Checks [1-9][0-9]*", lines[-1]), f"{name}: incomplete, {test.returncode}")
    failures = [line[5:] for line in lines[:-1]]
    require(sorted(failures) == sorted(expected) and test.returncode == int(bool(expected)),
            f"{name}: caught {sorted(failures)}, expected {sorted(expected)}")
    print(f"{name}: {lines[-1]}" + (", caught by " + ", ".join(failures) if failures else ""), flush=True)


# The groups with a change of layout
EVERY = ("speakers-7.1 ac3 eac3 truehd stereo menu steps 5.1 same 7.1-after-5.1 failed-setup cleaned-up two-speakers "
         "pin undeclared comes-back passing-state no-answer kin means-else")

# What changes, in which file, and the groups of checks that catch it
MUTANTS = [
    ("the port goes on sending", INTEL, "if (!converter_layout_hold || !tgl_layout_changes(",
     "if (true || !tgl_layout_changes(",
     EVERY + " mode-set pin-refused no-state only-once again-later not-in-a-row power-stays"),
    ("the port stops with the infoframe out", HDMI,
     "\t\tif (spec->ops.before_layout)\n\t\t\tspec->ops.before_layout(codec, per_pin, format);\n", "",
     EVERY + " mode-set pin-refused no-state only-once again-later not-in-a-row power-stays"),
    ("the port is not let go", INTEL, "if (per_pin && per_pin->output_held) {", "if (false) {",
     EVERY + " mode-set pin-refused again-later state"),
    ("only up from stereo", INTEL, "return sent > 1 || (now & AC_FMT_CHAN_MASK) > 1;", "return false;",
     "ac3 stereo steps cleaned-up two-speakers pin undeclared kin means-else comes-back passing-state no-answer"),
    ("only what it sends", INTEL, "return sent > 1 || (now & AC_FMT_CHAN_MASK) > 1;", "return sent > 1;", "two-speakers"),
    ("what it sends is not looked at", INTEL, "return sent > 1 || (now", "return (now", "cleaned-up"),
    ("stereo too", INTEL, "return sent > 1 || (now & AC_FMT_CHAN_MASK) > 1;", "return now != next;",
     "steps stereo no-state kin"),
    ("the same format too", INTEL, "\treturn now != next;", "\treturn true;", "same 7.1-after-5.1"),
    ("any codec", INTEL, "\tif (tgl_codec(codec)) {", "\tif (true) {", "others"),
    ("the option does nothing", INTEL, "!converter_layout_hold || !tgl_layout_changes(", "!tgl_layout_changes(",
     "others"),
    ("the pin read while the port is stopped", INTEL, "if (!per_pin || !per_pin->output_held)", "if (true)",
     "truehd failed-setup mode-set pin pin-refused undeclared kin means-else comes-back"),
    ("an encoding that stays", INTEL, "\tper_pin->held_ctl &= ~AC_PINCTL_EPT;\n", "",
     "stereo cleaned-up pin undeclared kin means-else comes-back passing-state"),
    ("what the pin has is taken as good", INTEL, "if (ctl != per_pin->held_ctl) {", "if (false) {", "pin"),
    ("a pin that takes nothing is not refused", INTEL, "return intel_pin_checked(codec) ? -EIO : 0;\n}\n\n/*\n * Hades: when",
     "return 0;\n}\n\n/*\n * Hades: when", "pin-refused"),
    ("the stopped port reads as off", I915, "display->audio.converter.held |= BIT(cpu_transcoder);", "", "state"),
    ("stopped for ever", I915, "\t\tdisplay->audio.converter.held &= ~BIT(cpu_transcoder);\n\t\tmsleep(",
     "\t\tmsleep(", "state"),
    ("on with the display off", I915, "\tdisplay->audio.converter.held &= ~BIT(cpu_transcoder);\n\n\t/*", "\t/*",
     "mode-set"),
    ("Tiger Lake alone", INTEL, "\tcase 0x80862814: /* DG1 */\n\tcase 0x80862815: /* Alder Lake-S */\n"
     "\tcase 0x80862816: /* Rocket Lake */\n\tcase 0x80862818: /* Raptor Lake-S */\n", "", "kin means-else pin pin-refused"),
    ("the display of Tiger Lake alone", I915, "DISPLAY_VER(display) != 12", "!display->platform.tigerlake",
     "kin others means-else"),
    ("a register taken as known", I915, "display->platform.tigerlake || (!stopped && status != ~0U)", "true",
     "means-else"),
    ("no answer makes it known", I915, "(!stopped && status != ~0U)", "!stopped", "means-else"),
    ("known only at the first change", I915, "if (display->platform.tigerlake || (!stopped",
     "if (display->platform.tigerlake || (!display->audio.converter.used && !stopped", "kin"),
    ("another stream is cut", INTEL, "READ_ONCE(spec->pcm_in_use) ||", "", "in-use no-state"),
    ("the codec stays awake", INTEL, "\tpm_runtime_put_sync_suspend(hda_codec_dev(codec));\n", "",
     "comes-back in-use no-state only-once again-later not-in-a-row power-stays kin"),
    ("what is on its way is cut", I915, "AUDIO_OUTPUT_ENABLE(cpu_transcoder), 0);\n\t\tmsleep(TGL_CONVERTER_FRAME_MS);",
     "AUDIO_OUTPUT_ENABLE(cpu_transcoder), 0);",
     "speakers-7.1 truehd steps 5.1 same 7.1-after-5.1 failed-setup cleaned-up two-speakers pin undeclared kin "
     "means-else comes-back passing-state no-answer"),
    ("let go at once", I915, "/* The converter to HDMI sees a frame of the new layout's silence at each step */\n"
     "\t\tmsleep(TGL_CONVERTER_FRAME_MS);", "", "steps same"),
    ("no timestamps", I915, "\t\thsw_audio_config_update(encoder, crtc->config);\n\t\tintel_de_rmw(",
     "\t\tintel_de_rmw(", EVERY),
    ("any display", I915, "if (DISPLAY_VER(display) != 12)", "if (false)", "others"),
    ("only a converter that says so", I915, "(drm_dp_is_branch(intel_dp->dpcd) &&", "(true &&", "undeclared"),
    ("any converter", I915, "(intel_dp->downstream_ports[0] & DP_DS_PORT_TYPE_MASK) != DP_DS_PORT_TYPE_HDMI", "false",
     "others"),
    ("any DisplayPort device", I915, "!intel_dp_has_hdmi_sink(intel_dp)", "false", "others"),
    ("a native HDMI port", I915, "!intel_crtc_has_dp_encoder(crtc->config)", "false", "others"),
    ("the register is always read", I915, "!display->audio.converter.used || !display->audio.converter.known", "false",
     "stereo others means-else"),
    ("one look is enough", I915, "stuck = tgl_backend_stopped(display, &again) &&\n\t\t\t(status & again & "
     "TGL_AUD_BACKEND_STOPPED);", "again = status;", "passing-state no-answer"),
    ("no answer is a stop", I915, "*status != ~0U && ", "", "no-answer"),
    ("dark every time", I915, "if (display->audio.converter.stays ||", "if (", "only-once again-later"),
    ("never again", I915, "\tif (!stuck) {\n\t\tdisplay->audio.converter.stays = false;", "\tif (!stuck) {",
     "again-later"),
    ("one dark screen after another", I915, "restarted && time_before(", "false && time_before(", "not-in-a-row"),
    ("the power in use", I915, "if (display->audio.power_refcount) {", "if (false) {", "in-use"),
    ("too short", I915, "i < TGL_CONVERTER_OFF_MS", "i < 100", "comes-back again-later not-in-a-row kin"),
    ("nothing saved, yet it waits", I915, "\tif (display->restore.modeset_state) {\n\t\tintel_display_power_flush",
     "\tif (true) {\n\t\tintel_display_power_flush", "no-state"),
    ("the lock is kept", I915, " unlock:\n\tmutex_unlock(&display->audio.mutex);\n\tintel_audio_component_put_power(kdev, "
     "cookie);\n\treturn err;\n}\n\n/*\n * Hades: whether that", " unlock:\n\tintel_audio_component_"
     "put_power(kdev, cookie);\n\treturn err;\n}\n\n/*\n * Hades: whether that", "aborted"),
]


def main():
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} CLEAN_LINUX_TREE")
    tree = Path(os.environ["RG_TREE"]).resolve(strict=True)
    clean = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="converter-layout-", dir=clean) as scratch:
        work = Path(scratch)
        files = patched(tree, clean, work)
        wired(files)
        run(work, "Patched kernel", driver(files))
        for why, name, old, new, expected in MUTANTS:
            require(files[name].count(old) == 1, f"Review the variant: {why} ({files[name].count(old)})")
            run(work, why, driver({**files, name: files[name].replace(old, new)}), expected.split())
    print(f"PASS: the sound of a port of Tiger Lake's display through a converter, {len(MUTANTS)} variants caught")


if __name__ == "__main__":
    main()
