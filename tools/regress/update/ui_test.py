# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Test of Settings > LibreELEC > Updates on what 2.0 adds to the signed update channel (modules/updates.py of the LibreELEC
# settings add-on, with its client hades_update.py): its strings in the four languages; the setting "Keep a copy of the
# settings before an update", kept where the init reads it; Available Versions from the signed list of releases (newer,
# this one, older; withdrawn ones left out), going back (a warning with "no" preselected, the yes kept for that file, the
# version left held from automatic updates, a note when the older version knows no hold, the list kept as its proof, the copy of the settings of when that version was left offered and put where LibreELEC's restore
# takes it), the copies of the settings to restore, and without a list the newest version of the manifest as before; the
# running version withdrawn, said once; a copy not made before the last update, said once; and what a phone may ask for:
# the newest version, any of the list (3.1), and the copies: made by hand, put back, undone.
# modules/updates.py is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, modules, os_tools); the channel is
# served by a stand-in of hades_update.fetch, and a download by one of hades_update.download.
# It runs with the Python of an image (pycryptodome): run-update.sh runs it inside the system tree of a build folder.
# usage: python3 -I ui_test.py <the add-on folder>
# Each check prints "ok: ..." or "FAIL: ..."; the last line is "ALL PASSED" or "FAILED: <n> checks".
import base64
import hashlib
import importlib.util
import json
import os
import re
import shutil
import sys
import tempfile
import time
import types

ADDON = sys.argv[1]
LIB = os.path.join(ADDON, 'resources', 'lib')
FAILS = []
T = tempfile.mkdtemp(prefix='ui-', dir=os.environ.get('TMPDIR', '/storage'))
# (writing everything of this computer to its disks is no part of the test, and in WSL it may never end)
os.sync = lambda: None


def check(name, cond, why=''):
    print(f'ok: {name}' if cond else f'FAIL: {name}: {why}')
    if not cond:
        FAILS.append(name)


# ---- the strings
IDS = list(range(30000, 30017))
# (3.1: the version before)
BACK = list(range(35203, 35215))


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


english = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    entries = po_entries(os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po'))
    ok = all(len(entries.get(n, [])) == 1 for n in IDS)
    check(f'{lang}: the strings of the update channel of 2.0, once each', ok)
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: entries[n][0][0] for n in IDS + BACK if len(entries.get(n, [])) == 1}
        check('went back: en_gb: its strings, once each, msgstr empty', all(n in english and entries[n][0][1] == '' for n in BACK))
        check('went back: no text blames the PC or the person, or speaks of danger', not re.search(
            r'danger|error|fail|wrong|broken|damage|incompatible|not support|warning|!', ' '.join(english.get(n, '') for n in BACK), re.I))
        check('en_gb: English in msgid, msgstr empty', all(entries[n][0][1] == '' for n in IDS))
        continue
    check(f'{lang}: the msgids are the English ones', all(entries[n][0][0] == english.get(n) for n in IDS))
    check(f'{lang}: every one translated', all(entries[n][0][1] for n in IDS))
    check(f'{lang}: the same placeholders as the English', all(
        sorted(re.findall(r'%[sd]|\[CR\]', entries[n][0][1])) == sorted(re.findall(r'%[sd]|\[CR\]', entries[n][0][0]))
        for n in IDS))
    if entries.get(BACK[0]):
        marks = [(sorted(re.findall(r'%\d\$s|%s|\[CR\]', b)), sorted(re.findall(r'%\d\$s|%s|\[CR\]', a)))
                 for n in BACK for a, b in entries.get(n, [('', '-')])]
        check(f'went back: {lang}: its strings, translated, with the same placeholders', all(
            len(entries.get(n, [])) == 1 and entries[n][0][0] == english.get(n) and entries[n][0][1] for n in BACK)
              and all(a == b for a, b in marks))
    vos = re.compile(r'\b(podés|actualizá|instalá|elegí|usá|leé)\b')
    hits = [n for n in IDS if vos.search(entries[n][0][1])]
    check(f'{lang}: voseo only in es_ar ({hits})', hits == [] if lang != 'es_ar' else bool(hits))

# ---- stand-ins for Kodi
SHOWN, SCRIPT, RAN = [], [], []


class Dialog:
    def _answer(self, kind):
        if not SCRIPT:
            raise AssertionError(f'no answer scripted for {kind}: {SHOWN[-1]}')
        return SCRIPT.pop(0)

    def select(self, h, items, preselect=-1, **kw):
        SHOWN.append(('select', h, list(items), preselect))
        return self._answer('select')

    def yesno(self, h, t, defaultbutton=None, **kw):
        SHOWN.append(('yesno', h, t, defaultbutton))
        return self._answer('yesno')

    def ok(self, h, t):
        SHOWN.append(('ok', h, t))

    def notification(self, h, t, icon=None, ms=None):
        SHOWN.append(('notification', h, t))


xbmcgui = types.ModuleType('xbmcgui')
xbmcgui.Dialog = Dialog
HOME = {}
xbmcgui.Window = lambda n: types.SimpleNamespace(setProperty=lambda k, v: HOME.__setitem__((n, k), v),
                                                 clearProperty=lambda k: HOME.pop((n, k), None))
xbmcgui.DLG_YESNO_NO_BTN, xbmcgui.DLG_YESNO_YES_BTN = 10, 11
xbmc = types.ModuleType('xbmc')


class Player:
    def isPlaying(self):
        return False


xbmc.Player = Player
log = types.ModuleType('log')
log.DEBUG, log.INFO, log.WARNING, log.ERROR = 0, 1, 2, 3
LOGGED = []
log.log = lambda text, level=1: LOGGED.append((level, text))
log.log_function = lambda *a, **k: (lambda f: f)
modules = types.ModuleType('modules')
modules.Module = object
os_tools = types.ModuleType('os_tools')
os_tools.execute = lambda cmd, **k: RAN.append(cmd) or ''
oe = types.ModuleType('oe')
oe._ = lambda n: f'<{n}>' if n not in english else english[n]
oe.ARCHITECTURE, oe.BUILDER_VERSION, oe.VERSION = 'Generic.x86_64', '2.0', 'devel'
oe.TEMP = os.path.join(T, 'temp') + '/'
oe.winOeMain = types.SimpleNamespace(close=lambda: None)
oe.xbmcm = types.SimpleNamespace(waitForAbort=lambda s: None, abortRequested=lambda: False)
oe.notify = lambda *a: SHOWN.append(('notify',) + a)
oe.read_setting = lambda *a: None
oe.write_setting = lambda *a: None
oe.reboot_counter = lambda seconds=10, title=' ': RAN.append('reboot_counter') or 1


