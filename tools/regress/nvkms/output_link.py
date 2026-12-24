#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""NV_OUTPUT_LINK of nvidia-drm, how NVKMS drives a display now, with the colorimetry, the range and the signal
(nvidia-open-kernel-modules-9096, nvidia-legacy-open-9111); see run-nvkms.sh.

output_link.py check <tree> [<mutant>]  output_link_test.c with GetHadesOutputLink() cut out of the tree, then the RULES on
                                        nvidia-drm, which says when it is asked for. <mutant>: one of MUTANTS made first
                                        (status 2 where its text is not there exactly once)
output_link.py mutants <tree>           the names of those of that driver, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HADES = 'src/nvidia-modeset/include/nvkms-hades.h'
ATTR = 'src/nvidia-modeset/src/nvkms-attributes.c'
DRM = 'kernel-open/nvidia-drm/nvidia-drm-modeset.c'
FILES = (HADES, ATTR, DRM)
INCLUDES = ('src/nvidia-modeset/interface', 'src/common/sdk/nvidia/inc', 'src/common/inc', 'kernel-open/common/inc',
            'src/common/unix/common/inc')


def func(src, name):
    m = re.findall(r'^((?:[A-Za-z_][^;(){}\n]*[\s*])%s\([^;{}]*\)\n\{\n.*?^\}\n)' % re.escape(name), src, re.M | re.S)
    if len(m) != 1:
        sys.exit('function %s: %d definitions found' % (name, len(m)))
    return m[0]


def flat(text):
    return re.sub(r'\s+', ' ', re.sub(r'/\*.*?\*/', ' ', text, flags=re.S))


def rules(t, legacy):
    text = flat(t[DRM])
    i = text.find('->getDisplayOutputLink(')
    # from the loop over the connectors of the commit to the question
    before = text[text.rfind('for_each_new_connector_in_state(', 0, i):i]
    skip = re.search(r'if \((!vsif_changed &&[^{]*)\) \{ continue; \}', before)
    skip = skip.group(1) if skip else ''
    dolby = '!nv_drm_blobs_equal(nv_old->hdmi_vsif_metadata, nv_new->hdmi_vsif_metadata)' in before
    flag = '!nv_head_state->req_config.flags.hdmiVsifMetadataChanged' in skip
    return [
        ('it is asked for in one place, after the commit', text.count('->getDisplayOutputLink(') == 1 and
         0 <= text.find('->applyModeSetConfig(') < i),
        ('not for a flip that changes nothing of it: the mode, the displays, the colorimetry, the HDR InfoFrame, the depth',
         all('!nv_head_state->req_config.flags.%sChanged' % x in skip for x in
             ('active', 'displays', 'mode', 'colorimetry', 'hdrInfoFrame', 'colorBpc'))),
        ('and for the vendor InfoFrame of Dolby Vision that comes or goes', flag if legacy else dolby),
        ('of HDR10+, for its metadata that comes or goes, not for every scene',
         '(nv_old->hdr10plus_vsif != NULL) != (nv_new->hdr10plus_vsif != NULL)' in before and
         'nv_drm_blobs_equal(nv_old->hdr10plus_vsif' not in before and 'hdr10PlusVsifChanged' not in skip and
         (legacy or not flag)),
        ('the old state of the connector is the one of this commit',
         'nv_old = to_nv_drm_connector_state_const( drm_atomic_get_old_connector_state(state, connector))' in before),
    ]


