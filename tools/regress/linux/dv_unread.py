#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The Dolby Vision tunnel tried on a display whose Dolby block is of a version above 2 (linux-9869), and its Standard
form on one whose block says Low-Latency only (linux-9909), on i915 and amdgpu; see run-linux.sh.

dv_unread.py patch <source>             what the patches of the recipe in $RG_TREE change in the files below, in the order of
                                        scripts/unpack, with -F0; and in <source>/before the same without the two patches of
                                        the trials (found by their content)
dv_unread.py check <source> [<mutant>]  dv_unread_test.c on both: the same answers as before to every EDID, and which
                                        display is tried; then the RULES on the sources of the drivers. <mutant>: one of
                                        MUTANTS made first (status 2 where its text is not there exactly once)
dv_unread.py mutants                    their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dp_hdr10plus as recipe  # noqa: E402

I915, DM = 'drivers/gpu/drm/i915/display/', 'drivers/gpu/drm/amd/display/amdgpu_dm/'
RULE = 'include/drm/drm_dvbridge.h'
ATOMIC, HDMI, TYPES = I915 + 'intel_atomic.c', I915 + 'intel_hdmi.c', I915 + 'intel_display_types.h'
CONN, REFUSED, AMD = DM + 'amdgpu_dm_connector.c', DM + 'amdgpu_dm_dvbridge_refused.c', DM + 'amdgpu_dm.c'
MODE = 'drivers/gpu/drm/amd/amdgpu/amdgpu_display.c'
FILES = (RULE, ATOMIC, HDMI, TYPES, CONN, REFUSED, AMD, MODE)
MADE = ('static inline bool drm_dvbridge_sink_takes_unread(', 'static inline bool drm_dvbridge_sink_low_latency_alone(')

NEW, OLD = 'to_intel_digital_connector_state(conn_state)->', 'to_dm_connector_state(con_state)->'
CHANGED = {
    ATOMIC: ('new_conn_state->dv_lab_standard && new_conn_state->dv_lab_unread != old_conn_state->dv_lab_unread'),
    CONN: ('dm_new_con_state->dvbridge_dv_standard && '
           'dm_new_con_state->dvbridge_dv_unread != dm_old_con_state->dvbridge_dv_unread'),
}


def flat(text):
    """A source without its comments, every run of blanks one space"""
    return re.sub(r'\s+', ' ', re.sub(r'/\*.*?\*/', ' ', text, flags=re.S))


def func(texts, f, name):
    return flat(recipe.func(texts[f], name))


