#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The slot of the HDR metadata over HDMI on i915 and xe (hdmi_hdr_slot, linux-9907 and 9919): the functions that choose, write,
change and read back the InfoFrames of an HDMI port, cut out of the sources of the recipe and run over simulated
registers; see run-linux.sh.

hdmi_hdr_slot.py patch <source>              what the patches of the recipe in $RG_TREE change in the files below; and in
                                             <source>/before the same without the patches that add the choice
hdmi_hdr_slot.py check <source> [<mutant>]   hdmi_hdr_slot_test.c on both: with the choice as it comes, every read and
                                             write of a register is the one of before; with it, what each slot holds, what
                                             a commit keeps, the read back, and what hades_output tells. <mutant>: one of MUTANTS made first (status
                                             2 where its text is not there exactly once)
hdmi_hdr_slot.py mutants                     their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dp_hdr10plus import DDI, H10, HDMI, HDMIH, DRMH, HERE, I915, REGS, VIDEO, func, patch, registers  # noqa: E402

SLOT, VSIF = I915 + 'intel_hdmi_gmp_hdr.h', I915 + 'intel_hdmi_vsif.h'
TOLD = I915 + 'intel_display_debugfs.c'
FILES = (HDMI, DDI, TOLD, SLOT, VSIF, H10, REGS, VIDEO, HDMIH, DRMH)
MADE = ('module_param(hdmi_hdr_slot, int, 0644);', '\tINTEL_HDMI_DRM_DIP_REPEATED,')
CUT = ('hsw_infoframe_enable', 'hsw_dip_data_reg', 'hsw_dip_data_size', 'hsw_write_infoframe', 'hsw_read_infoframe',
       'hsw_infoframes_enabled', '=infoframe_type_to_idx', 'intel_hdmi_infoframe_enable', 'intel_hdmi_infoframes_enabled',
       'intel_hdmi_drm_dip', 'intel_hdmi_drm_in_gmp', '?intel_hdmi_drm_took_dip', 'intel_write_infoframe',
       '?intel_hdmi_write_drm_infoframe_elsewhere', '?intel_hdmi_write_gmp_drm_infoframe', 'intel_hdmi_write_drm_infoframe',
       'intel_hdmi_write_vendor_infoframe', 'intel_hdmi_hdr10plus_in_dip', 'intel_read_infoframe',
       '?intel_hdmi_read_drm_dip', 'intel_hdmi_read_hdr10plus', 'intel_hdmi_read_drm_infoframe',
       'intel_hdmi_hdr10plus_receiver', 'intel_hdmi_hdr10plus_cta_vic', '?intel_hdmi_vendor_dip_free',
       '?intel_hdmi_choose_drm_dip', 'intel_hdmi_compute_avi_infoframe', 'intel_hdmi_compute_spd_infoframe',
       'intel_hdmi_empty_vsif', 'intel_hdmi_compute_hdmi_infoframe', 'intel_hdmi_compute_drm_infoframe',
       'intel_hdmi_vendor_dip_off', 'intel_hdmi_fastset_hdr10plus', '?intel_hdmi_drm_dip_matches', 'intel_hdmi_drm_matches',
       'intel_hdmi_sync_drm_infoframe', 'intel_hdmi_fastset_infoframes', 'hsw_set_infoframes')

