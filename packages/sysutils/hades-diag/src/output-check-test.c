// SPDX-License-Identifier: GPL-2.0-or-later
/* Copyright (C) 2026-present Hades */
/*
 * Host test of output-check-analysis.c: the test pictures, and the judgement of the CRCs of pipes and CRCs
 * modelled here (the identity, curves, range conversion, truncation, dither in time and in space, swapped
 * components, an inversion, a curve on red alone, green mixed with red; a CRC-32 over the whole output,
 * three CRC-16 one per component, a sum that is no CRC, a CRC that never changes). Each case says what the
 * check must answer, and where the relation breaks. Exit status 0: all as expected.
 */
#include "output-check.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 64
#define H 48
#define SEED 0x4861646573ULL

static int checks, failures;

#define CHECK(cond, ...)                                                                           \
	do {                                                                                       \
		checks++;                                                                          \
		if (!(cond)) {                                                                     \
			failures++;                                                                \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);                                \
			printf(__VA_ARGS__);                                                       \
			printf("\n");                                                              \
		}                                                                                  \
	} while (0)

/* ---- pipes: what a display pipe does to the 0x00RRGGBB of pixel (x, y) of frame n ---- */
enum pipe_kind {
	P_IDENTITY,
	P_GAMMA,	/* a curve on each component */
	P_LIMITED,	/* full range to limited range */
	P_TRUNC6,	/* the two low bits dropped */
	P_TEMPORAL,	/* a dither that changes from frame to frame */
	P_SPATIAL,	/* a fixed dither by position, of a value scaled by 257/256 (a prescale) */
	P_SWAP_RB,	/* red and blue exchanged */
	P_INVERT,	/* every bit inverted */
	P_CURVE_RED,	/* a curve on red alone, green and blue as they are */
	P_MIX_RG,	/* green made from red and green (a colour conversion), red and blue as they are */
	P_GAIN,		/* each component times 255/256, truncated (a gain) */
	P_CAND,		/* candidate cand of oc_fn_candidate() on each component (8 bits kept: its low 8) */
	P_PHASE,	/* a dither by the phase of the pixel (column and line), of v * 257 / 256 at 10 bits */
	P_HALVES,	/* the identity on the left half of the picture, times 257/256 rounded on the right */
	P_FOLD,		/* the top bit dropped: v and v + 128 give one output, values apart */
};

static unsigned int cand;

/*
 * Widenings: what a pipe that carries each component at more than 8 bits makes of the 8 bits of the output of
 * the pipe above, before a CRC taken at that width (C_CRC16X3_WIDE; AMD DCE, output-check.h). W_NONE: 8 bits.
 */
enum widen_kind {
	W_NONE,
	W_ZERO12,	/* v << 4 */
	W_REPEAT12,	/* v << 4 | v >> 4 */
	W_SCALE12,	/* v * 4095 / 255, rounded */
	W_SCALE10,	/* v * 1023 / 255, rounded */
	W_CAND,		/* oc_fn_candidate(cand, v), up to 16 bits */
};

static enum widen_kind widen;

static unsigned int widen_apply(unsigned int v)
{
	switch (widen) {
	case W_NONE:
		return v;
	case W_ZERO12:
		return v << 4;
	case W_REPEAT12:
		return (v << 4) | (v >> 4);
	case W_SCALE12:
		return (v * 4095 + 127) / 255;
	case W_SCALE10:
		return (v * 1023 + 127) / 255;
	case W_CAND:
		return oc_fn_candidate(cand, v);
	}
	return v;
}

static unsigned int frame_no;

static uint32_t hash32(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return x;
}

static uint32_t per_component(uint32_t rgb, unsigned int (*f)(unsigned int v, unsigned int c, uint32_t pos),
			      uint32_t pos)
{
	unsigned int r = f((rgb >> 16) & 255, 0, pos), g = f((rgb >> 8) & 255, 1, pos), b = f(rgb & 255, 2, pos);

	return (r << 16) | (g << 8) | b;
}

static unsigned int f_gamma(unsigned int v, unsigned int c, uint32_t pos)
{
	(void)c;
	(void)pos;
	return (unsigned int)lround(255.0 * pow(v / 255.0, 2.2));
}

static unsigned int f_limited(unsigned int v, unsigned int c, uint32_t pos)
{
	(void)c;
	(void)pos;
	return (16 * 255 + v * 219 + 127) / 255;
}

static unsigned int f_trunc6(unsigned int v, unsigned int c, uint32_t pos)
{
	(void)c;
	(void)pos;
	return v & 0xfc;
}

static unsigned int f_temporal(unsigned int v, unsigned int c, uint32_t pos)
{
	unsigned int d = hash32(pos * 3 + c + 0x10000u * frame_no) & 1;

	return v + d > 255 ? 255 : v + d;
}

static unsigned int f_spatial(unsigned int v, unsigned int c, uint32_t pos)
{
	/* v * 257 / 256 at 10 bits, a fixed threshold by position, back to 8 bits */
	unsigned int ten = v * 257 * 4 / 256;
	unsigned int threshold = hash32(pos * 3 + c) & 3;
	unsigned int out = (ten + threshold) >> 2;

	return out > 255 ? 255 : out;
}

static unsigned int f_gain(unsigned int v, unsigned int c, uint32_t pos)
{
	(void)c;
	(void)pos;
	return v * 255 / 256;
}

static unsigned int f_cand(unsigned int v, unsigned int c, uint32_t pos)
{
	(void)c;
	(void)pos;
	return oc_fn_candidate(cand, v) & 255;
}

static unsigned int f_phase(unsigned int v, unsigned int c, uint32_t pos)
{
	/* v * 257 / 256 at 10 bits, back to 8 with a threshold of 0 to 3 by the phase of the pixel (a 2x2 pattern) */
	const unsigned int t = (pos % W) % 2 + 2 * ((pos / W) % 2), ten = v * 4 + (v >> 6), out = (ten + t) >> 2;

	(void)c;
	return out > 255 ? 255 : out;
}

static unsigned int f_halves(unsigned int v, unsigned int c, uint32_t pos)
{
	const unsigned int out = (v * 257 + 128) / 256;

	(void)c;
	if (pos % W < W / 2)
		return v;
	return out > 255 ? 255 : out;
}

static uint32_t pipe_apply(enum pipe_kind kind, uint32_t rgb, uint32_t pos)
{
	switch (kind) {
	case P_FOLD:
		return rgb & 0x7f7f7f;
	case P_CAND:
		return per_component(rgb, f_cand, pos);
	case P_PHASE:
		return per_component(rgb, f_phase, pos);
	case P_HALVES:
		return per_component(rgb, f_halves, pos);
	case P_IDENTITY:
		return rgb;
	case P_GAMMA:
		return per_component(rgb, f_gamma, pos);
	case P_LIMITED:
		return per_component(rgb, f_limited, pos);
	case P_TRUNC6:
		return per_component(rgb, f_trunc6, pos);
	case P_TEMPORAL:
		return per_component(rgb, f_temporal, pos);
	case P_SPATIAL:
		return per_component(rgb, f_spatial, pos);
	case P_SWAP_RB:
		return ((rgb & 255) << 16) | (rgb & 0xff00) | ((rgb >> 16) & 255);
	case P_INVERT:
		return rgb ^ 0xffffff;
	case P_CURVE_RED:
		return ((uint32_t)f_gamma((rgb >> 16) & 255, 0, pos) << 16) | (rgb & 0xffff);
	case P_MIX_RG:
		return (rgb & 0xff00ff) | (((((rgb >> 16) & 255) + ((rgb >> 8) & 255) + 1) / 2) << 8);
	case P_GAIN:
		return per_component(rgb, f_gain, pos);
	}
	return rgb;
}

/* ---- CRCs of a whole output ---- */
enum crc_kind {
	C_CRC32,	/* one CRC-32 (reflected, start and end inverted) over R, G, B of each pixel in raster order */
	C_CRC16X3,	/* three CRC-16, one over each component (as amdgpu gives three) */
	C_SUM,		/* one sum of the bytes: not a CRC */
	C_CONSTANT,	/* always the same */
	C_CRC16X3_WIDE,	/* three CRC-16, one over each component widened (widen), two bytes a component */
};

static uint32_t crc32_byte(uint32_t crc, uint8_t byte)
{
	int k;

	crc ^= byte;
	for (k = 0; k < 8; k++)
		crc = (crc >> 1) ^ (0xedb88320U & (0u - (crc & 1)));
	return crc;
}

static uint16_t crc16_byte(uint16_t crc, uint8_t byte)
{
	int k;

	crc ^= (uint16_t)(byte << 8);
	for (k = 0; k < 8; k++)
		crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x8005 : crc << 1);
	return crc;
}

static unsigned int crc_values(enum crc_kind kind)
{
	return kind == C_CRC16X3 || kind == C_CRC16X3_WIDE ? 3 : 1;
}

/* The CRC of one frame of a picture through a pipe; corrupt: a byte of pixel 7 changed after the pipe */
static void frame_crc(enum crc_kind ck, enum pipe_kind pk, const struct oc_picture *p, bool corrupt,
		      struct oc_crc *out)
{
	uint32_t c32 = 0xffffffffU, sum = 0;
	uint16_t c16[3] = {0xffff, 0xffff, 0xffff}, w16[3] = {0xffff, 0xffff, 0xffff};
	uint32_t i;
	unsigned int k;

	for (i = 0; i < W * H; i++) {
		uint32_t px = pipe_apply(pk, oc_pixel(p, SEED, i), i);
		uint8_t r, g, b;

		if (corrupt && i == 7)
			px ^= 0x5a0000;
		r = (uint8_t)(px >> 16);
		g = (uint8_t)(px >> 8);
		b = (uint8_t)px;
		c32 = crc32_byte(crc32_byte(crc32_byte(c32, r), g), b);
		c16[0] = crc16_byte(c16[0], r);
		c16[1] = crc16_byte(c16[1], g);
		c16[2] = crc16_byte(c16[2], b);
		sum += (uint32_t)r + g + b;
		for (k = 0; k < 3; k++) {
			const unsigned int w = widen_apply((px >> (8 * (2 - k))) & 255);

			w16[k] = crc16_byte(crc16_byte(w16[k], (uint8_t)(w >> 8)), (uint8_t)w);
		}
	}
	memset(out, 0, sizeof(*out));
	out->measured = true;
	switch (ck) {
	case C_CRC32:
		out->v[0] = ~c32;
		break;
	case C_CRC16X3:
		out->v[0] = c16[0];
		out->v[1] = c16[1];
		out->v[2] = c16[2];
		break;
	case C_SUM:
		out->v[0] = sum;
		break;
	case C_CONSTANT:
		out->v[0] = 0x1234;
		break;
	case C_CRC16X3_WIDE:
		out->v[0] = w16[0];
		out->v[1] = w16[1];
		out->v[2] = w16[2];
		break;
	}
	frame_no++;
}

/* Measure all pictures as output-check.c does: Z held for 6 frames, each picture held for 2. */
struct options {
	bool corrupt_c0;	/* a byte of C of trial 0 changed after the pipe */
	bool skip_bit;		/* one bit picture left unmeasured */
	bool force_retry;	/* variant 0 of bit 0 of green made equal to Z: the second set must decide */
	bool no_steps;		/* the sets that a widening keeps linear not measured (a check made before them) */
	/*
	 * A disturbed measure (output-check.h, oc_hold()): the first frame of the first `late_showings` showings of
	 * the picture of kind late_kind (and component late_channel, for OC_ONE_*) gives the CRC of the picture shown
	 * before it, as the Radeon of issue #271 did once for a picture of red alone; late_every: every showing of every
	 * picture does (a pipe whose first frame after a change of picture is the one before: a change in time)
	 */
	bool late;
	enum oc_kind late_kind;
	unsigned int late_channel;
	unsigned int late_showings;
	bool late_every;
	/* Z held: the first `z_glitch_rounds` rounds of six entries have one entry of another picture in them */
	unsigned int z_glitch_rounds;
};

/* The picture shown before the one being held (what a late first frame gives) */
static struct oc_picture shown_before;

