#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Run the patched reader's play item and presentation logic on the host."""
from pathlib import Path
import re
import subprocess
import sys


def require(condition, reason):
    if not condition:
        raise SystemExit(reason)


def method(source, name):
    signature = rf'^(?:static )?(?:void|int|int64_t|uint32_t) {name}\([^;{{]*\)\n\{{.*?^\}}$'
    found = re.findall(signature, source, flags=re.MULTILINE | re.DOTALL)
    require(len(found) == 1, 'expected one definition of ' + name)
    return found[0]


def section(source, start, end):
    first = source.index(start)
    return source[first:source.index(end, first + len(start))].strip()


def generate(source):
    # Keep the calls at the boundaries as well as the implementations. A test
    # calling _find_next_playmark with a constant of its own misses the fault.
    sections = {
        'state': section(source, 'uint64_t       next_mark_pos;', 'BDJ_MARK_RECEIPT mark_receipt;'),
        'queue': section(source, 'uint8_t         bdj_pt_enabled;', '/* What the application'),
        'constants': section(source, '/* kinds of held items', 'static int  _bdj_pt_active'),
        'opening': section(method(source, '_open_playlist'), '_find_next_playmark(', '_preload_subpaths('),
        'change': section(method(source, '_process_psr_change_event'),
                          'case PSR_CHAPTER:', '/* stream selection */'),
        'marks': section(source, '#define MARKS_PASSED_AT_POSITION', '/*\n * seeking and current position'),
        'reader': '\n\n'.join(method(source, name) for name in (
            '_update_chapter_psr', '_bdj_pt_active', '_bdj_pt_deliver', '_bdj_pt_release',
            '_bdj_pt_next_seq', '_bdj_pt_push', '_bdj_event', '_close_bdj')),
        'request': '\n\n'.join(method(source, name) for name in (
            'bd_seek_playitem', 'bdpriv_seek', '_play_playlist_at')),
    }
    code = Path(__file__).with_name('marks_test.c').read_text()
    for label, fragment in sections.items():
        tag = '/* ' + label + ' */'
        require(code.count(tag) == 1 and fragment, 'missing section ' + label)
        code = code.replace(tag, fragment)
    return code


def check(label, code, expected):
    path = Path(sys.argv[2]).resolve() / label
    path.with_suffix('.c').write_text(code)
    subprocess.run(['gcc', '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    str(path.with_suffix('.c')), '-o', str(path)], check=True, timeout=60)
    run = subprocess.run([str(path)], capture_output=True, text=True, timeout=15)
    print(label, run.returncode, run.stdout.strip(), flush=True)
    if run.stderr:
        print(run.stderr, file=sys.stderr)
    require(run.returncode == (1 if expected else 0) and not run.stderr and
            run.stdout == ('REJECT ' + expected if expected else 'MARKS menu 2 cycles, 4 modes, a player seconds ahead, a jump near the end') + '\n',
            'unexpected mark trace for ' + label)


if __name__ == '__main__':
    tree = Path(sys.argv[1])
    src = (tree / 'bluray.c').read_text()
    code = generate(src)
    check('reader', code, None)
    # Change one decision per copy. A build error, sanitizer report, crash,
    # timeout or failure for a different reason cannot satisfy a control.
    mutations = [
        ('open', '_find_next_playmark(bd, MARKS_AT_ITEM_START);',
         '_find_next_playmark(bd, MARKS_PASSED_AT_POSITION);', 'opening marks'),
        ('enter', 'clip_pkt, MARKS_AT_ITEM_START);',
         'clip_pkt, _last_mark_at_time(bd->title, clip->title_time));', 'second item marks'),
        ('zero', 'if (playitem >= 0)', 'if (playitem > 0)', 'first item position'),
        ('twice', 'playitem == 0 ? -1 : playitem', 'playitem', 'extra seek on open'),
        ('echo', 'bd->next_mark != bd->opening_mark', '1', 'opening callbacks'),
        ('early', 'bd->bdj_pt_queue[idx].is_time != BDJ_PT_CHAPTER_ONLY',
         '(bd->bdj_pt_queue[idx].is_time != BDJ_PT_CHAPTER_ONLY || bd->bdj_pt_queue[idx].param == 2)',
         'second item callbacks'),
        ('past', 'mark->clip_ref < clip->ref', '0', 'previous item replayed'),
        ('filled', 'bd->bdj_pt_read_valid && bd->bdj_pt_read_time == title_time', '0', 'mark before its picture'),
        ('stuck', 'bd->bdj_pt_read_valid && bd->bdj_pt_read_time == title_time', 'bd->bdj_pt_read_valid',
         'time of the picture'),
        ('jumped', '        bd->bdj_pt_read_time  = title_time;', 
         '        if (is_time == BDJ_PT_POSITION) bd->bdj_pt_read_time  = title_time;', 'time after a jump'),
        ('jumpmark', '(bd->bdj_pt_queue[idx].ev == BDJ_EVENT_MARK ||', '(', 'a mark passed over by a jump'),
        ('jumpend', ' ||\n             bd->bdj_pt_queue[idx].ev == BDJ_EVENT_END_OF_PLAYLIST)', ')', 'the end passed over by a jump'),
        ('lost', 'if (all == BDJ_PT_ALL_UNSEEN &&', 'if (all &&', 'opening callbacks'),
        ('stop', 'marks_closing);\n    _bdj_pt_release(bd, 0, BDJ_PT_ALL_UNSEEN);', 'marks_closing);\n    _bdj_pt_release(bd, 0, 1);',
         'the end told by a stop'),
    ]
    for label, old, new, reason in mutations:
        require(code.count(old) == 1, 'ambiguous mutation ' + label)
        check(label, code.replace(old, new), reason)
    require(len(mutations) == 14, 'incomplete controls')
    print('ALL PASSED: menu, a player ahead, a jump near the end, a stop and 14 negative controls')
