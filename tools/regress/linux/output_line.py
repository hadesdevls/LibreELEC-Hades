#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""hades_output, what a CRTC of i915, xe or amdgpu sends now in one line of debugfs (linux-9855 to 9857); see
run-linux.sh.

output_line.py patch <source>             what the patches of the recipe in $RG_TREE change in the files below, in the
                                          order of scripts/unpack, with -F0
output_line.py check <source> [<mutant>]  output_line_test.c with the functions of both drivers cut out of them, then the
                                          RULES on the sources. <mutant>: one of MUTANTS made first (status 2 where its
                                          text is not there exactly once)
output_line.py mutants                    their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dp_hdr10plus as recipe  # noqa: E402

LINE = 'include/drm/drm_dvbridge_output.h'
I915 = 'drivers/gpu/drm/i915/display/intel_display_debugfs.c'
AMD = 'drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_debugfs.c'
SLOT = 'drivers/gpu/drm/i915/display/intel_hdmi_gmp_hdr.h'
FILES = (LINE, I915, AMD, SLOT)
MADE = 'static inline int drm_dvbridge_output_line('


def flat(text):
    """A source without its comments, every run of blanks one space"""
    return re.sub(r'\s+', ' ', re.sub(r'/\*.*?\*/', ' ', text, flags=re.S))


def rules(t):
    """(what is asked of the drivers, whether they do it)"""
    out = []
    for driver, f, made in (('i915', I915, 'intel_crtc_debugfs_add'), ('amdgpu', AMD, 'crtc_debugfs_init')):
        body, text = flat(recipe.func(t[f], made)), flat(t[f])
        show = flat(recipe.func(t[f], 'hades_output_show'))
        out += [
            ('%s: the file is made once for each CRTC, by its name, and nobody can write it' % driver,
             len(re.findall(r'debugfs_create_file\(DRM_DVBRIDGE_OUTPUT_FILE, 0444, [^;]*&hades_output_fops\);', body)) == 1
             and text.count('hades_output_fops') == 1 and text.count('DEFINE_SHOW_ATTRIBUTE(hades_output);') == 1),
            ('%s: it asks for no lock that is held while an EDID is read' % driver, 'mode_config.mutex' not in show),
            ('%s: no other code calls it: it costs nothing until it is read' % driver,
             text.count('hades_output_show(') == 1 and text.count('drm_dvbridge_output_line(') == 1),
            ('%s: the lock is waited for so that a signal ends it' % driver,
             show.count('drm_modeset_lock_single_interruptible(') == 1 and 'drm_modeset_lock(' not in show),
        ]
    out.append(('the name of the file', '#define DRM_DVBRIDGE_OUTPUT_FILE "hades_output"' in t[LINE]))
    return out


