/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */

/*
 * The service of hades-picture where a display has not said what it is (picture_ask_test.sh): the program itself, with
 * a graphics device, a console and a clock of this file in the place of the ones of the kernel. No device is opened and
 * nothing waits: when the program polls, the clock goes on to the next thing that happens.
 *
 *   picture-ask-test      exit 0 when every check passed; a line "FAIL ..." for each that did not
 *
 * The device has two displays: a "blind" one, whose EDID comes later or never and which is in 1024x768 meanwhile, and a
 * television that is in its own mode (3840x2160).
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
#include "picture.h"

#define NEVER (1LL << 40)
enum { CRTC = 10, PLANE = 20, CONN = 30, ENC = 40 }; /* + 0: the blind display, + 1: the television */
enum { ACTIVE = 1, MODE_ID, EDID, TYPE, FB_ID, CRTC_ID, SRC_X, SRC_Y, SRC_W, SRC_H, CRTC_X, CRTC_Y, CRTC_W, CRTC_H, PROPS };
static const char *const prop_name[PROPS] = { "",	 "ACTIVE", "MODE_ID", "EDID",	"type",	  "FB_ID",  "CRTC_ID", "SRC_X",
					      "SRC_Y", "SRC_W",	 "SRC_H",   "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H" };

static drmModeModeInfo mode_of(int w, int h, int hz, int preferred)
{
	drmModeModeInfo m = { .hdisplay = (uint16_t)w, .vdisplay = (uint16_t)h, .vrefresh = (uint32_t)hz,
			      .type = preferred ? DRM_MODE_TYPE_PREFERRED : 0 };

	return m;
}

/* one case: what the displays are, what is asked of the program and when */
struct ask {
	long long at;
	const char *line;
};
static struct {
	int displays, type;	   /* (1: the blind one alone) */
	int w, h;		   /* the blind one is in this mode */
	int edid;		   /* it said what it is before the program began */
	long long answers;	   /* when it does */
	long long elsewhere;	   /* when another program asks it, and it answers that one (0: none does) */
	int takes;		   /* how long it takes to ask it, ms */
	int refuse;		   /* a mode this wide or wider is refused */
	int no_atomic_commit;	   /* no picture of its own is taken */
	struct ask ask[5];
} t;

/* the state of the device, and what was done to it */
static long long now;
static struct {
	drmModeModeInfo mode;
	uint64_t v[PROPS];
} out[2];
static struct { uint32_t handle; int w, h; long off; } fb[64];
static struct { drmModeModeInfo mode; int used; } blob[64];
static int nfb, nblob, probes[2], modesets[2], commits, card, next_ask, held, busy, kodi, dirty, fails, checks;
static long long asked_at[200], mode_at, picture_at;
static long top;
static char said[4096];
static const char *name;

static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		fails++;
		printf("FAIL %s: %s\n", name, what);
	}
}

/* ---- the kernel */

int drmSetClientCap(int fd, uint64_t c, uint64_t v) { (void)fd, (void)c, (void)v; return 0; }
int drmIsMaster(int fd) { (void)fd; return !kodi; }
int drmSetMaster(int fd) { (void)fd; return kodi ? -1 : 0; } /* (after "release" Kodi has it) */
int drmDropMaster(int fd) { (void)fd; return 0; }
int drmModeRmFB(int fd, uint32_t id) { (void)fd, (void)id; return 0; }
int drmModeDirtyFB(int fd, uint32_t id, drmModeClipPtr c, uint32_t n) { (void)fd, (void)id, (void)c, (void)n; return 0; }

int drmIoctl(int fd, unsigned long rq, void *arg)
{
	(void)fd;
	if (rq == DRM_IOCTL_MODE_CREATE_DUMB) {
		struct drm_mode_create_dumb *c = arg;

		fb[++nfb].w = (int)c->width;
		fb[nfb].h = (int)c->height;
		fb[nfb].off = top;
		c->handle = (uint32_t)nfb;
		c->pitch = c->width * 4;
		c->size = (uint64_t)c->pitch * c->height;
		top += (long)((c->size + 4095) & ~4095UL);
	} else if (rq == DRM_IOCTL_MODE_MAP_DUMB) {
		struct drm_mode_map_dumb *m = arg;

		m->offset = (uint64_t)fb[m->handle].off;
	}
	return 0;
}

