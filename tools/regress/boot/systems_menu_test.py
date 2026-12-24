#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The menu of the systems of this computer (projects/Generic/filesystem/usr/lib/libreelec/hades-systems-menu).

The script of the tree works here on a boot partition that is a folder: the grub.cfg that scripts/mkimage writes, the
theme of the tree and a file with the word of a GRUB that can start another system. What is looked at: that grub.cfg is
byte for byte the one of before once it is turned off, and never different by anything but the lines of the menu; that
no name of the firmware can be more than a name; which entry starts in each case (the script of the menus, run by bash
with the commands of GRUB as functions that say what they were asked); the pictures; a failure at every single write;
and the other readers of grub.cfg: internal-disks and installer-bootmenus, run by the busybox of the image. The menus
are given to grub-script-check too, where there is one. No disk, no firmware: only the work folder.

usage: systems_menu_test.py <hades-systems-menu> <internal-disks> <installer-bootmenus> <busybox> <folder of the menus of
       today> <theme folder> <Jost.ttf> <work folder> [<grub-script-check>]
"""
import hashlib
import importlib.machinery
import importlib.util
import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
SCRIPT, DISKS, BOOTMENUS, BUSYBOX, MENUS, THEME, FONT, WORK = [os.path.abspath(a) for a in sys.argv[1:9]]
CHECK = os.path.abspath(sys.argv[9]) if len(sys.argv) > 9 and sys.argv[9] else ''
GRUB_CFG = open(os.path.join(MENUS, 'EFI_BOOT_grub.cfg'), 'rb').read()
STORAGE = '0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d'
failed = 0


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1
    return ok


def flash(name, menu=GRUB_CFG, grub=b'no such boot entry `%s\'', modes=('1280x800', '1920x1080')):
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


def run(script, root, *args, font=FONT, python=('-I', '-B')):
    env = {'PATH': os.environ['PATH'], 'HADES_FLASH': root, 'HADES_MENU_FONT': font}
    p = subprocess.run([sys.executable, *python, script, *args], capture_output=True, env=env, text=True)
    return p.returncode, p.stdout.split('\n')[:-1], p.stderr


ON = ('on', '--storage', STORAGE, '--default', '0001', '--system', '0001=SteamOS')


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
  -n) [[ -n $2 ]] ;; -z) [[ -z $2 ]] ;; !) [[ ! -f ${3/#$prefix/$HERE} ]] ;;
  *) case "$2" in =) [[ $1 == "$3" ]] ;; !=) [[ $1 != "$3" ]] ;; esac ;; esac; }
function configfile { say "configfile ${1/#$prefix/PREFIX} menu=${hades_menu-} exported:$exported"; }
function source { say "theme.cfg"; theme=$THEME; gfxterm_mode=$MODE; quiet_start=1; }
function bootnext { say "bootnext $1"; [[ -z $REFUSES ]]; }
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
                       env={'PATH': '/nonexistent', 'HERE': os.path.join(root, 'EFI', 'BOOT'), 'STORAGE_THERE': 'y', **env})
    return p.stdout.split('\n')[:-1] + (['STDERR ' + p.stderr] if p.stderr else [])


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
    r = run(script, f, 'on', '--storage', STORAGE, '--default', 'hades', '--windows', '0000')
    ok(r[0] == 0 and run(script, f, 'status')[1][2:] == ['default=hades', 'system=0000|Windows', 'systems=on'] and
       not [n for n in os.listdir(f'{f}/EFI/BOOT') if n.endswith(('.new', '.old'))], 'on with others: only the new ones, and no leftovers')
    r = run(script, f, 'off')
    ok(r[0] == 0 and all_of(f) == was, 'off: every file is the one of before, byte for byte')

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
    for bad_args in (('on',), ON[:3], ON[:-2], (*ON, '--system', '0001=Again'), (*ON, '--windows', '0001'),
                     ('on', '--storage', 'x; reboot', *ON[3:]), (*ON[:4], '00g1', *ON[5:]),
                     (*ON[:5], *sum((['--system', '%04X=S%d' % (n, n)] for n in range(1, 10)), [])), ('text', 'maybe'), ()):
        r = run(script, f, *bad_args)
        if not ok(r[0] == 2 and r[1][-1:] == ['error=usage'] and all_of(f) == was, 'refused: ' + ' '.join(bad_args)[:70]):
            break
    r = run(script, f, *ON[:4], '0007', *ON[5:])
    ok(r[0] == 1 and r[1][-1:] == ['error=default'] and all_of(f) == was, 'a system by default that is not in the menu: refused, and nothing changes')

    # names that another system wrote
    evil = [("0001", "Steam'OS\nreboot"), ("0002", "$(reboot) ${prefix}"), ("0003", "\"; halt #"), ("0004", "a}\nmenuentry"),
            ("0005", "Ubuntu 26.04 LTS (rescue)"), ("0006", "???"), ("0007", "x" * 90), ("0008", "SteamOS")]
    f = flash('names')
    r = run(script, f, *ON[:5], *sum((['--system', n + '=' + t] for n, t in evil), []), '--windows', '0000')
    path = f'{f}/EFI/BOOT/hades-systems/menu.cfg'
    text = open(path, encoding='ascii', errors='replace').read() if os.path.exists(path) else ''
    names = entry_names(text)
    ok(r[0] == 0 and text.count('\nmenuentry ') == len(names) == 11 and
       all(re.fullmatch('[A-Za-z0-9 ._()-]{1,40}', n) for n, _, _ in names) and
       [n for n, _, _ in names][:9] == ['LibreELEC Hades', 'Steam OS reboot', '(reboot) prefix', 'halt', 'a menuentry',
                                        'Ubuntu 26.04 LTS (rescue)', 'Other system 0006', 'x' * 40, 'SteamOS'] and
       [i for _, _, i in names] == ['hades'] + ['boot000%d' % n for n in range(1, 9)] + ['boot0000', 'more'],
       'names of the firmware with quotes, orders, line ends and nothing: only names are left (%s)' % [n for n, _, _ in names][1:5])
    allowed = re.compile(r'''\t?(if bootnext [0-9A-F]{4}; then reboot; fi|terminal_output console|echo "[A-Za-z0-9 .]+"|\}|fi|'''
                         r'''\t?if sleep --interruptible 30; then|\t?set hades_menu="(run|all)"|\t?export hades_menu|\t?configfile "\$\{prefix\}/grub\.cfg")''')
    ok(bool(names) and all(l.startswith('menuentry ') or allowed.fullmatch(l) for l in text[text.index('\nmenuentry ') + 1:].split('\n')[:-1]),
       'the entries have no line but the ones that this system knows')
    ok('/systems-list.txt"' in text, 'more than four entries: one line for each')
    if not quiet:
        script_check(path, 'a menu with those names')

    # which entry starts, by the script itself
    f = flash('go')
    run(script, f, *ON, '--windows', '0000')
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
    end = 'say "timeout=$timeout default=$default theme=${theme-none} icondir=${icondir-none}"'
    drawn = 'theme=(hd1,gpt1)/EFI/BOOT/hades/1280x800/systems.txt icondir=(hd1,gpt1)/EFI/BOOT/hades-systems/1280x800'
    ok(grub(text, f, end, **G) == ['timeout=05 default=boot0001 ' + drawn], 'the menu of the systems: the wait of grub.cfg, the chosen default, its theme and its pictures')
    ok(grub(text, f, end, **G, BACK='y') == ['timeout=0 default=hades ' + drawn], 'a restart that LibreELEC Hades asked for comes back to it at once')
    ok(grub(text, f, end, **G, BACK='y', STORAGE_THERE='') == ['timeout=05 default=boot0001 ' + drawn], 'without its storage there is no such restart')
    ok(grub(text, f, end, **{**G, 'gfxterm_mode': '640x480'}) ==
       ['timeout=05 default=boot0001 theme=(hd1,gpt1)/EFI/BOOT/hades/640x480/systems-text.txt icondir=none'], 'a screen without pictures: the names written by GRUB')
    ok(grub(text, f, end, timeout='05') == ['timeout=05 default=boot0001 theme=none icondir=none'], 'the text menu stays the text menu')
    ok(grub(text, f, 'entry1', **G) == ['bootnext 0001', 'reboot'], 'another system: its entry of the firmware for the next start, and a restart')
    refused = ['bootnext 0001', 'terminal console', 'echo This PC did not accept the choice. Nothing was changed. Press Esc to go back.',
               'echo LibreELEC Hades starts in 30 seconds.', 'sleep --interruptible 30']
    ok(grub(text, f, 'entry1', **G, REFUSES='y', ESC='y') == refused, 'refused by the firmware: said, and Esc goes back to the menu')
    ok(grub(text, f, 'entry1', **G, REFUSES='y') == refused + ['configfile PREFIX/grub.cfg menu=run exported: hades_menu'],
       'refused by the firmware and nobody there: LibreELEC Hades starts')
    ok(grub(text, f, 'entry0', **G) == ['configfile PREFIX/grub.cfg menu=run exported: hades_menu'] and
       grub(text, f, 'entry3', **G) == ['configfile PREFIX/grub.cfg menu=all exported: hades_menu'], 'LibreELEC Hades and More options: grub.cfg, each its way')
    ok('chainloader' not in text + base and 'BootOrder' not in text + base, 'no loader of another system is started from here')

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
    f = flash('nofont')
    r = run(script, f, *ON, font='/nonexistent')
    ok(r[0] == 0 and r[1] == ['drawn=0', 'systems=on'] and os.listdir(f'{f}/EFI/BOOT/hades-systems') == ['menu.cfg'],
       'without the font the menu is there all the same, and GRUB writes the names')

    # the text-only menu
    f = flash('text')
    was = all_of(f)
    r = run(script, f, 'text', 'on')
    there = os.path.exists(f'{f}/EFI/BOOT/hades-text') and run(script, f, 'status')[1][0] == 'text=on'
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
            os.environ['HADES_FLASH'], os.environ['HADES_MENU_FONT'] = f, '/nonexistent'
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
            whole = not os.path.exists(path) or open(path, 'rb').read().endswith(b'}\n')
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


shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
everything(SCRIPT)
# the script with one thing wrong: a check above must fail
SOURCE = open(SCRIPT, encoding='utf-8').read()
MUTATIONS = (
    ('the names of the firmware as they come', "name = re.sub('[^A-Za-z0-9 ._()-]', ' ', name)", "pass"),
    ('names of any length', '.strip()[:40].rstrip()', '.strip()'),
    ('the lines stay when it is turned off', 'swap(MENU, after)\n    for path', 'pass\n    for path'),
    ('the menu also in the start that follows an update', "'elif [ \"${timeout_style}\" != \"hidden\" ]; then',", "'else',"),
    ('the entry "Run" written as the one that LibreELEC Hades starts', "'\\tset timeout=0',", "'\\tset timeout=0; set default=\"Run\"',"),
    ('a refusal is not said', "'\\tterminal_output console',\n            '\\techo \"%s\"' % REFUSED,", "'\\tterminal_output console',"),
    ('no look at the GRUB of the disk', 'if not has_bootnext():', 'if False:'),
    ('the lines in grub.cfg before the menu that they show', "        if os.path.lexists(FOLDER):\n            os.rename(FOLDER, FOLDER + '.old')",
     "        swap(MENU, after)\n        if os.path.lexists(FOLDER):\n            os.rename(FOLDER, FOLDER + '.old')"),
    ('the chosen name in the light of the others', "'-on': ((11, 11, 13), (85, 87, 93))", "'-on': ((245, 247, 255), (158, 166, 181))"),
    ('a block of other lines taken as its own', 'or lines[marks[0]:marks[1] + 1] != BLOCK', ''),
    ('restarts of LibreELEC Hades stop at the menu', "'\\t\\tset default=\"hades\"',\n        '\\t\\tset timeout=0',", ''),
    ('it starts the loader of the other system', "'\\tif bootnext %s; then reboot; fi' % n,", "'\\tchainloader /EFI/x/%s' % n,"),
)
for i, (what, a, b) in enumerate(MUTATIONS, 1):
    if SOURCE.count(a) != 1:
        say(False, f'mutation S{i} does not apply ({SOURCE.count(a)} times): {what}')
        continue
    p = os.path.join(WORK, f'mutation-S{i}')
    open(p, 'w', encoding='utf-8').write(SOURCE.replace(a, b))
    try:
        bad = everything(p, quiet=True)
    except Exception as e:  # noqa: BLE001 (nobody knows then whether the script or this test is wrong)
        say(False, f'mutation S{i} did not get to a check: {what}: {type(e).__name__}: {e}')
        continue
    say(bool(bad), f'mutation S{i} ' + (f'caught: {what} -> {bad[0][:90]}' if bad else f'NOT CAUGHT: {what}'))
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
