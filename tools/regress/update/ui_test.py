# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Test of Settings > LibreELEC > Updates on what 2.0 adds to the signed update channel (modules/updates.py of the LibreELEC
# settings add-on, with its client hades_update.py): its strings in the four languages; the setting "Keep a copy of the
# settings before an update", kept where the init reads it; Available Versions from the signed list of releases (newer,
# this one, older; withdrawn ones left out), going back (a warning with "no" preselected, the yes kept for that file, the
# version left held from automatic updates, a note when the older version knows no hold, the list kept as its proof, the copy of the settings of when that version was left offered and put where LibreELEC's restore
# takes it), the copies of the settings to restore, and without a list the newest version of the manifest as before; the
# running version withdrawn, said once; a copy not made before the last update, said once.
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


def check(name, cond, why=''):
    print(f'ok: {name}' if cond else f'FAIL: {name}: {why}')
    if not cond:
        FAILS.append(name)


# ---- the strings
IDS = list(range(30000, 30017))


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
        english = {n: entries[n][0][0] for n in IDS}
        check('en_gb: English in msgid, msgstr empty', all(entries[n][0][1] == '' for n in IDS))
        continue
    check(f'{lang}: the msgids are the English ones', all(entries[n][0][0] == english.get(n) for n in IDS))
    check(f'{lang}: every one translated', all(entries[n][0][1] for n in IDS))
    check(f'{lang}: the same placeholders as the English', all(
        sorted(re.findall(r'%[sd]|\[CR\]', entries[n][0][1])) == sorted(re.findall(r'%[sd]|\[CR\]', entries[n][0][0]))
        for n in IDS))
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
xbmcgui.Window = lambda n: types.SimpleNamespace(setProperty=lambda k, v: HOME.__setitem__((n, k), v))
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

shutil.rmtree(T, ignore_errors=True)
print('ALL PASSED' if not FAILS else f'FAILED: {len(FAILS)} checks')
sys.exit(0 if not FAILS else 1)