int drmModeAddFB2(int fd, uint32_t w, uint32_t h, uint32_t f, const uint32_t b[4], const uint32_t p[4], const uint32_t o[4],
		  uint32_t *id, uint32_t fl)
{
	(void)fd, (void)w, (void)h, (void)f, (void)p, (void)o, (void)fl;
	*id = 100 + b[0];
	return 0;
}

static void *copy(const void *p, size_t n) { return memcpy(calloc(1, n + 8), p, n); }

drmModeResPtr drmModeGetResources(int fd)
{
	static uint32_t crtcs[2] = { CRTC, CRTC + 1 }, conns[2] = { CONN, CONN + 1 };
	drmModeRes r = { .count_crtcs = t.displays, .crtcs = crtcs, .count_connectors = t.displays, .connectors = conns };

	(void)fd;
	return copy(&r, sizeof(r));
}
void drmModeFreeResources(drmModeResPtr p) { free(p); }

drmModePlaneResPtr drmModeGetPlaneResources(int fd)
{
	static uint32_t planes[2] = { PLANE, PLANE + 1 };
	drmModePlaneRes r = { .count_planes = (uint32_t)t.displays, .planes = planes };

	(void)fd;
	return copy(&r, sizeof(r));
}
void drmModeFreePlaneResources(drmModePlaneResPtr p) { free(p); }

drmModePlanePtr drmModeGetPlane(int fd, uint32_t id)
{
	static uint32_t formats[1] = { DRM_FORMAT_XRGB8888 };
	drmModePlane p = { .count_formats = 1, .formats = formats, .plane_id = id, .possible_crtcs = 1u << (id - PLANE) };

	(void)fd;
	return copy(&p, sizeof(p));
}
void drmModeFreePlane(drmModePlanePtr p) { free(p); }

drmModeCrtcPtr drmModeGetCrtc(int fd, uint32_t id)
{
	drmModeCrtc c = { .crtc_id = id, .mode_valid = 1, .mode = out[id - CRTC].mode };

	(void)fd;
	return copy(&c, sizeof(c));
}
void drmModeFreeCrtc(drmModeCrtcPtr p) { free(p); }

drmModeEncoderPtr drmModeGetEncoder(int fd, uint32_t id)
{
	drmModeEncoder e = { .encoder_id = id, .crtc_id = id - ENC + CRTC };

	(void)fd;
	return copy(&e, sizeof(e));
}
void drmModeFreeEncoder(drmModeEncoderPtr p) { free(p); }

/* (the modes that a driver has for a display that it knows nothing of, and the ones of the display) */
drmModeConnectorPtr drmModeGetConnectorCurrent(int fd, uint32_t id)
{
	static drmModeModeInfo none[2], own[5];
	static uint32_t enc[2] = { ENC, ENC + 1 };
	int i = (int)(id - CONN);
	drmModeConnector c = { .connector_id = id, .encoder_id = (uint32_t)(ENC + i), .connection = DRM_MODE_CONNECTED,
			       .connector_type = i ? DRM_MODE_CONNECTOR_HDMIA : (uint32_t)t.type,
			       .connector_type_id = (uint32_t)(i + 1), .count_encoders = 1, .encoders = &enc[i] };

	(void)fd;
	none[0] = mode_of(1024, 768, 60, 1);
	none[1] = mode_of(800, 600, 60, 0);
	own[0] = mode_of(1920, 1080, 120, 0);
	own[1] = mode_of(2560, 1440, 120, 1);
	own[2] = mode_of(1920, 1080, 60, 0);
	own[2].flags = DRM_MODE_FLAG_INTERLACE;
	own[3] = mode_of(1920, 1080, 60, 0);
	own[4] = mode_of(1024, 768, 60, 0);
	c.modes = out[i].v[EDID] ? own : none;
	c.count_modes = out[i].v[EDID] ? 5 : 2;
	return copy(&c, sizeof(c));
}

