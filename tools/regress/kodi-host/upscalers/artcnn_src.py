#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# artcnn_src.py <Kodi tree>: the upscaler ArtCNN C4F16 (2.0), in the source. The file ArtCNN publishes is the one of
# its tag v1.6.2 (by its SHA256); the tool of tools/dvbridge/artcnn makes from it, again, the shader that Kodi carries,
# byte for byte, and SOURCES.md gives the SHA256 of both; the tool stops on an original with a line of a form it does
# not know, and a weight changed in the original changes what it makes (both checked here on copies); every pass of the
# shader has the condition of the original, which UpscalerChoice.h's ShadersRun() follows (1.3 times); the value 6 is
# ArtCNN in UpscalerChoice.h and in the bridge (its name and its file), and the settings offer it in the setting for
# animation alone (not by size, nor by rate), by a label with its Spanish in Estuary. Prints FAIL lines and ARTCNN-SRC PASSED or FAILED (n) last.
import hashlib
import os
import re
import subprocess
import sys
import tempfile

K = sys.argv[1]
ORIGINAL_SHA256 = '03d0b3d31cb82c898a94a46663021a3e8f02c5a21d69c5cfdf0208de4bfd453e'  # GLSL/ArtCNN_C4F16.glsl of v1.6.2
LICENSE_SHA256 = '285055c4b8b8bcb891685ca9cc6047baf25a8c1cf56e8ab2cbcdecaea0437c0b'  # LICENSE of v1.6.2
TOOL = os.path.join(K, 'tools/dvbridge/artcnn/artcnn_fragment.py')
ORIGINAL = os.path.join(K, 'tools/dvbridge/artcnn/ArtCNN_C4F16.glsl')
SHIPPED = os.path.join(K, 'system/hades/upscalers/ArtCNN_C4F16.glsl')
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel, binary=False):
    p = os.path.join(K, rel)
    if not os.path.isfile(p):
        return b'' if binary else ''
    return open(p, 'rb').read() if binary else open(p, encoding='utf-8').read()


