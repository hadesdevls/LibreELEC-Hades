// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades

/*
 * hades-picture: the picture of the start, the notices that the start of Kodi lays over it, and the screens before the
 * interface (an update, the first start, a question), on every display at the size of that display.
 *
 * The console's frame buffer (fbdev) is one picture for all the displays of a graphics card: the kernel makes it as
 * large as the smallest of them (drm_fb_helper.c, __drm_fb_helper_find_sizes()), and every display shows it from its
 * upper left corner. A picture drawn there fills the smallest display and sits small in a corner of the others. With
 * several displays of different sizes, this program gives each display (each CRTC of a DRM device that is on) a
 * picture of its own size, in a buffer of its own:
 *   - only where the display is on already, in the mode it has: the primary plane of its CRTC gets the new buffer in
 *     an atomic commit without DRM_MODE_ATOMIC_ALLOW_MODESET, which the kernel refuses rather than change a mode. No
 *     mode, connector, colour or other property is changed, and nothing else is written. With one exception, below;
 *   - it holds the DRM master of the device only while it shows its pictures, so that nothing else (the console)
 *     draws over them; "release", before Kodi starts, lets go of it, and the pictures stay on the screen until Kodi has
 *     put its own in their place: then the buffers are freed and the device is closed, so that the console is as it
 *     was and comes back when Kodi closes the device. "stop" puts back what each plane showed before (the console's
 *     frame buffer) and closes the device.
 * Where every display that is on shows the console's frame buffer at its full size (one display, or several of one
 * size), the picture goes into that frame buffer as ply-image draws it, and nothing is held.
 *
 * The exception: a display that did not say what it is. A monitor that is waking up, or changing its input, may not
 * answer when the graphics driver asks for its EDID, and the driver then has it in 1024x768, which a wide display
 * stretches. Nothing asks it again before Kodi. Such a display (unsure()) is asked again by the service while it holds
 * the pictures, at longer and longer intervals and for ASK_MS at most, and once it answers it gets its own mode, with the
 * picture drawn for it, in one commit that is about that display alone (output_told()). Until then its picture is drawn
 * for a wide display. Where the driver does not take the mode, it stays as it was.
 *
 *   hades-picture serve                              the service (hades-picture.service, through its socket)
 *   hades-picture show <fit|stretch> <boot|kodi> <picture>   asks the service to show a picture
 *   hades-picture show scene <boot|kodi>             asks the service to show the scene that is on the standard input
 *   hades-picture release                            Kodi starts: the service lets go of the displays (once a picture
 *                                                    that it is drawing is shown: BUSY_FLAG)
 *   hades-picture stop                               the service gives the displays back to the console
 *   hades-picture fb <fit|stretch> <picture>         draws into the console's frame buffer (fb0) and shows it
 *   hades-picture fb scene                           the same, with the scene that is on the standard input
 *   hades-picture fb black                           the same, black
 *   hades-picture init <fit|stretch> <picture>       the init of the initramfs: the picture of the start, as "show",
 *                                                    without the service (see init_mode())
 *   hades-picture init scene                         the same, with the scene that is on the standard input
 *   hades-picture screen <folder>                    a screen that moves (a progress), for a script: see screen_mode()
 *   hades-picture screen -                           the same, for a program that asks something: its scenes come
 *                                                    through the standard input
 *   hades-picture text                               the console shows its text again (what "screen" does at its end)
 *   hades-picture menu <language> <theme> <folder> [<systems>]   what the boot menu says, in pictures for GRUB (menu.h)
 *
 * A scene is the title, the lines, the cards and the progress of a screen, in the lines of text that screens.h
 * describes, drawn at the size of each display with the typefaces and the texts of KIT.
 *
 * <picture> names files without their ending (picture.h, picture_choose()). "fit" keeps the proportions of the
 * picture, "stretch" makes it as large as the screen (a picture of the user: oemsplash). "boot" is the picture of the
 * start, or a scene over it, which is not drawn once Kodi was started ("release" leaves /run/hades-picture.kodi);
 * "kodi", a notice of the start of Kodi. Each command prints one line that starts with "ok", "none" (no display is on:
 * status 3) or "no" (status 1; 2 where the service did not answer).
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <linux/fb.h>
#include <linux/kd.h>

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include "menu.h"
#include "picture.h"
#include "screens.h"

#define SOCK_PATH "/run/hades-picture.sock"
#define HELD_FLAG "/run/hades-picture.held"
#define KODI_FLAG "/run/hades-picture.kodi"
#define BUSY_FLAG "/run/hades-picture.busy" /* a picture is being drawn: dispatch() */
#define BOOT_FB_LOCK "/run/hades-picture.boot-fb" /* direct fb0 writes by boot-picture */
#define INIT_FILE "/run/hades-picture.init"
#define INIT_WAIT_MS 120000
#define MAX_CARDS 8
#define MAX_OUT 16
#define LINE_MAX_LEN 1024
#define REPLY_LEN 4096
#define SCENE_LEN 24576 /* the longest scene */
#define ASK_MS 45000 /* for how long a display that has not said what it is is asked again */
#define ASK_FIRST_MS 400
#define ASK_MOST_MS 5000
#ifndef KIT
#define KIT "/usr/share/hades-picture"
#endif

enum { P_FB_ID, P_CRTC_ID, P_SRC_X, P_SRC_Y, P_SRC_W, P_SRC_H, P_CRTC_X, P_CRTC_Y, P_CRTC_W, P_CRTC_H, P_N };
static const char *const plane_prop_names[P_N] = { "FB_ID",  "CRTC_ID", "SRC_X",  "SRC_Y",  "SRC_W",
						   "SRC_H",  "CRTC_X",  "CRTC_Y", "CRTC_W", "CRTC_H" };

/* a scene as it is drawn for one display: kept while its progress moves (screen_mode()) */
struct view {
	struct canvas c;
	struct scene sc;
	struct moving m;
};

struct buffer {
	uint32_t fb, handle, pitch;
	void *map;
	uint64_t size;
	struct view *view;
};

/* what is drawn on the displays: a picture (picture.h), a scene (screens.h: its lines), or black */
struct job {
	enum picture_mode mode;
	const char *prefix, *scene;
};

/* a display that is on: a CRTC with its mode, and the primary plane that shows on it */
struct output {
	uint32_t crtc, plane;
	uint32_t prop[P_N];
	uint64_t saved[P_N]; /* the plane as it was before this program put a picture on it */
	int w, h;
	char name[40];
	char full[64]; /* with its card, as /sys/class/drm names it (card0-HDMI-A-1): what a scene names a display by */
	struct buffer buf; /* the picture of this program on it (fb 0: none) */
	uint32_t connector;
	int unsure; /* it has not said what it is (unsure()) */
	uint32_t mode_was; /* the mode that it was in (a blob), where this program gave it another; 0: it did not */
};

struct card {
	char node[24];
	int fd;
	int master;
	int n;
	struct output out[MAX_OUT];
};

/* the devices whose displays show pictures of this program */
static struct card cards[MAX_CARDS];
static int ncards;
static int released;
static char reply[REPLY_LEN];

/* the service alone asks the displays again: when it does the next time (0: not any more) and until when, and what it is
 * showing, to draw it again */
static int asks;
static long long ask_at, ask_until, ask_step;
static struct {
	struct job job;
	char text[SCENE_LEN];
} showing;

static void logline(const char *fmt, ...)
{
	char line[2048];
	va_list ap;
	int n;

	n = snprintf(line, sizeof(line), "hades-picture: ");
	va_start(ap, fmt);
	vsnprintf(line + n, sizeof(line) - (size_t)n - 1, fmt, ap);
	va_end(ap);
	n = (int)strlen(line);
	line[n++] = '\n';
	if (write(2, line, (size_t)n) < 0)
		return;
}

static void say(const char *fmt, ...)
{
	size_t used = strlen(reply);
	va_list ap;

	if (used >= sizeof(reply) - 1)
		return;
	va_start(ap, fmt);
	vsnprintf(reply + used, sizeof(reply) - used, fmt, ap);
	va_end(ap);
}

static long long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void touch(const char *path)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);

	if (fd >= 0)
		close(fd);
}

/* ---------------------------------------------------------------- scenes */

static struct studio studio;

/* the typefaces and the texts, opened when the first scene is drawn. 0, or -1 with why in err */
static int studio_ready(char *err, size_t errlen)
{
	return studio.type ? 0 : studio_open(&studio, KIT, err, errlen);
}

static void view_free(struct view *v)
{
	if (!v)
		return;
	moving_free(&v->m);
	canvas_free(&v->c);
	free(v);
}

/* The scene of the display name, drawn at w by h. NULL, with why in err. */
static struct view *view_make(const char *scene, const char *name, int w, int h, char *err, size_t errlen)
{
	static double count, began;
	static enum how how;
	struct view *v = calloc(1, sizeof(*v));

	if (!v || canvas_make(&v->c, w, h, 0xff000000)) {
		snprintf(err, errlen, "no memory");
		view_free(v);
		return NULL;
	}
	if (studio_ready(err, errlen) || scene_read(&studio, scene, name, &v->sc, err, errlen) ||
	    scene_draw(&studio, &v->sc, &v->c, &v->m, err, errlen)) {
		view_free(v);
		return NULL;
	}
	/* (the same count, or the same turning light, on a screen that is drawn again goes on from where it was) */
	if (v->sc.how == how && v->sc.count == count)
		v->m.began = began;
	scene_move(&studio, &v->sc, &v->c, &v->m, now_ms() / 1000.0);
	how = v->sc.how;
	count = v->sc.count;
	began = v->m.began;
	return v;
}

/* a part of the scene (w 0: all of it) onto a screen, as picture_draw() puts a picture there */
static void view_put(const struct view *v, uint8_t *dst, size_t pitch, uint32_t alpha, int x, int y, int w, int h)
{
	int i, j;

	if (!w) {
		x = y = 0;
		w = v->c.w;
		h = v->c.h;
	}
	for (j = y; j < y + h; j++) {
		const uint32_t *from = v->c.px + (size_t)j * v->c.w;
		uint32_t *to = (uint32_t *)(dst + (size_t)j * pitch);

		for (i = x; i < x + w; i++)
			to[i] = (from[i] & 0xffffff) | alpha;
	}
}

/* ---------------------------------------------------------------- the console's frame buffer */

