# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: a result or a report on a system with no USB drive to plug in (LibreELEC-settings-9116), with stand-ins for
# Kodi: "Share my results" keeps its line in the folder of the logs too (hades-results.txt, which Samba shares as
# Logfiles) and says so, and where no USB drive is found it says where the file is and how to take it over the
# network, as before where it cannot be kept, and with a USB drive it is copied as before; the A/B comparison says
# where its clip is; the settings name the share and the way to turn Samba on; and the strings in English and in
# Spanish (the same English text in each, each %s kept, the menu path as the other strings say it).
# usage: check_nousb_test.py <resources/lib of the add-on>
import importlib
import json
import os
import re
import shutil
import sys
import tempfile
import types

LIB = sys.argv[1]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


class Dialog:
    script = []
    shown = []

    def _next(self, kind, *a):
        Dialog.shown.append((kind,) + a)
        if not Dialog.script:
            raise AssertionError('no answer scripted for %s %r' % (kind, a[:1]))
        want, answer = Dialog.script.pop(0)
        if want != kind:
            raise AssertionError('asked %s, the script has %s' % (kind, want))
        return answer

    def textviewer(self, h, t):
        Dialog.shown.append(('textviewer', h, t))

    def ok(self, h, t):
        Dialog.shown.append(('ok', h, t))

    def select(self, h, items, **kw):
        return self._next('select', h, items)

    def yesno(self, h, t, **kw):
        return self._next('yesno', h, t)


class Monitor:
    def abortRequested(self):
        return False

    def waitForAbort(self, t=0):
        return False


class Window:
    def __init__(self, n):
        pass

    def setProperty(self, k, v):
        pass

    def clearProperty(self, k):
        pass

    def getProperty(self, k):
        return ''


xbmc = types.SimpleNamespace(Player=lambda: None, getLocalizedString=lambda n: 'k%d' % n, executeJSONRPC=None,
                             getInfoLabel=lambda k: '', getCondVisibility=lambda c: False)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=Window, DialogProgress=None, DLG_YESNO_YES_BTN=11,
                                DLG_YESNO_NO_BTN=10)
xbmcaddon = types.SimpleNamespace(Addon=lambda n: None)
LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
oe = types.SimpleNamespace(_=lambda n: f's{n}' + (' %s' if n in (33625, 33628, 33882, 33885, 33886) else ''),
                           xbmcm=Monitor())
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('xbmcaddon', xbmcaddon), ('log', log), ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
hc = importlib.import_module('hades_check')
hd = importlib.import_module('hades_display')
ui = importlib.import_module('hades_display_ui')
cui = importlib.import_module('hades_check_ui')