def rules(t):
    """(what is asked of the drivers, whether they do it)"""
    out = []

    def rule(what, good):
        out.append((what, bool(good)))

    # i915
    add = func(t, HDMI, 'intel_hdmi_add_properties')
    rule('i915: the property is made off, on the HDMI connectors that have the tunnel',
         re.search(r'if \(connector->dv_lab_property\) connector->dv_lab_unread_property = '
                   r'drm_property_create_bool\(display->drm, DRM_MODE_PROP_ATOMIC, "DVBRIDGE_DV_UNREAD_LAB"\); '
                   r'if \(connector->dv_lab_unread_property\) drm_object_attach_property\(&_connector->base, '
                   r'connector->dv_lab_unread_property, 0\);', add)
         and flat(t[HDMI]).count('dv_lab_unread_property') == 3)
    put = func(t, ATOMIC, 'intel_digital_connector_atomic_set_property')
    rule('i915: only 0 and 1, only over HDMI, and not with the tunnel turned off',
         'property == to_intel_connector(connector)->dv_lab_unread_property) { '
         'if (val > 1 || connector->connector_type != DRM_MODE_CONNECTOR_HDMIA) return -EINVAL; '
         'if (val && !display->params.enable_dv_lab) return -EOPNOTSUPP; '
         'intel_conn_state->dv_lab_unread = val; return 0; }' in put)
    rule('i915: what was set is read back',
         'dv_lab_unread_property) { *val = intel_conn_state->dv_lab_unread; return 0; }'
         in func(t, ATOMIC, 'intel_digital_connector_atomic_get_property'))
    rule('i915: the console drops it',
         's->dv_lab_unread = false;' in func(t, ATOMIC, 'intel_digital_connector_client_restore'))
    check = func(t, ATOMIC, 'intel_digital_connector_atomic_check')
    rule('i915: a connector that is turned off drops it',
         re.search(r'if \(!new_state->crtc\) \{[^}]*new_conn_state->dv_lab_unread = false;[^}]*return 0; \}', check))
    rule('i915: a change of it with the tunnel on computes the output again',
         re.search(r'if \((?:(?!\) crtc_state->mode_changed).)*\(%s\)(?:(?!; ).)*\) crtc_state->mode_changed = true;'
                   % re.escape(CHANGED[ATOMIC]), check))
    compute = func(t, HDMI, 'intel_hdmi_compute_config')
    rule('i915: the tunnel asks the trial\'s rule of the display only in the trial',
         '.sink_standard = hdr10t ? hdr10t_request.sink_ycbcr422 : hdmi14b ? drm_dvbridge_sink_takes_hdmi14b(sink) : '
         'unread ? drm_dvbridge_sink_takes_unread(sink, low_latency) : drm_dvbridge_sink_takes(sink, low_latency),' in compute)
    rule('i915: a mode above 2160p30 asks the Dolby block, which says nothing of it in the trial',
         '.sink_2160p60 = hdr10t ? true : hdmi14b ? sink->hdmi14b_p60 : sink->p60,' in compute)
    combined = compute.find('if (unread && (hdmi14b || hdr10t)) { intel_hdmi_dvbridge_refused(')
    rule('i915: HDMI 1.4b and HDR over the tunnel are refused with it, before the link is checked',
         0 < combined < compute.find('intel_dv_lab_validate(&link)')
         and compute[combined:].split('}', 1)[0].rstrip().endswith('return -EINVAL;'))
    rule('i915: the display alone decides with it: no InfoFrame and no other code reads it',
         len(re.findall(r'\bunread\b', compute)) == 4 and flat(t[HDMI]).count('->dv_lab_unread;') == 1
         and flat(t[HDMI]).count('sink_takes_unread(') == 1)
    detail = func(t, HDMI, 'intel_hdmi_dvbridge_tunnel_detail')
    rule('i915: the kernel log says why, of the form that was tried',
         'if ((bits & BIT_ULL(DRM_DVBRIDGE_REFUSED_EDID)) && unread)' in detail
         and 'drm_dvbridge_sink_takes_unread_why(&connector->dv_sink, low_latency)' in detail)
    # amdgpu
    rule('amdgpu: the property is made as a yes or no',
         'adev->mode_info.dvbridge_dv_unread_property = drm_property_create_bool(adev_to_drm(adev), '
         'DRM_MODE_PROP_ATOMIC, "DVBRIDGE_DV_UNREAD_LAB");' in flat(t[MODE]))
    init = func(t, CONN, 'amdgpu_dm_connector_init_helper')
    rule('amdgpu: it is off, on the connectors that have the tunnel',
         re.search(r'amdgpu_dm_dvbridge_reviewed\(adev\)\) \{ drm_object_attach_property\(&aconnector->base\.base, '
                   r'adev->mode_info\.dvbridge_dv_standard_property, 0\); if \(adev->mode_info\.'
                   r'dvbridge_dv_unread_property\) drm_object_attach_property\(&aconnector->base\.base, '
                   r'adev->mode_info\.dvbridge_dv_unread_property, 0\);', init))
    rule('amdgpu: only 0 and 1, only where the tunnel goes, and not with the tunnel turned off',
         'property == adev->mode_info.dvbridge_dv_unread_property) { '
         'if (val > 1 || !amdgpu_dm_dvbridge_connector(connector)) return -EINVAL; '
         'if (val && !amdgpu_dm_dvbridge) return -EOPNOTSUPP; dm_new_state->dvbridge_dv_unread = val; ret = 0; }'
         in func(t, CONN, 'amdgpu_dm_connector_atomic_set_property'))
    rule('amdgpu: what was set is read back',
         'dvbridge_dv_unread_property) { *val = dm_state->dvbridge_dv_unread; ret = 0; }'
         in func(t, CONN, 'amdgpu_dm_connector_atomic_get_property'))
    rule('amdgpu: the console drops it',
         's->dvbridge_dv_unread = false;' in func(t, CONN, 'amdgpu_dm_connector_client_restore'))
    check = func(t, CONN, 'amdgpu_dm_connector_atomic_check')
    rule('amdgpu: a connector that is turned off drops it',
         re.search(r'if \(!crtc\) \{[^}]*dm_new_con_state->dvbridge_dv_unread = false;[^}]*return 0; \}', check))
    rule('amdgpu: a change of it with the tunnel on makes the stream again',
         re.search(r'\(%s\)(?:(?!\{ ).)*\) \{ new_crtc_state = drm_atomic_get_crtc_state\(state, crtc\); '
                   r'if \(IS_ERR\(new_crtc_state\)\) return PTR_ERR\(new_crtc_state\); '
                   r'new_crtc_state->mode_changed = true; \}' % re.escape(CHANGED[CONN]), check))
    fill = func(t, CONN, 'amdgpu_dm_dvbridge_fill_stream')
    rule('amdgpu: the tunnel asks the trial\'s rule of the display only in the trial',
         '} else if (hdmi14b ? low_latency || !drm_dvbridge_sink_takes_hdmi14b(&sink) : '
         'unread ? !drm_dvbridge_sink_takes_unread(&sink, low_latency) : !drm_dvbridge_sink_takes(&sink, low_latency)) '
         'return -EOPNOTSUPP;' in fill)
    combined = fill.find('if (unread && (hdmi14b || hdr10t || dc_is_dp_signal(stream->signal))) return -EINVAL;')
    rule('amdgpu: with it, a converter, HDMI 1.4b and HDR over the tunnel are refused, before any packet',
         0 < combined < fill.find('drm_hdmi_avi_infoframe_from_display_mode('))
    rule('amdgpu: a mode above 2160p30 asks the Dolby block, which says nothing of it in the trial',
         'if (!hdr10t && !(hdmi14b ? sink.hdmi14b_p60 : sink.p60) && drm_dvbridge_vic_needs_p60(vic)) return -EINVAL;'
         in fill)
    rule('amdgpu: the display alone decides with it: no InfoFrame and no other code reads it',
         len(re.findall(r'\bunread\b', fill)) == 3 and flat(t[CONN]).count('sink_takes_unread(') == 1
         and flat(t[CONN]).count(OLD + 'dvbridge_dv_unread') == 1)
    why = func(t, REFUSED, 'amdgpu_dm_dvbridge_refused_stream')
    rule('amdgpu: the kernel log says why, and is told that it was a trial',
         'drm_dvbridge_sink_takes_unread_why(&sink, low_latency)' in why
         and 'dm_new_conn_state->dvbridge_hdr10t, dm_new_conn_state->dvbridge_dv_unread);' in flat(t[AMD]))
    rule('amdgpu: it names the limit of 2160p30 only for a display whose block does not give 2160p60',
         '} else if (unread) { if (!sink.p60 && drm_dvbridge_vic_needs_p60(vic)) {' in why)
    return out