static void fb_name(char *name, size_t len)
{
	FILE *f = fopen("/sys/class/graphics/fb0/name", "r");

	name[0] = 0;
	if (f) {
		if (fgets(name, (int)len, f))
			name[strcspn(name, "\n")] = 0;
		fclose(f);
	}
}

/* fb0, mapped */
struct frame {
	int fd;
	struct fb_var_screeninfo var;
	struct fb_fix_screeninfo fix;
	char name[64];
	uint8_t *map, *base; /* base: the first pixel that is shown */
	uint32_t alpha;
};

static void frame_close(struct frame *f)
{
	if (f->map)
		munmap(f->map, f->fix.smem_len);
	if (f->fd >= 0)
		close(f->fd);
	memset(f, 0, sizeof(*f));
	f->fd = -1;
}

static int frame_open(struct frame *f, char *msg, size_t len)
{
	struct fb_var_screeninfo *var = &f->var;
	size_t need;

	memset(f, 0, sizeof(*f));
	fb_name(f->name, sizeof(f->name));
	f->fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (f->fd < 0) {
		snprintf(msg, len, "no fb0: %s", strerror(errno));
		return -1;
	}
	if (ioctl(f->fd, FBIOGET_VSCREENINFO, var) || ioctl(f->fd, FBIOGET_FSCREENINFO, &f->fix)) {
		snprintf(msg, len, "no fb0 (%s): %s", f->name, strerror(errno));
		goto fail;
	}
	if (var->bits_per_pixel != 32 || var->red.offset != 16 || var->red.length != 8 || var->green.offset != 8 ||
	    var->green.length != 8 || var->blue.offset != 0 || var->blue.length != 8 || var->xres < 1 || var->yres < 1 ||
	    var->xres > PICTURE_MAX || var->yres > PICTURE_MAX) {
		snprintf(msg, len, "no fb0 (%s): %ux%u at %u bits is not a frame buffer of 32-bit RGB", f->name, var->xres,
			 var->yres, var->bits_per_pixel);
		goto fail;
	}
	if (var->transp.length == 8 && var->transp.offset == 24)
		f->alpha = 0xffu << 24;
	need = ((size_t)var->yoffset + var->yres) * f->fix.line_length;
	if (f->fix.line_length < var->xres * 4 || need > f->fix.smem_len || (size_t)var->xoffset * 4 >= f->fix.line_length) {
		snprintf(msg, len, "no fb0 (%s): its memory does not hold %ux%u", f->name, var->xres, var->yres);
		goto fail;
	}
	f->map = mmap(NULL, f->fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd, 0);
	if (f->map == MAP_FAILED) {
		f->map = NULL;
		snprintf(msg, len, "nothing drawn on fb0 (%s): %s", f->name, strerror(errno));
		goto fail;
	}
	f->base = f->map + (size_t)var->yoffset * f->fix.line_length + (size_t)var->xoffset * 4;
	return 0;
fail:
	frame_close(f);
	return -1;
}

/* Draws into fb0 at its visible size, or makes all of it black (job NULL), and with pan pans to where it is, which
 * makes the driver of a DRM device show it (plymouth-lite-9001 says why); refused while a program owns the display,
 * and by a frame buffer that is the screen itself (efifb), which shows it as it is. keep, where it is not NULL, is given
 * the scene that was drawn. 0, or -1; what was done in msg. */
static int fb_draw(const struct job *job, int pan, struct view **keep, char *msg, size_t len)
{
	struct picture p = { 0 };
	struct view *v = NULL;
	struct frame f;
	char what[256] = "black", err[600];
	int y, x, w, h;

	if (frame_open(&f, msg, len))
		return -1;
	w = (int)f.var.xres;
	h = (int)f.var.yres;
	if (job && job->scene) {
		v = view_make(job->scene, NULL, w, h, err, sizeof(err));
		snprintf(what, sizeof(what), "a scene");
	}
	if (job && (job->scene ? !v : picture_make(job->prefix, h, &p, what, sizeof(what), err, sizeof(err)))) {
		snprintf(msg, len, "nothing drawn on fb0 (%s): %s", f.name, err);
		frame_close(&f);
		return -1;
	}
	if (!job) {
		/* (all of it: a display larger than the visible part shows more of it from its upper left corner) */
		for (y = 0; y < (int)(f.fix.smem_len / f.fix.line_length); y++)
			for (x = 0; x < (int)(f.fix.line_length / 4); x++)
				((uint32_t *)(f.map + (size_t)y * f.fix.line_length))[x] = f.alpha;
	} else if (v) {
		view_put(v, f.base, f.fix.line_length, f.alpha, 0, 0, 0, 0);
	} else {
		picture_draw(&p, job->mode, f.base, w, h, f.fix.line_length, f.alpha);
	}
	picture_free(&p);
	if (keep)
		*keep = v;
	else
		view_free(v);
	if (!pan)
		snprintf(msg, len, "fb0 (%s, %dx%d): %s", f.name, w, h, what);
	else if (ioctl(f.fd, FBIOPAN_DISPLAY, &f.var))
		snprintf(msg, len, "fb0 (%s, %dx%d): %s; it was not panned: %s", f.name, w, h, what, strerror(errno));
	else
		snprintf(msg, len, "fb0 (%s, %dx%d): %s; it is shown", f.name, w, h, what);
	frame_close(&f);
	return 0;
}

/* ---------------------------------------------------------------- the displays of a DRM device */

static int object_prop(int fd, uint32_t obj, uint32_t type, const char *name, uint32_t *id, uint64_t *value)
{
	drmModeObjectPropertiesPtr p = drmModeObjectGetProperties(fd, obj, type);
	int found = -1;
	uint32_t i;

	if (!p)
		return -1;
	for (i = 0; i < p->count_props && found; i++) {
		drmModePropertyPtr q = drmModeGetProperty(fd, p->props[i]);

		if (!q)
			continue;
		if (!strcmp(q->name, name)) {
			if (id)
				*id = q->prop_id;
			if (value)
				*value = p->prop_values[i];
			found = 0;
		}
		drmModeFreeProperty(q);
	}
	drmModeFreeObjectProperties(p);
	return found;
}

static int plane_props(int fd, uint32_t plane, uint32_t *ids, uint64_t *values)
{
	int k;

	for (k = 0; k < P_N; k++)
		if (object_prop(fd, plane, DRM_MODE_OBJECT_PLANE, plane_prop_names[k], &ids[k], &values[k]))
			return -1;
	return 0;
}

/* Whether the display on a digital connector has not said what it is: it has no EDID, and it is in a mode of 4:3 that a
 * driver takes when it knows nothing of a display (1024x768 or smaller). */
static int unsure(int fd, const drmModeConnector *c, int w, int h)
{
	uint64_t edid = 1;

	if (c->connector_type != DRM_MODE_CONNECTOR_HDMIA && c->connector_type != DRM_MODE_CONNECTOR_HDMIB &&
	    c->connector_type != DRM_MODE_CONNECTOR_DisplayPort && c->connector_type != DRM_MODE_CONNECTOR_DVID)
		return 0;
	return c->connection == DRM_MODE_CONNECTED && w * 3 == h * 4 && w <= 1024 &&
	       !object_prop(fd, c->connector_id, DRM_MODE_OBJECT_CONNECTOR, "EDID", NULL, &edid) && !edid;
}

/* the connector that the CRTC of the output drives, with its name as the kernel has it (HDMI-A-1), without asking the
 * display again */
static void output_connector(int fd, drmModeResPtr res, struct output *o)
{
	int i;

	snprintf(o->name, sizeof(o->name), "CRTC %u", o->crtc);
	for (i = 0; i < res->count_connectors; i++) {
		drmModeConnectorPtr c = drmModeGetConnectorCurrent(fd, res->connectors[i]);
		drmModeEncoderPtr e;

		if (!c)
			continue;
		e = c->encoder_id ? drmModeGetEncoder(fd, c->encoder_id) : NULL;
		if (e && e->crtc_id == o->crtc) {
			const char *type = drmModeGetConnectorTypeName(c->connector_type);

			snprintf(o->name, sizeof(o->name), "%s-%u", type ? type : "Unknown", c->connector_type_id);
			o->connector = c->connector_id;
			o->unsure = asks && unsure(fd, c, o->w, o->h);
		}
		drmModeFreeEncoder(e);
		drmModeFreeConnector(c);
	}
}

static int takes_xrgb(int fd, uint32_t plane)
{
	drmModePlanePtr p = drmModeGetPlane(fd, plane);
	uint32_t i;
	int ok = 0;

	if (!p)
		return 0;
	for (i = 0; i < p->count_formats; i++)
		if (p->formats[i] == DRM_FORMAT_XRGB8888)
			ok = 1;
	drmModeFreePlane(p);
	return ok;
}

/* The displays of a device that are on: an active CRTC with a mode, and its primary plane, which takes XRGB8888. */
static int outputs_of(int fd, struct output *o, int max)
{
	drmModeResPtr res = drmModeGetResources(fd);
	drmModePlaneResPtr pres = drmModeGetPlaneResources(fd);
	int n = 0, c;
	uint32_t i;

	if (!res || !pres) {
		drmModeFreeResources(res);
		drmModeFreePlaneResources(pres);
		return 0;
	}
	for (c = 0; c < res->count_crtcs && n < max; c++) {
		struct output *x = &o[n];
		uint64_t active = 0;
		drmModeCrtcPtr cr;

		if (object_prop(fd, res->crtcs[c], DRM_MODE_OBJECT_CRTC, "ACTIVE", NULL, &active) || !active)
			continue;
		cr = drmModeGetCrtc(fd, res->crtcs[c]);
		if (!cr)
			continue;
		memset(x, 0, sizeof(*x));
		x->crtc = cr->crtc_id;
		x->w = cr->mode_valid ? cr->mode.hdisplay : 0;
		x->h = cr->mode_valid ? cr->mode.vdisplay : 0;
		drmModeFreeCrtc(cr);
		if (x->w < 1 || x->h < 1 || x->w > PICTURE_MAX || x->h > PICTURE_MAX)
			continue;
		for (i = 0; i < pres->count_planes && !x->plane; i++) {
			uint64_t type = 0, on = 0;

			if (object_prop(fd, pres->planes[i], DRM_MODE_OBJECT_PLANE, "type", NULL, &type) ||
			    type != DRM_PLANE_TYPE_PRIMARY)
				continue;
			if (object_prop(fd, pres->planes[i], DRM_MODE_OBJECT_PLANE, "CRTC_ID", NULL, &on) ||
			    on != x->crtc)
				continue;
			if (takes_xrgb(fd, pres->planes[i]) && !plane_props(fd, pres->planes[i], x->prop, x->saved))
				x->plane = pres->planes[i];
		}
		if (!x->plane)
			continue;
		output_connector(fd, res, x);
		n++;
	}
	drmModeFreeResources(res);
	drmModeFreePlaneResources(pres);
	return n;
}

