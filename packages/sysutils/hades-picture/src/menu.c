// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// menu.h says what this is for. The design is for 1080 lines, as the one of the screens: a scale of the theme makes it
// larger or smaller. A picture has the writing alone, on nothing; the plate of the chosen entry is GRUB's.

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "menu.h"

/* where the theme is on the boot partition, for the files of another folder that name its pictures */
#define THEME_PATH "/EFI/BOOT/hades"

/* the entries, by their class in grub.cfg (scripts/mkimage; the last one: internal-disks). Their titles there stay as they
 * are, as the init, internal-disks and the installers know them, and are said at the end of the row for who follows a
 * guide. */
static const struct { const char *class; int title, line; const char *called; } entries[] = {
	{ "hades-run", 34781, 34782, "Run" },
	{ "hades-internal", 34783, 34784, "Run (internal disks)" },
	{ "hades-internal-write", 34783, 34779, "Run (internal disks)" },
	{ "hades-live", 34785, 34786, "Live" },
	{ "hades-installer", 34787, 34788, "Installer" },
};
#define HEADING 34780
#define COUNTS 34789
#define COUNTS_STOP 34790
#define HINT 34791

#define SOFT 0xc3c7d1
#define ON_SOFT 0x3f424b
#define DIM 0x7d818c

/* the sizes of one screen: a line of its theme file, "# hades-menu: scale=... heading=WxH hint=WxH count=WxH says=Y
 * pad=N tick=D" (says: where the words of the countdown start; pad: those of a row), and those of a row */
struct sizes {
	float scale;
	int head_w, head_h, hint_w, hint_h, count_w, count_h, says, pad, tick, row_w, row_h;
};

struct board {
	struct studio *s;
	const char *lang;
	struct canvas c;
	float k;
	bool rtl;
	bool cut;
};

static char *file_text(const char *path)
{
	FILE *f = fopen(path, "rb");
	char *t = NULL;
	size_t n = 0;

	if (!f)
		return NULL;
	t = malloc(65537);
	if (t) {
		n = fread(t, 1, 65536, f);
		t[n] = 0;
	}
	fclose(f);
	return t;
}

static int sizes_of(const char *path, struct sizes *z)
{
	char *t = file_text(path), *at;
	int ok = 0;

	memset(z, 0, sizeof(*z));
	if (!t)
		return -1;
	at = strstr(t, "# hades-menu: ");
	if (at && sscanf(at, "# hades-menu: scale=%f heading=%dx%d hint=%dx%d count=%dx%d says=%d pad=%d tick=%d", &z->scale,
			 &z->head_w, &z->head_h, &z->hint_w, &z->hint_h, &z->count_w, &z->count_h, &z->says, &z->pad, &z->tick) == 10)
		ok++;
	at = strstr(t, "\n  icon_width = ");
	ok += at && sscanf(at, "\n  icon_width = %d", &z->row_w) == 1;
	at = strstr(t, "\n  icon_height = ");
	ok += at && sscanf(at, "\n  icon_height = %d", &z->row_h) == 1;
	free(t);
#define FIT(x) ((x) > 0 && (x) <= 8192)
	return ok == 3 && z->scale > 0.1f && z->scale < 8 && FIT(z->head_w) && FIT(z->head_h) && FIT(z->hint_w) &&
	       FIT(z->hint_h) && FIT(z->count_w) && FIT(z->count_h) && FIT(z->row_w) && FIT(z->row_h) ? 0 : -1;
}

/* the canvas as a PNG: straight colours with their alpha, which GRUB blends */
static int save(const struct canvas *c, const char *path, char *err, size_t errlen)
{
	png_image img = { .version = PNG_IMAGE_VERSION };
	uint8_t *px = malloc((size_t)c->w * c->h * 4);
	size_t i, n = (size_t)c->w * c->h;
	int ok;

	if (!px) {
		snprintf(err, errlen, "%s: no memory", path);
		return -1;
	}
	for (i = 0; i < n; i++) {
		uint32_t v = c->px[i], a = v >> 24;
		int k;

		for (k = 0; k < 3; k++) {
			uint32_t x = v >> (16 - 8 * k) & 0xff;

			x = a ? (x * 255 + a / 2) / a : 0;
			px[i * 4 + k] = x > 255 ? 255 : x;
		}
		px[i * 4 + 3] = a;
	}
	img.width = c->w;
	img.height = c->h;
	img.format = PNG_FORMAT_RGBA;
	img.flags = PNG_IMAGE_FLAG_FAST;
	ok = png_image_write_to_file(&img, path, 0, px, 0, NULL);
	if (!ok)
		snprintf(err, errlen, "%s: %s", path, img.message[0] ? img.message : strerror(errno));
	png_image_free(&img);
	free(px);
	return ok ? 0 : -1;
}

