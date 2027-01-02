// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2027 LibreELEC Hades
 *
 * The HDMI link of a DisplayPort to HDMI converter around Dolby Vision on i915 (linux-9916). The
 * included functions come from the patched kernel: those of intel_dp.c, and the ones of
 * drm_dp_helper.c that write and read the converter's DPCD. What is modelled is the converter, as
 * the DPCD of a protocol converter has it: who has the control of its link, FRL or TMDS, and the
 * time that each takes; and the ones that do not do what they are told.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
#define BIT(n) (1u << (n))
#include <dpcd.inc>

enum { HDMI_DOLBY_IEEE_OUI = 0x00d046 };
struct drm_connector { struct { int id; } base; const char *name; struct { struct { int max_lanes; } hdmi; } display_info; };
struct intel_connector { struct drm_connector base; };
struct drm_dp_aux { void *drm_dev; const char *name; };
struct hdmi_dolby_vendor_infoframe { bool signal; };
struct intel_crtc_state {
	struct { struct { struct { struct { unsigned int oui; } any; struct hdmi_dolby_vendor_infoframe dolby; } vendor; } hdmi; } infoframes;
};
#include <frl.inc>
struct intel_dp {
	struct drm_dp_aux aux;
	struct intel_connector *attached_connector;
	u8 dpcd[16], downstream_ports[16], pcon_dsc_dpcd[16];
	struct { int pcon_max_frl_bw; } dfp;
	struct intel_dp_pcon_frl frl;
};
struct intel_display { void *drm; int version; };

/* The converter and the display behind it */
static struct {
	unsigned long now;		/* ms */
	u8 config1, config2, status, post;
	unsigned long tmds_at, ready_at, trained_at;	/* when what it was told is done, 0 for never */
	int sink_frl;			/* Gbit/s, 0 for a display of HDMI 2.0 */
	int fail_training;		/* the next ones that do not end well */
	bool keeps_frl, no_aux;
	unsigned int writes, reads, infos, warnings;
	char trace[4096];
} pcon;
static struct intel_display dev;
static struct intel_connector connector = { .base = { .name = "DP-1" } };

#define to_intel_display(d) ((void)(d), &dev)
#define DISPLAY_VER(d) ((d)->version)
#define drm_dbg(...) ((void)0)
#define drm_dbg_kms(...) ((void)0)
#define EXPORT_SYMBOL(x)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define intel_dp_has_hdmi_sink(d) true
#define drm_dp_is_branch(d) ((d)[5] & 1)
#define drm_dp_pcon_enc_is_dsc_1_2(d) false
#define intel_hdmi_sink_max_frl_rate(c) pcon.sink_frl
#define intel_hdmi_sink_dsc_max_frl_rate(c) 0
#define drm_dp_pcon_hdmi_frl_link_error_count(...) ((void)0)

static __attribute__((format(printf, 2, 3))) void drm_info(void *drm, const char *format, ...) { pcon.infos++; }
static __attribute__((format(printf, 2, 3))) void drm_warn(void *drm, const char *format, ...) { pcon.warnings++; }

static void time_passes(unsigned int ms)
{
	pcon.now += ms;
	if (pcon.ready_at && pcon.now >= pcon.ready_at) {
		pcon.ready_at = 0;
		pcon.status |= DP_PCON_FRL_READY;
	}
	if (pcon.tmds_at && pcon.now >= pcon.tmds_at) {
		pcon.tmds_at = 0;
		pcon.post = 0;
		pcon.status |= DP_PCON_HDMI_TX_LINK_ACTIVE;
	}
	if (pcon.trained_at && pcon.now >= pcon.trained_at) {
		pcon.trained_at = 0;
		if (pcon.fail_training) {
			pcon.fail_training--;
			return;
		}
		pcon.post = DP_PCON_HDMI_MODE_FRL | (pcon.config2 & 0x3f) << 1;
		pcon.status |= DP_PCON_HDMI_TX_LINK_ACTIVE;
	}
}

#define poll_timeout_us(op, cond, sleep_us, timeout_us, before) ({		\
	unsigned long _end = pcon.now + (timeout_us) / 1000;			\
	int _ret;								\
	for (;;) {								\
		op;								\
		if (cond) { _ret = 0; break; }					\
		if (pcon.now > _end) { _ret = -ETIMEDOUT; break; }		\
		time_passes((sleep_us) / 1000);					\
	}									\
	_ret; })