# (name, file, text, what it becomes)
MUTANTS = (
    ('dolby-without-its-signal', LINE, '(oui == 0x00d046 && (payload[3] & 2))', '(oui == 0x00d046)'),
    ('hdmi14b-of-any-length', LINE, '(oui == 0x000c03 && size == 24)', '(oui == 0x000c03)'),
    ('hdr10plus-without-pq', LINE, 'case 0:\n\t\treturn "sdr";', 'case 0:\n\t\treturn o->hdr10plus ? "hdr10plus" : "sdr";'),
    ('hlg-as-pq', LINE, '\tcase 3:\n\t\treturn "hlg";', '\tcase 3:\n\t\treturn "pq";'),
    ('422-and-444-crossed', LINE, '''	case 1:
		return drm_dvbridge_output_format_name(DRM_DVBRIDGE_OUTPUT_YCBCR422);
	case 2:
		return drm_dvbridge_output_format_name(DRM_DVBRIDGE_OUTPUT_YCBCR444);''', '''	case 1:
		return drm_dvbridge_output_format_name(DRM_DVBRIDGE_OUTPUT_YCBCR444);
	case 2:
		return drm_dvbridge_output_format_name(DRM_DVBRIDGE_OUTPUT_YCBCR422);'''),
    ('range-of-rgb-for-ycbcr', LINE, '\tif (avi[0] >> 5) {\n', '\tif (0) {\n'),
    ('p3-without-its-byte', LINE, '\tif (size < 14)\n\t\treturn "additional";\n', ''),
    ('i915-packets-that-are-off', I915, '''	if (!(crtc_state->infoframes.enable & intel_hdmi_infoframe_enable(type)) ||
	    frame->any.type != type)
		return NULL;
	*len''', '''	*len'''),
    ('i915-hdr-metadata-as-the-vendor-packet', I915, ' ||\n\t    frame->any.type != type)', ')'),
    ('i915-vendor-under-hdr10plus', I915, 'if (intel_hdr10plus_active(crtc_state->infoframes.hdr10plus)) {\n\t\tdrm_dvbridge_output_packet',
     'if (0) {\n\t\tdrm_dvbridge_output_packet'),
    ('i915-hdr-of-its-own-dip-alone', I915, '''	const u32 slots = intel_hdmi_infoframe_enable(HDMI_PACKET_TYPE_GAMUT_METADATA) |
			  intel_hdmi_infoframe_enable(intel_hdmi_drm_dip_type(crtc_state->hdmi_drm_dip));''',
     '''	const u32 slots = intel_hdmi_infoframe_enable(HDMI_INFOFRAME_TYPE_DRM);'''),
    ('i915-hdr-not-of-the-slot-chosen', I915, 'intel_hdmi_drm_dip_type(crtc_state->hdmi_drm_dip)', 'HDMI_INFOFRAME_TYPE_DRM'),
    ('i915-ycbcr-in-full-range', I915, 'format != DRM_DVBRIDGE_OUTPUT_RGB ||\n', 'false ||\n'),
    ('i915-vsc-for-psr', I915, ' &&\n\t    crtc_state->infoframes.vsc.revision >= 5)', ')'),
    ('i915-bits-of-the-pixel', I915, 'crtc_state->pipe_bpp / 3,\n\t\t\t\t format', 'crtc_state->pipe_bpp,\n\t\t\t\t format'),
    ('i915-lock-kept-when-off', I915, '\t\tret = -ENODEV;\n\t\tgoto unlock;', '\t\treturn -ENODEV;'),
    ('i915-anyone-writes', I915, 'debugfs_create_file(DRM_DVBRIDGE_OUTPUT_FILE, 0444,', 'debugfs_create_file(DRM_DVBRIDGE_OUTPUT_FILE, 0644,'),
    ('amd-packets-that-are-off', AMD, '\tif (!packet->valid)\n\t\treturn;\n\tif (packet->hb0 >= 0x80)', '\tif (packet->hb0 >= 0x80)'),
    ('amd-checksum-as-payload', AMD, 'packet->hb0, &packet->sb[1],', 'packet->hb0, &packet->sb[0],'),
    ('amd-sdp-version-as-payload', AMD, 'packet->hb1, &packet->sb[2],', 'packet->hb1, &packet->sb[1],'),
    ('amd-by-the-slot', AMD, '''		hades_output_packet(&output, &info->hdrsmd);''', '''		if (info->hdrsmd.valid)
			output.eotf = info->hdrsmd.hb0 ? info->hdrsmd.sb[1] : info->hdrsmd.sb[2];'''),
    ('amd-first-pipe', AMD, 'if (pipe->stream == stream && !pipe->top_pipe && !pipe->prev_odm_pipe) {', 'if (pipe->stream) {'),
    ('amd-any-pipe-of-the-stream', AMD, 'pipe->stream == stream && !pipe->top_pipe && !pipe->prev_odm_pipe', 'pipe->stream == stream'),
    ('amd-limited-as-full', AMD, '\tcase COLOR_SPACE_SRGB_LIMITED:\n\tcase COLOR_SPACE_2020_RGB_LIMITEDRANGE:\n', ''),
    ('amd-ycbcr-in-full-range', AMD, '\t\tlimited = format != DRM_DVBRIDGE_OUTPUT_RGB;\n', '\t\tlimited = false;\n'),
    ('amd-dc-lock-kept', AMD, '\tmutex_unlock(&dm->dc_lock);\n\tif (!ret)\n\t\tseq_puts(m, line);', '\tif (!ret)\n\t\tseq_puts(m, line);'),
    ('amd-lock-of-the-edid', AMD, '\tret = drm_modeset_lock_single_interruptible(&crtc->mutex);\n\tif (ret)\n\t\treturn ret;\n\tif (crtc->state)',
     '\tmutex_lock(&crtc->dev->mode_config.mutex);\n\tret = drm_modeset_lock_single_interruptible(&crtc->mutex);\n\tif (ret)\n\t\treturn ret;\n\tif (crtc->state)'),
    ('amd-anyone-writes', AMD, 'debugfs_create_file(DRM_DVBRIDGE_OUTPUT_FILE, 0444,', 'debugfs_create_file(DRM_DVBRIDGE_OUTPUT_FILE, 0644,'),
)


def run(texts, tmp):
    """(checks, failed) of the test on these sources; not built: one that failed"""
    open(os.path.join(tmp, 'drm_dvbridge_output.h'), 'w', encoding='utf-8').write(texts[LINE])
    for f, name, functions in (('i915.inc', I915, ('hades_output_infoframe', 'hades_output_eotf', 'hades_output_show')),
                               ('amd.inc', AMD, ('hades_output_packet', 'hades_output_show'))):
        # (i915: and which slot of HDMI has the HDR metadata, of a header of its own)
        slot = recipe.func(texts[SLOT], 'intel_hdmi_drm_dip_type') + '\n' if name == I915 else ''
        open(os.path.join(tmp, f), 'w', encoding='utf-8').write(slot + '\n'.join(recipe.func(texts[name], x) for x in functions))
    r = subprocess.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I', tmp, '-o', os.path.join(tmp, 't'), os.path.join(HERE, 'output_line_test.c')],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print('FAILED not built: ' + r.stdout.decode(errors='replace')[:2000])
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
    texts = {f: open(os.path.join(src, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
    if mutant:
        m = [x for x in MUTANTS if x[0] == mutant]
        if len(m) != 1 or texts[m[0][1]].count(m[0][2]) != 1:
            print('MUTANT %s cannot be made' % mutant)
            sys.exit(2)
        texts[m[0][1]] = texts[m[0][1]].replace(m[0][2], m[0][3])
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        checks, failed = run(texts, tmp)
    for what, good in rules(texts):
        checks += 1
        if not good:
            failed += 1
            print('FAILED ' + what)
    print('output line: %d checks, %d failed' % (checks, failed))
    sys.exit(1 if failed else 0)


if len(sys.argv) == 3 and sys.argv[1] == 'patch':
    recipe.patch(sys.argv[2], FILES, MADE, 'make the line of the output')
elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
    check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
    print('\n'.join(m[0] for m in MUTANTS))
else:
    sys.exit(__doc__)