static void buffer_free(int fd, struct buffer *b)
{
	if (b->fb)
		drmModeRmFB(fd, b->fb);
	if (b->map)
		munmap(b->map, b->size);
	if (b->handle) {
		struct drm_mode_destroy_dumb d = { .handle = b->handle };

		drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
	}
	view_free(b->view);
	memset(b, 0, sizeof(*b));
}

static int buffer_make(int fd, int w, int h, struct buffer *b)
{
	struct drm_mode_create_dumb cr = { .width = (uint32_t)w, .height = (uint32_t)h, .bpp = 32 };
	struct drm_mode_map_dumb mp = { 0 };
	uint32_t handles[4] = { 0 }, pitches[4] = { 0 }, offsets[4] = { 0 };

	memset(b, 0, sizeof(*b));
	if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &cr))
		return -1;
	b->handle = cr.handle;
	b->size = cr.size;
	b->pitch = cr.pitch;
	mp.handle = cr.handle;
	if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mp))
		goto fail;
	b->map = mmap(NULL, cr.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)mp.offset);
	if (b->map == MAP_FAILED) {
		b->map = NULL;
		goto fail;
	}
	handles[0] = cr.handle;
	pitches[0] = cr.pitch;
	if (drmModeAddFB2(fd, (uint32_t)w, (uint32_t)h, DRM_FORMAT_XRGB8888, handles, pitches, offsets, &b->fb, 0))
		goto fail;
	return 0;
fail:
	buffer_free(fd, b);
	return -1;
}

static int held_count(void)
{
	int i, n = 0;

	for (i = 0; i < ncards; i++)
		n += cards[i].n;
	return n;
}

/* (not in the process that holds the pictures of the init: the flag is the service's) */
static int no_flag;

static void held_flag(void)
{
	if (no_flag)
		return;
	if (held_count())
		touch(HELD_FLAG);
	else
		unlink(HELD_FLAG);
}

static struct card *card_find(const char *node)
{
	int i;

	for (i = 0; i < ncards; i++)
		if (!strcmp(cards[i].node, node))
			return &cards[i];
	return NULL;
}

/* closes a device that this program holds: its last close gives the displays back to the console (drm_lastclose()) */
static void card_drop(struct card *c)
{
	int i;

	for (i = 0; i < c->n; i++)
		buffer_free(c->fd, &c->out[i].buf);
	close(c->fd);
	*c = cards[--ncards];
	held_flag();
}

static int card_caps(int fd)
{
	return drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
}

/* the DRM master of the device: what a device opened when none had it is; else asked for during 2 s, while another
 * program lets go of it (never taken from one: the kernel gives it only where no one has it) */
static int card_master(struct card *c)
{
	int i;

	for (i = 0; !c->master && i < 20; i++) {
		if (drmIsMaster(c->fd) || drmSetMaster(c->fd) == 0)
			c->master = 1;
		else
			usleep(100000);
	}
	return c->master ? 0 : -1;
}

static void plane_set(drmModeAtomicReqPtr req, const struct output *o, const uint64_t *v)
{
	int k;

	for (k = 0; k < P_N; k++)
		drmModeAtomicAddProperty(req, o->plane, o->prop[k], v[k]);
}

/* every plane of the device as it was before this program, without a change of mode, but for a display that this
 * program gave another one: that is as it was too; 0 where it was done */
static int card_restore(struct card *c)
{
	drmModeAtomicReqPtr req;
	uint32_t mode, flags = 0;
	int i, r;

	if (!c->master && drmSetMaster(c->fd) == 0)
		c->master = 1;
	if (!c->master)
		return -1;
	req = drmModeAtomicAlloc();
	if (!req)
		return -1;
	for (i = 0; i < c->n; i++) {
		uint64_t v[P_N];

		memcpy(v, c->out[i].saved, sizeof(v));
		if (!v[P_FB_ID])
			v[P_CRTC_ID] = 0;
		plane_set(req, &c->out[i], v);
		if (c->out[i].mode_was && !object_prop(c->fd, c->out[i].crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", &mode, NULL)) {
			drmModeAtomicAddProperty(req, c->out[i].crtc, mode, c->out[i].mode_was);
			flags = DRM_MODE_ATOMIC_ALLOW_MODESET;
		}
	}
	r = drmModeAtomicCommit(c->fd, req, flags | DRM_MODE_ATOMIC_TEST_ONLY, NULL);
	if (!r)
		r = drmModeAtomicCommit(c->fd, req, flags, NULL);
	drmModeAtomicFree(req);
	return r;
}

/* "stop": every display back to what it showed before, and the devices closed */
static void stop_all(const char *why)
{
	while (ncards) {
		struct card *c = &cards[0];
		int n = c->n;

		if (card_restore(c))
			logline("%s: %s: the planes could not be put back as they were (%s): the kernel takes the pictures "
				"away with the device", why, c->node, strerror(errno));
		else
			logline("%s: %s: %d display(s) given back to the console", why, c->node, n);
		card_drop(c);
	}
	released = 0;
	ask_at = ask_until = 0;
	held_flag();
}

/* after "release": a picture that Kodi (or anything else) has put its own in place of is freed; a device that shows
 * none of them any more is closed */
static void check_released(void)
{
	int i, j;

	for (i = 0; i < ncards; i++) {
		struct card *c = &cards[i];

		for (j = 0; j < c->n; j++) {
			uint64_t fb = 0;

			if (!object_prop(c->fd, c->out[j].plane, DRM_MODE_OBJECT_PLANE, "FB_ID", NULL, &fb) &&
			    fb == c->out[j].buf.fb)
				continue;
			logline("%s %s: its picture is replaced: freed", c->node, c->out[j].name);
			buffer_free(c->fd, &c->out[j].buf);
			c->out[j] = c->out[--c->n];
			j--;
		}
		if (!c->n) {
			logline("%s: shows nothing of this program any more: closed", c->node);
			card_drop(c);
			i--;
		}
	}
}

/* ---------------------------------------------------------------- show */

struct found {
	char node[24];
	int fd;
	int mine; /* opened for this show */
	int n;
	struct output out[MAX_OUT];
};

struct made {
	int sh;
	int ok;
	struct picture p;
	char what[256];
	char err[600];
};

static const struct picture *made_for(struct made *m, int *nm, int sh, const char *prefix, const char **what)
{
	int i;

	for (i = 0; i < *nm; i++)
		if (m[i].sh == sh)
			break;
	if (i == *nm) {
		if (*nm >= MAX_OUT) {
			*what = "too many sizes of display";
			return NULL;
		}
		m[i].sh = sh;
		m[i].ok = !picture_make(prefix, sh, &m[i].p, m[i].what, sizeof(m[i].what), m[i].err, sizeof(m[i].err));
		(*nm)++;
	}
	*what = m[i].ok ? m[i].what : m[i].err;
	return m[i].ok ? &m[i].p : NULL;
}

/* What was drawn w wide, onto a display that has fewer pixels in its width and stretches them over as wide a screen: each
 * pixel is the mean of what it covers. */
static void narrow(const uint32_t *px, int w, int h, uint8_t *dst, int dw, size_t pitch)
{
	int x, y, i, k;

	for (y = 0; y < h; y++, px += w)
		for (x = 0; x < dw; x++) {
			long from = (long)x * w, to = from + w, sum[3] = { 0 };

			for (i = (int)(from / dw); (long)i * dw < to; i++) {
				long a = (long)i * dw > from ? (long)i * dw : from;
				long b = (long)(i + 1) * dw < to ? (long)(i + 1) * dw : to;

				for (k = 0; k < 3; k++)
					sum[k] += (px[i] >> (8 * k) & 255) * (b - a);
			}
			((uint32_t *)(dst + (size_t)y * pitch))[x] =
				(uint32_t)((sum[2] + w / 2) / w << 16 | (sum[1] + w / 2) / w << 8 | (sum[0] + w / 2) / w);
		}
}

/* The job drawn for one display, in a buffer of its size, with keep (screen_mode()) the scene as well. 0, or -1; what it
 * is, or why not, in what. A display that has not said what it is gets what a display of 16:9 would have: nearly all the
 * ones with HDMI or DisplayPort are wide, and stretch a mode of 4:3. */
static int output_draw(int fd, const struct job *job, const struct output *o, struct made *m, int *nm, int keep,
		       struct buffer *b, char *what, size_t len)
{
	int w = o->unsure ? o->h * 16 / 9 : o->w;
	const struct picture *p = NULL;
	struct view *view = NULL;
	struct canvas c = { 0 };
	const char *said = "a scene";
	char err[600];

	if (!job->scene) {
		p = made_for(m, nm, o->h, job->prefix, &said);
	} else {
		view = view_make(job->scene, o->full, w, o->h, err, sizeof(err));
		said = view ? said : err;
	}
	snprintf(what, len, "%s", said);
	if (!p && !view)
		return -1;
	if ((p && w != o->w && canvas_make(&c, w, o->h, 0)) || buffer_make(fd, o->w, o->h, b)) {
		snprintf(what, len, "no buffer: %s", strerror(errno));
		canvas_free(&c);
		view_free(view);
		return -1;
	}
	if (w != o->w) {
		if (p)
			picture_draw(p, job->mode, (uint8_t *)c.px, w, o->h, (size_t)w * 4, 0);
		narrow(p ? c.px : view->c.px, w, o->h, b->map, o->w, b->pitch);
	} else if (view) {
		view_put(view, b->map, b->pitch, 0, 0, 0, 0, 0);
	} else {
		picture_draw(p, job->mode, b->map, o->w, o->h, b->pitch, 0);
	}
	canvas_free(&c);
	/* (kept only where its progress is going to move) */
	if (keep)
		b->view = view;
	else
		view_free(view);
	return 0;
}

/* the plane of the output shows that buffer over all of its screen */
static void output_put(drmModeAtomicReqPtr req, const struct output *o, const struct buffer *b)
{
	uint64_t v[P_N] = { [P_FB_ID] = b->fb, [P_CRTC_ID] = o->crtc, [P_SRC_W] = (uint64_t)o->w << 16,
			    [P_SRC_H] = (uint64_t)o->h << 16, [P_CRTC_W] = (uint64_t)o->w, [P_CRTC_H] = (uint64_t)o->h };

	plane_set(req, o, v);
}

/* does fb0 belong to the device at node? (the same device in sysfs) */
static int fb0_on(const char *node)
{
	char a[PATH_MAX], b[PATH_MAX], path[64];

	snprintf(path, sizeof(path), "/sys/class/drm/%s/device", strrchr(node, '/') + 1);
	return realpath("/sys/class/graphics/fb0/device", a) && realpath(path, b) && !strcmp(a, b);
}

static int fb0_visible(int *w, int *h)
{
	struct fb_var_screeninfo var;
	char name[64];
	size_t l;
	int fd, r;

	fb_name(name, sizeof(name));
	l = strlen(name);
	if (l < 5 || strcmp(name + l - 5, "drmfb"))
		return -1;
	fd = open("/dev/fb0", O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	r = ioctl(fd, FBIOGET_VSCREENINFO, &var);
	close(fd);
	if (r)
		return -1;
	*w = (int)var.xres;
	*h = (int)var.yres;
	return 0;
}

/* The pictures that the init showed (init_mode()) are held by a process of its own until something puts its own in their
 * place: INIT_FILE names it and, for each display, the plane as it was before the init drew on it. A display that
 * shows such a picture now keeps what it showed before that for "stop", not the picture of the init. */
static void init_saved(const char *node, struct output *o, int n)
{
	FILE *f = fopen(INIT_FILE, "r");
	char line[512], dev[32];
	unsigned crtc, plane, fb;
	uint64_t v[P_N];
	int i, k;

	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		if (sscanf(line, "%31s %u %u %u %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu", dev, &crtc, &plane, &fb, &v[0], &v[1],
			   &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]) != 14 || strcmp(dev, node))
			continue;
		for (i = 0; i < n; i++)
			if (o[i].crtc == crtc && o[i].plane == plane && o[i].saved[P_FB_ID] == fb) {
				for (k = 0; k < P_N; k++)
					o[i].saved[k] = v[k];
				logline("%s %s: shows the picture of the init, which it takes over", node, o[i].name);
			}
	}
	fclose(f);
}

