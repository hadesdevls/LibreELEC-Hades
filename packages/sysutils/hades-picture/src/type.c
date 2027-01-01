// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/*
 * The writing of the screens before the interface (type.h).
 *
 * The init has no Python and no Pango: this is the least that writes every language of the interface. A text is cut into
 * runs of one direction (FriBidi), one script and one typeface; HarfBuzz gives the glyphs of each run and where they go,
 * and their outlines, which are filled here: the area that an outline covers of each pixel, added up along the row.
 */

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fribidi.h>
#include <hb.h>
#include <hb-ot.h>

#include "type.h"

#define FACES 24
#define LONGEST 4000 /* the letters of one text */

/* (Jost, in sizes of the letters: the line that they stand on is this far from the middle of the line of text) */
#define ASCENT 1.07f
#define DESCENT 0.375f

/* The arrow of a key within a text is drawn here, as the keys of the screens have it and as strong as the letters beside
 * it: the typeface of the words has none, and the one of another is small and has more room at one side. */
#define ARROW 0x2192
#define ARROW_DRAWN 0xffffffffu /* in the place of the number of a glyph */
#define ARROW_WIDE 0.94f

struct face {
	void *map;
	size_t size;
	float upem;
	hb_font_t *font[WEIGHTS];
};

struct type {
	struct face f[FACES];
	int n;
	hb_draw_funcs_t *draw;
	hb_buffer_t *buffer;
	float *point; /* the outline of a glyph, as lines: x0 y0 x1 y1 */
	size_t points, room;
	bool broken; /* no memory for one */
};

/* ---------------------------------------------------------------- the outline of a glyph */

struct pen {
	struct type *t;
	float x, y;   /* where it is */
	float sx, sy; /* where the contour began */
	float ox, oy, scale;
};

static void add_line(struct pen *p, float x, float y)
{
	struct type *t = p->t;
	float *to;

	if (t->points + 4 > t->room) {
		size_t room = t->room ? t->room * 2 : 4096;
		float *more = realloc(t->point, room * sizeof(float));

		if (!more) {
			t->broken = true;
			return;
		}
		t->point = more;
		t->room = room;
	}
	to = t->point + t->points;
	to[0] = p->ox + p->x * p->scale;
	to[1] = p->oy - p->y * p->scale;
	to[2] = p->ox + x * p->scale;
	to[3] = p->oy - y * p->scale;
	t->points += 4;
	p->x = x;
	p->y = y;
}

static void on_move(hb_draw_funcs_t *f, void *d, hb_draw_state_t *st, float x, float y, void *u)
{
	struct pen *p = d;

	(void)f, (void)st, (void)u;
	p->x = p->sx = x;
	p->y = p->sy = y;
}

static void on_line(hb_draw_funcs_t *f, void *d, hb_draw_state_t *st, float x, float y, void *u)
{
	(void)f, (void)st, (void)u;
	add_line(d, x, y);
}

/* (a curve as so many lines that none of them is off it by more than a tenth of a pixel) */
static int pieces(const struct pen *p, float dx, float dy)
{
	int n = (int)ceilf(sqrtf(sqrtf(dx * dx + dy * dy) * p->scale * 1.25f));

	return n < 1 ? 1 : n > 64 ? 64 : n;
}

static void on_quad(hb_draw_funcs_t *f, void *d, hb_draw_state_t *st, float cx, float cy, float x, float y, void *u)
{
	struct pen *p = d;
	float x0 = p->x, y0 = p->y;
	int i, n = pieces(p, x0 - 2 * cx + x, y0 - 2 * cy + y);

	(void)f, (void)st, (void)u;
	for (i = 1; i <= n; i++) {
		float a = (float)i / n, b = 1 - a;

		add_line(p, b * b * x0 + 2 * a * b * cx + a * a * x, b * b * y0 + 2 * a * b * cy + a * a * y);
	}
}