/* A picture held as output-check.c holds it (show_held()): shown again, after Z (D for Z), until its two frames agree */
static void hold(enum crc_kind ck, enum pipe_kind pk, const struct options *o, struct oc_measure *m,
		 const struct oc_picture *pic, bool corrupt, struct oc_crc *dest)
{
	unsigned int showing;

	for (showing = 0;; showing++) {
		struct oc_crc x, y;
		bool late;

		if (showing) {
			const struct oc_picture between = {.kind = pic->kind == OC_Z ? OC_D : OC_Z};

			frame_crc(ck, pk, &between, false, &x);
			shown_before = between;
		}
		late = o && (o->late_every ||
			     (o->late && pic->kind == o->late_kind && pic->channel == o->late_channel &&
			      showing < o->late_showings));
		if (late)
			frame_crc(ck, pk, &shown_before, false, &x);
		else
			frame_crc(ck, pk, pic, corrupt, &x);
		frame_crc(ck, pk, pic, corrupt, &y);
		shown_before = *pic;
		if (oc_hold(m, showing, &x, &y, dest) != OC_HOLD_AGAIN)
			return;
	}
}

static void measure(enum crc_kind ck, enum pipe_kind pk, const struct options *o, struct oc_measure *m)
{
	struct oc_picture p = {.kind = OC_Z};
	struct oc_crc x, prev;
	unsigned int i, t, c, b, s, round;

	memset(m, 0, sizeof(*m));
	m->values = crc_values(ck);
	frame_no = 0;
	/* Z: the entry before the six (output-check.c drops four), then rounds of six as oc_z_round() asks */
	frame_crc(ck, pk, &p, false, &prev);
	for (round = 0;; round++) {
		unsigned int changes = 0;

		for (i = 0; i < 6; i++) {
			if (o && round < o->z_glitch_rounds && i == 3) {
				const struct oc_picture other = {.kind = OC_D};

				frame_crc(ck, pk, &other, false, &x);
			} else {
				frame_crc(ck, pk, &p, false, &x);
			}
			if (memcmp(x.v, prev.v, sizeof(x.v)))
				changes++;
			prev = x;
		}
		if (!oc_z_round(m, round, 6, changes))
			break;
	}
	m->z = prev;
	shown_before = p;

#define HOLD(pic, corrupt, dest) hold(ck, pk, o, m, (pic), (corrupt), (dest))

	for (t = 0; t < OC_TRIALS; t++) {
		struct oc_picture a = {.kind = OC_A, .trial = t}, bb = {.kind = OC_B, .trial = t},
				  cc = {.kind = OC_C, .trial = t};

		HOLD(&a, false, &m->a[t]);
		HOLD(&bb, false, &m->b[t]);
		HOLD(&cc, o && o->corrupt_c0 && t == 0, &m->c[t]);
	}
	{
		struct oc_picture d = {.kind = OC_D}, e = {.kind = OC_E}, f = {.kind = OC_F};

		HOLD(&d, false, &m->d);
		HOLD(&e, false, &m->e);
		HOLD(&f, false, &m->f);
	}
	for (c = 0; c < 3; c++) {
		struct oc_picture a = {.kind = OC_ONE_A, .channel = c}, bb = {.kind = OC_ONE_B, .channel = c},
				  cc = {.kind = OC_ONE_C, .channel = c};

		HOLD(&a, false, &m->one_a[c]);
		HOLD(&bb, false, &m->one_b[c]);
		HOLD(&cc, false, &m->one_c[c]);
	}
	for (c = 0; c < 3; c++)
		for (b = 0; b < 8; b++) {
			struct oc_picture q = {.kind = OC_BIT, .channel = c, .bit = b};

			if (o && o->skip_bit && c == 1 && b == 3)
				continue;
			HOLD(&q, false, &m->bits[c][b][0]);
			if (o && o->force_retry && c == 1 && b == 0)
				m->bits[c][b][0] = m->z;
			if (!memcmp(m->bits[c][b][0].v, m->z.v, sizeof(m->z.v))) {
				q.variant = 1;
				HOLD(&q, false, &m->bits[c][b][1]);
			}
		}
	if (!(o && o->no_steps))
		for (s = 0; s < OC_SETS; s++) {
			struct oc_picture zs = {.kind = OC_STEP_Z, .set = s};

			HOLD(&zs, false, &m->step_z[s]);
			for (t = 0; t < OC_TRIALS; t++) {
				struct oc_picture a = {.kind = OC_STEP_A, .set = s, .trial = t},
						  bb = {.kind = OC_STEP_B, .set = s, .trial = t},
						  cc = {.kind = OC_STEP_C, .set = s, .trial = t};

				HOLD(&a, false, &m->step_a[s][t]);
				HOLD(&bb, false, &m->step_b[s][t]);
				HOLD(&cc, false, &m->step_c[s][t]);
			}
		}
	HOLD(&p, false, &m->z_end);
#undef HOLD
}

static void judge(const char *name, enum crc_kind ck, enum pipe_kind pk, const struct options *o,
		  enum oc_verdict want, unsigned int want_reasons, uint32_t want_lost, struct oc_result *out)
{
	struct oc_measure m;
	struct oc_result r;

	measure(ck, pk, o, &m);
	oc_analyse(&m, &r);
	CHECK(r.verdict == want, "%s: verdict %d, expected %d (reasons 0x%x)", name, r.verdict, want, r.reasons);
	CHECK(r.reasons == want_reasons, "%s: reasons 0x%x, expected 0x%x", name, r.reasons, want_reasons);
	CHECK(r.lost_bits == want_lost, "%s: lost bits 0x%06x, expected 0x%06x", name, r.lost_bits, want_lost);
	printf("%-44s verdict %d reasons 0x%02x lost 0x%06x trials failed %u values changed r/g/b %x/%x/%x\n",
	       name, r.verdict, r.reasons, r.lost_bits, r.trials_failed, r.changed_values[0],
	       r.changed_values[1], r.changed_values[2]);
	if (out)
		*out = r;
}

static void test_pictures(void)
{
	unsigned int t, c, b, v;
	uint32_t i;
	unsigned int half = 0, both = 0, one_changed[3] = {0, 0, 0};

	for (i = 0; i < W * H; i++) {
		for (t = 0; t < OC_TRIALS; t++) {
			struct oc_picture z = {.kind = OC_Z}, a = {.kind = OC_A, .trial = t},
					  bb = {.kind = OC_B, .trial = t}, cc = {.kind = OC_C, .trial = t};
			uint32_t x = oc_pixel(&z, SEED, i) ^ oc_pixel(&a, SEED, i) ^ oc_pixel(&bb, SEED, i) ^
				     oc_pixel(&cc, SEED, i);

			CHECK(x == 0, "pixel %u trial %u: Z ^ A ^ B ^ C = 0x%06x", i, t, x);
			CHECK(oc_pixel(&a, SEED, i) <= 0xffffff, "pixel %u: A beyond 24 bits", i);
		}
		{
			struct oc_picture z = {.kind = OC_Z}, d = {.kind = OC_D}, e = {.kind = OC_E},
					  f = {.kind = OC_F};
			uint32_t zz = oc_pixel(&z, SEED, i), dd = oc_pixel(&d, SEED, i) ^ zz,
				 ee = oc_pixel(&e, SEED, i) ^ zz, ff = oc_pixel(&f, SEED, i) ^ zz;

			CHECK(!(dd && ee), "pixel %u: the halves of the calibration overlap", i);
			CHECK((dd ^ ee) == ff, "pixel %u: F is not D ^ E ^ Z", i);
			if (dd)
				half++;
			if (dd || ee)
				both++;
		}
		for (c = 0; c < 3; c++) {
			struct oc_picture z = {.kind = OC_Z}, a = {.kind = OC_ONE_A, .channel = c},
					  bb = {.kind = OC_ONE_B, .channel = c}, cc = {.kind = OC_ONE_C, .channel = c};
			const uint32_t mask = 0xffu << (8 * (2 - c));
			const uint32_t zz = oc_pixel(&z, SEED, i), da = oc_pixel(&a, SEED, i) ^ zz,
				       db = oc_pixel(&bb, SEED, i) ^ zz;

			CHECK(!(da & ~mask) && !(db & ~mask), "pixel %u: the pictures of %s alone change 0x%06x 0x%06x",
			      i, oc_channel_name(c), da, db);
			CHECK((zz ^ oc_pixel(&a, SEED, i) ^ oc_pixel(&bb, SEED, i) ^ oc_pixel(&cc, SEED, i)) == 0,
			      "pixel %u: Z ^ A ^ B ^ C of %s alone", i, oc_channel_name(c));
			one_changed[c] += da != 0;
		}
		for (c = 0; c < 3; c++)
			for (b = 0; b < 8; b++)
				for (v = 0; v < 2; v++) {
					struct oc_picture z = {.kind = OC_Z},
							  q = {.kind = OC_BIT, .channel = c, .bit = b, .variant = v};
					uint32_t d = oc_pixel(&q, SEED, i) ^ oc_pixel(&z, SEED, i);

					CHECK(d == 0 || d == 1u << (8 * (2 - c) + b),
					      "pixel %u: the picture of bit %u of %s changes 0x%06x", i, b,
					      oc_channel_name(c), d);
				}
	}
	/* a component alone: random bytes, so nearly every pixel changes */
	for (c = 0; c < 3; c++)
		CHECK(one_changed[c] > W * H * 9 / 10, "%s alone changes %u of %u pixels", oc_channel_name(c),
		      one_changed[c], W * H);
	/* random halves: within a few per cent of one half */
	CHECK(half > W * H * 2 / 5 && half < W * H * 3 / 5, "calibration half has %u of %u pixels", half, W * H);
	CHECK(both > W * H * 9 / 10, "calibration changes %u of %u pixels", both, W * H);
	for (c = 0; c < 3; c++)
		for (b = 0; b < 8; b++) {
			struct oc_picture z = {.kind = OC_Z}, q = {.kind = OC_BIT, .channel = c, .bit = b};
			unsigned int n = 0;

			for (i = 0; i < W * H; i++)
				n += oc_pixel(&q, SEED, i) != oc_pixel(&z, SEED, i);
			CHECK(n > W * H * 2 / 5 && n < W * H * 3 / 5, "bit %u of %s changes %u of %u pixels", b,
			      oc_channel_name(c), n, W * H);
		}
	/* the sets that a widening keeps linear: every component a value of the set, the relation by construction,
	 * most components changed by each trial and every value of the set used */
	{
		unsigned int s;

		for (s = 0; s < OC_SETS; s++) {
			const uint32_t step = s == OC_SET_0X55 ? 0x55 : 0x11, levels = s == OC_SET_0X55 ? 4 : 16;
			unsigned int seen[16] = {0}, changed = 0, k, kinds;

			for (i = 0; i < W * H; i++)
				for (t = 0; t < OC_TRIALS; t++) {
					struct oc_picture zs = {.kind = OC_STEP_Z, .set = s},
							  a = {.kind = OC_STEP_A, .set = s, .trial = t},
							  bb = {.kind = OC_STEP_B, .set = s, .trial = t},
							  cc = {.kind = OC_STEP_C, .set = s, .trial = t};
					const struct oc_picture *all[4] = {&zs, &a, &bb, &cc};
					uint32_t x = 0;

					for (kinds = 0; kinds < 4; kinds++) {
						const uint32_t px = oc_pixel(all[kinds], SEED, i);

						x ^= px;
						for (c = 0; c < 3; c++) {
							const uint32_t v = (px >> (8 * c)) & 255;

							CHECK(v % step == 0 && v / step < levels,
							      "set %u pixel %u: component %u is 0x%02x", s, i, c, v);
							if (v % step == 0 && v / step < levels)
								seen[v / step]++;
						}
					}
					CHECK(x == 0 && oc_pixel(all[0], SEED, i) <= 0xffffff,
					      "set %u pixel %u trial %u: Zs ^ As ^ Bs ^ Cs = 0x%06x", s, i, t, x);
					changed += oc_pixel(&a, SEED, i) != oc_pixel(&zs, SEED, i);
				}
			for (k = 0; k < levels; k++)
				CHECK(seen[k] > 0, "set %u: the value 0x%02x never used", s, k * step);
			CHECK(changed > W * H * OC_TRIALS * 9 / 10, "set %u: A changes %u of %u pixels", s, changed,
			      W * H * OC_TRIALS);
		}
		/* out of range: Z */
		{
			struct oc_picture q1 = {.kind = OC_STEP_A, .set = OC_SETS}, q2 = {.kind = OC_STEP_C, .trial = OC_TRIALS},
					  z = {.kind = OC_Z};

			CHECK(oc_pixel(&q1, SEED, 5) == oc_pixel(&z, SEED, 5) && oc_pixel(&q2, SEED, 5) == oc_pixel(&z, SEED, 5),
			      "a set or a trial out of range is not Z");
		}
	}
	/* another seed, other pictures */
	{
		struct oc_picture z = {.kind = OC_Z};
		unsigned int differ = 0;

		for (i = 0; i < W * H; i++)
			differ += oc_pixel(&z, SEED, i) != oc_pixel(&z, SEED + 1, i);
		CHECK(differ > W * H * 9 / 10, "two seeds share %u of %u pixels", W * H - differ, W * H);
	}
}

