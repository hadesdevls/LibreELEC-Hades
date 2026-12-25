// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// give_back_test.c: the check of the output (packages/sysutils/hades-diag/src/output-check.c) gives the connector back
// as it found it (issue #79: it left "Broadcast RGB" at "Full" and "max bpc" at 8 for the whole start). The program's
// own requests, on a connector modelled here in place of libdrm: that of the test pictures, then that of the end.
// "<n> checks, 0 failures", or a line FAIL for each.
#define main output_check_main
#include "output-check.c"
#undef main

struct entry_of { const char *name; uint64_t value; };
static struct { uint32_t obj, prop; uint64_t value; } sent[128];
static unsigned int n_sent;
static uint64_t state[2][32]; /* of the connector and of the CRTC, by the place of the property */
static uint32_t commit_flags;
static unsigned int checks, failures;

#define CHECK(c, ...) \
	do { \
		checks++; \
		if (!(c)) { \
			failures++; \
			printf("FAIL give back: " __VA_ARGS__); \
			putchar('\n'); \
		} \
	} while (0)

drmModeAtomicReqPtr drmModeAtomicAlloc(void)
{
	n_sent = 0;
	return (drmModeAtomicReqPtr)sent;
}
void drmModeAtomicFree(drmModeAtomicReqPtr req) { (void)req; }
int drmModeAtomicAddProperty(drmModeAtomicReqPtr req, uint32_t obj, uint32_t prop, uint64_t value)
{
	(void)req;
	sent[n_sent].obj = obj;
	sent[n_sent].prop = prop;
	sent[n_sent].value = value;
	return (int)++n_sent;
}
int drmModeAtomicCommit(int fd, const drmModeAtomicReqPtr req, uint32_t flags, void *data)
{
	unsigned int i;

	(void)fd; (void)req; (void)data;
	commit_flags = flags;
	for (i = 0; i < n_sent; i++)
		if (sent[i].obj == 1 || sent[i].obj == 2)
			state[sent[i].obj - 1][sent[i].prop % 100] = sent[i].value;
	return 0;
}

/* (never freed: reachable to the end) */
static void *zeroed(size_t size)
{
	static _Alignas(16) char all[1 << 16];
	static size_t used;
	void *at = all + used;

	used += (size + 15) & ~(size_t)15;
	if (used > sizeof(all))
		abort();
	return at;
}

/* the properties of an object, as props_get() reads them: each enum has the entries that the program knows, from 3 on */
static void model(struct props *p, uint32_t obj, const struct entry_of *e, unsigned int n)
{
	static const char *const entries[] = {"Default", "Full", "off", "None"};
	unsigned int i, k;

	p->p = zeroed(sizeof(*p->p));
	p->p->count_props = n;
	p->p->prop_values = zeroed((n ? n : 1) * sizeof(uint64_t));
	p->info = zeroed((n ? n : 1) * sizeof(*p->info));
	for (i = 0; i < n; i++) {
		p->info[i] = zeroed(sizeof(**p->info));
		p->info[i]->prop_id = obj * 100 + i;
		snprintf(p->info[i]->name, sizeof(p->info[i]->name), "%s", e[i].name);
		p->info[i]->count_enums = 4;
		p->info[i]->enums = zeroed(4 * sizeof(struct drm_mode_property_enum));
		for (k = 0; k < 4; k++) {
			snprintf(p->info[i]->enums[k].name, sizeof(p->info[i]->enums[k].name), "%s", entries[k]);
			p->info[i]->enums[k].value = 3 + k;
		}
		p->p->prop_values[i] = state[obj - 1][i] = e[i].value;
	}
}

static void one(const char *what, const struct entry_of *e, unsigned int n)
{
	static const struct entry_of crtc[] = {{"ACTIVE", 1}, {"MODE_ID", 70}, {"GAMMA_LUT", 0}};
	struct output o;
	drmModeAtomicReqPtr req;
	unsigned int i, changed = 0;

	memset(&o, 0, sizeof(o));
	memset(state, 0, sizeof(state));
	o.connector_id = 1;
	o.crtc_id = 2;
	model(&o.cprops, 1, e, n);
	model(&o.crtcprops, 2, crtc, 3);
	req = mode_request(&o, 71, 5, false, 0);
	drmModeAtomicCommit(-1, req, 0, NULL);
	for (i = 0; i < n; i++)
		changed += state[0][i] != e[i].value;
	CHECK(changed >= 3, "%s: the test pictures changed %u properties", what, changed);
	give_back(&o);
	CHECK(commit_flags == DRM_MODE_ATOMIC_ALLOW_MODESET, "%s: flags %#x", what, commit_flags);
	CHECK(state[1][0] == 0, "%s: the output left on with a test picture", what);
	for (i = 0; i < n; i++) {
		const bool blob = !strcmp(e[i].name, "HDR_OUTPUT_METADATA"), crtc_id = !strcmp(e[i].name, "CRTC_ID");

		if (!crtc_id)
			CHECK(state[0][i] == (blob ? 0 : e[i].value), "%s: %s left at %llu, found at %llu", what, e[i].name,
			      (unsigned long long)state[0][i], (unsigned long long)e[i].value);
	}
}

int main(void)
{
	static const struct entry_of amd[] = {
		{"CRTC_ID", 2}, {TUNNEL_PROP, 0}, {LOW_LATENCY_PROP, 0}, {"max bpc", 16}, {"Colorspace", 9},
		{"HDR_OUTPUT_METADATA", 44}, {"Broadcast RGB", 0}, {"underscan", 1}, {"underscan hborder", 12},
		{"underscan vborder", 13}, {"scaling mode", 2}};
	static const struct entry_of intel[] = {
		{"CRTC_ID", 2}, {"Broadcast RGB", 2}, {TUNNEL_PROP, 0}, {"max bpc", 12}, {"HDR_OUTPUT_METADATA", 0}};

	one("amdgpu", amd, sizeof(amd) / sizeof(amd[0]));
	one("i915", intel, sizeof(intel) / sizeof(intel[0]));
	printf("%u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
