# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: the firewall of the LibreELEC settings add-on when its service failed (LibreELEC-settings-9881, 2.0): where
# iptables.service is in the failed state (iptables_helper could not load every rule of the choice, and gave that
# family the rules of a home network or a stricter filter), the setting says so in its name and its help, in every
# language of the add-on; where it started well, or is off, it is shown as before; a systemctl that cannot be run is
# taken as no failure; and the choices keep the plain name as their title. modules/connman.py, oeWindows.py and
# defaults.py of the add-on are imported with stand-ins for Kodi (xbmc, xbmcgui, xbmcaddon, oe, log) and for D-Bus;
# systemctl is a stand-in script that writes how it was run.
# usage: firewall_settings_test.py <the add-on: its folder with resources/>
import glob
import os
import re
import shutil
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


# ---- the strings: in English and in every language of the add-on that has Hades' texts (those with #32990)
IDS = (32996, 32997)


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


langs = {}
for p in sorted(glob.glob(os.path.join(ADDON, 'resources', 'language', 'resource.language.*', 'strings.po'))):
    e = po_entries(p)
    if 32990 in e:
        langs[os.path.basename(os.path.dirname(p))[len('resource.language.'):]] = e
en = langs.get('en_gb', {})
check(all(len(en.get(n, [])) == 1 and en[n][0][1] == '' for n in IDS), 'en_gb: the strings of 9881, once each, English in msgid')
english = {n: en[n][0][0] for n in IDS if en.get(n)}
check(english.get(32996) == 'some rules not loaded' and
      all(w in english.get(32997, '') for w in ('could not load all the rules', 'rules of a home network',
                                                'stricter filter', 'still filters', 'system log', 'starts the firewall again')),
      'en_gb: the name says some rules were not loaded; the help says what is used instead, the log, and how to start it again')
# (US English has only what it spells in another way)
bad = [lang for lang, e in sorted(langs.items()) if lang not in ('en_gb', 'en_us') and not all(
    len(e.get(n, [])) == 1 and e[n][0][0] == english.get(n) and e[n][0][1] and '%' not in e[n][0][1] for n in IDS)]
check(len(langs) >= 72 and not bad, f'{len(langs)} languages: both strings once, the English msgid, translated (not so: {bad[:8]})')
for lang in ('es_es', 'es_ar', 'es_mx'):
    check(langs.get(lang, {}).get(32997, [('', '')])[0][1].startswith('La última vez que se inició, el cortafuegos'),
          f'{lang}: the help in Spanish')


# ---- stand-ins for Kodi and D-Bus
class Dialog:
    def ok(self, h, t): pass

    def select(self, h, items, **kw): return -1


class ListItem:
    def __init__(self, label=''):
        self.label, self.p = label, {}

    def setProperty(self, k, v): self.p[k] = v

    def getProperty(self, k): return self.p.get(k, '')


class Addon:
    def __init__(self, **k): pass

    def getAddonInfo(self, k): return ''


LOG = []
STATE = {'iptables': '0', 'RULES': 'home'}
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, WindowXMLDialog=object, ListItem=ListItem,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10)


class DBusError(Exception):
    pass


stand_ins = {
    'xbmc': xbmc, 'xbmcgui': xbmcgui, 'xbmcaddon': types.SimpleNamespace(Addon=Addon), 'log': log,
    'dbussy': types.SimpleNamespace(DBusError=DBusError),
    'dbus_connman': types.SimpleNamespace(PATH_TECH_WIFI='/net/connman/technology/wifi',
                                          PATH_TECH_ETHERNET='/net/connman/technology/ethernet', Agent=object,
                                          Listener=object),
    'oe': types.SimpleNamespace(_=lambda n: f's{n}', get_service_state=lambda s: STATE[s],
                                get_service_option=lambda s, o, d=None: STATE[o], winOeMain=None, listObject={}),
    'regdomain': types.SimpleNamespace(REGDOMAIN_LIST=['NOT SET (00)'], get_regdomain=lambda: 'NOT SET (00)'),
    'ui_tools': types.SimpleNamespace(),
}
for name, mod in stand_ins.items():
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402,F401
import oeWindows  # noqa: E402
sys.modules['oeWindows'] = oeWindows
import modules  # noqa: E402,F401
import connman  # noqa: E402

work = tempfile.mkdtemp(prefix='firewall-settings-')
CALLS = os.path.join(work, 'calls')
EXIT = os.path.join(work, 'exit')
SYSTEMCTL = os.path.join(work, 'systemctl')
with open(SYSTEMCTL, 'w') as f:
    f.write(f'#!/bin/sh\necho "$*" >> {CALLS}\nexit $(cat {EXIT} 2>/dev/null || echo 1)\n')
