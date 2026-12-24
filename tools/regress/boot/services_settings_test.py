# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: Services of the LibreELEC settings add-on, where the safe defaults are met (LibreELEC-settings-9095 and 9096):
# Samba's "How to connect" and the question before sharing without a password, the button of the SSH password that
# says why SSH takes only keys, and Network access (Recommended or As in LibreELEC: what holds, what a choice changes,
# that As in LibreELEC asks first, the log of Kodi, the page of the wizard); without a password, the media shares only
# or every share (LibreELEC-settings-9891 and 9892: the choice, its question, the fields shown, How to connect, a
# configuration from before it, Network access, and the strings in every language); and the control from a phone app
# (LibreELEC-settings-9017 and 9545: the web server starts only with its authentication and a password, and what a run
# that does not finish turned on is turned off again; 9880: the text before it says, in every language, that the web
# server asks for the password and ports 9090 and 9777 for none; 9882: how to connect names the Samba password
# setting as its label reads, in every language); and the encryption of the shares (LibreELEC-settings-9912: its three
# choices, what is written, the highest protocol, and the strings in every language). modules/services.py and modules/netaccess.py
# of the add-on are imported with stand-ins for Kodi (xbmc with the JSON-RPC of AirPlay, xbmcgui, oe with the service
# files of LibreELEC in a folder of the test, log); systemctl and sshd-default-password are stand-ins too.
# usage: services_settings_test.py <the add-on: its folder with resources/>
import glob
import os
import re
import shutil
import sys
import tempfile
import time
import types

ADDON = sys.argv[1]
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- the strings
IDS = list(range(34121, 34131)) + [n for n in range(34140, 34175) if n not in (34147, 34161)]
GUEST_IDS = list(range(34170, 34175))
ENCRYPT_IDS = list(range(34175, 34179))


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
    check(ok, f'{lang}: the strings of 9095, 9096 and 9891, once each')
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: entries[n][0][0] for n in IDS}
        check(all(entries[n][0][1] == '' for n in IDS), 'en_gb: English in msgid, msgstr empty')
        continue
    check(all(entries[n][0][0] == english.get(n) for n in IDS), f'{lang}: the msgids are the English ones')
    check(all(entries[n][0][1] for n in IDS), f'{lang}: every one translated')
    check(all(sorted(re.findall(r'%[sd]|\{[a-z]+\}', entries[n][0][1])) ==
              sorted(re.findall(r'%[sd]|\{[a-z]+\}', entries[n][0][0])) for n in IDS),
          f'{lang}: the same placeholders as the English')
    vos = re.compile(r'\b(podés|activá|poné|entrá|elegí|escribí|marcá|sacalo|probá|usá|activás|conectate|cambialo)\b')
    hits = [n for n in IDS if vos.search(entries[n][0][1])]
    check(hits == [] if lang != 'es_ar' else True, f'{lang}: voseo only in es_ar ({hits})')
check(english and 'No more authentication methods available' in english.get(34123, ''),
      'en_gb: the help of the SSH password names what an SFTP program says')
check(english and 'Windows 11' in english.get(34130, '') and 'root' in english.get(34130, ''),
      'en_gb: the question before sharing without a password says what it opens, and Windows 11')
check(english and all(w in english.get(34141, '') for w in ('Recommended', 'As in LibreELEC', 'firewall', 'AirPlay',
                                                             'Updates never change it', 'internal disks')),
      'en_gb: the help of Network access says both choices, that updates keep it, and the internal disks')
check(english and all(w in english.get(34171, '') for w in ('Off, the default', 'media shares', 'LibreELEC', 'root')),
      'en_gb: the help of every share without a password says the default, the media shares, LibreELEC and root')
q130 = english.get(34130, '').split('[CR][CR]')
check(english and 'media shares' in english.get(34172, '') and len(q130) == 3 and
      english.get(34172, '').endswith('[CR][CR]'.join(q130[1:])) and
      english.get(34173, '').endswith(english.get(34128, '').split('[CR][CR]')[-1]) and 'media shares' in english.get(34173, ''),
      'en_gb: the question for the media shares and How to connect end with what Windows does, as 34130 and 34128')
# every language that carries Hades' texts (its entry 34169) carries the new ones, translated, English in msgid, and
# 34172 and 34173 end with its own sentences of 34130 and 34128 (9892)
LANGDIR = os.path.join(ADDON, 'resources', 'language')
langs, bad = 0, []
for d in sorted(os.listdir(LANGDIR)):
    e = po_entries(os.path.join(LANGDIR, d, 'strings.po'))
    if 34169 not in e or d.endswith('en_gb'):
        continue
    langs += 1
    ok = all(len(e.get(n, [])) == 1 and e[n][0][0] == english.get(n) and e[n][0][1] for n in GUEST_IDS)
    ok = ok and e[34172][0][1].endswith('[CR][CR]'.join(e[34130][0][1].split('[CR][CR]')[1:]))
    ok = ok and e[34173][0][1].split('[CR][CR]')[0] not in e[34128][0][1] and \
        e[34173][0][1].count('[CR][CR]') == 1 and e[34171][0][1].count('[CR]') == 1
    bad += [] if ok else [d[len('resource.language.'):]]
