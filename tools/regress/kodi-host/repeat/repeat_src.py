#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""repeat_src.py <kodi tree>: where CLinuxRendererGLES copies a picture of the two passes shown again with nothing
changed (RepeatedPictureGLES.h, which repeat_gl_test.cpp checks on the software GPU), checked in the source: each
picture it is given counts anew; only the two passes (RQ_MULTIPASS) of a whole picture, in 2D, opaque, into the window,
on OpenGL ES 3, with nothing to load first, at the place of the second pass with the viewport and the scissor box that
the first pass leaves, and with all that it is drawn with in the key; copied only where the first pass's framebuffer
still has the picture, and then with the state that the two passes leave; kept after the GPU time of the chroma is
measured, and neither that time nor the refreshes of the chroma's step-down counted for a copy; forgotten where the
buffers, the scaler, the shaders or the renderer are set up again; said once in kodi.log. One line per check,
"ok: <check>" or "FAIL: <check>: <why>", then ALL PASSED or FAILED (n). Each mutant of mutants.py that names this check
takes one rule out, and the check of that rule must fail."""
import re
import sys

K = sys.argv[1]
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


def read(rel):
    # (without the comments: what is checked is code)
    return re.sub(r'//[^\n]*', '', open('%s/%s' % (K, rel), encoding='utf-8').read())


def body(text, head):
    """the body of the function whose definition starts with head: from its { to the } that closes it"""
    i = text.find(head)
    if i < 0:
        return ''
    i = text.index('{', i)
    depth = 0
    for j in range(i, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    return ''


D = 'xbmc/cores/VideoPlayer/VideoRenderers/'
cpp = read(D + 'LinuxRendererGLES.cpp')
hdr = read(D + 'LinuxRendererGLES.h')
render = body(cpp, 'bool CLinuxRendererGLES::Render(unsigned int flags, int index)')
key = body(cpp, 'bool CLinuxRendererGLES::RepeatKeyOf(int index, KODI::REPEAT::RepeatKey& key)')

check('header-built', re.search(r'list\(APPEND HEADERS LinuxRendererGLES\.h\s+OverlayRendererGLES\.cpp\s+'
                                r'RepeatedPictureGLES\.h\s', read(D + 'CMakeLists.txt')) is not None,
      'RepeatedPictureGLES.h is not among the headers of the GLES renderer')
check('members', '#include "RepeatedPictureGLES.h"' in hdr and 'uint64_t repeatSerial{0};' in hdr and
      all(m in hdr for m in ('KODI::REPEAT::CRepeatCadence m_repeatCadence;',
                             'KODI::REPEAT::CRepeatCopyGLES m_repeatCopy;', 'CVideoSettings m_repeatSettings;',
                             'uint64_t m_repeatFboPicture{0};')),
      'the renderer has not the copy, its cadence, its settings or the picture of the first pass')

# each picture given counts anew, never 0
add = body(cpp, 'void CLinuxRendererGLES::AddVideoPicture(const VideoPicture &picture, int index)')
check('each-picture-counts', 'buf.repeatSerial = ++m_repeatSerials;' in add,
      'AddVideoPicture() does not count the picture')

# the showing: only the two passes, copied where the first pass's framebuffer has the picture
check('only-two-passes', 'const bool repeatable = m_renderQuality == RQ_MULTIPASS && RepeatKeyOf(index, repeatKey);'
      in render, 'a showing other than the two passes may be copied')
check('first-pass-has-the-picture',
      re.search(r'const bool repeated =\s+repeatable && m_repeatFboPicture == repeatKey\.picture && '
                r'm_repeatCopy\.Restore\(repeatKey\);', render) is not None and
      re.search(r'RenderToFBO\(index, m_currentField\);\s+RenderFromFBO\(\);\s+VerifyGLState\(\);\s+'
                r'm_repeatFboPicture = repeatable \? repeatKey\.picture : 0;', render) is not None,
      'copied where the first pass\'s framebuffer may have another picture (CaptureVideoOwnSize() reads it)')
multi = render[render.find('case RQ_MULTIPASS:'):]
check('copied-state-as-drawn',
      re.match(r'case RQ_MULTIPASS:\s+\{\s+if \(repeated\)\s+\{\s+glActiveTexture\(GL_TEXTURE0\);\s+'
               r'glBindTexture\(GL_TEXTURE_2D, 0\);\s+glUseProgram\(0\);\s+break;\s+\}\s+RenderToFBO', multi)
      is not None,
      'a copy does not leave the state that the two passes leave, or the passes are drawn after it')
timer = render.find('ChromaTimerMark(false);')
kept = re.search(r'if \(repeatable && !repeated\)\s+\{\s+if \(repeatKeep\)\s+m_repeatCopy\.Keep\(repeatKey\);\s+'
                 r'else\s+m_repeatCopy\.Drop\(\);\s+\}', render)
check('kept-after-the-chroma-timer', timer >= 0 and kept is not None and kept.start() > timer and
      render.count('m_repeatCopy.Keep(') == 1,
      'what a showing drew is not kept once, after the GPU time of its chroma is measured')
check('chroma-not-of-a-copy', 'bool chromaTimed = !repeated && m_currentField == FIELD_FULL' in render and
      'const bool extras = m_extrasIn && !repeated && m_extras.Any();' in render and
      'chromaTimed = extras ? extrasNew && m_extras.Timing() : chromaTimed;' in render,
      'the GPU time of a copy is measured as that of the chroma')
check('refreshes-not-of-a-copy',
      re.search(r'if \(extras \? extrasNew && m_extras\.CountingRefreshes\(\)\s+: !repeated && m_currentField == '
                r'FIELD_FULL && m_chroma\.CountingRefreshes\(\)', render) is not None, 'a copy is counted as a refresh of the chroma\'s step-down')
check('told-once', re.search(r'if \(repeated && !m_repeatTold\)\s+\{\s+m_repeatTold = true;\s+CLog::Log\(LOGINFO,\s+'
                             r'"GLES: a picture shown again with nothing changed is copied from its last showing "',
                             render) is not None,
      'kodi.log does not say it once')

# the key: what can be copied
check('whole-2d-opaque', all(c in key for c in ('m_currentField != FIELD_FULL', 'buf.repeatSerial == 0',
                                                 'gfx.GetStereoMode() != RenderStereoMode::OFF',
                                                 'StereoPacking() != 0', 'glIsEnabled(GL_BLEND)',
                                                 '!m_pYUVProgShader->OK()', '!m_pVideoFilterShader')),
      'a field, a picture of 3D, a blended one or one without its shaders may be copied')
check('into-the-window', 'if (static_cast<GLuint>(draw) != KODI::RENDERING::OutputFramebuffer())\n    return false;'
      in key, 'a showing drawn elsewhere than into the window may be copied')
check('gles3', re.search(r'm_renderSystem->GetRenderVersion\(major, minor\);\s+if \(major < 3\)\s+return false;', key)
      is not None, 'copied on a context older than OpenGL ES 3 (glBlitFramebuffer())')
pending = key.find('CheckVideoParameters(index);')
check('nothing-pending', pending >= 0 and
      key.find('if (m_reloadShaders || !m_fbo.fbo.IsValid())\n    return false;') > pending,
      'copied where the first pass would load shaders or make its framebuffer first')
check('a-format-copied-exactly', re.search(r'key\.format = KODI::REPEAT::CRepeatCopyGLES::KeptFormat\(\);\s+'
                                           r'if \(key\.format == 0\)\s+return false;', key) is not None,
      'copied into a window whose format is not copied exactly')
setvp = key.find('m_renderSystem->SetViewPort(viewRect);')
check('viewport-as-the-first-pass-leaves-it', setvp >= 0 and key.find('m_renderSystem->GetViewPort(viewRect);') >= 0
      and key.find('glGetIntegerv(GL_VIEWPORT, viewport);') > setvp,
      'the place is not taken with the viewport and the scissor box that the first pass leaves')
check('placed-as-drawn',
      re.search(r'CMatrixGL::Project\(m_rotatedDestCoords\[i\]\.x, m_rotatedDestCoords\[i\]\.y, 0\.0f, '
                r'glMatrixModview\.Get\(\),\s+glMatrixProject\.Get\(\), viewport, &x\[i\], &y\[i\], &z\)', key)
      is not None and
      'if (!KODI::REPEAT::CoveredPixels(x, y, viewport, scissorOn ? scissor : nullptr, key.rect))\n    return false;'
      in key, 'the place is not that of the second pass (m_rotatedDestCoords, through the matrices it is drawn with)')
check('settings-counted', re.search(r'if \(m_videoSettings != m_repeatSettings\)\s+\{\s+'
                                    r'm_repeatSettings = m_videoSettings;\s+\+\+m_repeatSettingsChanges;\s+\}', key)
      is not None and '.Add(m_repeatSettingsChanges)' in key,
      'a change of the colour settings does not change the key')
inputs = ['.Add(m_sourceRect.x1)', '.Add(m_sourceRect.y1)', '.Add(m_sourceRect.x2)', '.Add(m_sourceRect.y2)',
          '.Add(m_sourceWidth)', '.Add(m_sourceHeight)', '.Add(m_renderOrientation)',
          '.Add(static_cast<int>(m_scalingMethod))', '.Add(m_pYUVProgShader)', '.Add(m_pVideoFilterShader)',
          '.Add(static_cast<int>(m_pYUVProgShader->ChromaFilter()))', '.Add(m_chroma.Tag())', '.Add(m_pYUVProgShader->Chroma().edges)',
          '.Add(m_bandsOn)', '.Add(m_sharpTarget)', '.Add(m_sharpTarget ? m_sharpness : 0.0f)', '.Add(m_sharpLink)',
          '.Add(m_stretch)',
          '.Add(m_fullRange)', '.Add(m_toneMap)', '.Add(m_passthroughHDR)', '.Add(m_sdrWide)',
          '.Add(static_cast<int>(m_intermediateFormat))', '.Add(m_fbo.fbo.Texture())', '.Add(m_lut3dOf)',
          '.Add(m_lut3dSig)', '.Add(m_lut3dShaders)', '.Add(m_lut3d.Valid())']
missing = [i for i in inputs if i not in key]
check('drawn-with', 'key.picture = buf.repeatSerial;' in key and not missing,
      'the key has not: %s' % ' '.join(missing) if missing else 'the key has not the picture')

# forgotten where it is set up again
flush = body(cpp, 'bool CLinuxRendererGLES::Flush(bool saveBuffers)')
check('flush-forgets', re.search(r'm_fbo\.fbo\.Cleanup\(\);\s+m_repeatCopy\.Reset\(\);\s+m_repeatCadence\.Reset\(\);',
                                 flush) is not None, 'Flush() does not forget what was kept')
vf = body(cpp, 'void CLinuxRendererGLES::UpdateVideoFilter()')
check('scaler-forgets', re.search(r'm_fbo\.fbo\.Cleanup\(\);\s+m_repeatCopy\.Reset\(\);\s+VerifyGLState\(\);', vf)
      is not None, 'a new scaler (UpdateVideoFilter()) does not forget what was kept')
ls = body(cpp, 'void CLinuxRendererGLES::LoadShaders(int field)')
check('shaders-forget', re.match(r'\{\s+m_reloadShaders = false;\s+m_repeatCopy\.Reset\(\);', ls) is not None,
      'new shaders (LoadShaders()) do not forget what was kept')
un = body(cpp, 'void CLinuxRendererGLES::UnInit()')
check('uninit-releases', re.search(r'm_fbo\.fbo\.Cleanup\(\);\s+m_repeatCopy\.Release\(\);\s+m_repeatCopy\.Reset\(\);'
                                   r'\s+m_repeatCadence\.Reset\(\);', un) is not None,
      'UnInit() does not delete the copy')

if fails:
    print('FAILED (%d)' % fails)
else:
    print('ALL PASSED')
