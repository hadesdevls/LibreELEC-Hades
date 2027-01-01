/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */

/*
 * The screens before the interface: what one says and how far it is come as lines of text (the scene, below), its
 * writing in the language of the person (texts), and the drawing of it at the size of a display. Nothing here touches
 * a device: the tests on the build host draw them as they are.
 *
 * A scene is lines of fields parted by tabs. <text> is one or more fields: the number of a text (make-texts.py) and what
 * goes in the place of its {0}, {1}..., or "=" and the text itself.
 *
 *   layout ring|side|card|plain   ring: a progress in the middle, its text under it. side: the mark at the left, the
 *                                 text and its cards at the right. card: the picture of the start (splash) with a card
 *                                 under its name. plain: black, with one card's worth of text in the middle. A card that
 *                                 is alone in the middle (ring, card) is as wide as what it says.
 *   lang <es_es>                  of the texts, and which way they run
 *   splash <prefix> <fit|stretch> the picture of the layout card (picture.h, picture_choose())
 *   title <text>    line <text>   (as many lines as needed: each its own paragraph)
 *   spin                          how much is left is not known: the light goes round, and no number
 *   percent <0..100>
 *   file <bytes> <path>           how much of a file of that size is there
 *   count <seconds>               from when the scene is first drawn: the number, and the ring that empties
 *   step <done|now|next> <text>   the steps of the whole, side by side
 *   card <icon> <plain|on>        a card, which the lines cardtitle and cardline after it fill; "on" is the white one
 *   cardtitle <text>    cardline <text>    cardwarning <text>   (a cardline that is to be seen first)
 *   carddigits <text>             a code, each digit in a place of its own, from left to right in every language: "." (U+00B7)
 *                                 is a place that is left, a round dot (U+2022) one whose digit is not shown, [6] the digit
 *                                 that is being chosen and _ the place where the next one goes; spaces part its groups
 *   bar <kept|free|ours> <n> [<text>]   a part of a bar under the lines of the card, as wide as its share of all of
 *                                 them, and what it is, under the bar
 *   more <up|down>                in the place of a card: there are more of them above, or below
 *   code                          the card shows the code of the help (help.qr) in the place of its icon
 *   tick <on|off> <text>         a box under the keys, ticked or not, with its words; ticknote <text>: what it means
 *   keys <U|D|L|R|ok ...>         the card shows these keys; typed <n> [<m>]: how many keys were pressed already, and
 *                                 how many of them, from the first, are these (all of them, when it is not said)
 *   on <display>                  what comes after it is the scene of that display alone (card0-HDMI-A-1), in place of the
 *                                 part before the first of these
 */
#ifndef HADES_SCREENS_H
#define HADES_SCREENS_H

#include "paint.h"
#include "type.h"

/* what the screens are drawn with: <folder>/fonts, <folder>/texts, <folder>/help.qr */
struct studio {
	struct type *type;
	char folder[200];
	bool dark[64 * 64]; /* the code of the help; code: its side, 0 without one */
	int code;
	bool lost; /* a text of the last scene did not fit (it is cut, with "..."), or its cards did not */
	/* the texts of a language, and the ones of English for what it lacks */
	char lang[12];
	char *text, *english;
};

int studio_open(struct studio *s, const char *folder, char *err, size_t errlen);
void studio_close(struct studio *s);
/* The text number id of the language lang (en_gb where that one has none), with args in the place of {0}, {1}...; ""
 * where there is none. False when out had no room for all of it. */
bool studio_text(struct studio *s, const char *lang, int id, const char *const *args, int nargs, char *out, size_t len);
/* is there a language of that name? */
bool studio_has(struct studio *s, const char *lang);

enum layout { L_RING, L_SIDE, L_CARD, L_PLAIN };
enum how { H_NONE, H_SPIN, H_PERCENT, H_FILE, H_COUNT };

#define S_LINES 8
#define S_STEPS 6
#define S_CARDS 9
#define S_BARS 8
#define S_KEYS 14
#define S_TEXT 700

struct scene_card {
	char icon[12];
	bool on, code;
	char title[S_TEXT];
	char line[S_LINES][S_TEXT];
	bool warning[S_LINES], digits[S_LINES]; /* of its lines */
	int lines;
	char keys[S_KEYS]; /* U D L R, k for ok */
	int nkeys, typed, right; /* the keys pressed, and how many of them, from the first, are the ones shown */
	char tick[S_TEXT], note[S_TEXT]; /* what the box under the keys says, and what it means */
	bool ticked;
	struct { char kind; float share; char text[120]; } bar[S_BARS]; /* kind: k f o (kept, free, ours) */
	int bars;
	char more; /* u d: no card, but the sign that there are more above, or below */
};

struct scene {
	enum layout layout;
	char lang[12];
	char splash[200];
	bool stretch;
	char title[S_TEXT];
	char line[S_LINES][S_TEXT];
	int lines;
	enum how how;
	double percent, count, bytes;
	char path[400];
	struct { char state; char text[S_TEXT]; } step[S_STEPS]; /* state: d n x (done, now, next) */
	int steps;
	struct scene_card card[S_CARDS];
	int cards;
	bool cut; /* a text had more letters than there is room for here */
};

/* The scene of the display named display out of text. 0, or -1 with why in err. */
int scene_read(struct studio *s, const char *text, const char *display, struct scene *out, char *err, size_t errlen);

/* the part of a drawn screen that moves */
struct moving {
	float cx, cy, radius, s;
	int x, y, w, h;     /* what is drawn again each time; w 0: nothing moves */
	float shown;        /* the progress on the screen, which follows the one of the scene without a jump */
	double began, last; /* when (seconds) */
	uint32_t *still;    /* what is under it */
	int percent;        /* the number that is written, -1: none */
};

/* All of the scene on the canvas (its size is the size of the display), but for what moves. 0, or -1 with why. */
int scene_draw(struct studio *s, const struct scene *sc, struct canvas *c, struct moving *m, char *err, size_t errlen);
/* Do all of its texts fit on a screen of w by h? (nothing is drawn) */
bool scene_fits(struct studio *s, const struct scene *sc, int w, int h);
/* What moves, as it is at the time now (seconds, of any clock). */
void scene_move(struct studio *s, const struct scene *sc, struct canvas *c, struct moving *m, double now);
void moving_free(struct moving *m);

#endif
