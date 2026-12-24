# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: "Turn On over the Network" of the LibreELEC settings add-on (Network > Wired Networks, LibreELEC-settings-9940):
# a switch for each wired adapter that a Wake-on-LAN message can turn the computer on through, on by default, with its
# address in the name; its help says what to look at when the computer does not turn on, and never that it cannot.
# modules/connman.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log) and for D-Bus, and runs
# the real wake-on-lan of packages/network/ethtool, with a stand-in for ethtool and /sys/class/net in a folder.
# usage: wake_on_lan_settings_test.py <the add-on: its folder with resources/> <wake-on-lan>
import os
import re
import shutil
import sys
import tempfile
import types

ADDON, SCRIPT = sys.argv[1:3]
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- the strings
def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


entries = po_entries(os.path.join(ADDON, 'resources', 'language', 'resource.language.en_gb', 'strings.po'))
check(all(len(entries.get(n, [])) == 1 and entries[n][0][0] and entries[n][0][1] == '' for n in (34940, 34941, 34942)),
      'en_gb: the strings of 9940, once each, English in msgid')
text = entries.get(34941, [('', '')])[0][0]
check(text.startswith('On (the default)') and 'Wake-on-LAN' in text and 'ErP' in text and 'If it does not turn on' in text and
      'kept after a restart' in text, 'the help: on is the default, what to look at if it does not turn on, and that it is kept')
check(not re.search(r'cannot|not support|unable|incompatible|will not', text, re.I),
      'the help: nothing says that this computer cannot')


# ---- stand-ins for Kodi and D-Bus
class Dialog:
    shown = []

    def ok(self, h, t):
        Dialog.shown.append((h, t))


LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
WIRED = '/net/connman/technology/ethernet'
stand_ins = {
    'xbmc': types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object),
    'xbmcgui': types.SimpleNamespace(Dialog=Dialog, Window=object, DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10),
    'log': log, 'dbussy': types.SimpleNamespace(DBusError=type('DBusError', (Exception,), {})),
    'dbus_connman': types.SimpleNamespace(PATH_TECH_WIFI='/net/connman/technology/wifi', PATH_TECH_ETHERNET=WIRED,
                                          Agent=object, Listener=object,
                                          manager_get_technologies=lambda: [(WIRED, {'Powered': 1})],
                                          clock_get_properties=lambda: {}),
    'oe': types.SimpleNamespace(_=lambda n: f's{n}', get_service_state=lambda s: '0', get_service_option=lambda *a: 'home',
                                winOeMain=None, listObject={}, xbmcm=types.SimpleNamespace(abortRequested=lambda: False)),
    'regdomain': types.SimpleNamespace(REGDOMAIN_LIST=['NOT SET (00)'], get_regdomain=lambda: 'NOT SET (00)'),
    'oeWindows': types.SimpleNamespace(), 'ui_tools': types.SimpleNamespace(),
}
for name, mod in stand_ins.items():
    sys.modules[name] = mod
os.environ.pop('CONFIG_CACHE', None)
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import connman  # noqa: E402

check(defaults.connman.get('WOL_HELPER') == '/usr/lib/hades-ethtool/wake-on-lan',
      'defaults: wake-on-lan where the ethtool package has it')
if not hasattr(connman.connman, 'set_wake_on_lan'):
    check(False, 'the add-on has the switches')
    print(f'{fails} FAILED')
    sys.exit(1)

work = tempfile.mkdtemp(prefix='wake-on-lan-settings-')
CHOICE = os.path.join(work, 'cache', 'hades-wake-on-lan')
NIC = os.path.join(work, 'nic')
HELPER = os.path.join(work, 'wake-on-lan')


def write(path, line):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(line + '\n')


def read(path):
    return open(path, encoding='utf-8').read().strip() if os.path.exists(path) else None


def adapter(name, address, can='pumbg', now='g'):
    os.makedirs(os.path.join(work, 'net', name, 'device', 'power'))
    write(os.path.join(work, 'net', name, 'address'), address)
    write(os.path.join(work, 'net', name, 'device', 'power', 'wakeup'), 'enabled')
    write(os.path.join(NIC, name + '.can'), can)
    write(os.path.join(NIC, name + '.is'), now)


write(os.path.join(work, 'ethtool'), f'''#!/bin/sh
case "$1" in
  -P) echo "Permanent address: $(cat {work}/net/$2/address)" ;;
  -s) [ -e {NIC}/$2.stuck ] && exit 75; echo $4 > {NIC}/$2.is ;;
  *) printf '\\tSupports Wake-on: %s\\n\\tWake-on: %s\\n' "$(cat {NIC}/$1.can)" "$(cat {NIC}/$1.is)" ;;
esac''')
os.chmod(os.path.join(work, 'ethtool'), 0o755)


class Item:
    def __init__(self, entry, value):
        self.p = {'category': WIRED, 'entry': entry, 'value': value}

    def getProperty(self, k):
        return self.p[k]

    def setProperty(self, k, v):
        self.p[k] = v


