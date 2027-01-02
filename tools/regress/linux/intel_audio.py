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
FILES = ("hdmi.c", "intelhdmi.c", "eld.c", "hdmi_local.h", "hdmi_eld_transport.h")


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
    baseline = unverified = None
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
                    if path.name.startswith("linux-9903-"):
                        if unverified is None:
                            unverified = sources(work)
                        fixes.append(name)
                    print(f"Applying {path.name} to {name}", flush=True)
                    subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-p1",
                                    "--no-backup-if-mismatch"], check=True, input=diff, cwd=work)
    expected = ["hdmi.c", "intelhdmi.c", "hdmi.c", "hdmi_local.h", "intelhdmi.c"]
    require(baseline and unverified and fixes == expected, f"HDMI fixes missing or reordered: {fixes}")
    return baseline, unverified, sources(work)


def one(expr, body):
    hits = re.findall(expr, body, re.M | re.S)
    require(len(hits) == 1, f"Expected one match for {expr!r}, got {len(hits)}")
    return hits[0]


def functions(source, names):
    return "\n\n".join(one(r"^(?:static )?(?:void|int|bool) " + name + r"\([^;{]*\)\n\{.*?^\}",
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
    hbr = "snd_hda_hdmi_pin_hbr_setup" if "snd_hda_hdmi_pin_hbr_setup(" in hdmi else "hdmi_pin_hbr_setup"
    return "\n\n".join([
        "static const unsigned int models[] = {" + ", ".join(i for i, _ in ids) + "};",
        re.sub(r"^#include .*$", "", files["hdmi_eld_transport.h"], flags=re.M),
        one(r"^struct hdmi_pcm \{.*?^\};", files["hdmi_local.h"]),
        functions(files["eld.c"], "snd_hdmi_eld_update_pcm_info"),
        one(r"^#define is_hbr_format\(format\) \\\n[^\n]+", hdmi),
        f"#define generic_pin_hbr_setup {hbr}",
        functions(hdmi, f"""snd_hda_hdmi_pin_id_to_pin_index hinfo_to_pcm_index hinfo_to_pin_index
                          cvt_nid_to_cvt_index {hbr} snd_hda_hdmi_setup_stream
                          hdmi_choose_cvt pin_cvt_fixup hdmi_pcm_open_no_pin hdmi_pcm_open
                          hdmi_find_pcm_slot hdmi_attach_hda_pcm hdmi_detach_hda_pcm
                          hdmi_get_pin_cvt_mux hdmi_pcm_setup_pin hdmi_pcm_reset_pin update_eld
                          snd_hda_hdmi_generic_pcm_prepare snd_hda_hdmi_generic_pcm_cleanup
                          hdmi_pcm_close"""),
        functions(intel, "intel_dev_selected") if "static bool intel_dev_selected(" in intel else "",
        functions(intel, "intel_pin_hbr_setup") if "static int intel_pin_hbr_setup(" in intel else "",
        *(functions(intel, name) for name in ("intel_pin_checked", "tgl_codec", "tgl_kin",
                                              "tgl_layout_changes", "tgl_hold_output", "tgl_pin_hbr_setup", "tgl_let_go")
          if re.search(rf"^static \w+ {name}\(", intel, re.M)),
        functions(intel, f"{restore} i915_pin_cvt_fixup i915_hsw_prepare i915_hsw_setup_stream "
                         "intel_hsw_common_init"),
    ]) + "\n"


def run(work, name, code, expected=()):
    pcm = one(r"^struct hdmi_pcm \{.*?^\};", code)
    field = "(p)->prepare_failed" if "bool prepare_failed;" in pcm else "false"
    beyond = "unsigned int rate_beyond_eld;" in pcm
    (work / "pcm.inc").write_text(f"{pcm}\n#define pcm_failed(p) {field}\n" + (
        "#define RATE_BEYOND 1\n#define set_rate_beyond(p, hz) ((p)->rate_beyond_eld = (hz))\n"
        "#define rates_beyond hdmi_eld_rates_beyond\n" if beyond else
        "#define RATE_BEYOND 0\n#define set_rate_beyond(p, hz) ((void)(p), (void)(hz))\n"
        "#define rates_beyond(rates, hz, cvt) (0U)\n"))
    (work / "driver.inc").write_text(code.replace(pcm, ""))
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
        base, unverified, fixed = patched(tree, clean, work)
        ept = [
            "ept-cost", "reselect", "select-error", "select-lost", "entry-read", "entry-confirm",
            "pin-read", "pin-invalid", "pin-write", "pin-lost", "pin-confirm", "pin-bits",
            "failed-prepare", "unsupported-state", "pending-state", "failed-eld", "failed-attach",
        ]
        before = run(work, "Before the fixes", driver(base), ept + [
            "tiger-lake", "read-count", "entry", "eligibility", "failed-commands", "rejected-open", "stale-eld",
            "playback", "mode-change", "reset", "reprepare", "single-restore",
        ])
        intermediate = run(work, "Before checking pin encoding", driver(unverified), ept)
        code = driver(fixed)
        checks = run(work, "Current driver", code)
        require(checks == before == intermediate and checks >= 17595, "Incomplete comparison")
        for why, old, new, expected in [
            ("Forget the rate beyond the ELD", "return eld_rates | (rate & cvt_rates);", "return eld_rates | (rate & 0);",
             ["rate-beyond", "rate-known"]),
            ("Offer a rate that the converter has not", "return eld_rates | (rate & cvt_rates);",
             "return eld_rates | rate;", ["rate-of-the-converter"]),
            ("Take the rate beyond for all of them", "return eld_rates | (rate & cvt_rates);", "return rate | cvt_rates;",
             ["rate-beyond", "rate-of-the-converter"]),
            ("Mistake a rate for another", "rate = SNDRV_PCM_RATE_176400;\n\t\tbreak;\n\tcase 192000:",
             "rate = SNDRV_PCM_RATE_192000;\n\t\tbreak;\n\tcase 192000:", ["rate-beyond", "rate-of-the-converter"]),
            ("Select EPT on DG1", "codec->core.vendor_id == 0x80862812 ||",
             "codec->core.vendor_id == 0x80862814 || codec->core.vendor_id == 0x80862812 ||",
             ["other-ept"]),
            ("Accept a failed entry read", "entry < 0 || dev_id < 0", "dev_id < 0", ["entry-read"]),
            ("Skip EPT device confirmation", "!intel_dev_selected(codec, nid, dev_id)",
             "false", ["reselect", "select-lost", "entry-confirm", "failed-prepare"]),
            ("Accept a malformed control", "if (ctl > 0xff)", "if (ctl == ~0U)",
             ["pin-invalid", "failed-prepare"]),
            ("Ignore the pin write error", "if (err < 0)\n\t\treturn err;\n\tctl =",
             "if (err > 0)\n\t\treturn err;\n\tctl =", ["pin-write"]),
            ("Ignore EPT readback", "return ctl == wanted ? 0 : -EIO;", "return 0;",
             ["pin-lost", "pin-confirm", "pin-bits", "failed-prepare",
              "pending-state", "failed-eld", "failed-attach"]),
            ("Retain a failed prepare", "if (res < 0) {\n\t\t\tguard(mutex)",
             "if (false) {\n\t\t\tguard(mutex)",
             ["failed-prepare", "unsupported-state", "pending-state", "failed-eld", "failed-attach"]),
            ("Restore a rejected format", "if (get_hdmi_pcm(spec, per_pin->pcm_idx)->prepare_failed)",
             "if (false)", ["failed-eld", "failed-attach"]),
            ("Retain the failure on retry", "prepare_failed = res < 0;",
             "prepare_failed |= res < 0;", ["retry-active"]),
            ("Retain the failure without a pin",
             "if (pcm_idx >= 0)\n\t\t\tget_hdmi_pcm(spec, pcm_idx)->prepare_failed",
             "if (false)\n\t\t\tget_hdmi_pcm(spec, pcm_idx)->prepare_failed", ["detached-retry"]),
            ("Retain the failure after close", "clear_bit(pcm_idx, &spec->pcm_in_use);\n"
             "\t\tget_hdmi_pcm(spec, pcm_idx)->prepare_failed = false;",
             "clear_bit(pcm_idx, &spec->pcm_in_use);", ["slot-close"]),
            ("Include DG1", "codec->core.vendor_id != 0x80862812 &&",
             "codec->core.vendor_id != 0x80862814 && codec->core.vendor_id != 0x80862812 &&",
             ["other-codecs", "read-count"]),
            ("Skip device confirmation", "!intel_dev_selected(codec, nid, per_pin->dev_id)",
             "false", ["entry", "read-count"]),
            ("Trust the entry of a port with only one", "if (entry > 0 && !dev_id)", "if (false)",
             ["single-prepare", "single-restore"]),
            ("Take any entry for the first", "return !snd_hda_get_num_devices(codec, nid);",
             "return true;", ["select-lost", "failed-prepare"]),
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
