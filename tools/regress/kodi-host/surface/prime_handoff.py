# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile Kodi's direct-plane handoff decisions against stand-in planes."""

from pathlib import Path
import sys


def segment(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first + len(start))]


def emit(name, text):
    (output / (name + '.inc')).write_text(text.rstrip() + '\n', encoding='utf8')


root = Path(sys.argv[1])
output = Path(sys.argv[2])
gbm = root / 'windowing/gbm'
renderer = root / 'cores/VideoPlayer/VideoRenderers/HwDecRender/RendererDRMPRIME.cpp'
render = renderer.read_text(encoding='utf8')
win = (gbm / 'WinSystemGbm.cpp').read_text(encoding='utf8')
window = (gbm / 'WinSystemGbm.h').read_text(encoding='utf8')
egl = (gbm / 'WinSystemGbmEGLContext.cpp').read_text(encoding='utf8')
drm = (gbm / 'drm/DRMAtomic.cpp').read_text(encoding='utf8')
atomic = (gbm / 'drm/DRMAtomic.h').read_text(encoding='utf8')
flip = win[win.index('void CWinSystemGbm::FlipPage('):]

emit('reserve', segment(render, '    auto renderer = std::make_unique<CRendererDRMPRIME>',
                        '\n  }'))
emit('declarations', segment(window, '  std::shared_ptr<CVideoLayerBridge> GetVideoLayerBridge',
                             '  CGBMUtils::CGBMDevice& GetGBMDevice()'))
emit('members', segment(window, '  std::shared_ptr<CVideoLayerBridge> m_videoLayerBridge;',
                        '  //! the display is lost'))
emit('register', segment(win, 'void CWinSystemGbm::RegisterVideoLayerBridge(',
                         'void CWinSystemGbm::FlipPage('))
emit('prepare', segment(flip, '  if (m_videoLayerBridge && !videoLayer)',
                        '  struct gbm_bo* bo = nullptr;'))
emit('picture', segment(flip, '  const bool firstPicture =', '  m_DRM->FlipPage('))
emit('finish', segment(flip, '  m_hdr10Plus.HeldModeCommitted();', '\n}\n').split('\n', 1)[1])
emit('egl', segment(egl, 'bool CWinSystemGbmEGLContext::SetVideoOutput(',
                    '  // Override: the base').split('{', 1)[1])
emit('retire', segment(atomic, '  void RetireVideoLayer(', '  bool VideoBufferQueued() const;'))
emit('queued', segment(drm, 'bool CDRMAtomic::VideoBufferQueued() const',
                       'bool CDRMAtomic::DrmAtomicCommit('))
emit('lookup', segment(drm, '  const auto retiring =', '  if (m_old_crtc != nullptr)'))
emit('detach', segment(drm, '  bool replaced = false;', '  // Hades: an output of this device'))
emit('accepted', segment(drm, '  FinishRequest(true);\n  if (replaced', '  return true;'))
emit('ordinary', segment(drm, '    if (async && !modeset', '\n  }'))
emit('strict', segment(drm, '  if (wanted && !flags', '  const bool accepted = DrmAtomicCommit('))