def copy_file(src, dst, silent=False):
    shutil.copyfile(src, dst)
    return dst


oe.copy_file = copy_file
oe.PIN = types.SimpleNamespace(isEnabled=lambda: False)


class ProgressDialog:
    partial_size = prev_size = 0
    dialog = None
    label1 = ''

    def open(self, *a):
        pass

    def setSource(self, *a):
        pass

    def setSize(self, *a):
        pass

    def close(self):
        pass

    def iscanceled(self):
        return False

    def sample(self, *a):
        pass

    def update(self, *a):
        pass


oe.ProgressDialog = ProgressDialog
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('modules', modules), ('os_tools', os_tools),
                  ('oe', oe)):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
import hades_update as hu  # noqa: E402
spec = importlib.util.spec_from_file_location('updates_module', os.path.join(LIB, 'modules', 'updates.py'))
um = importlib.util.module_from_spec(spec)
spec.loader.exec_module(um)

from Crypto.Signature import eddsa  # noqa: E402


def test_key(letter):
    seed = hashlib.sha256(f'LibreELEC Hades update channel: test key {letter}'.encode()).digest()
    k = eddsa.import_private_key(seed)
    return k, k.public_key().export_key(format='DER')[-32:]


K = {c: test_key(c) for c in 'abc'}


def b64(c):
    return base64.b64encode(K[c][1]).decode()


def one_sig(c, prefix, data, fmt):
    return json.dumps({'format': fmt, 'key': hu.key_id(K[c][1]), 'signature': base64.b64encode(
        eddsa.new(K[c][0], 'rfc8032').sign(prefix + data)).decode()}).encode()


def policy(serial, floor=0, revoked=()):
    data = json.dumps({'format': 'hades-update-policy-1', 'serial': serial, 'issued': '2026-12-20T00:00:00Z',
                       'root_keys': [b64('c')], 'release_keys': [b64('b')], 'floor': floor,
                       'revoked': list(revoked)}).encode()
    sig = json.dumps({'format': 'hades-update-policy-signature-1', 'signatures': [
        {'key': hu.key_id(K['c'][1]), 'signature': base64.b64encode(
            eddsa.new(K['c'][0], 'rfc8032').sign(b'hades-update-policy-1\n' + data)).decode()}]}).encode()
    return data, sig


BODIES = {}


def entry(version, serial):
    tar = f'LibreELEC-Hades-{version}-Generic.x86_64.tar'
    body = f'the system of {version}'.encode()
    BODIES[tar] = body
    return {'version': version, 'serial': serial, 'min_serial': 1000099, 'arch': 'Generic.x86_64',
            'file': {'name': tar, 'url': f'https://example.invalid/{tar}', 'size': len(body),
                     'sha256': hashlib.sha256(body).hexdigest()},
            'image': {'name': tar[:-4] + '.img.gz', 'url': 'https://example.invalid/i.img.gz', 'size': 5,
                      'sha256': '1' * 64}}


def releases(serial, items):
    data = json.dumps({'format': 'hades-update-releases-1', 'channel': 'stable', 'serial': serial,
                       'issued': '2026-12-20T00:00:00Z', 'releases': items}).encode()
    return data, one_sig('b', b'hades-update-releases-1\n', data, 'hades-update-releases-signature-1')


def manifest(serial, e, **more):
    data = json.dumps({'format': 'hades-update-manifest-1', 'channel': 'stable', 'serial': serial,
                       'issued': '2026-12-20T00:00:00Z', 'expires': '2099-12-20T00:00:00Z',
                       'release': {k: e[k] for k in ('version', 'serial', 'min_serial', 'arch', 'file')} | more}).encode()
    return data, one_sig('b', b'hades-update-manifest-1\n', data, 'hades-update-signature-1')


BASE = 'https://example.invalid/latest/download/'
SERVED = {}


def fake_fetch(url, limit, timeout=30, context=None):
    if url not in SERVED:
        raise hu.Missing(f'{url}: HTTP 404', 'HTTP 404')
    return SERVED[url]


def fake_download(release_file, folder, final_folder, progress=None, cancelled=None, timeout=60, context=None,
                  removed=None, retrying=None, writing=None):
    os.makedirs(final_folder, exist_ok=True)
    path = os.path.join(final_folder, release_file['name'])
    with open(path, 'wb') as f:
        f.write(BODIES[release_file['name']])
    return path


hu.fetch, hu.download = fake_fetch, fake_download
hu.clock_set = lambda flags=None: True


def channel_dir(name, roots=True, serial=2000099):
    d = os.path.join(T, name)
    os.makedirs(os.path.join(d, 'keys'))
    with open(os.path.join(d, 'channel.conf'), 'w') as f:
        f.write(f'URL={BASE}hades-manifest.json\nCHANNEL=stable\n')
    with open(os.path.join(d, 'release-serial'), 'w') as f:
        f.write(f'{serial}\n')
    with open(os.path.join(d, 'keys', 'k.pub'), 'w') as f:
        f.write(f'ed25519 {b64("b")}\n')
    if roots:
        os.makedirs(os.path.join(d, 'roots'))
        with open(os.path.join(d, 'roots', 'r.pub'), 'w') as f:
            f.write(f'ed25519 {b64("c")}\n')
    return d


def fresh_module(name, roots=True, serial=2000099):
    u = um.updates(None)
    base = os.path.join(T, name)
    os.makedirs(base)
    u.HADES_CHANNEL_DIR = channel_dir(name + '-channel', roots, serial)
    u.HADES_STATE = os.path.join(base, 'state', 'state.json')
    u.HADES_MANUAL = os.path.join(base, 'state', 'manual-updates')
    u.HADES_APPROVAL = os.path.join(base, 'state', 'approved-update.json')
    u.HADES_TRUST = os.path.join(base, 'trust')
    u.HADES_RESTORE_DIR = os.path.join(base, 'restore') + '/'
    u.HADES_KEPT = (os.path.join(base, 'kept'), os.path.join(base, 'before', 'SYSTEM'))
    u.LOCAL_UPDATE_DIR = os.path.join(base, 'update') + '/'
    u.UPDATE_REQUEST_URL = u.UPDATE_DOWNLOAD_URL = ''
    u.hades_channel = hu.read_channel(u.HADES_CHANNEL_DIR)
    u.struct['update']['settings']['AutoUpdate']['value'] = 'manual'
    u.struct['update']['settings']['UpdateNotify']['value'] = '1'
    return u


