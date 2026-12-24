// SPDX-License-Identifier: GPL-2.0-or-later
/* Copyright (C) 2026-present Hades */
/*
 * The test pictures of hades-output-check and the judgement of the CRCs that the card gave for them
 * (output-check.h says what is measured and why).
 */
#include "output-check.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* splitmix64: one well mixed 64-bit word from any other */
static uint64_t mix(uint64_t x)
{
	x += 0x9e3779b97f4a7c15ULL;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
	return x ^ (x >> 31);
}

/* Word number 'stream' of pixel 'index' for a seed: the same every time, independent from one stream to another */
static uint64_t word(uint64_t seed, uint32_t stream, uint32_t index)
{
	return mix(mix(seed ^ ((uint64_t)stream << 32)) ^ index);
}

/* The streams of words: 0 for Z, 1 + 2t and 2 + 2t for dA and dB of trial t, 100 to 102 for the halves of the
 * calibration, 200 + 24 v + 8 c + b for bit b of component c in variant v. */
#define S_Z 0u
#define S_DA(t) (1u + 2u * (t))
#define S_DB(t) (2u + 2u * (t))
#define S_HALF 100u
#define S_DD 101u
#define S_DE 102u
#define S_BIT(v, c, b) (200u + 24u * (v) + 8u * (c) + (b))
#define S_ONE_DA(c) (300u + 2u * (c))
#define S_ONE_DB(c) (301u + 2u * (c))
/* 400 + 10 s for Zs of set s, 401 + 10 s + 2 t and 402 + 10 s + 2 t for dAs and dBs of trial t */
#define S_STEP_Z(s) (400u + 10u * (s))
#define S_STEP_DA(s, t) (401u + 10u * (s) + 2u * (t))
#define S_STEP_DB(s, t) (402u + 10u * (s) + 2u * (t))

/* A pixel whose three components are values of set s (OC_SET_*), k * 0x11 or k * 0x55, k from the bits of w */
static uint32_t step_pixel(uint64_t w, unsigned int s)
{
	const uint32_t step = s == OC_SET_0X55 ? 0x55u : 0x11u, kmask = s == OC_SET_0X55 ? 3u : 15u;
	uint32_t px = 0;
	unsigned int c;

	for (c = 0; c < 3; c++)
		px |= (step * ((uint32_t)(w >> (8 * c)) & kmask)) << (8 * c);
	return px;
}

bool oc_in_half(uint64_t seed, uint32_t index)
{
	return word(seed, S_HALF, index) & 1u;
}

/* Whether pixel index of a picture of width w and height h is in class cls (enum oc_fn_class) */
static bool in_class(unsigned int cls, uint32_t w, uint32_t h, uint32_t index)
{
	const uint32_t x = w ? index % w : 0, y = w ? index / w : 0;

	switch (cls) {
	case OC_FN_EVEN_EVEN:
		return !(x & 1u) && !(y & 1u);
	case OC_FN_ODD_EVEN:
		return (x & 1u) && !(y & 1u);
	case OC_FN_EVEN_ODD:
		return !(x & 1u) && (y & 1u);
	case OC_FN_LEFT:
		return x < w / 2;
	case OC_FN_TOP:
		return y < h / 2;
	}
	return false;
}

void oc_fn_row(const struct oc_picture *p, const uint8_t *half, uint32_t y, uint32_t *row)
{
	const uint32_t w = p->width, off = 0xff000000u;
	const uint32_t on = p->value > 255 ? off : off | p->value * 0x010101u;
	uint32_t x;

	for (x = 0; x < w; x++)
		row[x] = half[x] && (p->kind != OC_FN_CLASS || in_class(p->cls, w, p->height, y * w + x)) ? on : off;
}

