# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The opening and the credits of an episode, and what is offered over them (video/EpisodeEnding.h), and the changes of the
code that these checks are to see."""

from pathlib import Path
import subprocess
import sys
import tempfile

HEADER = 'video/EpisodeEnding.h'
# What it takes of Kodi to fold a text
CONVERTER = r'''#pragma once
#include <codecvt>
#include <locale>
#include <string>
struct CCharsetConverter
{
  std::wstring_convert<std::codecvt_utf8<wchar_t>> turn;
  bool utf8ToW(const std::string& text, std::wstring& wide, bool = false)
  { try { wide = turn.from_bytes(text); return true; } catch (...) { return false; } }
  bool wToUTF8(const std::wstring& wide, std::string& text, bool = false)
  { try { text = turn.to_bytes(wide); return true; } catch (...) { return false; } }
};
inline CCharsetConverter g_charsetConverter;
'''
CHANGES = {
    'any part of a name is an opening': ('DETAIL::IsIntro(names.front())', 'std::ranges::any_of(names, DETAIL::IsIntro)'),
    'the number of a chapter is a part of its name': ('while (!words.empty() && isNumber(words.back()))', 'while (false)'),
    'and what counts it too': ('!COUNTED.contains(joined)', 'true'),
    'the case of a name counts': ('KODI::UTILS::Fold(text.substr(begin, end - begin))', 'text.substr(begin, end - begin)'),
    'what stands between two names does not': ('":|/()[]{}\\""', '"\\""'),
    'an opening may be anywhere': ('chapters[i].start <= total * 0.4', 'true'),
    'and as long as an act': ('length(i) <= LONGEST_INTRO', 'true'),
    'or a moment': ('length(i) >= SHORTEST_CHAPTER && length(i) <= LONGEST_INTRO', 'length(i) <= LONGEST_INTRO'),
    'the credits may be in the first half': ('chapters[i].start >= total * 0.5', 'true'),
    'and as long as they want': ('length(i) <= total * 0.25', 'true'),
    'the song of the end is left out': ('for (; i > 0 && isCredits(i - 1)', 'for (; false && isCredits(i - 1)'),
    'the end of the story comes with them': (' && length(i - 1) <= LONGEST_LAST; --i)', '; --i)'),
    'a clip has credits': ('if (total < SHORTEST_VIDEO)', 'if (false)'),
    'the last seconds are always as many': ('std::clamp(total * 0.02, 10.0, 30.0)', '30.0'),
    'a file cut in even pieces has credits': (' && !DETAIL::AreEven(chapters)', ''),
    'and one with names a last chapter without': (' && DETAIL::AreNameless(chapters)', ''),
    'a last chapter may be long': ('std::min(LONGEST_LAST, total * 0.15)', 'total'),
    'skipping goes to the opening itself': ('static_cast<int>(i) + 2', 'static_cast<int>(i) + 1'),
    'what is set is not looked at': ('if (facts.mode != Mode::NO && facts.free)', 'if (facts.free)'),
    'it is over whatever is there': ('if (facts.mode != Mode::NO && facts.free)', 'if (facts.mode != Mode::NO)'),
    'an OK for the video is taken': ('now - m_since >= SETTLE', 'true'),
    'the first look is not kept': ('    if (card == Card::NONE || m_shown == Card::NONE ||', '    if ('),
    'what was put away comes back': ('(m_shown == Card::INTRO ? m_noIntro : m_noNext) = true;', ';'),
    'putting one away puts both': ('(m_shown == Card::INTRO ? m_noIntro : m_noNext) = true;', 'm_noIntro = m_noNext = true;'),
    'and for ever': ('    m_noIntro = m_noNext = false;\n', ''),
    'an add-on offers it too': ('    if (facts.other)\n', '    if (false)\n'),
    'its button over the opening counts for the end': ('(ends ? m_noNext : m_noIntro) = true;', 'm_noNext = m_noIntro = true;'),
    'it goes on by itself where it was not asked to': ('m_goesOn = facts.mode == Mode::GO_ON && ends', 'm_goesOn = ends'),
    'the end is over a moment before it': ('time >= m_moments.last.from);', 'm_moments.last.Holds(time));'),
    'it goes on from the middle': ('Mode::GO_ON && ends &&', 'Mode::GO_ON &&'),
    'beside a list': ('facts.follows && !facts.listed && !m_noNext &&', 'facts.follows && !m_noNext &&'),
    'after Back': ('!facts.listed && !m_noNext &&\n', '!facts.listed &&\n'),
    'and with nobody there': ('               m_alone < ALONE;', '               true;'),
    'a list asks whether anybody is there': ('Mode::GO_ON && !facts.listed && m_alone >= ALONE', 'Mode::GO_ON && m_alone >= ALONE'),
    'a touch is not seen': ('      m_before = m_alone = 0;\n    else', '      m_alone = m_before + 1;\n    else'),
    'the ones before are not counted': ('    if (m_byItself)\n      m_before = m_alone;', '    if (m_byItself)\n      m_before = 0;'),
    'one that was chosen is counted': ('    else if (now - m_begun > std::chrono::seconds(10))\n      m_before = 0;\n', ''),
    'a video that begins twice forgets them': ('now - m_begun > std::chrono::seconds(10)', 'true'),
    'there is a card with no time left': (' && facts.total - facts.time > 1.0', ''),
    'the next one is looked for late': ('AHEAD = 90.0', 'AHEAD = 5.0'),
    'and from the beginning': ('AHEAD = 90.0', 'AHEAD = 900.0'),
}


def failures(xbmc, edit=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in (HEADER, 'utils/FoldText.h', 'utils/FoldText.cpp'):
            text = (xbmc / name).read_text(encoding='utf-8')
            if edit and name == HEADER:
                if text.count(edit[0]) != 1:
                    raise ValueError(f'expected once: {edit[0]!r}')
                text = text.replace(*edit)
            (work / name).parent.mkdir(exist_ok=True)
            (work / name).write_text(text, encoding='utf-8')
        (work / 'utils/CharsetConverter.h').write_text(CONVERTER)
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-w' if edit else '-Werror', '-Wno-deprecated-declarations',
                        '-I', work, Path(__file__).with_suffix('.cpp'), work / 'utils/FoldText.cpp', '-o', work / 'ending'], check=True)
        return subprocess.run([work / 'ending'], timeout=60, capture_output=edit is not None).returncode


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve() / 'xbmc'
    code = failures(root)
    if code or '--quick' in sys.argv:
        sys.exit(code)
    missed = [name for name, edit in CHANGES.items() if not failures(root, edit)]
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