drmModeConnectorPtr drmModeGetConnector(int fd, uint32_t id)
{
	int i = (int)(id - CONN);

	asked_at[(probes[0] + probes[1]) % 200] = now;
	probes[i]++;
	now += i ? 0 : t.takes;
	if (!i && now >= t.answers)
		out[0].v[EDID] = 77;
	return drmModeGetConnectorCurrent(fd, id);
}
void drmModeFreeConnector(drmModeConnectorPtr p) { free(p); }
const char *drmModeGetConnectorTypeName(uint32_t type) { return type == DRM_MODE_CONNECTOR_VGA ? "VGA" : "HDMI-A"; }

drmModeObjectPropertiesPtr drmModeObjectGetProperties(int fd, uint32_t obj, uint32_t type)
{
	drmModeObjectProperties p = { 0 };
	int k;

	(void)fd, (void)type;
	p.props = calloc(PROPS, sizeof(uint32_t));
	p.prop_values = calloc(PROPS, sizeof(uint64_t));
	for (k = 1; k < PROPS; k++) {
		if (obj < PLANE ? k > MODE_ID : obj < CONN ? k < TYPE : k != EDID)
			continue;
		p.props[p.count_props] = (uint32_t)k;
		p.prop_values[p.count_props++] = out[obj % 10].v[k];
	}
	return copy(&p, sizeof(p));
}
void drmModeFreeObjectProperties(drmModeObjectPropertiesPtr p) { free(p->props), free(p->prop_values), free(p); }

drmModePropertyPtr drmModeGetProperty(int fd, uint32_t id)
{
	drmModePropertyRes p = { .prop_id = id };

	(void)fd;
	strcpy(p.name, prop_name[id]);
	return copy(&p, sizeof(p));
}
void drmModeFreeProperty(drmModePropertyPtr p) { free(p); }

int drmModeCreatePropertyBlob(int fd, const void *data, size_t size, uint32_t *id)
{
	(void)fd;
	*id = (uint32_t)++nblob;
	memcpy(&blob[nblob].mode, data, size);
	blob[nblob].used = 1;
	return 0;
}
int drmModeDestroyPropertyBlob(int fd, uint32_t id) { (void)fd; blob[id].used = 0; return 0; }

struct _drmModeAtomicReq { int n; struct { uint32_t obj, prop; uint64_t v; } p[64]; };
drmModeAtomicReqPtr drmModeAtomicAlloc(void) { return calloc(1, sizeof(struct _drmModeAtomicReq)); }
void drmModeAtomicFree(drmModeAtomicReqPtr r) { free(r); }
int drmModeAtomicAddProperty(drmModeAtomicReqPtr r, uint32_t obj, uint32_t prop, uint64_t v)
{
	r->p[r->n].obj = obj;
	r->p[r->n].prop = prop;
	r->p[r->n].v = v;
	return ++r->n;
}

int drmModeAtomicCommit(int fd, const drmModeAtomicReqPtr r, uint32_t flags, void *u)
{
	int i, n;

	(void)fd, (void)u;
	errno = EINVAL;
	if (t.no_atomic_commit)
		return -EINVAL;
	for (i = 0; i < r->n; i++)
		if (r->p[i].prop == MODE_ID) {
			const drmModeModeInfo *m = &blob[r->p[i].v].mode;

			if (!(flags & DRM_MODE_ATOMIC_ALLOW_MODESET) || !blob[r->p[i].v].used ||
			    (t.refuse && m->hdisplay >= t.refuse))
				return -EINVAL;
		}
	if (flags & DRM_MODE_ATOMIC_TEST_ONLY)
		return 0;
	commits++;
	for (i = 0; i < r->n; i++) {
		n = (int)(r->p[i].obj % 10);
		out[n].v[r->p[i].prop] = r->p[i].v;
		if (r->p[i].prop == MODE_ID) {
			out[n].mode = blob[r->p[i].v].mode;
			modesets[n]++;
			mode_at = now;
		}
		if (r->p[i].prop == FB_ID && r->p[i].v > 100)
			picture_at = now;
	}
	/* (as the kernel: a picture that is not of the size of the display is not taken) */
	for (n = 0; n < t.displays; n++)
		if (out[n].v[FB_ID] > 100 && (fb[out[n].v[FB_ID] - 100].w != out[n].mode.hdisplay ||
					      out[n].v[CRTC_W] != out[n].mode.hdisplay))
			check(0, "a picture of another size than its display");
	return 0;
}