E132, E20, E201 = entry('1.3.2', 1030299), entry('2.0', 2000099), entry('2.0.1', 2000199)
SERVED[BASE + 'hades-policy.json'], SERVED[BASE + 'hades-policy.json.sig'] = policy(1, floor=1030299)
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(10, E201)
SERVED[BASE + 'hades-releases.json'], SERVED[BASE + 'hades-releases.json.sig'] = releases(
    1, [E132, E20, E201, entry('1.3.1', 1030199)])

# ---- the setting
u = fresh_module('m1')
settings = u.struct['update']['settings']
if 'BackupBeforeUpdate' not in settings:
    check('setting: on by default', False, 'missing BackupBeforeUpdate setting')
    print(f'FAILED: {len(FAILS)} checks')
    sys.exit(1)
check('setting: on by default', settings['BackupBeforeUpdate']['value'] == '1')


class Item:
    def __init__(self, value):
        self.p = {'value': value, 'category': 'update', 'entry': 'BackupBeforeUpdate'}

    def getProperty(self, k):
        return self.p[k]

    def setProperty(self, k, v):
        self.p[k] = v


u.set_backup_before_update(Item('0'))
check('setting: off kept where the init reads it ("no")',
      open(os.path.join(os.path.dirname(u.HADES_MANUAL), 'backup-before-update')).read() == 'no\n')
u.set_backup_before_update(Item('1'))
check('setting: on again ("yes")', hu.backup_choice(os.path.join(os.path.dirname(u.HADES_MANUAL), 'backup-before-update')))

# ---- Available Versions: the list
SHOWN.clear()
SCRIPT[:] = [-1]
u.hades_manual_update()
sel = [s for s in SHOWN if s[0] == 'select']
labels = sel[0][2] if sel else []
check('list: newest first, this one, the older; below the floor left out; nothing preselected',
      labels == [english[30005] % '2.0.1', english[30007] % '2.0', english[30008] % '1.3.2'] and sel[0][3] == -1, SHOWN)
check('list: the policy taken before the list (its floor)', os.path.exists(os.path.join(u.HADES_TRUST, 'policy.json')))

# going back, without a copy of that version: a warning with "no" preselected, then the yes kept, the list as its proof
SHOWN.clear()
RAN.clear()
SCRIPT[:] = [2, True]
u.hades_manual_update()
yn = [s for s in SHOWN if s[0] == 'yesno']
check('back: a warning, "no" preselected', yn and yn[0][2] == english[30011] % '1.3.2'
      and yn[0][3] == xbmcgui.DLG_YESNO_NO_BTN, SHOWN)
c = json.load(open(os.path.join(u.HADES_TRUST, 'rollback.json')))
check('back: the yes kept for that file', c['serial'] == 1030299 and c['name'] == E132['file']['name']
      and c['sha256'] == E132['file']['sha256'], c)
check('back: the file and the signed list next to it, the manifest not', os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, E132['file']['name'])) and os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, 'hades-releases.json')) and not os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, 'hades-manifest.json')))
check('back: restarts', any('reboot' in r for r in RAN), RAN)
check('back: the version left held from automatic updates, a newer one not', hu.held(2000099, u.HADES_TRUST)
      and not hu.held(2000199, u.HADES_TRUST))
with open(os.path.join(T, 'osr'), 'w') as f:
    f.write('DISTRO_ARCH="Generic.x86_64"\n')
check('back: what the init then takes (check-update of the client)', hu.check_update(
    u.LOCAL_UPDATE_DIR, [os.path.join(u.LOCAL_UPDATE_DIR, E132['file']['name'])], u.HADES_APPROVAL,
    u.HADES_CHANNEL_DIR, os.path.join(T, 'osr'), trust_dir=u.HADES_TRUST) == (hu.SIGNED, '1.3.2'))

# going back, with a copy of when 1.3.2 was left: offered ("no" preselected), and put where the restore takes it
u = fresh_module('m2')
folder = u.hades_backup_folder()
os.makedirs(folder)
kept = os.path.join(folder, 'LibreELEC-Hades-1.3.2-20261210T101500Z-before-update.tar.zst')
with open(kept, 'wb') as f:
    f.write(b'the settings of 1.3.2')
SHOWN.clear()
SCRIPT[:] = [2, True, True]
u.hades_manual_update()
yn = [s for s in SHOWN if s[0] == 'yesno']
check('back: the copy of when it was left, offered with its time, "no" preselected', len(yn) == 2
      and yn[1][2] == english[30012] % ('1.3.2', '2026-12-10 10:15 UTC') and yn[1][3] == xbmcgui.DLG_YESNO_NO_BTN, SHOWN)
check('back: the copy put where LibreELEC\'s restore takes it', open(os.path.join(
    u.HADES_RESTORE_DIR, os.path.basename(kept)), 'rb').read() == b'the settings of 1.3.2')

# a "no" to the warning: nothing
u = fresh_module('m3')
SHOWN.clear()
SCRIPT[:] = [2, False]
u.hades_manual_update()
check('back: "no" does nothing', not os.path.exists(os.path.join(u.HADES_TRUST, 'rollback.json'))
      and not os.path.exists(u.LOCAL_UPDATE_DIR))

# a newer one: as before, the question of an update
u = fresh_module('m4')
hu.hold(2000199, u.HADES_TRUST)
SHOWN.clear()
SCRIPT[:] = [0, True]
u.hades_manual_update()
check('newer: no yes to going back kept, the file and its list', not os.path.exists(
    os.path.join(u.HADES_TRUST, 'rollback.json')) and os.path.exists(os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])))
check('newer: chosen on the screen, the hold forgotten', not hu.held(2000199, u.HADES_TRUST))

# going back with automatic updates on: to a version before 2.0 (it knows no hold), the warning says that it may
# update itself again; to a version of 2.0 or newer, it does not
u = fresh_module('m10')
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
SHOWN.clear()
SCRIPT[:] = [2, False]
u.hades_manual_update()
yn = [s for s in SHOWN if s[0] == 'yesno']
check('back, automatic: before 2.0, the warning says it may update itself again', yn and yn[0][2] == (
    english[30011] % '1.3.2' + '[CR]' + english[30016] % '1.3.2'), SHOWN)
u = fresh_module('m11', serial=2000199)
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
SHOWN.clear()
SCRIPT[:] = [1, False]
u.hades_manual_update()
yn = [s for s in SHOWN if s[0] == 'yesno']
sel = [s for s in SHOWN if s[0] == 'select']
check('back, automatic: to 2.0, the warning alone', sel and sel[0][2][1] == english[30008] % '2.0' and yn
      and yn[0][2] == english[30011] % '2.0', SHOWN)

