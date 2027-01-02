/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * marks_test.py fills in the reader functions from the patched source.
 * Model the disc, register writes and the playlist Handler's two callback
 * sources. Never start a JVM, play media or run an application from a disc.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

#define BD_DEBUG(...) ((void)0)
#define BDR_FORWARD(...) ((void)0)
#define bd_mutex_lock(...) ((void)0)
#define bd_mutex_unlock(...) ((void)0)
#define _change_angle(...) ((void)0)
enum {
    BD_MARK_ENTRY = 1, LINK = 2, PSR_CHAPTER = 5, PSR_TIME = 8,
    BDJ_EVENT_PLAYITEM = 5, BDJ_EVENT_CHAPTER, BDJ_EVENT_MARK,
    BDJ_EVENT_END_OF_PLAYLIST = 9, BDJ_EVENT_SEEK,
    BD_EVENT_PLAYMARK = 17, BD_EVENT_CHAPTER,
    title_bdj = 2, marks_inactive = 0, marks_closing = 3
};

typedef struct {
    unsigned ref;
    uint32_t title_pkt, start_pkt, title_time, in_time;
} NAV_CLIP;
typedef struct {
    int mark_type;
    unsigned clip_ref;
    uint32_t clip_time, title_pkt, title_time;
} NAV_MARK;
typedef struct { unsigned count; NAV_MARK mark[5]; } MARKS;
typedef struct {
    MARKS mark_list, chap_list;
    struct { unsigned count; NAV_CLIP clip[2]; } clip_list;
} NAV_TITLE;
typedef struct { unsigned new_val; } BD_PSR_EVENT;
typedef struct disc {
    NAV_TITLE *title;
    struct { const NAV_CLIP *clip; } st0;
    struct disc *bdjava, *regs;
    int title_type, interactive, mark_mode, bdj_wait_start;
    uint64_t s_pos;
    unsigned psr, seeks, moves, callbacks, ended, items;
    int locator, mark[24], callback[24];
    /* state */
    /* queue */
} BLURAY;
typedef struct disc BDJAVA;

/* constants */

static void require(int condition, const char *message)
{
    if (!condition) {
        printf("REJECT %s\n", message);
        exit(1);
    }
}

static int _is_interactive_title(BLURAY *bd) { return bd->interactive; }
static void _bdj_pt_view_update(BLURAY *bd) { (void)bd; }
static void bd_psr_write(BLURAY *bd, int psr, unsigned value);

static unsigned bd_get_current_chapter(BLURAY *bd)
{
    return bd->s_pos >= 64 * 192 ? 1 : 0;
}

static void _queue_event(BLURAY *bd, int event, int n)
{
    if (event == BD_EVENT_PLAYMARK) {
        require(bd->moves < 24, "event loop");
        bd->mark[bd->moves++] = n;
    }
}

static int bdj_process_event(BLURAY *bd, unsigned event, unsigned param)
{
    int mark;
    if (event == BDJ_EVENT_CHAPTER) {
        /* Handler.doChapterReached maps chapter 1 to entry 0 and 2 to 4. */
        require(param == 1 || param == 2, "chapter");
        mark = param == 1 ? 0 : 4;
        if (bd->locator == mark)
            return 0;
    } else if (event == BDJ_EVENT_MARK) {
        mark = bd->locator = (int)param;
    } else {
        bd->ended += event == BDJ_EVENT_END_OF_PLAYLIST;
        bd->items += event == BDJ_EVENT_PLAYITEM;
        return 0;
    }
    require(bd->callbacks < 24, "callback loop");
    bd->callback[bd->callbacks++] = mark;
    return 0;
}

static void _mark_session(BLURAY *bd, int mode) { bd->mark_mode = mode; }
static void bdj_close(BDJAVA *vm) { vm->bdjava = NULL; }

/* reader */

/* marks */

static void bd_psr_write(BLURAY *bd, int psr, unsigned value)
{
    if (psr != PSR_CHAPTER || bd->psr == value)
        return;
    bd->psr = value;
    const BD_PSR_EVENT change = {value};
    const BD_PSR_EVENT *ev = &change;
    switch (psr) {
        /* change */
    }
}

static int _open_playlist(BLURAY *bd, int playlist, int angle)
{
    require(playlist == 7 && !angle, "playlist");
    bd->s_pos = 0;
    bd->st0.clip = bd->title->clip_list.clip;
    bd->locator = -1;
    bd->psr = 0xffff;
    /* opening */
    return 1;
}

static void _close_playlist(BLURAY *bd) { bd->st0.clip = NULL; }

