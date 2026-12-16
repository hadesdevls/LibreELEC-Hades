#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The RPUs of the synthetic profile 8.1 stream of synth81_test.c (issue #36): written by the RPU writer of the check
clips (packages/mediacenter/hades-check/clips/dovi.py), which lays the RPU out as ETSI GS CCM 001 V1.1.1 does, for
a 4000 cd/m2 master (0.005 to 4000 cd/m2: source_min_PQ 62, source_max_PQ 3696). Two of them:

  nol1   display management of CM v2.9 with a level 5 block (the whole picture) and a level 6 block, and no level 1
         block: the RPU of HDR10+ made into Dolby Vision profile 8.1 that issue #36 reported
  l1     the same with a level 1 block of the values that CCM 001 6.2.2 infers where there is none (source_min_PQ,
         source_max_PQ and their mean: 62, 3696, 1879), first, as dovi_tool orders the blocks

Each is an HEVC NAL unit of type 62 (header 0x7C01, the prefix 0x19, emulation prevented), without start code.

usage: synth81_rpu.py --clips <hades-check/clips> --out <folder>
"""
import argparse
import os
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clips", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    sys.path.insert(0, a.clips)
    import dovi  # noqa: E402

    mastering = {"primaries": "P3-D65", "max_nits": 4000.0, "min_nits": 0.005}
    m = dovi.metadata(8, (0, 0, 0), mastering, 4000, 400, True)
    lo, hi = m["color"]["source_min_pq"], m["color"]["source_max_pq"]
    if (lo, hi) != (62, 3696):
        raise SystemExit("the source range is %d..%d, not 62..3696" % (lo, hi))
    blocks = [e for e in m["ext"] if e["level"] != 1]
    if [e["level"] for e in blocks] != [5, 6]:
        raise SystemExit("the blocks are not levels 5 and 6: %r" % blocks)
    m["ext"] = blocks
    nol1 = dovi.rpu_nal(m)
    m["ext"] = [{"level": 1, "min_pq": lo, "max_pq": hi, "avg_pq": (lo + hi) // 2}] + blocks
    l1 = dovi.rpu_nal(m)
    for name, nal in (("nol1", nol1), ("l1", l1)):
        with open(os.path.join(a.out, "rpu-%s.bin" % name), "wb") as f:
            f.write(nal)
        print("RPU %s: %d bytes, levels %s" % (name, len(nal), "1 5 6" if name == "l1" else "5 6"))


if __name__ == "__main__":
    main()