check(langs >= 71 and bad == [], f'every language with the texts of Hades ({langs}): 34170 to 34174 translated ({bad})')

# the encryption of the shares, in every language that carries the texts above: translated, English in msgid; the help
# has the four lines of the English and names SMB 3, Windows 8 and Windows 7, and its two choices by their own words
bad, first = [], po_entries(os.path.join(LANGDIR, 'resource.language.en_gb', 'strings.po'))
en = {n: first.get(n, [('', '')])[0][0] for n in ENCRYPT_IDS}
check(all(en.values()) and all(len(first.get(n, [])) == 1 for n in ENCRYPT_IDS) and
      all(w in en[34176] for w in ('Off (default)', 'SMB 3', 'Windows 7', 'without a password are never encrypted')),
      'en_gb: the encryption of the shares: the default, who is left out, what is never encrypted')
for d in sorted(os.listdir(LANGDIR)):
    e = po_entries(os.path.join(LANGDIR, d, 'strings.po'))
    if 34169 not in e or d.endswith('en_gb'):
        continue
    ok = all(len(e.get(n, [])) == 1 and e[n][0][0] == en[n] and e[n][0][1] for n in ENCRYPT_IDS)
    text = e[34176][0][1] if ok else ''
    ok = ok and text.count('[CR]') == en[34176].count('[CR]') and all(w in text for w in ('SMB 3', '8', '7')) and \
        all(re.match(re.escape(e[n][0][1]) + r'\s?[:：]', part) for part, n in zip(text.split('[CR]')[1:3], (34177, 34178))) and \
        not any(c in e[n][0][1] for n in (34177, 34178) for c in '|:：')
    bad += [] if ok else [d[len('resource.language.'):]]
check(not bad, f'every language with the texts of Hades: 34175 to 34178 translated, as the English one ({bad})')


# (2.0) the text before the phone remote is set up (#32990 of 9017, said again by 9880), in every language of the add-on:
# the web server asks for the password; ports 9090 and 9777 ask for none, as in any Kodi; so a home network you trust.
# Nothing of add-ons that "can do anything on the system"; the English msgid, one %s (the port), the same [CR] breaks
said = {}
for p in sorted(glob.glob(os.path.join(ADDON, 'resources', 'language', 'resource.language.*', 'strings.po'))):
    e = po_entries(p).get(32990)
    if e:
        said[os.path.basename(os.path.dirname(p))[len('resource.language.'):]] = e
en = said.get('en_gb', [('', '')])[0][0]
check(all(w in en for w in ('The web server asks for that password', 'Ports 9090 and 9777', 'ask for none',
                            'as in any Kodi', 'home network you trust')) and 'anything on the system' not in en,
      'en_gb #32990: the web server asks for the password, ports 9090 and 9777 for none, as in any Kodi, a home '
      f'network you trust ({en[180:260]}...)')
bad = [lang for lang, e in sorted(said.items()) if lang != 'en_gb' and not (
    len(e) == 1 and e[0][0] == en and e[0][1].count('%') == 1 and '%s' in e[0][1] and '9090' in e[0][1] and
    '9777' in e[0][1] and e[0][1].count('[CR]') == en.count('[CR]'))]
check(len(said) >= 72 and not bad,
      f'#32990 in {len(said)} languages: the English msgid, one %s, ports 9090 and 9777, the same breaks (not so: {bad[:8]})')

# (2.0) how to connect to the shares without a password (#34128 of 9095 and the languages, 9882): where Windows
# refuses a share without one, it says to turn on "Use Samba Password Authentication" (#32202) of the same page, named
# in each language as that label reads there (its msgstr, or the English msgid where it has none)
named = {}
for p in sorted(glob.glob(os.path.join(ADDON, 'resources', 'language', 'resource.language.*', 'strings.po'))):
    entries = po_entries(p)
    label, text = entries.get(32202), entries.get(34128)
    if label and text:
        named[os.path.basename(os.path.dirname(p))[len('resource.language.'):]] = (label[0][1] or label[0][0],
                                                                                  text[0][1] or text[0][0])
bad = [lang for lang, (label, text) in sorted(named.items()) if label not in text]
check(len(named) >= 70 and 'turn Use Samba Password Authentication on' in named.get('en_gb', ('', ''))[1] and not bad,
      f'#34128 in {len(named)} languages: it names #32202 as its label reads in each (not so: {bad[:8]})')


# ---- stand-ins for Kodi
class Dialog:
    script = []
    shown = []

    def _answer(self, kind):
        if not Dialog.script:
            raise AssertionError(f'no answer scripted for {kind}')
        return Dialog.script.pop(0)

    def select(self, h, items, preselect=-1, **kw):
        Dialog.shown.append(('select', h, list(items), preselect))
        return self._answer('select')

    def yesno(self, h, t, defaultbutton=None, **kw):
        Dialog.shown.append(('yesno', h, t, defaultbutton))
        return self._answer('yesno')

    def ok(self, h, t):
        Dialog.shown.append(('ok', h, t))

    def textviewer(self, h, t):
        Dialog.shown.append(('textviewer', h, t))

    def input(self, h, *a, **k):
        return self._answer('input')


