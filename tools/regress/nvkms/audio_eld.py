#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""Another list of a display's sound, without a mode set (nvidia-open-kernel-modules-9101, nvidia-legacy-open-9113); see
run-nvkms.sh. Used as vendor_end.py, whose way to build nvkms-hdmi.c and its timing code it takes.
"""
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vendor_end as v  # noqa: E402

FILES = (v.HADES, v.HDMI, v.DPY)
MUTANTS = {
    'no-call': (v.DPY, '        nvHdmiDpUpdateAudioEld(pDpyEvo);\n', ''),
    # the list of every EDID that is read, the same one too
    'same-list': (v.HDMI, re.compile(r'\n            \(audio\.maxFreqSupported == pHeadState->audio\.maxFreqSupported &&.*?== 0\)\) \{', re.S),
                  '\n            FALSE) {'),
    # the driver of the audio sees no change
    'old-not-gone': (v.HDMI, re.compile(r'        RmSetELDAudioCaps\(pDispEvo,\n {26}pHeadState->pConnectorEvo,\n[^;]*?NV_ELD_PRE_MODESET\);\n'), ''),
    'old-list': (v.HDMI, '        pHeadState->audio = audio;\n', ''),
    'no-formats': (v.HDMI, ' || (audio.eld.buffer[5] >> 4) == 0 ||', ' ||'),
    'silent-head': (v.HDMI, '!pHeadState->audio.supported || !pHeadState->audio.enabled) {', '!pHeadState->audio.supported) {'),
    'another-head': (v.HDMI, 'if (pHeadState->pConnectorEvo != pDpyEvo->pConnectorEvo ||\n            !pHeadState->audio.supported',
                     'if (pHeadState->pConnectorEvo == NULL ||\n            !pHeadState->audio.supported'),
    'hub': (v.HDMI, 'if (!pDpyEvo->parsedEdid.valid || nvDpyEvoIsDPMST(pDpyEvo)) {', 'if (!pDpyEvo->parsedEdid.valid) {'),
}


def run(texts, tree, tmp):
    for f in (v.HADES, v.HDMI):
        with open(os.path.join(tmp, os.path.basename(f)), 'w', encoding='utf-8', newline='\n') as h:
            h.write(texts[f])
    exe = os.path.join(tmp, 't')
    v.cc(['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=undefined', '-Wall', '-Wextra', '-Werror',
          '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-sign-compare', '-Wno-missing-field-initializers',
          '-Wno-unused-but-set-variable', '-Wno-implicit-fallthrough', '-ffunction-sections', '-fdata-sections',
          '-fno-strict-aliasing', '-Wl,--gc-sections', '-include', os.path.join(tree, v.C + 'sdk/nvidia/inc/cpuopsys.h'),
          '-include', 'stddef.h', '-include', os.path.join(tmp, 'nvkms-hades.h')] + ['-D' + d for d in v.DEFINES] +
         ['-I' + tmp] + ['-I' + os.path.join(tree, i) for i in v.INCLUDES] +
         ['-o', exe, os.path.join(v.HERE, 'audio_eld_test.c')] + v.timing(tree))
    r = subprocess.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    out = r.stdout.decode(errors='replace')
    m = re.search(r'^(\d+) checks, (\d+) failed$', out, re.M)
    if not m or r.returncode not in (0, 1):
        print('FAILED no verdict: exit %d %s' % (r.returncode, out[-600:]))
        sys.exit(1)
    for line in dict.fromkeys(out.splitlines()):
        if line.startswith('FAIL: '):
            print('FAILED ' + line[6:])
    return int(m.group(1)), int(m.group(2))


def rules(t):
    read = v.func(t[v.DPY], 'ReadAndApplyEdidEvo')
    return [('another EDID is asked for its sound once it is the one of the display',
             re.search(r'ApplyNewEdid\([^;]*\);\n\s*(?:/\*.*?\*/\n\s*)?nvHdmiDpUpdateAudioEld\(pDpyEvo\);\n\s*\} else \{', read, re.S))]


def main():
    tree = sys.argv[2]
    if sys.argv[1] == 'mutants':
        print('\n'.join(MUTANTS))
        return 0
    texts = {f: open(os.path.join(tree, f), encoding='utf-8').read() for f in FILES}
    if len(sys.argv) > 3:
        name, old, new = MUTANTS[sys.argv[3]]
        found = len(old.findall(texts[name])) if hasattr(old, 'findall') else texts[name].count(old)
        if found != 1:
            print('mutant %s: its text is there %d times' % (sys.argv[3], found))
            return 2
        texts[name] = old.sub(new, texts[name]) if hasattr(old, 'sub') else texts[name].replace(old, new)
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        checks, failed = run(texts, tree, tmp)
    for what, ok in rules(texts):
        checks += 1
        if not ok:
            failed += 1
            print('FAILED ' + what)
    print('audio eld of %s: %d checks, %d failed' %
          ('nvidia-legacy-open' if 'nvHadesVsifIsDolby(' in texts[v.HADES] else 'nvidia-open-kernel-modules', checks, failed))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
