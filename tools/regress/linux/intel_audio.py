#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the kernel's HDMI PCM and i915 pin paths with a simulated codec."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


HERE = Path(__file__).resolve().parent
AUDIO = Path("sound/hda/codecs/hdmi")
FILES = ("hdmi.c", "intelhdmi.c", "eld.c", "hdmi_eld_transport.h")


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def sources(root):
    return {name: (root / AUDIO / name).read_text() for name in FILES}


def patched(tree, clean, work):
    """Apply only complete diffs for these files in recipe order, starting with upstream."""
    (work / AUDIO).mkdir(parents=True)
    for name in FILES[:-1]:
        shutil.copyfile(clean / AUDIO / name, work / AUDIO / name)
    baseline = None
    fixes = []
    for directory in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for subdir in ("", "x86", "default"):
            for path in sorted((tree / directory / subdir).glob("*.patch")):
                changes = re.split(rb"^(?=diff --git )", path.read_bytes(), flags=re.M)
                for diff in changes:
                    name = next((f for f in FILES if
                                 b"+++ b/" + str(AUDIO / f).encode() + b"\n" in diff), None)
                    if not name:
                        continue
                    target = str(AUDIO / name).encode()
                    header = b"diff --git a/" + target + b" b/" + target + b"\n"
                    require(diff.startswith(header), f"Unexpected file diff in {path}")
                    if path.name.startswith(("linux-9894-", "linux-9895-")):
                        if baseline is None:
                            baseline = sources(work)
                        fixes.append(name)
                    print(f"Applying {path.name} to {name}", flush=True)
                    subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1",
                                    "--no-backup-if-mismatch"], check=True, input=diff, cwd=work)
    require(fixes == ["hdmi.c", "intelhdmi.c"], f"HDMI fixes missing or reordered: {fixes}")
    return baseline, sources(work)


def one(expr, body):
    hits = re.findall(expr, body, re.M | re.S)
    require(len(hits) == 1, f"Expected one match for {expr!r}, got {len(hits)}")
    return hits[0]


def functions(source, names):
    return "\n\n".join(one(r"^(?:static )?(?:void|int) " + name + r"\([^;{]*\)\n\{.*?^\}",
                           source) for name in names.split())


def driver(files):
    hdmi, intel = files["hdmi.c"], files["intelhdmi.c"]
    # Test every sibling in each model, including future additions to these tables.
    ids = re.findall(r'HDA_CODEC_ID_MODEL\((0x[0-9a-f]+),\s*"[^"]+",\s*MODEL_(TGL|ADLP)\)', intel)
    require(("0x80862812", "TGL") in ids and ("0x8086281c", "ADLP") in ids and
            len(ids) >= 14 and len(ids) == len(set(ids)), f"Unexpected HDA models: {ids}")
    for name, expected in (("probe_i915_tgl_hdmi", "intel_hsw_common_init("),
                           ("probe_i915_adlp_hdmi", "probe_i915_tgl_hdmi("),
                           ("intel_hsw_common_init", "spec->ops.pin_cvt_fixup = i915_pin_cvt_fixup;")):
        require(expected in functions(intel, name), f"Review changed callback wiring in {name}")
    restore = one(r"^static void (\w+_restore_pin_out)\(", intel)
    return "\n\n".join([
        "static const unsigned int models[] = {" + ", ".join(i for i, _ in ids) + "};",
        re.sub(r"^#include .*$", "", files["hdmi_eld_transport.h"], flags=re.M),
        functions(files["eld.c"], "snd_hdmi_eld_update_pcm_info"),
        one(r"^#define is_hbr_format\(format\) \\\n[^\n]+", hdmi),
        functions(hdmi, """snd_hda_hdmi_pin_id_to_pin_index hinfo_to_pcm_index hinfo_to_pin_index
                          cvt_nid_to_cvt_index hdmi_pin_hbr_setup snd_hda_hdmi_setup_stream
                          hdmi_choose_cvt pin_cvt_fixup hdmi_pcm_open_no_pin hdmi_pcm_open
                          hdmi_find_pcm_slot hdmi_attach_hda_pcm hdmi_detach_hda_pcm
                          hdmi_get_pin_cvt_mux hdmi_pcm_setup_pin hdmi_pcm_reset_pin update_eld
                          snd_hda_hdmi_generic_pcm_prepare hdmi_pcm_close"""),
        functions(intel, f"{restore} i915_pin_cvt_fixup i915_hsw_prepare i915_hsw_setup_stream"),
    ]) + "\n"


def run(work, name, code, expected=()):
    (work / "driver.inc").write_text(code)
    exe = work / "intel-audio-test"
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                    "-O1", "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    "-I", str(work), str(HERE / "intel_audio_test.c"), "-o", str(exe)], check=True)
    test = subprocess.run([str(exe)], capture_output=True, text=True)
    require(not test.stderr, test.stderr)
    lines = test.stdout.splitlines()
    require(lines and re.fullmatch(r"Checks [1-9][0-9]*", lines[-1]), "Incomplete HDMI test")
    failures = sorted(lines[:-1])
    require(failures == sorted("FAIL " + s for s in expected) and
            test.returncode == int(bool(expected)),
            f"{name}: unexpected result {test.returncode}, {test.stdout}")
    caught = " caught " + ", ".join(expected) if expected else ""
    print(f"{name} {lines[-1]}{caught}", flush=True)
    return int(lines[-1].split()[1])


def main():
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} CLEAN_LINUX_TREE")
    tree = Path(os.environ["RG_TREE"]).resolve(strict=True)
    clean = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="intel-audio-", dir=clean) as scratch:
        work = Path(scratch)
        base, fixed = patched(tree, clean, work)
        before = run(work, "Before the fixes", driver(base), [
            "tiger-lake", "read-count", "entry", "eligibility", "failed-commands", "rejected-open", "stale-eld",
            "playback", "mode-change", "reset", "reprepare",
        ])
        code = driver(fixed)
        checks = run(work, "Current driver", code)
        require(checks == before and checks >= 14400, "Incomplete comparison")
        for why, old, new, expected in [
            ("Include DG1", "codec->core.vendor_id != 0x80862812 &&",
             "codec->core.vendor_id != 0x80862814 && codec->core.vendor_id != 0x80862812 &&",
             ["other-codecs", "read-count"]),
            ("Skip device confirmation", "snd_hda_get_dev_select(codec, nid) != per_pin->dev_id",
             "false", ["entry", "read-count"]),
            ("Ignore monitor presence", "!per_pin->sink_eld.monitor_present ||", "",
             ["eligibility"]),
            ("Lose a control bit", " ctl | PIN_OUT);", " (ctl & ~0x80) | PIN_OUT);",
             ["tiger-lake", "alder-lake"]),
            ("Retain a rejected PCM", "hinfo->nid = 0;\n\t\t\treturn -ENODEV;",
             "set_bit(pcm_idx, &spec->pcm_in_use);\n\t\t\treturn -ENODEV;",
             ["rejected-open", "stale-eld"]),
        ]:
            require(code.count(old) == 1, f"Review negative control: {why}")
            count = run(work, why, code.replace(old, new), expected)
            require(count == checks, f"Checks skipped: {why}")
    print("PASS: Intel HDMI audio")


if __name__ == "__main__":
    main()
