# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The disks of a controller of AMD that the motherboard has in RAID mode, outside the kernel (which decides what is shown:
# stage raidrules of linux/run-linux.sh): what internal-disk-choice says of them, that internal-partitions gives no write
# access there and tells it, that the installer of the image offers no disk that the kernel does not write to, and what
# the LibreELEC settings add-on says (LibreELEC-settings-9941): which ones are left alone and why, in every language, and
# that nothing is written to the others. On a /sys of files, with the busybox of the image and stand-ins for Kodi. A
# computer without such a controller must get the same as before.
# Each mutation of the programs must fail a check.
# usage: raid_disks_test.py <busybox> <internal-disk-choice> <internal-partitions> <installer> <the add-on: its folder
#        with resources/> <the kernel patch that names the words> <work folder>
import glob
import os
import re
import shutil
import subprocess
import sys
import types

BB, CHOICE, PARTS, INSTALLER, ADDON, KERNEL, WORK = (os.path.abspath(a) for a in sys.argv[1:8])
fails = 0
quiet = False


class Found(Exception):
    """A check that failed, in a mutation: the first one is enough."""


def check(ok, text):
    global fails
    if quiet:
        if not ok:
            raise Found(text)
        return
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text, flush=True)


def write(path, text=''):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


# ---- a computer: an NVMe is not needed; a SATA disk on a controller of its own, and, with raid, one in RAID mode
RAID_SAYS = ('ata7.00 hidden other-size 500107862016 Samsung SSD 860 EVO 500GB\n'
             'ata8.00 hidden mbr 2000398934016 WDC WD20 "x" [B]\n'
             'ata9.00 shown own 1000204886016 ST1000DM010\n'
             'ata10.00 hidden waiting 0\n'
             'ata11.00 odd own 512 X\n'
             'a line of something else\n')


def computer(root, raid):
    sys_ = os.path.join(root, 'sys')

    def sata(pci, ata, host, name, model, ro):
        d = f'{sys_}/devices/pci0000:00/{pci}/ata{ata}/host{host}/target{host}:0:0/{host}:0:0:0'
        write(f'{d}/type', '0\n')
        write(f'{d}/model', model + '\n')
        write(f'{d}/vpd_pg80', '\0\0\0\x14SERIAL' + name)
        write(f'{d}/block/{name}/size', '2048000\n')
        write(f'{d}/block/{name}/ro', ro + '\n')
        write(f'{d}/block/{name}/{name}1/size', '1024000\n')
        # (a partition that is mounted read-only is read-only itself, on any disk)
        write(f'{d}/block/{name}/{name}1/ro', '1\n')
        os.symlink('../..', f'{d}/block/{name}/device')
        for folder, to in (('bus/scsi/devices/' + f'{host}:0:0:0', d), ('block/' + name, f'{d}/block/{name}'),
                           ('class/block/' + name, f'{d}/block/{name}'), (f'class/block/{name}1', f'{d}/block/{name}/{name}1')):
            link = f'{sys_}/{folder}'
            os.makedirs(os.path.dirname(link), exist_ok=True)
            os.symlink(to, link)
        drv = f'{sys_}/bus/pci/drivers/ahci/{pci}'
        if not os.path.exists(drv):
            os.makedirs(os.path.dirname(drv), exist_ok=True)
            os.symlink(f'{sys_}/devices/pci0000:00/{pci}', drv)

    sata('0000:00:17.0', 1, 0, 'sda', 'OWN DISK', '0')
    if raid:
        sata('0000:02:00.1', 9, 8, 'sdb', 'ST1000DM010', '1')
        write(f'{sys_}/devices/pci0000:00/0000:02:00.1/hades_raid_disks', RAID_SAYS)
    return sys_


def tools(folder):
    '''The programs of the image: its busybox, by their names.'''
    os.makedirs(folder)
    for name in subprocess.run([BB, '--list'], capture_output=True, text=True, check=True).stdout.split():
        os.symlink(BB, os.path.join(folder, name))


def moved(source, to, **values):
    '''A script of the system with its folders in others.'''
    text = open(source, encoding='utf-8').read()
    for name, value in values.items():
        text, n = re.subn(rf'^{name}=.*$', lambda m: f'{name}={value}', text, count=1, flags=re.M)
        if n != 1:
            raise RuntimeError(f'{os.path.basename(source)} has no {name}')
    write(to, text)
    return to