/* ---- the picture: a disc in the middle, half as high as the screen, on a picture of 16:9 */

int picture_make(const char *prefix, int sh, struct picture *p, char *what, size_t len, char *err, size_t errlen)
{
	(void)prefix, (void)err, (void)errlen;
	p->h = sh;
	snprintf(what, len, "a disc");
	return 0;
}
void picture_free(struct picture *p) { p->px = NULL; }
/* (for the scenes, which are not drawn here) */
int picture_choose(const char *prefix, int h, char *path, size_t len) { (void)prefix, (void)h, (void)path, (void)len; return -1; }
int picture_load(const char *path, struct picture *p, char *err, size_t len) { (void)path, (void)p, (void)err, (void)len; return -1; }
void picture_draw(const struct picture *p, enum picture_mode mode, uint8_t *dst, int sw, int sh, size_t pitch, uint32_t alpha)
{
	long x, y, r = sh / 4;

	(void)p, (void)mode;
	for (y = 0; y < sh; y++)
		for (x = 0; x < sw; x++)
			((uint32_t *)(void *)(dst + (size_t)y * pitch))[x] =
				alpha | ((x - sw / 2) * (x - sw / 2) + (y - sh / 2) * (y - sh / 2) < r * r ? 0xffffff : 0);
}

/* how wide the disc on that display is, in thousandths of its height; 0: no picture of the program there */
static int disc(int n)
{
	int id = (int)out[n].v[FB_ID] - 100, i, w = 0, h = 0;
	uint32_t *px;

	if (id < 1)
		return 0;
	px = mmap(NULL, (size_t)fb[id].w * fb[id].h * 4, PROT_READ, MAP_SHARED, card, fb[id].off);
	for (i = 0; i < fb[id].w; i++)
		w += (px[fb[id].h / 2 * fb[id].w + i] & 255) > 127;
	for (i = 0; i < fb[id].h; i++)
		h += (px[i * fb[id].w + fb[id].w / 2] & 255) > 127;
	munmap(px, (size_t)fb[id].w * fb[id].h * 4);
	return h ? w * 1000 / h : 0;
}

/* ---- what the program calls of the system */

static int t_clock(clockid_t c, struct timespec *s)
{
	(void)c;
	s->tv_sec = now / 1000;
	s->tv_nsec = now % 1000 * 1000000;
	return 0;
}

/* the next thing that happens before the time is over: a command, or the end */
static int t_poll(struct pollfd *p, nfds_t n, int timeout)
{
	const struct ask *a = &t.ask[next_ask];
	int to_end = !a->line;

	(void)n;
	p[0].revents = p[1].revents = 0;
	if (timeout >= 0 && now + timeout < a->at) {
		now += timeout;
		return 0;
	}
	if (now < a->at)
		now = a->at;
	if (t.elsewhere && now >= t.elsewhere)
		out[0].v[EDID] = 77;
	p[to_end].revents = POLLIN;
	return 1;
}

static int t_accept(int fd, struct sockaddr *a, socklen_t *l, int flags)
{
	int s[2];

	(void)fd, (void)a, (void)l;
	if (socketpair(AF_UNIX, SOCK_STREAM | flags, 0, s))
		return -1;
	dprintf(s[1], "%s\n", t.ask[next_ask++].line);
	shutdown(s[1], SHUT_WR);
	fcntl(s[1], F_DUPFD, 200); /* (stays open, so that the answer can be written) */
	close(s[1]);
	return s[0];
}

