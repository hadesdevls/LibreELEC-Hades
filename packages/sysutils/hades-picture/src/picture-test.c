// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/*
 * The test of picture.c on the build host (tools/regress/boot, stage picture): not part of the image.
 *
 *   picture-test <splash folder> <theme folder of GRUB> <empty folder>
 *
 * Built with ply-image.c of plymouth-lite with the patches of its recipe (PLY_IMAGE_C, its main() renamed), so that
 * the pictures that picture_draw() makes are compared, pixel by pixel, with those that ply-image itself makes, on
 * screens of many sizes; and with the boot.png of each set of the theme of GRUB, which make-boot-theme.py computes as
 * ply-image draws the picture on a screen of that size. Exit 0 when every check passed.
 */

#include <png.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "picture.h"

/* (ply-image as it is: its functions, without its main()) */
#define main ply_image_main
#include PLY_IMAGE_C
#undef main

static int ok, bad;

static void check(int pass, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(int pass, const char *fmt, ...)
{
	va_list ap;

	fputs(pass ? "ok   " : "FAIL ", stdout);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
	if (pass)
		ok++;
	else
		bad++;
}

static uint32_t *screen(int w, int h)
{
	return calloc((size_t)w * h, 4);
}

/* how many pixels of a screen differ (in RGB) from what ply-image makes of the same file */
static long against_ply(const char *path, enum picture_mode mode, int sw, int sh)
{
	char err[600];
	struct picture p;
	ply_image_t *img, *made;
	uint32_t *ours;
	long diff = 0, i;

	if (picture_load(path, &p, err, sizeof(err)))
		return -1;
	img = ply_image_new(path);
	if (!ply_image_load(img)) {
		picture_free(&p);
		return -1;
	}
	made = mode == PICTURE_FIT ? ply_image_fit(img, sw, sh) : ply_image_resize(img, sw, sh);
	ours = screen(sw, sh);
	picture_draw(&p, mode, (uint8_t *)ours, sw, sh, (size_t)sw * 4, 0);
	for (i = 0; i < (long)sw * sh; i++)
		if ((made->layout.as_pixels[i] & 0xffffff) != (ours[i] & 0xffffff))
			diff++;
	free(ours);
	if (made != img)
		ply_image_free(made);
	ply_image_free(img);
	picture_free(&p);
	return diff;
}

static int write_png(const char *path, int w, int h, uint32_t argb, int alpha)
{
	png_image img;
	uint8_t *px = malloc((size_t)w * h * 4);
	int i, r;

	for (i = 0; i < w * h; i++) {
		px[i * 4 + 0] = (argb >> 16) & 0xff;
		px[i * 4 + 1] = (argb >> 8) & 0xff;
		px[i * 4 + 2] = argb & 0xff;
		px[i * 4 + 3] = argb >> 24;
	}
	memset(&img, 0, sizeof(img));
	img.version = PNG_IMAGE_VERSION;
	img.width = (png_uint_32)w;
	img.height = (png_uint_32)h;
	img.format = alpha ? PNG_FORMAT_RGBA : PNG_FORMAT_RGB;
	if (!alpha)
		for (i = 0; i < w * h; i++)
			memmove(px + i * 3, px + i * 4, 3);
	r = png_image_write_to_file(&img, path, 0, px, 0, NULL);
	free(px);
	return r ? 0 : -1;
}

int main(int argc, char **argv)
{
	static const int heights[] = { 720, 768, 800, 900, 1024, 1050, 1080, 1200, 1440, 1600, 2160 };
	static const int screens[][2] = { { 1920, 1080 }, { 3840, 2160 }, { 2560, 1440 }, { 1024, 768 }, { 1366, 768 },
					  { 1280, 1024 }, { 3440, 1440 }, { 1280, 720 }, { 2560, 1600 }, { 1920, 1200 },
					  { 5120, 2880 }, { 1024, 600 }, { 1152, 864 }, { 2560, 1080 }, { 800, 480 },
					  { 1680, 1050 }, { 7680, 4320 } };
	char path[600], err[600], what[256], dir[600];
	struct picture p, q;
	const char *splash, *theme, *tmp;
	long nw, nh, left, top, d;
	unsigned i;
	int sw, sh;

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc != 4) {
		fprintf(stderr, "usage: %s <splash folder> <theme folder of GRUB> <empty folder>\n", argv[0]);
		return 2;
	}
	splash = argv[1];
	theme = argv[2];
	tmp = argv[3];
	snprintf(dir, sizeof(dir), "%s/splash/splash", splash);

	/* where a picture goes: the numbers of plymouth-lite-9000 */
	picture_place(1350, 1080, PICTURE_FIT, 1920, 1080, &nw, &nh, &left, &top);
	check(nw == 1350 && nh == 1080 && left == 285 && top == 0, "1350x1080 on 1920x1080: %ldx%ld at %ld,%ld", nw, nh,
	      left, top);
	picture_place(1350, 1080, PICTURE_FIT, 2560, 1440, &nw, &nh, &left, &top);
	check(nw == 1800 && nh == 1440 && left == 380 && top == 0, "1350x1080 on 2560x1440: %ldx%ld at %ld,%ld", nw, nh,
	      left, top);
	picture_place(1350, 1080, PICTURE_FIT, 1024, 600, &nw, &nh, &left, &top);
	check(nw == 750 && nh == 600 && left == 137 && top == 0, "1350x1080 on 1024x600: %ldx%ld at %ld,%ld", nw, nh,
	      left, top);
	picture_place(2700, 2160, PICTURE_FIT, 1280, 1024, &nw, &nh, &left, &top);
	check(nw == 1280 && nh == 1024 && left == 0 && top == 0, "2700x2160 on 1280x1024 (the same proportions): %ldx%ld "
	      "at %ld,%ld", nw, nh, left, top);
	picture_place(1350, 1080, PICTURE_FIT, 800, 1280, &nw, &nh, &left, &top);
	check(nw == 800 && nh == 640 && left == 0 && top == 320, "1350x1080 on 800x1280 (upright): %ldx%ld at %ld,%ld",
	      nw, nh, left, top);
	picture_place(1350, 1080, PICTURE_STRETCH, 3440, 1440, &nw, &nh, &left, &top);
	check(nw == 3440 && nh == 1440 && left == 0 && top == 0, "stretch on 3440x1440: %ldx%ld at %ld,%ld", nw, nh, left,
	      top);

	/* which file a height takes */
	check(!picture_choose(dir, 1440, path, sizeof(path)) && strstr(path, "splash-1440.png"), "1440 lines: %s", path);
	check(!picture_choose(dir, 1152, path, sizeof(path)) && strstr(path, "splash-1080.png"),
	      "1152 lines, which has no picture: %s", path);
	snprintf(path, sizeof(path), "%s/oem.png", tmp);
	write_png(path, 64, 48, 0xff336699, 0);
	snprintf(dir, sizeof(dir), "%s/oem", tmp);
	check(!picture_choose(dir, 2160, path, sizeof(path)) && strstr(path, "/oem.png"),
	      "a picture of the user without a height: %s", path);
	snprintf(dir, sizeof(dir), "%s/none", tmp);
	check(picture_choose(dir, 1080, path, sizeof(path)) == -1, "no picture at all: none chosen");

	/* the pixels of ply-image, on screens of every kind, from the picture that each takes */
	snprintf(dir, sizeof(dir), "%s/splash/splash", splash);
	for (i = 0; i < sizeof(screens) / sizeof(screens[0]); i++) {
		sw = screens[i][0];
		sh = screens[i][1];
		picture_choose(dir, sh, path, sizeof(path));
		d = against_ply(path, PICTURE_FIT, sw, sh);
		check(d == 0, "fit on %dx%d (%s): %ld pixels differ from ply-image", sw, sh, strrchr(path, '/') + 1, d);
	}
	/* (every picture made larger and smaller, and stretched) */
	for (i = 0; i < sizeof(heights) / sizeof(heights[0]); i++) {
		snprintf(path, sizeof(path), "%s/splash/splash-%d.png", splash, heights[i]);
		d = against_ply(path, PICTURE_FIT, 1366, 768) + against_ply(path, PICTURE_FIT, 3840, 2160);
		d += against_ply(path, PICTURE_STRETCH, 1920, 1200);
		check(d == 0, "splash-%d.png fit on 1366x768 and 3840x2160, and stretched on 1920x1200: %ld pixels differ "
		      "from ply-image", heights[i], d);
	}

	/* the picture of the start of GRUB (boot.png), which is the init's picture on a screen of that size */
	for (i = 0; i < sizeof(screens) / sizeof(screens[0]); i++) {
		uint32_t *ours;
		long diff = 0, k;

		sw = screens[i][0];
		sh = screens[i][1];
		snprintf(path, sizeof(path), "%s/%dx%d/boot.png", theme, sw, sh);
		if (picture_load(path, &q, err, sizeof(err)))
			continue;
		check(!picture_make(dir, sh, &p, what, sizeof(what), err, sizeof(err)), "the picture for %d lines: %s",
		      sh, what);
		ours = screen(sw, sh);
		picture_draw(&p, PICTURE_FIT, (uint8_t *)ours, sw, sh, (size_t)sw * 4, 0);
		for (k = 0; k < (long)sw * sh && q.w == sw && q.h == sh; k++)
			if (q.px[k] != (ours[k] & 0xffffff))
				diff++;
		check(q.w == sw && q.h == sh && diff == 0, "the boot.png of GRUB of %dx%d: %ld pixels differ", sw, sh, diff);
		free(ours);
		picture_free(&p);
		picture_free(&q);
	}

	/* a picture with transparency, over black */
	snprintf(path, sizeof(path), "%s/half.png", tmp);
	write_png(path, 4, 4, 0x80ff4000, 1);
	check(!picture_load(path, &p, err, sizeof(err)) && p.px[0] == 0x802000, "half transparent orange over black: %06x",
	      p.px ? p.px[0] : 0);
	picture_free(&p);

	printf("picture: %d checks passed, %d failed\n", ok, bad);
	return bad ? 1 : 0;
}