static int let_go(void);

/* Draws job on every display that is on. boot: the picture of the start, or a scene over it, which is not drawn once
 * Kodi was started. fbkeep: the scene that was drawn into the console's frame buffer, where it went there. */
static int show(const struct job *job, int boot, struct view **fbkeep)
{
	static struct found f[MAX_CARDS];
	static struct made m[MAX_OUT];
	int nf = 0, nm = 0, i, j, total = 0, unsures = 0, fbw = 0, fbh = 0, fbpath, failed = 0, code = 0;
	char node[24], msg[1024], desc[REPLY_LEN] = "";
	size_t used;

	if (boot && access(KODI_FLAG, F_OK) == 0) {
		say("no Kodi was started: the picture of the start is not drawn again");
		return 1;
	}
	/* Kodi has gone (it stopped before it had taken every display): the display that it had is off now, and comes on
	 * again only with the console (drm_lastclose()), so everything goes back to it first */
	if (released && held_count())
		stop_all("a picture is asked for after Kodi");

	/* the displays that are on, on every device */
	for (i = 0; i < 16 && nf < MAX_CARDS; i++) {
		struct card *held;
		struct found *x = &f[nf];
		int k;

		snprintf(node, sizeof(node), "/dev/dri/card%d", i);
		if (access(node, F_OK))
			continue;
		memset(x, 0, sizeof(*x));
		snprintf(x->node, sizeof(x->node), "%s", node);
		held = card_find(node);
		x->fd = held ? held->fd : open(node, O_RDWR | O_CLOEXEC);
		x->mine = !held;
		if (x->fd < 0)
			continue;
		if (card_caps(x->fd)) {
			logline("%s: no atomic mode setting: its displays are left as they are", node);
			if (x->mine)
				close(x->fd);
			continue;
		}
		x->n = outputs_of(x->fd, x->out, MAX_OUT);
		for (k = 0; k < x->n; k++) {
			snprintf(x->out[k].full, sizeof(x->out[k].full), "card%d-%s", i, x->out[k].name);
			/* (one that answered another program since the picture of before has not got its mode yet) */
			for (j = 0; held && j < held->n; j++)
				if (held->out[j].crtc == x->out[k].crtc && held->out[j].w == x->out[k].w)
					x->out[k].unsure |= held->out[j].unsure;
			unsures += x->out[k].unsure;
		}
		if (!held)
			init_saved(node, x->out, x->n);
		total += x->n;
		nf++;
	}

	if (!total) {
		say("none no display is on");
		code = 3;
		goto out;
	}

	/* every display that is on shows the console's frame buffer at its full size: drawn there, nothing held (not a
	 * scene that says something else on one of them). Not where a display is going to be asked again what it is: the
	 * kernel lets only the DRM master do that, and there its picture is of its own from the start */
	fbpath = !held_count() && !unsures && !fb0_visible(&fbw, &fbh) && !(total > 1 && job->scene && strstr(job->scene, "\non\t"));
	for (i = 0; i < nf && fbpath; i++)
		for (j = 0; j < f[i].n; j++)
			if (!fb0_on(f[i].node) || f[i].out[j].w != fbw || f[i].out[j].h != fbh)
				fbpath = 0;
	if (fbpath) {
		for (i = 0; i < nf; i++)
			if (f[i].mine)
				close(f[i].fd);
		nf = 0;
		if (fb_draw(job, 1, fbkeep, msg, sizeof(msg))) {
			say("no %s", msg);
			return 1;
		}
		say("ok fb %d display(s) of %dx%d show the console's frame buffer: %s", total, fbw, fbh, msg);
		return 0;
	}

	/* a picture of its own size on each display, device by device */
	for (i = 0; i < nf && !failed; i++) {
		struct found *x = &f[i];
		struct buffer nb[MAX_OUT];
		drmModeAtomicReqPtr req;
		struct card *c;
		int r;

		if (!x->n)
			continue;
		c = card_find(x->node);
		if (!c) {
			if (ncards >= MAX_CARDS) {
				failed = 1;
				say("no too many devices");
				break;
			}
			c = &cards[ncards++];
			memset(c, 0, sizeof(*c));
			memcpy(c->node, x->node, sizeof(c->node));
			c->fd = x->fd;
			x->mine = 0;
		}
		if (card_master(c)) {
			failed = 1;
			say("no %s: another program shows on its displays (it has their DRM master)", x->node);
			break;
		}
		memset(nb, 0, sizeof(nb));
		req = drmModeAtomicAlloc();
		for (j = 0; j < x->n && req; j++) {
			struct output *o = &x->out[j];
			char what[600];

			if (output_draw(c->fd, job, o, m, &nm, fbkeep != NULL, &nb[j], what, sizeof(what))) {
				failed = 1;
				say("no %s %s %dx%d: %s", x->node, o->name, o->w, o->h, what);
				break;
			}
			used = strlen(desc);
			snprintf(desc + used, sizeof(desc) - used, "%s%s %dx%d%s: %s", used ? ", " : "", o->name, o->w,
				 o->h, o->unsure ? " (no EDID)" : "", what);
			output_put(req, o, &nb[j]);
		}
		if (!req) {
			failed = 1;
			say("no memory");
		}
		/* no ALLOW_MODESET: a commit that would change a mode is refused, and nothing changes */
		r = failed ? -1 : drmModeAtomicCommit(c->fd, req, DRM_MODE_ATOMIC_TEST_ONLY, NULL);
		if (!r)
			r = drmModeAtomicCommit(c->fd, req, 0, NULL);
		drmModeAtomicFree(req);
		if (r) {
			if (!failed)
				say("no %s: the driver did not take the pictures without a change of mode: %s", x->node,
				    strerror(errno));
			failed = 1;
			for (j = 0; j < x->n; j++)
				buffer_free(c->fd, &nb[j]);
			if (!c->n)
				card_drop(c);
			break;
		}
		/* shown: the pictures of before are off the screen; each display keeps what it showed before this
		 * program first drew on it, for "stop" */
		for (j = 0; j < c->n; j++)
			buffer_free(c->fd, &c->out[j].buf);
		for (j = 0; j < x->n; j++) {
			int k;

			for (k = 0; k < c->n; k++)
				if (c->out[k].crtc == x->out[j].crtc && c->out[k].plane == x->out[j].plane) {
					memcpy(x->out[j].saved, c->out[k].saved, sizeof(x->out[j].saved));
					x->out[j].mode_was = c->out[k].mode_was;
				}
			x->out[j].buf = nb[j];
		}
		memcpy(c->out, x->out, sizeof(c->out));
		c->n = x->n;
	}
	released = 0;
	held_flag();
	if (failed) {
		/* nothing half shown: what is held goes back to the console, and the caller draws where it can */
		stop_all("a picture could not be shown everywhere");
		code = 1;
		goto out;
	}
	say("ok kms %d display(s), each its own picture: %s", held_count(), desc);
	if (unsures) {
		showing.job = *job;
		snprintf(showing.text, sizeof(showing.text), "%s", job->scene ? job->scene : job->prefix);
		*(job->scene ? &showing.job.scene : &showing.job.prefix) = showing.text;
		/* (another picture on the way does not begin the time anew) */
		if (!ask_until) {
			ask_step = ASK_FIRST_MS;
			ask_at = now_ms() + ask_step;
			ask_until = now_ms() + ASK_MS;
		}
	}
	/* the console's frame buffer, which the displays show again when the last program lets go of the device (Kodi
	 * at its end), is made black: a picture in it would sit small in a corner of the larger displays. Not shown now:
	 * the displays show the pictures of this program */
	for (i = 0; i < ncards; i++)
		if (fb0_on(cards[i].node) && !fb_draw(NULL, 0, NULL, msg, sizeof(msg)))
			logline("%s, under the pictures", msg);
	/* The start of Kodi may have come while this picture of the start was being made, after the look at KODI_FLAG
	 * above: its "release" (client()) writes KODI_FLAG and then asks this service only where HELD_FLAG or BUSY_FLAG is
	 * there (HELD_FLAG: held_flag() above writes it once the pictures are shown; BUSY_FLAG: dispatch() writes it before
	 * this picture is begun, so that such a "release" is answered only after it). Before BUSY_FLAG, that "release"
	 * found nothing held and Kodi started while
	 * this kept the DRM master, which Kodi needs: Kodi started on no display, behind the picture of the start (issue 14
	 * of LibreELEC Hades, 2026-11-22: drmAuthMagic() refused, "failed to initialize Atomic DRM"). So KODI_FLAG is
	 * looked at again here, after HELD_FLAG is written, as "release" writes KODI_FLAG before it looks for HELD_FLAG:
	 * of the two, the one that looks last sees what the other wrote. Here, the displays are let go of as "release" does. */
	if (boot && access(KODI_FLAG, F_OK) == 0) {
		int n = let_go();

		say("; Kodi was started meanwhile: let go of, %d picture(s) stay until Kodi shows its own in their place", n);
		logline("Kodi was started while the picture of the start was being shown: %d picture(s) let go of", n);
	}
out:
	for (i = 0; i < nf; i++)
		if (f[i].mine)
			close(f[i].fd);
	for (i = 0; i < nm; i++)
		picture_free(&m[i].p);
	/* (pictures of its own may not be possible where the console's frame buffer is) */
	if (failed && unsures) {
		logline("%s: tried again as if every display had said what it is", reply);
		asks = 0;
		reply[0] = 0;
		return show(job, boot, fbkeep);
	}
	return code;
}

