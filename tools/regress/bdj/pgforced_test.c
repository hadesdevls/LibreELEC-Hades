/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * pgforced_test: the subtitles that the library selects by itself when a play item starts (_update_clip_psrs() and what
 * it calls, cut out of src/libbluray/bluray.c: pgforced.inc), for a viewer who wants the forced lines alone
 * (BLURAY_PLAYER_SETTING_PG_FORCED_ONLY): never displayed whole, in the language of the audio that plays where there
 * is one, and what the disc or the viewer chose left alone. Without the setting, all as before.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PSR_IG_STREAM_ID, PSR_PRIMARY_AUDIO_ID, PSR_PG_STREAM, PSR_PLAYITEM, PSR_AUDIO_LANG, PSR_PG_AND_SUB_LANG, PSRS };
typedef struct { uint32_t psr[PSRS]; int locked; } BD_REGISTERS;
typedef struct { char lang[4]; } MPLS_STREAM;
typedef struct { unsigned num_audio, num_pg, num_ig; MPLS_STREAM *audio, *pg; } MPLS_STN;
typedef struct { MPLS_STN stn; } MPLS_PI;
typedef struct { MPLS_PI *play_item; } MPLS_PL;
typedef struct { MPLS_PL *pl; } NAV_TITLE;
typedef struct { NAV_TITLE *title; unsigned ref; uint32_t in_time; } NAV_CLIP;
typedef struct { BD_REGISTERS *regs; int title_type; uint8_t pg_forced_only; } BLURAY;
enum { title_undef };
#define DBG_BLURAY 1
#define DBG_CRIT 2
#define BD_DEBUG(...) ((void)0)

static uint32_t str_to_uint32(const char *s, int n)
{
    uint32_t v = 0;
    while (n--)
        v = (v << 8) | (uint8_t)*s++;
    return v;
}
static uint32_t bd_psr_read(BD_REGISTERS *r, int n) { return r->psr[n]; }
static int bd_psr_write(BD_REGISTERS *r, int n, uint32_t v) { r->psr[n] = v; return 0; }
static int bd_psr_write_bits(BD_REGISTERS *r, int n, uint32_t v, uint32_t mask)
{
    if (!r->locked)
        abort();
    r->psr[n] = (r->psr[n] & ~mask) | (v & mask);
    return 0;
}
static void bd_psr_lock(BD_REGISTERS *r) { r->locked++; }
static void bd_psr_unlock(BD_REGISTERS *r) { r->locked--; }
static void _write_time_psr(BLURAY *bd, const NAV_CLIP *clip, uint32_t t) { (void)bd; (void)clip; (void)t; }

#include "pgforced.inc"

static int g_checks, g_fails;

/* lists of languages, one after another with a space between; "-" says none */
static unsigned streams(const char *list, MPLS_STREAM *s)
{
    unsigned n = 0;
    for (; *list; list += *list == ' ') {
        size_t len = strcspn(list, " ");
        memset(&s[n], 0, sizeof(s[n]));
        if (*list != '-')
            memcpy(s[n].lang, list, len < 3 ? len : 3);
        n++;
        list += len;
    }
    return n;
}

static void one(int only, const char *audio, const char *pg, uint32_t before, unsigned stream, int shown, const char *what)
{
    MPLS_STREAM a[8], p[8];
    MPLS_PI item;
    MPLS_PL pl = { &item };
    NAV_TITLE title = { &pl };
    NAV_CLIP clip = { &title, 0, 0 };
    BD_REGISTERS regs;
    BLURAY bd = { &regs, 1, (uint8_t)only };
    uint32_t got;

    memset(&item, 0, sizeof(item));
    memset(&regs, 0, sizeof(regs));
    item.stn.audio = a;
    item.stn.pg = p;
    item.stn.num_audio = streams(audio, a);
    item.stn.num_pg = streams(pg, p);
    regs.psr[PSR_PRIMARY_AUDIO_ID] = 0xff;
    regs.psr[PSR_PG_STREAM] = before;
    regs.psr[PSR_AUDIO_LANG] = regs.psr[PSR_PG_AND_SUB_LANG] = str_to_uint32("eng", 3);
    _update_clip_psrs(&bd, &clip);
    got = regs.psr[PSR_PG_STREAM];
    g_checks++;
    if ((got & 0xfff) != stream || !!(got & 0x80000000) != shown || regs.locked ||
        (got & 0x7ffff000) != (before & 0x7ffff000)) {
        g_fails++;
        printf("FAIL: %s: stream %u %s, wanted %u %s\n", what, got & 0xfff, got & 0x80000000 ? "shown" : "hidden",
               stream, shown ? "shown" : "hidden");
    }
}

int main(void)
{
    const uint32_t none = 0x0fff0fff;

    /* the forced lines alone */
    one(1, "fra", "fra eng", none, 1, 0, "a French film: the lines made for its audio");
    one(1, "fra", "eng fra", none, 2, 0, "... wherever they are");
    one(1, "eng fra", "fra eng", none, 2, 0, "an English film");
    one(1, "fra eng", "fra eng", none, 2, 0, "... whose English audio is the second one");
    one(1, "und", "fra eng", none, 2, 0, "an audio of no known language: those of the subtitle language");
    one(1, "-", "- eng", none, 2, 0, "... that says nothing at all");
    one(1, "und", "und eng", none, 2, 0, "... beside subtitles that do not say theirs either");
    one(1, "fra", "deu eng", none, 2, 0, "a French film with none in French");
    one(1, "fra", "deu spa", none, 1, 0, "... nor in English: the first, hidden, as before");
    one(1, "", "- eng", none, 2, 0, "no audio");
    one(1, "fra", "fra eng", 0x0fff0000, 1, 0, "the number 0 is none too");
    one(1, "fra", "fra eng", 0x8fff0009, 1, 0, "a number that this play item does not have, of one that was shown");
    /* what the disc or the viewer chose */
    one(1, "fra", "fra eng", 0x8fff0002, 2, 1, "whole subtitles that were chosen stay");
    one(1, "fra", "fra eng", 0x0fff0002, 2, 0, "... and chosen ones that are off");
    one(1, "fra", "", none, 0xfff, 0, "a play item without subtitles: nothing is selected");
    /* without it, as the library does */
    one(0, "fra", "fra eng", none, 2, 1, "without the setting: English over French");
    one(0, "eng", "fra eng", none, 2, 0, "without it: hidden over English");
    one(0, "und", "fra eng", none, 2, 1, "without it: shown over an unknown audio");
    one(0, "fra", "deu spa", none, 1, 0, "without it: the first, hidden");

    printf("PGFORCED %s: %d checks, %d failed\n", g_fails ? "FAILED" : "PASSED", g_checks, g_fails);
    return g_fails != 0;
}
