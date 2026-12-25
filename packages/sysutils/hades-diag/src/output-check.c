// SPDX-License-Identifier: GPL-2.0-or-later
/* Copyright (C) 2026-present Hades */
/*
 * hades-output-check: whether the graphics card passes the bytes of the Dolby Vision transport through its
 * display pipe unchanged, measured with the card's own CRC of its output (output-check.h says how). Run only on
 * request (System > Check this setup, "Check the Dolby Vision output"), by hades-output-check.service before Kodi starts:
 * it needs the display for itself for about twenty seconds. It sets the Dolby Vision tunnel
 * (DVBRIDGE_DV_STANDARD_LAB) on the HDMI output that has it, in a mode that the driver accepts for it (in its
 * Low-Latency form, DVBRIDGE_DV_LOW_LATENCY_LAB with it, where the display offers that form only: the same scanout,
 * oc_form_search()), shows
 * test pictures of random bytes, reads the CRC that the driver computes of each frame (debugfs
 * crtc-N/crc/data, which a kernel locked down still lets read: its default source "auto" is used then), judges
 * them, writes a report and gives the display back (the console takes it, without the tunnel). Where it finds the
 * output not exact, it goes on for about a minute to measure the function of each component (output-check.h), whose
 * every CRC goes to a table of its own.
 *
 * On AMD DCE (Radeon RX 400 and RX 500, and Vega where amdgpu.dvbridge_dce offers the tunnel) the kernel refuses the tunnel
 * until a check has chosen the graphics input path of its pipe (amdgpu.dvbridge_dce_input, linux-9281; output-check.h):
 * there the check tries each, the tunnel made again for each, and keeps the first that measures exact, or none (up to
 * about two minutes more). hades-output-check.service also makes it by itself at a start with a display that takes Dolby
 * Vision and no report that holds for the kernel, the card and the parameters of the driver (--boot; without the function
 * of each component, which only a check that a person asked for measures), and writes back at each start the path that
 * the report holds (--restore).
 *
 *   hades-output-check [--probe] [--out FILE] [--fn-out FILE]
 *     --probe  only say whether the check can be made here (no change of mode, no need of the display)
 *     --fn-out the table of the function of each component (without it, it follows the report)
 *   hades-output-check --boot [--due] --out FILE --marker FILE [--fn-out FILE]
 *     the check made by itself at the start, on AMD DCE only, with a display that takes Dolby Vision. First with --due,
 *     which only says whether it is due (0) or not (1), without taking the display: it is where no report in FILE
 *     holds, and the marker does not say that it was tried OC_DCE_TRIES times for the same kernel, card, parameters and
 *     display. Where it is due the marker counts this time, before anything else, so that nothing that stops it from
 *     there on has it made at each start; a marker that cannot be written, and it is not due. Then without --due: the
 *     check, where --due just counted it. It writes the report only once it changed the mode, and then exits with 10; the
 *     table that the last check left in --fn-out goes, as that check did
 *   hades-output-check --restore FILE
 *     amdgpu.dvbridge_dce_input as the report in FILE holds it: the path that it measured exact, or none
 * For the tests, on a virtual display without the tunnel (vkms):
 *   --plain [--mode WxH] [--card /dev/dri/cardN] [--seed N] [--test-gamma identity|invert|curve|trunc1|limited]
 *   [--test-corrupt] [--function: the function measured also where the output is exact];
 *   --test-hold SECONDS: hold the display (DRM master) of --card and do nothing else.
 *
 * The report: "result: exact|not-exact|not-judged|unavailable|ready", "reason: ...", "summary: ...", "meaning:
 * ..." and the details of the measure. One line of it also goes to the kernel log.
 */
#define _GNU_SOURCE
#include "output-check.h"

#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <inttypes.h>
#include <math.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define TUNNEL_PROP "DVBRIDGE_DV_STANDARD_LAB"
#define LOW_LATENCY_PROP "DVBRIDGE_DV_LOW_LATENCY_LAB"
#define REFUSED_PROP "DVBRIDGE_REFUSED"
#define DEFAULT_SEED 0x4861646573ULL
#define BUFFERS 3
/* how long one CRC entry, or one flip, may take (a frame of 23.976 Hz is 42 ms; a driver that computes its CRC in
 * software, as vkms does, can take seconds for one frame): a measure that stops is never judged */
#define WAIT_MS 3000
/* the whole measure */
#define LIMIT_S 90
/* the function of each component, which follows it where the output is not exact (output-check.h): 332 pictures, about
 * a minute at 24 Hz (88 to 121 s on vkms in a virtual machine, whose CRC is made in software); hades-output-check.service
 * gives the two together 300 s */
#define FN_LIMIT_S 180

/* ---- the report ---- */
static char report[65536];
static size_t report_len;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
	va_list ap;
	int n;

	if (report_len >= sizeof(report) - 1)
		return;
	va_start(ap, fmt);
	n = vsnprintf(report + report_len, sizeof(report) - report_len, fmt, ap);
	va_end(ap);
	if (n > 0)
		report_len += (size_t)n < sizeof(report) - report_len ? (size_t)n : sizeof(report) - report_len - 1;
}

static const char *out_path;

/*
 * amdgpu DCE (output-check.h, linux-9281): this run wrote amdgpu.dvbridge_dce_input (dce_touched), and what it leaves
 * there when the report is written or the program ends (dce_settle()): the path kept, or "none". The kernel reads it only
 * when it makes the stream of a tunnel: the check asks for a path just before the change of mode that makes one, and
 * writes "none" again just after it, so that a check stopped half way leaves no path that it did not measure.
 */
#define DCE_INPUT_PATH "/sys/module/amdgpu/parameters/dvbridge_dce_input"
static bool dce_touched;
static char dce_final[32] = "none";
static void dce_settle(void);
/* the driver whose parameters the report gives ("parameters:"), once, as they are when it is written */
static char params_driver[64];
static bool params_said;
static void say_parameters(void);
/* --boot: the check made by itself at the start; its report is written only once it changed the mode (boot_reached): one
 * that stops before (the display could not be taken, no mode) leaves the report that there was */
static bool boot, boot_reached;
/* --boot --due: only whether the check by itself is due (0) or not (1), counted in the marker, without taking the display */
static bool due_only;
static const char *marker_path;
static char boot_key[4096];
/* ... and the display that it is made with (oc_edid_display()) */
static char boot_display[64];

