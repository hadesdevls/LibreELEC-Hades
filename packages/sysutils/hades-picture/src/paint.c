// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/* What the screens before the interface are made of (paint.h). */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "paint.h"

#define PI 3.14159265f
/* where the light breaks through: the first light of the mark (make-brand-images.py) */
#define FIRST_LIGHT -0.72f

static const float SILVER[3] = { 0.860f, 0.900f, 1.000f }, WARM[3] = { 1.000f, 0.870f, 0.700f };

int canvas_make(struct canvas *c, int w, int h, uint32_t argb)
{
	size_t i, n = (size_t)w * h;

	c->w = w;
	c->h = h;
	c->px = malloc(n * 4);
	if (!c->px)
		return -1;
	for (i = 0; i < n; i++)
		c->px[i] = argb;
	return 0;
}

void canvas_free(struct canvas *c)
{
	free(c->px);
	memset(c, 0, sizeof(*c));
}

static float clamp(float v)
{
	return v < 0 ? 0 : v > 1 ? 1 : v;
}

static void put(struct canvas *c, int x, int y, uint32_t rgb, float a)
{
	uint32_t *p = &c->px[(size_t)y * c->w + x], under = *p, k = (uint32_t)(a * 256 + 0.5f), i, out = 0;

	for (i = 0; i < 32; i += 8) {
		uint32_t to = i == 24 ? 255 : rgb >> i & 255, from = under >> i & 255;

		out |= ((from * (256 - k) + to * k + 128) >> 8) << i;
	}
	*p = out;
}

struct box {
	int x0, y0, x1, y1;
};

static struct box within(const struct canvas *c, float x0, float y0, float x1, float y1)
{
	struct box b = { (int)floorf(x0), (int)floorf(y0), (int)ceilf(x1), (int)ceilf(y1) };

	b.x0 = b.x0 < 0 ? 0 : b.x0;
	b.y0 = b.y0 < 0 ? 0 : b.y0;
	b.x1 = b.x1 > c->w ? c->w : b.x1;
	b.y1 = b.y1 > c->h ? c->h : b.y1;
	return b;
}

/* how far a point is outside a plate with round corners (inside: how deep, below 0) */
static float off_plate(float px, float py, float x, float y, float w, float h, float r)
{
	float qx = fabsf(px - x - w / 2) - w / 2 + r, qy = fabsf(py - y - h / 2) - h / 2 + r;
	float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;

	return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
}

void paint_plate(struct canvas *c, float x, float y, float w, float h, float radius, uint32_t rgb, float a, float edge,
		 uint32_t edge_rgb)
{
	struct box b = within(c, x, y, x + w, y + h);
	float r = fminf(radius, fminf(w, h) / 2);
	int i, j;

	for (j = b.y0; j < b.y1; j++)
		for (i = b.x0; i < b.x1; i++) {
			float d = off_plate(i + 0.5f, j + 0.5f, x, y, w, h, r), in = clamp(0.5f - d);

			if (in <= 0)
				continue;
			if (edge > 0 && d > -edge - 1) {
				float inner = clamp(0.5f - d - edge);

				put(c, i, j, edge_rgb, in * a);
				if (inner > 0)
					put(c, i, j, rgb, inner * a);
			} else {
				put(c, i, j, rgb, in * a);
			}
		}
}

void paint_dot(struct canvas *c, float cx, float cy, float r, uint32_t rgb, float a)
{
	paint_plate(c, cx - r, cy - r, 2 * r, 2 * r, r, rgb, a, 0, 0);
}

/* ---------------------------------------------------------------- the mark */

struct light {
	float R, edge_in, edge_out, bead, halo, thin, lx, ly, room;
	bool side;
};

static float fade(float a, float b, float x)
{
	float t = clamp((x - a) / (b - a));

	return t * t * (3 - 2 * t);
}

