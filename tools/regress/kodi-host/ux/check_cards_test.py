# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# "Check picture and sound", the cards of a picture, of the speakers and of passthrough (hades_check_ui.py), from the
# question to what the card says and keeps, with stand-ins for Kodi: a picture shown again, what was wrong with it,
# the squares of the SDR one; the walk of the speakers that fits the setting and a smaller one where the display takes
# fewer channels; the settings of passthrough on the drive before the first chime, a chime that went out as it is,
# decoded or as another format, and what is left on when nothing was heard.
# usage: check_cards_test.py <resources/lib of the add-on>
import json
import os
import sys
import tempfile
from types import SimpleNamespace as NS

fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


class Dialog:
    script, shown = [], []

    def __getattr__(self, kind):
        def answer(*args, **kw):
            Dialog.shown.append((kind, args, kw))
            if kind in ('ok', 'textviewer'):
                return None
            if not Dialog.script or Dialog.script[0][0] != kind:
                check(False, f'asked {kind} {args[:2]}, the script has {Dialog.script[:1]}')
                return -1
            return Dialog.script.pop(0)[1]
        return answer


class Progress:
    texts, cancel = [], False

    def create(self, *args):
        pass

    def update(self, percent, text=''):
        Progress.texts.append(text)

    def iscanceled(self):
        return Progress.cancel

    def close(self):
        pass


oe = NS(_=lambda n: f's{n} %s' if n in (33682, 33692, 33722, 33726) else f's{n}',
        xbmcm=NS(abortRequested=lambda: False, waitForAbort=lambda t=0: False))
sys.modules.update(
    xbmc=NS(Player=NS, getLocalizedString=lambda n: f'k{n}', getInfoLabel=lambda k: '', getCondVisibility=lambda c: False),
    xbmcgui=NS(Dialog=Dialog, DialogProgress=Progress, Window=lambda n: NS(getProperty=lambda k: ''),
               DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10),
    xbmcaddon=NS(Addon=lambda n: NS(getLocalizedString=lambda i: f'e{i}')), oe=oe, log=NS(INFO=1, WARNING=2, ERROR=3, log=lambda *a: None))
sys.path.insert(0, sys.argv[1])
import hades_check as hc
import hades_check_ui as ui

SETTINGS = {}


def rpc(method, setting, value=None):
    if setting not in SETTINGS:
        return None, {'code': -32602}
    if method == 'Settings.GetSettingValue':
        return {'value': SETTINGS[setting]}, None
    SETTINGS[setting] = value
    return True, None


ui.CheckSetup.rpc = staticmethod(rpc)
SLOTS = [{'from': 1, 'to': 2, 'channel': 'FL'}, {'from': 2, 'to': 3, 'channel': 'BL'}]
SOUNDS = {'speakers': [{'layout': name, 'file': f'walk-{n}.mka', 'channels': n, 'duration': 3, 'slots': SLOTS}
                       for name, n in (('2.0', 2), ('5.1', 6), ('7.1', 8))],
          'passthrough': [{'id': f, 'file': f'{f}.mka', 'duration': 5, 'sound_from': 1, 'sound_to': 4,
                           'kodi_decoder': 'pt-' + f} for f in ('ac3', 'eac3')]}