uint32_t oc_pixel(const struct oc_picture *p, uint64_t seed, uint32_t index)
{
	const uint32_t z = (uint32_t)word(seed, S_Z, index) & 0xffffffu;
	uint32_t da, db, half, mask, zs;

	switch (p->kind) {
	case OC_FN_LEVEL:
	case OC_FN_CLASS:
		if (p->value > 255 || !oc_in_half(seed, index) ||
		    (p->kind == OC_FN_CLASS && !in_class(p->cls, p->width, p->height, index)))
			return 0;
		return p->value * 0x010101u;
	case OC_Z:
		return z;
	case OC_A:
	case OC_B:
	case OC_C:
		da = (uint32_t)word(seed, S_DA(p->trial), index) & 0xffffffu;
		db = (uint32_t)word(seed, S_DB(p->trial), index) & 0xffffffu;
		if (p->kind == OC_A)
			return z ^ da;
		if (p->kind == OC_B)
			return z ^ db;
		return z ^ da ^ db;
	case OC_D:
	case OC_E:
	case OC_F:
		half = (uint32_t)word(seed, S_HALF, index) & 1u;
		da = half ? (uint32_t)word(seed, S_DD, index) & 0xffffffu : 0;
		db = half ? 0 : (uint32_t)word(seed, S_DE, index) & 0xffffffu;
		if (p->kind == OC_D)
			return z ^ da;
		if (p->kind == OC_E)
			return z ^ db;
		return z ^ da ^ db;
	case OC_BIT:
		if (p->channel > 2 || p->bit > 7 || p->variant > 1)
			return z;
		if (word(seed, S_BIT(p->variant, p->channel, p->bit), index) & 1u)
			return z ^ (1u << (8u * (2u - p->channel) + p->bit));
		return z;
	case OC_ONE_A:
	case OC_ONE_B:
	case OC_ONE_C:
		if (p->channel > 2)
			return z;
		mask = 0xffu << (8u * (2u - p->channel));
		da = (uint32_t)word(seed, S_ONE_DA(p->channel), index) & mask;
		db = (uint32_t)word(seed, S_ONE_DB(p->channel), index) & mask;
		if (p->kind == OC_ONE_A)
			return z ^ da;
		if (p->kind == OC_ONE_B)
			return z ^ db;
		return z ^ da ^ db;
	case OC_STEP_Z:
	case OC_STEP_A:
	case OC_STEP_B:
	case OC_STEP_C:
		if (p->set >= OC_SETS || p->trial >= OC_TRIALS)
			return z;
		/* each set is closed under XOR: (k1 * step) ^ (k2 * step) = (k1 ^ k2) * step */
		zs = step_pixel(word(seed, S_STEP_Z(p->set), index), p->set);
		if (p->kind == OC_STEP_Z)
			return zs;
		da = step_pixel(word(seed, S_STEP_DA(p->set, p->trial), index), p->set);
		db = step_pixel(word(seed, S_STEP_DB(p->set, p->trial), index), p->set);
		if (p->kind == OC_STEP_A)
			return zs ^ da;
		if (p->kind == OC_STEP_B)
			return zs ^ db;
		return zs ^ da ^ db;
	}
	return z;
}

/* The words of linux-9889 (amdgpu_dm_crc.c), each time the CRC is set for a Dolby Vision tunnel on DCE */
#define OC_POINT_WORDS "Dolby Vision tunnel, DCE: its CRC is taken "

enum oc_point oc_crc_point_line(const char *line, enum oc_point before)
{
	const char *p = strstr(line, OC_POINT_WORDS);

	if (!p)
		return before;
	p += strlen(OC_POINT_WORDS);
	if (!strncmp(p, "after the formatter", strlen("after the formatter")))
		return OC_POINT_DCE_FORMATTER;
	if (!strncmp(p, "in the CRTC", strlen("in the CRTC")))
		return OC_POINT_DCE_CRTC;
	return before;
}

const char *oc_channel_name(unsigned int channel)
{
	static const char *const names[] = {"red", "green", "blue"};

	return channel < 3 ? names[channel] : "?";
}

static bool same(const struct oc_crc *x, const struct oc_crc *y, unsigned int values)
{
	return memcmp(x->v, y->v, values * sizeof(x->v[0])) == 0;
}

/* Whether crc(Z) ^ crc(A) ^ crc(B) ^ crc(C) is 0 in every value */
static bool relation(const struct oc_crc *z, const struct oc_crc *a, const struct oc_crc *b,
		     const struct oc_crc *c, unsigned int values)
{
	unsigned int i;

	for (i = 0; i < values; i++)
		if (z->v[i] ^ a->v[i] ^ b->v[i] ^ c->v[i])
			return false;
	return true;
}

/* The values (bit i: value i) where crc(Z) ^ crc(A) ^ crc(B) ^ crc(C) is not 0 */
static uint32_t broken(const struct oc_crc *z, const struct oc_crc *a, const struct oc_crc *b,
		       const struct oc_crc *c, unsigned int values)
{
	uint32_t d = 0;
	unsigned int i;

	for (i = 0; i < values; i++)
		if (z->v[i] ^ a->v[i] ^ b->v[i] ^ c->v[i])
			d |= 1u << i;
	return d;
}

/* The values (bit i: value i) that differ between x and y */
static uint32_t differing(const struct oc_crc *x, const struct oc_crc *y, unsigned int values)
{
	uint32_t d = 0;
	unsigned int i;

	for (i = 0; i < values; i++)
		if (x->v[i] != y->v[i])
			d |= 1u << i;
	return d;
}

enum oc_hold_step oc_hold(struct oc_measure *m, unsigned int showing, const struct oc_crc *first,
			  const struct oc_crc *second, struct oc_crc *out)
{
	if (same(first, second, m->values)) {
		*out = *first;
		m->held++;
		if (showing)
			m->held_repeated++;
		return OC_HOLD_TAKEN;
	}
	if (showing + 1 < OC_SHOWINGS) {
		m->showings_changed++;
		return OC_HOLD_AGAIN;
	}
	/* changed each time it was shown: a change in time of the output, which the verdict says (OC_R_UNSTABLE); the
	 * second frame is kept, which a change that follows a flip touches least */
	*out = *second;
	m->held++;
	m->held_changes++;
	return OC_HOLD_NEVER;
}