# automatic updates: the version that this system went back from is not downloaded again by itself; a newer one is
u = fresh_module('m12')
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
hu.hold(2000199, u.HADES_TRUST)
check('automatic: the version left, offered but not downloaded', u.hades_check() == hu.OFFER
      and not os.path.exists(os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])))
u = fresh_module('m13')
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
hu.hold(2000099, u.HADES_TRUST)
check('automatic: a version newer than the one left, downloaded', u.hades_check() == hu.OFFER
      and os.path.exists(os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])))

# the copies of the settings, to restore
u = fresh_module('m5')
folder = u.hades_backup_folder()
os.makedirs(folder)
for stamp, v in (('20261210T101500Z', '1.3.2'), ('20261220T080000Z', '2.0')):
    with open(os.path.join(folder, f'LibreELEC-Hades-{v}-{stamp}-before-update.tar.zst'), 'wb') as f:
        f.write(v.encode())
SHOWN.clear()
RAN.clear()
SCRIPT[:] = [3, 0, True]
u.hades_manual_update()
sel = [s for s in SHOWN if s[0] == 'select']
check('restore: the item after the versions, then the copies, newest first', sel[0][2][-1] == english[30009]
      and sel[1][2] == [english[30015] % ('2.0', '2026-12-20 08:00 UTC'), english[30015] % ('1.3.2', '2026-12-10 10:15 UTC')],
      sel)
check('restore: the newest put where the restore takes it, and a restart', os.listdir(u.HADES_RESTORE_DIR) == [
    'LibreELEC-Hades-2.0-20261220T080000Z-before-update.tar.zst'] and 'reboot_counter' in RAN, (RAN, SHOWN))

# ---- the running version withdrawn: said once
SERVED[BASE + 'hades-policy.json'], SERVED[BASE + 'hades-policy.json.sig'] = policy(2, floor=2000199)
u = fresh_module('m6')
SHOWN.clear()
u.hades_check()
u.hades_check()
n = [s for s in SHOWN if s[0] == 'notification' and s[2] == english[30002]]
check('withdrawn: this version, said once in a notification', len(n) == 1, SHOWN)
# ---- the newest of the manifest withdrawn: not offered
SERVED[BASE + 'hades-policy.json'], SERVED[BASE + 'hades-policy.json.sig'] = policy(3, floor=2000099, revoked=[2000199])
u = fresh_module('m7', roots=True)
SHOWN.clear()
check('withdrawn: the newest of the manifest, not offered', u.hades_check(force=True) == hu.WITHDRAWN
      and not any(s[0] == 'notification' and s[2] == english.get(30002) for s in SHOWN), SHOWN)

# ---- without a list: the newest of the manifest, as before
del SERVED[BASE + 'hades-releases.json']
SERVED[BASE + 'hades-policy.json'], SERVED[BASE + 'hades-policy.json.sig'] = policy(4, floor=1030299, revoked=[])
u = fresh_module('m8')
SHOWN.clear()
SCRIPT[:] = [True]
try:
    u.hades_manual_update()
except Exception as e:
    check('no list: the newest of the manifest', False, repr(e))
else:
    check('no list: the newest of the manifest, with its manifest kept', os.path.exists(
        os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])) and os.path.exists(
        os.path.join(u.LOCAL_UPDATE_DIR, 'hades-manifest.json')) and not any(s[0] == 'select' for s in SHOWN), SHOWN)

# ---- no copy made before the last update: said once
u = fresh_module('m9')
os.makedirs(os.path.dirname(u.HADES_MANUAL), exist_ok=True)
with open(os.path.join(os.path.dirname(u.HADES_MANUAL), 'last-backup'), 'w') as f:
    f.write('hades-backup-1 skipped 420\n')
u.hades_take_backup_note()
SHOWN.clear()
said = u.hades_tell_result(), u.hades_tell_result()
check('no copy: said once, with what was missing', said == (True, False) and SHOWN == [
    ('notification', 'LibreELEC Hades', english[30013] % '420')], SHOWN)

# ---- (3.0) a newer policy of the root keys that the storage cannot keep: the next start would prove an update with the
# one of before, so nothing is offered nor downloaded; it is said why, and it is asked for again at the next look
SERVED[BASE + 'hades-policy.json'], SERVED[BASE + 'hades-policy.json.sig'] = policy(5, floor=1030299)
u = fresh_module('m14')
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
keep_policy = hu.keep_policy


def storage_full(*args, **kw):
    raise OSError(28, 'No space left on device')


hu.keep_policy = storage_full
SHOWN.clear()
SCRIPT[:] = []
got = u.hades_check()
check('policy not kept: nothing taken from the channel by itself, and nothing on the screen', got is None and SHOWN == []
      and not os.path.exists(u.LOCAL_UPDATE_DIR) and getattr(u, 'hades_release', None) is None, (got, SHOWN))
SCRIPT[:] = [True, True]
u.hades_manual_update()
check('policy not kept: Available Versions says why, and offers none', SHOWN == [('ok', '<32013>', '<34025>')]
      and not os.path.exists(u.LOCAL_UPDATE_DIR), SHOWN)
hu.keep_policy = keep_policy
SHOWN.clear()
SCRIPT[:] = []
check('policy not kept: kept at the next look, and the update downloaded', u.hades_check() == hu.OFFER
      and os.path.exists(os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])), SHOWN)

# ---- asked for from the page of Hades, on a phone: nothing on the screen, and what came of it for Kodi


def told():
    return json.loads(HOME.get((10000, 'hades.update'), '{}'))


def cut(url, limit, timeout=30, context=None):
    raise hu.Transient(f'{url}: cut')


SERVED[BASE + 'hades-releases.json'], SERVED[BASE + 'hades-releases.json.sig'] = releases(2, [E20, E201])
u = fresh_module('phone')
SHOWN.clear()
RAN.clear()
u.hades_look_for_phone()
check('phone: a newer version, said to the phone only', told() == {'state': 'newer', 'version': '2.0.1'} and SHOWN == []
      and RAN == [], (told(), SHOWN))
NEWS = 'https://example.invalid/releases/tag/v2.0.1'
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(11, E201, notes=NEWS)
u.hades_look_for_phone()
check('phone: and what is new in it, as its signed manifest says', told() == {
    'state': 'newer', 'version': '2.0.1', 'notes': NEWS} and SHOWN == [], (told(), SHOWN))
