#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# scopes_src.py <Kodi tree>: the video analyser (xbmc/cores/VideoPlayer/VideoRenderers/HadesScopes*.h, the dialog
# xbmc/dialogs/GUIDialogHadesScopes.cpp) and the picture profiles in a file (xbmc/settings/HadesProfilesFile.h in
# xbmc/settings/HadesProfilesKodi.cpp) in the source, what scopes_test.cpp, scopes_gl_test.cpp and
# profilesio_test.cpp cannot run: the setting (an expert one, off by default, reset with the others of Hades);
# closed, one relaxed load of an atomic where a frame is drawn and nothing else, every measure behind it, its engine
# made only by a frame while it is open; the engine that never writes into the video, the picture of the GUI or
# the signal (no draw, no clear, no texture of the video changed, a blit only into its own copy, the GL state put
# back); the dialog, modeless, only over a video that plays full screen with the setting on; its key, its button
# in Estuary, its window; the profiles in a file chosen only in local places, asked with "no" unless "yes" is
# chosen, kept before an import in the profile folder; and their strings of #60750-#60799 in English and Spanish.
# (2.0) The question of an import with the names alone, the editor saying why a name with [ or ] is not taken,
# frames late for more than a second said in the status line, and their strings #63100-#63101 (core) and
# #57750-#57751 (Estuary).
# (2.0) The points of measure added, each behind the same one load while it is closed: the pictures that the bridge
# draws aside for it (Dolby Vision as composed, and as the settings saved map it where a picture profile changed
# them: in the conversion, HDR10 adapted to a display and Low-Latency, never for 3D), Low-Latency's within the time
# of the frame's extra work, its renderers let go with the engine and with the bridge; the settings saved asked of
# the profiles (SETTINGS_SAVED: none of a profile's); the planes of Kodi's own renderer (its VAAPI one's too) measured
# before they are drawn, a whole picture only, nothing of them changed; and their strings #63250-#63256 (core) and
# #57840-#57846 (Estuary), each said by the dialog.
# (3.0) The window drawn anew: where it goes when it is small, its scale and how it was are settings of its own; the
# keys that it takes from the full screen video, after those of a menu of a disc and of a window over it; the black
# bars out of the input too; no word of it that says what a picture is worth; its strings #67200-#67251, in the core
# and in Spanish.
# Prints FAIL lines and SCOPES-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.etree.ElementTree as ET

K = sys.argv[1]
fails = []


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
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b + 3] if b >= 0 else ''


def code(text):
    # the text without its comments (// and /* */), so that what a comment says is never taken for code
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


VR = 'xbmc/cores/VideoPlayer/VideoRenderers/'
SERVICE_H, SERVICE = read(VR + 'HadesScopesService.h'), read(VR + 'HadesScopesService.cpp')
GL = code(read(VR + 'HadesScopesGL.cpp'))
RM = read(VR + 'RenderManager.cpp')
WS = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
DLG = read('xbmc/dialogs/GUIDialogHadesScopes.cpp')
SOUND = read('xbmc/dialogs/GUIDialogHadesScopesSound.cpp')
HPK = read('xbmc/settings/HadesProfilesKodi.cpp')
PANEL = read('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml')
# (the words that the dialog draws itself, or offers to the window of a skin)
OWN_DRAWN = {'limit', 'lost', 'without.peak', 'without.average'}

# ---- the setting: for experts, and on: it does nothing until it is opened
root = ET.fromstring(read('system/settings/settings.xml'))
s = root.find(".//setting[@id='videoplayer.hadesscopes']")
need(s is not None, 'settings.xml: videoplayer.hadesscopes')
if s is not None:
    need(s.get('type') == 'boolean' and s.get('label') == '60750' and s.get('help') == '67249',
         'the setting: a switch, label #60750, help #67249')
    need(s.findtext('level') == '3', 'the setting: at the expert level (3)')
    need(s.findtext('default') == 'true', 'the setting: on by default, so that the key and the buttons open it at once')
    conds = [c.text for c in s.findall('./requirement/and/condition')]
    need(sorted(conds) == ['HAS_GLES', 'HAVE_GBM'], 'the setting: GBM and GLES only (the platform of the bridge)')
