// SPDX-License-Identifier: GPL-2.0-or-later
/* Intel HDMI restore and hotplug. One tick per ms, with a blocking modeset. */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "intel_hdmi_scdc_settle.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef long long s64;
#define HZ 1000
#define BIT(n) (1U << (n))
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, y) ((x) = (y))
#define min(a, b) ((a) < (b) ? (a) : (b))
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
#define CEC_PHYS_ADDR_INVALID 0xffff
#define ktime_get() (jiffies)
#define ktime_to_ms(t) ((s64)(t))

struct i2c_adapter { int result; unsigned int reads; u8 scrambler, flags; bool gone; };
static int drm_scdc_readb(struct i2c_adapter *ddc, int reg, u8 *value);
#include <drm/drm_hdmi_descrambling.h>

struct intel_display { void *drm; };
struct drm_modeset_acquire_ctx { int unused; };
struct drm_display_mode { int crtc_clock, crtc_htotal, crtc_vtotal; };
struct intel_crtc_state {
	struct { bool active; struct drm_display_mode adjusted_mode; } hw;
	bool hdmi_high_tmds_clock_ratio, hdmi_scrambling;
	int port_clock;
};
struct intel_crtc {
	struct { struct { u32 id; } base; struct intel_crtc_state *state; } base;
	int pipe;
};
struct commit { bool hw_done; };
struct drm_connector_state { struct intel_crtc *crtc; struct commit *commit; };
struct intel_connector {
	struct {
		struct drm_connector_state *state;
		struct { int id; } base;
		const char *name;
		struct i2c_adapter *ddc;
		int status;
		struct { unsigned short source_physical_address; } display_info;
	} base;
	struct { int port_clock, dot_clock, htotal, vtotal; } output_off_link;
	bool hdmi_resumed, hpd_held, hpd_down, hpd_back, hpd_back_said;
	bool output_set_up, output_off, relinked, relink_off_due;
	bool relink_repair_due, hdmi_scdc_deferred;
	unsigned long output_set_up_at, output_off_at, relinked_at;
	unsigned long hpd_low_since, hpd_down_at, hpd_back_at, hdmi_scdc_fix_since;
	unsigned int hpd_held_ms, hdmi_scdc_fixes;
	int hotplug_retries;
	struct drm_hdmi_descrambling hdmi_descrambling;
	u32 hdmi_display, hdmi_descrambling_said;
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
static struct intel_crtc crtc = {{{80}, &mode}, 0};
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
		if (ddc->gone)
			return -EIO;
		*value = reg == SCDC_SCRAMBLER_STATUS ? ddc->scrambler : ddc->flags;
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
	intel_hdmi_mode_change_off(&sink, &mode);
	record_enable(&sink, &state, &mode);
	intel_hdmi_descrambling_set_up(&sink, &mode);
}

static int intel_modeset_commit_pipes(struct intel_display *display, unsigned int pipes,
				      struct drm_modeset_acquire_ctx *ctx)
{
	assert(display == &display_device && pipes == BIT(crtc.pipe) && ctx);
	commits++;
	if (modeset_result)
		return modeset_result;
	record_disable(&sink, &mode);
	jiffies += spent_off;
	enable(false);
	return 0;
}

static void start(int policy, bool restored, unsigned long now)
{
	jiffies = now;
	sink = (struct intel_connector){0};
	mode = (struct intel_crtc_state){{true, {594000, 4400, 2250}}, true, true, 594000};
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
	hdmi_change_off_ms = -1;
	hpd_hold_ms = 3000;
	hdmi_descrambling = DRM_HDMI_DESCRAMBLING_DECLARED;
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
	if (!retries)
		drm_hdmi_descrambling_hotplug(&sink.hdmi_descrambling);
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

	/* What it does by itself: a later look only after system resume, the port off either way */
	for (int restored = 0; restored < 2; restored++) {
		start(INTEL_HDMI_RESUME_AUTO, restored, 100);
		pulse(354, 1017, 30);
		look(4, 0, 0);
		assert(sink.hdmi_scdc_deferred == restored);
		assert(commits == !restored && waits == (restored ? 0U : 300U));
		if (restored)
			look(1040, 0, 1);
		assert(commits == 1 && waits == 300 && !sink.relink_off_due);
		enable(false);
		assert(waits == 300);

		/* a display's own answer to a change of mode is shorter: at once, as ever */
		start(INTEL_HDMI_RESUME_AUTO, restored, 100);
		pulse(354, 600, 30);
		look(4, 0, 0);
		assert(commits == 1 && !waits && !sink.hdmi_scdc_deferred);

		/* nor is the port kept off for a sink that keeps its half of the link */
		start(INTEL_HDMI_RESUME_AUTO, restored, 100);
		pulse(354, 1017, 30);
		look(4, 1, 0);
		assert(commits == 1 && !waits && !sink.hdmi_scdc_deferred);
	}
	puts("PASS: automatic, after system resume and after a change of mode");
}