SERVED[BASE + 'hades-manifest.json'] = SERVED[BASE + 'hades-manifest.json'].replace(b'/v2.0.1', b'/v9.9.9')
u.hades_look_for_phone()
check('phone: nothing of a manifest that is not the signed one', told().get('state') == 'failed' and 'notes' not in told(), told())
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(11, E201, notes='http://example.invalid/')
u.hades_look_for_phone()
check('phone: nor an address that is not https', told().get('state') == 'failed' and 'notes' not in told(), told())
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(11, E201, notes=NEWS)
hu.fetch = cut
u.hades_look_for_phone()
check('phone: no answer of the channel, said to the phone with its reason and not on the screen',
      told().get('state') == 'failed' and told().get('why') and SHOWN == [], (told(), SHOWN))
u.hades_manual_update()
check('screen: the same said on the screen when it is asked for there', [s[0] for s in SHOWN] == ['ok'], SHOWN)
u.hades_install_for_phone()
check('phone: nothing installed without an answer of the channel', not os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])) and RAN == [], RAN)
hu.fetch = fake_fetch
u.hades_install_for_phone()
check('phone: installed, with its signed manifest and without another question', os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])) and os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, 'hades-manifest.json')) and not any(s[0] in ('yesno', 'select') for s in SHOWN)
      and any('reboot' in str(r) for r in RAN) and told()['state'] == 'getting', (told(), RAN, SHOWN))
u.hades_look_for_phone()
check('phone: then it waits for the next start', told() == {'state': 'waiting', 'version': '2.0.1', 'notes': NEWS}, told())
RAN.clear()
u = fresh_module('phone-newest', serial=2000199)
u.hades_look_for_phone()
check('phone: this one is the newest', told() == {'state': 'current'}, told())
u.hades_install_for_phone()
check('phone: nothing to install then', RAN == [] and not os.path.exists(u.LOCAL_UPDATE_DIR), RAN)
u = fresh_module('phone-no-channel')
u.hades_channel = None
u.hades_look_for_phone()
check('phone: a system without a channel', told() == {'state': 'failed'}, told())

# ---- (3.1) the newest app for a phone: Kodi speaks of one only while the channel has it
u = fresh_module('phone-app', serial=2000199)
if hasattr(u, 'hades_look_for_app'):
    ON, ASKED = os.path.join(T, 'browser-on'), []
    u.HADES_BROWSER = ON

    def app(serial, code):
        data = json.dumps({'format': 'hades-update-app-1', 'channel': 'stable', 'serial': serial, 'issued': '2026-12-30T00:00:00Z',
                           'app': {'package': 'io.github.hadesdevls.hades', 'version': '1.0', 'code': code, 'page': NEWS}}).encode()
        SERVED[BASE + 'hades-app.json'], SERVED[BASE + 'hades-app.json.sig'] = data, one_sig(
            'b', b'hades-update-app-1\n', data, 'hades-update-app-signature-1')

    def spying(url, limit, timeout=30, context=None):
        ASKED.append(url)
        return fake_fetch(url, limit, timeout, context)

    def offered():
        return json.loads(HOME.get((10000, 'hades.app'), 'null'))

    hu.fetch = spying
    app(1, 7)
    u.check_updates_v2()
    check('app: not looked for with "Hades in your browser" off', offered() is None and ASKED and not any('hades-app' in x for x in ASKED), ASKED)
    open(ON, 'w').close()
    u.check_updates_v2()
    check('app: offered with it on', offered() == {'package': 'io.github.hadesdevls.hades', 'version': '1.0', 'code': 7, 'page': NEWS}, offered())
    app(2, 8)
    u.hades_look_for_phone()
    check('app: a newer one, with the look that a phone asks for', offered()['code'] == 8 and told() == {'state': 'current'}, (offered(), told()))
    SERVED[BASE + 'hades-app.json'] = b'{}'
    u.check_updates_v2()
    check('app: one that is not signed changes nothing', offered()['code'] == 8, offered())
    hu.fetch, u.struct['update']['settings']['UpdateNotify']['value'] = cut, '1'
    u.check_updates_v2()
    check('app: nor does a channel that does not answer', offered()['code'] == 8, offered())
    hu.fetch = spying
    ASKED.clear()
    u.struct['update']['settings']['AutoUpdate']['value'], u.struct['update']['settings']['UpdateNotify']['value'] = 'manual', '0'
    u.check_updates_v2()
    check('app: where nothing is looked for by itself, neither is this', ASKED == [], ASKED)
    u.struct['update']['settings']['UpdateNotify']['value'] = '1'
    for name in ('hades-app.json', 'hades-app.json.sig'):
        SERVED.pop(BASE + name)
    u.check_updates_v2()
    check('app: taken out of the channel, it is not offered any more', offered() is None, offered())
    hu.fetch = fake_fetch

# ---- (3.1) the version before, that came back or that is kept on this drive
ASKED = []


class SystemPage:
    refuses = False

    def seal_request(self, name, value):
        ASKED.append((name, value))
        return not self.refuses


def came_back(name, words, line='2.0.1, 2.0', asked=None):
    u = fresh_module(name)
    os.makedirs(os.path.dirname(u.HADES_MANUAL), exist_ok=True)
    with open(os.path.join(os.path.dirname(u.HADES_MANUAL), hu.RESULT_NAME), 'w') as f:
        f.write(f'hades-update-result-1 {words}\n{line}\n')
    SHOWN.clear()
    u.hades_take_result()
    return u


def kept(name, record='VERSION 1.3.2\nSERIAL 1030299\nRELEASE LibreELEC-Hades-1.3.2\n', copy=True):
    u = fresh_module(name)
    with open(u.HADES_KEPT[0], 'w') as f:
        f.write(record)
    if copy:
        os.makedirs(os.path.dirname(u.HADES_KEPT[1]))
        with open(u.HADES_KEPT[1], 'wb') as f:
            f.write(b'the system of before')
    ASKED.clear()
    SHOWN.clear()
    RAN.clear()
    SystemPage.refuses = False
    oe.dictModules = {'system': SystemPage()}
    return u


KEPT = english.get(35213, '%s')
SERVED[BASE + 'hades-policy.json'], SERVED[BASE + 'hades-policy.json.sig'] = policy(6, floor=1030299)
SERVED[BASE + 'hades-releases.json'], SERVED[BASE + 'hades-releases.json.sig'] = releases(3, [E132, E20, E201])
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(12, E201)
u = came_back('back-1', 'went-back-failed 2000199')
said = u.hades_tell_result(), u.hades_tell_result()
check('went back: said once, with the version that did not start and the one that is back', said == (True, False) and SHOWN == [
    ('ok', '<32013>', english.get(35211, '').replace('%1$s', '2.0.1').replace('%2$s', '2.0'))], SHOWN)
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
SHOWN.clear()
check('went back: automatic updates leave that version alone, which is still offered', u.hades_check() == hu.OFFER
      and not os.path.exists(os.path.join(u.LOCAL_UPDATE_DIR, E201['file']['name'])), SHOWN)
