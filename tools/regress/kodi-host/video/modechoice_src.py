# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# modechoice_src.py <Kodi tree> (1.3, point 39): in RenderManager.cpp/.h of the tree under test, what the choice of the
# display mode reads is shared between the player's threads and the interface's as it must be:
#  - TriggerUpdateResolution() writes the frame rate, the size and the 3D mode under m_statelock
#  - UpdateResolution() copies them under m_statelock before it chooses, and chooses with the copy (no m_picture nor
#    m_fps after the copy)
#  - the requests are a count (m_resolutionAsked) and the choice records the count it was made for
#    (m_resolutionChosen = asked): a request that comes while a choice is made is not lost (the boolean before was set
#    to false after the choice, dropping one that came meanwhile); no boolean of it is left
#  - m_fps is atomic; the 3D mode of the video for the interface's thread (StereoDepthFrame(), the capture) and the HDR
#    metadata of a capture are read under m_statelock
# Against the tree before 1.3 every check fails. Prints FAIL lines and MODECHOICE-SRC PASSED or FAILED (n) last.
import os
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.index('{', at)
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return ''


R = 'xbmc/cores/VideoPlayer/VideoRenderers/'
C = open(os.path.join(K, R + 'RenderManager.cpp'), encoding='utf-8').read()
H = open(os.path.join(K, R + 'RenderManager.h'), encoding='utf-8').read()

trig = body(C, 'void CRenderManager::TriggerUpdateResolution(')
lock_at = trig.find('std::unique_lock lock(m_statelock);')
need(lock_at >= 0 and 0 <= lock_at < trig.find('m_picture.stereoMode = stereomode;') and
     lock_at < trig.find('m_fps = fps;'), 'TriggerUpdateResolution(): writes under m_statelock')
need('++m_resolutionAsked;' in trig, 'TriggerUpdateResolution(): counts the request')

upd = body(C, 'void CRenderManager::UpdateResolution(')
copy_end = upd.find('stereo = !m_picture.stereoMode.empty();')
need(copy_end > upd.find('std::unique_lock lock(m_statelock);') >= 0,
     'UpdateResolution(): copies what it reads under m_statelock')
after = upd[copy_end + 40:]
need(after != '' and 'm_picture' not in after and 'm_fps' not in after,
     'UpdateResolution(): chooses with the copy only')
need('const unsigned int asked = m_resolutionAsked;' in upd and 'if (asked != m_resolutionChosen)' in upd and
     'm_resolutionChosen = asked;' in upd, 'UpdateResolution(): the count it chose for is recorded, not a boolean')
need('m_bTriggerUpdateResolution' not in C + H, 'no boolean request is left')
conf = body(C, 'bool CRenderManager::Configure(const VideoPicture& picture,')
need(conf.count('++m_resolutionAsked;') == 1, 'Configure(): counts its request')
need('std::atomic<float> m_fps' in H, 'm_fps is atomic')
need('std::atomic<unsigned int> m_resolutionAsked{0};' in H and 'unsigned int m_resolutionChosen{0};' in H,
     'the count of the requests is atomic; the count chosen for is the interface\'s')
sv = body(C, 'bool CRenderManager::StereoVideo() const')
need('std::unique_lock lock(m_statelock);' in sv, 'StereoVideo(): under m_statelock')
depth = body(C, 'void CRenderManager::StereoDepthFrame()')
need('facts.stereoVideo = StereoVideo();' in depth and 'm_picture' not in depth,
     'StereoDepthFrame(): the 3D mode through StereoVideo()')
frame = body(C, 'void CRenderManager::ServiceVideoFrame(')
caps = body(C, 'void CRenderManager::ServiceVideoCaptures()')
for name, b in (('ServiceVideoFrame()', frame), ('ServiceVideoCaptures()', caps)):
    i = b.find('result.hasDisplayMetadata = m_picture.hasDisplayMetadata;')
    need(i > b.rfind('std::unique_lock lock(m_statelock);', 0, i) >= 0,
         name + ': the HDR metadata of the picture read under m_statelock')
need('if (StereoVideo())' in frame and 'm_picture.stereoMode' not in frame,
     'ServiceVideoFrame(): the 3D mode through StereoVideo()')

if fails:
    print('MODECHOICE-SRC FAILED (%d)' % len(fails))
    sys.exit(1)
print('MODECHOICE-SRC PASSED')