/* ---------------------------------------------------------------- a display that had not said what it is */

/* The mode of its own of a display (which 0), and then 1920x1080 at 60 Hz or the nearest to it that it has; NULL: none. */
static const drmModeModeInfo *own_mode(const drmModeConnector *k, int which)
{
	const drmModeModeInfo *best = NULL;
	int i;

	for (i = 0; i < k->count_modes; i++) {
		const drmModeModeInfo *t = &k->modes[i];

		if (t->flags & (DRM_MODE_FLAG_INTERLACE | DRM_MODE_FLAG_DBLSCAN) || t->hdisplay > PICTURE_MAX ||
		    t->vdisplay > PICTURE_MAX)
			continue;
		if (!which && t->type & DRM_MODE_TYPE_PREFERRED)
			return t;
		if (which && t->hdisplay == 1920 && t->vdisplay == 1080 &&
		    (!best || abs((int)t->vrefresh - 60) < abs((int)best->vrefresh - 60)))
			best = t;
	}
	return best;
}

/* The display of the output has answered (k): it goes to its own mode, and shows what it shows drawn for it. One commit
 * with that display alone, tried first: the others go on as they are, and where the driver does not take it nothing
 * changes. */
static void output_told(struct card *c, struct output *o, const drmModeConnector *k)
{
	drmModeCrtcPtr cr = drmModeGetCrtc(c->fd, o->crtc);
	uint32_t prop = 0;
	char what[600];
	int which, r = -1;

	o->unsure = 0;
	if (!cr || !cr->mode_valid || object_prop(c->fd, o->crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID", &prop, NULL)) {
		drmModeFreeCrtc(cr);
		return;
	}
	for (which = 0; which < 2 && r; which++) {
		const drmModeModeInfo *t = own_mode(k, which);
		drmModeAtomicReqPtr req;
		struct output n = *o;
		struct made m[1];
		uint32_t blob = 0, was = 0, flags = 0;
		int nm = 0;

		if (!t)
			continue;
		memset(m, 0, sizeof(m));
		n.w = t->hdisplay;
		n.h = t->vdisplay;
		memset(&n.buf, 0, sizeof(n.buf));
		if (output_draw(c->fd, &showing.job, &n, m, &nm, 0, &n.buf, what, sizeof(what))) {
			logline("%s %s: %dx%d is not drawn: %s", c->node, o->name, n.w, n.h, what);
			if (nm)
				picture_free(&m[0].p);
			continue;
		}
		if (nm)
			picture_free(&m[0].p);
		req = drmModeAtomicAlloc();
		if (req)
			output_put(req, &n, &n.buf);
		/* (its own mode can be the one that it is in: then only the picture is another) */
		if (req && (t->hdisplay != cr->mode.hdisplay || t->vdisplay != cr->mode.vdisplay)) {
			flags = DRM_MODE_ATOMIC_ALLOW_MODESET;
			if (drmModeCreatePropertyBlob(c->fd, t, sizeof(*t), &blob) ||
			    drmModeCreatePropertyBlob(c->fd, &cr->mode, sizeof(cr->mode), &was)) {
				drmModeAtomicFree(req);
				req = NULL;
			} else {
				drmModeAtomicAddProperty(req, n.crtc, prop, blob);
			}
		}
		r = req ? drmModeAtomicCommit(c->fd, req, flags | DRM_MODE_ATOMIC_TEST_ONLY, NULL) : -1;
		if (!r)
			r = drmModeAtomicCommit(c->fd, req, flags, NULL);
		logline("%s %s: it has said what it is: %dx%d%s%s", c->node, o->name, n.w, n.h,
			flags ? " in the place of 1024x768 or less" : ", as it was", r ? ", which the driver did not take" : "");
		drmModeAtomicFree(req);
		if (blob)
			drmModeDestroyPropertyBlob(c->fd, blob);
		if (r) {
			buffer_free(c->fd, &n.buf);
			if (was)
				drmModeDestroyPropertyBlob(c->fd, was);
			continue;
		}
		if (!n.mode_was)
			n.mode_was = was;
		buffer_free(c->fd, &o->buf);
		*o = n;
	}
	drmModeFreeCrtc(cr);
}

/* Each display that has not said what it is is asked again. That takes some tens of milliseconds, and longer where it does
 * not answer, and other programs wait for the driver meanwhile: the next time is ten times as far away as this one took,
 * and never sooner than ASK_FIRST_MS, half as much more each time, up to ASK_MOST_MS. */
static void ask_again(void)
{
	long long began = now_ms(), took;
	int i, j, left = 0;

	for (i = 0; i < ncards; i++)
		for (j = 0; j < cards[i].n; j++) {
			struct output *o = &cards[i].out[j];
			drmModeConnectorPtr k;
			uint64_t edid = 0;

			if (!o->unsure)
				continue;
			k = drmModeGetConnector(cards[i].fd, o->connector);
			if (k && k->connection == DRM_MODE_CONNECTED && k->count_modes &&
			    !object_prop(cards[i].fd, o->connector, DRM_MODE_OBJECT_CONNECTOR, "EDID", NULL, &edid) && edid)
				output_told(&cards[i], o, k);
			else
				left++;
			drmModeFreeConnector(k);
		}
	took = now_ms() - began;
	ask_step = ask_step * 3 / 2 < ASK_MOST_MS ? ask_step * 3 / 2 : ASK_MOST_MS;
	ask_at = now_ms() + (ask_step > took * 10 ? ask_step : took * 10);
	if (!left || ask_at > ask_until) {
		ask_at = 0;
		if (left)
			logline("%d display(s) did not say what they are: they stay as they are", left);
	}
}

/* ---------------------------------------------------------------- the service */

/* lets go of the DRM master of every device that it holds: its pictures stay on the displays until something shows its
 * own in their place (check_released()). How many pictures stay. */
static int let_go(void)
{
	int i, n = held_count();

	for (i = 0; i < ncards; i++)
		if (cards[i].master) {
			drmDropMaster(cards[i].fd);
			cards[i].master = 0;
		}
	released = n > 0;
	return n;
}

static int release(void)
{
	int n;

	touch(KODI_FLAG);
	n = let_go();
	say("ok released: %d picture(s) stay until Kodi shows its own in their place", n);
	return 0;
}

static int valid_path(const char *s)
{
	return s && (!strncmp(s, "/usr/", 5) || !strncmp(s, "/flash/", 7)) && !strstr(s, "..") && strlen(s) < 400;
}

/* A command: its line, and for "show scene" the scene after it, up to the end of what was sent. */
static int dispatch(char *line)
{
	char *arg[8], *save = NULL, *t, *rest = strchr(line, '\n');
	struct job job = { PICTURE_FIT, NULL, NULL };
	int n = 0;

	if (rest)
		*rest++ = 0;
	for (t = strtok_r(line, " \t\r\n", &save); t && n < 8; t = strtok_r(NULL, " \t\r\n", &save))
		arg[n++] = t;
	if (n == 3 && !strcmp(arg[0], "show") && !strcmp(arg[1], "scene") && rest && *rest)
		job.scene = rest;
	else if (n == 4 && !strcmp(arg[0], "show") && (!strcmp(arg[1], "fit") || !strcmp(arg[1], "stretch")) &&
		 valid_path(arg[3]))
		job.prefix = arg[3];
	if ((job.scene || job.prefix) && (!strcmp(arg[2], "boot") || !strcmp(arg[2], "kodi"))) {
		int r;

		job.mode = !strcmp(arg[1], "stretch") ? PICTURE_STRETCH : PICTURE_FIT;
		/* While a picture is being drawn, this service holds the DRM master of the devices that it opened (from the
		 * open, before the picture is even read, until it lets go of them), and Kodi needs it: Kodi gives up its
		 * displays where it cannot get it ("Failed to authorize drm magic", and Kodi runs on no display). "release"
		 * (client()) writes KODI_FLAG and then looks for this flag; show() looks at KODI_FLAG only after this flag is
		 * written. Of the two, the one that looks last sees what the other wrote: either show() draws no picture of
		 * the start, or "release" is put to this service, which answers it only after this picture, once it has let
		 * go of the displays, so that Kodi starts with the DRM master free. Without it, "release" found nothing held
		 * while a picture of the start was still being drawn, and Kodi could start inside that time (issue 14 of
		 * LibreELEC Hades, 2026-11-22). */
		touch(BUSY_FLAG);
		r = show(&job, !strcmp(arg[2], "boot"), NULL);
		unlink(BUSY_FLAG);
		return r;
	}
	if (n == 1 && !strcmp(arg[0], "release"))
		return release();
	if (n == 1 && !strcmp(arg[0], "stop")) {
		int held = held_count();

		stop_all("asked to stop");
		say("ok stopped: %d display(s) given back to the console", held);
		return 0;
	}
	say("no not a command");
	return 1;
}

static void handle(int cfd)
{
	struct timeval tv = { .tv_sec = 5 };
	static char line[LINE_MAX_LEN + SCENE_LEN];
	char asked[LINE_MAX_LEN];
	size_t used = 0;
	ssize_t r;

	setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	/* (a command of one line is answered at once; a scene ends where its sender ends) */
	while (used < sizeof(line) - 1 && (r = read(cfd, line + used, sizeof(line) - 1 - used)) > 0) {
		used += (size_t)r;
		if (memchr(line, '\n', used) && strncmp(line, "show scene ", 11))
			break;
	}
	line[used] = 0;
	reply[0] = 0;
	snprintf(asked, sizeof(asked), "%.*s", (int)sizeof(asked) - 1, line);
	asked[strcspn(asked, "\n")] = 0;
	if (used < sizeof(line) - 1)
		dispatch(line);
	else
		say("no the scene is too long");
	logline("%s -> %s", asked, reply);
	say("\n");
	if (write(cfd, reply, strlen(reply)) < 0)
		logline("the answer was not sent: %s", strerror(errno));
	close(cfd);
}

static int listen_socket(void)
{
	const char *pid = getenv("LISTEN_PID"), *fds = getenv("LISTEN_FDS");
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	int s;

	if (pid && fds && atol(pid) == (long)getpid() && atoi(fds) >= 1) {
		fcntl(3, F_SETFD, FD_CLOEXEC);
		return 3;
	}
	/* (started by hand: its own socket) */
	s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (s < 0)
		return -1;
	snprintf(a.sun_path, sizeof(a.sun_path), "%s", SOCK_PATH);
	unlink(SOCK_PATH);
	if (bind(s, (struct sockaddr *)&a, sizeof(a)) || chmod(SOCK_PATH, 0600) || listen(s, 4)) {
		close(s);
		return -1;
	}
	return s;
}

static int serve(void)
{
	long long idle_until = now_ms() + 10000;
	sigset_t set;
	int lfd, sfd;

	asks = 1;
	lfd = listen_socket();
	if (lfd < 0) {
		logline("no socket: %s", strerror(errno));
		return 1;
	}
	signal(SIGPIPE, SIG_IGN);
	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGINT);
	sigaddset(&set, SIGHUP);
	sigprocmask(SIG_BLOCK, &set, NULL);
	sfd = signalfd(-1, &set, SFD_CLOEXEC);

	for (;;) {
		struct pollfd p[2] = { { .fd = lfd, .events = POLLIN }, { .fd = sfd, .events = POLLIN } };
		int holding = held_count() > 0, timeout;

		if (holding && !released && ask_at)
			timeout = ask_at > now_ms() ? (int)(ask_at - now_ms()) : 0;
		else if (holding)
			timeout = released ? 200 : -1;
		else
			timeout = idle_until > now_ms() ? (int)(idle_until - now_ms()) : 0;
		if (poll(p, sfd >= 0 ? 2 : 1, timeout) < 0 && errno != EINTR)
			break;
		if (sfd >= 0 && (p[1].revents & POLLIN)) {
			struct signalfd_siginfo si;

			if (read(sfd, &si, sizeof(si)) > 0)
				logline("signal %u", si.ssi_signo);
			stop_all("the service ends");
			return 0;
		}
		if (p[0].revents & POLLIN) {
			int c = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);

			if (c >= 0)
				handle(c);
			/* (a command that leaves nothing held: the service ends a moment later, and the socket starts it
			 * again when it is asked for) */
			idle_until = now_ms() + 1000;
		}
		if (released && held_count())
			check_released();
		/* (who asks this service for something is answered first) */
		if (!(p[0].revents & POLLIN) && held_count() && !released && ask_at && now_ms() >= ask_at)
			ask_again();
		if (!held_count() && now_ms() >= idle_until)
			break;
	}
	stop_all("the service ends");
	return 0;
}

