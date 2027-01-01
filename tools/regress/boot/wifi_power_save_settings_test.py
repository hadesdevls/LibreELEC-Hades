# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: Wireless Power Saving of the LibreELEC settings add-on (LibreELEC-settings-9442, 2.0, issue 51): off by
# default, its choice kept in the file that wifi-power-save of the iwd package reads, read as that script reads it,
# written before the script applies it, a failure to apply or to keep it said, and the setting hidden where the system
# has no wifi-power-save. modules/connman.py and defaults.py of the add-on are imported with stand-ins for Kodi (xbmc,
# xbmcgui, oe, log) and for D-Bus; wifi-power-save is a stand-in script that writes how it was run.
# usage: wifi_power_save_settings_test.py <the add-on: its folder with resources/>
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


# ---- the strings
IDS = [31354, 31355, 31356, 31357]


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


english = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
    entries = po_entries(p) if os.path.exists(p) else {}
    ok = all(len(entries.get(n, [])) == 1 for n in IDS)
    check(ok, f'{lang}: the strings of 9442, once each')
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: entries[n][0][0] for n in IDS}
        check(all(entries[n][0][1] == '' for n in IDS), 'en_gb: English in msgid, msgstr empty')
        continue
    check(all(entries[n][0][0] == english.get(n) for n in IDS), f'{lang}: the msgids are the English ones')
    check(all(entries[n][0][1] for n in IDS), f'{lang}: every one translated')
check(english and english.get(31355, '').startswith('Off (the default)') and 'On, ' in english.get(31355, '') and
      'kept after a restart' in english.get(31355, ''), 'en_gb: the help says off is the default, what on does, and that it is kept')


# ---- stand-ins for Kodi and D-Bus
class Dialog:
    shown = []

    def ok(self, h, t):
        Dialog.shown.append(('ok', h, t))


LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10)


class DBusError(Exception):
    pass


WIFI = '/net/connman/technology/wifi'
stand_ins = {
    'xbmc': xbmc, 'xbmcgui': xbmcgui, 'log': log,
    'dbussy': types.SimpleNamespace(DBusError=DBusError),
    'dbus_connman': types.SimpleNamespace(PATH_TECH_WIFI=WIFI, PATH_TECH_ETHERNET='/net/connman/technology/ethernet',
                                          Agent=object, Listener=object),
    'oe': types.SimpleNamespace(_=lambda n: f's{n}', get_service_state=lambda s: '0',
                                get_service_option=lambda *a: 'home', winOeMain=None, listObject={}),
    'regdomain': types.SimpleNamespace(REGDOMAIN_LIST=['NOT SET (00)'], get_regdomain=lambda: 'NOT SET (00)'),
    'oeWindows': types.SimpleNamespace(), 'ui_tools': types.SimpleNamespace(),
}
for name, mod in stand_ins.items():
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import modules  # noqa: E402
import connman  # noqa: E402

check(defaults.connman.get('WIFI_PS_CHOICE') == '/storage/.cache/hades-wifi-power-save' and
      defaults.connman.get('WIFI_PS_HELPER') == '/usr/lib/hades-iwd/wifi-power-save',
      'defaults: the choice and wifi-power-save where the iwd package has them')
s = connman.connman.struct[WIFI]['settings'].get('wifi_power_save', {})
check(s.get('type') == 'bool' and s.get('value') == '0' and s.get('name') == 31354 and s.get('InfoText') == 31355 and
      s.get('action') == 'set_wifi_power_save' and s.get('parent') == {'entry': 'Powered', 'value': ['1']} and
      s.get('order', 0) > connman.connman.struct[WIFI]['settings']['regdom']['order'],
      'the setting: on and off, off by default, under Wi-Fi while it is powered, after the regulatory domain')

work = tempfile.mkdtemp(prefix='wifi-power-save-settings-')
CHOICE = os.path.join(work, 'cache', 'hades-wifi-power-save')
HELPER = os.path.join(work, 'wifi-power-save')
CALLS = os.path.join(work, 'calls')
FAIL = os.path.join(work, 'fail')
c = connman.connman(None)
c.WAIT_CONF_FILE = os.path.join(work, 'cache', 'libreelec', 'network_wait')
c.WIFI_PS_CHOICE = CHOICE
c.WIFI_PS_HELPER = HELPER