/* A file made whole in a file beside it, then renamed */
static int write_whole(const char *path, const char *buf, size_t len)
{
	char tmp[4096];
	FILE *f;

	snprintf(tmp, sizeof(tmp), "%s.part", path);
	f = fopen(tmp, "w");
	if (!f)
		return -1;
	fwrite(buf, 1, len, f);
	if (fclose(f) || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/* Write the report: to its file, or to stdout. The input path of DCE settled first, the parameters said once (as they are
 * then: Kodi compares them with those of its start) */
static int flush_report(void)
{
	dce_settle();
	say_parameters();
	/* (a check made by itself that did not change the mode leaves the report that there was) */
	if (boot && !boot_reached)
		return 0;
	if (!out_path) {
		fwrite(report, 1, report_len, stdout);
		return 0;
	}
	return write_whole(out_path, report, report_len);
}

/* The end of a run that wrote its report: 1 where it could not be written; --boot: 10 where it changed the mode (the
 * start then has a new report). --due that ends here found nothing to check: not due */
static int done(void)
{
	if (due_only)
		return 1;
	if (flush_report())
		return 1;
	return boot && boot_reached ? 10 : 0;
}

/* One line into the kernel log, so that a later diagnostic has the result too */
static void kernel_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void kernel_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	int fd, n;

	n = snprintf(line, sizeof(line), "<6>hades-output-check: ");
	va_start(ap, fmt);
	n += vsnprintf(line + n, sizeof(line) - (size_t)n, fmt, ap);
	va_end(ap);
	fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	if (write(fd, line, strlen(line)) < 0) {
		/* nothing more to do: the report has it */
	}
	close(fd);
}

/* The first line of a small file, without its end of line, into buf ("" where it cannot be read) */
static void first_line(const char *path, char *buf, size_t size)
{
	FILE *f = fopen(path, "r");

	buf[0] = '\0';
	if (!f)
		return;
	if (!fgets(buf, (int)size, f))
		buf[0] = '\0';
	fclose(f);
	buf[strcspn(buf, "\n")] = '\0';
}

/*
 * What the result holds for: the running kernel ("system:") and the parameters of the driver that decide
 * the tunnel and its pipe ("parameters:", those of /sys/module/<driver>/parameters whose names start with
 * dvbridge, dv_ or enable_dv). Kodi takes a result as this card's only while both are the same as now: a
 * new kernel or another value of one of them asks for a new check.
 */
static void system_text(char *buf, size_t size)
{
	char release[128], version[256];

	first_line("/proc/sys/kernel/osrelease", release, sizeof(release));
	first_line("/proc/sys/kernel/version", version, sizeof(version));
	snprintf(buf, size, "%s %s", release, version);
}

/* The parameters, " driver.name=value" each, into buf */
static void params_text(const char *driver, char *buf, size_t size)
{
	char dir[128], path[384], value[64];
	struct dirent **names = NULL;
	size_t len = 0;
	int n, i;

	buf[0] = '\0';
	snprintf(dir, sizeof(dir), "/sys/module/%s/parameters", driver);
	n = scandir(dir, &names, NULL, alphasort);
	for (i = 0; i < n; i++) {
		const char *p = names[i]->d_name;

		if (!strncmp(p, "dvbridge", 8) || !strncmp(p, "dv_", 3) || !strncmp(p, "enable_dv", 9)) {
			snprintf(path, sizeof(path), "%s/%s", dir, p);
			first_line(path, value, sizeof(value));
			len += (size_t)snprintf(buf + len, size > len ? size - len : 0, " %s.%s=%s", driver, p, value);
		}
		free(names[i]);
	}
	free(names);
	if (len >= size)
		buf[0] = '\0';
}

static void say_parameters(void)
{
	char text[2048];

	if (!params_driver[0] || params_said)
		return;
	params_said = true;
	params_text(params_driver, text, sizeof(text));
	say("parameters:%s\n", text);
}

/*
 * The card of DRM minor `minor`, by the ids of its PCI device ("1002:67ff 1da2:e366 rev cf": vendor and device, those of
 * the board, its revision), into buf; false where one cannot be read. A result holds for one model of card (output-check.h,
 * oc_dce_report()): the input path of DCE is a property of its display hardware.
 */
static bool card_text(unsigned int minor, char *buf, size_t size)
{
	static const char *const f[] = {"vendor", "device", "subsystem_vendor", "subsystem_device", "revision"};
	char v[5][32], path[128];
	unsigned int i;

	for (i = 0; i < 5; i++) {
		snprintf(path, sizeof(path), "/sys/class/drm/card%u/device/%s", minor, f[i]);
		first_line(path, v[i], sizeof(v[i]));
		if (strncmp(v[i], "0x", 2) || !v[i][2])
			return false;
	}
	snprintf(buf, size, "%s:%s %s:%s rev %s", v[0] + 2, v[1] + 2, v[2] + 2, v[3] + 2, v[4] + 2);
	return true;
}

static void say_system(const char *driver, unsigned int minor)
{
	char text[512];

	system_text(text, sizeof(text));
	say("system: %s\n", text);
	say("card: %s\n", card_text(minor, text, sizeof(text)) ? text : "unknown");
	snprintf(params_driver, sizeof(params_driver), "%s", driver);
}

static void finish(const char *result, const char *reason, const char *summary, const char *meaning)
{
	char head[2048];
	size_t hl;

	hl = (size_t)snprintf(head, sizeof(head), "result: %s\nreason: %s\nsummary: %s\nmeaning: %s\n", result,
			      reason, summary, meaning);
	if (hl >= sizeof(head))
		hl = sizeof(head) - 1;
	/* the four lines first, the details after them */
	if (report_len + hl < sizeof(report)) {
		memmove(report + hl, report, report_len);
		memcpy(report, head, hl);
		report_len += hl;
	}
	kernel_log("%s (%s): %s\n", result, reason, summary);
}

/* ---- properties of a DRM object ---- */
struct props {
	drmModeObjectPropertiesPtr p;
	drmModePropertyPtr *info;
};

static bool props_get(int fd, uint32_t id, uint32_t type, struct props *out)
{
	uint32_t i;

	memset(out, 0, sizeof(*out));
	out->p = drmModeObjectGetProperties(fd, id, type);
	if (!out->p)
		return false;
	out->info = calloc(out->p->count_props ? out->p->count_props : 1, sizeof(*out->info));
	if (!out->info)
		return false;
	for (i = 0; i < out->p->count_props; i++)
		out->info[i] = drmModeGetProperty(fd, out->p->props[i]);
	return true;
}

static void props_free(struct props *pr)
{
	uint32_t i;

	if (pr->p && pr->info)
		for (i = 0; i < pr->p->count_props; i++)
			drmModeFreeProperty(pr->info[i]);
	free(pr->info);
	drmModeFreeObjectProperties(pr->p);
	memset(pr, 0, sizeof(*pr));
}

/* index of the property named name, or -1 */
static int prop_find(const struct props *pr, const char *name)
{
	uint32_t i;

	if (!pr->p)
		return -1;
	for (i = 0; i < pr->p->count_props; i++)
		if (pr->info[i] && !strcmp(pr->info[i]->name, name))
			return (int)i;
	return -1;
}

static bool prop_value(const struct props *pr, const char *name, uint64_t *value)
{
	int i = prop_find(pr, name);

	if (i < 0)
		return false;
	*value = pr->p->prop_values[i];
	return true;
}

/* Whether the display of a connector takes Dolby Vision, by its EDID (output-check.h), and which display it is */
static bool dolby_display(int fd, const struct props *pr, char *display, size_t size)
{
	drmModePropertyBlobPtr blob;
	uint64_t id;
	bool dolby;

	if (!prop_value(pr, "EDID", &id) || !id || id > UINT32_MAX)
		return false;
	blob = drmModeGetPropertyBlob(fd, (uint32_t)id);
	if (!blob)
		return false;
	dolby = oc_edid_dolby(blob->data, blob->length);
	oc_edid_display(blob->data, blob->length, display, size);
	drmModeFreePropertyBlob(blob);
	return dolby;
}

/* the value of the enum entry 'entry' of an enum property */
static bool prop_enum(const struct props *pr, const char *name, const char *entry, uint64_t *value)
{
	int i = prop_find(pr, name), k;

	if (i < 0)
		return false;
	for (k = 0; k < pr->info[i]->count_enums; k++)
		if (!strcmp(pr->info[i]->enums[k].name, entry)) {
			*value = pr->info[i]->enums[k].value;
			return true;
		}
	return false;
}

/* add name = value to the request, if the object has that property */
static bool add(drmModeAtomicReqPtr req, uint32_t obj, const struct props *pr, const char *name, uint64_t value)
{
	int i = prop_find(pr, name);

	if (i < 0)
		return false;
	return drmModeAtomicAddProperty(req, obj, pr->info[i]->prop_id, value) >= 0;
}

/* The names of the bits of a bitmask property that are set, into buf */
static void bitmask_names(const struct props *pr, const char *name, uint64_t v, char *buf, size_t size)
{
	int i = prop_find(pr, name), k;
	size_t len = 0;

	buf[0] = '\0';
	if (i < 0)
		return;
	for (k = 0; k < pr->info[i]->count_enums; k++)
		if (pr->info[i]->enums[k].value < 64 && (v & (1ULL << pr->info[i]->enums[k].value)))
			len += (size_t)snprintf(buf + len, size > len ? size - len : 0, "%s%s", len ? "," : "",
						pr->info[i]->enums[k].name);
}

/* ---- the device, its output and the CRC ---- */
struct output {
	int fd;
	char node[64];
	char driver[64];
	unsigned int minor;
	uint32_t connector_id, crtc_id, plane_id;
	int crtc_index;
	char connector_name[64];
	drmModeModeInfo mode;
	bool low_latency; /* the tunnel in its Low-Latency form (oc_form_search()) */
	struct props cprops, crtcprops, planeprops;
	uint32_t other_planes[32];
	unsigned int n_other_planes;
	uint32_t clones[16];
	unsigned int n_clones;
};

static const char *connector_name(uint32_t type, uint32_t type_id, char *buf, size_t size)
{
	const char *t = drmModeGetConnectorTypeName(type);

	snprintf(buf, size, "%s-%u", t ? t : "Unknown", type_id);
	return buf;
}

static bool driver_name(int fd, char *buf, size_t size)
{
	drmVersionPtr v = drmGetVersion(fd);

	if (!v)
		return false;
	snprintf(buf, size, "%s", v->name);
	drmFreeVersion(v);
	return true;
}

/* The connected connector of a device that this check is for (with the tunnel, or any in --plain; in --boot, where nobody
 * asked for it, only one of a display core of DCE whose display takes Dolby Vision), its CRTC and primary plane. Returns 1 found, 0 none, -1 an
 * error. */
static int find_output(int fd, bool plain, struct output *o, bool *any_connected)
{
	drmModeResPtr res = drmModeGetResources(fd);
	drmModePlaneResPtr pres;
	int found = 0, i;
	uint32_t k;

	if (!res)
		return -1;
	for (i = 0; i < res->count_connectors && !found; i++) {
		drmModeConnectorPtr c = drmModeGetConnectorCurrent(fd, res->connectors[i]);
		struct props pr;
		int crtc_index = -1, e;

		if (!c)
			continue;
		if (c->connection != DRM_MODE_CONNECTED || c->connector_type == DRM_MODE_CONNECTOR_WRITEBACK) {
			drmModeFreeConnector(c);
			continue;
		}
		*any_connected = true;
		if (!props_get(fd, c->connector_id, DRM_MODE_OBJECT_CONNECTOR, &pr)) {
			drmModeFreeConnector(c);
			continue;
		}
		if ((!plain && prop_find(&pr, TUNNEL_PROP) < 0) ||
		    (boot && (prop_find(&pr, "HADES_BOOT_OPTION") < 0 ||
			      !dolby_display(fd, &pr, boot_display, sizeof(boot_display))))) {
			props_free(&pr);
			drmModeFreeConnector(c);
			continue;
		}
		/* its CRTC: the one it has now, or the first that one of its encoders can drive */
		if (c->encoder_id) {
			drmModeEncoderPtr enc = drmModeGetEncoder(fd, c->encoder_id);

			if (enc) {
				for (e = 0; e < res->count_crtcs; e++)
					if (enc->crtc_id && res->crtcs[e] == enc->crtc_id)
						crtc_index = e;
				drmModeFreeEncoder(enc);
			}
		}
		for (e = 0; e < c->count_encoders && crtc_index < 0; e++) {
			drmModeEncoderPtr enc = drmModeGetEncoder(fd, c->encoders[e]);
			int n;

			if (!enc)
				continue;
			for (n = 0; n < res->count_crtcs && crtc_index < 0; n++)
				if (enc->possible_crtcs & (1u << n))
					crtc_index = n;
			drmModeFreeEncoder(enc);
		}
		if (crtc_index < 0) {
			props_free(&pr);
			drmModeFreeConnector(c);
			continue;
		}
		o->connector_id = c->connector_id;
		o->crtc_index = crtc_index;
		o->crtc_id = res->crtcs[crtc_index];
		o->cprops = pr;
		connector_name(c->connector_type, c->connector_type_id, o->connector_name, sizeof(o->connector_name));
		found = 1;
		drmModeFreeConnector(c);
	}
	if (!found) {
		drmModeFreeResources(res);
		return 0;
	}
	/* the other connectors on that CRTC now (clones): taken off it */
	for (i = 0; i < res->count_connectors; i++) {
		drmModeConnectorPtr c = drmModeGetConnectorCurrent(fd, res->connectors[i]);

		if (!c)
			continue;
		if (c->connector_id != o->connector_id && c->encoder_id) {
			drmModeEncoderPtr enc = drmModeGetEncoder(fd, c->encoder_id);

			if (enc && enc->crtc_id == o->crtc_id && o->n_clones < 16)
				o->clones[o->n_clones++] = c->connector_id;
			drmModeFreeEncoder(enc);
		}
		drmModeFreeConnector(c);
	}
	drmModeFreeResources(res);

	pres = drmModeGetPlaneResources(fd);
	if (!pres)
		return -1;
	for (k = 0; k < pres->count_planes; k++) {
		drmModePlanePtr p = drmModeGetPlane(fd, pres->planes[k]);
		struct props pp;
		uint64_t type;

		if (!p)
			continue;
		if (props_get(fd, p->plane_id, DRM_MODE_OBJECT_PLANE, &pp) && prop_value(&pp, "type", &type) &&
		    type == DRM_PLANE_TYPE_PRIMARY && (p->possible_crtcs & (1u << o->crtc_index)) && !o->plane_id) {
			o->plane_id = p->plane_id;
			o->planeprops = pp;
		} else {
			if (p->crtc_id == o->crtc_id && o->n_other_planes < 32)
				o->other_planes[o->n_other_planes++] = p->plane_id;
			props_free(&pp);
		}
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pres);
	if (!o->plane_id)
		return -1;
	if (!props_get(fd, o->crtc_id, DRM_MODE_OBJECT_CRTC, &o->crtcprops))
		return -1;
	return 1;
}

static void crc_dir(const struct output *o, char *buf, size_t size)
{
	snprintf(buf, size, "/sys/kernel/debug/dri/%u/crtc-%d/crc", o->minor, o->crtc_index);
}

static bool exists(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0;
}

/* The kernel lockdown, as /sys/kernel/security/lockdown says it: the word in brackets */
static void lockdown_state(char *buf, size_t size)
{
	char line[128] = "";
	FILE *f = fopen("/sys/kernel/security/lockdown", "r");
	char *a, *b;

	snprintf(buf, size, "unknown");
	if (!f)
		return;
	if (fgets(line, sizeof(line), f) && (a = strchr(line, '[')) && (b = strchr(a, ']'))) {
		*b = '\0';
		snprintf(buf, size, "%s", a + 1);
	}
	fclose(f);
}

/*
 * Where the kernel took the CRC of the tunnel on AMD DCE (output-check.h, linux-9889): the last record of the kernel
 * log that says it, read once the measure is over. OC_POINT_UNKNOWN where none says it.
 */
static enum oc_point crc_point = OC_POINT_UNKNOWN;

static enum oc_point crc_point_from_kernel_log(void)
{
	enum oc_point p = OC_POINT_UNKNOWN;
	char rec[2048];
	ssize_t n;
	int fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0)
		return p;
	for (;;) {
		n = read(fd, rec, sizeof(rec) - 1);
		if (n < 0 && errno == EPIPE)
			continue;	/* records overwritten while reading: go on with the next */
		if (n <= 0)
			break;		/* EAGAIN: the end of the log */
		rec[n] = '\0';
		p = oc_crc_point_line(rec, p);
	}
	close(fd);
	return p;
}

/* Whether amdgpu offers the tunnel on a display core of DCE that this PC has (amdgpu.dvbridge_dce reads so, whether the card
 * has it by itself or a person turned it on) */
static bool amdgpu_dce_on(void)
{
	char v[8] = "";
	FILE *f = fopen("/sys/module/amdgpu/parameters/dvbridge_dce", "r");

	if (!f)
		return false;
	if (!fgets(v, sizeof(v), f))
		v[0] = '\0';
	fclose(f);
	return v[0] == 'Y' || v[0] == '1';
}

/* ---- amdgpu DCE: the graphics input path of the tunnel (output-check.h, linux-9281) ---- */
static bool dce_input_write(const char *name)
{
	int fd = open(DCE_INPUT_PATH, O_WRONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0)
		return false;
	n = write(fd, name, strlen(name));
	close(fd);
	return n == (ssize_t)strlen(name);
}

static void dce_settle(void)
{
	if (dce_touched && dce_input_write(dce_final))
		dce_touched = false;
}

/* Input path k asked for: the next stream of a tunnel takes it */
static bool dce_ask(unsigned int k)
{
	static bool registered;

	if (!registered && !atexit(dce_settle))
		registered = true;
	dce_touched = true;
	return dce_input_write(oc_dce_input_name(k));
}

/* Whether the output is one of DCE's whose tunnel takes its input path from amdgpu.dvbridge_dce_input: amdgpu with
 * the tunnel offered there (amdgpu_dce_on()), the parameter, and the connector of a display core of DCE (the property
 * HADES_BOOT_OPTION, which amdgpu puts on those only) */
static bool dce_output(const struct output *o)
{
	return !strcmp(o->driver, "amdgpu") && exists(DCE_INPUT_PATH) && amdgpu_dce_on() &&
	       prop_find(&o->cprops, "HADES_BOOT_OPTION") >= 0;
}

/* The kernel log from now on: /dev/kmsg opened at its end (-1 where it cannot be) */
static int kmsg_mark(void)
{
	int fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);

	if (fd >= 0 && lseek(fd, 0, SEEK_END) < 0) {
		close(fd);
		fd = -1;
	}
	return fd;
}

/* What the kernel logged of the tunnel of CRTC crtc_id since kmsg_mark() */
static void kmsg_since(int fd, uint32_t crtc_id, struct oc_dce_log *log)
{
	char rec[2048];
	ssize_t n;

	memset(log, 0, sizeof(*log));
	if (fd < 0)
		return;
	for (;;) {
		n = read(fd, rec, sizeof(rec) - 1);
		if (n < 0 && errno == EPIPE)
			continue;	/* records overwritten while reading: go on with the next */
		if (n <= 0)
			break;		/* EAGAIN: the end of the log */
		rec[n] = '\0';
		oc_dce_log_line(rec, crtc_id, log);
	}
}

/* A small text file, whole, into buf ("" where it cannot be read) */
static void read_text(const char *path, char *buf, size_t size)
{
	FILE *f = path ? fopen(path, "r") : NULL;
	size_t n = 0;

	if (f) {
		n = fread(buf, 1, size - 1, f);
		fclose(f);
	}
	buf[n] = '\0';
}

/*
 * --restore: amdgpu.dvbridge_dce_input as the report holds it for the running kernel, the cards of amdgpu and the other
 * parameters of the driver (oc_dce_report()): the input path that it measured exact, else "none". Written only where it
 * differs, and said in the kernel log then.
 */
static int dce_restore(const char *report_path)
{
	static char report[65536];
	char system[512], params[2048], cards[1024] = "", card[256], path[128], link[256], input[32] = "", now[32];
	enum oc_dce_held held;
	const char *want, *base;
	size_t cl = 0;
	unsigned int i;

	if (!exists(DCE_INPUT_PATH))
		return 0;
	system_text(system, sizeof(system));
	params_text("amdgpu", params, sizeof(params));
	for (i = 0; i < 16; i++) {
		ssize_t n;

		snprintf(path, sizeof(path), "/sys/class/drm/card%u/device/driver", i);
		n = readlink(path, link, sizeof(link) - 1);
		if (n <= 0)
			continue;
		link[n] = '\0';
		base = strrchr(link, '/');
		if (strcmp(base ? base + 1 : link, "amdgpu") || !card_text(i, card, sizeof(card)) ||
		    cl + strlen(card) + 2 > sizeof(cards))
			continue;
		cl += (size_t)snprintf(cards + cl, sizeof(cards) - cl, "%s\n", card);
	}
	read_text(report_path, report, sizeof(report));
	held = oc_dce_report(report, system, cards, params, input, sizeof(input));
	want = held == OC_DCE_HELD_EXACT ? input : "none";
	first_line(DCE_INPUT_PATH, now, sizeof(now));
	if (!strcmp(now, want))
		return 0;
	if (!dce_input_write(want))
		return 1;
	kernel_log("amdgpu.dvbridge_dce_input=%s: %s\n", want,
		   held == OC_DCE_HELD_EXACT
			   ? "the input path that the last check of the output measured exact with this kernel, card and "
			     "parameters"
			   : "no check of the output measured an input path exact with this kernel, card and parameters; the "
			     "Dolby Vision tunnel is refused on DCE");
	return 0;
}