/* ---------------------------------------------------------------- the commands */

/* the process that holds the pictures of the init (init_mode()) is asked to give the displays back and to end */
static void end_init_holder(void)
{
	char line[64], comm[32] = "", path[64];
	FILE *f = fopen(INIT_FILE, "r");
	long pid = 0;

	if (!f)
		return;
	if (fgets(line, sizeof(line), f))
		sscanf(line, "pid %ld", &pid);
	fclose(f);
	snprintf(path, sizeof(path), "/proc/%ld/comm", pid);
	f = pid > 1 ? fopen(path, "r") : NULL;
	if (f) {
		if (fgets(comm, sizeof(comm), f))
			comm[strcspn(comm, "\n")] = 0;
		fclose(f);
	}
	if (!strcmp(comm, "hades-pic-init") && kill((pid_t)pid, SIGTERM) == 0)
		printf("the pictures of the init (process %ld) go back to the console; ", pid);
}

/* The scene on the standard input, up to its end; NULL, with a line that starts with "no" printed, where it is empty
 * or too long. */
static char *scene_in(void)
{
	static char s[SCENE_LEN];
	size_t used = 0;
	ssize_t r;

	while (used < sizeof(s) - 1 && (r = read(0, s + used, sizeof(s) - 1 - used)) > 0)
		used += (size_t)r;
	s[used] = 0;
	if (used && used < sizeof(s) - 1)
		return s;
	puts(used ? "no the scene is too long" : "no scene");
	return NULL;
}

static int put_all(int fd, const char *s)
{
	size_t n = strlen(s);

	while (n) {
		ssize_t r = send(fd, s, n, MSG_NOSIGNAL);

		if (r <= 0)
			return -1;
		s += r;
		n -= (size_t)r;
	}
	return 0;
}

static int client(int argc, char **argv)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	struct timeval tv = { .tv_sec = 30 };
	char line[LINE_MAX_LEN] = "", answer[REPLY_LEN], *scene = NULL;
	size_t used = 0;
	ssize_t r;
	int i, s;

	if (!strcmp(argv[1], "show") && !strcmp(argv[2], "scene") && !(scene = scene_in()))
		return 1;

	if (!strcmp(argv[1], "release")) {
		int fb;

		/* (also where nothing is held: the picture of the start is not drawn once Kodi was started). Where the service
		 * holds pictures, or is drawing one (BUSY_FLAG, dispatch()), it is asked, and answers once it has let go */
		touch(KODI_FLAG);
		/* The fallback of boot-picture writes fb0 directly, even when the service is unavailable.
		 * It checks KODI_FLAG after locking this file. No file yet means no write to wait for. */
		fb = open(BOOT_FB_LOCK, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
		if (fb >= 0) {
			int r;
			do {
				r = flock(fb, LOCK_EX);
			} while (r && errno == EINTR);
			if (r)
				fprintf(stderr, "hades-picture: could not wait for the boot picture: %s\n", strerror(errno));
			close(fb);
		}
		if (access(HELD_FLAG, F_OK) && access(BUSY_FLAG, F_OK)) {
			puts("ok nothing is held: the displays are the console's");
			return 0;
		}
	}
	if (!strcmp(argv[1], "stop")) {
		end_init_holder();
		if (access(HELD_FLAG, F_OK)) {
			puts("ok nothing is held");
			return 0;
		}
	}
	for (i = 1; i < argc; i++) {
		if (strlen(line) + strlen(argv[i]) + 2 >= sizeof(line)) {
			puts("no the command is too long");
			return 1;
		}
		strcat(line, argv[i]);
		strcat(line, i + 1 < argc ? " " : "\n");
	}
	s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	snprintf(a.sun_path, sizeof(a.sun_path), "%s", SOCK_PATH);
	if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof(a))) {
		printf("no the service did not answer: %s\n", strerror(errno));
		if (s >= 0)
			close(s);
		return 2;
	}
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	if (put_all(s, line) || (scene && put_all(s, scene))) {
		printf("no the service did not answer: %s\n", strerror(errno));
		close(s);
		return 2;
	}
	shutdown(s, SHUT_WR);
	while (used < sizeof(answer) - 1 && (r = read(s, answer + used, sizeof(answer) - 1 - used)) > 0)
		used += (size_t)r;
	close(s);
	answer[used] = 0;
	if (!used) {
		puts("no the service did not answer");
		return 2;
	}
	fputs(answer, stdout);
	if (!strncmp(answer, "ok", 2))
		return 0;
	return !strncmp(answer, "none", 4) ? 3 : 1;
}

/* How many displays are connected, on every device (as kodi-display-notice counts them). */
static int connected(void)
{
	DIR *d = opendir("/sys/class/drm");
	struct dirent *e;
	char path[300], st[32];
	int n = 0;
	FILE *f;

	if (!d)
		return 0;
	while ((e = readdir(d))) {
		if (strncmp(e->d_name, "card", 4) || !strchr(e->d_name, '-'))
			continue;
		snprintf(path, sizeof(path), "/sys/class/drm/%s/status", e->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fgets(st, sizeof(st), f) && !strncmp(st, "connected", 9))
			n++;
		fclose(f);
	}
	closedir(d);
	return n;
}

static volatile sig_atomic_t init_end;

static void init_end_signal(int sig)
{
	(void)sig;
	init_end = 1;
}

/* The console's text is drawn (KD_TEXT) or not (KD_GRAPHICS, as under any program that draws). What is written on the
 * console meanwhile is kept by the kernel, and drawn when the text comes back: a screen that fails, or that ends,
 * leaves on the display what a start without screens has there. clear: with nothing on it. */
static void console_mode(int graphics, int clear)
{
	int fd = open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC), is = KD_TEXT;

	if (fd < 0)
		return;
	if (clear && write(fd, "\033[H\033[2J\033[3J", 11) < 0)
		logline("the console was not cleared: %s", strerror(errno));
	if (ioctl(fd, KDGETMODE, &is) || is != (graphics ? KD_GRAPHICS : KD_TEXT))
		if (ioctl(fd, KDSETMODE, graphics ? KD_GRAPHICS : KD_TEXT))
			logline("the mode of the console was not changed: %s", strerror(errno));
	close(fd);
}

/* job on every display, also where none is on yet: the console lights them (drm_lastclose()) */
static int show_lit(const struct job *job, struct view **fbkeep)
{
	char msg[1024];
	int r = show(job, 0, fbkeep);

	if (r != 3)
		return r;
	if (connected() >= 2) {
		fb_draw(NULL, 1, NULL, msg, sizeof(msg));
		logline("no display was on: lit black (%s)", msg);
		reply[0] = 0;
		return show(job, 0, fbkeep);
	}
	reply[0] = 0;
	r = fb_draw(job, 1, fbkeep, msg, sizeof(msg)) ? 1 : 0;
	say("%s %s", r ? "no" : "ok fb", msg);
	return r;
}

/* lets go of the DRM master of every device: the console takes the screen as soon as it has text to show, and the next
 * program that draws takes the pictures over (init_saved()) */
static void leave_masters(void)
{
	int i;

	for (i = 0; i < ncards; i++)
		if (cards[i].master) {
			drmDropMaster(cards[i].fd);
			cards[i].master = 0;
		}
	released = 1;
}