def run(script, *args, env=None):
    r = subprocess.run([BB, 'sh', script, *args], capture_output=True, text=True, env={'LC_ALL': 'C', **(env or {})}, timeout=60)
    return r.returncode, r.stdout


def scripts(root, raid, choice, parts, installer):
    s = computer(root, raid)
    bin_ = os.path.join(root, 'bin')
    tools(bin_)
    os.makedirs(f'{root}/run')
    write(f'{root}/mounts', '')
    write(f'{root}/cmdline', 'quiet\n')

    # internal-disk-choice
    c = moved(choice, f'{root}/choice', PATH=bin_, SYS=s, LIST=f'{root}/disks.conf', MOUNTS=f'{root}/mounts', CMDLINE=f'{root}/cmdline',
              MARK=f'{root}/mark', STATE=f'{root}/state', RUNDIR=f'{root}/run')
    status, out = run(c, 'list')
    lines = out.splitlines()
    here = [x for x in lines if x.startswith('here ')]
    said = [x for x in lines if x.startswith('raid ')]
    check(status == 0 and lines[:4] == ['start shows', 'list none', 'others shown', 'this none loose'] and
          len(here) == (2 if raid else 1), f'internal-disk-choice lists the disks that the kernel shows ({len(here)})')
    if raid:
        check(said == ['raid left other-size size=500107862016 model=Samsung%20SSD%20860%20EVO%20500GB',
                       'raid left mbr size=2000398934016 model=WDC%20WD20%20%22x%22%20%5BB%5D',
                       'raid shown own size=1000204886016 model=ST1000DM010',
                       'raid left waiting size=0 model='], f'and says each disk of the RAID, with why ({said})')
    else:
        check(not said, 'a computer without such a controller: not a word of a RAID')

    # internal-partitions
    db = ''.join(f'P: x\nN: {n}1\nE: SUBSYSTEM=block\nE: HADES_INTERNAL=1\nE: ID_FS_USAGE=filesystem\nE: DEVTYPE=partition\n'
                 f'E: ID_WWN=0x{n}\nE: ID_PART_ENTRY_UUID=p-{n}\nE: ID_FS_TYPE=ntfs\n\n' for n in ('sda', 'sdb')[:2 if raid else 1])
    db += 'P: x\nN: sda\nE: SUBSYSTEM=block\nE: HADES_INTERNAL=1\nE: ID_FS_USAGE=filesystem\nE: DEVTYPE=disk\nE: ID_WWN=0xsda\nE: ID_FS_TYPE=ext4\n\n'
    if raid:
        db += 'P: x\nN: sdb\nE: SUBSYSTEM=block\nE: HADES_INTERNAL=1\nE: ID_FS_USAGE=filesystem\nE: DEVTYPE=disk\nE: ID_WWN=0xsdb\nE: ID_FS_TYPE=ext4\n\n'
    write(f'{root}/db', db)
    write(f'{root}/udevadm', f'#!{BB} sh\n{BB} cat {root}/db\n')
    write(f'{root}/internal-disks', f'#!{BB} sh\necho on\n')
    for x in ('udevadm', 'internal-disks'):
        os.chmod(f'{root}/{x}', 0o755)
    p = moved(parts, f'{root}/parts', PATH=bin_, LIST=f'{root}/parts.conf', KMSG=f'{root}/kmsg', MOUNTS=f'{root}/mounts',
              CMDLINE=f'{root}/cmdline', MARK=f'{root}/mark', STATE=f'{root}/state', SYSBLOCK=f'{s}/class/block',
              UDEVADM=f'{root}/udevadm', INTERNAL_DISKS=f'{root}/internal-disks', RUNDIR=f'{root}/run')
    status, out = run(p, 'list')
    fields = {}
    for x in out.splitlines():
        if x.startswith('here '):
            f = dict(w.split('=', 1) for w in x.split(' ')[2:])
            fields[f['dev']] = (f['write'], f['raid'], f['size'])
    want = {'sda': ('yes', 'no', '1048576000'), 'sda1': ('yes', 'no', '524288000')}
    if raid:
        want.update({'sdb': ('no', 'yes', '1048576000'), 'sdb1': ('no', 'yes', '524288000')})
    check(status == 0 and fields == want, f'internal-partitions: write access can be given on a disk of its own, never on one of the RAID ({fields})')
    write(f'{root}/parts.conf', 'others shown\n' + ''.join(f'writable wwn=0x{n} serial= part={q} desc=x\n' for n in ('sda', 'sdb')
                                                          for q in ('p-' + n, 'whole')))
    answers = {}
    for n in ('sda', 'sda1', 'sdb', 'sdb1'):
        write(f'{root}/kmsg')
        env = {'DEVNAME': '/dev/' + n, 'DEVTYPE': 'disk' if len(n) == 3 else 'partition', 'ID_WWN': '0x' + n[:3],
               'ID_PART_ENTRY_UUID': '' if len(n) == 3 else 'p-' + n[:3], 'ID_FS_TYPE': 'ntfs'}
        answers[n] = run(p, 'decide', env=env)[1].strip(), 'RAID mode' in open(f'{root}/kmsg').read()
    ro = ('mount', True) if raid else ('write', False)
    check(answers == {'sda': ('write', False), 'sda1': ('write', False), 'sdb': ro, 'sdb1': ro},
          f'and a list that gives it (of a computer that was not in RAID mode) gets it read-only, and the log says why ({answers})')

    # the installer of the image: what it lists
    text = open(installer, encoding='utf-8').read()
    body = ''
    for name in ('get_device_unmount', 'hades_disk_held', 'hades_disk_read_only'):
        m = re.search(rf'^{name}\(\) \{{\n.*?^\}}\n', text, re.M | re.S)
        body += m.group(0) if m else ''
    disks = ('sda', 'sdb') if raid else ('sda',)
    write(f'{root}/parted', f'#!{BB} sh\nprintf "{"".join(f"BYT;\\n/dev/{d}:1048MB:scsi:512:512:gpt:X:;\\n" for d in disks)}"\n')
    os.chmod(f'{root}/parted', 0o755)
    os.symlink(f'{root}/parted', f'{bin_}/parted')
    write(f'{root}/list', f'PATH={bin_}\nLOGFILE={root}/install.log\n' + body.replace('/sys/', s + '/').replace('/proc/mounts', f'{root}/mounts') +
          'get_device_unmount\necho "$DEVICES"\n')
    _, out = run(f'{root}/list')
    log = open(f'{root}/install.log').read() if os.path.exists(f'{root}/install.log') else ''
    check(out.split() == ['/dev/sda'], f'the installer offers the disk of its own, and none of the RAID ({out.split()})')
    check(('/dev/sdb is not offered: it is read-only' in log) == raid, 'and its log says why')


