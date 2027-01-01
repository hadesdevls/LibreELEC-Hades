#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
'''rtl_test.py: how the window of the installer for Linux orders and joins the letters of Arabic, Hebrew and Persian, against fribidi.

  rtl_test.py [number]   that many made up lines (20000), and every text of those languages that the installer has, with the marks of their
                         names; NOT-RUN without libfribidi.so.0 (exit 77)
'''
import ctypes
import importlib.util
import os
import random
import re
import sys

INSTALLER = os.environ.get('INSTALLER') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'hades-installer-linux',
                                                        'LibreELEC-Hades-Installer.py')
LEFT, RIGHT = 0x110, 0x111  # (FRIBIDI_TYPE_LTR and _RTL)
# letters that join, that join one side alone, none; Hebrew; Latin; digits; marks of each kind; spaces; what is not seen
LETTERS = 'بتسعيكلمنه' 'اأإآدرزو' 'پچگکی' 'ژ' 'ء' 'אבגשת' 'abcXYZ' '0123456789' '.,:;/+-%$#()[]{}<>«»"\'!?،؛؟–…' + ' ' * 12 + '\u200e\u200f\u200c\u0640'


def main(count):
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location('installer', INSTALLER)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    try:
        lib = ctypes.CDLL('libfribidi.so.0')
    except OSError as e:
        print(f'NOT-RUN: {e}')
        return 77

    def theirs(text, base):
        long = len(text)
        a, b, way = (ctypes.c_uint32 * (long + 1))(*map(ord, text)), (ctypes.c_uint32 * (long + 1))(), ctypes.c_uint32(RIGHT if base else LEFT)
        if not lib.fribidi_log2vis(a, long, ctypes.byref(way), b, None, None, None) and long:
            raise SystemExit('fribidi_log2vis failed')
        # (it leaves a letter of width nought where two became one, and the marks that are not seen)
        return ''.join(map(chr, b[:long])).translate({x: None for x in (0xFEFF, 0x200B, 0x200C, 0x200D, 0x200E, 0x200F)})

    def compare(what, lines):
        wrong = [(x, theirs(x, b), m.as_seen(m.joined(x), b)) for x, b in lines if theirs(x, b) != m.as_seen(m.joined(x), b)]
        print(f'{"FAIL" if wrong else "ok"}: {what}: {len(lines)} lines as fribidi orders and joins them' + (f'; NOT {len(wrong)}, as {wrong[0]!a}' if wrong else ''))
        return bool(wrong)

    r = random.Random(7)
    made = [(''.join(r.choice(LETTERS) for _ in range(r.randint(1, 40))), r.randint(0, 1)) for _ in range(count)]
    bad = compare('made up', made)
    m.PIECES, texts = True, []
    for language in m.LEFTWARD:
        m.LANGUAGE = language
        for key, forms in m.TEXTS.get(language, {}).items():
            for form in forms if isinstance(forms, tuple) else (forms,):
                shown = m.fill(form, *['64.0 GB', 'C:', '/dev/sdb', '3.0.1', 'Samsung SSD 990 PRO', 'x'][:len(set(re.findall(r'\{(\d)', form)))])
                # (the marks of the vowels go before: Tk would put them beside their letter)
                texts += [(re.sub('[\u064b-\u065f\u0670]', '', x), 1) for x in shown.split('\n') if x]
    bad = compare('the texts of the installer', texts) or bad
    print('FAILED' if bad else 'ALL PASSED')
    return int(bad)


if __name__ == '__main__':
    sys.exit(main(int(sys.argv[1]) if sys.argv[1:] else 20000))
