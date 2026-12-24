#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The pixel clock and the audio clock of every CTA-861 and HDMI mode on amdgpu over TMDS.

hdmi_clock.py <source> [table]    the kernel source of the recipe, before its patches; RG_TREE: the LibreELEC tree

The functions of the driver that make both clocks, taken from its source with the patches of the recipe and without
those that change dce_clock_source.c, run on every mode of drm_edid.c at its two rates, in each encoding and depth
that TMDS carries. The exact clock of a mode is not read from the driver: it is the size of the whole picture by the
rate of CTA-861, 24, 30, 60... or that by 1000/1001. What must hold: no clock further from the exact one than before;
those that are whole kHz the same as before; the picture against the sound within half of the 100 Hz of the display
core; nothing changed on another link. And the other way: each mutant is caught.
"""

from fractions import Fraction
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

DISPLAY = "drivers/gpu/drm/amd/display/"
CLOCK = DISPLAY + "dc/dce/dce_clock_source.c"
HEADER = DISPLAY + "dc/dce/dce_clock_source.h"
AUDIO = DISPLAY + "dc/dce/dce_audio.c"
DM = DISPLAY + "amdgpu_dm/amdgpu_dm_connector.c"
EDID = "drivers/gpu/drm/drm_edid.c"
FILES = (CLOCK, HEADER, AUDIO, DM, EDID)
DIRS = ("packages/linux/patches", "packages/linux/patches/x86", "packages/linux/patches/default",
        "projects/Generic/patches/linux", "projects/Generic/patches/linux/x86", "projects/Generic/patches/linux/default")
RATES = [Fraction(r) / d for r in (24, 25, 30, 48, 50, 60, 100, 120, 200, 240) for d in (1, Fraction(1001, 1000))]

# file, what is there, what is put in its place
MUTANTS = {
    "table-90": (CLOCK, "{89910, 89920, 90000, 1000, 1001}", "{89910, 90000, 90000, 1000, 1001}"),
    "no-guard": (CLOCK, "return exact <= rate + 10 && rate <= exact + 10 ? exact : rate;", "return exact;"),
    "guard-of-2d": (CLOCK, "exact <= rate + 10 && rate <= exact + 10", "exact <= rate + 5 && rate <= exact + 5"),
    "never-exact": (CLOCK, "return exact <= rate + 10 && rate <= exact + 10 ? exact : rate;", "return rate;"),
    "cut-to-khz": (CLOCK, "e->div_factor / 2, e->div_factor);", "e->div_factor / 2, e->div_factor) / 10 * 10;"),
    "factors": (CLOCK, "* 10 * e->mult_factor +\n\t\t\t\t      e->div_factor / 2, e->div_factor);",
                "* 10 * e->div_factor +\n\t\t\t\t      e->mult_factor / 2, e->mult_factor);"),
    "deep-below": (CLOCK, "\tif (pix_clk_100hz % 10)\n\t\tclk_100hz += 5;\n", ""),
    "deep-every-rate": (CLOCK, "\tif (pix_clk_100hz % 10)\n\t\tclk_100hz += 5;\n", "\tclk_100hz += 5;\n"),
    "deep-to-100hz": (CLOCK, "return clk_100hz - clk_100hz % 10;", "return clk_100hz;"),
    "every-link": (DM, "if (dc_is_hdmi_tmds_signal(stream->signal))\n\t\ttiming_out->pix_clk_100hz =",
                   "if (stream)\n\t\ttiming_out->pix_clk_100hz ="),
    "not-applied": (DM, "if (dc_is_hdmi_tmds_signal(stream->signal))\n\t\ttiming_out->pix_clk_100hz =",
                    "if (!stream)\n\t\ttiming_out->pix_clk_100hz ="),
}


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def restore(tree, clean, dest, without):
    """The files with what each patch of the recipe changes in them, in the order of scripts/unpack."""
    for name in FILES:
        (dest / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(clean / name, dest / name)
    left = []
    for folder in DIRS:
        for patch in sorted((tree / folder).glob("*.patch")):
            parts = re.split(rb"^(?=diff --git )", patch.read_bytes(), flags=re.M)[1:]
            names = [p.split(b"\n", 1)[0].split(b" b/", 1)[-1].decode() for p in parts]
            if CLOCK in names and without:
                left.append(patch.name)
                continue
            for name, part in zip(names, parts):
                if name in FILES:
                    subprocess.run(["patch", "-d", str(dest), "-p1", "-F0", "-s", "--no-backup-if-mismatch"],
                                   input=part, check=True)
    return left


def one(source, pattern, what):
    found = re.findall(pattern, source, re.M | re.S)
    check(len(found) == 1, f"{what}: {len(found)} times in the source")
    return found[0]


def function(source, name):
    return one(source, r"^(?:static |const |unsigned |struct |void |uint32_t |int )[^;{}]*?\b" + name +
               r"\s?\([^;{}]*\)\n\{\n.*?^\}\n", name)


def program(src):
    """The C program: the code of the driver, with the few names around it."""
    text = {name: (src / name).read_text() for name in FILES}
    clock, dm, edid = text[CLOCK], text[DM], text[EDID]
    exact, deep = "get_video_optimized_pix_clk_100hz", "dce112_deep_color_clk_100hz"
    fill = one(dm, r"^\tif \(aconnector && amdgpu_dm_is_freesync_video_mode\(mode_in, aconnector\).*?"
               r"(?=^\ttiming_out->aspect_ratio = )", "the timing of a stream")
    # not the comments, nor the sizes, which only the clock is made after
    fill = re.sub(r"^\t\ttiming_out->(?!pix_clk_100hz).*\n", "", fill, flags=re.M)
    code = [SHIM,
            one(text[HEADER], r"^struct pixel_rate_range_table_entry \{.*?^\};\n", "the entry of the table"),
            one(clock, r"^const struct pixel_rate_range_table_entry video_optimized_pixel_rates\[\] = \{.*?^\};\n",
                "the table of rates"),
            function(clock, "look_up_in_video_optimized_rate_tlb"),
            function(clock, exact) if exact in clock else "",
            function(clock, deep) if deep in clock else "",
            function(clock, "dce112_get_pix_clk_dividers_helper"),
            function(clock, "dcn3_get_pix_clk_dividers"),
            function(text[AUDIO], "get_azalia_clock_info_hdmi"),
            "static void fill(struct dc_crtc_timing *timing_out, const struct stream *stream,\n"
            "\t\t const struct drm_display_mode *mode_in, const void *aconnector, const void *connector)\n{\n"
            + fill + "}\n"]
    for name in ("edid_cea_modes_1", "edid_cea_modes_193", "edid_4k_modes"):
        code.append(one(edid, r"^static const struct drm_display_mode " + name + r"\[\] = \{.*?^\};\n", name))
    code += [function(edid, "cea_mode_alternate_clock"), function(edid, "hdmi_mode_alternate_clock"), MAIN]
    return "\n".join(code)


SHIM = r"""
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define DIV_ROUND_CLOSEST(x, d) (((x) + (d) / 2) / (d))
#define DC_LOG_ERROR(...) ((void)0)
#define TO_DCE110_CLK_SRC(cs) ((struct dce110_clk_src *)(cs))
#define DRM_MODE_FLAG_3D_FRAME_PACKING 1
enum signal_type { SIGNAL_TYPE_HDMI_TYPE_A, SIGNAL_TYPE_HDMI_FRL, SIGNAL_TYPE_DISPLAY_PORT };
enum dc_color_depth { COLOR_DEPTH_888, COLOR_DEPTH_101010, COLOR_DEPTH_121212, COLOR_DEPTH_161616 };
struct drm_display_mode {
	const char *name; int type, clock, hdisplay, hsync_start, hsync_end, htotal, hskew;
	int vdisplay, vsync_start, vsync_end, vtotal, vscan, flags, picture_aspect_ratio, crtc_clock;
};
#define DRM_MODE(nm, t, c, hd, hss, hse, ht, hsk, vd, vss, vse, vt, vs, f) \
	.name = nm, .type = 0, .clock = (c), .hdisplay = (hd), .htotal = (ht), .vdisplay = (vd), .vtotal = (vt), \
	.vscan = (vs), .flags = (f)