bool oc_z_round(struct oc_measure *m, unsigned int round, unsigned int entries, unsigned int changes)
{
	m->z_rounds = round + 1;
	m->z_entries = entries;
	m->z_changes = changes;
	if (!changes || round + 1 >= OC_SHOWINGS)
		return false;
	m->z_round_changes += changes;
	return true;
}

void oc_analyse(const struct oc_measure *m, struct oc_result *r)
{
	const unsigned int n = m->values;
	bool all_measured = m->z.measured && m->z_end.measured && m->d.measured && m->e.measured &&
			    m->f.measured;
	bool constant;
	unsigned int t, c, b, s;

	memset(r, 0, sizeof(*r));
	if (n == 0 || n > OC_MAX_VALUES) {
		r->verdict = OC_NOT_JUDGED;
		r->reasons = OC_R_INCOMPLETE;
		return;
	}
	for (t = 0; t < OC_TRIALS; t++)
		all_measured = all_measured && m->a[t].measured && m->b[t].measured && m->c[t].measured;
	for (c = 0; c < 3; c++) {
		for (b = 0; b < 8; b++)
			all_measured = all_measured && m->bits[c][b][0].measured;
		all_measured = all_measured && m->one_a[c].measured && m->one_b[c].measured &&
			       m->one_c[c].measured;
	}
	if (!all_measured) {
		r->verdict = OC_NOT_JUDGED;
		r->reasons = OC_R_INCOMPLETE;
		return;
	}

	/* Stability: Z held for several frames, every picture over two frames, Z again at the end. */
	if (m->z_entries < 2 || m->z_changes || m->held_changes)
		r->reasons |= OC_R_UNSTABLE;
	if (!same(&m->z, &m->z_end, n))
		r->reasons |= OC_R_DRIFT;

	/* A CRC that never changes with the picture measures nothing. */
	constant = same(&m->z, &m->d, n) && same(&m->z, &m->e, n) && same(&m->z, &m->f, n);
	for (t = 0; t < OC_TRIALS; t++)
		constant = constant && same(&m->z, &m->a[t], n) && same(&m->z, &m->b[t], n) &&
			   same(&m->z, &m->c[t], n);
	if (constant)
		r->reasons |= OC_R_CONSTANT;

	/* Calibration: disjoint changes keep the relation through any pipe that works pixel by pixel. */
	if (!relation(&m->z, &m->d, &m->e, &m->f, n))
		r->reasons |= OC_R_CRC_NOT_LINEAR;

	/* Exactness: overlapping changes keep it only through a pipe linear over the bits. */
	for (t = 0; t < OC_TRIALS; t++)
		if (!relation(&m->z, &m->a[t], &m->b[t], &m->c[t], n)) {
			r->trials_failed++;
			r->values_broken |= broken(&m->z, &m->a[t], &m->b[t], &m->c[t], n);
		}
	if (r->trials_failed)
		r->reasons |= OC_R_TRANSFORMED;

	/* Where: one component of the input changed at a time (output-check.h). */
	for (c = 0; c < 3; c++) {
		r->channel_broken[c] = broken(&m->z, &m->one_a[c], &m->one_b[c], &m->one_c[c], n);
		if (r->channel_broken[c])
			r->reasons |= OC_R_TRANSFORMED;
	}

	/* Every bit of every component reaches the CRC (a second set of pixels, where measured, rules out a
	 * CRC that happened to be equal). */
	for (c = 0; c < 3; c++)
		for (b = 0; b < 8; b++) {
			uint32_t d = differing(&m->bits[c][b][0], &m->z, n);

			if (!d && m->bits[c][b][1].measured)
				d = differing(&m->bits[c][b][1], &m->z, n);
			if (!d)
				r->lost_bits |= 1u << (8 * c + b);
			r->changed_values[c] |= d;
		}
	if (r->lost_bits)
		r->reasons |= OC_R_BIT_LOST;

	if (r->reasons & OC_R_CONSTANT)
		r->verdict = OC_NOT_JUDGED;
	else if (r->reasons & (OC_R_UNSTABLE | OC_R_DRIFT))
		/* the same bytes gave different outputs: they are not passed through as they are */
		r->verdict = OC_NOT_EXACT;
	else if (r->reasons & OC_R_CRC_NOT_LINEAR)
		r->verdict = OC_NOT_JUDGED;
	else if (r->reasons & (OC_R_TRANSFORMED | OC_R_BIT_LOST))
		r->verdict = OC_NOT_EXACT;
	else
		r->verdict = OC_EXACT;

	/*
	 * The sets that a widening keeps linear (output-check.h): read whenever measured, and a fit only for a change
	 * that the exactness relation found and nothing else did (stable, linear CRC, every bit reaching it).
	 */
	r->steps_measured = true;
	for (s = 0; s < OC_SETS; s++) {
		r->steps_measured = r->steps_measured && m->step_z[s].measured;
		for (t = 0; t < OC_TRIALS; t++)
			r->steps_measured = r->steps_measured && m->step_a[s][t].measured &&
					    m->step_b[s][t].measured && m->step_c[s][t].measured;
	}
	if (!r->steps_measured)
		return;
	for (s = 0; s < OC_SETS; s++)
		for (t = 0; t < OC_TRIALS; t++)
			if (!relation(&m->step_z[s], &m->step_a[s][t], &m->step_b[s][t], &m->step_c[s][t], n)) {
				r->steps_failed[s]++;
				r->steps_broken[s] |= broken(&m->step_z[s], &m->step_a[s][t], &m->step_b[s][t],
							     &m->step_c[s][t], n);
			}
	if (r->verdict != OC_NOT_EXACT || r->reasons != OC_R_TRANSFORMED)
		return;
	if (r->steps_failed[OC_SET_0X55])
		r->fit = OC_FIT_VALUES;
	else if (r->steps_failed[OC_SET_0X11])
		r->fit = OC_FIT_WIDENING_10;
	else
		r->fit = OC_FIT_WIDENING_12;
}