/* the light at a point (from the centre), before the eye gets used to it: mark() of make-brand-images.py */
static void light_at(const struct light *m, float x, float y, float rgb[3])
{
	float r = sqrtf(x * x + y * y), d = r - m->R, out = d > 0 ? d : 0, light, warm = 0;
	float side = m->side ? (1 + (r > 0 ? (x * cosf(FIRST_LIGHT) + y * sinf(FIRST_LIGHT)) / r : 1)) / 2 : 0.30f;
	float e = d >= 0 ? d / m->edge_out : d / m->edge_in, rim = exp2f(-1.4427f * e * e);
	float near = d >= 0 ? 0.60f * expf(-out / (0.075f * m->R)) : 0;
	int i;

	light = (0.10f + 0.90f * powf(side, 1.7f)) * (1.6f * rim + near);
	if (d >= 0)
		light += (0.30f + 0.70f * side) * 0.22f * expf(-out / (0.40f * m->R)) * (1 - fade(2.0f * m->R, 3.6f * m->R, r));
	if (m->side) {
		float px = x - m->lx, py = y - m->ly, q = sqrtf(px * px + py * py), b = d / (0.03f * m->R);
		float behind = d >= 0 ? 1 : expf(-b * b);

		light += (2.8f * expf(-(q / m->bead) * (q / m->bead)) + 0.75f * expf(-q / m->halo)) * behind;
		light += 0.40f * expf(-(py / m->thin) * (py / m->thin)) * expf(-fabsf(px) / (0.85f * m->R)) *
			 (1 - fade(1.8f * m->R, 3.2f * m->R, fabsf(px))) * (m->room > 0 ? 1 - fade(0.72f * m->room, m->room, fabsf(x)) : 1) *
			 behind;
		warm = 0.8f * expf(-q / (0.6f * m->R));
	}
	for (i = 0; i < 3; i++)
		rgb[i] = light * (SILVER[i] * (1 - warm) + WARM[i] * warm);
}

/* one 8-bit value with noise, so that a slow change of light shows no bands, and what has no light is black */
static uint32_t to8(float v, float one, float other)
{
	float s = v * 255;

	s = s < 0.5f || s > 254.5f ? floorf(s + one) : rintf(s + one + other - 1);
	return s < 0 ? 0 : s > 255 ? 255 : (uint32_t)s;
}

static float noise(uint32_t *seed)
{
	*seed ^= *seed << 13;
	*seed ^= *seed >> 17;
	*seed ^= *seed << 5;
	return (*seed >> 8) / 16777216.0f;
}

/* The light changes slowly but for its rim, its point and its line: where it does, it is worked out every few pixels (a
 * sixtieth of the radius) and filled in between; elsewhere, four times in each pixel. */
static void paint_light_of(struct canvas *c, float cx, float cy, const struct light *m)
{
	float reach = 3.6f * m->R + 1;
	struct box b = within(c, cx - reach, cy - reach, cx + reach, cy + reach);
	uint32_t seed = 0x9e3779b9;
	int step = (int)(m->R / 60), gx, gy, i, j, k;

	step = step < 1 ? 1 : step > 8 ? 8 : step;
	for (gy = b.y0; gy < b.y1; gy += step)
		for (gx = b.x0; gx < b.x1; gx += step) {
			float x = gx - cx, y = gy - cy, mx = x + step / 2.0f, my = y + step / 2.0f, at[4][3];
			float half = step * 0.71f, r = sqrtf(mx * mx + my * my) - m->R;
			float q = hypotf(mx - m->lx, my - m->ly);
			bool fine = (r > -half - 3 * m->edge_in - 0.07f * m->R * m->side && r < half + 3 * m->edge_out) ||
				    (m->side && q < half + 3 * m->bead) ||
				    (m->side && r > -half && fabsf(my - m->ly) < half + 3 * m->thin);

			if (!fine && r < 0)
				continue; /* the disc: dark */
			if (!fine)
				for (k = 0; k < 4; k++)
					light_at(m, x + (k & 1) * step, y + (k >> 1) * step, at[k]);
			for (j = 0; j < step && gy + j < b.y1; j++)
				for (i = 0; i < step && gx + i < b.x1; i++) {
					float v[3] = { 0, 0, 0 }, one = noise(&seed), other = noise(&seed);
					uint32_t *p = &c->px[(size_t)(gy + j) * c->w + gx + i], under = *p, out = 0xff000000;

					if (fine) {
						for (k = 0; k < 4; k++) {
							float s[3];
							int n;

							light_at(m, x + i + 0.25f + 0.5f * (k & 1), y + j + 0.25f + 0.5f * (k >> 1), s);
							for (n = 0; n < 3; n++)
								v[n] += 0.25f * (1 - expf(-1.6f * s[n]));
						}
					} else {
						float u = (i + 0.5f) / step, w = (j + 0.5f) / step;

						for (k = 0; k < 3; k++)
							v[k] = 1 - expf(-1.6f * ((at[0][k] * (1 - u) + at[1][k] * u) * (1 - w) +
										 (at[2][k] * (1 - u) + at[3][k] * u) * w));
					}
					for (k = 0; k < 3; k++) {
						int shift = 16 - 8 * k;
						float in = (v[k] - 0.4f / 255) / (1 - 0.4f / 255), was = (under >> shift & 255) / 255.0f;

						in = in < 0 ? 0 : in;
						out |= to8(was + in * (1 - was), one, other) << shift;
					}
					*p = out;
				}
		}
}