static int t_signalfd(int fd, const sigset_t *s, int flags)
{
	struct signalfd_siginfo si = { .ssi_signo = SIGTERM };
	int p[2];

	(void)fd, (void)s, (void)flags;
	if (pipe(p) || write(p[1], &si, sizeof(si)) < 0)
		return -1;
	close(p[1]);
	return p[0];
}

static int *flag(const char *path)
{
	return strstr(path, "picture.kodi") ? &kodi : strstr(path, "picture.held") ? &held : strstr(path, "picture.busy") ? &busy : NULL;
}

/* A direct fb0 write can be in progress even with no display held by the service. */
static int waited_for_fb;
static int t_flock(int fd, int op)
{
	waited_for_fb = kodi && fd >= 0 && op == LOCK_EX;
	return 0;
}

static int t_open(const char *path, int flags, ...)
{
	(void)flags;
	if (flag(path)) {
		*flag(path) = 1;
		return -1;
	}
	if (!strcmp(path, "/run/hades-picture.boot-fb"))
		return dup(card);
	if (!strcmp(path, "/dev/dri/card0"))
		return dup(card);
	if (!strcmp(path, "/dev/fb0")) {
		int fd = memfd_create("fb0", 0);

		return ftruncate(fd, 1024 * 768 * 4) ? -1 : fd;
	}
	return -1;
}

static int t_access(const char *path, int m)
{
	(void)m;
	return flag(path) ? (*flag(path) ? 0 : -1) : strcmp(path, "/dev/dri/card0") ? -1 : 0;
}

static int t_unlink(const char *path)
{
	if (flag(path))
		*flag(path) = 0;
	return 0;
}

static FILE *t_fopen(const char *path, const char *m)
{
	(void)m;
	return strcmp(path, "/sys/class/graphics/fb0/name") ? NULL : fmemopen("test-drmfb", 10, "r");
}

/* (fb0 is of the device, and 1024x768, as the console is where the display said nothing) */
static char *t_realpath(const char *path, char *to) { (void)path; return strcpy(to, "/the/device"); }

static int t_ioctl(int fd, unsigned long rq, void *arg)
{
	(void)fd;
	if (rq == FBIOGET_VSCREENINFO) {
		struct fb_var_screeninfo v = { .xres = 1024, .yres = 768, .bits_per_pixel = 32, .red = { 16, 8, 0 },
					       .green = { 8, 8, 0 }, .blue = { 0, 8, 0 } };

		*(struct fb_var_screeninfo *)arg = v;
	} else if (rq == FBIOGET_FSCREENINFO) {
		struct fb_fix_screeninfo f = { .smem_len = 1024 * 768 * 4, .line_length = 4096 };

		*(struct fb_fix_screeninfo *)arg = f;
	} else {
		dirty++;
	}
	return 0;
}

#define clock_gettime t_clock
#define poll(p, n, o) t_poll(p, n, o)
#define accept4 t_accept
#define signalfd(a, b, c) t_signalfd(a, b, c)
#define flock t_flock
#define open t_open
#define access t_access
#define unlink t_unlink
#define fopen t_fopen
#define realpath t_realpath
#define ioctl(a, b, c) t_ioctl(a, b, (void *)(long)(c))
#define main program_main
#include PROGRAM
#undef main
#undef open

/* ---- the cases */