/* ---- the function of each component (output-check.h) ---- */

static uint32_t clamp8(long x)
{
	return x < 0 ? 0 : x > 255 ? 255 : (uint32_t)x;
}

static uint32_t curve(unsigned int v, double g)
{
	return clamp8(lround(255.0 * pow(v / 255.0, g)));
}

static uint32_t srgb_to_linear(unsigned int v)
{
	const double x = v / 255.0;

	return clamp8(lround(255.0 * (x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4))));
}

static uint32_t srgb_from_linear(unsigned int v)
{
	const double x = v / 255.0;

	return clamp8(lround(255.0 * (x <= 0.0031308 ? x * 12.92 : 1.055 * pow(x, 1.0 / 2.4) - 0.055)));
}

/*
 * Each a way that a stage of a display pipe can change an 8-bit value: dropping or rounding low bits, an offset, a
 * gain (a denormalisation of 255/256, a prescale of 257/256, a scale of 256/255), a widening to 10 or 12 bits by
 * scaling and back to 8 by rounding (as a formatter that rounds instead of truncating), a range conversion, a curve;
 * and the widenings themselves, for a CRC taken at 10 or 12 bits. A widening by zeros or by repetition is linear,
 * and fits wherever the identity fits.
 */
static const char *const candidate_names[] = {
	"the identity",
	"the lowest bit dropped",
	"the two lowest bits dropped",
	"rounded to 7 bits",
	"plus 1 (at most 255)",
	"minus 1 (at least 0)",
	"times 255/256, truncated",
	"times 255/256, rounded",
	"times 256/255, rounded (at most 255)",
	"times 257/256, rounded (plus 1 from 128 up)",
	"widened to 12 bits by scaling, rounded back to 8",
	"widened to 10 bits by scaling, rounded back to 8",
	"full range to limited (16 to 235), rounded",
	"full range to limited (16 to 235), truncated",
	"limited range (16 to 235) to full, rounded",
	"a curve of 2.2",
	"a curve of 1/2.2",
	"a curve of 2.4",
	"a curve of 1/2.4",
	"the sRGB curve, to linear",
	"the sRGB curve, from linear",
	"widened to 12 bits by scaling",
	"widened to 10 bits by scaling",
};

unsigned int oc_fn_candidates(void)
{
	return sizeof(candidate_names) / sizeof(candidate_names[0]);
}

const char *oc_fn_candidate_name(unsigned int i)
{
	return i < oc_fn_candidates() ? candidate_names[i] : "?";
}

uint32_t oc_fn_candidate(unsigned int i, unsigned int v)
{
	v &= 255;
	switch (i) {
	case 0:
		return v;
	case 1:
		return v & 0xfe;
	case 2:
		return v & 0xfc;
	case 3:
		/* the nearest even value, 255 to 254 */
		return v == 255 ? 254 : ((v + 1) >> 1) << 1;
	case 4:
		return clamp8((long)v + 1);
	case 5:
		return clamp8((long)v - 1);
	case 6:
		return v * 255 / 256;
	case 7:
		return (v * 255 + 128) / 256;
	case 8:
		return clamp8((long)((v * 256 + 127) / 255));
	case 9:
		return clamp8((long)((v * 257 + 128) / 256));
	case 10:
		return clamp8((long)((((v * 4095 + 127) / 255) + 8) >> 4));
	case 11:
		return clamp8((long)((((v * 1023 + 127) / 255) + 2) >> 2));
	case 12:
		return (16 * 255 + v * 219 + 127) / 255;
	case 13:
		return 16 + v * 219 / 255;
	case 14:
		return clamp8(lround(((double)v - 16.0) * 255.0 / 219.0));
	case 15:
		return curve(v, 2.2);
	case 16:
		return curve(v, 1.0 / 2.2);
	case 17:
		return curve(v, 2.4);
	case 18:
		return curve(v, 1.0 / 2.4);
	case 19:
		return srgb_to_linear(v);
	case 20:
		return srgb_from_linear(v);
	case 21:
		return (v * 4095 + 127) / 255;
	case 22:
		return (v * 1023 + 127) / 255;
	}
	return v;
}

