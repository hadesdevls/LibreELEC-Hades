# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: (2.0) passthrough proposed from what a display or a receiver declares (its ELD), never switched on by itself
# (LibreELEC-settings-9252): hades_check.py (the card of an ELD, the device as the proposal knows it, the card that an
# audio device of Kodi names, what is proposed and where nothing is, the devices asked about kept on the drive) and
# the flow of hades_check_ui.py with stand-ins for Kodi and a made-up /proc/asound: asked once for each device, with
# "No, thanks" in focus; only the chimes of the formats proposed, without the question of the check again; only what
# was heard switched on, so that a receiver that declares more than it plays changes nothing; Kodi stopping in the
# middle puts back what was there; asked only while Kodi rests on its home screen, and never twice at once; the service
# starts it once a minute; the strings in English and in Spanish.
# usage: passthrough_proposal_test.py <the add-on (its service.py and resources/)>
import ast
import importlib
import json
import os
import re
import shutil
import sys
import tempfile
import types

ROOT = sys.argv[1]
LIB = os.path.join(ROOT, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- stand-ins for Kodi

class Monitor:
    abort = False

    def abortRequested(self):
        return Monitor.abort

    def waitForAbort(self, t=0):
        return Monitor.abort


class Player:
    playing = False

    def isPlaying(self):
        return Player.playing


class Window:
    def __init__(self, n):
        pass

    def setProperty(self, k, v):
        pass

    def clearProperty(self, k):
        pass

    def getProperty(self, k):
        return ''


class Dialog:
    script = []
    shown = []

    def _next(self, kind, *a, **kw):
        Dialog.shown.append((kind,) + a + ((kw,) if kw else ()))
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
        return self._next('yesno', h, t, **kw)


# Kodi's settings, through JSON-RPC: a setting that is not there cannot be read (not shown for this output)
SETTINGS = {}


def jsonrpc(request):
    r = json.loads(request)
    p = r['params']
    if r['method'] == 'Settings.GetSettingValue':
        if p['setting'] in SETTINGS:
            return json.dumps({'id': 1, 'jsonrpc': '2.0', 'result': {'value': SETTINGS[p['setting']]}})
        return json.dumps({'id': 1, 'jsonrpc': '2.0', 'error': {'code': -32602, 'message': 'Invalid params.'}})
    if r['method'] == 'Settings.SetSettingValue':
        if p['setting'] not in SETTINGS:
            return json.dumps({'id': 1, 'jsonrpc': '2.0', 'error': {'code': -32602, 'message': 'Invalid params.'}})
        SETTINGS[p['setting']] = p['value']
        return json.dumps({'id': 1, 'jsonrpc': '2.0', 'result': True})
    raise AssertionError('JSON-RPC %s' % r['method'])


# where Kodi is: the window, the dialog on top, the screensaver, how long nobody pressed a key, the first-start wizard
KODI = {}


def kodi(**kw):
    KODI.clear()
    KODI.update({'window': 10000, 'dialog': 9999, 'saver': False, 'idle': 30, 'wizard': 'True'}, **kw)
    Player.playing = KODI.pop('playing', False)


xbmc = types.SimpleNamespace(Player=Player, getLocalizedString=lambda n: 'k%d' % n, getInfoLabel=lambda k: '',
                             getCondVisibility=lambda c: c == 'System.ScreenSaverActive' and KODI['saver'],
                             executeJSONRPC=jsonrpc, executebuiltin=lambda *a: None,
                             getGlobalIdleTime=lambda: KODI['idle'])
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=Window, DialogProgress=None, DLG_YESNO_YES_BTN=11,
                                DLG_YESNO_NO_BTN=10, getCurrentWindowId=lambda: KODI['window'],
                                getCurrentWindowDialogId=lambda: KODI['dialog'])
