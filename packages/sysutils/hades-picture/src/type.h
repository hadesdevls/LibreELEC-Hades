/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */

/*
 * The writing of the screens before the interface (screens.h), in any language of LibreELEC Hades: which letters of
 * which typeface a text takes, where each of them goes (HarfBuzz, and FriBidi where a text runs from right to left), how
 * a paragraph is broken into lines, and the letters drawn, smooth, at any size. Nothing here touches a device.
 */
#ifndef HADES_TYPE_H
#define HADES_TYPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* a picture that is drawn on: 0xAARRGGBB row after row, each colour multiplied by the alpha already */
struct canvas {
	uint32_t *px;
	int w, h;
};

enum weight { LIGHT, REGULAR, MEDIUM, WEIGHTS };
enum align { AT_START, AT_CENTER, AT_END };

struct type; /* the typefaces, in the order in which a letter is looked for in them */

/* Every .ttf and .otf of a folder, in the order of their names: the first one that has a letter writes it. NULL, with
 * why in err, where there is none. */
struct type *type_open(const char *folder, char *err, size_t errlen);
void type_close(struct type *t);

struct glyph {
	uint32_t id;
	int face;
	float x, y; /* from the left end of its line and from the line that the letters stand on */
};

struct line {
	int first, count; /* its glyphs */
	float width;
};

/* a text broken into lines, ready to be drawn */
struct block {
	struct glyph *g;
	struct line *l;
	int ng, nl;
	float px;       /* the size of the letters */
	float leading;  /* from one line to the next */
	float width;    /* of the widest line */
	float height;   /* of all of them */
	enum weight weight;
	bool rtl;
	bool cut;       /* it did not fit, and its end is not there (type_fit()) */
};

/* text (UTF-8; \n begins a new paragraph) in the language lang ("es_es") at px pixels, in lines no wider than wide (0:
 * not broken). leading is in sizes of the letters; tracking, the room between letters, as well. 0, or -1 (no memory). */
int type_set(struct type *t, const char *lang, const char *text, float px, enum weight weight, float leading,
	     float tracking, float wide, struct block *out);
/* The same, smaller where it takes more than most lines: down to least of the size, and there the last line ends in
 * "..." */
int type_fit(struct type *t, const char *lang, const char *text, float px, enum weight weight, float leading,
	     float wide, int most, float least, struct block *out);
void block_free(struct block *b);

/* The block with its upper left corner at (x, y); each line at the start, in the middle or at the end of wide pixels
 * (the start of a text that runs from right to left is its right end). rgb with the opacity a, over what is there. */
void type_draw(struct canvas *c, struct type *t, const struct block *b, float x, float y, float wide, enum align align,
	       uint32_t rgb, float a);

/* does the language run from right to left? */
bool type_rtl(const char *lang);

#endif