/* The limits of the analysis, on measures changed by hand from one of the identity through a CRC-32 */
static void expect(const struct oc_measure *m, enum oc_verdict want, unsigned int want_reasons, const char *name)
{
	struct oc_result r;

	oc_analyse(m, &r);
	CHECK(r.verdict == want && r.reasons == want_reasons, "%s: verdict %d reasons 0x%x, expected %d 0x%x",
	      name, r.verdict, r.reasons, want, want_reasons);
}

static void test_edges(void)
{
	struct oc_measure m0, m;
	struct oc_picture z = {.kind = OC_Z};
	uint32_t i;
	unsigned int t, c, b, k;

	/* parameters out of range give Z; names */
	for (i = 0; i < 64; i++) {
		struct oc_picture q1 = {.kind = OC_BIT, .channel = 3}, q2 = {.kind = OC_BIT, .bit = 8},
				  q3 = {.kind = OC_BIT, .variant = 2};

		CHECK(oc_pixel(&q1, SEED, i) == oc_pixel(&z, SEED, i), "channel 3 changes pixel %u", i);
		CHECK(oc_pixel(&q2, SEED, i) == oc_pixel(&z, SEED, i), "bit 8 changes pixel %u", i);
		CHECK(oc_pixel(&q3, SEED, i) == oc_pixel(&z, SEED, i), "variant 2 changes pixel %u", i);
	}
	CHECK(!strcmp(oc_channel_name(0), "red") && !strcmp(oc_channel_name(1), "green") &&
	      !strcmp(oc_channel_name(2), "blue") && !strcmp(oc_channel_name(3), "?"), "names of the components");

	measure(C_CRC32, P_IDENTITY, NULL, &m0);
	expect(&m0, OC_EXACT, 0, "the measure the edges start from");

	/* each picture unmeasured on its own */
	{
		struct oc_crc *fields[] = {&m.z,	   &m.z_end,	      &m.d,		&m.e,
					   &m.f,	   &m.a[0],	      &m.a[1],		&m.b[0],
					   &m.b[1],	   &m.c[0],	      &m.c[1],		&m.bits[0][0][0],
					   &m.bits[2][7][0], &m.bits[1][4][0], &m.one_a[0],	&m.one_b[1],
					   &m.one_c[2]};

		for (k = 0; k < sizeof(fields) / sizeof(fields[0]); k++) {
			m = m0;
			fields[k]->measured = false;
			expect(&m, OC_NOT_JUDGED, OC_R_INCOMPLETE, "one picture unmeasured");
		}
	}

	/* values beyond the driver's count are not read; the most values a driver may give are */
	m = m0;
	for (k = 1; k < OC_MAX_VALUES; k++) {
		m.z.v[k] = 0x11111111u * k;
		m.z_end.v[k] = 0x01010101u * k;
		m.d.v[k] = k;
		m.f.v[k] = 3u * k;
		for (t = 0; t < OC_TRIALS; t++)
			m.c[t].v[k] = 7u * k + t;
		for (c = 0; c < 3; c++)
			for (b = 0; b < 8; b++)
				m.bits[c][b][0].v[k] = m.z.v[k];
	}
	for (c = 0; c < 3; c++)
		for (b = 0; b < 8; b++)
			m.bits[c][b][0].v[1] = ~m.z.v[1];
	expect(&m, OC_EXACT, 0, "values past the count of the driver");
	{
		struct oc_result r;

		oc_analyse(&m, &r);
		CHECK(r.changed_values[0] == 1 && r.changed_values[1] == 1 && r.changed_values[2] == 1,
		      "values past the count read for the bits (%x %x %x)", r.changed_values[0],
		      r.changed_values[1], r.changed_values[2]);
	}
	m = m0;
	m.values = OC_MAX_VALUES;
	expect(&m, OC_EXACT, 0, "the most values of an entry, the others equal");

	/* Z held for two entries is enough */
	m = m0;
	m.z_entries = 2;
	expect(&m, OC_EXACT, 0, "Z held for two entries");

	/* a CRC constant only in part is not constant */
	m = m0;
	m.d = m.z;
	m.e = m.z;
	m.f = m.z;
	for (t = 0; t < OC_TRIALS; t++) {
		m.b[t] = m.z;
		m.c[t] = m.z;
	}
	expect(&m, OC_NOT_EXACT, OC_R_TRANSFORMED, "only A unlike Z");
	m = m0;
	m.a[0] = m.z;
	m.b[0] = m.z;
	m.c[0] = m.z;
	expect(&m, OC_EXACT, 0, "trial 0 all like Z");
	m = m0;
	m.d = m.z;
	m.f = m.e;
	for (t = 0; t < OC_TRIALS; t++) {
		m.a[t] = m.z;
		m.b[t] = m.z;
		m.c[t] = m.z;
	}
	expect(&m, OC_EXACT, 0, "D and every trial like Z");
	m = m0;
	m.e = m.d;
	m.f = m.z;
	for (t = 0; t < OC_TRIALS; t++) {
		m.a[t] = m.z;
		m.b[t] = m.z;
		m.c[t] = m.z;
	}
	expect(&m, OC_EXACT, 0, "F and every trial like Z");
	m = m0;
	m.d = m.z;
	m.e = m.z;
	m.f = m.z;
	m.a[1] = m.z;
	m.b[1] = m.z;
	m.c[1] = m.z;
	m.b[0] = m.a[0];
	m.c[0] = m.z;
	expect(&m, OC_EXACT, 0, "all like Z but trial 0, which keeps the relation");

	/* a picture of the sets that a widening keeps linear unmeasured: judged as before, no fit */
	{
		struct oc_result r;

		m = m0;
		m.step_c[OC_SET_0X55][OC_TRIALS - 1].measured = false;
		oc_analyse(&m, &r);
		CHECK(r.verdict == OC_EXACT && r.reasons == 0 && !r.steps_measured && r.fit == OC_FIT_NONE,
		      "a step picture unmeasured: verdict %d reasons 0x%x measured %d fit %d", r.verdict, r.reasons,
		      r.steps_measured, r.fit);
		oc_analyse(&m0, &r);
		CHECK(r.steps_measured && !r.steps_failed[0] && !r.steps_failed[1] && r.fit == OC_FIT_NONE,
		      "identity: the sets measured %d, failed %u %u, fit %d", r.steps_measured, r.steps_failed[0],
		      r.steps_failed[1], r.fit);
	}

	/* the second set of pixels is asked only where the first gave the CRC of Z */
	m = m0;
	m.bits[2][3][1] = m.z;
	expect(&m, OC_EXACT, 0, "a second set measured though the first differed");
	m = m0;
	m.bits[2][3][0] = m.z;
	m.bits[2][3][1] = m.z;
	{
		struct oc_result r;

		oc_analyse(&m, &r);
		CHECK(r.verdict == OC_NOT_EXACT && r.reasons == OC_R_BIT_LOST && r.lost_bits == 1u << 19,
		      "bit 3 of blue lost in both sets: verdict %d reasons 0x%x lost 0x%06x", r.verdict,
		      r.reasons, r.lost_bits);
	}
}

/* ---- the function of each component (output-check.h) ---- */

/* The pictures of the function measured as output-check.c measures them (fn_all()): one frame each */
static void fn_measure(enum crc_kind ck, enum pipe_kind pk, struct oc_fn_measure *fm)
{
	struct oc_picture p = {.kind = OC_FN_LEVEL, .width = W, .height = H};
	unsigned int v, c, k;

	memset(fm, 0, sizeof(*fm));
	fm->values = crc_values(ck);
	for (v = 0; v < OC_FN_VALUES; v++) {
		p.value = v;
		frame_crc(ck, pk, &p, false, &fm->level[v]);
	}
	p.value = 0;
	frame_crc(ck, pk, &p, false, &fm->zero_end);
	p.kind = OC_FN_CLASS;
	for (c = 0; c < OC_FN_CLASSES; c++)
		for (k = 1; k < OC_FN_CLASS_VALUES; k++) {
			p.cls = c;
			p.value = oc_fn_class_value(k);
			frame_crc(ck, pk, &p, false, &fm->cls[c][k]);
		}
}

/* What the analysis must find for a function g of each component seen whole by the CRC: computed from g itself */
static void fn_expect(const char *name, const struct oc_fn_value *f, const uint32_t *g)
{
	uint64_t d[OC_FN_VALUES];
	uint32_t h[OC_FN_VALUES];
	unsigned int v, w, distinct = 0, c;
	bool runs = true;

	for (v = 0; v < OC_FN_VALUES; v++) {
		d[v] = g[v] ^ g[0];
		for (w = 0; w < v && g[w] != g[v]; w++)
			;
		if (w == v)
			distinct++;
		else if (g[v - 1] != g[v])
			runs = false;
		CHECK(f->first[v] == w, "%s: value 0x%02x first 0x%02x, expected 0x%02x", name, v, f->first[v], w);
	}
	CHECK(f->measured, "%s: not measured", name);
	CHECK(f->distinct == distinct, "%s: %u different, expected %u", name, f->distinct, distinct);
	CHECK(f->rank == oc_rank(d, OC_FN_VALUES), "%s: rank %u, expected %u", name, f->rank,
	      oc_rank(d, OC_FN_VALUES));
	CHECK(f->neighbours_only == runs, "%s: runs %d, expected %d", name, f->neighbours_only, runs);
	for (c = 0; c < oc_fn_candidates(); c++) {
		bool want;

		for (v = 0; v < OC_FN_VALUES; v++)
			h[v] = oc_fn_candidate(c, v);
		want = oc_fn_fits(h, g, OC_FN_VALUES);
		CHECK(!!(f->fits & (1ull << c)) == want, "%s: candidate %u (%s) fits %d, expected %d", name, c,
		      oc_fn_candidate_name(c), !!(f->fits & (1ull << c)), want);
	}
}

static void fn_judge(const char *name, enum crc_kind ck, enum pipe_kind pk, struct oc_fn_result *r)
{
	struct oc_fn_measure fm;
	unsigned int i, q;

	fn_measure(ck, pk, &fm);
	oc_fn_analyse(&fm, ck == C_CRC16X3_WIDE ? 16 : 8, r);
	printf("%-44s", name);
	for (i = 0; i < r->values; i++) {
		printf(" [%u: %u different, rank %u, fits %#llx, position", i, r->v[i].distinct, r->v[i].rank,
		       (unsigned long long)r->v[i].fits);
		for (q = 0; q < OC_FN_CMPS; q++)
			printf(" %d", r->v[i].compare[q]);
		printf("]");
	}
	printf("\n");
}

