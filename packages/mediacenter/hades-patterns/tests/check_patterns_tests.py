# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Host test of the test patterns (gen_patterns.py): each file as FFmpeg reads it, by its own programs.

  - every picture decodes, sample for sample, to the picture that gen_patterns.py asks for (its planes made again
    here), and the copy that closes the file to the last pattern;
  - a picture at each pattern's time (k x hold), each a key frame; a chapter at each with the pattern's name;
  - the colour of the stream (range, matrix, transfer, primaries); in HDR the mastering display of the format
    (1000 cd/m2, and 4000 for "Dolby Vision black") and the light levels of patterns.json; in Dolby Vision the
    configuration record (profile 8, compatibility 1, an RPU) and, in each picture, the RPU's level 1 as
    patterns.json has it, and its mastering display: source_max_pq and the level 6 of that peak;
  - patterns.json lists what was made, with the right size and SHA256;
  - in 3D (3.0) FFmpeg takes the file for a video of two views with the left one first, and each card gives each eye
    what its name says, read from the decoded picture alone (eyes_of_card()): the arrows and what is beside them, the
    red and the green, the light of the patches where the other eye has white, the lines pixel by pixel, how far each
    box of the depth is from one eye to the other, and the same picture in both where it has to be.
MUTATE=1 changes one code of what is expected (pattern 2 or the last if shorter, first region, Y + 1): every format must then fail.
MUTATE=eyes gives each eye the view of the other one, and MUTATE=flat the left view to both: every format of 3D must fail.

usage: check_patterns_tests.py --clips <hades-check clips> --ffmpeg <ffmpeg> --ffprobe <ffprobe> --dir <dir>
                               --dovi-blocks <dovi_blocks of hades-check/tests> [--only <id,...>]
Prints "ok:"/"FAIL:" lines and "PASSED"/"FAILED: n".
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
from fractions import Fraction

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "patterns"))
import gen_patterns as g  # noqa: E402

fails = 0
# the peak of the mastering display of each format of HDR, in cd/m2: written here, not taken from gen_patterns.py
PEAK = {"hdr10": 1000, "dv81": 1000, "dv81black": 4000, "converter": 1000, "hdr10plus": 1000,
        "dv20": 1000, "meterhdr10": 1000}
# the metadata of the HDR10+ card, written here too: 3840x2160 with two patches of 100 cd/m2 (BT.709) of each
# primary, on 3 cd/m2: in 1/100000 of 10000 cd/m2, so 1000 for 100 cd/m2 and 30 for the ground
# (and 10 at 1 %: the bars of 0 cd/m2 are less than that, and the ones of 1 cd/m2 come next)
PLUS = {"application version": 1, "num_windows": 1, "targeted_system_display_maximum_luminance": "0/1",
        "distribution_maxrgb_percentage": [1, 5, 10, 25, 50, 75, 90, 95, 99],
        "ground": 30, "white": 1000}


def check(ok, what):
    global fails
    print(("ok:   " if ok else "FAIL: ") + what, flush=True)
    if not ok:
        fails += 1


def probe(ffprobe, path, *args):
    out = subprocess.run([ffprobe, "-v", "error", "-of", "json"] + list(args) + [path], capture_output=True,
                         check=True).stdout
    return json.loads(out)


# the frames of 3D, written here: the size of each view, where the right one starts, and how FFmpeg calls the layout
VIEWS = {"3dfull": ((1920, 1080), (1920, 0), "side by side"), "3dsbs": ((960, 1080), (960, 0), "side by side"),
         "3dtab": ((1920, 540), (0, 540), "top and bottom")}


