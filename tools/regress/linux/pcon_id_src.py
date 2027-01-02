#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What i915 and amdgpu do by themselves with a DisplayPort to HDMI converter; see run-linux.sh. Low-Latency through it
(linux-9912): which connectors have it, the two InfoFrames, and on amdgpu no VSC SDP with a word of its own; the list of
converters (linux-9913), each driver with its own graphics. And the capabilities in the identity of the converter
(DVBRIDGE_DV_CONVERTER_ID, linux-9887). What drm_dvbridge_pcon_id_caps() keeps of them is pconcommon's; this is where each driver
gives it the bytes of the port's DPCD that its detect read: i915 the ones it keeps (intel_dp->dpcd and
intel_dp->downstream_ports), amdgpu the ones that retrieve_link_cap() and get_active_converter_info() now keep as they
read them, cleared first, so that nothing of an earlier detect is given for another converter.

pcon_id_src.py patch <source>              what the patches of the recipe in $RG_TREE change in the files below, in the
                                           order of scripts/unpack, with -F0
pcon_id_src.py check <source> [<mutant>]   the rules below on the patched files (with <mutant>, one of MUTANTS made in
                                           them first): one line per rule; status 1 if one fails, 2 if the mutant cannot
                                           be made (its text is not there exactly once)
pcon_id_src.py mutants                     the names of the mutants, one per line
"""
import glob
import os
import re
import subprocess
import sys

DP = 'drivers/gpu/drm/i915/display/intel_dp.c'
CON = 'drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_connector.c'
CAP = 'drivers/gpu/drm/amd/display/dc/link/protocols/link_dp_capability.c'
ATOMIC = 'drivers/gpu/drm/i915/display/intel_atomic.c'
RESOURCE = 'drivers/gpu/drm/amd/display/dc/core/dc_resource.c'
FILES = (DP, CON, CAP, ATOMIC, RESOURCE)
# (those that scripts/unpack takes for Generic, as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')

# (rule, file, function, patterns that must be found in its code, comments left out, each after the one before)
RULES = (
    # i915: the DPCD that this detect read, receiver capabilities first, into the identity before it is packed
    ('i915-caps', DP, 'intel_dp_pcon_dv_update_id',
     (r'id\.sw_minor_rev = ident->sw_minor_rev;',
      r'BUILD_BUG_ON\(sizeof\(intel_dp->dpcd\) != DRM_DVBRIDGE_PCON_CAPS_SIZE\);',
      r'BUILD_BUG_ON\(sizeof\(intel_dp->downstream_ports\) != DRM_DVBRIDGE_PCON_PORTS_SIZE\);',
      r'drm_dvbridge_pcon_id_caps\(&id, intel_dp->dpcd, intel_dp->downstream_ports\);',
      r'drm_dvbridge_pcon_id_pack\(&id, bytes\);')),
    # amdgpu: the same, from what its detect kept, where a converter is found, before the identity is packed
    ('amd-caps', CON, 'amdgpu_dm_update_pcon',
     (r'if \(where != DRM_DVBRIDGE_PCON_WHERE_NONE\) \{',
      r'id\.sw_minor_rev = branch \?',
      r'drm_dvbridge_pcon_id_caps\(&id, link->dpcd_caps\.raw_receiver_caps,\s*link->dpcd_caps\.raw_dfp_caps\);',
      r'drm_dvbridge_pcon_id_pack\(&id, bytes\);')),
    # ... the receiver capabilities cleared at the start of each detect, and kept as the rest of the function takes
    # them: after the extended ones and after the workaround that may read them again
    ('amd-receiver', CAP, 'retrieve_link_cap',
     (r'memset\(dpcd_data, \'\\0\', sizeof\(dpcd_data\)\);\s*'
      r'memset\(link->dpcd_caps\.raw_receiver_caps, 0, sizeof\(link->dpcd_caps\.raw_receiver_caps\)\);',
      r'get_active_converter_info\(ds_port\.byte, link\);',
      r'dp_wa_power_up_0010FA\(link, dpcd_data, sizeof\(dpcd_data\)\);\s*'
      r'memcpy\(link->dpcd_caps\.raw_receiver_caps, dpcd_data,\s*sizeof\(link->dpcd_caps\.raw_receiver_caps\)\);')),
    # ... the downstream ports cleared before anything returns, and kept only from a read that worked
    ('amd-ports', CAP, 'get_active_converter_info',
     (r'memset\(&link->dpcd_caps\.dongle_caps, 0, sizeof\(link->dpcd_caps\.dongle_caps\)\);\s*'
      r'memset\(link->dpcd_caps\.raw_dfp_caps, 0, sizeof\(link->dpcd_caps\.raw_dfp_caps\)\);',
      r'if \(!ds_port\.fields\.PORT_PRESENT\) \{',
      r'if \(core_link_read_dpcd\(link, DP_DOWNSTREAM_PORT_0,\s*det_caps, sizeof\(det_caps\)\) == DC_OK\) \{\s*'
      r'memcpy\(link->dpcd_caps\.raw_dfp_caps, det_caps,\s*sizeof\(link->dpcd_caps\.raw_dfp_caps\)\);')),
    # Low-Latency on i915: a sink that takes either signal is one behind a converter, and the request needs a sink that
    # takes the one that is asked for; the signal's InfoFrames over those of the tunnel; the property on the DisplayPort
    # connectors that can have a converter but an LSPCON's, and set there as on an HDMI one
    ('i915-ll-route', DP, 'intel_dp_pcon_dv_route',
     (r'drm_dvbridge_sink_takes\(sink, false\) \|\|\s*drm_dvbridge_sink_takes\(sink, true\)\);',)),
    ('i915-ll-request', DP, 'intel_dp_pcon_dv_compute_config',
     (r'low_latency = dcs->dv_lab_low_latency;',
      r'\.sink_standard = drm_dvbridge_sink_takes\(sink, low_latency\),',
      r'\.converter = intel_dv_pcon_takes\(verdict\) &&\s*'
      r'intel_dv_pcon_signalling_ok\(route, low_latency, dcs->dv_lab_hdmi14b\),',
      r'drm_dvbridge_tunnel_avi\(avi, vic\);\s*if \(low_latency\)\s*drm_dvbridge_ll_avi\(avi\);',
      r'drm_dvbridge_tunnel_vsif\(dv\);\s*if \(low_latency\)\s*drm_dvbridge_ll_vsif\(dv\);',
      r'\(verdict != INTEL_DV_PCON_LISTED \|\| low_latency\) && __ratelimit')),
    ('i915-ll-property', DP, 'intel_dp_pcon_dv_add_properties',
     (r'if \(!intel_bios_encoder_is_lspcon\(dp_to_dig_port\(intel_dp\)->base\.devdata\)\) \{\s*'
      r'connector->dv_lab_ll_property =', r'connector->dv_lab_ll_property, 0\);\s*\}')),
    ('i915-ll-set', ATOMIC, 'intel_digital_connector_atomic_set_property',
     (r'property == to_intel_connector\(connector\)->dv_lab_ll_property\) \{\s*(?:/\*[^*]*\*/\s*)?if \(val > 1\)\s*return -EINVAL;\s*'
      r'if \(val && !display->params\.enable_dv_lab\)\s*return -EOPNOTSUPP;\s*'
      r'intel_conn_state->dv_lab_low_latency = val;',)),
    # ... on amdgpu: the same sink; the rest refused as before; without a VSC SDP for the colorimetry, which the MSA
    # says: it is written again where that changes
    ('amd-ll-route', CON, 'amdgpu_dm_update_pcon',
     (r'drm_dvbridge_sink_takes\(&dv, false\) \|\|\s*drm_dvbridge_sink_takes\(&dv, true\)\);',)),
    ('amd-ll-stream', CON, 'amdgpu_dm_dvbridge_fill_stream',
     (r'if \(pcon && \(hdmi14b \|\| hdr10t \|\| amdgpu_dm_dvbridge_pcon_stream_why\(stream\)\)\)\s*'
      r'return -EOPNOTSUPP;', r'!drm_dvbridge_sink_takes\(&sink, low_latency\)\)\s*return -EOPNOTSUPP;',
      r'if \(low_latency\)\s*drm_dvbridge_ll_avi\(&', r'if \(low_latency\)\s*drm_dvbridge_ll_vsif\(&',
      r'if \(pcon && low_latency\) \{\s*stream->use_vsc_sdp_for_colorimetry = false;\s*'
      r'memset\(&stream->vsc_infopacket, 0, sizeof\(stream->vsc_infopacket\)\);\s*\}')),
    ('amd-ll-msa', RESOURCE, 'pipe_need_reprogram',
     (r'if \(pipe_ctx_old->stream->use_vsc_sdp_for_colorimetry !=\s*'
      r'pipe_ctx->stream->use_vsc_sdp_for_colorimetry\)\s*return true;',)),
    # the list: a branch device only, each driver by the graphics it drives
    ('i915-list', DP, 'intel_dp_pcon_dv_converter',
     (r'if \(!drm_dp_is_branch\(intel_dp->dpcd\)\)\s*return NULL;', r'memcpy\(id\.oui, ident->oui,',
      r'memcpy\(id\.device_id, ident->device_id,',
      r'return drm_dvbridge_pcon_converter_listed\(&id, DRM_DVBRIDGE_PCON_ON_INTEL\);')),
    ('amd-list', CON, 'amdgpu_dm_update_pcon',
     (r'drm_dvbridge_pcon_converter_listed\(&id, DRM_DVBRIDGE_PCON_ON_AMD\)\);',)),
)

# Each one the drivers as they must not be (one regular expression that must match exactly once in its file, and what
# takes its place); the check must fail on every one.
MUTANTS = (
    ('i915nocaps', DP, r'\tdrm_dvbridge_pcon_id_caps\(&id, intel_dp->dpcd, intel_dp->downstream_ports\);\n', ''),
    ('i915swapped', DP, r'drm_dvbridge_pcon_id_caps\(&id, intel_dp->dpcd, intel_dp->downstream_ports\);',
     'drm_dvbridge_pcon_id_caps(&id, intel_dp->downstream_ports, intel_dp->dpcd);'),
    ('i915afterpack', DP,
     r'(\tdrm_dvbridge_pcon_id_caps\(&id, intel_dp->dpcd, intel_dp->downstream_ports\);\n)([\s\S]*?)'
     r'(\tdrm_dvbridge_pcon_id_pack\(&id, bytes\);\n)', r'\2\3\1'),
    ('i915nosize', DP, r'\tBUILD_BUG_ON\(sizeof\(intel_dp->downstream_ports\) != DRM_DVBRIDGE_PCON_PORTS_SIZE\);\n', ''),
    ('amdnocaps', CON,
     r'\t\tdrm_dvbridge_pcon_id_caps\(&id, link->dpcd_caps\.raw_receiver_caps,\n\t+ *link->dpcd_caps\.raw_dfp_caps\);\n',
     ''),
    ('amdswapped', CON, r'drm_dvbridge_pcon_id_caps\(&id, link->dpcd_caps\.raw_receiver_caps,',
     'drm_dvbridge_pcon_id_caps(&id, link->dpcd_caps.raw_dfp_caps,'),
    ('amdafterpack', CON,
     r'(\t\tdrm_dvbridge_pcon_id_caps\(&id, link->dpcd_caps\.raw_receiver_caps,\n\t+ *link->dpcd_caps\.raw_dfp_caps\);\n)'
     r'([\s\S]*?)(\tdrm_dvbridge_pcon_id_pack\(&id, bytes\);\n)', r'\2\3\1'),
    ('amdnoreceiverclear', CAP,
     r'\tmemset\(link->dpcd_caps\.raw_receiver_caps, 0, sizeof\(link->dpcd_caps\.raw_receiver_caps\)\);\n', ''),
    ('amdnoreceiver', CAP,
     r'\tmemcpy\(link->dpcd_caps\.raw_receiver_caps, dpcd_data,\n\t+ *sizeof\(link->dpcd_caps\.raw_receiver_caps\)\);\n',
     ''),
    ('amdreceiverbeforewa', CAP,
     r'(\tdp_wa_power_up_0010FA\(link, dpcd_data, sizeof\(dpcd_data\)\);\n)'
     r'(\tmemcpy\(link->dpcd_caps\.raw_receiver_caps, dpcd_data,\n\t+ *sizeof\(link->dpcd_caps\.raw_receiver_caps\)\);\n)',
     r'\2\1'),
    ('amdnoportsclear', CAP,
     r'\tmemset\(link->dpcd_caps\.raw_dfp_caps, 0, sizeof\(link->dpcd_caps\.raw_dfp_caps\)\);\n', ''),
    ('amdportsafterreturn', CAP,
     r'(\tmemset\(link->dpcd_caps\.raw_dfp_caps, 0, sizeof\(link->dpcd_caps\.raw_dfp_caps\)\);\n)([\s\S]*?)'
     r'(\tif \(!ds_port\.fields\.PORT_PRESENT\) \{\n[\s\S]*?\n\t\}\n)', r'\2\3\1'),
    ('amdnoports', CAP,
     r'\t\t\tmemcpy\(link->dpcd_caps\.raw_dfp_caps, det_caps,\n\t+ *sizeof\(link->dpcd_caps\.raw_dfp_caps\)\);\n', ''),
    ('i915llroute', DP, r'drm_dvbridge_sink_takes\(sink, false\) \|\|\n\t+ *drm_dvbridge_sink_takes\(sink, true\)\);',
     'drm_dvbridge_sink_takes(sink, false));'),
    ('i915llsink', DP, r'\.sink_standard = drm_dvbridge_sink_takes\(sink, low_latency\)',
     '.sink_standard = drm_dvbridge_sink_takes(sink, false)'),
    ('i915llanyroute', DP, r'intel_dv_pcon_signalling_ok\(route, low_latency, dcs->dv_lab_hdmi14b\),\n',
     'true,\\n'),
    ('i915llnoavi', DP, r'\tif \(low_latency\)\n\t\tdrm_dvbridge_ll_avi\(avi\);\n', ''),
    ('i915llnovsif', DP, r'\tif \(low_latency\)\n\t\tdrm_dvbridge_ll_vsif\(dv\);\n', ''),
    ('i915llsilent', DP, r'\(verdict != INTEL_DV_PCON_LISTED \|\| low_latency\)', '(verdict != INTEL_DV_PCON_LISTED)'),
    ('i915lllspcon', DP,
     r'if \(!intel_bios_encoder_is_lspcon\(dp_to_dig_port\(intel_dp\)->base\.devdata\)\) \{', 'if (true) {'),
    ('i915llhdmionly', ATOMIC,
     r'(->dv_lab_ll_property\) \{\n[^\n]*\n\t\tif \(val > 1)\)', r'\1 || connector->connector_type != DRM_MODE_CONNECTOR_HDMIA)'),
    ('amdllroute', CON, r'drm_dvbridge_sink_takes\(&dv, false\) \|\|\n\t+ *drm_dvbridge_sink_takes\(&dv, true\)\);',
     'drm_dvbridge_sink_takes(&dv, false));'),
    ('amdllsink', CON, r'!drm_dvbridge_sink_takes\(&sink, low_latency\)', '!drm_dvbridge_sink_takes(&sink, false)'),
    ('amdll14b', CON, r'if \(pcon && \(hdmi14b \|\| hdr10t', 'if (pcon && (hdr10t'),
    ('amdllvsc', CON, r'\t\tstream->use_vsc_sdp_for_colorimetry = false;\n\t\tmemset\(&stream->vsc_infopacket', '\t\tmemset(&stream->vsc_infopacket'),
    ('amdllvscstandard', CON, r'\tif \(pcon && low_latency\) \{', '\tif (pcon) {'),
    ('amdllmsa', RESOURCE,
     r'\tif \(pipe_ctx_old->stream->use_vsc_sdp_for_colorimetry !=\n[^\n]*\n\t\treturn true;\n', ''),
    ('i915listamd', DP, r'DRM_DVBRIDGE_PCON_ON_INTEL', 'DRM_DVBRIDGE_PCON_ON_AMD'),
    ('i915listsink', DP,
     r'\tif \(!drm_dp_is_branch\(intel_dp->dpcd\)\)\n\t\treturn NULL;\n\tmemcpy\(id\.oui', '\tmemcpy(id.oui'),
    ('amdlistintel', CON, r'DRM_DVBRIDGE_PCON_ON_AMD', 'DRM_DVBRIDGE_PCON_ON_INTEL'),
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
    print('pcon id source: %d rules, %d failed' % (len(RULES), bad))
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
