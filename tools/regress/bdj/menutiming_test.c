/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * menutiming_test.c <discs of menutiming_disc.py>: HDMV menu timing (bd_hdmv_set_menu_timing()) of the whole
 * library, on discs that it opens, plays and reads as a player does: when a page of a menu opens, what its
 * buttons do, and what is on screen. A model of the player's screen takes the overlays. And the menus of
 * playlists where each play item has its own, with menu timing and without it: libbluray looked for a menu in
 * the first item of a playlist only.
 */
#include "libbluray/bluray.h"
#include "libbluray/keys.h"
#include "libbluray/decoders/overlay.h"

#include <stdio.h>
#include <string.h>

#define START (INT64_C(600) * 90000)

static int checks, failed;
static const char *scene = "";

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL %s: %s\n", scene, what);
    }
}

static void equal(int64_t got, int64_t want, const char *what)
{
    checks++;
    if (got != want) {
        failed++;
        printf("FAIL %s: %s: %lld, not %lld\n", scene, what, (long long)got, (long long)want);
    }
}

/* the screen: the page on it, by the place of its first button; -1, no menu */
static int page, drawing, shown, closed, last_page;

static void overlay(void *handle, const BD_OVERLAY * const ov)
{
    (void)handle;
    if (!ov || ov->plane != BD_OVERLAY_IG) {
        return;
    }
    if (ov->cmd == BD_OVERLAY_CLOSE) {
        page = -1;
        closed++;
    } else if (ov->cmd == BD_OVERLAY_DRAW && (drawing < 0 || ov->x < drawing)) {
        drawing = ov->x;
    } else if (ov->cmd == BD_OVERLAY_FLUSH) {
        if (drawing >= 0) {
            page = drawing;
            last_page = page > last_page ? page : last_page;
            shown++;
        }
        drawing = -1;
    }
}

/* what the disc said, and where its playback is */
static int menu, playlist, item, seeks, ended, reads;

static BLURAY *play(const char *discs, const char *name, int timing)
{
    char path[1024];
    BLURAY *bd;

    scene = name;
    page = drawing = playlist = item = -1;
    menu = seeks = ended = shown = closed = reads = last_page = 0;
    snprintf(path, sizeof(path), "%s/%s", discs, name);
    bd = bd_open(path, NULL);
    if (!bd) {
        check(0, "the disc does not open");
        return NULL;
    }
    bd_register_overlay_proc(bd, NULL, overlay);
    if (timing) {
        equal(bd_hdmv_set_menu_timing(bd, 1), 0, "menu timing is there");
    }
    bd_get_titles(bd, TITLES_ALL, 0);
    check(bd_play(bd), "the disc plays");
    return bd;
}

/* one read, and what the disc says with it; the bytes read */
static int once(BLURAY *bd)
{
    static unsigned char buf[6144];
    BD_EVENT ev = {0, 0};
    int got = bd_read_ext(bd, buf, sizeof(buf), &ev);

    while (ev.event != BD_EVENT_NONE && ev.event != BD_EVENT_IDLE) {
        switch (ev.event) {
            case BD_EVENT_MENU:         menu = (int)ev.param; break;
            case BD_EVENT_PLAYLIST:     playlist = (int)ev.param; break;
            case BD_EVENT_PLAYITEM:     item = (int)ev.param; break;
            case BD_EVENT_SEEK:         seeks++; break;
            case BD_EVENT_END_OF_TITLE: ended++; break;
            case BD_EVENT_ERROR:        check(0, "an error of the disc"); break;
            default: break;
        }
        if (!bd_get_event(bd, &ev)) {
            break;
        }
    }
    if (got > 0) {
        reads++;
    }
    return got;
}

/* reads until that many units of the disc were read in all; 0 when it does not get there */
static int upto(BLURAY *bd, int units)
{
    int idle = 0;
    while (reads < units && idle < 50) {
        idle = once(bd) > 0 ? 0 : idle + 1;
    }
    return reads >= units;
}

/* the page that waits after 'after': its number, 0 when none waits; its time to *at, seconds in the clip */
static uint32_t waiting(BLURAY *bd, uint32_t after, double *at)
{
    uint32_t seq = 0;
    int64_t  pts = 0;
    if (!bd_hdmv_waiting_page(bd, after, &seq, &pts)) {
        return 0;
    }
    if (at) {
        *at = (double)(pts - START) / 90000;
    }
    return seq;
}