static void _seek_internal(BLURAY *bd, const NAV_CLIP *clip, uint32_t packet,
                           uint32_t clip_packet, int passed)
{
    require(clip->start_pkt == clip_packet, "clip packet");
    bd->st0.clip = clip;
    bd->s_pos = (uint64_t)packet * 192;
    bd->seeks++;
    _bdj_event(bd, BDJ_EVENT_SEEK, clip->title_time);
    _find_next_playmark(bd, passed);
}

static void bd_seek_mark(BLURAY *bd, int mark)
{
    const NAV_MARK *m = &bd->title->mark_list.mark[mark];
    const NAV_CLIP *clip = &bd->title->clip_list.clip[m->clip_ref];
    _seek_internal(bd, clip, m->title_pkt, clip->start_pkt, mark);
}

static void _seek_time(BLURAY *bd, int64_t tick, int checked)
{
    (void)checked;
    const NAV_CLIP *clip = bd->title->clip_list.clip;
    _seek_internal(bd, clip, 0, clip->start_pkt, _last_mark_at_time(bd->title, tick / 2));
}

/* request */

static void advance(BLURAY *bd)
{
    if (bd->bdj_pt_enabled)
        require(!bd->callbacks, "before read");
    bd->s_pos += 192;
    if (bd->next_mark >= 0 && bd->s_pos > bd->next_mark_pos)
        _playmark_reached(bd);
    if (bd->bdj_pt_enabled)
        require(!bd->callbacks, "before release");
    _bdj_pt_release(bd, 0, 1);
    require(!bd->bdj_pt_count, "unreleased");
}

static int sequence(const int *marks, unsigned n, int first, unsigned count)
{
    if (n != count)
        return 0;
    for (unsigned i = 0; i < n; ++i)
        if (marks[i] != first + (int)i)
            return 0;
    return 1;
}

static int callbacks(const BLURAY *bd, int first, unsigned count)
{
    return sequence(bd->callback, bd->callbacks, first, bd->bdjava ? count : 0);
}

static void menu(unsigned mode)
{
    NAV_TITLE title = {
        .clip_list = {2, {{0, 0, 32, 0, 17000}, {1, 64, 7, 90000, 21000}}},
        .mark_list = {5, {{BD_MARK_ENTRY, 0, 17000, 0, 0}, {LINK, 0, 17000, 0, 0},
                          {LINK, 0, 21500, 0, 4500}, {LINK, 1, 21000, 64, 90000},
                          {BD_MARK_ENTRY, 1, 25500, 64, 94500}}},
        .chap_list = {.count = 2}
    };
    BLURAY b = {.title = &title, .regs = &b, .bdjava = mode == 3 ? NULL : &b,
                .title_type = mode == 3 ? 1 : title_bdj, .interactive = mode == 2,
                .bdj_pt_enabled = mode == 0 || mode == 2};
    require(_play_playlist_at(&b, 7, 0, -1, -1), "open");
    require(!b.seeks, "extra seek on open");
    advance(&b);
    require(sequence(b.mark, b.moves, 0, 3), "opening marks");
    require(callbacks(&b, 0, 3), "opening callbacks");
    for (unsigned i = 0; i < 2; ++i) {
        b.moves = b.callbacks = 0;
        require(bdpriv_seek(&b, 1, -1, -1) && b.s_pos == 64 * 192, "second item position");
        advance(&b);
        require(sequence(b.mark, b.moves, 3, 2), "second item marks");
        require(callbacks(&b, 3, 2), "second item callbacks");
        if (mode == 0)
            require(b.bdj_pt_chapter_valid && b.bdj_pt_chapter == 2, "chapter view");

        b.moves = b.callbacks = 0;
        require(bdpriv_seek(&b, 0, -1, -1) && !b.s_pos && !b.st0.clip->ref, "first item position");
        advance(&b);
        require(sequence(b.mark, b.moves, 0, 3), "return marks");
        require(callbacks(&b, 0, 3), "return callbacks");

        /* Selecting the link that opened the menu cannot fire it again. */
        b.moves = b.callbacks = 0;
        require(bdpriv_seek(&b, -1, 1, -1), "link seek");
        advance(&b);
        require(sequence(b.mark, b.moves, 2, 1) && callbacks(&b, 2, 1), "selected twice");
    }
    unsigned previous = b.seeks;
    require(bdpriv_seek(&b, -1, -1, -1) && b.seeks == previous, "absent item");
    b.mark_mode = marks_closing;
    require(!bdpriv_seek(&b, 0, -1, -1) && b.seeks == previous, "close");
    b.mark_mode = 0;

    /* Even if the preceding item ends at this same packet it stays behind. */
    title.mark_list.mark[2].title_pkt = 64;
    title.mark_list.mark[2].title_time = 90000;
    b.moves = b.callbacks = 0;
    require(bdpriv_seek(&b, 1, -1, -1), "boundary");
    advance(&b);
    require(sequence(b.mark, b.moves, 3, 2) && callbacks(&b, 3, 2), "previous item replayed");
}