os.chmod(SYSTEMCTL, 0o755)
c = connman.connman(None)
c.WAIT_CONF_FILE = os.path.join(work, 'network_wait')
c.WIFI_PS_CHOICE = os.path.join(work, 'wifi-power-save-choice')
c.WIFI_PS_HELPER = os.path.join(work, 'no-wifi-power-save')
c.NF_CUSTOM_PATH = os.path.join(work, 'iptables') + '/'
c.SYSTEMCTL = SYSTEMCTL


def setting():
    return connman.connman.struct['advanced']['settings']['netfilter']


def calls():
    return open(CALLS).read().splitlines() if os.path.exists(CALLS) else []


def run(state, rules, exit_code):
    for p in (CALLS, EXIT):
        if os.path.exists(p):
            os.remove(p)
    if exit_code is not None:
        open(EXIT, 'w').write(f'{exit_code}\n')
    STATE.update(iptables=state, RULES=rules)
    LOG.clear()
    c.load_values()
    return setting()


def plain(s):
    return s['name'] == 32395 and s['InfoText'] == 771 and 'menuname' not in s


# 1: off: shown as before, systemctl not asked
s = run('0', 'home', 0)
check(plain(s) and s['value'] == 's32397' and calls() == [], f'1 off: as before, nothing asked ({s["name"]!r}, {calls()})')
# 2: on, started well (is-failed answers 1): as before, asked once and only that
s = run('1', 'home', 1)
check(plain(s) and s['value'] == 's32398' and calls() == ['is-failed --quiet iptables.service'],
      f'2 on, started well: as before ({s["name"]!r}, {calls()})')
# 3: on, failed (is-failed answers 0): the name and the help say it; the choice is the same
s = run('1', 'home', 0)
check(s['name'] == 's32395 (s32996)' and s['menuname'] == 32395 and s['InfoText'] == 32997 and s['value'] == 's32398',
      f'3 on, failed: "Firewall (some rules not loaded)", its help, the same choice ({s["name"]!r}, {s["InfoText"]})')
# 4: started well again: back to as before
s = run('1', 'home', 1)
check(plain(s), f'4 started well again: as before ({s["name"]!r})')
# 5: the custom rules, failed: said too, the choice is still Custom
os.makedirs(c.NF_CUSTOM_PATH, exist_ok=True)
open(c.NF_CUSTOM_PATH + 'rules.v4', 'w').close()
s = run('1', 'custom', 0)
check(s['name'] == 's32395 (s32996)' and s['value'] == 's32396' and 's32396' in s['values'],
      f'5 custom, failed: said, the choice still Custom ({s["name"]!r}, {s["value"]})')
# 6: off after a failure: as before, not asked
s = run('0', 'home', 0)
check(plain(s) and calls() == [], f'6 off after a failure: as before, not asked ({s["name"]!r})')
# 7: a systemctl that cannot be run: as before, a warning in the log of Kodi, no error
c.SYSTEMCTL = os.path.join(work, 'no-systemctl')
s = run('1', 'home', 0)
check(plain(s) and any(l == 2 and 'iptables.service' in m for l, m in LOG), f'7 no systemctl: as before, a warning ({LOG})')
c.SYSTEMCTL = SYSTEMCTL
check(connman.connman.SYSTEMCTL == '/usr/bin/systemctl', 'the systemctl of the system: /usr/bin/systemctl')

# 8: the window: the failed name is drawn as it is, and its choices keep the plain name as their title; a name of
# a number, and a name of text without a plain name (the time zone), as before
items = []
w = object.__new__(oeWindows.mainWindow)
w.getControl = lambda n: types.SimpleNamespace(reset=lambda: None, addItem=lambda i: items.append(i))
struct = {'advanced': {'order': 1, 'name': 32368, 'settings': {
    'netfilter': {'order': 1, 'name': 's32395 (s32996)', 'menuname': 32395, 'value': 's32398', 'type': 'multivalue',
                  'values': ['s32397', 's32398'], 'action': 'init_netfilter', 'InfoText': 32997},
    'plain': {'order': 2, 'name': 32395, 'value': 's32398', 'type': 'multivalue', 'values': ['s32398'],
              'action': 'init_netfilter', 'InfoText': 771},
    'zone': {'order': 3, 'name': 's32420 (Europe/Madrid)', 'value': 'Europe/Madrid', 'type': 'multivalue',
             'values': ['Europe/Madrid'], 'action': 'x'}}}}
w.build_menu(struct)
got = {i.getProperty('entry'): (i.label, i.getProperty('menuname'), i.getProperty('InfoText')) for i in items if i.getProperty('entry')}
check(got.get('netfilter') == ('s32395 (s32996)', 's32395', 's32997'),
      f'8 the window: the failed name, the plain name as the title of its choices, its help ({got.get("netfilter")})')
check(got.get('plain') == ('s32395', 's32395', 's771') and got.get('zone') == ('s32420 (Europe/Madrid)', '', ''),
      f'8 the window: a name of a number and the time zone as before ({got.get("plain")}, {got.get("zone")})')

shutil.rmtree(work)
print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
sys.exit(0 if fails == 0 else 1)