KODI = {'services.airplay': False, 'refuse': False, 'refuse_only': None, 'ignore_only': None, 'started': []}


def jsonrpc(text):
    import json
    q = json.loads(text)
    s = q['params'].get('setting')
    if q['method'] == 'Settings.GetSettingValue':
        return json.dumps({'result': {'value': KODI.get(s)}})
    # (refuse_only: a confirmation of Kodi answered no; ignore_only: Kodi answers yes and leaves it as it was)
    if KODI['refuse'] or s == KODI['refuse_only']:
        return json.dumps({'error': {'code': -32602, 'message': 'Invalid params.'}})
    if s == KODI['ignore_only']:
        return json.dumps({'result': True})
    if s == 'services.webserver' and q['params']['value'] is True and KODI.get(s) is not True:
        # what the web server starts with (NetworkServices::StartWebserver())
        KODI['started'].append((KODI.get('services.webserverauthentication'), KODI.get('services.webserverpassword')))
    KODI[s] = q['params']['value']
    return json.dumps({'result': True})


LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None,
                             executeJSONRPC=jsonrpc, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, Window=object)
work = tempfile.mkdtemp(prefix='services-settings-')
CC = os.path.join(work, 'cache')
os.makedirs(f'{CC}/services')


def get_service_option(service, option, default=None):
    name = ''
    if os.path.exists(f'{CC}/services/{service}.conf'):
        name = f'{CC}/services/{service}.conf'
    if os.path.exists(f'{CC}/services/{service}.disabled'):
        name = f'{CC}/services/{service}.disabled'
    if name:
        for line in open(name):
            if option in line and '=' in line:
                default = line.strip().split('=')[-1]
    return default


def get_service_state(service):
    b = f'{CC}/services/{service}'
    return '1' if os.path.exists(f'{b}.conf') and not os.path.exists(f'{b}.disabled') else '0'


def set_service(service, options, state):
    cfo, cfn = f'{CC}/services/{service}.disabled', f'{CC}/services/{service}.conf'
    if state == 1:
        if os.path.exists(cfo):
            os.remove(cfo)
        with open(cfn, 'w') as f:
            for o in options:
                f.write(f'{o}={options[o]}\n')
    elif os.path.exists(cfn):
        os.rename(cfn, cfo)
    else:
        open(cfo, 'w').close()


class Aborted:
    def abortRequested(self):
        return False


class Win:
    radio = {}

    def set_wizard_title(self, t): pass
    def set_wizard_text(self, t): Win.text = t
    def set_wizard_button_title(self, t): pass
    def set_wizard_radiobutton_1(self, label, modul, action, selected=False): Win.radio[1] = (label, action, selected)
    def set_wizard_radiobutton_2(self, label, modul, action, selected=False): Win.radio[2] = (label, action, selected)
    def build_menu(self, struct): Win.built = True


oe = types.SimpleNamespace(_=lambda n: f's{n}' + (' %s' if n in (34126, 34163, 32990) else '') +
                           (' %s %s' if n == 32995 else '') + (' %s %s %s %s' if n == 32992 else '') +
                           (' {host} {windows}' if n == 34128 else '') +
                           (' {windows} {host} {user} {password}' if n == 33176 else ''),
                           get_service_option=get_service_option, get_service_state=get_service_state,
                           set_service=set_service, CONFIG_CACHE=CC, xbmcm=Aborted(), dictModules={},
                           read_setting=lambda *a: None, write_setting=lambda *a: None, notify=lambda *a, **k: None,
                           winOeMain=Win())
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import modules  # noqa: E402
import services  # noqa: E402

RUNS = []
DEFAULT_PW = {'on': True}


def fake_run(cmd, *a, **k):
    RUNS.append(cmd)
    rc = 0
    if cmd[:1] == ['/usr/lib/libreelec/sshd-default-password']:
        rc = 0 if DEFAULT_PW['on'] else 1
    return types.SimpleNamespace(returncode=rc, stdout='', stderr='')


services.subprocess = types.SimpleNamespace(run=fake_run, Popen=None, PIPE=-1)
services.services.phone_addresses = staticmethod(lambda: ['192.168.1.20'])


class Item:
    def __init__(self, **p): self.p = dict(p)
    def getProperty(self, k): return self.p.get(k, '')
    def setProperty(self, k, v): self.p[k] = v