/* ---- the modes the tunnel takes (CTA 1080p and 2160p), in the order they are tried ---- */
struct cta {
	int w, h, clock, htotal;
	const char *name;
};

static const struct cta tunnel_modes[] = {
	{3840, 2160, 296703, 5500, "3840x2160 23.976 Hz"}, {3840, 2160, 297000, 5500, "3840x2160 24 Hz"},
	{1920, 1080, 74176, 2750, "1920x1080 23.976 Hz"},  {1920, 1080, 74250, 2750, "1920x1080 24 Hz"},
	{3840, 2160, 297000, 5280, "3840x2160 25 Hz"},     {3840, 2160, 296703, 4400, "3840x2160 29.97 Hz"},
	{3840, 2160, 297000, 4400, "3840x2160 30 Hz"},     {1920, 1080, 74250, 2640, "1920x1080 25 Hz"},
	{1920, 1080, 74176, 2200, "1920x1080 29.97 Hz"},   {1920, 1080, 74250, 2200, "1920x1080 30 Hz"},
	{1920, 1080, 148500, 2640, "1920x1080 50 Hz"},     {1920, 1080, 148352, 2200, "1920x1080 59.94 Hz"},
	{1920, 1080, 148500, 2200, "1920x1080 60 Hz"},     {3840, 2160, 594000, 5280, "3840x2160 50 Hz"},
	{3840, 2160, 593407, 4400, "3840x2160 59.94 Hz"},  {3840, 2160, 594000, 4400, "3840x2160 60 Hz"},
};

/* ---- buffers ---- */
struct buffer {
	uint32_t handle, fb, pitch;
	uint64_t size;
	uint32_t *map;
};

static bool buffer_make(int fd, uint32_t w, uint32_t h, struct buffer *b)
{
	struct drm_mode_create_dumb c = {.width = w, .height = h, .bpp = 32};
	struct drm_mode_map_dumb m = {0};
	uint32_t handles[4] = {0}, pitches[4] = {0}, offsets[4] = {0};
	void *p;

	memset(b, 0, sizeof(*b));
	if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &c))
		return false;
	b->handle = c.handle;
	b->pitch = c.pitch;
	b->size = c.size;
	handles[0] = c.handle;
	pitches[0] = c.pitch;
	if (drmModeAddFB2(fd, w, h, DRM_FORMAT_XRGB8888, handles, pitches, offsets, &b->fb, 0))
		return false;
	m.handle = c.handle;
	if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m))
		return false;
	p = mmap(NULL, (size_t)c.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)m.offset);
	if (p == MAP_FAILED)
		return false;
	b->map = p;
	return true;
}

static void buffer_free(int fd, struct buffer *b)
{
	struct drm_mode_destroy_dumb d = {.handle = b->handle};

	if (b->map)
		munmap(b->map, (size_t)b->size);
	if (b->fb)
		drmModeRmFB(fd, b->fb);
	if (b->handle)
		drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
	memset(b, 0, sizeof(*b));
}

static uint64_t seed = DEFAULT_SEED;
static bool test_corrupt;

/* The half H of the calibration, one byte a pixel, made once for the pictures of the function (OC_FN_*): filling one
 * of them then takes no hash a pixel, and the next picture is ready in a few milliseconds */
static uint8_t *half_map;

static bool half_map_make(uint32_t w, uint32_t h)
{
	uint32_t i;

	half_map = malloc((size_t)w * h);
	if (!half_map)
		return false;
	for (i = 0; i < w * h; i++)
		half_map[i] = oc_in_half(seed, i);
	return true;
}

static void buffer_fill(struct buffer *b, uint32_t w, uint32_t h, const struct oc_picture *pic)
{
	uint32_t x, y;

	if ((pic->kind == OC_FN_LEVEL || pic->kind == OC_FN_CLASS) && half_map && pic->width == w && pic->height == h) {
		for (y = 0; y < h; y++)
			oc_fn_row(pic, half_map + (size_t)y * w, y, b->map + (size_t)y * (b->pitch / 4));
		return;
	}
	for (y = 0; y < h; y++) {
		uint32_t *row = b->map + (size_t)y * (b->pitch / 4);

		for (x = 0; x < w; x++)
			row[x] = 0xff000000u | oc_pixel(pic, seed, y * w + x);
	}
	/* a test of the test: one byte of C of the first trial changed, after the picture was made */
	if (test_corrupt && pic->kind == OC_C && pic->trial == 0)
		b->map[7] ^= 0x005a0000u;
}

/* ---- flips ---- */
static uint32_t flip_sequence;
static bool flip_done;

static void on_flip(int fd, unsigned int sequence, unsigned int sec, unsigned int usec, unsigned int crtc_id,
		    void *data)
{
	(void)fd;
	(void)sec;
	(void)usec;
	(void)crtc_id;
	(void)data;
	flip_sequence = sequence;
	flip_done = true;
}

static int wait_flip(int fd)
{
	drmEventContext ev = {.version = 3, .page_flip_handler2 = on_flip};
	struct pollfd p = {.fd = fd, .events = POLLIN};
	int n;

	while (!flip_done) {
		n = poll(&p, 1, WAIT_MS);
		if (n <= 0)
			return n == 0 ? -ETIMEDOUT : -errno;
		if (drmHandleEvent(fd, &ev))
			return -EIO;
	}
	return 0;
}

/* Show the buffer (the same mode and settings): returns the vblank sequence of the flip, or <0 */
static int64_t show(struct output *o, uint32_t fb)
{
	drmModeAtomicReqPtr req = drmModeAtomicAlloc();
	int r, tries = 0;

	if (!req)
		return -ENOMEM;
	add(req, o->plane_id, &o->planeprops, "FB_ID", fb);
	flip_done = false;
	do {
		r = drmModeAtomicCommit(o->fd, req, DRM_MODE_PAGE_FLIP_EVENT | DRM_MODE_ATOMIC_NONBLOCK, NULL);
		if (r == -EBUSY)
			usleep(5000);
	} while (r == -EBUSY && ++tries < 200);
	drmModeAtomicFree(req);
	if (r)
		return r;
	r = wait_flip(o->fd);
	if (r)
		return r;
	return flip_sequence;
}

/* ---- the CRC entries ---- */
struct entry {
	bool has_frame;
	uint32_t frame;
	unsigned int n;
	uint32_t v[OC_MAX_VALUES];
};

/* One entry from the data file: 1, 0 none within the wait, <0 an error */
static int crc_read(int fd, struct entry *e)
{
	char line[16 + 11 * OC_MAX_VALUES + 8], *s, *end;
	struct pollfd p = {.fd = fd, .events = POLLIN};
	ssize_t n;

	for (;;) {
		n = read(fd, line, sizeof(line) - 1);
		if (n > 0)
			break;
		if (n == 0)
			return -ENODATA;
		if (errno != EAGAIN)
			return -errno;
		n = poll(&p, 1, WAIT_MS);
		if (n == 0)
			return 0;
		if (n < 0)
			return -errno;
	}
	line[n] = '\0';
	memset(e, 0, sizeof(*e));
	if (!strncmp(line, "XXXXXXXXXX", 10)) {
		s = line + 10;
	} else {
		e->frame = (uint32_t)strtoul(line, &end, 16);
		if (end == line)
			return -EPROTO;
		e->has_frame = true;
		s = end;
	}
	while (e->n < OC_MAX_VALUES) {
		unsigned long v = strtoul(s, &end, 16);

		if (end == s)
			break;
		e->v[e->n++] = (uint32_t)v;
		s = end;
	}
	return e->n ? 1 : -EPROTO;
}

static bool same_values(const struct entry *a, const struct entry *b)
{
	return a->n == b->n && !memcmp(a->v, b->v, a->n * sizeof(a->v[0]));
}

static void to_crc(const struct entry *e, struct oc_crc *c)
{
	memset(c, 0, sizeof(*c));
	memcpy(c->v, e->v, e->n * sizeof(e->v[0]));
	c->measured = true;
}

static time_t started, deadline;

static bool over_time(void)
{
	return time(NULL) > deadline;
}

/* ---- the GAMMA_LUT of the tests (on vkms): a pipe that is not the identity ---- */
static int gamma_blob(struct output *o, const char *kind, uint32_t *blob)
{
	uint64_t size = 256;
	struct drm_color_lut *lut;
	uint64_t i, n;
	int r;

	prop_value(&o->crtcprops, "GAMMA_LUT_SIZE", &size);
	n = size ? size : 256;
	lut = calloc(n, sizeof(*lut));
	if (!lut)
		return -ENOMEM;
	for (i = 0; i < n; i++) {
		double x = n > 1 ? (double)i / (double)(n - 1) : 0, y = x;
		unsigned int v8 = (unsigned int)lround(x * 255.0);

		if (!strcmp(kind, "identity"))
			y = x;
		else if (!strcmp(kind, "invert"))
			y = 1.0 - x;
		else if (!strcmp(kind, "curve"))
			y = pow(x, 2.2);
		else if (!strcmp(kind, "trunc1"))
			y = (v8 & ~1u) / 255.0;
		else if (!strcmp(kind, "limited"))
			y = (16.0 + 219.0 * x) / 255.0;
		else {
			free(lut);
			return -EINVAL;
		}
		lut[i].red = lut[i].green = lut[i].blue = (uint16_t)lround(y * 65535.0);
	}
	r = drmModeCreatePropertyBlob(o->fd, lut, n * sizeof(*lut), blob);
	free(lut);
	return r;
}

/* What the check sets on the connector for its test pictures (an entry of an enum, or a number), and gives back as it was
 * found at its end: nothing else puts it back. The console sets a mode and no such property, and Kodi leaves what it
 * finds, so that a display which needs limited range got "Full" for the whole start (issue #79). */
static const struct {
	const char *name;
	const char *entry;
	uint64_t value;
} connector_own[] = {
	{"max bpc", NULL, 8},
	{"Colorspace", "Default", 0},
	{"Broadcast RGB", "Full", 0},
	{"underscan", "off", 0},
	{"underscan hborder", NULL, 0},
	{"underscan vborder", NULL, 0},
	{"scaling mode", "None", 0},
};
#define CONNECTOR_OWN (sizeof(connector_own) / sizeof(connector_own[0]))

/* The request that gives the output back at the end of the check: the output off, without the tunnel and its test
 * picture, and the connector as it was found (o->cprops, read before the check set anything). The HDR metadata found is
 * a blob that may be gone since: none. The console, or Kodi, turns the output on in the mode it wants. */
static drmModeAtomicReqPtr give_back_request(struct output *o)
{
	drmModeAtomicReqPtr req = drmModeAtomicAlloc();
	uint64_t v;
	unsigned int i;

	if (!req)
		return NULL;
	add(req, o->crtc_id, &o->crtcprops, "ACTIVE", 0);
	add(req, o->connector_id, &o->cprops, TUNNEL_PROP, 0);
	add(req, o->connector_id, &o->cprops, LOW_LATENCY_PROP, 0);
	add(req, o->connector_id, &o->cprops, "HDR_OUTPUT_METADATA", 0);
	for (i = 0; i < CONNECTOR_OWN; i++)
		if (prop_value(&o->cprops, connector_own[i].name, &v))
			add(req, o->connector_id, &o->cprops, connector_own[i].name, v);
	return req;
}

static void give_back(struct output *o)
{
	drmModeAtomicReqPtr req = give_back_request(o);
	int n = req ? drmModeAtomicCommit(o->fd, req, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL) : -ENOMEM;

	drmModeAtomicFree(req);
	if (n)
		say("the output was not given back as it was found: %s\n", strerror(-n));
}

/* The request that sets the mode, the tunnel and the first buffer. Every setting the tunnel needs to be byte
 * exact (amdgpu_dm_dvbridge_check_scanout(), the i915 rule): "max bpc" 8, the default colorimetry, no HDR
 * metadata, full range, no underscan, no CTM, no LUT, no VRR, the primary plane alone, unscaled. */
