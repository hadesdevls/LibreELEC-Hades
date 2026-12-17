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
  - patterns.json lists what was made, with the right size and SHA256.
MUTATE=1 changes one code of what is expected (pattern 2 or the last if shorter, first region, Y + 1): every format must then fail.

usage: check_patterns_tests.py --clips <hades-check clips> --ffmpeg <ffmpeg> --ffprobe <ffprobe> --dir <dir>
                               --dovi-blocks <dovi_blocks of hades-check/tests>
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
PEAK = {"hdr10": 1000, "dv81": 1000, "dv81black": 4000, "converter": 1000}


def check(ok, what):
    global fails
    print(("ok:   " if ok else "FAIL: ") + what, flush=True)
    if not ok:
        fails += 1


def probe(ffprobe, path, *args):
    out = subprocess.run([ffprobe, "-v", "error", "-of", "json"] + list(args) + [path], capture_output=True,
                         check=True).stdout
    return json.loads(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clips", required=True)
    ap.add_argument("--ffmpeg", required=True)
    ap.add_argument("--ffprobe", required=True)
    ap.add_argument("--dir", required=True)
    ap.add_argument("--dovi-blocks", required=True)
    a = ap.parse_args()
    g.load_clips(os.path.abspath(a.clips))
    mutate = os.environ.get("MUTATE") == "1"
    meta = json.load(open(os.path.join(a.dir, "patterns.json"), encoding="utf-8"))
    check(meta["hold_ms"] == g.HOLD_MS, "patterns.json: hold of %d ms" % meta["hold_ms"])
    made = {e["format"]: e for e in meta["formats"]}
    check(set(made) == {"sdr", "hdr10", "dv81", "dv81black", "converter"} and len(meta["formats"]) == 5,
          "one file for each calibration format and the converter")
    check(sorted(made) == sorted(f["id"] for f in g.FORMATS), "patterns.json lists %s" % ", ".join(sorted(made)))
    for f in g.FORMATS:
        e = made.get(f["id"])
        if e is None:
            continue
        path = os.path.join(a.dir, e["file"])
        data = open(path, "rb").read()
        check(len(data) == e["bytes"] and hashlib.sha256(data).hexdigest() == e["sha256"],
              "%s: %d bytes, the SHA256 of patterns.json" % (e["file"], len(data)))
        if f["id"] == "converter":
            check(e["file"] == "hades-converter-dv81.mkv" and g.HOLD_MS >= 35000,
                  "converter chart at the path Kodi plays, long enough for startup and confirmation")
            subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, "converter_test.py"),
                            a.ffmpeg, path], check=True)
        pats = g.all_patterns(f["id"])
        n = len(pats)
        check(len(e["chapters"]) == n, "%s: %d patterns" % (f["id"], n))

        # the stream
        s = probe(a.ffprobe, path, "-show_streams", "-show_chapters")
        st = s["streams"][0]
        hdr = f["signal"] == "pq"
        want = {"codec_name": "hevc", "width": f["width"], "height": f["height"], "color_range": "tv",
                "pix_fmt": "yuv420p10le" if f["bits"] > 8 else "yuv420p",
                "color_space": "bt2020nc" if hdr else "bt709", "color_transfer": "smpte2084" if hdr else "bt709",
                "color_primaries": "bt2020" if hdr else "bt709", "r_frame_rate": "24000/1001"}
        got = {k: st.get(k) for k in want}
        check(got == want, "%s: the stream: %s" % (f["id"], got))
        sd = {d.get("side_data_type"): d for d in st.get("side_data_list", [])}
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
        dv = sd.get("DOVI configuration record")
        if f.get("dovi_profile"):
            check(dv is not None and dv.get("dv_profile") == 8 and dv.get("dv_bl_signal_compatibility_id") == 1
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

        # every sample
        pix = "yuv420p10le" if f["bits"] > 8 else "yuv420p"
        p = subprocess.Popen([a.ffmpeg, "-nostdin", "-v", "error", "-i", path, "-map", "0:v", "-fps_mode", "passthrough",
                              "-f", "rawvideo", "-pix_fmt", pix, "-"], stdout=subprocess.PIPE)
        size = f["width"] * f["height"] * 3 // 2 * (2 if f["bits"] > 8 else 1)
        wrong, k = [], 0
        while True:
            pic = p.stdout.read(size)
            if not pic:
                break
            name, bg, rects = pats[min(k, n - 1)]
            if mutate and min(k, n - 1) == min(2, n - 1):
                r0, v0 = rects[0]
                rects = [(r0, (v0[0] + 1, v0[1], v0[2]))] + rects[1:]
            if len(pic) != size or pic != b"".join(g.planes(f, bg, rects)):
                wrong.append(k)
            k += 1
        decoded = p.wait() == 0
        check(decoded and k == n + 1 and not wrong, "%s: %d pictures decoded, every sample the code asked for (wrong: %s)"
              % (f["id"], k, wrong[:8]))
    print("PASSED" if not fails else "FAILED: %d" % fails)
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