unsigned int oc_rank(const uint64_t *w, unsigned int n)
{
	uint64_t basis[64] = {0};
	unsigned int rank = 0, i;
	int b;

	for (i = 0; i < n; i++) {
		uint64_t x = w[i];

		for (b = 63; b >= 0 && x; b--) {
			if (!((x >> b) & 1u))
				continue;
			if (!basis[b]) {
				basis[b] = x;
				rank++;
				break;
			}
			x ^= basis[b];
		}
	}
	return rank;
}

/* The ranks of the differences from the first word of a[], of b[], and of both side by side */
static void ranks(const uint32_t *a, const uint32_t *b, unsigned int n, unsigned int *ra, unsigned int *rb,
		  unsigned int *rab)
{
	uint64_t wa[OC_FN_VALUES], wb[OC_FN_VALUES], wab[OC_FN_VALUES];
	unsigned int i;

	if (n > OC_FN_VALUES)
		n = OC_FN_VALUES;
	for (i = 0; i < n; i++) {
		wa[i] = a[i] ^ a[0];
		wb[i] = b[i] ^ b[0];
		wab[i] = wa[i] | (wb[i] << 32);
	}
	*ra = oc_rank(wa, n);
	*rb = oc_rank(wb, n);
	*rab = oc_rank(wab, n);
}

/*
 * a[v] = K ^ S g[v] for every v, with S injective on the outputs of g, exactly when every affine relation among the
 * g[v] holds among the a[v] and the other way round: when the ranks of g, of a and of both together are equal.
 */
bool oc_fn_fits(const uint32_t *g, const uint32_t *a, unsigned int n)
{
	unsigned int rg, ra, rga;

	ranks(g, a, n, &rg, &ra, &rga);
	return rg == ra && ra == rga;
}

enum oc_fn_compare oc_fn_same(const uint32_t *a, const uint32_t *b, unsigned int n)
{
	unsigned int ra, rb, rab;

	ranks(a, b, n, &ra, &rb, &rab);
	/* n words whose differences are all independent hold no relation to compare: any two such look the same */
	if (ra == rb && rb == rab)
		return ra + 1 < n ? OC_FN_SAME : OC_FN_UNDECIDED;
	if (rab > ra && rab > rb)
		return OC_FN_DIFFERENT;
	return OC_FN_UNDECIDED;
}

unsigned int oc_fn_class_value(unsigned int k)
{
	/* one in each sixteenth of the range, with low bits that differ: 0 first, 255 last, the bits of all 16 span 8 */
	static const uint8_t values[OC_FN_CLASS_VALUES] = {0x00, 0x13, 0x2e, 0x35, 0x49, 0x5c, 0x67, 0x7a,
							    0x81, 0x98, 0xa6, 0xbf, 0xc4, 0xd2, 0xeb, 0xff};

	return values[k & 15u];
}

bool oc_fn_class_crc(const struct oc_fn_measure *m, unsigned int cls, unsigned int k, unsigned int i, uint32_t *out)
{
	const struct oc_crc *lv = &m->level[oc_fn_class_value(k)], *z = &m->level[0];
	uint32_t x;
	unsigned int c;

	if (k >= OC_FN_CLASS_VALUES || i >= OC_MAX_VALUES || !z->measured)
		return false;
	if (k == 0) {
		/* the value 0 in a class is the picture of 0 everywhere */
		*out = z->v[i];
		return true;
	}
	if (cls < OC_FN_CLASSES) {
		if (!m->cls[cls][k].measured)
			return false;
		*out = m->cls[cls][k].v[i];
		return true;
	}
	if (!lv->measured)
		return false;
	/* the CRC is affine: the classes of one split, each with the value, the rest 0, add up to v on all of H */
	x = lv->v[i] ^ z->v[i];
	switch (cls) {
	case OC_FN_ODD_ODD:
		for (c = OC_FN_EVEN_EVEN; c <= OC_FN_EVEN_ODD; c++) {
			if (!m->cls[c][k].measured)
				return false;
			x ^= m->cls[c][k].v[i] ^ z->v[i];
		}
		break;
	case OC_FN_RIGHT:
	case OC_FN_BOTTOM:
		c = cls == OC_FN_RIGHT ? OC_FN_LEFT : OC_FN_TOP;
		if (!m->cls[c][k].measured)
			return false;
		x ^= m->cls[c][k].v[i] ^ z->v[i];
		break;
	default:
		return false;
	}
	*out = x ^ z->v[i];
	return true;
}