static drmModeAtomicReqPtr mode_request(struct output *o, uint32_t mode_blob, uint32_t fb, bool plain,
					uint32_t gamma)
{
	drmModeAtomicReqPtr req = drmModeAtomicAlloc();
	uint64_t v;
	unsigned int i;
	const uint32_t w = o->mode.hdisplay, h = o->mode.vdisplay;

	if (!req)
		return NULL;
	add(req, o->connector_id, &o->cprops, "CRTC_ID", o->crtc_id);
	if (!plain) {
		add(req, o->connector_id, &o->cprops, TUNNEL_PROP, 1);
		add(req, o->connector_id, &o->cprops, LOW_LATENCY_PROP, o->low_latency ? 1 : 0);
	}
	add(req, o->connector_id, &o->cprops, "HDR_OUTPUT_METADATA", 0);
	for (i = 0; i < CONNECTOR_OWN; i++) {
		v = connector_own[i].value;
		if (!connector_own[i].entry || prop_enum(&o->cprops, connector_own[i].name, connector_own[i].entry, &v))
			add(req, o->connector_id, &o->cprops, connector_own[i].name, v);
	}
	for (i = 0; i < o->n_clones; i++) {
		struct props cp;

		if (props_get(o->fd, o->clones[i], DRM_MODE_OBJECT_CONNECTOR, &cp)) {
			add(req, o->clones[i], &cp, "CRTC_ID", 0);
			props_free(&cp);
		}
	}

	add(req, o->crtc_id, &o->crtcprops, "MODE_ID", mode_blob);
	add(req, o->crtc_id, &o->crtcprops, "ACTIVE", 1);
	add(req, o->crtc_id, &o->crtcprops, "GAMMA_LUT", gamma);
	add(req, o->crtc_id, &o->crtcprops, "DEGAMMA_LUT", 0);
	add(req, o->crtc_id, &o->crtcprops, "CTM", 0);
	add(req, o->crtc_id, &o->crtcprops, "VRR_ENABLED", 0);

	add(req, o->plane_id, &o->planeprops, "FB_ID", fb);
	add(req, o->plane_id, &o->planeprops, "CRTC_ID", o->crtc_id);
	add(req, o->plane_id, &o->planeprops, "SRC_X", 0);
	add(req, o->plane_id, &o->planeprops, "SRC_Y", 0);
	add(req, o->plane_id, &o->planeprops, "SRC_W", (uint64_t)w << 16);
	add(req, o->plane_id, &o->planeprops, "SRC_H", (uint64_t)h << 16);
	add(req, o->plane_id, &o->planeprops, "CRTC_X", 0);
	add(req, o->plane_id, &o->planeprops, "CRTC_Y", 0);
	add(req, o->plane_id, &o->planeprops, "CRTC_W", w);
	add(req, o->plane_id, &o->planeprops, "CRTC_H", h);
	add(req, o->plane_id, &o->planeprops, "rotation", DRM_MODE_ROTATE_0);
	add(req, o->plane_id, &o->planeprops, "alpha", 0xffff);
	add(req, o->plane_id, &o->planeprops, "COLOR_PIPELINE", 0);
	for (i = 0; i < o->n_other_planes; i++) {
		struct props pp;

		if (props_get(o->fd, o->other_planes[i], DRM_MODE_OBJECT_PLANE, &pp)) {
			add(req, o->other_planes[i], &pp, "FB_ID", 0);
			add(req, o->other_planes[i], &pp, "CRTC_ID", 0);
			props_free(&pp);
		}
	}
	return req;
}

/* ---- the measure ---- */
struct run {
	struct output *o;
	struct buffer buf[BUFFERS];
	unsigned int next;
	int crc_fd;
	int offset;		/* frame of the CRC entry of a picture - sequence of its flip */
	unsigned int values;
	unsigned int pictures;
	unsigned int skipped;	/* entries whose frame came after the one expected */
	unsigned int fn_pictures, fn_skipped;	/* the same, for the pictures of the function */
	struct oc_measure m;
	struct entry last;
	char fail[256];
};

/* The measure as before the first picture (another input path of DCE is measured from the start) */
static void run_reset(struct run *r)
{
	memset(&r->m, 0, sizeof(r->m));
	memset(&r->last, 0, sizeof(r->last));
	r->offset = 0;
	r->values = 0;
	r->pictures = 0;
	r->skipped = 0;
	r->fn_pictures = 0;
	r->fn_skipped = 0;
	r->fail[0] = '\0';
}

/*
 * amdgpu DCE: the tunnel made again with input path k (output-check.h), which the kernel reads only when it makes the
 * stream: the CRTC off, the path asked for, the CRTC on again in the same mode showing Z, then "none" asked for again (the
 * stream holds its path); the CRC closed before and opened again after (crc_data), the measure reset, and the kernel log
 * of the change of mode from *kfd. 0, or <0.
 */