static void pages(const char *discs)
{
    BLURAY *bd = play(discs, "pages", 0);
    double at = 0;

    /* without menu timing, as always: a page opens as soon as it was read */
    scene = "pages, no timing";
    check(upto(bd, 5), "read");
    equal(page, 100, "the first page is open when it was read");
    equal(menu, 1, "the menu is told");
    check(upto(bd, 140), "read");
    equal(page, 900, "the last page of what was read is open");
    equal(waiting(bd, 0, NULL), 0, "no page waits");
    bd_close(bd);

    bd = play(discs, "pages", 1);
    scene = "pages, timing";
    check(upto(bd, 5), "read");
    equal(page, -1, "the first page is not open when it was read");
    equal(menu, 0, "nor told");
    equal(waiting(bd, 0, &at), 1, "it waits");
    check(at == 2, "for the picture of 2 s");
    equal(waiting(bd, 1, NULL), 0, "and no other does");
    check(upto(bd, 53), "read, the second one but its end");
    equal(waiting(bd, 1, NULL), 0, "which does not wait before its end was read");
    check(upto(bd, 70), "read");
    equal(page, -1, "the first page still waits");
    equal(waiting(bd, 1, &at), 2, "the second one, in three pieces, waits after it");
    check(at == 9, "for the picture of 9 s");
    bd_hdmv_open_page(bd, 1);
    equal(page, 100, "the first page opens when its picture is there");
    equal(waiting(bd, 1, &at), 2, "the second one goes on waiting");
    equal(waiting(bd, 0, &at), 2, "and is the first that waits");
    once(bd);
    equal(menu, 1, "the menu is told with the read that follows");
    check(upto(bd, 140), "read");
    equal(waiting(bd, 2, &at), 3, "the third one waits");
    check(at == 13, "for the picture of 13 s");
    equal(page, 100, "the first page is on screen");
    equal(bd_user_input(bd, -1, BD_VK_RIGHT) >= 0, 1, "a key is taken");
    equal(page, 100, "by the page on screen, with others that wait");
    equal(waiting(bd, 1, NULL), 2, "which it does not open");
    bd_hdmv_open_page(bd, 3);
    equal(page, 900, "two that are late open in their order");
    equal(shown, 4, "each of them, and the key was seen");
    equal(waiting(bd, 0, NULL), 0, "no page waits then");
    bd_hdmv_open_page(bd, 1);
    equal(page, 900, "one that was open already is not open again");
    bd_close(bd);

    /* a key with no menu on screen */
    bd = play(discs, "pages", 1);
    scene = "keys";
    check(upto(bd, 5), "read");
    bd_user_input(bd, -1, BD_VK_ENTER);
    equal(page, 100, "a key opens the page that waits");
    once(bd);
    equal(playlist, 0, "and does not press a button that was not seen");
    bd_user_input(bd, -1, BD_VK_ENTER);
    check(upto(bd, 8), "read");
    equal(playlist, 1, "the next one does");
    bd_close(bd);
    bd = play(discs, "pages", 1);
    scene = "keys";
    check(upto(bd, 5), "read");
    bd_user_input(bd, -1, BD_VK_RIGHT);
    equal(page, 100, "an arrow opens the page that waits");
    equal(shown, 2, "and moves in it");
    bd_close(bd);

    /* a seek of the player */
    bd = play(discs, "pages", 1);
    scene = "a seek";
    check(upto(bd, 51), "read, up to the middle of the second page");
    equal(waiting(bd, 1, NULL), 0, "which does not wait yet");
    bd_seek_time(bd, 15 * 90000);
    equal(page, 100, "opens the page that waits");
    equal(waiting(bd, 0, NULL), 0, "and none waits");
    /* (these clips have no table of their pictures: it lands at their beginning) */
    reads = 0;
    check(upto(bd, 49), "read");
    equal(waiting(bd, 0, &at), 2, "the first page waits again");
    check(at == 2, "for its picture");
    equal(waiting(bd, 2, NULL), 0, "what was read of the second page is forgotten");
    check(upto(bd, 70), "read");
    equal(waiting(bd, 2, &at), 3, "the second page waits, whole");
    check(at == 9, "for its picture");
    bd_hdmv_open_page(bd, 3);
    equal(page, 500, "and opens");
    bd_close(bd);

    /* off */
    bd = play(discs, "pages", 1);
    scene = "off";
    check(upto(bd, 5), "read");
    bd_hdmv_set_menu_timing(bd, 0);
    equal(page, 100, "opens what waits");
    check(upto(bd, 140), "read");
    equal(page, 900, "and the pages open as they are read");
    bd_close(bd);

    /* the end of the playlist */
    bd = play(discs, "pages", 1);
    scene = "the end";
    check(upto(bd, 200), "read");
    for (int i = 0; i < 20; i++) {
        equal(once(bd), 0, "nothing more to read");
    }
    equal(playlist, 0, "the movie object waits for the pages");
    equal(page, -1, "that are not open yet");
    bd_hdmv_open_page(bd, 1);
    once(bd);
    equal(page, 100, "the first");
    equal(once(bd), 0, "and waits");
    bd_hdmv_open_page(bd, 3);
    equal(page, 900, "until the last");
    equal(bd_hdmv_menu_ended(bd), 0, "whose menu has not ended");
    reads = 0;
    check(upto(bd, 3), "then it goes on");
    equal(bd_hdmv_menu_ended(bd), 1, "and that menu ended, with its playlist");
    bd_close(bd);
}

