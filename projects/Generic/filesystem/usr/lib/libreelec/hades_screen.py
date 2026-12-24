# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""A screen before the interface for the programs in Python that show one (hades-confirm, the restore of a backup): the
scenes of hades-picture (packages/sysutils/hades-picture, src/screens.h), over the text that they write on the console
all the same. Where a screen cannot be drawn, or its program ends, that text is what shows, and nothing here fails.

    screen = Screen(lang)                       draws nothing yet; its first scene is shown by show()
    screen.show(line, ...)                      each line a tuple: its word and its fields. False: not drawn
    screen.end(word, ...)                       "text": the console again; "next": another screen follows; "start",
                                                "fit" or "stretch", picture: the picture of the start
What a line has goes to that program through a pipe, never to a file: a code of hades-confirm is only on the display."""

import os
import select
import subprocess
import time

PROGRAM = '/usr/bin/hades-picture'
KIT = '/usr/share/hades-picture'
FUNCTIONS = '/usr/lib/libreelec/functions'
UP = 3.0  # the longest wait for the first drawing, and for the end, in seconds


def ask_functions(what, functions=FUNCTIONS):
    """what a function of the screens of the shell scripts says (screen_can, screen_lang): (status, text)"""
    try:
        got = subprocess.run(['/bin/sh', '-c', '. "$1" && $2', 'sh', functions, what], stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=10, check=False)
    except (OSError, subprocess.SubprocessError):
        return 1, ''
    return got.returncode, got.stdout.decode('utf-8', 'replace').strip()


def can():
    """whether a screen can be drawn, and is wanted (screen_can of the shell scripts)"""
    return ask_functions('screen_can')[0] == 0


def language():
    """the language of the person (screen_lang of the shell scripts)"""
    return ask_functions('screen_lang')[1] or 'en_gb'


def text(program=PROGRAM):
    """the console shows its text, where a program left its last screen on the displays ("next")"""
    try:
        subprocess.run([program, 'screen', '-'], input=b'end text\n', stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=10, check=False)
    except (OSError, subprocess.SubprocessError):
        pass


def word(field):
    """a field of a line: nothing in it ends the line or begins another field"""
    return ''.join(' ' if c in '\t\r\n' else c for c in str(field))


class Screen:
    def __init__(self, lang='en_gb', program=PROGRAM):
        self.lang, self.program, self.run, self.up = lang, program, None, False

    def start(self):
        try:
            self.run = subprocess.Popen([self.program, 'screen', '-'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, close_fds=True)
        except (OSError, ValueError):
            self.run = None

    def alive(self):
        """whether the program that draws is still there"""
        return self.run is not None and self.run.poll() is None

    def gone(self):
        """the program has ended, or does not answer: the console shows its text"""
        run, self.run, self.up = self.run, None, False
        if run is None:
            return
        run.kill()
        run.wait()
        for f in (run.stdin, run.stdout):
            try:
                f.close()
            except OSError:
                pass
        try:
            subprocess.run([self.program, 'text'], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, timeout=10, check=False)
        except (OSError, subprocess.SubprocessError):
            pass

    def send(self, text):
        try:
            # (Python ignores SIGPIPE: a program that ended is an error here, and not the end of this one)
            self.run.stdin.write(text.encode('utf-8', 'replace'))
            self.run.stdin.flush()
            return True
        except (OSError, ValueError):
            self.gone()
            return False

    def says(self, seconds):
        """something that the program says within those seconds; b'' at its end, None when it says nothing"""
        if not select.select([self.run.stdout], [], [], seconds)[0]:
            return None
        return os.read(self.run.stdout.fileno(), 64)

    def show(self, *lines, layout='ring'):
        if self.run is None:
            if self.up is None:
                return False
            self.start()
        if self.run is None or self.run.poll() is not None:
            if self.run is not None:
                self.gone()
            self.up = None  # (once is enough)
            return False
        text = f'layout\t{layout}\nlang\t{word(self.lang)}\n'
        text += ''.join('\t'.join(word(f) for f in line) + '\n' for line in lines) + 'show\n'
        if not self.send(text):
            self.up = None
            return False
        if not self.up:
            if not self.says(UP):
                self.gone()
                self.up = None
                return False
            self.up = True
        return True

    def end(self, *words):
        if self.run is None:
            return
        if not self.send('end ' + ' '.join(words) + '\n'):
            return
        until = time.monotonic() + UP
        while self.run.poll() is None and time.monotonic() < until:
            time.sleep(0.02)
        if self.run.poll() is None:
            self.gone()
            return
        self.run.stdin.close()
        self.run.stdout.close()
        self.run, self.up = None, False