static void limits(void)
{
	const unsigned int width[] = {400, 999, 1000, 1020, 3000, 3001};
	const int policy[] = {0, 1, 2, 3, 4, INTEL_HDMI_RESUME_AUTO, -2, INT_MIN, INT_MAX};

	for (unsigned int j = 0; j < sizeof(policy) / sizeof(policy[0]); j++)
		for (unsigned int k = 0; k < sizeof(width) / sizeof(width[0]); k++)
			for (int pm = 0; pm < 2; pm++)
				for (int bits = 0; bits <= 3; bits++) {
					bool automatic = policy[j] == INTEL_HDMI_RESUME_AUTO;
					bool eligible = bits == 0 && width[k] >= 1000 && width[k] <= 3000 &&
							(automatic || (pm && policy[j] >= 0 && policy[j] <= 3));
					bool defer = eligible && (automatic ? pm : policy[j] & 1);

					start(policy[j], pm, ULONG_MAX - 350);
					pulse(3000, width[k], 35);
					look(4, bits, 0);
					assert(sink.hdmi_scdc_deferred == defer);
					assert(commits == (unsigned int)(bits != 3 && !defer));
					if (defer)
						look(496, bits, 1);
					assert(commits == (unsigned int)(bits != 3));
					assert(waits == (eligible && (automatic || (policy[j] & 2)) ? 300U : 0U));
				}
	puts("432 combinations: pulse length, both TMDS bits, policy and resume");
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

/* The sink keeps the TMDS config of the link, and descrambles it (@locked) or not */
static void says(bool locked)
{
	bus.scrambler = locked ? SCDC_SCRAMBLING_STATUS : 0;
	bus.flags = locked ? SCDC_CLOCK_DETECT | SCDC_CH0_LOCK | SCDC_CH1_LOCK | SCDC_CH2_LOCK :
			     SCDC_CLOCK_DETECT;
}

static void start_locked(void)
{
	start(0, false, ULONG_MAX - 2000);
	sink.hdmi_display = 7;
	says(true);
	enable(false);
	pulse(317, 1020, 30);
}

static void descrambling(void)
{
	/* lost after a pulse: once the sink is back a moment, with the port off for 300 ms first */
	start_locked();
	says(false);
	look(4, 3, 0);
	assert(!commits && sink.hdmi_scdc_deferred && hdmi_scdc_look_again(0, true));
	look(300, 3, 1);
	assert(!commits && sink.hdmi_scdc_deferred);
	look(1000, 3, 2);
	assert(commits == 1 && waits == 300 && sink.hdmi_scdc_deferred);
	says(true);
	look(1000, 3, 3);
	assert(commits == 1 && !sink.hdmi_scdc_deferred);
	/* lost again, after another pulse */
	pulse(317, 1020, 30);
	says(false);
	look(4, 3, 0);
	look(1000, 3, 1);
	assert(commits == 2 && waits == 600);
	/* which does not help: left as it is, at once and later */
	for (int event = 0; event < 20; event++) {
		for (int retry = 0; retry < 5; retry++)
			look(1000, 3, retry);
		pulse(20000, 1020, 30);
	}
	assert(commits == 2 && waits == 600);

	/* the modeset had to back off: the attempt is still there */
	start_locked();
	says(false);
	look(4, 3, 0);
	modeset_result = -EDEADLK;
	look(1000, 3, 1);
	modeset_result = 0;
	look(0, 3, 1);
	assert(commits == 2 && waits == 300);

	/* a sink that never said it, one that cannot be read, one that is off, one left by the user */
	for (int sort = 0; sort < 5; sort++) {
		start_locked();
		if (sort == 0)
			sink.hdmi_descrambling = (struct drm_hdmi_descrambling){0};
		says(false);
		bus.gone = sort == 1;
		if (sort == 2)
			bus.flags = 0;
		if (sort == 3)
			hdmi_descrambling = DRM_HDMI_DESCRAMBLING_LOG;
		mode.hdmi_high_tmds_clock_ratio = sort != 4;
		for (int retry = 0; retry < 14; retry++)
			look(1000, sort == 4 ? 1 : 3, retry);
		assert(!commits && !waits);
	}
	puts("PASS: descrambling lost with the TMDS config kept");
}

/* The output goes from one mode to another in one commit, @between ms apart: how long it waited */
static unsigned int change(const struct drm_display_mode *from, int from_khz,
			   const struct drm_display_mode *to, int to_khz, unsigned long between)
{
	unsigned int before;

	mode = (struct intel_crtc_state){{true, *from}, false, false, from_khz};
	enable(false);
	before = waits;
	jiffies += 20000;
	record_disable(&sink, &mode);
	jiffies += between;
	mode = (struct intel_crtc_state){{true, *to}, false, false, to_khz};
	enable(false);
	return waits - before;
}

/*
 * Issue #78: 3840x2160 at 30 and 23.976 Hz through an AV receiver (EDID 2.5.0.0), 297000 and
 * 296703 kHz: the port off for 300 ms in all, and nothing of that anywhere else
 */
static void changes(void)
{
	static const struct drm_display_mode p60 = {594000, 4400, 2250}, p30 = {297000, 4400, 2250},
		p24 = {297000, 5500, 2250}, p23 = {296703, 5500, 2250}, p1080 = {148352, 2200, 1125};
	unsigned int same;

	puts("change:");
	fflush(stdout);
	start(0, false, ULONG_MAX - 30000);
	sink.base.display_info.source_physical_address = 0x2500;
	same = waits;
	assert(change(&p30, 297000, &p23, 296703, 12) == 288);
	assert(change(&p23, 296703, &p30, 297000, 12) == 288);
	assert(change(&p30, 297000, &p24, 297000, 299) == 1);
	assert(change(&p30, 297000, &p23, 296703, 300) == 0);
	/* turned off, and on again much later in another mode */
	assert(change(&p30, 297000, &p23, 296703, 4000000) == 0);
	/* (more ms than an unsigned int holds, 49.7 days) */
	assert(change(&p30, 297000, &p23, 296703, UINT_MAX + 6UL) == 0);
	/* the same timing: Dolby Vision or HDR that comes or goes; another depth; another clock */
	assert(change(&p23, 296703, &p23, 296703, 12) == 0);
	assert(change(&p23, 296703, &p23, 370879, 12) == 0);
	assert(change(&p60, 594000, &p23, 296703, 12) == 0);
	assert(change(&p60, 594000, &p23, 370879, 12) == 0);
	assert(change(&p1080, 148352, &p23, 296703, 12) == 0);
	/* the TV right behind the PC, an EDID without the address, and one without HDMI data */
	sink.base.display_info.source_physical_address = 0x2000;
	assert(change(&p30, 297000, &p23, 296703, 12) == 0);
	sink.base.display_info.source_physical_address = 0;
	assert(change(&p30, 297000, &p23, 296703, 12) == 0);
	sink.base.display_info.source_physical_address = CEC_PHYS_ADDR_INVALID;
	assert(change(&p30, 297000, &p23, 296703, 12) == 0);
	/* chosen: at each mode set, or never */
	hdmi_change_off_ms = 500;
	assert(change(&p23, 296703, &p23, 296703, 12) == 488);
	hdmi_change_off_ms = 60000;
	assert(change(&p60, 594000, &p23, 296703, 0) == INTEL_HDMI_RELINK_OFF_MAX_MS);
	hdmi_change_off_ms = 0;
	sink.base.display_info.source_physical_address = 0x2500;
	assert(change(&p30, 297000, &p23, 296703, 12) == 0);
	assert(waits > same);

	/* a relink that kept the port off already: not once more */
	start(2, true, 0);
	sink.base.display_info.source_physical_address = 0x2500;
	mode = (struct intel_crtc_state){{true, p30}, false, false, 297000};
	enable(true);
	jiffies += 5000;
	sink.hpd_back_at = jiffies;
	sink.relink_off_due = true;
	record_disable(&sink, &mode);
	mode = (struct intel_crtc_state){{true, p23}, false, false, 296703};
	waits = 0;
	enable(false);
	assert(waits == 300);
	puts("PASS: the off time at a change of mode");
}

int main(void)
{
	assert(hdmi_resume_relink == INTEL_HDMI_RESUME_AUTO && scdc_recheck && hpd_hold_ms == 3000);
	assert(hdmi_relink_off_ms == 300 && scdc_settle_ms == 500 && hdmi_change_off_ms == -1);
	receiver();
	limits();
	control();
	descrambling();
	changes();
	return 0;
}
