# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Run CheckSetup.play against a simulated player, clock and replaceable Home.
# Own all inputs. Nothing opens a media file or connects to an actual player.
import sys
from types import SimpleNamespace

sys.path.insert(0, sys.argv[1])
sys.modules['xbmc'] = SimpleNamespace(getInfoLabel=lambda key: 'decoder', getCondVisibility=lambda key: True)
sys.modules['xbmcgui'] = SimpleNamespace()
sys.modules['xbmcaddon'] = SimpleNamespace()
sys.modules['oe'] = SimpleNamespace()
sys.modules['log'] = SimpleNamespace(INFO=1, WARNING=2, log=lambda *args: None)
import hades_check_ui as ui

LEGACY = 'hades.check.running'
LOCAL = 'hades.info.request'
API = 'hades.info.api'
REVISION = 'hades.info.revision'
SAMPLE = 'hades.info.sample'
LEFT = 'hades.video.scaling'
RIGHT = 'hades.video.tonemap'


class Window:
    def __init__(self, player):
        self.player = player
        self.serial = player.serial
        self.request = None

    def getProperty(self, key):
        p = self.player
        if self.serial != p.serial:
            return ''
        if key == API:
            return '1' if p.modern and p.hidden != p.frame else ''
        if p.modern:
            if key == SAMPLE:
                if p.event in ('pending', 'pending-sound'):
                    return ''
                return '1' if p.event in ('change-title', 'change-state') else str(p.revision)
            if key == REVISION:
                if p.audio or p.event in ('early', 'change-initial', 'pending', 'no-revision'):
                    return ''
                return '1' if p.event in ('change-output', 'change-title', 'change-state') else str(p.revision)
            if key == 'hades.play.id':
                if p.audio or p.event == 'no-title':
                    return ''
                return str(p.revision) if p.event == 'change-title' else '77'
            if key == 'hades.play.state':
                if p.audio or p.event == 'no-state':
                    return ''
                if p.event in ('early', 'change-initial', 'pending'):
                    return 'starting'
                return 'changing' if p.event == 'change-state' and p.revision == 1 else 'ready'
        if key == LOCAL and p.modern:
            return '1' if self.request == p.epoch else ''
        if key in (LEFT, RIGHT):
            value = str(p.revision) if self.request == p.epoch or p.props.get(LEGACY) == '1' else ''
            if key == LEFT:
                if p.event == 'mid-replace' and not p.once:
                    p.replace()
                    p.once = True
                if p.event in ('churn', 'pending', 'pending-sound') or (
                        p.event.startswith('change') and not p.once):
                    p.revision += 1
                    p.once = True
            return value
        return p.props.get(key, '')

    def setProperty(self, key, value):
        p = self.player
        if self.serial != p.serial:
            return
        p.writes.append(key)
        if key == LOCAL and p.modern:
            self.request = p.epoch
        else:
            p.props[key] = value

    def clearProperty(self, key):
        p = self.player
        if self.serial != p.serial:
            return
        p.clears.append(key)
        if key == LOCAL and p.modern:
            self.request = None
        else:
            p.props.pop(key, None)


class Player:
    def __init__(self, event, modern, other, audio):
        self.event = event
        self.modern = modern
        self.audio = audio
        self.serial = self.epoch = self.revision = 1
        self.hidden = -1
        self.frame = 0
        self.clock = 0.0
        self.writes, self.clears = [], []
        self.playing = self.once = False
        self.props = {LEGACY: '1'} if other else {}

    def home(self, number):
        if number != 10000:
            raise AssertionError(number)
        if self.event == 'gap' and self.frame == 2:
            raise RuntimeError('no Home')
        return Window(self)

    def replace(self):
        self.serial += 1
        self.epoch += 1
        self.revision += 1
        self.props.clear()

    def waitForAbort(self, seconds):
        self.clock += seconds
        self.frame += 1
        if self.frame == 2:
            if self.event in ('replace', 'gap', 'missing-api'):
                self.replace()
                if self.event == 'missing-api':
                    self.hidden = self.frame
            if self.event == 'cleared':
                self.epoch += 1
                self.revision += 1
                self.props.clear()
            if self.event == 'other-closed':
                self.props.pop(LEGACY, None)
            if self.event == 'abort':
                return True
        return False

    def monotonic(self):
        return self.clock

    def play(self, path, windowed):
        if self.event == 'play':
            raise RuntimeError('play')
        self.playing = True

    def isPlaying(self):
        return self.playing and self.clock < 3.0

    def getTime(self):
        return self.clock

    def stop(self):
        self.playing = False
        if self.event == 'stop':
            raise RuntimeError('stop')


