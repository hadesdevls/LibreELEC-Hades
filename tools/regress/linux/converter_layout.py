#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The sound of a Tiger Lake port through a converter to HDMI (linux-9845), on a model of the display."""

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
FILES = (I915, HDMI, INTEL)
I915_NAMES = ("tgl_backend_stopped", "intel_audio_component_hold_output", "intel_audio_component_output_stuck",
              "intel_audio_component_restart_output")
INTEL_NAMES = ("tgl_layout_changes", "tgl_before_open", "i915_hsw_setup_stream")


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def patched(tree, clean, work):
    """The three files with the diffs of the recipe for them, in its order"""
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
    hits = re.findall(r"^static (?:int|bool|void|struct intel_crtc \*|struct intel_crtc) ?\*?" + name +
                      r"\([^;{]*\)\n\{.*?^\}", source, re.M | re.S)
    require(len(hits) == 1, f"{name}: {len(hits)}")
    return hits[0]


def driver(files):
    times = re.findall(r"^#define TGL_CONVERTER_\w+_MS\t+\d+", files[I915], re.M)
    require(len(times) == 3, f"Times: {times}")
    return "\n\n".join(times + [function(files[I915], "tgl_converter_crtc")] +
                       [function(files[I915], n) for n in I915_NAMES] +
                       [function(files[INTEL], n) for n in INTEL_NAMES]) + "\n"


def wired(files):
    """The hook is called before the lock that a change of the ELD takes, and only a Tiger Lake codec has it"""
    body = re.search(r"^static int hdmi_pcm_open\(.*?^\}", files[HDMI], re.M | re.S).group()
    order = [body.find("spec->ops.before_open(codec);"), body.find("guard(mutex)(&spec->pcm_lock);")]
    require(0 < order[0] < order[1], f"hdmi_pcm_open: {order}")
    init = function(files[INTEL], "intel_hsw_common_init")
    require("if (codec->core.vendor_id == 0x80862812)\n\t\tspec->ops.before_open = tgl_before_open;" in init,
            "before_open is not set, or not for Tiger Lake alone")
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


# What changes, in which file, and the groups of checks that catch it
MUTANTS = [
    ("the port goes on sending", INTEL, "held = tgl_layout_changes(codec, cvt_nid, format) &&", "held = false &&",
     "speakers-7.1 ac3 eac3 truehd stereo menu steps 5.1 same 7.1-after-5.1 failed-setup comes-back no-state "
     "only-once again-later not-in-a-row passing-state no-answer power-stays"),
    ("the port is not let go", INTEL, "\tif (held)\n", "\tif (false)\n",
     "speakers-7.1 ac3 eac3 truehd stereo menu steps 5.1 same 7.1-after-5.1 failed-setup comes-back passing-state "
     "no-answer"),
    ("only up from stereo", INTEL, "((now | next) & AC_FMT_CHAN_MASK) > 1", "(next & AC_FMT_CHAN_MASK) > 1",
     "ac3 stereo steps comes-back passing-state no-answer"),
    ("stereo too", INTEL, "return now != next && ((now | next) & AC_FMT_CHAN_MASK) > 1;", "return now != next;",
     "steps stereo no-state"),
    ("the same format too", INTEL, "return now != next && ", "return ", "same 7.1-after-5.1"),
    ("any codec", INTEL, "codec->core.vendor_id != 0x80862812 || !converter_layout_hold", "!converter_layout_hold",
     "others"),
    ("the option does nothing", INTEL, "codec->core.vendor_id != 0x80862812 || !converter_layout_hold",
     "codec->core.vendor_id != 0x80862812", "others"),
    ("another stream is cut", INTEL, "READ_ONCE(spec->pcm_in_use) ||", "", "in-use no-state"),
    ("the codec stays awake", INTEL, "\tpm_runtime_put_sync_suspend(hda_codec_dev(codec));\n", "",
     "comes-back in-use no-state only-once again-later not-in-a-row power-stays"),
    ("what is on its way is cut", I915, "AUDIO_OUTPUT_ENABLE(cpu_transcoder), 0);\n\t\tmsleep(TGL_CONVERTER_FRAME_MS);",
     "AUDIO_OUTPUT_ENABLE(cpu_transcoder), 0);",
     "speakers-7.1 truehd steps 5.1 same 7.1-after-5.1 comes-back passing-state no-answer"),
    ("let go at once", I915, "/* The converter to HDMI sees a frame of the new layout's silence at each step */\n"
     "\t\tmsleep(TGL_CONVERTER_FRAME_MS);", "", "steps same"),
    ("no timestamps", I915, "\t\thsw_audio_config_update(encoder, crtc->config);\n\t\tintel_de_rmw(",
     "\t\tintel_de_rmw(",
     "speakers-7.1 ac3 eac3 truehd stereo menu steps 5.1 same 7.1-after-5.1 failed-setup comes-back passing-state "
     "no-answer"),
    ("any display", I915, "if (!display->platform.tigerlake)", "if (false)", "others"),
    ("any DisplayPort device", I915, "!drm_dp_is_branch(intel_dp->dpcd) ||", "", "others"),
    ("any converter", I915, "(intel_dp->downstream_ports[0] & DP_DS_PORT_TYPE_MASK) != DP_DS_PORT_TYPE_HDMI", "false",
     "others"),
    ("without a sink", I915, "!intel_dp_has_hdmi_sink(intel_dp)", "false", "others"),
    ("a native HDMI port", I915, "!intel_crtc_has_dp_encoder(crtc->config)", "false", "others"),
    ("the register is always read", I915, "if (!display->audio.converter.used)\n\t\treturn false;", "",
     "stereo others"),
    ("one look is enough", I915, "stuck = tgl_backend_stopped(display, &again) &&\n\t\t\t(status & again & "
     "TGL_AUD_BACKEND_STOPPED);", "again = status;", "passing-state no-answer"),
    ("no answer is a stop", I915, "*status != ~0U && ", "", "no-answer"),
    ("dark every time", I915, "if (display->audio.converter.stays ||", "if (", "only-once again-later"),
    ("never again", I915, "\tif (!stuck) {\n\t\tdisplay->audio.converter.stays = false;", "\tif (!stuck) {",
     "again-later"),
    ("one dark screen after another", I915, "restarted && time_before(", "false && time_before(", "not-in-a-row"),
    ("the power in use", I915, "if (display->audio.power_refcount) {", "if (false) {", "in-use"),
    ("too short", I915, "i < TGL_CONVERTER_OFF_MS", "i < 100", "comes-back again-later not-in-a-row"),
    ("nothing saved, yet it waits", I915, "\tif (display->restore.modeset_state) {\n\t\tintel_display_power_flush",
     "\tif (true) {\n\t\tintel_display_power_flush", "no-state"),
    ("the lock is kept", I915, " unlock:\n\tmutex_unlock(&display->audio.mutex);\n\tintel_audio_component_put_power(kdev, "
     "cookie);\n\treturn err;\n}\n\nstatic bool intel_audio_component_output_stuck", " unlock:\n\tintel_audio_component_"
     "put_power(kdev, cookie);\n\treturn err;\n}\n\nstatic bool intel_audio_component_output_stuck", "aborted"),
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
    print(f"PASS: the sound of a Tiger Lake port through a converter, {len(MUTANTS)} variants caught")


if __name__ == "__main__":
    main()
