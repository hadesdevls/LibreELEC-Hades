#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The menu of the systems of this computer (projects/Generic/filesystem/usr/lib/libreelec/hades-systems-menu).

The script of the tree works here on a boot partition that is a folder: the grub.cfg that scripts/mkimage writes, the
theme of the tree and a file with the word of a GRUB that can start another system. What is looked at: that grub.cfg is
byte for byte the one of before once it is turned off, and never different by anything but the lines of the menu; that
no name of the firmware can be more than a name; which entry starts in each case (the script of the menus, run by bash
with the commands of GRUB as functions that say what they were asked); that a system that cannot start is not asked for
without end, whatever the clock says; the pictures; a failure at every single write;
and the other readers of grub.cfg: internal-disks, installer-bootmenus and an update in place (usr/share/bootloader/
update.sh and hades-menu-once, beside the script in its tree), run by the busybox of the image. The menus are given to
grub-script-check too, where there is one. No disk, no firmware: only the work folder.

usage: systems_menu_test.py <hades-systems-menu> <internal-disks> <installer-bootmenus> <busybox> <folder of the menus of
       today> <theme folder> <hades-picture> <work folder> [<grub-script-check>]
(<hades-picture>: a program that answers "menu ..." as the one of the image does)
"""
import hashlib
import importlib.machinery
import importlib.util
import multiprocessing
import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
SCRIPT, DISKS, BOOTMENUS, BUSYBOX, MENUS, THEME, PICTURE, WORK = [os.path.abspath(a) for a in sys.argv[1:9]]
CHECK = os.path.abspath(sys.argv[9]) if len(sys.argv) > 9 and sys.argv[9] else ''
GRUB_CFG = open(os.path.join(MENUS, 'EFI_BOOT_grub.cfg'), 'rb').read()
STORAGE = '0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d'
failed = 0


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1
    return ok


def flash(name, menu=GRUB_CFG, grub=b'bootentry unixtime', modes=('1280x800', '1920x1080')):
    """a boot partition; modes: the folders of the theme that it has"""
    root = os.path.join(WORK, name)
    shutil.rmtree(root, ignore_errors=True)
    boot = os.path.join(root, 'EFI', 'BOOT')
    os.makedirs(boot)
    open(os.path.join(boot, 'grub.cfg'), 'wb').write(menu)
    open(os.path.join(boot, 'bootx64.efi'), 'wb').write(b'MZ' + grub)
    for m in modes:
        os.makedirs(os.path.join(boot, 'hades', m))
        for f in ('theme.txt', 'systems.txt', 'systems-list.txt', 'systems-text.txt'):
            shutil.copy(os.path.join(THEME, m, f), os.path.join(boot, 'hades', m, f))
    return root


def all_of(root):
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            p = os.path.join(d, f)
            out[os.path.relpath(p, root)] = hashlib.sha256(open(p, 'rb').read()).hexdigest()
    return out


def run(script, root, *args, picture=PICTURE, python=('-I', '-B')):
    env = {'PATH': os.environ['PATH'], 'HADES_FLASH': root, 'HADES_MENU_PICTURE': picture}
    p = subprocess.run([sys.executable, *python, script, *args], capture_output=True, env=env, text=True)
    return p.returncode, p.stdout.split('\n')[:-1], p.stderr


def entry_sum(number):
    """the SHA-256 of a boot entry of these tests"""
    return hashlib.sha256(number.encode()).hexdigest()


def system(number, name):
    return '%s:%s=%s' % (number, entry_sum(number), name)


WINDOWS = ('--windows', '0000:' + entry_sum('0000'))
ON = ('on', '--storage', STORAGE, '--default', '0001', '--system', system('0001', 'SteamOS'))


def entry_names(menu):
    return re.findall(r"^menuentry '([^']*)' --class hades-system-(\d+) --id (\w+) \{$", menu, re.M)

SHELL = r'''
# the commands of GRUB that the menus use, as functions of bash
say() { printf '%s\n' "$*"; }
function set { eval "${1%%=*}=\"${1#*=}\""; }
function unset { builtin unset "$@"; }
function export { for v; do exported="$exported $v"; done; }
function search { hades_storage=hd1,gpt2; [ -n "$STORAGE_THERE" ]; }
function [ { case "$1" in
  -f) case "$2" in '(hd1,gpt2)/.hades-back') [[ -n $BACK ]] ;; *) [[ -f ${2/#$prefix/$HERE} ]] ;; esac ;;
  -e) [[ $2 == "$CLEAN" ]] ;;
  -n) [[ -n $2 ]] ;; -z) [[ -z $2 ]] ;; !) [[ ! -f ${3/#$prefix/$HERE} ]] ;;
  *) case "$2" in =) [[ $1 == "$3" ]] ;; !=) [[ $1 != "$3" ]] ;; -le) (( $1 <= $3 )) ;; -gt) (( $1 > $3 )) ;; esac ;; esac; }
function configfile { say "configfile ${1/#$prefix/PREFIX} menu=${hades_menu-} exported:$exported"; }
function source { say "theme.cfg"; theme=$THEME; gfxterm_mode=$MODE; quiet_start=1; }
function bootnext { say "bootnext $1"; [[ -z $REFUSES ]]; }
function bootentry { local e; for e in ${3:+$3:$2} $ENTRIES; do
  [[ " $ENTRIES " == *" $e "* && $e == *":$2" ]] && { eval "$1=${e%%:*}"; return 0; }; done; return 1; }
function unixtime { [[ -n $NOW ]] && eval "$1=$((NOW + ${2:-0}))"; }
# (an environment block, read and written as GRUB does: whole, in place, 1024 bytes)
function load_env { local f=${2/#$prefix/$HERE} l k; shift 2; [[ -f $f ]] || return 1
  while IFS= read -r l || [[ -n $l ]]; do for k; do [[ $l == "$k="* ]] && eval "$k=\${l#*=}"; done; done <"$f"; return 0; }
function save_env { local f=${2/#$prefix/$HERE} k l o=$'# GRUB Environment Block\n'; shift 2; [[ -f $f && -z $READONLY ]] || return 1
  while IFS= read -r l || [[ -n $l ]]; do [[ $l == '#'* || " $* " == *" ${l%%=*} "* ]] || o+="$l"$'\n'; done <"$f"
  for k; do o+="$k=${!k}"$'\n'; done; while (( ${#o} < 1024 )); do o+='#'; done; printf '%s' "$o" >"$f"; }
function reboot { say reboot; exit 0; }
function terminal_output { say "terminal $1"; }
function echo { say "echo $*"; }
function sleep { say "sleep $*"; [[ -z $ESC ]]; }
function linux { say "linux $*"; }
prefix='(hd1,gpt1)/EFI/BOOT' root=hd1,gpt1 exported=
'''


def as_shell(menu):
    """a menu of GRUB for bash: its entries as functions"""
    n = 0
    out = []
    for l in menu.split('\n'):
        if l.startswith('menuentry '):
            out.append('entry%d() {' % n)
            n += 1
        else:
            out.append(l)
    return '\n'.join(out)


def grub(menu, root, after, **env):
    """what a menu does, run by bash; after: what is run once it was read"""
    p = subprocess.run(['/bin/bash', '--norc', '-c', SHELL + as_shell(menu) + '\n' + after], capture_output=True, text=True,
                       env={'PATH': '/nonexistent', 'HERE': os.path.join(root, 'EFI', 'BOOT'), 'STORAGE_THERE': 'y', 'NOW': '1000000',
                            'ENTRIES': ' '.join('%s:%s' % (n, entry_sum(n)) for n in ('0000', '0001')), 'LC_ALL': 'C', **env})
    return p.stdout.split('\n')[:-1] + (['STDERR ' + p.stderr] if p.stderr else [])


GAVE = {'': 'asked', 'back': 'CAME BACK', 'clock': 'THE CLOCK', 'note': 'NO NOTE'}


def starts(text, root, clock, **env):
    """the default entry started by itself at each time of the clock, one after another: "asked" where GRUB asked the
    firmware for the other system, else why LibreELEC Hades started"""
    out = []
    for now in clock:
        got = grub(text, root, 'entry1', **{'chosen_by': 'timeout', 'NOW': '' if now is None else str(now), **env})
        said = [l for l in got if l.startswith('echo SteamOS ')]
        if got == ['bootnext 0001', 'reboot']:
            out.append('asked')
        elif len(said) == 1 and got[-3:] == ['echo LibreELEC Hades starts in 10 seconds. Press Esc for the menu.', 'sleep --interruptible 10',
                                             'configfile PREFIX/grub.cfg menu=run exported: hades_menu'] and not any('bootnext' in l for l in got):
            out.append(next((w for w, s in (('CAME BACK', 'came back here twice'), ('THE CLOCK', 'the clock of this PC'),
                                            ('NO NOTE', 'could not write it down')) if s in said[0]), said[0]))
        else:
            out.append(repr(got))
    return out


def no_endless_round(text, root, ok):
    """what the entry that starts by itself does when the computer keeps coming back to the menu"""
    note = f'{root}/EFI/BOOT/hades-systems/tries'
    fresh = open(note, 'rb').read() if os.path.exists(note) else b''
    ok(len(fresh) == 1024 and fresh.startswith(b'# GRUB Environment Block\n') and not fresh[25:].strip(b'#'), 'the note of GRUB: an empty environment block of 1024 bytes')

    def anew():
        if fresh:
            open(note, 'wb').write(fresh)

    def noted(name):
        return re.findall(b'(?m)^%s=(.*)$' % name.encode(), open(note, 'rb').read())

    t = 1800000000
    for what, clock, want in (
            ('a loader that never starts, a round every 20 s: two rounds, and LibreELEC Hades', [t, t + 20, t + 40], ['asked', 'asked', 'CAME BACK']),
            ('and again within the ten minutes', [t, t + 20, t + 40, t + 300], ['asked', 'asked', 'CAME BACK', 'CAME BACK']),
            ('after them, it is tried again', [t, t + 20, t + 40, t + 621, t + 641, t + 661], ['asked', 'asked', 'CAME BACK', 'asked', 'asked', 'CAME BACK']),
            ('rounds of nine minutes', [t, t + 540, t + 1080], ['asked', 'asked', 'CAME BACK']),
            ('a system that updates itself restarts once, on its own', [t, t + 240], ['asked', 'asked']),
            ('a start a day', [t + 86400 * d for d in range(5)], ['asked'] * 5),
            ('starts a quarter of an hour apart', [t + 900 * d for d in range(5)], ['asked'] * 5),
            ('Windows sets the clock five hours back, once', [t, t - 18000, t - 17980, t - 17960], ['asked', 'asked', 'asked', 'CAME BACK']),
            ('another system sets it two hours on, once', [t, t + 7200, t + 7220, t + 7240], ['asked', 'asked', 'asked', 'CAME BACK']),
            ('a clock that begins anew without power, at each start: eight times, then a word, and on', [946684810 + d % 2 for d in range(11)],
             ['asked'] * 9 + ['THE CLOCK', 'asked']),
            ('a clock that stands still', [t] * 10, ['asked'] * 9 + ['THE CLOCK']),
            ('a clock that goes back an hour at each round', [t - 3600 * d for d in range(10)], ['asked'] * 9 + ['THE CLOCK']),
            ('no clock', [None] * 3, ['NO NOTE'] * 3)):
        anew()
        got = starts(text, root, clock)
        ok(got == want, f'{what} ({", ".join(got)[:150]})')
    anew()
    ok(starts(text, root, [t, t + 20], READONLY='y') == ['NO NOTE'] * 2, 'a drive that cannot be written: nothing is started by itself')
    os.rename(note, note + '.away')
    ok(starts(text, root, [t, t + 20]) == ['NO NOTE'] * 2, 'nor without the file of the note')
    os.rename(note + '.away', note)
    starts(text, root, [t, t + 20, t + 40])
    gave = noted('hades_gave') if fresh else []
    chosen = grub(text, root, 'entry1', chosen_by='person', NOW=str(t + 45))
    ok(gave == [b'back'] and chosen == ['bootnext 0001', 'reboot'] and noted('hades_gave') == [b''] and
       starts(text, root, [t + 60, t + 80, t + 100]) == ['asked', 'asked', 'CAME BACK'], 'chosen with a key, it is asked for, and the count begins anew')
    anew()
    got = [grub(text, root, 'entry1', chosen_by='person', NOW=str(t + 20 * d), READONLY='y' if d == 3 else '') for d in range(5)]
    ok(got == [['bootnext 0001', 'reboot']] * 5, 'and as many times as a person wants, also where nothing can be noted')
    anew()
    ok(starts(text, root, [t, t + 20, t + 40], chosen_by='') == ['asked', 'asked', 'CAME BACK'], 'without a word of who chose, nobody did')
    anew()


def script_check(path, what):
    if not CHECK:
        return True
    p = subprocess.run([CHECK, path], capture_output=True, text=True)
    return say(p.returncode == 0, f'grub-script-check takes {what}' + ('' if p.returncode == 0 else ': ' + p.stderr[:200]))


def everything(script, quiet=False):
    """every check on a script; the names of the ones that failed (for the mutations)"""
    bad = []

    def ok(good, what):
        if not good:
            bad.append(what)
        if not quiet:
            say(good, what)
        return good

    # nothing is touched where it was never turned on
    f = flash('off')
    was = all_of(f)
    r = run(script, f, 'off')
    ok(r[0] == 0 and r[1] == ['systems=off'] and all_of(f) == was, 'off, where it never was on: not a byte changes')
    r = run(script, f, 'status')
    ok(r[:2] == (0, ['text=off', 'grub=yes', 'systems=off']) and all_of(f) == was, 'status says that it is off, and writes nothing')

    # on, twice, and off
    r = run(script, f, *ON)
    now = all_of(f)
    menu = open(f'{f}/EFI/BOOT/grub.cfg', 'rb').read()
    head, _, rest = menu.partition(b'# hades-systems-begin\n')
    ok(r[0] == 0 and r[1][-1:] == ['systems=on'] and head + rest.partition(b'# hades-systems-end\n')[2] == GRUB_CFG and
       rest.partition(b'# hades-systems-end\n')[2].startswith(b'menuentry "Run"'),
       'on: grub.cfg is the one of before with one block of lines, before its first entry')
    ok(sorted(k for k in now if now[k] != was.get(k)) == sorted(k for k in now if k not in was or k == 'EFI/BOOT/grub.cfg') and
       set(was) <= set(now) and all(k.startswith('EFI/BOOT/hades-systems/') for k in now if k not in was),
       'on: nothing else changes, and what is new is in its own folder')
    r = run(script, f, 'status')
    ok(r[1] == ['text=off', 'grub=yes', 'default=0001', 'system=0001|SteamOS', 'systems=on'], 'status says what is on')
    run(script, f, *ON)
    ok(all_of(f) == now, 'on again: the same files, byte for byte')
    r = run(script, f, 'on', '--storage', STORAGE, '--default', 'hades', *WINDOWS, '--mark', '00ff')
    ok(r[0] == 0 and run(script, f, 'status')[1][2:] == ['default=hades', 'system=0000|Windows', 'mark=00ff', 'systems=on'] and
       not [n for n in os.listdir(f'{f}/EFI/BOOT') if n.endswith(('.new', '.old'))], 'on with others: only the new ones, and no leftovers')
    note = f'{f}/EFI/BOOT/hades-systems/tries'
    fresh = open(note, 'rb').read()
    open(note, 'wb').write(fresh.replace(b'#' * 14, b'hades_times=x\n', 1))
    now = all_of(f)
    r = run(script, f, 'forget')
    ok(r[:2] == (0, ['tries=0']) and open(note, 'rb').read() == fresh and {k for k, v in all_of(f).items() if v != now.get(k)} == {'EFI/BOOT/hades-systems/tries'},
       'forget: the note of GRUB is empty again, and nothing else changes')
    r = run(script, f, 'off')
    ok(r[0] == 0 and all_of(f) == was, 'off: every file is the one of before, byte for byte')
    r = run(script, f, 'forget')
    ok(r[0] == 0 and all_of(f) == was, 'forget, where it is off: not a byte changes')

    # a menu whose lines end as those of Windows
    crlf = GRUB_CFG.replace(b'\n', b'\r\n')
    f = flash('crlf', crlf)
    was = all_of(f)
    r = run(script, f, *ON)
    m = open(f'{f}/EFI/BOOT/grub.cfg', 'rb').read()
    ok(r[0] == 0 and m.count(b'\n') == m.count(b'\r\n') and run(script, f, 'off')[0] == 0 and all_of(f) == was,
       'a grub.cfg with the line ends of Windows keeps them, on and off')

    # what it does not touch
    for name, text, word in (
            ('a menu that is not of Hades', GRUB_CFG.replace(b'# hades-features:', b'# something:'), 'menu'),
            ('a menu with a NUL byte', GRUB_CFG + b'\0\n', 'menu'),
            ('a menu cut short', GRUB_CFG[:-1], 'menu'),
            ('a menu without entries', GRUB_CFG[:GRUB_CFG.index(b'menuentry')], 'menu'),
            ('a menu whose lines end in two ways', GRUB_CFG.replace(b'\n', b'\r\n', 3), 'menu'),
            ('a block that another one wrote', GRUB_CFG.replace(b'menuentry "Run" ', b'# hades-systems-begin\nset timeout=0\n# hades-systems-end\nmenuentry "Run" '), 'block'),
            ('a block that does not end', GRUB_CFG.replace(b'menuentry "Run" ', b'# hades-systems-begin\nmenuentry "Run" '), 'block')):
        f = flash('strange', text)
        was = all_of(f)
        r = run(script, f, *ON)
        ok(r[0] == 1 and r[1][-1:] == ['error=' + word] and all_of(f) == was, name + ': left as it is, and said')
    f = flash('oldgrub', grub=b'an older GRUB')
    was = all_of(f)
    r = run(script, f, *ON)
    ok(r[0] == 1 and r[1][-1:] == ['error=grub'] and all_of(f) == was, 'a GRUB that cannot start another system: left as it is, and said')
    f = flash('args')
    was = all_of(f)
    for bad_args in (('on',), ON[:3], ON[:-2], (*ON, '--system', system('0001', 'Again')), (*ON, '--windows', '0001:' + entry_sum('0001')),
                     ('on', '--storage', 'x; reboot', *ON[3:]), (*ON[:4], '00g1', *ON[5:]), (*ON[:6], '0001=SteamOS'),
                     (*ON[:6], '0001:%s=SteamOS' % ('g' * 64)), (*ON, '--windows', '0000'), (*ON, '--mark', 'a; reboot'),
                     (*ON[:5], *sum((['--system', system('%04X' % n, 'S%d' % n)] for n in range(1, 10)), [])), ('text', 'maybe'), ()):
        r = run(script, f, *bad_args)
        if not ok(r[0] == 2 and r[1][-1:] == ['error=usage'] and all_of(f) == was, 'refused: ' + ' '.join(bad_args)[:70]):
            break
    r = run(script, f, *ON[:4], '0007', *ON[5:])
    ok(r[0] == 1 and r[1][-1:] == ['error=default'] and all_of(f) == was, 'a system by default that is not in the menu: refused, and nothing changes')

    # names that another system wrote
    evil = [("0001", "Steam'OS\nreboot"), ("0002", "$(reboot) ${prefix}"), ("0003", "\"; halt #"), ("0004", "a}\nmenuentry"),
            ("0005", "Ubuntu 26.04 LTS (rescue)"), ("0006", "???"), ("0007", "x" * 90), ("0008", "SteamOS")]
    f = flash('names')
    r = run(script, f, *ON[:5], *sum((['--system', system(n, t)] for n, t in evil), []), *WINDOWS)
    path = f'{f}/EFI/BOOT/hades-systems/menu.cfg'
    text = open(path, encoding='ascii', errors='replace').read() if os.path.exists(path) else ''
    names = entry_names(text)
    ok(r[0] == 0 and text.count('\nmenuentry ') == len(names) == 11 and
       all(re.fullmatch('[A-Za-z0-9 ._()-]{1,40}', n) for n, _, _ in names) and
       [n for n, _, _ in names][:9] == ['LibreELEC Hades', 'Steam OS reboot', '(reboot) prefix', 'halt', 'a menuentry',
                                        'Ubuntu 26.04 LTS (rescue)', 'Other system 0006', 'x' * 40, 'SteamOS'] and
       [i for _, _, i in names] == ['hades'] + ['boot000%d' % n for n in range(1, 9)] + ['boot0000', 'more'],
       'names of the firmware with quotes, orders, line ends and nothing: only names are left (%s)' % [n for n, _, _ in names][1:5])
    allowed = re.compile(r'''menuentry '[A-Za-z0-9 ._()-]{1,40}' --class hades-system-[0-9]+ --id [a-z0-9]+ \{|\}|fi|if \[ -n "\$\{hades_boot[0-9]\}" \]; then|'''
                         r'''\thades_other "\$\{hades_boot[0-9]\}" "[A-Za-z0-9 ._()-]{1,40}"|'''
                         r'''\tset hades_menu="(run|all)"|\texport hades_menu|\tconfigfile "\$\{prefix\}/grub\.cfg"''')
    ok(bool(names) and all(allowed.fullmatch(l) for l in text[text.index('\nmenuentry ') + 1:].split('\n')[:-1]),
       'the entries have no line but the ones that this system knows')
    ok('/systems-list.txt"' in text, 'more than four entries: one line for each')
    if not quiet:
        script_check(path, 'a menu with those names')

    # which entry starts, by the script itself
    f = flash('go')
    run(script, f, *ON, *WINDOWS)
    base = open(f'{f}/EFI/BOOT/grub.cfg', encoding='latin-1').read()
    text = open(f'{f}/EFI/BOOT/hades-systems/menu.cfg', encoding='ascii').read() if os.path.exists(f'{f}/EFI/BOOT/hades-systems/menu.cfg') else ''
    if not quiet:
        script_check(f'{f}/EFI/BOOT/grub.cfg', 'grub.cfg with the block')
        script_check(f'{f}/EFI/BOOT/hades-systems/menu.cfg', 'the menu of the systems')
    T = {'THEME': 'x/theme.txt', 'MODE': '1280x800'}
    open(f'{f}/EFI/BOOT/hades/theme.cfg', 'w').close()
    shown = 'configfile PREFIX/hades-systems/menu.cfg menu= exported: timeout theme gfxterm_mode quiet_start start_picture start_picture_mode'
    tail = 'say "timeout=${timeout-none} default=$default"'
    ok(grub(base, f, tail, **T) == ['theme.cfg', shown, 'timeout=05 default=Run'],
       'grub.cfg shows the menu of the systems, and after Esc its own, with its own wait and default')
    ok(grub(base, f, tail, **T, hades_menu='run') == ['theme.cfg', 'timeout=0 default=Run'], '"LibreELEC Hades": the default entry of grub.cfg at once')
    ok(grub(base, f, tail, **T, hades_menu='all') == ['theme.cfg', 'timeout=none default=Run'], '"More options": the entries of grub.cfg, without a countdown')
    ok(grub(base, f, tail, **T, timeout_style='hidden') == ['theme.cfg', 'timeout=05 default=Run'], 'the start that follows an update does not stop at the menu')
    chosen = base.replace('set default="Run"', 'set default="Run (internal disks read-only)"')
    ok(grub(chosen, f, tail, **T, hades_menu='run')[-1:] == ['timeout=0 default=Run (internal disks read-only)'],
       'the entry that a setting made the default is the one that "LibreELEC Hades" starts')
    os.rename(f'{f}/EFI/BOOT/hades-systems', f'{f}/away')
    ok(grub(base, f, tail, **T) == ['theme.cfg', 'timeout=05 default=Run'], 'without the file of the menu: the start menu that there always was')
    os.rename(f'{f}/away', f'{f}/EFI/BOOT/hades-systems')
    G = {'theme': 'x/theme.txt', 'gfxterm_mode': '1280x800', 'timeout': '05'}
    ask = flash('manual')
    run(script, ask, *('ask' if x == '0001' else x for x in ON), *WINDOWS)
    path = f'{ask}/EFI/BOOT/hades-systems/menu.cfg'
    manual = open(path, encoding='ascii').read() if os.path.exists(path) else ''
    if not quiet and manual:
        script_check(path, 'the menu without a countdown')
    wait = ['timeout=none default=hades']
    ok(grub(manual, ask, tail, **G) == wait and grub(manual, ask, tail, timeout='01') == wait,
       'wait for a choice, with pictures or as text')
    ok(grub(manual, ask, tail, **G, ENTRIES='') == ['timeout=05 default=hades'],
       'nothing else to start: no indefinite wait')
    ok(grub(manual, ask, 'entry1', **G, chosen_by='person') == ['bootnext 0001', 'reboot'],
       'a person can still choose SteamOS without a countdown')
    ok([grub(manual, ask, tail, **G, BACK=b) for b in ('y', 'y', '')] ==
       [['timeout=0 default=hades'], wait, wait], 'a requested return skips the manual menu only once')
    ok(grub(manual, ask, tail, **G, BACK='y', READONLY='y') == wait,
       'never skip an unrecorded return in the manual menu')
    end = 'say "timeout=$timeout default=$default theme=${theme-none} icondir=${icondir-none}"'
    drawn = 'theme=(hd1,gpt1)/EFI/BOOT/hades/1280x800/systems.txt icondir=(hd1,gpt1)/EFI/BOOT/hades-systems/1280x800'
    ok(grub(text, f, end, **G) == ['timeout=05 default=boot0001 ' + drawn], 'the menu of the systems: the wait of grub.cfg, the chosen default, its theme and its pictures')
    here = 'say "default=$default"; for e in 0 1 2 3; do declare -F entry$e >/dev/null && say "entry$e"; done'
    there = {n: '%s:%s' % (n, entry_sum(n)) for n in ('0000', '0001')}
    whole = ['default=boot0001', 'entry0', 'entry1', 'entry2', 'entry3']
    ok(grub(text, f, here, **G) == whole, 'the systems that the firmware has, between LibreELEC Hades and More options')
    ok(grub(text, f, here, **G, ENTRIES=there['0000']) == ['default=hades', 'entry0', 'entry2', 'entry3'],
       'the system by default has no entry any more: it is not in the menu, and LibreELEC Hades is the default')
    ok(grub(text, f, here, **G, ENTRIES='0000:%s 0001:%s' % (entry_sum('0000'), entry_sum('changed'))) == ['default=hades', 'entry0', 'entry2', 'entry3'],
       'nor with an entry that is not as it was')
    ok(grub(text, f, here, **G, ENTRIES=there['0001']) == ['default=boot0001', 'entry0', 'entry1', 'entry3'], 'another system that is gone leaves the rest')
    ok(grub(text, f, here, **G, ENTRIES='') == ['default=hades'] and grub(text, f, here, **G, ENTRIES='0001:' + entry_sum('of another computer')) == ['default=hades'],
       'none of them, as in another computer: no entry at all, so GRUB goes on with the start menu')
    ok(grub(text, f, 'entry1', **G, ENTRIES='0007:%s' % entry_sum('0001'), chosen_by='person') == ['bootnext 0007', 'reboot'],
       'an entry that the firmware gave another number is asked for under that number')
    ok([grub(text, f, 'say "default=$default timeout=$timeout"', **G, CLEAN='/' + n) for n in ('clean-start', 'clean-start.txt', 'clean-start.txt.txt', 'clean')] ==
       [['default=hades timeout=05']] * 3 + [['default=boot0001 timeout=05']], 'a clean start was asked for from another computer: LibreELEC Hades is the default')
    ok(grub(text, f, end, **G, BACK='y') == ['timeout=0 default=hades ' + drawn], 'a restart that LibreELEC Hades asked for comes back to it at once')
    ok([grub(text, f, end, **G, BACK=b) for b in ('y', 'y', '', 'y')] ==
       [['timeout=05 default=hades ' + drawn]] * 2 + [['timeout=05 default=boot0001 ' + drawn], ['timeout=0 default=hades ' + drawn]],
       'the file is still there, as it did not start: the menu waits, and another restart of LibreELEC Hades is one again')
    run(script, f, 'forget')
    ok(grub(text, f, end, **G, BACK='y', READONLY='y') == ['timeout=05 default=hades ' + drawn], 'where that cannot be noted, the menu waits')
    ok(grub(text, f, end, **G, BACK='y', STORAGE_THERE='') == ['timeout=05 default=boot0001 ' + drawn], 'without its storage there is no such restart')
    ok(grub(text, f, end, **{**G, 'gfxterm_mode': '640x480'}) ==
       ['timeout=05 default=boot0001 theme=(hd1,gpt1)/EFI/BOOT/hades/640x480/systems-text.txt icondir=none'], 'a screen without pictures: the names written by GRUB')
    spanish = f'{f}/EFI/BOOT/hades-lang/1280x800'
    os.makedirs(spanish)
    open(f'{spanish}/systems.txt', 'w').close()
    ok(grub(text, f, end, **G) == ['timeout=05 default=boot0001 ' + drawn], 'a language that is not whole on the disk is not used')
    open(f'{f}/EFI/BOOT/hades-lang/ready', 'w').close()
    ok(grub(text, f, end, **G) == ['timeout=05 default=boot0001 ' + drawn.replace('/hades/', '/hades-lang/')],
       'its heading in the language of the start menu')
    ok(grub(text, f, end, **{**G, 'gfxterm_mode': '640x480'}) ==
       ['timeout=05 default=boot0001 theme=(hd1,gpt1)/EFI/BOOT/hades/640x480/systems-text.txt icondir=none'], 'and in English on a screen that it has not')
    shutil.rmtree(f'{f}/EFI/BOOT/hades-lang')
    ok(grub(text, f, end, timeout='05') == ['timeout=05 default=boot0001 theme=none icondir=none'], 'the text menu stays the text menu')
    G['chosen_by'] = 'person'
    ok(grub(text, f, 'entry1', **G) == ['bootnext 0001', 'reboot'], 'another system: its entry of the firmware for the next start, and a restart')
    refused = ['bootnext 0001', 'terminal console', 'echo This PC did not accept the choice. Nothing was changed.',
               'echo LibreELEC Hades starts in 30 seconds. Press Esc for the menu.', 'sleep --interruptible 30']
    ok(grub(text, f, 'entry1', **G, REFUSES='y', ESC='y') == refused, 'refused by the firmware: said, and Esc goes back to the menu')
    ok(grub(text, f, 'entry1', **G, REFUSES='y') == refused + ['configfile PREFIX/grub.cfg menu=run exported: hades_menu'],
       'refused by the firmware and nobody there: LibreELEC Hades starts')
    ok(grub(text, f, 'entry0', **G) == ['configfile PREFIX/grub.cfg menu=run exported: hades_menu'] and
       grub(text, f, 'entry3', **G) == ['configfile PREFIX/grub.cfg menu=all exported: hades_menu'], 'LibreELEC Hades and More options: grub.cfg, each its way')
    ok('chainloader' not in text + base and 'BootOrder' not in text + base, 'no loader of another system is started from here')
    run(script, f, 'forget')
    no_endless_round(text, f, ok)

    # the pictures
    from PIL import Image
    f = flash('pictures', modes=sorted(m for m in os.listdir(THEME) if re.fullmatch('[0-9]+x[0-9]+', m)) if not quiet else ('1280x800',))
    r = run(script, f, *ON)
    at = f'{f}/EFI/BOOT/hades-systems'
    modes = sorted(m for m in (os.listdir(at) if os.path.isdir(at) else []) if os.path.isdir(f'{at}/{m}'))
    good = 0

    def whole(picture):
        raw = picture.tobytes()
        return [raw[i + k] for i in range(0, len(raw), 4) if raw[i + 3] == 255 for k in range(3)]

    for m in modes:
        theme = open(os.path.join(THEME, m, 'systems.txt')).read()
        size = tuple(int(re.search(r'^  icon_%s = (\d+)$' % k, theme, re.M).group(1)) for k in ('width', 'height'))
        light, dark = (Image.open(f'{at}/{m}/hades-system-1{t}.png') for t in ('', '-on'))
        a, b = light.split(), dark.split()
        good += (light.size == dark.size == size and light.mode == dark.mode == 'RGBA' and a[3].getextrema() == b[3].getextrema() == (0, 255) and
                 # (the letters: light on the background, dark on the plate, where they are whole)
                 min(whole(light)) > 150 and
                 max(whole(dark)) < 100 and
                 a[3].getbbox()[2] < size[0] and a[3].getbbox()[1] > 0 and os.path.exists(f'{at}/{m}/drawn') and
                 len(os.listdir(f'{at}/{m}')) == 7)
    ok(modes and good == len(modes) == (1 if quiet else 16), f'the names are drawn for {good} of {len(modes)} screens, light and dark, in the size of their row')
    def names(f):
        return [open(f'{f}/EFI/BOOT/hades-systems/1280x800/hades-system-{n}.png', 'rb').read() for n in (0, 1)]
    english = names(f)
    f = flash('spanish')
    run(script, f, *ON, '--lang', 'es_es')
    ok(os.path.exists(f'{f}/EFI/BOOT/hades-systems/1280x800/drawn') and all(a != b for a, b in zip(english, names(f))),
       'what is said under each name is in the language given')
    f = flash('nofont')
    r = run(script, f, *ON, picture='/nonexistent')
    ok(r[0] == 0 and r[1] == ['drawn=0', 'systems=on'] and sorted(os.listdir(f'{f}/EFI/BOOT/hades-systems')) == ['menu.cfg', 'tries'],
       'without that program the menu is there all the same, and GRUB writes the names')

    # the text-only menu
    f = flash('text')
    was = all_of(f)
    r = run(script, f, 'text', 'on')
    there = os.path.exists(f'{f}/hades-text') and run(script, f, 'status')[1][0] == 'text=on'
    r2 = run(script, f, 'text', 'off')
    ok(r[:2] == (0, ['text=on']) and there and r2[:2] == (0, ['text=off']) and all_of(f) == was, 'text only: one file, and off takes it away')

    # a failure at every step that writes, renames or removes
    bad += cuts(script, ok)

    # what else reads grub.cfg
    f = flash('readers')
    run(script, f, *ON)
    ok(readers(f'{f}/EFI/BOOT/grub.cfg', ok), 'internal-disks and installer-bootmenus know the lines')
    return bad


def cuts(script, ok):
    """the script in this process, with a failure (no room left) at the n-th call that changes the disk, for every n: what
    a start finds then is the start menu that there always was, or the menu of the systems whole; and "off" leaves the
    boot partition of before"""
    steps = {}
    for way, args in (('on', list(ON)), ('change', list(ON[:4]) + ['hades', *ON[5:]]), ('off', ['off'])):
        n = 0
        while True:
            f = flash('cut')
            before = all_of(f)
            if way != 'on':
                run(script, f, *ON)
            os.environ['HADES_FLASH'], os.environ['HADES_MENU_PICTURE'] = f, '/nonexistent'
            loader = importlib.machinery.SourceFileLoader('hsm', script)
            m = importlib.util.module_from_spec(importlib.util.spec_from_loader('hsm', loader))
            loader.exec_module(m)
            left = [n]

            def wrap(call):
                def go(*a, **k):
                    if a and isinstance(a[0], str) and not a[0].startswith(f):
                        return call(*a, **k)
                    left[0] -= 1
                    if left[0] == -1:
                        raise OSError(28, 'No space left on device')
                    return call(*a, **k)
                return go

            real = {k: getattr(os, k) for k in ('replace', 'rename', 'remove', 'makedirs')}
            real_write = m.write
            for k, v in real.items():
                setattr(os, k, wrap(v))
            m.write = wrap(real_write)
            out, err = sys.stdout, sys.stderr
            sys.stdout = sys.stderr = open(os.devnull, 'w')
            try:
                code = m.main(args)
            finally:
                sys.stdout, sys.stderr = out, err
                for k, v in real.items():
                    setattr(os, k, v)
            if left[0] >= 0:
                break
            menu = open(f'{f}/EFI/BOOT/grub.cfg', 'rb').read()
            path = f'{f}/EFI/BOOT/hades-systems/menu.cfg'
            whole = not os.path.exists(path) or open(path, 'rb').read().endswith(b'}\nfi\n')
            block = b'# hades-systems-begin' in menu
            if not (code == 1 and whole and (menu == GRUB_CFG or block and m.without_block(menu) == GRUB_CFG)):
                ok(False, f'{way}, a failure at step {n + 1}: grub.cfg or the menu is not whole')
                return ['cuts']
            if way == 'on' and all_of(f) != before:
                ok(False, f'on, a failure at step {n + 1}: something is left behind ({sorted(set(all_of(f)) ^ set(before))[:3]})')
                return ['cuts']
            if run(script, f, 'off')[0] != 0 or all_of(f) != before:
                ok(False, f'{way}, a failure at step {n + 1}: "off" does not give the boot partition of before back')
                return ['cuts']
            n += 1
        steps[way] = n
    return [] if ok(min(steps.values()) >= 2 and steps['on'] >= 6, f'a failure at each write: on {steps["on"]}, change {steps["change"]}, off {steps["off"]}') else ['cuts']


def readers(menu, ok):
    """internal-disks (its reader, the awk of MENU) and installer-bootmenus on grub.cfg with the lines and without"""
    text = open(DISKS, encoding='utf-8').read()
    awk = re.search(r"^MENU='\n(.*?)^'$", text, re.M | re.S).group(1)

    def kind(data):
        p = subprocess.run([BUSYBOX, 'awk', '-v', 'kind=grub', '-v', 'hide=Run', '-v', 'show=Run (internal disks read-only)',
                            '-v', 'mode=grub_portable', awk], input=data, capture_output=True)
        return p.stdout.decode().strip()

    data = open(menu, 'rb').read()
    good = ok(kind(GRUB_CFG) == 'off' == kind(data), f'internal-disks reads the menu with the lines as without them ({kind(data)})')
    on = data.replace(b'set default="Run"', b'set default="Run (internal disks read-only)"')
    good &= ok(kind(on) == 'on', 'and with the setting of the internal disks on')
    lines = data.split(b'\n')
    a, b = lines.index(b'# hades-systems-begin'), lines.index(b'# hades-systems-end')
    wrong = []
    for i in range(a + 1, b + 1):
        for other in (lines[:i] + lines[i + 1:], lines[:i] + [lines[i] + b' '] + lines[i + 1:]):
            if not kind(b'\n'.join(other)).startswith('unknown'):
                wrong.append(lines[i])
    good &= ok(not wrong, f'one of its {b - a + 1} lines changed or missing: not a menu that internal-disks knows {wrong[:2]}')
    twice = lines[:b + 1] + lines[a:]
    late = lines[:a] + lines[b + 1:-1] + lines[a:b + 1] + [b'']
    good &= ok(kind(b'\n'.join(twice)).startswith('unknown') and kind(b'\n'.join(late)).startswith('unknown'), 'nor with the lines twice, or after the entries')
    plain = os.path.join(WORK, 'plain.cfg')
    open(plain, 'wb').write(GRUB_CFG)
    out = [subprocess.run([BUSYBOX, 'sh', BOOTMENUS, 'grub', p], capture_output=True) for p in (plain, menu)]
    good &= ok(out[0].returncode == out[1].returncode == 0 and out[0].stdout == out[1].stdout != b'',
               'installer-bootmenus makes the same menu for a new disk with the lines and without')
    return good


def updated(ok, wrong=()):
    """an update in place with the menu on: what it writes, the start that follows it, and what is left after that one;
    wrong: a line of one of its two scripts, and what is in its place"""
    f = flash('update')
    open(f'{f}/EFI/BOOT/hades/theme.cfg', 'w').close()
    run(SCRIPT, f, *ON, *WINDOWS)
    before, menu = all_of(f), f'{f}/EFI/BOOT/grub.cfg'
    old = open(menu, encoding='latin-1').read()
    beside = os.path.dirname(SCRIPT)
    work = os.path.join(WORK, 'update-work')
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(f'{work}/system/etc')
    open(f'{work}/none', 'w').close()

    def sh(path, *constants):
        text = open(path, encoding='utf-8').read()
        for name, value in constants:
            text, n = re.subn(r'(?m)^%s=.*$' % name, lambda _: f'{name}={value}', text)
            assert n == 1, name
        text = text.replace(*wrong) if wrong and wrong[0] in text else text
        p = subprocess.run([BUSYBOX, 'sh', '-c', text], capture_output=True, text=True,
                           env={'PATH': f'{work}/bin', 'BOOT_ROOT': f, 'SYSTEM_ROOT': f'{work}/system', 'HADES_MENU_TMP': work})
        return p.returncode == 0 and not p.stderr

    os.makedirs(f'{work}/bin')
    for applet in subprocess.run([BUSYBOX, '--list'], capture_output=True, text=True).stdout.split():
        os.symlink(BUSYBOX, f'{work}/bin/{applet}')
    none = f'{work}/none'
    went = sh(os.path.join(beside, '../../share/bootloader/update.sh'), ('MOUNTS', none), ('CMDLINE', none), ('KMSG', none), ('WORK', f'{work}/u'))
    now, after = open(menu, encoding='latin-1').read(), all_of(f)
    rest = re.sub('# hades-once-begin\n.*?# hades-once-end\n', '', now, flags=re.S)
    good = ok(went and now != old == rest and {**after, 'EFI/BOOT/grub.cfg': ''} == {**before, 'EFI/BOOT/grub.cfg': ''},
              'an update in place leaves the menu of the systems as it is, and grub.cfg but for the lines of the start that follows')
    good &= ok(grub(now, f, 'say "timeout=$timeout default=$default"', THEME='x/theme.txt', MODE='1280x800') == ['theme.cfg', 'timeout=1 default=Run'],
               'which starts LibreELEC Hades at once, without the menu')
    went = sh(os.path.join(beside, 'hades-menu-once'), ('BOOT', f), ('KMSG', none), ('MOUNTS', none))
    good &= ok(went and all_of(f) == before, 'and after that start everything is as it was')
    return good


shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
everything(SCRIPT)
updated(say)
# the script with one thing wrong: a check above must fail
SOURCE = open(SCRIPT, encoding='utf-8').read()
MUTATIONS = (
    ('the names of the firmware as they come', "name = re.sub('[^A-Za-z0-9 ._()-]', ' ', name)", "pass"),
    ('names of any length', '.strip()[:40].rstrip()', '.strip()'),
    ('the lines stay when it is turned off', 'swap(MENU, after)\n    for path', 'pass\n    for path'),
    ('the menu also in the start that follows an update', "'elif [ \"${timeout_style}\" != \"hidden\" ]; then',", "'else',"),
    ('the entry "Run" written as the one that LibreELEC Hades starts', "'\\tset timeout=0',", "'\\tset timeout=0; set default=\"Run\"',"),
    ('a refusal is not said', '\t\techo "%(refused)s"\n', ''),
    ('no look at the GRUB of the disk', 'if not has_bootnext():', 'if False:'),
    ('the lines in grub.cfg before the menu that they show', "        if os.path.lexists(FOLDER):\n            os.rename(FOLDER, FOLDER + '.old')",
     "        swap(MENU, after)\n        if os.path.lexists(FOLDER):\n            os.rename(FOLDER, FOLDER + '.old')"),
    ('names that are not drawn are taken as drawn', '/hades-systems/${gfxterm_mode}/drawn" ]; then', '/hades-systems/menu.cfg" ]; then'),
    ('a block of other lines taken as its own', 'or lines[marks[0]:marks[1] + 1] != BLOCK', ''),
    ('restarts of LibreELEC Hades stop at the menu', "'\\t\\t\\t\\tset timeout=0',", "'\\t\\t\\t\\tset hades_x=0',"),
    ('it starts the loader of the other system', '\t\tif bootnext "$1"; then\n\t\t\treboot\n\t\tfi\n', '\t\tchainloader "/EFI/x/$1"\n'),
    ('an endless round: it is asked for whatever the note says', '\t\t\tset hades_gave="back"\n', '\t\t\tset hades_times="xx"\n'),
    ('three times in place of two', '\t\telif [ "${hades_times}" = "x" ]; then\n\t\t\tset hades_times="xx"\n',
     '\t\telif [ "${hades_times}" = "xx" ]; then\n\t\t\tset hades_times="xxx"\n\t\telif [ "${hades_times}" = "x" ]; then\n\t\t\tset hades_times="xx"\n'),
    ('one time in place of two', '\t\telif [ "${hades_times}" = "x" ]; then\n\t\t\tset hades_times="xx"\n', ''),
    ('a note that could not be written counts as one', '\t\tif hades_note; then\n\t\t\tset hades_why="${hades_gave}"\n\t\tfi\n',
     '\t\thades_note\n\t\tset hades_why="${hades_gave}"\n'),
    ('without a clock it is asked for', '\tset hades_why="note"\n\tset hades_until="0"\n', '\tset hades_why=""\n\tset hades_until="0"\n'),
    ('a clock that stands still is an endless round', '\t\t\tif [ "${hades_odd}" = "xxxxxxxx" ]; then\n', '\t\t\tif [ "${hades_odd}" = "never" ]; then\n'),
    ('an hour of another system counts as a round', '\t\telif [ "${hades_until}" -gt "${hades_least}" ]; then\n', '\t\telif [ "" = "x" ]; then\n'),
    ('the note counts for ever', '\t\tif [ "${hades_until}" -le "${hades_now}" ]; then\n', '\t\tif [ "${hades_until}" = "0" ]; then\n'),
    ('a choice with a key is counted too', '\tif [ "${chosen_by}" = "person" ]; then\n', '\tif [ "${chosen_by}" = "nobody" ]; then\n'),
    ('a choice with a key does not begin the count anew', '\tset hades_why=""\n\tset hades_until="0"\n\tset hades_times=""\n\tset hades_odd=""\n\tset hades_gave=""\n\thades_note\n',
     '\tset hades_why=""\n'),
    ('an entry is asked for by its number alone', "'if bootentry hades_boot%d %s %s; then' % (n, s, i[4:]),", "'set hades_boot%d=\"%s\"' % (n, i[4:]), 'if [ -n \"%s\" ]; then' % s,"),
    ('a system that is gone stays the default', "'set default=\"hades\"',\n        'set hades_there=\"\"',", "'set default=\"%s\"' % default,\n        'set hades_there=\"\"',"),
    ('the menu also where there is no other system', "'if [ -n \"${hades_there}\" ]; then',", "'if [ -n \"yes\" ]; then',"),
    ('a restart that did not get there leaves no menu, for ever', "'\\t\\tif [ \"${hades_came}\" != \"x\" ]; then',", "'\\t\\tif [ \"${hades_came}\" != \"y\" ]; then',"),
    ('a clean start that was asked for goes to the other system', "'\\tif [ -e \"/${hades_file}\" ]; then',", "'\\tif [ -e \"/x${hades_file}\" ]; then',"),
    ('what is said of each in English, whatever was chosen', "[PICTURE, 'menu', lang, ", "[PICTURE, 'menu', 'en_gb', "),
    ('a language that is not whole is used', '-f "${prefix}/hades-lang/ready" ]', '-n "${prefix}" ]'),
    ('a manual choice still times out', "if args['default'] == 'ask':", "if False:"),
    ('waiting with no second system', 'if [ "${hades_there}" = "yes" ]; then', 'if [ -n "yes" ]; then'),
)


def mutation(i):
    """(right, what is said) of the i-th, in a folder of its own"""
    global WORK
    what, a, b = MUTATIONS[i - 1]
    if SOURCE.count(a) != 1:
        return False, f'mutation S{i} does not apply ({SOURCE.count(a)} times): {what}'
    WORK = os.path.join(WORK, f'S{i}')
    os.makedirs(WORK)
    p = os.path.join(WORK, 'mutation')
    open(p, 'w', encoding='utf-8').write(SOURCE.replace(a, b))
    try:
        bad = everything(p, quiet=True)
    except Exception as e:  # noqa: BLE001 (nobody knows then whether the script or this test is wrong)
        return False, f'mutation S{i} did not get to a check: {what}: {type(e).__name__}: {e}'
    shutil.rmtree(WORK)
    return bool(bad), f'mutation S{i} ' + (f'caught: {what} -> {bad[0][:90]}' if bad else f'NOT CAUGHT: {what}')


sys.stdout.flush()
with multiprocessing.get_context('fork').Pool(6, maxtasksperchild=1) as pool:
    for right, said in pool.imap(mutation, range(1, len(MUTATIONS) + 1)):
        say(right, said)
UPDATES = (
    ('the start that follows shows the menu', 'set timeout_style="hidden"|', ''),
    ('the lines of that start stay', '\nrestore "$BOOT/EFI/BOOT/grub.cfg"', ''),
)
for i, (what, a, b) in enumerate(UPDATES, 1):
    here = os.path.dirname(SCRIPT)
    there = sum(open(os.path.join(here, p), encoding='utf-8').read().count(a) for p in ('../../share/bootloader/update.sh', 'hades-menu-once'))
    fails = []
    if there == 1:
        updated(lambda good, said: good or fails.append(said) or False, (a, b))
    say(bool(fails), f'mutation U{i} ' + (f'caught: {what} -> {fails[0][:90]}' if fails else f'NOT CAUGHT or not applied ({there}): {what}'))
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
