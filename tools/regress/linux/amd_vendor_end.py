#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The end of Dolby Vision and of 3D said to the display on amdgpu (linux-9844-x); see run-linux.sh, stage vendorend.

amd_vendor_end.py patch <source>             what the patches of the recipe in $RG_TREE change in the files below, in the
                                             order of scripts/unpack, with -F0
amd_vendor_end.py check <source> [<mutant>]  amd_vendor_end_test.c with the code of the driver cut out of them, then the
                                             RULES on the sources. <mutant>: one of MUTANTS made first (status 2 where its
                                             text is not there exactly once)
amd_vendor_end.py mutants                    their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dp_hdr10plus as recipe  # noqa: E402

D = 'drivers/gpu/drm/amd/display/'
CONNECTOR, FREESYNC, DM = (D + 'amdgpu_dm/' + x for x in ('amdgpu_dm_connector.c', 'amdgpu_dm_freesync.c', 'amdgpu_dm.c'))
PACKET = D + 'modules/info_packet/info_packet.c'
VIDEO, HDMIH = 'drivers/video/hdmi.c', 'include/linux/hdmi.h'
BRIDGE, LL, PCON = ('include/drm/drm_dvbridge%s.h' % x for x in ('', '_ll', '_pcon'))
FILES = (CONNECTOR, FREESYNC, DM, PACKET, VIDEO, HDMIH, BRIDGE, LL, PCON)
MADE = 'static void amdgpu_dm_say_signal_ended('

FUNCTIONS = (
    (PCON, ('drm_dvbridge_pcon_sdp',)),
    (BRIDGE, ('drm_dvbridge_hdmi14b_vic', 'drm_dvbridge_tunnel_vsif', 'drm_dvbridge_tunnel_hdmi14b_vsif')),
    (LL, ('drm_dvbridge_ll_vsif',)),
    (PACKET, ('mod_build_hf_vsif_infopacket',)),
    (CONNECTOR, ('amdgpu_dm_dvbridge_infopacket', 'amdgpu_dm_dvbridge_sdp', 'amdgpu_dm_dolby_vsif',
                 'amdgpu_dm_dvbridge_stream_dolby', 'amdgpu_dm_dvbridge_stream_active', 'amdgpu_dm_stereo_vsif', 'amdgpu_dm_hdmi_video_format',
                 'amdgpu_dm_signal_ended', 'amdgpu_dm_stereo_vsif_present', 'amdgpu_dm_say_signal_ended',
                 'amdgpu_dm_vendor_slot_is_hades', 'amdgpu_dm_vendor_slot_next', 'amdgpu_dm_signal_ended_name',
                 'amdgpu_dm_stereo_vsif_changed', 'amdgpu_dm_stereo_vsif_name')),
)
PACKERS = ('hdmi_infoframe_checksum', 'hdmi_infoframe_set_checksum', 'hdmi_vendor_infoframe_init',
           'hdmi_vendor_infoframe_length', 'hdmi_vendor_infoframe_check_only', 'hdmi_vendor_infoframe_check',
           'hdmi_vendor_infoframe_pack_only', 'hdmi_vendor_infoframe_pack', 'hdmi_dolby_vendor_infoframe_init',
           'hdmi_dolby_vendor_infoframe_check', 'hdmi_dolby_vendor_infoframe_pack', 'hdmi_dolby_hdmi14b_infoframe_init',
           'hdmi_dolby_hdmi14b_infoframe_check', 'hdmi_dolby_hdmi14b_infoframe_pack')
# (its file, the function it is in, its first and its last line)
PIECES = {
    'create.inc': (CONNECTOR, 'create_stream_for_sink',
                   '\tif (stream->signal == SIGNAL_TYPE_HDMI_TYPE_A ||\n\t    stream->signal == SIGNAL_TYPE_HDMI_FRL) {\n\t\tmod_build',
                   '\n\t}\n'),
    'fill.inc': (CONNECTOR, 'amdgpu_dm_dvbridge_fill_stream', '\tif (!hdr10t) {\n\t\tif (hdmi14b) {', '\n\t}\n\n'),
    'flip.inc': (FREESYNC, 'amdgpu_dm_update_freesync_state_on_stream',
                 '\tif ((new_stream->signal == SIGNAL_TYPE_HDMI_TYPE_A ||\n\t     new_stream->signal == SIGNAL_TYPE_HDMI_FRL) &&\n'
                 '\t    !amdgpu_dm_vendor_slot_is_hades', '\n\t}\n'),
}

