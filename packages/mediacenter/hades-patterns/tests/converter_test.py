# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Check decoded 10-bit samples of the converter card independently of the generator.
Pass the path of the host ffmpeg followed by the file to test, and "ipt" for a card in IPT-PQ-c2 (profile 20).
"""
import struct
import subprocess
import sys

W, H = 3840, 2160
IPT = sys.argv[3:] == ["ipt"]
# the first code (black) and the last (100 cd/m2) of the grey steps
BLACK, WHITE = (0, 520) if IPT else (64, 509)
picture = subprocess.run([sys.argv[1], "-nostdin", "-v", "error", "-i", sys.argv[2], "-frames:v", "1",
                          "-pix_fmt", "yuv420p10le", "-f", "rawvideo", "-"],
                         check=True, stdout=subprocess.PIPE).stdout
if len(picture) != 3 * W * H:
    raise SystemExit("wrong size")


def sample(x, y):
    uv = W * H + y * (W // 2) + x
    return tuple(struct.unpack_from("<H", picture, i * 2)[0] for i in
                 (2 * y * W + 2 * x, uv, uv + W * H // 4))


def check(ok, where):
    if not ok:
        raise SystemExit("FAIL " + where)
    print("ok", where)


def to_709(codes):
    # ITU-R BT.2100 PQ in cd/m2 followed by the inverse of the BT.709 to BT.2020
    # primary conversion. Check the light after decoding, not simply which chroma code is higher.
    def pq(v):
        p = v ** (32 / 2523)
        return 10000 * (max(0, p - 3424 / 4096) / (2413 / 128 - 2392 * p / 128)) ** (16384 / 2610)

    if IPT:
        # IPT-PQ-c2 as Dolby gives it for profile 5: I'P'T' to L'M'S' (the matrix of ICtCp's paper, "IPT"
        # of Ebner and Fairchild), crosstalk of 2 %, and the L M S of BT.2020 with the cone fundamentals of
        # Hunt, Pointer and Estevez adapted to D65
        i, p, t = codes[0] / 1023, codes[1] / 1023 - .5, codes[2] / 1023 - .5
        l, m, s = map(pq, (i + .0975689 * p + .205226 * t, i - .1138760 * p + .133217 * t,
                           i + .0326151 * p - .676887 * t))
        c = .02
        # (the inverse of the crosstalk matrix: 1 - 2c on the diagonal, c elsewhere)
        k, q = (1 - c) / (1 - 3 * c), -c / (1 - 3 * c)
        l, m, s = k * l + q * (m + s), k * m + q * (l + s), k * s + q * (l + m)
        x = 1.860068 * l - 1.129501 * m + .219885 * s
        y = .361223 * l + .638804 * m
        z = 1.089070 * s
        return (3.240970 * x - 1.537383 * y - .498611 * z, -.969244 * x + 1.875968 * y + .041555 * z,
                .055630 * x - .203977 * y + 1.056972 * z)
    y, u, v = (codes[0] - 64) / 876, (codes[1] - 512) / 896, (codes[2] - 512) / 896
    r, g, b = map(pq, (y + 1.4746 * v, y - .164553 * u - .571353 * v, y + 1.8814 * u))
    return (1.660491 * r - .587641 * g - .072850 * b,
            -.124550 * r + 1.132900 * g - .008349 * b,
            -.018151 * r - .100579 * g + 1.118730 * b)


for x in (232, 1688):
    for primary, y in enumerate((248, 496, 744)):
        light = to_709(sample(x, y))
        check(all(abs(c - (100 if i == primary else 0)) < 1.5 for i, c in enumerate(light)),
              "patch at %d,%d, BT.709 RGB (%.2f, %.2f, %.2f)" % (x, y, *light))
    for y in (336, 584, 832):
        white = sum(sample(i, j)[0] > 490 for j in range(y, y + 56, 8) for i in range(x-120, x+120, 8))
        check(30 < white < 130, "label at %d,%d" % (x, y))
for y in (112, 968):
    bars = [sample(512 + i * 128, y) for i in range(8)]
    check(all(cb == cr == 512 for _, cb, cr in bars) and
          all(a[0] < b[0] for a, b in zip(bars, bars[1:])) and
          bars[0][0] == BLACK and bars[-1][0] == WHITE, "eight neutral steps at y=%d" % y)
for x in (72, 1848):
    for y in (72, 1008):
        check(sample(x, y) == (WHITE, 512, 512), "corner %d,%d" % (x, y))
# Central dialog up to 62 percent of the screen width, overscan of 5 percent at each edge.
for w, h in ((1280, 720), (1920, 1080), (2560, 1080), (3840, 2160), (1440, 1080)):
    scale = min(w / 1920, h / 1080)
    gap = (w - scale * 1920) / 2
    check(gap + 104 * scale >= w * .05 and gap + 360 * scale <= w / 2 - 600 * scale,
          "visible patches, 16:9 picture and dialog at %dx%d" % (w, h))