/* of a mode, only what its clock is made from */
enum { DRM_MODE_TYPE_DRIVER, DRM_MODE_FLAG_PHSYNC = 0, DRM_MODE_FLAG_NHSYNC = 0, DRM_MODE_FLAG_PVSYNC = 0,
       DRM_MODE_FLAG_NVSYNC = 0, DRM_MODE_FLAG_INTERLACE = 0, DRM_MODE_FLAG_DBLCLK = 0,
       HDMI_PICTURE_ASPECT_4_3 = 0, HDMI_PICTURE_ASPECT_16_9 = 0, HDMI_PICTURE_ASPECT_64_27 = 0,
       HDMI_PICTURE_ASPECT_256_135 = 0 };
struct dc_crtc_timing { uint32_t pix_clk_100hz; };
struct stream { enum signal_type signal; };
struct clock_source { int id; };
struct dce110_clk_src { struct clock_source base; };
struct pixel_clk_params {
	uint32_t requested_pix_clk_100hz; enum signal_type signal_type; enum dc_color_depth color_depth;
};
struct pll_settings { uint32_t actual_pix_clk_100hz, adjusted_pix_clk_100hz, calculated_pix_clk_100hz; };
struct azalia_clock_info { uint32_t audio_dto_phase, audio_dto_module; };
static bool freesync_mode, packed;
static uint64_t div_u64(uint64_t n, uint32_t d) { return n / d; }
static bool dc_is_hdmi_tmds_signal(enum signal_type s) { return s == SIGNAL_TYPE_HDMI_TYPE_A; }
static bool amdgpu_dm_is_freesync_video_mode(const void *m, const void *c) { (void)m; (void)c; return freesync_mode; }
static int amdgpu_dm_stereo_layout(const void *c, const void *m)
{ (void)c; (void)m; return packed ? DRM_MODE_FLAG_3D_FRAME_PACKING : 0; }
static int drm_mode_vrefresh(const struct drm_display_mode *m)
{
	int num = m->clock, den = m->htotal * m->vtotal;
	return (int)(((long long)num * 1000 + den / 2) / den);
}
"""

MAIN = r"""
/* a stream as amdgpu makes it: DM fills its timing, the resource pool asks for its clock (half for 4:2:0) */
static void stream(const char *set, unsigned vic, const struct drm_display_mode *m, int clock, bool fp, bool half,
		   int depth, enum signal_type signal)
{
	struct drm_display_mode mode = *m;
	struct stream s = { .signal = signal };
	struct dc_crtc_timing t = { 0 };
	struct pixel_clk_params p = { .signal_type = signal, .color_depth = (enum dc_color_depth)depth };
	struct pll_settings now = { 0 }, old = { 0 };
	struct azalia_clock_info audio = { 0 };
	struct dce110_clk_src src = { { 0 } };
	int dummy;

	mode.clock = clock;
	mode.crtc_clock = fp ? clock * 2 : clock;
	packed = fp;
	fill(&t, &s, &mode, &dummy, &dummy);
	p.requested_pix_clk_100hz = half ? t.pix_clk_100hz / 2 : t.pix_clk_100hz;
	dcn3_get_pix_clk_dividers(&src.base, &p, &now);
	dce112_get_pix_clk_dividers_helper(&src, &old, &p);
	get_azalia_clock_info_hdmi(p.requested_pix_clk_100hz, p.requested_pix_clk_100hz, &audio);
	const struct pixel_rate_range_table_entry *e = look_up_in_video_optimized_rate_tlb(p.requested_pix_clk_100hz / 10);
	double dto = e ? (double)e->target_pixel_rate_khz * 1000 * e->mult_factor / e->div_factor : 0;

	printf("%s %u %d %d %d %d %d %d %d %d %d %u %u %u %.3f\n", set, vic, mode.hdisplay, mode.vdisplay, m->htotal,
	       m->vtotal, clock, fp, half, depth, signal, now.actual_pix_clk_100hz, old.actual_pix_clk_100hz,
	       audio.audio_dto_module, dto);
}