static bool board_new(struct board *b, int w, int h)
{
	canvas_free(&b->c);
	return !canvas_make(&b->c, w, h, 0);
}

/* a text in a box of its own, in the middle of the height */
static void alone(struct board *b, const char *t, float px, enum weight w, int most, enum align align, uint32_t rgb)
{
	struct block k;

	if (!*t || type_fit(b->s->type, b->lang, t, px * b->k, w, 1.2f, b->c.w, most, 0.6f, &k))
		return;
	b->cut |= k.cut || k.height > b->c.h + 1;
	type_draw(&b->c, b->s->type, &k, 0, (b->c.h - k.height) / 2, b->c.w, align, rgb, 1);
	block_free(&k);
}

/* one row: its name, the line under it (up to two, smaller where they need it), and what grub.cfg calls it */
static void row(struct board *b, float pad, const char *title, const char *line, const char *called, bool chosen)
{
	float k = b->k, w = b->c.w - pad, h = b->c.h, pill = 0, least = 0.70f, z, x;
	struct block t = { 0 }, l = { 0 }, c = { 0 };
	bool one = !*line;

	if (*called && !type_set(b->s->type, "en_gb", called, 23 * k, REGULAR, 1.2f, 0, 0, &c)) {
		pill = c.width + 46 * k;
		w -= pill + 26 * k;
	}
	for (z = 1; ; z -= 0.03f) {
		block_free(&t);
		block_free(&l);
		if (type_set(b->s->type, b->lang, title, (one ? 34 : 37) * z * k, MEDIUM, 1.16f, 0, w, &t) ||
		    (!one && type_set(b->s->type, b->lang, line, 25 * z * k, REGULAR, 1.2f, 0, w, &l)))
			goto out;
		if (t.nl <= 1 && l.nl <= 2 && t.width <= w + 1 && l.width <= w + 1 && t.height + (one ? 0 : 3 * k) + l.height <= h - 12 * k)
			break;
		if (z - 0.03f < least) {
			b->cut = true;
			break;
		}
	}
	x = b->rtl ? b->c.w - pad - w : pad;
	h = (h - t.height - (one ? 0 : 3 * k) - l.height) / 2;
	type_draw(&b->c, b->s->type, &t, x, h, w, AT_START, chosen ? C_ON_FOCUS : C_TEXT, 1);
	if (!one)
		type_draw(&b->c, b->s->type, &l, x, h + t.height + 3 * k, w, AT_START, chosen ? ON_SOFT : SOFT, 1);
	if (pill > 0) {
		float ph = 48 * k, px = b->rtl ? 0 : b->c.w - pill, py = (b->c.h - ph) / 2;

		paint_plate(&b->c, px, py, pill, ph, ph / 2, chosen ? C_ON_FOCUS : 0xffffff, chosen ? 0.08f : 0.09f, 0, 0);
		type_draw(&b->c, b->s->type, &c, px, py + (ph - c.height) / 2, pill, AT_CENTER, chosen ? 0x2c2e35 : 0xdfe2ea, 1);
	}
out:
	block_free(&t);
	block_free(&l);
	block_free(&c);
}

/* What stands in the middle of the round countdown (circular_progress): the line that its points stand on, and what it
 * says, under it. GRUB takes it all away once a key is pressed, as the count ends then. */
