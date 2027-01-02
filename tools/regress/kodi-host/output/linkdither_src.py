#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# linkdither_src.py <Kodi tree>: Kodi's dither of HDR into the 8 bits that an Intel link carries of it (LinkDither.h)
# in the source, what linkdither_test.cpp cannot run. The window system decides it with each frame where the depth
# of HDR is asked, from an HDR output that the transport of native Dolby Vision does not hold and that has no Dolby
# Vision signalling, with those outputs, the HDR10 tunnel and frame packing as facts of their own, and the link as the
# kernel last described it; it alone sets what it says. The renderer takes it before each picture that it draws into
# the window, for a picture passed through as HDR, and makes its shaders again where it changes; where a second pass
# writes the picture to the window, only that pass dithers. Every dither of the renderer gets the quantiser, which is
# the scale of the pipe only for this dither, and both shaders put it in place of (1 << depth) - 1; the shader computes
# what the test runs. Prints FAIL lines and LINKDITHER-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []
G = 'xbmc/windowing/gbm/'
R = 'xbmc/cores/VideoPlayer/VideoRenderers/'


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b + 1] if b > 0 else ''


# ---- the window system
h = read(G + 'WinSystemGbmGLESContext.h')
c = read(G + 'WinSystemGbmGLESContext.cpp')
need('  bool NativeDVOutputInUse() const override { return m_outputHandover.HoldsOutput(); }\n' in h,
     'native Dolby Vision in use: the transport holds the output (Standard and Low-Latency)')
need('  bool LinkDitherTo8() const { return m_linkDither; }\n' in h, 'LinkDitherTo8() says what the decision set')
# The other arm now records startup too, but only DVBridge decides the dither.
present = body(c, 'void CWinSystemGbmGLESContext::PresentRender(')
branch = re.search(r'\n    TellWindowBuffers\(\);\n#ifdef HAVE_DVBRIDGE\n([^#]*)#else\n([^#]*)#endif\n', present)
output = branch.group(1) if branch else ''
need('    const bool hdrOut = (eotf == KODI::UTILS::Eotf::PQ || eotf == KODI::UTILS::Eotf::HLG) &&\n'
     '                        !m_outputHandover.HoldsOutput() && !m_dvSignalling;\n' in output,
     'HDR out: PQ or HLG, the transport not holding the output, no Dolby Vision signalling')
need(0 <= output.find('const bool hdrOut =') < output.find('ProbeOutputDepth();') < output.find('if (!hdrOut)') and
     re.search(r'\n    if \(!hdrOut\)\n      DeepRgbFollow\(false, "no HDR goes out"\);\n(    //[^\n]*\n)*'
               r'    LinkDitherDecide\(hdrOut\);\n\Z', output) is not None and c.count('LinkDitherDecide(') == 3 and
     '  LinkDitherDecide(true);\n' in body(c, 'bool CWinSystemGbmGLESContext::TunnelWindowBegin('),
     'decided with each frame, after the depth question, from that HDR out, and where the window over the tunnel begins '
     '(and nowhere else)')
need(branch is not None and 'RecordStartupFrame(drm, drm && drm->LastCommitRefused());' in branch.group(2) and
     'LinkDitherDecide' not in branch.group(2), 'without DVBridge the startup probe needs no dither decision')
d = body(c, 'void CWinSystemGbmGLESContext::LinkDitherDecide(bool hdrOut)')
need('  const std::string driver = m_DRM ? m_DRM->DriverName() : std::string();\n'
     '  facts.driver = driver;\n'
     '  facts.hdr = hdrOut;\n' in d, 'the facts: the driver of the device, HDR out')
need('  facts.dv = NativeDVOutputInUse() || m_dvSignalling;\n' in d,
     'the facts: native Dolby Vision, its transport or its signalling')
need('  facts.tunnel = Hdr10TunnelOwnsOutput();\n' in d, 'the facts: HDR over the tunnel')
need('  facts.framePacked = m_ownFramePacked || (mode && (mode->flags & DRM_MODE_FLAG_3D_MASK) ==\n'
     '                                                       DRM_MODE_FLAG_3D_FRAME_PACKING);\n' in d,
     'the facts: a frame-packed mode, Kodi\'s own or the mode\'s')
