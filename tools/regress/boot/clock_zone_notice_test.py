# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (2.0): the question of the LibreELEC settings add-on when the time zone was left at UTC on a computer whose clock
# keeps local time (hades_clock.py, LibreELEC-settings-9441), with stand-ins for Kodi (xbmc, xbmcgui), for oe (its
# settings, its strings and the System module) and for log and timezone: asked once, only while Kodi rests on its home
# screen, with the difference and the way to the setting; the answer opens the list of time zones on the zone of now,
# or nothing; nothing is asked without what clock-measure writes, and nothing guesses or sets a zone. Also its strings
# in en_gb, es_es, es_ar and es_mx, and that the service of the add-on asks it after the passthrough proposal.
# usage: clock_zone_notice_test.py <the add-on: its folder with resources/>
import os
import re
import sys
import tempfile
import types

ADDON = sys.argv[1]
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- the strings: in the four languages of Hades, the two questions with their two %s, the Spanish ones translated
def po(lang):
    path = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n(?:\n|\Z)', text):
        out[int(m.group(1))] = (m.group(2), m.group(3))
    return out


IDS = (31350, 31351, 31352, 31353)
en = po('en_gb')
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    s = po(lang)
    check(all(i in s for i in IDS), f'{lang}: the strings {IDS} are there, each ending in an empty line')
    for i in IDS:
        if i not in s:
            continue
        check(s[i][0] == en.get(i, ('',))[0], f'{lang} #{i}: the same msgid as en_gb')
        shown = s[i][1] or s[i][0]
        if i in (31350, 31351):
            check(shown.count('%s') == 2, f'{lang} #{i}: two %s, the difference and the way ({shown[:60]}...)')
        if lang != 'en_gb':
            check(s[i][1] != '', f'{lang} #{i}: translated')
check('ahead' in en.get(31350, ('',))[0] and 'behind' in en.get(31351, ('',))[0], 'en_gb: ahead and behind')

# ---- stand-ins
calls = []
state = {}


class Player:
    def isPlaying(self):
        return state['playing']


class Dialog:
    def yesno(self, heading, text, nolabel='', yeslabel='', **k):
        calls.append(('yesno', heading, text, nolabel, yeslabel))
        return state['answer']


xbmc = types.ModuleType('xbmc')
xbmc.Player = Player
xbmc.getCondVisibility = lambda c: state['screensaver'] if c == 'System.ScreenSaverActive' else False
xbmc.getGlobalIdleTime = lambda: state['idle']
xbmcgui = types.ModuleType('xbmcgui')
xbmcgui.Dialog = Dialog
xbmcgui.getCurrentWindowId = lambda: state['window']
xbmcgui.getCurrentWindowDialogId = lambda: state['dialog']
log = types.ModuleType('log')
log.INFO = log.ERROR = log.DEBUG = 0
log.log = lambda *a, **k: None
tz = types.ModuleType('timezone')
tz.get_timezone = lambda: 'UTC'


class System:
    def __init__(self):
        self.struct = {'ident': {'settings': {'timezone': {'value': ''}}}}

    def set_timezone(self, listItem=None):
        calls.append(('set_timezone', self.struct['ident']['settings']['timezone']['value']))


oe = types.ModuleType('oe')
oe.settings = {}
oe.read_setting = lambda m, s, default=None: oe.settings.get((m, s), default)


def write_setting(m, s, v, main_node='settings'):
    oe.settings[(m, s)] = v


oe.write_setting = write_setting
oe._ = lambda i: {31350: 'AHEAD [%s] [%s]', 31351: 'BEHIND [%s] [%s]'}.get(i, f'#{i}')
oe.dictModules = {}
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('timezone', tz), ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
try:
    import hades_clock as hc
except Exception as e:
    check(False, f'hades_clock imports ({e!r})')
    print(f'FAILED ({fails})')
    sys.exit(1)

tmp = tempfile.mkdtemp()
hc.HINT = os.path.join(tmp, 'clock-zone')


