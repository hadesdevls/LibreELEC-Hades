# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# Hades (3.1.1): the file of the LibreELEC settings add-on, oe_settings.xml (LibreELEC-settings-9999-24), with the real oe.py
# and hades_keep.py: saved whole or not at all (stopped before each of its steps, and with each of them failing), with the
# one before as its copy; read from that copy where it is damaged, which is said and kept; a start that always goes on; and
# two that save at once, each with what it changed. What the system reads of it from a shell stays where it was.
# usage: settings_file_test.py <the add-on: its folder with resources/> <folder to work in>
import errno
import os
import re
import shutil
import stat
import subprocess
import sys
import threading
import types

ADDON, WORK = (os.path.abspath(a) for a in sys.argv[1:3])
shutil.rmtree(WORK, ignore_errors=True)
FOLDER = os.path.join(WORK, 'userdata/addon_data/service.libreelec.settings')
FILE = os.path.join(FOLDER, 'oe_settings.xml')
os.makedirs(FOLDER)
os.environ['XBMC_USER_HOME'] = WORK
fails = 0
logged, said = [], []


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text, flush=True)


def module(name, **has):
    sys.modules[name] = types.ModuleType(name)
    sys.modules[name].__dict__.update(has)


TEXTS = {66451: '{0}: repaired', 66452: 'copy', 66454: '{0}: damaged', 66455: 'from the beginning'}
addon = types.SimpleNamespace(getAddonInfo=lambda what: ADDON if what == 'path' else what, getLocalizedString=str,
                              getSetting=lambda k: '', setSetting=lambda k, v: None)
module('xbmc', getInfoLabel=lambda *a: '', Monitor=lambda: None, log=lambda text, level=0: logged.append((level, text)),
       getLocalizedString=lambda n: TEXTS.get(n, ''), sleep=lambda n: None)
module('xbmcaddon', Addon=lambda id=None: addon)
module('xbmcgui', Dialog=lambda: types.SimpleNamespace(ok=lambda *a: said.append(a), notification=lambda *a: said.append(a)),
       DialogProgress=lambda: None)
module('ravel', ErrorReturn=type('ErrorReturn', (Exception,), {}))
module('oeWindows', mainWindow=lambda *a, **k: types.SimpleNamespace(visible=False))
sys.path.insert(0, os.path.join(ADDON, 'resources', 'lib'))
import oe  # noqa: E402

check(os.path.realpath(oe.configFile) == os.path.realpath(FILE), 'it is where it was')


def ends(what, *args):
    """what it gives, within 8 s: one that goes on for ever leaves nothing else to look at"""
    given = []
    t = threading.Thread(target=lambda: given.append(what(*args)), daemon=True)
    t.start()
    t.join(8)
    if not given:
        print('FAIL: it goes on for ever\nFAILED', flush=True)
        os._exit(1)
    return given[0]


def text(path=FILE):
    return open(path, encoding='utf-8').read() if os.path.exists(path) else None


def put(data, path=FILE):
    with open(path, 'w', encoding='utf-8') as f:
        f.write(data)


def clean():
    shutil.rmtree(FOLDER)
    os.makedirs(FOLDER)
    logged.clear()
    said.clear()


def names():
    return ' '.join(sorted(os.listdir(FOLDER)))


def value_in(path, name):
    found = re.search(f'<{name}>(.*?)</{name}>', text(path) or '')
    return found and found[1]


# ---- 1. as always
check(ends(oe.read_setting, 'system', 'language') is None, 'nothing saved yet: nothing read')
ends(oe.write_setting, 'system', 'language', 'es_es')
first = text()
check(ends(oe.read_setting, 'system', 'language') == 'es_es' and names() == 'oe_settings.xml', f'a setting is saved ({names()})')
ends(oe.write_setting, 'system', 'hostname', 'Salón "é" <&>')
check(ends(oe.read_setting, 'system', 'hostname') == 'Salón "é" <&>' and ends(oe.read_setting, 'system', 'language') == 'es_es',
      'and another, with the first')