static int dce_again(struct run *r, unsigned int k, uint32_t mblob, uint32_t gblob, const char *crc_data, int *kfd)
{
	struct output *o = r->o;
	struct oc_picture z = {.kind = OC_Z};
	drmModeAtomicReqPtr req;
	int n;

	if (r->crc_fd >= 0)
		close(r->crc_fd);
	r->crc_fd = -1;
	run_reset(r);
	req = drmModeAtomicAlloc();
	if (!req)
		return -ENOMEM;
	add(req, o->crtc_id, &o->crtcprops, "ACTIVE", 0);
	n = drmModeAtomicCommit(o->fd, req, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL);
	drmModeAtomicFree(req);
	if (n)
		return n;
	if (!dce_ask(k))
		return -EIO;
	if (*kfd >= 0)
		close(*kfd);
	*kfd = kmsg_mark();
	buffer_fill(&r->buf[0], o->mode.hdisplay, o->mode.vdisplay, &z);
	r->next = 1;
	req = mode_request(o, mblob, r->buf[0].fb, false, gblob);
	n = req ? drmModeAtomicCommit(o->fd, req, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL) : -ENOMEM;
	drmModeAtomicFree(req);
	dce_input_write("none");
	if (n)
		return n;
	r->crc_fd = open(crc_data, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	return r->crc_fd < 0 ? -errno : 0;
}

/* The CRCs of a picture just flipped at sequence s: the first entry from frame s + offset on, and the next one,
 * which must be equal for the picture to hold (oc_hold() judges them). */
static int measure_after(struct run *r, uint32_t s, struct oc_crc *first, struct oc_crc *second)
{
	struct entry e, f;
	uint32_t target = s + (uint32_t)r->offset;
	int k;

	for (k = 0; k < 64; k++) {
		int n = crc_read(r->crc_fd, &e);

		if (n <= 0)
			return n ? n : -ETIMEDOUT;
		if (!e.has_frame || e.n != r->values)
			return -EPROTO;
		if ((int32_t)(e.frame - target) >= 0)
			break;
	}
	if (k == 64)
		return -ETIMEDOUT;
	if (e.frame != target)
		r->skipped++;
	for (k = 0; k < 64; k++) {
		int n = crc_read(r->crc_fd, &f);

		if (n <= 0)
			return n ? n : -ETIMEDOUT;
		if (!f.has_frame || f.n != r->values)
			return -EPROTO;
		if ((int32_t)(f.frame - e.frame) > 0)
			break;
	}
	if (k == 64)
		return -ETIMEDOUT;
	to_crc(&e, first);
	to_crc(&f, second);
	r->last = f;
	return 0;
}

/* A picture drawn into the next buffer and flipped: the sequence of its flip, or <0 */
static int64_t show_picture(struct run *r, const struct oc_picture *pic)
{
	struct buffer *b = &r->buf[r->next];
	int64_t s;

	if (over_time())
		return -ETIMEDOUT;
	r->next = (r->next + 1) % BUFFERS;
	buffer_fill(b, r->o->mode.hdisplay, r->o->mode.vdisplay, pic);
	s = show(r->o, b->fb);
	if (s >= 0)
		r->pictures++;
	return s;
}

/*
 * A picture held until its two frames agree (oc_hold(), output-check.h), from showing `from` on. Each showing after
 * the first comes after another picture (Z, or D for Z itself), so that a change of picture comes before it, as before
 * the first: a pipe that changes the first frame after a change does it again, and a disturbed measure, as a rule, not.
 */
static int show_held(struct run *r, const struct oc_picture *pic, unsigned int from, struct oc_crc *out)
{
	unsigned int showing;

	for (showing = from;; showing++) {
		struct oc_crc first, second;
		int64_t s;
		int n;

		if (showing) {
			const struct oc_picture between = {.kind = pic->kind == OC_Z ? OC_D : OC_Z};

			s = show_picture(r, &between);
			if (s < 0)
				return (int)s;
		}
		s = show_picture(r, pic);
		if (s < 0)
			return (int)s;
		n = measure_after(r, (uint32_t)s, &first, &second);
		if (n)
			return n;
		if (oc_hold(&r->m, showing, &first, &second, out) != OC_HOLD_AGAIN)
			return 0;
	}
}

static int picture(struct run *r, const struct oc_picture *pic, struct oc_crc *out)
{
	return show_held(r, pic, 0, out);
}

/* The CRC of a picture of the function (output-check.h): the first entry from frame s + offset on. Nothing is flipped
 * before it is read, so a later entry is of the same picture; whether the CRC of a held picture repeats was measured
 * on the pictures of the check. Older entries are passed over, up to the 128 that DRM keeps. */
static int measure_one(struct run *r, uint32_t s, struct oc_crc *out)
{
	struct entry e;
	uint32_t target = s + (uint32_t)r->offset;
	int k;

	for (k = 0; k < 256; k++) {
		int n = crc_read(r->crc_fd, &e);

		if (n <= 0)
			return n ? n : -ETIMEDOUT;
		if (!e.has_frame || e.n != r->values)
			return -EPROTO;
		if ((int32_t)(e.frame - target) >= 0)
			break;
	}
	if (k == 256)
		return -ETIMEDOUT;
	if (e.frame != target)
		r->fn_skipped++;
	to_crc(&e, out);
	return 0;
}

static int fn_picture(struct run *r, const struct oc_picture *pic, struct oc_crc *out)
{
	struct buffer *b = &r->buf[r->next];
	int64_t s;

	if (over_time())
		return -ETIMEDOUT;
	r->next = (r->next + 1) % BUFFERS;
	buffer_fill(b, r->o->mode.hdisplay, r->o->mode.vdisplay, pic);
	s = show(r->o, b->fb);
	if (s < 0)
		return (int)s;
	r->fn_pictures++;
	return measure_one(r, (uint32_t)s, out);
}

/* The pictures of the function: each value on H, 0 again (so that the 256 values are judged also where time runs out
 * among the classes), then 15 values on each class */
static int fn_all(struct run *r, struct oc_fn_measure *fm)
{
	struct oc_picture p = {.kind = OC_FN_LEVEL, .width = r->o->mode.hdisplay, .height = r->o->mode.vdisplay};
	unsigned int v, c, k;
	int n;

	for (v = 0; v < OC_FN_VALUES; v++) {
		p.value = v;
		if ((n = fn_picture(r, &p, &fm->level[v])))
			return n;
	}
	p.value = 0;
	if ((n = fn_picture(r, &p, &fm->zero_end)))
		return n;
	p.kind = OC_FN_CLASS;
	for (c = 0; c < OC_FN_CLASSES; c++)
		for (k = 1; k < OC_FN_CLASS_VALUES; k++) {
			p.cls = c;
			p.value = oc_fn_class_value(k);
			if ((n = fn_picture(r, &p, &fm->cls[c][k])))
				return n;
		}
	return 0;
}

static const char *errname(int e)
{
	return strerror(e < 0 ? -e : e);
}

/* Z after the change of mode: entries dropped first (a driver may give one of the frame before), then six
 * read; then the offset between a flip and the entry of its frame, from the first picture that follows. */
static int start_measure(struct run *r)
{
	struct entry e, prev;
	struct oc_picture a0 = {.kind = OC_A, .trial = 0};
	struct buffer *b;
	int64_t s;
	int k, n;
	unsigned int round;

	for (k = 0; k < 4; k++) {
		n = crc_read(r->crc_fd, &e);
		if (n <= 0) {
			snprintf(r->fail, sizeof(r->fail), "no CRC entry after the change of mode (%s)",
				 n ? errname(n) : "none within the wait");
			return n ? n : -ETIMEDOUT;
		}
	}
	if (!e.has_frame) {
		snprintf(r->fail, sizeof(r->fail), "the driver gives its CRC entries without a frame number");
		return -EPROTO;
	}
	r->values = e.n;
	r->m.values = e.n;
	prev = e;
	/* rounds of six, read again where one changed (oc_z_round(), output-check.h) */
	for (round = 0;; round++) {
		unsigned int entries = 0, changes = 0;

		for (k = 0; k < 6; k++) {
			n = crc_read(r->crc_fd, &e);
			if (n <= 0 || e.n != r->values) {
				snprintf(r->fail, sizeof(r->fail), "Z: CRC entries stopped (%s)",
					 n < 0 ? errname(n) : "none within the wait");
				return n < 0 ? n : -ETIMEDOUT;
			}
			entries++;
			if (!same_values(&e, &prev))
				changes++;
			prev = e;
		}
		if (!oc_z_round(&r->m, round, entries, changes))
			break;
	}
	to_crc(&e, &r->m.z);

	/* the offset: the first entry unlike Z after A0 is flipped */
	b = &r->buf[r->next];
	r->next = (r->next + 1) % BUFFERS;
	buffer_fill(b, r->o->mode.hdisplay, r->o->mode.vdisplay, &a0);
	s = show(r->o, b->fb);
	if (s < 0) {
		snprintf(r->fail, sizeof(r->fail), "the first flip failed (%s)", errname((int)s));
		return (int)s;
	}
	r->pictures++;
	for (k = 0; k < 16; k++) {
		n = crc_read(r->crc_fd, &e);
		if (n <= 0) {
			snprintf(r->fail, sizeof(r->fail), "no CRC entry after the first flip");
			return n ? n : -ETIMEDOUT;
		}
		if (!same_values(&e, &prev))
			break;
		prev = e;
	}
	if (k == 16) {
		/* the CRC does not follow the picture: every picture is measured all the same, at the frame
		 * of its flip, and the judgement says so (OC_R_CONSTANT) */
		struct oc_crc first, second;

		r->offset = 0;
		n = measure_after(r, (uint32_t)s, &first, &second);
		if (!n && oc_hold(&r->m, 0, &first, &second, &r->m.a[0]) == OC_HOLD_AGAIN)
			n = show_held(r, &a0, 1, &r->m.a[0]);
		if (n)
			snprintf(r->fail, sizeof(r->fail), "no CRC entry after the first flip");
		return n;
	}
	r->offset = (int)(int32_t)(e.frame - (uint32_t)s);
	if (r->offset < -1 || r->offset > 4) {
		snprintf(r->fail, sizeof(r->fail), "the CRC of a flip came %d frames after it", r->offset);
		return -EPROTO;
	}
	/* that entry is A0's; the next one must be equal (A0 is shown again where it is not: oc_hold()) */
	{
		struct entry f;
		struct oc_crc first, second;

		for (k = 0; k < 64; k++) {
			n = crc_read(r->crc_fd, &f);
			if (n <= 0)
				return n ? n : -ETIMEDOUT;
			if (!f.has_frame || f.n != r->values)
				return -EPROTO;
			if ((int32_t)(f.frame - e.frame) > 0)
				break;
		}
		if (k == 64)
			return -ETIMEDOUT;
		to_crc(&e, &first);
		to_crc(&f, &second);
		if (oc_hold(&r->m, 0, &first, &second, &r->m.a[0]) == OC_HOLD_AGAIN)
			return show_held(r, &a0, 1, &r->m.a[0]);
	}
	return 0;
}

static int all_pictures(struct run *r)
{
	unsigned int t, c, b, s;
	int n;

	for (t = 0; t < OC_TRIALS; t++) {
		struct oc_picture a = {.kind = OC_A, .trial = t}, bb = {.kind = OC_B, .trial = t},
				  cc = {.kind = OC_C, .trial = t};

		if (t > 0 && (n = picture(r, &a, &r->m.a[t])))
			return n;
		if ((n = picture(r, &bb, &r->m.b[t])) || (n = picture(r, &cc, &r->m.c[t])))
			return n;
	}
	{
		struct oc_picture d = {.kind = OC_D}, e = {.kind = OC_E}, f = {.kind = OC_F};

		if ((n = picture(r, &d, &r->m.d)) || (n = picture(r, &e, &r->m.e)) || (n = picture(r, &f, &r->m.f)))
			return n;
	}
	for (c = 0; c < 3; c++) {
		struct oc_picture a = {.kind = OC_ONE_A, .channel = c}, bb = {.kind = OC_ONE_B, .channel = c},
				  cc = {.kind = OC_ONE_C, .channel = c};

		if ((n = picture(r, &a, &r->m.one_a[c])) || (n = picture(r, &bb, &r->m.one_b[c])) ||
		    (n = picture(r, &cc, &r->m.one_c[c])))
			return n;
	}
	for (c = 0; c < 3; c++)
		for (b = 0; b < 8; b++) {
			struct oc_picture q = {.kind = OC_BIT, .channel = c, .bit = b};

			if ((n = picture(r, &q, &r->m.bits[c][b][0])))
				return n;
			if (!memcmp(r->m.bits[c][b][0].v, r->m.z.v, sizeof(r->m.z.v))) {
				q.variant = 1;
				if ((n = picture(r, &q, &r->m.bits[c][b][1])))
					return n;
			}
		}
	/* the sets that a widening keeps linear (output-check.h), before Z again at the end */
	for (s = 0; s < OC_SETS; s++) {
		struct oc_picture zs = {.kind = OC_STEP_Z, .set = s};

		if ((n = picture(r, &zs, &r->m.step_z[s])))
			return n;
		for (t = 0; t < OC_TRIALS; t++) {
			struct oc_picture a = {.kind = OC_STEP_A, .set = s, .trial = t},
					  bb = {.kind = OC_STEP_B, .set = s, .trial = t},
					  cc = {.kind = OC_STEP_C, .set = s, .trial = t};

			if ((n = picture(r, &a, &r->m.step_a[s][t])) || (n = picture(r, &bb, &r->m.step_b[s][t])) ||
			    (n = picture(r, &cc, &r->m.step_c[s][t])))
				return n;
		}
	}
	{
		struct oc_picture z = {.kind = OC_Z};

		if ((n = picture(r, &z, &r->m.z_end)))
			return n;
	}
	return 0;
}

static void say_crc(const char *name, const struct oc_crc *c, unsigned int values)
{
	unsigned int i;

	say("crc %s:", name);
	if (!c->measured) {
		say(" not measured\n");
		return;
	}
	for (i = 0; i < values; i++)
		say(" %08" PRIx32, c->v[i]);
	say("\n");
}

/* The values of a mask, each with the components whose bits change it ("value 0 (red)"), into buf */
static void value_names(uint32_t mask, const struct oc_result *res, unsigned int values, char *buf, size_t size)
{
	size_t len = 0;
	unsigned int i, c;

	buf[0] = '\0';
	for (i = 0; i < values; i++) {
		size_t before;

		if (!(mask & (1u << i)))
			continue;
		len += (size_t)snprintf(buf + len, size > len ? size - len : 0, "%svalue %u (", len ? ", " : "", i);
		before = len;
		for (c = 0; c < 3; c++)
			if (res->changed_values[c] & (1u << i))
				len += (size_t)snprintf(buf + len, size > len ? size - len : 0, "%s%s",
							len > before ? "+" : "", oc_channel_name(c));
		if (len == before)
			len += (size_t)snprintf(buf + len, size > len ? size - len : 0, "no component");
		len += (size_t)snprintf(buf + len, size > len ? size - len : 0, ")");
		if (len >= size)
			break;
	}
}

/* Where the relation broke: by value of the CRC, and one component of the input at a time (output-check.h);
 * each value is named by the components whose bits change it, as measured (one value: all three) */
static void where_text(const struct oc_result *res, unsigned int values)
{
	char all[256], one[3][256], line[512];
	unsigned int c;

	value_names(res->values_broken, res, values, all, sizeof(all));
	say("exactness by value of the CRC (every component changed): %s\n",
	    res->values_broken ? all : "every value holds");
	for (c = 0; c < 3; c++)
		value_names(res->channel_broken[c], res, values, one[c], sizeof(one[c]));
	say("exactness, one component changed at a time: red: %s%s; green: %s%s; blue: %s%s\n",
	    res->channel_broken[0] ? "breaks in " : "holds", res->channel_broken[0] ? one[0] : "",
	    res->channel_broken[1] ? "breaks in " : "holds", res->channel_broken[1] ? one[1] : "",
	    res->channel_broken[2] ? "breaks in " : "holds", res->channel_broken[2] ? one[2] : "");
	if (!res->values_broken && !res->channel_broken[0] && !res->channel_broken[1] && !res->channel_broken[2])
		return;
	snprintf(line, sizeof(line),
		 "where: every component changed: %#x; red alone: %#x, green alone: %#x, blue alone: %#x (bit i: value "
		 "i of the CRC; red, green, blue change %#x, %#x, %#x)\n",
		 res->values_broken, res->channel_broken[0], res->channel_broken[1], res->channel_broken[2],
		 res->changed_values[0], res->changed_values[1], res->changed_values[2]);
	kernel_log("%s", line);
}

/*
 * The sets that a widening keeps linear (output-check.h): how each held, and what a change found by the exactness
 * relation alone fits. The fit goes to the kernel log as well.
 */
static void steps_text(const struct oc_result *res, unsigned int values)
{
	static const char *const set_name[OC_SETS] = {"values k * 0x11 (16 a component)",
						      "values k * 0x55 (4 a component)"};
	char line[512], broken_at[OC_SETS][256];
	const char *fit = NULL;
	unsigned int s;

	if (!res->steps_measured) {
		say("exactness on values that a widening of 8 bits keeps linear: not measured\n");
		return;
	}
	for (s = 0; s < OC_SETS; s++)
		value_names(res->steps_broken[s], res, values, broken_at[s], sizeof(broken_at[s]));
	say("exactness on values that a widening of 8 bits keeps linear: %s: %u of %u trials hold%s%s; %s: %u of %u "
	    "trials hold%s%s\n",
	    set_name[0], OC_TRIALS - res->steps_failed[0], OC_TRIALS, res->steps_failed[0] ? ", breaks in " : "",
	    res->steps_failed[0] ? broken_at[0] : "", set_name[1], OC_TRIALS - res->steps_failed[1], OC_TRIALS,
	    res->steps_failed[1] ? ", breaks in " : "", res->steps_failed[1] ? broken_at[1] : "");
	switch (res->fit) {
	case OC_FIT_NONE:
		return;
	case OC_FIT_WIDENING_12:
		if (crc_point == OC_POINT_DCE_FORMATTER)
			fit = "values that a widening keeps linear went through, others did not; the CRC was taken "
			      "after the formatter, so the bytes that go to the HDMI encoder change";
		else
			fit = "a widening of each 8-bit component to 12 bits by scaling, in the pipe before the CRC: the "
			      "8 bits that a formatter after the CRC keeps would be those drawn (on AMD DCE the CRC is "
			      "taken before the formatter); not a change of those 8 bits by a curve, a gain or a range";
		break;
	case OC_FIT_WIDENING_10:
		fit = "a widening of each 8-bit component to 10 bits by scaling, or a range conversion (16 to 235)";
		break;
	case OC_FIT_VALUES:
		fit = "a change of the 8 bits of a component (a curve, a gain or a rounding of each), not a widening "
		      "alone";
		break;
	}
	say("what the change fits: %s\n", fit);
	snprintf(line, sizeof(line), "fits: %s (k * 0x11: %u of %u trials hold, k * 0x55: %u of %u)\n",
		 res->fit == OC_FIT_WIDENING_12   ? "a widening to 12 bits, the 8 bits kept"
		 : res->fit == OC_FIT_WIDENING_10 ? "a widening to 10 bits, or a range"
						  : "a change of the 8 bits",
		 OC_TRIALS - res->steps_failed[0], OC_TRIALS, OC_TRIALS - res->steps_failed[1], OC_TRIALS);
	kernel_log("%s", line);
}

/* The four lines of a result (finish()), kept until the report says which counts */
struct head {
	const char *result, *summary;
	char reason[256], meaning[1024];
};

static void head_set(struct head *h, const char *result, const char *reason, const char *summary, const char *meaning)
{
	h->result = result;
	h->summary = summary;
	snprintf(h->reason, sizeof(h->reason), "%s", reason);
	snprintf(h->meaning, sizeof(h->meaning), "%s", meaning);
}

static void verdict_text(const struct oc_result *res, const struct run *r, struct head *h)
{
	char reason[256] = "", lost[512] = "";
	size_t len = 0, ll = 0;
	unsigned int c, b;
	static const struct {
		unsigned int bit;
		const char *name;
	} names[] = {{OC_R_UNSTABLE, "unstable"},       {OC_R_DRIFT, "drift"},
		     {OC_R_CRC_NOT_LINEAR, "crc-not-linear"}, {OC_R_TRANSFORMED, "transformed"},
		     {OC_R_BIT_LOST, "bit-lost"},       {OC_R_CONSTANT, "constant"},
		     {OC_R_INCOMPLETE, "incomplete"}};

	for (c = 0; c < sizeof(names) / sizeof(names[0]); c++)
		if (res->reasons & names[c].bit)
			len += (size_t)snprintf(reason + len, sizeof(reason) - len, "%s%s", len ? "," : "",
						names[c].name);
	if (!len)
		snprintf(reason, sizeof(reason), "none");
	for (c = 0; c < 3; c++)
		for (b = 0; b < 8; b++)
			if (res->lost_bits & (1u << (8 * c + b)))
				ll += (size_t)snprintf(lost + ll, sizeof(lost) - ll, "%sbit %u of %s", ll ? ", " : "", b,
						       oc_channel_name(c));
	if (crc_point == OC_POINT_DCE_FORMATTER)
		say("where the CRC is taken: after the formatter, the last stage of the display pipe before the HDMI "
		    "encoder (the formatter's own CRC)\n");
	else if (crc_point == OC_POINT_DCE_CRTC)
		say("where the CRC is taken: in the CRTC, before the formatter (amdgpu.dvbridge_dce_crc=0): what the "
		    "formatter does is not measured\n");
	say("pictures: %u shown, each held for two frames or more (CRC entries a frame %d after the flip; %u "
	    "entries came later than expected)\n",
	    r->pictures, r->offset, r->skipped);
	say("stability: Z held for %u entries, %u changes; %u pictures held, %u changed between their two "
	    "frames each of the %u times they were shown; Z at the end %s Z at the start\n",
	    r->m.z_entries, r->m.z_changes, r->m.held, r->m.held_changes, OC_SHOWINGS,
	    memcmp(r->m.z.v, r->m.z_end.v, sizeof(r->m.z.v)) ? "unlike" : "like");
	/* (the stability measured again: output-check.h, oc_hold()) */
	say("measured again: %u showings of a picture changed between their two frames and it was shown again (%u "
	    "pictures then held); Z read in %u round%s of entries (%u changes in the rounds before the last)\n",
	    r->m.showings_changed, r->m.held_repeated, r->m.z_rounds, r->m.z_rounds == 1 ? "" : "s",
	    r->m.z_round_changes);
	say("calibration (changes on two separate halves of the pixels): %s\n",
	    res->reasons & OC_R_CRC_NOT_LINEAR ? "the relation does not hold" : "the relation holds");
	say("exactness (changes on the same pixels): %u of %u trials hold\n", OC_TRIALS - res->trials_failed,
	    OC_TRIALS);
	say("bits: %s\n", ll ? lost : "each of the 24 bits of a pixel changes the CRC");
	say("values changed by the bits of red, green and blue: %#x, %#x, %#x\n", res->changed_values[0],
	    res->changed_values[1], res->changed_values[2]);
	where_text(res, r->values);
	steps_text(res, r->values);

	switch (res->verdict) {
	case OC_EXACT:
		head_set(h, "exact", reason,
		       "the graphics card passed the bytes of the test pictures through its display pipe unchanged, "
		       "as its own CRC of the output measured them",
		       "what Hades draws for Dolby Vision leaves the display pipe of this card as it was drawn. It "
		       "does not test the HDMI encoder, the cable or the display.");
		break;
	case OC_NOT_EXACT:
		if (res->reasons & (OC_R_UNSTABLE | OC_R_DRIFT))
			head_set(h, "not-exact", reason,
			       "the output of the card changed between frames of the same picture, also when it was "
			       "shown again",
			       "the display pipe does not pass the bytes through as they are (a dither in time, "
			       "for example): a Dolby Vision display cannot read its metadata from them, and shows "
			       "black or wrong colours.");
		else if (res->fit == OC_FIT_WIDENING_12 && crc_point != OC_POINT_DCE_FORMATTER)
			/* still "not-exact" for Kodi: Dolby Vision stays converted to HDR10 on this output */
			head_set(h, "not-exact", reason,
			       "the card's CRC saw the test pictures changed, in a way that fits only a widening of each "
			       "component to 12 bits inside its display pipe",
			       "the check cannot tell whether the bytes that leave the card change: a card that takes its "
			       "CRC before its formatter (AMD DCE: Radeon RX 400, RX 500 and Vega) measures the 12 bits "
			       "inside the pipe, of which the formatter keeps the 8 that were drawn. Dolby Vision stays "
			       "converted to HDR10 on this output.");
		else if (res->reasons & OC_R_TRANSFORMED)
			head_set(h, "not-exact", reason,
			       "the card changed the bytes of the test pictures on their way out",
			       "the display pipe converts them (a colour conversion, a curve, a range or a "
			       "rounding): a Dolby Vision display cannot read its metadata from them, and shows "
			       "black or wrong colours.");
		else
			head_set(h, "not-exact", reason, "some bits of the test pictures did not reach the output",
			       "the display pipe drops them (a truncation): a Dolby Vision display cannot read its "
			       "metadata from what is left, and shows black or wrong colours.");
		break;
	case OC_NOT_JUDGED:
		head_set(h, "not-judged", reason,
		       res->reasons & OC_R_CONSTANT ? "the CRC of the card did not change with the picture"
		       : res->reasons & OC_R_INCOMPLETE
			       ? "not every test picture could be measured"
			       : "the CRC of this driver does not behave as a CRC over the bits of the picture",
		       "this check cannot tell whether the output is exact on this card.");
		break;
	}
}

/* ---- the function of each component (output-check.h): the lines of the report, and its table ---- */
static const char *fn_out;
static char *fn_table;
static size_t fn_table_len, fn_table_size;

static void fn_put(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void fn_put(const char *fmt, ...)
{
	va_list ap;
	int n;

	if (!fn_table || fn_table_len >= fn_table_size - 1)
		return;
	va_start(ap, fmt);
	n = vsnprintf(fn_table + fn_table_len, fn_table_size - fn_table_len, fmt, ap);
	va_end(ap);
	if (n > 0)
		fn_table_len += (size_t)n < fn_table_size - fn_table_len ? (size_t)n : fn_table_size - fn_table_len - 1;
}

static void fn_put_crc(const char *name, unsigned int value, const struct oc_crc *c, unsigned int values)
{
	unsigned int i;

	fn_put("%s 0x%02x:", name, value);
	if (!c->measured) {
		fn_put(" not measured\n");
		return;
	}
	for (i = 0; i < values; i++)
		fn_put(" %08" PRIx32, c->v[i]);
	fn_put("\n");
}

static const char *const fn_class_names[OC_FN_ALL_CLASSES] = {
	[OC_FN_EVEN_EVEN] = "even-even", [OC_FN_ODD_EVEN] = "odd-even", [OC_FN_EVEN_ODD] = "even-odd",
	[OC_FN_LEFT] = "left",		 [OC_FN_TOP] = "top",		 [OC_FN_ODD_ODD] = "odd-odd",
	[OC_FN_RIGHT] = "right",	 [OC_FN_BOTTOM] = "bottom",
};

/* The table: every CRC of the function, with what it holds for, for a later look (any other function can be tried) */
static void fn_table_text(const struct oc_fn_measure *fm, const struct run *r)
{
	unsigned int v, c, k;

	fn_put("hades-output-check: the function of each component, the CRC of each picture (output-check.h says how)\n");
	fn_put("check: seed %#" PRIx64 ", mode %dx%d, %.3f Hz, %u values an entry, CRC entries a frame %d after the flip\n",
	       seed, r->o->mode.hdisplay, r->o->mode.vdisplay,
	       r->o->mode.clock * 1000.0 / (r->o->mode.htotal * r->o->mode.vtotal), r->values, r->offset);
	fn_put("where the CRC is taken: %s\n",
	       crc_point == OC_POINT_DCE_FORMATTER ? "after the formatter (AMD DCE, the formatter's own CRC)"
	       : crc_point == OC_POINT_DCE_CRTC    ? "in the CRTC, before the formatter (AMD DCE)"
						   : "where the driver takes it");
	fn_put("level V: V in red, green and blue on the pixels of the half H of the calibration, 0 on the others\n");
	for (v = 0; v < OC_FN_VALUES; v++)
		fn_put_crc("level", v, &fm->level[v], r->values);
	fn_put_crc("level, again after 0xff,", 0, &fm->zero_end, r->values);
	fn_put("class C V: V on the pixels of H in class C (even-even, odd-even, even-odd: column and line; left, top: "
	       "half of the picture), 0 on the others; V 0 is level 0\n");
	for (c = 0; c < OC_FN_CLASSES; c++)
		for (k = 1; k < OC_FN_CLASS_VALUES; k++) {
			char name[32];

			snprintf(name, sizeof(name), "class %s", fn_class_names[c]);
			fn_put_crc(name, oc_fn_class_value(k), &fm->cls[c][k], r->values);
		}
}

static const char *fn_compare_name(enum oc_fn_compare q)
{
	switch (q) {
	case OC_FN_SAME:
		return "the same";
	case OC_FN_DIFFERENT:
		return "different";
	case OC_FN_UNDECIDED:
		return "not decided";
	case OC_FN_NOT_MEASURED:
		break;
	}
	return "not measured";
}

/* The lines of the report, and one line a value into the kernel log */
static void fn_text(const struct oc_fn_result *fr, const struct oc_result *res, const struct run *r, int stopped,
		    long seconds)
{
	static const char *const cmp_names[OC_FN_CMPS] = {
		[OC_FN_CMP_ODD_EVEN] = "odd and even columns",
		[OC_FN_CMP_EVEN_ODD] = "odd and even lines",
		[OC_FN_CMP_ODD_ODD] = "odd column and line, and even",
		[OC_FN_CMP_LEFT_RIGHT] = "left and right halves",
		[OC_FN_CMP_TOP_BOTTOM] = "top and bottom halves",
	};
	unsigned int i, v, c, q;

	say("function of each component: %u pictures in %ld s, %u entries later than expected (each value 0 to 255 in "
	    "red, green and blue on a random half of the pixels, 0 on the others; 16 values on five classes of those "
	    "pixels)%s%s%s\n",
	    r->fn_pictures, seconds, r->fn_skipped, stopped ? "; stopped: " : "", stopped ? (over_time() ? "time limit" : errname(stopped)) : "",
	    fn_out ? "; every CRC is in function.txt" : "; every CRC follows the report");
	for (i = 0; i < fr->values; i++) {
		const struct oc_fn_value *f = &fr->v[i];
		char name[256], fits[2048] = "", merged[1024] = "", where[512] = "", klog[512];
		size_t fl = 0, ml = 0, wl = 0;
		unsigned int groups = 0, nfits = 0;
		bool same_everywhere = true, differs = false;

		/* (a value that no component changes, as some drivers give, says nothing of the function) */
		if (!((res->changed_values[0] | res->changed_values[1] | res->changed_values[2]) & (1u << i)))
			continue;
		value_names(1u << i, res, r->values, name, sizeof(name));
		if (!f->measured) {
			say("function, %s: %s\n", name,
			    f->drift ? "not judged: the picture of 0 at the end gave another CRC than at the start"
				     : "not judged: not every picture was measured");
			kernel_log("function: %s: not judged (%s)\n", name, f->drift ? "drift" : "incomplete");
			continue;
		}
		for (c = 0; c < oc_fn_candidates() && c < OC_FN_MAX_CANDIDATES; c++)
			if (f->fits & (1ull << c)) {
				fl += (size_t)snprintf(fits + fl, fl < sizeof(fits) ? sizeof(fits) - fl : 0, "%s%s",
						       nfits ? "; " : "", oc_fn_candidate_name(c));
				nfits++;
			}
		/* the runs of values that give one CRC, as "0x00-0x01", or "0x10+0x30" for values apart */
		for (v = 0; v < OC_FN_VALUES; v++) {
			unsigned int w, count = 0, last = v;

			if (f->first[v] != v)
				continue;
			for (w = v; w < OC_FN_VALUES; w++)
				if (f->first[w] == v) {
					count++;
					last = w;
				}
			if (count < 2)
				continue;
			groups++;
			if (groups > 24)
				continue;
			if (f->neighbours_only)
				ml += (size_t)snprintf(merged + ml, ml < sizeof(merged) ? sizeof(merged) - ml : 0,
						       "%s0x%02x-0x%02x", ml ? ", " : "", v, last);
			else
				for (w = v; w < OC_FN_VALUES; w++)
					if (f->first[w] == v)
						ml += (size_t)snprintf(merged + ml,
								       ml < sizeof(merged) ? sizeof(merged) - ml : 0,
								       "%s0x%02x", w == v ? (ml ? ", " : "") : "+", w);
		}
		if (groups > 24)
			ml += (size_t)snprintf(merged + ml, ml < sizeof(merged) ? sizeof(merged) - ml : 0,
					       " and %u more", groups - 24);
		say("function, %s: %u different CRCs of 256 values%s%s%s; affine rank %u%s\n", name, f->distinct,
		    groups ? "; these give one CRC: " : " (no two values give the same output)", groups ? merged : "",
		    groups && f->neighbours_only ? " (each a run of neighbouring values, as a monotone function gives)" : "",
		    f->rank,
		    f->beyond ? ", more than one function of the bits that the CRC sees gives: more bits change where it "
				"is taken, or the function is not the same at every pixel (a dither)"
			      : " (a function of the bits that the CRC sees)");
		say("function, %s: fits %s\n", name,
		    nfits ? fits : "none of the functions tried (output-check-analysis.c lists them)");
		if (f->classes_measured) {
			bool undecided = false;

			for (q = 0; q < OC_FN_CMPS; q++) {
				wl += (size_t)snprintf(where + wl, wl < sizeof(where) ? sizeof(where) - wl : 0, "%s%s: %s",
						       wl ? "; " : "", cmp_names[q], fn_compare_name(f->compare[q]));
				same_everywhere = same_everywhere && f->compare[q] == OC_FN_SAME;
				undecided = undecided || f->compare[q] == OC_FN_UNDECIDED;
			}
			say("function, %s, by position (16 values, 0 to 255): %s%s%s\n", name, where,
			    undecided ? "; not decided: a class that holds more than one function (each half holds every "
					"phase, each phase both halves), or whose CRCs cannot be compared"
				      : "",
			    f->mixed ? "; the phases and the halves both differ: a function that changes with one shows as "
				       "a mix in the other, and which one changes is not decided"
				     : "");
		} else {
			same_everywhere = false;
			say("function, %s, by position: not measured\n", name);
		}
		for (q = 0; q < OC_FN_CMPS; q++)
			differs = differs || f->compare[q] == OC_FN_DIFFERENT;
		snprintf(klog, sizeof(klog), "function: %s: %u different of 256, rank %u, fits %s; by position %s\n", name,
			 f->distinct, f->rank, nfits ? (nfits > 1 ? "several (the report lists them)" : fits) : "none",
			 !f->classes_measured ? "not measured"
			 : differs	      ? "not the same everywhere"
			 : same_everywhere    ? "the same"
					      : "not decided");
		kernel_log("%s", klog);
	}
}

/* The bits of DVBRIDGE_REFUSED that the driver set with its last refusal (0: none, or no such property) */
static uint64_t refused_now(const struct output *o)
{
	struct props cp;
	uint64_t refused = 0;

	if (props_get(o->fd, o->connector_id, DRM_MODE_OBJECT_CONNECTOR, &cp)) {
		prop_value(&cp, REFUSED_PROP, &refused);
		props_free(&cp);
	}
	return refused;
}

/* The search of the mode, for oc_form_search(): the modes that Dolby Vision is sent in (or the one asked for, in a
 * test), each tested (TEST_ONLY) with a first buffer at its size in one form of the tunnel, until the driver takes
 * one; it is kept in o->mode, its blob in mblob */
struct mode_search {
	struct output *o;
	drmModeConnectorPtr c;
	bool plain;
	const char *want_mode;
	uint32_t gblob, mblob;
};

static struct oc_pass mode_pass(void *ctx, enum oc_form form)
{
	struct mode_search *s = ctx;
	struct output *o = s->o;
	struct oc_pass pass = {0};
	unsigned int k;
	int m;

	o->low_latency = form == OC_FORM_LOW_LATENCY;
	/* the first buffer has to exist before a request can be tested: made at the size of the mode tried, then again
	 * at the size chosen */
	for (k = 0; k < (s->plain ? 1u : sizeof(tunnel_modes) / sizeof(tunnel_modes[0])) && !pass.taken; k++) {
		for (m = 0; m < s->c->count_modes && !pass.taken; m++) {
			const drmModeModeInfo *mi = &s->c->modes[m];
			drmModeAtomicReqPtr req;
			struct buffer tb;
			int w, h;

			if (mi->flags & DRM_MODE_FLAG_INTERLACE)
				continue;
			if (s->plain) {
				if (s->want_mode ? (sscanf(s->want_mode, "%dx%d", &w, &h) != 2 || mi->hdisplay != w ||
						    mi->vdisplay != h)
						 : !(mi->type & DRM_MODE_TYPE_PREFERRED))
					continue;
			} else if (mi->hdisplay != tunnel_modes[k].w || mi->vdisplay != tunnel_modes[k].h ||
				   (int)mi->clock != tunnel_modes[k].clock || mi->htotal != tunnel_modes[k].htotal) {
				continue;
			}
			o->mode = *mi;
			pass.tried++;
			if (drmModeCreatePropertyBlob(o->fd, mi, sizeof(*mi), &s->mblob))
				continue;
			if (!buffer_make(o->fd, mi->hdisplay, mi->vdisplay, &tb)) {
				drmModeDestroyPropertyBlob(o->fd, s->mblob);
				continue;
			}
			req = mode_request(o, s->mblob, tb.fb, s->plain, s->gblob);
			if (req && !drmModeAtomicCommit(o->fd, req, DRM_MODE_ATOMIC_TEST_ONLY | DRM_MODE_ATOMIC_ALLOW_MODESET,
							NULL)) {
				pass.taken = true;
				say("mode: %dx%d, %.3f Hz, %d kHz%s\n", mi->hdisplay, mi->vdisplay,
				    mi->clock * 1000.0 / (mi->htotal * mi->vtotal), mi->clock,
				    s->plain			    ? ""
				    : form == OC_FORM_LOW_LATENCY ? " (the first that the driver takes with the tunnel, in its "
								    "Low-Latency form)"
								  : " (the first that the driver takes with the tunnel)");
			} else {
				drmModeDestroyPropertyBlob(o->fd, s->mblob);
				s->mblob = 0;
				/* (why, for the choice of the form and the report) */
				if (!s->plain)
					pass.refused |= refused_now(o);
			}
			drmModeAtomicFree(req);
			buffer_free(o->fd, &tb);
		}
	}
	return pass;
}

int main(int argc, char **argv)
{
	bool probe = false, plain = false, any_connected = false, any_nvidia = false, any_amdgpu = false,
	     fn_always = false, dce = false;
	const char *card = NULL, *want_mode = NULL, *gamma = NULL, *restore_path = NULL;
	int kfd = -1;
	/* (the blobs of the mode and of a test's GAMMA_LUT: the tunnel made again on DCE takes them too) */
	uint32_t gblob = 0, mblob = 0;
	int hold = 0;
	struct output o;
	struct run r;
	char dir[256], path[320], lock[32], drivers[256] = "";
	size_t dl = 0;
	int i, n, found = 0;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--probe"))
			probe = true;
		else if (!strcmp(argv[i], "--plain"))
			plain = true;
		else if (!strcmp(argv[i], "--test-corrupt"))
			test_corrupt = true;
		else if (!strcmp(argv[i], "--out") && i + 1 < argc)
			out_path = argv[++i];
		else if (!strcmp(argv[i], "--card") && i + 1 < argc)
			card = argv[++i];
		else if (!strcmp(argv[i], "--mode") && i + 1 < argc)
			want_mode = argv[++i];
		else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
			seed = strtoull(argv[++i], NULL, 0);
		else if (!strcmp(argv[i], "--test-gamma") && i + 1 < argc)
			gamma = argv[++i];
		else if (!strcmp(argv[i], "--test-hold") && i + 1 < argc)
			hold = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--fn-out") && i + 1 < argc)
			fn_out = argv[++i];
		else if (!strcmp(argv[i], "--function"))
			fn_always = true;
		else if (!strcmp(argv[i], "--boot"))
			boot = true;
		else if (!strcmp(argv[i], "--due"))
			due_only = true;
		else if (!strcmp(argv[i], "--marker") && i + 1 < argc)
			marker_path = argv[++i];
		else if (!strcmp(argv[i], "--restore") && i + 1 < argc)
			restore_path = argv[++i];
		else {
			fprintf(stderr, "usage: %s [--probe] [--out FILE] [--fn-out FILE] | --boot [--due] --out FILE --marker FILE "
					"[--fn-out FILE] | --restore FILE (tests: --plain [--mode WxH] [--card NODE] [--seed N] "
					"[--test-gamma KIND] [--test-corrupt] [--function])\n",
				argv[0]);
			return 2;
		}
	}
	if (restore_path)
		return dce_restore(restore_path);
	if ((boot && (!out_path || !marker_path || plain || probe)) || (due_only && !boot)) {
		fprintf(stderr, "%s: --boot needs --out and --marker, and no --plain or --probe; --due needs --boot\n",
			argv[0]);
		return 2;
	}
	if (hold > 0) {
		/* a test of "busy": another program that holds the display */
		int fd = open(card ? card : "/dev/dri/card0", O_RDWR | O_CLOEXEC);

		if (fd < 0 || (drmSetMaster(fd) && !drmIsMaster(fd)))
			return 1;
		sleep((unsigned int)hold);
		close(fd);
		return 0;
	}
	started = time(NULL);
	deadline = started + LIMIT_S;
	memset(&o, 0, sizeof(o));
	o.fd = -1;
	lockdown_state(lock, sizeof(lock));
	say("check: %s, seed %#" PRIx64 ", kernel lockdown %s\n", plain ? "without the Dolby Vision tunnel (a test)" : "with the Dolby Vision tunnel",
	    seed, lock);

	/* the device: the given one, or the first whose connected output takes the tunnel */
	for (i = 0; i < 16 && !found; i++) {
		char node[64];
		struct stat st;
		bool connected = false;
		int fd;

		if (card)
			snprintf(node, sizeof(node), "%s", card);
		else
			snprintf(node, sizeof(node), "/dev/dri/card%d", i);
		if (stat(node, &st))
			goto next;
		fd = open(node, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			goto next;
		memset(&o, 0, sizeof(o));
		o.fd = fd;
		snprintf(o.node, sizeof(o.node), "%s", node);
		o.minor = minor(st.st_rdev);
		if (!driver_name(fd, o.driver, sizeof(o.driver)))
			snprintf(o.driver, sizeof(o.driver), "unknown");
		dl += (size_t)snprintf(drivers + dl, sizeof(drivers) > dl ? sizeof(drivers) - dl : 0, "%s%s",
				       dl ? ", " : "", o.driver);
		if (!strcmp(o.driver, "nvidia-drm"))
			any_nvidia = true;
		if (!strcmp(o.driver, "amdgpu"))
			any_amdgpu = true;
		if (drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) ||
		    drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1)) {
			close(fd);
			o.fd = -1;
			goto next;
		}
		n = find_output(fd, plain, &o, &connected);
		any_connected = any_connected || connected;
		if (n == 1) {
			found = 1;
			break;
		}
		close(fd);
		o.fd = -1;
next:
		if (card)
			break;
	}
	if (!found) {
		if (!any_connected)
			finish("unavailable", "no-display", "no display is connected that this check can use",
			       "connect the display that takes Dolby Vision, and try again.");
		else if (any_nvidia)
			finish("unavailable", "nvidia",
			       "NVIDIA's driver does not offer the measure this check needs (the CRC of the output of "
			       "its display pipe)",
			       "on an NVIDIA card the output cannot be checked this way. Dolby Vision is sent there "
			       "with the means of NVIDIA's own driver.");
		else if (any_amdgpu && !amdgpu_dce_on() && exists("/sys/module/amdgpu/parameters/dvbridge_dce"))
			finish("unavailable", "no-tunnel",
			       "the graphics card does not offer Hades' Dolby Vision output",
			       "on the Radeon RX 400 and RX 500 it is offered unless \"Dolby Vision on this Radeon\" was "
			       "turned off, and on Vega M, Vega and Radeon VII only with it on (Settings > System > Dolby "
			       "Vision; amdgpu.dvbridge_dce on the kernel line); on other cards, the display or the card does "
			       "not take it.");
		else
			finish("unavailable", "no-tunnel",
			       "no connected output offers Hades' Dolby Vision output",
			       "the display does not take Dolby Vision, or this graphics card does not offer it.");
		say("drivers: %s\n", dl ? drivers : "none");
		return done();
	}
	say("device: %s, driver %s, output %s, CRTC %d (index %d), primary plane %u\n", o.node, o.driver,
	    o.connector_name, o.crtc_id, o.crtc_index, o.plane_id);
	say_system(o.driver, o.minor);
	dce = !plain && dce_output(&o);

	/* --boot: only on DCE, where no report holds for this kernel, card and parameters, and it was not tried enough for
	 * them and this display (output-check.h, oc_dce_auto()) */
	if (boot) {
		static char report_now[65536], marker[sizeof(boot_key) + 32];
		char system[512], cardt[256], params[2048], input[32];
		enum oc_dce_held held;
		unsigned int tried;

		if (!dce)
			return due_only ? 1 : 0;
		system_text(system, sizeof(system));
		if (!card_text(o.minor, cardt, sizeof(cardt)))
			snprintf(cardt, sizeof(cardt), "unknown");
		params_text(o.driver, params, sizeof(params));
		oc_dce_key(system, cardt, params, boot_display, boot_key, sizeof(boot_key));
		read_text(out_path, report_now, sizeof(report_now));
		read_text(marker_path, marker, sizeof(marker));
		held = oc_dce_report(report_now, system, cardt, params, input, sizeof(input));
		tried = oc_dce_tried(marker, boot_key);
		if (due_only) {
			if (!oc_dce_auto(held, boot_key, marker))
				return 1;
			oc_dce_marker(boot_key, tried + 1, marker, sizeof(marker));
			if (write_whole(marker_path, marker, strlen(marker))) {
				kernel_log("not made by itself at this start: %s could not be written\n", marker_path);
				return 1;
			}
			return 0;
		}
		/* (--due counted this time) */
		if (!tried || (held != OC_DCE_HELD_NONE && held != OC_DCE_HELD_UNJUDGED))
			return 0;
		say("started: by itself at the start of the system, time %u of %u at most, as no check holds for this kernel, "
		    "this card and these parameters of the driver (\"Check the Dolby Vision output\" makes it again)\n",
		    tried, OC_DCE_TRIES);
	}

	crc_dir(&o, dir, sizeof(dir));
	snprintf(path, sizeof(path), "%s/data", dir);
	if (!exists("/sys/kernel/debug/dri")) {
		finish("unavailable", "no-debugfs", "the kernel's debug file system is not mounted",
		       "the CRC of the output is read there; without it this check cannot be made.");
		return done();
	}
	if (!exists(path)) {
		finish("unavailable", "no-crc", "this graphics driver does not offer the CRC of its output",
		       "the output cannot be checked this way on this card.");
		say("looked for: %s\n", path);
		return done();
	}
	if (probe) {
		finish("ready", "none", "the output can be checked",
		       dce ? "the check takes about twenty seconds for each way the card can take the picture in, up to "
			     "three on this Radeon, and about a minute more where none is exact (it then measures what the "
			     "card does to each value of each colour)."
			   : "the check takes about twenty seconds, and about a minute more where it finds the output not "
			     "exact (it then measures what the card does to each value of each colour).");
		return done();
	}

	/* the display for this program alone */
	if (drmSetMaster(o.fd) && !drmIsMaster(o.fd)) {
		finish("unavailable", "busy", "another program shows the picture on this card",
		       "the check runs before Kodi starts; it could not take the display.");
		return done();
	}

	/*
	 * The source of the CRC: "auto", the default, which a locked down kernel cannot change. Under lockdown (integrity
	 * or confidentiality; LibreELEC Hades starts its kernel with lockdown=integrity) debugfs refuses to open a file
	 * that can be written, crc/control among them, whether for reading or writing, and the kernel logs "Lockdown:
	 * hades-output-ch: debugfs access is restricted" each time (debugfs_locked_down(), fs/debugfs/file.c): it is not
	 * tried there. In a kernel locked down from its start, as Hades starts it, nothing can have changed the source
	 * either, so it is the default; crc/data, which is read-only, opens. amdgpu takes "auto" as "crtc"
	 * (amdgpu_dm_crc.c), and the kernel of 1.2.3 and later takes the CRC of a tunnel on DCE from the formatter for
	 * both.
	 */
	{
		char csrc[64] = "auto";
		int cf = -1;

		snprintf(path, sizeof(path), "%s/control", dir);
		if (!strcmp(lock, "integrity") || !strcmp(lock, "confidentiality")) {
			say("crc source: auto, the default (control not opened: the kernel is locked down, %s, and refuses "
			    "it)\n",
			    lock);
		} else if ((cf = open(path, O_RDWR | O_CLOEXEC)) < 0) {
			say("crc source: control %s (%s): the default source auto is used\n", path,
			    errno == EPERM ? "not opened, the kernel is locked down" : strerror(errno));
		} else {
			char buf[512] = "", *star, *line;
			ssize_t got = read(cf, buf, sizeof(buf) - 1);

			buf[got > 0 ? got : 0] = '\0';
			star = strchr(buf, '*');
			if (star) {
				*star = '\0';
				line = strrchr(buf, '\n');
				snprintf(csrc, sizeof(csrc), "%s", line ? line + 1 : buf);
			}
			if (strcmp(csrc, "auto") && strcmp(csrc, "crtc") && strcmp(csrc, "pipe")) {
				if (pwrite(cf, "auto", 4, 0) == 4)
					say("crc source: was %s, set to auto\n", csrc);
				else
					say("crc source: %s, which could not be set to auto\n", csrc);
			} else {
				say("crc source: %s\n", csrc);
			}
			close(cf);
		}
	}

	/* the mode: one the driver accepts with the tunnel (or the one asked for, in a test) */
	{
		drmModeConnectorPtr c = drmModeGetConnectorCurrent(o.fd, o.connector_id);
		bool ok = false;
		unsigned int tried = 0;
		unsigned int k;
		struct mode_search search;
		struct oc_pass passes[OC_FORMS];
		enum oc_form form;
		uint64_t edid_bit = 0, bit;
		const bool has_low_latency = !plain && prop_find(&o.cprops, LOW_LATENCY_PROP) >= 0;

		memset(&r, 0, sizeof(r));
		r.o = &o;
		r.crc_fd = -1;
		if (!c || !c->count_modes) {
			drmModeFreeConnector(c);
			c = drmModeGetConnector(o.fd, o.connector_id);
		}
		if (!c || !c->count_modes) {
			finish("unavailable", "no-mode", "the output lists no modes", "the display may be off.");
			drmModeFreeConnector(c);
			return done();
		}
		if (gamma && gamma_blob(&o, gamma, &gblob)) {
			finish("unavailable", "test", "the GAMMA_LUT of the test could not be made", "a test option.");
			return done();
		}
		/* the form of the tunnel: Standard; Low-Latency where the driver refused that for the display's EDID in
		 * every mode and has it (a display that offers Low-Latency only; the same scanout: oc_form_search()) */
		if (!plain && prop_enum(&o.cprops, REFUSED_PROP, "edid", &bit) && bit < 64)
			edid_bit = 1ULL << bit;
		if (dce && !dce_ask(0)) {
			finish("unavailable", "no-input-path", "the input path of the card could not be asked for",
			       "amdgpu.dvbridge_dce_input could not be written.");
			drmModeFreeConnector(c);
			return done();
		}
		search = (struct mode_search){.o = &o, .c = c, .plain = plain, .want_mode = want_mode, .gblob = gblob};
		form = oc_form_search(has_low_latency, edid_bit, mode_pass, &search, passes);
		mblob = search.mblob;
		o.low_latency = form == OC_FORM_LOW_LATENCY;
		ok = form != OC_FORM_NONE;
		tried = passes[OC_FORM_STANDARD].tried;
		if (ok && !plain)
			say("form: %s%s\n", oc_form_name(form),
			    form == OC_FORM_LOW_LATENCY
				    ? " (the display offers Dolby Vision Low-Latency only: the driver refused the Standard form "
				      "for its EDID; the scanout and the checks of the tunnel are those of the Standard form, "
				      "only the InfoFrames differ, so the measure is the same)"
				    : "");
		if (!ok && !tried) {
			finish("unavailable", "no-mode",
			       plain ? "the output has no such mode"
				     : "the display lists none of the modes that Dolby Vision is sent in",
			       "the CTA modes of 1080p and 2160p at 24 to 60 Hz are tried; the display offers none.");
			drmModeFreeConnector(c);
			return done();
		}
		if (!ok) {
			/* (the reasons of every refusal of each form, by the names of the bits of DVBRIDGE_REFUSED) */
			char why[256] = "", why_ll[256] = "";
			const bool ll_tried = passes[OC_FORM_LOW_LATENCY].tried > 0;
			const bool edid = edid_bit && (passes[OC_FORM_STANDARD].refused & edid_bit);

			bitmask_names(&o.cprops, REFUSED_PROP, passes[OC_FORM_STANDARD].refused, why, sizeof(why));
			bitmask_names(&o.cprops, REFUSED_PROP, passes[OC_FORM_LOW_LATENCY].refused, why_ll, sizeof(why_ll));
			if (plain)
				finish("unavailable", "refused", "the driver refused the mode of the test",
				       "the display or the card does not take it; the kernel log says why.");
			else if (ll_tried)
				finish("unavailable", "refused",
				       "the driver refused the Dolby Vision output in every mode tried, in its Standard form and "
				       "in its Low-Latency form",
				       "the display or the card does not take it; the kernel log says why.");
			else if (edid && !has_low_latency)
				finish("unavailable", "refused",
				       "the driver refused the Standard form of the Dolby Vision output for the display (its "
				       "EDID) in every mode tried",
				       "the display offers no Standard Dolby Vision (it may offer Low-Latency only), and this "
				       "driver has no Low-Latency form of the tunnel: the check measures the Standard form only.");
			else
				finish("unavailable", "refused", "the driver refused the Dolby Vision output in every mode tried",
				       "the display or the card does not take it; the kernel log says why.");
			say("refused: %s\n", why[0] ? why : "(no reason given)");
			if (ll_tried)
				say("refused in the Low-Latency form: %s\n", why_ll[0] ? why_ll : "(no reason given)");
			drmModeFreeConnector(c);
			return done();
		}
		drmModeFreeConnector(c);

		for (k = 0; k < BUFFERS; k++)
			if (!buffer_make(o.fd, o.mode.hdisplay, o.mode.vdisplay, &r.buf[k])) {
				finish("unavailable", "memory", "the buffers of the test pictures could not be made",
				       "the graphics card or the system has too little memory free.");
				return done();
			}
		{
			struct oc_picture z = {.kind = OC_Z};
			drmModeAtomicReqPtr req;

			buffer_fill(&r.buf[0], o.mode.hdisplay, o.mode.vdisplay, &z);
			r.next = 1;
			/* (--boot: the table of the last check goes with its report) */
			if (boot && fn_out)
				unlink(fn_out);
			boot_reached = true;
			if (dce)
				kfd = kmsg_mark();
			req = mode_request(&o, mblob, r.buf[0].fb, plain, gblob);
			n = req ? drmModeAtomicCommit(o.fd, req, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL) : -ENOMEM;
			drmModeAtomicFree(req);
			/* (the stream holds its input path: none asked for again) */
			if (dce)
				dce_input_write("none");
			if (n) {
				finish("unavailable", "modeset", "the change of mode failed",
				       "the driver took the mode in a test but not when it was set.");
				say("error: %s\n", errname(n));
				return done();
			}
		}
	}

	/* the CRC: opened after the change of mode (the CRTC must be on), closed before the end */
	snprintf(path, sizeof(path), "%s/data", dir);
	r.crc_fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (r.crc_fd < 0) {
		finish("unavailable", errno == EPERM ? "crc-locked" : "crc-open",
		       "the CRC of the output could not be opened",
		       errno == EPERM ? "the kernel's lockdown refused it." : "the driver refused it.");
		say("open %s: %s\n", path, strerror(errno));
		give_back(&o);
		return done();
	}
	{
		struct oc_dce_try t[OC_DCE_INPUTS];
		static struct oc_result res[OC_DCE_INPUTS];
		static struct head h[OC_DCE_INPUTS];
		int pics[OC_DCE_INPUTS];
		const unsigned int tries = dce ? OC_DCE_INPUTS : 1;
		unsigned int k, last = 0;
		int keep = -1, hk = 0;

		memset(t, 0, sizeof(t));
		for (k = 0; k < tries; k++) {
			const char *name = oc_dce_input_name(k);

			t[k].tried = true;
			t[k].set = !dce;
			t[k].verdict = OC_NOT_JUDGED;
			pics[k] = -1;
			if (dce) {
				struct oc_dce_log dl;

				if (k > 0) {
					last = k;
					n = dce_again(&r, k, mblob, gblob, path, &kfd);
					if (n) {
						say("input path %u of %u: %s: the tunnel could not be made again with it (%s)\n",
						    k + 1, tries, name, errname(n));
						head_set(&h[k], "not-judged", "incomplete",
							 "the tunnel could not be made again with another input path of the card",
							 errname(n));
						break;
					}
				}
				kmsg_since(kfd, (uint32_t)o.crtc_id, &dl);
				t[k].set = oc_dce_log_holds(&dl, name);
				say("input path %u of %u: %s; the kernel log: %s%s%s%s%s\n", k + 1, tries, name,
				    dl.input_seen ? "the pipe holds " : "it says nothing of the input path",
				    dl.input_seen ? dl.held : "", dl.input_seen ? " (asked for: " : "",
				    dl.input_seen ? dl.asked : "", dl.input_seen ? ")" : "");
				if (dl.not_as_needed)
					say("input path %s: the kernel read the pipe back not as the tunnel needs, and refuses "
					    "the tunnel with it (its line says until when)\n", name);
				if (!t[k].set) {
					head_set(&h[k], "not-judged", "incomplete",
						 "the kernel did not set the input path of the card that the check asked for",
						 dl.not_as_needed ? "it read the pipe back not as the tunnel needs."
								  : "its log does not say that the pipe holds it.");
					if (dl.not_as_needed)
						break;
					continue;
				}
				deadline = time(NULL) + LIMIT_S;
			}
			n = start_measure(&r);
			if (n < 0) {
				say("measure not made: %s\n", r.fail[0] ? r.fail : errname(n));
				head_set(&h[k], "not-judged", "incomplete", "the measure could not be made",
					 r.fail[0] ? r.fail : errname(n));
				continue;
			}
			n = all_pictures(&r);
			pics[k] = n;
			say("crc: %u values an entry\n", r.values);
			if (n)
				say("measure stopped: %s after %u pictures\n", over_time() ? "time limit" : errname(n),
				    r.pictures);
			oc_analyse(&r.m, &res[k]);
			say_crc("Z", &r.m.z, r.values);
			say_crc("A1", &r.m.a[0], r.values);
			say_crc("B1", &r.m.b[0], r.values);
			say_crc("C1", &r.m.c[0], r.values);
			say_crc("D", &r.m.d, r.values);
			say_crc("Z at the end", &r.m.z_end, r.values);
			say_crc("Zs of k * 0x11", &r.m.step_z[OC_SET_0X11], r.values);
			say_crc("Zs of k * 0x55", &r.m.step_z[OC_SET_0X55], r.values);
			crc_point = crc_point_from_kernel_log();
			verdict_text(&res[k], &r, &h[k]);
			t[k].verdict = res[k].verdict;
			if (dce)
				say("input path %s: %s (%s)\n", name, h[k].result, h[k].reason);
			if (t[k].set && t[k].verdict == OC_EXACT)
				break;
		}
		if (dce) {
			char tried[256] = "";
			size_t tl = 0;

			keep = oc_dce_choose(t, tries);
			hk = keep >= 0 ? keep : oc_dce_head(t, tries);
			if (hk < 0)
				hk = 0;
			for (k = 0; k < tries; k++)
				if (t[k].tried)
					tl += (size_t)snprintf(tried + tl, sizeof(tried) > tl ? sizeof(tried) - tl : 0, "%s%s: %s",
							       tl ? ", " : "", oc_dce_input_name(k),
							       h[k].result ? h[k].result : "not-judged");
			snprintf(dce_final, sizeof(dce_final), "%s", keep >= 0 ? oc_dce_input_name(keep) : "none");
			dce_settle();
			if (keep >= 0) {
				say("input path kept: %s, which measured exact (tried: %s); amdgpu.dvbridge_dce_input is %s "
				    "now, and at each start while this report holds for the kernel, the card and the other "
				    "parameters of the driver\n",
				    dce_final, tried, dce_final);
				snprintf(h[hk].meaning + strlen(h[hk].meaning), sizeof(h[hk].meaning) - strlen(h[hk].meaning),
					 " On this Radeon the check chose the way the card takes the picture in that it measured "
					 "exact (%s), and Hades uses it from now on with this system.",
					 dce_final);
			} else {
				say("input path kept: none (tried: %s); amdgpu.dvbridge_dce_input stays none, and the kernel "
				    "refuses the Dolby Vision tunnel on this card\n",
				    tried);
				snprintf(h[hk].meaning + strlen(h[hk].meaning), sizeof(h[hk].meaning) - strlen(h[hk].meaning),
					 " None of the ways the card can take the picture in passed the bytes unchanged (%s): "
					 "Dolby Vision stays converted to HDR10 on this card.",
					 tried);
			}
		}
		if (!h[hk].result)
			head_set(&h[hk], "not-judged", "incomplete", "the measure could not be made", "nothing was measured.");
		finish(h[hk].result, h[hk].reason, h[hk].summary, h[hk].meaning);

		/*
		 * The function of each component (output-check.h), where the output is not exact and the CRC behaved as
		 * one: held pictures repeated their CRC, Z came back, the calibration held, every picture was measured. The
		 * result above is written first, so that it stands also if this part does not end. On DCE, of the input
		 * path whose result the report gives, the tunnel made again with it where another was measured after it.
		 * Not in --boot: nobody asked for a minute more of test pictures.
		 */
		if (boot && res[hk].verdict == OC_NOT_EXACT)
			say("function of each component: not measured in a check that the start made by itself; \"Check the "
			    "Dolby Vision output\" measures it\n");
		else if (pics[hk] == 0 && !(res[hk].reasons & (OC_R_UNSTABLE | OC_R_DRIFT | OC_R_CRC_NOT_LINEAR | OC_R_CONSTANT |
							  OC_R_INCOMPLETE)) &&
		    (res[hk].verdict == OC_NOT_EXACT || fn_always)) {
			static struct oc_fn_measure fm;
			struct oc_fn_result fr;
			bool ready = true;
			time_t t0;
			int fn;

			if (dce && (unsigned int)hk != last) {
				struct oc_dce_log dl;

				memset(&dl, 0, sizeof(dl));
				n = dce_again(&r, (unsigned int)hk, mblob, gblob, path, &kfd);
				if (!n) {
					kmsg_since(kfd, (uint32_t)o.crtc_id, &dl);
					deadline = time(NULL) + LIMIT_S;
				}
				ready = !n && oc_dce_log_holds(&dl, oc_dce_input_name((unsigned int)hk)) && !start_measure(&r);
				dce_settle();
				if (!ready)
					say("function of each component: not measured (the tunnel could not be made again with "
					    "input path %s)\n",
					    oc_dce_input_name((unsigned int)hk));
			}
			if (ready) {
				if (dce)
					say("function of each component: of input path %s\n", oc_dce_input_name((unsigned int)hk));
				if (out_path)
					flush_report();
				deadline = time(NULL) + FN_LIMIT_S;
				t0 = time(NULL);
				memset(&fm, 0, sizeof(fm));
				fm.values = r.values;
				fn_table_size = 65536;
				fn_table = malloc(fn_table_size);
				if (!fn_table || !half_map_make(o.mode.hdisplay, o.mode.vdisplay)) {
					say("function of each component: not measured (no memory)\n");
				} else {
					fn = fn_all(&r, &fm);
					/* (12 bits a component where DCE's CRTC takes the CRC, 8 after a formatter) */
					oc_fn_analyse(&fm, crc_point == OC_POINT_DCE_CRTC ? 12 : 8, &fr);
					fn_text(&fr, &res[hk], &r, fn, (long)(time(NULL) - t0));
					fn_table_text(&fm, &r);
					if (fn_out) {
						if (write_whole(fn_out, fn_table, fn_table_len))
							say("function of each component: %s could not be written\n", fn_out);
					} else {
						say("%.*s", (int)fn_table_len, fn_table);
					}
				}
				free(fn_table);
				fn_table = NULL;
				free(half_map);
				half_map = NULL;
			}
		}
	}
	if (kfd >= 0)
		close(kfd);
	if (r.crc_fd >= 0)
		close(r.crc_fd);
	give_back(&o);
	for (i = 0; i < BUFFERS; i++)
		buffer_free(o.fd, &r.buf[i]);
	/* closing the device gives the display back: the console takes it */
	close(o.fd);
	return done();
}