static void loop(const char *discs)
{
    BLURAY *bd = play(discs, "loop", 1);

    check(upto(bd, 60), "read");
    equal(waiting(bd, 0, NULL), 1, "the page waits");
    bd_hdmv_open_page(bd, 1);
    equal(page, 100, "and opens");
    bd_user_input(bd, -1, BD_VK_RIGHT);
    check(upto(bd, 90), "the playlist is read again");
    equal(bd_hdmv_menu_ended(bd), 1, "its menu ended");
    equal(waiting(bd, 1, NULL), 2, "and its page of the next round waits");

    /* the second button was selected, and the page selects its first one */
    bd_user_input(bd, -1, BD_VK_ENTER);
    equal(page, 100, "a key opens it");
    equal(bd_hdmv_menu_ended(bd), 0, "it is the menu then");
    check(upto(bd, 100), "read");
    equal(playlist, 0, "but a button that was not the one on screen is not pressed");

    check(upto(bd, 150), "and again");
    equal(bd_hdmv_menu_ended(bd), 1, "its menu ended again");
    equal(waiting(bd, 2, NULL), 3, "the page of this round waits");
    bd_user_input(bd, -1, BD_VK_ENTER);
    reads = 0;
    check(upto(bd, 3), "read");
    equal(playlist, 1, "the button that is on screen is pressed");
    bd_close(bd);

    /* the player leaves: a title is chosen */
    bd = play(discs, "loop", 1);
    scene = "loop, a jump";
    check(upto(bd, 30), "read");
    bd_hdmv_open_page(bd, 1);
    bd_user_input(bd, -1, BD_VK_ENTER);
    reads = 0;
    check(upto(bd, 3), "read");
    equal(playlist, 1, "the button acts");
    equal(bd_hdmv_menu_ended(bd), 0, "and its menu did not end by itself: it is gone");
    equal(page, -1, "from the screen");
    bd_close(bd);
}

static void stays(const char *discs)
{
    BLURAY *bd = play(discs, "stays", 1);

    check(upto(bd, 60), "read");
    bd_hdmv_open_page(bd, 1);
    for (int i = 0; i < 5; i++) {
        equal(once(bd), 0, "nothing more to read");
    }
    equal(page, 100, "the menu stays");
    equal(menu, 1, "open");
    bd_user_input(bd, -1, BD_VK_ENTER);
    reads = 0;
    check(upto(bd, 3), "read");
    equal(playlist, 1, "its button acts");
    equal(bd_hdmv_menu_ended(bd), 0, "and it is gone from the screen with it");
    bd_close(bd);
}