need('    std::unique_lock lock(m_outLinkLock);\n'
     '    linkFormat = m_outLink.format;\n'
     '    facts.linkBpc = m_outLink.bpc;\n' in d and '  facts.linkFormat = linkFormat;\n' in d,
     'the facts: the link as the kernel last described it (DVBRIDGE_LINK_FORMAT), under its lock')
need('  const LD::Why why = LD::Decide(facts);\n' in d and
     '  if (m_linkDither.exchange(why == LD::Why::USE) != (why == LD::Why::USE) && m_guiCompositing)\n' in d and
     '      gui->GetWindowManager().MarkDirty();\n' in d,
     'what it says is Decide() of those facts, and the interface is drawn again where that changes')
# (3.0: an SDR video sent in HDR10 ends where the link carries HDR at 8 bits: the only other reader)
sdr = body(c, 'void CWinSystemGbmGLESContext::SdrAsHdr10Update()')
levels = body(c, 'float CWinSystemGbmGLESContext::LinkLevels()')
need(not re.search(r'\bm_linkDither\s*=[^=]', c) and c.count('m_linkDither.exchange(') == 1 and sdr.count('m_linkDither') == 1 and
     '\n  if (m_linkDither)\n' in sdr and
     '  const bool drops = GetEotf() == KODI::UTILS::Eotf::TRADITIONAL_SDR ? SdrLinkDropsTo8() : m_linkDither.load();\n' in levels and
     'm_linkDither' not in c.replace(d, '').replace(sdr, '').replace(levels, ''),
     'nothing else in the window system sets it; an SDR video in HDR10 reads it, and what the bridge and the menus in HDR10 '
     'are dithered into (LinkLevels())')
reset = body(c, 'void CWinSystemGbmGLESContext::ResetOutputDepth()')
need('  m_outLink = {};\n' in reset, 'a change of output forgets the link (then nothing is dithered until it is asked)')

# ---- the renderer
r = read(R + 'LinuxRendererGLES.cpp')
up = body(r, 'void CLinuxRendererGLES::RenderUpdate(int index, int index2, bool clear, unsigned int flags,')
# Only an obsolete picture may be refused between the range check and the
# dither decision. Neither an upload nor another shader is allowed here.
guard = """  if (m_conversionVideo && m_buffers[index].doviVideo != m_conversionVideo)
  {
    const unsigned int video = m_buffers[index].doviVideo ? m_buffers[index].doviVideo
                                                         : DVBRIDGE::VideoNumber();
    if (video && video - m_conversionVideo > ~0u / 2)
      return;
    if (video)
      m_conversionVideo = video;
  }
#endif
"""
need(re.search(r'\n\{\n  if \(!m_bConfigured \|\| index < 0 \|\| index >= NUM_BUFFERS\)\n    return;\n'
               r'#ifdef HAVE_DVBRIDGE\n(  //[^\n]*\n)*' + re.escape(guard) +
               r'  m_iYUVRenderBuffer = index;\n\n#ifdef HAVE_DVBRIDGE\n(  //[^\n]*\n)*  ExtrasTake\([^\n]*\);\n(  //[^\n]*\n)*'
               r'  LinkDitherTake\(\);\n', up) is not None and r.count('  LinkDitherTake();\n') == 1,
     'the renderer takes it before each picture (RenderUpdate()), once')
t = body(r, 'void CLinuxRendererGLES::LinkDitherTake()')
need('  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);\n'
     '  if (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()))\n    return;\n' in t,
     'only for a picture drawn into the window (a capture changes nothing)')
need('  const bool says = window && window->LinkDitherTo8();\n' in t, 'what the window system says')
need('  bool want = LD::Renderer(says, m_passthroughHDR, redBits, m_userDithering, m_ditherDepth);\n' in t and
     '  want = want && !m_sharpTarget && LutDitherTexture();\n' in t,
     'with HDR passed through, the depth of the window, Kodi\'s own dither and its texture')
