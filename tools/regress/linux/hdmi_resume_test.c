// SPDX-License-Identifier: GPL-2.0-or-later
/* Intel HDMI restore and hotplug. One tick per ms, with a blocking modeset. */
#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "intel_hdmi_scdc_settle.h"

typedef unsigned char u8;
#define HZ 1000
#define BIT(n) (1U << (n))
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, y) ((x) = (y))
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define time_before(a, b) ((long)((a) - (b)) < 0)
#define time_after(a, b) time_before(b, a)
#define time_after_eq(a, b) (!time_before(a, b))
#define jiffies_to_msecs(t) ((unsigned int)(t))
#define msecs_to_jiffies(t) ((unsigned long)(t))
#define drm_info(d, ...) log_line((d), __VA_ARGS__)
#define str_yes_no(v) ((v) ? "yes" : "no")
#define SCDC_CLOCK_DETECT 1
#define SCDC_CH0_LOCK 2
#define SCDC_CH1_LOCK 4
#define SCDC_CH2_LOCK 8
#define SCDC_SCRAMBLING_STATUS 1
#define drm_err(d, ...) ((void)(d))
#define drm_dbg_kms(d, ...) ((void)(d))
#define drm_WARN_ON(d, c) assert(!(c))
#define to_intel_display(c) (&display_device)
#define to_intel_crtc(c) (c)
#define to_intel_crtc_state(c) (c)
#define to_intel_connector(c) (c)
#define intel_crtc_has_type(c, t) (true)
#define drm_modeset_lock(m, c) (0)
#define try_wait_for_completion(p) (*(p))
#define enc_to_intel_hdmi(e) (&(e)->hdmi)
#define SCDC_TMDS_CONFIG 0x20
#define SCDC_SCRAMBLER_STATUS 0x21
#define SCDC_STATUS_FLAGS_0 0x40
#define SCDC_SCRAMBLING_ENABLE 1
#define SCDC_TMDS_BIT_CLOCK_RATIO_BY_40 2
#define connector_status_connected 1

struct intel_display { void *drm; };
struct drm_modeset_acquire_ctx { int unused; };
struct intel_crtc_state {
	struct { bool active; } hw;
	bool hdmi_high_tmds_clock_ratio, hdmi_scrambling;
};
struct intel_crtc { struct { struct intel_crtc_state *state; } base; int pipe; };
struct commit { bool hw_done; };
struct drm_connector_state { struct intel_crtc *crtc; struct commit *commit; };
struct i2c_adapter { int result; unsigned int reads; };
struct intel_connector {
	struct {
		struct drm_connector_state *state;
		struct { int id; } base;
		const char *name;
		struct i2c_adapter *ddc;
		int status;
	} base;
	bool hdmi_resumed, hpd_held, hpd_down, hpd_back, hpd_back_said;
	bool output_set_up, output_off, relinked, relink_off_due;
	bool relink_repair_due, hdmi_scdc_deferred;
	unsigned long output_set_up_at, output_off_at, relinked_at;
	unsigned long hpd_low_since, hpd_down_at, hpd_back_at, hdmi_scdc_fix_since;
	unsigned int hpd_held_ms, hdmi_scdc_fixes;
	int hotplug_retries;
};
struct intel_hdmi { struct intel_connector *attached_connector; };
struct intel_encoder { struct intel_hdmi hdmi; };
struct intel_atomic_state { bool resume_outputs; };

static unsigned long jiffies;
static unsigned int waits, commits, spent_off;
static int modeset_result;
static struct intel_display display_device;
static struct intel_connector sink;
static struct intel_encoder encoder = {{&sink}};
static struct intel_crtc_state mode;
static struct intel_crtc crtc = {{&mode}, 0};
static struct drm_connector_state connection;
static struct i2c_adapter bus;

static void __attribute__((format(printf, 2, 3))) log_line(void *drm, const char *format, ...)
{
	(void)drm;
	(void)format;
}

static void msleep(unsigned int ms)
{
	waits += ms;
	jiffies += ms;
}

static int drm_scdc_readb(struct i2c_adapter *ddc, int reg, u8 *value)
{
	if (reg == SCDC_TMDS_CONFIG) {
		ddc->reads++;
		if (ddc->result < 0)
			return ddc->result;
		*value = ddc->result;
	} else {
		assert(reg == SCDC_STATUS_FLAGS_0 || reg == SCDC_SCRAMBLER_STATUS);
		*value = 0;
	}
	return 0;
}

