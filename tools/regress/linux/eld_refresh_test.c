// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2027 LibreELEC Hades
 *
 * Another list of a display's sound after a hotplug, without a mode set, on i915 (linux-9917).
 * intel_ddi_refresh_eld() comes from the patched kernel. What is modelled is the rest of the
 * driver: a connector with the ELD that the detect read, an output with the one of its last mode
 * set, and a commit that computes the output again, which may not make a mode set.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
enum { connector_status_connected = 1, connector_status_disconnected = 2, GFP_KERNEL };
#define MAX_ELD_BYTES 128
struct drm_modeset_acquire_ctx { int unused; };
struct drm_modeset_lock { int held; };
struct drm_crtc { struct drm_modeset_lock mutex; struct drm_crtc_state *state; };
struct drm_crtc_state { bool mode_changed, connectors_changed; };
struct intel_crtc { struct drm_crtc base; };
struct drm_connector_state { struct drm_crtc *crtc; };
struct drm_connector { struct { int id; } base; const char *name; int status; struct drm_connector_state *state; };
struct intel_connector { struct drm_connector base; bool hpd_held; };
struct intel_crtc_state { struct drm_crtc_state uapi; struct { bool active; } hw; bool has_audio; u8 eld[MAX_ELD_BYTES]; int picture; };
struct intel_encoder { int unused; };
struct drm_atomic_commit { struct drm_modeset_acquire_ctx *acquire_ctx; bool allow_modeset; };
struct intel_atomic_state { struct drm_atomic_commit base; bool internal; struct intel_crtc_state state; };
struct drm_mode_config { struct drm_modeset_lock connection_mutex; };
struct drm_device { struct drm_mode_config mode_config; };
struct intel_display { struct drm_device *drm; };

static struct drm_device drm;
static struct intel_display dev = { &drm };
static struct intel_connector connector;
static struct intel_crtc crtc;
static struct intel_crtc_state output;		/* as it is */
static struct drm_connector_state conn_state;
static u8 read_eld[MAX_ELD_BYTES];		/* of the EDID that the detect read */
static int picture;				/* what the output would be computed to now */
static bool deadlock, no_memory;
static unsigned int commits, sounds, pictures, allocated, infos;

#define to_intel_display(e) ((void)(e), &dev)
#define to_intel_crtc(c) ((struct intel_crtc *)(c))
#define to_intel_crtc_state(s) ((struct intel_crtc_state *)(s))
#define to_intel_atomic_state(s) ((struct intel_atomic_state *)(s))
#define IS_ERR(p) ((p) == NULL)
#define PTR_ERR(p) (-ENOMEM)
#define drm_eld_sad_count(eld) ((eld)[5] >> 4)

static __attribute__((format(printf, 2, 3))) void drm_info(void *d, const char *format, ...) { infos++; }
static int drm_modeset_lock(struct drm_modeset_lock *lock, struct drm_modeset_acquire_ctx *ctx)
{
	if (deadlock && lock == &crtc.base.mutex)
		return -EDEADLK;
	lock->held = 1;
	return 0;
}
static void *kmemdup(const void *from, size_t size, int flags)
{
	void *to = no_memory ? NULL : malloc(size);

	if (to) {
		memcpy(to, from, size);
		allocated++;
	}
	return to;
}
static void kfree(void *p) { allocated -= p != NULL; free(p); }
static bool intel_audio_compute_config(struct intel_encoder *encoder, struct intel_crtc_state *state,
				       struct drm_connector_state *conn)
{
	if (!read_eld[0])
		return false;
	memcpy(state->eld, read_eld, sizeof(read_eld));
	state->eld[6] = 7;	/* as the mode has it */
	return true;
}
static struct drm_atomic_commit *drm_atomic_commit_alloc(struct drm_device *d)
{
	struct intel_atomic_state *state = calloc(1, sizeof(*state));

	allocated++;
	state->base.allow_modeset = true;	/* as the core leaves it */
	return &state->base;
}
static void drm_atomic_commit_put(struct drm_atomic_commit *state) { allocated--; free(state); }
static struct intel_crtc_state *intel_atomic_get_crtc_state(struct drm_atomic_commit *state, struct intel_crtc *c)
{
	struct intel_atomic_state *s = to_intel_atomic_state(state);