E202 = entry('2.0.2', 2000299)
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(13, E202)
check('went back: and take the next one', u.hades_check() == hu.OFFER
      and os.path.exists(os.path.join(u.LOCAL_UPDATE_DIR, E202['file']['name'])), SHOWN)
SERVED[BASE + 'hades-manifest.json'], SERVED[BASE + 'hades-manifest.json.sig'] = manifest(14, E201)
u = came_back('back-2', 'went-back-asked 2000199')
u.hades_tell_result()
check('went back: as a person asked, its own words', SHOWN == [
    ('ok', '<32013>', english.get(35212, '').replace('%1$s', '2.0.1').replace('%2$s', '2.0'))], SHOWN)
u = came_back('back-3', 'went-back-failed 0', line='mine')
u.hades_tell_result()
check('went back: from a build of somebody, nothing is kept back, and this version is named', SHOWN == [
    ('ok', '<32013>', english.get(35211, '').replace('%1$s', 'mine').replace('%2$s', '2.0'))]
      and not os.path.exists(os.path.join(u.HADES_TRUST, hu.HOLD_NAME)), SHOWN)

u = kept('kept-1')
SCRIPT[:] = [2, True]
u.hades_manual_update()
sel = [s for s in SHOWN if s[0] == 'select']
yn = [s for s in SHOWN if s[0] == 'yesno']
check('kept here: in the list, in place of the one to download', sel and sel[0][2] == [
    english[30005] % '2.0.1', english[30007] % '2.0', KEPT % '1.3.2'], SHOWN)
check('kept here: its own question, "no" preselected', yn == [
    ('yesno', 'LibreELEC Hades', english.get(35214, '%s') % '1.3.2', xbmcgui.DLG_YESNO_NO_BTN)], SHOWN)
check('kept here: asked of the init, nothing downloaded, and a restart', ASKED == [('back', 'before')]
      and not os.path.exists(u.LOCAL_UPDATE_DIR) and RAN == ['/usr/bin/systemctl --no-block reboot'], (ASKED, RAN))
for name, answers in ('kept-no', [2, False]), ('kept-out', [-1]):
    u = kept(name)
    SCRIPT[:] = answers
    u.hades_manual_update()
    check(f'kept here: {"no" if answers[1:] else "the list left"}: nothing asked, no restart', ASKED == [] and RAN == [], (ASKED, RAN))
u = kept('kept-refused')
SystemPage.refuses = True
SCRIPT[:] = [2, True]
u.hades_manual_update()
check('kept here: a request that cannot be written is said, and no restart', RAN == []
      and SHOWN[-1] == ('ok', '<32013>', '<34025>'), (RAN, SHOWN))
u = kept('kept-settings')
os.makedirs(u.hades_backup_folder())
with open(os.path.join(u.hades_backup_folder(), 'LibreELEC-Hades-1.3.2-20261210T101500Z-before-update.tar.zst'), 'wb') as f:
    f.write(b'settings')
SCRIPT[:] = [2, True, True]
u.hades_manual_update()
check('kept here: with the settings of then, put where the restore takes them, and the init told', ASKED == [
    ('back', 'before with settings')] and os.listdir(u.HADES_RESTORE_DIR) == [
        'LibreELEC-Hades-1.3.2-20261210T101500Z-before-update.tar.zst'] and '/usr/bin/systemctl --no-block reboot' in RAN, (ASKED, RAN))
u = kept('kept-settings-refused')
SystemPage.refuses = True
os.makedirs(u.hades_backup_folder())
with open(os.path.join(u.hades_backup_folder(), 'LibreELEC-Hades-1.3.2-20261210T101500Z-before-update.tar.zst'), 'wb') as f:
    f.write(b'settings')
SCRIPT[:] = [2, True, True]
u.hades_manual_update()
check('kept here: not asked for: nor are those settings left to go into this version', not os.path.exists(u.HADES_RESTORE_DIR), SHOWN)
u = kept('kept-own', record='VERSION 1.9\nSERIAL 0\n')
SCRIPT[:] = [3, False]
u.hades_manual_update()
sel = [s for s in SHOWN if s[0] == 'select']
check('kept here: one that no list has, after the others', sel and sel[0][2] == [
    english[30005] % '2.0.1', english[30007] % '2.0', english[30008] % '1.3.2', KEPT % '1.9'], SHOWN)
for name, record, copy in (('kept-no-copy', 'VERSION 1.3.2\nSERIAL 1030299\n', False), ('kept-bad', 'VERSION ../x\nSERIAL 1030299\n', True),
                           ('kept-withdrawn', 'VERSION 1.3.1\nSERIAL 1030199\n', True)):
    u = kept(name, record, copy)
    SCRIPT[:] = [-1]
    u.hades_manual_update()
    sel = [s for s in SHOWN if s[0] == 'select']
    check(f'{name.replace("kept-", "kept here: not offered: ")}', sel and sel[0][2] == [
        english[30005] % '2.0.1', english[30007] % '2.0', english[30008] % '1.3.2'], SHOWN)
hu.fetch = cut
u = kept('kept-offline')
SCRIPT[:] = [0, True]
u.hades_manual_update()
check('kept here: without the network too', [s[0] for s in SHOWN] == ['ok', 'select', 'yesno'] and SHOWN[1][2] == [KEPT % '1.3.2']
      and ASKED == [('back', 'before')] and RAN == ['/usr/bin/systemctl --no-block reboot'], (SHOWN, ASKED, RAN))
hu.fetch = fake_fetch
del SERVED[BASE + 'hades-releases.json']
u = kept('kept-no-list')
SCRIPT[:] = [1, False]
u.hades_manual_update()
check('kept here: in a channel without a list, after the newest', SHOWN[0][:3] == ('select', '<32020>', [
    english[30005] % '2.0.1', KEPT % '1.3.2']), SHOWN)

# ---- (3.1) the other versions, from the page of a phone: the same list, and the same way to install one
def said(what='versions'):
    return json.loads(HOME.get((10000, f'hades.{what}'), '{}'))


