// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The trial of a display whose Dolby block is of a version above 2, and that of the Standard form on one whose block
// says Low-Latency only (dv_unread.py): the EDID rule of
// include/drm/drm_dvbridge.h as the patches of the recipe leave it, on EDIDs put together here from known data blocks,
// so that what each one has is known without reading it. Built twice: with the header of the recipe (WITH_UNREAD=1) and
// with that of the same recipe without the patch of the trial.
//
// Lines that start with "= " are every field and every answer that both headers have: dv_unread.py compares them.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#include "drm_dvbridge.h"

static unsigned int checks, failed;

// (what fails is said, and counted, once: with the first EDID that shows it)
static void ok(bool good, const char *what, unsigned int n)
{
	static const char *said[16];

	checks++;
	if (good)
		return;
	for (unsigned int i = 0; i < failed && i < 16; i++)
		if (!strcmp(said[i], what))
			return;
	if (failed < 16)
		said[failed] = what;
	failed++;
	printf("FAILED %s (EDID %u)\n", what, n);
}

#define DOLBY 0x01, 0x46, 0xd0, 0x00
// The data blocks, their header first. The first is that of the display of a report: version 4, 10 bytes.
static const struct {
	u8 size, version;		// version: 0xff, no Dolby block
	bool unread, qs;
	u8 b[32];
	bool ll;			// Low-Latency only: version 2, interface 0 or 1
} pool[] = {
	{10, 4, true, false, {0xe9, DOLBY, 0x81}},
	{12, 3, true, false, {0xeb, DOLBY, 0x60, 0x00, 0x02}},
	{6, 7, true, false, {0xe5, DOLBY, 0xe0}},
	{26, 5, true, false, {0xf9, DOLBY, 0xa3, 0x10, 0x03}},
	{5, 0, false, false, {0xe4, DOLBY}},	// (no byte for a version)
	{12, 2, false, false, {0xeb, DOLBY, 0x40, 0x00, 0x02}},
	{12, 2, false, false, {0xeb, DOLBY, 0x40}, true},
	{12, 2, false, false, {0xeb, DOLBY, 0x44, 0x20, 0x25, 0x9b}, true},
	{12, 2, false, false, {0xeb, DOLBY, 0x44, 0x20, 0x27, 0x9b}},
	{10, 2, false, false, {0xe9, DOLBY, 0x40, 0x00, 0x02}},
	{12, 1, false, false, {0xeb, DOLBY, 0x2a, 0x40, 0x30, 0x41}},
	{12, 1, false, false, {0xeb, DOLBY, 0x2a, 0x40, 0x30, 0x40}},
	{15, 1, false, false, {0xee, DOLBY, 0x24, 0x10, 0x80}},
	{26, 0, false, false, {0xf9, DOLBY, 0x02, 0x10, 0x20}},
	{3, 0xff, false, true, {0xe2, 0x00, 0x4a}},
	{3, 0xff, false, false, {0xe2, 0x00, 0x0a}},
	{7, 0xff, false, false, {0xe6, 0x06, 0x0d, 0x01, 0x8b, 0x60, 0x40}},
	{8, 0xff, false, false, {0xe7, 0x01, 0x8b, 0x84, 0x90, 0x81, 0x00, 0x00}},
	{4, 0xff, false, false, {0x23, 0x09, 0x07, 0x07}},
};

static u32 seed = 1;

static u32 any(u32 n)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed % n;
}

static void sum(u8 *b)
{
	u8 s = 0;

	for (int i = 0; i < 127; i++)
		s += b[i];
	b[127] = -s;
}