static int drm_dp_dpcd_write_byte(struct drm_dp_aux *aux, unsigned int reg, u8 value)
{
	size_t used = strlen(pcon.trace);

	if (pcon.no_aux)
		return -EIO;
	pcon.writes++;
	snprintf(pcon.trace + used, sizeof(pcon.trace) - used, "%x=%02x ", reg, value);
	if (reg == DP_PCON_HDMI_LINK_CONFIG_2) {
		pcon.config2 = value;
		return 0;
	}
	if (reg != DP_PCON_HDMI_LINK_CONFIG_1)
		abort();

	/* Off with its control taken, or FRL told and not enabled: no link */
	if (!(value & DP_PCON_ENABLE_HDMI_LINK) && !pcon.keeps_frl) {
		pcon.status = 0;
		pcon.tmds_at = pcon.trained_at = 0;
	}
	if ((value & DP_PCON_ENABLE_LINK_FRL_MODE) && !(pcon.config1 & DP_PCON_ENABLE_LINK_FRL_MODE))
		pcon.ready_at = pcon.now + 20;
	if ((value & ~pcon.config1 & DP_PCON_ENABLE_HDMI_LINK) && !pcon.keeps_frl) {
		if (value & DP_PCON_ENABLE_LINK_FRL_MODE)
			pcon.trained_at = pcon.now + 150;
		else
			pcon.tmds_at = pcon.now + 60;
	}
	pcon.config1 = value;
	return 0;
}

static int drm_dp_dpcd_read_byte(struct drm_dp_aux *aux, unsigned int reg, u8 *value)
{
	if (pcon.no_aux)
		return -EIO;
	pcon.reads++;
	switch (reg) {
	case DP_PCON_HDMI_LINK_CONFIG_1: *value = pcon.config1; break;
	case DP_PCON_HDMI_TX_LINK_STATUS: *value = pcon.status; break;
	case DP_PCON_HDMI_POST_FRL_STATUS: *value = pcon.post; break;
	default: abort();
	}
	return 0;
}

#include <driver.inc>

static unsigned int checks, failures;
static const char *failed[32];
static void check(const char *group, bool passed)
{
	checks++;
	if (passed)
		return;
	for (unsigned int i = 0; i < failures; i++)
		if (!strcmp(failed[i], group))
			return;
	if (failures == 32)
		abort();
	failed[failures++] = group;
	printf("FAIL %s\n", group);
}

static struct intel_dp dp;
static const struct intel_crtc_state menus, dolby = {
	.infoframes.hdmi.vendor = { .any.oui = HDMI_DOLBY_IEEE_OUI, .dolby.signal = true },
};

/* An adapter of HDMI 2.1 that takes its link from the source, and a display that takes FRL */
static void reset(int version)
{
	memset(&pcon, 0, sizeof(pcon));
	memset(&dp, 0, sizeof(dp));
	dev.version = version;
	dp.attached_connector = &connector;
	dp.dpcd[5] = 1;
	dp.downstream_ports[2] = DP_PCON_SOURCE_CTL_MODE;
	dp.dfp.pcon_max_frl_bw = 40;
	pcon.sink_frl = 48;
}

static void output(const struct intel_crtc_state *state)
{
	intel_dp_pcon_set_hdmi_link(&dp, state);
	time_passes(300);
}

static bool link_is(bool frl)
{
	bool source = pcon.config1 & DP_PCON_ENABLE_SOURCE_CTL_MODE;

	return source && (pcon.status & DP_PCON_HDMI_TX_LINK_ACTIVE) && dp.frl.is_trained == frl &&
	       !!(pcon.post & DP_PCON_HDMI_MODE_FRL) == frl && (!frl || dp.frl.trained_rate_gbps == 40);
}