def run(event='', modern=True, other=False, audio=False):
    sim = Player(event, modern, other, audio)
    ui.time = sim
    ui.xbmcgui.Window = sim.home
    setup = ui.CheckSetup.__new__(ui.CheckSetup)
    setup.monitor = setup.player = sim
    setup.home = Window(sim)

    def tick(position, values):
        if event == 'tick':
            raise RuntimeError('tick')
        return event != 'stop'

    try:
        samples = setup.play('clip', (LEFT, RIGHT), 3, windowed=audio, tick=tick, step=0.25 if audio else 0.5)
    except ui.Abort:
        if event != 'abort':
            raise
        samples = []
    except RuntimeError as error:
        if str(error) != event:
            raise
        samples = []
    else:
        if event in ('abort', 'play', 'tick', 'stop'):
            raise AssertionError('error swallowed in ' + event)
    return sim, [(s[LEFT], s[RIGHT]) for s in samples]


failed = 0


def check(ok, message):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + message)
    failed += not ok


first, second, empty = ('1', '1'), ('2', '2'), ('', '')
sim, rows = run()
check(rows == [first] * 6 and sim.writes == sim.clears == [LOCAL], 'one request per clip')
sim, rows = run(audio=True)
check(rows == [first] * 12 and sim.clock == 3 and sim.writes == [LOCAL], 'audio retains quarter-second samples')
sim, rows = run(other=True)
check(sim.props == {LEGACY: '1'} and sim.clears == [LOCAL], 'a shared reader keeps its flag')
sim, rows = run('other-closed', other=True)
check(rows == [first] * 6 and sim.writes == [LOCAL], 'closing a shared reader leaves the clip running')
sim, rows = run(modern=False)
check(rows == [first] * 6 and sim.writes == sim.clears == [LEGACY], 'an older player uses its shared flag')
sim, rows = run(modern=False, other=True)
check(sim.props == {LEGACY: '1'} and not sim.writes and not sim.clears, 'an existing shared flag is borrowed')
sim, rows = run('other-closed', modern=False, other=True)
check(rows == [first] * 6 and sim.writes == sim.clears == [LEGACY], 'renew a lost shared flag on an old player')
for event, message in (('replace', 'after Home is replaced'), ('cleared', 'after Home is cleared')):
    sim, rows = run(event)
    check(rows == [first] + [second] * 5 and sim.writes == [LOCAL] * 2 and sim.clears == [LOCAL],
          'restore the request ' + message)
for event in ('gap', 'missing-api'):
    sim, rows = run(event)
    check(rows == [first, empty] + [second] * 4 and sim.writes == [LOCAL] * 2,
          'wait for Home without claiming the legacy flag during ' + event)
sim, rows = run('mid-replace')
check(rows == [second] * 6 and sim.writes == [LOCAL] * 2, 'discard a sample across two Home windows')
sim, rows = run('changed')
check(rows == [second] * 6 and sim.clock == 3, 'a revision change gets one immediate retry')
sim, rows = run('churn')
check(rows == [empty] * 6 and sim.revision == 13, 'do not report a mixed sample or retry indefinitely')
for event in ('abort', 'play', 'tick', 'stop'):
    sim, rows = run(event)
    check(not rows and sim.clears == [LOCAL] and not sim.props, 'release after ' + event)
sim, rows = run('early')
check(rows == [first] * 6, 'accept complete initial pictures before the revision')
sim, rows = run('change-initial')
check(rows == [second] * 6, 'retry a changed sample during startup')
sim, rows = run('change-sound', audio=True)
check(rows == [second] * 12, 'retry a changed audio sample without a video revision')
sim, rows = run('change-output')
check(rows == [second] * 6, 'retry an output update without a detail revision change')
sim, rows = run('change-title')
check(rows == [second] * 6, 'retry a title change')
sim, rows = run('change-state')
check(rows == [second] * 6, 'retry a state change')
sim, rows = run('pending')
check(rows == [empty] * 6, 'reject a partial video delivery between two empty revisions')
sim, rows = run('pending-sound', audio=True)
check(rows == [empty] * 12, 'reject a partial audio delivery')
sim, rows = run('no-revision')
check(rows == [empty] * 6, 'a ready picture needs a revision')
sim, rows = run('no-title')
check(rows == [empty] * 6, 'a ready picture needs a title')
sim, rows = run('no-state')
check(rows == [empty] * 6, 'a picture needs a known state')
print('CHECK-READERS %s (%d failed)' % ('FAILED' if failed else 'PASSED', failed))
raise SystemExit(1 if failed else 0)
