#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""confirm_test.py <hades-confirm> <the settings add-on> <the init> <work folder>: the yes of a person at the computer
that the init asks for before the seal (usr/lib/libreelec/hades-confirm, 2.0), run here with stand-ins for the devices,
the clock and the console:
  - the power button of the computer (the host bus, at LNXPWRBN/ or PNP0C0C/) allows, also once no attempt is left; the
    power key of a keyboard, of a remote, of an infrared receiver on the host bus or of a virtual device does not;
  - the code: 12 arrows of the four, drawn by secrets for each attempt; typed and then Enter, Enter of the keypad, OK or
    Select, on a keyboard or a remote (PS/2 or USB), it allows; OK before the 12th arrow takes no attempt and arrows
    after it are let go; Esc, Backspace, Back and Exit clear what was typed; a wrong code takes an attempt and a new code
    is drawn; with none left (3, or what --tries gives) only the power button, and the screen says why (start, all,
    count); a virtual device does not count; a key held down from before, and the repeat of a key, do not count;
  - a device that types without seeing the screen (random arrows and Enter, as many as it likes): refused, and then
    only the power button;
  - the code goes only to the console: never an arrow on the standard output or error, nor on what the init keeps;
  - the name of a release is shown without what would act on the screen;
  - the texts: the English of the screen is that of the add-on's en_gb strings.po (#31660 to #31674, #31770 to
    #31779), and es_es, es_ar, es_mx and every other language that has any of them have each once, with the English
    as msgid and the same % as the English; every character of each can be shown by the console's font (code page
    437); the screen takes the language of Kodi,
    English where the language has no text or a text with a wrong %, and never a folder that a crafted language would
    name; the settings that send a person to that screen (#31611, #31623, #31625, #31627, #31631) say what it asks:
    the power button, or the code with the arrows and then OK or Enter, within the seconds that the init gives;
    a language that the console does not have has neither its first sentence nor its last word (#31660 and #31674), and
    the console says it all in English there; the rest is in every language, for the same question on a screen that is
    drawn, which is in one language too;
  - (3.0) the facts that a question says besides what it asks (--facts): each part of the protection on a line of its
    own, what another build does with Secure Boot as sentences; only those that the program knows;
  - (3.0) say: the one line that a start only says, and nothing else;
  - (3.0) the devices, each looked at once: one that is gone is forgotten, and what comes under its name is looked at;
  - the arguments, and the requests of evdev (EVIOCGID, EVIOCGPHYS, EVIOCGBIT, EVIOCGKEY) as linux/input.h makes them;
  - the init asks only what the program knows (once, always, menu, any, approved, older, installer, line, nokey,
    sealfail, writable, shell, rescue, internal, boot, script, autorun, protect, none, clean, othersb), for 60 seconds; each question says what it is about (the release, the
    kernel line, why the seal was refused, the partitions, the step), and those whose "no" turns the computer off
    (installer, line, nokey, sealfail, rescue, internal) say so instead of "nothing changes", with the code and with
    the power button only;
  - the font (a stand-in for the kernel's console, KDFONTOP and TIOCGWINSZ as drivers/tty/vt does them, which is the
    dummy console without a font until a text that is not blank, and fbcon a moment after it): the program writes such a
    text, black on black and cleared in the same write, and waits for fbcon, a second at most, and not on a console that
    is not the kernel's; where the font is shorter than 32 rows and the screen holds the tallest screen of the question
    in TER16x32, the question is shown in TER16x32 and the font of before is back after it, byte for byte, on every way
    out (allowed, not in time, no device, an error); at 3840x2160 (TER16x32 already), on a screen too small for it, on a
    console that is not the kernel's, with a font that KD_FONT_OP_GET cannot give, on a kernel without TER16x32, without
    a framebuffer, nothing is changed; where the font of before cannot be set again, the kernel's font for the screen;
    the rows that the program counts are those of its tallest screen, in every language; on a console of 25 rows (a
    start by BIOS), what a question is about is still on the screen.
Each of the mutations of the program (MUTANTS) must fail a check. The last line: ALL PASSED, or N FAILED."""
import ctypes
import errno
import importlib.util
import inspect
import io
import os
import random
import re
import shutil
import struct
import sys
from contextlib import redirect_stderr, redirect_stdout
from importlib.machinery import SourceFileLoader

PROGRAM, ADDON, INIT, WORK = sys.argv[1:5]
SOURCE = open(PROGRAM, encoding='utf-8').read()
LANGUAGES = os.path.join(ADDON, 'resources', 'language')
# (each version of the program under a name of its own, and no bytecode kept)
sys.dont_write_bytecode = True
os.makedirs(WORK, exist_ok=True)

LEFT, UP, RIGHT, DOWN = 105, 103, 106, 108
ARROW_KEY = {'←': LEFT, '↑': UP, '→': RIGHT, '↓': DOWN}
POWER, ENTER, KPENTER, OK, SELECT, ESC, BACKSPACE, BACK, EXIT = 116, 28, 96, 352, 353, 1, 14, 158, 174
ARROWS = set(ARROW_KEY.values())
# (bus, place, keys) of the devices of the tests
DEV = {
    'button': (0x19, 'LNXPWRBN/button/input0', {POWER}),
    'button2': (0x19, 'PNP0C0C/button/input0', {POWER}),
    'keyboard': (0x03, 'usb-0000:00:14.0-1/input0', {ESC, BACKSPACE, ENTER, KPENTER, POWER} | ARROWS),
    'ps2': (0x11, 'isa0060/serio0/input0', {ESC, BACKSPACE, ENTER, KPENTER, POWER} | ARROWS),
    'remote': (0x03, 'usb-0000:00:14.0-2/input0', {OK, SELECT, BACK, EXIT, POWER} | ARROWS),
    'ir': (0x19, 'ITE8708/ir0/input0', {POWER, OK} | ARROWS),
    'vbutton': (0x06, 'LNXPWRBN/button/input0', {POWER}),
    'vkeyboard': (0x06, 'py-evdev-uinput', {ENTER, POWER} | ARROWS),
}
# (the names of settings that a question of 3.0 says, and what the settings say too, are in every language of the settings;
# the rest, only in those of the screen)
NAMES = [31600, 34639, 34641, 34643, 34691, 35242]
IDS = (list(range(31660, 31675)) + list(range(31770, 31780)) + [31840, 31914, 34600] + NAMES +
       [34633, 34634, 34662, 34664, 34672, 34677, 34678, 34679, 34680, 34681, 34700, 34701, 34702, 35202, 35241, 35244])
# (of them, those that nothing else shows: neither the settings nor the screens that are drawn)
SCREEN_ONLY = {31660, 31674}
# (the texts of the settings that send a person to that screen)
ASKED_IN_SETTINGS = (31611, 31623, 31625, 31627, 31631)
# (what the init does not let start at a "no", and what each question says it is about)
TURNS_OFF = {'installer', 'line', 'nokey', 'sealfail', 'rescue', 'internal'}
DETAILED = {'other', 'approved', 'older', 'line', 'sealfail', 'writable', 'shell', 'rescue', 'boot', 'systems', 'script',
            'autorun', 'clean', 'othersb'}
SPANISH = ('es_es', 'es_ar', 'es_mx')


def load(source, name):
    path = os.path.join(WORK, f'{name}.py')
    with open(path, 'w', encoding='utf-8') as f:
        f.write(source)
    loader = SourceFileLoader(name, path)
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def po(path):
    """{id: [(msgid, msgstr)]} of a strings.po, read here (not by the program)"""
    entries = {}
    if not os.path.exists(path):
        return entries
    text = open(path, encoding='utf-8').read()
    s = r'"((?:[^"\\]|\\.)*)"'
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid %s\nmsgstr %s\n' % (s, s), text, re.M):
        un = [re.sub(r'\\(.)', lambda x: {'n': '\n', 't': '\t'}.get(x.group(1), x.group(1)), g) for g in m.groups()[1:]]
        entries.setdefault(int(m.group(1)), []).append(tuple(un))
    return entries


class Clock:
    def __init__(self):
        self.t = 100.0

    def __call__(self):
        return self.t


class Devices:
    """the devices of a test, as the program's Devices: each read takes a quarter of a second and gives the next batch
    of keys of the play (a generator), from the devices that can answer"""

    def __init__(self, mod, clock, names, held):
        self.mod, self.clock, self.play = mod, clock, iter(())
        self.seen, self.held = {}, {}
        for name in names:
            bus, place, keys = DEV[name]
            power, code = mod.kind(bus, place, set(keys))
            p = '/dev/input/' + name
            self.seen[p] = (None, power, code) if (power or code) else None
            if self.seen[p]:
                self.held[p] = set(held.get(name, ()))

    def refresh(self):
        pass

    def any(self):
        return any(self.seen.values())

    def read(self, timeout):
        self.clock.t += min(timeout, 0.25)
        got = []
        for name, key, value in next(self.play, None) or ():
            v = self.seen.get('/dev/input/' + name)
            if v and key in self.mod.KEYS:
                got.append(('/dev/input/' + name, v[1], v[2], key, value))
        return got


# the fonts of the console: width, height, glyphs, and their rows at the pitch of 32 of KDFONTOP
VGA = (8, 16, 256, bytes(random.randrange(256) for _ in range(1 * 32 * 256)))
TER = (16, 32, 256, bytes(random.randrange(256) for _ in range(2 * 32 * 256)))


def default_font(width, height):
    """the kernel's font for a screen (get_default_font with VGA8x16 and TER16x32, lib/fonts/fonts.c)"""
    return TER if (width // 8) * (height // 16) // 1000 > 21 else VGA


class VT:
    """a console of the kernel for the font, as drivers/tty/vt does KDFONTOP and TIOCGWINSZ: a screen of width x height
    pixels and its font, the requests made of it that reach a font (calls), and those that fail: notvt (a console that
    is not the kernel's: every KDFONTOP, ENOTTY), get (a font that KD_FONT_OP_GET cannot give at its pitch of 32 rows:
    ENOSPC), default (no TER16x32 in the kernel: ENOENT), set, size. It starts as the dummy console, which has no font
    (ENOSYS): a text that is not blank (dummycon_putcs ignores
    erases) makes fbcon take the screen, not then but from a work of the kernel (fbcon_output_notifier), which runs here
    while the program sleeps, at the third time (TAKEOVER). Without a framebuffer (framebuffer=False), fbcon never
    does"""
    TAKEOVER = 3

    def __init__(self, mod, width, height, fails=(), framebuffer=True):
        self.mod, self.width, self.height = mod, width, height
        self.font = default_font(width, height)  # (the font that fbcon takes the screen with)
        self.fails, self.calls = set(fails), []
        self.state, self.framebuffer, self.sleeps, self.slept, self.nofont = 'dummy', framebuffer, 0, 0.0, 0

    def text(self, s):
        """a write to the console: one with a character that is not blank makes fbcon take the screen, later"""
        if self.state == 'dummy' and self.framebuffer and re.sub(r'\033\[[0-9;?]*[A-Za-z]|\s', '', s):
            self.state = 'scheduled'

    def shown(self):
        """the size of the font that the screen shows text in: fbcon's, which draws again, when it takes the screen,
        what was written before"""
        return self.font[:2]

    def sleep(self, seconds):
        self.slept += seconds
        if self.state == 'scheduled':
            self.sleeps += 1
            if self.sleeps >= self.TAKEOVER:
                self.state = 'fbcon'

    def ioctl(self, fd, req, buf, mutate=True):
        m = self.mod
        if req == m.TIOCGWINSZ:
            if 'size' in self.fails:
                raise OSError(errno.EIO, 'size')
            buf[:8] = struct.pack('HHHH', self.height // self.font[1], self.width // self.font[0], self.width,
                                  self.height)
            return 0
        if req != m.KDFONTOP:
            raise OSError(errno.ENOTTY, 'not a console')
        op, flags, width, height, count, addr = m.FONT_OP.unpack(buf)
        name = {m.KD_FONT_OP_GET: 'get', m.KD_FONT_OP_SET: 'set', m.KD_FONT_OP_SET_DEFAULT: 'default'}.get(op, op)
        if 'notvt' in self.fails:
            self.calls.append(name)
            raise OSError(errno.ENOTTY, 'not a console of the kernel')
        if self.state != 'fbcon':
            self.nofont += 1
            raise OSError(errno.ENOSYS, 'the dummy console: no font')
        self.calls.append(name)
        if name in self.fails:
            raise OSError({'get': errno.ENOSPC, 'default': errno.ENOENT}.get(name, errno.EINVAL), name)
        if name == 'get':
            w, h, n, data = self.font
            if w > width or h > height or (addr and n > count):
                raise OSError(errno.ENOSPC, 'get')
            ctypes.memmove(addr, data, len(data))
            buf[:] = m.FONT_OP.pack(op, flags, w, h, n, addr)
        elif name == 'default':
            want = ctypes.string_at(addr) if addr else None
            if want is None:
                self.font = default_font(self.width, self.height)
            elif want == b'TER16x32':
                self.font = TER
            else:
                raise OSError(errno.ENOENT, want)
            buf[:] = m.FONT_OP.pack(op, flags, self.font[0], self.font[1], 0, addr)
        elif name == 'set':
            self.font = (width, height, count, ctypes.string_at(addr, (width + 7) // 8 * 32 * count))
        else:
            raise OSError(errno.EINVAL, name)
        return 0


class VTConsole(io.StringIO):
    """the console of a VT: its text, and the size of the font that each write was shown in"""

    def __init__(self, vt):
        super().__init__()
        self.vt, self.writes = vt, []

    def fileno(self):
        return 9

    def write(self, s):
        self.vt.text(s)
        self.writes.append((s, self.vt.shown()))
        return super().write(s)


class Run:
    """one question: status, what the console showed, what the init got, what went to stdout and stderr, the codes
    drawn"""

    def __init__(self, mod, names, play, tries=3, what='once', detail='', lang='en_gb', locked='start', held=None,
                 draw=None, folder=LANGUAGES, vt=None, facts='', keep=''):
        self.codes = []
        real = draw or mod.new_code

        def drawing():
            c = real()
            self.codes.append(c)
            return c

        clock = Clock()
        dev = Devices(mod, clock, names, held or {})
        dev.play = play(self.codes)
        args = mod.arguments(['60', '--what', what, '--detail', detail, '--lang', lang, '--tries', str(tries),
                              '--locked', locked, '--facts', facts, '--keep', keep])
        console, out, std = (VTConsole(vt) if vt else io.StringIO()), io.StringIO(), io.StringIO()
        self.console_writes = console.writes if vt else None
        kw = {'font': mod.Font(console, vt.ioctl, vt.sleep)} if vt else {}
        with redirect_stdout(std), redirect_stderr(std):
            self.status = mod.confirm(args, console, dev, out, clock, drawing, folder, **kw)
        self.console, self.out, self.std = console.getvalue(), out.getvalue(), std.getvalue()
        self.wrong = re.findall(r'^wrong (\d+)$', self.out, re.M)
        self.last = self.out.splitlines()[-1] if self.out else ''


def idle(n):
    return [[]] * n


def press(dev, key):
    return [[(dev, key, 1)], [(dev, key, 0)]]


def typing(dev, arrows, submit=ENTER):
    batches = []
    for a in arrows:
        batches += press(dev, ARROW_KEY[a])
    return batches + (press(dev, submit) if submit else [])


def other(code):
    """a code that is not this one (its first arrow another)"""
    arrows = list(ARROW_KEY)
    return [arrows[(arrows.index(code[0]) + 1) % 4]] + list(code[1:])


def fixed(*codes):
    it = iter(codes)
    return lambda: list(next(it))


def play_of(*parts):
    """the play of a test: each part a list of batches, or a function of the codes drawn so far that gives one when it
    is reached (after the keys before it were taken)"""
    def play(codes):
        for part in parts:
            for b in (part(codes) if callable(part) else part):
                yield b
    return play


def flat(console):
    """what the console showed, its lines joined again as the texts are"""
    return re.sub(r'\n  (?=\S)', ' ', console)


C1 = '←↑→↓' * 3
C2 = '↓→↑←' * 3
C3 = '↑↑↓↓' * 3
C4 = '→←→←' * 3


def font_checks(mod, say):
    """the font of the question (2.0), with a stand-in for the kernel's console"""
    say(mod.KDFONTOP == 0x4B72 and (mod.KD_FONT_OP_SET, mod.KD_FONT_OP_GET, mod.KD_FONT_OP_SET_DEFAULT) == (0, 1, 2)
        and mod.TIOCGWINSZ == 0x5413 and mod.FONT_OP.size == 32
        and mod.FONT_OP.pack(1, 2, 3, 4, 5, 6)[24:] == (6).to_bytes(8, sys.byteorder) and mod.FONT_DATA >= 8 * 32 * 512,
        'the font: KDFONTOP, its operations, struct console_font_op and TIOCGWINSZ as linux/kd.h and asm-generic have '
        'them, and room for the widest font')

    def shown_in(r):
        """the sizes of the font that the question was shown in (after the first clearing of the screen)"""
        return sorted({size for _, size in r.console_writes[1:]})

    allowed = play_of(idle(8), lambda c: typing('keyboard', c[-1]))
    vt = VT(mod, 1920, 1080)
    r = Run(mod, ['keyboard', 'button'], allowed, vt=vt)
    say(r.status == 0 and shown_in(r) == [(16, 32)] and vt.font == VGA and vt.calls == ['get', 'default', 'set'],
        f'1920x1080: the question in TER16x32, the code allows, then VGA8x16 again, byte for byte: {r.status} '
        f'{shown_in(r)} {vt.calls} {vt.font[:2]}')
    say(vt.nofont >= 1 and vt.sleeps == VT.TAKEOVER and 0 < vt.slept <= 1,
        f'1920x1080, the dummy console of the kernel first: the font asked for again until fbcon has the screen, a '
        f'second at most: {vt.nofont} times without a font, {vt.sleeps} waits, {vt.slept:.2f} s')
    first = r.console_writes[0][0] if r.console_writes else ''
    say(re.fullmatch(r'(\033\[[0-9;]*[HJ])+\033\[30;40m[^\s\033]+\033\[m(\033\[[0-9;]*[HJ])*\033\[H\033\[J', first)
        is not None, f'the text that makes fbcon take the screen: black on black, and the screen cleared in the same '
                     f'write: {first!r}')
    vt = VT(mod, 1920, 1080, framebuffer=False)
    r = Run(mod, ['keyboard', 'button'], allowed, vt=vt)
    say(r.status == 0 and vt.calls == [] and vt.slept <= 1,
        f'no framebuffer (fbcon never takes the screen): the font waited for a second at most, then the question as it '
        f'is: {r.status} {vt.calls} {vt.slept:.2f} s')
    for what, names, play, tries, status in (
            ('the power button', ['keyboard', 'button'], lambda c: iter(idle(8) + press('button', POWER)), 3, 0),
            ('not in time', ['keyboard', 'button'], lambda c: iter(()), 3, 1),
            ('no attempt left, the power button', ['keyboard', 'button'],
             lambda c: iter(idle(8) + press('button', POWER)), 0, 0),
            ('no device that can answer', [], lambda c: iter(()), 3, 2)):
        vt = VT(mod, 1920, 1080)
        r = Run(mod, names, play, tries=tries, vt=vt)
        say(r.status == status and shown_in(r) == [(16, 32)] and vt.font == VGA,
            f'1920x1080, {what}: the question in TER16x32, then VGA8x16 again: {r.status} {shown_in(r)} {vt.calls}')

    def broken(codes):
        yield from idle(4)
        raise RuntimeError('a device that went wrong')

    vt = VT(mod, 1920, 1080)
    try:
        Run(mod, ['keyboard', 'button'], broken, vt=vt)
        raised = False
    except RuntimeError:
        raised = True
    say(raised and vt.font == VGA and vt.calls == ['get', 'default', 'set'],
        f'1920x1080, an error during the question: VGA8x16 again: {raised} {vt.calls}')
    vt = VT(mod, 3840, 2160)
    r = Run(mod, ['keyboard', 'button'], allowed, vt=vt)
    say(r.status == 0 and vt.calls == ['get'] and shown_in(r) == [(16, 32)] and vt.font == TER,
        f'3840x2160, TER16x32 already: nothing changed: {vt.calls}')
    vt = VT(mod, 1024, 768)
    r = Run(mod, ['keyboard', 'button'], allowed, vt=vt)
    say(r.status == 0 and shown_in(r) == [(8, 16)] and vt.font == VGA and vt.calls == ['get', 'default', 'set'],
        f'1024x768 (64 columns in TER16x32): the question in VGA8x16, as it was: {shown_in(r)} {vt.calls}')
    for fails, what, calls in (({'notvt'}, 'a console that is not the kernel\'s', ['get']),
                               ({'get'}, 'a font that KD_FONT_OP_GET cannot give at its pitch of 32 rows', ['get']),
                               ({'default'}, 'a kernel without TER16x32', ['get', 'default'])):
        vt = VT(mod, 1920, 1080, fails=fails)
        r = Run(mod, ['keyboard', 'button'], allowed, vt=vt)
        say(r.status == 0 and shown_in(r) == [(8, 16)] and vt.font == VGA and vt.calls == calls,
            f'1920x1080, {what}: the question in VGA8x16, nothing changed: {r.status} {shown_in(r)} {vt.calls}')
        if 'notvt' in fails:
            say(vt.slept == 0, f'{what}: no wait for fbcon there: {vt.slept:.2f} s')
    vt = VT(mod, 1920, 1080, fails={'set'})
    r = Run(mod, ['keyboard', 'button'], allowed, vt=vt)
    say(r.status == 0 and vt.font == default_font(1920, 1080) and vt.calls == ['get', 'default', 'set', 'default'],
        f'1920x1080, the font of before cannot be set again: the kernel\'s font for the screen: {vt.calls} '
        f'{vt.font[:2]}')
    f = io.StringIO()
    font = mod.Font(f)
    say(font.fd is None and font.bigger(1, 1) is False and f.getvalue() == '',
        'a console that is a file: no font asked for, nothing written')
    worst, low = {}, []
    for lang in sorted(d[18:] for d in os.listdir(LANGUAGES) if d.startswith('resource.language.') and
                       31914 in po(os.path.join(LANGUAGES, d, 'strings.po'))):
        t = mod.Texts(lang, LANGUAGES)
        for what in mod.WHAT:
            for locked in mod.LOCKED:
                detail = ('L' * 89 + '.img.gz (8589934592 bytes) SHA-256 ' + 'abcd' * 16
                          if what == 'other' else 'W' * 40 + ' (' + 'W' * 58 + ') Boot0001' if what == 'boot' else
                          'LibreELEC-Hades-2.0')
                facts = {'protect': [31600, 34639, 34641, 35242, 34643], 'other': [34677], 'othersb': [34679, 34681],
                         'systems': [34701]}.get(what, [])
                if what in ('autorun', 'line', 'systems'):
                    detail = 'w ' * 150
                s = mod.Screen(io.StringIO(), t, what, detail, locked, facts)
                tall = 0
                for tries in 3, 0:
                    s.console = io.StringIO()
                    q = mod.Question(tries, offers=what == 'internal')
                    q.wrong = 1  # (one taken, of more than are left)
                    s.show(q, 60)
                    tall = max(tall, s.console.getvalue().count('\n') + 1)
                worst[(lang, what, locked)] = (s.rows(60, q), tall)
                # (Secure Boot, and with it othersb, needs UEFI, and so does the menu of the systems: screens of 37 rows or more)
                if what not in ('othersb', 'systems') and tall - 25 > 1 + s.para(t(31660)).count('\n'):
                    low.append((lang, what, locked, tall))
    bad = [(k, v) for k, v in worst.items() if v[0] != v[1]]
    say(not bad, f'the rows of the tallest screen, as the program counts them, in each of {len(worst)} languages, '
                 f'questions and lockouts: {bad[:3]}')
    most = max(v[1] for v in worst.values())
    say(not low, f'25 rows: only the first sentence of a question, which is the same in all, goes off the top: {low[:3]}')
    say(most <= 1080 // 32, f'1920x1080 holds every question in TER16x32: {most} rows of {1080 // 32}')


def checks(mod, say):
    """every check on one version of the program; say(ok, what) for each"""
    def tx(n, lang='en_gb'):
        return mod.Texts(lang, LANGUAGES)(n)

    def no_arrows(r, what):
        leaked = [s for s in (r.out, r.std) if any(a in s for a in ARROW_KEY)]
        say(not leaked, f'{what}: no arrow on the standard output or error, nor in what the init keeps')

    # The build named by the user and its complete SHA-256 must fit. Kodi
    # and a virtual device cannot authorize it, even with the correct code.
    detail = 'L' * 89 + '.img.gz (8589934592 bytes) SHA-256 ' + 'abcd' * 16
    for name, status in (('keyboard', 0), ('vkeyboard', 1)):
        r = Run(mod, [name, 'button'], play_of(idle(8), lambda c, n=name: typing(n, c[-1])),
                what='other', detail=detail)
        say(r.status == status and detail.replace(' ', '') in flat(r.console).replace(' ', ''),
            f'full selected file and digest shown, {name}: {r.status} (expected {status})')
    r = Run(mod, ['button'], lambda c: iter(idle(8) + press('button', POWER)), what='other', detail=detail)
    say(r.status == 0, 'another build: the power button on the PC confirms the file')
    r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8)), what='other', detail=detail)
    say(r.status == 1, 'another build: a timeout keeps Hades')

    # --- the power button of the computer, and power keys that are not it
    for name in ('button', 'button2'):
        r = Run(mod, [name, 'keyboard'], lambda c, n=name: iter(idle(8) + press(n, POWER)))
        say(r.status == 0 and r.wrong == ['0'] and 'power button of the computer' in r.last,
            f'the power button of the computer ({DEV[name][1]}) allows: {r.status} {r.last!r}')
    for name in ('keyboard', 'remote', 'ir'):
        r = Run(mod, [name, 'button'], lambda c, n=name: iter(idle(8) + press(n, POWER)))
        say(r.status == 1, f'the power key of {name} ({DEV[name][1]}) does not allow: {r.status} {r.last!r}')
    r = Run(mod, ['vbutton', 'keyboard'], lambda c: iter(idle(8) + press('vbutton', POWER)))
    say(r.status == 1, f'the power key of a virtual device at LNXPWRBN/ does not allow: {r.status} {r.last!r}')
    r = Run(mod, ['vbutton'], lambda c: iter(idle(8) + press('vbutton', POWER)))
    say(r.status == 2 and 'no device here' in r.last, f'a virtual device alone: no device can answer: {r.status}')

    # --- the code
    for name, submit in (('keyboard', ENTER), ('keyboard', KPENTER), ('ps2', ENTER), ('remote', OK),
                         ('remote', SELECT)):
        r = Run(mod, [name, 'button'], play_of(idle(8), lambda c, n=name, s=submit: typing(n, c[-1], s)))
        say(r.status == 0 and r.wrong == ['0'] and 'with the code' in r.last and len(r.codes) == 1,
            f'the code typed on {name}, then key {submit}: allowed {r.status} {r.last!r}')
        no_arrows(r, f'the code on {name}')
        say(mod.grouped(r.codes[0]) in r.console if r.codes else False, f'the code on {name}: shown on the console')
    r = Run(mod, ['vkeyboard', 'button'], play_of(idle(8), lambda c: typing('vkeyboard', c[-1])))
    say(r.status == 1, f'the code typed on a virtual device does not allow: {r.status} {r.last!r}')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', c[-1][:11]),
                                               press('keyboard', ESC), lambda c: typing('keyboard', c[-1])))
    say(r.status == 0 and r.wrong == ['0'] and len(r.codes) == 1,
        f'Enter before the 12th arrow takes no attempt: {r.status} {r.wrong} {len(r.codes)} codes')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', list(c[-1]) + ['←'])))
    say(r.status == 0 and r.wrong == ['0'], f'an arrow after the 12th is let go: {r.status} {r.wrong}')
    for name, key in (('keyboard', ESC), ('keyboard', BACKSPACE), ('remote', BACK), ('remote', EXIT)):
        submit = ENTER if name == 'keyboard' else OK
        r = Run(mod, [name, 'button'], play_of(idle(8), lambda c, n=name: typing(n, c[-1][:5], None), press(name, key),
                                             lambda c, n=name, s=submit: typing(n, c[-1], s)))
        say(r.status == 0 and r.wrong == ['0'], f'key {key} of {name} clears what was typed: {r.status} {r.wrong}')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', other(c[-1])), idle(4),
                                               lambda c: typing('keyboard', c[-1])), draw=fixed(C1, C2))
    say(r.status == 0 and r.wrong == ['1'] and [''.join(c) for c in r.codes] == [C1, C2],
        f'a wrong code takes an attempt and a new code is drawn; the new one allows: {r.status} {r.wrong}')
    say(mod.Texts('en_gb', LANGUAGES)(31669, 2) in flat(r.console),
        'a wrong code: the screen says so, with the attempts left')
    no_arrows(r, 'a wrong code')
    # (3.1) the box "do not ask again"
    box, on = '[ ] ' + tx(35241), '[x] ' + tx(35241)
    for name, submit in (('keyboard', ENTER), ('remote', OK)):
        r = Run(mod, [name, 'button'], play_of(idle(8), lambda c, n=name: typing(n, c[-1], None), press(name, RIGHT), idle(2),
                                             press(name, submit)), what='internal', keep='yes')
        say(r.status == 0 and r.out.splitlines()[:2] == ['wrong 0', 'keep'] and r.last.endswith(', and not to be asked again on this drive'),
            f'the box: the code on {name}, the right arrow, OK: allowed, and kept: {r.out!r}')
        say(box in flat(r.console) and on in flat(r.console) and tx(35244) in flat(r.console) and tx(31669, 'en_gb') not in flat(r.console) and 'Attempts left' not in r.console,
            '... the box is shown, and its tick, with nothing of a wrong code')
        no_arrows(r, 'the box')
    for keys, how in (([], 'the code alone'), ([RIGHT, LEFT], 'ticked and taken off'), ([UP, DOWN, LEFT], 'other arrows')):
        r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', c[-1], None),
                                                   *(press('keyboard', k) for k in keys), press('keyboard', ENTER)), what='internal', keep='yes')
        say(r.status == 0 and 'keep' not in r.out and 'asked again' not in r.out, f'the box, {how}: allowed this time only: {r.out!r}')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', c[-1], None), press('keyboard', RIGHT),
                                               press('keyboard', ENTER)), what='internal')
    say(r.status == 0 and 'keep' not in r.out and tx(35241) not in flat(r.console), 'a question that keeps nothing has no box')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', other(c[-1]), None), press('keyboard', RIGHT),
                                               idle(2), press('button', POWER)), what='internal', keep='yes')
    say(r.status == 0 and 'keep' not in r.out and on in flat(r.console),
        'a device that types ticks the box, and somebody presses the power button: allowed this time only')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', other(c[-1]), None), press('keyboard', RIGHT),
                                               press('keyboard', ENTER), idle(4), lambda c: typing('keyboard', c[-1])), what='internal', keep='yes')
    say(r.status == 0 and r.wrong == ['1'] and 'keep' not in r.out, 'a wrong code takes the tick off')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', c[-1], None), press('keyboard', RIGHT),
                                               press('keyboard', ESC), idle(2), lambda c: typing('keyboard', c[-1])), what='internal', keep='yes')
    say(r.status == 0 and 'keep' not in r.out and flat(r.console).count(box) == 2, '... and so does the key that clears')
    r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8) + press('button', POWER)), what='internal', keep='yes', tries=0)
    say(r.status == 0 and tx(35241) not in flat(r.console), 'only the power button is left: no box')
    three = [lambda c: typing('keyboard', other(c[-1])), idle(4)] * 3
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), *three, lambda c: typing('keyboard', C1), idle(4),
                                               press('button', POWER)), draw=fixed(C1, C2, C3))
    say(r.status == 0 and r.wrong == ['3'] and len(r.codes) == 3 and 'power button' in r.last,
        f'three wrong codes: then only the power button, which allows: {r.status} {r.wrong} {r.last!r}')
    say(tx(31670) in flat(r.console), 'three wrong codes: the screen says that only the power button can allow it')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), *three, lambda c: typing('keyboard', C1)),
            draw=fixed(C1, C2, C3))
    say(r.status == 1 and r.wrong == ['3'] and r.last.endswith('(3 wrong codes)'),
        f'three wrong codes and nothing more: not allowed in time: {r.status} {r.last!r}')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', other(c[-1])), idle(4),
                                               lambda c: typing('keyboard', C1)), tries=1, locked='all',
            draw=fixed(C1, C2))
    say(r.status == 1 and r.wrong == ['1'] and len(r.codes) == 1 and tx(31671) in flat(r.console),
        f'--tries 1: one wrong code, then only the power button ("all" said): {r.status} {r.wrong}')
    for why, n in (('all', 31671), ('count', 31672), ('start', 31670)):
        r = Run(mod, ['keyboard', 'button'], play_of(idle(8), typing('keyboard', C1), idle(4),
                                                   press('button', POWER)), tries=0, locked=why, draw=fixed(C1))
        say(r.status == 0 and r.codes == [] and r.wrong == ['0'] and tx(n) in flat(r.console) and
            mod.grouped(list(C1)) not in r.console and 'power button' in r.last,
            f'--tries 0 --locked {why}: no code, the screen says why, the power button allows: {r.status} {r.last!r}')

    # --- what does not count as a press
    r = Run(mod, ['button', 'keyboard'], lambda c: iter(idle(8) + [[('button', POWER, 1)]]), held={'button': {POWER}})
    say(r.status == 1, f'the power button held down from before does not allow: {r.status}')
    r = Run(mod, ['button', 'keyboard'], lambda c: iter(idle(8) + [[('button', POWER, 0)], [('button', POWER, 1)]]),
            held={'button': {POWER}})
    say(r.status == 0, f'the power button held down from before, let go and pressed: allows {r.status}')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', c[-1])), held={'keyboard': {ENTER}})
    say(r.status == 1 and r.wrong == ['0'], f'Enter held down from before does not submit: {r.status} {r.wrong}')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', c[-1]), press('keyboard', ENTER)),
            held={'keyboard': {ENTER}})
    say(r.status == 0, f'Enter held down from before, let go and pressed again: allows {r.status}')

    def with_repeat(c):
        b = typing('keyboard', c[-1])
        return b[:1] + [[('keyboard', b[0][0][1], 2)]] * 3 + b[1:]

    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), with_repeat))
    say(r.status == 0 and r.wrong == ['0'], f'the repeat of a key held down does not type: {r.status} {r.wrong}')

    # --- a device that types without seeing the screen
    rnd = random.Random(2026)

    def blind(c):
        for _ in range(40):
            for b in typing('keyboard', [rnd.choice(list(ARROW_KEY)) for _ in range(12)]) + idle(4):
                yield b

    r = Run(mod, ['keyboard', 'button'], blind)
    say(r.status == 1 and r.wrong == ['3'] and len(r.codes) == 3,
        f'random arrows and Enter, as many as a device likes: refused, 3 attempts taken: {r.status} {r.wrong}')
    no_arrows(r, 'random arrows')

    # --- the screen
    r = Run(mod, ['button'], lambda c: iter(idle(8)), what='older', detail='1.3.2\x1b[2J\x07\nnext' + 'x' * 200)
    say('\x1b[2J' not in r.console and '\x07' not in r.console and '1.3.2[2Jnext' in r.console and
        'x' * 100 not in r.console.replace('\n', '').replace('  ', ''),
        'the name of a release: shown without what acts on the screen, and not long')
    r = Run(mod, ['button'], lambda c: iter(idle(8)), what='approved', detail='LibreELEC-Hades-2.0.1.tar')
    say(mod.Texts('en_gb', LANGUAGES)(31665, 'LibreELEC-Hades-2.0.1.tar') in flat(r.console),
        'an approved update: the screen says so, with its name')
    for what, n in (('once', 31661), ('always', 31662), ('menu', 31663), ('any', 31664)):
        r = Run(mod, ['button'], lambda c: iter(idle(8)), what=what)
        say(tx(n) in flat(r.console) and tx(31660) in flat(r.console),
            f'what is asked, {what}: the screen says it')
    # (the questions of the seal: what each is about, and what a "no" does)
    for what, n in (('installer', 31770), ('line', 31771), ('nokey', 31772), ('sealfail', 31773), ('writable', 31774),
                    ('shell', 31775), ('rescue', 31776), ('internal', 31777), ('other', 31914),
                    ('boot', 31840), ('systems', 34700), ('script', 34600), ('autorun', 34664), ('protect', 34633), ('none', 34634),
                    ('clean', 34672), ('othersb', 34678)):
        detail = 'DETAIL-%s' % what
        for tries in (3, 0):
            r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8)), what=what, detail=detail, tries=tries)
            f = flat(r.console)
            text = mod.Texts('en_gb', LANGUAGES)(n, detail) if what in DETAILED else tx(n)
            say(r.status == 1 and text in f and (detail in f) == (what in DETAILED),
                f'what is asked, {what} ({tries} attempts): the screen says it, '
                f'{"with" if what in DETAILED else "without"} what it is about')
            off = what in TURNS_OFF
            ends = ((tx(31778), tx(31668)) if tries else
                    (mod.Texts('en_gb', LANGUAGES)(31779, 60), mod.Texts('en_gb', LANGUAGES)(31673, 60)))
            say((ends[0] in f, ends[1] in f) == (off, not off),
                f'{what} ({tries} attempts): the end of the question says '
                f'{"the computer turns off" if off else "nothing changes"}')
    # --- (3.0) what a question says besides what it asks
    facts = [31600, 34639, 34641, 34643]
    r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8)), what='protect', facts=','.join(map(str, facts[:3])))
    lines = r.console.split('\n')
    say(all(f'    - {tx(n)}' in lines for n in facts[:3]) and tx(34643) not in r.console,
        'the protection: each part that is turned off on a line of its own, and none that is not')
    for what, some in (('other', [34677]), ('othersb', [34679, 34681]), ('othersb', [34680]),
                       ('systems', [34701]), ('systems', [34702]), ('systems', [35202])):
        r = Run(mod, ['button'], lambda c: iter(idle(8)), what=what, detail='A-1.0.img.gz', facts=','.join(map(str, some)))
        f = flat(r.console)
        say(all(tx(n) in f for n in some) and f.index(tx(some[0])) < f.index('press the power button'),
            f'{what}: what another build does with Secure Boot, and what starts by itself, is said before how to allow it: {some}')
    r = Run(mod, ['button'], lambda c: iter(idle(8)), what='protect', facts='34639', lang='es_es')
    sp = po(os.path.join(LANGUAGES, 'resource.language.es_es', 'strings.po'))
    say(sp.get(34639, [('', '')])[0][1] in flat(r.console), 'the protection in Spanish: its parts too')
    r = Run(mod, ['button'], lambda c: iter(idle(8)), what='protect', facts='34639', lang='ru_ru')
    ru = po(os.path.join(LANGUAGES, 'resource.language.ru_ru', 'strings.po')).get(34639, [('', '')])[0][1]
    say(ru and ru not in r.console and f'    - {tx(34639)}' in r.console.split('\n'),
        f'a language whose letters the console does not have: the name of a setting in English too ({ru[:20]!r})')
    # --- (3.0) the one line of a start that asks nothing
    def said(*argv):
        out = io.StringIO()
        return mod.say(list(argv), out, LANGUAGES), out.getvalue()
    say(said('34662', '--detail', 'a, b', '--lang', 'es_es') == (0, sp.get(34662, [('', '')])[0][1] % 'a, b' + '\n'),
        'say: the line, in the language of Kodi')
    say(said('34662', '--detail', 'a\x1b[2J\n' + 'x' * 400)[1] == tx(34662) % ('a[2J' + 'x' * 296) + '\n',
        'say: one line, without what acts on the screen, and not long')
    say(said('34691', '--lang', 'es_es') == (0, sp.get(34691, [('', '')])[0][1] + '\n') and said('34691')[1] == tx(34691) + '\n',
        'say: that nothing could be looked at')
    say(all(said(*a) == (1, '') for a in ((), ('31661',), ('34662', '--detail'), ('34662', '--what', 'once'), ('x',))),
        'say: nothing but the lines that a start says')
    # --- (3.0) the devices: gone, and back under the same name
    class Dev(mod.Devices):
        pass
    folder = os.path.join(WORK, 'input')
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    seen, real = [], mod.look
    def look(path):
        seen.append(os.path.basename(path))
        return coming.pop(0)
    mod.look = look
    try:
        open(os.path.join(folder, 'event3'), 'w').close()
        gone = os.open(folder, os.O_RDONLY)   # (as an unplugged one: a read of it is an error)
        rd, wr = os.pipe()
        coming = [(gone, False, True, set()), (rd, False, True, {UP}), None]
        d = Dev(folder)
        d.refresh()
        d.refresh()
        say(seen == ['event3'] and d.any(), 'a device: looked at once')
        got = d.read(1)
        say(got == [] and not d.any(), 'a device that is unplugged: forgotten, and nothing breaks')
        d.refresh()
        os.write(wr, mod.EVENT.pack(0, 0, mod.EV_KEY, LEFT, 1) + mod.EVENT.pack(0, 0, 0, 0, 0))
        got = d.read(1)
        say(seen == ['event3'] * 2 and got == [(os.path.join(folder, 'event3'), False, True, LEFT, 1)] and
            d.held == {os.path.join(folder, 'event3'): {UP}},
            f'... plugged in again under the same name: looked at as a new one, and it types ({got})')
        os.unlink(os.path.join(folder, 'event3'))
        d.refresh()
        try:
            os.fstat(rd)
            closed = False
        except OSError:
            closed = True
        say(not d.any() and closed, 'a device whose name is gone: closed')
        os.close(wr)
        open(os.path.join(folder, 'event3'), 'w').close()
        d.refresh()
        d.refresh()
        say(len(seen) == 3 and not d.any(), 'a device that cannot answer: looked at once')
    finally:
        mod.look = real
    # (a name as long as hades-bootnext may give it, 110 characters: what tells two systems apart may be at its end)
    detail = 'W' * 40 + ' (' + 'x' * 58 + ') Boot0001'
    r = Run(mod, ['button'], lambda c: iter(idle(8)), what='boot', detail=detail)
    say(len(detail) == 110 and detail.replace(' ', '') in flat(r.console).replace(' ', ''),
        'another system: its name in full')
    r = Run(mod, ['button'], lambda c: iter(idle(8)), what='line',
            detail='BOOT_IMAGE=/KERNEL boot=UUID=1 \x1b]0;x\x07 quiet ' + 'y' * 400)
    f = flat(r.console)
    say('\x1b]0;x' not in r.console and '\x07' not in r.console and 'BOOT_IMAGE=/KERNEL boot=UUID=1 ]0;x quiet' in f and
        'y' * 258 in f.replace('\n', '').replace(' ', '') and 'y' * 259 not in f.replace('\n', '').replace(' ', ''),
        'a kernel line: shown without what acts on the screen, up to 300 characters')
    sp = po(os.path.join(LANGUAGES, 'resource.language.es_es', 'strings.po'))
    r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8)), lang='es_es')
    want = sp.get(31660, [('', '')])[0][1]
    say(bool(want) and want in flat(r.console), f'es_es: the screen in Spanish ({want[:40]!r})')
    r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8)), lang='xx_yy')
    say(tx(31660) in flat(r.console), 'a language without texts: the screen in English')
    crafted = os.path.join(WORK, 'languages')
    shutil.rmtree(crafted, ignore_errors=True)
    shutil.copytree(os.path.join(LANGUAGES, 'resource.language.en_gb'),
                    os.path.join(crafted, 'resource.language.en_gb'))
    # (en_gb/../../evil: the folder of en_gb, then out of the folder of the languages, to <work>/evil)
    for d, text in ((os.path.join(WORK, 'evil'), 'EVIL TEXT OF A CRAFTED FOLDER'),
                    (os.path.join(crafted, 'resource.language.zz_zz'), 'BAD %s %s')):
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        with open(os.path.join(d, 'strings.po'), 'w', encoding='utf-8') as f:
            f.write(f'msgctxt "#31660"\nmsgid "x"\nmsgstr "{text}"\n\nmsgctxt "#31669"\nmsgid "x"\nmsgstr "{text}"\n')
    escape = 'en_gb/../../evil'
    say(os.path.isfile(os.path.join(crafted, 'resource.language.' + escape, 'strings.po')),
        f'the language {escape!r} names a strings.po out of the folder of the languages')
    r = Run(mod, ['keyboard', 'button'], lambda c: iter(idle(8)), lang=escape, folder=crafted)
    say('EVIL' not in r.console and tx(31660) in flat(r.console), 'a language that names another folder: not read')
    r = Run(mod, ['keyboard', 'button'], play_of(idle(8), lambda c: typing('keyboard', other(c[-1]))), lang='zz_zz',
            folder=crafted)
    say(mod.Texts('en_gb', LANGUAGES)(31669, 2) in flat(r.console) and 'BAD' in r.console,
        'a translation with a wrong %: that text in English, the others as translated')

    # --- the arguments, the requests of evdev, the code
    a = mod.arguments(['60', '--what', 'once'])
    say(a is not None and (a['tries'], a['locked'], a['lang'], a['detail']) == (3, 'start', 'en_gb', ''),
        f'the arguments: what is not given is 3 attempts, "start", en_gb: {a}')
    bad = (['60', '--what', 'nope'], ['60', '--what', 'once', '--tries', 'x'], ['x', '--what', 'once'],
           ['60', '--what', 'once', '--locked', 'never'], ['60', '--bogus', '1', '--what', 'once'],
           ['60', '--what'], ['60'], ['60', '--what', 'protect', '--facts', '31661'],
           ['60', '--what', 'protect', '--facts', '34639,x'])
    say(all(mod.arguments(b) is None for b in bad), 'arguments that are not right: none taken')
    say((mod.ioc(2, 0x02, 8), mod.ioc(2, 0x07, 64), mod.ioc(2, 0x20, 4), mod.ioc(2, 0x21, 96), mod.ioc(2, 0x18, 96)) ==
        (0x80084502, 0x80404507, 0x80044520, 0x80604521, 0x80604518) and (mod.KEY_MAX + 8) // 8 == 96,
        'EVIOCGID, EVIOCGPHYS(64), EVIOCGBIT(0), EVIOCGBIT(EV_KEY), EVIOCGKEY: as linux/input.h makes them')
    codes = [mod.new_code() for _ in range(10)]
    say(all(len(c) == 12 and set(c) <= set(ARROW_KEY) for c in codes), 'the code: 12 arrows of the four')
    say(len({''.join(c) for c in codes}) == 10 and set().union(*codes) == set(ARROW_KEY),
        'the code: 10 drawn, all different, every arrow drawn')
    say('secrets.choice' in inspect.getsource(mod.new_code) and 'random' not in inspect.getsource(mod.new_code),
        'the code: drawn by secrets')
    font_checks(mod, say)