work = tempfile.mkdtemp(prefix='check-nousb-')
try:
    # ---- "Share my results"
    state = os.path.join(work, 'check')
    os.makedirs(state)
    json.dump({'version': 1, 'when': '2026-12-02 18:00 UTC', 'stopped': False,
               'results': [{'title': 't', 'lines': [], 'facts': 'picture sdr: head=sdr answer=right'}]},
              open(os.path.join(state, 'last.json'), 'w'))
    ui.hd.gpu_of_log = lambda *a: ('GPU X', 'Mesa 1.0')
    ui.hd.connected_displays = lambda *a: []
    logs = os.path.join(work, 'storage', 'logfiles')
    kept = os.path.join(logs, 'hades-results.txt')
    ui.hc.usb_drives = lambda *a: []
    Dialog.shown, Dialog.script = [], [('yesno', True)]
    ui.share('/clips', state, logs)
    line = open(os.path.join(state, hd.SHARE_NAME)).read()
    check(os.path.isfile(kept) and open(kept).read() == line and line.count('\n') == 1,
          'the line is kept in the folder of the logs as hades-results.txt: ' + line.strip()[:60])
    check(not os.path.exists(kept + '.part'), 'and nothing half-written is left')
    head = Dialog.shown[0]
    check(head[0] == 'textviewer' and line.strip() in head[2] and head[2].endswith('s33625 ' + kept),
          'shown, with where it is kept')
    last = Dialog.shown[-1]
    check(last[0] == 'textviewer' and last[2].startswith('s33804') and ('s33625 ' + kept) in last[2] and
          last[2].endswith('s33626'), 'no USB drive: where it is, and how to take it over the network')
    os.remove(kept)
    Dialog.shown, Dialog.script = [], [('yesno', False)]
    ui.share('/clips', state, logs)
    check(os.path.isfile(kept) and Dialog.shown[0][2].endswith('s33625 ' + kept),
          'kept also when the copy to a drive is not wanted')
    # a folder of the logs that cannot be written: the line is still shown, and "no USB drive" as before
    blocked = os.path.join(work, 'blocked')
    open(blocked, 'w').close()
    Dialog.shown, Dialog.script = [], [('yesno', True)]
    ui.share('/clips', state, os.path.join(blocked, 'logfiles'))
    check(Dialog.shown[0][0] == 'textviewer' and 's33625' not in Dialog.shown[0][2] and
          Dialog.shown[-1] == ('ok', 's33880', 's33804') and any('could not be kept in' in m for _, m in LOG),
          'a folder that cannot be written: not said, and "no USB drive" as before')
    Dialog.shown, Dialog.script = [], [('yesno', True)]
    ui.share('/clips', state)
    check('s33625' not in Dialog.shown[0][2] and Dialog.shown[-1] == ('ok', 's33880', 's33804'),
          'no folder of the logs given: as before')
    drive = os.path.join(work, 'media', 'USB')
    os.makedirs(drive)
    ui.hc.usb_drives = lambda *a: [drive]
    Dialog.shown, Dialog.script = [], [('yesno', True)]
    ui.share('/clips', state, logs)
    check(open(os.path.join(drive, 'hades-results.txt')).read() == line and Dialog.shown[-1][2] == 's33885 USB',
          'with a USB drive: copied there as before')

    # ---- the A/B comparison: its clip copied to a drive, and no drive
    c = cui.CheckSetup(os.path.join(work, 'none'), os.path.join(work, 'state'))
    cui.hc.usb_drives = lambda *a: []
    Dialog.shown, Dialog.script = [], []
    c.ab_copy('/usr/share/hades/check/hades-check-ab.mkv', 'AB')
    check(Dialog.shown == [('textviewer', 'AB', 's33804\n\ns33628 /usr/share/hades/check/hades-check-ab.mkv')],
          'no USB drive for the clip: where it is on this system, and SSH')

    # ---- the settings (modules/system.py, read as text: it needs the whole add-on to run)
    system = open(os.path.join(LIB, 'modules', 'system.py'), encoding='utf-8').read()
    check("xbmcDialog.textviewer(title, f'{oe._(33103)}\\n\\n{oe._(33627)}')" in system,
          'copy the diagnostics, no USB drive: and the report as the way without one')
    check("{oe._(33608)}\\n\\n{oe._(33626)}'" in system, 'the report kept: and how to take it over the network')
    check("self.LOG_KEPT_DIR)" in system.split('def do_check_share')[1].split('def ')[0],
          '"Share my results" is given the folder of the logs')

    # ---- the strings
    lang = os.path.join(os.path.dirname(os.path.abspath(LIB)), 'language')
    ids = ('33101', '33601', '33608', '33621', '33625', '33626', '33627', '33628', '33881')
    english = {}
    for code in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        text = open(os.path.join(lang, f'resource.language.{code}', 'strings.po'), encoding='utf-8').read()
        entry = {m[0]: (m[1], m[2]) for m in re.findall(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\n'
                                                         r'msgstr "((?:[^"\\]|\\.)*)"', text)}
        if code == 'en_gb':
            english = {n: entry.get(n, ('', ''))[0] for n in ids}
            said = english
            check(all(english.values()), 'en_gb: every string there')
        else:
            said = {n: entry.get(n, ('', ''))[1] for n in ids}
            check(all(entry.get(n, ('', ''))[0] == english[n] for n in ids) and all(said.values()),
                  f'{code}: the same English text, and translated')
        check(said['33625'].count('%s') == 1 and said['33628'].count('%s') == 1 and
              all(said[n].count('%s') == 0 for n in ids if n not in ('33625', '33628')), f'{code}: each %s kept')
        check('Logfiles' in said['33626'] and '/storage/logfiles' in said['33626'] and 'Samba' in said['33626'],
              f'{code}: the share Logfiles, Samba and the folder for SSH named')
    services = {'en_gb': 'Settings > LibreELEC > Services > Samba > Enable Samba'}
    check(services['en_gb'] in english['33626'] and '"How to connect"' in english['33626'].replace('\\"', '"'),
          'the way to turn Samba on, with the names of the settings')
finally:
    shutil.rmtree(work, ignore_errors=True)
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