try:
    d = getattr(defaults, 'services', {})
    check(d.get('NET_PROFILE') == f'{defaults.CONFIG_CACHE}/hades-network', 'defaults: NET_PROFILE in CONFIG_CACHE')
    order = defaults.wizard['order']
    check('netaccess' in order and order.index('netaccess') + 1 == order.index('services'),
          'the wizard: Network access right before Samba and SSH')
    s = services.services(None)
    for f in ('nmbd', 'smbd', 'sshd', 'avahi', 'cron', 'cmdline'):
        open(os.path.join(work, f), 'w').write('quiet\n')
    s.SAMBA_NMDB, s.SAMBA_SMDB, s.SSH_DAEMON = (os.path.join(work, f) for f in ('nmbd', 'smbd', 'sshd'))
    s.AVAHI_DAEMON, s.CRON_DAEMON, s.KERNEL_CMD = (os.path.join(work, f) for f in ('avahi', 'cron', 'cmdline'))
    s.NET_PROFILE = os.path.join(CC, 'hades-network')
    oe.dictModules['services'] = s
    st = s.struct

    # ---- 9095: Samba and SSH where they are met
    sl = st['samba']['settings'].get('samba_login', {})
    check(sl.get('action') == 'show_samba_login' and sl.get('type') == 'button' and sl.get('name') == 34124 and
          sl.get('parent') == {'entry': 'samba_autostart', 'value': ['1']}, 'Samba: How to connect, while Samba is on')
    check(st['ssh']['settings']['ssh_passwd'].get('InfoText') == 34123, 'SSH: the help of the password says why')
    set_service('samba', {'SAMBA_SECURE': 'true', 'SAMBA_USERNAME': 'libreelec', 'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
    set_service('iptables', {'RULES': 'home'}, 1)
    s.load_values()
    Dialog.shown.clear()
    s.show_samba_login(listItem=Item())
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    check(len(tv) == 1 and tv[0][1] == 's33175' and 'libreelec' in tv[0][2] and 'Ab12Cd34' in tv[0][2] and
          '\\\\' in tv[0][2] and 's34126 [B]\\\\192.168.1.20[/B]' in tv[0][2] and 's34127' in tv[0][2],
          'How to connect: the user, the password, the name and the address, what Windows and macOS need')
    # turning the password off: asked, "no" preselected; no keeps it. Every share not chosen: the question says what
    # the media shares hold (34172), and the choice is written
    for answer, want in ((False, 'true'), (True, 'false')):
        set_service('samba', {'SAMBA_SECURE': 'true', 'SAMBA_USERNAME': 'libreelec', 'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
        s.load_values(); Dialog.shown.clear(); Dialog.script = [answer]; LOG.clear()
        item = Item(category='samba', entry='samba_secure', value='0')
        s.initialize_samba(listItem=item)
        yn = [x for x in Dialog.shown if x[0] == 'yesno']
        check(len(yn) == 1 and yn[0][1:] == ('s34129', 's34172', xbmcgui.DLG_YESNO_NO_BTN) and
              get_service_option('samba', 'SAMBA_SECURE') == want and get_service_option('samba', 'SAMBA_GUEST_ALL') == 'false',
              f'without a password: asked about the media shares, no preselected; answer {answer}: SAMBA_SECURE={want}')
    check(any(m == 'Samba: the media shares without a password, as chosen' for l, m in LOG), 'said in the log of Kodi')
    Dialog.shown.clear()
    s.show_samba_login()
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    check(tv and tv[0][2].startswith('s33176') and 'Ab12Cd34' in tv[0][2] and 's34173' in tv[0][2] and
          's34128' not in tv[0][2], 'How to connect, the media shares without a password: the login, and what opens to a guest')
    Dialog.shown.clear()
    s.initialize_samba(listItem=Item(category='samba', entry='samba_workgroup', value='WORKGROUP'))
    check([x for x in Dialog.shown if x[0] == 'yesno'] == [], 'another setting of Samba asks nothing')

    DEFAULT_PW['on'] = True; s.load_values()
    check(st['ssh']['settings']['ssh_passwd']['name'] == 's32209 (s34121)', 'SSH Password: the default one, keys only')
    DEFAULT_PW['on'] = False; s.load_values()
    check(st['ssh']['settings']['ssh_passwd']['name'] == 's32209 (s34122)', 'SSH Password: your own')
    DEFAULT_PW['on'] = True

    # ---- 9096: Network access
    na = st.get('netaccess', {})
    b = na.get('settings', {}).get('net_access', {})
    check(na.get('order') == 0 and b.get('action') == 'set_net_access' and b.get('InfoText') == 34141,
          'Services > Network access: a button, first')
    # a new Hades: Samba off with a password, no file, firewall home, AirPlay off
    set_service('samba', {'SAMBA_SECURE': 'true', 'SAMBA_USERNAME': 'libreelec', 'SAMBA_PASSWORD': ''}, 0)
    s.load_values()
    check(s.net_state() == 'recommended' and b['name'] == 's34140 (s34144)', 'a new system: Recommended')
    LOG.clear(); s.start_service()
    check(any(m == 'Network access: Recommended (samba=off ssh=refuses firewall=home airplay=off)' for l, m in LOG),
          'the log of Kodi says it at each start')
    # As in LibreELEC, answered no: nothing changes
    Dialog.shown.clear(); Dialog.script = [1, False]
    s.set_net_access(listItem=Item())
    sel = [x for x in Dialog.shown if x[0] == 'select']
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    yn = [x for x in Dialog.shown if x[0] == 'yesno']
    check(sel and sel[0][2] == ['s34144', 's34145'] and sel[0][3] == 0, 'the list: the one in force preselected')
    check(tv and all(f's{n}' in tv[0][2] for n in (34148, 34151, 34154, 34155, 34157, 34158, 34165, 34159, 34160)) and
          yn and yn[0][3] == xbmcgui.DLG_YESNO_NO_BTN, 'As in LibreELEC: what changes is shown, then asked with no preselected')
    check(s.net_state() == 'recommended' and not os.path.exists(s.NET_PROFILE) and KODI['services.airplay'] is False,
          'answered no: nothing changed')
    # answered yes
    Dialog.shown.clear(); Dialog.script = [1, True]; LOG.clear(); RUNS.clear()
    s.set_net_access(listItem=Item())
    check(get_service_state('samba') == '1' and get_service_option('samba', 'SAMBA_SECURE') == 'false' and
          get_service_option('samba', 'SAMBA_GUEST_ALL') == 'true' and
          open(s.NET_PROFILE).read() == 'libreelec\n' and get_service_state('iptables') == '0' and
          KODI['services.airplay'] is True,
          'As in LibreELEC: Samba on without a password at every share, SSH, no firewall, AirPlay on')
    check(['systemctl', 'try-reload-or-restart', 'sshd.service'] in RUNS, 'sshd told at once')
    check(s.net_state() == 'libreelec' and st['netaccess']['settings']['net_access']['name'] == 's34140 (s34145)',
          'it says As in LibreELEC')
    check(any(m.startswith('Network access: As in LibreELEC chosen; before: samba=off ssh=refuses firewall=home airplay=off; '
                           'now As in LibreELEC: samba=open ssh=accepts firewall=none airplay=on') for l, m in LOG),
          'the change in the log of Kodi')
    check(st['ssh']['settings']['ssh_passwd']['name'] == 's32209 (s34143)', 'SSH Password: accepted, as in LibreELEC')
    # a setting changed on its own: your own settings, none preselected, and that answer changes nothing
    KODI['services.airplay'] = False; s.load_values()
    check(s.net_state() == 'own' and st['netaccess']['settings']['net_access']['name'] == 's34140 (s34146)',
          'a setting changed afterwards: Your own settings')
    Dialog.shown.clear(); Dialog.script = [-1]
    s.set_net_access(listItem=Item())
    check([x[3] for x in Dialog.shown if x[0] == 'select'] == [-1] and s.net_state() == 'own', 'own: none preselected')
    # back to Recommended: no question, what changed is shown; LibreELEC's password is not kept
    set_service('samba', {'SAMBA_SECURE': 'false', 'SAMBA_USERNAME': 'libreelec', 'SAMBA_PASSWORD': 'libreelec'}, 1)
    KODI['services.airplay'] = True; s.load_values()
    Dialog.shown.clear(); Dialog.script = [0]
    s.set_net_access(listItem=Item())
    check([x for x in Dialog.shown if x[0] == 'yesno'] == [] and get_service_option('samba', 'SAMBA_SECURE') == 'true' and
          get_service_option('samba', 'SAMBA_PASSWORD') == '' and not os.path.exists(s.NET_PROFILE) and
          get_service_option('iptables', 'RULES') == 'home' and KODI['services.airplay'] is False and
          s.net_state() == 'recommended', 'Recommended: password, keys only, firewall, AirPlay off; no question')
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    check(tv and tv[-1][2].startswith('s34163 s34144') and 's33177' in tv[-1][2], 'what changed is shown, and the login')
    # Recommended on a system with Samba off and without a password kept for later: with one when it is turned on
    set_service('samba', {'SAMBA_SECURE': 'false', 'SAMBA_PASSWORD': 'libreelec'}, 1)
    set_service('samba', {}, 0)
    s.NET_PROFILE and open(s.NET_PROFILE, 'w').write('libreelec\n')
    s.load_values(); Dialog.shown.clear()
    s.choose_net_access('recommended')
    check(get_service_option('samba', 'SAMBA_SECURE') == 'true' and get_service_state('samba') == '0' and
          get_service_option('samba', 'SAMBA_GUEST_ALL') == 'false',
          'Samba off: kept off, with a password for when it is turned on (and the media shares only without one)')
    # Kodi refuses AirPlay: said
    KODI['refuse'] = True; KODI['services.airplay'] = False; Dialog.shown.clear(); Dialog.script = [True]
    s.choose_net_access('libreelec')
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    check(tv and 's34162' in tv[-1][2], 'Kodi refuses AirPlay: said')
    KODI['refuse'] = False
    # nothing to change
    KODI['services.airplay'] = True; s.load_values(); Dialog.shown.clear()
    s.choose_net_access('libreelec')
    check(('ok', 's34140: s34145', 's34150') in Dialog.shown, 'nothing to change: said, nothing asked')
    # the page of the wizard
    import netaccess
    w = netaccess.netaccess(None)
    w.do_wizard()
    check(Win.radio[1] == ('s34144', 'wizard_recommended', False) and Win.radio[2] == ('s34145', 'wizard_libreelec', True),
          'the wizard: the two choices, the one in force selected')
    Dialog.shown.clear(); Dialog.script = []
    w.wizard_recommended()
    check(s.net_state() == 'recommended' and Win.radio[1][2] is True and Win.radio[2][2] is False,
          'the wizard: Recommended chosen')
    Dialog.shown.clear(); Dialog.script = [False]
    w.wizard_libreelec()
    check(s.net_state() == 'recommended' and Win.radio[1][2] is True, 'the wizard: As in LibreELEC answered no')

    # ---- 9017 and 9545: the control from a phone app
    PHONE = ('services.webserverauthentication', 'services.webserver', 'services.esenabled', 'services.esallinterfaces')

    def phone(before, refuse=None, ignore=None):
        """a run of the assistant answered yes, from Kodi's settings before (the others off, no password)"""
        for k in PHONE:
            KODI[k] = False
        KODI.update({'services.webserverusername': 'kodi', 'services.webserverpassword': '',
                     'services.webserverport': 8080, 'refuse': False, 'refuse_only': refuse, 'ignore_only': ignore,
                     'started': []})
        KODI.update(before)
        Dialog.shown.clear(); Dialog.script = [True]; LOG.clear()
        s.do_phone_remote()
        KODI['refuse_only'] = KODI['ignore_only'] = None
        return {k: KODI[k] for k in PHONE}

    # a profile whose authentication was turned off: the server starts with it, and with a password
    now = phone({})
    check(KODI['started'] and all(auth is True and pw for auth, pw in KODI['started']) and
          all(now.values()) and ('textviewer', 's32987', 's32992 192.168.1.20 8080 kodi ' + KODI['services.webserverpassword'])
          in Dialog.shown, 'phone: the web server starts with its authentication and a password, then all on, and said')
    # a confirmation of Kodi answered no at the last step: what this run turned on is off again, the
    # authentication stays on, and it is said
    now = phone({}, refuse='services.esallinterfaces')
    check(now == {'services.webserverauthentication': True, 'services.webserver': False, 'services.esenabled': False,
                  'services.esallinterfaces': False} and ('ok', 's32987', 's32994') in Dialog.shown and
          any('services.webserver turned off again' in m for l, m in LOG),
          f'phone: refused at the last step: the web server and the remote control off again ({now})')
    # the web server refused: nothing that lets anyone in is on
    now = phone({}, refuse='services.webserver')
    check(not now['services.webserver'] and not now['services.esenabled'] and not now['services.esallinterfaces'] and
          ('ok', 's32987', 's32994') in Dialog.shown, f'phone: the web server refused: nothing on ({now})')
    # what was on before stays on: only what this run turned on is turned off
    now = phone({'services.webserver': True, 'services.webserverauthentication': True,
                 'services.webserverpassword': 'Kept1234'}, refuse='services.esallinterfaces')
    check(now == {'services.webserverauthentication': True, 'services.webserver': True, 'services.esenabled': False,
                  'services.esallinterfaces': False} and KODI['services.webserverpassword'] == 'Kept1234',
          f'phone: refused: the web server that was on before stays on, with its password ({now})')
    # Kodi answers yes and leaves a setting off: the run does not finish, and the same is undone
    now = phone({}, ignore='services.esallinterfaces')
    check(not now['services.webserver'] and not now['services.esenabled'] and now['services.webserverauthentication'] and
          ('ok', 's32987', 's32994') in Dialog.shown, f'phone: a setting left off by Kodi: undone ({now})')

    # ---- 9930: the page of Hades for a phone, where Kodi has it, goes before the apps
    browser = s.struct['phone']['settings'].get('phone_browser', {})
    check(browser.get('order') == 1 and s.struct['phone']['settings']['phone_remote']['order'] == 2 and
          browser.get('action') == 'do_phone_browser', 'phone: the page of Hades goes first')
    s.load_values()
    check(browser.get('hidden') == 'true', 'phone: a Kodi without the page: it is not offered')
    phone({})
    check(not [d for d in Dialog.shown if d[0] == 'yesno' and d[2] == 's31942'], 'phone: a Kodi without the page: nor asked about')
    KODI['services.hadesweb'] = False
    s.load_values()
    check('hidden' not in browser, 'phone: a Kodi with the page: it is offered')
    BUILTIN = []
    xbmc.executebuiltin = lambda text: BUILTIN.append((text, oe.winOeMain))
    oe.xbmcm.waitForAbort = lambda t: time.sleep(t) or False
    window = oe.winOeMain
    window.close = lambda: BUILTIN.append(('closed', window))
    now = phone({})
    check(Dialog.shown == [('yesno', 's32987', 's31942', xbmcgui.DLG_YESNO_YES_BTN)] and not any(now.values()) and
          KODI['services.webserverpassword'] == '' and KODI['services.hadesweb'] is False,
          f'phone: the page chosen: asked once, nothing turned on ({Dialog.shown}, {now})')
    time.sleep(0.3)
    check(BUILTIN == [('closed', window)], f'phone: Kodi is not sent there while the window of the add-on is open ({BUILTIN})')
    oe.winOeMain = None
    time.sleep(0.3)
    check(BUILTIN[1:] == [('ActivateWindow(servicesettings,services.hadesweb)', None)], f'phone: the page chosen: its settings ({BUILTIN})')
    oe.winOeMain = window
    for k in PHONE:
        KODI[k] = False
    KODI.update({'services.webserverpassword': '', 'refuse_only': None, 'ignore_only': None})
    Dialog.shown.clear(); Dialog.script = [False, True]
    s.do_phone_remote()
    check(all(KODI[k] is True for k in PHONE) and len(BUILTIN) == 2, 'phone: the app chosen: all as before')
    Dialog.shown.clear(); Dialog.script = []
    s.do_phone_remote()
    check([d[0] for d in Dialog.shown] == ['textviewer'], 'phone: the app is on: its details, with no question')
    KODI.pop('services.hadesweb')

    # ---- 9891: without a password, the media shares only, or every share as chosen
    ga = st['samba']['settings'].get('samba_guest_all', {})
    check(ga.get('name') == 34170 and ga.get('InfoText') == 34171 and ga.get('type') == 'bool' and
          ga.get('action') == 'initialize_samba' and ga.get('parent') == {'entry': 'samba_secure', 'value': ['0']},
          'Samba: Every share without a password, under the password, while it is off')
    if not ga:
        # (the last part of the test: what comes before it has run)
        print(f'{fails} FAILED (no choice of every share: its checks are not run)')
        sys.exit(1)

    def shown(entry):
        return 'hidden' not in st['samba']['settings'][entry]

    def fields():
        return tuple(shown(e) for e in ('samba_guest_all', 'samba_username', 'samba_password'))

    # what is shown: the choice where the password is off; the user and the password wherever a share asks for them
    set_service('samba', {'SAMBA_SECURE': 'true', 'SAMBA_USERNAME': 'libreelec', 'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
    s.load_values()
    check(fields() == (False, True, True) and ga['value'] == '0', 'with the password: the user and the password, no choice')
    set_service('samba', {'SAMBA_SECURE': 'false', 'SAMBA_GUEST_ALL': 'false', 'SAMBA_USERNAME': 'libreelec',
                          'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
    s.load_values()
    check(fields() == (True, True, True) and ga['value'] == '0', 'the media shares only: the choice, the user and the password')
    # choosing every share: asked with what every share holds (34130), no preselected; no keeps the media shares only
    for answer, want in ((False, 'false'), (True, 'true')):
        set_service('samba', {'SAMBA_SECURE': 'false', 'SAMBA_GUEST_ALL': 'false', 'SAMBA_USERNAME': 'libreelec',
                              'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
        s.load_values(); Dialog.shown.clear(); Dialog.script = [answer]; LOG.clear()
        s.initialize_samba(listItem=Item(category='samba', entry='samba_guest_all', value='1'))
        yn = [x for x in Dialog.shown if x[0] == 'yesno']
        check(len(yn) == 1 and yn[0][1:] == ('s34129', 's34130', xbmcgui.DLG_YESNO_NO_BTN) and
              get_service_option('samba', 'SAMBA_GUEST_ALL') == want and get_service_option('samba', 'SAMBA_SECURE') == 'false',
              f'every share: asked with what it opens, no preselected; answer {answer}: SAMBA_GUEST_ALL={want}')
    check(any(m == 'Samba: every share without a password, as chosen' for l, m in LOG) and
          fields() == (True, False, False), 'every share: said in the log; no user and no password shown')
    Dialog.shown.clear()
    s.show_samba_login()
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    check(tv and tv[0][2].startswith('s34128') and 'Ab12Cd34' not in tv[0][2] and 's34173' not in tv[0][2],
          'How to connect, every share without a password: as a guest, as in LibreELEC')
    # turning every share off, or the password off with every share chosen: asked once, or not at all
    Dialog.shown.clear(); Dialog.script = []
    s.initialize_samba(listItem=Item(category='samba', entry='samba_guest_all', value='0'))
    check([x for x in Dialog.shown if x[0] == 'yesno'] == [] and get_service_option('samba', 'SAMBA_GUEST_ALL') == 'false',
          'back to the media shares only: nothing asked')
    set_service('samba', {'SAMBA_SECURE': 'true', 'SAMBA_GUEST_ALL': 'true', 'SAMBA_USERNAME': 'libreelec',
                          'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
    s.load_values(); Dialog.shown.clear(); Dialog.script = [True]
    s.initialize_samba(listItem=Item(category='samba', entry='samba_secure', value='0'))
    yn = [x for x in Dialog.shown if x[0] == 'yesno']
    check(len(yn) == 1 and yn[0][2] == 's34130' and get_service_option('samba', 'SAMBA_GUEST_ALL') == 'true',
          'the password off where every share was chosen: asked with what every share holds')
    # Samba off: none of the three
    set_service('samba', {}, 0)
    s.load_values()
    s.initialize_samba()
    check(fields() == (False, False, False), 'Samba off: no choice, no user, no password')
    # a configuration from before the choice (no SAMBA_GUEST_ALL): the password off gives the media shares only,
    # unless Network access is As in LibreELEC; with the password, the media shares only for later
    for conf, profile, want, net in (({'SAMBA_SECURE': 'false'}, None, '0', 'guest'),
                                     ({'SAMBA_SECURE': 'false'}, 'libreelec\n', '1', 'open'),
                                     ({'SAMBA_SECURE': 'true'}, 'libreelec\n', '0', 'password')):
        set_service('samba', dict(conf, SAMBA_USERNAME='libreelec', SAMBA_PASSWORD='Ab12Cd34'), 1)
        if profile:
            open(s.NET_PROFILE, 'w').write(profile)
        elif os.path.exists(s.NET_PROFILE):
            os.remove(s.NET_PROFILE)
        s.load_values()
        now = s.net_now()['samba']
        Dialog.shown.clear(); Dialog.script = []
        s.initialize_samba(listItem=Item(category='samba', entry='samba_workgroup', value='WORKGROUP'))
        written = get_service_option('samba', 'SAMBA_GUEST_ALL')
        check(ga['value'] == want and now == net and written == ('true' if want == '1' else 'false'),
              f'from before the choice, {conf} and Network access {profile and profile.strip()}: {net}, then written '
              f'({ga["value"]} {now} {written})')
    if os.path.exists(s.NET_PROFILE):
        os.remove(s.NET_PROFILE)
    # the media shares only: Network access says it, and Recommended gives the password back, with the login
    set_service('samba', {'SAMBA_SECURE': 'false', 'SAMBA_GUEST_ALL': 'false', 'SAMBA_USERNAME': 'libreelec',
                          'SAMBA_PASSWORD': 'Ab12Cd34'}, 1)
    set_service('iptables', {'RULES': 'home'}, 1)
    KODI['services.airplay'] = False; s.load_values()
    check(s.net_now()['samba'] == 'guest' and s.net_state() == 'own', 'the media shares only: Your own settings')
    Dialog.shown.clear(); Dialog.script = [0]
    s.set_net_access(listItem=Item())
    tv = [x for x in Dialog.shown if x[0] == 'textviewer']
    check(get_service_option('samba', 'SAMBA_SECURE') == 'true' and get_service_option('samba', 'SAMBA_GUEST_ALL') == 'false' and
          s.net_state() == 'recommended' and tv and 's34174' in tv[-1][2] and 's33176' in tv[-1][2],
          'Recommended from the media shares only: the password, what changed (34174), and the login')

    # ---- 9912: the encryption of the shares
    en = st['samba']['settings'].get('samba_encrypt', {})
    check(en.get('name') == 34175 and en.get('InfoText') == 34176 and en.get('type') == 'multivalue' and
          en.get('action') == 'initialize_samba' and en.get('parent') == {'entry': 'samba_autostart', 'value': ['1']},
          'Samba: Encryption, while Samba is on')
    if not en:
        print(f'{fails} FAILED (no encryption: its checks are not run)')
        sys.exit(1)
    login = {'SAMBA_SECURE': 'true', 'SAMBA_USERNAME': 'libreelec', 'SAMBA_PASSWORD': 'Ab12Cd34'}

    def encryption():
        return get_service_option('samba', 'SAMBA_ENCRYPT'), get_service_option('samba', 'SAMBA_MAXPROTOCOL')

    # a configuration from before it, and one with a word that samba-config does not know: off, and written so with the
    # next change of the page, with the highest protocol as it was
    for conf in ({}, {'SAMBA_ENCRYPT': '"off"'}, {'SAMBA_ENCRYPT': 'mandatory'}):
        set_service('samba', dict(login, SAMBA_MAXPROTOCOL='SMB2', **conf), 1)
        s.load_values()
        check(en['values'] == ['s32397', 's34177', 's34178'] and en['value'] == 's32397' and shown('samba_maxprotocol'),
              f'encryption, {conf}: off, of the three')
        s.initialize_samba(listItem=Item(category='samba', entry='samba_workgroup', value='WORKGROUP'))
        check(encryption() == ('off', 'SMB2'), f'encryption, {conf}: still off after another change {encryption()}')
    # chosen: written, with SMB 3 as the highest protocol, which is not a choice where all must be encrypted; kept by
    # another change, and by Network access
    for word, option in (('s34177', 'desired'), ('s34178', 'required')):
        set_service('samba', dict(login, SAMBA_MAXPROTOCOL='SMB2'), 1)
        s.load_values(); Dialog.shown.clear()
        s.initialize_samba(listItem=Item(category='samba', entry='samba_encrypt', value=word))
        check(encryption() == (option, 'SMB3') and shown('samba_maxprotocol') == (option == 'desired') and
              not Dialog.shown, f'encryption {option}: written, with SMB 3 {encryption()}')
        s.load_values()
        check(en['value'] == word, f'encryption {option}: shown when the page is opened again')
        s.initialize_samba(listItem=Item(category='samba', entry='samba_workgroup', value='HOME'))
        check(encryption() == (option, 'SMB3'), f'encryption {option}: kept by another change of the page')
        KODI['services.airplay'] = True; s.load_values(); Dialog.script = [0]
        s.set_net_access(listItem=Item())
        check(encryption()[0] == option, f'encryption {option}: kept by Network access')
        # Samba off and on again
        s.initialize_samba(listItem=Item(category='samba', entry='samba_autostart', value='0'))
        check(not shown('samba_maxprotocol'), 'Samba off: no highest protocol')
        s.load_values()
        s.initialize_samba(listItem=Item(category='samba', entry='samba_autostart', value='1'))
        check(encryption()[0] == option, f'encryption {option}: kept while Samba was off')
        s.initialize_samba(listItem=Item(category='samba', entry='samba_encrypt', value='s32397'))
        check(encryption() == ('off', 'SMB3') and shown('samba_maxprotocol'), 'encryption: off again')
finally:
    shutil.rmtree(work, ignore_errors=True)

print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
sys.exit(0 if fails == 0 else 1)