static void run(const char *what)
{
	int log = memfd_create("log", 0), err = dup(2);
	ssize_t n;

	name = what;
	now = 1000;
	nfb = nblob = probes[0] = probes[1] = modesets[0] = modesets[1] = commits = next_ask = held = busy = kodi = 0;
	mode_at = picture_at = 0;
	top = 0;
	ncards = released = 0;
	memset(out, 0, sizeof(out));
	out[0].mode = mode_of(t.w ? t.w : 1024, t.h ? t.h : 768, 60, 1);
	out[1].mode = mode_of(3840, 2160, 60, 1);
	for (n = 0; n < 2; n++) {
		out[n].v[ACTIVE] = 1;
		out[n].v[TYPE] = DRM_PLANE_TYPE_PRIMARY;
		out[n].v[FB_ID] = 90;
		out[n].v[CRTC_ID] = (uint64_t)(CRTC + n);
	}
	out[0].v[EDID] = (uint64_t)t.edid;
	out[1].v[EDID] = 78;
	fflush(stdout);
	dup2(log, 2);
	serve();
	dup2(err, 2);
	close(err);
	n = pread(log, said, sizeof(said) - 1, 0);
	said[n > 0 ? n : 0] = 0;
	close(log);
}

#define SHOW "show fit boot /usr/share/splash/splash"

/* the state at the end, before the program gave the displays back, is what the cases look at: they end without a "stop" */
#define END(ms) { ms, NULL }

