# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: longer test pictures in "Check picture and sound" (LibreELEC-settings-9115), for a projector or a video processor
# that is slow to show a new signal: hades_check.py (when a held picture is sought back to the start of its clip, the
# length of the clips as the texts say it, the choice kept for the next check, the fact of a held clip) and the flow
# of hades_check_ui.py with stand-ins for Kodi on a clock of their own: a picture as long as its clip exactly as
# before; held, it stays on the screen for the time chosen from when it came up, sought back before its end and never
# ended by it, also when it comes up late; Back, a seek that fails and a clip in a window; the question asked once
# where a card shows a picture, its answer kept and given the focus the next time, every picture card played with it,
# the 3D cards saying the seconds they play, and the summary saying it; the strings in English and in Spanish.
# usage: check_hold_test.py <resources/lib of the add-on>
import importlib
import json
import os
import re
import shutil
import sys
import tempfile
import time as real_time
import types

LIB = sys.argv[1]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- stand-ins for Kodi, on a clock that moves only while the check waits


class Clock:
    t = 0.0


def monotonic():
    return Clock.t


class Monitor:
    def abortRequested(self):
        return False

    def waitForAbort(self, t=0):
        Clock.t += t
        return False


# how the clip of a test plays: its length, when it comes up over the whole screen (None: never), when Back leaves it
# (seconds after it came up; None: never), and whether a seek fails
CLIP = {'length': 15.015, 'show_at': 3.0, 'back_after': None, 'seek_fails': False}


class Player:
    seeks = []

    def __init__(self):
        self.on = False

    def play(self, path, windowed=False):
        self.on, self.started, self.origin, self.shown = True, Clock.t, Clock.t, None

    def _pos(self):
        return Clock.t - self.origin

    def isPlaying(self):
        if self.on and self._pos() >= CLIP['length']:
            self.on = False
        return self.on

    def stop(self):
        self.on = False

    def getTime(self):
        return self._pos()

    def seekTime(self, t):
        Player.seeks.append((Clock.t, self._pos()))
        if CLIP['seek_fails']:
            raise RuntimeError('seek refused')
        self.origin = Clock.t - t

    def full(self):
        if not self.on or CLIP['show_at'] is None or Clock.t - self.started < CLIP['show_at']:
            return False
        back = CLIP['back_after']
        return back is None or Clock.t - self.started - CLIP['show_at'] < back


PLAYER = {}


def make_player():
    PLAYER['p'] = Player()
    return PLAYER['p']


def cond(c):
    return c == 'Window.IsActive(fullscreenvideo)' and 'p' in PLAYER and PLAYER['p'].full()


class Window:
    props = {}

    def __init__(self, n):
        pass

    def setProperty(self, k, v):
        Window.props[k] = v

    def clearProperty(self, k):
        Window.props.pop(k, None)

    def getProperty(self, k):
        return Window.props.get(k, '')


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


xbmc = types.SimpleNamespace(Player=make_player, getLocalizedString=lambda n: 'k%d' % n,
                             getInfoLabel=lambda k: '', getCondVisibility=cond, executeJSONRPC=None,
                             executebuiltin=lambda *a: None)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=Window, DialogProgress=None, DLG_YESNO_YES_BTN=11,
                                DLG_YESNO_NO_BTN=10)
xbmcaddon = types.SimpleNamespace(Addon=lambda n: None)
LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, log=lambda m, l=1: LOG.append((l, m)))
oe = types.SimpleNamespace(_=lambda n: 's%d %%s %%s' % n if n == 33654 else
                           's%d %%s' % n if n in (33675, 33851, 33871) else 's%d' % n, xbmcm=Monitor())
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('xbmcaddon', xbmcaddon), ('log', log), ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
hc = importlib.import_module('hades_check')
ui = importlib.import_module('hades_check_ui')
ui.time = types.SimpleNamespace(monotonic=monotonic, time=real_time.time, strftime=real_time.strftime,
                                gmtime=real_time.gmtime)


def play(hold=0, windowed=False, **clip):
    '''one clip played by CheckSetup.play() on the clock: (how it played, the seeks)'''
    CLIP.update({'length': 15.015, 'show_at': 3.0, 'back_after': None, 'seek_fails': False}, **clip)
    Clock.t = 0.0
    Player.seeks = []
    c = ui.CheckSetup(os.path.join(work, 'none'), os.path.join(work, 'state-play'))
    c.play('/clips/hades-check-sdr.mkv', hc.PICTURE_KEYS, 15.015, windowed=windowed, hold=hold)
    return c.last_clip, list(Player.seeks)