def shown(c):
    """a character that the console's font has: code page 437 (as the default map of the kernel's console,
    drivers/tty/vt/cp437.uni, which also gives the four arrows to the glyphs 0x18 to 0x1b)"""
    return c in ARROW_KEY or c.encode('cp437', 'ignore') != b''


def strings_and_init(say):
    """the texts of the screen in the add-on, and the questions of the init (not of the program's version)"""
    mod = load(SOURCE, 'hades_confirm_texts')
    en = po(os.path.join(LANGUAGES, 'resource.language.en_gb', 'strings.po'))
    say(all(len(en.get(n, [])) == 1 and en[n][0] == (mod.TEXTS[n], '') for n in IDS),
        f'en_gb: #31660 to #31674, #31770 to #31779 and {", ".join(f"#{n}" for n in IDS[25:])} once each, msgid as the screen has it, msgstr empty')
    for n in IDS:
        if len(en.get(n, [])) == 1 and en[n][0][0] != mod.TEXTS[n]:
            print(f'  #{n}: {en[n][0][0]!r}\n   screen: {mod.TEXTS[n]!r}')
    # (Spanish always; every other language that has any text that is of the console alone, all of them as Spanish. One
    # whose letters the console's font does not have has none of those, and there the console is all in English, whatever it
    # has for the settings; it has all the others, for the screens that are drawn: one language at a time)
    others = sorted(d[len('resource.language.'):] for d in os.listdir(LANGUAGES) if d.startswith('resource.language.')
                    and d[len('resource.language.'):] not in SPANISH + ('en_gb',))
    has = {d: set(po(os.path.join(LANGUAGES, f'resource.language.{d}', 'strings.po'))) & set(IDS) for d in others}
    langs = list(SPANISH) + [d for d in others if has[d] & SCREEN_ONLY]
    english = [d for d in others if has[d] and d not in langs]
    print(f'the languages with the texts of the screen: {" ".join(langs)}')
    mixed = [(d, n) for d in english for n in IDS if mod.Texts(d, LANGUAGES)(n) != mod.Texts('en_gb', LANGUAGES)(n)]
    say(len(english) > 40 and not mixed, f'the screen all in English in the {len(english)} languages that have only what is'
        f' shown elsewhere too: {mixed[:5]}')
    drawn = [n for n in IDS if n not in SCREEN_ONLY]
    for lang in english:
        tr = po(os.path.join(LANGUAGES, f'resource.language.{lang}', 'strings.po'))
        bad = [n for n in drawn if len(tr.get(n, [])) != 1 or tr[n][0][0] != mod.TEXTS[n] or not tr[n][0][1] or
               re.findall(r'%[sd]', tr[n][0][1]) != re.findall(r'%[sd]', mod.TEXTS[n])]
        say(not bad, f'{lang}: what a drawn question says, each of it once, translated and with the same % as in English: {bad[:5]}')
    for lang in langs:
        tr = po(os.path.join(LANGUAGES, f'resource.language.{lang}', 'strings.po'))
        ok = all(len(tr.get(n, [])) == 1 for n in IDS)
        say(ok, f'{lang}: each of them once too')
        if not ok:
            continue
        say(all(tr[n][0][0] == mod.TEXTS[n] for n in IDS), f'{lang}: the msgids are the English ones')
        say(all(tr[n][0][1] for n in IDS), f'{lang}: every one translated')
        say(all(sorted(re.findall(r'%[sd]', tr[n][0][1])) == sorted(re.findall(r'%[sd]', mod.TEXTS[n])) for n in IDS),
            f'{lang}: the same % as in English')
        bad = [(n, c) for n in IDS for c in tr[n][0][1] if not shown(c)]
        say(not bad, f'{lang}: every character can be shown by the console font (code page 437): {bad[:5]}')
        t = mod.Texts(lang, LANGUAGES)
        say(all(t(n) == tr[n][0][1] for n in IDS if '%' not in tr[n][0][1]), f'{lang}: the program reads them so')
    bad = [(n, c) for n in IDS for c in mod.TEXTS[n] if not shown(c)]
    say(not bad, f'English: every character can be shown by the console font (code page 437): {bad[:5]}')
    init = open(INIT, encoding='utf-8').read()
    calls = re.findall(r'hades_confirm ("\$what"|[a-z]+)', init)
    whats = set(re.findall(r'^\s+what=([a-z]+)$', init, re.M))
    names = {c for c in calls if c != '"$what"'} | (whats if '"$what"' in calls else set())
    say(names == set(mod.WHAT), f'the init asks what the program knows, each of it: {sorted(names)}')
    say(not re.search(r'hades_confirm "[A-Za-z ]', init), 'the init asks no sentence of its own')
    say(re.search(r'hades-confirm 60 --what "\$1" --detail "\$2" --facts "\$3" \\\n\s+--lang "\$\(hades_confirm_lang\)" '
                  r'--tries \$tries --locked \$why\$drawn \$\{4:\+--keep "\$4"\} >\$log 2>&1', init) is not None,
        'the init asks for 60 seconds, with what, the release, the language and the attempts')
    # (what the settings tell a person to do there is what the screen asks, #31667: the power button, or the code and
    # then OK or Enter, which the code needs, within the seconds of the init)
    secs = re.search(r'hades-confirm (\d+) --what', init)
    wants = ('power button', 'arrows of a keyboard or of a remote and then', 'OK or Enter',
             f'{secs.group(1) if secs else "?"} seconds')
    bad = [n for n in ASKED_IN_SETTINGS if len(en.get(n, [])) != 1 or not all(w in en[n][0][0] for w in wants)]
    say(not bad, 'en_gb: the settings that send a person to the screen say the power button, or the code and then OK '
        f'or Enter, within the seconds of the init: {bad}')