static void on_cubic(hb_draw_funcs_t *f, void *d, hb_draw_state_t *st, float ax, float ay, float bx, float by, float x,
		     float y, void *u)
{
	struct pen *p = d;
	float x0 = p->x, y0 = p->y;
	int i, n = pieces(p, 3 * (fabsf(x0 - 2 * ax + bx) + fabsf(ax - 2 * bx + x)),
			  3 * (fabsf(y0 - 2 * ay + by) + fabsf(ay - 2 * by + y)));

	(void)f, (void)st, (void)u;
	for (i = 1; i <= n; i++) {
		float a = (float)i / n, b = 1 - a, c0 = b * b * b, c1 = 3 * b * b * a, c2 = 3 * b * a * a, c3 = a * a * a;

		add_line(p, c0 * x0 + c1 * ax + c2 * bx + c3 * x, c0 * y0 + c1 * ay + c2 * by + c3 * y);
	}
}

static void on_close(hb_draw_funcs_t *f, void *d, hb_draw_state_t *st, void *u)
{
	struct pen *p = d;

	(void)f, (void)st, (void)u;
	if (p->x != p->sx || p->y != p->sy)
		add_line(p, p->sx, p->sy);
}

/* the area that a line of the outline covers of each pixel at its right, as the difference from one pixel to the next */
static void fill_line(float *a, int w, int h, float x0, float y0, float x1, float y1)
{
	float dir = 1, slope, x, s;
	int y;

	if (y0 == y1)
		return;
	if (y0 > y1) {
		s = x0, x0 = x1, x1 = s;
		s = y0, y0 = y1, y1 = s;
		dir = -1;
	}
	slope = (x1 - x0) / (y1 - y0);
	x = y0 < 0 ? x0 - y0 * slope : x0;
	for (y = y0 > 0 ? (int)y0 : 0; y < h && y < y1; y++) {
		float *row = a + (size_t)y * w;
		float dy = fminf(y + 1, y1) - fmaxf(y, y0), next = x + slope * dy, d = dy * dir;
		float l = fminf(x, next), r = fmaxf(x, next), lf = floorf(l), rc = ceilf(r);
		int li = (int)lf, ri = (int)rc;

		if (ri <= li + 1) {
			float mid = 0.5f * (x + next) - lf;

			row[li] += d - d * mid;
			row[li + 1] += d * mid;
		} else {
			float k = 1 / (r - l), in = l - lf, first = 0.5f * k * (1 - in) * (1 - in), out = r - rc + 1;
			float last = 0.5f * k * out * out;

			row[li] += d * first;
			if (ri == li + 2) {
				row[li + 1] += d * (1 - first - last);
			} else {
				float second = k * (1.5f - in);
				int i;

				row[li + 1] += d * (second - first);
				for (i = li + 2; i < ri - 1; i++)
					row[i] += d * k;
				row[ri - 1] += d * (1 - (second + (ri - li - 3) * k) - last);
			}
			row[ri] += d * last;
		}
		x = next;
	}
}

static uint32_t mix(uint32_t under, uint32_t rgb, float a)
{
	uint32_t k = (uint32_t)(a * 256 + 0.5f), i, out = 0;

	if (k > 256)
		k = 256;
	for (i = 0; i < 32; i += 8) {
		uint32_t to = i == 24 ? 255 : rgb >> i & 255, from = under >> i & 255;

		out |= ((from * (256 - k) + to * k + 128) >> 8) << i;
	}
	return out;
}

/* the outline that is in t */
static void fill(struct canvas *c, struct type *t, uint32_t rgb, float a)
{
	float l = 1e9f, r = -1e9f, top = 1e9f, bottom = -1e9f, *area;
	int left, up, w, h, i, j;
	size_t k;

	if (!t->points)
		return;
	for (k = 0; k < t->points; k += 2) {
		l = fminf(l, t->point[k]);
		r = fmaxf(r, t->point[k]);
		top = fminf(top, t->point[k + 1]);
		bottom = fmaxf(bottom, t->point[k + 1]);
	}
	left = (int)floorf(l);
	up = (int)floorf(top);
	w = (int)ceilf(r) - left + 2;
	h = (int)ceilf(bottom) - up + 1;
	/* (a glyph of no screen: a typeface that is broken) */
	if (!(r - l < 8192) || !(bottom - top < 8192) || !(area = calloc((size_t)w * h, sizeof(float))))
		return;
	for (k = 0; k < t->points; k += 4)
		fill_line(area, w, h, t->point[k] - left, t->point[k + 1] - up, t->point[k + 2] - left, t->point[k + 3] - up);
	for (j = 0; j < h; j++) {
		float sum = 0;

		if (up + j < 0 || up + j >= c->h)
			continue;
		for (i = 0; i < w; i++) {
			float in;

			sum += area[(size_t)j * w + i];
			in = fabsf(sum);
			if (in < 0.002f || left + i < 0 || left + i >= c->w)
				continue;
			c->px[(size_t)(up + j) * c->w + left + i] =
				mix(c->px[(size_t)(up + j) * c->w + left + i], rgb, (in > 1 ? 1 : in) * a);
		}
	}
	free(area);
}