# (name, file, text, what it becomes)
MUTANTS = (
    ('version-2-too', RULE, 'data[4] >> 5 > 2)', 'data[4] >> 5 >= 2)'),
    ('version-4-on', RULE, 'data[4] >> 5 > 2)', 'data[4] >> 5 > 3)'),
    ('long-ones-only', RULE, 'if (past_version0 && len >= 5 &&', 'if (past_version0 && len >= 11 &&'),
    ('byte-past-the-block', RULE, 'if (past_version0 && len >= 5 &&', 'if (past_version0 && len >= 4 &&'),
    ('in-the-first-walk', RULE, 'if (past_version0 && len >= 5 && data[4] >> 5 > 2)', 'if (len >= 5 && data[4] >> 5 > 2)'),
    ('short-ones-not-walked', RULE, 'if (sink->result == DRM_DVBRIDGE_EDID_SHORT || sink->result == DRM_DVBRIDGE_EDID_VERSION)',
     'if (sink->result == DRM_DVBRIDGE_EDID_VERSION)'),
    ('with-another-block', RULE, 'sink->unread = past.result == DRM_DVBRIDGE_EDID_TAKEN && past.unread;',
     'sink->unread = past.unread;'),
    ('qs-of-the-first-walk', RULE, 'sink->unread_qs = past.qs;', 'sink->unread_qs = sink->qs;'),
    ('without-qs', RULE, 'return sink->unread && (low_latency || sink->unread_qs);', 'return sink->unread;'),
    # (3.1: Standard on a display of Low-Latency only)
    ('standard-without-qs', RULE, '\t\treturn sink->qs;\n', '\t\treturn true;\n'),
    ('standard-never-tried', RULE, 'if (!low_latency && drm_dvbridge_sink_low_latency_alone(sink))', 'if (0)'),
    ('low-latency-tried-there', RULE, 'if (!low_latency && drm_dvbridge_sink_low_latency_alone(sink))',
     'if (drm_dvbridge_sink_low_latency_alone(sink))'),
    ('standard-tried-where-it-is', RULE, 'sink->low_latency && !sink->standard;', 'sink->low_latency;'),
    ('version-1-too', RULE, 'sink->result == DRM_DVBRIDGE_EDID_TAKEN && sink->version == 2 &&\n\t       sink->low_latency && !sink->standard;',
     'sink->result == DRM_DVBRIDGE_EDID_TAKEN && !sink->standard;'),
    ('standard-without-the-trial', RULE, 'return low_latency ? sink->low_latency : sink->standard && sink->qs;',
     'return low_latency ? sink->low_latency : (sink->standard || sink->low_latency) && sink->qs;'),
    ('standard-refused-without-a-reason', RULE, '(alone ? sink->qs : sink->unread_qs)', '(alone || sink->unread_qs)'),
    ('standard-reason-of-another', RULE, 'if (!sink->unread && !alone)', 'if (!sink->unread)'),
    ('amd-limit-of-the-other', REFUSED, 'if (!sink.p60 && drm_dvbridge_vic_needs_p60(vic)) {\n\t\t\tbits |= REFUSED(EDID_2160P30);\n'
     '\t\t\tlen += scnprintf(detail + len, sizeof(detail) - len,\n\t\t\t\t\t "%sthe trial', 'if (drm_dvbridge_vic_needs_p60(vic)) {\n'
     '\t\t\tbits |= REFUSED(EDID_2160P30);\n\t\t\tlen += scnprintf(detail + len, sizeof(detail) - len,\n\t\t\t\t\t "%sthe trial'),
    ('low-latency-with-qs', RULE, 'return sink->unread && (low_latency || sink->unread_qs);',
     'return sink->unread && sink->unread_qs;'),
    ('low-latency-refused-without-a-reason', RULE, 'return low_latency || (alone ? sink->qs : sink->unread_qs) ? NULL :',
     'return (alone ? sink->qs : sink->unread_qs) ? NULL :'),
    ('left-as-it-was', RULE, '\tsink->unread = false;\n\tsink->unread_qs = false;\n', ''),
    ('i915-on-by-default', HDMI, 'connector->dv_lab_unread_property, 0);', 'connector->dv_lab_unread_property, 1);'),
    ('i915-any-connector', ATOMIC, '''		if (val > 1 || connector->connector_type != DRM_MODE_CONNECTOR_HDMIA)
			return -EINVAL;
		if (val && !display->params.enable_dv_lab)
			return -EOPNOTSUPP;
		intel_conn_state->dv_lab_unread = val;''', '''		if (val && !display->params.enable_dv_lab)
			return -EOPNOTSUPP;
		intel_conn_state->dv_lab_unread = val;'''),
    ('i915-not-read-back', ATOMIC, '*val = intel_conn_state->dv_lab_unread;', '*val = 0;'),
    ('i915-kept-by-the-console', ATOMIC, '\ts->dv_lab_unread = false;\n', ''),
    ('i915-kept-when-off', ATOMIC, '\t\tnew_conn_state->dv_lab_unread = false;\n', ''),
    ('i915-change-not-seen', ATOMIC, 'new_conn_state->dv_lab_unread != old_conn_state->dv_lab_unread', 'false'),
    ('i915-every-display', HDMI, 'unread ? drm_dvbridge_sink_takes_unread(sink, low_latency) :', 'unread ? true :'),
    ('i915-without-asking', HDMI, 'unread ? drm_dvbridge_sink_takes_unread(sink, low_latency) :\n\t\t\t\t\t drm_dvbridge_sink_takes(sink, low_latency)',
     'drm_dvbridge_sink_takes_unread(sink, low_latency) || drm_dvbridge_sink_takes(sink, low_latency)'),
    ('i915-with-hdmi14b', HDMI, 'if (unread && (hdmi14b || hdr10t))', 'if (unread && hdr10t)'),
    ('i915-low-latency-asks-qs', HDMI, 'unread ? drm_dvbridge_sink_takes_unread(sink, low_latency) :',
     'unread ? drm_dvbridge_sink_takes_unread(sink, false) :'),
    ('amd-on-by-default', CONN, 'adev->mode_info.dvbridge_dv_unread_property, 0);', 'adev->mode_info.dvbridge_dv_unread_property, 1);'),
    ('amd-tunnel-off', CONN, '''		if (val && !amdgpu_dm_dvbridge)
			return -EOPNOTSUPP;
		dm_new_state->dvbridge_dv_unread = val;''', '''		dm_new_state->dvbridge_dv_unread = val;'''),
    ('amd-not-read-back', CONN, '*val = dm_state->dvbridge_dv_unread;', '*val = 0;'),
    ('amd-kept-by-the-console', CONN, '\ts->dvbridge_dv_unread = false;\n', ''),
    ('amd-kept-when-off', CONN, '\t\tdm_new_con_state->dvbridge_dv_unread = false;\n', ''),
    ('amd-change-not-seen', CONN, 'dm_new_con_state->dvbridge_dv_unread != dm_old_con_state->dvbridge_dv_unread', 'false'),
    ('amd-every-display', CONN, 'unread ? !drm_dvbridge_sink_takes_unread(&sink, low_latency) :', 'unread ? false :'),
    ('amd-low-latency-asks-qs', CONN, 'unread ? !drm_dvbridge_sink_takes_unread(&sink, low_latency) :',
     'unread ? !drm_dvbridge_sink_takes_unread(&sink, false) :'),
    ('amd-through-a-converter', CONN, 'if (unread && (hdmi14b || hdr10t || dc_is_dp_signal(stream->signal)))',
     'if (unread && (hdmi14b || hdr10t))'),
    ('amd-reason-not-told', AMD, 'dm_new_conn_state->dvbridge_dv_unread);', 'false);'),
)