void paint_mark(struct canvas *c, float cx, float cy, float radius, float room)
{
	struct light m = { .R = radius, .side = true, .room = room };

	m.edge_in = fmaxf(0.006f * radius, 0.55f);
	m.edge_out = fmaxf(0.020f * radius, 0.90f);
	m.bead = fmaxf(0.055f * radius, 0.85f);
	m.halo = fmaxf(0.22f * radius, 2.2f);
	m.thin = fmaxf(0.011f * radius, 0.5f);
	m.lx = radius * cosf(FIRST_LIGHT);
	m.ly = radius * sinf(FIRST_LIGHT);
	paint_light_of(c, cx, cy, &m);
}

void paint_corona(struct canvas *c, float cx, float cy, float radius)
{
	struct light m = { .R = radius };

	m.edge_in = fmaxf(0.006f * radius, 0.55f);
	m.edge_out = fmaxf(0.012f * radius, 0.90f);
	paint_light_of(c, cx, cy, &m);
}

/* ---------------------------------------------------------------- the progress */

void paint_arc(struct canvas *c, float cx, float cy, float radius, float thick, float from, float to, bool tail,
	       uint32_t rgb, float a)
{
	float reach = radius + thick / 2 + 1, span = to - from, x0, y0, x1, y1;
	struct box b = within(c, cx - reach, cy - reach, cx + reach, cy + reach);
	int i, j;

	span -= floorf(span);
	if (to > from && span < 1e-5f)
		span = 1;
	if (span <= 0)
		return;
	from -= floorf(from);
	x0 = cx + radius * sinf(2 * PI * from), y0 = cy - radius * cosf(2 * PI * from);
	x1 = cx + radius * sinf(2 * PI * (from + span)), y1 = cy - radius * cosf(2 * PI * (from + span));
	for (j = b.y0; j < b.y1; j++) {
		float y = j + 0.5f - cy, in = radius - thick / 2 - 1, gap = in * in - y * y;
		int skip0 = gap > 0 ? (int)ceilf(cx - sqrtf(gap)) : 0, skip1 = gap > 0 ? (int)floorf(cx + sqrtf(gap)) : 0;

		for (i = b.x0; i < b.x1; i++) {
			float x, r, d, turn;

			if (i >= skip0 && i < skip1) {
				i = skip1 - 1;
				continue;
			}
			x = i + 0.5f - cx;
			r = sqrtf(x * x + y * y);
			d = fabsf(r - radius);
			if (d > thick / 2 + 0.5f)
				continue;
			turn = atan2f(x, -y) / (2 * PI) - from;
			turn -= floorf(turn);
			if (turn > span) { /* past an end: the round end of the line */
				float first = hypotf(i + 0.5f - x0, j + 0.5f - y0), last = hypotf(i + 0.5f - x1, j + 0.5f - y1);

				d = fminf(first, last);
				turn = first < last ? 0 : span;
			}
			d = clamp(thick / 2 - d + 0.5f) * (tail ? powf(turn / span, 1.7f) : 1);
			if (d > 0)
				put(c, i, j, rgb, d * a);
		}
	}
}

