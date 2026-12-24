/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */

/*
 * What the screens before the interface are made of (screens.h), drawn smooth on a canvas (type.h): plates with round
 * corners, the mark of the build (as packages/mediacenter/kodi/brand/src/make-brand-images.py draws it), the ring of a
 * progress, small pictures of one line. All sizes are in pixels; nothing here touches a device.
 */
#ifndef HADES_PAINT_H
#define HADES_PAINT_H

#include "type.h"

/* the colours of the interface (packages/mediacenter/kodi-theme-Hades/overlay/colors/defaults.xml) */
#define C_TEXT 0xf7f6f2      /* what is read first, and the plate of what is chosen */
#define C_SOFT 0xb9bcc4      /* the lines under it */
#define C_ON_FOCUS 0x0b0b0d  /* writing on that plate */
#define C_ON_SOFT 0x55575d
#define C_PLATE 0x17181d     /* a card */
#define C_EDGE 0x2c2e36      /* its border */
#define C_WARM 0xffdeb3      /* the light: progress only, and the small pictures of a card */
#define C_WRONG 0xe2836a     /* a key that is not the one asked for */
#define C_WARNING 0xf2a23c   /* what to look at before going on */
#define C_ON_WARNING 0x9a5b00 /* the same on the plate of what is chosen, dark enough to be read there */

int canvas_make(struct canvas *c, int w, int h, uint32_t argb);
void canvas_free(struct canvas *c);

/* a plate with round corners, and a border of edge pixels inside it where edge is not 0 */
void paint_plate(struct canvas *c, float x, float y, float w, float h, float radius, uint32_t rgb, float a, float edge,
		 uint32_t edge_rgb);
void paint_dot(struct canvas *c, float cx, float cy, float r, uint32_t rgb, float a);

/* The mark: the dark disc with the light behind it, its centre at (cx, cy), and the thin line of light through the point
 * where the light breaks through. The line is gone at room from the centre, where there is a text (0: nothing is there). */
void paint_mark(struct canvas *c, float cx, float cy, float radius, float room);
/* The same light without its bright side: what a progress runs round. */
void paint_corona(struct canvas *c, float cx, float cy, float radius);
/* The progress round it: a line of thick pixels from the top on, clockwise, from one part of the turn to another (0 to
 * 1; a line that ends before it starts goes over the top), with tail from nothing to all of its light, and the point of
 * light at its end. */
void paint_arc(struct canvas *c, float cx, float cy, float radius, float thick, float from, float to, bool tail,
	       uint32_t rgb, float a);
void paint_light(struct canvas *c, float cx, float cy, float radius, float at, float size);

/* A small picture of one line, size pixels wide and high: "tv", "off", "again", "report", "drive", "enter", "lock",
 * "info", "warn", "check", "add", "remove", "up", "down", "left", "right", "button". false: there is none of that name. */
bool paint_icon(struct canvas *c, const char *name, float x, float y, float size, uint32_t rgb, float a);

/* A code of squares (QR), n by n, true where it is dark, on a white plate of size pixels with its quiet zone. */
void paint_code(struct canvas *c, const bool *dark, int n, float x, float y, float size, float radius);

#endif