static void test_fn(void)
{
	struct oc_fn_result r;
	uint32_t g[OC_FN_VALUES];
	unsigned int c, v, i, q, n = oc_fn_candidates();
	char name[128];

	CHECK(n <= OC_FN_MAX_CANDIDATES, "%u candidates", n);
	for (c = 0; c < n; c++) {
		uint32_t most = 0;

		CHECK(oc_fn_candidate_name(c)[0] != '?', "candidate %u has no name", c);
		for (v = 0; v < OC_FN_VALUES; v++)
			if (oc_fn_candidate(c, v) > most)
				most = oc_fn_candidate(c, v);
		CHECK(most <= 0xffff, "candidate %u: up to %#x", c, most);
	}
	/* a few values of the candidates, by hand */
	CHECK(oc_fn_candidate(0, 200) == 200 && oc_fn_candidate(1, 201) == 200 && oc_fn_candidate(2, 203) == 200,
	      "identity and truncations");
	CHECK(oc_fn_candidate(3, 201) == 202 && oc_fn_candidate(3, 255) == 254, "rounded to 7 bits");
	CHECK(oc_fn_candidate(9, 127) == 127 && oc_fn_candidate(9, 128) == 129 && oc_fn_candidate(9, 255) == 255,
	      "257/256 rounded");
	CHECK(oc_fn_candidate(12, 0) == 16 && oc_fn_candidate(12, 255) == 235 && oc_fn_candidate(14, 16) == 0 &&
		      oc_fn_candidate(14, 235) == 255,
	      "ranges");
	CHECK(oc_fn_candidate(21, 255) == 4095 && oc_fn_candidate(22, 255) == 1023 && oc_fn_candidate(21, 1) == 16,
	      "widenings");

	/* the values of the classes: 0 first, all different, their bits spanning all 8 */
	{
		uint64_t d[OC_FN_CLASS_VALUES];
		unsigned int k, j, same = 0;

		for (k = 0; k < OC_FN_CLASS_VALUES; k++) {
			d[k] = oc_fn_class_value(k);
			for (j = 0; j < k; j++)
				same += oc_fn_class_value(j) == oc_fn_class_value(k);
		}
		CHECK(oc_fn_class_value(0) == 0 && !same && oc_rank(d, OC_FN_CLASS_VALUES) == 8,
		      "the values of the classes: first %u, %u alike, rank %u", oc_fn_class_value(0), same,
		      oc_rank(d, OC_FN_CLASS_VALUES));
	}

	/* oc_rank and oc_fn_fits by themselves */
	{
		const uint64_t w3[] = {1, 2, 3, 4, 0, 6};
		uint32_t id[OC_FN_VALUES], swap[OC_FN_VALUES], inv[OC_FN_VALUES], gam[OC_FN_VALUES], dup[OC_FN_VALUES];

		CHECK(oc_rank(w3, 6) == 3, "rank of 1, 2, 3, 4, 0, 6: %u", oc_rank(w3, 6));
		for (v = 0; v < OC_FN_VALUES; v++) {
			id[v] = v;
			swap[v] = ((v & 0x0f) << 4) | (v >> 4);
			inv[v] = (v ^ 0x5a) * 0x101;	/* affine, and wider */
			gam[v] = oc_fn_candidate(15, v);
			dup[v] = v & 0xfe;
		}
		CHECK(oc_fn_fits(id, swap, OC_FN_VALUES) && oc_fn_fits(swap, id, OC_FN_VALUES), "a swap of bits fits");
		CHECK(oc_fn_fits(id, inv, OC_FN_VALUES), "an inversion and a repetition fit");
		CHECK(!oc_fn_fits(id, gam, OC_FN_VALUES) && !oc_fn_fits(gam, id, OC_FN_VALUES), "a curve does not fit");
		/* the identity with one bit dropped: a map one way, not the other */
		CHECK(!oc_fn_fits(id, dup, OC_FN_VALUES) && !oc_fn_fits(dup, id, OC_FN_VALUES), "a dropped bit");
		CHECK(oc_fn_same(id, swap, 16) == OC_FN_SAME, "same: a swap");
		CHECK(oc_fn_same(id, gam, OC_FN_VALUES) == OC_FN_DIFFERENT, "same: a curve");
		CHECK(oc_fn_same(id, dup, OC_FN_VALUES) == OC_FN_UNDECIDED, "same: a dropped bit");
		/* two families whose 16 words are all independent: no relation to compare */
		{
			uint32_t ra[OC_FN_CLASS_VALUES], rb[OC_FN_CLASS_VALUES];

			for (v = 0; v < OC_FN_CLASS_VALUES; v++) {
				ra[v] = hash32(v * 2 + 1);
				rb[v] = hash32(v * 2 + 1000);
			}
			CHECK(oc_fn_same(ra, rb, OC_FN_CLASS_VALUES) == OC_FN_UNDECIDED, "same: two families without a relation");
		}
	}

	/* the pictures: oc_fn_row() as oc_pixel(), the classes, and the half */
	{
		uint32_t row[W];
		uint8_t half[W * H];
		unsigned int cls, counts[OC_FN_CLASSES] = {0}, inh = 0, bad = 0;

		for (i = 0; i < W * H; i++)
			inh += half[i] = oc_in_half(SEED, i);
		CHECK(inh > W * H / 3 && inh < 2 * W * H / 3, "the half has %u of %u pixels", inh, W * H);
		for (cls = 0; cls <= OC_FN_CLASSES; cls++)
			for (v = 0; v < OC_FN_VALUES; v += 51) {
				struct oc_picture p = {.kind = cls < OC_FN_CLASSES ? OC_FN_CLASS : OC_FN_LEVEL,
						       .cls = cls, .value = v, .width = W, .height = H};
				uint32_t y, x;

				for (y = 0; y < H; y++) {
					oc_fn_row(&p, half + y * W, y, row);
					for (x = 0; x < W; x++) {
						const uint32_t px = oc_pixel(&p, SEED, y * W + x);

						bad += row[x] != (0xff000000u | px);
						bad += px != 0 && px != v * 0x010101u;
						if (cls < OC_FN_CLASSES && v == 255 && px)
							counts[cls]++;
					}
				}
			}
		CHECK(!bad, "oc_fn_row() and oc_pixel(): %u differences", bad);
		/* each phase a quarter of H, each half of the picture a half of it */
		for (cls = OC_FN_EVEN_EVEN; cls <= OC_FN_EVEN_ODD; cls++)
			CHECK(counts[cls] > inh / 5 && counts[cls] < inh / 3, "class %u: %u of %u", cls, counts[cls], inh);
		CHECK(counts[OC_FN_LEFT] > inh / 3 && counts[OC_FN_LEFT] < 2 * inh / 3, "left: %u", counts[OC_FN_LEFT]);
		CHECK(counts[OC_FN_TOP] > inh / 3 && counts[OC_FN_TOP] < 2 * inh / 3, "top: %u", counts[OC_FN_TOP]);
	}

	/* each candidate, through a pipe that keeps 8 bits and three CRC-16 over bytes (the formatter of DCE) */
	for (c = 0; c < n; c++) {
		uint32_t most = 0;

		for (v = 0; v < OC_FN_VALUES; v++) {
			g[v] = oc_fn_candidate(c, v);
			most = g[v] > most ? g[v] : most;
		}
		if (most > 255)
			continue;
		cand = c;
		snprintf(name, sizeof(name), "fn crc16x3, %s", oc_fn_candidate_name(c));
		fn_judge(name, C_CRC16X3, P_CAND, &r);
		CHECK(r.values == 3, "%s: %u values", name, r.values);
		for (i = 0; i < 3; i++) {
			fn_expect(name, &r.v[i], g);
			CHECK(r.v[i].fits & (1ull << c), "%s: does not fit itself", name);
			CHECK(r.v[i].classes_measured && !r.v[i].beyond && !r.v[i].mixed, "%s: classes, one function",
			      name);
			for (q = 0; q < OC_FN_CMPS; q++)
				CHECK(r.v[i].compare[q] == OC_FN_SAME, "%s: comparison %u: %d", name, q, r.v[i].compare[q]);
		}
	}
	/* each candidate as the CRC sees it at up to 16 bits, two bytes a component (a CRC at 12 bits, DCE's CRTC) */
	widen = W_CAND;
	for (c = 0; c < n; c++) {
		for (v = 0; v < OC_FN_VALUES; v++)
			g[v] = oc_fn_candidate(c, v);
		cand = c;
		snprintf(name, sizeof(name), "fn crc16x3 at 16 bits, %s", oc_fn_candidate_name(c));
		fn_judge(name, C_CRC16X3_WIDE, P_IDENTITY, &r);
		for (i = 0; i < 3; i++) {
			fn_expect(name, &r.v[i], g);
			CHECK(r.v[i].fits & (1ull << c), "%s: does not fit itself", name);
		}
	}
	widen = W_NONE;

	/* one CRC-32 over the three components: the identity is a function of 8 bits too */
	fn_judge("fn crc32 identity", C_CRC32, P_IDENTITY, &r);
	CHECK(r.values == 1 && r.v[0].fits & 1u, "crc32 identity: fits the identity");
	for (v = 0; v < OC_FN_VALUES; v++)
		g[v] = v;
	fn_expect("fn crc32 identity", &r.v[0], g);
	fn_judge("fn crc32 curve", C_CRC32, P_GAMMA, &r);
	CHECK(!(r.v[0].fits & 1u) && (r.v[0].fits & (1ull << 15)), "crc32 curve: fits the curve, not the identity");

	/* values merged that are not neighbours */
	fn_judge("fn crc16x3 top bit dropped", C_CRC16X3, P_FOLD, &r);
	for (v = 0; v < OC_FN_VALUES; v++)
		g[v] = v & 0x7f;
	for (i = 0; i < 3; i++) {
		fn_expect("fn crc16x3 top bit dropped", &r.v[i], g);
		CHECK(r.v[i].distinct == 128 && !r.v[i].neighbours_only && r.v[i].first[0x85] == 5,
		      "top bit dropped: %u: %u different, runs %d", i, r.v[i].distinct, r.v[i].neighbours_only);
	}

	/* a dither by phase: the phases differ, and no single function fits */
	fn_judge("fn crc16x3 dither by phase", C_CRC16X3, P_PHASE, &r);
	for (i = 0; i < 3; i++) {
		CHECK(r.v[i].measured && !(r.v[i].fits & 1u), "phase: %u: fits the identity", i);
		CHECK(r.v[i].compare[OC_FN_CMP_ODD_EVEN] == OC_FN_DIFFERENT &&
			      r.v[i].compare[OC_FN_CMP_EVEN_ODD] == OC_FN_DIFFERENT &&
			      r.v[i].compare[OC_FN_CMP_ODD_ODD] == OC_FN_DIFFERENT,
		      "phase: %u: the phases are not found different (%d %d %d)", i, r.v[i].compare[0],
		      r.v[i].compare[1], r.v[i].compare[2]);
		/* the halves hold every phase: a mix, compared with nothing */
		CHECK(r.v[i].beyond && r.v[i].compare[OC_FN_CMP_LEFT_RIGHT] == OC_FN_UNDECIDED &&
			      r.v[i].compare[OC_FN_CMP_TOP_BOTTOM] == OC_FN_UNDECIDED && !r.v[i].mixed,
		      "phase: %u: beyond %d, halves %d %d, mixed %d", i, r.v[i].beyond, r.v[i].compare[3],
		      r.v[i].compare[4], r.v[i].mixed);
	}
	/* a function that differs between the halves: those differ; the phases and top and bottom are mixes */
	fn_judge("fn crc16x3 left and right differ", C_CRC16X3, P_HALVES, &r);
	for (i = 0; i < 3; i++) {
		CHECK(r.v[i].compare[OC_FN_CMP_LEFT_RIGHT] == OC_FN_DIFFERENT, "halves: %u: left and right %d", i,
		      r.v[i].compare[OC_FN_CMP_LEFT_RIGHT]);
		for (q = 0; q < OC_FN_CMPS; q++)
			CHECK(q == OC_FN_CMP_LEFT_RIGHT || r.v[i].compare[q] == OC_FN_UNDECIDED,
			      "halves: %u: comparison %u: %d", i, q, r.v[i].compare[q]);
		CHECK(r.v[i].rank > 8 && r.v[i].beyond && !r.v[i].mixed,
		      "halves: %u: rank %u, two functions should give more than 8", i, r.v[i].rank);
	}
	/* a dither by pixel (P_SPATIAL, random thresholds): more than one function of 8 bits */
	fn_judge("fn crc16x3 dither by pixel", C_CRC16X3, P_SPATIAL, &r);
	for (i = 0; i < 3; i++) {
		CHECK(r.v[i].rank > 8 && !(r.v[i].fits & 1u), "dither by pixel: %u: rank %u", i, r.v[i].rank);
		/* every class a mix of many functions: no comparison may say "the same" */
		for (q = 0; q < OC_FN_CMPS; q++)
			CHECK(r.v[i].compare[q] != OC_FN_SAME, "dither by pixel: %u: comparison %u the same", i, q);
	}

	/* not measured, and a drift */
	{
		struct oc_fn_measure fm;

		fn_measure(C_CRC16X3, P_IDENTITY, &fm);
		fm.level[77].measured = false;
		oc_fn_analyse(&fm, 8, &r);
		CHECK(!r.v[0].measured && !r.v[0].drift, "a level not measured");
		fn_measure(C_CRC16X3, P_IDENTITY, &fm);
		fm.cls[OC_FN_TOP][3].measured = false;
		oc_fn_analyse(&fm, 8, &r);
		CHECK(r.v[1].measured && !r.v[1].classes_measured &&
			      r.v[1].compare[OC_FN_CMP_TOP_BOTTOM] == OC_FN_NOT_MEASURED &&
			      r.v[1].compare[OC_FN_CMP_LEFT_RIGHT] == OC_FN_SAME,
		      "a class not measured");
		fn_measure(C_CRC16X3, P_IDENTITY, &fm);
		fm.zero_end.v[2] ^= 1;
		oc_fn_analyse(&fm, 8, &r);
		CHECK(r.v[0].measured && !r.v[2].measured && r.v[2].drift, "a drift in one value");
		fm.values = 0;
		oc_fn_analyse(&fm, 8, &r);
		CHECK(r.values == 0, "0 values");
	}
}