void paint_light(struct canvas *c, float cx, float cy, float radius, float at, float size)
{
	float x = cx + radius * sinf(2 * PI * at), y = cy - radius * cosf(2 * PI * at), reach = 4.2f * size;
	struct box b = within(c, x - reach, y - reach, x + reach, y + reach);
	int i, j;

	for (j = b.y0; j < b.y1; j++)
		for (i = b.x0; i < b.x1; i++) {
			float q = hypotf(i + 0.5f - x, j + 0.5f - y) / size, a;

			a = 0.85f * expf(-q * 1.15f) * (1 - fade(2.6f, 4.2f, q));
			if (a > 0.003f)
				put(c, i, j, C_WARM, clamp(a));
			a = clamp((0.62f - q) * size + 0.5f);
			if (a > 0)
				put(c, i, j, 0xfffaf2, a);
		}
}

/* ---------------------------------------------------------------- the small pictures */

/* the lines of a picture, on a square of 24 */
struct stroke {
	char what; /* L: a line; A: part of a circle (from, to in degrees, clockwise from the top); R: a plate; D: a dot */
	float a, b, c, d, e;
};

static const struct icon {
	const char *name;
	struct stroke s[8];
} icons[] = {
	{ "tv", { { 'R', 2.5f, 4, 19, 13, 2.6f }, { 'L', 8.5f, 20.5f, 15.5f, 20.5f, 0 } } },
	{ "off", { { 'A', 12, 13, 8, 42, 318 }, { 'L', 12, 3, 12, 11.5f, 0 } } },
	{ "again", { { 'A', 12, 12, 8.6f, 78, 398 }, { 'L', 20.4f, 3.4f, 20.4f, 8.6f, 0 }, { 'L', 20.4f, 8.6f, 15.2f, 8.6f, 0 } } },
	{ "report", { { 'L', 6, 2.8f, 14, 2.8f, 0 }, { 'L', 14, 2.8f, 19, 7.8f, 0 }, { 'L', 19, 7.8f, 19, 21.2f, 0 },
		      { 'L', 19, 21.2f, 5, 21.2f, 0 }, { 'L', 5, 21.2f, 5, 3.4f, 0 }, { 'L', 9, 12, 15, 12, 0 }, { 'L', 9, 16, 13, 16, 0 } } },
	{ "drive", { { 'R', 2, 5.5f, 20, 13, 3 }, { 'L', 6, 14.5f, 11, 14.5f, 0 }, { 'D', 17, 14.5f, 1.3f, 0, 0 } } },
	{ "enter", { { 'R', 2, 4, 20, 16, 3.4f }, { 'L', 16, 8.6f, 16, 12.6f, 0 }, { 'L', 16, 12.6f, 8.2f, 12.6f, 0 },
		     { 'L', 8.2f, 12.6f, 10.8f, 10, 0 }, { 'L', 8.2f, 12.6f, 10.8f, 15.2f, 0 } } },
	{ "lock", { { 'R', 4, 10.5f, 16, 10.5f, 2.6f }, { 'L', 8, 10.5f, 8, 7, 0 }, { 'L', 16, 10.5f, 16, 7, 0 }, { 'A', 12, 7, 4, 270, 90 },
		    { 'L', 12, 14.6f, 12, 16.8f, 0 } } },
	{ "info", { { 'A', 12, 12, 9.4f, 0, 360 }, { 'L', 12, 11.4f, 12, 16.6f, 0 }, { 'D', 12, 7.6f, 1.3f, 0, 0 } } },
	{ "warn", { { 'L', 12, 3.2f, 21.6f, 20, 0 }, { 'L', 21.6f, 20, 2.4f, 20, 0 }, { 'L', 2.4f, 20, 12, 3.2f, 0 },
		    { 'L', 12, 9.8f, 12, 14, 0 }, { 'D', 12, 16.8f, 1.3f, 0, 0 } } },
	{ "add", { { 'A', 12, 12, 9.4f, 0, 360 }, { 'L', 7.8f, 12, 16.2f, 12, 0 }, { 'L', 12, 7.8f, 12, 16.2f, 0 } } },
	{ "remove", { { 'A', 12, 12, 9.4f, 0, 360 }, { 'L', 7.8f, 12, 16.2f, 12, 0 } } },
	{ "tick", { { 'L', 4, 12.8f, 9.6f, 18.4f, 0 }, { 'L', 9.6f, 18.4f, 20, 6.4f, 0 } } },
	{ "check", { { 'A', 12, 12, 9.4f, 0, 360 }, { 'L', 7.6f, 12.4f, 10.8f, 15.4f, 0 }, { 'L', 10.8f, 15.4f, 16.4f, 9, 0 } } },
	{ "up", { { 'L', 12, 19, 12, 5, 0 }, { 'L', 12, 5, 6, 11, 0 }, { 'L', 12, 5, 18, 11, 0 } } },
	{ "down", { { 'L', 12, 5, 12, 19, 0 }, { 'L', 12, 19, 6, 13, 0 }, { 'L', 12, 19, 18, 13, 0 } } },
	{ "left", { { 'L', 19, 12, 5, 12, 0 }, { 'L', 5, 12, 11, 6, 0 }, { 'L', 5, 12, 11, 18, 0 } } },
	{ "right", { { 'L', 5, 12, 19, 12, 0 }, { 'L', 19, 12, 13, 6, 0 }, { 'L', 19, 12, 13, 18, 0 } } },
	{ "button", { { 'A', 12, 12, 9.4f, 0, 360 }, { 'A', 12, 12.6f, 4.2f, 45, 315 }, { 'L', 12, 7, 12, 11.4f, 0 } } },
};