SERVED[BASE + 'hades-releases.json'], SERVED[BASE + 'hades-releases.json.sig'] = releases(3, [E132, E20, E201])
u = fresh_module('back')
folder = u.hades_backup_folder()
os.makedirs(folder)
left = 'LibreELEC-Hades-1.3.2-20261210T101500Z-before-update.tar.zst'
with open(os.path.join(folder, left), 'wb') as f:
    f.write(b'the settings of 1.3.2')
SHOWN.clear()
RAN.clear()
SCRIPT[:] = []
u.hades_versions_for_phone()
check('versions: newest first, each with what it is to this one, and the copy of when it was left', said() == {
    'state': 'ready', 'all': [{'version': '2.0.1', 'kind': 'newer'}, {'version': '2.0', 'kind': 'same'},
                              {'version': '1.3.2', 'kind': 'older', 'copy': 1796897700}]} and SHOWN == [], (said(), SHOWN))
NEWS2 = 'https://example.invalid/releases/tag/v2.0'
SERVED[BASE + 'hades-releases.json'], SERVED[BASE + 'hades-releases.json.sig'] = releases(4, [E132, E20 | {'notes': NEWS2}, E201])
u.hades_versions_for_phone()
check('versions: where what is new in one is told, as the signed list says', said()['all'][1] == {
    'version': '2.0', 'kind': 'same', 'notes': NEWS2}, said())
for wrong in ('9.9.9', '2.0', '2.0.1/other', '', '/copy'):
    u.hades_version_for_phone(wrong)
check('versions: one that is not there, this one, or another word: nothing', not os.path.exists(u.LOCAL_UPDATE_DIR)
      and RAN == [] and SHOWN == [], (RAN, SHOWN))
u.hades_version_for_phone('1.3.2/copy')
check('versions: back to an older one, by the way of Available Versions, without another question', os.path.exists(
    os.path.join(u.LOCAL_UPDATE_DIR, E132['file']['name'])) and os.path.exists(os.path.join(
        u.LOCAL_UPDATE_DIR, 'hades-releases.json')) and json.load(open(os.path.join(u.HADES_TRUST, 'rollback.json')))[
            'serial'] == 1030299 and SHOWN == [] and any('reboot' in str(r) for r in RAN), (SHOWN, RAN))
check('versions: with the settings of when it was left', open(os.path.join(u.HADES_RESTORE_DIR, left), 'rb').read()
      == b'the settings of 1.3.2')
u.hades_versions_for_phone()
check('versions: then one waits for the next start', said() == {'state': 'waiting'}, said())
u = fresh_module('back-alone')
u.hades_version_for_phone('1.3.2/copy')
check('versions: a copy that is not there any more: nothing is installed', not os.path.exists(u.LOCAL_UPDATE_DIR))
u.hades_version_for_phone('1.3.2')
check('versions: without its settings, only the version', os.path.exists(os.path.join(
    u.LOCAL_UPDATE_DIR, E132['file']['name'])) and not os.path.exists(u.HADES_RESTORE_DIR))
u = fresh_module('back-newer')
hu.hold(2000199, u.HADES_TRUST)
del oe.winOeMain
RAN.clear()
u.hades_version_for_phone('2.0.1')
check('versions: the newest one, and it restarts with no window of the settings to close', os.path.exists(os.path.join(
    u.LOCAL_UPDATE_DIR, E201['file']['name'])) and any('reboot' in str(r) for r in RAN) and not hu.held(
        2000199, u.HADES_TRUST), RAN)
RAN.clear()
u = fresh_module('back-window')
u.hades_install_for_phone()
check('phone: an update restarts too with no window of the settings to close', any('reboot' in str(r) for r in RAN), RAN)
oe.winOeMain = types.SimpleNamespace(close=lambda: None)
u = fresh_module('back-auto')
u.struct['update']['settings']['AutoUpdate']['value'] = 'auto'
SHOWN.clear()
SCRIPT[:] = [False]
u.hades_version_for_phone('1.3.2')
check('versions: one that would update itself again: said on the TV, "no" preselected', SHOWN == [
    ('yesno', 'LibreELEC Hades', english[30016] % '1.3.2', xbmcgui.DLG_YESNO_NO_BTN)] and not os.path.exists(
        u.LOCAL_UPDATE_DIR), SHOWN)
hu.fetch = cut
u = fresh_module('back-cut')
SHOWN.clear()
SCRIPT[:] = []
u.hades_versions_for_phone()
check('versions: no answer of the channel, with its reason', said()['state'] == 'failed' and said().get('why')
      and SHOWN == [], (said(), SHOWN))
hu.fetch = fake_fetch
kept_list = SERVED.pop(BASE + 'hades-releases.json')
u = fresh_module('back-no-list')
u.hades_versions_for_phone()
check('versions: without a list, the newest one and this one', [(o['version'], o['kind']) for o in said()['all']] == [
    ('2.0.1', 'newer'), ('2.0', 'same')], said())
SERVED[BASE + 'hades-releases.json'] = kept_list
# (the one that is kept on this drive: nothing is downloaded, and the init asks at the computer)
u = kept('phone-here')
u.hades_versions_for_phone()
check('versions: the one that is kept on this drive is told', [o for o in said()['all'] if o.get('here')] == [
    {'version': '1.3.2', 'kind': 'older', 'here': True}], said())
u.hades_version_for_phone('1.3.2')
check('versions: back to it, with nothing downloaded and no other question', ASKED == [('back', 'before')] and SHOWN == []
      and not os.path.exists(u.LOCAL_UPDATE_DIR) and RAN == ['/usr/bin/systemctl --no-block reboot'], (ASKED, SHOWN, RAN))
u = kept('phone-here-copy')
os.makedirs(u.hades_backup_folder())
with open(os.path.join(u.hades_backup_folder(), left), 'wb') as f:
    f.write(b'the settings of 1.3.2')
u.hades_version_for_phone('1.3.2/copy')
check('versions: back to it with its settings: the init knows, and they are where the restore takes them', ASKED == [
    ('back', 'before with settings')] and os.listdir(u.HADES_RESTORE_DIR) == [left], ASKED)
u = kept('phone-here-own', record='VERSION 1.9\nSERIAL 0\n')
u.hades_versions_for_phone()
check('versions: one that no list has, after the others', said()['all'][-1] == {'version': '1.9', 'kind': 'older', 'here': True}
      and len(said()['all']) == 4, said())
hu.fetch = cut
u = kept('phone-here-offline')
u.hades_version_for_phone('1.3.2')
check('versions: the one that is kept here, without the network too', said()['all'] == [
    {'version': '1.3.2', 'kind': 'older', 'here': True}] and ASKED == [('back', 'before')], (said(), ASKED))
