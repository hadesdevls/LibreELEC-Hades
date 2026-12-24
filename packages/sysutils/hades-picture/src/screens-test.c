// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/*
 * The screens before the interface drawn on the build host (tools/regress/boot, stage screens, screens_test.py): not part
 * of the image.
 *
 *   screens-test <kit> <folder for the pictures> < scenes
 *
 * The scenes come one after another, each after a line "## <name> <w> <h> <seconds> <display> [picture]", and are drawn
 * as they are that many seconds after they came. For each one a line: "<name> <w>x<h> lost <0|1> ring <x> <y> <radius>
 * light <x> <y> ms <n>": whether a text of it did not fit, the ring (0 0 0 without one), and the middle of the warm light
 * on it (-1 -1 without one). With -1 seconds it is only looked at whether its texts fit. "picture" writes <folder>/<name>.ppm. A scene that is not one ends the program.
 *
 *   screens-test <kit> menu <language> <theme> <folder> [<systems>]
 *
 * What the boot menu says, in pictures (menu.h): make-boot-theme.py makes those in English with it. "drawn <n> cut <0|1>"
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "menu.h"
#include "screens.h"

static double clock_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static void write_ppm(const char *folder, const char *name, const struct canvas *c)
{
	char path[600];
	FILE *f;
	long i;

	snprintf(path, sizeof(path), "%s/%s.ppm", folder, name);
	f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n%d %d\n255\n", c->w, c->h);
	for (i = 0; i < (long)c->w * c->h; i++) {
		unsigned char p[3] = { c->px[i] >> 16, c->px[i] >> 8, c->px[i] };

		fwrite(p, 3, 1, f);
	}
	fclose(f);
}

/* the middle of what is much warmer than white near the ring: the light has a warm glow, and nothing else there */
static void light(const struct canvas *c, const struct moving *m, double *x, double *y)
{
	double sx = 0, sy = 0, n = 0;
	int i, k;

	for (i = m->y; i < m->y + m->h && m->w; i++)
		for (k = m->x; k < m->x + m->w; k++) {
			uint32_t p = c->px[(long)i * c->w + k];
			int warm = (int)(p >> 16 & 255) - (int)(p & 255);

			if (warm > 24) {
				sx += k * (double)warm;
				sy += i * (double)warm;
				n += warm;
			}
		}
	*x = n > 0 ? sx / n : -1;
	*y = n > 0 ? sy / n : -1;
}

int main(int argc, char **argv)
{
	char line[4096], *text = NULL, name[200] = "", display[64] = "", err[400];
	size_t len = 0;
	int w = 0, h = 0, more, picture = 0;
	double at = 0;
	struct studio s;

	if (argc != 3 && !((argc == 6 || argc == 7) && !strcmp(argv[2], "menu"))) {
		fprintf(stderr, "usage: %s <kit> <folder> | <kit> menu <language> <theme> <folder> [<systems>]\n", argv[0]);
		return 2;
	}
	if (studio_open(&s, argv[1], err, sizeof(err))) {
		fprintf(stderr, "%s\n", err);
		return 1;
	}
	if (argc > 3) {
		bool cut = false;

		w = menu_draw(&s, argv[3], argv[4], argv[5], argv[6], &cut, err, sizeof(err));
		if (w < 0)
			fprintf(stderr, "%s\n", err);
		else
			printf("drawn %d cut %d\n", w, cut);
		studio_close(&s);
		return w < 0;
	}
	do {
		more = !!fgets(line, sizeof(line), stdin);
		if ((!more || !strncmp(line, "## ", 3)) && name[0]) {
			struct moving m = { 0 };
			struct scene *sc = malloc(sizeof(*sc));
			struct canvas c;
			double from = clock_now(), x, y;

			if (at < 0) {
				if (!sc || scene_read(&s, text ? text : "", display, sc, err, sizeof(err))) {
					fprintf(stderr, "%s: %s\n", name, err);
					return 1;
				}
				printf("%s %dx%d lost %d ring 0 0 0 light -1 -1 ms %.0f\n", name, w, h, !scene_fits(&s, sc, w, h),
				       (clock_now() - from) * 1e3);
				free(sc);
				goto next;
			}
			if (!sc || canvas_make(&c, w, h, 0xff000000) || scene_read(&s, text ? text : "", display, sc, err, sizeof(err)) ||
			    scene_draw(&s, sc, &c, &m, err, sizeof(err))) {
				fprintf(stderr, "%s: %s\n", name, err);
				return 1;
			}
			/* (what is copied is on its way to where it is: some seconds later it is there) */
			scene_move(&s, sc, &c, &m, 100);
			scene_move(&s, sc, &c, &m, 100 + at);
			light(&c, &m, &x, &y);
			printf("%s %dx%d lost %d ring %.0f %.0f %.0f light %.0f %.0f ms %.0f\n", name, w, h, s.lost, m.cx, m.cy,
			       m.radius, x, y, (clock_now() - from) * 1e3);
			if (picture)
				write_ppm(argv[2], name, &c);
			moving_free(&m);
			canvas_free(&c);
			free(sc);
next:
			name[0] = 0;
		}
		if (more && !strncmp(line, "## ", 3)) {
			char rest[32] = "";

			if (sscanf(line, "## %199s %d %d %lf %63s %31s", name, &w, &h, &at, display, rest) < 5) {
				fprintf(stderr, "not a scene: %s", line);
				return 2;
			}
			picture = !strcmp(rest, "picture");
			len = 0;
			free(text);
			text = NULL;
		} else if (more) {
			size_t n = strlen(line);
			char *t = realloc(text, len + n + 1);

			if (!t)
				return 1;
			text = t;
			memcpy(text + len, line, n + 1);
			len += n;
		}
	} while (more);
	free(text);
	studio_close(&s);
	return 0;
}