void oc_fn_analyse(const struct oc_fn_measure *m, unsigned int bits, struct oc_fn_result *r)
{
	static const unsigned int pairs[OC_FN_CMPS][2] = {
		[OC_FN_CMP_ODD_EVEN] = {OC_FN_EVEN_EVEN, OC_FN_ODD_EVEN},
		[OC_FN_CMP_EVEN_ODD] = {OC_FN_EVEN_EVEN, OC_FN_EVEN_ODD},
		[OC_FN_CMP_ODD_ODD] = {OC_FN_EVEN_EVEN, OC_FN_ODD_ODD},
		[OC_FN_CMP_LEFT_RIGHT] = {OC_FN_LEFT, OC_FN_RIGHT},
		[OC_FN_CMP_TOP_BOTTOM] = {OC_FN_TOP, OC_FN_BOTTOM},
	};
	const unsigned int n = m->values;
	unsigned int i, v, w, c, k, q;
	bool all = m->zero_end.measured;

	memset(r, 0, sizeof(*r));
	if (n == 0 || n > OC_MAX_VALUES)
		return;
	r->values = n;
	r->bits = bits;
	for (v = 0; v < OC_FN_VALUES; v++)
		all = all && m->level[v].measured;
	for (i = 0; i < n; i++) {
		struct oc_fn_value *f = &r->v[i];
		uint32_t y[OC_FN_VALUES], g[OC_FN_VALUES], a[OC_FN_CLASS_VALUES], b[OC_FN_CLASS_VALUES];
		uint64_t d[OC_FN_VALUES];

		if (!all)
			continue;
		f->drift = m->zero_end.v[i] != m->level[0].v[i];
		if (f->drift)
			continue;
		f->measured = true;
		for (v = 0; v < OC_FN_VALUES; v++) {
			y[v] = m->level[v].v[i];
			d[v] = y[v] ^ y[0];
		}
		f->rank = oc_rank(d, OC_FN_VALUES);
		f->beyond = f->rank > bits;

		/* the values that give the same CRC, and whether those are runs of neighbours */
		f->neighbours_only = true;
		for (v = 0; v < OC_FN_VALUES; v++) {
			for (w = 0; w < v && y[w] != y[v]; w++)
				;
			f->first[v] = (uint8_t)w;
			if (w == v)
				f->distinct++;
			else if (f->first[v - 1] != w)
				f->neighbours_only = false;
		}

		/* the functions that fit */
		for (c = 0; c < oc_fn_candidates() && c < OC_FN_MAX_CANDIDATES; c++) {
			for (v = 0; v < OC_FN_VALUES; v++)
				g[v] = oc_fn_candidate(c, v);
			if (oc_fn_fits(g, y, OC_FN_VALUES))
				f->fits |= 1ull << c;
		}

		/* by position */
		f->classes_measured = true;
		for (c = 0; c < OC_FN_ALL_CLASSES; c++) {
			uint64_t dc[OC_FN_CLASS_VALUES];
			bool ok = true;

			for (k = 0; k < OC_FN_CLASS_VALUES && ok; k++)
				ok = oc_fn_class_crc(m, c, k, i, &a[k]);
			if (!ok) {
				f->classes_measured = false;
				continue;
			}
			for (k = 0; k < OC_FN_CLASS_VALUES; k++)
				dc[k] = a[k] ^ a[0];
			f->class_rank[c] = oc_rank(dc, OC_FN_CLASS_VALUES);
		}
		for (q = 0; q < OC_FN_CMPS; q++) {
			bool ok = true;

			for (k = 0; k < OC_FN_CLASS_VALUES && ok; k++)
				ok = oc_fn_class_crc(m, pairs[q][0], k, i, &a[k]) &&
				     oc_fn_class_crc(m, pairs[q][1], k, i, &b[k]);
			if (!ok)
				f->compare[q] = OC_FN_NOT_MEASURED;
			else if (f->class_rank[pairs[q][0]] > bits || f->class_rank[pairs[q][1]] > bits)
				/* a class that holds more than one function (a mix of phases in a half, or of halves
				 * in a phase, or a dither by pixel) is not one function to compare */
				f->compare[q] = OC_FN_UNDECIDED;
			else
				f->compare[q] = oc_fn_same(a, b, OC_FN_CLASS_VALUES);
		}
		f->mixed = (f->compare[OC_FN_CMP_ODD_EVEN] == OC_FN_DIFFERENT ||
			    f->compare[OC_FN_CMP_EVEN_ODD] == OC_FN_DIFFERENT ||
			    f->compare[OC_FN_CMP_ODD_ODD] == OC_FN_DIFFERENT) &&
			   (f->compare[OC_FN_CMP_LEFT_RIGHT] == OC_FN_DIFFERENT ||
			    f->compare[OC_FN_CMP_TOP_BOTTOM] == OC_FN_DIFFERENT);
	}
}

const char *oc_form_name(enum oc_form form)
{
	return form == OC_FORM_LOW_LATENCY ? "Low-Latency" : form == OC_FORM_STANDARD ? "Standard" : "none";
}

enum oc_form oc_form_search(bool has_low_latency, uint64_t edid_bit, oc_pass_fn pass, void *ctx,
			    struct oc_pass passes[OC_FORMS])
{
	memset(passes, 0, sizeof(*passes) * OC_FORMS);
	passes[OC_FORM_STANDARD] = pass(ctx, OC_FORM_STANDARD);
	if (passes[OC_FORM_STANDARD].taken)
		return OC_FORM_STANDARD;
	/* no mode to try, no refusal for the display's EDID (the other form has the same checks of the tunnel, and would
	 * be refused alike), or a driver without the other form */
	if (!passes[OC_FORM_STANDARD].tried || !edid_bit || !(passes[OC_FORM_STANDARD].refused & edid_bit) ||
	    !has_low_latency)
		return OC_FORM_NONE;
	passes[OC_FORM_LOW_LATENCY] = pass(ctx, OC_FORM_LOW_LATENCY);
	return passes[OC_FORM_LOW_LATENCY].taken ? OC_FORM_LOW_LATENCY : OC_FORM_NONE;
}