xbmcaddon = types.SimpleNamespace(Addon=lambda n: None)
LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, log=lambda m, l=1: LOG.append((l, m)))
oe = types.SimpleNamespace(_=lambda n: 's%d %%s %%s' % n if n == 30211 else 's%d' % n, xbmcm=Monitor(),
                           read_setting=lambda module, key, default=None:
                           KODI.get('wizard') if (module, key) == ('libreelec', 'wizard_completed') else default)
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('xbmcaddon', xbmcaddon), ('log', log), ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
hc = importlib.import_module('hades_check')
ui = importlib.import_module('hades_check_ui')


def eld_text(name, codes, present=1, valid=1):
    '''an ELD file of ALSA with these audio format codes (2 AC-3, 7 DTS, 10 E-AC-3, 11 DTS-HD, 12 TrueHD)'''
    lines = [f'monitor_present\t\t{present}', f'eld_valid\t\t{valid}', f'monitor_name\t\t{name}',
             'sad0_coding_type\t[0x1] LPCM', 'sad0_channels\t\t8']
    for i, c in enumerate(codes, 1):
        lines += [f'sad{i}_coding_type\t[0x{c:x}] X', f'sad{i}_channels\t\t8']
    return '\n'.join(lines) + '\n'


def asound(cards):
    '''a made-up /proc/asound: {card number: (its id, [ELD texts])}'''
    root = tempfile.mkdtemp(prefix='asound-', dir=work)
    for n, (cid, elds) in cards.items():
        d = os.path.join(root, f'card{n}')
        os.makedirs(d)
        if cid is not None:
            open(os.path.join(d, 'id'), 'w').write(cid + '\n')
        for i, text in enumerate(elds):
            open(os.path.join(d, f'eld#0.{i}'), 'w').write(text)
    return root


