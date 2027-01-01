#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Dolby Vision through the level-shifter mode of the LSPCON of the board, a MegaChips MCDP2800, on i915 (linux-9834,
9835): where the driver switches the chip and reads it back, and what keeps away from it while it is in that mode;
see run-linux.sh. intel_dv_pcon_policy.h, the rules themselves, is pconpolicy's; this is where the driver calls them.

lspcon_ls_src.py patch <source>              what the patches of the recipe in $RG_TREE change in the files below, in
                                             the order of scripts/unpack, with -F0
lspcon_ls_src.py check <source> [<mutant>]   the rules below on the patched files (with <mutant>, one of MUTANTS made
                                             in them first): one line per rule; status 1 if one fails, 2 if the mutant
                                             cannot be made (its text is not there exactly once)
lspcon_ls_src.py mutants                     the names of the mutants, one per line
"""
import glob
import os
import re
import subprocess
import sys

D = 'drivers/gpu/drm/i915/display/'
FILES = ('intel_audio.c', 'intel_ddi.c', 'intel_dp.c', 'intel_hdmi.c', 'intel_lspcon.c')
# (those that scripts/unpack takes for Generic, as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')

# (rule, file, function, patterns that must be found in its code, comments left out, each after the one before)
RULES = (
    # the switch to the level-shifter mode, before the port sends anything
    ('enter-before-the-port', 'intel_ddi.c', 'intel_ddi_pre_enable_hdmi',
     (r'if \(intel_bios_encoder_is_lspcon\(encoder->devdata\)\)\s*intel_lspcon_ls_enter\(encoder, crtc_state\);',
      r'intel_ddi_enable_clock\(encoder, crtc_state\);')),
    # ... and back to the PCON mode once the port is off
    ('leave-after-the-port', 'intel_ddi.c', 'intel_ddi_post_disable_hdmi',
     (r'intel_ddi_buf_disable\(', r'intel_ddi_disable_clock\(',
      r'if \(intel_bios_encoder_is_lspcon\(encoder->devdata\)\)\s*'
      r'intel_lspcon_ls_leave\(state, encoder, old_crtc_state, old_conn_state\);')),
    # the tunnel through the level-shifter mode is an HDMI output; every other output of the port a DisplayPort one
    ('hdmi-output-for-the-tunnel', 'intel_ddi.c', 'intel_ddi_compute_output_type',
     (r'case DRM_MODE_CONNECTOR_DisplayPort:\s*if \(intel_dp_pcon_dv_ls\(enc_to_intel_dp\(encoder\), conn_state\)\)\s*'
      r'return INTEL_OUTPUT_HDMI;\s*return INTEL_OUTPUT_DP;',)),
    # the EDID the request was checked against, kept in the state for the read back
    ('edid-in-the-state', 'intel_ddi.c', 'intel_ddi_compute_config',
     (r'intel_hdmi_compute_config\(encoder, pipe_config, conn_state\);',
      r'if \(intel_bios_encoder_is_lspcon\(encoder->devdata\)\)\s*pipe_config->dv_ls_edid_crc = intel_lspcon_edid_crc\(',
      r'intel_dp_compute_config\(')),
    # the readout takes an HDMI transcoder on the DisplayPort connector of an LSPCON port
    ('readout', 'intel_ddi.c', 'intel_ddi_connector_get_hw_state',
     (r'ddi_mode == TRANS_DDI_MODE_SELECT_DVI\) \{\s*ret = type == DRM_MODE_CONNECTOR_HDMIA \|\|\s*'
      r'\(type == DRM_MODE_CONNECTOR_DisplayPort &&\s*intel_bios_encoder_is_lspcon\(encoder->devdata\)\);',)),
    # the HDMI code of the port takes its DisplayPort connector
    ('hdmi-connector', 'intel_ddi.c', 'intel_ddi_init',
     (r'if \(intel_bios_encoder_is_lspcon\(devdata\)\)\s*'
      r'dig_port->hdmi\.attached_connector = dig_port->dp\.attached_connector;',)),
    # the switch read back: the mode register, HPD, the EDID through the chip, the same EDID; else back and refused
    ('enter-read-back', 'intel_lspcon.c', 'intel_lspcon_ls_enter',
     (r'ret = lspcon_change_mode\(lspcon, DRM_LSPCON_MODE_LS\);', r'mode = lspcon_get_current_mode\(lspcon\);',
      r'hpd = lspcon_ls_hpd\(dig_port\);', r'read = lspcon_ls_edid_crc\(intel_dp, &crc\);',
      r'fail = intel_dv_lspcon_ls_entered\(!ret && mode == DRM_LSPCON_MODE_LS, hpd, read,\s*'
      r'crc == crtc_state->dv_ls_edid_crc\);',
      r'if \(fail == INTEL_DV_LSPCON_LS_OK\) \{', r'WRITE_ONCE\(lspcon->ls_dv, true\);', r'return;\s*\}',
      r'back = lspcon_ls_back_to_pcon\(lspcon\);', r'lspcon_ls_refuse\(dig_port, fail, crtc_state->dv_ls_edid_crc\);',
      r'intel_connector_queue_modeset_retry_work\(connector\);')),
    # back to the PCON mode, read back: the mode register and the native AUX
    ('pcon-read-back', 'intel_lspcon.c', 'lspcon_ls_back_to_pcon',
     (r'ret = lspcon_change_mode\(lspcon, DRM_LSPCON_MODE_PCON\);', r'mode = lspcon_get_current_mode\(lspcon\);',
      r'WRITE_ONCE\(lspcon->ls_dv, false\);',
      r'return intel_dv_lspcon_pcon_back\(!ret && mode == DRM_LSPCON_MODE_PCON,\s*'
      r'mode == DRM_LSPCON_MODE_PCON &&\s*lspcon_ls_native_aux\(lspcon\)\);')),
    ('leave-read-back', 'intel_lspcon.c', 'intel_lspcon_ls_leave',
     (r'if \(!intel_dv_lspcon_back_to_pcon\(lspcon_ls_next\(state, encoder,\s*old_conn_state->connector\)\)\)',
      r'back = lspcon_ls_back_to_pcon\(lspcon\);', r'if \(back != INTEL_DV_LSPCON_LS_OK\)\s*lspcon_ls_refuse\(')),
    # detection in the level-shifter mode: HPD held through a drop, the EDID through the chip; else back and refused
    ('detect-in-ls', 'intel_lspcon.c', 'intel_lspcon_ls_detect',
     (r'if \(!READ_ONCE\(lspcon->ls_dv\)\)\s*return false;', r'held = intel_hdmi_hpd_hold\(connector\);',
      r'read = lspcon_ls_edid_crc\(&dig_port->dp, &crc\);',
      r'fail = intel_dv_lspcon_ls_detect\(hpd, held, read, crc == known\);',
      r'back = lspcon_ls_back_to_pcon\(lspcon\);', r'lspcon_ls_refuse\(dig_port, fail, known\);',
      r'intel_connector_queue_modeset_retry_work\(connector\);\s*return false;')),
    # no native AUX in the level-shifter mode: resume keeps away
    ('resume-keeps-away', 'intel_lspcon.c', 'intel_lspcon_resume',
     (r'if \(!intel_dv_lspcon_native_aux_ok\(READ_ONCE\(lspcon->ls_dv\)\)\)\s*return;',
      r'lspcon_wake_native_aux_ch\(lspcon\)')),
    ('tmds-of-ls', 'intel_lspcon.c', 'intel_lspcon_init',
     (r'if \(intel_lspcon_ls_capable\(dig_port\)\) \{',
      r'dig_port->hdmi\.dp_dual_mode\.max_tmds_clock = intel_dv_lspcon_ls_max_tmds\(declared\);')),
    # the InfoFrames of the HDMI output: the port's DIPs, not the chip's DPCD
    ('infoframes-write', 'intel_lspcon.c', 'lspcon_write_infoframe',
     (r'if \(intel_crtc_has_type\(crtc_state, INTEL_OUTPUT_HDMI\)\) \{\s*'
      r'hsw_write_infoframe\(encoder, crtc_state, type, frame, len\);\s*return;\s*\}', r'switch \(type\)')),
    ('infoframes-set', 'intel_lspcon.c', 'lspcon_set_infoframes',
     (r'if \(intel_crtc_has_type\(crtc_state, INTEL_OUTPUT_HDMI\)\) \{\s*'
      r'hsw_set_infoframes\(encoder, enable, crtc_state, conn_state\);\s*return;\s*\}',
      r'drm_hdmi_avi_infoframe_from_display_mode\(')),
    ('infoframes-readout', 'intel_lspcon.c', 'lspcon_infoframes_enabled',
     (r'if \(tmp == TRANS_DDI_MODE_SELECT_HDMI \|\| tmp == TRANS_DDI_MODE_SELECT_DVI\)\s*'
      r'return hsw_infoframes_enabled\(encoder, pipe_config\);', r'_lspcon_read_avi_infoframe_enabled_mca\(')),
    # detection, pulses and forced detection: no DPCD while the chip is in the level-shifter mode
    ('detect-before-the-dpcd', 'intel_dp.c', 'intel_dp_detect',
     (r'if \(intel_lspcon_ls_detect\(dig_port, connector, &status\)\)\s*goto out_vdd_off;',
      r'status = intel_dp_detect_dpcd\(intel_dp\);')),
    ('pulse-keeps-away', 'intel_dp.c', 'intel_dp_hpd_pulse',
     (r'if \(!intel_dv_lspcon_native_aux_ok\(intel_lspcon_ls_dv\(dig_port\)\)\) \{',
      r'return long_hpd \? IRQ_NONE : IRQ_HANDLED;\s*\}', r'intel_dp_read_dprx_caps\(', r'intel_dp_short_pulse\(')),
    ('force-keeps-away', 'intel_dp.c', 'intel_dp_force',
     (r'if \(intel_lspcon_ls_dv\(dp_to_dig_port\(intel_dp\)\)\)\s*return;', r'intel_dp_unset_edid\(intel_dp\);')),
    ('unblock-on-detect', 'intel_dp.c', 'intel_dp_set_edid',
     (r'connector->detect_edid = drm_edid;',
      r'intel_lspcon_ls_unblock\(dp_to_dig_port\(intel_dp\), drm_edid\);')),
    # the PCON route of an MCDP2800 refused, before anything of the tunnel is set up
    ('no-pcon-route', 'intel_dp.c', 'intel_dp_pcon_dv_compute_config',
     (r'route = intel_dp_pcon_dv_route\(intel_dp\);', r'if \(route == INTEL_DV_PCON_ROUTE_LSPCON_LS\) \{',
      r'intel_dp_pcon_dv_refused\(connector, BIT_ULL\(DRM_DVBRIDGE_REFUSED_CONVERTER\), detail\);\s*return -EINVAL;\s*\}',
      r'ret = intel_dv_lab_validate\(&link\);')),
    ('ls-takes', 'intel_dp.c', 'intel_dp_pcon_dv_ls',
     (r'route = intel_dp_pcon_dv_route\(intel_dp\);\s*return intel_dv_lspcon_ls_takes\(route, '
      r'intel_dp_pcon_dv_verdict\(intel_dp\),\s*intel_lspcon_ls_fail\(dig_port\),\s*'
      r'intel_dv_pcon_signalling_ok\(route, dcs->dv_lab_low_latency,\s*dcs->dv_lab_hdmi14b\)\);',)),
    ('route-asks-the-chip', 'intel_dp.c', 'intel_dp_pcon_dv_route',
     (r'intel_lspcon_ls_capable\(dig_port\),\s*drm_dp_is_branch\(intel_dp->dpcd\),',)),
    # native HDMI's checks at the limits of the mode: the converter allowed only through it, never scrambled
    ('hdmi-checks', 'intel_hdmi.c', 'intel_hdmi_compute_config',
     (r'\.converter = intel_bios_encoder_is_lspcon\(encoder->devdata\) &&\s*intel_dp_pcon_dv_ls\(',
      r'if \(intel_bios_encoder_is_lspcon\(encoder->devdata\)\) \{\s*pipe_config->hdmi_scrambling = false;\s*'
      r'pipe_config->hdmi_high_tmds_clock_ratio = false;\s*\}')),
    # the audio of the HDMI output is HDMI audio
    ('eld-hdmi', 'intel_audio.c', 'intel_audio_compute_config',
     (r'intel_audio_hdmi_eld_compute_config\(crtc_state\);',
      r'\(crtc_state->eld\[DRM_ELD_SAD_COUNT_CONN_TYPE\] & ~DRM_ELD_CONN_TYPE_MASK\) \|\s*DRM_ELD_CONN_TYPE_HDMI;')),
)

# Each one the driver as it must not be (one regular expression that must match exactly once in its file, and what
# takes its place); the check must fail on every one.
MUTANTS = (
    ('noswitchback', 'intel_ddi.c', r'intel_lspcon_ls_leave\(state, encoder, old_crtc_state, old_conn_state\);', ';'),
    ('noswitch', 'intel_ddi.c', r'intel_lspcon_ls_enter\(encoder, crtc_state\);', ';'),
    ('lateswitch', 'intel_ddi.c',
     r'(\t\tintel_lspcon_ls_enter\(encoder, crtc_state\);\n)([\s\S]*?intel_ddi_enable_clock\(encoder, crtc_state\);\n)',
     r'\2\1'),
    ('noreadback', 'intel_lspcon.c', r'mode = lspcon_get_current_mode\(lspcon\);\n\tif \(!ret && mode == DRM_LSPCON_MODE_LS\)',
     'mode = DRM_LSPCON_MODE_LS;\n\tif (!ret && mode == DRM_LSPCON_MODE_LS)'),
    ('nohpd', 'intel_lspcon.c', r'hpd = lspcon_ls_hpd\(dig_port\);', 'hpd = true;'),
    ('noedid', 'intel_lspcon.c', r'crc == crtc_state->dv_ls_edid_crc\);', 'true);'),
    ('noretry', 'intel_lspcon.c',
     r'(lspcon_ls_refuse\(dig_port, back, crtc_state->dv_ls_edid_crc\);\n)\tintel_connector_queue_modeset_retry_work\(connector\);\n',
     r'\1'),
    ('pconnoaux', 'intel_lspcon.c', r'mode == DRM_LSPCON_MODE_PCON &&\s*lspcon_ls_native_aux\(lspcon\)\);',
     'mode == DRM_LSPCON_MODE_PCON);'),
    ('pconnoread', 'intel_lspcon.c',
     r'(ret = lspcon_change_mode\(lspcon, DRM_LSPCON_MODE_PCON\);\n)\tmode = lspcon_get_current_mode\(lspcon\);',
     r'\1\tmode = DRM_LSPCON_MODE_PCON;'),
    ('stayls', 'intel_lspcon.c', r'WRITE_ONCE\(lspcon->ls_dv, false\);\n\tintel_dp->reset_link_params = true;',
     'intel_dp->reset_link_params = true;'),
    ('resumels', 'intel_lspcon.c', r'if \(!intel_dv_lspcon_native_aux_ok\(READ_ONCE\(lspcon->ls_dv\)\)\)\n\t\treturn;\n', ''),
    ('nohold', 'intel_lspcon.c', r'held = intel_hdmi_hpd_hold\(connector\);', 'held = false;'),
    ('detectedid', 'intel_lspcon.c', r'read, crc == known\);', 'read, true);'),
    ('abovelimit', 'intel_lspcon.c',
     r'max_tmds_clock = intel_dv_lspcon_ls_max_tmds\(declared\);', 'max_tmds_clock = 0;'),
    ('infoframesdpcd', 'intel_lspcon.c',
     r'\tif \(intel_crtc_has_type\(crtc_state, INTEL_OUTPUT_HDMI\)\) \{\n\t\thsw_set_infoframes\(encoder, enable, crtc_state, conn_state\);\n\t\treturn;\n\t\}\n',
     ''),
    ('detectdpcd', 'intel_dp.c', r'if \(intel_lspcon_ls_detect\(dig_port, connector, &status\)\)\n\t\tgoto out_vdd_off;\n', ''),
    ('pulsels', 'intel_dp.c', r'if \(!intel_dv_lspcon_native_aux_ok\(intel_lspcon_ls_dv\(dig_port\)\)\) \{', 'if (0) {'),
    ('forcels', 'intel_dp.c', r'if \(intel_lspcon_ls_dv\(dp_to_dig_port\(intel_dp\)\)\)\n\t\treturn;\n', ''),
    ('pconmc2800', 'intel_dp.c', r'if \(route == INTEL_DV_PCON_ROUTE_LSPCON_LS\) \{',
     'if (0) {'),
    ('neverunblock', 'intel_dp.c', r'intel_lspcon_ls_unblock\(dp_to_dig_port\(intel_dp\), drm_edid\);', ';'),
    ('outputdp', 'intel_ddi.c',
     r'if \(intel_dp_pcon_dv_ls\(enc_to_intel_dp\(encoder\), conn_state\)\)\n\t\t\treturn INTEL_OUTPUT_HDMI;\n', ''),
    ('nostateedid', 'intel_ddi.c', r'pipe_config->dv_ls_edid_crc = intel_lspcon_edid_crc\(', 'intel_lspcon_edid_crc('),
    ('hwstate', 'intel_ddi.c', r'\|\|\s*\(type == DRM_MODE_CONNECTOR_DisplayPort &&\s*intel_bios_encoder_is_lspcon\(encoder->devdata\)\)', ''),
    ('noattach', 'intel_ddi.c', r'dig_port->hdmi\.attached_connector = dig_port->dp\.attached_connector;', ';'),
    ('scrambled', 'intel_hdmi.c', r'pipe_config->hdmi_scrambling = false;\n', ''),
    ('eldtype', 'intel_audio.c', r'\|\s*DRM_ELD_CONN_TYPE_HDMI;', '| DRM_ELD_CONN_TYPE_DP;'),
)


def patch(src):
    tree = os.environ['RG_TREE']
    files = parts = applied = 0
    wanted = set(D + f for f in FILES)
    for d in DIRS:
        for p in sorted(glob.glob(os.path.join(tree, d, '*.patch'))):
            files += 1
            text = open(p, 'rb').read().decode('utf-8', 'surrogateescape')
            # one part for each file that the patch changes, from its "---" and "+++" lines (some patches of the
            # recipe have no "diff --git" line); the name is that of "+++" without its first component, as -p1. A
            # part ends before the "diff --git" line of the next file, which patch would read as a file of its own
            found = []
            for x in re.split(r'(?m)^(?=--- [^\n]*\n\+\+\+ )', text)[1:]:
                plus = re.match(r'--- [^\n]*\n\+\+\+ (\S+)', x).group(1)
                if plus.split('/', 1)[-1] in wanted:
                    found.append(re.split(r'(?m)^diff --git ', x, maxsplit=1)[0])
            for x in found:
                r = subprocess.run(['patch', '-d', src, '-p1', '-F0', '-s', '--no-backup-if-mismatch'],
                                   input=x.encode('utf-8', 'surrogateescape'), stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT)
                if r.returncode != 0:
                    sys.exit('PATCH FAILED %s, %s: %s' % (os.path.basename(p), x.split('\n', 2)[1],
                                                          r.stdout.decode(errors='replace')[:300]))
                parts += 1
            applied += bool(found)
    print('patches: %d of %d change the %d files, %d parts applied with -F0' % (applied, files, len(FILES), parts))


def block(t, k):
    """the braces from t[k] ('{') to the one that closes it, comments and literals skipped"""
    depth, i, n = 0, k, len(t)
    while i < n:
        if t.startswith('/*', i):
            i = t.index('*/', i) + 2
            continue
        if t.startswith('//', i):
            i = t.index('\n', i)
            continue
        c = t[i]
        if c in '"\'':
            i += 1
            while t[i] != c:
                i += 2 if t[i] == '\\' else 1
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return t[k:i + 1]
        i += 1
    return None


def function(text, name):
    """the body of the definition of a function (not a declaration), or None"""
    for m in re.finditer(r'(?m)^(?:[A-Za-z_][\w \t*]*[\s*])?' + re.escape(name) + r'\(', text):
        depth, j = 0, m.end() - 1
        while j < len(text):
            depth += {'(': 1, ')': -1}.get(text[j], 0)
            if depth == 0:
                break
            j += 1
        k = j + 1
        while k < len(text) and text[k] in ' \t\n':
            k += 1
        if k < len(text) and text[k] == '{':
            return block(text, k)
    return None


def code(body):
    return re.sub(r'//[^\n]*', ' ', re.sub(r'/\*.*?\*/', ' ', body, flags=re.S))


def check(src, mutant):
    texts = {f: open(os.path.join(src, D, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
    if mutant:
        m = [x for x in MUTANTS if x[0] == mutant]
        if len(m) != 1:
            print('MUTANT %s: no such mutant' % mutant)
            sys.exit(2)
        _, f, old, new = m[0]
        texts[f], n = re.subn(old, new, texts[f])
        if n != 1:
            print('MUTANT %s: its text is in %s %d times, not once' % (mutant, f, n))
            sys.exit(2)
        print('mutant %s made in %s' % (mutant, f))
    bad = 0
    for rule, f, fn, pats in RULES:
        body = function(texts[f], fn)
        if body is None:
            print('FAILED %s: no function %s in %s' % (rule, fn, f))
            bad += 1
            continue
        c, pos, why = code(body), 0, None
        for p in pats:
            m = re.compile(p).search(c, pos)
            if not m:
                why = 'in %s(), not found%s: %s' % (fn, ' after the one before' if pos else '', p)
                break
            pos = m.end()
        if why:
            print('FAILED %s: %s' % (rule, why))
            bad += 1
        else:
            print('ok %s: %s() in %s, %d in order' % (rule, fn, f, len(pats)))
    print('lspcon ls source: %d rules, %d failed' % (len(RULES), bad))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'patch':
        patch(sys.argv[2])
    elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
        check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
    elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
        print('\n'.join(m[0] for m in MUTANTS))
    else:
        sys.exit(__doc__)
