#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Hades (2.0): the modes of CTA-861 as Linux has them, and the modes that Linux gives Kodi for an EDID, for the host
tests of "Try 48 Hz on this display" (mode48/), read from the kernel source of the build folder.

  kernel_modes.py <linux source> <out dir> <name>=<edid file>...

Writes <out dir>/kernel_tables.h (edid_cea_modes_1, edid_cea_modes_193 and edid_4k_modes of drm_edid.c, as DRM_MODE()
of drm_modes.h makes them, with the flags of uapi/drm/drm_mode.h and the aspect ratios of linux/hdmi.h), the synthetic
EDIDs that it writes byte by byte (<out dir>/s-*.bin) and <out dir>/displays.h: for each EDID, the real ones given and
the synthetic ones, the modes as _drm_edid_connector_add_modes() adds them, drm_connector_list_update() merges them,
drm_mode_sort() orders them and DRM_IOCTL_MODE_GETCONNECTOR gives them to Kodi, which asks for them without the aspect
ratio of the picture (CDRMUtils: DRM_CLIENT_CAP_ASPECT_RATIO 0; drm_mode_expose_to_userspace()).

Transcribed from drm_edid.c and drm_modes.c, each one checked against its source below (SOURCE_LINES): the detailed
timings of the base block and of the CTA extensions (drm_mode_detailed(), drm_mode_do_interlace_quirk(),
fixup_detailed_cea_mode_clock(), the preferred one of add_detailed_modes()), the standard timings that are modes of DMT
(drm_mode_std(), drm_mode_find_dmt(), mode_is_rb(), drm_monitor_supports_rb()), the established timings
(add_established_modes()), the VICs of the video data blocks, of the HDMI vendor block and of the YCbCr 4:2:0 video data
block (add_cea_modes()), add_alternate_cea_modes() with cea_mode_alternate_clock(), drm_match_cea_mode() and
drm_match_hdmi_mode(), drm_mode_vrefresh(), drm_mode_equal(), drm_mode_compare().

