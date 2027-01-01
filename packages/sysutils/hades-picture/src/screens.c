// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/* The screens before the interface (screens.h). */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "picture.h"
#include "screens.h"

#define ENGLISH "en_gb"

/* ---------------------------------------------------------------- the texts */

static char *read_all(const char *path, size_t most)
{
	FILE *f = fopen(path, "re");
	char *s;
	size_t n;

	if (!f)
		return NULL;
	s = malloc(most + 1);
	n = s ? fread(s, 1, most, f) : 0;
	fclose(f);
	if (s)
		s[n] = 0;
	return s;
}

static bool lang_name(const char *lang)
{
	size_t i, n = strlen(lang);

	for (i = 0; i < n; i++)
		if (!islower((unsigned char)lang[i]) && lang[i] != '_' && lang[i] != '@' && !isdigit((unsigned char)lang[i]))
			return false;
	return n >= 2 && n < 12;
}

static char *texts_of(struct studio *s, const char *lang)
{
	char path[300];

	if (!lang_name(lang))
		return NULL;
	snprintf(path, sizeof(path), "%s/texts/%s", s->folder, lang);
	return read_all(path, 1 << 18);
}

bool studio_has(struct studio *s, const char *lang)
{
	char path[300];

	snprintf(path, sizeof(path), "%s/texts/%s", s->folder, lang);
	return lang_name(lang) && !access(path, R_OK);
}

int studio_open(struct studio *s, const char *folder, char *err, size_t errlen)
{
	char path[300], *code;
	size_t i;
	int n = 0;

	memset(s, 0, sizeof(*s));
	snprintf(s->folder, sizeof(s->folder), "%s", folder);
	snprintf(path, sizeof(path), "%s/fonts", folder);
	s->type = type_open(path, err, errlen);
	if (!s->type)
		return -1;
	s->english = texts_of(s, ENGLISH);
	if (!s->english) {
		snprintf(err, errlen, "%s: no texts", folder);
		studio_close(s);
		return -1;
	}
	/* (rows of 0 and 1: as many of them as the code has squares on a side) */
	snprintf(path, sizeof(path), "%s/help.qr", folder);
	code = read_all(path, sizeof(s->dark) * 2);
	if (code) {
		s->code = (int)strspn(code, "01");
		for (i = 0; code[i] && n < 64 * 64; i++)
			if (code[i] == '0' || code[i] == '1')
				s->dark[n++] = code[i] == '1';
		if (s->code < 21 || s->code > 64 || n != s->code * s->code)
			s->code = 0;
	}
	free(code);
	return 0;
}

void studio_close(struct studio *s)
{
	type_close(s->type);
	free(s->text);
	free(s->english);
	memset(s, 0, sizeof(*s));
}

/* the line "<id> <text>" of a language: its text, or NULL */
static const char *text_line(const char *all, int id, size_t *len)
{
	char key[16];
	size_t n = (size_t)snprintf(key, sizeof(key), "%d ", id);

	while (all && *all) {
		size_t l = strcspn(all, "\n");

		if (!strncmp(all, key, n) && l > n) {
			*len = l - n;
			return all + n;
		}
		all += l + (all[l] == '\n');
	}
	return NULL;
}

bool studio_text(struct studio *s, const char *lang, int id, const char *const *args, int nargs, char *out, size_t len)
{
	const char *t;
	size_t n = 0, i, used = 0;

	out[0] = 0;
	if (strcmp(lang, s->lang)) {
		free(s->text);
		s->text = strcmp(lang, ENGLISH) ? texts_of(s, lang) : NULL;
		snprintf(s->lang, sizeof(s->lang), "%s", lang);
	}
	t = text_line(s->text, id, &n);
	if (!t)
		t = text_line(s->english, id, &n);
	for (i = 0; t && i < n && used + 1 < len; i++) {
		if (t[i] == '\\' && i + 1 < n && t[i + 1] == 'n') {
			out[used++] = '\n';
			i++;
		} else if (t[i] == '{' && i + 2 < n && isdigit((unsigned char)t[i + 1]) && t[i + 2] == '}') {
			const char *a = t[i + 1] - '0' < nargs ? args[t[i + 1] - '0'] : "";
			size_t l = strlen(a);

			if (l > len - used - 1) {
				l = len - used - 1;
				n = 0;
			}
			memcpy(out + used, a, l);
			used += l;
			i += 2;
		} else {
			out[used++] = t[i];
		}
	}
	out[used] = 0;
	return !t || (i >= n && n);
}

/* ---------------------------------------------------------------- a scene */

/* a text given by the fields f: "=..." is the text, a number names one */
static void field_text(struct studio *s, struct scene *sc, char **f, int n, char *out, size_t len)
{
	const char *args[8];
	int i;

	out[0] = 0;
	if (n < 1)
		return;
	if (f[0][0] == '=') {
		sc->cut |= (size_t)snprintf(out, len, "%s", f[0] + 1) >= len;
		return;
	}
	for (i = 1; i < n && i <= 8; i++)
		args[i - 1] = f[i];
	sc->cut |= !studio_text(s, sc->lang, atoi(f[0]), args, i - 1, out, len);
}