hu.fetch = fake_fetch
u = kept('phone-here-refused')
SystemPage.refuses = True
u.hades_version_for_phone('1.3.2')
check('versions: a request that cannot be written is said, and no restart', RAN == [] and SHOWN == [('ok', '<32013>', '<34025>')], (RAN, SHOWN))
oe.dictModules = {}
oe.PIN.isEnabled = lambda: True
u = fresh_module('back-pin')
u.hades_versions_for_phone()
u.hades_version_for_phone('1.3.2')
u.hades_copies_for_phone()
check('versions and copies: with a PIN in these settings, none of it', said() == said('copies') == {'state': 'locked'}
      and not os.path.exists(u.LOCAL_UPDATE_DIR), (said(), said('copies')))
oe.PIN.isEnabled = lambda: False

# ---- (3.1) the copies of the settings, from the page of a phone
storage = os.path.join(T, 'storage-of-somebody')
os.makedirs(os.path.join(storage, 'userdata'))
with open(os.path.join(storage, 'userdata', 'guisettings.xml'), 'w') as f:
    f.write('<settings/>')
by_hand, room = hu.copy_by_hand, hu.RESTORE_FLOOR
hu.copy_by_hand = lambda folder, version: by_hand(folder, version, dirs=(storage,), now=HAND_AT[0])
HAND_AT = [1798000000]
u = fresh_module('copies')
folder = u.hades_backup_folder()
os.makedirs(folder)
with open(os.path.join(folder, left), 'wb') as f:
    f.write(b'before the update')
STATES = []


class Said(dict):
    def __setitem__(self, k, v):
        STATES.append((k[1], json.loads(v)['state']))
        super().__setitem__(k, v)


HOME = Said(HOME)
u.hades_copy_for_phone()
all_ = said('copies').get('all', [])
check('copies: one by hand, beside that of before an update', [s for w, s in STATES if w == 'hades.copies'] == ['making', 'ready']
      and [c['name'] for c in all_] == ['LibreELEC-Hades-2.0-20261223T042640Z-by-hand.tar.zst', left]
      and all_[0]['when'] == 1798000000 and all_[0]['bytes'] == os.path.getsize(os.path.join(folder, all_[0]['name'])),
      (STATES, said('copies')))
check('copies: what is in it, and nobody else reads it', hu.restore_contents(os.path.join(folder, all_[0]['name']))[0] > 4096
      and os.stat(os.path.join(folder, all_[0]['name'])).st_mode & 0o777 == 0o600)
for HAND_AT[0] in (1798000100, 1798000200):
    u.hades_copy_for_phone()
names = [c['name'] for c in said('copies')['all']]
check('copies: the two newest by hand stay, and that of before an update is not touched', len(names) == 3 and left in names
      and 'LibreELEC-Hades-2.0-20261223T042640Z-by-hand.tar.zst' not in names, names)
check('copies: what is kept when an older version is left is not one made by hand', hu.backup_for('2.0', folder) is None)
SHOWN.clear()
SCRIPT[:] = [-1]
u.hades_manual_update()
SCRIPT[:] = [3, -1]
u.hades_manual_update()
check('copies: Available Versions lists them too, with their time', [s for s in SHOWN if s[0] == 'select'][-1][2][0]
      == english[30015] % ('2.0', '2026-12-23 04:30 UTC'), SHOWN)
RAN.clear()
SHOWN.clear()
SCRIPT[:] = []
for wrong in ('', '../' + left, '/etc/passwd', 'LibreELEC-Hades-2.0-20261223T042640Z-by-hand.tar.zst'):
    u.hades_copy_back_for_phone(wrong)
u.hades_copy_back_for_phone(None)
check('copies: a name that is not one of them, and nothing to undo: nothing', RAN == [] and SHOWN == []
      and not os.path.exists(u.HADES_RESTORE_DIR), (RAN, SHOWN))
hu.restore_copy_missing = lambda *a, **k: 0
counter = oe.reboot_counter
oe.reboot_counter = lambda *a: RAN.append('stopped') or 0
u.hades_copy_back_for_phone(left)
check('copies: stopped on the TV while it counts: nothing is put back', RAN == ['stopped'] and not os.path.exists(
    u.HADES_RESTORE_DIR), RAN)
oe.reboot_counter = counter
RAN.clear()
u.hades_copy_back_for_phone(left)
check('copies: put where the restore takes it, and a restart', os.listdir(u.HADES_RESTORE_DIR) == [left]
      and RAN[0] == 'reboot_counter' and 'reboot' in RAN[-1], RAN)
undo = 'LibreELEC-Hades-2.0-20261221T090000Z-before-restore.tar.zst'
with open(os.path.join(folder, undo), 'wb') as f:
    f.write(b'before the restore')
u.hades_copies_for_phone()
check('copies: when what the last one can be undone with was made', said('copies').get('undo') == 1797843600, said('copies'))
u.hades_copy_back_for_phone(None)
check('copies: undone with that one', os.listdir(u.HADES_RESTORE_DIR) == [undo])
shutil.rmtree(u.HADES_RESTORE_DIR)
u.hades_copy_said = lambda path: '[CR][CR]' + oe._(34687)
SHOWN.clear()
SCRIPT[:] = [False]
u.hades_copy_back_for_phone(left)
check('copies: one that is not the one that was made: asked again, "no" preselected', len(SHOWN) == 1
      and SHOWN[0][3] == xbmcgui.DLG_YESNO_NO_BTN and '<34687>' in SHOWN[0][2] and not os.path.exists(u.HADES_RESTORE_DIR), SHOWN)
hu.RESTORE_FLOOR = 1 << 60
u.hades_copy_for_phone()
check('copies: without room, how much is missing, and those that there were stay', said('copies')['state'] == 'room'
      and said('copies')['missing'] > 0 and len(said('copies')['all']) == 3, said('copies'))
hu.RESTORE_FLOOR = room
oe.dictModules = {'system': types.SimpleNamespace(is_clean=lambda: True)}
u.hades_copy_for_phone()
u.hades_copy_back_for_phone(left)
check('copies: none of it in a start with nothing of the person\'s', said('copies') == {'state': 'clean'}
      and not os.path.exists(u.HADES_RESTORE_DIR), said('copies'))

shutil.rmtree(T, ignore_errors=True)
print('ALL PASSED' if not FAILS else f'FAILED: {len(FAILS)} checks')
sys.exit(0 if not FAILS else 1)
