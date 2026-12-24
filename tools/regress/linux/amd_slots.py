#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check HDMI packet positions and the amdgpu connector capability. No DRM device needed."""

from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile


ROOT = Path("drivers/gpu/drm/amd/display")
FILES = {"amdgpu_dm/amdgpu_dm.c", "amdgpu_dm/amdgpu_dm.h", "amdgpu_dm/amdgpu_dm_connector.c",
         "include/signal_types.h", "include/dal_types.h"}


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def apply(source):
    # DIO and HPO here already have the recipe's patches from dcn_packets.py.
    tree = Path(os.environ["RG_TREE"])
    seen = set()
    for directory in ("packages/linux/patches", "projects/Generic/patches/linux"):
        for variant in ("", "x86", "default"):
            for path in sorted((tree / directory / variant).glob("*.patch")):
                for part in re.split(b"^(?=diff --git )", path.read_bytes(), flags=re.M):
                    header = part.split(b"\n", 1)[0]
                    file = header.split(b" b/", 1)[-1]
                    if file not in {str(ROOT / f).encode() for f in FILES}:
                        continue
                    require(header == b"diff --git a/" + file + b" b/" + file and
                            b"\n+++ b/" + file + b"\n" in part, f"Review {path.name}")
                    subprocess.run(["patch", "--batch", "--forward", "--fuzz=0", "-s", "-p1",
                                    "--no-backup-if-mismatch"], input=part, cwd=source, check=True)
                    if path.name.startswith("linux-9993-"):
                        seen.add(Path(file.decode()).name)
    require(seen == {"amdgpu_dm.c", "amdgpu_dm.h", "amdgpu_dm_connector.c"}, "Missing AMD patch")


def body(text, first):
    require(text.count(first) == 1, first)
    start = text.index(first)
    return text[start:text.index("\n}", start) + 2]


def packets(display):
    # Include the SPD packet for FreeSync as well as HDMI Forum VRR's VTEM.
    expected = {"dio/dcn20": (4, 6, 7), "dio/dcn30": (3, 6, 7), "dio/dcn42": (3, 6, 7),
                "dio/dcn60": (3, 6, 7), "hpo/dcn30": (3, 12, 13), "hpo/dcn401": (3, 12, 13)}
    actual = {}
    for directory in ("dio", "hpo"):
        for p in (display / "dc" / directory).glob("dcn*/*stream_encoder.c"):
            text = p.read_text()
            name = str(p.parent.relative_to(display / "dc"))
            if name == "dio/dcn10":
                continue
            entries = re.findall(r"\w+_update_hdmi_info_packet\(\w+,\s*(\d+),\s*&info_frame->(\w+)\)", text)
            if not entries:
                continue
            require(name not in actual, f"Another HDMI writer in {name}")
            for field in ("spd", "vtem", "hdr10plus"):
                require(sum(k == field for _, k in entries) == 1, f"Missing or duplicated {field} in {name}")
            slots = {k: int(i) for i, k in entries}
            used = [slots[k] for k in ("spd", "vtem", "hdr10plus")]
            require(all(sum(int(i) == v for i, _ in entries) == 1 for v in used),
                    f"HDMI slot reused in {name}")
            require("if (info_frame->hdr10plus.valid || enc->hdr10plus_sent)" in text and
                    "enc->hdr10plus_sent = info_frame->hdr10plus.valid;" in text and
                    "enc->hdr10plus_sent = false;" in text, f"Update and stop in {name}")
            actual[name] = tuple(used)
    require(actual == expected, f"Review HDMI encoder coverage {actual}")
    print("Checked HDMI packet assignments", sorted(actual.items()))