/* which process holds the pictures, and what each display showed before them (init_saved()) */
static void init_file(pid_t pid)
{
	FILE *f = fopen(INIT_FILE, "w");
	int i, j;

	if (!f)
		return;
	fprintf(f, "pid %ld\n", (long)pid);
	for (i = 0; i < ncards; i++)
		for (j = 0; j < cards[i].n; j++) {
			const struct output *o = &cards[i].out[j];

			fprintf(f, "%s %u %u %u %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu\n", cards[i].node, o->crtc, o->plane,
				o->buf.fb, o->saved[0], o->saved[1], o->saved[2], o->saved[3], o->saved[4], o->saved[5],
				o->saved[6], o->saved[7], o->saved[8], o->saved[9]);
		}
	fclose(f);
}

/* Holds the pictures that are on the displays until something puts its own in their place (init_mode() says how); it
 * does not come back. */
static void hold_pictures(void) __attribute__((noreturn));
static void hold_pictures(void)
{
	long long until = now_ms() + INIT_WAIT_MS;
	struct timespec t = { 0, 200000000 };
	int i, n = held_count(), r;

	/* nothing on the console (text there would take the screen) */
	r = open("/dev/null", O_RDWR | O_CLOEXEC);
	if (r >= 0) {
		dup2(r, 0);
		dup2(r, 1);
	}
	setsid();
	prctl(PR_SET_NAME, "hades-pic-init");
	if (chdir("/"))
		_exit(0);
	signal(SIGTERM, init_end_signal);
	signal(SIGINT, init_end_signal);
	signal(SIGHUP, SIG_IGN);
	init_end = 0;
	logline("init: %d picture(s) of the start held until something shows its own in their place", n);
	while (held_count() && !init_end) {
		nanosleep(&t, NULL);
		check_released();
		if (now_ms() >= until && held_count()) {
			/* each device that can be given back is, and closed; the master of one that cannot is let go
			 * of again at once (another program has a display there: wait on) */
			for (i = 0; i < ncards;) {
				if (card_restore(&cards[i]) == 0) {
					logline("init: %s: nothing took its pictures in %d s: its displays go back to the "
						"console", cards[i].node, INIT_WAIT_MS / 1000);
					card_drop(&cards[i]);
					continue;
				}
				if (cards[i].master) {
					drmDropMaster(cards[i].fd);
					cards[i].master = 0;
				}
				i++;
			}
			until = now_ms() + 5000;
		}
	}
	if (init_end && held_count())
		stop_all("init: asked to end");
	else
		while (ncards)
			card_drop(&cards[0]);
	/* (after the start of systemd, its /run is the one of the system: /proc/1/root; the file may be another's by now) */
	{
		const char *path[2] = { INIT_FILE, "/proc/1/root" INIT_FILE };

		for (i = 0; i < 2; i++) {
			FILE *f = fopen(path[i], "r");
			long pid = 0;

			if (!f)
				continue;
			if (fscanf(f, "pid %ld", &pid) == 1 && pid == (long)getpid())
				unlink(path[i]);
			fclose(f);
		}
	}
	logline("init: ends");
	_exit(0);
}

/* The lines of this program into the kernel log, where there is one: what a script reads of it is its answer alone. */
static void log_to_kernel(void)
{
	int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);

	if (fd < 0)
		return;
	dup2(fd, 2);
	close(fd);
}

/* The init draws the picture of the start (packages/sysutils/busybox/scripts/init, load_splash), and what it says over
 * it. As "show" does: into the console's frame buffer where every display shows it at its full size, else each display
 * its own picture (and, where no display is on yet, the console lights them black first). Pictures of its own on the
 * displays are then held by a process of this program that the init leaves behind, without the DRM master, so that the
 * console takes the screen as soon as it has text to show and the service takes them over without a change
 * (init_saved()): it ends as soon as none of its pictures is on a display any more, or when "stop" asks it to (Kodi's
 * end, or a shutdown) after it has put back what each display showed before; or, after 120 s, as soon as it can put
 * that back. */
static int init_mode(const struct job *job)
{
	long long t0 = now_ms();
	pid_t pid;
	int r;

	no_flag = 1;
	log_to_kernel();
	/* (before the picture: a console that has the screen draws its text when it is let to) */
	console_mode(0, 0);
	r = show_lit(job, NULL);
	logline("init: %s after %lld ms", r ? "nothing drawn" : "drawn", now_ms() - t0);
	if (r || !held_count()) {
		puts(reply);
		return r;
	}
	leave_masters();
	fflush(stdout);
	pid = fork();
	if (pid < 0) {
		stop_all("no process to hold the pictures");
		puts("no no process to hold the pictures");
		return 1;
	}
	if (!pid)
		hold_pictures();
	init_file(pid);
	printf("%s; held by process %ld\n", reply, (long)pid);
	return 0;
}

/* ---------------------------------------------------------------- a screen that moves */

/*
 * hades-picture screen <folder>: for a script (packages/sysutils/busybox/scripts/functions, screen_on). It draws
 * <folder>/scene, again each time that another file of that name is put there, and its progress some twenty times a
 * second; <folder>/up is there from its first drawing until its end. It ends when <folder>/end is there, which says how:
 *   text                   the console shows its text again, all of what was written on it meanwhile
 *   next                   another screen follows: what is on the displays stays
 *   start <fit|stretch> <picture>   the start goes on: the picture of the start again, over a console without text
 * hades-picture screen -: the same for a program that asks (hades-ask, hades-confirm): its scenes come through the
 * standard input, each followed by a line "show", and its end as a line "end" and those words; "up" is written on the
 * standard output after the first drawing. Where the input ends without that line, it is "text".
 *
 * The console writes nothing on the displays meanwhile (KD_GRAPHICS), and its text is kept (console_mode()). A process
 * of its own draws, and this one waits for it: where that one ends without having said so, the text comes back.
 *
 * A graphics driver that loads takes the frame buffer of the firmware away and has another (nvidia-drm): the screen is
 * drawn again there. Where there is none for ten seconds, it is given up.
 */
#define FRAME_MS 50
#define GIVE_UP_MS 10000

struct source {
	const char *dir; /* NULL: the standard input */
	struct timespec seen;
	ino_t inode;
	char in[SCENE_LEN];
	size_t used;
	char scene[SCENE_LEN];
	char end[600];
};

/* Something new to draw (1), the end (2: src->end) or nothing yet (0), waiting for at most ms. */
static int source_next(struct source *src, int ms)
{
	char path[300];
	struct stat st;
	FILE *f;
	size_t n;

	if (src->dir) {
		if (ms)
			poll(NULL, 0, ms);
		snprintf(path, sizeof(path), "%s/end", src->dir);
		f = fopen(path, "r");
		if (f) {
			if (!fgets(src->end, sizeof(src->end), f))
				strcpy(src->end, "text");
			src->end[strcspn(src->end, "\n")] = 0;
			fclose(f);
			return 2;
		}
		snprintf(path, sizeof(path), "%s/scene", src->dir);
		if (stat(path, &st) || (st.st_ino == src->inode && st.st_mtim.tv_sec == src->seen.tv_sec &&
					st.st_mtim.tv_nsec == src->seen.tv_nsec))
			return 0;
		f = fopen(path, "r");
		if (!f)
			return 0;
		n = fread(src->scene, 1, sizeof(src->scene) - 1, f);
		fclose(f);
		src->scene[n] = 0;
		src->inode = st.st_ino;
		src->seen = st.st_mtim;
		return 1;
	}
	for (;;) {
		struct pollfd p = { .fd = 0, .events = POLLIN };
		char *line = src->in, *nl;
		ssize_t r;

		/* (whole lines only: "show" ends a scene, "end" the program) */
		src->in[src->used] = 0;
		while ((nl = strchr(line, '\n'))) {
			if (!strncmp(line, "end ", 4)) {
				snprintf(src->end, sizeof(src->end), "%.*s", (int)(nl - line - 4), line + 4);
				return 2;
			}
			if (!strncmp(line, "show\n", 5)) {
				memcpy(src->scene, src->in, (size_t)(line - src->in));
				src->scene[line - src->in] = 0;
				src->used -= (size_t)(nl + 1 - src->in);
				memmove(src->in, nl + 1, src->used);
				return 1;
			}
			line = nl + 1;
		}
		if (poll(&p, 1, ms) <= 0)
			return 0;
		r = src->used < sizeof(src->in) - 1 ? read(0, src->in + src->used, sizeof(src->in) - 1 - src->used) : 0;
		if (r <= 0) {
			strcpy(src->end, "text");
			return 2;
		}
		src->used += (size_t)r;
		ms = 0;
	}
}

/* what there is to draw on: another frame buffer, or another graphics card, is another answer */
static void drawn_on(char *s, size_t len)
{
	char path[PATH_MAX];
	int fb = -1, i;
	size_t n = 0;

	s[0] = 0;
	if (!realpath("/sys/class/graphics/fb0", path))
		path[0] = 0;
	fb_name(s, len);
	n = strlen(s);
	n += (size_t)snprintf(s + n, len - n, " %s", path);
	for (i = 0; i < 16 && n < len; i++) {
		snprintf(path, sizeof(path), "/sys/class/drm/card%d", i);
		if (!access(path, F_OK))
			n += (size_t)snprintf(s + n, len - n, " %d", i);
	}
	fb = open("/dev/fb0", O_RDONLY | O_CLOEXEC);
	if (fb >= 0) {
		struct fb_var_screeninfo var;

		if (n < len && !ioctl(fb, FBIOGET_VSCREENINFO, &var))
			snprintf(s + n, len - n, " %ux%u+%u", var.xres, var.yres, var.yoffset);
		close(fb);
	}
}

/* are two scenes the same but for how far they are? then only their moving part is drawn */
static int same_still(const struct scene *a, const struct scene *b)
{
	static struct scene x, y;

	x = *a;
	y = *b;
	if (x.how == H_NONE || y.how == H_NONE)
		return 0;
	x.how = y.how = H_SPIN;
	x.percent = y.percent = x.count = y.count = x.bytes = y.bytes = 0;
	memset(x.path, 0, sizeof(x.path));
	memset(y.path, 0, sizeof(y.path));
	return !memcmp(&x, &y, sizeof(x));
}