/* ---- the graphics input path of the tunnel on AMD DCE (output-check.h) ---- */
const char *oc_dce_input_name(unsigned int i)
{
	static const char *const names[OC_DCE_INPUTS] = {"prescale-unity", "lut-identity", "prescale-8bit"};

	return i < OC_DCE_INPUTS ? names[i] : NULL;
}

/* A name of the log (letters, digits, '-'), up to its end, into buf; false where it does not end with stop */
static bool dce_word(const char *p, char stop, char *buf, size_t size)
{
	size_t n = strspn(p, "abcdefghijklmnopqrstuvwxyz0123456789-");

	if (!n || n >= size || p[n] != stop)
		return false;
	memcpy(buf, p, n);
	buf[n] = '\0';
	return true;
}

void oc_dce_log_line(const char *line, uint32_t crtc_id, struct oc_dce_log *log)
{
	static const char *const refused[] = {"read back NOT as the tunnel needs",
					      "stages up to the HDMI encoder NOT as the tunnel needs",
					      "its pipe could not be read back", "no memory to read its pipe back"};
	char crtc[32], held[32], asked[32];
	const char *p, *q;
	unsigned int i;

	snprintf(crtc, sizeof(crtc), "[CRTC:%u:", crtc_id);
	p = strstr(line, crtc);
	if (!p)
		return;
	p = strstr(p + strlen(crtc), "] Dolby Vision tunnel, DCE ");
	if (!p)
		return;
	p += strlen("] Dolby Vision tunnel, DCE ");
	q = strstr(p, ": ");
	if (!q)
		return;
	q += 2;
	for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++)
		if (!strncmp(q, refused[i], strlen(refused[i])))
			log->not_as_needed = true;
	if (strncmp(q, "input path ", strlen("input path ")))
		return;
	q += strlen("input path ");
	if (!dce_word(q, ' ', held, sizeof(held)))
		return;
	q += strlen(held);
	if (strncmp(q, " (asked for: ", strlen(" (asked for: ")))
		return;
	q += strlen(" (asked for: ");
	if (!dce_word(q, ',', asked, sizeof(asked)))
		return;
	/* (the last such line counts: the tunnel made again logs it again) */
	log->input_seen = true;
	memcpy(log->held, held, sizeof(held));
	memcpy(log->asked, asked, sizeof(asked));
}

bool oc_dce_log_holds(const struct oc_dce_log *log, const char *name)
{
	return name && log->input_seen && !log->not_as_needed && !strcmp(log->held, name) && !strcmp(log->asked, name);
}

int oc_dce_choose(const struct oc_dce_try *t, unsigned int n)
{
	unsigned int i;

	for (i = 0; i < n; i++)
		if (t[i].tried && t[i].set && t[i].verdict == OC_EXACT)
			return (int)i;
	return -1;
}

int oc_dce_head(const struct oc_dce_try *t, unsigned int n)
{
	int first = -1;
	unsigned int i;

	for (i = 0; i < n; i++) {
		if (!t[i].tried)
			continue;
		if (t[i].set && t[i].verdict == OC_NOT_EXACT)
			return (int)i;
		if (first < 0)
			first = (int)i;
	}
	return first;
}

/* The line of the report that starts with key, without it and without its end of line, into buf; false where none */
static bool dce_report_line(const char *report, const char *key, char *buf, size_t size)
{
	const char *p = report;
	size_t kl = strlen(key);

	while (p && *p) {
		const char *end = strchr(p, '\n');
		size_t len = end ? (size_t)(end - p) : strlen(p);

		if (len >= kl && !strncmp(p, key, kl)) {
			len -= kl;
			if (len >= size)
				return false;
			memcpy(buf, p + kl, len);
			buf[len] = '\0';
			return true;
		}
		p = end ? end + 1 : NULL;
	}
	return false;
}

/* The parameters of a "parameters:" text, but the input path, one space before each, into buf; the input path's value
 * into input ("" where it is not named) */
static void dce_params_but_input(const char *params, char *buf, size_t size, char *input, size_t isize)
{
	const char *p = params;
	size_t len = 0;

	buf[0] = '\0';
	if (input && isize)
		input[0] = '\0';
	for (;;) {
		size_t n;

		p += strspn(p, " ");
		n = strcspn(p, " ");
		if (!n)
			break;
		if (n > strlen(OC_DCE_INPUT_PARAM) && !strncmp(p, OC_DCE_INPUT_PARAM "=", strlen(OC_DCE_INPUT_PARAM) + 1)) {
			const size_t vl = n - strlen(OC_DCE_INPUT_PARAM) - 1;

			if (input && vl < isize) {
				memcpy(input, p + n - vl, vl);
				input[vl] = '\0';
			}
		} else if (len + n + 2 <= size) {
			buf[len++] = ' ';
			memcpy(buf + len, p, n);
			len += n;
			buf[len] = '\0';
		}
		p += n;
	}
}

