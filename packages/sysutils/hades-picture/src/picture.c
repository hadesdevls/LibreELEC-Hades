// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/*
 * The pictures of hades-picture (picture.h). The size, the place and the pixels of a picture on a screen are those of
 * ply-image (plymouth-lite: ply_image_resize(), and ply_image_fit() of plymouth-lite-9000), written again here: the
 * picture of the start is drawn by ply-image in the init and by this program after it, and must not move or change by
 * a pixel when one takes over from the other.
 */

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "picture.h"

void picture_free(struct picture *p)
{
	free(p->px);
	p->px = NULL;
	p->w = p->h = 0;
}

int picture_load(const char *path, struct picture *p, char *err, size_t errlen)
{
	png_image img;
	uint32_t *px;
	size_t i, n;

	memset(p, 0, sizeof(*p));
	memset(&img, 0, sizeof(img));
	img.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_file(&img, path)) {
		snprintf(err, errlen, "%s: %s", path, img.message);
		png_image_free(&img);
		return -1;
	}
	if (img.width < 1 || img.height < 1 || img.width > PICTURE_MAX || img.height > PICTURE_MAX) {
		snprintf(err, errlen, "%s: a picture of %ux%u", path, img.width, img.height);
		png_image_free(&img);
		return -1;
	}
	/* (B, G, R, A in memory: 0xAARRGGBB as a 32-bit number on this little-endian machine) */
	img.format = PNG_FORMAT_BGRA;
	n = (size_t)img.width * img.height;
	px = malloc(n * 4);
	if (!px) {
		snprintf(err, errlen, "%s: no memory for %ux%u", path, img.width, img.height);
		png_image_free(&img);
		return -1;
	}
	if (!png_image_finish_read(&img, NULL, px, 0, NULL)) {
		snprintf(err, errlen, "%s: %s", path, img.message);
		png_image_free(&img);
		free(px);
		return -1;
	}
	/* laid over black where it is not opaque: the screen has no alpha */
	for (i = 0; i < n; i++) {
		uint32_t v = px[i], a = v >> 24;

		if (a == 255) {
			px[i] = v & 0xffffff;
		} else {
			uint32_t r = ((v >> 16) & 0xff) * a, g = ((v >> 8) & 0xff) * a, b = (v & 0xff) * a;

			px[i] = (r + 127) / 255 << 16 | (g + 127) / 255 << 8 | (b + 127) / 255;
		}
	}
	p->px = px;
	p->w = (int)img.width;
	p->h = (int)img.height;
	png_image_free(&img);
	return 0;
}

int picture_choose(const char *prefix, int h, char *path, size_t len)
{
	int n;

	n = snprintf(path, len, "%s-%d.png", prefix, h);
	if (n > 0 && (size_t)n < len && access(path, R_OK) == 0)
		return 0;
	n = snprintf(path, len, "%s-1080.png", prefix);
	if (n > 0 && (size_t)n < len && access(path, R_OK) == 0)
		return 0;
	n = snprintf(path, len, "%s.png", prefix);
	if (n > 0 && (size_t)n < len && access(path, R_OK) == 0)
		return 0;
	return -1;
}

static const char *base_name(const char *path)
{
	const char *s = strrchr(path, '/');

	return s ? s + 1 : path;
}

int picture_make(const char *prefix, int sh, struct picture *out, char *what, size_t whatlen, char *err, size_t errlen)
{
	char path[512];

	memset(out, 0, sizeof(*out));
	if (picture_choose(prefix, sh, path, sizeof(path))) {
		snprintf(err, errlen, "no picture %s-%d.png, %s-1080.png or %s.png", prefix, sh, prefix, prefix);
		return -1;
	}
	if (picture_load(path, out, err, errlen))
		return -1;
	snprintf(what, whatlen, "%s", base_name(path));
	return 0;
}

void picture_place(int w, int h, enum picture_mode mode, int sw, int sh, long *nw, long *nh, long *left, long *top)
{
	if (mode == PICTURE_STRETCH) {
		*nw = sw;
		*nh = sh;
	} else if ((long)w * sh > (long)h * sw) {
		/* wider than the screen is: it takes the whole width */
		*nw = sw;
		*nh = (long)h * sw / w;
	} else {
		*nh = sh;
		*nw = (long)w * sh / h;
	}
	if (*nw < 1)
		*nw = 1;
	if (*nh < 1)
		*nh = 1;
	*left = (sw - *nw) / 2;
	*top = (sh - *nh) / 2;
}

void picture_draw(const struct picture *p, enum picture_mode mode, uint8_t *dst, int sw, int sh, size_t pitch,
		  uint32_t alpha)
{
	long nw, nh, left, top, x, y;
	float scale_x, scale_y;
	uint32_t black = alpha;

	if (!p->px || p->w < 1 || p->h < 1) {
		for (y = 0; y < sh; y++)
			for (x = 0; x < sw; x++)
				((uint32_t *)(dst + (size_t)y * pitch))[x] = black;
		return;
	}
	picture_place(p->w, p->h, mode, sw, sh, &nw, &nh, &left, &top);
	/* as ply_image_resize() does: a float from the double of the quotient, and each source pixel the product of
	 * that float and the position, cut to a whole number */
	scale_x = (double)p->w / nw;
	scale_y = (double)p->h / nh;

	for (y = 0; y < sh; y++) {
		uint32_t *row = (uint32_t *)(dst + (size_t)y * pitch);
		const uint32_t *from;
		long oy;

		if (y < top || y >= top + nh) {
			for (x = 0; x < sw; x++)
				row[x] = black;
			continue;
		}
		for (x = 0; x < left; x++)
			row[x] = black;
		for (x = left + nw; x < sw; x++)
			row[x] = black;
		if (nw == p->w && nh == p->h) {
			from = p->px + (size_t)(y - top) * p->w;
			for (x = 0; x < nw; x++)
				row[left + x] = from[x] | alpha;
			continue;
		}
		oy = (long)((y - top) * scale_y);
		if (oy >= p->h)
			oy = p->h - 1;
		from = p->px + (size_t)oy * p->w;
		for (x = 0; x < nw; x++) {
			long ox = (long)(x * scale_x);

			if (ox >= p->w)
				ox = p->w - 1;
			row[left + x] = from[ox] | alpha;
		}
	}
}