class View:
    """the picture of one eye in a decoded frame (4:2:0 of 8 bits), read at the places of a picture of 1920x1080"""

    def __init__(self, pic, w, h, size, at):
        self.pic, self.w, self.h, self.size, self.at = pic, w, h, size, at

    def y(self, x, y):  # the luma at a pixel of the view
        return self.pic[(self.at[1] + y) * self.w + self.at[0] + x]

    def code(self, x, y):  # the code at a place of the picture of 1920x1080
        fx, fy = self.at[0] + x * self.size[0] // 1920, self.at[1] + y * self.size[1] // 1080
        c = self.w * self.h + fy // 2 * (self.w // 2) + fx // 2
        return (self.pic[fy * self.w + fx], self.pic[c], self.pic[c + self.w * self.h // 4])

    def lit(self, y, above=60, x0=100, x1=1820):  # the runs of a row brighter than that, in places of 1920
        out, step = [], 1920 // self.size[0]
        for x in range(x0, x1, step):
            on = self.code(x, y)[0] > above
            if on and (not out or out[-1][1] != x):
                out.append([x, x])
            if on:
                out[-1][1] = x + step
        return out

    def bytes(self):
        (w, h), (x, y) = self.size, self.at
        rows = [self.pic[(y + r) * self.w + x:(y + r) * self.w + x + w] for r in range(h)]
        for plane in (0, 1):
            base = self.w * self.h + plane * (self.w * self.h // 4)
            rows += [self.pic[base + ((y + r) // 2) * (self.w // 2) + x // 2:][:w // 2] for r in range(0, h, 2)]
        return b"".join(rows)


def eyes_of_card(k, left, right):
    """what is wrong with what card k gives each eye ([] for nothing)"""
    bad = []

    def want(ok, what):
        if not ok:
            bad.append("card %d: %s" % (k + 1, what))

    def light(code):  # % of the light of white on a display of gamma 2.4
        return 100.0 * (max(code[0] - 16, 0) / 219.0) ** 2.4

    if k == 0:
        for eye, name in ((left, "left"), (right, "right")):
            spans = [eye.lit(y) for y in (240, 320, 440, 556, 636)]
            want(all(len(s) == 1 for s in spans), "the %s eye has one arrow" % name)
            if any(len(s) != 1 for s in spans):
                continue
            ends = [s[0][0 if name == "left" else 1] for s in spans]
            tips = ends if name == "left" else [1920 - e for e in ends]
            want(tips[2] < tips[1] == tips[3] < tips[0] == tips[4] and abs(tips[2] - 240) <= 2,
                 "the arrow of the %s eye points %s (%s)" % (name, name, ends))
            want(all((s[0][1] <= 960) if name == "left" else (s[0][0] >= 960) for s in spans),
                 "the arrow of the %s eye is on its side" % name)
        # (what is under them: an L has its foot, an R the two strokes of its top)
        want(len(left.lit(744 + 12)) == 1 and left.lit(744 + 12)[0][1] - left.lit(744 + 12)[0][0] <= 28 and
             left.lit(744 + 156)[0][1] - left.lit(744 + 156)[0][0] >= 116, "an L for the left eye")
        want(len(right.lit(744 + 36)) == 2 and len(right.lit(744 + 156)) == 2, "an R for the right eye")
    elif k == 1:
        want(left.code(960, 540) == (63, 102, 240), "red for the left eye (%s)" % (left.code(960, 540),))
        want(right.code(960, 540) == (173, 42, 26), "green for the right eye (%s)" % (right.code(960, 540),))
    elif k == 2:
        for y, white, dark, name in ((300, left, right, "above"), (780, right, left, "below")):
            want({white.code(x, y)[0] for x in range(208, 952, 8)} == {235} and
                 {dark.code(x, y)[0] for x in range(208, 952, 8)} == {16}, "white for one eye on black %s" % name)
            got = [light(dark.code(1032 + 136 * i + 60, y - 100)) for i in range(5)]
            want(all(abs(g_ - w_) <= 0.12 for g_, w_ in zip(got, (1, 2, 3, 5, 10))),
                 "the light of the patches %s, %% of white: %s" % (name, ["%.2f" % v for v in got]))
            want({white.code(x, y - 100)[0] for x in range(1000, 1800, 8)} == {16}, "only one eye has patches %s" % name)
    elif k == 3:
        want(left.bytes() == right.bytes(), "the same lines for both eyes")
        w, h = left.size
        for i, n in enumerate((1, 2, 4)):
            x, y = (112 + 448 * i) * w // 1920, 104 * h // 1080
            row = [left.y(x + p, y + 5) for p in range(352 * w // 1920)]
            want(row == [(235, 16)[p // n % 2] for p in range(len(row))], "upright lines of %d of its pixels" % n)
            y = 520 * h // 1080
            column = [left.y(x + 5, y + p) for p in range(352 * h // 1080)]
            want(column == [(235, 16)[p // n % 2] for p in range(len(column))], "lying lines of %d of its pixels" % n)
        want(abs(light(left.code(1600, 500)) - 50) <= 0.6, "a grey of half the light beside them")
    elif k == 4:
        a, b = left.lit(420), right.lit(420)
        got = [p[0] - q[0] for p, q in zip(a, b)]
        want(got == [-16, -8, 0, 8, 16] and [p[1] - q[1] for p, q in zip(a, b)] == got and len(a) == len(b) == 5,
             "the boxes from the farthest to the nearest (%s)" % got)
    else:
        want(left.bytes() == right.bytes(), "the same picture for both eyes")
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="")
    ap.add_argument("--clips", required=True)
    ap.add_argument("--ffmpeg", required=True)
    ap.add_argument("--ffprobe", required=True)
    ap.add_argument("--dir", required=True)
    ap.add_argument("--dovi-blocks", required=True)
    a = ap.parse_args()
    g.load_clips(os.path.abspath(a.clips))
    mutate = os.environ.get("MUTATE") == "1"
    eyes = os.environ.get("MUTATE") if os.environ.get("MUTATE") in ("eyes", "flat") else ""
    only = [s for s in a.only.split(",") if s]
    meta = json.load(open(os.path.join(a.dir, "patterns.json"), encoding="utf-8"))
    check(meta["hold_ms"] == g.HOLD_MS, "patterns.json: hold of %d ms" % meta["hold_ms"])
    made = {e["format"]: e for e in meta["formats"]}
    check(only or set(made) == {"sdr", "hdr10", "dv81", "dv81black", "converter", "hdr10plus", "dv20", "3dfull", "3dsbs",
                                "3dtab", "metersdr", "meterhdr10"} and len(meta["formats"]) == 12,
          "one file for each calibration format, the three trials, the three of 3D and the two of a colour meter")
    check(sorted(made) == sorted(f["id"] for f in g.FORMATS if not only or f["id"] in only),
          "patterns.json lists %s" % ", ".join(sorted(made)))
    for f in g.FORMATS:
        if only and f["id"] not in only:
            continue
        e = made.get(f["id"])
        if e is None:
            continue
        path = os.path.join(a.dir, e["file"])
        data = open(path, "rb").read()
        check(len(data) == e["bytes"] and hashlib.sha256(data).hexdigest() == e["sha256"],
              "%s: %d bytes, the SHA256 of patterns.json" % (e["file"], len(data)))
        if f["id"] in ("converter", "hdr10plus", "dv20"):
            check(e["file"] == {"converter": "hades-converter-dv81.mkv", "hdr10plus": "hades-trial-hdr10plus.mkv",
                                "dv20": "hades-trial-dv20.mkv"}[f["id"]] and g.HOLD_MS >= 35000,
                  "%s: the chart at the path Kodi plays, long enough for startup and confirmation" % f["id"])
            subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, "converter_test.py"),
                            a.ffmpeg, path] + (["ipt"] if f["id"] == "dv20" else []), check=True)
        pats = g.all_patterns(f["id"])
        if f["id"] in ("metersdr", "meterhdr10"):
            # (written here: the black of each signal and nothing else, whatever gen_patterns.py says)
            black = [64, 512, 512] if f["bits"] > 8 else [16, 128, 128]
            check(e["file"] == {"metersdr": "hades-meter-sdr.mkv", "meterhdr10": "hades-meter-hdr10.mkv"}[f["id"]] and
                  len(e["chapters"]) >= 6 and all(c["background"] == black and not c["regions"] for c in e["chapters"]),
                  "%s: black from end to end, for six hours or more, at the path Kodi plays" % f["id"])
            check(f["signal"] != "pq" or (e["max_cll"], e["max_fall"]) == (1000, 100),
                  "%s: it says how bright what is drawn over it is" % f["id"])
        n = len(pats)
        check(len(e["chapters"]) == n, "%s: %d patterns" % (f["id"], n))

        # the stream
        s = probe(a.ffprobe, path, "-show_streams", "-show_chapters")
        st = s["streams"][0]
        hdr = f["signal"] == "pq"
        ipt = f["signal"] == "ipt"
        want = {"codec_name": "hevc", "width": f["width"], "height": f["height"], "color_range": "pc" if ipt else "tv",
                "pix_fmt": "yuv420p10le" if f["bits"] > 8 else "yuv420p",
                "color_space": "ipt-c2" if ipt else "bt2020nc" if hdr else "bt709",
                "color_transfer": "smpte2084" if hdr or ipt else "bt709",
                "color_primaries": "bt2020" if hdr or ipt else "bt709", "r_frame_rate": "24000/1001"}
        got = {k: st.get(k) for k in want}
        check(got == want, "%s: the stream: %s" % (f["id"], got))
        sd = {d.get("side_data_type"): d for d in st.get("side_data_list", [])}
        view, both = VIEWS.get(f["id"]), sd.get("Stereo 3D")
        check((both or {}).get("type") == (view[2] if view else None) and not (both or {}).get("inverted"),
              "%s: %s" % (f["id"], "two views, %s, the left one first" % view[2] if view else "one view"))
        if view:
            check(st.get("sample_aspect_ratio") == {"3dfull": "1:1", "3dsbs": "2:1", "3dtab": "1:2"}[f["id"]] and
                  e["views"] == {"left": [0, 0] + list(view[0]),
                                 "right": list(view[1]) + [view[1][i] + view[0][i] for i in (0, 1)]},
                  "%s: each view shown at 1920x1080 (%s)" % (f["id"], st.get("sample_aspect_ratio")))
        if hdr:
            md = sd.get("Mastering display metadata", {})
            cl = sd.get("Content light level metadata", {})
            peak = PEAK.get(f["id"], 0)
            check(Fraction(md.get("max_luminance", "0")) == Fraction(peak) and
                  Fraction(md.get("min_luminance", "0")) == Fraction(5, 1000) and
                  e.get("mastering", {}).get("max_nits") == peak,
                  "%s: mastering display %g and 0.005 cd/m2 (%s, %s)" % (f["id"], peak, md.get("max_luminance"),
                                                                        md.get("min_luminance")))
            check([cl.get("max_content"), cl.get("max_average")] == [e["max_cll"], e["max_fall"]],
                  "%s: MaxCLL %s, MaxFALL %s, as patterns.json" % (f["id"], cl.get("max_content"), cl.get("max_average")))
        if ipt:
            check("Mastering display metadata" not in sd and "Content light level metadata" not in sd,
                  "%s: no metadata of HDR10 (its base layer is no picture by itself)" % f["id"])
        dv = sd.get("DOVI configuration record")
        if f.get("dovi_profile"):
            check(dv is not None and (dv.get("dv_profile"), dv.get("dv_bl_signal_compatibility_id")) ==
                  ((20, 0) if f["id"] == "dv20" else (8, 1))
                  and dv.get("rpu_present_flag") == 1 and dv.get("el_present_flag") == 0,
                  "%s: Dolby Vision configuration %s" % (f["id"], {k: (dv or {}).get(k) for k in
                                                                 ("dv_profile", "dv_level", "dv_bl_signal_compatibility_id")}))
        else:
            check(dv is None, "%s: no Dolby Vision configuration" % f["id"])
        ch = s.get("chapters", [])
        check(len(ch) == n, "%s: %d chapters" % (f["id"], len(ch)))
        bad = [k for k, c in enumerate(ch) if c.get("tags", {}).get("title") != pats[k][0]
               or abs(float(c["start_time"]) - k * g.HOLD_MS / 1000.0) > 1e-6]
        check(not bad and len(ch) == n, "%s: each chapter at its pattern, with its name (wrong: %s)" % (f["id"], bad[:5]))

        # the pictures: times and key frames, and in Dolby Vision the level 1 of each RPU
        fr = probe(a.ffprobe, path, "-show_frames", "-show_entries",
                   "frame=pts_time,key_frame:frame_side_data")["frames"]
        check(len(fr) == n + 1, "%s: %d pictures (the patterns and the copy that closes)" % (f["id"], len(fr)))
        times = [round(float(x["pts_time"]), 3) for x in fr]
        check(times == [k * g.HOLD_MS / 1000.0 for k in range(n + 1)] and all(x.get("key_frame") == 1 for x in fr),
              "%s: picture k at k x %d s, every one a key frame" % (f["id"], g.HOLD_MS // 1000))
        if f.get("dovi_profile"):
            # the level 1 of each picture as FFmpeg's HEVC decoder exports it (hades-check's dovi_blocks)
            lines = subprocess.run([a.dovi_blocks, path], capture_output=True, check=True, text=True).stdout.splitlines()
            l1s, refresh, l6 = [], [], set()
            for line in lines:
                w = line.split()
                if not w or w[0] != "frame":
                    continue
                refresh.append(int(w[3]))
                l1s.append([int(v) for v in w[w.index("L1") + 1:w.index("L1") + 4]] if "L1" in w else None)
                l6.add(int(w[w.index("L6") + 1]) if "L6" in w else None)
            check(refresh == [1] * (n + 1), "%s: every picture a scene of its own (scene refresh)" % f["id"])
            want_l1 = [c["rpu"]["l1"] for c in e["chapters"]] + [e["chapters"][-1]["rpu"]["l1"]]
            check(l1s == want_l1, "%s: the level 1 of every RPU, as patterns.json (first %s)" % (f["id"], l1s[:1]))
            # the mastering display of every RPU (what a TV compares with its own peak): source_max_pq as FFmpeg
            # exports it, and the peak of level 6
            peak = PEAK.get(f["id"], 0)
            smax = {d.get("source_max_pq") for x in fr for d in x.get("side_data_list", [])
                    if d.get("side_data_type") == "Dolby Vision Metadata"}
            check(smax == {g.dovi.pq_code12(peak)} and l6 == {int(peak)},
                  "%s: every RPU mastered for %g cd/m2: source_max_pq %s (%d), level 6 %s" %
                  (f["id"], peak, sorted(smax, key=str), g.dovi.pq_code12(peak), sorted(l6, key=str)))

        # the HDR10+ metadata of each picture, as FFmpeg's HEVC decoder exports them; none in the others
        plus = [d for x in fr for d in x.get("side_data_list", []) if "2094-40" in d.get("side_data_type", "")]
        check(len(plus) == (n + 1 if f.get("hdr10plus") else 0), "%s: %d pictures with HDR10+ metadata" % (f["id"], len(plus)))
        if f.get("hdr10plus"):
            text = subprocess.run([a.ffprobe, "-v", "error", "-of", "default=nw=1", "-show_frames", "-show_entries",
                                   "frame_side_data", path], capture_output=True, check=True, text=True).stdout
            said = [x.split("=", 1) for x in text.splitlines() if "=" in x]
            many = lambda key: [v for k, v in said if k == key]
            coded = lambda key: [int(Fraction(v) * 100000) for v in many(key)]
            dist = coded("distribution_maxrgb_percentile")
            check(set(many("application version")) == {str(PLUS["application version"])} and
                  set(many("num_windows")) == {str(PLUS["num_windows"])} and
                  set(many("targeted_system_display_maximum_luminance")) == {PLUS["targeted_system_display_maximum_luminance"]} and
                  not many("knee_point_x"), "hdr10plus: version 1, one window, no target and no tone curve")
            check([int(v) for v in many("distribution_maxrgb_percentage")] ==
                  PLUS["distribution_maxrgb_percentage"] * (n + 1), "hdr10plus: the nine places of the distribution")
            near = lambda v, w: abs(v - w) <= max(1, 0.015 * w)
            check(all(near(v, PLUS["white"]) for v in coded("maxscl")) and
                  all(abs(v / 10.0 - e["max_fall"]) <= 0.51 for v in coded("average_maxrgb")),
                  "hdr10plus: the brightest components %s, the average %s" % (coded("maxscl")[:3], coded("average_maxrgb")[:1]))
            check(len(dist) == 9 * (n + 1) and dist[0] == 10 and near(dist[1], PLUS["white"]) and dist[2] == 100 and
                  near(dist[4], PLUS["ground"]) and near(dist[8], PLUS["white"]) and
                  dist[3:9] == sorted(dist[3:9]), "hdr10plus: the distribution %s" % dist[:9])

        # every sample
        pix = "yuv420p10le" if f["bits"] > 8 else "yuv420p"
        p = subprocess.Popen([a.ffmpeg, "-nostdin", "-v", "error", "-i", path, "-map", "0:v", "-fps_mode", "passthrough",
                              "-f", "rawvideo", "-pix_fmt", pix, "-"], stdout=subprocess.PIPE)
        size = f["width"] * f["height"] * 3 // 2 * (2 if f["bits"] > 8 else 1)
        wrong, k, unseen = [], 0, []
        while True:
            pic = p.stdout.read(size)
            if not pic:
                break
            name, bg, rects = pats[min(k, n - 1)]
            if mutate and min(k, n - 1) == min(2, n - 1):
                if rects:
                    r0, v0 = rects[0]
                    rects = [(r0, (v0[0] + 1, v0[1], v0[2]))] + rects[1:]
                else:
                    bg = (bg[0] + 1,) + tuple(bg[1:])
            if len(pic) != size or pic != b"".join(g.planes(f, bg, rects)):
                wrong.append(k)
            if view and len(pic) == size:
                l, r = (View(pic, f["width"], f["height"], view[0], at) for at in ((0, 0), view[1]))
                unseen += eyes_of_card(min(k, n - 1), *{"eyes": (r, l), "flat": (l, l)}.get(eyes, (l, r)))
            k += 1
        decoded = p.wait() == 0
        check(decoded and k == n + 1 and not wrong, "%s: %d pictures decoded, every sample the code asked for (wrong: %s)"
              % (f["id"], k, wrong[:8]))
        if view:
            check(n == 8 and not unseen, "%s: each eye gets what each card says%s" %
                  (f["id"], ": " + "; ".join(unseen[:4]) if unseen else ""))
    print("PASSED" if not fails else "FAILED: %d" % fails)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