static void count(struct board *b, const struct sizes *z)
{
	char t[2 * S_TEXT + 2], one[S_TEXT];
	struct block k;

	studio_text(b->s, b->lang, COUNTS, NULL, 0, t, S_TEXT);
	studio_text(b->s, b->lang, COUNTS_STOP, NULL, 0, one, S_TEXT);
	strcat(t, "\n");
	strcat(t, one);
	paint_arc(&b->c, z->count_w / 2.0f, z->count_h / 2.0f, z->count_w / 2.0f - z->tick / 2 - 1, fmaxf(1, 1.6f * b->k), 0, 1, false,
		  0xffffff, 0.13f);
	if (type_fit(b->s->type, b->lang, t, 27 * b->k, REGULAR, 1.27f, z->count_w, 4, 0.7f, &k))
		return;
	b->cut |= k.cut || z->says + k.height > z->count_h + 1;
	type_draw(&b->c, b->s->type, &k, 0, z->says, z->count_w, AT_CENTER, SOFT, 1);
	block_free(&k);
}

/* a text file of the theme for the folder of a language: what is written in a picture is beside it, the rest is where
 * the theme has it */
static int copy_text(const char *from, const char *to, const char *mode, char *err, size_t errlen)
{
	static const char *const mine[] = { "heading.png", "hint.png", "count.png" };
	char *t = file_text(from), *line, *save_at = NULL;
	FILE *f;
	int bad;

	if (!t)
		return 0;
	f = fopen(to, "wb");
	for (line = f ? strtok_r(t, "\n", &save_at) : NULL; line; line = strtok_r(NULL, "\n", &save_at)) {
		char *q = strchr(line, '"'), *end = q ? strchr(q + 1, '"') : NULL;
		size_t i;

		if (*line == '#' || !end || end - q < 6 || strncmp(end - 4, ".png", 4)) {
			fprintf(f, "%s\n", line);
			continue;
		}
		for (i = 0; i < sizeof(mine) / sizeof(*mine); i++)
			if (!strncmp(q + 1, mine[i], strlen(mine[i])))
				break;
		if (i < sizeof(mine) / sizeof(*mine))
			fprintf(f, "%s\n", line);
		else
			fprintf(f, "%.*s\"%s/%s/%s\n", (int)(q - line), line, THEME_PATH, mode, q + 1);
	}
	bad = !f || ferror(f);
	if (f && fclose(f))
		bad = 1;
	free(t);
	if (bad)
		snprintf(err, errlen, "%s: %s", to, strerror(errno));
	return bad ? -1 : 0;
}

static int folder(const char *path, char *err, size_t errlen)
{
	if (!mkdir(path, 0755) || errno == EEXIST)
		return 0;
	snprintf(err, errlen, "%s: %s", path, strerror(errno));
	return -1;
}

static int draw_start(struct board *b, const char *theme, const char *out, const char *mode, char *err, size_t errlen)
{
	static const char *const files[] = { "theme.txt", "systems.txt", "systems-list.txt", "systems-text.txt" };
	char path[700], from[700], t[S_TEXT], l[S_TEXT];
	struct sizes z;
	size_t i;
	int on;

	snprintf(path, sizeof(path), "%s/%s/theme.txt", theme, mode);
	if (sizes_of(path, &z))
		return 0;
	b->k = z.scale;
	snprintf(path, sizeof(path), "%s/%s", out, mode);
	if (folder(path, err, errlen))
		return -1;
	snprintf(path, sizeof(path), "%s/%s/icons", out, mode);
	if (folder(path, err, errlen))
		return -1;

#define PUT(...) do { snprintf(path, sizeof(path), __VA_ARGS__); if (save(&b->c, path, err, errlen)) return -1; } while (0)
#define NEW(w, h) do { if (!board_new(b, w, h)) { snprintf(err, errlen, "no memory"); return -1; } } while (0)
	NEW(z.head_w, z.head_h);
	studio_text(b->s, b->lang, HEADING, NULL, 0, t, sizeof(t));
	alone(b, t, 58, MEDIUM, 1, AT_START, C_TEXT);
	PUT("%s/%s/heading.png", out, mode);
	NEW(z.hint_w, z.hint_h);
	studio_text(b->s, b->lang, HINT, NULL, 0, t, sizeof(t));
	alone(b, t, 23, REGULAR, 1, AT_START, DIM);
	PUT("%s/%s/hint.png", out, mode);
	NEW(z.count_w, z.count_h);
	count(b, &z);
	PUT("%s/%s/count.png", out, mode);
	for (i = 0; i < sizeof(entries) / sizeof(*entries); i++)
		for (on = 0; on < 2; on++) {
			NEW(z.row_w, z.row_h);
			studio_text(b->s, b->lang, entries[i].title, NULL, 0, t, sizeof(t));
			studio_text(b->s, b->lang, entries[i].line, NULL, 0, l, sizeof(l));
			row(b, z.pad, t, l, entries[i].called, on);
			PUT("%s/%s/icons/%s%s.png", out, mode, entries[i].class, on ? "-on" : "");
		}
	for (i = 0; strcmp(theme, out) && i < sizeof(files) / sizeof(*files); i++) {
		snprintf(from, sizeof(from), "%s/%s/%s", theme, mode, files[i]);
		snprintf(path, sizeof(path), "%s/%s/%s", out, mode, files[i]);
		if (copy_text(from, path, mode, err, errlen))
			return -1;
	}
	return 1;
}