need('    glGetIntegerv(GL_RED_BITS, &redBits);\n' in t, 'the depth of the window as GL says it')
# (3.0: SDR too, where its picture has values between the codes of 8 bits, and only then)
need('  if (!want && window && !m_passthroughHDR && (m_bandsOn || m_sharpTarget) && !m_sdrAsHdr10 &&\n'
     '      !m_sdrInMenus && (!m_userDithering || m_ditherDepth == 0))\n' in t and
     '    want = redBits == LD::WINDOW_BITS && window->SdrLinkDropsTo8();\n' in t,
     'an SDR picture only where its bands are smoothed or it is sharpened, into a window whose link drops them')
need('  m_sharpLink = want && m_sharpTarget;\n' in t, 'a picture that is sharpened, dithered by the copy that does it')
need('  m_linkDither = want;\n  // the shaders made again with it or without it, the scaler of a second pass too (as for '
     'the LUT)\n  m_reloadShaders = true;\n  m_scalingMethodGui = VS_SCALINGMETHOD_MAX;\n' in t,
     'the shaders made again where it changes')
need(len(re.findall(r'\bm_linkDither\s*=[^=]', r)) == 1, 'nothing else in the renderer sets it')
# the passes
need('    useDither = m_useDithering || (m_lutDither && lut3d) || m_linkDither || m_bandsDither;\n' in r,
     'a second pass (UpdateVideoFilter()) dithers into the link where it writes the picture to the window')
need('          linkDithered = m_linkDither && m_renderQuality != RQ_MULTIPASS;\n' in r and
     '          const bool useDither = m_useDithering || (m_lutDither && lutDithered) || linkDithered;\n' in r,
     'the YUV shaders dither into the link only where they write the picture to the window (one pass)')
need(r.count('ditherQuant = KODI::WINDOWING::GBM::LINK_DITHER::Quant();\n') == 2 and
     '      if (m_linkDither)\n      {\n        ditherActive = true;\n        effectiveDitherDepth = 8;\n'
     '        ditherQuant = KODI::WINDOWING::GBM::LINK_DITHER::Quant();\n      }\n' in r and
     '          if (m_linkDither && linkDithered)\n          {\n            ditherActive = true;\n            effectiveDitherDepth = 8;\n'
     '            ditherQuant = KODI::WINDOWING::GBM::LINK_DITHER::Quant();\n          }\n' in r and
     r.count('float ditherQuant = 0.0f;\n') == 2,
     'the scale of the pipe only for this dither, at 8 bits and always on (0 otherwise: Kodi\'s own quantiser)')
calls = re.findall(r'SetDitherUniforms\(([^;]*)\);', r)
need(len(calls) == 4 and all(re.sub(r'\s+', ' ', a).endswith('dither_size, ditherQuant)') or
                             re.sub(r'\s+', ' ', a).endswith('dither_size, ditherQuant') for a in calls),
     'every dither of the renderer gets the quantiser (%d calls)' % len(calls))
need(r.count('(m_useDithering || (useDither && lut3d) || linkDithered) && m_ditherTex') == 2,
     'the uniforms of the YUV shaders set where this dither is on')
need(r.count('m_useDithering || linkDithered') == 3 and r.count('m_useDithering || m_linkDither') == 2,
     'a shader made again without the 3D LUT keeps this dither')

# ---- the shaders
for f in ('VideoShaders/YUV2RGBShaderGLES.cpp', 'VideoShaders/VideoFilterShaderGLES.cpp'):
    s = read(R + f)
    need('    glUniform1f(m_hDitherQuant, m_ditherQuant > 0.0f ? m_ditherQuant : (1 << m_ditherDepth) - 1.0f);\n'
         in s and '  m_ditherQuant = ditherQuant;\n' in s, f + ': the quantiser in place of (1 << depth) - 1')
frag = read('system/shaders/GLES/2.0/gles_dither_body.frag')
need('#if __VERSION__ >= 300\n'
     '    float ditherval = texture(m_dither, ditherpos).r * 16.0;\n#else\n'
     '    float ditherval = texture2D(m_dither, ditherpos).r * 16.0;\n#endif\n'
     '    rgb = floor(rgb * m_ditherquant + ditherval) / m_ditherquant;\n' in frag,
     'the shader computes what linkdither_test.cpp runs')
need('glTexImage2D(GL_TEXTURE_2D, 0, GL_R16_EXT, dither_size, dither_size, 0, GL_RED,' in r,
     'the dither texture holds dither.h in 16-bit normalized texels')

print('LINKDITHER-SRC %s' % ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