with tempfile.TemporaryDirectory() as work:
    clips = os.path.join(work, 'clips')
    os.mkdir(clips)
    pictures = [{'format': f, 'file': f + '.mkv', 'duration': 15} for f in ('sdr', 'hdr10')]
    for clip in pictures:
        open(os.path.join(clips, clip['file']), 'wb').close()
    json.dump({'version': 1, 'clips': pictures}, open(os.path.join(clips, 'clips.json'), 'w'))
    json.dump(dict(SOUNDS, version=1), open(os.path.join(clips, 'sounds.json'), 'w'))

    def card(name, *args, script=(), values=lambda t: {}, settings=None, plays=True, cancel=False):
        '''One card, its clip as values(second) says: (what it recorded, the clips played, the journal at each).'''
        SETTINGS.clear()
        SETTINGS.update(settings or {})
        Dialog.script, Dialog.shown = list(script), []
        Progress.texts, Progress.cancel = [], cancel
        played, journal = [], []
        c = ui.CheckSetup(clips, os.path.join(work, 'state'))

        def play(path, keys, seconds, windowed=False, tick=None, step=0.5, hold=0):
            played.append(os.path.basename(path))
            journal.append(hc.read_journal(c.journal))
            c.last_clip = {'stop': 'end', 'shown': 1.0, 'played': float(seconds)}
            snapshots = []
            for t in range(int(seconds) * 4 if plays else 0):
                snapshots.append(dict(values(t / 4), time=t / 4))
                if tick and not tick(t / 4, snapshots[-1]):
                    break
            return snapshots
        c.play = play
        getattr(c, name)(*args, 'title')
        check(not Dialog.script, f'{name}: every answer asked for ({Dialog.script})')
        check(not os.path.exists(c.journal), f'{name}: no journal left')
        return c.results[-1], played, journal

    # ---- a picture
    sdr = {'hades.sum.head': 'sdr', 'hades.out.mode': '3840x2160 60 Hz'}
    r, played, _ = card('picture', pictures[0], values=lambda t: sdr,
                        script=[('yesnocustom', 1), ('select', 0), ('select', 3)])
    check('answer=right dark_squares=4 light_squares=1' in r['facts'], 'SDR: right, and the squares seen: ' + r['facts'])
    check(played == ['sdr.mkv'] and Dialog.shown[-1][0] == 'textviewer', 'shown once, and the result said')
    r, played, _ = card('picture', pictures[1], values=lambda t: {'hades.sum.head': 'hdr10'},
                        script=[('yesnocustom', 2), ('yesnocustom', 0), ('select', 1)])
    check(played == ['hdr10.mkv'] * 2 and 'answer=pale' in r['facts'] and 'squares' not in r['facts'],
          'HDR10: again, then pale colours, no squares: ' + r['facts'])
    for script in ([('yesnocustom', -1)], [('yesnocustom', 0), ('select', -1)]):
        r, _, _ = card('picture', pictures[1], script=script)
        check('answer=none' in r['facts'], 'a question closed is no answer')
    r, _, _ = card('picture', pictures[1], plays=False)
    check(r['lines'] == [[('s', 33673)]], 'a clip that does not play: said, nothing asked')
    r, played, _ = card('picture', {'format': 'hlg', 'file': 'hlg.mkv'})
    check(r['lines'] == [[('s', 33672)]] and not played, 'a clip that is not on this system: said')

    # ---- the speakers
    def pcm(channels):
        # (before the first speaker, the output still has what played before)
        return lambda t: ({'hades.audio.path': 'pcm', 'hades.audio.channels': str(channels)} if t >= 1 else
                          {'hades.audio.path': 'pcm', 'hades.audio.channels': '1'})

    for setting, walk in ((1, 'walk-2.mka'), (8, 'walk-6.mka'), (10, 'walk-8.mka')):
        r, played, _ = card('speakers', script=[('yesno', True), ('yesnocustom', 1)], values=pcm(8),
                            settings={'audiooutput.channels': setting})
        check(played == [walk] and 'audio.channels=8 answer=right' in r['facts'], f'setting {setting}: {walk}, {r["facts"]}')
        behind = hc.SPEAKER_NAME['SL' if walk == 'walk-6.mka' else 'BL']
        check([t for t in dict.fromkeys(Progress.texts) if t != 's33683'] ==
              [f's33682 s{hc.SPEAKER_NAME["FL"]}', f's33682 s{behind}'], 'the name of each speaker while it sounds')
    r, played, _ = card('speakers', script=[('yesno', True), ('yesnocustom', 0), ('select', 1)], values=pcm(2),
                        settings={'audiooutput.channels': 10})
    check(played == ['walk-8.mka', 'walk-2.mka'] and 'speakers 2.0' in r['facts'] and
          'pcm_limited_to=2 answer=silent' in r['facts'], 'a display of two channels: the smaller walk: ' + r['facts'])
    check([a[1][1] for a in Dialog.shown if a[0] == 'ok'] == ['s33692 2'], 'and it is said')
    r, played, _ = card('speakers', script=[('yesno', False)], settings={'audiooutput.channels': 10})
    check(not played and r['lines'] == [[('s', 33754)]], 'not now: nothing sounds, said as not checked')

    # ---- passthrough
    AC3, EAC3 = hc.SETTING_OF['ac3'], hc.SETTING_OF['eac3']
    USER = {hc.PASSTHROUGH: False, AC3: False, EAC3: True}
    hc.read_elds = lambda: []

    def sent(t):
        return {'hades.audio.path': 'bitstream', 'hades.audio.format': hc.SINK_FORMAT['ac3']}

    r, played, journal = card('passthrough', script=[('yesno', True), ('yesnocustom', 1)], values=sent, settings=USER)
    check(sorted(played) == ['ac3.mka', 'eac3.mka'] and journal == [USER] * 2,
          f'the settings of before are on the drive at every chime ({journal})')
    check(f'ac3={hc.HEARD}' in r['facts'] and f'eac3={hc.NOT_SENT}' in r['facts'],
          'asked only of the chime that went out in its own format: ' + r['facts'])
    check(SETTINGS == {hc.PASSTHROUGH: True, AC3: True, EAC3: False}, f'what was heard is on, the rest off ({SETTINGS})')
    r, _, _ = card('passthrough', script=[('yesno', True), ('yesnocustom', 2), ('yesnocustom', 0)], values=sent, settings=USER)
    check(f'ac3={hc.NOT_HEARD}' in r['facts'] and SETTINGS == USER, 'played again, not heard: every setting as it was')
    r, _, _ = card('passthrough', script=[('yesno', True), ('yesnocustom', -1)], values=sent, settings=USER)
    check(f'ac3={hc.NO_ANSWER}' in r['facts'] and SETTINGS == USER, 'the question closed: every setting as it was')
    r, _, _ = card('passthrough', script=[('yesno', True)], settings=USER, values=lambda t: sent(t) if t < 1 else {})
    check(f'ac3={hc.NOT_SENT}' in r['facts'] and SETTINGS == USER, 'a bitstream of before the chime is not the chime')
    r, _, _ = card('passthrough', script=[('yesno', True), ('yesnocustom', 1)], settings=USER,
                   values=lambda t: {'decoder': 'pt-eac3'})
    check(f'eac3={hc.HEARD}' in r['facts'] and f'ac3={hc.NOT_SENT}' in r['facts'], 'or the player says that it passes it through')
    r, _, _ = card('passthrough', script=[('yesno', True)], settings=USER, cancel=True)
    check(f'ac3={hc.SKIPPED}' in r['facts'] and SETTINGS == USER, 'stopped: not checked, and every setting as it was')
    r, played, _ = card('passthrough', script=[('yesno', True)], settings={hc.PASSTHROUGH: False, AC3: False})
    check(played == ['ac3.mka'] and f'eac3={hc.NOT_SET}' in r['facts'], 'a format that this output cannot set is not played')
    r, played, _ = card('passthrough', script=[('yesno', False)], settings=USER)
    check(not played and SETTINGS == USER, 'not now: nothing plays, nothing changes')
    r, played, _ = card('passthrough', settings={})
    check(r['lines'] == [[('s', 33729)]] and not played, 'an output that cannot send it: said')

print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
