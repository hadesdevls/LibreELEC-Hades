#!/usr/bin/env python3
# TEST ONLY: HDR photos as HEIF (ISO/IEC 23008-12) made here, for the tests of the HDR pictures of Kodi:
# a picture of known codes (bands of grey and of colour, 10 bits, limited range, BT.2020) coded by x265 without loss,
# put in a HEIF file of one image item, or of a grid of 2 x 2 tiles cropped to its output size; the colour said in
# the HEVC stream (VUI) and in the item's colr box (nclx), PQ or HLG. Standard library only (and hades-check's hevc.py).
#   mkheif.py <hades-check clips> <x265> <out dir>
# Writes heif-pq.heic, heif-hlg.heic, heif-pq-grid.heic and heif.json (the codes of each band, per file).
import json, os, struct, subprocess, sys, tempfile

clips, x265, out = sys.argv[1:4]
sys.path.insert(0, clips)
import card, hevc  # noqa: E402


def box(kind, payload):
    return struct.pack(">I", 8 + len(payload)) + kind + payload


def full(kind, version, flags, payload):
    return box(kind, struct.pack(">I", (version << 24) | flags) + payload)


def picture(w, h, transfer):
    """bands of 1/8 of the width: greys at 0, 100, 203, 400 and 1000 cd/m2 (PQ) or the HLG signals of 0, 0.25,
    0.5, 0.75 and 1.0, then red, green, blue at the 100 cd/m2 of PQ (or 0.5 of HLG); planes 4:2:0, 16-bit"""
    if transfer == 16:
        greys = [card.pq_oetf(n) for n in (0, 100, 203, 400, 1000)]
        lvl = card.pq_oetf(100)
    else:
        greys = [0.0, 0.25, 0.5, 0.75, 1.0]
        lvl = 0.5
    bands = [(g, g, g) for g in greys] + [(lvl, 0, 0), (0, lvl, 0), (0, 0, lvl)]
    codes = [card.limited_codes(card.ycbcr(b, "bt2020"), 10, "band %d" % k) for k, b in enumerate(bands)]
    bw = w // 8
    yrow = b"".join(struct.pack("<H", codes[min(x // bw, 7)][0]) for x in range(w))
    crow = [b"".join(struct.pack("<H", codes[min(2 * x // bw, 7)][p]) for x in range(w // 2)) for p in (1, 2)]
    return yrow * h + crow[0] * (h // 2) + crow[1] * (h // 2), codes, bw


def encode(raw, w, h, transfer, tmp, name):
    path = os.path.join(tmp, name + ".hevc")
    args = [x265, "--input", "-", "--input-res", "%dx%d" % (w, h), "--fps", "1", "--input-depth", "10",
            "--output-depth", "10", "--input-csp", "i420", "--frames", "1", "--lossless", "--preset", "medium",
            "--no-info", "--log-level", "error", "--frame-threads", "1", "--no-asm", "--range", "limited",
            "--colorprim", "bt2020", "--colormatrix", "bt2020nc",
            "--transfer", "smpte2084" if transfer == 16 else "arib-std-b67", "-o", path]
    subprocess.run(args, input=raw, check=True)
    nals = hevc.split_annexb(open(path, "rb").read())
    hv, sps = hevc.hvcc(nals)
    vcl = [n for n in nals if hevc.nal_type(n) < 32]
    return hv, b"".join(struct.pack(">I", len(n)) + n for n in vcl)


def colr(transfer):
    # nclx: primaries 9 (BT.2020), transfer 16 (PQ) or 18 (HLG), matrix 9 (BT.2020 NCL), limited range
    return box(b"colr", b"nclx" + struct.pack(">HHHB", 9, transfer, 9, 0))


def heif(items, props, assoc, iref, data, primary):
    """items: [(id, type, hidden)]; props: [box]; assoc: {id: [1-based property indexes]}; data: {id: bytes}"""
    ftyp = box(b"ftyp", b"heic" + struct.pack(">I", 0) + b"mif1heic")
    hdlr = full(b"hdlr", 0, 0, struct.pack(">I", 0) + b"pict" + b"\x00" * 12 + b"\x00")
    pitm = full(b"pitm", 0, 0, struct.pack(">H", primary))
    infes = b"".join(full(b"infe", 2, 1 if hidden else 0, struct.pack(">HH", i, 0) + t + b"\x00")
                     for i, t, hidden in items)
    iinf = full(b"iinf", 0, 0, struct.pack(">H", len(items)) + infes)
    ipco = box(b"ipco", b"".join(props))
    ent = b""
    for i, _, _ in items:
        a = assoc.get(i, [])
        ent += struct.pack(">HB", i, len(a)) + bytes(((0x80 if k in (1,) else 0) | p) for k, p in enumerate(a, 1))
    ipma = full(b"ipma", 0, 0, struct.pack(">I", len(items)) + ent)
    iprp = box(b"iprp", ipco + ipma)
    irefb = b""
    if iref:
        refs = b"".join(box(b"dimg", struct.pack(">HH", src, len(dst)) + b"".join(struct.pack(">H", d) for d in dst))
                        for src, dst in iref)
        irefb = full(b"iref", 0, 0, refs)

    def iloc(base):
        body, off = b"", base
        for i, _, _ in items:
            n = len(data[i])
            body += struct.pack(">HHHII", i, 0, 1, off, n)
            off += n
        return full(b"iloc", 0, 0, bytes((0x44, 0x00)) + struct.pack(">H", len(items)) + body)

    def meta(base):
        return full(b"meta", 0, 0, hdlr + pitm + iloc(base) + iinf + irefb + iprp)

    head = len(ftyp) + len(meta(0)) + 8
    mdat = box(b"mdat", b"".join(data[i] for i, _, _ in items))
    return ftyp + meta(head) + mdat


os.makedirs(out, exist_ok=True)
info = {}
with tempfile.TemporaryDirectory() as tmp:
    for name, transfer in (("heif-pq", 16), ("heif-hlg", 18)):
        w, h = 1920, 1080
        raw, codes, bw = picture(w, h, transfer)
        hv, vcl = encode(raw, w, h, transfer, tmp, name)
        props = [box(b"hvcC", hv), full(b"ispe", 0, 0, struct.pack(">II", w, h)), colr(transfer),
                 full(b"pixi", 0, 0, bytes((3, 10, 10, 10)))]
        f = heif([(1, b"hvc1", False)], props, {1: [1, 2, 3, 4]}, [], {1: vcl}, 1)
        open(os.path.join(out, name + ".heic"), "wb").write(f)
        info[name + ".heic"] = {"width": w, "height": h, "transfer": transfer, "band_width": bw, "codes": codes}
    # a grid of 2 x 2 tiles of 512 x 512, its output 1000 x 1000 (cropped), PQ
    tw = 512
    full_raw, codes, bw = picture(2 * tw, 2 * tw, 16)
    ys, cs = 2 * tw * 2, tw * 2
    tiles = []
    for r in range(2):
        for c in range(2):
            y = b"".join(full_raw[(r * tw + k) * ys + c * tw * 2:(r * tw + k) * ys + (c + 1) * tw * 2] for k in range(tw))
            cb_off = (2 * tw) * (2 * tw) * 2
            cr_off = cb_off + tw * tw * 2
            cb = b"".join(full_raw[cb_off + (r * tw // 2 + k) * cs + c * tw:cb_off + (r * tw // 2 + k) * cs + (c + 1) * tw]
                          for k in range(tw // 2))
            cr = b"".join(full_raw[cr_off + (r * tw // 2 + k) * cs + c * tw:cr_off + (r * tw // 2 + k) * cs + (c + 1) * tw]
                          for k in range(tw // 2))
            tiles.append(encode(y + cb + cr, tw, tw, 16, tmp, "tile%d%d" % (r, c)))
    ow = oh = 1000
    grid = bytes((0, 0, 1, 1)) + struct.pack(">HH", ow, oh)
    props = [box(b"hvcC", tiles[0][0]), full(b"ispe", 0, 0, struct.pack(">II", tw, tw)),
             full(b"ispe", 0, 0, struct.pack(">II", ow, oh)), colr(16), full(b"pixi", 0, 0, bytes((3, 10, 10, 10)))]
    items = [(1, b"grid", False)] + [(2 + k, b"hvc1", True) for k in range(4)]
    assoc = {1: [3, 4, 5]}
    for k in range(4):
        assoc[2 + k] = [1, 2]
    data = {1: grid}
    for k in range(4):
        data[2 + k] = tiles[k][1]
    f = heif(items, props, assoc, [(1, [2, 3, 4, 5])], data, 1)
    open(os.path.join(out, "heif-pq-grid.heic"), "wb").write(f)
    info["heif-pq-grid.heic"] = {"width": ow, "height": oh, "transfer": 16, "band_width": bw, "codes": codes,
                                 "coded": [2 * tw, 2 * tw]}
json.dump(info, open(os.path.join(out, "heif.json"), "w"), indent=1)
print("made", sorted(info))