static void draw_glyph(struct canvas *c, struct type *t, hb_font_t *font, uint32_t id, float x, float y, float scale,
		       uint32_t rgb, float a)
{
	struct pen p = { .t = t, .scale = scale, .ox = x, .oy = y };

	t->points = 0;
	hb_font_draw_glyph(font, id, t->draw, &p);
	fill(c, t, rgb, a);
}

static void stroke(struct pen *p, float ax, float ay, float bx, float by, float thick)
{
	float far = hypotf(bx - ax, by - ay), nx = (ay - by) / far * thick / 2, ny = (bx - ax) / far * thick / 2;

	p->x = ax + nx, p->y = ay + ny;
	add_line(p, bx + nx, by + ny);
	add_line(p, bx - nx, by - ny);
	add_line(p, ax - nx, ay - ny);
	add_line(p, ax + nx, ay + ny);
}

static void draw_arrow(struct canvas *c, struct type *t, enum weight weight, float x, float y, float px, uint32_t rgb, float a)
{
	struct pen p = { .t = t, .scale = px, .ox = x, .oy = y };
	float thick = weight == LIGHT ? 0.05f : weight == REGULAR ? 0.075f : 0.095f, tip = 0.80f, up = 0.25f, head = 0.23f;
	/* (the two halves of the head go on for half their thickness, so that their corner is whole) */
	float on = thick / 2 * 0.7071f;

	t->points = 0;
	stroke(&p, 0.10f, up, tip, up, thick);
	stroke(&p, tip - head, up + head, tip + on, up - on, thick);
	stroke(&p, tip - head, up - head, tip + on, up + on, thick);
	fill(c, t, rgb, a);
}

/* ---------------------------------------------------------------- the typefaces */