check(names() == 'oe_settings.xml oe_settings.xml.good' and text(FILE + '.good') == first, 'the one before is its copy')
check(oct(stat.S_IMODE(os.stat(FILE).st_mode)) == '0o644', 'with the permissions of always')
inode = os.stat(FILE).st_ino
ends(oe.write_setting, 'system', 'language', 'es_es')
check(os.stat(FILE).st_ino == inode, 'what does not change is not written')
os.chmod(FILE, 0o600)
ends(oe.write_setting, 'system', 'language', 'de_de')
check(stat.S_IMODE(os.stat(FILE).st_mode) == 0o600, 'the permissions that it has stay')
ends(oe.remove_node, 'hostname')
check(ends(oe.read_setting, 'system', 'hostname') is None and ends(oe.read_setting, 'system', 'language') == 'de_de', 'one is removed, and only it')
# (kodi-waitonnetwork and functions of BusyBox read it with sed, line by line)
ends(oe.write_setting, 'libreelec', 'wizard_completed', 'True')
check('<wizard_completed>True</wizard_completed>' in [line.strip() for line in text().splitlines()], 'each in a line of its own, as the system reads it')

# ---- 2. damaged
whole = text()
kept = text(FILE + '.good') or whole
for cut, what in ((whole[:len(whole) // 2], 'half of it'), ('', 'empty'), ('\0' * 300, 'only zeros'), ('<other/>', 'of something else')):
    clean()
    put(cut)
    put(kept, FILE + '.good')
    given = ends(oe.read_setting, 'system', 'language')
    check(given == 'de_de' and text() == kept, f'{what}: the last good copy is in use ({given})')
    check(text(FILE + '.damaged') == cut and said and said[0][:2] == ('name: repaired', 'copy') and len(said) == 1,
          f'  the damaged one is kept, and it is said once {said} {names()}')
    check(any(level >= 3 and 'oe_settings.xml.damaged' in t for level, t in logged), '  and the log has it')
    ends(oe.write_setting, 'system', 'hostname', 'new')
    check(value_in(FILE, 'language') == 'de_de' and value_in(FILE, 'hostname') == 'new', '  and it goes on from there')
for good in (None, whole[:60]):
    clean()
    put(whole[:len(whole) // 2])
    if good:
        put(good, FILE + '.good')
    given = ends(oe.read_setting, 'system', 'language')
    check(given is None and said and said[0][:2] == ('name: damaged', 'from the beginning') and text(FILE + '.damaged') == whole[:len(whole) // 2],
          f'without a copy{" that can be read" if good else ""}: from the beginning, which is said, and the damaged one is kept ({given}) {said}')
    ends(oe.write_setting, 'system', 'language', 'fr_fr')
    check(ends(oe.read_setting, 'system', 'language') == 'fr_fr', '  and it goes on')
for i in range(4):
    put(f'<cut {i}')
    ends(oe.read_setting, 'system', 'language')
check(len([n for n in os.listdir(FOLDER) if 'damaged' in n]) == 3, f'and three of them at most ({names()})')

# ---- 3. stopped before each step, and each step failing
import hades_keep  # noqa: E402

real = {n: getattr(os, n) for n in ('open', 'write', 'pwrite', 'fsync', 'replace', 'link', 'remove', 'fchown', 'fchmod', 'ftruncate', 'posix_fallocate')}
NEW = whole.replace('de_de', 'it_it')
taken = []


class Ends(BaseException):
    pass


def watch(at, error=None):
    def one(name):
        def step(*args, **more):
            taken.append(name)
            if len(taken) - 1 == at:
                if error is None:
                    raise Ends()
                raise OSError(error, os.strerror(error))
            if error is None and at is not None and at >= 0 and len(taken) - 1 > at:
                raise Ends()
            return real[name](*args, **more)
        return step
    if at is not None:
        taken.clear()
    for n in real:
        setattr(os, n, one(n) if at is not None else real[n])


def save(at, error=None):
    watch(at, error)
    try:
        hades_keep.save(FILE, NEW.encode(), whole=oe.parse_config)
        return True
    except (Ends, OSError):
        return False
    finally:
        watch(None)


def before(old):
    clean()
    put(old)
    put(kept, FILE + '.good')


before(whole)
save(-1)
steps = len(taken)
check(steps > 5 and text() == NEW and text(FILE + '.good') == whole, f'it has steps ({steps})')
written, waited = taken.index('pwrite'), taken.index('fsync')
check(written < waited < taken.index('link') and taken[-1] == 'fsync',
      f'the new one is on the disk before it takes the place of the other, and its name after it ({" ".join(taken)})')
for old, what in ((whole, 'over a good one'), (whole[:99], 'over a damaged one')):
    one_of_them = copy = True
    for at in range(steps):
        before(old)
        save(at)
        one_of_them = one_of_them and text() in (old, NEW)
        copy = copy and text(FILE + '.good') in ((whole, kept) if old == whole else (kept,))
    check(one_of_them, f'{what}: stopped before any of them, one of the two is there whole')
    check(copy, f'{what}: and a good copy')
    for error in (errno.EIO, errno.ENOSPC, errno.EPERM):
        right = apart = untouched = True
        for at in range(steps):
            before(old)
            done = save(at, error)
            right = right and (text() == NEW if done else text() in (old, NEW)) and not os.path.exists(FILE + '.new')
            untouched = untouched and (not written <= at <= waited or (not done and text() == old))
            apart = apart and not (done and os.path.exists(FILE + '.good') and os.path.samefile(FILE, FILE + '.good'))
        check(right, f'{what}: with any of them failing, it is whole and what is said is true ({os.strerror(error)})')
        check(apart, f'{what}: and never the same file as its copy')
        if error == errno.EIO:
            check(untouched, f'{what}: a disk that fails to write it does not get the one there is to write on')
# (a full disk: no new file, and no more room for the one there is)
before(whole)
bigger = whole.replace('de_de', 'de_de' * 40)


def full(*args, **more):
    raise OSError(errno.ENOSPC, os.strerror(errno.ENOSPC))


os.posix_fallocate = full
os.open = lambda path, flags, *mode: full() if flags & os.O_CREAT else real['open'](path, flags, *mode)
try:
    hades_keep.save(FILE, bigger.encode(), whole=oe.parse_config)
    refused = False
except OSError as e:
    refused = e.errno == errno.ENOSPC
watch(None)
check(refused and text() == whole and text(FILE + '.good') == kept, 'on a full disk it is not saved, which is known, and it is there as it was')

# ---- 4. a folder that takes no new file, and a link
if os.geteuid():
    before(whole)
    os.chmod(FOLDER, 0o555)
    ends(oe.write_setting, 'system', 'language', 'nl_nl')
    os.chmod(FOLDER, 0o755)
    check(value_in(FILE, 'language') == 'nl_nl', 'in a folder that takes no new file, it is saved over itself as always')
clean()
elsewhere = os.path.join(WORK, 'elsewhere.xml')
put(whole, elsewhere)
os.symlink(elsewhere, FILE)
ends(oe.write_setting, 'system', 'language', 'pt_pt')
check(os.path.islink(FILE) and value_in(elsewhere, 'language') == 'pt_pt', 'a link stays a link, and where it leads to is what is saved')

# ---- 5. several at once
clean()


def many(name):
    for i in range(15):
        oe.write_setting('hades', f'{name}{i}', str(i))


threads = [threading.Thread(target=many, args=(n,), daemon=True) for n in 'abcd']
for t in threads:
    t.start()
for t in threads:
    t.join(40)
lost = [f'{n}{i}' for n in 'abcd' for i in range(15) if oe.read_setting('hades', f'{n}{i}') != str(i)]
check(not lost, f'four that save at once: nothing of any of them is lost ({len(lost)} are)')
print('ALL PASSED' if not fails else f'FAILED: {fails}', flush=True)
shutil.rmtree(WORK, ignore_errors=True)
os._exit(1 if fails else 0)