# ---- the settings
class Dialog:
    calls = []
    answers = []

    def multiselect(self, heading, options, preselect=None):
        Dialog.calls.append(('multiselect', heading, list(options)))
        return Dialog.answers.pop(0) if Dialog.answers else None

    def yesno(self, heading, text, **kw):
        Dialog.calls.append(('yesno', heading, text))
        return False

    def ok(self, heading, text):
        Dialog.calls.append(('ok', heading, text))

    def textviewer(self, heading, text, *a):
        Dialog.calls.append(('textviewer', heading, text))


IDS = (33180, 33181, 33182)


def po(path):
    text = open(path, encoding='utf-8').read()
    return {int(m.group(1)): (m.group(2), m.group(3)) for m in
            re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M)}


def add_on():
    '''modules/system.py of the add-on, with stand-ins for Kodi.'''
    english = {n: v[0] for n, v in po(f'{ADDON}/resources/language/resource.language.en_gb/strings.po').items()}
    log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda *a: None, log_function=lambda *a, **k: (lambda f: f))
    xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                    DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)
    oe = types.SimpleNamespace(_=lambda n: english.get(n, f's{n}'), notify=lambda *a: None, read_setting=lambda *a: None,
                               write_setting=lambda *a: None, winOeMain=None,
                               xbmcm=types.SimpleNamespace(abortRequested=lambda: False))
    for name, mod in (('xbmc', types.SimpleNamespace(getLocalizedString=str, executebuiltin=lambda s: None, Monitor=object)),
                      ('xbmcgui', xbmcgui), ('log', log), ('oe', oe), ('hostname', types.SimpleNamespace()),
                      ('timezone', types.SimpleNamespace()), ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: None))):
        sys.modules[name] = mod
    os.environ.pop('CONFIG_CACHE', None)
    for p in (f'{ADDON}/resources/lib', f'{ADDON}/resources/lib/modules'):
        if p not in sys.path:
            sys.path.insert(0, p)
    import defaults  # noqa: F401
    return english, f'{ADDON}/resources/lib/modules/system.py'


