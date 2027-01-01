#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""HDR10+ over DisplayPort on i915 (linux-9867): the functions that compute, write and read back the InfoFrame SDPs of a
DisplayPort port, cut out of the sources of the recipe and run over simulated registers; see run-linux.sh.

dp_hdr10plus.py patch <source>              what the patches of the recipe in $RG_TREE change in the files below, in the
                                            order of scripts/unpack, with -F0; and in <source>/before the same without the
                                            patch that sends HDR10+ over DisplayPort (found by its content)
dp_hdr10plus.py check <source> [<mutant>]   dp_hdr10plus_test.c on both: without HDR10+, every read and write of a
                                            register is the one of before; with it, the bytes of each slot, what stops
                                            and what does not, and the read back. <mutant>: one of MUTANTS made first
                                            (status 2 where its text is not there exactly once)
dp_hdr10plus.py mutants                     their names, one per line
"""
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
I915 = 'drivers/gpu/drm/i915/display/'
DP, HDMI, DDI = I915 + 'intel_dp.c', I915 + 'intel_hdmi.c', I915 + 'intel_ddi.c'
H10, REGS = I915 + 'intel_hdr10plus.h', I915 + 'intel_display_regs.h'
VIDEO, HDMIH, DRMH = 'drivers/video/hdmi.c', 'include/linux/hdmi.h', 'include/drm/drm_hdr10plus.h'
FILES = (DP, HDMI, DDI, H10, REGS, VIDEO, HDMIH, DRMH)
MADE = 'static bool intel_dp_write_hdr10plus('
# (those that scripts/unpack takes for Generic, as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')

CUT = (
    (VIDEO, ('hdmi_infoframe_checksum', 'hdmi_infoframe_set_checksum', 'hdmi_avi_infoframe_check_only',
             'hdmi_avi_infoframe_pack_only', 'hdmi_dolby_vendor_infoframe_init', 'hdmi_dolby_vendor_infoframe_check',
             'hdmi_dolby_vendor_infoframe_pack', 'hdmi_drm_infoframe_init', 'hdmi_drm_infoframe_check_only',
             'hdmi_drm_infoframe_pack_only', 'hdmi_drm_infoframe_unpack_only')),
    (HDMI, ('hsw_infoframe_enable', 'hsw_dip_data_reg', 'hsw_dip_data_size', 'hsw_write_infoframe',
            'hsw_read_infoframe', 'hsw_infoframes_enabled', 'hsw_pcon_dv_sdp_type', '?hsw_dp_hdr10plus_sent',
            'hsw_pcon_dv_infoframes_enabled', 'hsw_pcon_dv_read_infoframe', '=infoframe_type_to_idx',
            'intel_hdmi_infoframe_enable', 'intel_hdmi_infoframes_enabled')),
    (DP, ('intel_dp_hdr_metadata_infoframe_sdp_pack', 'intel_write_dp_sdp', 'intel_dp_pcon_dv_sdp',
          'intel_dp_pcon_dv_write', '?intel_dp_write_hdr10plus_sdp', '?intel_dp_write_hdr10plus',
          '?intel_dp_fastset_hdr10plus', 'intel_dp_set_infoframes', 'intel_dp_compute_hdr_metadata_infoframe_sdp',
          '?intel_dp_compute_hdr10plus', 'intel_dp_hdr_metadata_infoframe_sdp_unpack',
          'intel_read_dp_hdr_metadata_infoframe_sdp', 'intel_read_dp_vsc_sdp')),
    (DDI, ('intel_ddi_update_pipe_dp',)),
)

# (name, file, text, what it becomes)
MUTANTS = (
    ('hdr10plus-in-the-gmp-slot', DP, 'hsw_write_infoframe(encoder, crtc_state, DP_SDP_VSC, &sdp, sizeof(sdp));',
     'hsw_write_infoframe(encoder, crtc_state, HDMI_PACKET_TYPE_GAMUT_METADATA, &sdp, 32);'),
    ('hdr10plus-in-the-avi-slot', DP, 'hsw_write_infoframe(encoder, crtc_state, DP_SDP_VSC, &sdp, sizeof(sdp));',
     'hsw_write_infoframe(encoder, crtc_state, HDMI_INFOFRAME_TYPE_AVI, &sdp, 32);'),
    ('hdr10plus-in-the-vendor-slot', DP, 'hsw_write_infoframe(encoder, crtc_state, DP_SDP_VSC, &sdp, sizeof(sdp));',
     'hsw_write_infoframe(encoder, crtc_state, HDMI_INFOFRAME_TYPE_VENDOR, &sdp, 32);'),
    ('hdr-gives-way', DP, '\tintel_write_dp_sdp(encoder, crtc_state, HDMI_PACKET_TYPE_GAMUT_METADATA);\n\n\t/* Hades: the AVI',
     '\tif (!intel_hdr10plus_active(crtc_state->infoframes.hdr10plus))\n\t\tintel_write_dp_sdp(encoder, crtc_state, '
     'HDMI_PACKET_TYPE_GAMUT_METADATA);\n\n\t/* Hades: the AVI'),
    ('vsc-stays', DP, 'if (!intel_dp_write_hdr10plus(encoder, crtc_state))\n\t\tintel_write', 'intel_write'),
    ('vsc-both-written', DP, 'if (!intel_dp_write_hdr10plus(encoder, crtc_state))\n\t\tintel_write',
     'intel_dp_write_hdr10plus(encoder, crtc_state);\n\t\tintel_write'),
    ('vsc-not-kept', DP, 'hsw_write_infoframe(encoder, crtc_state, HDMI_INFOFRAME_TYPE_AVI, &sdp, VIDEO_DIP_DATA_SIZE);\n\t\tdrm_info',
     'drm_info'),
    ('vsc-in-the-vendor-slot', DP, 'HDMI_INFOFRAME_TYPE_AVI, &sdp, VIDEO_DIP_DATA_SIZE);\n\t\tdrm_info',
     'HDMI_INFOFRAME_TYPE_VENDOR, &sdp, VIDEO_DIP_DATA_SIZE);\n\t\tdrm_info'),
    ('vsc-kept-without-one', DP, 'if (crtc_state->infoframes.enable & intel_hdmi_infoframe_enable(DP_SDP_VSC)) {\n\t\tif (drm_WARN_ON',
     'if (1) {\n\t\tif (drm_WARN_ON'),
    ('vsc-data-of-the-hardware', DP, 'intel_de_read(display, reg) | VSC_DIP_SW_HEA_DATA);', 'intel_de_read(display, reg));'),
    ('vsc-data-kept', DP, 'val = (val & ~VSC_SELECT_MASK) | VSC_DIP_HW_DATA_SW_HEA;', 'val |= 0;'),
    ('vsc-not-read-from-avi', DP, 'hsw_read_infoframe(encoder, crtc_state, HDMI_INFOFRAME_TYPE_AVI, &sdp,\n\t\t\t\t   VIDEO_DIP_DATA_SIZE);\n\t}\n\n\tret = intel_dp_vsc',
     '}\n\n\tret = intel_dp_vsc'),
    ('vsc-read-without-one', DP, 'if (!(hsw_infoframes_enabled(encoder, crtc_state) & VIDEO_DIP_ENABLE_AVI_HSW)) {', 'if (0) {'),
    ('vsc-bit-read-without-one', DP, 'crtc_state->infoframes.enable &= ~intel_hdmi_infoframe_enable(type);\n', '\n'),
    ('refused-without-the-vsc-one', DP, '\tif (crtc_state->has_psr) {\n\t\tdrm_info_once',
     '\tif (crtc_state->has_psr || !(crtc_state->infoframes.enable & intel_hdmi_infoframe_enable(DP_SDP_VSC))) {\n\t\tdrm_info_once'),
    ('with-psr', DP, '\tif (crtc_state->has_psr) {\n\t\tdrm_info_once', '\tif (0) {\n\t\tdrm_info_once'),
    ('payload-one-byte-off', DP, 'drm_hdr10plus_dp_sdp_pack(&crtc_state->infoframes.hdr10plus[4],',
     'drm_hdr10plus_dp_sdp_pack(&crtc_state->infoframes.hdr10plus[3],'),
    ('header-not-sent', DP, 'memcpy(&sdp.sdp_header, hb, sizeof(hb));', '(void)hb;'),
    ('written-without-it', DP, '\tif (!intel_hdr10plus_active(crtc_state->infoframes.hdr10plus))\n\t\treturn false;\n', ''),
    ('any-fastset-alone', H10, 'return same_rest && intel_hdr10plus_active(old_frame)', 'return intel_hdr10plus_active(old_frame)'),
    ('the-first-one-alone', H10, 'same_rest && intel_hdr10plus_active(old_frame) &&', 'same_rest &&'),
    ('the-last-one-alone', H10, '&& intel_hdr10plus_active(new_frame) &&\n\t       memcmp', '&&\n\t       memcmp'),
    ('no-change-alone', H10, ' &&\n\t       memcmp(old_frame, new_frame, DRM_HDR10PLUS_INFOFRAME_SIZE) != 0;', ';'),
    ('fastset-forgets-vsc', DP, '!memcmp(&old->infoframes.vsc, &crtc_state->infoframes.vsc,\n\t\t\t\t\t       sizeof(old->infoframes.vsc)) &&', ''),
    ('fastset-forgets-hdr', DP, '!memcmp(&old->infoframes.drm, &crtc_state->infoframes.drm,\n\t\t\t\t\t       sizeof(old->infoframes.drm)) &&', ''),
    ('fastset-forgets-enable', DP, 'old->infoframes.enable == crtc_state->infoframes.enable &&\n', '\n'),
    ('fastset-writes-all', DDI, 'if (!intel_dp_fastset_hdr10plus(state, encoder, crtc_state))\n', 'intel_dp_fastset_hdr10plus(state, encoder, crtc_state);\n'),
    ('avi-bit-read-back', HDMI, 'return val & ~VIDEO_DIP_ENABLE_AVI_HSW;', 'return val;'),
    ('dolby-read-as-hdr10plus', H10, 'sdp[5] == DRM_HDR10PLUS_VSIF_SIZE &&\n\t       sdp[6] == 0x8b && sdp[7] == 0x84 && sdp[8] == 0x90;',
     'sdp[5] == DRM_HDR10PLUS_VSIF_SIZE;'),
    ('vsc-read-as-hdr10plus', H10, 'return sdp[0] == 0x00 && sdp[1] == 0x81 && sdp[4] == 0x01 &&', 'return 1 || sdp[0] == 0x00 && sdp[1] == 0x81 && sdp[4] == 0x01 &&'),
    ('with-the-tunnel', DP, 'if (to_intel_digital_connector_state(conn_state)->dv_lab_standard) {\n\t\tdrm_info_once', 'if (0) {\n\t\tdrm_info_once'),
    ('any-version', DP, 'if (!intel_hdr10plus_version_fits(version, receiver)) {', 'if (0) {'),
    ('no-display-asked', DP, 'connector->hdr10plus_sink ? connector->hdr10plus_sink_version : -1;', '1;'),
    ('without-hdr', DP, 'if (!(crtc_state->infoframes.enable &\n\t      intel_hdmi_infoframe_enable(HDMI_PACKET_TYPE_GAMUT_METADATA)))\n\t\treturn 0;\n\tif (crtc',
     'if (crtc'),
)


def patch(src, names=FILES, made=MADE, what='send HDR10+ over DisplayPort'):
    tree = os.environ['RG_TREE']
    before = os.path.join(src, 'before')
    for f in names:
        if os.path.exists(os.path.join(src, f)):
            os.makedirs(os.path.dirname(os.path.join(before, f)), exist_ok=True)
            shutil.copyfile(os.path.join(src, f), os.path.join(before, f))
    wanted, files, parts, left = set(names), 0, 0, []
    every = (made,) if isinstance(made, str) else made      # (one patch for each: the last ones build on the first)
    for d in DIRS:
        for p in sorted(glob.glob(os.path.join(tree, d, '*.patch'))):
            text = open(p, 'rb').read().decode('utf-8', 'surrogateescape')
            # (one part for each file, from its "---" and "+++" lines, as dp_hdr_src.py)
            found = [re.split(r'(?m)^diff --git ', x, maxsplit=1)[0]
                     for x in re.split(r'(?m)^(?=--- [^\n]*\n\+\+\+ )', text)[1:]
                     if re.match(r'--- [^\n]*\n\+\+\+ (\S+)', x).group(1).split('/', 1)[-1] in wanted]
            files += bool(found)
            makes = any('\n+' + m in x for x in found for m in every)
            if makes:
                left.append(os.path.basename(p))
            for x in found:
                for where in (src,) if makes else (src, before):
                    r = subprocess.run(['patch', '-d', where, '-p1', '-F0', '-s', '--no-backup-if-mismatch'],
                                       input=x.encode('utf-8', 'surrogateescape'), stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT)
                    if r.returncode != 0:
                        sys.exit('PATCH FAILED %s, %s: %s' % (os.path.basename(p), x.split('\n', 2)[1],
                                                              r.stdout.decode(errors='replace')[:300]))
                parts += 1
    if len(left) != len(every):
        sys.exit('PATCH FAILED: %d patches %s: %s' % (len(left), what, left))
    print('patches: %d change the %d files, %d parts applied with -F0; before: without %s'
          % (files, len(names), parts, ', '.join(left)))


def func(src, name):
    """The text of a function (or, with =, of a table) of a source"""
    if name.startswith('='):
        m = re.findall(r'^static const \w+ %s\[\] = \{.*?^\};\n' % re.escape(name[1:]), src, re.M | re.S)
        if len(m) != 1:
            sys.exit('table %s: %d found' % (name[1:], len(m)))
        return m[0]
    m = re.findall(r'^((?:[A-Za-z_][^;(){}\n]*[\s*])%s\([^;{}]*\)\n\{\n.*?^\}\n)' % re.escape(name), src, re.M | re.S)
    if len(m) != 1:
        sys.exit('function %s: %d definitions found' % (name, len(m)))
    return m[0]


def cut(texts, optional):
    """The functions, each declared before all of them; those with ? only where the tree has them (optional)"""
    declared, defined = [], []
    for f, names in CUT:
        for name in names:
            if name.startswith('?'):
                name = name[1:]
                if optional and not re.search(r'\b%s\(' % name, texts[f]):
                    continue
            body = func(texts[f], name)
            if '{\n' in body and not name.startswith('='):
                declared.append(body.split('\n{\n', 1)[0] + ';')
            defined.append(body)
    named = re.findall(r'^#define HDMI_DOLBY_[^\n]*', texts[VIDEO], re.M)
    return '\n'.join(named + declared) + '\n\n' + '\n'.join(defined)


def registers(text):
    """The slots and the bits of the DIPs: every #define of them, with its continuation lines"""
    found = re.findall(r'^#define\s+_?\w*(?:DIP_|VSC_SELECT_)\w+(?:[^\n\\]|\\\n)*', text, re.M)
    if len(found) < 60:
        sys.exit('only %d registers found' % len(found))
    return '\n'.join(found) + '\n'