int scene_read(struct studio *s, const char *text, const char *display, struct scene *out, char *err, size_t errlen)
{
	char *all = strdup(text), *line, *save = NULL;
	struct scene_card *card = NULL;
	bool mine = true, own = false;
	char want[64];

	memset(out, 0, sizeof(*out));
	out->layout = L_SIDE;
	strcpy(out->lang, ENGLISH);
	if (!all) {
		snprintf(err, errlen, "no memory");
		return -1;
	}
	/* (is there a part for this display alone?) */
	snprintf(want, sizeof(want), "\non\t%s\n", display ? display : "");
	own = display && *display && strstr(text, want);
	for (line = strtok_r(all, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		char *f[12] = { 0 }, *at = line;
		int n = 0;

		while (at && n < 12)
			f[n++] = strsep(&at, "\t");
		if (!strcmp(f[0], "on")) {
			mine = own && n > 1 && !strcmp(f[1], display);
			if (mine) {
				char lang[12];

				memcpy(lang, out->lang, sizeof(lang));
				memset(out, 0, sizeof(*out));
				out->layout = L_SIDE;
				memcpy(out->lang, lang, sizeof(lang));
				card = NULL;
			}
			continue;
		}
		if (!mine)
			continue;
		if (!strcmp(f[0], "layout") && n > 1) {
			out->layout = !strcmp(f[1], "ring") ? L_RING : !strcmp(f[1], "card") ? L_CARD : !strcmp(f[1], "plain") ? L_PLAIN : L_SIDE;
		} else if (!strcmp(f[0], "lang") && n > 1) {
			snprintf(out->lang, sizeof(out->lang), "%s", studio_has(s, f[1]) ? f[1] : ENGLISH);
		} else if (!strcmp(f[0], "splash") && n > 1) {
			snprintf(out->splash, sizeof(out->splash), "%s", f[1]);
			out->stretch = n > 2 && !strcmp(f[2], "stretch");
		} else if (!strcmp(f[0], "title")) {
			field_text(s, out, f + 1, n - 1, out->title, sizeof(out->title));
		} else if (!strcmp(f[0], "line") && out->lines < S_LINES) {
			field_text(s, out, f + 1, n - 1, out->line[out->lines], S_TEXT);
			out->lines += out->line[out->lines][0] != 0;
		} else if (!strcmp(f[0], "spin")) {
			out->how = H_SPIN;
		} else if (!strcmp(f[0], "percent") && n > 1) {
			out->how = H_PERCENT;
			out->percent = atof(f[1]);
		} else if (!strcmp(f[0], "file") && n > 2) {
			out->how = H_FILE;
			out->bytes = atof(f[1]);
			snprintf(out->path, sizeof(out->path), "%s", f[2]);
		} else if (!strcmp(f[0], "count") && n > 1) {
			out->how = H_COUNT;
			out->count = atof(f[1]);
		} else if (!strcmp(f[0], "step") && n > 2 && out->steps < S_STEPS) {
			out->step[out->steps].state = !strcmp(f[1], "done") ? 'd' : !strcmp(f[1], "now") ? 'n' : 'x';
			field_text(s, out, f + 2, n - 2, out->step[out->steps++].text, S_TEXT);
		} else if (!strcmp(f[0], "card") && n > 1 && out->cards < S_CARDS) {
			card = &out->card[out->cards++];
			snprintf(card->icon, sizeof(card->icon), "%s", f[1]);
			card->on = n > 2 && !strcmp(f[2], "on");
		} else if (!strcmp(f[0], "cardtitle") && card) {
			field_text(s, out, f + 1, n - 1, card->title, sizeof(card->title));
		} else if ((!strcmp(f[0], "cardline") || !strcmp(f[0], "cardwarning") || !strcmp(f[0], "carddigits")) && card &&
			   card->lines < S_LINES) {
			card->warning[card->lines] = f[0][4] == 'w';
			card->digits[card->lines] = f[0][4] == 'd';
			field_text(s, out, f + 1, n - 1, card->line[card->lines], S_TEXT);
			card->lines += card->line[card->lines][0] != 0;
		} else if (!strcmp(f[0], "more") && n > 1 && out->cards < S_CARDS) {
			out->card[out->cards++].more = f[1][0];
			card = NULL;
		} else if (!strcmp(f[0], "bar") && card && n > 2 && card->bars < S_BARS) {
			card->bar[card->bars].kind = f[1][0];
			card->bar[card->bars].share = fmaxf(0, (float)atof(f[2]));
			field_text(s, out, f + 3, n - 3, card->bar[card->bars].text, sizeof(card->bar[0].text));
			card->bars++;
		} else if (!strcmp(f[0], "code") && card) {
			card->code = s->code > 0;
		} else if (!strcmp(f[0], "keys") && card && n > 1) {
			char *k = strtok(f[1], " ");

			for (; k && card->nkeys < S_KEYS; k = strtok(NULL, " "))
				card->keys[card->nkeys++] = !strcmp(k, "ok") ? 'k' : k[0];
		} else if (!strcmp(f[0], "typed") && card && n > 1) {
			card->typed = atoi(f[1]);
			card->right = n > 2 ? atoi(f[2]) : card->typed;
		} else if (!strcmp(f[0], "tick") && card && n > 2) {
			card->ticked = !strcmp(f[1], "on");
			field_text(s, out, f + 2, n - 2, card->tick, sizeof(card->tick));
		} else if (!strcmp(f[0], "ticknote") && card && n > 1) {
			field_text(s, out, f + 1, n - 1, card->note, sizeof(card->note));
		} else if (f[0][0]) {
			snprintf(err, errlen, "not a line of a scene: %.60s", f[0]);
			free(all);
			return -1;
		}
	}
	free(all);
	return 0;
}

/* ---------------------------------------------------------------- the drawing */

/* the design is for 1080 lines, and for a screen that is no narrower than this */
#define NARROWEST 1620.0f

struct desk {
	struct studio *s;
	const struct scene *sc;
	struct canvas *c;
	float k, W, H; /* the scale, and the size of the screen in units of the design */
	bool rtl;
};

/* the text of the block b again in lines no wider than wide: does it take as many of them? Then it is in b */
static bool narrower(struct desk *d, const char *t, enum weight w, float leading, float wide, struct block *b)
{
	struct block n, old = *b;

	if (type_set(d->s->type, d->sc->lang, t, b->px, w, leading, 0, wide, &n))
		return false;
	if (n.nl > b->nl || n.width > wide + 1) {
		block_free(&n);
		return false;
	}
	*b = n;
	block_free(&old);
	return true;
}

/* A paragraph at (x, y) in units of the design; how high it is. draw false: only that. With width it is in a card that is
 * as wide as what it says: how wide it has to be at least, and then how wide it is. */
static float words_wide(struct desk *d, const char *t, float px, enum weight w, float leading, float x, float y, float wide,
			int most, enum align align, uint32_t rgb, bool draw, float *width)
{
	struct block b;
	float h;

	if (!*t || type_fit(d->s->type, d->sc->lang, t, px * d->k, w, leading, wide * d->k, most, 0.72f, &b)) {
		if (width)
			*width = 0;
		return 0;
	}
	if (b.nl > 1 && !b.cut && (align == AT_CENTER || width)) {
		/* (lines of much the same length: as narrow as it goes without another line) */
		float lo = fmaxf(b.width / 2, width ? *width * d->k - 1 : 0), hi = b.width;

		while (hi - lo > 8 * d->k) {
			float at = (lo + hi) / 2;

			if (narrower(d, t, w, leading, at, &b))
				hi = at;
			else
				lo = at;
		}
	} else if (b.nl > 1 && !b.cut) {
		/* (the last line would be a word or two alone: a little narrower, so that it is not) */
		float at = b.width;

		while (b.l[b.nl - 1].width < 0.25f * b.width && at > 0.7f * b.width) {
			at -= 12 * d->k;
			if (at < b.width && !narrower(d, t, w, leading, at, &b))
				break;
		}
	}
	if (draw)
		type_draw(d->c, d->s->type, &b, x * d->k, y * d->k, wide * d->k, align, rgb, 1);
	if (b.cut)
		d->s->lost = true;
	h = b.height / d->k;
	if (width)
		*width = b.width / d->k;
	block_free(&b);
	return h;
}

static float words(struct desk *d, const char *t, float px, enum weight w, float leading, float x, float y, float wide,
		   int most, enum align align, uint32_t rgb, bool draw)
{
	return words_wide(d, t, px, w, leading, x, y, wide, most, align, rgb, draw, NULL);
}

/* where something that is w wide goes, x from the side where a line starts */
static float side(const struct desk *d, float x, float w, float within, float at)
{
	return d->rtl ? at + within - x - w : at + x;
}

#define PAD 34.0f
#define ICON 52.0f
#define KEY 54.0f
#define BOX 36.0f /* the box that is ticked, and the room at its side */
#define BOXED (BOX + 16)
#define BAR 22.0f
#define LEGEND 24.0f
#define MORE 30.0f

/* A code (carddigits) at (x, y), in no more than wide; how high it is, and how wide in width. A short one, which somebody
 * has to remember or type elsewhere, is larger. */
static float digits(struct desk *d, const char *t, float x, float y, float wide, bool on, bool draw, float *width)
{
	uint32_t ink = on ? C_ON_FOCUS : C_TEXT, faint = on ? 0xb4b3ae : 0x5b5e68;
	float cell, places = 0, h, at = 0;
	const char *p;
	int gaps = 0;
	bool large;

	for (p = t; *p; p++) {
		if (*p == ' ')
			gaps += p[1] != ' ';
		else if (*p != '[' && *p != ']' && (*p & 0xc0) != 0x80)
			places++;
	}
	large = places <= 8 && !gaps;
	cell = fminf(large ? 50 : 27, wide / fmaxf(1, places + 1.4f * gaps));
	h = cell * (large ? 1.28f : 1.7f);
	*width = (places + 1.4f * gaps) * cell;
	if (!draw)
		return h;
	x = side(d, large ? -0.17f * cell : 0, *width, wide, x);
	for (p = t; *p; p++) {
		bool chosen = *p == '[' || *p == '_';
		float cx = x + at + cell / 2, cy = y + h / 2;

		if (*p == ' ') {
			at += p[1] != ' ' ? 1.4f * cell : 0;
			continue;
		}
		if (chosen)
			paint_plate(d->c, (cx - cell / 2 - 1) * d->k, (cy - h * 0.46f) * d->k, (cell + 2) * d->k, h * 0.92f * d->k,
				    cell * 0.34f * d->k, C_WARM, 1, 0, 0);
		p += *p == '[';
		if (isdigit((unsigned char)*p)) {
			char one[2] = { *p, 0 };
			struct block b;

			if (!type_set(d->s->type, ENGLISH, one, cell * (large ? 1.32f : 1.45f) * d->k, large ? MEDIUM : REGULAR, 1, 0, 0, &b)) {
				type_draw(d->c, d->s->type, &b, cx * d->k - b.width / 2, cy * d->k - b.height / 2, b.width, AT_CENTER,
					  chosen ? C_ON_FOCUS : ink, 1);
				block_free(&b);
			}
		} else if (!strncmp(p, "\u2022", 3)) {
			paint_dot(d->c, cx * d->k, cy * d->k, cell * 0.27f * d->k, ink, 1);
		} else if (*p != '_') {
			paint_dot(d->c, cx * d->k, cy * d->k, cell * 0.11f * d->k, faint, 1);
		}
		while ((p[1] & 0xc0) == 0x80)
			p++;
		p += p[1] == ']';
		at += cell;
	}
	return h;
}

/* the parts of a disk, side by side, and what each is under them; how high that is */
static float bar_draw(struct desk *d, const struct scene_card *k, float x, float y, float w, uint32_t soft, bool draw)
{
	float all = 0, room = w, at = 0, wide = 0, px = LEGEND, h = BAR;
	struct block b[S_BARS];
	int i;

	for (i = 0; i < k->bars; i++)
		all += k->bar[i].share;
	/* (none is so narrow that it is not seen; they stand 5 apart) */
	room -= 5.0f * (k->bars - 1) + 12.0f * k->bars;
	for (i = 0; draw && i < k->bars; i++) {
		char kind = k->bar[i].kind;
		float wi = 12 + (all > 0 ? room * k->bar[i].share / all : 0);

		paint_plate(d->c, side(d, at, wi, w, x) * d->k, y * d->k, wi * d->k, BAR * d->k, 6 * d->k,
			    kind == 'o' ? C_WARM : kind == 'k' ? 0x8b8e97 : 0x24262d, 1, kind == 'f' ? fmaxf(1, 1.6f * d->k) : 0, 0x4a4d57);
		at += wi + 5;
	}
	for (;;) {
		wide = 0;
		for (i = 0; i < k->bars; i++) {
			memset(&b[i], 0, sizeof(b[i]));
			if (k->bar[i].text[0] && !type_set(d->s->type, d->sc->lang, k->bar[i].text, px * d->k, REGULAR, 1.2f, 0, 0, &b[i]))
				wide += b[i].width / d->k + 24 + (wide > 0 ? 30 : 0);
		}
		if (wide <= w || px < LEGEND * 0.6f)
			break;
		px *= fmaxf(0.8f, w / wide * 0.99f);
		for (i = 0; i < k->bars; i++)
			block_free(&b[i]);
	}
	if (wide > w)
		d->s->lost = true;
	if (wide > 0)
		h += 14 + LEGEND * 1.2f;
	at = 0;
	for (i = 0; i < k->bars; i++) {
		char kind = k->bar[i].kind;
		float bw = b[i].width / d->k;

		if (draw && bw > 0) {
			paint_plate(d->c, side(d, at, 14, w, x) * d->k, (y + BAR + 14 + LEGEND * 0.6f - 7) * d->k, 14 * d->k, 14 * d->k, 5 * d->k,
				    kind == 'o' ? C_WARM : kind == 'k' ? 0x8b8e97 : 0x24262d, 1, kind == 'f' ? fmaxf(1, 1.6f * d->k) : 0, 0x4a4d57);
			type_draw(d->c, d->s->type, &b[i], side(d, at + 24, bw, w, x) * d->k,
				  (y + BAR + 14 + LEGEND * 0.6f) * d->k - b[i].height / 2, b[i].width, AT_CENTER, soft, 1);
		}
		at += bw > 0 ? bw + 24 + 30 : 0;
		block_free(&b[i]);
	}
	return h;
}

/* the room over a line of a card */
static float above(const struct scene_card *k, int i)
{
	if (!i && !k->title[0])
		return 0;
	return k->digits[i] != (i && k->digits[i - 1]) ? 14 : 4;
}

/* hug: the card is as wide as what it says, in the middle of w (one with a code of squares, keys or a bar takes all of it) */
static float card_draw(struct desk *d, const struct scene_card *k, float x, float y, float w, bool hug, bool draw)
{
	float code = 264, lead = k->code ? code + 30 : k->icon[0] ? ICON + 28 : 0, tw = w - 2 * PAD - lead, h = 0, th[S_LINES + 1];
	float says = 0, means = 0; /* how high the words of the box are, and those of what it means */
	uint32_t strong = k->on ? C_ON_FOCUS : C_TEXT, soft = k->on ? C_ON_SOFT : C_SOFT, warning = k->on ? C_ON_WARNING : C_WARNING;
	float tx, all, most = 0, is, *said;
	int i, per = (int)((tw + 12) / (KEY + 12));

	hug = hug && !k->code && !k->nkeys && !k->bars && !k->tick[0];
	said = hug ? &is : NULL;

	if (k->more) {
		if (draw)
			paint_icon(d->c, k->more == 'u' ? "up" : "down", (x + (w - MORE) / 2) * d->k, y * d->k, MORE * d->k, C_SOFT, 1);
		return MORE;
	}
	is = 0;
	if (hug)
		for (i = 0; i < k->lines; i++)
			if (k->digits[i]) {
				digits(d, k->line[i], 0, 0, tw, k->on, false, &is);
				most = fmaxf(most, is);
			}
	is = most;
	th[0] = words_wide(d, k->title, 34, MEDIUM, 1.22f, 0, 0, tw, 3, AT_START, 0, false, said);
	h = th[0];
	most = fmaxf(most, is);
	for (i = 0; i < k->lines; i++) {
		is = most;
		if (k->digits[i])
			th[i + 1] = digits(d, k->line[i], 0, 0, tw, k->on, false, &is);
		else
			th[i + 1] = words_wide(d, k->line[i], 26, REGULAR, 1.30f, 0, 0, tw, 8, AT_START, 0, false, said);
		h += th[i + 1] + above(k, i);
		most = fmaxf(most, is);
	}
	if (k->nkeys)
		h += 18 + ceilf((float)k->nkeys / per) * (KEY + 12) - 12;
	if (k->tick[0]) {
		says = words(d, k->tick, 26, REGULAR, 1.30f, 0, 0, tw - BOXED, 3, AT_START, 0, false);
		means = k->note[0] ? 6 + words(d, k->note, 23, REGULAR, 1.30f, 0, 0, tw - BOXED, 5, AT_START, 0, false) : 0;
		h += 22 + fmaxf(BOX, says) + means;
	}
	if (k->bars)
		h += 16 + bar_draw(d, k, 0, 0, tw, 0, false);
	all = fmaxf(h, k->code ? code : ICON) + 2 * (k->code ? 26 : PAD - 6);
	if (!draw)
		return all;
	if (hug) {
		/* (the sign at the side has room of its own there already: the words are a little farther from the other) */
		float wide = fminf(w, most + 2 * PAD + lead + (lead > 0 ? 10 : 0));

		x += (w - wide) / 2;
		w = wide;
		tx = side(d, PAD + lead, tw, w, x);
		if (d->rtl)
			tx = x + w - PAD - lead - tw;
	} else {
		tx = side(d, PAD + lead, tw, w, x);
	}
	paint_plate(d->c, x * d->k, y * d->k, w * d->k, all * d->k, PAD * d->k, k->on ? C_TEXT : C_PLATE, 1,
		    k->on ? 0 : fmaxf(1, 1.6f * d->k), C_EDGE);
	if (k->code)
		paint_code(d->c, d->s->dark, d->s->code, side(d, 26, code, w, x) * d->k, (y + (all - code) / 2) * d->k,
			   code * d->k, 16 * d->k);
	else if (k->icon[0])
		paint_icon(d->c, k->icon, side(d, PAD, ICON, w, x) * d->k, (y + (all - ICON) / 2) * d->k, ICON * d->k,
			   !strcmp(k->icon, "warn") ? warning : k->on ? C_ON_FOCUS : C_WARM, 1);
	y += (all - h) / 2;
	words_wide(d, k->title, 34, MEDIUM, 1.22f, tx, y, tw, 3, AT_START, strong, true, said);
	y += th[0];
	for (i = 0; i < k->lines; i++) {
		y += above(k, i);
		is = most;
		if (k->digits[i])
			digits(d, k->line[i], tx, y, tw, k->on, true, &is);
		else
			words_wide(d, k->line[i], 26, REGULAR, 1.30f, tx, y, tw, 8, AT_START, k->warning[i] ? warning : soft, true, said);
		y += th[i + 1];
	}
	if (k->bars)
		bar_draw(d, k, tx, y + 16, tw, soft, true);
	/* (the keys are pressed from left to right in every language) */
	y += 18;
	for (i = 0; i < k->nkeys; i++) {
		const char *name = k->keys[i] == 'U' ? "up" : k->keys[i] == 'D' ? "down" : k->keys[i] == 'L' ? "left" :
				   k->keys[i] == 'R' ? "right" : "";
		float kx = tx + i % per * (KEY + 12), ky = y + i / per * (KEY + 12);
		bool typed = i < k->typed;

		paint_plate(d->c, kx * d->k, ky * d->k, KEY * d->k, KEY * d->k, 16 * d->k,
			    !typed ? k->on ? 0xdedcd5 : 0x24262d : i < k->right ? C_WARM : C_WRONG, 1, 0, 0);
		if (*name)
			paint_icon(d->c, name, (kx + 11) * d->k, (ky + 11) * d->k, (KEY - 22) * d->k, typed || k->on ? C_ON_FOCUS : C_TEXT, 1);
		else
			words(d, "OK", 24, MEDIUM, 1, kx, ky + (KEY - 24) / 2, KEY, 1, AT_CENTER, typed || k->on ? C_ON_FOCUS : C_TEXT, true);
	}
	if (k->tick[0]) {
		float high = fmaxf(BOX, says), bx = side(d, 0, BOX, tw, tx);

		y += k->nkeys ? ceilf((float)k->nkeys / per) * (KEY + 12) - 12 + 22 : 4;
		paint_plate(d->c, bx * d->k, (y + (high - BOX) / 2) * d->k, BOX * d->k, BOX * d->k, 11 * d->k,
			    k->ticked ? C_WARM : k->on ? 0xdedcd5 : 0x24262d, 1, 0, 0);
		if (k->ticked)
			paint_icon(d->c, "tick", (bx + 5) * d->k, (y + (high - BOX) / 2 + 5) * d->k, (BOX - 10) * d->k, C_ON_FOCUS, 1);
		words(d, k->tick, 26, REGULAR, 1.30f, side(d, BOXED, tw - BOXED, tw, tx), y + (high - says) / 2, tw - BOXED, 3, AT_START,
		      k->ticked ? strong : soft, true);
		if (k->note[0])
			words(d, k->note, 23, REGULAR, 1.30f, side(d, BOXED, tw - BOXED, tw, tx), y + high + 6, tw - BOXED, 5, AT_START,
			      k->ticked ? warning : soft, true);
	}
	return all;
}

/* the title, the lines and the cards in a column; how high it is */
static float column(struct desk *d, float x, float y, float w, enum align align, bool draw)
{
	const struct scene *sc = d->sc;
	float from = y;
	int i;

	y += words(d, sc->title, 58, MEDIUM, 1.16f, x, y, w, 3, align, C_TEXT, draw);
	for (i = 0; i < sc->lines; i++) {
		y += i ? 10 : 12;
		y += words(d, sc->line[i], 31, REGULAR, 1.32f, x, y, w, 9, align, C_SOFT, draw);
	}
	if (sc->cards && (sc->lines || sc->title[0]))
		y += 28;
	for (i = 0; i < sc->cards; i++) {
		y += i ? 18 : 0;
		y += card_draw(d, &sc->card[i], x, y, w, align == AT_CENTER && sc->cards == 1, draw);
	}
	return y - from;
}

/* the steps, in one row in the middle, or in two where they do not fit */
static void steps(struct desk *d, float y)
{
	const struct scene *sc = d->sc;
	struct block b[S_STEPS];
	float total = 0, x, px = 24, room = d->W - 160;
	int i, k;

	for (k = 0; k < 4; k++) {
		total = 0;
		for (i = 0; i < sc->steps; i++) {
			if (type_set(d->s->type, sc->lang, sc->step[i].text, px * d->k, sc->step[i].state == 'n' ? MEDIUM : REGULAR,
				     1.2f, 0, 0, &b[i]))
				memset(&b[i], 0, sizeof(b[i]));
			total += b[i].width / d->k + 48 + (i ? 14 : 0);
		}
		if (total <= room || k == 3)
			break;
		px *= fmaxf(0.8f, room / total);
		for (i = 0; i < sc->steps; i++)
			block_free(&b[i]);
	}
	x = (d->W - total) / 2;
	for (i = 0; i < sc->steps; i++) {
		int n = d->rtl ? sc->steps - 1 - i : i;
		bool now = sc->step[n].state == 'n', done = sc->step[n].state == 'd';
		float w = b[n].width / d->k + 48;

		paint_plate(d->c, x * d->k, y * d->k, w * d->k, 48 * d->k, 24 * d->k, now ? C_TEXT : C_PLATE, 1,
			    now ? 0 : fmaxf(1, 1.6f * d->k), C_EDGE);
		type_draw(d->c, d->s->type, &b[n], (x + 24) * d->k, (y + 24) * d->k - b[n].height / 2, b[n].width, AT_CENTER,
			  now ? C_ON_FOCUS : done ? C_TEXT : 0x8b8e97, 1);
		x += w + 14;
	}
	for (i = 0; i < sc->steps; i++)
		block_free(&b[i]);
}

#define RING 220.0f
#define RING_WIDE 1400
#define EDGE 60.0f
#define UNDER 0.27f /* the part of the picture of the start that is under its name */
#define GROWN 1.15f /* a card there is larger than among others */

/* how wide the card over the picture of the start is */
static float card_wide(const struct desk *d)
{
	return fminf(d->W - 160, 1180);
}

static float ring_size(const struct desk *d)
{
	return d->sc->cards ? 150 : RING;
}

static float ring_middle(const struct desk *d)
{
	return d->H / 2 - (d->sc->cards ? 210 : 110);
}

static float side_edge(const struct desk *d)
{
	return fminf(400, d->W * 0.24f);
}

static float side_wide(const struct desk *d)
{
	return fminf(d->W - 2 * side_edge(d) - 58 - 110, 1000);
}

/* by how much the scene is higher than the room for it; 0 or less where it fits */
static float over(struct desk *d)
{
	switch (d->sc->layout) {
	case L_RING:
		return ring_middle(d) + ring_size(d) + 92 + column(d, 0, 0, fminf(d->W - 160, RING_WIDE), AT_CENTER, false) +
		       (d->sc->steps ? 34 + 48 : 0) + EDGE - d->H;
	case L_SIDE:
		return column(d, 0, 0, side_wide(d), AT_START, false) + EDGE - d->H;
	case L_CARD:
		/* (the mark and the name of the picture of the start stay as they are) */
		return GROWN * column(d, 0, 0, card_wide(d) / GROWN, AT_CENTER, false) + EDGE - UNDER * d->H;
	default:
		return column(d, 0, 0, fminf(d->W - 200, 1100) - (d->sc->cards ? 136 : 0), AT_CENTER, false) + 2 * EDGE - d->H;
	}
}

/* the scale of the scene on a screen of w by h pixels: many words on a small screen, or in a language that takes more
 * room, have all of it smaller, until it fits */
static void scale(struct desk *d, int w, int h)
{
	float least;

	d->k = fminf(h / 1080.0f, w / NARROWEST);
	d->rtl = type_rtl(d->sc->lang);
	for (least = d->k * 0.6f;; d->k = fmaxf(d->k * 0.96f, least)) {
		d->W = w / d->k;
		d->H = h / d->k;
		d->s->lost = false;
		if (over(d) <= 0) {
			d->s->lost |= d->sc->cut;
			return;
		}
		if (d->k <= least)
			break;
	}
	d->s->lost = true;
}

bool scene_fits(struct studio *s, const struct scene *sc, int w, int h)
{
	struct desk d = { .s = s, .sc = sc };

	scale(&d, w, h);
	return !s->lost;
}

/* what moves: a ring of that radius around (cx, cy), in pixels, over what is drawn there already */
static int moves(struct desk *d, struct moving *m, float cx, float cy, float r, char *err, size_t errlen)
{
	struct canvas *c = d->c;
	float reach = r + 40 * d->k;
	int i;

	m->cx = cx;
	m->cy = cy;
	m->radius = r;
	m->s = d->k;
	m->x = (int)(cx - reach);
	m->y = (int)(cy - reach);
	m->w = m->h = (int)(2 * reach);
	m->x = m->x < 0 ? 0 : m->x;
	m->y = m->y < 0 ? 0 : m->y;
	m->w = m->x + m->w > c->w ? c->w - m->x : m->w;
	m->h = m->y + m->h > c->h ? c->h - m->y : m->h;
	m->percent = -1;
	m->still = malloc((size_t)m->w * m->h * 4);
	if (!m->still) {
		m->w = 0;
		snprintf(err, errlen, "no memory");
		return -1;
	}
	for (i = 0; i < m->h; i++)
		memcpy(m->still + (size_t)i * m->w, c->px + (size_t)(m->y + i) * c->w + m->x, (size_t)m->w * 4);
	return 0;
}

int scene_draw(struct studio *s, const struct scene *sc, struct canvas *c, struct moving *m, char *err, size_t errlen)
{
	struct desk d = { .s = s, .sc = sc, .c = c };
	size_t i, n = (size_t)c->w * c->h;
	float h, x, w, y;

	moving_free(m);
	scale(&d, c->w, c->h);
	for (i = 0; i < n; i++)
		c->px[i] = 0xff000000;

	if (sc->layout == L_RING) {
		float r = ring_size(&d), cy = ring_middle(&d);

		y = cy + r + 118;
		w = fminf(d.W - 160, RING_WIDE);
		x = (d.W - w) / 2;
		if (sc->how == H_NONE)
			paint_mark(c, c->w / 2.0f, cy * d.k, r * d.k, 0);
		else
			paint_corona(c, c->w / 2.0f, cy * d.k, r * d.k);
		h = column(&d, x, y - 26, w, AT_CENTER, true);
		if (sc->steps)
			steps(&d, y - 26 + h + 34);
		return sc->how == H_NONE ? 0 : moves(&d, m, c->w / 2.0f, cy * d.k, r * d.k, err, errlen);
	}
	if (sc->layout == L_SIDE) {
		float edge = side_edge(&d), r = fminf(250, edge * 0.62f), at = 2 * edge + 58;
		float cx = (d.rtl ? d.W - edge : edge) * d.k;

		w = side_wide(&d);
		x = d.rtl ? d.W - at - w : at;
		if (sc->how == H_NONE)
			paint_mark(c, cx, c->h / 2.0f, r * d.k, (at - edge - 24) * d.k);
		else
			paint_corona(c, cx, c->h / 2.0f, r * d.k);
		h = column(&d, x, 0, w, AT_START, false);
		column(&d, x, fmaxf(EDGE / 2, (d.H - h) / 2), w, AT_START, true);
		return sc->how == H_NONE ? 0 : moves(&d, m, cx, c->h / 2.0f, r * d.k, err, errlen);
	}
	if (sc->layout == L_PLAIN) {
		float iw = sc->cards && sc->card[0].icon[0] ? 96 + 40 : 0;

		w = fminf(d.W - 200, 1100);
		if (!iw) {
			h = column(&d, 0, 0, w, AT_CENTER, false);
			column(&d, (d.W - w) / 2, (d.H - h) / 2, w, AT_CENTER, true);
			return 0;
		}
		/* (one small picture, and the words of its card without its plate) */
		{
			const struct scene_card *k = &sc->card[0];
			struct block b;
			float tw = 0, hh = 0, wide = w - iw, th[S_LINES + 1];

			if (!type_fit(s->type, sc->lang, k->title, 46 * d.k, MEDIUM, 1.2f, wide * d.k, 3, 0.72f, &b)) {
				tw = b.width / d.k;
				block_free(&b);
			}
			hh = th[0] = words(&d, k->title, 46, MEDIUM, 1.2f, 0, 0, wide, 3, AT_START, 0, false);
			for (i = 0; i < (size_t)k->lines; i++) {
				if (!type_fit(s->type, sc->lang, k->line[i], 31 * d.k, REGULAR, 1.32f, wide * d.k, 4, 0.72f, &b)) {
					tw = fmaxf(tw, b.width / d.k);
					block_free(&b);
				}
				th[i + 1] = words(&d, k->line[i], 31, REGULAR, 1.32f, 0, 0, wide, 4, AT_START, 0, false);
				hh += th[i + 1] + 6;
			}
			w = tw + iw + 1;
			x = (d.W - w) / 2;
			y = (d.H - hh) / 2;
			paint_icon(c, k->icon, side(&d, 0, 96, w, x) * d.k, (d.H / 2 - 48) * d.k, 96 * d.k, C_WARM, 1);
			x = side(&d, iw, w - iw, w, x);
			words(&d, k->title, 46, MEDIUM, 1.2f, x, y, w - iw, 3, AT_START, C_TEXT, true);
			y += th[0];
			for (i = 0; i < (size_t)k->lines; i++) {
				words(&d, k->line[i], 31, REGULAR, 1.32f, x, y + 6, w - iw, 4, AT_START, C_SOFT, true);
				y += th[i + 1] + 6;
			}
		}
		return 0;
	}
	/* the picture of the start, and the cards over its lower part */
	{
		char path[512], why[600];
		struct picture p;

		if (sc->splash[0] && !picture_choose(sc->splash, c->h, path, sizeof(path)) &&
		    !picture_load(path, &p, why, sizeof(why))) {
			picture_draw(&p, sc->stretch ? PICTURE_STRETCH : PICTURE_FIT, (uint8_t *)c->px, c->w, c->h,
				     (size_t)c->w * 4, 0xff000000);
			picture_free(&p);
		} else {
			paint_mark(c, c->w / 2.0f, c->h * 0.42f, 118 * d.k, 0);
		}
		w = card_wide(&d) / GROWN;
		d.k *= GROWN;
		d.W /= GROWN;
		d.H /= GROWN;
		h = column(&d, 0, 0, w, AT_CENTER, false);
		/* (in the middle of what is left under the name) */
		column(&d, (d.W - w) / 2, (1 - UNDER) * d.H + fmaxf(0, UNDER * d.H - h) / 2, w, AT_CENTER, true);
	}
	(void)err, (void)errlen;
	return 0;
}

void moving_free(struct moving *m)
{
	free(m->still);
	memset(m, 0, sizeof(*m));
}

void scene_move(struct studio *s, const struct scene *sc, struct canvas *c, struct moving *m, double now)
{
	float want = 0, r = m->radius, k = m->s;
	char number[16] = "";
	double past;
	int i;

	if (!m->w)
		return;
	if (!m->began)
		m->began = m->last = now;
	past = now - m->began;
	for (i = 0; i < m->h; i++)
		memcpy(c->px + (size_t)(m->y + i) * c->w + m->x, m->still + (size_t)i * m->w, (size_t)m->w * 4);
	paint_arc(c, m->cx, m->cy, r, 2.4f * k, 0, 1, false, 0x6d7079, 0.75f);
	if (sc->how == H_SPIN) {
		/* (once round in three seconds, a tail of light behind it) */
		float at = (float)fmod(past / 3.0, 1.0);

		paint_arc(c, m->cx, m->cy, r, 6 * k, at - 0.34f, at, true, C_TEXT, 1);
		paint_light(c, m->cx, m->cy, r, at, 13 * k);
		m->last = now;
		return;
	}
	if (sc->how == H_COUNT) {
		double left = sc->count - past;

		left = left < 0 ? 0 : left;
		want = sc->count > 0 ? (float)(left / sc->count) : 0;
		m->shown = want;
		if (sc->count > 99)
			snprintf(number, sizeof(number), "%d:%02d", (int)ceil(left) / 60, (int)ceil(left) % 60);
		else
			snprintf(number, sizeof(number), "%d", (int)ceil(left));
	} else {
		struct stat st;

		want = (float)(sc->percent / 100);
		if (sc->how == H_FILE)
			want = !stat(sc->path, &st) && sc->bytes > 0 ? (float)(st.st_size / sc->bytes) : 0;
		want = want < 0 ? 0 : want > 1 ? 1 : want;
		/* (what is copied comes in leaps: the light goes after it, and the number is the one of the light) */
		m->shown += (want - m->shown) * (float)(1 - exp(-(now - m->last) * 5));
		if (fabsf(want - m->shown) < 0.002f)
			m->shown = want;
		snprintf(number, sizeof(number), "%d %%", (int)(m->shown * 100 + 0.01f));
	}
	m->last = now;
	if (m->shown > 0)
		paint_arc(c, m->cx, m->cy, r, 6 * k, 0, m->shown, false, C_TEXT, 1);
	paint_light(c, m->cx, m->cy, r, m->shown, 13 * k);
	{
		struct block b;
		float px = r * (sc->how == H_COUNT && sc->count <= 99 ? 0.62f : 0.47f);

		if (!type_set(s->type, "en_gb", number, px, LIGHT, 1, 0, 0, &b)) {
			type_draw(c, s->type, &b, m->cx - b.width / 2, m->cy - b.height / 2, b.width, AT_CENTER, C_TEXT, 1);
			block_free(&b);
		}
	}
}