SAY = '\tif (!old_stream || stream->vsp_infopacket.valid)\n\t\treturn;\n'
MUTANTS = (
    ('silence', CONNECTOR, SAY, '\treturn;\n'),
    ('silence-after-dolby', CONNECTOR, SAY + '\tif (amdgpu_dm_dolby_vsif(old_stream, true) || amdgpu_dm_dolby_vsif(old_stream, false)) {\n',
     SAY + '\tif (amdgpu_dm_dolby_vsif(old_stream, true) || amdgpu_dm_dolby_vsif(old_stream, false)) {\n\t\treturn;\n'),
    ('one-stream', CONNECTOR, 'amdgpu_dm_dolby_vsif(old_stream, true) || amdgpu_dm_dolby_vsif(old_stream, false)',
     'amdgpu_dm_dolby_vsif(old_stream, true)'),
    ('one-stream-3d', CONNECTOR, 'AMDGPU_DM_HDMI_VIDEO_FORMAT_3D ||\n\t    amdgpu_dm_signal_ended(old_stream))',
     'AMDGPU_DM_HDMI_VIDEO_FORMAT_3D)'),
    ('hdmi14b', CONNECTOR, '\tif (amdgpu_dm_dvbridge_stream_dolby(old_stream) || /* its HDMI 1.4b form */\n\t    ', '\tif ('),
    ('another-display', CONNECTOR, '\t\tif (stream->sink != old_stream->sink)\n\t\t\treturn;\n', ''),
    ('over-the-hdmi-vic', CONNECTOR, '\tif (!old_stream || stream->vsp_infopacket.valid)\n', '\tif (!old_stream)\n'),
    ('the-end-is-the-tunnel', CONNECTOR, '\t       !!(stream->vsp_infopacket.sb[4] & 0x02) == signal;', '\t       signal;'),
    ('signal-stays', CONNECTOR, '\t\thdmi_dolby_vendor_infoframe_init(&dv);\n\t\tif (',
     '\t\thdmi_dolby_vendor_infoframe_init(&dv);\n\t\tdv.signal = true;\n\t\tif ('),
    ('a-flip-ends-it', FREESYNC, '\t\tamdgpu_dm_vendor_slot_next(new_stream, &vsp_infopacket);\n', ''),
    ('never-allm', CONNECTOR, '\tif (!next->valid && amdgpu_dm_signal_ended(stream))\n', '\tif (amdgpu_dm_signal_ended(stream))\n'),
    ('no-room-for-3d', CONNECTOR, '\treturn amdgpu_dm_dvbridge_stream_active(stream) ||\n\t       amdgpu_dm_hdmi_video_format(stream) == '
     'AMDGPU_DM_HDMI_VIDEO_FORMAT_3D;', '\treturn amdgpu_dm_dvbridge_stream_active(stream);'),
    ('hdr-over-the-tunnel-silent', CONNECTOR, '\t\tif (!amdgpu_dm_dolby_vsif(stream, false))\n\t\t\tmemset(', '\t\tmemset('),
    ('not-sent-on-the-same-timing', CONNECTOR, 'AMDGPU_DM_HDMI_VIDEO_FORMAT_3D ||\n\t       amdgpu_dm_signal_ended(stream);',
     'AMDGPU_DM_HDMI_VIDEO_FORMAT_3D;'),
    ('the-log-of-3d-as-dolby', CONNECTOR, 'return amdgpu_dm_dvbridge_stream_dolby(old_stream) ? "Dolby Vision" : "3D";',
     'return "Dolby Vision";'),
    ('the-log-is-silent', DM, '\t\t\tif (ended)\n\t\t\t\tdrm_info(', '\t\t\tif (0)\n\t\t\t\tdrm_info('),
)


def flat(text):
    return re.sub(r'\s+', ' ', re.sub(r'/\*.*?\*/', ' ', text, flags=re.S))