/*
 * The form of the tunnel that is measured (oc_form_search()), on a model of the driver: each form takes a mode or
 * refuses every one, with the bits of DVBRIDGE_REFUSED that it gives. The report of a display that offers Dolby
 * Vision Low-Latency only (a device between the card and the display, amdgpu): "refused: edid", and no measure.
 * With -DOLD_RULE the search is the one before (the Standard form alone): the case of that display must fail there.
 */
#define BIT_EDID (1ULL << 0)
#define BIT_OTHER (1ULL << 3)
struct form_model {
	bool takes[OC_FORMS];
	uint64_t refuses[OC_FORMS];
	unsigned int modes;
	unsigned int calls[OC_FORMS];
};

static struct oc_pass form_pass(void *ctx, enum oc_form form)
{
	struct form_model *d = ctx;
	struct oc_pass p = {.taken = d->takes[form] && d->modes > 0, .tried = d->modes};

	d->calls[form]++;
	if (!p.taken && d->modes)
		p.refused = d->refuses[form];
	return p;
}

static enum oc_form form_search(bool has_ll, uint64_t edid_bit, struct form_model *d, struct oc_pass passes[OC_FORMS])
{
#ifdef OLD_RULE
	(void)has_ll;
	(void)edid_bit;
	memset(passes, 0, sizeof(*passes) * OC_FORMS);
	passes[OC_FORM_STANDARD] = form_pass(d, OC_FORM_STANDARD);
	return passes[OC_FORM_STANDARD].taken ? OC_FORM_STANDARD : OC_FORM_NONE;
#else
	return oc_form_search(has_ll, edid_bit, form_pass, d, passes);
#endif
}

static void test_form(void)
{
	struct oc_pass passes[OC_FORMS];
	enum oc_form f;

	{ /* a display with Standard Dolby Vision: measured so, as before, and nothing else is tried */
		struct form_model d = {.takes = {true, true}, .modes = 16};
		f = form_search(true, BIT_EDID, &d, passes);
		CHECK(f == OC_FORM_STANDARD && d.calls[OC_FORM_LOW_LATENCY] == 0, "Standard: form %d, %u passes in LL", f,
		      d.calls[OC_FORM_LOW_LATENCY]);
	}
	{ /* the report: a display that offers Low-Latency only; the driver has that form */
		struct form_model d = {.takes = {false, true}, .refuses = {BIT_EDID, 0}, .modes = 16};
		f = form_search(true, BIT_EDID, &d, passes);
		CHECK(f == OC_FORM_LOW_LATENCY, "Low-Latency only: measured in the Low-Latency form (form %d)", f);
		CHECK(passes[OC_FORM_STANDARD].refused == BIT_EDID && passes[OC_FORM_LOW_LATENCY].taken,
		      "Low-Latency only: the Standard refusal kept for the report, the Low-Latency pass taken");
		CHECK(strcmp(oc_form_name(f), "Low-Latency") == 0, "the name of the form: %s", oc_form_name(f));
	}
	{ /* ... with a driver that has no Low-Latency form: not tried, no measure (the report says why) */
		struct form_model d = {.takes = {false, true}, .refuses = {BIT_EDID, 0}, .modes = 16};
		f = form_search(false, BIT_EDID, &d, passes);
		CHECK(f == OC_FORM_NONE && d.calls[OC_FORM_LOW_LATENCY] == 0, "no LL in the driver: form %d, %u LL passes",
		      f, d.calls[OC_FORM_LOW_LATENCY]);
	}
	{ /* a display with no Dolby Vision at all: both forms refused for it, both reasons kept */
		struct form_model d = {.refuses = {BIT_EDID, BIT_EDID}, .modes = 16};
		f = form_search(true, BIT_EDID, &d, passes);
		CHECK(f == OC_FORM_NONE && passes[OC_FORM_LOW_LATENCY].tried == 16 &&
			      passes[OC_FORM_LOW_LATENCY].refused == BIT_EDID,
		      "no Dolby Vision: form %d, the Low-Latency pass tried and refused", f);
	}
	{ /* refused for another reason than the display (the same checks of the tunnel): the other form is not tried */
		struct form_model d = {.takes = {false, true}, .refuses = {BIT_OTHER, 0}, .modes = 16};
		f = form_search(true, BIT_EDID, &d, passes);
		CHECK(f == OC_FORM_NONE && d.calls[OC_FORM_LOW_LATENCY] == 0, "another reason: form %d, %u LL passes", f,
		      d.calls[OC_FORM_LOW_LATENCY]);
	}
	{ /* no mode to try, or a kernel without the reasons (no "edid" bit): nothing more is tried */
		struct form_model d = {.takes = {false, true}, .refuses = {BIT_EDID, 0}, .modes = 0};
		f = form_search(true, BIT_EDID, &d, passes);
		CHECK(f == OC_FORM_NONE && d.calls[OC_FORM_LOW_LATENCY] == 0 && passes[OC_FORM_STANDARD].tried == 0,
		      "no mode: form %d", f);
		struct form_model e = {.takes = {false, true}, .refuses = {BIT_EDID, 0}, .modes = 16};
		f = form_search(true, 0, &e, passes);
		CHECK(f == OC_FORM_NONE && e.calls[OC_FORM_LOW_LATENCY] == 0, "no reasons: form %d", f);
	}
}

/* An EDID of blocks blocks with a CTA extension in block at, whose data blocks are those given, up to the offset end (0:
 * right after them) */
static void edid_make(uint8_t *e, size_t blocks, size_t at, uint8_t tag, const uint8_t *data, size_t len, uint8_t end)
{
	static const uint8_t head[18] = {0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x1e, 0x6d,
					 0x77, 0x5b, 0x01, 0x02, 0x03, 0x04, 0x01, 0x22};

	memset(e, 0, blocks * 128);
	memcpy(e, head, sizeof(head));
	e[at * 128] = tag;
	e[at * 128 + 1] = 3;
	e[at * 128 + 2] = end ? end : (uint8_t)(4 + len);
	memcpy(e + at * 128 + 4, data, len);
}

/* Whether a display takes Dolby Vision, and which display it is, by its EDID (output-check.h): what the start looks at
 * before it makes the check by itself */
static void test_edid(void)
{
	/* a video block and an HDMI one before Dolby's, as displays have them */
#define BEFORE 0x43, 0x61, 0x5f, 0x5d, 0x65, 0x03, 0x0c, 0x00, 0x10, 0x00
	static const uint8_t dolby[] = {BEFORE, 0xeb, 0x01, 0x46, 0xd0, 0x00, 0x4d, 0x4a, 0x86, 0x5a, 0x76, 0x99, 0x43};
	static const uint8_t hdr10plus[] = {BEFORE, 0xe5, 0x01, 0x8b, 0x84, 0x90, 0x01, 0xe3, 0x06, 0x0d, 0x01};
	/* the same company, for its audio (a vendor-specific audio data block) */
	static const uint8_t audio[] = {BEFORE, 0xeb, 0x11, 0x46, 0xd0, 0x00, 0x4d, 0x4a, 0x86, 0x5a, 0x76, 0x99, 0x43};
	/* a block of another kind with those bytes in it, and one that says it is longer than its extension */
	static const uint8_t vendor[] = {0x6b, 0x01, 0x46, 0xd0, 0x00, 0x4d, 0x4a, 0x86, 0x5a, 0x76, 0x99, 0x43};
	static const uint8_t cut[] = {BEFORE, 0xeb, 0x01, 0x46, 0xd0, 0x00, 0x4d};
	uint8_t e[384];
	char who[64];
	int before = failures;

	edid_make(e, 2, 1, 0x02, dolby, sizeof(dolby), 0);
	CHECK(oc_edid_dolby(e, 256), "edid: a display that takes Dolby Vision not seen");
	CHECK(!oc_edid_dolby(e, 128) && !oc_edid_dolby(e, 200) && !oc_edid_dolby(e, 0) && !oc_edid_dolby(NULL, 256),
	      "edid: Dolby Vision in an extension that is not there");
	oc_edid_display(e, 256, who, sizeof(who));
	CHECK(!strcmp(who, "1e6d:5b77 04030201 0122"), "edid: the display is %s", who);
	oc_edid_display(e, 100, who, sizeof(who));
	CHECK(!strcmp(who, "unknown"), "edid: the display of a piece of an EDID is %s", who);
	edid_make(e, 3, 2, 0x02, dolby, sizeof(dolby), 0);
	CHECK(oc_edid_dolby(e, 384), "edid: Dolby Vision in the second extension not seen");
	edid_make(e, 2, 1, 0x70, dolby, sizeof(dolby), 0);
	CHECK(!oc_edid_dolby(e, 256), "edid: Dolby Vision in an extension that is not CTA's");
	edid_make(e, 2, 1, 0x02, hdr10plus, sizeof(hdr10plus), 0);
	CHECK(!oc_edid_dolby(e, 256), "edid: HDR10+ taken for Dolby Vision");
	edid_make(e, 2, 1, 0x02, audio, sizeof(audio), 0);
	CHECK(!oc_edid_dolby(e, 256), "edid: Dolby's audio block taken for Dolby Vision");
	edid_make(e, 2, 1, 0x02, vendor, sizeof(vendor), 0);
	CHECK(!oc_edid_dolby(e, 256), "edid: a vendor-specific data block taken for Dolby Vision");
	edid_make(e, 2, 1, 0x02, cut, sizeof(cut), 0);
	CHECK(!oc_edid_dolby(e, 256), "edid: a block longer than its extension taken");
	/* (after the data blocks are the detailed timings) */
	edid_make(e, 2, 1, 0x02, dolby, sizeof(dolby), 14);
	CHECK(!oc_edid_dolby(e, 256), "edid: a detailed timing taken for a data block");
	edid_make(e, 2, 1, 0x02, dolby, sizeof(dolby), 200);
	CHECK(!oc_edid_dolby(e, 256), "edid: an extension whose data blocks end after it");
	printf("edid: %d failures\n", failures - before);
}

/*
 * The graphics input path of the tunnel on AMD DCE (output-check.h, linux-9281): the names in the order tried, what the
 * kernel log says of a CRTC, the path kept, the result the report gives, what a report holds at a start, and when the
 * start makes the check by itself.
 */