static int draw_systems(struct board *b, const char *theme, const char *out, const char *mode, const char *rows, char *err,
			size_t errlen)
{
	char path[700], copy[8192], *line, *save_at = NULL;
	struct sizes z;
	int n = 0, on;
	const char *p;
	FILE *f;

	for (p = rows; (p = strchr(p, '\n')); p++)
		n++;
	snprintf(path, sizeof(path), "%s/%s/%s", theme, mode, n <= 4 ? "systems.txt" : "systems-list.txt");
	if (sizes_of(path, &z))
		return 0;
	b->k = z.scale;
	snprintf(path, sizeof(path), "%s/%s", out, mode);
	if (folder(path, err, errlen))
		return -1;
	snprintf(copy, sizeof(copy), "%s", rows);
	for (line = strtok_r(copy, "\n", &save_at); line; line = strtok_r(NULL, "\n", &save_at)) {
		char t[2][S_TEXT] = { "", "" }, *number = strsep(&line, "\t"), *say;
		int i;

		for (i = 0; i < 2 && line; i++) {
			say = strsep(&line, "\t");
			if (*say == '=')
				snprintf(t[i], S_TEXT, "%s", say + 1);
			else
				studio_text(b->s, b->lang, atoi(say), NULL, 0, t[i], S_TEXT);
		}
		if (n > 4)
			t[1][0] = 0;
		for (on = 0; on < 2; on++) {
			NEW(z.row_w, z.row_h);
			row(b, z.pad, t[0], t[1], "", on);
			PUT("%s/%s/hades-system-%d%s.png", out, mode, atoi(number), on ? "-on" : "");
		}
	}
	snprintf(path, sizeof(path), "%s/%s/drawn", out, mode);
	f = fopen(path, "wb");
	if (!f || fclose(f)) {
		snprintf(err, errlen, "%s: %s", path, strerror(errno));
		return -1;
	}
	return 1;
}

int menu_draw(struct studio *s, const char *lang, const char *theme, const char *out, const char *rows, bool *cut, char *err,
	      size_t errlen)
{
	struct board b = { .s = s, .lang = lang, .rtl = type_rtl(lang) };
	char *all = rows ? file_text(rows) : NULL;
	DIR *d = opendir(theme);
	struct dirent *e;
	int n = 0, r = 0;

	*cut = false;
	if (!d || (rows && !all)) {
		snprintf(err, errlen, "%s: %s", d ? rows : theme, strerror(errno));
		r = -1;
	}
	while (r >= 0 && (e = readdir(d))) {
		int w, h, used = 0;

		if (sscanf(e->d_name, "%5dx%5d%n", &w, &h, &used) != 2 || e->d_name[used] || w < 1 || h < 1)
			continue;
		r = rows ? draw_systems(&b, theme, out, e->d_name, all, err, errlen) : draw_start(&b, theme, out, e->d_name, err, errlen);
		n += r > 0;
	}
	*cut = b.cut;
	canvas_free(&b.c);
	free(all);
	if (d)
		closedir(d);
	return r < 0 ? -1 : n;
}