Not modelled, each the same for Kodi with and without the change, and none a mode of 24 or 48 Hz: the modes that the
kernel computes (CVT and GTF: a standard timing that is no mode of DMT, CVT 3-byte codes, the modes inferred from the
range limits of a display of continuous frequencies; all of 50 Hz or more), the established timings III and the modes
of DMT (every one of 56 Hz or more: checked below), DisplayID and VTB extensions (none in the EDIDs read here: checked),
the quirks of particular displays, the 3D modes (Kodi lists none: CDRMUtils::GetModes()), and what a driver refuses
(mode_valid(): the limits of its clock, interlace, YCbCr 4:2:0).
"""
import hashlib
import os
import re
import sys

LINUX, OUT = sys.argv[1], sys.argv[2]
INPUTS = sys.argv[3:]


def read(path):
    with open(os.path.join(LINUX, path), encoding='utf-8', errors='replace') as f:
        return f.read()


def die(what):
    sys.stdout.write('FAIL: %s\n' % what)
    sys.exit(1)


EDID_C = read('drivers/gpu/drm/drm_edid.c')
MODES_C = read('drivers/gpu/drm/drm_modes.c')
CONNECTOR_C = read('drivers/gpu/drm/drm_connector.c')
UAPI = read('include/uapi/drm/drm_mode.h')
DRM_MODES_H = read('include/drm/drm_modes.h')
DRM_EDID_H = read('include/drm/drm_edid.h')
HDMI_H = read('include/linux/hdmi.h')

# What is transcribed below, as the source has it (whitespace aside): a kernel that changes one of these is read again
SOURCE_LINES = [
    (EDID_C, 'unsigned hactive = (pt->hactive_hblank_hi & 0xf0) << 4 | pt->hactive_lo;'),
    (EDID_C, 'unsigned vactive = (pt->vactive_vblank_hi & 0xf0) << 4 | pt->vactive_lo;'),
    (EDID_C, 'unsigned hblank = (pt->hactive_hblank_hi & 0xf) << 8 | pt->hblank_lo;'),
    (EDID_C, 'unsigned vblank = (pt->vactive_vblank_hi & 0xf) << 8 | pt->vblank_lo;'),
    (EDID_C, 'unsigned hsync_offset = (pt->hsync_vsync_offset_pulse_width_hi & 0xc0) << 2 | pt->hsync_offset_lo;'),
    (EDID_C, 'unsigned hsync_pulse_width = (pt->hsync_vsync_offset_pulse_width_hi & 0x30) << 4 | pt->hsync_pulse_width_lo;'),
    (EDID_C, 'unsigned vsync_offset = (pt->hsync_vsync_offset_pulse_width_hi & 0xc) << 2 | pt->vsync_offset_pulse_width_lo >> 4;'),
    (EDID_C, 'unsigned vsync_pulse_width = (pt->hsync_vsync_offset_pulse_width_hi & 0x3) << 4 | (pt->vsync_offset_pulse_width_lo & 0xf);'),
    (EDID_C, 'if (hactive < 64 || vactive < 64) return NULL;'),
    (EDID_C, 'if (pt->misc & DRM_EDID_PT_STEREO) {'),
    (EDID_C, 'if (!hsync_pulse_width || !vsync_pulse_width) {'),
    (EDID_C, 'mode->clock = le16_to_cpu(timing->pixel_clock) * 10;'),
    (EDID_C, 'mode->hsync_start = mode->hdisplay + hsync_offset;'),
    (EDID_C, 'mode->hsync_end = mode->hsync_start + hsync_pulse_width;'),
    (EDID_C, 'mode->htotal = mode->hdisplay + hblank;'),
    (EDID_C, 'mode->vsync_start = mode->vdisplay + vsync_offset;'),
    (EDID_C, 'mode->vsync_end = mode->vsync_start + vsync_pulse_width;'),
    (EDID_C, 'mode->vtotal = mode->vdisplay + vblank;'),
    (EDID_C, 'if (mode->hsync_end > mode->htotal) {'),
    (EDID_C, 'if (mode->vsync_end > mode->vtotal) {'),
    (EDID_C, '{ 1920, 1080 }, { 720, 480 }, { 1440, 480 }, { 2880, 480 }, { 720, 576 }, { 1440, 576 }, { 2880, 576 }, };'),
    (EDID_C, 'mode->vdisplay *= 2; mode->vsync_start *= 2; mode->vsync_end *= 2; mode->vtotal *= 2; mode->vtotal |= 1;'),
    (EDID_C, 'mode->flags |= (pt->misc & DRM_EDID_PT_HSYNC_POSITIVE) ? DRM_MODE_FLAG_PHSYNC : DRM_MODE_FLAG_NHSYNC;'),
    (EDID_C, 'mode->flags |= (pt->misc & DRM_EDID_PT_VSYNC_POSITIVE) ? DRM_MODE_FLAG_PVSYNC : DRM_MODE_FLAG_NVSYNC;'),
    (EDID_C, 'if (drm_edid->edid->revision >= 4) closure.preferred = true; /* first detailed timing is always preferred */ else closure.preferred = drm_edid->edid->features & DRM_EDID_FEATURE_PREFERRED_TIMING;'),
    (EDID_C, 'if (!is_detailed_timing_descriptor(timing)) return; newmode = drm_mode_detailed(closure->connector, closure->drm_edid, timing); if (!newmode) return; if (closure->preferred) newmode->type |= DRM_MODE_TYPE_PREFERRED;'),
    (EDID_C, 'vic = drm_match_cea_mode_clock_tolerance(mode, 5);'),
    (EDID_C, 'if (abs(mode->clock - clock1) < abs(mode->clock - clock2)) clock = clock1; else clock = clock2;'),
    (EDID_C, 'n = (127 - d) / 18;'),
    (EDID_C, 'num_modes += add_detailed_modes(connector, drm_edid); num_modes += add_cvt_modes(connector, drm_edid); num_modes += add_standard_modes(connector, drm_edid); num_modes += add_established_modes(connector, drm_edid); num_modes += add_cea_modes(connector, drm_edid); num_modes += add_alternate_cea_modes(connector, drm_edid); num_modes += add_displayid_detailed_modes(connector, drm_edid);'),
    (EDID_C, 'return (a == 0x00 && b == 0x00) || (a == 0x01 && b == 0x01) || (a == 0x20 && b == 0x20);'),
    (EDID_C, 'hsize = t->hsize * 8 + 248;'),
    (EDID_C, 'vrefresh_rate = vfreq + 60;'),
    (EDID_C, 'if (aspect_ratio == 0) { if (drm_edid->edid->revision < 3) vsize = hsize; else vsize = (hsize * 10) / 16; } else if (aspect_ratio == 1) vsize = (hsize * 3) / 4; else if (aspect_ratio == 2) vsize = (hsize * 4) / 5; else vsize = (hsize * 9) / 16;'),
    (EDID_C, 'if (m->hdisplay == hsize && m->vdisplay == vsize && drm_mode_vrefresh(m) == vrefresh_rate) return NULL;'),
    (EDID_C, 'if (drm_monitor_supports_rb(drm_edid)) { mode = drm_mode_find_dmt(dev, hsize, vsize, vrefresh_rate, true); if (mode) return mode; } mode = drm_mode_find_dmt(dev, hsize, vsize, vrefresh_rate, false);'),
    (EDID_C, 'return (mode->htotal - mode->hdisplay == 160) && (mode->hsync_end - mode->hdisplay == 80) && (mode->hsync_end - mode->hsync_start == 32) && (mode->vsync_start - mode->vdisplay == 3);'),
    (EDID_C, 'BUILD_BUG_ON(offsetof(typeof(*descriptor), data.other_data.data.range.flags) != 10); BUILD_BUG_ON(offsetof(typeof(*descriptor), data.other_data.data.range.formula.cvt.flags) != 15);'),
    (EDID_C, 'if (descriptor->data.other_data.data.range.flags == DRM_EDID_CVT_SUPPORT_FLAG && descriptor->data.other_data.data.range.formula.cvt.flags & DRM_EDID_CVT_FLAGS_REDUCED_BLANKING) *res = true;'),
    (EDID_C, 'unsigned long est_bits = edid->established_timings.t1 | (edid->established_timings.t2 << 8) | ((edid->established_timings.mfg_rsvd & 0x80) << 9);'),
    (EDID_C, 'for (i = 0; i <= EDID_EST_TIMINGS; i++) { if (est_bits & (1<<i)) {'),
    (EDID_C, 'if ((svd >= 1 && svd <= 64) || (svd >= 129 && svd <= 192)) return svd & 127; return svd;'),
    (EDID_C, 'if (ext[0] != CEA_EXT || cea_revision(ext) < 3) continue;'),
    (EDID_C, 'modes = add_cta_vdb_modes(connector);'),
    (EDID_C, 'if (cea_db_is_hdmi_vsdb(db)) { modes += do_hdmi_vsdb_modes(connector, (const u8 *)db, cea_db_payload_len(db)); } else if (cea_db_is_y420vdb(db)) { const u8 *vdb420 = cea_db_data(db) + 1;'),
    (EDID_C, 'modes += do_y420vdb_modes(connector, vdb420, cea_db_payload_len(db) - 1);'),
    (EDID_C, 'if (!(db[8] & (1 << 5))) goto out; offset += hdmi_vsdb_latency_length(db);'),
    (EDID_C, 'if (len < (8 + offset + 2)) goto out; /* 3D_Present */ offset++;'),
    (EDID_C, 'offset++; vic_len = db[8 + offset] >> 5;'),
    (EDID_C, 'for (i = 0; i < vic_len && len >= (9 + offset + i); i++) { u8 vic; vic = db[9 + offset + i]; modes += add_hdmi_mode(connector, vic); }'),
    (EDID_C, 'if (hdmi_vsdb_i_latency_present(db)) return 4; else if (hdmi_vsdb_latency_present(db)) return 2; else return 0;'),
    (EDID_C, 'return cea_db_is_vendor(db, HDMI_IEEE_OUI) && cea_db_payload_len(db) >= 5;'),
    (EDID_C, 'if (drm_mode_vrefresh(cea_mode) % 6 != 0) return clock;'),
    (EDID_C, 'if (cea_mode->vdisplay == 240 || cea_mode->vdisplay == 480) clock = DIV_ROUND_CLOSEST(clock * 1001, 1000); else clock = DIV_ROUND_CLOSEST(clock * 1000, 1001);'),
    (EDID_C, 'if (KHZ2PICOS(to_match->clock) != KHZ2PICOS(clock1) && KHZ2PICOS(to_match->clock) != KHZ2PICOS(clock2)) continue;'),
    (EDID_C, 'if (((vic == 8 || vic == 9 || vic == 12 || vic == 13) && mode->vtotal < 263) || ((vic == 23 || vic == 24 || vic == 27 || vic == 28) && mode->vtotal < 314)) { mode->vsync_start++; mode->vsync_end++; mode->vtotal++;'),
    (EDID_C, 'if (clock1 == clock2) continue; if (mode->clock != clock1 && mode->clock != clock2) continue; newmode = drm_mode_duplicate(dev, cea_mode);'),
    (EDID_C, 'if (mode->clock != clock1) newmode->clock = clock1; else newmode->clock = clock2;'),
    (MODES_C, 'if (mode->flags & DRM_MODE_FLAG_INTERLACE) num *= 2; if (mode->flags & DRM_MODE_FLAG_DBLSCAN) den *= 2; if (mode->vscan > 1) den *= mode->vscan;'),
    (MODES_C, 'return DIV_ROUND_CLOSEST_ULL(mul_u32_u32(num, 1000), den);'),
    (MODES_C, 'diff = ((b->type & DRM_MODE_TYPE_PREFERRED) != 0) - ((a->type & DRM_MODE_TYPE_PREFERRED) != 0); if (diff) return diff; diff = b->hdisplay * b->vdisplay - a->hdisplay * a->vdisplay; if (diff) return diff; diff = drm_mode_vrefresh(b) - drm_mode_vrefresh(a); if (diff) return diff; diff = b->clock - a->clock;'),
    (MODES_C, 'return drm_mode_match(mode1, mode2, DRM_MODE_MATCH_TIMINGS | DRM_MODE_MATCH_CLOCK | DRM_MODE_MATCH_FLAGS | DRM_MODE_MATCH_3D_FLAGS| DRM_MODE_MATCH_ASPECT_RATIO);'),
    (MODES_C, 'if (mode->status == MODE_STALE) { drm_mode_copy(mode, pmode); } else if ((mode->type & DRM_MODE_TYPE_PREFERRED) == 0 && (pmode->type & DRM_MODE_TYPE_PREFERRED) != 0) { pmode->type |= mode->type; drm_mode_copy(mode, pmode); } else { mode->type |= pmode->type; }'),
    (CONNECTOR_C, 'if (mode_itr->expose_to_userspace && drm_mode_match(mode_itr, mode, DRM_MODE_MATCH_TIMINGS | DRM_MODE_MATCH_CLOCK | DRM_MODE_MATCH_FLAGS | DRM_MODE_MATCH_3D_FLAGS)) return false;'),
]


def flat(text):
    text = re.sub(r'/\*(?!\s*first detailed timing|\s*3D_Present)[^*]*\*+(?:[^/*][^*]*\*+)*/', ' ', text)
    return ' '.join(text.split())


FLAT = {id(EDID_C): flat(EDID_C), id(MODES_C): flat(MODES_C), id(CONNECTOR_C): flat(CONNECTOR_C)}
for src, line in SOURCE_LINES:
    if ' '.join(line.split()) not in FLAT[id(src)]:
        die('the kernel source has no longer: %s' % line)

# The constants
FLAGS = {m.group(1): 1 << int(m.group(2))
         for m in re.finditer(r'#define\s+DRM_MODE_FLAG_(\w+)\s+\(1\s*<<\s*(\d+)\)', UAPI)}
for name in ('PHSYNC', 'NHSYNC', 'PVSYNC', 'NVSYNC', 'INTERLACE', 'DBLSCAN'):
    if name not in FLAGS:
        die('no DRM_MODE_FLAG_%s in drm_mode.h' % name)
MASK_3D = 0x1f << 14
if not re.search(r'#define\s+DRM_MODE_FLAG_3D_MASK\s+\(0x1f\s*<<\s*14\)', UAPI):
    die('DRM_MODE_FLAG_3D_MASK is no longer (0x1f<<14)')
TYPE_PREFERRED = 1 << 3
if not re.search(r'#define\s+DRM_MODE_TYPE_PREFERRED\s+\(1\s*<<\s*3\)', UAPI):
    die('DRM_MODE_TYPE_PREFERRED is no longer (1<<3)')
PT = {m.group(1): int(m.group(2)) << int(m.group(3))
      for m in re.finditer(r'#define\s+DRM_EDID_PT_(\w+)\s+\((\d+)\s*<<\s*(\d+)\)', DRM_EDID_H)}
for name, value in (('HSYNC_POSITIVE', 2), ('VSYNC_POSITIVE', 4), ('STEREO', 32), ('INTERLACED', 128)):
    if PT.get(name) != value:
        die('DRM_EDID_PT_%s is no longer %d' % (name, value))
for define in (r'#define EDID_TIMING_ASPECT_SHIFT\s+6\b', r'#define EDID_TIMING_ASPECT_MASK\s+\(0x3 << EDID_TIMING_ASPECT_SHIFT\)',
               r'#define EDID_TIMING_VFREQ_SHIFT\s+0\b', r'#define EDID_TIMING_VFREQ_MASK\s+\(0x3f << EDID_TIMING_VFREQ_SHIFT\)'):
    if not re.search(define, DRM_EDID_H):
        die('drm_edid.h has no longer %s' % define)
m = re.search(r'enum hdmi_picture_aspect \{([^}]*)\}', HDMI_H)
ASPECTS = [a.strip().split('=')[0].strip() for a in m.group(1).split(',') if a.strip()]
if ASPECTS[0] != 'HDMI_PICTURE_ASPECT_NONE':
    die('enum hdmi_picture_aspect does not start with NONE')
m = re.search(r'#define DRM_MODE\(([^)]*)\)', DRM_MODES_H)
if ' '.join(m.group(1).split()) != 'nm, t, c, hd, hss, hse, ht, hsk, vd, vss, vse, vt, vs, f':
    die('DRM_MODE() takes other arguments: %s' % m.group(1))


class Mode:
    __slots__ = ('clock', 'hd', 'hss', 'hse', 'ht', 'hskew', 'vd', 'vss', 'vse', 'vt', 'vscan', 'flags', 'aspect',
                 'type', 'vic')

    def __init__(self, clock, hd, hss, hse, ht, hskew, vd, vss, vse, vt, vscan, flags, aspect=0, type_=0, vic=0):
        (self.clock, self.hd, self.hss, self.hse, self.ht, self.hskew, self.vd, self.vss, self.vse, self.vt,
         self.vscan, self.flags, self.aspect, self.type, self.vic) = (clock, hd, hss, hse, ht, hskew, vd, vss, vse,
                                                                      vt, vscan, flags, aspect, type_, vic)

    def copy(self):
        return Mode(self.clock, self.hd, self.hss, self.hse, self.ht, self.hskew, self.vd, self.vss, self.vse,
                    self.vt, self.vscan, self.flags, self.aspect, self.type, self.vic)


def table(name):
    m = re.search(r'static const struct drm_display_mode ' + name + r'\[\]\s*=\s*\{', EDID_C)
    if not m:
        die('no %s in drm_edid.c' % name)
    i, depth, start, entries = m.end(), 1, None, []
    while depth:
        c = EDID_C[i]
        if c == '{':
            depth += 1
            if depth == 2:
                start = i + 1
        elif c == '}':
            depth -= 1
            if depth == 1:
                entries.append(EDID_C[start:i])
        i += 1
    # each entry with the comment before it (the number that it is)
    comments = re.findall(r'/\*\s*(\d+|0x[0-9a-fA-F]+)\s*-', EDID_C[m.end():i])
    out = []
    for text in entries:
        d = text.find('DRM_MODE(')
        if d < 0:
            out.append(None)
            continue
        j, depth = d + len('DRM_MODE('), 1
        k = j
        while depth:
            depth += {'(': 1, ')': -1}.get(text[k], 0)
            k += 1
        args = [a.strip() for a in text[j:k - 1].split(',')]
        if len(args) != 14:
            die('%s: an entry of %d arguments' % (name, len(args)))
        flags = 0
        for f in args[13].split('|'):
            f = f.strip()
            if f == '0':
                continue
            if not f.startswith('DRM_MODE_FLAG_') or f[len('DRM_MODE_FLAG_'):] not in FLAGS:
                die('%s: an unknown flag %s' % (name, f))
            flags |= FLAGS[f[len('DRM_MODE_FLAG_'):]]
        a = re.search(r'\.picture_aspect_ratio\s*=\s*(\w+)', text)
        aspect = ASPECTS.index(a.group(1)) if a else 0
        n = [int(x) for x in args[2:13]]
        out.append(Mode(n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7], n[8], n[9], n[10], flags, aspect))
    return out, comments


def vrefresh(m):
    if m.ht == 0 or m.vt == 0:
        return 0
    num, den = m.clock, m.ht * m.vt
    if m.flags & FLAGS['INTERLACE']:
        num *= 2
    if m.flags & FLAGS['DBLSCAN']:
        den *= 2
    if m.vscan > 1:
        den *= m.vscan
    return (num * 1000 + den // 2) // den


CEA1, c1 = table('edid_cea_modes_1')
CEA193, c193 = table('edid_cea_modes_193')
HDMI4K, c4k = table('edid_4k_modes')
EST, _ = table('edid_est_modes')
DMT, _ = table('drm_dmt_modes')
if len(EST) != 17 or len(CEA1) != 127 or len(CEA193) != 27 or [int(x) for x in c1] != list(range(1, 128)) or \
        [int(x) for x in c193] != list(range(193, 220)) or HDMI4K[0] is not None or len(HDMI4K) != 5:
    die('the tables of CTA-861 are not as read (127 VICs from 1, 27 from 193, 4 HDMI VICs)')
CEA = {}
for i, mode in enumerate(CEA1):
    CEA[i + 1] = mode
for i, mode in enumerate(CEA193):
    CEA[193 + i] = mode
for vic, mode in CEA.items():
    mode.vic = vic
for vic in range(1, 5):
    HDMI4K[vic].vic = vic
# (what is not modelled is of 56 Hz or more: the tables of DMT and of the established timings)
if min(vrefresh(m) for m in DMT + EST) < 56:
    die('a mode of DMT or of the established timings of less than 56 Hz')


def alternate_clock(m):
    if vrefresh(m) % 6 != 0:
        return m.clock
    if m.vd in (240, 480):
        return (m.clock * 1001 + 500) // 1000
    return (m.clock * 1000 + 500) // 1001


def picos(khz):
    return 1000000000 // khz


def match_timings(a, b):
    return (a.hd, a.hss, a.hse, a.ht, a.hskew, a.vd, a.vss, a.vse, a.vt, a.vscan) == \
        (b.hd, b.hss, b.hse, b.ht, b.hskew, b.vd, b.vss, b.vse, b.vt, b.vscan)


def match_clock(a, b):
    return picos(a.clock) == picos(b.clock) if a.clock and b.clock else a.clock == b.clock


def match_flags(a, b):
    return (a.flags & ~MASK_3D) == (b.flags & ~MASK_3D)


def equal(a, b):  # drm_mode_equal()
    return match_timings(a, b) and match_clock(a, b) and match_flags(a, b) and \
        (a.flags & MASK_3D) == (b.flags & MASK_3D) and a.aspect == b.aspect


def alternate_timings(vic, m):
    if (vic in (8, 9, 12, 13) and m.vt < 263) or (vic in (23, 24, 27, 28) and m.vt < 314):
        m.vss += 1
        m.vse += 1
        m.vt += 1
        return True
    return False


def match_cea(m, tolerance=None):  # drm_match_cea_mode(), drm_match_cea_mode_clock_tolerance()
    if not m.clock:
        return 0
    for vic in sorted(CEA):
        cea = CEA[vic].copy()
        clock1, clock2 = cea.clock, alternate_clock(cea)
        if tolerance is None:
            if picos(m.clock) != picos(clock1) and picos(m.clock) != picos(clock2):
                continue
        elif abs(m.clock - clock1) > tolerance and abs(m.clock - clock2) > tolerance:
            continue
        while True:
            if match_timings(m, cea) and match_flags(m, cea) and (not m.aspect or m.aspect == cea.aspect):
                return vic
            if not alternate_timings(vic, cea):
                break
    return 0


def match_hdmi(m, tolerance=None):  # drm_match_hdmi_mode(), ..._clock_tolerance()
    if not m.clock:
        return 0
    for vic in range(1, 5):
        h = HDMI4K[vic]
        clock1, clock2 = h.clock, alternate_clock(h)
        if tolerance is None:
            ok = picos(m.clock) in (picos(clock1), picos(clock2))
        else:
            ok = abs(m.clock - clock1) <= tolerance or abs(m.clock - clock2) <= tolerance
        if ok and match_timings(m, h) and match_flags(m, h) and (not m.aspect or m.aspect == h.aspect):
            return vic
    return 0


def detailed(d):  # drm_mode_detailed(); None where the kernel adds no mode
    hactive = (d[4] & 0xf0) << 4 | d[2]
    vactive = (d[7] & 0xf0) << 4 | d[5]
    hblank = (d[4] & 0xf) << 8 | d[3]
    vblank = (d[7] & 0xf) << 8 | d[6]
    hso = (d[11] & 0xc0) << 2 | d[8]
    hspw = (d[11] & 0x30) << 4 | d[9]
    vso = (d[11] & 0xc) << 2 | d[10] >> 4
    vspw = (d[11] & 0x3) << 4 | (d[10] & 0xf)
    misc = d[17]
    if hactive < 64 or vactive < 64 or misc & PT['STEREO'] or not hspw or not vspw:
        return None
    m = Mode((d[0] | d[1] << 8) * 10, hactive, hactive + hso, hactive + hso + hspw, hactive + hblank, 0,
             vactive, vactive + vso, vactive + vso + vspw, vactive + vblank, 0, 0)
    m.hse = min(m.hse, m.ht)
    m.vse = min(m.vse, m.vt)
    if misc & PT['INTERLACED']:
        for w, h in ((1920, 1080), (720, 480), (1440, 480), (2880, 480), (720, 576), (1440, 576), (2880, 576)):
            if m.hd == w and m.vd == h // 2:
                m.vd, m.vss, m.vse, m.vt = m.vd * 2, m.vss * 2, m.vse * 2, m.vt * 2 | 1
        m.flags |= FLAGS['INTERLACE']
    m.flags |= FLAGS['PHSYNC'] if misc & PT['HSYNC_POSITIVE'] else FLAGS['NHSYNC']
    m.flags |= FLAGS['PVSYNC'] if misc & PT['VSYNC_POSITIVE'] else FLAGS['NVSYNC']
    # fixup_detailed_cea_mode_clock()
    vic = match_cea(m, 5)
    if vic:
        clock1, clock2 = CEA[vic].clock, alternate_clock(CEA[vic])
    else:
        vic = match_hdmi(m, 5)
        if not vic:
            return m
        clock1, clock2 = HDMI4K[vic].clock, alternate_clock(HDMI4K[vic])
    m.clock = clock1 if abs(m.clock - clock1) < abs(m.clock - clock2) else clock2
    return m


def dmt(hsize, vsize, fresh, rb):
    for p in DMT:
        is_rb = p.ht - p.hd == 160 and p.hse - p.hd == 80 and p.hse - p.hss == 32 and p.vss - p.vd == 3
        if p.hd == hsize and p.vd == vsize and vrefresh(p) == fresh and is_rb == rb:
            return p.copy()
    return None


class Edid:
    def __init__(self, data):
        if len(data) < 128 or len(data) % 128 or data[:8] != bytes([0, 255, 255, 255, 255, 255, 255, 0]):
            die('not an EDID')
        self.data = data
        self.revision = data[19]
        self.blocks = [data[128 * i:128 * (i + 1)] for i in range(1, min(data[126], len(data) // 128 - 1) + 1)]
        for b in self.blocks:
            if b[0] not in (0x02,):
                die('an extension block 0x%02x that this model does not read' % b[0])

    def descriptors(self):  # drm_for_each_detailed_block()
        for i in range(4):
            yield self.data[54 + 18 * i:72 + 18 * i]
        for b in self.blocks:
            d = b[2]
            if 4 <= d <= 127:
                for i in range((127 - d) // 18):
                    yield b[d + 18 * i:d + 18 * (i + 1)]

    def data_blocks(self):  # cea_db_iter_for_each(): (tag, payload)
        for b in self.blocks:
            d = b[2]
            if b[1] < 3 or d < 4 or d > 127:
                continue
            at, end = 4, d
            while at + 1 <= end and at + 1 + (b[at] & 0x1f) <= end:
                yield b[at] >> 5, b[at + 1:at + 1 + (b[at] & 0x1f)], b[at:at + 1 + (b[at] & 0x1f)]
                at += 1 + (b[at] & 0x1f)

    def limits(self):
        """(a vendor block of HDMI, the highest TMDS clock in kHz, FRL, the lowest refresh rate, the lowest line rate) of
        the EDID, for the 48 Hz mode made of the 60 Hz one (not of the kernel: of EDID 1.4, HDMI 1.4b and HDMI 2.x)"""
        hdmi, tmds, frl, hz, line = False, 0, False, 0, 0
        for i in range(4):
            d = self.data[54 + 18 * i:72 + 18 * i]
            if d[:4] == bytes([0, 0, 0, 0xfd]):
                hz, line = d[5] + 255 * (d[4] & 3 == 3), d[7] + 255 * (d[4] & 12 == 12)
        for tag, payload, _ in self.data_blocks():
            oui = bytes(payload[:3])
            if tag == 3 and oui == b'\x03\x0c\x00' and len(payload) >= 5:
                hdmi, tmds = True, max(tmds, payload[6] * 5000 if len(payload) > 6 and payload[6] else 165000)
            if (tag == 3 and oui == b'\xd8\x5d\xc4' or tag == 7 and payload[:1] == b'\x79') and len(payload) >= 7:
                hdmi, tmds, frl = True, max(tmds, payload[4] * 5000), frl or payload[6] >= 16
        return hdmi, tmds, frl, hz, line

    def supports_rb(self):
        if self.revision >= 4:
            return any(d[0] == 0 and d[1] == 0 and d[2] == 0 and d[3] == 0xfd and d[10] == 0x04 and d[15] & 0x10
                       for d in self.descriptors())
        return bool(self.data[20] & 0x80)

    def std(self, a, b, probed):  # drm_mode_std(), where the mode is one of DMT
        if (a, b) in ((0, 0), (1, 1), (0x20, 0x20)):
            return None
        aspect, hsize, fresh = (b & 0xc0) >> 6, a * 8 + 248, (b & 0x3f) + 60
        vsize = {0: hsize if self.revision < 3 else hsize * 10 // 16, 1: hsize * 3 // 4, 2: hsize * 4 // 5,
                 3: hsize * 9 // 16}[aspect]
        if fresh == 60 and (hsize, vsize) in ((1360, 765), (1368, 769)):
            hsize, vsize = 1366, 768
        if any(m.hd == hsize and m.vd == vsize and vrefresh(m) == fresh for m in probed):
            return None
        if hsize == 1366 and vsize == 768 and fresh == 60:
            return None  # (computed by CVT: not modelled)
        if self.supports_rb():
            m = dmt(hsize, vsize, fresh, True)
            if m:
                return m
        return dmt(hsize, vsize, fresh, False)  # (else computed by CVT or GTF: not modelled)

    def modes(self):
        probed = []
        # add_detailed_modes()
        preferred = self.revision >= 4 or bool(self.data[24] & 0x02)
        for d in self.descriptors():
            if d[0] == 0 and d[1] == 0:
                continue
            m = detailed(d)
            if m is None:
                continue
            if preferred:
                m.type |= TYPE_PREFERRED
            probed.append(m)
            preferred = False
        # add_standard_modes()
        for i in range(8):
            m = self.std(self.data[38 + 2 * i], self.data[39 + 2 * i], probed)
            if m:
                probed.append(m)
        if self.revision >= 1:
            for d in self.descriptors():
                if d[0] == 0 and d[1] == 0 and d[2] == 0 and d[3] == 0xfa:
                    for i in range(6):
                        m = self.std(d[5 + 2 * i], d[6 + 2 * i], probed)
                        if m:
                            probed.append(m)
        # add_established_modes()
        bits = self.data[35] | self.data[36] << 8 | (self.data[37] & 0x80) << 9
        for i in range(17):
            if bits & (1 << i):
                probed.append(EST[i].copy())
        # add_cea_modes(): the VICs of every video data block, then the HDMI VICs and the 4:2:0 ones, in order
        blocks = list(self.data_blocks())
        for tag, payload, _ in blocks:
            if tag == 2:
                for svd in payload:
                    vic = svd & 127 if 1 <= svd <= 64 or 129 <= svd <= 192 else svd
                    if vic in CEA:
                        probed.append(CEA[vic].copy())
        for tag, payload, whole in blocks:
            if tag == 3 and len(payload) >= 5 and payload[0:3] == bytes([0x03, 0x0c, 0x00]):
                self.hdmi_vics(whole, len(payload), probed)
            elif tag == 7 and len(payload) >= 1 and payload[0] == 14:
                for svd in payload[1:]:
                    vic = svd & 127 if 1 <= svd <= 64 or 129 <= svd <= 192 else svd
                    if vic in CEA:
                        probed.append(CEA[vic].copy())
        # add_alternate_cea_modes()
        if self.blocks:
            added = []
            for m in probed:
                vic = match_cea(m)
                if vic:
                    cea = CEA[vic]
                else:
                    vic = match_hdmi(m)
                    if not vic:
                        continue
                    cea = HDMI4K[vic]
                clock1, clock2 = cea.clock, alternate_clock(cea)
                if clock1 == clock2 or m.clock not in (clock1, clock2):
                    continue
                n = cea.copy()
                n.flags |= m.flags & MASK_3D
                n.clock = clock1 if m.clock != clock1 else clock2
                added.append(n)
            probed += added
        # drm_connector_list_update()
        modes = []
        for p in probed:
            for m in modes:
                if equal(p, m):
                    if not m.type & TYPE_PREFERRED and p.type & TYPE_PREFERRED:
                        p.type |= m.type
                        modes[modes.index(m)] = p
                    else:
                        m.type |= p.type
                    break
            else:
                modes.append(p)
        # drm_mode_sort() (stable), then what Kodi is given (drm_mode_expose_to_userspace())
        modes.sort(key=lambda m: (not m.type & TYPE_PREFERRED, -m.hd * m.vd, -vrefresh(m), -m.clock))
        exposed = []
        for m in modes:
            if not any(match_timings(e, m) and match_clock(e, m) and match_flags(e, m) and
                       (e.flags & MASK_3D) == (m.flags & MASK_3D) for e in exposed):
                exposed.append(m)
        return exposed

    def hdmi_vics(self, db, length, probed):  # do_hdmi_vsdb_modes(): the HDMI VICs
        if length < 8 or not db[8] & (1 << 5):
            return
        offset = (4 if db[8] & 0x40 else 2) if db[8] & 0x80 else 0
        if length < 8 + offset + 2:
            return
        offset += 1
        offset += 1
        vic_len = db[8 + offset] >> 5
        i = 0
        while i < vic_len and length >= 9 + offset + i:
            vic = db[9 + offset + i]
            if 1 <= vic <= 4:
                probed.append(HDMI4K[vic].copy())
            i += 1


# Synthetic EDIDs, byte by byte: each a display that the test needs (the comments say which)
def dtd(m):
    hblank, vblank, hso, hspw, vso, vspw = m.ht - m.hd, m.vt - m.vd, m.hss - m.hd, m.hse - m.hss, m.vss - m.vd, \
        m.vse - m.vss
    if m.clock % 10 or m.flags & FLAGS['INTERLACE']:
        die('a synthetic detailed timing must be progressive, of a clock of 10 kHz steps')
    c = m.clock // 10
    return bytes([c & 0xff, c >> 8, m.hd & 0xff, hblank & 0xff, (m.hd >> 8) << 4 | hblank >> 8, m.vd & 0xff,
                  vblank & 0xff, (m.vd >> 8) << 4 | vblank >> 8, hso & 0xff, hspw & 0xff, (vso & 0xf) << 4 | vspw & 0xf,
                  (hso >> 8) << 6 | (hspw >> 8) << 4 | (vso >> 4) << 2 | vspw >> 4, 0, 0, 0, 0, 0,
                  0x18 | (2 if m.flags & FLAGS['PHSYNC'] else 0) | (4 if m.flags & FLAGS['PVSYNC'] else 0)])


def name_descriptor(text):
    t = text.encode()[:13]
    return bytes([0, 0, 0, 0xfc, 0]) + t + (b'\n' + b' ' * 12)[:13 - len(t)]


def checksum(block):
    return block[:127] + bytes([(256 - sum(block[:127]) % 256) % 256])


def synthetic(name, dtds, svds=(), hdmi_vics=(), y420=(), tmds=None, ranges=None):
    base = bytearray([0, 255, 255, 255, 255, 255, 255, 0, 0x22, 0xf0, 0x48, 0x48, 1, 0, 0, 0, 1, 36, 1, 3, 0x80, 0x50,
                      0x2d, 0x78, 0x0a])
    base += bytes(10) + bytes(3) + bytes([1, 1] * 8)
    descriptors = [dtd(m) for m in dtds[:2]] + [name_descriptor(name)]
    if ranges:  # the lowest and highest refresh rate, and line rate in kHz
        descriptors.append(bytes([0, 0, 0, 0xfd, 0]) + bytes(ranges) + bytes([60, 0, 0x0a]) + b' ' * 6)
    while len(descriptors) < 4:
        descriptors.append(bytes([0, 0, 0, 0x10]) + bytes(14))
    for d in descriptors:
        base += d
    base += bytes([1, 0])
    blocks = b''
    if svds:
        blocks += bytes([2 << 5 | len(svds)]) + bytes(svds)
    if hdmi_vics:
        payload = bytes([0x03, 0x0c, 0x00, 0x10, 0x00, 0x00, 0x3c, 0x20, 0x00, len(hdmi_vics) << 5]) + bytes(hdmi_vics)
        blocks += bytes([3 << 5 | len(payload)]) + payload
    if tmds:  # the highest TMDS clock of the vendor blocks of HDMI 1.4b and (0: none of that) of HDMI 2.x, in MHz
        blocks += bytes([3 << 5 | 7, 0x03, 0x0c, 0x00, 0x10, 0x00, 0x00, tmds[0] // 5])
        if tmds[1]:
            blocks += bytes([3 << 5 | 7, 0xd8, 0x5d, 0xc4, 1, tmds[1] // 5, 0x80, 0])
    if y420:
        blocks += bytes([7 << 5 | (len(y420) + 1), 14]) + bytes(y420)
    ext = bytearray([2, 3, 4 + len(blocks), 0x70]) + blocks
    for m in dtds[2:]:
        ext += dtd(m)
    ext += bytes(128 - len(ext))
    return checksum(bytes(base)) + checksum(bytes(ext))


def cea(vic):
    return CEA[vic].copy()


def custom(clock, hd, hss, hse, ht, vd, vss, vse, vt):
    return Mode(clock, hd, hss, hse, ht, 0, vd, vss, vse, vt, 0, FLAGS['PHSYNC'] | FLAGS['PVSYNC'])


SYNTHETIC = [
    # a 4K TV with the 24 Hz modes of CTA-861 and no 48 Hz mode
    ('s-4k-no48', [cea(97)], [97, 96, 95, 94, 93, 16, 31, 32, 34, 33, 4, 19, 60, 5, 20, 3, 18], (), ()),
    # ... and that announces the 48 Hz ones
    ('s-4k-48', [cea(97)], [97, 96, 95, 94, 93, 16, 31, 32, 34, 33, 4, 19, 60, 111, 114], (), ()),
    # a 1080p TV whose 24 Hz mode is only in a detailed timing
    ('s-1080-dtd24', [cea(16), cea(32)], [16, 4, 3], (), ()),
    # a 4K TV with 1080p24 and no 2160p24, and one with 2160p24 and no 1080p24 (Dolby Vision decides at a size)
    ('s-4k-1080p24-only', [cea(97)], [97, 95, 94, 16, 32], (), ()),
    ('s-4k-2160p24-only', [cea(97)], [97, 93, 16, 31], (), ()),
    # 4096x2160 at 24 Hz
    ('s-dci', [cea(97)], [97, 93, 98, 102, 16, 32], (), ()),
    # 2560x1080 at 24 Hz (VIC 86, whose 48 Hz mode is VIC 113)
    ('s-ultrawide', [cea(90)], [90, 86, 16, 32], (), ()),
    # a 4K TV of HDMI 1.4: its 4K modes in the HDMI vendor block
    ('s-hdmi14-4k', [cea(16)], [16, 32, 31], (1, 2, 3, 4), ()),
    # 8K at 24 Hz (VIC 194, whose 48 Hz mode is VIC 197)
    ('s-8k', [cea(97)], [97, 93, 194, 16, 32], (), ()),
    # 720p at 24 Hz (VIC 60): its 48 Hz mode of CTA-861 (VIC 108) has other totals, none is made
    ('s-720p24', [cea(4)], [4, 19, 60, 62], (), ()),
    # 2160p only in YCbCr 4:2:0
    ('s-y420', [cea(16)], [16, 32, 31], (), (93, 97)),
    # a PC monitor at 144 Hz (a whole-number multiple of 48 fps) with 1080p24
    ('s-pc144', [custom(356400, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125)], [16, 32, 31], (), ()),
    # 1080p48 in a detailed timing
    ('s-1080-48-dtd', [cea(16), cea(111)], [16, 32, 4], (), ()),
    # a 1080p TV whose first 24 Hz mode of that size, in a detailed timing, has other sync positions than that of
    # CTA-861 (it makes none), and the 24 Hz mode of CTA-861 after it (it makes one)
    ('s-1080-two24', [cea(16), custom(74250, 1920, 2008, 2052, 2750, 1080, 1084, 1089, 1125)], [16, 32, 4], (), ()),
    # a PC monitor of 2560x1440 with 1920x1440 at 60 Hz beside 1080p60: two heights at the width of the menus
    ('s-pc-two-heights', [custom(241500, 2560, 2608, 2640, 2720, 1440, 1443, 1448, 1481),
                          custom(234000, 1920, 2048, 2256, 2600, 1440, 1441, 1444, 1500)], [16, 32, 31, 4], (), ()),
    # HDMI 2.0 displays, for the 48 Hz mode made of the 60 Hz one: 600 MHz; 300 MHz, with 2160p60 in YCbCr 4:2:0 only;
    # refresh rates from 50 Hz; line rates from 110 kHz
    ('s-hdmi20', [cea(97)], [97, 96, 95, 94, 93, 16, 31, 32, 34, 4], (), (), (300, 600), (24, 75, 15, 160)),
    ('s-hdmi20-300', [cea(95)], [95, 94, 93, 16, 31, 32, 34, 4], (), (97, 96), (300, 0)),
    ('s-from-50-hz', [cea(97)], [97, 96, 95, 93, 16, 31, 32, 4], (), (), (300, 600), (50, 75, 15, 160)),
    ('s-from-110-khz', [cea(97)], [97, 96, 95, 93, 16, 31, 32, 4], (), (), (300, 600), (24, 75, 110, 160)),
]


def emit():
    os.makedirs(OUT, exist_ok=True)
    displays = []
    for arg in INPUTS:
        name, path = arg.split('=', 1)
        with open(path, 'rb') as f:
            displays.append((name, 'real', f.read()))
    for name, *display in SYNTHETIC:
        data = synthetic(name, *display)
        with open(os.path.join(OUT, name + '.bin'), 'wb') as f:
            f.write(data)
        displays.append((name, 'synthetic', data))

    lines = ['// generated by mode48/kernel_modes.py from the kernel source of the build folder: do not edit',
             '#pragma once', '#include <cstdint>', '#include <vector>', '',
             'struct KMode', '{',
             '  int vic, clock, hd, hss, hse, ht, hskew, vd, vss, vse, vt, vscan;', '  unsigned flags;',
             '  int aspect, vrefresh, alternateClock;', '};', '',
             'inline constexpr unsigned K_PHSYNC = %du, K_NHSYNC = %du, K_PVSYNC = %du, K_NVSYNC = %du, '
             'K_INTERLACE = %du, K_DBLSCAN = %du;' % tuple(FLAGS[n] for n in ('PHSYNC', 'NHSYNC', 'PVSYNC', 'NVSYNC',
                                                                            'INTERLACE', 'DBLSCAN')), '']

    def kmode(m):
        return '{%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %du, %d, %d, %d}' % (
            m.vic, m.clock, m.hd, m.hss, m.hse, m.ht, m.hskew, m.vd, m.vss, m.vse, m.vt, m.vscan, m.flags, m.aspect,
            vrefresh(m), alternate_clock(m))
    lines.append('//! edid_cea_modes_1 and edid_cea_modes_193, by VIC')
    lines.append('inline const std::vector<KMode>& KernelCta()\n{\n  static const std::vector<KMode> m{')
    lines += ['      %s,' % kmode(CEA[v]) for v in sorted(CEA)]
    lines.append('  };\n  return m;\n}')
    lines.append('//! edid_4k_modes, by HDMI VIC')
    lines.append('inline const std::vector<KMode>& KernelHdmi()\n{\n  static const std::vector<KMode> m{')
    lines += ['      %s,' % kmode(HDMI4K[v]) for v in range(1, 5)]
    lines.append('  };\n  return m;\n}')
    with open(os.path.join(OUT, 'kernel_tables.h'), 'w') as f:
        f.write('\n'.join(lines) + '\n')

    lines = ['// generated by mode48/kernel_modes.py from the kernel source of the build folder and the EDIDs: do not '
             'edit', '#pragma once', '#include <cstdint>', '#include <vector>', '',
             'struct DMode', '{', '  int clock, hd, hss, hse, ht, hskew, vd, vss, vse, vt, vscan;',
             '  unsigned flags;', '  bool preferred;', '};', '',
             'struct Display', '{', '  const char* name;', '  bool real;', '  std::vector<uint8_t> edid;',
             '  std::vector<DMode> modes;',
             '  // what the EDID says of its limits: Edid.limits()',
             '  bool hdmi;', '  int tmdsKHz;', '  bool frl;', '  int minHz, minLineKHz;', '};', '',
             'inline const std::vector<Display>& Displays()\n{\n  static const std::vector<Display> d{']
    for name, kind, data in displays:
        modes = Edid(data).modes()
        sys.stdout.write('DISPLAY %s (%s, sha256 %s): %d modes;%s\n' % (
            name, kind, hashlib.sha256(data).hexdigest()[:12], len(modes),
            ''.join(' %dx%d%s@%.3f%s' % (m.hd, m.vd, 'i' if m.flags & FLAGS['INTERLACE'] else '',
                                        m.clock * 1000.0 * (2 if m.flags & FLAGS['INTERLACE'] else 1) / (m.ht * m.vt),
                                        '*' if m.type & TYPE_PREFERRED else '') for m in modes)))
        lines.append('      {"%s", %s, {%s},' % (name, 'true' if kind == 'real' else 'false',
                                                  ', '.join('%d' % b for b in data)))
        lines.append('       {%s},' % ', '.join(
            '{%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %du, %s}' % (
                m.clock, m.hd, m.hss, m.hse, m.ht, m.hskew, m.vd, m.vss, m.vse, m.vt, m.vscan, m.flags,
                'true' if m.type & TYPE_PREFERRED else 'false') for m in modes))
        hdmi, tmds, frl, hz, line = Edid(data).limits()
        sys.stdout.write('  LIMITS %s: HDMI %s, TMDS %d kHz, FRL %s, from %d Hz and %d kHz\n' % (name, hdmi, tmds, frl, hz,
                                                                                               line))
        lines.append('       %s, %d, %s, %d, %d},' % ('true' if hdmi else 'false', tmds, 'true' if frl else 'false', hz,
                                                     line))
    lines.append('  };\n  return d;\n}')
    with open(os.path.join(OUT, 'displays.h'), 'w') as f:
        f.write('\n'.join(lines) + '\n')


emit()