def rules(t):
    """(what is asked of the driver, whether it does it)"""
    dm = flat(t[DM])
    i = dm.find('if (amdgpu_dm_stereo_vsif_changed(dm_old_crtc_state->stream, acrtc_state->stream)) {')
    block = dm[i:i + 900] if i >= 0 else ''
    return [
        ('the packet goes with the update on a timing that DC keeps, and the log says the end',
         'bundle->stream_update.vsp_infopacket = &acrtc_state->stream->vsp_infopacket;' in block and
         'amdgpu_dm_signal_ended_name(dm_old_crtc_state->stream, acrtc_state->stream)' in block and
         'if (ended) drm_info(dev, "[CRTC:%d:%s] the display is told that %s ended\\n"' in block),
        ('and with the tunnel that comes or goes', 'if (amdgpu_dm_dvbridge_toggled(state, pcrtc)) { '
         'bundle->stream_update.avi_infopacket = &acrtc_state->stream->avi_infopacket; '
         'bundle->stream_update.vsp_infopacket = &acrtc_state->stream->vsp_infopacket;' in dm),
    ]


def piece(t, name):
    f, function, first, last = PIECES[name]
    body = recipe.func(t[f], function)
    if body.count(first) != 1:
        sys.exit('%s: its first lines are there %d times' % (name, body.count(first)))
    i = body.index(first)
    return body[i:body.index(last, i) + len(last)]


def run(t, tmp):
    """(checks, failed) of the test on these sources; not built: one that failed"""
    def put(name, text):
        with open(os.path.join(tmp, name), 'w', encoding='utf-8', errors='surrogateescape') as h:
            h.write(text)
    put('hdmi.h', re.sub(r'(?m)^#include <linux/[a-z]+\.h>$', '', t[HDMIH]))
    formats = '\n'.join(re.findall(r'(?m)^#define (?:HDMI_DOLBY_|HDMI_DOLBY).*(?:\\\n.*)*$', t[VIDEO]))
    put('video.inc', formats + '\n' + '\n'.join(recipe.func(t[VIDEO], x) for x in PACKERS))
    defines = '\n'.join(re.findall(r'(?m)^#define AMDGPU_DM_HDMI_VIDEO_FORMAT_.*$', t[CONNECTOR]))
    put('amd.inc', defines + '\n' + '\n'.join(recipe.func(t[f], x) for f, names in FUNCTIONS for x in names))
    for name in PIECES:
        put(name, piece(t, name))
    r = subprocess.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-I', tmp, '-o', os.path.join(tmp, 't'),
                        os.path.join(HERE, 'amd_vendor_end_test.c')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print('FAILED not built: ' + r.stdout.decode(errors='replace')[:3000])
        return 1, 1
    r = subprocess.run([os.path.join(tmp, 't')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    out = r.stdout.decode(errors='replace').strip()
    print(out)
    last = re.search(r'^checks (\d+) failed (\d+)$', out, re.M)
    if not last or (r.returncode != 0) != (last.group(2) != '0'):
        print('FAILED no verdict, exit %d' % r.returncode)
        return 1, 1
    return int(last.group(1)), int(last.group(2))


def check(src, mutant):
    t = {f: open(os.path.join(src, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
    if mutant:
        m = [x for x in MUTANTS if x[0] == mutant]
        if len(m) != 1 or t[m[0][1]].count(m[0][2]) != 1:
            print('MUTANT %s cannot be made' % mutant)
            sys.exit(2)
        t[m[0][1]] = t[m[0][1]].replace(m[0][2], m[0][3])
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        checks, failed = run(t, tmp)
    for what, good in rules(t):
        checks += 1
        if not good:
            failed += 1
            print('FAILED ' + what)
    print('vendor end: %d checks, %d failed' % (checks, failed))
    sys.exit(1 if failed else 0)


if len(sys.argv) == 3 and sys.argv[1] == 'patch':
    recipe.patch(sys.argv[2], FILES, MADE, 'say the end of Dolby Vision and of 3D')
elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
    check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
    print('\n'.join(m[0] for m in MUTANTS))
else:
    sys.exit(__doc__)