static void test_dce(void)
{
	static const char *const want[] = {"prescale-unity", "lut-identity", "prescale-8bit"};
	/* records of /dev/kmsg as linux-9281 and linux-9280 write them */
	static const char in85[] =
		"6,2331,81234567,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: input path "
		"lut-identity (asked for: lut-identity, amdgpu.dvbridge_dce_input): prescale bypass 1, scale 0x2020/0x2020/0x2020, "
		"bias 0/0/0, select 0, signs 0; input gamma LUT mode 0, format 3/3/3\n SUBSYSTEM=pci\n DEVICE=+pci:0000:03:00.0\n";
	static const char in8[] =
		"6,2332,81234568,-;amdgpu 0000:03:00.0: [drm] [CRTC:8:crtc-1] Dolby Vision tunnel, DCE 12: input path "
		"prescale-unity (asked for: prescale-unity, amdgpu.dvbridge_dce_input): prescale bypass 0\n";
	static const char other[] =
		"6,2333,81234569,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: input path "
		"prescale-8bit (asked for: lut-identity, amdgpu.dvbridge_dce_input): prescale bypass 0\n";
	static const char good[] =
		"6,2334,81234570,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: read back as the "
		"tunnel needs: prescale bypass 1\n";
	static const char *const bad[] = {
		"4,2335,1,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: read back NOT as the "
		"tunnel needs (prescale in bypass): x; every commit of the tunnel is refused from now on\n",
		"4,2336,1,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: stages up to the HDMI "
		"encoder NOT as the tunnel needs (clamp): x\n",
		"4,2337,1,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: its pipe could not be "
		"read back; every commit\n",
		"4,2338,1,-;amdgpu 0000:03:00.0: [drm] [CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: no memory to read its pipe "
		"back; every commit\n"};
	static const char *const odd[] = {
		"6,1,1,-;[CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: input path lut-identity asked for: lut-identity,\n",
		"6,1,1,-;[CRTC:85:crtc-0] Dolby Vision tunnel, DCE 11.2: input path LUT (asked for: lut-identity, x\n",
		"6,1,1,-;[CRTC:85:crtc-0] Dolby Vision tunnel, DCN 3.1: input path lut-identity (asked for: lut-identity, x\n",
		"6,1,1,-;hades-output-check: input path lut-identity (asked for: lut-identity, x\n", ""};
	struct oc_dce_log log;
	struct oc_dce_try t[OC_DCE_INPUTS];
	unsigned int i;
	int before = failures;

	for (i = 0; i < OC_DCE_INPUTS; i++)
		CHECK(oc_dce_input_name(i) && !strcmp(oc_dce_input_name(i), want[i]), "dce: input path %u is %s", i,
		      oc_dce_input_name(i) ? oc_dce_input_name(i) : "NULL");
	CHECK(!oc_dce_input_name(OC_DCE_INPUTS) && !oc_dce_input_name(99), "dce: no input path beyond the three");

	/* the log of one CRTC: its line of the input path, the last counting; another CRTC's never */
	memset(&log, 0, sizeof(log));
	oc_dce_log_line(in8, 85, &log);
	CHECK(!log.input_seen, "dce log: the line of CRTC 8 taken for CRTC 85");
	oc_dce_log_line(in85, 8, &log);
	CHECK(!log.input_seen, "dce log: the line of CRTC 85 taken for CRTC 8");
	oc_dce_log_line(in85, 85, &log);
	CHECK(log.input_seen && !strcmp(log.held, "lut-identity") && !strcmp(log.asked, "lut-identity") &&
		      !log.not_as_needed,
	      "dce log: CRTC 85 holds lut-identity as asked (seen %d, held %s, asked %s)", log.input_seen, log.held,
	      log.asked);
	CHECK(oc_dce_log_holds(&log, "lut-identity") && !oc_dce_log_holds(&log, "prescale-unity") &&
		      !oc_dce_log_holds(&log, NULL),
	      "dce log: it holds lut-identity, and nothing else");
	oc_dce_log_line(good, 85, &log);
	CHECK(oc_dce_log_holds(&log, "lut-identity"), "dce log: a read back as the tunnel needs changes nothing");
	for (i = 0; i < sizeof(odd) / sizeof(odd[0]); i++) {
		struct oc_dce_log l2 = log;

		oc_dce_log_line(odd[i], 85, &l2);
		CHECK(!memcmp(&l2, &log, sizeof(log)), "dce log: an odd record %u changed what was found", i);
	}
	oc_dce_log_line(other, 85, &log);
	CHECK(log.input_seen && !strcmp(log.held, "prescale-8bit") && !strcmp(log.asked, "lut-identity") &&
		      !oc_dce_log_holds(&log, "lut-identity") && !oc_dce_log_holds(&log, "prescale-8bit"),
	      "dce log: the last line counts, and a path held that was not asked for holds for none");
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		memset(&log, 0, sizeof(log));
		oc_dce_log_line(in85, 85, &log);
		oc_dce_log_line(bad[i], 8, &log);
		CHECK(!log.not_as_needed, "dce log: a refusal of CRTC 8 taken for CRTC 85 (%u)", i);
		oc_dce_log_line(bad[i], 85, &log);
		CHECK(log.not_as_needed && !oc_dce_log_holds(&log, "lut-identity"),
		      "dce log: refusal %u not seen, or the path held all the same", i);
	}

	/* the path kept: the first that the kernel set and that measured exact */
#define TRY(i, s, v) (t[i] = (struct oc_dce_try){.tried = true, .set = (s), .verdict = (v)})
	memset(t, 0, sizeof(t));
	CHECK(oc_dce_choose(t, OC_DCE_INPUTS) == -1 && oc_dce_head(t, OC_DCE_INPUTS) == -1, "dce: nothing tried");
	TRY(0, true, OC_NOT_EXACT);
	TRY(1, true, OC_EXACT);
	CHECK(oc_dce_choose(t, OC_DCE_INPUTS) == 1, "dce: the exact one after a not-exact one: %d",
	      oc_dce_choose(t, OC_DCE_INPUTS));
	TRY(1, false, OC_EXACT);
	CHECK(oc_dce_choose(t, OC_DCE_INPUTS) == -1, "dce: an exact measure of a path the kernel did not set kept: %d",
	      oc_dce_choose(t, OC_DCE_INPUTS));
	TRY(2, true, OC_EXACT);
	CHECK(oc_dce_choose(t, OC_DCE_INPUTS) == 2, "dce: the exact one that the kernel set: %d",
	      oc_dce_choose(t, OC_DCE_INPUTS));
	TRY(0, true, OC_EXACT);
	CHECK(oc_dce_choose(t, OC_DCE_INPUTS) == 0, "dce: the first exact one: %d", oc_dce_choose(t, OC_DCE_INPUTS));
	memset(t, 0, sizeof(t));
	TRY(0, true, OC_NOT_JUDGED);
	TRY(1, true, OC_NOT_EXACT);
	TRY(2, true, OC_NOT_EXACT);
	CHECK(oc_dce_choose(t, OC_DCE_INPUTS) == -1, "dce: a not-exact or not-judged one kept: %d",
	      oc_dce_choose(t, OC_DCE_INPUTS));
	CHECK(oc_dce_head(t, OC_DCE_INPUTS) == 1, "dce: the result of the first not-exact one: %d",
	      oc_dce_head(t, OC_DCE_INPUTS));
	TRY(1, true, OC_NOT_JUDGED);
	TRY(2, true, OC_NOT_JUDGED);
	CHECK(oc_dce_head(t, OC_DCE_INPUTS) == 0, "dce: none not-exact, the first tried: %d",
	      oc_dce_head(t, OC_DCE_INPUTS));
	memset(t, 0, sizeof(t));
	TRY(1, true, OC_NOT_JUDGED);
	CHECK(oc_dce_head(t, OC_DCE_INPUTS) == 1 && oc_dce_choose(t, OC_DCE_INPUTS) == -1,
	      "dce: only the second tried: head %d", oc_dce_head(t, OC_DCE_INPUTS));