static void acts(const char *discs)
{
    BLURAY *bd = play(discs, "auto", 0);

    scene = "auto, no timing";
    check(upto(bd, 70), "read");
    equal(item, 1, "without menu timing the button acts when it was read");
    bd_close(bd);

    bd = play(discs, "auto", 1);
    scene = "auto, timing";
    check(upto(bd, 90), "read");
    equal(item, 0, "the button does not act before its picture");
    equal(waiting(bd, 1, NULL), 2, "another page waits after it");
    bd_hdmv_open_page(bd, 1);
    equal(page, 100, "it is shown");
    reads = 0;
    check(upto(bd, 5), "read");
    equal(item, 1, "and acts");
    equal(waiting(bd, 1, NULL), 0, "the page of what was left out is gone");
    check(upto(bd, 30), "read");
    equal(waiting(bd, 2, NULL), 3, "the page of the second item waits");
    bd_hdmv_open_page(bd, 3);
    equal(page, 900, "and opens");
    bd_close(bd);

    /* both asked for at once: the first one leaves the place of the second */
    bd = play(discs, "auto", 1);
    scene = "auto, late";
    check(upto(bd, 90), "read");
    bd_hdmv_open_page(bd, 2);
    equal(page, 100, "the button acts before the next page opens");
    reads = 0;
    check(upto(bd, 5), "read");
    equal(item, 1, "it acts");
    equal(last_page, 100, "and the page that it left was not shown");
    bd_close(bd);

    /* read to the end before the picture of the button */
    bd = play(discs, "auto", 1);
    scene = "auto, at the end";
    check(upto(bd, 100), "read the first item");
    check(upto(bd, 150), "and the second");
    for (int i = 0; i < 5; i++) {
        once(bd);
    }
    equal(playlist, 0, "the movie object waits");
    bd_hdmv_open_page(bd, 1);
    reads = 0;
    check(upto(bd, 5), "read");
    equal(playlist, 0, "the button acts in its playlist");
    equal(item, 1, "and goes where it says");
    bd_close(bd);
}

static void items(const char *discs)
{
    BLURAY *bd = play(discs, "items", 1);
    double at = 0;

    check(upto(bd, 50), "read");
    equal(item, 1, "the second item");
    equal(page, -1, "no page is open");
    equal(waiting(bd, 0, &at), 1, "the page of the first item waits");
    check(at == 2, "for its picture");
    equal(waiting(bd, 1, &at), 2, "and that of the second one");
    check(at == 1, "for its own, in the time of its own clip");
    bd_hdmv_open_page(bd, 1);
    equal(page, 100, "each opens");
    bd_hdmv_open_page(bd, 2);
    equal(page, 500, "in its turn");
    bd_close(bd);
}

static void many(const char *discs)
{
    BLURAY *bd = play(discs, "many", 1);

    check(upto(bd, 32 * 12 - 6), "read");
    equal(page, -1, "32 pages wait");
    check(upto(bd, 33 * 12 - 6), "read");
    equal(page, 132, "with one more they open");
    equal(waiting(bd, 0, NULL), 0, "none waits");
    check(upto(bd, 34 * 12 - 6), "read");
    equal(waiting(bd, 0, NULL), 34, "and the next one does");
    bd_close(bd);
}

static char label[64];

static BLURAY *streams(const char *discs, const char *name, int timing)
{
    BLURAY *bd = play(discs, name, timing);
    snprintf(label, sizeof(label), "%s, %s", name, timing ? "timing" : "no timing");
    scene = label;
    return bd;
}

/* the page number seq, that was read, over what is on screen before it: at once or, with menu timing, with its
 * picture */
static void opens(BLURAY *bd, int timing, uint32_t seq, int before, int want, double when)
{
    double at = -1;
    if (timing) {
        equal(page, before, "what is on screen stays until its picture");
        equal(waiting(bd, seq - 1, &at), seq, "the page waits");
        check(at == when, "for the picture of its time");
        bd_hdmv_open_page(bd, seq);
    }
    equal(page, want, "the page is open");
}

static void press(BLURAY *bd, int key, const char *what)
{
    check(bd_user_input(bd, -1, key) >= 0, what);
}