def settings(english, source):
    m = types.ModuleType('system_here')
    m.__file__ = f'{ADDON}/resources/lib/modules/system.py'
    exec(compile(source, m.__file__, 'exec'), m.__dict__)
    s = m.system(None)
    s.INTERNAL_DISK_CHOICE = s.INTERNAL_PARTITIONS = BB   # (there; what it says is given here)
    first, parts, old = (english[n] for n in IDS)
    head = ['start shows', 'list none', 'others shown', 'this none loose']
    disk = 'here shown id=yes own=no kind=ata model=ST1000DM010 serial=S1234 place=8:0:0:0 dev=sdb size=1000204886016'
    raid = ['raid left other-size size=500107862016 model=Samsung%20SSD', 'raid left one-copy size=500107862016 model=100%25%20disk',
            'raid left mbr size=2000398934016 model=WDC', 'raid shown own size=1000204886016 model=ST1000DM010']

    def disks(lines):
        Dialog.calls.clear()
        s.internal_disk_choice = lambda command, data=None: (0, head + lines)
        s.choose_internal_disks()
        return [(c[0], c[2]) for c in Dialog.calls]

    want = '[CR][CR]'.join((first, parts % 'Samsung SSD (500 GB), 100% disk (500 GB)', old % 'WDC (2 TB)'))
    got = disks([disk] + raid)
    check([k for k, _ in got] == ['textviewer', 'multiselect'] and got[0][1] == want,
          'the settings say which disks are left alone and why, then list the others')
    check(len(got[1][1]) == 2 and 'ST1000DM010' in got[1][1][1], 'the ones that the kernel shows are in the list')
    got = disks([disk, raid[3]])
    check([k for k, _ in got] == ['textviewer', 'multiselect'] and got[0][1] == first, 'where none is left alone, only that they are read')
    got = disks(raid[:3])
    check([k for k, _ in got] == ['textviewer'], 'where every one is left alone, that is what is said, and not that none was found')
    check([k for k, _ in disks([disk])] == ['multiselect'] and disks([]) == [('ok', english[33154])],
          'a computer without such a controller: as before')

    # the partitions: nothing to show, and the second list
    def partitions(lines, answers):
        Dialog.calls.clear()
        Dialog.answers[:] = answers
        s.internal_partitions = lambda command, data=None: (0, ['start shows', 'list none', 'others shown'] + lines)
        s.choose_internal_partitions()
        return [(c[0], c[2]) for c in Dialog.calls]

    s.internal_disk_choice = lambda command, data=None: (0, head + raid[:3])
    check(partitions([], []) == [('textviewer', want)], 'no partition to show: why, where the disks are in the RAID')
    s.internal_disk_choice = lambda command, data=None: (0, head)
    check(partitions([], []) == [('ok', english[33139])], 'and as before where there is none')
    part = 'here shown id=yes wwn={0} serial= part={0} dev={0} size=1000 type=ntfs label=L{0} model=M short= number=1 write={1} raid={2}'
    own, theirs = part.format('sda1', 'yes', 'no'), part.format('sdb1', 'no', 'yes')
    got = partitions([own, theirs], [[0, 1, 2], None])
    check([k for k, _ in got] == ['multiselect', 'ok', 'multiselect'] and got[1][1] == first and len(got[2][1]) == 1 and 'Lsda1' in got[2][1][0],
          'write access is offered for the partition of the disk of its own, and it is said why not for the other')
    got = partitions([own, theirs], [[0, 1], None])
    check([k for k, _ in got] == ['multiselect', 'multiselect'], 'nothing is said where the other is not shown')
    got = partitions([own], [[0, 1], None])
    check([k for k, _ in got] == ['multiselect', 'multiselect'], 'nor on a computer without such a controller')


def languages():
    english = {}
    count = bad = 0
    paths = glob.glob(f'{ADDON}/resources/language/*/strings.po')
    for path in sorted(paths, key=lambda p: 'en_gb' not in p):
        lang = po(path)
        name = path.split('language.')[1].split('/')[0]
        if name == 'en_gb':
            english = {n: lang[n][0] for n in IDS}
            check(all(lang[n][1] == '' for n in IDS), 'en_gb: English in msgid')
            continue
        if 33167 not in lang or not lang[33167][1]:
            continue
        count += 1
        ok = all(n in lang and lang[n][0] == english[n] and lang[n][1] and lang[n][1] != english[n] and
                 re.findall('%.', lang[n][1]) == re.findall('%.', english[n]) for n in IDS)
        bad += not ok
        if not ok:
            print(f'      {name}')
    check(count >= 71 and not bad, f'the three texts are in every language that the settings of the internal disks are in ({count})')
    words = [w.lower() for n in IDS for w in english[n].split()]
    check(not any(w.strip('.,:') in ('error', 'warning', 'danger', 'damaged', 'fail', 'cannot') for w in words), 'and they scare nobody')