reset = body(read('xbmc/settings/DisplaySettings.cpp'), 'constexpr std::string_view HADES_RESET[] = {')
need('"videoplayer.hadesscopes",' in reset, 'the reset of Hades puts the setting back (HADES_RESET)')
need(re.search(r'if \(labelId == 60750\)\n\s+return CGUIUtils::GetHadesString\(labelId, labelId\);',
               read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')) is not None,
     'the label of the setting from the core strings, the same number in Estuary')
for name, kind, default, options in (('corner', 'integer', '2', ['1', '2', '3', '4']), ('scale', 'integer', '0', ['0', '1']),
                                     ('last', 'string', 'light,normal,clear', [])):
    own = root.find(".//setting[@id='videoplayer.hadesscopes%s']" % name)
    need(own is not None and own.get('type') == kind and own.findtext('default') == default and
         [o.text for o in own.findall('./constraints/options/option')] == options and
         sorted(c.text for c in own.findall('./requirement/and/condition')) == ['HAS_GLES', 'HAVE_GBM'] and
         '"videoplayer.hadesscopes%s",' % name in reset,
         'videoplayer.hadesscopes%s: on the platform of the bridge, as it comes, and put back with the others' % name)
    need(own is not None and (own.findtext('visible') == 'false' if name == 'last' else
                              own.get('parent') == 'videoplayer.hadesscopes' and own.findtext('level') == '3' and
                              own.find("./dependencies/dependency[@type='enable'][@setting='videoplayer.hadesscopes']")
                              is not None),
         'videoplayer.hadesscopes%s: %s' % (name, 'kept without a place in the settings' if name == 'last' else
                                            'under its switch, for experts, only where it is on'))

# ---- closed: one relaxed load of an atomic, and nothing else
need(re.search(r'extern std::atomic<bool> g_active;\ninline bool IsActive\(\)\n\{\n'
               r'  return g_active\.load\(std::memory_order_relaxed\);\n\}', SERVICE_H) is not None,
     'IsActive(): inline, one relaxed load of an atomic')
taps_out = re.findall(r'HADES_SCOPES::TapOutput\(', RM)
need(len(taps_out) == 1 and re.search(
    r'  if \(presented\)\n    ServiceVideoCaptures\(\);\n#ifdef HAVE_DVBRIDGE\n(?:  //[^\n]*\n)*'
    r'  if \(presented && HADES_SCOPES::IsActive\(\)\)\n  \{\n'
    r'    const SPresent& frame = m_Queue\[m_presentsource\];\n'
    r'    const auto measure = \[renderer = m_pRenderer, serial = frame\.serial,\n'
    r' +boundary = m_discardedThrough\.load\(std::memory_order_relaxed\),\n'
    r' +seconds = frame\.pts == DVD_NOPTS_VALUE \? -1\.0 : frame\.pts / DVD_TIME_BASE\]\n'
    r'    \{ HADES_SCOPES::TapOutput\(\*renderer, serial, boundary, seconds\); \};\n(?:    //[^\n]*\n)*'
    r'    auto\* window = dynamic_cast<[^\n]*\n'
    r'    if \(!window \|\| !window->MeasureWithMenus\(measure\)\)\n      measure\(\);\n  \}\n#endif\n',
    RM) is not None,
     'the output measured after the captures of the video, before anything is drawn over it, behind IsActive()')
TAP_IN = (r'  if \(HADES_SCOPES::IsActive\(\) && layer\.stereo == 0 &&\n'
          r'      m_stereoRole == KODI::UTILS::STEREO3D::Role::NONE\)\n'
          r'    HADES_SCOPES::TapInput\(layer, plain, place\.srcX0, place\.srcY0, place\.srcX1, place\.srcY1\);\n')
need(len(re.findall(r'HADES_SCOPES::TapInput\(', WS)) == 3 and len(re.findall(TAP_IN, WS)) == 3,
     'the input measured in three places, each behind IsActive(), never for 3D')
for fn, after in (('int CWinSystemGbmGLESContext::RenderPlainMapping(', '  if (!ConversionBridge(false))\n'),
                  ('int CWinSystemGbmGLESContext::RenderUpscaled(', '  if (!ConversionBridge(false))\n'),
                  ('int CWinSystemGbmGLESContext::RenderHdr10Tunnel(', None)):
    b = body(WS, fn)
    m = re.search(TAP_IN, b)
    need(m is not None and (after is None or b.find(after, m.end()) == m.end()),
         fn.split('::')[1] + ' measures its input' + (' right before its passes' if after else ''))
ALLOWED = {
    'RenderManager.cpp': {'IsActive', 'Drawing', 'Prepare', 'TapOutput'},
    'WinSystemGbmGLESContext.cpp': {'IsActive', 'TapInput', 'TapAside', 'AsideAsk', 'AsidePicture', 'Compare', 'Signal', 'Transfer',
                                    'Primaries', 'CurveLight', 'FrameTimed', 'FramesForgotten', 'FilmFrame', 'OutputSource',
                                    'Due', 'DrawnOver', 'Leaves', 'CountForCommit', 'Delivered'},
    'LinuxRendererGLES.cpp': {'IsActive', 'TapKodiInput', 'InputSource'},
}
LR = read(VR + 'LinuxRendererGLES.cpp')
for name, text in (('RenderManager.cpp', RM), ('WinSystemGbmGLESContext.cpp', WS), ('LinuxRendererGLES.cpp', LR)):
    used = set(re.findall(r'HADES_SCOPES::(\w+)', code(text)))
    need(used <= ALLOWED[name],
         name + ': nothing of the analyser but ' + ', '.join(sorted(ALLOWED[name])) + ' (' + ' '.join(sorted(used)) + ')')
others = []
for top, _, files in os.walk(os.path.join(K, 'xbmc')):
    for f in files:
        if f.endswith(('.cpp', '.h')) and not f.startswith('HadesScopes'):
            t = code(open(os.path.join(top, f), encoding='utf-8', errors='replace').read())
            taps = set(re.findall(r'HADES_SCOPES::(Tap\w+)\(', t))
            if taps and not taps <= ALLOWED.get(f, set()):
                others.append(f + ' (' + ' '.join(sorted(taps)) + ')')
need(not others, 'no other caller of the measures: ' + ' '.join(others))
OPEN = body(SERVICE, 'static void OpenFor(Holder who)')
need(SERVICE.count('g_active = true;') == 1 and 'g_active = true;' in OPEN and SERVICE.count('OpenFor(') == 5 and
     'OpenFor(DIALOG);' in body(SERVICE, 'void Open()') and 'OpenFor(AFAR);' in body(SERVICE, 'void OpenAfar()') and
     '  if (s_rooms++ == 0)\n    OpenFor(ROOM);\n' in body(SERVICE, 'void OpenRoom()') and
     '  OpenFor(SCENE);\n' in body(SERVICE, 'void OpenForScene()'),
     'the atomic set only where the dialog opens it, a phone that looks at it (3.0), the screen of the room of the '
     'speakers or the picture of a scene (3.1)')
tap = body(SERVICE, 'void TapOutput(CBaseRenderer& renderer, uint64_t serial, uint64_t boundary, double seconds)')
store = 'm_discardedThrough.store(m_addSerial, std::memory_order_relaxed);'
# The scheduler already owns the queue lock. Only the analyzer needs the atomic snapshot.
reset = re.compile(r'^( +)m_queueBoundary = m_addSerial;\n\1' + re.escape(store), re.M)
move = body(RM, 'void CRenderManager::FrameMove()')
need(RM.count('m_queueBoundary') == 4 and len(reset.findall(RM)) == 3 and
     'uint64_t m_queueBoundary = 0;' in read(VR + 'RenderManager.h') and
     'current.serial > m_queueBoundary &&' in body(RM, 'void CRenderManager::PrepareNextRender()') and
     0 <= move.find('std::unique_lock lock2(m_presentlock);') < move.find('PrepareNextRender();'),
     'the locked scheduler and the analyzer see the same three queue boundaries')
need(RM.count('m_discardedThrough') == 4 and
     'std::atomic<uint64_t> m_discardedThrough{0};' in read(VR + 'RenderManager.h') and
     all(store in body(RM, sig) for sig in ('bool CRenderManager::Configure()',
                                            'bool CRenderManager::Flush(bool wait, bool saveBuffers)',
                                            'void CRenderManager::DiscardBuffer()')) and
     'm.serial = ++m_addSerial;' in body(RM, 'bool CRenderManager::AddVideoPicture('),
     'a serial boundary on each queue reset, no extra read on frames with the analyzer closed')
need(SERVICE.count('std::make_unique<CEngine>()') == 1 and 'std::make_unique<CEngine>()' in tap and
     tap.find('if (!s.open)') < tap.find('std::make_unique<CEngine>()'),
     'the engine (its GL objects) made only by a frame while the analyser is open')
need(re.search(r'  if \(!s\.open\)\n  \{\n(?:    //[^\n]*\n)*    LetGo\(s\);\n    return;\n  \}', tap) is not None and
     re.search(r'void LetGo\(Service& s\)\n\{\n  if \(s\.engine\)\n    s\.engine->Release\(\);\n  s\.engine\.reset\(\);\n'
               r'  s\.contexts\.clear\(\);\n  s\.taken\.reset\(\);\n  if \(s\.asideRelease\)\n  \{\n    s\.asideRelease\(\);\n'
               r'    s\.asideRelease = nullptr;\n  \}\n  g_active = false;\n\}', SERVICE) is not None,
     'closed: the next frame lets go of all of it (the pictures drawn aside too), and the atomic goes back to false')
close = body(SERVICE, 'static void CloseFor(Holder who)')
need(SERVICE.count('CloseFor(') == 5 and 'CloseFor(DIALOG);' in body(SERVICE, 'void Close()') and
     'CloseFor(AFAR);' in body(SERVICE, 'void CloseAfar()') and
     '  if (s_rooms > 0 && --s_rooms == 0)\n    CloseFor(ROOM);\n' in body(SERVICE, 'void CloseRoom()') and
     '  CloseFor(SCENE);\n' in body(SERVICE, 'void CloseForScene()') and
     's.drawer.Stop();' in close and re.search(r'IsProcessThread\(\)\)\n    LetGo\(s\);', close) is not None,
     'Close(): its thread stopped, its GL objects let go on the render thread')
need(SERVICE.count('std::thread(') == 1, 'one thread of its own')

# ---- The same confirmed bars as the subtitles and projector, independent of subtitle placement.
tick = code(body(LR, 'void CLinuxRendererGLES::SubtitleBarsTick('))
l5 = code(body(RM, 'void CRenderManager::ReadActiveArea('))
need('m_subtitleBarsOn = on;' in tick and 'm_subtitlesInPicture = inPicture;' in tick and
     'm_barsForPlayback = on || PROJECTOR::BarsWanted() || shape;' in tick and
     re.search(r'bool measured = m_barsForPlayback \|\| m_bitmapAreaWanted;\s*#ifdef HAVE_DVBRIDGE\s*'
               r'measured = measured \|\| HADES_SCOPES::IsActive\(\);\s*#endif\s*'
               r'if \(measured != m_barsMeasured\)', tick) and
     'if (!measured)\n      m_barsMeasure.Release();' in tick,
     'measurement shared on demand, retaining the two subtitle placement flags')
need(l5.count('GetSettingsComponent()') == l5.count('dvbridge_l5_area(') == 1 and
     0 <= l5.find('!picture.doviMeasured && !picture.doviFromHdr10Plus && picture.doviMetadata.Data()')
     < l5.find('PROJECTOR::BarsWanted() || HADES_SCOPES::IsActive()')
     < l5.find('m_overlays.BitmapAreaWanted() ||') < l5.find('if (!zoom && !bars)')
     < l5.find('dvbridge_l5_area(') < l5.find('CDVBridgeGLES::L5LeftAside(')
     < l5.find('if (bars && !p.noArea && area[3] > area[1])') < l5.find('slot.l5Top = area[1];') and
     'ReadActiveArea(picture, m);' in RM, 'one reading of original, accepted metadata for zoom and bars')
need('renderer.BarsMeasured() && renderer.GetOrientation() == 0 &&' in tap and
     'gfx.GetStereoView() == RenderStereoView::OFF' in tap and
     0 <= tap.find('ClipPicture(params, c.y1, c.y2,') < tap.find('renderer.SubtitleBarsTop(), renderer.SubtitleBars()')
     < tap.find('s.engine->Take(find, params)') and tap.count('c.y1 =') == tap.count('c.y2 =') == 1 and
     's.videoY1 = c.y1;' in SERVICE and 's.videoY2 = c.y2;' in SERVICE,
     'pass and marks share the same active area in ordinary unrotated video')

# ---- the engine: it reads the video, never writes it
for call in ('glTexImage2D', 'glTexSubImage2D', 'glTexImage3D', 'glTexSubImage3D', 'glCopyTexImage2D',
             'glCopyTexSubImage2D', 'glClear', 'glClearBuffer', 'glDrawArrays', 'glDrawElements',
             'glBindImageTexture', 'glGenerateMipmap', 'glInvalidateFramebuffer', 'glReadPixels', 'glFinish',
             'glWaitSync', 'glColorMask', 'glViewport'):
    need(re.search(r'\b' + call + r'\(', GL) is None, 'the engine never calls ' + call)
waits = re.findall(r'glClientWaitSync\([^\n]*?, (\w+), (\w+)\)', GL)
need(waits and all(w == ('0', '0') for w in waits) and len(waits) == GL.count('glClientWaitSync('),
     'the engine never waits for the GPU (its fences looked at, timeout 0)')
bound_tex = bound_draw = None
writes_ok = True
for line in GL.splitlines():
    m = re.search(r'glBindTexture\(GL_TEXTURE_2D, ([^;]+)\);', line)
    if m:
        bound_tex = m.group(1)
    m = re.search(r'glBindFramebuffer\(GL_DRAW_FRAMEBUFFER, ([^;]+)\);', line)
    if m:
        bound_draw = m.group(1)
        if bound_draw not in ('copy.framebuffer', 'static_cast<GLuint>(m_draw)'):
            writes_ok = False
            print('  drawn into: ' + bound_draw)
    if re.search(r'\bgl(TexStorage2D|TexParameteri|TexParameterf)\(', line) and bound_tex != 'copy.texture':
        writes_ok = False
        print('  a texture changed while bound: ' + str(bound_tex))
    m = re.search(r'glFramebufferTexture2D\([^;]*?, ([\w.]+), 0\);', line)
    if 'glFramebufferTexture2D(' in line and not (m and m.group(1) == 'copy.texture' and bound_draw == 'copy.framebuffer'):
        writes_ok = False
        print('  attached: ' + line.strip())
    if 'glBlitFramebuffer(' in line and bound_draw != 'copy.framebuffer':
        writes_ok = False
        print('  blit into: ' + str(bound_draw))
ensure = body(GL, 'bool CEngine::EnsureCopy(')
need(writes_ok and re.findall(r'EnsureCopy\((\w+), GL_', GL) == ['m_codes', 'm_picture'] and GL.count('glBlitFramebuffer(') == 2 and
     ensure.count('glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy.framebuffer);') == 2 and 'return true;' in ensure,
     'the engine writes only into its own copies: textures changed, attached and blitted into')
need('GL_GPU_DISJOINT_EXT' not in GL, 'the engine never reads GL_GPU_DISJOINT_EXT (reading it clears it for every other reader)')
need('lost = gbm->GpuDisjointLost(s.disjoint);' in tap and re.search(r'if \(lost\)\n\s+s\.engine->TimesLost\(\);', tap)
     is not None and 'gbm->GpuDisjointJoin(s.disjoint);' in tap,
     'its GPU times through a reader of its own of the window system (CGpuDisjoint), joined when it starts')
need(all(x in GL for x in ('glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_read));',
                           'glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(m_draw));',
                           'glUseProgram(static_cast<GLuint>(m_program));')),
     'the GL state of Kodi put back after a pass (CKeepState)')

# ---- the dialog: modeless, over a video that plays full screen with the setting on, drawn as the GUI is
need('DialogModalityType::MODELESS' in body(DLG, 'CGUIDialogHadesScopes::CGUIDialogHadesScopes()'),
     'the dialog is modeless: the keys of the player keep working')
allowed = body(DLG, 'bool CGUIDialogHadesScopes::Allowed()')
over = body(DLG, 'bool CGUIDialogHadesScopes::OverVideo()')
need('GetBool(SETTING)' in allowed and 'return OverVideo();' in allowed and
     all(x in over for x in ('IsPlayingVideo()', '== WINDOW_FULLSCREEN_VIDEO')),
     'the dialog only with the setting on, over a video that plays full screen')
need('static constexpr const char* SETTING = "videoplayer.hadesscopes";' in read('xbmc/dialogs/GUIDialogHadesScopes.h'),
     'the dialog reads the setting')
need('m_asked' in allowed and DLG.count('m_asked = true;') == 1 and
     'm_asked = true;' in body(DLG, 'void CGUIDialogHadesScopes::Ask()') and
     'm_asked = false;' in body(DLG, 'void CGUIDialogHadesScopes::OnDeinitWindow('),
     '... or asked by the button of the player information, until it closes')
need(re.search(r'if \(!m_closing && !Allowed\(\)\)', body(DLG, 'void CGUIDialogHadesScopes::FrameMove()')) is not None,
     'the dialog closes itself when the video stops, leaves full screen or the setting goes off')
need('return Allowed();' in body(DLG, 'bool CGUIDialogHadesScopes::CanBeActivated() const'),
     'the dialog cannot be opened otherwise (ActivateWindow)')
need('HADES_SCOPES::Open(' in body(DLG, 'void CGUIDialogHadesScopes::OnInitWindow()') and
     'HADES_SCOPES::Close();' in body(DLG, 'void CGUIDialogHadesScopes::OnDeinitWindow('),
     'the measures open and close with the dialog')
need('if (!dialog || !Allowed())\n    return;' in body(DLG, 'void CGUIDialogHadesScopes::Select(View view)') and
     'CHadesPanelActions::Analyser();' in body(DLG, 'void CGUIDialogHadesScopes::Toggle()'),
     'the key opens the dialog only where it is allowed')
analyser = body(read('xbmc/dialogs/HadesPanelActions.cpp'), 'void CHadesPanelActions::Analyser()')
need(re.search(r'!CGUIDialogHadesScopes::OverVideo\(\)\)\n\s+return;.*ShowAndGetInput\(.*CheckSettingLevelLock\(.*'
               r'CGUIDialogHadesScopes::Ask\(\);.*SetBool\(.*CGUIDialogHadesScopes::Select\(CGUIDialogHadesScopes::View::KEEP\);', analyser, re.S) is not None,
     '... and where its setting is off it asks, over a video, whether to turn it on')
# (3.0) a window that is not modal is given no key by Kodi: the full screen video gives it those that are its own
taken = body(DLG, 'bool CGUIDialogHadesScopes::OnPlayerAction(const CAction& action)')
need(0 <= taken.find('dialog->m_closing)\n    return false;') < taken.find('player->IsInMenu()') <
     taken.find('HasModalDialog(false))\n    return false;') < taken.find('return dialog->Key(action);'),
     'its keys: none while it closes, in a menu of a disc or below a window that is modal')
fsw = body(read('xbmc/video/windows/GUIWindowFullScreen.cpp'), 'bool CGUIWindowFullScreen::OnAction(const CAction &action)')
need(0 <= fsw.find('CGUIDialogHadesScopes::Dismiss(true)') <
     fsw.find('if (CGUIDialogHadesScopes::OnPlayerAction(action))\n    return true;') < fsw.find('switch (action.GetID())'),
     '... and the full screen video asks it before it does anything with one')
need(re.search(r'DVBridge|RenderManager|WinSystemGbm|SetHDR|SetVideoSettings|SetRenderViewMode|dvbridge_', code(DLG))
     is None, 'the dialog has nothing of the bridge, the renderer or the signal')
PICTURES = read('xbmc/dialogs/HadesPictures.h')
need('m_texture->UploadFromMemory(' in PICTURES and 'CGUITexture::DrawQuad(' in PICTURES and 'CGUITexture::DrawQuad(' in DLG and
     re.search(r'\bgl[A-Z]\w*\(', code(DLG + PICTURES)) is None,
     'the dialog draws its pictures with the GUI')
render = body(DLG, 'void CGUIDialogHadesScopes::Render()')
need(0 <= render.find('m_marks.Draw(m_video,') < render.find('CGUIDialog::Render();') < render.find('DrawLight('),
     'the marks on the picture go under the window, and the graphs over it')
light = ' '.join(body(DLG, 'void CGUIDialogHadesScopes::DrawLight(').split())
drawer = ' '.join(body(SERVICE, 'void Draw(const std::pair<Pass, Context>& item').split())
need('if (!BothLights()) { m_film.Draw(where, Faded(FILM, alpha)); m_display.Draw(where, Faded(SCREEN, alpha)); return; }' in light and
     'return m_film.Made() && m_display.Made();' in read('xbmc/dialogs/GUIDialogHadesScopes.h') and
     'RowsOfLight(h, in != nullptr);' in drawer and 'DrawShape(made->display, ShapeOf(out, c.output, s.scale, w), !in,' in drawer and
     'BothLights() ? static_cast<float>(LIGHT_SIDE) : 1.0f' in body(DLG, 'void CGUIDialogHadesScopes::DrawTicks('),
     '(3.0) a light that is alone stands on the foot of its graph, and has all of it')
words = ' '.join(body(DLG, 'void CGUIDialogHadesScopes::Words()').split())
need('const bool untold = waiting || ((m_view == View::ALL || Shape() == Size::SMALL) && !measured);' in words and
     0 < words.find(': untold ? Sentence()') < words.find(': m_paint && measured') <
     words.find('m_hintUntil && Shape() != Size::SMALL ?') and
     'if (measured && !waiting && !s.clippingPending)' in words and
     'Set("hades.scopes.say", waiting ? std::string() : Sentence());' in words and
     'm_shown.outStats.valid && !m_shown.late && !m_shown.clippingPending)' in render,
     '(3.0) also the views without its sentence say that nothing is measured')
heads = re.findall(r'<control type="label">((?:(?!</control>).)*?INFO\[Window\.Property\(hades\.scopes\.(?:brightest|averages)\)\](?:(?!</control>).)*?)</control>',
                   read('system/hades/scopes/DialogHadesScopes.xml'), re.S)
FIGURES = '!String.IsEmpty(Window.Property(hades.scopes.figures))'
need(len(heads) == 3 and all('<itemgap>' not in h and FIGURES in h for h in heads) and
     'filmPeak >= 0.0' in body(DLG, 'void CGUIDialogHadesScopes::Numbers()'), '(3.0) no heading without its figure')


def alone(control, shown):
    """The words written in the window itself (a colour space, a channel, the average) that are seen with no graph."""
    found = []
    for one in control.findall('control'):
        here = shown + [v.text for v in one.findall('visible')]
        words_here = ''.join(v.text or '' for v in one.findall('label'))
        if (words_here in ('BT.709', 'P3', 'BT.2020') or re.search(r'scopes\.(light|red|green|blue|averages)\)', words_here)) and \
                not any(FIGURES in v for v in here):
            found.append(words_here)
        found += alone(one, here)
    return found


window = ET.fromstring(read('system/hades/scopes/DialogHadesScopes.xml'))
need('P3' in read('system/hades/scopes/DialogHadesScopes.xml') and alone(window.find('controls'), []) == [],
     f'(3.1) no names of a graph before there is one: {alone(window.find("controls"), [])}')
need('s.filmPeak = m_film.Peak(true);' in code(SERVICE) and code(SERVICE).count('m_film.Peak(true)') == 1,
     'the film peak is read once, including a measured zero')
room = ' '.join(code(body(DLG, 'bool CGUIDialogHadesScopes::MakesRoom(const CRect& gui) const')).split())
around = ' '.join(code(body(DLG, 'CGUIDialogHadesScopes::Area CGUIDialogHadesScopes::Around() const')).split())
need('{ const auto player = Player(); if (player && player->GetSubtitleCount() > 0 && player->GetSubtitleVisible()) '
     'return true;' in room, 'it leaves the place of the subtitles free')
need('if (windows.IsWindowActive(WINDOW_DIALOG_VIDEO_OSD)) return true;' in room and
     'const auto* bar = windows.GetDialog(WINDOW_DIALOG_SEEK_BAR); '
     'return bar && bar->IsDialogRunning() && bar->IsVisible() && '
     'bar->GetRenderRegion().y2 > gui.y1 + 0.6f * gui.Height();' in room and
     'const Canvas canvas = CanvasOf(); return canvas.Rows(m_video, inset, MakesRoom(canvas.gui));' in around,
     'the video controls and subtitles reserve space on the same fitted screen as the graphs')

# ---- its window, key and button
ids = read('xbmc/guilib/WindowIDs.h')
need(re.search(r'#define WINDOW_DIALOG_HADES_SCOPES 10198\n', ids) is not None and ids.count(' 10198') == 1,
     'its window: 10198, an id of its own')
need('{"hadesscopes", WINDOW_DIALOG_HADES_SCOPES},' in read('xbmc/input/WindowTranslator.cpp'),
     'its window named hadesscopes')
gwm = read('xbmc/guilib/GUIWindowManager.cpp')
need(re.search(r'#ifdef HAVE_DVBRIDGE\n(?:  Add\(new CGUIDialogHades\w+\);\n)*  Add\(new CGUIDialogHadesScopes\);\n'
               r'(?:  Add\(new CGUIDialogHades\w+\);\n)*#endif\n', gwm) is not None and
     re.search(r'#ifdef HAVE_DVBRIDGE\n(?:    DestroyWindow\(WINDOW_DIALOG_HADES_\w+\);\n)*'
               r'    DestroyWindow\(WINDOW_DIALOG_HADES_SCOPES\);\n(?:    DestroyWindow\(WINDOW_DIALOG_HADES_\w+\);\n)*'
               r'#endif\n', gwm) is not None,
     'its window made and let go with the others, with the bridge')
need(re.search(r'if\(ENABLE_DVBRIDGE\)\n  list\(APPEND SOURCES [\w.\s]*GUIDialogHadesScopes\.cpp[\w.\s]*\)',
               read('xbmc/dialogs/CMakeLists.txt')) is not None and
     'list(APPEND SOURCES HadesScopesGL.cpp HadesScopesService.cpp)' in read(VR + 'CMakeLists.txt'),
     'built with the bridge')
need(re.search(r'else if \(paramlow == "hadesscopes"\)\n  \{\n    CGUIDialogHadesScopes::Toggle\(\);\n  \}',
               read('xbmc/interfaces/builtins/PlayerBuiltins.cpp')) is not None, 'PlayerControl(HadesScopes)')
km = read('system/keymaps/keyboard.xml')
fs = re.search(r'<FullscreenVideo>.*?</FullscreenVideo>', km, re.S)
fsk = fs.group(0) if fs else ''
need(fsk.count('<v mod="shift">PlayerControl(HadesScopes)</v>') == 1 and fsk.count('<v mod="shift">') == 1,
     'Shift+V in full screen video, a key of its own')
glob = re.search(r'<global>.*?</global>', km, re.S)
need(glob is not None and '<v mod="shift">' not in glob.group(0), 'Shift+V not taken in the global keymap')
osd = read('addons/skin.estuary/xml/VideoOSD.xml')
b = re.search(r'<control type="radiobutton" id="70057">.*?</control>', osd, re.S)
need(b is not None and '<onclick>PlayerControl(HadesScopes)</onclick>' in b.group(0) and
     '<visible>' not in b.group(0) and
     'osd/fullscreen/buttons/scopes.png' in b.group(0),
     'the button of the video OSD of Estuary, always: where the setting is off it asks')
taken = 0
for top, _, files in os.walk(os.path.join(K, 'addons/skin.estuary/xml')):
    for f in files:
        taken += len(re.findall(r'id="70057"', open(os.path.join(top, f), encoding='utf-8').read()))
need(taken == 1, 'id 70057 used once in Estuary')
need('<value condition="Control.HasFocus(70057)">$ADDON[skin.estuary 60750]</value>' in
     read('addons/skin.estuary/xml/Variables.xml'), 'the button says what it is')
fb = read('system/hades/scopes/DialogHadesScopes.xml')
graphs = [int(i) for i in re.findall(r'\d+', re.search(r'PLACES\{\{(.*?)\}\};', DLG, re.S).group(1))] if 'PLACES{{' in DLG else []
need(fb != '' and len(graphs) == 16 and all('id="%d"' % i in fb for i in graphs),
     'the window of every skin, with its four graphs, each in its four places')
shown_words = set(re.findall(r'Window\.Property\(hades\.scopes\.([\w.]+)\)', fb))
set_words = set(re.findall(r'(?:Set|SetProperty|say)\("hades\.scopes\.([\w.]+)"', DLG + SOUND))
set_words |= {'inside.%s.%s' % (g, whose) for whose in ('film', 'screen') for g in re.findall(r'"(\w+)"', re.search(r'GAMUTS\{([^}]*)\}', DLG).group(1))}
controls = {'mode', 'measurement'}
need(shown_words and not shown_words - set_words and set_words - shown_words <= controls | OWN_DRAWN,
     'the window shows every label and only the control properties are reserved for controls: ' +
     str(sorted((shown_words ^ set_words) - controls - OWN_DRAWN)))
deinit = body(DLG, 'void CGUIDialogHadesScopes::OnDeinitWindow(')
need('Set("hades.scopes.view", "");' in deinit and 'SetMeasurement("");' in deinit,
     'closing clears both control properties')
# in the letter and the shapes of Hades, whatever the skin: no font nor picture of a skin
fonts = set(re.findall(r'<font>([^<]+)</font>', fb))
made = read('xbmc/guilib/GUIFontManager.cpp')
need(fonts and all(f.startswith('HadesScope') and '"%s"' % f in made for f in fonts),
     'its letter is its own in every skin: ' + str(sorted(f for f in fonts if not f.startswith('HadesScope') or '"%s"' % f not in made)))
pictures = set(re.findall(r'<texture[^>]*>([^<$]+)</texture>', fb))
need(all((p.startswith('special://xbmc/system/hades/shapes/') or p == 'special://xbmc/system/hades/colors-white.png') and
         os.path.isfile(os.path.join(K, p[len('special://xbmc/'):])) for p in pictures),
     'and its shapes those of system/hades: ' + str(sorted(pictures)[:4]))
collect = tap.find('while (s.engine->Collect(pass))')
own_plane = tap.find('if (ownPlane)\n    s.Unavailable(State::OWN_PLANE, "");')
need(0 <= tap.find('const bool ownPlane = renderer.VideoBypassesFramebuffer();') < own_plane < collect and
     0 <= tap.find('const bool current = !ownPlane && s.Current(video, serial, boundary);') < own_plane and
     collect < tap.find('if (!current)\n  {\n    s.engine->Abandon();') and
     'if (it == s.contexts.end())\n      continue;' in tap,
     'return the costs of old GPU passes without publishing a picture from a lost plane')
need('s.Unavailable(State::NO_COMPUTE, s.why);' in tap and
     's.Unavailable(State::NO_COMPUTE, s.why);' in body(SERVICE, 'bool Decide(Service& s)') and
     'if (skip == Cadence::Skip::STOPPED)\n  {\n    s.Unavailable(State::STOPPED, "");' in SERVICE,
     'both compute failures and a cost stop invalidate older passes')

# ---- the profiles in a file
ask = body(HPK, 'FILES::Answer AskYesNo(')
need(re.search(r'==\s+HELPERS::DialogResponse::CHOICE_YES\s+\? FILES::Answer::YES\s+: FILES::Answer::NO;', ask)
     is not None and 'CHOICE_NO' not in ask and 'CHOICE_CANCELLED' not in ask,
     'the question of the file: yes only where yes is chosen')
yn = read('xbmc/dialogs/GUIDialogYesNo.cpp')
need('dialog->m_defaultButtonId = CONTROL_NO_BUTTON;' in yn, 'the question opens on "no"')
shares = body(HPK, 'std::vector<CMediaSource> LocalShares()')
need('GetLocalDrives(shares);' in shares and 'GetRemovableDrives(shares);' in shares and
     re.search(r'Network|GetSources|smb|nfs|upnp|zeroconf', shares, re.I) is None,
     'a file chosen in local places only: the drives and the removable ones, not the network')
exp, imp = body(HPK, 'void ExportProfiles('), body(HPK, 'void ImportProfiles(')
need('ShowAndGetDirectory(LocalShares(),' in exp and 'FILES::Export(local, profiles,' in exp and
     'GetCurrentDateTime()' in exp, 'export: a folder chosen, a file named for the day')
need('ShowAndGetFile(LocalShares(), ".txt",' in imp and 'FILES::Import(' in imp and 'BackupPath()' in imp and
     'ValidIn(settings)' in imp and 'AskYesNo(' in imp, 'import: a file chosen, checked, asked, kept for undo')
need('CSpecialProtocol::TranslatePath(std::string("special://profile/") + FILES::BACKUP_NAME)' in
     body(HPK, 'std::string BackupPath()'), 'the copy before an import in the profile folder (/storage)')
und = body(HPK, 'void UndoImport(')
need('FILES::Undo(' in und and 'AskYesNo(' in und, 'undo: asked first')
ed = body(HPK, 'void Edit()')
need(re.search(r'const bool undo = FILES::HasBackup\(BackupPath\(\)\);\n    if \(undo\)\n      '
               r'items\.push_back\(FileText\(60783\)\);', ed) is not None and
     re.search(r'else if \(undo\)\n      UndoImport\(', ed) is not None,
     'the editor offers undo only where there is a copy')

# ---- (2.0) the question of an import names the profiles of the file and nothing else ("Night, Room"); the editor
# takes no name with [ or ] (ValidName()) and says why
q = re.search(r'\[before\]\(const std::vector<Profile>& read\)\n\s*\{\n(.*?)\n\s*\},', imp, re.S)
need(q is not None and re.search(r'names \+= \(names\.empty\(\) \? "" : ", "\) \+ p\.name;', q.group(1)) is not None and
     'Summary(' not in q.group(1) and 'FileText(60795), before, read.size(), names)' in q.group(1),
     'the question of an import: the names of the profiles of the file, on one line')
ren = body(HPK, 'std::string NameRefusal(')
need('CGUIUtils::GetHadesString(63101, 57751)' in ren and 'find_first_of("[]")' in ren and
     HPK.count('if (!ValidName(name) || !DETAIL::Decode(DETAIL::Encode(name)))\n          Tell(NameRefusal(name));') == 1 and
     HPK.count('if (ValidName(name) && DETAIL::Decode(DETAIL::Encode(name)))\n      p.name = name;\n    else if (!name.empty())\n'
               '      Tell(NameRefusal(name));') == 1 and 'name.size() > MAX_NAME' not in HPK and
     'name.size() <= MAX_NAME' not in HPK,
     'the editor: a name renamed or given to a new profile goes through ValidName(), and [ or ] is said')

# ---- (2.0) frames late for more than a second: the dialog says that what it shows is from before them
dec = body(SERVICE, 'bool Decide(Service& s)')
need(re.search(r'if \(s\.cadence\.Late\(tick\.now\) != s\.saidLate\)\n\s*\{\n\s*s\.saidLate = !s\.saidLate;\n'
               r'\s*s\.drawer\.Late\(s\.saidLate\);\n\s*\}', dec) is not None and
     's.cadence.Frame(tick)' in dec and 's.saidLate = false;' in OPEN,
     'the service tells the drawer when frames are late for more than a second, and when no longer')
need('  c.recovery = s.drawer.Recovery();' in SERVICE and
     'afar.shown.late = m_late || c.recovery != Recovery();' in SERVICE and
     's.late = m_late || c.recovery != Recovery();\n    s.generation = m_shown.generation + 1;' in SERVICE and
     re.search(r'void Late\(bool late\)\n\s*\{\n\s*std::unique_lock lock\(m_mutex\);\n\s*if \(m_late == late\)\n\s*return;\n'
               r'    m_late = late;\n    if \(!late\)\n    \{\n'
               r'      m_recovery\.fetch_add\(1, std::memory_order_relaxed\);\n      return;\n    \}\n'
               r'    if \(m_afar\.shown\.late != late\)\n    \{\n      m_afar\.shown\.late = late;\n'
               r'      m_afar\.generation\+\+;\n    \}\n'
               r'\s*if \(m_shown\.late == late\)\n\s*return;\n\s*m_shown\.late = late;\n\s*m_shown\.generation\+\+;', SERVICE)
     is not None, 'the drawer keeps it in what it shows, also in a pass drawn after it')
said = body(DLG, 'std::string CGUIDialogHadesScopes::Sentence() const')
need(0 <= said.find('if (m_shown.late && m_heldAt < 0)\n    return CGUIUtils::GetHadesString(63100, 57750);') < said.find('switch (TabOf(m_view))'),
     'the dialog says it before anything else of the picture')
need('    case State::WAITING:\n      // (or the frames have been late since it was opened)\n      return Text(m_shown.late ? 67564 : 60780);\n' in said,
     '... and where nothing was measured before them, that nothing is yet')
# (3.0) one sentence of what is measured, and never of what it is worth
need(re.search(r'if \(m_shown\.displayMaps && !m_shown\.lowLatency\)\n    return Text\(67225\);\n  if \(!m_shown\.hasInput\)\n'
               r'    return Text\(67226\);\n', said) is not None and
     said.find('Text(67226)') < said.find('switch (m_shown.verdict.told)'),
     'what the display does by itself, and a film that is not measured, are said as they are')

# ---- (2.0) the pictures drawn aside for the analyser: Dolby Vision as composed and as the settings saved map it, in
# the conversion, HDR10 adapted to a display and Low-Latency; each behind IsActive(), never for 3D
ASIDES = (
    ('int CWinSystemGbmGLESContext::RenderDVConversion(',
     r'  if \(HADES_SCOPES::IsActive\(\) && reconstructed && layer\.stereo == 0 &&\n'
     r'      m_stereoRole == KODI::UTILS::STEREO3D::Role::NONE\)\n'
     r'    ScopesAside\(\*m_dvConvertBridge, layer, enhancement, &metadata, nullptr, view, m_dvConvertMapping,\n'
     r'                m_dvConvertWithout, false, false\);\n'),
    ('int CWinSystemGbmGLESContext::RenderPlainMapping(',
     r'  if \(HADES_SCOPES::IsActive\(\) && mapped && layer\.stereo == 0 &&\n'
     r'      m_stereoRole == KODI::UTILS::STEREO3D::Role::NONE\)\n'
     r'    ScopesAside\(\*m_dvConvertBridge, layer, nullptr, nullptr, &drawn, view, m_dvConvertMapping,\n'
     r'                m_dvConvertWithout, false, true\);\n'),
)
for fn, rx in ASIDES:
    b = body(WS, fn)
    m = re.search(rx, b)
    need(m is not None and (fn.endswith('RenderDVConversion(') or b.find('HADES_SCOPES::TapInput(') < m.start()),
         fn.split('::')[1] + ' draws its picture aside behind IsActive(), never for 3D' +
         ('' if fn.endswith('RenderDVConversion(') else ', after its input is measured'))
dvb = body(WS, 'bool CWinSystemGbmGLESContext::RenderDVBridge(')
ll = re.search(r'  if \(HADES_SCOPES::IsActive\(\) && m_dvBridge->LowLatency\(\) && layer\.stereo == 0\)\n  \{\n'
               r'    const auto asideStart = std::chrono::steady_clock::now\(\);\n(.*?)\n  \}\n', dvb, re.S)
need(ll is not None and
     'if (ScopesAside(*m_dvBridge, layer, layerWithoutResidual ? nullptr : enhancement, &metadata, nullptr,\n'
     '                    view, m_dvLowLatencyMapping, m_dvLowLatencyWithout, true, analyserAsked))' in ll.group(1) and
     re.search(r'extraMs \+= std::chrono::duration<double, std::milli>\(std::chrono::steady_clock::now\(\) -\s+'
               r'asideStart\)', ll.group(1)) is not None and 'm_dvExtraWork = true;' in ll.group(1) and
     ll.start() < dvb.find('  DVGpuTimerMark(true);\n'),
     'Low-Latency draws its picture aside behind IsActive(), within the time of the frame\'s extra work (before '
     'DVGpuTimerMark(true))')
need(len(re.findall(r'\bScopesAside\(\*', WS)) == 3, 'the pictures drawn aside in those three places alone')
# (3.0.1) native Dolby Vision is read as it goes out: no frame is made otherwise because somebody looks, in the film or in the
# tunnel, but one that stands in a pause, that is drawn again to be read
flow, WSC = code(dvb), code(WS)
need('  const bool captured = FrameCaptured();\n  const bool overlayFree = PictureAlone(captured);\n' in flow and
     WSC.count('HADES_SCOPES::Due(') == 1 and
     '  const bool keeps = DVKeepsPicture(frame);\n'
     '  const bool analyserAsked = keeps && HADES_SCOPES::IsActive() && layer.stereo == 0;\n'
     '  if (keeps && !(analyserAsked && HADES_SCOPES::Due()))\n' in flow and
     '  const bool measured = overlayFree && !still && !upscaling;\n' in flow,
     'native Dolby Vision: a frame is made as it would be with nobody looking')
tunnel = code(body(WS, 'int CWinSystemGbmGLESContext::RenderHdr10Tunnel('))
need('  const bool alone = PictureAlone(FrameCaptured());\n'
     '  const bool atOnce = m_hdr10TunnelAtOnce.Takes(serial, alone, m_hdr10TunnelGuard.KeepsUp());\n' in tunnel and
     set(re.findall(r'HADES_SCOPES::(\w+)', tunnel)) <= {'IsActive', 'TapInput'},
     '... and so is one of HDR10 over the tunnel')
sent = code(body(WS, 'bool CWinSystemGbmGLESContext::SentPicture('))
need('!m_dvFrame' in sent and '!m_dvBridge->Sent(sent)' in sent and 'sent.raster[0] != width' in sent and
     sent.find('out.kind = Kind::PACKED;') < sent.find('out.kind = Kind::PLANES;') < sent.rfind('out.kind = Kind::PICTURE;') and
     re.search(r'\bgl[A-Z]\w*\(', sent) is None, '... said by the window system, with no call of GL')
# ... what is about to be lost is copied before it is, and counted only once the frame is on its way
present = code(body(WS, 'void CWinSystemGbmGLESContext::PresentRender('))
need(re.search(r'if \(!m_bRenderCreated\)\s+return;\n#ifdef HAVE_DVBRIDGE\n\s*struct CCount\n\s*\{\n'
               r'\s*bool accepted\{false\};\n\s*~CCount\(\) \{ HADES_SCOPES::Delivered\(accepted\); \}\n\s*\} count;\n\s*struct CRefreshed\n\s*\{\n\s*CWinSystemGbmGLESContext& window;\n'
               r'\s*~CRefreshed\(\) \{ window\.NoteRefresh\(\); \}\n\s*\} refreshed\{\*this\};\n[^#]*#endif', present) is not None and
     re.search(r'HADES_SCOPES::Leaves\(\);\n\s*const bool swapped = SwapOutputBuffers\(\);', present) is not None and
     re.search(r'if \(!ahead && swapped\)\n\s*\{\n\s*glFinish\(\);\n\s*HADES_SCOPES::CountForCommit\(\);\n\s*\}', present) is not None and
     WSC.count('HADES_SCOPES::Leaves(') == 1 and WSC.count('HADES_SCOPES::Delivered(') == 1 and
     WSC.count('HADES_SCOPES::CountForCommit(') == 2,
     'one provisional GPU pass after the swap, with publication gated by acceptance')
submit = code(body(SERVICE, 'void CountForCommit()'))
delivery = code(body(SERVICE, 'void Delivered(bool accepted)'))
need('s.contexts' not in submit and 's.taken->counted = id;' in submit and
     'if (!s.taken || s.taken->counted || !s.engine)' in submit and
     re.search(r'if \(accepted\)\s*\{\s*CountForCommit\(\);\s*if \(s.taken && s.taken->counted\)\s*'
               r's.contexts\[\*s.taken->counted\] = std::move\(s.taken->context\);\s*\}', delivery) and
     'else if (!s.taken->counted && s.engine)' in delivery and 's.engine->Abandon();' in delivery and
     's.taken.reset();' in delivery and
     re.search(r'presented = FlipDVBridgePage\(m_outputHandover, false, &flip\);\s*count.accepted = presented;', present) and
     'count.accepted = !fellBack;' in present and 'count.accepted = PresentDVMenus(rendered);' in present and
     present.count('count.accepted =') == 4,
     'a rejected frame cannot reach the graph or erase an older accepted pass')
# (3.1) an SDR video under the menus in Dolby Vision is in the picture sent only as the menus are composited: measured
# there, over nothing but itself, and published only if the display took the frame
menus = code(body(WS, 'bool CWinSystemGbmGLESContext::PresentDVMenus('))
under = code(body(WS, 'void CWinSystemGbmGLESContext::DVMenusDrawSdrVideo('))
later = code(body(WS, 'bool CWinSystemGbmGLESContext::MeasureWithMenus('))
need('if (!m_dvMenus || !m_dvMenusSdr || m_dvMenusSdrDrawn != m_dvMenusSdrPass)\n    return false;' in later and
     0 <= under.find('DrawSdrVideoInto(') < under.find('std::exchange(m_dvMenusMeasure, nullptr)') < under.find('measure();') and
     re.search(r'm_dvMenusMeasuring = true;\s+measure\(\);\s+m_dvMenusMeasuring = false;', under) is not None and
     re.search(r'if \(m_dvMenusMeasuring\)\s*\{\s*out\.kind = Kind::PICTURE;\s*'
               r'out\.framebuffer = m_dvBridge->GetPQFramebuffer\(\);\s*out\.topFirst = true;', sent) is not None and
     '++m_dvMenusSdrPass;\n  m_dvMenusMeasure = nullptr;' in code(body(WS, 'void CWinSystemGbmGLESContext::DVMenusUpdate()')),
     'an SDR video under the menus in Dolby Vision measured in the picture sent, before the interface goes over it')
need(re.search(r'glFinish\(\);\s*HADES_SCOPES::CountForCommit\(\);', menus) is not None and
     re.fullmatch(r'(?s).*DVMenusEnd\("a frame of them could not be packed or was refused by the driver", true\);\s*'
                  r'return false;.*return true;\s*\}?\s*', menus) is not None and menus.count('return true;') == 1,
     '... and shown only where the display took that frame')
need('c.lowLatency = c.displayMaps && gbm->SentLowLatency();' in code(tap),
     'Low-Latency said from the output itself, also where nothing is drawn aside')
need(re.search(r'HADES_SCOPES::DrawnOver\(\);\n\s*const auto target = m_dvBridge->GetPQFramebuffer\(\);',
               code(body(WS, 'bool CWinSystemGbmGLESContext::BeginDVBridgeHDROverlays('))) is not None and
     re.search(r'HADES_SCOPES::DrawnOver\(\);\n\s*glGetIntegerv\(GL_FRAMEBUFFER_BINDING, &previousFramebuffer\);',
               code(body(WS, 'void CWinSystemGbmGLESContext::CompositeGui('))) is not None,
     'the film copied before the menus are drawn over it, in the two places where they are')
need(all(re.search(r'\{\n  if \(!IsActive\(\)\)\n    return(?: false)?;\n', body(SERVICE, sig))
         for sig in ('bool Due()', 'static void Keep(bool over)', 'void CountForCommit()', 'void Delivered(bool accepted)')) and
     '  return s.open && Decide(s);\n' in body(SERVICE, 'bool Due()') and
     'Keep(true);' in body(SERVICE, 'void DrawnOver()') and 'Keep(false);' in body(SERVICE, 'void Leaves()'),
     'each of them nothing while it is closed')
need(re.search(r'  if \(HADES_SCOPES::IsActive\(\)\)\s+HADES_SCOPES::Drawing\(m\.serial\);\n', code(RM)) is not None and
     's.taken->context.serial != serial' in body(SERVICE, 'void Drawing(uint64_t serial)'),
     'the picture of each frame told before it is drawn, and one that never went out let go')
decides = body(SERVICE, 'bool Decide(Service& s)')
need(all('  tick.%s;\n' % x in decides for x in
         ('now = NowUs()', 'periodUs = PeriodUs()', 'paused = Paused()', 'ready = s.engine->Ready()', 'picture = s.serial', 'afar = afar',
          'busy = s.engine->Busy() || s.drawer.Behind()', 'filmUs = FilmUs()', 'ahead = g_room.Ahead()',
          'wanted = !afar || tick.now - s.passAt >= (more ? AFAR_LEAST_US : AFAR_EVERY_US)')) and
     '  const bool afar = !(who & DIALOG);\n  // (as many as a phone takes; the room of the speakers alone, one now and then)\n'
     '  const bool more = (who & AFAR) && s.drawer.AfarWants();\n  if (afar && s.stoppedIn == VideoNow())\n    s.cadence.Wary();\n'
     in decides and '    if (afar && s.cadence.StoppedNow())\n      s.stoppedIn = VideoNow();\n' in decides and
     re.search(r'(?<!!s\.engine \|\| s\.failed\)\n    )return false;', decides[:decides.find('s.cadence.Frame(tick)')]) is None,
     'every frame told to the cadence, whoever looks: one that is not is taken for a late one; the video where it was '
     'stopped for somebody afar remembered')
# the film goes first: what its frames take is told, and somebody afar gets a picture only where it fits beside them
need('return g_room.Film() * 1000.0;' in body(SERVICE, 'double FilmUs()') and
     's.cadence.Cost(pass.output.density, pass.gpuUs, pass.withFrameUs);' in SERVICE, 'what the film and each pass take told to it')
collects = body(WS, 'void CWinSystemGbmGLESContext::DVGpuTimerCollect()')
need('    if (timer.film)\n      HADES_SCOPES::FrameTimed(ms, *timer.film, m_dvAheadShown);\n' in collects and
     'HADES_SCOPES::FrameTimed(ms, HADES_SCOPES::FilmFrame::DIRECT, false);' in
     body(WS, 'void CWinSystemGbmGLESContext::ConvTimerCollect()') and
     'DVFilmFrame(!still && !reused, overlayFree);\n    DVGpuTimerTag(' in dvb and
     'DVFilmFrame(!reused, alone);\n  DVGpuTimerTag(' in tunnel and
     re.search(r'm_dvBridge->Direct\(\) \? FilmFrame::DIRECT\s+: alone\s+\? FilmFrame::PICTURE\s+: FilmFrame::COVERED;', WS) is not None and
     '      if (video != videoNumber)\n        g_room.Another();\n' in SERVICE and
     WS.count('HADES_SCOPES::FramesForgotten();') == 2, 'the time of the frames of the film told, and forgotten with its output')
tap = body(SERVICE, 'void TapOutput(')
need(re.search(r'if \(video != videoNumber \|\| boundary != discardedThrough\)\n    \{\n'
               r'      if \(cadence\.Cut\(video != videoNumber, decided\)\)\n        stoppedIn\.reset\(\);\n', SERVICE) is not None,
     'a seek and another video told to the cadence')
aside = body(SERVICE, 'bool TapAside(')
need(re.search(r'\)\n\{\n  if \(!IsActive\(\)\)\n    return false;\n  Service& s = Get\(\);\n'
               r'  if \(!s\.open \|\| !s\.engine \|\| s\.failed\)\n    return false;\n', aside) is not None,
     'TapAside(): nothing while it is closed, nor before its engine is made by a frame')
sa = body(WS, 'bool CWinSystemGbmGLESContext::ScopesAside(')
need('[this] { ScopesAsideRelease(); });' in sa and
     re.search(r'void CWinSystemGbmGLESContext::ScopesAsideRelease\(\)\n\{\n  if \(m_dvConvertBridge\)\n'
               r'    m_dvConvertBridge->DropAside\(\);\n  if \(m_dvBridge\)\n    m_dvBridge->DropAside\(\);\n\}', WS)
     is not None, 'its renderers let go with the engine (LetGo())')
DVBG = read(VR + 'DVBridgeGLES.cpp')
need('  DropAside();\n  dvbridge_renderer_destroy(m_renderer);\n' in body(DVBG, 'CDVBridgeGLES::~CDVBridgeGLES()'),
     '... and with the bridge, before the renderer whose LUT and upscaler they take')
need(re.search(r'void CDVBridgeGLES::DropAside\(\)\n\{\n  for \(dvbridge_renderer\*& aside : m_aside\)\n', DVBG)
     is not None and DVBG.count('dvbridge_renderer_create_hdr10(') >= 1 and
     re.search(r'dvbridge_render_aside\(\n?\s*aside, m_renderer,', DVBG) is not None,
     'the bridge draws aside with renderers of its own (dvbridge_render_aside(), from its renderer)')
RH = read('tools/dvbridge/dvbridge_render.h')
need('bool dvbridge_render_aside(struct dvbridge_renderer *aside, const struct dvbridge_renderer *main,' in RH and
     '(struct dvbridge_renderer *)main' not in read('tools/dvbridge/dvbridge_render.c'),
     'dvbridge_render_aside(): nothing of the main renderer written (const)')
# the settings saved: none of a profile's; the mapping without the profile made only where the profile changed it
need('constexpr unsigned int SETTINGS_SAVED = std::numeric_limits<unsigned int>::max();' in
     read('xbmc/settings/HadesProfilesKodi.h') and
     re.search(r'std::optional<int> Override\(const char\* setting, unsigned int video\)\n\{\n'
               r'  if \(t_asIf && video != SETTINGS_SAVED\)\n  \{\n(?:    .*\n)+  \}\n'
               r'  std::unique_lock lock\(g_lock\);\n  if \(video == SETTINGS_SAVED\)\n'
               r'    return g_trial\.Shows\(\) \? ValueFor\(\*g_trial\.Base\(\), setting\) : std::nullopt;\n', HPK) is not None,
     'the settings saved asked of the profiles: none of a profile\'s (SETTINGS_SAVED), or (3.0) what was there before '
     'a value that is being tried; and never what a line of the page asks as if there was another profile (CAsIf)')
need('m_dvConvertWithout.mapping = profiled ? make(true, nullptr) : dvbridge_hdr10_mapping{};' in WS and
     'm_dvConvertWithout.mapping = profiled ? m_dvConvertMake(true, nullptr) : dvbridge_hdr10_mapping{};' in WS and
     'm_dvLowLatencyWithout.profiled = profiled && mapping.enabled;' in WS,
     'the mapping without the profile made where the mapping is taken, and only where a profile changed it')
# the planes of Kodi's own renderer, measured before they are drawn: one load while it is closed, a whole picture
# (not a field), nothing of them changed
rend = body(LR, 'bool CLinuxRendererGLES::Render(unsigned int flags, int index)')
k = rend.find('    if (HADES_SCOPES::IsActive() && m_currentField == FIELD_FULL)\n      TapScopesInput(index);\n')
need(k >= 0 and k < rend.find('    Lut3dTake();\n') and LR.count('TapScopesInput(index);') == 1,
     'Kodi\'s renderer measures its planes behind IsActive(), a whole picture only, before it draws them')
tsi = code(body(LR, 'void CLinuxRendererGLES::TapScopesInput(int index)'))
need(tsi.count('HADES_SCOPES::TapKodiInput(') == 1 and re.search(r'\bgl[A-Z]\w*\(', tsi) is None and
     code(LR).count('HADES_SCOPES::TapKodiInput(') == 1,
     '... reading the names of its textures, no call of GL (nothing of them changed)')
VAH, VAC = read(VR + 'HwDecRender/RendererVAAPIGLES.h'), read(VR + 'HwDecRender/RendererVAAPIGLES.cpp')
vsp = code(body(VAC, 'bool CRendererVAAPIGLES::ScopesPlanes(HADES_SCOPES::InputSource& in) const'))
need('virtual bool ScopesPlanes(HADES_SCOPES::InputSource& in) const;' in read(VR + 'LinuxRendererGLES.h') and
     'bool ScopesPlanes(HADES_SCOPES::InputSource& in) const override;' in VAH and
     all('case VA_FOURCC_%s:' % f in vsp for f in ('NV12', 'P010', 'P012', 'P016')) and
     re.search(r'\bgl[A-Z]\w*\(', vsp) is None,
     '... and the VAAPI renderer says how its textures hold the picture (4:2:0, no call of GL)')
kin = body(SERVICE, 'void TapKodiInput(')
need(re.search(r'\)\n\{\n  if \(!IsActive\(\)\)\n    return;\n  Service& s = Get\(\);\n'
               r'  if \(!s\.open \|\| !s\.engine \|\| s\.failed \|\| s\.inputMeasured\)\n    return;\n', kin) is not None,
     'TapKodiInput(): nothing while it is closed, before its engine is made, or where the bridge measured the input')

# ---- the strings: those of #60750-#60799 in English (the core, Estuary) and in Spanish (Estuary), each one used
po = {
    'core en_gb': read('addons/resource.language.en_gb/resources/strings.po'),
    'en_gb': read('addons/skin.estuary/language/resource.language.en_gb/strings.po'),
    'es_es': read('addons/skin.estuary/language/resource.language.es_es/strings.po'),
    'es_ar': read('addons/skin.estuary/language/resource.language.es_ar/strings.po'),
    'es_mx': read('addons/skin.estuary/language/resource.language.es_mx/strings.po'),
}


def entries(text):
    out = {}
    for m in re.finditer(r'msgctxt "#(\d+)"\n(?:#[^\n]*\n)*msgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"', text):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


E = {k: entries(v) for k, v in po.items()}
RANGE = [60750, 60766, *range(60770, 60800)]
for k, e in E.items():
    have = [i for i in RANGE if i in e]
    twice = [i for i in have if len(e[i]) > 1]
    need(have == RANGE and not twice and not [i for i in range(60751, 60770) if i in e and i not in RANGE],
         k + ': #60750, #60766 and #60770-#60799, each once, and none of those that nothing says (' + str(len(have)) +
         ', twice: ' + str(twice) + ')')
same = [i for i in RANGE if i in E['core en_gb'] and i in E['en_gb'] and E['core en_gb'][i][0][0] != E['en_gb'][i][0][0]]
need(not same, 'the core and Estuary say the same in English: ' + str(same))
for k in ('es_es', 'es_ar', 'es_mx'):
    bad = []
    for i in RANGE:
        if i not in E[k]:
            continue
        en, es = E[k][i][0]
        if not es or es == en and re.search('[a-z]{4}', en):
            bad.append((i, 'not translated'))
        if sorted(re.findall(r'\{\d\}', en)) != sorted(re.findall(r'\{\d\}', es)):
            bad.append((i, 'placeholders'))
        if en.count('[CR]') != es.count('[CR]'):
            bad.append((i, 'lines'))
        if k != 'es_es' and re.search(r'\bvídeos?\b', es, re.I):
            bad.append((i, 'vídeo'))
        if k == 'es_es' and re.search(r'\bvideos?\b', es):
            bad.append((i, 'video'))
    need(not bad, k + ': translated, with the same placeholders and lines: ' + str(bad[:6]))
used = set()
for text in (DLG, HPK, SERVICE, read('system/settings/settings.xml'), read('addons/skin.estuary/xml/Variables.xml'),
             read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')):
    used |= {int(x) for x in re.findall(r'\b(607[5-9]\d)\b', text)}
need(used == set(RANGE), 'every string of theirs used, and none that is not there: ' + str(sorted(set(RANGE) ^ used)))

# ---- (3.0) the strings of the window: #67200-#67251 in the core, their Spanish in system/language-overlay
own = {i: e for i, e in E['core en_gb'].items() if 67200 <= i <= 67251}
need(own and all(len(e) == 1 for e in own.values()), 'core en_gb: #67200-#67251, each once (%d)' % len(own))
for lang in ('es_es', 'es_ar', 'es_mx'):
    there = entries(read('system/language-overlay/resource.language.%s/strings.po' % lang))
    bad = []
    for i, e in own.items():
        en, es = e[0][0], there.get(i, [('', '')])[0]
        if es[0] != en or not es[1] or sorted(re.findall(r'\{\d\}', en)) != sorted(re.findall(r'\{\d\}', es[1])):
            bad.append(i)
        elif re.search(r'\bvideos?\b' if lang == 'es_es' else r'\bvídeos?\b', es[1], re.I):
            bad.append((i, 'video'))
    need(not bad, 'overlay ' + lang + ': the window translated, with the same placeholders: ' + str(bad[:6]))
says = {int(x) for x in re.findall(r'\b(672[0-4]\d|6725[01])\b', DLG + read('system/settings/settings.xml') + PANEL)}
says |= set(range(67200, 67205))  # (its views: Text(67200 + i))
need(says == set(own), 'every string of the window used, and none that is not there: ' + str(sorted(says ^ set(own))))

# ---- (2.0) their strings: #63100-#63101 in the core, #57750-#57751 in Estuary, in English and Spanish
LATE_IDS = [(63100, 57750), (63101, 57751)]
for core, est in LATE_IDS:
    c = re.search(r'msgctxt "#%d"\nmsgid "([^"\n]+)"\nmsgstr ""\n' % core, po['core en_gb'])
    need(c is not None and po['core en_gb'].count('msgctxt "#%d"' % core) == 1, 'core en_gb: #%d, once' % core)
    for k in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        e = re.search(r'msgctxt "#%d"\nmsgid "([^"\n]+)"\nmsgstr "([^"\n]*)"\n' % est, po[k])
        good = e is not None and po[k].count('msgctxt "#%d"' % est) == 1 and c is not None and e.group(1) == c.group(1)
        good = good and (e.group(2) == '' if k == 'en_gb' else e.group(2) not in ('', e.group(1)))
        need(good, k + ': #%d as the core #%d, %s' % (est, core, 'in English' if k == 'en_gb' else 'translated'))

# ---- (2.0) the strings of the points of measure added: #63250-#63256 in the core, #57840-#57846 in Estuary, in
# English and Spanish (the same placeholders; "video" in Argentina and Mexico), each said by the dialog
for i in range(7):
    core, est = 63250 + i, 57840 + i
    c = re.search(r'msgctxt "#%d"\nmsgid "([^"\n]+)"\nmsgstr ""\n' % core, po['core en_gb'])
    need(c is not None and po['core en_gb'].count('msgctxt "#%d"' % core) == 1 and
         '; translated in Estuary (#%d)' % est in po['core en_gb'], 'core en_gb: #%d, once, its Estuary number said' % core)
    for k in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        e = re.search(r'msgctxt "#%d"\nmsgid "([^"\n]+)"\nmsgstr "([^"\n]*)"\n' % est, po[k])
        good = e is not None and po[k].count('msgctxt "#%d"' % est) == 1 and c is not None and e.group(1) == c.group(1)
        if good and k != 'en_gb':
            es = e.group(2)
            good = es not in ('', e.group(1)) and sorted(re.findall(r'\{\d\}', es)) == sorted(
                re.findall(r'\{\d\}', e.group(1))) and (k == 'es_es' or not re.search(r'\bvídeos?\b', es, re.I))
        elif good:
            good = e.group(2) == ''
        need(good, k + ': #%d as the core #%d, %s' % (est, core, 'in English' if k == 'en_gb' else 'translated'))
    need(re.search(r'GetHadesString\(%d,\s*%d\)' % (core, est), DLG) is not None,
         'the dialog says #%d (#%d)' % (core, est))

# ---- (3.0) the light of the last pictures, for the page: kept only while somebody asks, before it is decided whether this
# frame is measured; it goes on while the measuring rests, and never from one film, or place of it, to another
KEEP, TAP, GONE = code(body(SERVICE, 'bool KeepLight(')), code(body(SERVICE, 'void TapOutput(')), code(SERVICE)
need('NowUs() - s.lastAsked > PICTURE_ASKED_US' in KEEP and KEEP.find('s.lastAsked') < KEEP.find('LightOfCurve()') and
     0 < TAP.find('lightAsked = KeepLight(') < TAP.find('if (!Decide(s))') and 'c.lightAsked = lightAsked;' in TAP, 'the last pictures: only while asked for, measured or not')
need(re.search(r'if \(state == State::STOPPED\)\s*return;\s*const std::lock_guard lock\(lastLock\);\s*last\.Clear\(\);', GONE) is not None,
     'the last pictures: gone with the film and with a seek, not with a rest')
METERS = code(body(read('xbmc/network/hadesweb/WebPicture.cpp'), 'CVariant Meters('))
WEB = read('xbmc/network/hadesweb/WebPicture.cpp')
TELL, LAST_ONES = code(body(WEB, 'Told Tell(')), code(body(WEB, 'void LastOnes('))
GIVE = ' '.join(code(body(read('xbmc/network/hadesweb/Live.cpp'), 'bool CLive::Give(')).split())
need('AskLastPictures()' in LAST_ONES and 'TakeLastPictures(' in LAST_ONES and 0 < METERS.find('LastOnes(') < METERS.find('TakeAfar(') and
     re.search(r'if \(ask\.graphs & LiveAsk::LAST\)\s*LastOnes\(', TELL) is not None and 0 < TELL.find('LastOnes(') < TELL.find('if (newer)') and
     'else if (video && ask.graphs & LiveAsk::LAST) told = m_source.Tell(ask, false, false);' in GIVE,
     'the last pictures: told also while nothing is measured, to a page of now (Op::LIVE) and to one of 3.0 (Op::METERS)')

# ---- (3.0) the black bars of a film in no number: the input and the comparison are counted in the rows of the picture
# that the output has, those of the frame before, and a pass whose bars changed on the way is dropped
SVC = ' '.join(code(read('xbmc/cores/VideoPlayer/VideoRenderers/HadesScopesService.cpp')).split())
need(SVC.count('ClipShown(p, s.picture.first, s.picture.second); return s.engine->MeasureInput(in, p, compare);') == 1,
     'the input and the comparison are counted without the black bars too')
need(SVC.count('const auto picture = PictureShown(renderer, gfx); const bool moved = picture != std::exchange(s.picture, '
               'picture); if (moved && (s.inputMeasured || s.compare == Compare::MEASURED)) { s.engine->Abandon(); '
               'EndFrame(s); return; }') == 1 and
     0 < SVC.find('if (moved && (s.inputMeasured') < SVC.find('!s.engine->Take(find, params)'),
     'a pass whose black bars changed between its input and its output is dropped')

# ---- (3.0.1) what the GPU needs for it is made before the first picture of a video, for who uses it, and what the first pass
# takes is not taken for what a pass does
SETUP = ' '.join(code(RM[RM.find('bool CRenderManager::Configure()'):]).split())
need('m_pRenderer->Update(); if (!m_startSkips.FirstShown()) HADES_SCOPES::Prepare();' in SETUP,
     'the programs are made before the first picture')
need('if (!s.used && !XFILE::CFile::Exists(USED_FILE)) return;' in SVC, '... only where the analyser was used once')
need('const bool first = s.back == 1;' in SVC and 'if (!forSize && !first) s.cadence.Cost(' in SVC,
     'the first pass does not say what a pass takes')
need(0 < SVC.find('if (who & AWAY) s.engine->WantSmall();') < SVC.find('tick.ready = s.engine->Ready();'),
     'the small picture has its program before a pass is made for somebody afar')
need('constexpr unsigned AWAY = AFAR | ROOM | SCENE;' in SERVICE, '... a phone, the room of the speakers and a scene')
need('both ? ChangedOnTheWay(m_sound.headphones) : ""' in SOUND and
     'if (std::string said = Said("hades.audio.changed"); !said.empty() || !headphones) return said;' in ' '.join(SOUND.split()) and
     'AE::EARS::RoomOf(engine ? engine->BinauralRoom() : 0)' in SOUND,
     'the room of the headphones is said without the playback information, which writes the other changes only while it is open')

print('SCOPES-SRC ' + ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