FREE = 'static bool intel_hdmi_vendor_dip_free('
# (name, file, text, what it becomes)
MUTANTS = (
    ('gmp-for-spd', SLOT, 'asked == 2)\n\t\tdip = INTEL_HDMI_DRM_DIP_SPD', 'asked == 2)\n\t\tdip = INTEL_HDMI_DRM_DIP_GMP'),
    ('one-that-is-not-known', SLOT, 'else if (asked == 3)', 'else if (asked)'),
    ('vendor-though-in-use', SLOT, 'dip == INTEL_HDMI_DRM_DIP_VENDOR && !vendor_free ?', '0 ?'),
    ('slot-changes-in-a-mode', SLOT, 'if (kept != INTEL_HDMI_DRM_DIP_NONE)', 'if (0)'),
    ('own-where-the-vendor-is-in-use', SLOT, '!vendor_free ? INTEL_HDMI_DRM_DIP_GMP : dip', '!vendor_free ? INTEL_HDMI_DRM_DIP_DRM : dip'),
    ('kept-of-another-mode', HDMI, '    intel_crtc_has_type(old, INTEL_OUTPUT_HDMI) &&\n\t    drm_mode_equal(&old->hw.adjusted_mode, &crtc_state->hw.adjusted_mode))',
     '    intel_crtc_has_type(old, INTEL_OUTPUT_HDMI))'),
    ('kept-of-sdr', HDMI, 'old->hw.active && old->infoframes.drm.any.type == HDMI_INFOFRAME_TYPE_DRM &&', 'old->hw.active &&'),
    ('kept-of-an-output-that-was-off', HDMI, 'if (old && old->hw.active && old->infoframes.drm', 'if (old && old->infoframes.drm'),
    ('spd-sent-as-well', HDMI, 'if (!crtc_state->has_infoframe ||\n\t    intel_hdmi_drm_dip_has(crtc_state->hdmi_drm_dip, HDMI_INFOFRAME_TYPE_SPD))', 'if (!crtc_state->has_infoframe)'),
    ('chosen-in-sdr', HDMI, '!crtc_state->has_infoframe || !conn_state->hdr_output_metadata)\n\t\treturn;\n\n\tif (state', '!crtc_state->has_infoframe)\n\t\treturn;\n\n\tif (state'),
    ('vendor-kept-as-well', HDMI, ' ||\n\t    crtc_state->hdmi_drm_dip == INTEL_HDMI_DRM_DIP_VENDOR) {', ') {'),
    ('no-vic-at-all', HDMI, 'const bool hdr = crtc_state->hdmi_drm_dip == INTEL_HDMI_DRM_DIP_VENDOR;', 'const bool hdr = false;'),
    ('free-with-hdr10plus', HDMI, 'if (conn_state->hdr10plus_vsif ||\n\t    intel_hdmi_hdr10plus_receiver(to_intel_connector(connector)) >= 0)\n\t\treturn false;\n\tif (to', 'if (to'),
    ('free-with-3d', HDMI, 'if ((mode->flags & DRM_MODE_FLAG_3D_MASK) ||\n\t    (old &&', 'if ((old &&'),
    ('free-after-3d', HDMI, ' ||\n\t    (old && old->hw.active && (old->hw.adjusted_mode.flags & DRM_MODE_FLAG_3D_MASK)))\n\t\treturn false;\n\tif (drm', ')\n\t\treturn false;\n\tif (drm'),
    ('free-without-the-cta-vic', HDMI, 'if (!cta_vic || !info->hdmi.scdc.supported || !info->vics)\n\t\treturn false;', 'if (1)\n\t\treturn true;'),
    ('free-with-the-tunnel', HDMI, 'return crtc_state->dv_lab_hdr10t;', 'return true;'),
    ('not-found-again', HDMI, 'if (intel_hdmi_dip_holds_drm((const u8 *)&header)) {', 'if (0) {'),
    ('spd-read-from-it', HDMI, ' ||\n\t    intel_hdmi_drm_took_dip(crtc_state, type)) /* Hades: the HDR metadata are there */', ')'),
    ('spd-written-over-it', HDMI, 'if (intel_hdmi_drm_took_dip(crtc_state, type)) {', 'if (0) {'),
    ('looked-at-in-its-own', HDMI, 'if (!(intel_de_read(display, ctl) & hsw_infoframe_enable(type)))', 'if (!(intel_de_read(display, ctl) & VIDEO_DIP_ENABLE_DRM_GLK))'),
    ('not-looked-at', HDMI, 'intel_hdmi_infoframe_enable(intel_hdmi_drm_dip_type(crtc_state->hdmi_drm_dip))) ||', 'intel_hdmi_infoframe_enable(HDMI_INFOFRAME_TYPE_DRM)) ||'),
    ('hole-filled', SLOT, 'memmove(&dip[0], &dip[1], 3);', ''),
    ('told-from-its-own-slot-alone', TOLD, 'intel_hdmi_infoframe_enable(intel_hdmi_drm_dip_type(crtc_state->hdmi_drm_dip));', 'intel_hdmi_infoframe_enable(HDMI_INFOFRAME_TYPE_DRM);'),
    ('an-infoframe-that-goes-out-not-told', TOLD, 'frame->any.type != type)', 'frame->any.type == type)'),
    ('repeated-as-its-own', SLOT, 'asked == 4)\n\t\tdip = INTEL_HDMI_DRM_DIP_REPEATED', 'asked == 4)\n\t\tdip = INTEL_HDMI_DRM_DIP_DRM'),
    ('repeated-once', SLOT, 'return type == HDMI_PACKET_TYPE_GAMUT_METADATA ? HDMI_INFOFRAME_TYPE_SPD : 0;', 'return 0;'),
    ('repeated-found-as-one', HDMI, 'INTEL_HDMI_DRM_DIP_REPEATED : others[i];', 'others[i] : others[i];'),
    ('repeated-with-one-lost', HDMI, 'if (!intel_hdmi_drm_dip_matches(encoder, crtc_state, type, expected))\n\t\t\treturn false;',
     'return intel_hdmi_drm_dip_matches(encoder, crtc_state, type, expected);'),
    ('one-that-gave-its-slot-told', TOLD, ' ||\n\t    frame->any.type != type)', ')'),
)


