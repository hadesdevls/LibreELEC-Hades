# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# fpdeep_src.py <Kodi tree> (1.3, points 97 and 28, issue #33): in the source, what fpdeep_test.cpp and
# fpdeep_gl_test.cpp cannot run on the build host (no DRM device, no NVIDIA driver):
#  - CreateNewWindow() keeps the depth that the window of a frame-packed mode of nvidia-drm would have had
#    (m_framePackedDepth) before it makes that window of 8 bits
#  - FramePackedOwnStart() asks FramePackedDeepStart() before the window's buffer is asked, and returns where it
#    put Kodi's own buffers of 10 bits in place
#  - FramePackedDeepStart(): only where FP_OWN::TryDeep() says so, in the formats of FP_OWN::DeepEyesFormats() of the
#    plane's active ones, block-linear buffers of the frame of the mode (Memory::GBM_EYES) with the plane's modifiers,
#    each one judged (FramePackedBufferUsable()) and asked in a test commit (TestFramePacked()) before they are put in
#    place (FramePackedOwnUse()); where none is taken, false (the frame goes out as before)
#  - FramePackedOwnUse() says buffers of more than 8 bits (m_ownBits) and never half floats; the buffers of 8 bits put
#    in place by FramePackedOwnStart() go through it too
#  - a refused commit with them in a frame-packed mode keeps the mode and display out of the next tries (the key of
#    FramePackedDeepKey())
#  - COwnScanout::Create() makes block-linear buffers of 8 or 10 bits (FP_OWN::EyesBits()) and probes them in their
#    depth; EyesProbe() writes and reads back in that depth
#  - the depth of the link: QueuePictureLinkDepth() keeps what the picture asked for, and forgets it without a picture;
#    the change of mode carries it (ModeChangeContent() in LinkContentOfMode())
#  - the card of frame packing asks for the buffers of 10 bits too
# Prints FAIL lines and FPDEEP-SRC PASSED or FAILED (n) last.
import os
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    open_at = text.find('\n{', at)
    end = text.find('\n}\n', open_at)
    return text[at:end + 3] if open_at >= 0 and end >= 0 else ''


def before(text, a, b):
    i, j = text.find(a), text.find(b)
    return i >= 0 and j >= 0 and i < j


GB = 'xbmc/windowing/gbm/'
EGL = read(GB + 'WinSystemGbmEGLContext.cpp')
create = body(EGL, 'bool CWinSystemGbmEGLContext::CreateNewWindow(')
need(before(create, 'm_framePackedDepth = 0;', 'm_framePackedDepth = FormatBits(format);') and
     before(create, 'm_framePackedDepth = FormatBits(format);', 'if (ChooseEGLConfig(m_renderableType, 8))'),
     'CreateNewWindow(): the depth of the video kept before the window of the frame-packed mode is made of 8 bits')
start = body(EGL, 'void CWinSystemGbmEGLContext::FramePackedOwnStart(')
need(before(start, 'if (FramePackedDeepStart(window))\n    return;', 'm_DRM->TestFramePacked(window, why)'),
     'FramePackedOwnStart(): the buffers of 10 bits are asked before the window\'s buffer')
need('if (!FramePackedOwnUse(own))\n    return;' in start and 'SetOwnBuffers' not in start,
     'FramePackedOwnStart(): the buffers of 8 bits are put in place by FramePackedOwnUse()')
deep = body(EGL, 'bool CWinSystemGbmEGLContext::FramePackedDeepStart(')
need(before(deep, 'FP_OWN::TryDeep(m_DRM->FramePackedByOffsets(), m_renderableType != EGL_OPENGL_BIT, depth,',
            'FP_OWN::DeepEyesFormats(active)') and 'if (format.active)\n      active.push_back(format.drm);' in deep,
     'FramePackedDeepStart(): only where TryDeep() says so, in the formats of 10 bits of the plane\'s active ones')
