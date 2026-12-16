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
# chosen, kept before an import in the profile folder; and the strings #60750-#60799 in English and Spanish.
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
HPK = read('xbmc/settings/HadesProfilesKodi.cpp')

# ---- the setting: for experts, off by default
root = ET.fromstring(read('system/settings/settings.xml'))
s = root.find(".//setting[@id='videoplayer.hadesscopes']")
need(s is not None, 'settings.xml: videoplayer.hadesscopes')
if s is not None:
    need(s.get('type') == 'boolean' and s.get('label') == '60750' and s.get('help') == '60751',
         'the setting: a switch, label #60750, help #60751')
    need(s.findtext('level') == '3', 'the setting: at the expert level (3)')
    need(s.findtext('default') == 'false', 'the setting: off by default')
    conds = [c.text for c in s.findall('./requirement/and/condition')]
    need(sorted(conds) == ['HAS_GLES', 'HAVE_GBM'], 'the setting: GBM and GLES only (the platform of the bridge)')
reset = body(read('xbmc/settings/DisplaySettings.cpp'), 'constexpr std::string_view HADES_RESET[] = {')
need('"videoplayer.hadesscopes",' in reset, 'the reset of Hades puts the setting back (HADES_RESET)')
need(re.search(r'if \(labelId == 60750 \|\| labelId == 60751\)\n\s+return CGUIUtils::GetHadesString\(labelId, labelId\);',
               read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')) is not None,
     'the label and help of the setting from the core strings, the same numbers in Estuary')

# ---- closed: one relaxed load of an atomic, and nothing else
need(re.search(r'extern std::atomic<bool> g_active;\ninline bool IsActive\(\)\n\{\n'
               r'  return g_active\.load\(std::memory_order_relaxed\);\n\}', SERVICE_H) is not None,
     'IsActive(): inline, one relaxed load of an atomic')
taps_out = re.findall(r'HADES_SCOPES::TapOutput\(', RM)
need(len(taps_out) == 1 and re.search(
    r'  if \(presented\)\n    ServiceVideoCaptures\(\);\n#ifdef HAVE_DVBRIDGE\n(?:  //[^\n]*\n)*'
    r'  if \(presented && HADES_SCOPES::IsActive\(\)\)\n    HADES_SCOPES::TapOutput\(\*m_pRenderer\);\n#endif\n',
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
for name, text in (('RenderManager.cpp', RM), ('WinSystemGbmGLESContext.cpp', WS)):
    used = set(re.findall(r'HADES_SCOPES::(\w+)', code(text)))
    need(used <= {'IsActive', 'TapOutput', 'TapInput'},
         name + ': nothing of the analyser but IsActive(), TapOutput() and TapInput() (' + ' '.join(sorted(used)) + ')')
others = []
for top, _, files in os.walk(os.path.join(K, 'xbmc')):
    for f in files:
        if f.endswith(('.cpp', '.h')) and not f.startswith('HadesScopes'):
            t = open(os.path.join(top, f), encoding='utf-8', errors='replace').read()
            if re.search(r'HADES_SCOPES::Tap(Output|Input)\(', t) and f not in ('RenderManager.cpp',
                                                                                 'WinSystemGbmGLESContext.cpp'):
                others.append(f)
need(not others, 'no other caller of the measures: ' + ' '.join(others))
need(SERVICE.count('g_active = true;') == 1 and 'g_active = true;' in body(SERVICE, 'void Open(WaveMode mode)'),
     'the atomic set only where the dialog opens it')
tap = body(SERVICE, 'void TapOutput(CBaseRenderer& renderer)')
need(SERVICE.count('std::make_unique<CEngine>()') == 1 and 'std::make_unique<CEngine>()' in tap and
     tap.find('if (!s.open)') < tap.find('std::make_unique<CEngine>()'),
     'the engine (its GL objects) made only by a frame while the analyser is open')
need(re.search(r'  if \(!s\.open\)\n  \{\n(?:    //[^\n]*\n)*    if \(s\.engine\)\n      s\.engine->Release\(\);\n'
               r'    s\.engine\.reset\(\);\n    s\.contexts\.clear\(\);\n    g_active = false;\n    return;\n  \}', tap)
     is not None, 'closed: the next frame lets go of all of it, and the atomic goes back to false')
close = body(SERVICE, 'void Close()')
need('s.drawer.Stop();' in close and 's.engine->Release();' in close,
     'Close(): its thread stopped, its GL objects let go on the render thread')
need(SERVICE.count('std::thread(') == 1, 'one thread of its own')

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
        if bound_draw not in ('m_copyFbo', 'static_cast<GLuint>(m_draw)'):
            writes_ok = False
            print('  drawn into: ' + bound_draw)
    if re.search(r'\bgl(TexStorage2D|TexParameteri|TexParameterf)\(', line) and bound_tex != 'm_copy':
        writes_ok = False
        print('  a texture changed while bound: ' + str(bound_tex))
    m = re.search(r'glFramebufferTexture2D\([^;]*?, (\w+), 0\);', line)
    if 'glFramebufferTexture2D(' in line and not (m and m.group(1) == 'm_copy' and bound_draw == 'm_copyFbo'):
        writes_ok = False
        print('  attached: ' + line.strip())
    if 'glBlitFramebuffer(' in line and bound_draw != 'm_copyFbo':
        writes_ok = False
        print('  blit into: ' + str(bound_draw))
need(writes_ok, 'the engine writes only into its own copy: textures changed, attached and blitted into')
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
need(all(x in allowed for x in ('GetBool(SETTING)', 'IsPlayingVideo()', '== WINDOW_FULLSCREEN_VIDEO')),
     'the dialog only with the setting on, over a video that plays full screen')
need('static constexpr const char* SETTING = "videoplayer.hadesscopes";' in read('xbmc/dialogs/GUIDialogHadesScopes.h'),
     'the dialog reads the setting')
need(re.search(r'if \(!m_closing && !Allowed\(\)\)', body(DLG, 'void CGUIDialogHadesScopes::FrameMove()')) is not None,
     'the dialog closes itself when the video stops, leaves full screen or the setting goes off')
need('return Allowed();' in body(DLG, 'bool CGUIDialogHadesScopes::CanBeActivated() const'),
     'the dialog cannot be opened otherwise (ActivateWindow)')
need('HADES_SCOPES::Open(' in body(DLG, 'void CGUIDialogHadesScopes::OnInitWindow()') and
     'HADES_SCOPES::Close();' in body(DLG, 'void CGUIDialogHadesScopes::OnDeinitWindow('),
     'the measures open and close with the dialog')
cyc = body(DLG, 'void CGUIDialogHadesScopes::Cycle()')
need(re.search(r'if \(Allowed\(\)\)', cyc) is not None, 'the key opens the dialog only where it is allowed')
need(re.search(r'DVBridge|RenderManager|WinSystemGbm|SetHDR|SetVideoSettings|SetRenderViewMode|dvbridge_', code(DLG))
     is None, 'the dialog has nothing of the bridge, the renderer or the signal')
need('Image' in DLG and 'DrawQuad(' in DLG, 'the dialog draws its pictures with the GUI')

# ---- its window, key and button
ids = read('xbmc/guilib/WindowIDs.h')
need(re.search(r'#define WINDOW_DIALOG_HADES_SCOPES 10198\n', ids) is not None and ids.count(' 10198') == 1,
     'its window: 10198, an id of its own')
need('{"hadesscopes", WINDOW_DIALOG_HADES_SCOPES},' in read('xbmc/input/WindowTranslator.cpp'),
     'its window named hadesscopes')
gwm = read('xbmc/guilib/GUIWindowManager.cpp')
need('#ifdef HAVE_DVBRIDGE\n  Add(new CGUIDialogHadesScopes);\n#endif\n' in gwm and
     '#ifdef HAVE_DVBRIDGE\n    DestroyWindow(WINDOW_DIALOG_HADES_SCOPES);\n#endif\n' in gwm,
     'its window made and let go with the others, with the bridge')
need(re.search(r'if\(ENABLE_DVBRIDGE\)\n  list\(APPEND SOURCES GUIDialogHadesScopes\.cpp\)',
               read('xbmc/dialogs/CMakeLists.txt')) is not None and
     'list(APPEND SOURCES HadesScopesGL.cpp HadesScopesService.cpp)' in read(VR + 'CMakeLists.txt'),
     'built with the bridge')
need(re.search(r'else if \(paramlow == "hadesscopes"\)\n  \{\n    CGUIDialogHadesScopes::Cycle\(\);\n  \}',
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
     '<visible>System.GetBool(videoplayer.hadesscopes)</visible>' in b.group(0) and
     'osd/fullscreen/buttons/scopes.png' in b.group(0),
     'the button of the video OSD of Estuary, only where the setting is on')
taken = 0
for top, _, files in os.walk(os.path.join(K, 'addons/skin.estuary/xml')):
    for f in files:
        taken += len(re.findall(r'id="70057"', open(os.path.join(top, f), encoding='utf-8').read()))
need(taken == 1, 'id 70057 used once in Estuary')
need('<value condition="Control.HasFocus(70057)">$ADDON[skin.estuary 60750]</value>' in
     read('addons/skin.estuary/xml/Variables.xml'), 'the button says what it is')
fb = read('system/hades/scopes/DialogHadesScopes.xml')
need(fb != '' and all('id="%d"' % i in fb for i in (10, 11, 12, 13)), 'the window of every skin, with its four graphs')
shown_words = set(re.findall(r'Window\.Property\(hades\.scopes\.(\w+)\)', fb))
set_words = set(re.findall(r'SetProperty\("hades\.scopes\.(\w+)"', DLG))
need(shown_words and shown_words == set_words,
     'the window shows each word the dialog sets, and only those: ' + str(sorted(shown_words ^ set_words)))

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

# ---- the strings: #60750-#60799 in English (the core, Estuary) and in Spanish (Estuary), each one used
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
RANGE = range(60750, 60800)
for k, e in E.items():
    have = [i for i in RANGE if i in e]
    twice = [i for i in have if len(e[i]) > 1]
    need(len(have) == 50 and not twice, k + ': #60750-#60799, each once (' + str(len(have)) + ', twice: ' +
         str(twice) + ')')
same = [i for i in RANGE if i in E['core en_gb'] and i in E['en_gb'] and E['core en_gb'][i][0][0] != E['en_gb'][i][0][0]]
need(not same, 'the core and Estuary say the same in English: ' + str(same))
for k in ('es_es', 'es_ar', 'es_mx'):
    bad = []
    for i in RANGE:
        if i not in E[k]:
            continue
        en, es = E[k][i][0]
        if not es or es == en and re.search('[a-z]{4}', en) and i not in (60767,):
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
need(sorted(set(RANGE) - used) == [], 'every string of #60750-#60799 used: not used ' + str(sorted(set(RANGE) - used)))

print('SCOPES-SRC ' + ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