def built(root, tmp, name, new):
    d = os.path.join(tmp, name)
    os.makedirs(os.path.join(d, 'linux'))
    open(os.path.join(d, 'linux/types.h'), 'w').close()
    with open(os.path.join(d, 'drm_dvbridge.h'), 'w', encoding='utf-8') as f:
        f.write(root)
    r = subprocess.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-DWITH_UNREAD=%d' % new, '-I', d, '-o', os.path.join(d, 't'), os.path.join(HERE, 'dv_unread_test.c')],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        sys.exit('NOT BUILT (%s): %s' % (name, r.stdout.decode(errors='replace')[:3000]))
    r = subprocess.run([os.path.join(d, 't')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    out = r.stdout.decode(errors='replace').strip().split('\n')
    last = re.match(r'^checks (\d+) failed (\d+)$', out[-1])
    if not last:
        print('\n'.join(out[-30:]))
        sys.exit('NO VERDICT (%s), exit %d' % (name, r.returncode))
    print('\n'.join(x for x in out[:-1] if not x.startswith('= ')))
    return [x for x in out if x.startswith('= ')], int(last.group(1)), int(last.group(2))


def check(src, mutant):
    def read(root):
        return {f: open(os.path.join(root, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
    texts = read(src)
    if mutant:
        m = [x for x in MUTANTS if x[0] == mutant]
        if len(m) != 1 or texts[m[0][1]].count(m[0][2]) != 1:
            print('MUTANT %s cannot be made' % mutant)
            sys.exit(2)
        texts[m[0][1]] = texts[m[0][1]].replace(m[0][2], m[0][3])
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        before, _, _ = built(read(os.path.join(src, 'before'))[RULE], tmp, 'before', 0)
        after, checks, failed = built(texts[RULE], tmp, 'new', 1)
    checks += 1
    if len(before) != 200 or before != after:
        failed += 1
        print('FAILED without the trial the answers to the EDIDs are not those of before')
    else:
        print('without the trial: the same answers as before to 200000 EDIDs')
    for what, good in rules(texts):
        checks += 1
        if not good:
            failed += 1
            print('FAILED ' + what)
    print('dv unread: %d checks, %d failed' % (checks, failed))
    sys.exit(1 if failed else 0)


if len(sys.argv) >= 3 and sys.argv[1] == 'patch':
    recipe.patch(sys.argv[2], FILES, MADE, 'try the tunnel on a display')
elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
    check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
    print('\n'.join(m[0] for m in MUTANTS))
else:
    sys.exit(__doc__)
