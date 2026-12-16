#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The capabilities in the identity of a DisplayPort to HDMI converter (DVBRIDGE_DV_CONVERTER_ID, linux-9887) on i915
and amdgpu; see run-linux.sh. What drm_dvbridge_pcon_id_caps() keeps of them is pconcommon's; this is where each driver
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
FILES = (DP, CON, CAP)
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