def fresh(hint='3600\n2026-12-09 10:00:00 UTC: the time zone is UTC all the year\n', asked=None, **kw):
    calls.clear()
    oe.settings.clear()
    oe.settings[('libreelec', 'wizard_completed')] = 'True'
    if asked:
        oe.settings[('hades', 'clockzone')] = asked
    oe.dictModules = {'system': System()}
    state.update({'playing': False, 'window': 10000, 'dialog': 9999, 'screensaver': False, 'idle': 60,
                  'answer': False})
    state.update(kw)
    if hint is None:
        if os.path.exists(hc.HINT):
            os.remove(hc.HINT)
    else:
        open(hc.HINT, 'w').write(hint)


def asked():
    return [c for c in calls if c[0] == 'yesno']


# 1. said, once, with the difference and the way to the setting; Not now changes nothing
fresh()
r = hc.propose()
q = asked()
check(r == 'told' and len(q) == 1, f'1: asked once ({r}, {len(q)})')
check(q and q[0][1] == '#32420' and q[0][2] == 'AHEAD [1 h] [#32002 > #32189 > #32420]' and q[0][3] == '#31353' and
      q[0][4] == '#31352', f'1: the heading Timezone, 1 h ahead, the way System > OS Configuration > Timezone, the two answers ({q})')
check(oe.settings.get(('hades', 'clockzone')) == 'asked', '1: kept as asked')
check(not [c for c in calls if c[0] == 'set_timezone'], '1: Not now: no list opened, nothing set')
r = hc.propose()
check(r == 'asked before' and len(asked()) == 1, f'1: not asked again ({r})')
# 2. the answer opens the list on the zone of now
fresh(answer=True)
r = hc.propose()
check(r == 'told, chosen' and ('set_timezone', 'UTC') in calls,
      f'2: Choose the time zone: the list of LibreELEC settings, opened on the zone of now ({r}, {calls[-1:]})')
# 3. behind, and the amounts as offsets of time zones say them
for hint, words in (('-18000', 'BEHIND [5 h]'), ('19800', 'AHEAD [5 h 30 min]'), ('2700', 'AHEAD [45 min]'),
                    ('3625', 'AHEAD [1 h]'), ('-45000', 'BEHIND [12 h 30 min]')):
    fresh(hint=hint + '\n')
    hc.propose()
    check(asked() and asked()[0][2].startswith(words + ' '), f'3: {hint} s: "{words}" ({asked()[:1]})')
# 4. nothing to say: no file, a file that is not a number, 0, beyond 14 h
for hint in (None, 'x\n', '0\n', '50401\n', '\n'):
    fresh(hint=hint)
    r = hc.propose()
    check(r == 'nothing to say' and not asked() and ('hades', 'clockzone') not in oe.settings,
          f'4: {hint!r}: not asked, nothing kept ({r})')
# 5. not while Kodi does not rest on its home screen; asked later
for what, kw in (('a video plays', {'playing': True}), ('a dialog is open', {'dialog': 10100}),
                 ('another window', {'window': 10025}), ('a key pressed 2 s ago', {'idle': 2}),
                 ('the screensaver', {'screensaver': True})):
    fresh(**kw)
    r = hc.propose()
    check(r == 'not resting' and not asked() and ('hades', 'clockzone') not in oe.settings,
          f'5: {what}: not asked now, nothing kept ({r})')
fresh()
oe.settings.pop(('libreelec', 'wizard_completed'))
check(hc.propose() == 'not resting' and not asked(), '5: the first-start wizard not done: not asked')
# 6. nothing guesses or sets a zone by itself
src = open(os.path.join(LIB, 'hades_clock.py'), encoding='utf-8').read()
check('set_timezone(' not in src.replace('system.set_timezone()', '') and 'guess_timezone' not in src,
      '6: the only way to a zone is the list the user chooses from')
# 7. the service asks it, after the passthrough proposal, from the same thread
svc = open(os.path.join(ADDON, 'service.py'), encoding='utf-8').read()
m = re.search(r'def proposals\(\):\n(?:    .*\n)*?    propose_passthrough\(\)\n    propose_clock_zone\(\)\n', svc)
check(m is not None, '7: proposals() asks the passthrough first, then the time zone')
check('threading.Thread(target=proposals, daemon=True).start()' in svc and
      'target=propose_passthrough' not in svc, '7: the loop of the service starts proposals() once a minute')
check(re.search(r'def propose_clock_zone\(\):\n(?:    .*\n)*?        hades_clock\.propose\(\)\n    except Exception', svc)
      is not None, '7: whatever goes wrong in it stays there')
print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