/* A player that is seconds ahead: it stamps what each read holds, and nothing
 * of it is shown yet. An entry point each second, 400 reads in each. */
static void ahead(void)
{
    enum { SECONDS = 8, READS = 400, SECOND = 90000 };
    NAV_TITLE title = {.mark_list = {.count = 1}, .chap_list = {.count = 0}};
    BLURAY b = {.title = &title, .regs = &b, .bdjava = &b, .title_type = title_bdj, .bdj_pt_enabled = 1};
    uint32_t second[SECONDS] = {0};
    for (unsigned s = 0; s < SECONDS; ++s)
        for (unsigned r = 0; r < READS; ++r) {
            if (s == 1 && r == 200)
                _bdj_event(&b, BDJ_EVENT_MARK, 1);
            _bdj_pt_push(&b, BDJ_PT_POSITION, 0, 0, s * (uint64_t)SECOND);
            b.bdj_pt_seq_seen = b.bdj_pt_seq;
            if (!r)
                second[s] = b.bdj_pt_seq;
        }
    require(!b.callbacks, "mark before its picture");
    require(!b.bdj_pt_presented_valid, "time before its picture");
    _bdj_pt_release(&b, second[1], 0);
    require(!b.callbacks && b.bdj_pt_presented_time == SECOND, "time of the picture");
    _bdj_pt_release(&b, second[2], 0);
    require(b.callbacks == 1 && b.callback[0] == 1, "mark with its picture");
    _bdj_pt_release(&b, 0, 1);
    require(b.bdj_pt_presented_time == (SECONDS - 1) * (uint64_t)SECOND && b.callbacks == 1, "the last time");
    /* a jump writes its time, and the reads go on from there, or from where they were */
    _bdj_pt_push(&b, BDJ_PT_PSR_TIME, 0, 0, 2 * SECOND);
    b.bdj_pt_seq_seen = b.bdj_pt_seq;
    _bdj_pt_push(&b, BDJ_PT_POSITION, 0, 0, (SECONDS - 1) * (uint64_t)SECOND);
    _bdj_pt_release(&b, 0, 1);
    require(b.bdj_pt_presented_time == (SECONDS - 1) * (uint64_t)SECOND, "time after a jump");
}

/* A jump, back or forward, once what comes up to the end was read and not shown:
 * the mark and the end it passes over are not reached, and the next pass tells
 * them with their pictures. The play item that was read stays known. */
static void jump(void)
{
    enum { SECOND = 90000 };
    NAV_TITLE title = {.clip_list = {1, {{0, 0, 32, 0, 17000}}}, .mark_list = {.count = 0}};
    BLURAY b = {.title = &title, .regs = &b, .bdjava = &b, .title_type = title_bdj, .bdj_pt_enabled = 1};
    for (unsigned pass = 0; pass < 2; ++pass) {
        _bdj_pt_push(&b, BDJ_PT_POSITION, 0, 0, (10 + pass) * (uint64_t)SECOND);
        _bdj_event(&b, BDJ_EVENT_PLAYITEM, 1);
        _bdj_event(&b, BDJ_EVENT_MARK, 1);
        _bdj_event(&b, BDJ_EVENT_END_OF_PLAYLIST, 7);
        require(!b.callbacks && !b.ended, "the end before its picture");
        if (!pass) {
            _bdj_event(&b, BDJ_EVENT_SEEK, 0);
            require(!b.callbacks, "a mark passed over by a jump");
            require(!b.ended, "the end passed over by a jump");
            require(b.items == 1 && !b.bdj_pt_count, "the play item at a jump");
        }
    }
    _bdj_pt_release(&b, 0, 1);
    require(b.callbacks == 1 && b.ended == 1, "the end at its picture");
    /* stopped in the last seconds: the application does not take the film for seen whole */
    _bdj_event(&b, BDJ_EVENT_MARK, 1);
    _bdj_event(&b, BDJ_EVENT_END_OF_PLAYLIST, 7);
    _close_bdj(&b);
    require(b.callbacks == 1 && b.ended == 1 && !b.bdj_pt_count, "the end told by a stop");
}

int main(void)
{
    for (unsigned mode = 0; mode < 4; ++mode)
        menu(mode);
    ahead();
    jump();
    puts("MARKS menu 2 cycles, 4 modes, a player seconds ahead, a jump near the end");
    return 0;
}