/* the views that are on the displays: those of each display, or the one of the console's frame buffer */
static int views(struct view *fbview, struct view **v, struct output **on, int *fd, int max)
{
	int i, j, n = 0;

	if (fbview) {
		v[0] = fbview;
		on[0] = NULL;
		return 1;
	}
	for (i = 0; i < ncards; i++)
		for (j = 0; j < cards[i].n && n < max; j++)
			if (cards[i].out[j].buf.view) {
				fd[n] = cards[i].fd;
				on[n] = &cards[i].out[j];
				v[n++] = cards[i].out[j].buf.view;
			}
	return n;
}

/* the first drawing is on the displays: <folder>/up, or "up" on the standard output */
static int told_up;

static void tell_up(const struct source *src)
{
	char path[300];
	FILE *f;

	if (told_up)
		return;
	told_up = 1;
	if (!src->dir) {
		if (write(1, "up\n", 3) < 0)
			logline("screen: %s", strerror(errno));
		return;
	}
	snprintf(path, sizeof(path), "%s/up", src->dir);
	f = fopen(path, "w");
	if (f) {
		fprintf(f, "%ld\n", (long)getpid());
		fclose(f);
	}
}

static void screen_draw(const char *from, int done) __attribute__((noreturn));
static void screen_draw(const char *from, int done)
{
	static struct source src;
	static struct frame fr = { .fd = -1 };
	struct job job = { PICTURE_FIT, NULL, src.scene };
	struct view *fbview = NULL, *v[MAX_CARDS * MAX_OUT];
	struct output *on[MAX_CARDS * MAX_OUT];
	int fd[MAX_CARDS * MAX_OUT], what = 0, drawn = 0, fresh, i, n;
	char is[PATH_MAX + 256] = "", was[PATH_MAX + 256] = "", path[300], word[16] = "", mode[16] = "", prefix[500] = "";
	long long lost = 0, looked = 0;

	prctl(PR_SET_PDEATHSIG, SIGTERM);
	signal(SIGTERM, init_end_signal);
	signal(SIGINT, init_end_signal);
	signal(SIGHUP, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);
	no_flag = 1;
	src.dir = strcmp(from, "-") ? from : NULL;
	while (!init_end && !(what = source_next(&src, FRAME_MS)))
		;
	while (what != 2 && !init_end) {
		fresh = what == 1;
		if (now_ms() - looked >= 500) {
			drawn_on(is, sizeof(is));
			looked = now_ms();
		}
		if (drawn && strcmp(is, was)) {
			logline("screen: there is another frame buffer or graphics card (%s): drawn again", is);
			frame_close(&fr);
			view_free(fbview);
			fbview = NULL;
			while (ncards)
				card_drop(&cards[0]);
			drawn = 0;
		}
		if (drawn && fresh) {
			/* (only how far it is may have changed) */
			static struct scene sc;
			char err[300];
			int same = 1;

			n = views(fbview, v, on, fd, MAX_CARDS * MAX_OUT);
			for (i = 0; i < n && same; i++)
				same = !scene_read(&studio, src.scene, on[i] ? on[i]->full : NULL, &sc, err, sizeof(err)) &&
				       same_still(&sc, &v[i]->sc);
			for (i = 0; i < n && same; i++) {
				scene_read(&studio, src.scene, on[i] ? on[i]->full : NULL, &sc, err, sizeof(err));
				if (sc.how != v[i]->sc.how || sc.count != v[i]->sc.count)
					v[i]->m.began = 0;
				if (sc.how != H_COUNT && strcmp(sc.path, v[i]->sc.path))
					v[i]->m.shown = 0;
				v[i]->sc = sc;
			}
			fresh = !same;
		}
		if (!drawn || fresh) {
			struct view *nv = NULL;
			char msg[1024];

			if (!drawn)
				console_mode(1, 0);
			reply[0] = 0;
			i = show_lit(&job, &nv);
			if (i) {
				logline("screen: %s", reply);
				i = fb_draw(&job, 1, &nv, msg, sizeof(msg));
				if (i)
					logline("screen: %s", msg);
			}
			if (i) {
				/* (nothing to draw on, as while a graphics driver loads: tried again for a while) */
				drawn = 0;
				lost = lost ? lost : now_ms();
				if (now_ms() - lost >= GIVE_UP_MS || !told_up) {
					strcpy(src.end, "text");
					break;
				}
				what = source_next(&src, 250);
				looked = 0;
				continue;
			}
			view_free(fbview);
			fbview = nv;
			frame_close(&fr);
			if (fbview && frame_open(&fr, msg, sizeof(msg))) {
				logline("screen: %s", msg);
				strcpy(src.end, "text");
				break;
			}
			drawn_on(was, sizeof(was));
			strcpy(is, was);
			drawn = 1;
			lost = 0;
			tell_up(&src);
		}
		n = views(fbview, v, on, fd, MAX_CARDS * MAX_OUT);
		for (i = 0; i < n; i++) {
			struct moving *m = &v[i]->m;

			if (!m->w)
				continue;
			scene_move(&studio, &v[i]->sc, &v[i]->c, m, now_ms() / 1000.0);
			if (on[i]) {
				drmModeClip clip = { (unsigned short)m->x, (unsigned short)m->y, (unsigned short)(m->x + m->w),
						     (unsigned short)(m->y + m->h) };

				view_put(v[i], on[i]->buf.map, on[i]->buf.pitch, 0, m->x, m->y, m->w, m->h);
				/* (for the drivers that show what they are told is new; the others say no) */
				drmModeDirtyFB(fd[i], on[i]->buf.fb, &clip, 1);
			} else {
				view_put(v[i], fr.base, fr.fix.line_length, fr.alpha, m->x, m->y, m->w, m->h);
			}
		}
		what = source_next(&src, FRAME_MS);
	}
	frame_close(&fr);
	if (init_end)
		strcpy(src.end, "text");
	sscanf(src.end, "%15s %15s %499s", word, mode, prefix);
	logline("screen: ends (%s)", src.end);
	if (!strcmp(word, "start") && *prefix) {
		struct job start = { !strcmp(mode, "stretch") ? PICTURE_STRETCH : PICTURE_FIT, prefix, NULL };

		console_mode(0, 1);
		reply[0] = 0;
		if (show_lit(&start, NULL))
			logline("screen: %s", reply);
	} else if (strcmp(word, "next") || !drawn) {
		stop_all("the screen ends");
		console_mode(0, 0);
	}
	if (src.dir) {
		snprintf(path, sizeof(path), "%s/up", src.dir);
		unlink(path);
	}
	prctl(PR_SET_PDEATHSIG, 0);
	n = held_count();
	if (n) {
		leave_masters();
		init_file(getpid());
	}
	if (write(done, "", 1) < 0)
		logline("screen: %s", strerror(errno));
	close(done);
	if (n)
		hold_pictures();
	_exit(0);
}

static pid_t screen_child;

static void screen_signal(int sig)
{
	(void)sig;
	if (screen_child > 0)
		kill(screen_child, SIGTERM);
}

static int screen_mode(const char *from)
{
	char path[300], word;
	int done[2];
	ssize_t r;

	log_to_kernel();
	if (strlen(from) > 200 || pipe2(done, O_CLOEXEC))
		return 1;
	screen_child = fork();
	if (screen_child < 0)
		return 1;
	if (!screen_child) {
		close(done[0]);
		screen_draw(from, done[1]);
	}
	close(done[1]);
	/* (the pipes of the program that asks are of the one that draws: that one's end is seen there) */
	close(0);
	close(1);
	signal(SIGTERM, screen_signal);
	signal(SIGINT, screen_signal);
	signal(SIGHUP, SIG_IGN);
	do
		r = read(done[0], &word, 1);
	while (r < 0 && errno == EINTR);
	if (r == 1)
		return 0;
	logline("screen: the process that draws has gone: the console shows its text");
	console_mode(0, 0);
	if (strcmp(from, "-")) {
		snprintf(path, sizeof(path), "%s/up", from);
		unlink(path);
	}
	return 1;
}

static int usage(void)
{
	fputs("usage: hades-picture serve | show <fit|stretch> <boot|kodi> <picture> | show scene <boot|kodi> | release | stop |\n"
	      "       fb <fit|stretch> <picture> | fb scene | fb black | init <fit|stretch> <picture> | init scene |\n"
	      "       screen <folder>|- | text\n",
	      stderr);
	return 2;
}

int main(int argc, char **argv)
{
	struct job job = { PICTURE_FIT, NULL, NULL };
	int picture, scene;

	if (argc < 2)
		return usage();
	picture = argc >= 4 && (!strcmp(argv[2], "fit") || !strcmp(argv[2], "stretch"));
	scene = argc >= 3 && !strcmp(argv[2], "scene");
	if (!strcmp(argv[1], "serve") && argc == 2)
		return serve();
	if (!strcmp(argv[1], "screen") && argc == 3)
		return screen_mode(argv[2]);
	if (!strcmp(argv[1], "text") && argc == 2) {
		console_mode(0, 0);
		return 0;
	}
	if (!strcmp(argv[1], "menu") && (argc == 5 || argc == 6)) {
		char err[1024] = "";
		bool cut = false;
		int n = studio_ready(err, sizeof(err)) ? -1 : menu_draw(&studio, argv[2], argv[3], argv[4], argv[5], &cut, err, sizeof(err));

		if (n > 0)
			printf("ok %d screens%s\n", n, cut ? ", with a text cut short" : "");
		else
			printf("no %s\n", n ? err : "screen in the theme");
		return n > 0 ? 0 : 1;
	}
	if (!strcmp(argv[1], "init") || !strcmp(argv[1], "fb")) {
		int black = !strcmp(argv[1], "fb") && argc == 3 && !strcmp(argv[2], "black"), r;
		char msg[1024];

		if (scene && argc == 3) {
			job.scene = scene_in();
			if (!job.scene)
				return 1;
		} else if (picture && argc == 4) {
			job.mode = !strcmp(argv[2], "fit") ? PICTURE_FIT : PICTURE_STRETCH;
			job.prefix = argv[3];
		} else if (!black) {
			return usage();
		}
		if (!strcmp(argv[1], "init"))
			return init_mode(&job);
		r = fb_draw(black ? NULL : &job, 1, NULL, msg, sizeof(msg));
		printf("%s %s\n", r ? "no" : "ok", msg);
		return r ? 1 : 0;
	}
	if ((!strcmp(argv[1], "show") && ((picture && argc == 5) || (scene && argc == 4))) ||
	    ((!strcmp(argv[1], "release") || !strcmp(argv[1], "stop")) && argc == 2))
		return client(argc, argv);
	return usage();
}