int main(void)
{
	static const u8 magic[8] = {0, 255, 255, 255, 255, 255, 255, 0};
	unsigned int tried = 0, several = 0, standard = 0;
	u64 hash = 14695981039346656037ull;

	for (unsigned int n = 0; n < 200000; n++) {
		const unsigned int blocks = 1 + any(4);
		static const int tries[] = {0, 1, 2, 3, 6, 7};	// (the blocks that a trial is for)
		const int only = any(2) ? tries[any(6)] : -1;	// one Dolby block at most, or copies of it
		struct drm_dvbridge_sink s;
		int dolby = -1;		// the one Dolby block of the EDID, -2 two different ones
		bool qs = false, good = true;
		u8 e[4 * 128 + 1] = {0};

		memcpy(e, magic, 8);
		e[126] = blocks - 1;
		sum(e);
		for (unsigned int b = 1; b < blocks; b++) {
			u8 *x = e + b * 128;
			bool taken = true;

			x[0] = any(8) ? 0x02 : 0x70;
			x[1] = 3;
			x[2] = 4;
			taken = x[0] == 0x02;
			for (unsigned int i = any(4); i; i--) {
				int d = any(3) ? any(4) + (any(2) ? 0 : 11) : any(sizeof(pool) / sizeof(*pool));

				if (only >= 0 && pool[d].version != 0xff)
					d = only;
				if (x[2] + pool[d].size > 127)
					break;
				memcpy(x + x[2], pool[d].b, pool[d].size);
				x[2] += pool[d].size;
			}
			if (!any(12)) {		// a block that is not valid: nothing of it counts
				if (any(2)) {
					sum(x);
					x[60] ^= 0x10;
				} else {
					x[2] = 2;
					sum(x);
				}
				continue;
			}
			sum(x);
			for (unsigned int p = 4; taken && p < x[2]; p += (x[p] & 31) + 1)
				for (unsigned int d = 0; d < sizeof(pool) / sizeof(*pool); d++) {
					if (pool[d].b[0] != x[p] || memcmp(pool[d].b, x + p, pool[d].size))
						continue;
					qs |= pool[d].qs;
					if (pool[d].version != 0xff)
						dolby = dolby == -1 || dolby == (int)d ? (int)d : -2;
				}
		}
		if (!any(40)) {			// a base block that is not valid
			e[100] ^= 1;
			good = false;
		}
		memset(&s, 1, sizeof(s));	// (whatever was there: every yes or no a yes)
		drm_dvbridge_edid_read(e, blocks * 128, &s);

		const u32 old[] = {s.result, s.skipped, s.version, s.standard, s.low_latency, s.p60, s.qs, s.hdmi14b,
				   s.hdmi14b_p60, s.hdmi14b_qs, s.hdmi14b_result, drm_dvbridge_sink_takes(&s, false),
				   drm_dvbridge_sink_takes(&s, true), drm_dvbridge_sink_takes_hdmi14b(&s)};

		for (unsigned int i = 0; i < sizeof(old) / sizeof(*old); i++)
			hash = (hash ^ old[i]) * 1099511628211ull;
		if (n % 1000 == 999)
			printf("= %u %016llx\n", n + 1, (unsigned long long)hash);
#if WITH_UNREAD
		const bool one = good && dolby >= 0 && pool[dolby].unread;
		const bool ll = good && dolby >= 0 && pool[dolby].ll;

		ok(s.unread == one, "a Dolby block of a version above 2 that is the only one", n);
		ok(!one || s.unread_qs == qs, "QS anywhere in the EDID", n);
		ok(drm_dvbridge_sink_takes_unread(&s, false) == ((one || ll) && qs), "the display is tried in Standard", n);
		ok(!drm_dvbridge_sink_takes_unread_why(&s, false) == ((one || ll) && qs), "why it is not tried in Standard", n);
		ok((one || ll) == !strstr(drm_dvbridge_sink_takes_unread_why(&s, false) ? drm_dvbridge_sink_takes_unread_why(&s, false) : "",
					  "of a version above 2"), "the reason is of the block, or of QS", n);
		ok(drm_dvbridge_sink_takes_unread(&s, true) == one, "the display is tried in Low-Latency", n);
		ok(!drm_dvbridge_sink_takes_unread_why(&s, true) == one, "why it is not tried in Low-Latency", n);
		ok(!one || (!drm_dvbridge_sink_takes(&s, false) && !drm_dvbridge_sink_takes(&s, true) &&
			    !drm_dvbridge_sink_takes_hdmi14b(&s) && !s.p60),
		   "such a display takes nothing without the trial, and nothing above 2160p30 in it", n);
		ok(!ll || (!drm_dvbridge_sink_takes(&s, false) && drm_dvbridge_sink_takes(&s, true) && s.p60),
		   "a display of Low-Latency only takes that alone without the trial, up to 2160p60", n);
		tried += one && qs;
		standard += ll && qs;
		several += dolby == -2;
#endif
	}
#if WITH_UNREAD
	ok(tried > 10000 && several > 10000 && standard > 4000, "enough EDIDs of each kind", 0);
	printf("EDIDs: 200000, %u tried, %u tried in Standard whose block says Low-Latency only, %u with several Dolby blocks\n",
	       tried, standard, several);
#endif
	(void)ok;
	printf("checks %u failed %u\n", checks, failed);
	return failed != 0;
}