static void modes(const char *set, unsigned first, const struct drm_display_mode *m, unsigned n,
		  unsigned int (*alternate)(const struct drm_display_mode *))
{
	for (unsigned i = 0; i < n; i++) {
		unsigned int other;

		if (!m[i].clock)
			continue;
		other = alternate(&m[i]);
		for (int k = 0; k < (other == (unsigned)m[i].clock ? 1 : 2); k++)
			for (int fs = 0; fs < 2; fs++)
				for (int v = 0; v < 8; v++) {	/* 0-5: 8, 10, 12 bits, whole and half; 6: 3D; 7: DP */
					if (v == 6 && m[i].vdisplay < 720)
						continue;
					freesync_mode = fs;
					stream(set, first + i, &m[i], k ? (int)other : m[i].clock, v == 6, v >= 3 && v < 6,
					       v < 6 ? v % 3 : 0, v == 7 ? SIGNAL_TYPE_DISPLAY_PORT : SIGNAL_TYPE_HDMI_TYPE_A);
				}
	}
}

int main(void)
{
	static const struct drm_display_mode odd = { DRM_MODE("", 0, 74180, 1920, 0, 0, 2750, 0, 1080, 0, 0, 1125, 0, 0) };

	modes("cta", 1, edid_cea_modes_1, ARRAY_SIZE(edid_cea_modes_1), cea_mode_alternate_clock);
	modes("cta", 193, edid_cea_modes_193, ARRAY_SIZE(edid_cea_modes_193), cea_mode_alternate_clock);
	modes("hdmi", 0, edid_4k_modes, ARRAY_SIZE(edid_4k_modes), hdmi_mode_alternate_clock);
	freesync_mode = false;
	stream("own", 0, &odd, 74180, false, false, 0, SIGNAL_TYPE_HDMI_TYPE_A);
	return 0;
}
"""


def run(src, tmp):
    c = tmp / "clocks.c"
    c.write_text(program(src))
    subprocess.run([os.environ.get("CC", "gcc"), "-std=gnu11", "-O1", "-g", "-Wall", "-Werror", "-Wno-unused",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", str(c), "-o", str(tmp / "clocks")],
                   check=True)
    out = subprocess.run([str(tmp / "clocks")], check=True, stdout=subprocess.PIPE, text=True).stdout
    rows = {}
    for line in out.splitlines():
        f = line.split()
        key = (f[0],) + tuple(int(x) for x in f[1:11])
        rows.setdefault(key, set()).add(tuple(int(x) for x in f[11:14]) + (float(f[14]),))
    # the timing of a mode of FreeSync video is taken from other fields: the same clock, but for 3D, which has none
    for key, values in rows.items():
        check(len(values) == 1, f"{key}: two clocks, {values}")
    return {key: values.pop() for key, values in rows.items()}


def true_clock(key):
    """The exact pixel clock in 100 Hz: the whole picture by the rate of CTA-861 next to the clock of the mode."""
    size = key[4] * key[5]
    rate = Fraction(key[6] * 1000, size)
    return min(RATES, key=lambda r: abs(r - rate)) * size * (2 if key[7] else 1) / 100


def ppm(value, exact):
    return float((Fraction(value) / exact - 1) * 1000000)


def compare(before, after, table):
    """Every mode that TMDS carries (600 MHz with its depth): what the two clocks were and are, against the exact."""
    check(set(before) == set(after), "not the same modes")
    count = {"modes": set(), "streams": 0, "better": 0, "same": 0}
    worst = [0, 0]
    shown = {}
    for key in sorted(after):
        old, new = before[key], after[key]
        kind, _, _, _, _, _, khz, fp, half, depth, signal = key
        if kind == "own":
            check(new == old, "a clock of a display's own became a rate of the table")
            continue
        if key[3] in (240, 288):
            check(new[:3] == old[:3], f"{key}: another clock")      # a rate of its own for each size of the picture
            continue
        exact = true_clock(key) / (2 if half else 1)
        if signal:
            check(new[:3] == old[:3], f"{key}: DisplayPort asks for another clock")
            # and the DTO of FRL and DisplayPort, at the rate of the table, no further off than the mode is
            check(not new[3] or abs(ppm(new[3], exact * 100)) <= abs(ppm(khz * 10, exact)) + 0.01,
                  f"{key}: the table makes {khz} kHz {new[3] / 1000:.3f} kHz")
            continue
        ratio = Fraction((4, 5, 6)[depth], 4)
        # YCbCr 4:2:0 is for 2160p at 50 and 60 Hz (HDMI 2.0, 7.1)
        if exact * ratio > 6000000 or half and khz < 590000:
            continue
        count["modes"].add((kind, key[1], khz))
        whole = true_clock(key) == khz * (20 if fp else 10)
        better = False
        for unit in (0, 1, 2):          # the PLL of DCN 3 and later, that of DCE 11.2 to DCN 2, the clock of the audio
            target = exact if unit == 2 else exact * ratio
            was, now = abs(ppm(old[unit], target)), abs(ppm(new[unit], target))
            # (0.1 ppm: a clock halfway between two kHz, one frame in five days)
            check(now <= was + 0.1, f"{key}: clock {unit} further off, {was:.2f} to {now:.2f} ppm")
            better |= now < was - 0.1
            if whole:
                check(new[unit] == old[unit], f"{key}: clock {unit} of a whole rate changed")
        drift = [abs(ppm(x[2], exact)) for x in (old, new)]
        if any(abs(khz * (2 if fp else 1) - rate) <= 1 for rate in RATES_OF_TABLE):
            check(abs(Fraction(new[2]) - exact) <= 1, f"{key}: audio clock {new[2]}, exact {float(exact):.2f}")
            worst = [max(a, b) for a, b in zip(worst, drift)]
        count["streams"] += 1
        count["better" if better else "same"] += 1
        if not half and depth == 0 and not fp:
            rate = float(exact * 100 / (key[4] * key[5]))
            shown.setdefault((float(exact) / 10, khz), [drift, {}])[1].setdefault((key[2], key[3], rate), []).append(
                str(key[1]) if kind == "cta" else "HDMI %d" % key[1])
    if table:
        print("exact clock (kHz) | the clock of DRM | picture against sound, ppm before and now | "
              "at least a frame every (h) | the modes (VIC)")
        for (clock, khz), (drift, where) in sorted(shown.items()):
            most = max(rate for _, _, rate in where)
            every = ["never" if d < 1e-6 else "%.1f" % (1e6 / d / most / 3600) for d in drift]
            print(f"{clock:.4f} | {khz} | {drift[0]:.2f} | {drift[1]:.2f} | {every[0]} | {every[1]} | " +
                  ", ".join(f"{w}x{h} {rate:.3f} ({' '.join(sorted(set(v)))})" for (w, h, rate), v in sorted(where.items())))
    return count, worst


# the /1.001 rates in kHz that the table of the driver has and that a mode of CTA-861 or HDMI has
RATES_OF_TABLE = [Fraction(b) * 1000 / 1001 for b in (25200, 59400, 74250, 90000, 126000, 148500, 297000, 396000, 594000)]


def main():
    clean, table = Path(sys.argv[1]), sys.argv[2:] == ["table"]
    tree = Path(os.environ["RG_TREE"])
    with tempfile.TemporaryDirectory(prefix="hdmiclock.") as name:
        tmp = Path(name)
        left = restore(tree, clean, tmp / "before", True)
        check(left, "no patch of the recipe changes dce_clock_source.c")
        restore(tree, clean, tmp / "after", False)
        before = run(tmp / "before", tmp)
        count, worst = compare(before, run(tmp / "after", tmp), table)
        print(f"without {len(left)} patches and with them: {len(count['modes'])} modes, {count['streams']} streams over "
              f"TMDS, {count['better']} nearer the exact clock, {count['same']} the same, none further")
        print(f"the picture against the sound at a /1.001 rate, at worst: {worst[0]:.2f} ppm before, {worst[1]:.2f} now")
        check(count["better"] >= 100 and worst[1] < 1.1, "the clocks are not nearer")
        caught = 0
        for mutant, (path, old, new) in MUTANTS.items():
            file = tmp / "after" / path
            text = file.read_text()
            check(text.count(old) == 1, f"mutant {mutant}: {text.count(old)} times in the source")
            file.write_text(text.replace(old, new))
            try:
                got, _ = compare(before, run(tmp / "after", tmp), False)
                check(got["better"] == count["better"], f"{got['better']} streams nearer, not {count['better']}")
            except ValueError as error:
                caught += 1
                print(f"caught {mutant}: {error}")
            else:
                print(f"FAIL: mutant {mutant} not caught")
            file.write_text(text)
        check(caught == len(MUTANTS), f"{caught} of {len(MUTANTS)} mutants caught")
    print("PASS: clocks of HDMI on amdgpu")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, subprocess.CalledProcessError) as error:
        print(f"FAIL: {error}")
        sys.exit(1)
