#!/usr/bin/env python3
# TEST ONLY: the stills of HDR photos (Kodi's xbmc/pictures/HdrStill.cpp, built on the host as hdrstill_make) as
# FFmpeg reads them, with its own programs:
#   S1 the HEIF of PQ as it is (fits 1920x1080): a Matroska file of uncompressed video, yuv420p10le, 1920x1080, its
#      colour (limited range, BT.2020 NCL, PQ, BT.2020), two pictures at 0 and at the hold, both every sample of the
#      decoded photo;
#   S2 the same with EXIF orientation 6 and 8: 1080x1920, every sample where the turn puts it;
#   S3 the HEIF of HLG made to fit 960x540: 960x540, HLG kept, the inside of every band its code;
#   S4 the frame rate said is the one asked (60/1 and 24000/1001): no change of the display's mode for a photo.
# MUTATE=1: S1 expects one code more: it must fail.
#   hdrstill_tests.py <hdrstill_make> <heif dir (mkheif.py)> <ffmpeg> <ffprobe> <work dir>
import json, os, struct, subprocess, sys

mk, heif, ffmpeg, ffprobe, work = sys.argv[1:6]
mutate = os.environ.get("MUTATE") == "1"
fails = 0


def check(ok, what):
    global fails
    print(("ok:   " if ok else "FAIL: ") + what, flush=True)
    fails += 0 if ok else 1


def make(src, name, mw, mh, orient, hold, fps=(60, 1)):
    out = os.path.join(work, name + ".mkv")
    r = subprocess.run([mk, os.path.join(heif, src), out, str(mw), str(mh), str(orient), str(hold), str(fps[0]),
                        str(fps[1])], capture_output=True, text=True)
    print("  %s: %s" % (name, r.stdout.strip().replace("\n", "; ")))
    return out if r.returncode == 0 else None


def probe(path):
    j = json.loads(subprocess.run([ffprobe, "-v", "error", "-of", "json", "-show_streams", "-show_packets",
                                   "-show_format", path], capture_output=True, text=True).stdout or "{}")
    return j


def frames(path, w, h):
    raw = subprocess.run([ffmpeg, "-v", "error", "-i", path, "-fps_mode", "passthrough", "-f", "rawvideo",
                          "-pix_fmt", "yuv420p10le", "-"], capture_output=True).stdout
    size = w * h * 3 // 2 * 2
    return [raw[i:i + size] for i in range(0, len(raw), size)]


def planes(b, w, h):
    n = w * h
    v = struct.unpack("<%dH" % (len(b) // 2), b)
    return v[:n], v[n:n + n // 4], v[n + n // 4:]


meta = json.load(open(os.path.join(heif, "heif.json")))
os.makedirs(work, exist_ok=True)

# S1
p = make("heif-pq.heic", "s1", 1920, 1080, 1, 5000)
j = probe(p) if p else {}
st = (j.get("streams") or [{}])[0]
want = {"codec_name": "rawvideo", "pix_fmt": "yuv420p10le", "width": 1920, "height": 1080, "color_range": "tv",
        "color_space": "bt2020nc", "color_transfer": "smpte2084", "color_primaries": "bt2020"}
check({k: st.get(k) for k in want} == want, "S1: the stream: %s" % {k: st.get(k) for k in want})
pk = [round(float(x["pts_time"]), 3) for x in j.get("packets", [])]
check(pk == [0.0, 5.0], "S1: two pictures, at 0 and 5 s (%s)" % pk)
src = open(p + ".src", "rb").read() if p else b""
fr = frames(p, 1920, 1080) if p else []
if mutate and src:
    src = struct.pack("<H", struct.unpack("<H", src[:2])[0] + 1) + src[2:]
check(len(fr) == 2 and all(f == src for f in fr), "S1: both pictures every sample of the decoded photo (%d pictures)"
      % len(fr))

# S2
for orient in (6, 8):
    p = make("heif-pq.heic", "s2-%d" % orient, 1920, 1080 * 2, orient, 5000)
    st = ((probe(p).get("streams") or [{}])[0]) if p else {}
    check((st.get("width"), st.get("height")) == (1080, 1920), "S2 (%d): turned, 1080x1920 (%s x %s)" %
          (orient, st.get("width"), st.get("height")))
    if p:
        fr = frames(p, 1080, 1920)
        sy, su, sv = planes(open(p + ".src", "rb").read(), 1920, 1080)
        oy, ou, ov = planes(fr[0], 1080, 1920)
        bad = 0
        for (o, s, w, h) in ((oy, sy, 1080, 1920), (ou, su, 540, 960), (ov, sv, 540, 960)):
            sw, sh = h, w  # (the source's size, before the turn)
            for y in range(0, h, 7):
                for x in range(0, w, 5):
                    sx, sy_ = (y, sh - 1 - x) if orient == 6 else (sw - 1 - y, x)
                    bad += o[y * w + x] != s[sy_ * sw + sx]
        check(bad == 0, "S2 (%d): every sample looked at where the turn puts it (%d off)" % (orient, bad))

# S3
p = make("heif-hlg.heic", "s3", 960, 540, 1, 5000)
st = ((probe(p).get("streams") or [{}])[0]) if p else {}
check((st.get("width"), st.get("height"), st.get("color_transfer")) == (960, 540, "arib-std-b67"),
      "S3: 960x540, HLG (%s %s %s)" % (st.get("width"), st.get("height"), st.get("color_transfer")))
if p:
    oy, ou, ov = planes(frames(p, 960, 540)[0], 960, 540)
    codes = meta["heif-hlg.heic"]["codes"]
    bw = 960 // 8
    bad = []
    for k, c in enumerate(codes):
        x = k * bw + bw // 2
        got = (oy[270 * 960 + x], ou[135 * 480 + x // 2], ov[135 * 480 + x // 2])
        if list(got) != list(c):
            bad.append((k, got, c))
    check(not bad, "S3: the inside of every band its code (%s)" % bad[:3])

# S4
for fps in ((60, 1), (24000, 1001)):
    p = make("heif-pq.heic", "s4-%d" % fps[0], 1920, 1080, 1, 5000, fps)
    st = ((probe(p).get("streams") or [{}])[0]) if p else {}
    check(st.get("r_frame_rate") == "%d/%d" % fps, "S4: the frame rate said, %s (%s)" % ("%d/%d" % fps,
                                                                                        st.get("r_frame_rate")))
print("PASSED" if not fails else "FAILED: %d" % fails)
sys.exit(1 if fails else 0)