def build(src, texts, d, new):
    os.makedirs(os.path.join(d, 'linux'), exist_ok=True)
    os.makedirs(os.path.join(d, 'drm'), exist_ok=True)
    put = {'cut.inc': cut(texts, not new), 'regs.inc': registers(texts[REGS]), 'linux/hdmi.h': texts[HDMIH],
           'drm/drm_hdr10plus.h': texts[DRMH], 'intel_hdr10plus.h': texts[H10],
           'linux/types.h': '', 'linux/device.h': '', 'linux/errno.h': '#include <asm/errno.h>\n',
           'linux/string.h': '#include <string.h>\n'}
    for name, text in put.items():
        with open(os.path.join(d, name), 'w', encoding='utf-8', errors='surrogateescape') as f:
            f.write(text)
    r = subprocess.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-DWITH_DP=%d' % new, '-I', d, '-o', os.path.join(d, 't'),
                        os.path.join(HERE, 'dp_hdr10plus_test.c')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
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
            build(src, t, d, int(name == 'new'))
            r = subprocess.run([os.path.join(d, 't')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            out = r.stdout.decode(errors='replace')
            trace[name] = [x for x in out.split('\n') if x.startswith('= ')]
            rest = [x for x in out.split('\n') if x and not x.startswith('= ')]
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
            print('FAILED without HDR10+ the registers are not those of before: %d and %d lines, first at %d: %s'
                  % (len(trace['before']), len(trace['new']), i, (trace['before'][i:i + 1], trace['new'][i:i + 1])))
        else:
            print('without HDR10+: the same %d reads and writes of registers as before' % len(trace['before']))
        print('dp hdr10plus: %d checks, %d failed' % (checks, failed))
        sys.exit(1 if failed else 0)


if __name__ != '__main__':
    pass  # (dv_unread.py takes patch() and func())
elif len(sys.argv) >= 3 and sys.argv[1] == 'patch':
    patch(sys.argv[2])
elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
    check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
    print('\n'.join(m[0] for m in MUTANTS))
else:
    sys.exit(__doc__)