need('COwnScanout::Memory::GBM_EYES, -1, &mode);' in deep and 'PlaneModifiersOf(format), true, false, failed,' in deep,
     'FramePackedDeepStart(): block-linear buffers of the frame of the mode, the plane\'s modifiers, flipped by the GPU')
need(before(deep, 'm_DRM->FramePackedBufferUsable(own->BufferAt(i), wrong)',
            'FP_OWN::AskedOf(m_DRM->TestFramePacked(own->BufferAt(i), refusal))') and
     before(deep, 'FP_OWN::AskedOf(m_DRM->TestFramePacked(own->BufferAt(i), refusal))', 'if (!FramePackedOwnUse(own))') and
     'if (own && taken == FP_OWN::Asked::TAKEN)' in deep,
     'FramePackedDeepStart(): each buffer judged and asked in a test commit before they are put in place')
need(deep.rstrip().count('return true;') == 1 and 'return false;\n#else' in deep,
     'FramePackedDeepStart(): true only where they are in place')
use = body(EGL, 'bool CWinSystemGbmEGLContext::FramePackedOwnUse(')
need('m_ownFramePacked = true;' in use and 'm_ownFloat = false;' in use and
     'm_ownBits = own->OutputBits() > 8 ? own->OutputBits() : 0;' in use and 'SetOwnBuffers(own);' in use,
     'FramePackedOwnUse(): in place of the window\'s, of a frame-packed mode, its bits said only where more than 8')
check = body(EGL, 'void CWinSystemGbmEGLContext::CheckFloatOutput(')
need('if (refused && m_ownBits > 8 && m_ownFailedKeys.insert(FramePackedDeepKey()).second)' in check,
     'CheckFloatOutput(): a refused commit with buffers of 10 bits in a frame-packed mode is remembered')
need('m_ownFailedKeys.contains(key)' in deep and 'const std::string key = FramePackedDeepKey();' in deep,
     'FramePackedDeepStart(): not asked again where a commit with them was refused')
fpcheck = body(EGL, 'std::string CWinSystemGbmEGLContext::FramePackingCheck(')
need('answer["deep"] = Name(deep);' in fpcheck and 'FP_OWN::DeepEyesFormats(active)' in fpcheck,
     'FramePackingCheck(): the buffers of 10 bits asked too')

OWN = read(GB + 'OwnScanout.cpp')
create_own = body(OWN, 'std::shared_ptr<COwnScanout> COwnScanout::Create(')
need('!FP_OWN::EyesBits(bits)' in create_own and
     'if (!EyesProbe(fb, buffer.framebuffer, width, height, own->m_eyes, failed, bits))' in create_own,
     'Create(GBM_EYES): of 8 or 10 bits, probed in their depth')
probe = body(OWN, 'bool COwnScanout::EyesProbe(')
need('ProbeColour((pixel + l) % 4, bits);' in probe and 'GL_UNSIGNED_INT_2_10_10_10_REV' in probe and
     '(bits == 10 ? PROBE_CODES : PROBE_BYTES)' in probe and 'if (!FP_OWN::EyesBits(bits))' in probe,
     'EyesProbe(): written and read back in the depth of the buffers')

GBM = read(GB + 'WinSystemGbm.cpp')
queue = body(GBM, 'void CWinSystemGbm::QueuePictureLinkDepth(')
need(before(queue, 'm_pictureLinkContent = picture ? std::optional<LinkContent>(content) : std::nullopt;',
            'QueueLinkDepth(content,'),
     'QueuePictureLinkDepth(): what the picture asks for is kept, and forgotten without a picture')
H = read(GB + 'WinSystemGbm.h')
need('return ModeChangeContent(m_pictureLinkContent, CurrentLinkContent());' in H,
     'LinkContentOfMode(): a change of mode during a video carries what its picture asks for')

if fails:
    print('FPDEEP-SRC FAILED (%d)' % len(fails))
    sys.exit(1)
print('FPDEEP-SRC PASSED')
