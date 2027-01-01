#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""menutiming_test.py <libbluray tree> <libudfread tree> <work folder>: the whole library built for the host with the
sanitizers (without a Java machine: these discs have none), menutiming_test.c with it on the discs of
menutiming_disc.py (menu timing, and the menus of each play item), and the same with each change of MUTANTS, that it must catch with so many failed checks."""
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bdlib import HERE, JOBS, Library

CHECKS = 455

B, C, G = 'bluray.c', 'decoders/graphics_controller.c', 'decoders/graphics_processor.c'
MUTANTS = [
    # a page opens when it was read, as without timing
    ('open-when-read', B, 73, '''    if (gc_read_menu_ts(bd->graphics_controller, pid, block, 1, -1) > MAX_WAITING_PAGES) {''',
     '''    if (gc_read_menu_ts(bd->graphics_controller, pid, block, 1, -1) > 0) {'''),
    # timing where nobody asked for it
    ('never-off', B, 22, '''if (st->ig_pid > 0 && bd->menu_timing) {''', '''if (st->ig_pid > 0) {'''),
    ('off-forgets', B, 1, '''    if (!enable) {
        _open_all_menu_pages(bd);
    }
    bd->menu_timing''', '''    bd->menu_timing'''),
    ('no-limit', B, 3, '''> MAX_WAITING_PAGES) {''', '''> 1000) {'''),
    # a seek: what waits, and the page of which a part was read
    ('seek-forgets', B, 1, '''    if (bd->menu_timing) {
        _open_all_menu_pages(bd);
        gc_drop_pages''', '''    if (bd->menu_timing) {
        gc_drop_pages'''),
    ('seek-mixes', B, 3, '''        _open_all_menu_pages(bd);
        gc_drop_pages(bd->graphics_controller);
''', '''        _open_all_menu_pages(bd);
'''),
    # the end of the playlist
    ('end-does-not-wait', B, 23, '''            if (_menu_page_waits(bd)) {
                /* the movie''', '''            if (0) {
                /* the movie'''),
    ('end-waits-for-one', B, 1, '''            if (_menu_page_waits(bd)) {
                /* nothing to read''', '''            if (!bd->menu_upto) {
                /* nothing to read'''),
    ('end-not-told', B, 4, '''    bd->at_playlist_end = 1;
''', ''),
    ('end-told-of-a-jump', B, 2, '''        bd->menu_was_open = bd->at_playlist_end;
''', '''        bd->menu_was_open = 1;
'''),
    ('end-of-a-press', B, 1, '''            bd->hdmv_suspended = !hdmv_vm_running(bd->hdmv_vm);
            bd->at_playlist_end = 0;
''', '''            bd->hdmv_suspended = !hdmv_vm_running(bd->hdmv_vm);
'''),
    # keys
    ('key-goes-on', B, 3, '''        if (!bd->hdmv_suspended ||
            (key''', '''        if (0 && !bd->hdmv_suspended ||
            (0 && key'''),
    ('key-is-lost', B, 1, '''             (!was_open || page != bd_psr''', '''             (1 || page != bd_psr'''),
    ('key-of-another-button', B, 3, '''              button != bd_psr_read(bd->regs, PSR_SELECTED_BUTTON_ID)))) {''', '''              0 * button))) {'''),
    ('key-opens-the-next', B, 5, '''    if (key != BD_VK_POPUP && !(bd->gc_status & GC_STATUS_MENU_OPEN) && ''', '''    if (key != BD_VK_POPUP && '''),
    ('key-does-not-open', B, 10, '''    if (key != BD_VK_POPUP && !(bd->gc_status''', '''    if (0 && !(bd->gc_status'''),
    # a button that acts by itself
    ('left-out-stays', B, 4, '''static void _drop_menu_pages(BLURAY *bd)
{
    if (bd->menu_timing) {''', '''static void _drop_menu_pages(BLURAY *bd)
{
    if (0 && bd->menu_timing) {'''),
    ('all-at-once', B, 2, '''            /* the page has a button that acts by itself: its commands come first. What else was asked
             * for is opened once they have run, if they do not leave the playlist */
            break;
''', ''),
    # the numbers and the times
    ('all-asked-for', C, 94, '''    if (waiting && !_is_after(gc->last_page - (waiting - 1), upto)) {''', '''    if (waiting) {'''),
    ('one-after', C, 51, '''        if (_is_after(number, after)) {
            if (seq)''', '''        if (_is_after(number, after + 1)) {
            if (seq)'''),
    ('time-of-its-end', G, 11, '''                *pts = composition_pts;''', '''                *pts = seg->pts;'''),
    ('time-of-the-first', C, 4, '''                graphics_processor_waiting(gc->igp, idx, pts);''', '''                graphics_processor_waiting(gc->igp, 0, pts);'''),
    ('any-end', G, 1, '''        } else if (seg->buf[0] == PGS_END_OF_DISPLAY && composition) {
            composition = 0;
            if (''', '''        } else if (seg->buf[0] == PGS_OBJECT && composition) {
            composition = 0;
            if ('''),
    # the menu of each play item (libbluray-9141)
    ('first-item-only', B, 64, '''
                bd->ig_check = 1;
            }
''', '''
            }
'''),
    ('choice-not-seen', B, 8, '''            bd->ig_check = 1;
            break;
''', '''            break;
'''),
    ('first-play-only', B, 21, '''        if (item <= main_clip_idx && item > sync) {''', '''        if (0 && item <= main_clip_idx && item > sync) {'''),
    ('same-begins-again', B, 3, '''    if (!clip || clip == bd->ig_clip || !''', '''    if (!clip || !'''),
    ('jump-forgets', B, 3, '''            bd->ig_clip  = NULL;
            bd->ig_check = 1;
''', ''),
    ('begins-inside', B, 8, '''    p->clip_size = (size_t)(st.clip_size - st.clip_block_pos);''', '''    p->clip_size = (size_t)st.clip_size;'''),
    ('time-of-the-sub-path', B, 6, '''                        (int64_t)bd->st0.clip->in_time << 1);''', '''                        0);'''),
    ('waiting-page-lost', G, 4, '''    pes_buffer_free(last ? &last->next : &p->queue);''', '''    last = NULL;
    pes_buffer_free(&p->queue);'''),
    ('not-whole-kept', G, 2, '''    pes_buffer_free(last ? &last->next : &p->queue);''', '''    (void)last;'''),
]


def main():
    tree, udf, work = map(Path, sys.argv[1:4])
    library = Library('MENUTIMING', tree, udf, work)
    test = library.test(HERE / 'menutiming_test.c')
    discs = work / 'discs'
    discs.mkdir()
    subprocess.run([sys.executable, '-I', '-B', HERE / 'menutiming_disc.py', discs], check=True)

    def run(name, changed=None):
        binary = library.link(name, test, changed)
        try:
            r = subprocess.run([binary, discs], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=100)
            out, code = r.stdout.decode(errors='replace'), r.returncode
        except subprocess.TimeoutExpired:
            out, code = 'timeout', -1
        binary.unlink()
        fails = [x for x in out.splitlines() if x.startswith('FAIL ')]
        last = re.search(r'^MENUTIMING (PASSED|FAILED): (\d+) checks, (\d+) failed$', out, re.M)
        whole = last and int(last[3]) == len(fails) and code == (1 if fails else 0)
        return fails, int(last[2]) if whole else 0, out

    fails, checks, out = run('after')
    if fails or checks != CHECKS:
        print('\n'.join(fails) or out[-1500:])
        sys.exit('FAILED: menu timing, %d of %d checks failed' % (len(fails), checks))
    print('PASSED: menu timing, %d checks' % checks)

    def mutant(m):
        name, file, want, old, new = m
        changed = library.change(name, file, old, new)
        if not changed:
            return name, want, -1, 'the change does not apply'
        fails, checks, _ = run(name, (file, changed))
        return name, want, len(fails) if checks == CHECKS else -1, fails[0] if fails else 'nothing failed'

    wrong = 0
    with ThreadPoolExecutor(JOBS) as pool:
        for name, want, got, what in pool.map(mutant, MUTANTS):
            good = got == want and got > 0
            wrong += not good
            print('%s %s: %d of %d; %s' % ('CAUGHT' if good else 'WRONG ', name, got, want, what))
    if wrong:
        sys.exit('FAILED: %d changes not caught as they should be' % wrong)
    print('ALL PASSED: menu timing and %d negative controls' % len(MUTANTS))


main()