BOTH, OPEN, LEGACY = 'both', 'open', 'legacy'
# (name, driver, file, text, what it becomes)
MUTANTS = (
    ('dolby-under-hdr', BOTH, HADES, '    if (dolbyVision) {\n        signal = NV_HADES_OUTPUT_SIGNAL_DV;\n    } else if (!hdrInfoFrame ||',
     '    if (dolbyVision && !hdrInfoFrame) {\n        signal = NV_HADES_OUTPUT_SIGNAL_DV;\n    } else if (!hdrInfoFrame ||'),
    ('plus-without-hdr', BOTH, HADES, '    } else if (!hdrInfoFrame || (eotf', '    } else if ((!hdrInfoFrame && !hdr10Plus) || (eotf'),
    ('hlg-as-pq', BOTH, HADES, '        signal = NV_HADES_OUTPUT_SIGNAL_HLG;', '        signal = NV_HADES_OUTPUT_SIGNAL_PQ;'),
    ('rgb-with-a-name', BOTH, HADES, '    } else if (rgb) {\n', '    } else if (rgb && !hdTimings) {\n'),
    ('601-by-the-timings', BOTH, HADES, '    } else if (colorimetry == NVKMS_OUTPUT_COLORIMETRY_BT601) {\n', '    } else if (0) {\n'),
    ('709-by-the-timings', BOTH, HADES, '(colorimetry == NVKMS_OUTPUT_COLORIMETRY_BT709) || hdTimings', 'hdTimings'),
    ('low-latency-not-named', BOTH, HADES, 'dolbyLowLatency || (colorimetry', '(colorimetry'),
    ('hdr-that-is-going', BOTH, ATTR, '                          pHeadState->hdrInfoFrame.state ==\n                              NVKMS_HDR_INFOFRAME_STATE_ENABLED,',
     '                          pHeadState->hdrInfoFrame.state !=\n                              NVKMS_HDR_INFOFRAME_STATE_DISABLED,'),
    ('range-upside-down', BOTH, ATTR, '                              NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_LIMITED,\n                          pHeadState',
     '                              NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_FULL,\n                          pHeadState'),
    ('dolby-over-displayport', BOTH, ATTR, '    dolby = (kind != 4) &&\n', '    dolby = '),
    ('low-latency-at-any-depth', OPEN, ATTR, '                 (bpc == NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_8) &&\n', ''),
    ('low-latency-at-any-depth', LEGACY, ATTR, 'nvHadesDolbyLowLatencyAvi(\n                     &pApiHeadState->infoFrame.hdmiVsifMetadata,\n                     format == 0, bpc)',
     'nvHadesVsifIsDolbyLowLatency(\n                     &pApiHeadState->infoFrame.hdmiVsifMetadata)'),
    ('dolby-that-comes-alone', OPEN, DRM, '''                    !nv_drm_blobs_equal(nv_old->hdmi_vsif_metadata,
                                        nv_new->hdmi_vsif_metadata) ||
''', ''),
    ('dolby-that-comes-alone', LEGACY, DRM, ''' &&
                    !nv_head_state->req_config.flags.hdmiVsifMetadataChanged) {
                    continue;''', ''') {
                    continue;'''),
    ('plus-that-comes-alone', BOTH, DRM, '''(nv_old->hdr10plus_vsif != NULL) !=
                        (nv_new->hdr10plus_vsif != NULL);''', '''false;'''),
    ('plus-every-scene', BOTH, DRM, '''(nv_old->hdr10plus_vsif != NULL) !=
                        (nv_new->hdr10plus_vsif != NULL);''', '''!nv_drm_blobs_equal(nv_old->hdr10plus_vsif, nv_new->hdr10plus_vsif);'''),
    ('every-flip', BOTH, DRM, 'if (!vsif_changed &&\n                    !nv_head_state->req_config.flags.activeChanged &&',
     'if (0 && !vsif_changed &&\n                    !nv_head_state->req_config.flags.activeChanged &&'),
)


def run(texts, tree, legacy, tmp):
    """(checks, failed) of the test on these sources; not built: one that failed"""
    open(os.path.join(tmp, 'nvkms-hades.h'), 'w', encoding='utf-8').write(texts[HADES])
    open(os.path.join(tmp, 'output_link.inc'), 'w', encoding='utf-8').write(
        '\n'.join(func(texts[ATTR], x) for x in ('HadesLinkTmdsRateKHz', 'GetHadesOutputLink')))
    cmd = ['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
           '-fno-sanitize-recover=all', '-I', tmp]
    for i in INCLUDES:
        cmd += ['-I', os.path.join(tree, i)]
    if legacy:
        cmd.append('-DLEGACY')
    cmd += ['-o', os.path.join(tmp, 't'), os.path.join(HERE, 'output_link_test.c')]
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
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


def main():
    if len(sys.argv) not in (3, 4) or sys.argv[1] not in ('check', 'mutants'):
        sys.exit(__doc__)
    tree = sys.argv[2]
    texts = {f: open(os.path.join(tree, f), encoding='utf-8', errors='surrogateescape').read() for f in FILES}
    legacy = 'nvHadesVsifIsDolbyVision' in texts[HADES]
    own = [m for m in MUTANTS if m[1] in (BOTH, LEGACY if legacy else OPEN)]
    if sys.argv[1] == 'mutants':
        print('\n'.join(m[0] for m in own))
        return
    if len(sys.argv) == 4:
        m = [x for x in own if x[0] == sys.argv[3]]
        if len(m) != 1 or texts[m[0][2]].count(m[0][3]) != 1:
            print('MUTANT %s cannot be made' % sys.argv[3])
            sys.exit(2)
        texts[m[0][2]] = texts[m[0][2]].replace(m[0][3], m[0][4])
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        checks, failed = run(texts, tree, legacy, tmp)
    for what, good in rules(texts, legacy):
        checks += 1
        if not good:
            failed += 1
            print('FAILED ' + what)
    print('output link of %s: %d checks, %d failed' % ('580' if legacy else '615 and later', checks, failed))
    sys.exit(1 if failed else 0)


main()