def kernel_words():
    '''The words and the line that the kernel writes, in its patch.'''
    text = open(KERNEL, encoding='utf-8').read()
    words = re.findall(r'^\+\t\[HADES_RAID_[A-Z_]+\] = \{ "([^"]*)",', text, re.M)
    check('mbr' in words and 'own' in words and len(words) >= 10 and all(re.fullmatch('[a-z-]+', w) for w in words),
          f'the words of the kernel are the ones that are read here ({" ".join(words)})')


# (what is broken, which program, the text, what is put in its place)
MUTATIONS = (
    ('the disks left alone are not said', 'choice', '$2 == "shown" ? "shown" : "left"', '"shown"'),
    ('no disk of the RAID is said', 'choice', 'ahci/*:*:*.*/hades_raid_disks', 'ahci/*:*:*.*/other_disks'),
    ('any line is taken for a disk', 'choice', 'NF < 4 || ($2 != "shown" && $2 != "hidden") || ', 'NF < 4 || '),
    ('write access is offered on the RAID', 'parts', '(tellable && !raid && ', '(tellable && '),
    ('write access is given on the RAID', 'parts', 'if (v == "writable" && on_raid(', 'if (v == "nothing" && on_raid('),
    ('a partition is looked for in the wrong place', 'parts', '(type == "partition" ? "/.." : "")', '""'),
    ('the installer offers a disk that is only read', 'installer', '    if hades_disk_read_only "$i"; then', '    if false; then'),
    ('every disk is taken for read-only', 'installer', '/ro 2>/dev/null)" = 1 ]', '/ro 2>/dev/null)" != 2 ]'),
    ('an old table is not told from a RAID', 'settings', "(old if d.get(2) == 'mbr' else parts)", '(parts)'),
    ('the ones that are shown are said to be left alone', 'settings', "            if d.get(1) != 'left':\n                continue\n", ''),
    ('it is not said that none is in the list because of the RAID', 'settings', '            if not raid:\n                xbmcDialog.ok(title, oe._(33154))',
     '            xbmcDialog.ok(title, oe._(33154))'),
    ('a computer without a RAID is told of one', 'settings', '        if not disks:\n            return None\n', ''),
    ('it is not said why write access is not offered', 'settings', "p.get('raid') == 'yes'", "p.get('raid') == 'never'"),
)


def everything(files, english, only=None):
    for raid in (True, False):
        if only in (None, 'choice', 'parts', 'installer'):
            root = os.path.join(WORK, 'raid' if raid else 'plain')
            shutil.rmtree(root, ignore_errors=True)
            os.makedirs(root)
            scripts(root, raid, files['choice'], files['parts'], files['installer'])
    if only in (None, 'settings'):
        settings(english, open(files['settings'], encoding='utf-8').read())


def main():
    global quiet, fails
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    english, system = add_on()
    files = {'choice': CHOICE, 'parts': PARTS, 'installer': INSTALLER, 'settings': system}
    kernel_words()
    languages()
    everything(files, english)
    for i, (what, which, a, b) in enumerate(MUTATIONS, 1):
        text = open(files[which], encoding='utf-8').read()
        if text.count(a) != 1:
            check(False, f'mutation D{i} does not apply ({text.count(a)} times): {what}')
            continue
        bad = os.path.join(WORK, f'mutation-{which}')
        write(bad, text.replace(a, b))
        quiet = True
        try:
            everything({**files, which: bad}, english, which)
            found = ''
        except Found as e:
            found = str(e)
        quiet = False
        check(bool(found), f'mutation D{i} ' + (f'caught: {what} -> {found[:90]}' if found else f'NOT CAUGHT: {what}'))
    shutil.rmtree(WORK, ignore_errors=True)
    print('ALL PASSED' if not fails else f'{fails} FAILED')
    sys.exit(1 if fails else 0)


sys.dont_write_bytecode = True
main()
