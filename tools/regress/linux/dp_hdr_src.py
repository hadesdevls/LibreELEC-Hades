#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""HDR over DisplayPort SST on i915 and amdgpu: the HDR10 depth guard there (linux-9881, 9882), and the colour of
YCbCr over DisplayPort on i915 (the colorimetry of the VSC SDP and the matrix, linux-9883); see run-linux.sh. The
guard and its answer are those of HDMI (drm_dvbridge_hdr.h, drm_dvbridge_refused.h); this is where the drivers run
them over DisplayPort, what they look at, what they refuse, and on which connectors.

dp_hdr_src.py patch <source>              what the patches of the recipe in $RG_TREE change in the files below, in the
                                          order of scripts/unpack, with -F0
dp_hdr_src.py check <source> [<mutant>]   the rules below on the patched files (with <mutant>, one of MUTANTS made in
                                          them first): one line per rule; status 1 if one fails, 2 if the mutant cannot
                                          be made (its text is not there exactly once)
dp_hdr_src.py mutants                     the names of the mutants, one per line
"""
import glob
import os
import re
import subprocess
import sys

I915 = 'drivers/gpu/drm/i915/display/'
AMD = 'drivers/gpu/drm/amd/display/amdgpu_dm/'
FILES = (I915 + 'intel_dp.c', I915 + 'intel_color.c', AMD + 'amdgpu_dm_dvbridge_refused.c',
         AMD + 'amdgpu_dm_connector.c', AMD + 'amdgpu_dm.c')
# (those that scripts/unpack takes for Generic, as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')

DP = I915 + 'intel_dp.c'
COL = I915 + 'intel_color.c'
REF =AMD + 'amdgpu_dm_dvbridge_refused.c'
CON = AMD + 'amdgpu_dm_connector.c'
DM = AMD + 'amdgpu_dm.c'

# (rule, file, function, patterns that must be found in its code, comments left out, each after the one before)
RULES = (
    # i915: a request of the guard is checked again from the start, and the guard runs on the configuration as
    # computed, after the tunnel through a converter and before the bandwidth of a DisplayPort tunnel
    ('i915-runs', DP, 'intel_dp_compute_config',
     (r'intel_dp_hdr10_guard_start\(intel_dp, conn_state\);',
      r'ret = intel_dp_compute_formats\(encoder, pipe_config, conn_state, true\);',
      r'ret = intel_dp_pcon_dv_compute_config\(intel_dp, pipe_config, conn_state\);\s*if \(ret\)\s*return ret;',
      r'ret = intel_dp_hdr10_guard\(intel_dp, pipe_config, conn_state\);\s*if \(ret\)\s*return ret;',
      r'return intel_dp_tunnel_atomic_compute_stream_bw\(')),
    # ... what the last request found cleared (the tunnel clears its own), and no answer until it is computed
    ('i915-start', DP, 'intel_dp_hdr10_guard_start',
     (r'if \(!s->dv_hdr10_deep_color\)\s*return;',
      r'if \(!s->dv_lab_standard\)\s*intel_dp_pcon_dv_refused\(connector, 0, NULL\);',
      r'drm_dvbridge_link_report\(&connector->base, connector->dv_link_property, 0\);')),
    # ... answered with what the configuration sends, refused below 10 bits per component with HDR10 metadata only
    ('i915-guard', DP, 'intel_dp_hdr10_guard',
     (r'if \(!to_intel_digital_connector_state\(conn_state\)->dv_hdr10_deep_color\)\s*return 0;',
      r'drm_dvbridge_link_report\(&connector->base, connector->dv_link_property,\s*drm_dvbridge_link_bits\(',
      r'crtc_state->sink_format == INTEL_OUTPUT_FORMAT_YCBCR420 \?\s*DRM_DVBRIDGE_LINK_YCBCR420 :',
      r'crtc_state->sink_format == INTEL_OUTPUT_FORMAT_YCBCR444 \?\s*DRM_DVBRIDGE_LINK_YCBCR444 : '
      r'DRM_DVBRIDGE_LINK_RGB,\s*crtc_state->pipe_bpp / 3\)\);',
      r'if \(!intel_dp_hdr10_guarded\(conn_state\) \|\| crtc_state->pipe_bpp >= 30\)\s*return 0;',
      r'intel_dp_pcon_dv_refused\(connector, BIT_ULL\(DRM_DVBRIDGE_REFUSED_HDR10_DEPTH\), detail\);\s*'
      r'return -EINVAL;')),
    ('i915-pq', DP, 'intel_dp_hdr10_guarded',
     (r'if \(!to_intel_digital_connector_state\(conn_state\)->dv_hdr10_deep_color \|\|\s*'
      r'!conn_state->hdr_output_metadata \|\|\s*conn_state->hdr_output_metadata->length < sizeof\(\*hdr\)\)\s*'
      r'return false;',
      r'return hdr->metadata_type == HDMI_STATIC_METADATA_TYPE1 &&\s*'
      r'hdr->hdmi_metadata_type1\.eotf == HDMI_EOTF_SMPTE_ST2084;')),
    # ... on a DisplayPort connector that sends HDR metadata, not eDP, with enable_dv_lab; DVBRIDGE_REFUSED once
    ('i915-where', DP, 'intel_dp_hdr10_add_properties',
     (r'if \(intel_dp_is_edp\(intel_dp\) \|\| !display->params\.enable_dv_lab \|\|\s*'
      r'!intel_dp_has_gamut_metadata_dip\(&dp_to_dig_port\(intel_dp\)->base\)\)\s*return;',
      r'"DVBRIDGE_HDR10_DEEP_COLOR"',
      r'drm_object_attach_property\(&connector->base\.base, connector->dv_hdr10_property, 0\);',
      r'connector->dv_link_property = drm_dvbridge_link_property_create\(display->drm\);',
      r'if \(!connector->dv_refused_property\) \{\s*'
      r'connector->dv_refused_property = drm_dvbridge_refused_property_create\(display->drm\);',
      r'drm_dvbridge_refused_log_init\(&connector->dv_refused_log\);')),
    ('i915-attached', DP, 'intel_dp_add_properties',
     (r'intel_dp_pcon_dv_add_properties\(intel_dp, _connector\);',
      r'if \(intel_dp_has_gamut_metadata_dip\(&dp_to_dig_port\(intel_dp\)->base\)\)\s*'
      r'drm_connector_attach_hdr_output_metadata_property\(&connector->base\);',
      r'intel_dp_hdr10_add_properties\(intel_dp, connector\);')),
    # amdgpu: HDMI and DisplayPort SST connectors take the guard, its answer and DVBRIDGE_REFUSED, once
    ('amd-attach-once', REF, 'amdgpu_dm_dvbridge_attach_refused',
     (r'if \(aconn->base\.connector_type != DRM_MODE_CONNECTOR_HDMIA &&\s*'
      r'\(aconn->base\.connector_type != DRM_MODE_CONNECTOR_DisplayPort \|\| aconn->mst_root\)\)\s*return;',
      r'if \(aconn->dvbridge_refused_ready\)\s*return;',
      r'drm_object_attach_property\(&aconn->base\.base,\s*adev->mode_info\.dvbridge_hdr10_property, 0\);',
      r'drm_object_attach_property\(&aconn->base\.base,\s*adev->mode_info\.dvbridge_link_property, 0\);',
      r'aconn->dvbridge_refused_ready = true;')),
    ('amd-attached', CON, 'amdgpu_dm_connector_init_helper',
     (r'if \(connector_type == DRM_MODE_CONNECTOR_DisplayPort\) \{\s*amdgpu_dm_dvbridge_attach_refused\(aconnector\);',
      r'if \(\(connector_type == DRM_MODE_CONNECTOR_HDMIA \|\|\s*'
      r'\(connector_type == DRM_MODE_CONNECTOR_DisplayPort && !aconnector->mst_root\)\) &&\s*amdgpu_dm_dvbridge\)\s*'
      r'amdgpu_dm_dvbridge_attach_refused\(aconnector\);')),
    # ... the guard looks at the streams of both, refuses below 10 bits, and says the link of each
    ('amd-guard', REF, 'amdgpu_dm_hdr10_guard_check',
     (r'if \(\(connector->connector_type != DRM_MODE_CONNECTOR_HDMIA &&\s*'
      r'connector->connector_type != DRM_MODE_CONNECTOR_DisplayPort\) \|\|\s*!con_state->crtc \|\|\s*'
      r'!to_dm_connector_state\(con_state\)->dvbridge_hdr10_deep_color\)\s*continue;',
      r'drm_dvbridge_link_report\(connector, adev->mode_info\.dvbridge_link_property,',
      r'if \(!stream \|\| !amdgpu_dm_hdr10_guarded\(con_state\)\)\s*continue;',
      r'if \(bpc >= 10\)\s*continue;',
      r'if \(dc_is_dp_signal\(stream->signal\)\) \{\s*'
      r'len = dvbridge_dp_link_detail\(aconn, stream, detail, len, sizeof\(detail\)\);',
      r'\} else \{\s*len = dvbridge_link_detail\(aconn, &crtc_state->mode, detail, len,',
      r'amdgpu_dm_dvbridge_refused\(aconn, REFUSED\(HDR10_DEPTH\), detail\);\s*return -EINVAL;')),
    ('amd-dp-detail', REF, 'dvbridge_dp_link_detail',
     (r'deep\.display_color_depth = COLOR_DEPTH_101010;',
      r'dc_bandwidth_in_kbps_from_timing\(&deep,\s*dc_link_get_highest_encoding_format\(link\)\)',
      r'dc_link_bandwidth_kbps\(link, &link->verified_link_cap\)',
      r'if \(link->dpcd_caps\.dongle_type == DISPLAY_DONGLE_DP_HDMI_CONVERTER && len < size\)')),
    ('amd-runs', DM, 'amdgpu_dm_atomic_check',
     (r'ret = amdgpu_dm_hdr10_guard_check\(state\);',)),
    # i915 (linux-9883): the colour of YCbCr over DisplayPort, BT.2020 Y'C'bC'r told for BT2020_RGB, and made with
    # that matrix
    ('i915-vsc-ycc', DP, 'intel_dp_compute_vsc_colorimetry',
     (r'case DRM_MODE_COLORIMETRY_BT2020_RGB:\s*vsc->colorimetry = crtc_state->output_format == '
      r'INTEL_OUTPUT_FORMAT_RGB \?\s*DP_COLORIMETRY_BT2020_RGB : DP_COLORIMETRY_BT2020_YCC;\s*break;',)),
    ('i915-csc-2020', COL, 'intel_csc_rgb_to_ycbcr',
     (r'avi->extended_colorimetry == HDMI_EXTENDED_COLORIMETRY_BT2020\)\s*return &ilk_csc_matrix_rgb_to_ycbcr_bt2020;',
      r'if \(crtc_state->infoframes\.enable & intel_hdmi_infoframe_enable\(DP_SDP_VSC\) &&\s*'
      r'vsc->pixelformat != DP_PIXELFORMAT_RGB &&\s*vsc->colorimetry == DP_COLORIMETRY_BT2020_YCC\)\s*'
      r'return &ilk_csc_matrix_rgb_to_ycbcr_bt2020;',
      r'return &ilk_csc_matrix_rgb_to_ycbcr;')),
)

# Each one the drivers as they must not be (one regular expression that must match exactly once in its file, and what
# takes its place); the check must fail on every one.
MUTANTS = (
    ('nostart', DP, r'\tintel_dp_hdr10_guard_start\(intel_dp, conn_state\);\n', ''),
    ('noguard', DP, r'\tret = intel_dp_hdr10_guard\(intel_dp, pipe_config, conn_state\);\n\tif \(ret\)\n\t\treturn ret;\n',
     ''),
    ('guardbeforepcon', DP,
     r'(\tret = intel_dp_pcon_dv_compute_config\(intel_dp, pipe_config, conn_state\);\n\tif \(ret\)\n\t\treturn ret;\n)'
     r'([\s\S]*?)(\tret = intel_dp_hdr10_guard\(intel_dp, pipe_config, conn_state\);\n\tif \(ret\)\n\t\treturn ret;\n)',
     r'\3\2\1'),
    ('noclear', DP, r'\tif \(!s->dv_lab_standard\)\n\t\tintel_dp_pcon_dv_refused\(connector, 0, NULL\);\n', ''),
    ('staleanswer', DP,
     r'(intel_dp_pcon_dv_refused\(connector, 0, NULL\);\n)\tdrm_dvbridge_link_report\(&connector->base, '
     r'connector->dv_link_property, 0\);\n', r'\1'),
    ('noanswer', DP, r'drm_dvbridge_link_report\(&connector->base, connector->dv_link_property,\n(\t+ +)drm_dvbridge_link_bits\(',
     r'drm_dvbridge_link_report(&connector->base, connector->dv_link_property, 0 *\n\1drm_dvbridge_link_bits('),
    ('guard8', DP, r'crtc_state->pipe_bpp >= 30\)', 'crtc_state->pipe_bpp >= 24)'),
    ('notrefused', DP, r'(BIT_ULL\(DRM_DVBRIDGE_REFUSED_HDR10_DEPTH\), detail\);\n)\treturn -EINVAL;', r'\1\treturn 0;'),
    ('hlg', DP, r'hdr->hdmi_metadata_type1\.eotf == HDMI_EOTF_SMPTE_ST2084;\n\}\n\n/\*\n \* Hades: a request of the guard',
     'hdr->hdmi_metadata_type1.eotf != HDMI_EOTF_TRADITIONAL_GAMMA_SDR;\n}\n\n/*\n * Hades: a request of the guard'),
    ('edp', DP, r'if \(intel_dp_is_edp\(intel_dp\) \|\| !display->params\.enable_dv_lab \|\|',
     'if (!display->params.enable_dv_lab ||'),
    ('nodip', DP,
     r'!display->params\.enable_dv_lab \|\|\n\t    !intel_dp_has_gamut_metadata_dip\(&dp_to_dig_port\(intel_dp\)->base\)\)',
     '!display->params.enable_dv_lab)'),
    ('refusedtwice', DP,
     r'\tif \(!connector->dv_refused_property\) \{\n\t\tconnector->dv_refused_property = drm_dvbridge_refused_property_create',
     '\t{\n\t\tconnector->dv_refused_property = drm_dvbridge_refused_property_create'),
    ('notattached', DP, r'\tintel_dp_hdr10_add_properties\(intel_dp, connector\);\n', ''),
    ('amdhdmionly', REF,
     r'if \(aconn->base\.connector_type != DRM_MODE_CONNECTOR_HDMIA &&\n\t    \(aconn->base\.connector_type != '
     r'DRM_MODE_CONNECTOR_DisplayPort \|\| aconn->mst_root\)\)',
     'if (aconn->base.connector_type != DRM_MODE_CONNECTOR_HDMIA)'),
    ('amdmst', REF, r'DRM_MODE_CONNECTOR_DisplayPort \|\| aconn->mst_root\)\)', 'DRM_MODE_CONNECTOR_DisplayPort))'),
    ('amdtwice', REF, r'\tif \(aconn->dvbridge_refused_ready\)\n\t\treturn;\n', ''),
    ('amdinit', CON,
     r'\(connector_type == DRM_MODE_CONNECTOR_HDMIA \|\|\n\t     \(connector_type == DRM_MODE_CONNECTOR_DisplayPort && '
     r'!aconnector->mst_root\)\) &&\n\t    amdgpu_dm_dvbridge\)',
     'connector_type == DRM_MODE_CONNECTOR_HDMIA && amdgpu_dm_dvbridge)'),
    ('amdguardhdmi', REF,
     r'\(connector->connector_type != DRM_MODE_CONNECTOR_HDMIA &&\n\t\t     connector->connector_type != '
     r'DRM_MODE_CONNECTOR_DisplayPort\) \|\|',
     'connector->connector_type != DRM_MODE_CONNECTOR_HDMIA ||'),
    ('amd8', REF, r'(bpc = dvbridge_depth_bpc\(stream->timing\.display_color_depth\);\n\t\tif \(bpc >= )10\)',
     r'\g<1>8)'),
    ('amdnodpdetail', REF,
     r'if \(dc_is_dp_signal\(stream->signal\)\) \{\n(\t+)len = dvbridge_dp_link_detail\(',
     r'if (0) {\n\1len = dvbridge_dp_link_detail('),
    ('amddetail8', REF, r'deep\.display_color_depth = COLOR_DEPTH_101010;', 'deep.display_color_depth = COLOR_DEPTH_888;'),
    # the colour of YCbCr over DisplayPort on i915 (linux-9883)
    ('vsccl', DP, r'DP_COLORIMETRY_BT2020_RGB : DP_COLORIMETRY_BT2020_YCC;',
     'DP_COLORIMETRY_BT2020_RGB : DP_COLORIMETRY_BT2020_RGB;'),
    ('csc709', COL,
     r'\tif \(crtc_state->infoframes\.enable & intel_hdmi_infoframe_enable\(DP_SDP_VSC\) &&\n[^\n]*\n[^\n]*\n'
     r'\t\treturn &ilk_csc_matrix_rgb_to_ycbcr_bt2020;\n', ''),
    ('cscrgb', COL, r'vsc->pixelformat != DP_PIXELFORMAT_RGB &&\n\t+ *', ''),
)


def patch(src):
    tree = os.environ['RG_TREE']
    files = parts = applied = 0
    wanted = set(FILES)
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
    texts = {f: open(os.path.join(src, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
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
            print('ok %s: %s() in %s, %d in order' % (rule, fn, os.path.basename(f), len(pats)))
    print('dp hdr source: %d rules, %d failed' % (len(RULES), bad))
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