static int intel_modeset_commit_pipes(struct intel_display *display, unsigned int pipes,
				      struct drm_modeset_acquire_ctx *ctx);

#include "link.inc"

static void enable(bool restored)
{
	struct intel_atomic_state state = {restored};

	intel_hdmi_relink_off(&sink);
	record_enable(&sink, &state, &mode);
}

static int intel_modeset_commit_pipes(struct intel_display *display, unsigned int pipes,
				      struct drm_modeset_acquire_ctx *ctx)
{
	assert(display == &display_device && pipes == BIT(crtc.pipe) && ctx);
	commits++;
	if (modeset_result)
		return modeset_result;
	record_disable(&sink);
	jiffies += spent_off;
	enable(false);
	return 0;
}

static void start(unsigned int policy, bool restored, unsigned long now)
{
	jiffies = now;
	sink = (struct intel_connector){0};
	mode = (struct intel_crtc_state){{true}, true, true};
	connection = (struct drm_connector_state){&crtc, NULL};
	bus = (struct i2c_adapter){0};
	sink.base.state = &connection;
	sink.base.ddc = &bus;
	sink.base.name = "HDMI";
	sink.base.status = connector_status_connected;
	commits = waits = spent_off = modeset_result = 0;
	hdmi_resume_relink = policy;
	scdc_recheck = true;
	scdc_settle_ms = 500;
	hdmi_relink_off_ms = 300;
	hpd_hold_ms = 3000;
	enable(restored);
}

static void pulse(unsigned int after, unsigned int low, unsigned int edid)
{
	jiffies += after;
	intel_hdmi_hpd_low(&sink);
	assert(intel_hdmi_hpd_hold(&sink));
	jiffies += low / 2;
	intel_hdmi_hpd_low(&sink);
	assert(intel_hdmi_hpd_hold(&sink));
	jiffies += low - low / 2;
	record_rise(&sink);
	jiffies += edid;
	intel_hdmi_hpd_high(&sink);
	/* A probe with no new edge must not lose the measured duration. */
	record_rise(&sink);
	intel_hdmi_hpd_high(&sink);
}

static void look(unsigned int after, int config, int retries)
{
	struct drm_modeset_acquire_ctx ctx = {0};

	jiffies += after;
	bus.result = config;
	sink.hotplug_retries = retries;
	sink.hdmi_scdc_deferred = false;
	assert(intel_hdmi_reset_link(&encoder, &ctx) == modeset_result);
	assert(!sink.relink_repair_due);
}

static void receiver(void)
{
	for (unsigned int p = 0; p < 4; p++) {
		start(p, true, 100);
		pulse(317, 1020, 30);
		assert(sink.hpd_held_ms == 1020);
		look(4, 0, 0);
		assert(bus.reads == 1 && sink.hdmi_scdc_deferred == !!(p & 1));
		if (p & 1) {
			assert(!waits && !commits && !sink.hdmi_scdc_fixes);
			assert(hdmi_scdc_look_again(0, true));
			look(1080, 0, 1);
		}
		assert(commits == 1 && sink.hdmi_scdc_fixes == 1);
		assert(waits == (p & 2 ? 300U : 0U));
		assert(!sink.hdmi_resumed && !sink.relink_off_due);
		enable(false);
		assert(waits == (p & 2 ? 300U : 0U));
		printf("policy %u: reads %u, repairs %u, additional time off %u ms\n",
		       p, bus.reads, commits, waits);
	}
}

static void limits(void)
{
	const unsigned int width[] = {400, 999, 1000, 1020, 3000, 3001};
	const unsigned int policy[] = {0, 1, 2, 3, 4, UINT_MAX};

	for (unsigned int j = 0; j < sizeof(policy) / sizeof(policy[0]); j++)
		for (unsigned int k = 0; k < sizeof(width) / sizeof(width[0]); k++)
			for (int pm = 0; pm < 2; pm++)
				for (int bits = 0; bits <= 3; bits++) {
					bool eligible = pm && bits == 0 && policy[j] <= 3 &&
							width[k] >= 1000 && width[k] <= 3000;
					bool defer = eligible && (policy[j] & 1);

					start(policy[j], pm, ULONG_MAX - 350);
					pulse(3000, width[k], 35);
					look(4, bits, 0);
					assert(sink.hdmi_scdc_deferred == defer);
					assert(commits == (unsigned int)(bits != 3 && !defer));
					if (defer)
						look(496, bits, 1);
					assert(commits == (unsigned int)(bits != 3));
					assert(waits == (eligible && (policy[j] & 2) ? 300U : 0U));
				}
	puts("288 combinations: pulse length, both TMDS bits, policy and resume");
}