def exercise(display, work):
    dm = display / "amdgpu_dm"
    init = (dm / "amdgpu_dm.c").read_text()
    connector = (dm / "amdgpu_dm_connector.c").read_text()
    mode = body(init, "int amdgpu_dm_mode_config_init(struct amdgpu_device *adev)")
    require(re.search(r'hdr10plus_vrr_property\s*=\s*drm_property_create_bool\('
                      r'adev_to_drm\(adev\),\s*DRM_MODE_PROP_IMMUTABLE,\s*"AMD_HDR10PLUS_VRR"\)', mode),
            "A single immutable flag is required")
    require(init.count('"AMD_HDR10PLUS_VRR"') == 1, "Property count")
    attach = body(connector, "void amdgpu_dm_connector_init_helper(")
    require(re.search(r'if \(!aconnector->mst_root\) \{\s*drm_connector_attach_vrr_capable_property'
                      r'\(&aconnector->base\);\s*if \(dm->hdr10plus_vrr_property &&\s*'
                      r'aconnector->base.vrr_capable_property &&\s*'
                      r'dm->ddev->mode_config.hdr10plus_vsif_property &&\s*'
                      r'dm_has_hdr10plus_vrr\(dm, connector_type, link\)\)\s*'
                      r'drm_object_attach_property\(&aconnector->base.base,\s*'
                      r'dm->hdr10plus_vrr_property, 1\);', attach), "Connector guards")
    inc = display / "include"
    signals = (inc / "signal_types.h").read_text()
    helper = body(connector, "static bool dm_has_hdr10plus_vrr(")
    program = "#include <stdbool.h>\n#include <stddef.h>\n"
    program += body((inc / "dal_types.h").read_text(), "enum dce_version {") + ";\n"
    program += "enum signal_type { SIGNAL_TYPE_HDMI_TYPE_A, SIGNAL_TYPE_HDMI_FRL, OTHER };\n"
    for label in ("tmds_", "frl_", ""):
        program += body(signals, f"static inline bool dc_is_hdmi_{label}signal(") + "\n"
    program += """
enum { DRM_MODE_CONNECTOR_HDMIA, HDMIB, DP, EDP };
struct dc_link { enum signal_type connector_signal; };
struct ctx { enum dce_version dce_version; };
struct dc { struct ctx *ctx; };
struct amdgpu_display_manager { struct dc *dc; };
""" + helper + """
int main(void)
{
    struct ctx ctx;
    struct dc dc = {&ctx};
    struct amdgpu_display_manager dm = {&dc};
    const struct amdgpu_display_manager none = {NULL};
    int failures = 0;
    for (int v = DCE_VERSION_UNKNOWN; v <= DCN_VERSION_MAX; ++v) {
        ctx.dce_version = v;
        for (int port = DRM_MODE_CONNECTOR_HDMIA; port <= EDP; ++port)
            for (int s = 0; s <= OTHER; ++s) {
                struct dc_link link = {s};
                const bool expected = v > DCN_VERSION_1_01 && v < DCN_VERSION_MAX &&
                                      port == DRM_MODE_CONNECTOR_HDMIA && s != OTHER;
                failures += dm_has_hdr10plus_vrr(&dm, port, &link) != expected;
                failures += dm_has_hdr10plus_vrr(&none, port, &link);
                failures += dm_has_hdr10plus_vrr(&dm, port, NULL);
            }
    }
    return failures != 0;
}
"""
    changes = [("DCN_VERSION_2_0 &&", "DCN_VERSION_1_0 &&"),
               ("<= DCN_VERSION_6_0;", "<= DCN_VERSION_MAX;"),
               ("type != DRM_MODE_CONNECTOR_HDMIA", "type == HDMIB"),
               ("!dc_is_hdmi_signal(link->connector_signal)", "link->connector_signal == SIGNAL_TYPE_HDMI_FRL")]
    for pair in [None, *changes]:
        code = program
        if pair:
            require(helper.count(pair[0]) == 1, pair[0])
            code = program.replace(*pair)
        binary = work / "check"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-x", "c", "-", "-o", binary],
                       input=code, text=True, check=True)
        require(subprocess.run([binary], timeout=5).returncode == int(pair is not None),
                f"Unexpected connector verdict {pair}")


if __name__ == "__main__":
    source = Path(sys.argv[1]).resolve()
    apply(source)
    packets(source / ROOT)
    with tempfile.TemporaryDirectory(dir=source) as tmp:
        exercise(source / ROOT, Path(tmp))
    print("PASS: AMD HDMI slots and admission")