enum oc_dce_held oc_dce_report(const char *report, const char *system, const char *cards, const char *params, char *input,
			       size_t size)
{
	char result[64], rsystem[512], card[256], rparams[2048], rest[2048], now[2048], value[64];
	const char *c;
	bool card_now = false;
	unsigned int i;

	if (size)
		input[0] = '\0';
	if (!report || !dce_report_line(report, "result: ", result, sizeof(result)) ||
	    !dce_report_line(report, "system: ", rsystem, sizeof(rsystem)) || strcmp(rsystem, system) ||
	    !dce_report_line(report, "card: ", card, sizeof(card)) || !dce_report_line(report, "parameters:", rparams,
										   sizeof(rparams)))
		return OC_DCE_HELD_NONE;
	/* the card: one of those of the driver now, by its line */
	for (c = cards; c && *c && !card_now;) {
		const char *end = strchr(c, '\n');
		size_t len = end ? (size_t)(end - c) : strlen(c);

		card_now = len == strlen(card) && !strncmp(c, card, len);
		c = end ? end + 1 : NULL;
	}
	if (!card_now)
		return OC_DCE_HELD_NONE;
	dce_params_but_input(rparams, rest, sizeof(rest), value, sizeof(value));
	dce_params_but_input(params, now, sizeof(now), NULL, 0);
	if (strcmp(rest, now))
		return OC_DCE_HELD_NONE;
	if (!strcmp(result, "exact")) {
		for (i = 0; i < OC_DCE_INPUTS; i++)
			if (!strcmp(value, oc_dce_input_name(i)) && strlen(value) < size) {
				memcpy(input, value, strlen(value) + 1);
				return OC_DCE_HELD_EXACT;
			}
		/* (exact without an input path that the kernel knows: not a measure of one) */
		return OC_DCE_HELD_NONE;
	}
	if (!strcmp(result, "not-exact"))
		return OC_DCE_HELD_MEASURED;
	if (!strcmp(result, "not-judged"))
		return OC_DCE_HELD_UNJUDGED;
	return OC_DCE_HELD_NONE;
}

/* CTA-861: the extension blocks (tag 2) of an EDID have data blocks from byte 4 to the offset of byte 2; Dolby's is a
 * vendor-specific video data block (tag 7, extended tag 1) with the OUI 00-D0-46, its last byte first */
bool oc_edid_dolby(const uint8_t *edid, size_t size)
{
	size_t block;

	if (!edid)
		return false;
	for (block = 128; block + 128 <= size; block += 128) {
		const uint8_t *const ext = edid + block;
		size_t at, end = ext[2], len;

		if (ext[0] != 0x02 || end > 127)
			continue;
		for (at = 4; at < end; at += len + 1) {
			len = ext[at] & 0x1f;
			if (at + 1 + len > end)
				break;
			if (ext[at] >> 5 == 7 && len >= 5 && ext[at + 1] == 0x01 && ext[at + 2] == 0x46 && ext[at + 3] == 0xd0 &&
			    ext[at + 4] == 0x00)
				return true;
		}
	}
	return false;
}

void oc_edid_display(const uint8_t *edid, size_t size, char *buf, size_t bsize)
{
	if (!edid || size < 128) {
		snprintf(buf, bsize, "unknown");
		return;
	}
	snprintf(buf, bsize, "%02x%02x:%02x%02x %02x%02x%02x%02x %02x%02x", edid[8], edid[9], edid[11], edid[10], edid[15],
		 edid[14], edid[13], edid[12], edid[16], edid[17]);
}

void oc_dce_key(const char *system, const char *card, const char *params, const char *display, char *key, size_t size)
{
	char rest[2048];

	dce_params_but_input(params, rest, sizeof(rest), NULL, 0);
	snprintf(key, size, "system: %s\ncard: %s\nparameters:%s\ndisplay: %s\n", system, card, rest, display);
}

void oc_dce_marker(const char *key, unsigned int n, char *marker, size_t size)
{
	snprintf(marker, size, "%stried: %u\n", key, n);
}

unsigned int oc_dce_tried(const char *marker, const char *key)
{
	const size_t len = strlen(key);
	unsigned int n;
	char end;

	if (!marker || strncmp(marker, key, len))
		return 0;
	/* (this key, and a count that cannot be read: as if it had been tried enough) */
	return sscanf(marker + len, "tried: %u%c", &n, &end) == 2 && end == '\n' && n ? n : OC_DCE_TRIES;
}

bool oc_dce_auto(enum oc_dce_held held, const char *key, const char *marker)
{
	return (held == OC_DCE_HELD_NONE || held == OC_DCE_HELD_UNJUDGED) && oc_dce_tried(marker, key) < OC_DCE_TRIES;
}