int main(void)
{
	int i, close_ones = 0;
	char pid[24];
	char *cmd[] = { "hades-picture", "release", NULL };

	/* (as systemd hands the socket over) */
	snprintf(pid, sizeof(pid), "%d", getpid());
	setenv("LISTEN_PID", pid, 1);
	setenv("LISTEN_FDS", "1", 1);
	card = memfd_create("card", 0);
	if (ftruncate(card, 4LL << 30))
		return 2;

	name = "release with a direct write to fb0";
	check(!client(2, cmd) && waited_for_fb, "release did not set the Kodi flag and then wait for the write");

#define CASE(...) memset(&t, 0, sizeof(t)); t.displays = 2; t.type = DRM_MODE_CONNECTOR_HDMIA; t.takes = 40; t.answers = NEVER; __VA_ARGS__
	/* a display that answers after 2.5 s. ("release" at the end: nothing is put back, and what is shown stays) */
	CASE(t.answers = 3500; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 2000, "release" }; t.ask[2] = (struct ask)END(2100));
	run("before it answers");
	check(modesets[0] == 0 && out[0].mode.hdisplay == 1024, "its mode is another already");
	check(disc(0) > 735 && disc(0) < 765, "the picture is not drawn for a wide display in 1024x768");
	check(disc(1) > 995 && disc(1) < 1005, "the picture of the television is not round");

	CASE(t.answers = 3500; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 9000, "release" }; t.ask[2] = (struct ask)END(9100));
	run("answers");
	check(out[0].mode.hdisplay == 2560 && out[0].mode.vrefresh == 120, "it is not in the mode of its own");
	check(disc(0) > 995 && disc(0) < 1005, "its picture is not round");
	check(modesets[0] == 1 && modesets[1] == 0, "not one change of mode, of that display alone");
	check(mode_at >= 3500 && mode_at < 5500, "it was not asked soon enough");
	check(commits == 2, "more commits than the picture and the change");
	check(probes[1] == 0, "the television was asked as well");
	check(strstr(said, "it has said what it is: 2560x1440") != NULL, "the log does not say it");

	/* another picture before it answers, as the notice of Kodi's start */
	CASE(t.answers = 3500; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 3000, SHOW }; t.ask[2] = (struct ask){ 9000, "release" }; t.ask[3] = (struct ask)END(9100));
	run("two pictures");
	check(out[0].mode.hdisplay == 2560 && modesets[0] == 1, "it is not in the mode of its own");

	CASE(t.elsewhere = 2500; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 2600, SHOW }; t.ask[2] = (struct ask){ 9000, "release" }; t.ask[3] = (struct ask)END(9100));
	run("two pictures, and it answered another program");
	check(out[0].mode.hdisplay == 2560 && modesets[0] == 1, "it is not in the mode of its own");

	/* one that never answers, or slowly */
	CASE(t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 200000, "release" }; t.ask[2] = (struct ask)END(200100));
	run("silent");
	check(probes[0] >= 8 && probes[0] <= 16, "not between 8 and 16 times asked");
	check(asked_at[probes[0] - 1] <= 47000, "asked for more than 45 s");
	check(modesets[0] == 0 && disc(0) > 735 && disc(0) < 765, "it does not stay as it was");
	CASE(t.takes = 400; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 200000, "release" }; t.ask[2] = (struct ask)END(200100));
	run("slow");
	for (i = 1; i < probes[0]; i++)
		close_ones += asked_at[i] - asked_at[i - 1] < 4000;
	check(probes[0] >= 5 && !close_ones, "asked again sooner than ten times what it takes");

	/* once Kodi starts, nothing is asked */
	CASE(t.answers = 3500; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 2000, "release" }; t.ask[2] = (struct ask)END(60000));
	run("released");
	check(probes[0] >= 1 && asked_at[probes[0] - 1] <= 2000 && !modesets[0], "asked after the release");

	/* a mode that the driver does not take */
	CASE(t.answers = 2000; t.refuse = 2000; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 9000, "release" }; t.ask[2] = (struct ask)END(9100));
	run("its mode refused");
	check(out[0].mode.hdisplay == 1920 && out[0].mode.vrefresh == 60 && !out[0].mode.flags, "it is not in 1920x1080 at 60 Hz");
	check(disc(0) > 995 && disc(0) < 1005, "its picture is not round");
	CASE(t.answers = 2000; t.refuse = 1100; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 9000, "release" }; t.ask[2] = (struct ask)END(9100));
	run("every mode refused");
	check(out[0].mode.hdisplay == 1024 && !modesets[0] && commits == 1 && disc(0) > 0, "it does not stay as it was");

	/* "stop": each display as it was */
	CASE(t.answers = 2000; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 9000, SHOW }; t.ask[2] = (struct ask){ 9500, "stop" }; t.ask[3] = (struct ask)END(9600));
	run("stop");
	check(out[0].mode.hdisplay == 1024 && out[0].v[FB_ID] == 90 && modesets[0] == 2, "it is not as it was");
	check(out[1].v[FB_ID] == 90 && !modesets[1], "the television is not as it was");

	/* displays that are not to be asked: one of 4:3 that said so, and one on an analogue connector */
	CASE(t.edid = 77; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 60000, "release" }; t.ask[2] = (struct ask)END(60100));
	run("a display of 4:3");
	check(!probes[0] && !modesets[0] && disc(0) > 995 && disc(0) < 1005, "it is not left as it is");
	CASE(t.type = DRM_MODE_CONNECTOR_VGA; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 60000, "release" }; t.ask[2] = (struct ask)END(60100));
	run("analogue");
	check(!probes[0] && !modesets[0] && disc(0) > 995 && disc(0) < 1005, "it is not left as it is");
	CASE(t.w = 1920; t.h = 1080; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 60000, "release" }; t.ask[2] = (struct ask)END(60100));
	run("no EDID in a wide mode");
	check(!probes[0] && !modesets[0] && disc(0) > 995 && disc(0) < 1005, "it is not left as it is");

	/* the only display: its picture goes into the console's frame buffer, but for one that is to be asked */
	CASE(t.displays = 1; t.edid = 77; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask)END(1500));
	run("alone");
	check(strstr(said, "-> ok fb 1 display") && !commits, "not drawn into the console's frame buffer");
	CASE(t.displays = 1; t.answers = 2000; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask){ 9000, "release" }; t.ask[2] = (struct ask)END(9100));
	run("alone and silent at first");
	check(out[0].mode.hdisplay == 2560 && disc(0) > 995 && disc(0) < 1005, "it is not in the mode of its own");
	CASE(t.displays = 1; t.no_atomic_commit = 1; t.ask[0] = (struct ask){ 1000, SHOW }; t.ask[1] = (struct ask)END(9100));
	run("alone, and no picture of its own is taken");
	check(strstr(said, "-> ok fb 1 display") && !held && !busy, "not drawn into the console's frame buffer");

	printf("picture-ask: %d checks passed, %d failed\n", checks - fails, fails);
	return fails ? 1 : 0;
}