static void control(void)
{
	struct commit pending = {false};

	start(3, true, ULONG_MAX - 400);
	pulse(317, 1020, 30);
	look(4, 0, 0);
	look(1080, 3, 1);
	assert(!waits && !commits && !sink.hdmi_scdc_deferred);
	enable(false);
	assert(!waits);

	start(3, true, 0);
	pulse(317, 1020, 30);
	connection.commit = &pending;
	look(4, 0, 0);
	assert(!bus.reads && sink.hdmi_scdc_deferred);
	pending.hw_done = true;
	look(20, -1, 1);
	assert(bus.reads == 1 && !waits && !commits);
	look(1000, 0, 2);
	assert(waits == 300 && commits == 1);

	start(3, true, 0);
	pulse(317, 1020, 30);
	look(4, 0, 14);
	assert(!sink.hdmi_scdc_deferred && commits == 1 && waits == 300);
	assert(!hdmi_scdc_look_again(14, true));
	assert(hdmi_scdc_look_again(13, true));

	start(3, true, 0);
	scdc_settle_ms = hdmi_relink_off_ms = 0;
	pulse(317, 1020, 30);
	look(4, 0, 0);
	assert(commits == 1 && !waits && !sink.relinked);

	start(3, true, 0);
	scdc_recheck = false;
	pulse(317, 1020, 30);
	look(4, 0, 0);
	assert(commits == 1 && !waits && !sink.relinked);

	start(3, true, 0);
	look(5767, 3, 0);
	assert(!commits && !waits);
	pulse(3001, 1020, 30);
	look(4, 0, 0);
	assert(sink.hdmi_scdc_deferred && !commits);
	spent_off = 90;
	look(1080, 0, 1);
	assert(commits == 1 && waits == 210);
	look(2200, 0, 2);
	assert(commits == 2 && waits == 420);
	look(5000, 0, 3);
	assert(commits == 3 && waits == 420);
	look(1, 0, 4);
	assert(commits == 3 && !sink.relink_repair_due);

	start(3, true, 0);
	pulse(317, 1020, 30);
	look(15000, 0, 0);
	assert(commits == 1 && !waits);

	start(2, true, 0);
	pulse(317, 1020, 30);
	modeset_result = -5;
	look(4, 0, 0);
	enable(false);
	assert(commits == 1 && !waits);

	start(3, true, 0);
	pulse(317, 1020, 30);
	sink.hdmi_scdc_fixes = 3;
	sink.hdmi_scdc_fix_since = jiffies;
	look(500, 0, 0);
	assert(!waits && !commits);
	enable(false);
	assert(!waits);

	start(3, true, 0);
	pulse(317, 1020, 30);
	sink.base.status = 0;
	look(4, 0, 0);
	assert(!bus.reads && !commits && !waits);

	start(3, true, 0);
	mode.hdmi_scrambling = false;
	enable(true);
	pulse(317, 1020, 30);
	look(4, 0, 0);
	assert(commits == 1 && !waits);

	start(3, true, 0);
	jiffies += 317;
	intel_hdmi_hpd_low(&sink);
	assert(intel_hdmi_hpd_hold(&sink));
	jiffies += 3000;
	assert(!intel_hdmi_hpd_hold(&sink));
	record_rise(&sink);
	assert(!sink.hpd_held_ms);

	start(3, true, 0);
	pulse(317, 1020, 30);
	struct intel_connector other = sink;
	other.hdmi_resumed = false;
	bool repair;
	assert(!intel_hdmi_scdc_settle(&other, 0, &repair) && !repair);
	assert(intel_hdmi_scdc_settle(&sink, 0, &repair) && repair);
	puts("PASS: retries, caps, independent links and cleanup");
}

int main(void)
{
	assert(hdmi_resume_relink == 0 && scdc_recheck && hpd_hold_ms == 3000);
	assert(hdmi_relink_off_ms == 300 && scdc_settle_ms == 500);
	receiver();
	limits();
	control();
	return 0;
}