#undef TRY

	/* what a report holds at a start */
	{
		static const char sys[] = "7.4.0-rc6 #1 SMP PREEMPT_DYNAMIC Thu Dec 10 00:00:00 UTC 2026";
		static const char card[] = "1002:699f 1da2:e367 rev c7";
		static const char cards[] = "1002:164e 1043:8877 rev c1\n1002:699f 1da2:e367 rev c7\n";
		static const char params[] = " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 "
					     "amdgpu.dvbridge_dce_input=none";
		static const char head[] = "check: with the Dolby Vision tunnel, seed 0x4861646573, kernel lockdown integrity\n"
					   "device: /dev/dri/card1, driver amdgpu, output HDMI-A-1, CRTC 85 (index 0), primary "
					   "plane 49\n";
		char rep[2048], input[32], key[1024], key2[1024], marker[1100];
		const char *p;

#define REPORT(result, s, c, pr)                                                                                       \
	snprintf(rep, sizeof(rep), "result: %s\nreason: none\nsummary: s\nmeaning: m\n%ssystem: %s\ncard: %s\n%s\nparameters:%s\n", \
		 result, head, s, c, "input path kept: x", pr)
		REPORT("exact", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=lut-identity");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_EXACT &&
			      !strcmp(input, "lut-identity"),
		      "dce report: an exact one of this kernel, card and parameters holds lut-identity (%s)", input);
		/* (the input path now is whatever: the start writes it from the report) */
		CHECK(oc_dce_report(rep, sys, cards,
				    " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 "
				    "amdgpu.dvbridge_dce_input=prescale-8bit",
				    input, sizeof(input)) == OC_DCE_HELD_EXACT && !strcmp(input, "lut-identity"),
		      "dce report: the input path now changed what an exact report holds");
		CHECK(oc_dce_report(rep, "7.4.0-rc7 #1 SMP PREEMPT_DYNAMIC", cards, params, input, sizeof(input)) ==
				      OC_DCE_HELD_NONE && !input[0],
		      "dce report: another kernel's held");
		CHECK(oc_dce_report(rep, sys, "1002:699f 1da2:e367 rev c8\n", params, input, sizeof(input)) ==
			      OC_DCE_HELD_NONE,
		      "dce report: another card's held");
		CHECK(oc_dce_report(rep, sys, "", params, input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: held with no card now");
		CHECK(oc_dce_report(rep, sys, cards,
				    " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=0 "
				    "amdgpu.dvbridge_dce_input=none",
				    input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: held with another value of a parameter");
		CHECK(oc_dce_report(rep, sys, cards, " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_input=none",
				    input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: held with a parameter fewer");
		CHECK(oc_dce_report(NULL, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE &&
			      oc_dce_report("", sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: no report held");
		REPORT("exact", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=none");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE && !input[0],
		      "dce report: an exact one with no input path held one");
		REPORT("exact", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=bypass");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE && !input[0],
		      "dce report: an input path that the kernel does not know held");
		REPORT("exact", sys, card, " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: an exact one without the parameter held one");
		REPORT("not-exact", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=none");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_MEASURED && !input[0],
		      "dce report: a not-exact one is not a measure that holds, or holds a path");
		REPORT("not-judged", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=none");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_UNJUDGED && !input[0],
		      "dce report: a not-judged one is taken for a measure, or holds a path");
		REPORT("not-exact", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=lut-identity");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_MEASURED && !input[0],
		      "dce report: a not-exact one held the path of its parameters");
		REPORT("unavailable", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=lut-identity");
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: an unavailable one held something");
		/* a report of 1.3.2, before the card was said: nothing (the check is made by itself once) */
		snprintf(rep, sizeof(rep),
			 "result: exact\nreason: none\nsummary: s\nmeaning: m\nsystem: %s\nparameters: amdgpu.dvbridge=Y "
			 "amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1\n",
			 sys);
		CHECK(oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: a report without the card held");
		/* "result:" only at the start of a line */
		REPORT("exact", sys, card,
		       " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=lut-identity");
		p = strstr(rep, "result: exact");
		memmove(rep + 1, rep, strlen(rep) + 1);
		rep[0] = 'x';
		CHECK(p && oc_dce_report(rep, sys, cards, params, input, sizeof(input)) == OC_DCE_HELD_NONE,
		      "dce report: \"result:\" inside a line taken");
#undef REPORT

		/* when the start makes the check by itself: no report that holds, and not yet for this key */
		oc_dce_key(sys, card, params, "1e6d:5b77 01010101 0122", key, sizeof(key));
		oc_dce_key(sys, card,
			   " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=1 amdgpu.dvbridge_dce_input=lut-identity",
			   "1e6d:5b77 01010101 0122", key2, sizeof(key2));
		CHECK(!strcmp(key, key2) && !strstr(key, "dvbridge_dce_input") && strstr(key, sys) && strstr(key, card) &&
			      strstr(key, "amdgpu.dvbridge_dce_crc=1"),
		      "dce key: not the kernel, card, parameters but the input path, and display: %s", key);
		CHECK(strstr(key, "display: 1e6d:5b77 01010101 0122\n") != NULL, "dce key: the display is not in it: %s", key);
		oc_dce_key(sys, card, " amdgpu.dvbridge=Y amdgpu.dvbridge_dce=Y amdgpu.dvbridge_dce_crc=0",
			   "1e6d:5b77 01010101 0122", key2, sizeof(key2));
		CHECK(strcmp(key, key2), "dce key: another parameter, the same key");
		/* the marker: how many times the start tried for a key. Twice at most, whatever stopped it, and from the
		 * beginning for another kernel, card, parameter or display */
		CHECK(oc_dce_tried("", key) == 0 && oc_dce_tried(NULL, key) == 0 && oc_dce_tried(key2, key) == 0,
		      "dce marker: tried without a marker of this key");
		oc_dce_marker(key, 1, marker, sizeof(marker));
		CHECK(oc_dce_tried(marker, key) == 1 && oc_dce_tried(marker, key2) == 0, "dce marker: once is %u, and %u for "
		      "another key", oc_dce_tried(marker, key), oc_dce_tried(marker, key2));
		CHECK(oc_dce_auto(OC_DCE_HELD_NONE, key, "") && oc_dce_auto(OC_DCE_HELD_NONE, key, NULL) &&
			      oc_dce_auto(OC_DCE_HELD_NONE, key, key2),
		      "dce auto: not made with no report that holds and another marker");
		CHECK(oc_dce_auto(OC_DCE_HELD_NONE, key, marker), "dce auto: one that did not end is not made again");
		CHECK(oc_dce_auto(OC_DCE_HELD_UNJUDGED, key, marker), "dce auto: one that could not judge is not made again");
		CHECK(!oc_dce_auto(OC_DCE_HELD_EXACT, key, "") && !oc_dce_auto(OC_DCE_HELD_MEASURED, key, "") &&
			      !oc_dce_auto(OC_DCE_HELD_EXACT, key, marker) && !oc_dce_auto(OC_DCE_HELD_MEASURED, key, marker),
		      "dce auto: made where a report holds");
		oc_dce_marker(key, 2, marker, sizeof(marker));
		CHECK(!oc_dce_auto(OC_DCE_HELD_NONE, key, marker) && !oc_dce_auto(OC_DCE_HELD_UNJUDGED, key, marker),
		      "dce auto: made a third time for the same key");
		CHECK(oc_dce_auto(OC_DCE_HELD_NONE, key2, marker), "dce auto: not made for another key");
		/* (a count that cannot be read is no reason to go on for ever) */
		CHECK(!oc_dce_auto(OC_DCE_HELD_NONE, key, key), "dce auto: made with a marker without its count");
		snprintf(marker, sizeof(marker), "%stried: 0\n", key);
		CHECK(!oc_dce_auto(OC_DCE_HELD_NONE, key, marker), "dce auto: made with a count of 0");
		snprintf(marker, sizeof(marker), "%stried: 1", key);
		CHECK(!oc_dce_auto(OC_DCE_HELD_NONE, key, marker), "dce auto: made with a count cut short");
	}
	printf("dce: %d failures\n", failures - before);
}

int main(void)
{
	struct options corrupt = {.corrupt_c0 = true}, skip = {.skip_bit = true}, retry = {.force_retry = true};
	struct oc_result r;
	const uint32_t low2 = 0x030303;

	test_pictures();
	test_edges();
	test_fn();
	test_form();
	test_edid();
	test_dce();

	/* One CRC-32 over the output */
	judge("crc32 identity", C_CRC32, P_IDENTITY, NULL, OC_EXACT, 0, 0, NULL);
	judge("crc32 curve", C_CRC32, P_GAMMA, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, &r);
	CHECK(r.trials_failed == OC_TRIALS, "curve: %u of the trials failed", r.trials_failed);
	judge("crc32 limited range", C_CRC32, P_LIMITED, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, NULL);
	judge("crc32 two low bits dropped", C_CRC32, P_TRUNC6, NULL, OC_NOT_EXACT, OC_R_BIT_LOST, low2, NULL);
	judge("crc32 dither in time", C_CRC32, P_TEMPORAL, NULL, OC_NOT_EXACT,
	      OC_R_UNSTABLE | OC_R_DRIFT | OC_R_TRANSFORMED | OC_R_CRC_NOT_LINEAR, 0, NULL);
	judge("crc32 prescale and dither by position", C_CRC32, P_SPATIAL, NULL, OC_NOT_EXACT,
	      OC_R_TRANSFORMED, 0, NULL);
	/* limits of the measure, said in output-check.h: a swap or an inversion keeps every bit and is linear */
	judge("crc32 red and blue swapped (a limit)", C_CRC32, P_SWAP_RB, NULL, OC_EXACT, 0, 0, NULL);
	judge("crc32 every bit inverted (a limit)", C_CRC32, P_INVERT, NULL, OC_EXACT, 0, 0, NULL);
	/* a byte changed in one picture after the pipe: the relation of its trial fails */
	judge("crc32 identity, one byte of C changed", C_CRC32, P_IDENTITY, &corrupt, OC_NOT_EXACT,
	      OC_R_TRANSFORMED, 0, &r);
	CHECK(r.trials_failed == 1, "one byte changed: %u trials failed", r.trials_failed);

	/* Three CRC-16, one per component */
	judge("crc16x3 identity", C_CRC16X3, P_IDENTITY, NULL, OC_EXACT, 0, 0, &r);
	CHECK(r.changed_values[0] == 1 && r.changed_values[1] == 2 && r.changed_values[2] == 4,
	      "identity: each component should change its own value (%x %x %x)", r.changed_values[0],
	      r.changed_values[1], r.changed_values[2]);
	judge("crc16x3 red and blue swapped", C_CRC16X3, P_SWAP_RB, NULL, OC_EXACT, 0, 0, &r);
	CHECK(r.changed_values[0] == 4 && r.changed_values[2] == 1,
	      "swap: red should change the third value and blue the first (%x %x)", r.changed_values[0],
	      r.changed_values[2]);
	judge("crc16x3 curve", C_CRC16X3, P_GAMMA, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, NULL);
	judge("crc16x3 two low bits dropped", C_CRC16X3, P_TRUNC6, NULL, OC_NOT_EXACT, OC_R_BIT_LOST, low2,
	      NULL);
	judge("crc16x3 dither in time", C_CRC16X3, P_TEMPORAL, NULL, OC_NOT_EXACT,
	      OC_R_UNSTABLE | OC_R_DRIFT | OC_R_TRANSFORMED | OC_R_CRC_NOT_LINEAR, 0, NULL);

	/* Where it breaks: by value of the CRC, and one component of the input at a time */
	judge("crc16x3 identity, where", C_CRC16X3, P_IDENTITY, NULL, OC_EXACT, 0, 0, &r);
	CHECK(r.values_broken == 0 && r.channel_broken[0] == 0 && r.channel_broken[1] == 0 &&
	      r.channel_broken[2] == 0, "identity: broken %x, alone %x %x %x", r.values_broken,
	      r.channel_broken[0], r.channel_broken[1], r.channel_broken[2]);
	judge("crc16x3 curve on every component, where", C_CRC16X3, P_GAMMA, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0,
	      &r);
	CHECK(r.values_broken == 7 && r.channel_broken[0] == 1 && r.channel_broken[1] == 2 &&
	      r.channel_broken[2] == 4, "curve: broken %x, alone %x %x %x (expected 7, 1 2 4)", r.values_broken,
	      r.channel_broken[0], r.channel_broken[1], r.channel_broken[2]);
	judge("crc16x3 curve on red alone", C_CRC16X3, P_CURVE_RED, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, &r);
	CHECK(r.values_broken == 1 && r.channel_broken[0] == 1 && r.channel_broken[1] == 0 &&
	      r.channel_broken[2] == 0, "curve on red: broken %x, alone %x %x %x (expected 1, 1 0 0)",
	      r.values_broken, r.channel_broken[0], r.channel_broken[1], r.channel_broken[2]);
	judge("crc16x3 green mixed with red", C_CRC16X3, P_MIX_RG, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, &r);
	CHECK(r.values_broken == 2 && r.channel_broken[0] == 2 && r.channel_broken[1] == 2 &&
	      r.channel_broken[2] == 0, "mix: broken %x, alone %x %x %x (expected 2, 2 2 0)", r.values_broken,
	      r.channel_broken[0], r.channel_broken[1], r.channel_broken[2]);
	CHECK(r.changed_values[0] == 3 && r.changed_values[1] == 2 && r.changed_values[2] == 4,
	      "mix: the bits of red change %x, of green %x, of blue %x (expected 3 2 4)", r.changed_values[0],
	      r.changed_values[1], r.changed_values[2]);
	judge("crc16x3 red and blue swapped, where", C_CRC16X3, P_SWAP_RB, NULL, OC_EXACT, 0, 0, &r);
	CHECK(!r.values_broken && !r.channel_broken[0] && !r.channel_broken[1] && !r.channel_broken[2],
	      "swap: nothing breaks");
	judge("crc32 curve on red alone", C_CRC32, P_CURVE_RED, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, &r);
	CHECK(r.values_broken == 1 && r.channel_broken[0] == 1 && !r.channel_broken[1] && !r.channel_broken[2],
	      "crc32, curve on red: broken %x, alone %x %x %x", r.values_broken, r.channel_broken[0],
	      r.channel_broken[1], r.channel_broken[2]);
	/* a trial of one component alone that breaks makes the verdict, the others holding */
	{
		struct oc_measure m;
		struct oc_result q;

		measure(C_CRC16X3, P_IDENTITY, NULL, &m);
		m.one_c[1].v[1] ^= 0x10;
		oc_analyse(&m, &q);
		CHECK(q.verdict == OC_NOT_EXACT && q.reasons == OC_R_TRANSFORMED && q.trials_failed == 0 &&
		      q.channel_broken[1] == 2 && !q.channel_broken[0] && !q.channel_broken[2],
		      "green alone broken by hand: verdict %d reasons %x alone %x %x %x", q.verdict, q.reasons,
		      q.channel_broken[0], q.channel_broken[1], q.channel_broken[2]);
	}

	/*
	 * Widening (output-check.h; issue #20): a CRC taken on 12 bits before a formatter. A scaled widening of the
	 * identity breaks the relation in each component alone, as the RX 550 did, and holds on both sets; a curve or a
	 * gain breaks them; a range or a widening to 10 bits holds on k * 0x55 alone. None of it changes the verdict.
	 */
	{
		const struct options nosteps = {.no_steps = true};

		widen = W_ZERO12;
		judge("12 bits, the identity widened by zeros", C_CRC16X3_WIDE, P_IDENTITY, NULL, OC_EXACT, 0, 0, &r);
		CHECK(r.steps_measured && !r.steps_failed[0] && !r.steps_failed[1] && r.fit == OC_FIT_NONE,
		      "zeros: failed %u %u fit %d", r.steps_failed[0], r.steps_failed[1], r.fit);
		widen = W_REPEAT12;
		judge("12 bits, the identity widened by repeating", C_CRC16X3_WIDE, P_IDENTITY, NULL, OC_EXACT, 0, 0, &r);
		CHECK(r.fit == OC_FIT_NONE, "repeating: fit %d", r.fit);
		widen = W_SCALE12;
		judge("12 bits, the identity widened by scaling", C_CRC16X3_WIDE, P_IDENTITY, NULL, OC_NOT_EXACT,
		      OC_R_TRANSFORMED, 0, &r);
		CHECK(r.trials_failed == OC_TRIALS && r.values_broken == 7 && r.channel_broken[0] == 1 &&
		      r.channel_broken[1] == 2 && r.channel_broken[2] == 4,
		      "scaling: as the RX 550 of issue #20 (trials failed %u, broken %x, alone %x %x %x)", r.trials_failed,
		      r.values_broken, r.channel_broken[0], r.channel_broken[1], r.channel_broken[2]);
		CHECK(r.steps_measured && !r.steps_failed[0] && !r.steps_failed[1] && r.fit == OC_FIT_WIDENING_12,
		      "scaling: the sets fail %u %u, fit %d (expected 0 0, a widening to 12 bits)", r.steps_failed[0],
		      r.steps_failed[1], r.fit);
		judge("12 bits, scaling, the sets not measured", C_CRC16X3_WIDE, P_IDENTITY, &nosteps, OC_NOT_EXACT,
		      OC_R_TRANSFORMED, 0, &r);
		CHECK(!r.steps_measured && r.fit == OC_FIT_NONE, "scaling without the sets: measured %d fit %d",
		      r.steps_measured, r.fit);
		judge("12 bits, a curve widened by scaling", C_CRC16X3_WIDE, P_GAMMA, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED,
		      0, &r);
		CHECK(r.steps_failed[0] && r.steps_failed[1] && r.steps_broken[1] == 7 && r.fit == OC_FIT_VALUES,
		      "curve: the sets fail %u %u (k * 0x55 in %x), fit %d", r.steps_failed[0], r.steps_failed[1],
		      r.steps_broken[1], r.fit);
		judge("12 bits, a gain widened by scaling", C_CRC16X3_WIDE, P_GAIN, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0,
		      &r);
		CHECK(r.steps_failed[1] && r.fit == OC_FIT_VALUES, "gain: the sets fail %u %u, fit %d", r.steps_failed[0],
		      r.steps_failed[1], r.fit);
		judge("12 bits, a curve on red alone widened by scaling", C_CRC16X3_WIDE, P_CURVE_RED, NULL, OC_NOT_EXACT,
		      OC_R_TRANSFORMED, 0, &r);
		CHECK(r.steps_broken[1] == 1 && r.fit == OC_FIT_VALUES, "curve on red: k * 0x55 breaks in %x, fit %d",
		      r.steps_broken[1], r.fit);
		widen = W_SCALE10;
		judge("10 bits, the identity widened by scaling", C_CRC16X3_WIDE, P_IDENTITY, NULL, OC_NOT_EXACT,
		      OC_R_TRANSFORMED, 0, &r);
		CHECK(r.steps_failed[0] && !r.steps_failed[1] && r.fit == OC_FIT_WIDENING_10,
		      "10 bits: the sets fail %u %u, fit %d", r.steps_failed[0], r.steps_failed[1], r.fit);
		widen = W_ZERO12;
		judge("12 bits, a limited range widened by zeros", C_CRC16X3_WIDE, P_LIMITED, NULL, OC_NOT_EXACT,
		      OC_R_TRANSFORMED, 0, &r);
		CHECK(r.steps_failed[0] && !r.steps_failed[1] && r.fit == OC_FIT_WIDENING_10,
		      "limited: the sets fail %u %u, fit %d", r.steps_failed[0], r.steps_failed[1], r.fit);
		/* a change that more than the exactness relation found has no fit */
		widen = W_SCALE12;
		judge("12 bits, two low bits dropped then scaled", C_CRC16X3_WIDE, P_TRUNC6, NULL, OC_NOT_EXACT,
		      OC_R_BIT_LOST | OC_R_TRANSFORMED, low2, &r);
		CHECK(r.fit == OC_FIT_NONE, "dropped bits: fit %d", r.fit);
		widen = W_NONE;
		/* at 8 bits, a curve breaks k * 0x55 too */
		judge("crc16x3 curve, the sets", C_CRC16X3, P_GAMMA, NULL, OC_NOT_EXACT, OC_R_TRANSFORMED, 0, &r);
		CHECK(r.fit == OC_FIT_VALUES, "8 bits, curve: fit %d", r.fit);
	}

	/*
	 * A disturbed measure, and a change in time (output-check.h, oc_hold(); issues #271 and #273). The Radeon of a
	 * Ryzen 5 6600H said "unstable,transformed": 3 of 57 held pictures gave two CRCs, the relation of red alone broke
	 * in the value of red only, everything else held. A first frame of the picture before, once, gives exactly that
	 * where it is taken; shown again, the picture holds, and the identity is exact.
	 */
	{
		struct options once = {.late = true, .late_kind = OC_ONE_B, .late_channel = 0, .late_showings = 1};
		struct options thrice = once, always = once, every = {.late_every = true};
		struct options zglitch = {.z_glitch_rounds = 1}, zalways = {.z_glitch_rounds = OC_SHOWINGS};
		struct oc_measure m;

		thrice.late_showings = OC_SHOWINGS - 1;
		always.late_showings = OC_SHOWINGS;
		judge("crc16x3 identity, one first frame late once", C_CRC16X3, P_IDENTITY, &once, OC_EXACT, 0, 0, &r);
		CHECK(!r.channel_broken[0] && !r.values_broken, "late once: red alone broken %x, every component %x",
		      r.channel_broken[0], r.values_broken);
		measure(C_CRC16X3, P_IDENTITY, &once, &m);
		CHECK(m.showings_changed == 1 && m.held_repeated == 1 && m.held_changes == 0,
		      "late once: %u showings changed, %u repeated, %u never held (expected 1 1 0)", m.showings_changed,
		      m.held_repeated, m.held_changes);
		judge("crc16x3 identity, late on three showings", C_CRC16X3, P_IDENTITY, &thrice, OC_EXACT, 0, 0, NULL);
		judge("crc32 identity, one first frame late once", C_CRC32, P_IDENTITY, &once, OC_EXACT, 0, 0, NULL);
		/* a change the pipe makes stays found through the same disturbance, and is not taken for one in time */
		judge("crc16x3 curve on red alone, one first frame late once", C_CRC16X3, P_CURVE_RED, &once, OC_NOT_EXACT,
		      OC_R_TRANSFORMED, 0, &r);
		CHECK(r.values_broken == 1 && r.channel_broken[0] == 1 && !r.channel_broken[1] && !r.channel_broken[2],
		      "curve on red, late once: broken %x, alone %x %x %x (expected 1, 1 0 0)", r.values_broken,
		      r.channel_broken[0], r.channel_broken[1], r.channel_broken[2]);
		judge("crc16x3 curve, one first frame late once", C_CRC16X3, P_GAMMA, &once, OC_NOT_EXACT, OC_R_TRANSFORMED,
		      0, NULL);
		/* a picture that never holds, and a pipe whose first frame after each change is the one before: in time */
		judge("crc16x3 identity, one picture late every time", C_CRC16X3, P_IDENTITY, &always, OC_NOT_EXACT,
		      OC_R_UNSTABLE, 0, NULL);
		judge("crc16x3 identity, every first frame late (a change in time)", C_CRC16X3, P_IDENTITY, &every,
		      OC_NOT_EXACT, OC_R_UNSTABLE, 0, NULL);
		judge("crc32 every first frame late (a change in time)", C_CRC32, P_IDENTITY, &every, OC_NOT_EXACT,
		      OC_R_UNSTABLE, 0, NULL);
		/* Z: a round with an entry of another picture is read again; one in every round is a change in time */
		judge("crc32 identity, Z disturbed in its first round", C_CRC32, P_IDENTITY, &zglitch, OC_EXACT, 0, 0, NULL);
		measure(C_CRC32, P_IDENTITY, &zglitch, &m);
		CHECK(m.z_rounds == 2 && m.z_round_changes == 2 && m.z_changes == 0 && m.z_entries == 6,
		      "Z disturbed once: %u rounds, %u changes before, %u in the last, %u entries (expected 2 2 0 6)",
		      m.z_rounds, m.z_round_changes, m.z_changes, m.z_entries);
		judge("crc32 identity, Z disturbed in every round", C_CRC32, P_IDENTITY, &zalways, OC_NOT_EXACT,
		      OC_R_UNSTABLE, 0, NULL);
		/* a dither in time still never holds, shown again or not */
		measure(C_CRC16X3, P_TEMPORAL, NULL, &m);
		CHECK(m.held_changes == m.held && m.z_rounds == OC_SHOWINGS && m.z_changes,
		      "dither in time: %u of %u pictures never held, Z in %u rounds with %u changes in the last",
		      m.held_changes, m.held, m.z_rounds, m.z_changes);
	}

	/* What is not a CRC, or measures nothing */
	judge("sum of the bytes, identity", C_SUM, P_IDENTITY, NULL, OC_NOT_JUDGED,
	      OC_R_CRC_NOT_LINEAR | OC_R_TRANSFORMED, 0, NULL);
	judge("constant, identity", C_CONSTANT, P_IDENTITY, NULL, OC_NOT_JUDGED, OC_R_CONSTANT | OC_R_BIT_LOST,
	      0xffffff, NULL);

	/* A picture not measured: nothing is judged */
	judge("crc32 identity, one bit picture missing", C_CRC32, P_IDENTITY, &skip, OC_NOT_JUDGED,
	      OC_R_INCOMPLETE, 0, NULL);
	/* The second set of pixels decides for a bit whose first gave the CRC of Z */
	judge("crc32 identity, a second set of pixels", C_CRC32, P_IDENTITY, &retry, OC_EXACT, 0, 0, NULL);

	/* values out of range */
	{
		struct oc_measure m;
		struct oc_result q;

		measure(C_CRC32, P_IDENTITY, NULL, &m);
		m.values = 0;
		oc_analyse(&m, &q);
		CHECK(q.verdict == OC_NOT_JUDGED && q.reasons == OC_R_INCOMPLETE, "0 values judged");
		m.values = OC_MAX_VALUES + 1;
		oc_analyse(&m, &q);
		CHECK(q.verdict == OC_NOT_JUDGED && q.reasons == OC_R_INCOMPLETE, "11 values judged");
		measure(C_CRC32, P_IDENTITY, NULL, &m);
		m.held_changes = 1;
		oc_analyse(&m, &q);
		CHECK(q.verdict == OC_NOT_EXACT && q.reasons == OC_R_UNSTABLE, "a held picture that changed");
		measure(C_CRC32, P_IDENTITY, NULL, &m);
		m.z_entries = 1;
		oc_analyse(&m, &q);
		CHECK(q.verdict == OC_NOT_EXACT && q.reasons == OC_R_UNSTABLE, "Z held for one entry only");
	}

	/* Where the kernel took the CRC of a tunnel on DCE (linux-9889): the records of its log */
	{
		static const char *const fmt = "6,2071,109323016,-;amdgpu 0000:01:00.0: [drm] [CRTC:89:crtc-0] Dolby Vision "
					       "tunnel, DCE: its CRC is taken after the formatter, before the HDMI encoder "
					       "(FMT_CRC_CNTL 0x11, masks 0xffffffff 0xffff)\n";
		static const char *const crtc = "6,2072,109400000,-;amdgpu 0000:01:00.0: [drm] [CRTC:89:crtc-0] Dolby Vision "
						"tunnel, DCE: its CRC is taken in the CRTC, before the formatter (the "
						"formatter's CRC is off: amdgpu.dvbridge_dce_crc=0)\n";
		static const char *const other = "6,2073,109500000,-;amdgpu 0000:01:00.0: [drm] [CRTC:89:crtc-0] Dolby Vision "
						 "tunnel, DCE 11.2 (Polaris): read back as the tunnel needs: prescale bypass 1\n";
		static const char *const odd = "6,2074,109600000,-;Dolby Vision tunnel, DCE: its CRC is taken somewhere\n";

		CHECK(oc_crc_point_line(fmt, OC_POINT_UNKNOWN) == OC_POINT_DCE_FORMATTER, "point: after the formatter");
		CHECK(oc_crc_point_line(crtc, OC_POINT_DCE_FORMATTER) == OC_POINT_DCE_CRTC, "point: in the CRTC, the last");
		CHECK(oc_crc_point_line(fmt, OC_POINT_DCE_CRTC) == OC_POINT_DCE_FORMATTER, "point: the formatter, the last");
		CHECK(oc_crc_point_line(other, OC_POINT_DCE_FORMATTER) == OC_POINT_DCE_FORMATTER,
		      "point: another record keeps what was found");
		CHECK(oc_crc_point_line(other, OC_POINT_UNKNOWN) == OC_POINT_UNKNOWN, "point: none found");
		CHECK(oc_crc_point_line(odd, OC_POINT_DCE_CRTC) == OC_POINT_DCE_CRTC,
		      "point: a record of other words keeps what was found");
		CHECK(oc_crc_point_line("", OC_POINT_DCE_FORMATTER) == OC_POINT_DCE_FORMATTER, "point: an empty record");
	}

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