work = tempfile.mkdtemp(prefix='pt-proposal-')
real_read_elds = hc.read_elds
try:
    # ---- hades_check.py
    root = asound({0: ('Generic', [eld_text('DELL U2720Q', [])]),
                   1: ('NVidia', [eld_text('LG TV SSCR2', [2, 10, 12, 7, 11]), eld_text('', [], present=0, valid=0)])})
    elds = real_read_elds(root)
    check([(e['card'], e['monitor']) for e in elds] == [('Generic', 'DELL U2720Q'), ('NVidia', 'LG TV SSCR2')],
          f'each ELD with the id of its card; one with no display left out ({[(e["card"], e["monitor"]) for e in elds]})')
    os.remove(os.path.join(root, 'card1', 'id'))
    check([e['card'] for e in real_read_elds(root)] == ['Generic', None], 'a card without its id: None')
    tv = {'monitor': 'LG TV SSCR2', 'formats': {'truehd', 'ac3', 'eac3', 'dts', 'dtshd'}, 'card': 'NVidia'}
    check(hc.device_key(tv) == 'LG TV SSCR2|ac3,dts,dtshd,eac3,truehd', 'a device: its name and its formats, sorted')
    check(hc.device_key(dict(tv, formats={'ac3', 'eac3', 'truehd'})) != hc.device_key(tv),
          'a receiver that copies the name of the TV and declares other formats is another device')
    for device, card in (('ALSA:hdmi:CARD=NVidia,DEV=1', 'NVidia'), ('ALSA:@:CARD=PCH,DEV=3', 'PCH'),
                         ('ALSA:plughw:CARD=Generic', 'Generic'), ('ALSA:@', None), ('PULSE:Default', None),
                         ('', None), (None, None), (5, None)):
        check(hc.card_of_device(device) == card, f'the card of {device!r}: {card!r}')

    CHIMES = {'ac3', 'eac3', 'truehd', 'dts'}
    off = {hc.PASSTHROUGH: False, **{hc.SETTING_OF[f]: f == 'ac3' for f in hc.FORMATS}}
    p = hc.proposal([tv], off, CHIMES, [], 'NVidia')
    check(p == {'key': hc.device_key(tv), 'monitor': 'LG TV SSCR2', 'formats': ['ac3', 'eac3', 'truehd', 'dts']},
          f'passthrough off: every format declared that has a chime, in the order of the formats ({p})')
    on = dict(off, **{hc.PASSTHROUGH: True, hc.SETTING_OF['eac3']: True})
    p = hc.proposal([tv], on, CHIMES, [], 'NVidia')
    check(p and p['formats'] == ['truehd', 'dts'], f'on: only what does not go out as passthrough now ({p})')
    all_on = dict(on, **{hc.SETTING_OF[f]: True for f in hc.FORMATS})
    check(hc.proposal([tv], all_on, CHIMES, [], 'NVidia') is None, 'all of it goes out already: nothing proposed')
    check(hc.proposal([tv], {k: v for k, v in off.items() if k != hc.PASSTHROUGH}, CHIMES, [], 'NVidia') is None,
          'passthrough cannot be read (an output that cannot send it): nothing proposed')
    unread = {k: v for k, v in off.items() if k != hc.SETTING_OF['truehd']}
    check(hc.proposal([tv], unread, CHIMES, [], 'NVidia')['formats'] == ['ac3', 'eac3', 'dts'],
          'a format whose setting cannot be read is left out')
    check(hc.proposal([tv], off, CHIMES, [hc.device_key(tv)], 'NVidia') is None, 'asked about before: never again')
    check(hc.proposal([tv], off, {'dts'}, [], 'NVidia')['formats'] == ['dts'], 'only formats with a chime (DTS-HD has none)')
    lpcm = {'monitor': 'DELL U2720Q', 'formats': set(), 'card': 'Generic'}
    check(hc.proposal([lpcm], off, CHIMES, [], 'Generic') is None, 'a display that declares no format: nothing')
    check(hc.proposal([lpcm, tv], off, CHIMES, [], 'Generic') is None,
          'Kodi plays to another card than that of the TV: nothing proposed for the TV')
    check(hc.proposal([lpcm, tv], off, CHIMES, [], 'NVidia')['monitor'] == 'LG TV SSCR2', 'the TV on the card of Kodi')
    check(hc.proposal([tv], off, CHIMES, [], None)['monitor'] == 'LG TV SSCR2',
          'an audio device that names no card, one device connected: proposed')
    check(hc.proposal([lpcm, tv], off, CHIMES, [], None) is None,
          'an audio device that names no card, devices on two cards: which one plays is not known, nothing proposed')
    second = dict(tv, monitor='LG OLED', formats={'ac3'})
    check(hc.proposal([tv, second], off, CHIMES, [], 'NVidia') is None,
          'two devices on the card of Kodi: which one plays is not known, nothing proposed')
    check(hc.proposal([], off, CHIMES, [], 'NVidia') is None, 'nothing connected: nothing proposed')

    state = os.path.join(work, 'state-io')
    check(hc.read_proposed(state) == [], 'nothing asked about yet')
    hc.write_proposed(state, 'A|ac3')
    hc.write_proposed(state, 'B|truehd')
    hc.write_proposed(state, 'A|ac3')
    check(hc.read_proposed(state) == ['B|truehd', 'A|ac3'], 'kept once each, the last asked at the end')
    for i in range(40):
        hc.write_proposed(state, f'D{i}|ac3')
    kept = hc.read_proposed(state)
    check(len(kept) == hc.PROPOSED_MAX == 32 and kept[-1] == 'D39|ac3' and 'A|ac3' not in kept,
          f'the last {hc.PROPOSED_MAX} devices kept')
    check(not [n for n in os.listdir(state) if n != hc.PROPOSED_NAME], 'nothing left beside the file')
    open(os.path.join(state, hc.PROPOSED_NAME), 'w').write('{"asked": "x"')
    check(hc.read_proposed(state) == [], 'a damaged file: nothing asked about')
    open(os.path.join(state, hc.PROPOSED_NAME), 'w').write('{"version": 1, "asked": ["A|ac3", 5, null]}')
    check(hc.read_proposed(state) == ['A|ac3'], 'only names are taken from it')
    blocked = os.path.join(work, 'a-file')
    open(blocked, 'w').close()
    try:
        hc.write_proposed(blocked, 'A|ac3')
        check(False, 'a state folder that cannot be made: OSError')
    except OSError:
        check(True, 'a state folder that cannot be made: OSError')

    # ---- the flow, with stand-ins for Kodi
    clips = os.path.join(work, 'clips')
    os.makedirs(clips)
    json.dump({'version': 1, 'passthrough': [{'id': f, 'file': f'pt-{f}.mka'} for f in ('ac3', 'eac3', 'truehd', 'dts')],
               'not_checkable': [{'id': 'dtshd'}]}, open(os.path.join(clips, 'sounds.json'), 'w'))
    tv_root = asound({0: ('NVidia', [eld_text('LG TV SSCR2', [2, 10, 12, 7, 11])])})
    hc.read_elds = lambda root='/proc/asound': real_read_elds(tv_root)
    PLAYED = []
    HEARS = {}

    def checker(state):
        c = ui.CheckSetup(clips, state)

        def one_sound(f, sound, number, count, before):
            PLAYED.append(f)
            if HEARS.get(f) == 'abort':
                raise ui.Abort()
            return HEARS.get(f, hc.NOT_HEARD)
        c.one_sound = one_sound
        return c

    def start(**kw):
        SETTINGS.clear()
        SETTINGS.update({'audiooutput.audiodevice': 'ALSA:hdmi:CARD=NVidia,DEV=0',
                         'audiooutput.passthroughdevice': 'ALSA:hdmi:CARD=NVidia,DEV=0',
                         hc.PASSTHROUGH: False, **{hc.SETTING_OF[f]: f == 'ac3' for f in hc.FORMATS}}, **kw)
        Dialog.shown, PLAYED[:], Monitor.abort = [], [], False
        HEARS.clear()
        return dict(SETTINGS)

    def questions():
        return [s for s in Dialog.shown if s[0] == 'yesno']

    st = os.path.join(work, 'state-no')
    before = start()
    Dialog.script = [('yesno', False)]
    asked = checker(st).propose()
    q = questions()
    check(asked and len(q) == 1 and q[0][1] == 's30210' and q[0][3]['defaultbutton'] == 10 and
          q[0][3]['nolabel'] == 's30213' and q[0][3]['yeslabel'] == 's30212',
          f'asked once, "No, thanks" with the focus ({q})')
    check(q and q[0][2] == 's30211 LG TV SSCR2 Dolby Digital, Dolby Digital Plus, Dolby TrueHD, DTS',
          f'the question names the device and the formats ({q and q[0][2]})')
    check(not PLAYED and SETTINGS == before and not os.path.exists(os.path.join(st, hc.JOURNAL_NAME)),
          'no (or the question closed): no chime, nothing changed')
    Dialog.script = []
    check(not checker(st).propose() and len(questions()) == 1, 'and never asked again for that device')

    st = os.path.join(work, 'state-yes')
    start()
    HEARS.update({'eac3': hc.HEARD, 'truehd': hc.HEARD})
    Dialog.script = [('yesno', True)]
    checker(st).propose()
    check(PLAYED == ['ac3', 'eac3', 'truehd', 'dts'] and len(questions()) == 1,
          f'yes: the chimes play at once, without the question of the check ({PLAYED})')
    check(SETTINGS[hc.PASSTHROUGH] is True and SETTINGS[hc.SETTING_OF['eac3']] is True and
          SETTINGS[hc.SETTING_OF['truehd']] is True and SETTINGS[hc.SETTING_OF['ac3']] is False and
          SETTINGS[hc.SETTING_OF['dts']] is False and SETTINGS[hc.SETTING_OF['dtshd']] is False,
          f'only what was heard goes out as passthrough ({SETTINGS})')
    check(not os.path.exists(os.path.join(st, hc.JOURNAL_NAME)), 'the journal is gone once they are set')
    shown = [s for s in Dialog.shown if s[0] == 'textviewer']
    check(len(shown) == 1 and shown[0][1] == 's33653', 'the result shown, as the check shows it')
    facts = json.load(open(os.path.join(st, 'last.json')))['results'][0]['facts']
    check(f'eac3={hc.HEARD}' in facts and f'truehd={hc.HEARD}' in facts and f'ac3={hc.NOT_HEARD}' in facts and
          'after[passthrough=on' in facts, 'kept for "Show the last result" and a report: ' + facts)

    st = os.path.join(work, 'state-lies')
    before = start()
    Dialog.script = [('yesno', True)]
    checker(st).propose()
    check(PLAYED == ['ac3', 'eac3', 'truehd', 'dts'] and SETTINGS == before and len(questions()) == 1,
          'a receiver that declares what it does not play: nothing heard, nothing changed, nothing more asked')

    st = os.path.join(work, 'state-on')
    before = start(**{hc.PASSTHROUGH: True})
    HEARS.update({'eac3': hc.HEARD})
    Dialog.script = [('yesno', True)]
    checker(st).propose()
    check(PLAYED == ['eac3', 'truehd', 'dts'], f'passthrough on: only the chimes of what is proposed ({PLAYED})')
    check(SETTINGS == dict(before, **{hc.SETTING_OF['eac3']: True}),
          'what was heard switched on, nothing else changed (Dolby Digital, on, untouched)')

    st = os.path.join(work, 'state-abort')
    before = start()
    HEARS.update({'ac3': hc.HEARD, 'eac3': 'abort'})
    Dialog.script = [('yesno', True)]

    def abort_in_middle(f, sound, number, count, before, c=None):
        PLAYED.append(f)
        SETTINGS.update(hc.test_values(f))
        if f == 'eac3':
            Monitor.abort = True
            raise ui.Abort()
        return hc.HEARD
    c = checker(st)
    c.one_sound = abort_in_middle
    c.propose()
    check(SETTINGS == before and not os.path.exists(os.path.join(st, hc.JOURNAL_NAME)),
          'Kodi stops in the middle: what was there is put back')
    check(PLAYED == ['ac3', 'eac3'] and any('Kodi stops' in m for _, m in LOG), 'no chime after it, said in the log')

    for name, kw, card in (('another card', {'audiooutput.passthroughdevice': 'ALSA:hdmi:CARD=Generic,DEV=0',
                                             'audiooutput.audiodevice': 'ALSA:hdmi:CARD=Generic,DEV=0'}, None),
                           ('passthrough not shown', {}, 'drop')):
        start(**kw)
        if card == 'drop':
            SETTINGS.pop(hc.PASSTHROUGH)
        Dialog.script = []
        check(not checker(os.path.join(work, 'state-' + name)).propose() and not questions(),
              f'{name}: nothing asked')
    start(**{'audiooutput.passthroughdevice': 'ALSA:@', 'audiooutput.audiodevice': 'ALSA:hdmi:CARD=NVidia,DEV=0'})
    Dialog.script = [('yesno', False)]
    check(checker(os.path.join(work, 'state-dev')).propose() and len(questions()) == 1,
          'a passthrough device that names no card: the card of the audio device')
    start()
    Dialog.script = []
    del LOG[:]
    check(not checker(blocked).propose() and not questions() and any(l == 2 for l, _ in LOG),
          'what was asked cannot be kept: nothing asked, said in the log')

    # ---- only while Kodi rests on its home screen, and never twice at once
    CALLS = []
    real_propose = ui.CheckSetup.propose
    ui.CheckSetup.propose = lambda self: CALLS.append(1) or True
    try:
        for name, kw in (('the wizard not done', {'wizard': None}), ('a video playing', {'playing': True}),
                         ('another window', {'window': 10025}), ('a dialog open', {'dialog': 10100}),
                         ('the screensaver', {'saver': True}), ('a key pressed 2 seconds ago', {'idle': 2})):
            kodi(**kw)
            del CALLS[:]
            ui.propose_passthrough()
            check(not CALLS, f'{name}: not asked')
        kodi()
        del CALLS[:]
        ui.propose_passthrough()
        check(CALLS == [1], 'at home, at rest: asked')
        del CALLS[:]
        ui._PROPOSING.acquire()
        try:
            ui.propose_passthrough()
        finally:
            ui._PROPOSING.release()
        check(not CALLS, 'one already asking: not twice at once')
        ui.propose_passthrough()
        check(CALLS == [1], 'and asked once it is done')
    finally:
        ui.CheckSetup.propose = real_propose

    # ---- the service starts it once a minute, and keeps whatever goes wrong there
    src = open(os.path.join(ROOT, 'service.py'), encoding='utf-8').read()
    tree = ast.parse(src)
    fn = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == 'propose_passthrough']
    check(len(fn) == 1 and any(isinstance(n, ast.Try) and any(h.type is not None and getattr(h.type, 'id', '') ==
                                                                'Exception' for h in n.handlers)
                               for n in fn[0].body),
          'service.py: propose_passthrough(), inside try/except Exception')
    run = [n for c in tree.body if isinstance(c, ast.ClassDef) and c.name == 'Monitor'
           for n in c.body if isinstance(n, ast.FunctionDef) and n.name == 'serve']  # (run() ends it in order: 3.1.1)
    loop = [n for n in ast.walk(run[0]) if isinstance(n, ast.While)] if run else []
    body = ast.unparse(loop[0]) if loop else ''
    # (the thread runs proposals(), which asks one after the other, so that two questions never come up at once: the two
    # looks, once (3.0), a sleep that the PC did not come back from (3.1), the passthrough and the time zone; each keeps whatever goes wrong in it. None in a clean start,
    # which is without anything of the person's and changes nothing of theirs. Before them, the language of the screens
    # before Kodi (3.0), which asks nothing)
    m = re.search(r'if self\.waitForAbort\(60\):\s+break\s+threading\.Thread\(target=(\w+), daemon=True\)\.start\(\)',
                  body)
    pf = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == 'proposals']
    asked = [ast.unparse(n) for n in pf[0].body] if pf else []
    check(m is not None and m.group(1) == 'proposals' and
          asked == ['if is_clean():\n    return', 'put_language()', 'propose_skin()', 'propose_sleep()',
                    'propose_passthrough()', 'propose_clock_zone()'],
          'service.py: started in its own thread once a minute, right after the wait')

    # ---- the strings
    lang = os.path.join(ROOT, 'resources', 'language')
    ids_en = None
    for code in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        text = open(os.path.join(lang, f'resource.language.{code}', 'strings.po'), encoding='utf-8').read()
        entry = {m[0]: (m[1], m[2]) for m in re.findall(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\n'
                                                         r'msgstr "((?:[^"\\]|\\.)*)"', text)}
        nums = [str(n) for n in range(30210, 30215)]
        ids = {n: entry.get(n, ('', ''))[0] for n in nums}
        said = {n: entry.get(n, ('', ''))[0 if code == 'en_gb' else 1] for n in nums}
        if code == 'en_gb':
            ids_en = ids
            check(all(ids.values()) and not any(entry[n][1] for n in nums), 'en_gb: the five texts, msgstr empty')
        else:
            check(ids == ids_en and all(said.values()), f'{code}: the same English text, each translated')
        menu = entry.get('33640', ('', ''))[0 if code == 'en_gb' else 1]
        check(said['30211'].count('%s') == 2 and menu and menu in said['30211'] and 'passthrough' in said['30211'],
              f'{code}: the device and the formats as %s, the check named as its menu names it ({menu})')
finally:
    hc.read_elds = real_read_elds
    shutil.rmtree(work, ignore_errors=True)
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