class Window:
    visible = True
    activePage = ('connman', 'menu_loader')
    shown = None

    def build_menu(self, struct, page=None):
        Window.shown = {k: dict(v) for k, v in struct[WIRED]['settings'].items()}


c = connman.connman(None)
c.visible = True
c.WOL_HELPER = HELPER
connman.oe.winOeMain = Window()


def switches():
    '''What the page of the network shows of them, once it opens.'''
    Dialog.shown.clear()
    LOG.clear()
    c.menu_loader()
    return {k[len('wake_on_lan_'):]: (v['name'], v['value']) for k, v in Window.shown.items() if k != 'Powered'}


# 1: a system without wake-on-lan, or no adapter that can: the group as before
check(switches() == {} and Window.shown['Powered']['value'] == '1', '1 no wake-on-lan in the system: the page as before')
write(HELPER, f'''HADES_WOL_CHOICE={CHOICE} HADES_SYS_NET={work}/net HADES_ETHTOOL={work}/ethtool
export HADES_WOL_CHOICE HADES_SYS_NET HADES_ETHTOOL
[ "$PATH" = /usr/bin:/usr/sbin ] || {{ echo "the PATH of Kodi: $PATH"; exit 9; }}
exec /bin/sh {os.path.abspath(SCRIPT)} "$@"''')
adapter('eth0', '00:11:22:33:44:55', can='d', now='d')
check(switches() == {}, '2 an adapter without it: no switch, nothing said')

# 3: one adapter: its address in the name, on as it is by default
adapter('eth1', '00:11:22:33:44:66')
check(switches() == {'eth1': ('s34940 (00:11:22:33:44:66)', '1')}, f'3 one adapter that can: its address, on ({switches()})')
row = Window.shown['wake_on_lan_eth1']
check(row['type'] == 'bool' and row['InfoText'] == 34941 and row['action'] == 'set_wake_on_lan' and 'parent' not in row and
      row['order'] > Window.shown['Powered']['order'], '3 a switch with its help, after "Active", whatever that says')

# 4: off, then on
item = Item('wake_on_lan_eth1', '0')
c.set_wake_on_lan(listItem=item)
check(read(CHOICE) == 'off 00:11:22:33:44:66' and read(f'{NIC}/eth1.is') == 'd' and item.getProperty('value') == '0' and
      Dialog.shown == [], f'4 off: kept, set now, nothing said ({read(CHOICE)}, {read(f"{NIC}/eth1.is")}, {Dialog.shown})')
check(switches()['eth1'][1] == '0', '4 the page opened again: off')
item = Item('wake_on_lan_eth1', '1')
c.set_wake_on_lan(listItem=item)
check(read(CHOICE) is None and read(f'{NIC}/eth1.is') == 'g' and item.getProperty('value') == '1' and Dialog.shown == [],
      '5 on again: no choice left, set now')

# 6: two of them: which one is each, one off and the other not touched
adapter('eth2', '00:11:22:33:44:77')
check(switches() == {'eth1': ('s34940 (eth1, 00:11:22:33:44:66)', '1'), 'eth2': ('s34940 (eth2, 00:11:22:33:44:77)', '1')},
      f'6 two adapters: the interface of each one too ({switches()})')
c.set_wake_on_lan(listItem=Item('wake_on_lan_eth2', '0'))
check(switches()['eth2'][1] == '0' and switches()['eth1'][1] == '1' and read(f'{NIC}/eth1.is') == 'g', '6 one off, the other on')

# 7: the adapter does not take it, the choice cannot be kept
write(f'{NIC}/eth1.stuck', '')
switches()
item = Item('wake_on_lan_eth1', '0')
c.set_wake_on_lan(listItem=item)
check(Dialog.shown == [('s34940', 's34942')] and item.getProperty('value') == '1' and
      'off 00:11:22:33:44:66' in read(CHOICE).splitlines() and any(l == 3 for l, m in LOG),
      '7 the adapter does not take it: kept, said, the switch shows what it says')
os.remove(f'{NIC}/eth1.stuck')
shutil.rmtree(os.path.join(work, 'cache'))
write(os.path.join(work, 'cache'), '')
switches()
item = Item('wake_on_lan_eth1', '0')
c.set_wake_on_lan(listItem=item)
check(Dialog.shown == [('s34940', 's31357')] and item.getProperty('value') == '1' and read(f'{NIC}/eth1.is') == 'g',
      f'8 the choice cannot be kept: nothing changed, said ({Dialog.shown}, {read(f"{NIC}/eth1.is")})')

# 9: an adapter unplugged while its switch is shown
os.remove(os.path.join(work, 'cache'))
switches()
shutil.rmtree(os.path.join(work, 'net', 'eth2'))
c.set_wake_on_lan(listItem=Item('wake_on_lan_eth2', '0'))
check(Dialog.shown == [('s34940', 's31357')] and list(switches()) == ['eth1'], '9 an adapter taken away: said, its switch gone')

shutil.rmtree(work)
print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
sys.exit(0 if fails == 0 else 1)