failed = 0


def say(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


# the mutations of the program: each must fail a check
MUTANTS = {
    'P1 the power key of any device': ('    power = bus == BUS_HOST and KEY_POWER in keys and '
                                       'place.startswith(POWER_BUTTON_PLACES)\n', '    power = KEY_POWER in keys\n'),
    'P2 any power key on the host bus': ('    power = bus == BUS_HOST and KEY_POWER in keys and '
                                         'place.startswith(POWER_BUTTON_PLACES)\n',
                                         '    power = bus == BUS_HOST and KEY_POWER in keys\n'),
    'P3 any 12 arrows': ("            if hmac.compare_digest(''.join(self.typed).encode(), ''.join(self.code).encode()):\n",
                         '            if True:\n'),
    'P4 OK before the 12th arrow takes an attempt': ('        elif code in SUBMIT and len(self.typed) == len(self.code):\n',
                                                     '        elif code in SUBMIT:\n'),
    'P5 no end to the attempts': ('            self.left -= 1\n', '            self.left -= 0\n'),
    'P6 no power button once no attempt is left': ('                if power:\n',
                                                   '                if power and q.code is not None:\n'),
    'P7 the code on the standard output': ("            out += '      ' + grouped(q.code) + '\\n\\n' + self.box(q)\n",
                                           "            out += '      ' + grouped(q.code) + '\\n\\n' + self.box(q)\n"
                                           "            print(''.join(q.code))\n"),
    'P8 a short code': ('CODE_LENGTH = 12\n', 'CODE_LENGTH = 6\n'),
    'P9 a fixed code': ('    return [secrets.choice(sorted(ARROWS.values())) for _ in range(CODE_LENGTH)]\n',
                        '    return [sorted(ARROWS.values())[0]] * CODE_LENGTH\n'),
    'P10 a virtual device': ('    if bus == BUS_VIRTUAL:\n        return False, False\n',
                             '    if False:\n        return False, False\n'),
    'P11 a key held down from before': ('            if value != 1 or key in held:\n', '            if value != 1:\n'),
    'P12 the repeat of a key': ('            if value != 1 or key in held:\n', '            if key in held:\n'),
    'P13 the name of a release as it came': ("    return ''.join(c for c in text if c.isprintable())[:most]\n",
                                             '    return text[:most]\n'),
    'P14 the wrong codes not said to the init': ("    out.write('wrong %d\\n' % q.wrong)\n", "    out.write('wrong 0\\n')\n"),
    'P15 the attempts of --tries not taken': ("    q = Question(args['tries'], draw, args['keep'] == 'yes')\n",
                                               "    q = Question(TRIES, draw, args['keep'] == 'yes')\n"),
    'K1 the box ticked before the code is': ('            if len(self.typed) < len(self.code):\n                self.typed.append(ARROWS[code])\n            elif self.offers',
                                             '            if len(self.typed) < len(self.code):\n                self.typed.append(ARROWS[code])\n            if self.offers'),
    'K2 the tick of a device kept by the power button': ("                    status, said = 0, 'allowed with the power button of the computer (%s)' % os.path.basename(p)\n",
                                                         "                    status, said, kept = 0, 'allowed with the power button of the computer (%s)' % os.path.basename(p), q.kept\n"),
    'K3 a wrong code leaves the tick': ('            self.typed, self.kept = [], False\n            self.code =', '            self.typed = []\n            self.code ='),
    'K4 a box in every question': ("draw, args['keep'] == 'yes')\n", 'draw, True)\n'),
    'K5 the box of a tick that is not drawn again': ('                self.kept = not self.kept\n                self.changed = True\n', '                self.kept = not self.kept\n'),
    'K6 the left arrow ticks too': (' and self.kept != (code == TICK):\n', ':\n'),
    'P16 any folder of languages': ("        if lang != 'en_gb' and re.fullmatch(r'[a-z]{2,3}_[a-z]{2}', lang or ''):\n",
                                    "        if lang != 'en_gb':\n"),
    'P17 a random that is not for secrets': ('    return [secrets.choice(sorted(ARROWS.values())) for _ in range(CODE_LENGTH)]\n',
                                             '    import random\n'
                                             '    return [random.choice(sorted(ARROWS.values())) for _ in range(CODE_LENGTH)]\n'),
    'P18 a question whose "no" turns the computer off says that nothing changes': (
        "TURNS_OFF = {'installer', 'line', 'nokey', 'sealfail', 'rescue', 'internal'}\n", 'TURNS_OFF = set()\n'),
    'P19 every question says that the computer turns off': (
        'ENDS = {False: (31668, 31673), True: (31778, 31779)}', 'ENDS = {False: (31778, 31779), True: (31778, 31779)}'),
    'P20 the kernel line and the step not shown': (
        "DETAILED = {'other', 'approved', 'older', 'line', 'sealfail', 'writable', 'shell', 'rescue', 'boot', 'systems', 'script',\n"
        "            'autorun', 'clean', 'othersb'}", "DETAILED = {'approved', 'older'}"),
    'P23 the parts of the protection not said': (
        "args['locked'], args['facts'])\n    font = ", "args['locked'])\n    font = "),
    'P24 any text of the screen as a fact': (
        "            if not all(n.isdigit() and int(n) in FACTS for n in value.split(',') if n):\n",
        "            if not all(n.isdigit() for n in value.split(',') if n):\n"),
    'P25 any text of the screen said': (' or int(argv[0]) not in SAID', ''),
    'P26 a device that comes back under its name is not looked at': (
        "            except OSError:\n                self.forget(p)\n", "            except OSError:\n                self.seen[p] = None\n"),
    'P27 a device whose name is gone stays': (
        '        for p in [p for p in self.seen if os.path.basename(p) not in names]:\n', '        for p in []:\n'),
    'P28 the name of a setting in letters that the console does not have': (
        '            if not self.local.get(31660):\n', '            if False:\n'),
    'P29 the rows without what the question says besides': (
        "        top = '\\n' + self.para(t(31660)) + self.para(self.asked) + self.facts\n",
        "        top = '\\n' + self.para(t(31660)) + self.para(self.asked)\n"),
    'P22 a truncated file digest': ("LONG = {'other', 'line',", "LONG = {'line',"),
    'P21 the end of the question for the power button alone as for the code': (
        "            out += self.para(t(self.ends[1], left))\n", "            out += self.para(t(31673, left))\n"),
    'F1 the font not put back': ('        font.back()\n', '        pass\n'),
    'F2 a font changed where the font of now cannot be read': (
        "            return False  # (a console that is not the kernel's, or a font that cannot be put back as it is)\n",
        '            width, height, count = 8, 16, 256\n'),
    'F3 a font changed where it is TER16x32 already': ('        if height >= 32:\n', '        if False:\n'),
    'F4 the size of the screen not looked at': ('            fits = got_rows >= rows and got_columns >= columns\n',
                                                '            fits = True\n'),
    'F5 the font put back only when the question ends': (
        "    try:\n        return ask(devices, screen, q, args['seconds'], out, clock, drawn)\n    finally:\n        font.back()\n",
        "    status = ask(devices, screen, q, args['seconds'], out, clock, drawn)\n    font.back()\n    return status\n"),
    'F6 no way back where the font of before cannot be set': (
        "                self.op(KD_FONT_OP_SET_DEFAULT)  # (the kernel's font for this screen: the one it started with)\n",
        '                pass\n'),
    'F7 no text before the font': (
        "        self.console.write('\\033[H\\033[J\\033[30;40m.\\033[m\\033[H\\033[J')\n        self.console.flush()\n"
        "        data = ", '        data = '),
    'F9 only blank text before the font (dummycon ignores it)': (
        "        self.console.write('\\033[H\\033[J\\033[30;40m.\\033[m\\033[H\\033[J')\n",
        "        self.console.write('\\033[H\\033[J')\n"),
    'F10 no wait for fbcon': ('FONT_TRIES, FONT_WAIT = 100, 0.01', 'FONT_TRIES, FONT_WAIT = 1, 0.01'),
    'F11 a wait for fbcon of ten seconds': ('FONT_TRIES, FONT_WAIT = 100, 0.01', 'FONT_TRIES, FONT_WAIT = 1000, 0.01'),
    'F12 the dot left on the screen': (
        "        self.console.write('\\033[H\\033[J\\033[30;40m.\\033[m\\033[H\\033[J')\n",
        "        self.console.write('\\033[H\\033[J\\033[30;40m.\\033[m')\n"),
    'F13 a wait for fbcon on any console': ('                if e.errno != errno.ENOSYS or not left:\n',
                                            '                if not left:\n'),
    'F8 the rows without the line of what was typed': (
        "        return top.count('\\n') + max(code.count('\\n'), locked.count('\\n')) + 1\n",
        "        return top.count('\\n') + max(code.count('\\n'), locked.count('\\n'))\n"),
}

checks(load(SOURCE, 'hades_confirm'), say)
strings_and_init(say)
for name, (old, new) in MUTANTS.items():
    if SOURCE.count(old) != 1:
        say(False, f'mutation {name}: its text is {SOURCE.count(old)} times in the program (must be once)')
        continue
    caught = []
    try:
        with redirect_stdout(io.StringIO()):
            checks(load(SOURCE.replace(old, new), 'mutant_' + name.split()[0]),
                   lambda ok, what: caught.append(what) if not ok else None)
    except Exception as e:  # a mutant that breaks the program is caught as well
        caught.append(f'{type(e).__name__}: {e}')
    say(bool(caught), f'mutation {name} caught: {caught[0] if caught else "by no check"}')
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