static float off_stroke(const struct stroke *s, float x, float y)
{
	float dx, dy, t, turn, from, span;

	switch (s->what) {
	case 'L':
		dx = s->c - s->a, dy = s->d - s->b;
		t = clamp(((x - s->a) * dx + (y - s->b) * dy) / (dx * dx + dy * dy));
		return hypotf(x - s->a - t * dx, y - s->b - t * dy);
	case 'A':
		dx = x - s->a, dy = y - s->b;
		from = s->d / 360, span = s->e / 360 - from;
		span = span <= 0 ? span + 1 : span;
		turn = atan2f(dx, -dy) / (2 * PI) - from;
		turn -= floorf(turn);
		if (turn <= span || span >= 1)
			return fabsf(hypotf(dx, dy) - s->c);
		t = 2 * PI * from, turn = 2 * PI * (from + span);
		return fminf(hypotf(dx - s->c * sinf(t), dy + s->c * cosf(t)),
			     hypotf(dx - s->c * sinf(turn), dy + s->c * cosf(turn)));
	case 'R':
		return fabsf(off_plate(x, y, s->a, s->b, s->c, s->d, s->e));
	default: /* (a dot: its edge is where a line would end) */
		return hypotf(x - s->a, y - s->b) - s->c + 1;
	}
}

bool paint_icon(struct canvas *c, const char *name, float x, float y, float size, uint32_t rgb, float a)
{
	struct box b = within(c, x - 1, y - 1, x + size + 1, y + size + 1);
	const struct icon *it = NULL;
	float k = size / 24;
	int i, j, n;

	for (n = 0; n < (int)(sizeof(icons) / sizeof(*icons)); n++)
		if (!strcmp(icons[n].name, name))
			it = &icons[n];
	if (!it)
		return false;
	for (j = b.y0; j < b.y1; j++)
		for (i = b.x0; i < b.x1; i++) {
			float d = 1e9f;

			for (n = 0; n < 8 && it->s[n].what; n++)
				d = fminf(d, off_stroke(&it->s[n], (i + 0.5f - x) / k, (j + 0.5f - y) / k));
			d = clamp((1.0f - d) * k + 0.5f);
			if (d > 0)
				put(c, i, j, rgb, d * a);
		}
	return true;
}

void paint_code(struct canvas *c, const bool *dark, int n, float x, float y, float size, float radius)
{
	/* (every square a whole number of pixels, in the middle of the plate, with four of them free around the code) */
	int cell = (int)(size / (n + 8)), left = (int)(x + (size - cell * n) / 2), top = (int)(y + (size - cell * n) / 2), i, j;

	paint_plate(c, x, y, size, size, radius, 0xffffff, 1, 0, 0);
	for (j = 0; j < n * cell; j++)
		for (i = 0; i < n * cell; i++)
			if (dark[(j / cell) * n + i / cell] && left + i >= 0 && left + i < c->w && top + j >= 0 && top + j < c->h)
				c->px[(size_t)(top + j) * c->w + left + i] = 0xff000000;
}