static void menus_of_items(const char *discs, int timing)
{
    static const char * const late[] = {"late", "latesub"};
    static const char * const each[] = {"eachpath", "eachplay", "inside"};
    static const char * const kept[] = {"gap", "same"};
    BLURAY *bd;
    int n, drawn;

    for (n = 0; n < 2; n++) {
        bd = streams(discs, late[n], timing);
        check(upto(bd, 48), "read");
        equal(page, -1, "the first item has no menu");
        equal(waiting(bd, 0, NULL), 0, "nor does one wait");
        check(upto(bd, 54), "read");
        equal(item, 1, "the second item");
        opens(bd, timing, 1, -1, 100, 0);
        once(bd);
        equal(menu, 1, "the menu is told");
        press(bd, BD_VK_RIGHT, "it takes an arrow");
        press(bd, BD_VK_ENTER, "and its button is pressed");
        reads = 0;
        check(upto(bd, 3), "read");
        equal(playlist, 1, "which acts");
        bd_close(bd);
    }

    for (n = 0; n < 3; n++) {
        bd = streams(discs, each[n], timing);
        check(upto(bd, 48), "read");
        equal(page, 100, "the menu of the first item");
        check(upto(bd, 54), "read");
        equal(item, 1, "the second item");
        opens(bd, timing, 1, 100, 500, 0);
        equal(last_page, 500, "and no other was shown");
        press(bd, BD_VK_ENTER, "its button is pressed");
        reads = 0;
        check(upto(bd, 3), "read");
        equal(playlist, 1, "and acts");
        bd_close(bd);
    }

    bd = streams(discs, "from", timing);
    check(upto(bd, 5), "read");
    equal(item, 1, "played from the second item on");
    equal(page, 500, "with its menu");
    equal(shown, 1, "and not the one of the first");
    bd_close(bd);

    bd = streams(discs, "skip", timing);
    check(upto(bd, timing ? 54 : 20), "read");
    equal(waiting(bd, 0, NULL), timing, "with menu timing the menu of the second item waits");
    press(bd, BD_VK_ENTER, "the button of the first is pressed");
    reads = 0;
    check(upto(bd, 5), "read");
    equal(item, 1, "it goes to the second item");
    opens(bd, timing, 2, 100, 500, 0);
    bd_close(bd);

    /* each in the film, with its own PID */
    bd = streams(discs, "pids", timing);
    check(upto(bd, 54), "read");
    equal(item, 1, "the second item");
    if (timing) {
        opens(bd, timing, 1, -1, 100, 0);
        opens(bd, timing, 2, 100, 500, 0);
        equal(shown, 2, "each once");
        equal(waiting(bd, 0, NULL), 0, "none waits: the page that was not whole is gone");
    }
    equal(page, 500, "has its menu");
    equal(last_page, 500, "and the page that was not whole was not shown");
    press(bd, BD_VK_RIGHT, "it takes an arrow");
    equal(page, 500, "and draws both buttons, with nothing of the page that was not whole");
    bd_close(bd);

    /* the menu goes on in the second item, with the button that was selected */
    for (n = 0; n < 2; n++) {
        bd = streams(discs, kept[n], timing);
        check(upto(bd, 5), "read");
        if (timing && !n) {
            bd_hdmv_open_page(bd, 1);
        }
        equal(page, 100, "the menu of the first item");
        press(bd, BD_VK_RIGHT, "takes an arrow");
        drawn = shown;
        check(upto(bd, n ? 54 : 64), "read");
        equal(item, 1, "the second item");
        equal(page, 100, "the menu goes on");
        equal(shown, drawn, "as it was");
        equal(waiting(bd, n ? 0 : 1, NULL), 0, "and no other waits");
        equal(closed, 0, "nor did it close");
        press(bd, BD_VK_ENTER, "the button that was selected is pressed");
        reads = 0;
        check(upto(bd, 3), "read");
        equal(playlist, 1, "and acts");
        bd_close(bd);
    }

    /* the program of the disc chooses another of the menus of the item */
    bd = streams(discs, "choose", timing);
    check(upto(bd, 5), "read");
    if (timing) {
        bd_hdmv_open_page(bd, 1);
    }
    equal(page, 100, "the first menu");
    press(bd, BD_VK_ENTER, "its button is pressed");
    check(upto(bd, 34), "read");
    opens(bd, timing, 2, 100, 500, 3);
    bd_close(bd);

    bd = streams(discs, "choosesub", timing);
    check(upto(bd, 5), "read");
    equal(page, 100, "the first menu");
    press(bd, BD_VK_ENTER, "its button is pressed");
    check(upto(bd, 8), "read");
    opens(bd, timing, 1, 100, 500, 0);
    bd_close(bd);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        return 2;
    }
    pages(argv[1]);
    loop(argv[1]);
    stays(argv[1]);
    acts(argv[1]);
    items(argv[1]);
    many(argv[1]);
    menus_of_items(argv[1], 0);
    menus_of_items(argv[1], 1);
    equal(bd_hdmv_waiting_page(NULL, 0, NULL, NULL), 0, "no disc, no page");
    printf("MENUTIMING %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
    return failed != 0;
}