static int by_name(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static bool face_open(struct face *f, const char *path)
{
	static const float weights[WEIGHTS] = { 300, 400, 500 };
	hb_face_t *face;
	hb_blob_t *blob;
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC), i;

	if (fd < 0)
		return false;
	if (fstat(fd, &st) || st.st_size < 12 || st.st_size > 64 << 20) {
		close(fd);
		return false;
	}
	f->size = (size_t)st.st_size;
	f->map = mmap(NULL, f->size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (f->map == MAP_FAILED)
		return false;
	blob = hb_blob_create(f->map, (unsigned)f->size, HB_MEMORY_MODE_READONLY, NULL, NULL);
	face = hb_face_create(blob, 0);
	hb_blob_destroy(blob);
	if (!hb_face_get_glyph_count(face)) {
		hb_face_destroy(face);
		munmap(f->map, f->size);
		return false;
	}
	f->upem = hb_face_get_upem(face);
	for (i = 0; i < WEIGHTS; i++) {
		hb_variation_t v = { HB_TAG('w', 'g', 'h', 't'), weights[i] };

		f->font[i] = hb_font_create(face);
		hb_font_set_variations(f->font[i], &v, 1);
		/* (a typeface of one weight, a little bolder where a bolder one is asked for) */
		if (i == MEDIUM && !hb_ot_var_has_data(face))
			hb_font_set_synthetic_bold(f->font[i], 0.02f, 0.02f, true);
	}
	hb_face_destroy(face);
	return true;
}

struct type *type_open(const char *folder, char *err, size_t errlen)
{
	struct type *t = calloc(1, sizeof(*t));
	char *name[FACES * 2], path[600];
	DIR *d = opendir(folder);
	struct dirent *e;
	int n = 0, i;

	while (d && n < FACES * 2 && (e = readdir(d))) {
		size_t l = strlen(e->d_name);

		if (l > 4 && (!strcasecmp(e->d_name + l - 4, ".ttf") || !strcasecmp(e->d_name + l - 4, ".otf")) &&
		    (name[n] = strdup(e->d_name)))
			n++;
	}
	if (d)
		closedir(d);
	qsort(name, (size_t)n, sizeof(*name), by_name);
	for (i = 0; i < n; i++) {
		snprintf(path, sizeof(path), "%s/%s", folder, name[i]);
		if (t && t->n < FACES && face_open(&t->f[t->n], path))
			t->n++;
		free(name[i]);
	}
	if (!t || !t->n) {
		snprintf(err, errlen, "%s: no letters", folder);
		free(t);
		return NULL;
	}
	t->buffer = hb_buffer_create();
	t->draw = hb_draw_funcs_create();
	hb_draw_funcs_set_move_to_func(t->draw, on_move, NULL, NULL);
	hb_draw_funcs_set_line_to_func(t->draw, on_line, NULL, NULL);
	hb_draw_funcs_set_quadratic_to_func(t->draw, on_quad, NULL, NULL);
	hb_draw_funcs_set_cubic_to_func(t->draw, on_cubic, NULL, NULL);
	hb_draw_funcs_set_close_path_func(t->draw, on_close, NULL, NULL);
	return t;
}

void type_close(struct type *t)
{
	int i, k;

	if (!t)
		return;
	for (i = 0; i < t->n; i++) {
		for (k = 0; k < WEIGHTS; k++)
			hb_font_destroy(t->f[i].font[k]);
		munmap(t->f[i].map, t->f[i].size);
	}
	hb_buffer_destroy(t->buffer);
	hb_draw_funcs_destroy(t->draw);
	free(t->point);
	free(t);
}

/* ---------------------------------------------------------------- a text in lines */

struct letters {
	uint32_t c[LONGEST];
	FriBidiLevel level[LONGEST];
	hb_script_t script[LONGEST];
	short face[LONGEST];
	float wide[LONGEST]; /* what each letter takes; 0 for one that is drawn with the one before it */
	bool starts[LONGEST]; /* a glyph begins with it */
	int n;
};

bool type_rtl(const char *lang)
{
	static const char *const them[] = { "ar", "he", "fa", "ur", "yi" };
	size_t i;

	for (i = 0; i < sizeof(them) / sizeof(*them); i++)
		if (!strncmp(lang, them[i], 2) && (lang[2] == '_' || !lang[2]))
			return true;
	return false;
}

static int decode(const char *s, uint32_t *out, int max)
{
	const unsigned char *p = (const unsigned char *)s;
	int n = 0;

	while (*p && n < max) {
		uint32_t c = *p++;
		int more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : -1;

		if (more < 0) {
			out[n++] = 0xfffd;
			continue;
		}
		if (more)
			c &= 0x3f >> more;
		while (more && (*p & 0xc0) == 0x80) {
			c = c << 6 | (*p++ & 0x3f);
			more--;
		}
		out[n++] = more || (c < 32 && c != '\n') ? 0xfffd : c;
	}
	return n;
}

/* ideographs and kana: a line may end after any of them */
static bool wide_letter(uint32_t c)
{
	return (c >= 0x2e80 && c < 0xa000) || (c >= 0xf900 && c < 0xfb00) || (c >= 0xff00 && c < 0xff61) ||
	       (c >= 0x20000 && c < 0x40000);
}

static bool one_of(uint32_t c, const uint32_t *set)
{
	for (; *set; set++)
		if (*set == c)
			return true;
	return false;
}

/* may a line end between these two letters? */
static bool may_break(uint32_t a, uint32_t b)
{
	/* (no line begins with one of these, and none ends with one of those) */
	static const uint32_t closing[] = { 0x3001, 0x3002, 0xff0c, 0xff0e, 0xff1a, 0xff1b, 0xff1f, 0xff01, 0x300d, 0x300f, 0x3011,
					    0xff09, 0x3015, 0x3009, 0x300b, 0x30fc, 0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063,
					    0x3083, 0x3085, 0x3087, 0x30a1, 0x30a3, 0x30a5, 0x30a7, 0x30a9, 0x30c3, 0x30e3, 0x30e5,
					    0x30e7, 0x2019, 0x201d, 0x2026, ')', ',', '.', ':', ';', '?', '!', '%', 0 };
	static const uint32_t opening[] = { 0x300c, 0x300e, 0x3010, 0xff08, 0x3014, 0x3008, 0x300a, 0x2018, 0x201c, '(', 0 };

	if (a == ' ' || a == 0x200b)
		return b != ' ';
	if (b == ' ')
		return false;
	return (wide_letter(a) || wide_letter(b)) && !one_of(b, closing) && !one_of(a, opening);
}

/* Thai, Lao, Khmer and Burmese write no space between words: a line of theirs that is too long ends after any glyph */

static hb_language_t language_of(const char *lang)
{
	char tag[8] = "";

	if (!strcmp(lang, "zh_cn"))
		return hb_language_from_string("zh-hans", -1);
	if (!strcmp(lang, "zh_tw") || !strcmp(lang, "zh_hk"))
		return hb_language_from_string("zh-hant", -1);
	snprintf(tag, sizeof(tag), "%.3s", lang);
	tag[strcspn(tag, "_")] = 0;
	return hb_language_from_string(tag, -1);
}

static bool has(struct type *t, int face, uint32_t c)
{
	hb_codepoint_t g;

	return hb_font_get_nominal_glyph(t->f[face].font[REGULAR], c, &g);
}

/* the direction, the script and the typeface of each letter */
static void look_at(struct type *t, struct letters *s, bool rtl)
{
	static FriBidiCharType types[LONGEST];
	static FriBidiBracketType brackets[LONGEST];
	FriBidiParType base = rtl ? FRIBIDI_PAR_RTL : FRIBIDI_PAR_LTR;
	hb_unicode_funcs_t *u = hb_unicode_funcs_get_default();
	hb_script_t script = HB_SCRIPT_COMMON;
	int i, k;

	fribidi_get_bidi_types(s->c, s->n, types);
	/* (a text that has no letter from right to left, such as an English one where the language lacks it: as English, so
	 * that its full stop is at its end) */
	for (i = 0; rtl && i < s->n && (!FRIBIDI_IS_STRONG(types[i]) || !FRIBIDI_IS_RTL(types[i])); i++)
		;
	if (rtl && i == s->n)
		base = FRIBIDI_PAR_LTR;
	fribidi_get_bracket_types(s->c, s->n, types, brackets);
	if (!fribidi_get_par_embedding_levels_ex(types, brackets, s->n, &base, s->level))
		memset(s->level, rtl, sizeof(s->level));
	for (i = 0; i < s->n; i++) {
		hb_unicode_general_category_t cat = hb_unicode_general_category(u, s->c[i]);
		bool mark = cat == HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK ||
			    cat == HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK || cat == HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK ||
			    s->c[i] == 0x200c || s->c[i] == 0x200d;

		s->script[i] = hb_unicode_script(u, s->c[i]);
		if (s->script[i] == HB_SCRIPT_COMMON || s->script[i] == HB_SCRIPT_INHERITED || s->script[i] == HB_SCRIPT_UNKNOWN)
			s->script[i] = script;
		else
			script = s->script[i];
		/* (a mark is written by the typeface of its letter, and so is a space; the arrow, by none) */
		s->face[i] = i ? s->face[i - 1] : 0;
		if (s->c[i] == ARROW)
			continue;
		if (i && (mark || s->c[i] == ' ') && (s->c[i] == ' ' || has(t, s->face[i], s->c[i])))
			continue;
		for (k = 0; k < t->n && !has(t, k, s->c[i]); k++)
			;
		if (k < t->n)
			s->face[i] = (short)k;
	}
	/* (what has no script of its own at the start of a text is of the one after it) */
	for (i = s->n - 2; i >= 0; i--)
		if (s->script[i] == HB_SCRIPT_COMMON)
			s->script[i] = s->script[i + 1];
}

/* the glyphs of the letters from to to, all of one run: added to out where there is one, from pen on; else what each
 * letter takes noted in s->wide. How far the pen went. */
static float shape(struct type *t, struct letters *s, int from, int to, float px, enum weight weight, float tracking,
		   hb_language_t lang, struct block *out, float pen)
{
	struct face *f = &t->f[s->face[from]];
	hb_glyph_position_t *pos;
	hb_glyph_info_t *info;
	float scale = px / f->upem, start = pen;
	unsigned n, i;

	hb_buffer_clear_contents(t->buffer);
	hb_buffer_add_utf32(t->buffer, s->c, s->n, (unsigned)from, to - from);
	hb_buffer_set_direction(t->buffer, s->level[from] & 1 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
	hb_buffer_set_script(t->buffer, s->script[from]);
	hb_buffer_set_language(t->buffer, lang);
	hb_buffer_set_cluster_level(t->buffer, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
	hb_shape(f->font[weight], t->buffer, NULL, 0);
	info = hb_buffer_get_glyph_infos(t->buffer, &n);
	pos = hb_buffer_get_glyph_positions(t->buffer, &n);
	for (i = 0; i < n; i++) {
		bool arrow = s->c[info[i].cluster] == ARROW;
		float adv = (arrow ? ARROW_WIDE * px : pos[i].x_advance * scale) + (pos[i].x_advance ? tracking * px : 0);

		if (out) {
			struct glyph *g = &out->g[out->ng++];

			g->id = arrow ? ARROW_DRAWN : info[i].codepoint;
			g->face = s->face[from];
			g->x = pen + pos[i].x_offset * scale;
			g->y = -pos[i].y_offset * scale;
		} else {
			s->wide[info[i].cluster] += adv;
			s->starts[info[i].cluster] = true;
		}
		pen += adv;
	}
	return pen - start;
}

static int run_end(const struct letters *s, int from, int to)
{
	int i;

	for (i = from + 1; i < to && s->level[i] == s->level[from] && s->script[i] == s->script[from] &&
			   s->face[i] == s->face[from]; i++)
		;
	return i;
}

/* the line of the letters from to to: its runs in the order in which they are seen (rule L2 of the bidirectional
 * algorithm: from the deepest level up, what is at that level or a deeper one is turned round) */
static int set_line(struct type *t, struct letters *s, int from, int to, float tracking, hb_language_t lang,
		    struct block *b)
{
	int start[256], end[256], n = 0, i, j, k, deepest = 0;
	struct line *l;
	size_t room = (size_t)b->ng + 4 * (size_t)(to - from) + 16;
	struct glyph *g = realloc(b->g, room * sizeof(*g));

	if (g)
		b->g = g;
	l = realloc(b->l, (size_t)(b->nl + 1) * sizeof(*l));
	if (l)
		b->l = l;
	if (!g || !l)
		return -1;
	while (to > from && (s->c[to - 1] == ' ' || s->c[to - 1] == 0x200b))
		to--;
	for (i = from; i < to && n < 256; i = end[n++]) {
		start[n] = i;
		end[n] = run_end(s, i, to);
		if (s->level[i] > deepest)
			deepest = s->level[i];
	}
	for (k = deepest; k > 0; k--)
		for (i = 0; i < n; i = j) {
			for (j = i; j < n && s->level[start[j]] >= k; j++)
				;
			if (j == i) {
				j++;
				continue;
			}
			for (int a = i, z = j - 1; a < z; a++, z--) {
				int x = start[a], y = end[a];

				start[a] = start[z], end[a] = end[z];
				start[z] = x, end[z] = y;
			}
		}
	l = &b->l[b->nl++];
	l->first = b->ng;
	l->width = 0;
	for (i = 0; i < n; i++)
		l->width += shape(t, s, start[i], end[i], b->px, b->weight, tracking, lang, b, l->width);
	l->count = b->ng - l->first;
	if (n)
		l->width -= tracking * b->px;
	if (l->width > b->width)
		b->width = l->width;
	return 0;
}

int type_set(struct type *t, const char *lang, const char *text, float px, enum weight weight, float leading,
	     float tracking, float wide, struct block *out)
{
	struct letters *s = malloc(sizeof(*s));
	uint32_t *all = malloc(LONGEST * sizeof(*all));
	hb_language_t l = language_of(lang);
	int n, at = 0, r = 0;

	memset(out, 0, sizeof(*out));
	out->px = px;
	out->weight = weight;
	out->leading = leading * px;
	out->rtl = type_rtl(lang);
	if (!s || !all) {
		free(s);
		free(all);
		return -1;
	}
	n = decode(text, all, LONGEST);
	while (at <= n && !r) {
		int end, i, from = 0, last = -1;
		float used = 0;

		for (end = at; end < n && all[end] != '\n'; end++)
			;
		s->n = end - at;
		memcpy(s->c, all + at, (size_t)s->n * sizeof(*s->c));
		memset(s->wide, 0, sizeof(s->wide));
		memset(s->starts, 0, sizeof(s->starts));
		at = end + 1;
		if (s->n) {
			look_at(t, s, out->rtl);
			for (i = 0; i < s->n; i = end) {
				end = run_end(s, i, s->n);
				shape(t, s, i, end, px, weight, tracking, l, NULL, 0);
			}
		}
		for (i = 0; i < s->n && !r; i++) {
			if (i > from && may_break(s->c[i - 1], s->c[i]))
				last = i;
			used += s->wide[i];
			/* (a space at the end of a line takes no room) */
			if (wide > 0 && used > wide + 0.01f && i > from && s->c[i] != ' ') {
				if (last <= from)
					for (last = i; last > from + 1 && !s->starts[last]; last--)
						;
				r = set_line(t, s, from, last, tracking, l, out);
				from = i = last;
				used = s->wide[i];
				last = -1;
			}
		}
		if (!r)
			r = set_line(t, s, from, s->n, tracking, l, out);
	}
	out->height = out->nl * out->leading;
	free(s);
	free(all);
	if (r)
		block_free(out);
	return r;
}

int type_fit(struct type *t, const char *lang, const char *text, float px, enum weight weight, float leading,
	     float wide, int most, float least, struct block *out)
{
	float k = 1;
	char *cut;
	size_t n;

	for (;;) {
		if (type_set(t, lang, text, px * k, weight, leading, 0, wide, out))
			return -1;
		if (out->nl <= most || k <= least)
			break;
		block_free(out);
		k = fmaxf(k - 0.04f, least);
	}
	if (out->nl <= most)
		return 0;
	/* (longer than any text of the interface: the name of something, cut) */
	cut = malloc(strlen(text) + 4);
	if (!cut)
		return 0;
	strcpy(cut, text);
	for (n = strlen(cut); n && out->nl > most;) {
		n -= n > 200 ? 20 : 1;
		while (n && ((unsigned char)cut[n] & 0xc0) == 0x80)
			n--;
		strcpy(cut + n, "...");
		block_free(out);
		if (type_set(t, lang, cut, px * k, weight, leading, 0, wide, out)) {
			free(cut);
			return -1;
		}
	}
	free(cut);
	out->cut = true;
	return 0;
}

void block_free(struct block *b)
{
	free(b->g);
	free(b->l);
	memset(b, 0, sizeof(*b));
}

void type_draw(struct canvas *c, struct type *t, const struct block *b, float x, float y, float wide, enum align align,
	       uint32_t rgb, float a)
{
	int i, k;

	if (b->rtl && align != AT_CENTER)
		align = align == AT_START ? AT_END : AT_START;
	for (i = 0; i < b->nl; i++) {
		const struct line *l = &b->l[i];
		float left = x + (align == AT_CENTER ? (wide - l->width) / 2 : align == AT_END ? wide - l->width : 0);
		/* (the line that the letters stand on is on a row of pixels, as the stems of a small size are sharp then) */
		float base = roundf(y + i * b->leading + (b->leading + (ASCENT - DESCENT) * b->px) / 2);

		for (k = l->first; k < l->first + l->count; k++) {
			const struct glyph *g = &b->g[k];
			struct face *f = &t->f[g->face];

			if (g->id == ARROW_DRAWN)
				draw_arrow(c, t, b->weight, left + g->x, base, b->px, rgb, a);
			else
				draw_glyph(c, t, f->font[b->weight], g->id, left + g->x, base + g->y, b->px / f->upem, rgb, a);
		}
	}
}