work = tempfile.mkdtemp(prefix='check-hold-')
try:
    # ---- hades_check.py
    check(hc.HOLD_LONG == 45 and hc.LOOP_LEAD == 3.0, 'pictures held 45 seconds, sought back 3 seconds before the end')
    check(not hc.loop_back(10.0, 15.015, 7.0, 45), 'not before the last 3 seconds of the clip')
    check(hc.loop_back(12.5, 15.015, 9.5, 45), 'in its last 3 seconds, with time to hold left: sought back')
    check(not hc.loop_back(12.5, 15.015, 43.0, 45), 'not where the clip ends after the time to hold')
    check(hc.loop_back(12.5, 15.015, None, 45), 'a picture that has not come up yet goes on playing')
    check(hc.loop_back(16.0, 15.015, 20.0, 45), 'a position past the end is in its last seconds too')
    check(hc.clip_seconds([{'duration': 15.015}, {'duration': 15.0}, {'x': 1}]) == 15, 'the clips last 15 seconds')
    check(hc.clip_seconds([{'duration': 'x'}, {'duration': 0}]) == 15 and hc.clip_seconds([]) == 15,
          'no length: 15, as the texts said before')
    check(hc.clip_seconds([{'duration': 29.97}]) == 30, 'a longer clip is said as it is')
    hold_dir = os.path.join(work, 'hold')
    check(hc.read_hold(hold_dir) == 0, 'no choice kept: as long as the clip')
    hc.write_hold(hold_dir, 45)
    check(hc.read_hold(hold_dir) == 45 and open(os.path.join(hold_dir, hc.HOLD_NAME)).read() == '45\n',
          'held pictures kept for the next check')
    hc.write_hold(hold_dir, 0)
    check(not os.path.exists(os.path.join(hold_dir, hc.HOLD_NAME)) and hc.read_hold(hold_dir) == 0,
          'as long as the clip: nothing kept')
    hc.write_hold(hold_dir, 0)
    open(os.path.join(hold_dir, hc.HOLD_NAME), 'w').write('600\n')
    check(hc.read_hold(hold_dir) == 0, 'a file that says another time is not taken')
    plain = {'stop': 'end', 'shown': 2.25, 'played': 15.0}
    check(hc.clip_fact(plain) == 'clip_stop=end clip_shown=2.2s clip_played=15.0s',
          'the fact of a clip as long as itself, as before: ' + hc.clip_fact(plain))
    check(hc.clip_fact(dict(plain, stop='held', hold=45, loops=3)) ==
          'clip_stop=held clip_shown=2.2s clip_played=15.0s clip_hold=45s clip_loops=3', 'and of a held one')

    # ---- CheckSetup.play() on the clock
    clip, seeks = play()
    check(clip['stop'] == 'end' and not seeks and 'hold' not in clip and abs(clip['played'] - 15.0) < 0.6,
          f'as long as the clip: it ends with the clip, never sought ({hc.clip_fact(clip)})')
    clip, seeks = play(hold=45)
    on_screen = clip['played'] - clip['shown']
    check(clip['stop'] == 'held' and 45 <= on_screen < 45.6, f'held: on the screen 45 s from when it came up '
          f'({on_screen:.1f} s, {hc.clip_fact(clip)})')
    check(len(seeks) == clip['loops'] == 3 and all(15.015 - 3 <= pos < 15.015 for _, pos in seeks),
          f'sought back three times, each in the last 3 seconds of the clip ({seeks})')
    check(all(b - a > 3 for (a, _), (b, _) in zip(seeks, seeks[1:])), 'never twice within 3 seconds')
    check(hc.clip_fact(clip).endswith('clip_hold=45s clip_loops=3'), 'the fact says so')
    clip, seeks = play(hold=45, show_at=20.0)
    check(clip['stop'] == 'held' and abs(clip['shown'] - 20.0) < 0.6 and clip['played'] - clip['shown'] >= 45,
          f'a picture that comes up after the clip would have ended: kept playing, then held ({hc.clip_fact(clip)})')
    clip, _ = play(show_at=20.0)
    check(clip['stop'] == 'end' and clip['shown'] is None, 'the same as long as the clip: it ended first, as before')
    clip, _ = play(hold=45, show_at=None)
    check(clip['stop'] == 'not-shown' and hc.SHOW_LIMIT <= clip['played'] < hc.SHOW_LIMIT + 1,
          f'held, never up: stopped after {hc.SHOW_LIMIT} s, as a picture that is not shown ({hc.clip_fact(clip)})')
    clip, _ = play(hold=45, back_after=10.0)
    check(clip['stop'] == 'back' and clip['played'] - clip['shown'] < 11, 'held, Back leaves it at once')
    clip, seeks = play(hold=45, seek_fails=True)
    check(clip['stop'] == 'end' and clip['loops'] == 0 and 1 <= len(seeks) <= 2 and
          any('could not be sought back' in m for _, m in LOG[-3:]),
          f'a seek that fails: the clip ends as it would, tried at most twice ({len(seeks)}), said in the log')
    clip, seeks = play(hold=45, windowed=True)
    check(clip['stop'] == 'end' and not seeks and 'hold' not in clip, 'a clip in a window (a sound) is never held')

    # ---- the question, the cards and the summary
    clips_dir = os.path.join(work, 'clips')
    os.makedirs(clips_dir)
    pictures = [{'format': f, 'file': f'hades-check-{f}.mkv', 'duration': 15.015} for f in ('sdr', 'hdr10')]
    doc = {'version': 1, 'clips': pictures,
           'fp': {'file': 'hades-check-3d-sbs.mkv', 'duration': 15.015},
           'hdr3d': {'file': 'hades-check-3d-hdr.mkv', 'duration': 15.015}}
    json.dump(doc, open(os.path.join(clips_dir, 'clips.json'), 'w'))
    for c in pictures:
        open(os.path.join(clips_dir, c['file']), 'wb').close()
    state = os.path.join(work, 'state')
    PLAYED = []

    def checker():
        c = ui.CheckSetup(clips_dir, state)
        c.play = lambda path, keys, seconds, **kw: PLAYED.append((os.path.basename(path), kw.get('hold', 0))) or []
        return c

    def question():
        return [s for s in Dialog.shown if s[0] == 'yesno']

    c = checker()
    Dialog.shown = []
    Dialog.script = [('select', 0), ('yesno', True)]
    c.run()
    q = question()
    check(len(q) == 1 and q[0][2] == 's33654 15 45' and q[0][3]['nolabel'] == 's33675 15' and
          q[0][3]['yeslabel'] == 's33675 45' and q[0][3]['defaultbutton'] == 10,
          f'asked once: the clip\'s 15 seconds or 45, the 15 with the focus the first time ({q})')
    check(PLAYED == [('hades-check-sdr.mkv', 45), ('hades-check-hdr10.mkv', 45)] and c.hold == 45,
          f'45: every picture held ({PLAYED})')
    summary = open(os.path.join(state, hc.SUMMARY_NAME)).read().splitlines()[0]
    check(summary.endswith(', each picture held 45 s'), 'the summary says so: ' + summary)
    check(c.seconds(doc['fp']) == '45' and c.seconds(doc['hdr3d']) == '45', 'the 3D cards say 45 seconds')
    c = checker()
    PLAYED.clear()
    Dialog.shown = []
    Dialog.script = [('select', 1), ('yesno', False)]
    c.run()
    q = question()
    check(len(q) == 1 and q[0][3]['defaultbutton'] == 11, 'the next check: 45 has the focus')
    check(PLAYED == [('hades-check-sdr.mkv', 0)] and c.hold == 0 and hc.read_hold(state) == 0,
          f'15: the clip as it is, and 15 kept ({PLAYED})')
    summary = open(os.path.join(state, hc.SUMMARY_NAME)).read().splitlines()[0]
    check(not summary.endswith(' s') and 'held' not in summary, 'and the summary as before: ' + summary)
    check(c.seconds(doc['fp']) == '15' and c.seconds(doc['hdr3d']) == '15', 'the 3D cards say 15 seconds')
    c = checker()
    Dialog.shown = []
    Dialog.script = [('select', 0)]
    ran = []
    c.entries = lambda: [(33652, lambda: ran.append('speakers')), (33653, lambda: ran.append('passthrough'))]
    c.run()
    check(ran == ['speakers', 'passthrough'] and not question(), 'only sounds: nothing asked')
    for title in (33800, 33850, 33870):
        c = checker()
        Dialog.shown = []
        Dialog.script = [('select', 1), ('yesno', True)]
        ran = []
        c.entries = lambda t=title: [(t, lambda: ran.append(c.hold))]
        c.run()
        check(ran == [45] and len(question()) == 1, f'card {title} by itself: asked, and run with its answer')

    # ---- the strings
    lang = os.path.join(os.path.dirname(os.path.abspath(LIB)), 'language')
    for code in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        text = open(os.path.join(lang, f'resource.language.{code}', 'strings.po'), encoding='utf-8').read()
        entry = {m[0]: (m[1], m[2]) for m in re.findall(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\n'
                                                         r'msgstr "((?:[^"\\]|\\.)*)"', text)}
        said = {n: entry.get(n, ('', ''))[1 if code != 'en_gb' else 0] for n in ('33654', '33675', '33851', '33871')}
        ids = {n: entry.get(n, ('', ''))[0] for n in said}
        check(all(ids[n] == ids_en[n] for n in ids) if code != 'en_gb' else True,
              f'{code}: the same English text as en_gb for each')
        if code == 'en_gb':
            ids_en = ids
        check(said['33654'].count('%s') == 2 and said['33675'].count('%s') == 1 and
              said['33851'].count('%s') == 1 and said['33871'].count('%s') == 1,
              f'{code}: the seconds in each text as %s')
        check(not re.search(r'\b15 (seconds|segundos)\b', ' '.join(said.values())), f'{code}: no fixed 15 seconds left')
finally:
    shutil.rmtree(work, ignore_errors=True)
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