def build(texts, d, new):
    os.makedirs(os.path.join(d, 'linux'), exist_ok=True)
    os.makedirs(os.path.join(d, 'drm/display'), exist_ok=True)
    declared, defined = [], []
    for name in CUT:
        if name.startswith('?'):
            name = name[1:]
            if not re.search(r'\b%s\(' % name, texts[HDMI]):
                continue
        body = func(texts[HDMI], name)
        if not name.startswith('='):
            declared.append(body.split('\n{\n', 1)[0] + ';')
        defined.append(body)
    ddi = func(texts[DDI], 'intel_ddi_update_pipe_hdmi')
    if new:     # (what the file hades_output tells of it)
        defined += [func(texts[TOLD], name) for name in ('hades_output_infoframe', 'hades_output_eotf')]
    # (the order of the read back, as intel_ddi_get_config() has it)
    config = re.findall(r'^\t(intel_(?:hdmi_)?read_(?:drm_dip|infoframe|hdr10plus|drm_infoframe)\((?:[^;]*)\);)', texts[DDI], re.M)
    if len(config) != 5 + new:
        sys.exit('NOT BUILT: %d reads of InfoFrames in intel_ddi_get_config()' % len(config))
    readback = ('static void read_back(struct intel_encoder *encoder, struct intel_crtc_state *pipe_config)\n{\n\t' +
                '\n\t'.join(config) + '\n}\n')
    put = {'cut.inc': '\n'.join(declared) + '\n\n' + '\n'.join(defined) + '\n' + ddi + '\n' + readback,
           'regs.inc': registers(texts[REGS]), 'linux/hdmi.h': texts[HDMIH], 'drm/drm_hdr10plus.h': texts[DRMH],
           'intel_hdr10plus.h': texts[H10], 'intel_hdmi_gmp_hdr.h': texts[SLOT], 'intel_hdmi_vsif.h': texts[VSIF],
           'video.c': texts[VIDEO], 'linux/errno.h': '#include <asm/errno.h>\n', 'linux/string.h': '#include <string.h>\n'}
    for name in ('linux/types.h', 'linux/device.h', 'linux/bitops.h', 'linux/bug.h', 'linux/export.h',
                 'drm/display/drm_dp.h', 'linux/kernel.h', 'linux/module.h', 'linux/bits.h'):
        put[name] = ''
    for name, text in put.items():
        with open(os.path.join(d, name), 'w', encoding='utf-8', errors='surrogateescape') as f:
            f.write(text)
    r = subprocess.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-DWITH_SLOT=%d' % new, '-I', d, '-o', os.path.join(d, 't'),
                        os.path.join(HERE, 'hdmi_hdr_slot_test.c')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        sys.exit('NOT BUILT (%s): %s' % ('new' if new else 'before', r.stdout.decode(errors='replace')[:3000]))


def read(root):
    return {f: open(os.path.join(root, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}


def check(src, mutant):
    texts = read(src)
    if mutant:
        m = [x for x in MUTANTS if x[0] == mutant]
        if len(m) != 1 or texts[m[0][1]].count(m[0][2]) != 1:
            print('MUTANT %s cannot be made' % mutant)
            sys.exit(2)
        texts[m[0][1]] = texts[m[0][1]].replace(m[0][2], m[0][3])
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        trace, failed, checks = {}, 0, 1
        for name, t in (('before', read(os.path.join(src, 'before'))), ('new', texts)):
            d = os.path.join(tmp, name)
            build(t, d, int(name == 'new'))
            r = subprocess.run([os.path.join(d, 't')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
            out = r.stdout.decode(errors='replace').split('\n')
            trace[name] = [x for x in out if x.startswith('= ')]
            rest = [x for x in out if x and not x.startswith('= ')]
            last = re.match(r'^checks (\d+) failed (\d+)$', rest[-1]) if rest else None
            if not last:
                print('\n'.join(rest[-30:]))
                sys.exit('NO VERDICT (%s), exit %d' % (name, r.returncode))
            for x in rest:
                if x.startswith('FAILED '):
                    print(x)
            checks += int(last.group(1))
            failed += int(last.group(2))
        if not trace['before'] or trace['before'] != trace['new']:
            failed += 1
            i = next((i for i, (a, b) in enumerate(zip(trace['before'], trace['new'])) if a != b), -1)
            print('FAILED as it comes the registers are not those of before: %d and %d lines, first at %d: %s'
                  % (len(trace['before']), len(trace['new']), i, (trace['before'][i:i + 1], trace['new'][i:i + 1])))
        else:
            print('as it comes: the same %d reads and writes of registers as before' % len(trace['before']))
        print('hdmi hdr slot: %d checks, %d failed' % (checks, failed))
        sys.exit(1 if failed else 0)


if len(sys.argv) == 3 and sys.argv[1] == 'patch':
    patch(sys.argv[2], FILES, MADE, 'choose the slot of the HDR metadata over HDMI')
elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
    check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
    print('\n'.join(m[0] for m in MUTANTS))
else:
    sys.exit(__doc__)
