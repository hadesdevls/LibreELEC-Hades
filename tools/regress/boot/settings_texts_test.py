#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What the settings add-on says: every text of its windows is one that is translated, and a window that the person leaves is
not an error.
1. Every call of the add-on that puts words on the screen (a question, a notice, a keyboard, a list, a progress window): no
   argument has words written in the code, also through a variable of the same function. Names of products and protocols,
   files and addresses are not words.
2. The texts that it asks for by number are in English, and in the three Spanish ones with the same %s in the same order.
3. Pairing with Bluetooth (modules/bluetooth.py, whole, with a BlueZ that answers what it is told): the questions name the
   device, the number to compare has its six digits, a no or a keyboard that is left shows no error, and what does go wrong
   is said in the words of the interface, with those of BlueZ in the log.
4. The PIN of the settings: the number pad left at either question changes nothing and says nothing; a PIN of another
   length, or two that differ, do say so.
5. The page of a connection: "DHCP", "Manual" and so on are shown with the words of the interface, and ConnMan gets its own.
usage: settings_texts_test.py <folder of the add-on>      The last line is ALL PASSED, or N FAILED."""

import ast
import glob
import os
import re
import runpy
import sys
import textwrap
from types import SimpleNamespace as NS

SRC = sys.argv[1]
LIB = os.path.join(SRC, 'resources/lib')
sys.dont_write_bytecode = True
sys.path.insert(0, LIB)
failed = 0


def check(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


# --- 1. no words in the code
# what puts words on the screen, and which of its arguments do (None: all)
SAYS = {'ok': None, 'yesno': None, 'yesnocustom': None, 'textviewer': None, 'notify': (0, 1), 'notification': (0, 1),
        'numeric': (1,), 'input': (0,), 'browse': (1,), 'select': None, 'multiselect': None, 'contextmenu': None, 'Keyboard': None,
        'DialogProgress': None, 'create': None, 'open_pinkey_window': None, 'reboot_counter': None, 'setLabel': None,
        'setLabel2': None, 'ListItem': None, 'set_title': None, 'set_label1': None}
NOT_WORDS = re.compile(r'LibreELEC|Hades|Kodi|@\w+@|Dolby Vision|HDR10\+?|HDR|\bHLG\b|\bSDR\b|\bPIN\b|\bSSH\b|\bIP\b|KB/s|MiB|\bMB\b|\bGB\b|\bHz\b|\bnits\b|\bUTC\b'
                       r'|\[/?[A-Za-z]+[^\]]*\]|special://\S+|\S*\.(png|xml|py)\b|%-?[\d.]*[a-zA-Z]|\{[^}]*\}|\\n')


def strings(node, names):
    """the texts of an argument that reach the screen: not the keys of a lookup, nor what goes to another call"""
    if isinstance(node, ast.Constant):
        if isinstance(node.value, str):
            yield node.value
    elif isinstance(node, ast.Name):
        for value in names.pop(node.id, ()):
            yield from strings(value, names)
    elif isinstance(node, ast.Subscript):
        yield from strings(node.value, names)
    elif isinstance(node, ast.Call):
        if isinstance(node.func, ast.Attribute) and node.func.attr in ('join', 'format', 'replace', 'strip'):
            yield from strings(node.func.value, names)
            for a in node.args if node.func.attr in ('join', 'format') else ():
                yield from strings(a, names)
    elif isinstance(node, ast.IfExp):
        yield from strings(node.body, names)
        yield from strings(node.orelse, names)
    elif isinstance(node, ast.Dict):
        for value in node.values:
            yield from strings(value, names)
    elif isinstance(node, (ast.JoinedStr, ast.FormattedValue, ast.BinOp, ast.BoolOp, ast.List, ast.Tuple, ast.ListComp, ast.Starred)):
        for child in ast.iter_child_nodes(node):
            if child is not getattr(node, 'format_spec', None):
                yield from strings(child, names)


def words(path, source):
    """(line, call, text) of each text in the code that a call puts on the screen"""
    tree = ast.parse(source)
    inside = {}
    for f in ast.walk(tree):
        if isinstance(f, (ast.FunctionDef, ast.AsyncFunctionDef)):
            for n in ast.walk(f):
                inside[n] = f
    for call in ast.walk(tree):
        if not isinstance(call, ast.Call):
            continue
        name = getattr(call.func, 'attr', getattr(call.func, 'id', ''))
        owner = ast.unparse(call.func.value) if isinstance(call.func, ast.Attribute) else ''
        if name not in SAYS or owner in ('log', 'modules', 're', 'subprocess', 'select', 'os', 'self.adapter'):
            continue
        assigned = {}
        for n in ast.walk(inside.get(call, ast.Module([], []))):
            if isinstance(n, (ast.Assign, ast.AugAssign)):
                for target in n.targets if isinstance(n, ast.Assign) else [n.target]:
                    if isinstance(target, ast.Name):
                        assigned.setdefault(target.id, []).append(n.value)
        which = SAYS[name]
        for a in [a for i, a in enumerate(call.args) if which is None or i in which] + \
                [k.value for k in call.keywords if k.arg in ('heading', 'title', 'message', 'label', 'yeslabel', 'nolabel', 'customlabel')]:
            for text in strings(a, dict(assigned)):
                left = NOT_WORDS.sub(' ', text)
                if re.search(r'[A-Za-z]{2}', left):
                    yield call.lineno, name, text


# (what is not for a person, or is a name: the file, the call and the text, with why)
KNOWN = {
    ('resources/lib/modules/connman.py', 'setLabel', 'show'): 'a label that is not seen: the window looks at it to show a note',
    ('resources/lib/oe.py', 'ok', 'HTTP '): 'the name of the protocol before the number that a server gave, "HTTP 404"',
}
found = []
files = sorted(glob.glob(LIB + '/**/*.py', recursive=True) + glob.glob(SRC + '/*.py'))
for path in files:
    short = os.path.relpath(path, SRC)
    for line, call, text in words(path, open(path, encoding='utf-8').read()):
        if (short, call, text) not in KNOWN:
            found.append(f'{short}:{line}: {call}: {text!r}')
for f in found:
    print('   ', f)
check(len(files) > 20 and not found, f'no text in the code of {len(files)} files goes to the screen: {len(found)} do')
# (and the same look finds one where there is one)
sample = "def f(self):\n    what = 'Not allowed'\n    d.ok(oe._(1), f'{what}\\n{x}')\n    oe.notify('a', oe._(2))\n    d.yesno(oe._(3), 'Sure?')\n"
check([t for _, _, t in words('sample', sample)] == ['Not allowed', 'Sure?'], 'that look finds a text through a variable, and one in the call')


# --- 2. the texts by number
def po(language):
    text = open(f'{SRC}/resources/language/resource.language.{language}/strings.po', encoding='utf-8').read()
    return {int(n): (e, s) for n, e, s in re.findall(r'^msgctxt "#(\d+)"\nmsgid "(.*)"\nmsgstr "(.*)"$', text, re.M)}


english = {n: e for n, (e, _) in po('en_gb').items()}
NEW = range(35247, 35258)
code = ''.join(open(p, encoding='utf-8').read() for p in files)
check(all(n in english and re.search(rf'\b{n}\b', code) for n in NEW), 'the new texts are in English, and each one is used')
for language in ('es_es', 'es_ar', 'es_mx'):
    theirs = po(language)
    bad = [n for n in NEW if theirs.get(n, ('', ''))[0] != english[n] or not theirs[n][1] or
           re.findall(r'%\w', theirs[n][1]) != re.findall(r'%\w', english[n])]
    check(not bad, f'{language}: the new texts are there, of this English, with the same values in them: {bad or "all"}')


# --- the add-on, with a Kodi, a BlueZ and a ConnMan that are not there
class DBusError(Exception):
    def __init__(self, name, message):
        super().__init__(name, message)
        self.name, self.message = name, message


class Rejected(Exception):
    pass


class BluezAgent:
    def reject(self, message):
        raise Rejected(message)


SCREEN, LOG, ANSWERS = [], [], []


def answer(what):
    def call(self, *a, **k):
        SCREEN.append((what, *[x for x in a if isinstance(x, str)]))
        return ANSWERS.pop(0) if ANSWERS and what != 'notification' else None
    return call


class Dialog:
    ok, yesno, select, notification, numeric, input = (answer(w) for w in ('ok', 'yesno', 'select', 'notification', 'numeric', 'input'))


class Keyboard:
    def __init__(self, text, title):
        SCREEN.append(('keyboard', title))
        self.text = ANSWERS.pop(0)

    def doModal(self):
        pass

    def isConfirmed(self):
        return self.text is not None

    def getText(self):
        return self.text


class ListItem:
    def __init__(self, label='', **properties):
        self.label, self.properties = label, dict(properties)

    def getLabel(self):
        return self.label

    def getProperty(self, name):
        return self.properties.get(name, '')

    def setProperty(self, name, value):
        assert isinstance(value, str), (name, value)
        self.properties[name] = value


kodi = {148: 'DHCP', 413: 'A mano', 36588: 'Automático', 147: 'Estático', 351: 'No', 1223: 'Desactivado', 305: 'Activado', 15207: 'Conectado'}
oe = NS(_=lambda n: english[n], __media__='media', __cwd__='.', listObject={'btlist': 1}, dictModules={}, CANCEL=(), PIN=None)
log = NS(DEBUG=0, INFO=1, WARNING=2, ERROR=4, log=lambda text, level=1: LOG.append((level, text)), log_function=lambda: lambda f: f)
bluez = NS(Listener=object, Agent=BluezAgent, INTERFACE_ADAPTER='adapter')
gui = NS(Dialog=Dialog, ListItem=ListItem, WindowXMLDialog=object, WindowXML=object, WindowDialog=object, INPUT_NUMERIC=1, NOTIFICATION_WARNING='warning')
STAND_INS = dict(oe=oe, log=log, dbus_bluez=bluez, dbus_obex=NS(Agent=object, Listener=object), hostname=NS(),
                 xbmc=NS(Keyboard=Keyboard, getLocalizedString=lambda n: kodi[n], executebuiltin=lambda c: None), xbmcgui=gui,
                 xbmcaddon=NS(Addon=lambda *a, **k: NS(getAddonInfo=lambda n: n, getLocalizedString=lambda n: english[n])), dbussy=NS(DBusError=DBusError), modules=NS(Module=object),
                 dbus_connman=NS(Agent=object, Listener=object, PATH_TECH_WIFI='wifi', PATH_TECH_ETHERNET='ethernet'),
                 regdomain=NS(REGDOMAIN_LIST=[]), defaults=NS(connman={}, bluetooth={}))


def load(path, **more):
    sys.modules.update({**STAND_INS, **more})
    return runpy.run_path(os.path.join(LIB, path))


def does(call, *answers):
    """what is on the screen, and what came of it, when the person answers that"""
    del SCREEN[:], LOG[:]
    ANSWERS[:] = answers
    try:
        got = call()
    except Rejected:
        got = Rejected
    assert not ANSWERS, ANSWERS
    return list(SCREEN), got


# --- 3. Bluetooth
bluetooth = load('modules/bluetooth.py', oeWindows=NS())
PATH, NAME, FULL = '/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF', 'Logitech K400', 'Logitech K400 (AA:BB:CC:DD:EE:FF)'
bt = bluetooth['bluetooth'](oe)
bt.dbusDevices = {PATH: {'Name': NAME}}
bt.menu_connections, bt.trusted = (lambda: None), []
bt.trust_device = bt.trusted.append
oe.dictModules['bluetooth'] = bt
agent = bluetooth['Bluez_Agent'](bt)
TITLE = 'Bluetooth'
check(does(lambda: agent.request_pincode(PATH), '0000') == ([('keyboard', f'Type the PIN of {NAME}')], '0000'), 'the PIN is asked for with the name of the device')
check(does(lambda: agent.request_passkey(PATH), '012345') == ([('numeric', f'Type the number that {NAME} shows', '0')], 12345), 'and so is its number')
for passkey, shown in ((12345, '012345'), (7, '000007'), (654321, '654321')):
    got = does(lambda: agent.request_confirmation(PATH, passkey), 1)
    check(got == ([('yesno', TITLE, f'Does {FULL} show the number {shown}?')], None), f'the number to compare has its six digits: {shown}')
check(bt.trusted == [PATH] * 3, 'a yes trusts the device')
check(does(lambda: agent.authorize_service(PATH, '0000110d'), 1)[0] == [('yesno', TITLE, f'{FULL} wants to connect to this computer. Allow it?')] and
      any('0000110d' in text for _, text in LOG), 'a device that wants to connect is named, and what for is in the log')
check(does(lambda: agent.request_pincode('/x/dev_11_22'), '1')[0] == [('keyboard', 'Type the PIN of 11:22')], 'a device without a name goes by its address')
LEFT = {'the keyboard of the PIN left': (agent.request_pincode, (PATH,), None), 'the number pad left': (agent.request_passkey, (PATH,), ''),
        'a no to the number': (agent.request_confirmation, (PATH, 1), 0), 'a no to the pairing': (agent.request_authorization, (PATH,), 0),
        'a no to the connection': (agent.authorize_service, (PATH, 'x'), 0)}
for what, (ask, args, said) in LEFT.items():
    def pair(path):
        # (BlueZ asks while it pairs, and then says that it did not work)
        try:
            ask(*args)
        except Rejected:
            raise DBusError('org.bluez.Error.AuthenticationFailed', 'Authentication Failed')
    bluez.device_pair = pair
    screen, _ = does(lambda: bt.pair_device(PATH), said)
    check(len(screen) == 1 and screen[0][0] != 'notification', f'{what}: no error after it: {screen[1:] or "nothing"}')
    check(any(level == log.ERROR and 'AuthenticationFailed' in text for level, text in LOG), f'{what}: the log has what BlueZ said')


def raising(name, message):
    def call(path):
        raise DBusError('org.bluez.Error.' + name, message)
    return call


for name, message, said in (('AuthenticationFailed', 'Authentication Failed', 'Could not pair. Check the PIN and try again'),
                            ('AuthenticationRejected', 'Authentication Rejected', 'The pairing was not accepted'),
                            ('AuthenticationCanceled', 'Authentication Canceled', 'The pairing was not accepted'),
                            ('ConnectionAttemptFailed', 'Page Timeout', 'Could not connect'),
                            ('Failed', 'br-connection-page-timeout', 'Could not connect')):
    bluez.device_pair = bluez.device_connect = raising(name, message)
    for call in (bt.pair_device, bt.connect_device):
        # (also after a no of before)
        bt.refused = True
        check(does(lambda: call(PATH))[0] == [('notification', TITLE, said, 'media/bt.png')] and any(message in text for _, text in LOG),
              f'{call.__name__}: {name} is said as {said!r}, and is in the log')
bt.refused, bt.visible, bluez.device_disconnect = False, False, raising('NotConnected', 'Not Connected')
check(does(lambda: bt.disconnect_device_by_path(PATH))[0] == [('notification', TITLE, 'Not Connected', 'media/bt.png')],
      'an error that has no words here keeps those of BlueZ')
shown = []
bt.open_pinkey_window = lambda **k: shown.append(k['label'])
agent.display_passkey(PATH, 42, 0)
agent.display_pincode(PATH, '9999')
check(shown == ['000042', '9999'], f'the window that says what to type shows the number alone: {shown}')


# --- 4. the PIN of the settings
def method(path, cls, name):
    """a method of a class of a file that does not load here by itself"""
    source = open(os.path.join(LIB, path), encoding='utf-8').read()
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, ast.ClassDef) and node.name == cls:
            for f in node.body:
                if isinstance(f, ast.FunctionDef) and f.name == name:
                    f.decorator_list = []
                    env = {'oe': oe, 'log': log, 'xbmcgui': gui, 'xbmcDialog': Dialog()}
                    exec(compile(ast.Module([f], []), path, 'exec'), env)
                    return env[name]
    raise LookupError(name)


class Pin:
    def __init__(self, pin):
        self.pin, self.enabled = pin, True

    def set(self, pin):
        self.pin = pin

    def isSet(self):
        return self.pin is not None

    def disable(self):
        self.enabled = False


set_pinlock = method('modules/system.py', 'system', 'set_pinlock')
ASK, AGAIN, WRONG = ('input', english[32226]), ('input', english[32227]), english[32229]
for what, had, answers, screen, pin in (
        ('left at the first question, none set', None, [''], [ASK], None), ('left at the first question, one set', '1111', [''], [ASK], '1111'),
        ('left at the second question, none set', None, ['1234', ''], [ASK, AGAIN], None), ('left at the second question, one set', '1111', ['1234', ''], [ASK, AGAIN], '1111'),
        ('three digits', '1111', ['123', True], [ASK, ('ok', english[32232], WRONG)], '1111'),
        ('two that differ', None, ['1234', '1235', True], [ASK, AGAIN, ('ok', english[32228], WRONG)], None),
        ('the same twice', None, ['1234', '1234', True], [ASK, AGAIN, ('ok', english[32230], english[32231] + '\n\n1234')], '1234')):
    oe.PIN = Pin(had)
    me = NS(struct={'pinlock': {'settings': {'pinlock_enable': {'value': '1'}}}})
    got = does(lambda: set_pinlock(me), *answers)[0]
    on = me.struct['pinlock']['settings']['pinlock_enable']['value'] == '1'
    check(got == screen and oe.PIN.pin == pin and on == oe.PIN.enabled == (pin is not None), f'the PIN of the settings, {what}: PIN {oe.PIN.pin}, lock {"on" if on else "off"}')

# --- 5. the page of a connection
windows = load('oeWindows.py')
connman = load('modules/connman.py', oeWindows=NS(**windows))
service = connman['connmanService'].__new__(connman['connmanService'])
rows = []
window = windows['mainWindow'].__new__(windows['mainWindow'])
window.isChild, window.visible = True, True
window.addConfigItem = lambda name, properties, control: rows.append(ListItem(name, **{k: str(v) for k, v in properties.items()}))
window.getControl = lambda n: NS(reset=rows.clear)


def page(category):
    window.build_menu(service.struct, fltr=[category])
    return {r.getProperty('entry'): r for r in rows}


def choose(row, label):
    """OK on a row that is a list, and that line of it"""
    lists = NS(getSelectedPosition=lambda: 0, getSelectedItem=lambda: row, selectItem=lambda n: None)
    menu = NS(getSelectedItem=lambda: ListItem(modul='page'))
    window.getControl = lambda n: {windows['mainWindow'].guiMenList if hasattr(windows['mainWindow'], 'guiMenList') else 1000: menu}.get(n, lists)
    window.buttons, window.guiLists, window.guiMenList, window.lastMenu = {}, [1100], 1000, 0
    window.onFocus = window.setFocusId = lambda n: None
    window.emptyButtonLabels = lambda: None
    oe.dictModules['page'] = service
    offered = []

    def select(self, title, items):
        offered.extend(items)
        return items.index(label)
    kept, Dialog.select = Dialog.select, select
    try:
        window.onClick(1100)
    finally:
        Dialog.select = kept
        window.getControl = lambda n: NS(reset=rows.clear)
    return offered


method_of = lambda family: service.struct[family]['settings']['Method']
for family, word, shown, offered in (('IPv4', 'dhcp', 'DHCP', ['DHCP', 'A mano', 'No']), ('IPv4', 'manual', 'A mano', ['A mano', 'DHCP', 'No']),
                                     ('IPv6', 'auto', 'Automático', ['Automático', 'A mano', '6to4', 'No']), ('IPv6', 'fixed', 'Estático', ['Automático', 'A mano', '6to4', 'No']),
                                     ('IPv6', 'word-of-tomorrow', 'word-of-tomorrow', ['Automático', 'A mano', '6to4', 'No'])):
    method_of(family)['value'] = word
    row = page(family)['Method']
    check(row.getProperty('value') == shown, f'{family} {word} is shown as {row.getProperty("value")}')
    got = choose(row, 'No')
    check(got == offered and row.getProperty('value') == 'No' and method_of(family)['value'] == 'off' and method_of(family)['changed'],
          f'{family} from {word}: the list is {got}, and ConnMan gets {method_of(family)["value"]!r}')
method_of('IPv6')['value'] = 'manual'
service.struct['IPv6']['settings']['Privacy']['value'] = 'prefered'
row = page('IPv6')['Privacy']
check(row.getProperty('value') == english[35257], f'the privacy of IPv6 is shown as {row.getProperty("value")}')
choose(row, 'Activado')
check(service.struct['IPv6']['settings']['Privacy']['value'] == 'enabled', 'and ConnMan gets its own word')
method_of('IPv4')['value'] = 'manual'
row = page('IPv4')['Address']
row.setProperty('value', '192.168.1.9')
service.set_value(row)
check(service.struct['IPv4']['settings']['Address']['value'] == '192.168.1.9', 'an address that is typed goes as it is')
method_of('IPv4')['value'] = 'dhcp'
servers = page('Timeservers')['0']
servers.setProperty('value', 'pool.ntp.org')
got = does(lambda: service.set_value_checkdhcp(servers), True)[0]
check(got == [('ok', english[32124], f'This cannot be changed while “{english[32111]}: {english[32113]}” is set to “DHCP”.')] and
      not service.struct['Timeservers']['settings']['0'].get('changed') and servers.getProperty('value') == '',
      f'a time server with DHCP, and the row shows what there was: {got}')
NOTICES = []
sys.modules['ui_tools'].notification = lambda *a: NOTICES.append(a)
talk = connman['Agent'].__new__(connman['Agent'])
talk.report_error('/net/wifi_1', 'invalid-key')
talk.report_error('/net/wifi_1', 'connect-failed')
check(NOTICES == [('The password of the network is not right', 'Network'), ('Could not connect', 'Network')], f'what ConnMan could not do: {NOTICES}')

print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
