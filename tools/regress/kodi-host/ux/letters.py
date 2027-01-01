#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""letters.py <Kodi source>: the letters that a list has, to go through them with its scroll bar (guilib/HadesLetters.*),
with names in Latin, Greek, Cyrillic, Japanese, Korean, Arabic and Chinese, and with the table by which Kodi sorts them.

Each of the changes listed below must make the same checks fail."""
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from with_changes import run  # noqa: E402

HEAD, CODE = 'guilib/HadesLetters.h', 'guilib/HadesLetters.cpp'
CHANGES = tuple((CODE, old, new) for old, new in (
    ('(letter < 0x80 && !Between(letter, L\'A\', L\'Z\')', '(letter < 0x30 && !Between(letter, L\'A\', L\'Z\')'),
    ('Between(letter, 0x80, 0xBF) ||', ''),
    ('Between(letter, 0x0660, 0x0669) ||', ''),
    (' || Between(letter, 0x06F0, 0x06F9) ||', ' ||'),
    ('Between(letter, 0x2000, 0x2BFF) ||', ''),
    ('Between(letter, 0x3000, 0x303F) ||', ''),
    ('Between(letter, 0xFF01, 0xFF20);', 'false;'),
    ('Between(letter, 0x3400, 0x9FFF) ||', ''),
    ('Between(letter, 0xF900, 0xFAFF) ||', ''),
    ('Between(letter, 0x20000, 0x3FFFF);', 'false;'),
    ('L"ぁかさたなはまゃらゎ"', 'L"あかさたなはまやらわ"'),
    ('ROWS[next - FROM.begin() - 1]', 'ROWS[next - FROM.begin()]'),
    ('L"ㄱㄱㄴㄷㄷㄹ', 'L"ㄱㄲㄴㄷㄸㄹ'),
    ('/ 588', '/ 589'),
    ('return {Upper(letter), Upper(letter)};', 'return {letter, letter};'),
    ('return {RowOfKana(letter), RowOfKana(letter)};', 'return {letter, letter};'),
    ('RowOfKana(letter - KATAKANA) + KATAKANA', 'RowOfKana(letter - KATAKANA)'),
    ('letter == 0x0622 || ', ''),
    (' || letter == 0x0671', ''),
    ('if (Between(letter, 0x10D0, 0x10FF))', 'if (false)'),
    ('return {0x0627, 0x0627};', 'return {letter, letter};'),
    ('if (as == 0xFFFD) // outside what is weighed\n    return {letter, letter};', ''),
    ('return {as, Upper(letter)};', 'return {as, as};'),
    ('if (as > L\'z\' && as < 0x80)', 'if (false)'),
    ('as != Upper(letter)};', 'false};'),
    ('return {as, as, as', 'return {Upper(letter), Upper(letter), as'),
    ('if (text.empty())\n      continue;', ''),
    ('if (letters.back().key == own)\n        continue;', ''),
    ('of = {own, own};', 'continue;'),
    ('had.clear(); // the alphabet again: the folders came first', ';'),
    ('static_cast<int>(item), of.key, of.shown', '0, of.key, of.shown'),
    ('std::ranges::upper_bound(letters, item', 'std::ranges::lower_bound(letters, item'),
    ('at + 1 < static_cast<int>(letters.size()) ? at + 1 : -1', 'at + 1'),
    ('if (at >= 0 && item > letters[at].row)\n    return at;', ''),
    ('at >= 0 && item >', 'at >= 0 && item >='),
    ('std::max(at - 1, -1)', 'at - 1'),
    ('current - fit / 2', 'current'),
    ('letters - fit)', 'letters)'),
    ('std::max(0, std::min', '(0, std::min'),
))



def tables(source):
    """What Kodi knows of letters, cut from its file: their capitals, and as what each one is sorted"""
    code = (source / 'xbmc/utils/StringUtils.cpp').read_text(encoding='utf-8')
    capitals = '\n'.join(re.search(cut, code, re.S)[0] for cut in (
        r'static constexpr wchar_t unicode_lowers\[\].*?\};', r'static const wchar_t unicode_uppers\[\].*?\};',
        r'int compareWchar .*?\n\}', r'wchar_t toupperUnicode.*?\n\}'))
    weights = code[code.index('static const uint16_t plane00[]'):code.index('wchar_t CollationWeight(')]
    weights = re.sub(r'(?s)namespace\n\{\n// True when.*?\} // namespace\n', '', weights)
    return capitals, weights


with tempfile.TemporaryDirectory() as folder:
    check = Path(folder) / 'letters_test.cpp'
    text = Path(__file__).with_name('letters_test.cpp').read_text(encoding='utf-8')
    for mark, cut in zip(('//CAPITALS', '//WEIGHTS'), tables(Path(sys.argv[1]))):
        assert text.count(mark) == 1 and cut
        text = text.replace(mark, cut)
    check.write_text(text, encoding='utf-8')
    run((HEAD, CODE), CHANGES, check)