int main(void)
{
	static const int versions[] = { 12, 13, 14, 20, 30 };
	static const int before[] = { 9, 10, 11 };
	char as_before[sizeof(pcon.trace)];

	for (unsigned int i = 0; i < ARRAY_SIZE(versions); i++) {
		/* The menus, a film, one at another rate, and the menus again */
		reset(versions[i]);
		output(&menus);
		check("menus", link_is(true) && !pcon.infos);
		output(&dolby);
		check("film", link_is(false) && pcon.infos == 1);
		output(&dolby);
		check("film", link_is(false));
		output(&menus);
		check("back", link_is(true) && !pcon.warnings && !dp.frl.tmds_for_dv);
		unsigned int writes = pcon.writes;
		output(&menus);
		check("back", link_is(true) && pcon.writes == writes && pcon.infos == 3);

		/* A film first, from the converter's own choice */
		reset(versions[i]);
		pcon.post = DP_PCON_HDMI_MODE_FRL | 0x10 << 1;
		pcon.status = DP_PCON_HDMI_TX_LINK_ACTIVE;
		output(&dolby);
		check("first", link_is(false));

		/* The converter says that its link changed during the film: it is not trained for it */
		reset(versions[i]);
		output(&menus);
		output(&dolby);
		pcon.status = 0;
		intel_dp_handle_hdmi_link_status_change(&dp);
		time_passes(2000);
		check("link-lost", !dp.frl.is_trained && !(pcon.post & DP_PCON_HDMI_MODE_FRL) &&
		      !(pcon.config1 & DP_PCON_ENABLE_LINK_FRL_MODE));

		/* It does not go to TMDS: the link of the menus goes on, and the log says it */
		reset(versions[i]);
		output(&menus);
		pcon.keeps_frl = true;
		unsigned long since = pcon.now;
		output(&dolby);
		check("stays-frl", link_is(true) && pcon.warnings == 1 && pcon.now - since < 3000);

		/* Nor does it answer: nothing waits for ever, and the next output finds it */
		reset(versions[i]);
		output(&menus);
		pcon.no_aux = true;
		since = pcon.now;
		output(&dolby);
		check("no-answer", pcon.warnings == 1 && pcon.now - since < 1000);
		pcon.no_aux = false;
		output(&menus);
		check("no-answer", link_is(true));

		/* After the film the training fails once, and then for good */
		reset(versions[i]);
		output(&menus);
		output(&dolby);
		pcon.fail_training = 1;
		output(&menus);
		check("once-more", link_is(true) && !pcon.warnings);
		output(&dolby);
		pcon.fail_training = 1000;
		output(&menus);
		check("no-frl-after", link_is(false) && pcon.warnings == 1);

		/* Another display came during the film */
		reset(versions[i]);
		output(&menus);
		output(&dolby);
		pcon.sink_frl = 0;
		writes = pcon.writes;
		output(&menus);
		check("another-display", pcon.writes == writes && !pcon.warnings && pcon.infos == 1);

		/* Without Dolby Vision, what i915 did before, write by write */
		for (int fails = 0; fails < 3; fails++) {
			reset(versions[i]);
			pcon.fail_training = fails;
			for (int n = 0; n < 3; n++) {
				intel_dp_check_frl_training(&dp);
				time_passes(300);
			}
			strcpy(as_before, pcon.trace);
			reset(versions[i]);
			pcon.fail_training = fails;
			for (int n = 0; n < 3; n++)
				output(&menus);
			check("as-before", !strcmp(as_before, pcon.trace) && as_before[0] && !pcon.infos && !pcon.warnings);
		}

		/* A converter that i915 does not train is left to itself: an HDMI 2.0 display or converter */
		for (int other = 0; other < 3; other++) {
			reset(versions[i]);
			if (other == 0)
				pcon.sink_frl = 0;
			if (other == 1)
				dp.dfp.pcon_max_frl_bw = dp.downstream_ports[2] = 0;
			if (other == 2)
				dp.downstream_ports[2] = 0;
			output(&menus);
			output(&dolby);
			output(&menus);
			check("left-alone", !pcon.writes && !pcon.infos && !pcon.warnings);
		}
	}

	/* Before display version 12 nothing trains it, and the tunnel does not take its link from it */
	for (unsigned int i = 0; i < ARRAY_SIZE(before); i++) {
		reset(before[i]);
		check("before-12", !intel_dp_pcon_dv_trains_frl(&dp) && !intel_dp_pcon_dv_in_tmds(&dp, &dolby));
	}
	check("before-12", !intel_dv_pcon_trains_frl(11, 48, true, true) && intel_dv_pcon_trains_frl(12, 48, true, true));

	printf("Checks %u\n", checks);
	return !!failures;
}