class Item:
    def __init__(self, value):
        self.p = {'category': WIFI, 'entry': 'wifi_power_save', 'value': value}

    def getProperty(self, k):
        return self.p[k]

    def setProperty(self, k, v):
        self.p[k] = v


def setting():
    return connman.connman.struct[WIFI]['settings']['wifi_power_save']


def calls():
    return open(CALLS).read().splitlines() if os.path.exists(CALLS) else []


def reset():
    for p in (CALLS, FAIL):
        if os.path.exists(p):
            os.remove(p)
    Dialog.shown.clear()
    LOG.clear()


# 1: a system without wifi-power-save: the setting hidden, nothing written when it is set anyway
c.load_values()
check(setting().get('hidden') == 'true', '1 no wifi-power-save: the setting hidden')
c.set_wifi_power_save(listItem=Item('1'))
check(not os.path.exists(CHOICE) and Dialog.shown == [], '1 no wifi-power-save: nothing written, nothing said')

# the stand-in: it writes how it was run and the choice it finds then, and says what the script says
with open(HELPER, 'w') as f:
    f.write(f'''#!/bin/sh
c=$(head -n 1 {CHOICE} 2>/dev/null | tr -d ' \\t\\r'); [ "$c" = on ] || c=off
echo "$* PATH=$PATH choice=$c" >> {CALLS}
if [ -f {FAIL} ]; then echo "wlan0: power saving could not be set $c"; echo "set $c 0"; exit 0; fi
echo "wlan0: power saving $c"; echo "set $c 1"
''')

# 2-3: shown, and read as wifi-power-save reads the choice
reset(); c.load_values()
check('hidden' not in setting() and setting()['value'] == '0', '2 no choice: shown, off')
os.makedirs(os.path.dirname(CHOICE), exist_ok=True)
for text, want in (('on\r\n', '1'), (' on \n', '1'), ('ON\n', '0'), ('\non\n', '0'), ('off\n', '0'),
                   ('o\rn\n', '1'), ('on\roff\n', '0'), ('on\noff\n', '1'), ('\ron', '1')):
    open(CHOICE, 'w', newline='').write(text)
    c.load_values()
    check(setting()['value'] == want, f'3 the choice {text!r}: {"on" if want == "1" else "off"}')
os.remove(CHOICE)

# 4: on: kept before it is applied, applied once with PATH of the system, nothing said
reset(); item = Item('1')
c.set_wifi_power_save(listItem=item)
check(open(CHOICE).read() == 'on\n', '4 on: the file says on')
check(calls() == ['apply PATH=/usr/bin:/usr/sbin choice=on'], f'4 on: applied once, after it was kept ({calls()})')
check(Dialog.shown == [] and (1, 'wifi-power-save: set on 1') in LOG, '4 on: nothing said, the log of Kodi has it')

# 5: off: no file, applied
reset(); c.set_wifi_power_save(listItem=Item('0'))
check(not os.path.exists(CHOICE) and calls() == ['apply PATH=/usr/bin:/usr/sbin choice=off'] and Dialog.shown == [],
      '5 off: no file, applied, nothing said')

# 6: the adapter refuses: the choice kept, said once
reset(); open(FAIL, 'w').close()
c.set_wifi_power_save(listItem=Item('1'))
check(open(CHOICE).read() == 'on\n' and Dialog.shown == [('ok', 's31354', 's31356')] and
      any(l == 3 for l, m in LOG), '6 not applied now: kept, said, an error in the log of Kodi')
os.remove(CHOICE)

# 7: the choice cannot be kept (a file where its folder would be): nothing applied, said, the item back to off
reset(); blocked = os.path.join(work, 'blocked')
open(blocked, 'w').close()
c.WIFI_PS_CHOICE = os.path.join(blocked, 'hades-wifi-power-save')
item = Item('1')
c.set_wifi_power_save(listItem=item)
check(calls() == [] and Dialog.shown == [('ok', 's31354', 's31357')] and setting()['value'] == '0' and
      item.getProperty('value') == '0', '7 not kept: nothing applied, said, the item shows off again')
c.WIFI_PS_CHOICE = CHOICE

shutil.rmtree(work)
print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
sys.exit(0 if fails == 0 else 1)