	if (!state->acquire_ctx)
		abort();
	s->state = output;
	return &s->state;
}
static int drm_atomic_commit(struct drm_atomic_commit *state)
{
	struct intel_atomic_state *s = to_intel_atomic_state(state);
	bool modeset = s->state.uapi.connectors_changed;

	if (!s->internal)
		abort();
	commits++;
	if (!s->state.uapi.mode_changed && !modeset)
		return 0;	/* the output is not computed again */
	s->state.has_audio = intel_audio_compute_config(NULL, &s->state, &conn_state);
	s->state.picture = picture;
	modeset |= picture != output.picture;
	if (modeset && !state->allow_modeset)
		return -EINVAL;
	pictures += modeset;
	sounds += memcmp(s->state.eld, output.eld, MAX_ELD_BYTES) != 0;
	s->state.uapi.mode_changed = s->state.uapi.connectors_changed = false;
	output = s->state;
	return 0;
}

#include <driver.inc>

static unsigned int checks, failures;
static const char *failed[16];
static void check(const char *group, bool passed)
{
	checks++;
	if (passed)
		return;
	for (unsigned int i = 0; i < failures; i++)
		if (!strcmp(failed[i], group))
			return;
	if (failures == 16)
		abort();
	failed[failures++] = group;
	printf("FAIL %s\n", group);
}

static void says(u8 channels)
{
	memset(read_eld, 0, sizeof(read_eld));
	read_eld[0] = 0x10;
	read_eld[5] = channels ? 0x20 : 0;
	read_eld[20] = channels;
}

static void reset(void)
{
	memset(&output, 0, sizeof(output));
	says(2);
	output.hw.active = true;
	intel_audio_compute_config(NULL, &output, &conn_state);
	output.has_audio = true;
	picture = output.picture = 1;
	crtc.base.state = &output.uapi;
	conn_state.crtc = &crtc.base;
	connector.base.name = "DP-1";
	connector.base.state = &conn_state;
	connector.base.status = connector_status_connected;
	connector.hpd_held = deadlock = no_memory = false;
	commits = sounds = pictures = infos = 0;
}

static int hotplug(void)
{
	struct drm_modeset_acquire_ctx ctx = { 0 };
	int ret = intel_ddi_refresh_eld(NULL, &connector, &ctx);

	check("memory", !allocated);
	check("picture", !pictures);
	return ret;
}

int main(void)
{
	_Static_assert(offsetof(struct intel_crtc, base) == 0 && offsetof(struct intel_crtc_state, uapi) == 0 &&
		       offsetof(struct intel_atomic_state, base) == 0, "the conversions of this test");

	reset();
	check("same-list", !hotplug() && !commits && !infos);
	says(8);
	check("new-list", !hotplug() && sounds == 1 && output.eld[20] == 8 && output.has_audio && infos == 1);
	check("same-list", !hotplug() && commits == 1 && infos == 1);
	says(2);
	check("new-list", !hotplug() && sounds == 2 && output.eld[20] == 2);

	/* the output would change in more than its sound: the next mode set has it */
	reset();
	says(8);
	picture = 2;
	check("needs-a-mode-set", !hotplug() && !sounds && output.picture == 1 && infos == 1);

	/* nothing that can be believed, or no sound to refresh */
	for (int i = 0; i < 7; i++) {
		reset();
		says(8);
		switch (i) {
		case 0: connector.base.status = connector_status_disconnected; break;
		case 1: connector.hpd_held = true; break;
		case 2: conn_state.crtc = NULL; break;
		case 3: output.hw.active = false; break;
		case 4: output.has_audio = false; break;
		case 5: says(0); break;
		case 6: memset(read_eld, 0, sizeof(read_eld)); break;
		}
		check("waits", !hotplug() && !commits && !infos);
	}

	/* the locks are taken again by the caller, and memory that there is not is no error of the hotplug */
	reset();
	says(8);
	deadlock = true;
	check("locks", hotplug() == -EDEADLK && !commits && !infos);
	deadlock = false;
	no_memory = true;
	check("locks", !hotplug() && !commits);
	no_memory = false;
	check("locks", !hotplug() && sounds == 1);

	printf("Checks %u\n", checks);
	return !!failures;
}