def make(original, out):
    # the tool, run as Kodi's tree has it, on a copy of the original (relative paths, as SOURCES.md says it is run)
    d = os.path.dirname(out)
    with open(os.path.join(d, 'ArtCNN_C4F16.glsl'), 'wb') as f:
        f.write(original)
    p = subprocess.run([sys.executable, '-I', TOOL, 'ArtCNN_C4F16.glsl', os.path.basename(out), 'a16'], cwd=d,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode, open(out, 'rb').read() if os.path.isfile(out) else b''


original = read('tools/dvbridge/artcnn/ArtCNN_C4F16.glsl', True)
shipped = read('system/hades/upscalers/ArtCNN_C4F16.glsl', True)
need(hashlib.sha256(original).hexdigest() == ORIGINAL_SHA256,
     'the original is GLSL/ArtCNN_C4F16.glsl of ArtCNN v1.6.2 (SHA256 %s...)' % ORIGINAL_SHA256[:12])
need(hashlib.sha256(read('system/hades/upscalers/LICENSE-MIT-ArtCNN.txt', True)).hexdigest() == LICENSE_SHA256,
     "LICENSE-MIT-ArtCNN.txt is ArtCNN's LICENSE of v1.6.2")

with tempfile.TemporaryDirectory() as tmp:
    rc, made = make(original, os.path.join(tmp, 'out.glsl'))
    need(rc == 0 and made == shipped and len(shipped) > 0,
         'the tool makes the shipped shader again from the original, byte for byte (%d bytes)' % len(shipped))
    # the other direction of that comparison: one weight of the original changed (its first term) changes what it makes
    m = re.search(rb'(result0 \+= M4\()(-?\d+\.\d+)', original)
    other = original[:m.start(2)] + (b'0.5' if m.group(2) != b'0.5' else b'0.25') + original[m.end(2):] if m else b''
    rc2, made2 = make(other, os.path.join(tmp, 'out2.glsl'))
    need(bool(m) and rc2 == 0 and made2 != made, 'a weight changed in the original changes the shader the tool makes')
    # and a line of a form it does not know stops it, with nothing written
    bad = re.sub(rb'(\n[ \t]*result0 \+= [^\n]*;)', rb'\1\n    result0 *= V4(2.0);', original, count=1)
    rc3, made3 = make(bad, os.path.join(tmp, 'out3.glsl'))
    need(bad != original and rc3 != 0 and not made3, 'the tool stops on a line of a form it does not know')

text = shipped.decode('utf-8', 'replace')
when_orig = re.findall(r'(?m)^//!WHEN (.*)$', original.decode('utf-8', 'replace'))
when_ship = re.findall(r'(?m)^//!WHEN (.*)$', text)
hooks = re.findall(r'(?m)^//!HOOK (.*)$', text)
need(len(when_ship) == len(hooks) == 26 and set(hooks) == {'LUMA'} and len(set(when_orig)) == 1 and
     set(when_ship) == set(when_orig), 'the 26 passes of the shader hook the luma, each with the condition of the original')
need(when_orig[:1] == ['OUTPUT.w LUMA.w / 1.3 > OUTPUT.h LUMA.h / 1.3 > *'],
     'the condition of the original: drawn more than 1.3 times its size in width and in height')
need(text.startswith('// MIT License\n') and 'Permission is hereby granted, free of charge' in text,
     'the shader keeps the MIT notice of the original at its head')

uc = read('xbmc/cores/VideoPlayer/VideoRenderers/UpscalerChoice.h')
run = re.search(r'inline bool ShadersRun\(.*?\n}\n', uc, re.S)
cases = re.findall(r'((?:    case \w+:\n)+)      return ([^;]*);', run.group(0)) if run else []
artcnn = [ret for labels, ret in cases if re.search(r'case ARTCNN:', labels)]
need(re.search(r'(?m)^constexpr int ARTCNN = 6;', uc) is not None, 'UpscalerChoice.h: ArtCNN is the value 6')
need(artcnn == ['dstWidth / width > 1.3f && dstHeight / height > 1.3f'],
     "ShadersRun() asks for ArtCNN what its condition says (more than 1.3 times, in width and in height)")

h = read('tools/dvbridge/dvbridge_upscale.h')
c = read('tools/dvbridge/dvbridge_upscale.c')
need(re.search(r'DVBRIDGE_UPSCALE_ARTCNN = 6,', h) is not None and
     re.search(r'static const char \*const FILES_ARTCNN\[\] = \{"ArtCNN_C4F16\.glsl", NULL\};', c) is not None and
     re.search(r'case DVBRIDGE_UPSCALE_ARTCNN: return FILES_ARTCNN;', c) is not None and
     re.search(r'case DVBRIDGE_UPSCALE_ARTCNN: return "ArtCNN C4F16";', c) is not None,
     'the bridge: the value 6 is ArtCNN, with its name and the file ArtCNN_C4F16.glsl')

st = read('system/settings/settings.xml')
offered = {}
for sid in ('videoplayer.hadesupscalerhd', 'videoplayer.hadesupscalersd', 'videoplayer.hadesupscalerfast',
            'videoplayer.hadesupscaleranime'):
    m = re.search(r'<setting id="%s".*?</setting>' % re.escape(sid), st, re.S)
    offered[sid] = re.findall(r'<option label="(\d+)">6</option>', m.group(0)) if m else None
need(offered == {'videoplayer.hadesupscalerhd': [], 'videoplayer.hadesupscalersd': [], 'videoplayer.hadesupscalerfast': [],
                 'videoplayer.hadesupscaleranime': ['60000']},
     'the settings offer ArtCNN (6, label 60000) in the setting for animation alone: %s' % offered)
vs = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
need(re.search(r'  if \(from == U::From::ANIME\)\n  \{\n    values\.push_back\(U::ARTCNN\);\n', vs) is not None and
     vs.count('U::ARTCNN') == 2 and 'case U::ARTCNN:\n      return CGUIUtils::GetHadesString(60000, 60000);' in vs,
     'the list of the player information offers ArtCNN for animation alone, by its name')
es = read('addons/skin.estuary/language/resource.language.es_es/strings.po')
need(re.search(r'msgctxt "#60000"\nmsgid "ArtCNN \(animation\)"\nmsgstr "ArtCNN \(animación\)"', es) is not None,
     'the value has its Spanish in Estuary')

src = read('system/hades/upscalers/SOURCES.md')
need(hashlib.sha256(shipped).hexdigest() in src and ORIGINAL_SHA256 in src and 'f606e1f0ba7e6f0ab55049f33dac4d854819b00b' in src,
     'SOURCES.md gives the SHA256 of the shader and of its original, and the commit of v1.6.2')

print('ARTCNN-SRC PASSED' if not fails else 'ARTCNN-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
