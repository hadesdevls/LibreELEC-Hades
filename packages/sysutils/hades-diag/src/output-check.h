/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */
/*
 * The check of the output of a graphics card for Dolby Vision (hades-output-check): the test pictures and the
 * judgement of what the card's own CRC of its output made of them. No hardware here: output-check.c shows the
 * pictures and reads the CRCs; output-check-test.c tests this part on the computer that builds it.
 *
 * What is measured. A display pipe that passes the bytes of the Dolby Vision transport through unchanged is the
 * identity on the 24 bits of each pixel. The driver computes a CRC of what leaves the pipe (debugfs
 * crtc-N/crc/data); its algorithm is not documented, but a CRC is linear over GF(2): CRC(x ^ y) =
 * CRC(x) ^ CRC(y) ^ CRC(0) for pictures of one size. So, for any four pictures with Z ^ A ^ B ^ C = 0,
 *
 *     crc(P(Z)) ^ crc(P(A)) ^ crc(P(B)) ^ crc(P(C)) = 0
 *
 * whenever the pipe P is itself linear over the bits of each pixel (the identity is), whatever the CRC is.
 * A colour conversion, a curve, a range conversion, a rounding or a dither is not linear, and breaks it.
 *
 * Three measures, each on several pictures of random bytes (made again from a seed, never stored):
 * - stability: the same picture held for several frames gives the same CRC each frame (temporal dither or any
 *   change from one frame to the next breaks it);
 * - calibration: A and B differ from Z on two disjoint sets of pixels. For any pipe that works on each pixel
 *   by itself (also one that changes the bytes) the four outputs keep the relation exactly, so it tests the
 *   CRC, not the pipe: where it fails, the CRC of the driver is not a CRC over the bits of the picture (or the
 *   pipe mixes neighbouring pixels), and the check cannot judge the pipe;
 * - exactness: A and B differ from Z on the same pixels, in random bits: the relation holds only if the pipe
 *   is linear over the bits; and each of the 24 bits of a pixel, changed alone in half of the pixels, must
 *   change the CRC, so that no bit is dropped (dropping a bit, as a truncation does, is linear).
 *
 * Where it breaks: a driver that gives one value per component (amdgpu: red, green, blue) lets the relation be
 * looked at value by value. The exactness pictures change all three components, so a value that breaks says
 * that its component of the output is not linear, not from which input. Three more trials change one
 * component of the input at a time: through a pipe that keeps the components apart (a curve, a range, a
 * rounding of each), only the value of that component breaks; one that mixes them (a colour conversion)
 * breaks the values of the others too. The report says both, by the names of the components whose bits
 * change each value (measured, not assumed).
 *
 * What it cannot tell: a pipe that swaps bits or always inverts some (linear and keeping every bit) looks
 * exact to it; no display pipe is known to do that. It measures the pipe up to where the driver takes its CRC,
 * not the HDMI encoder, the cable or the display. amdgpu takes it in the output timing generator. On DCN
 * that generator follows the formatter (the OPP): amdgpu_dm_crc.c offers the source "crtc dither" beside "crtc",
 * and turns the dither of a stream off for "crtc" so that its CRC repeats (a Dolby Vision tunnel keeps its
 * truncation there whatever the source). On DCE (Radeon RX 400, RX 500 and Vega) the order is the other way
 * round: the CRC is taken in the CRTC (dce110_get_crc(): CRTC_CRC0_DATA_RG and _B), and the formatter takes its
 * pixels from a CRTC after it (FMT_CONTROL.FMT_SRC_SELECT). There the CRC sees each component at the width of
 * the pipe (12 bits: the formatter's dynamic expansion is "8 to 12" and "10 to 12", the line buffer's dynamic
 * depth 36 bpp), before the formatter brings it back to the 8 bits that leave the card; nothing that the
 * formatter does is measured. i915 and xe take it at the end of the pipe.
 *
 * Since LibreELEC Hades 1.2.3 (linux-9889, issue #20) the kernel takes the CRC of a Dolby Vision tunnel on DCE 11.2
 * and 12 from the formatter itself (FMT_CRC_CNTL and its signatures): after its truncation, dither, clamp and
 * subsampling, the last stage that can change a component before the HDMI encoder, on the 8 bits that leave. Its
 * log says where it took it each time the CRC is set for a tunnel (oc_crc_point_line()); the report says it, and
 * the widening below no longer applies there: a change found after the formatter is a change of the bytes that go
 * to the encoder. amdgpu.dvbridge_dce_crc=0 takes it in the CRTC again, as up to 1.2.2.
 *
 * Widening (issue #20, an RX 550 whose CRC broke the relation in each component alone). A pipe that carries
 * each 8-bit component at 12 bits widens it: by appending zeros (linear), by repeating its high bits (linear),
 * or by scaling it, v * 4095 / 255 rounded (not linear: the bits added depend on the value by arithmetic).
 * Where the CRC is taken on the 12 bits, a scaled widening breaks the exactness relation although the 8 bits
 * that the formatter keeps are those that went in. Two more sets of pictures tell that apart. Their components
 * take only the values k * 0x11 (16 values) or k * 0x55 (4 values), and each set is closed under XOR, so the
 * relation is measured on it as on the random bytes. On k * 0x11 every widening to 12 bits is linear (scaled,
 * 0x11 * k * 4095 / 255 = 0x111 * k exactly: the nibble k three times), on k * 0x55 every widening to 10 or 12
 * bits is (0x55 * k * 1023 / 255 = 0x155 * k). A curve, a gain or a rounding of the 8 bits breaks them in
 * general (a gamma of 2.2, an sRGB curve, a gain of 255/256: both; a range of 16 to 235 is linear on k * 0x55
 * and breaks k * 0x11). What the report says from them is a fit, not a proof: a curve that happened to be
 * linear on both sets would look like a widening.
 *
 * The function of each component (issue #20). Where the check finds the output not exact, and the CRC behaved
 * as one (stable, the calibration held), it goes on to measure what the pipe does to each value of a component.
 * 256 more pictures: picture v has the value v in all three components on the pixels of one random half H (the
 * half of the calibration) and 0 on the others. For a pipe that works pixel by pixel, the same at every pixel,
 * and an affine CRC,
 *
 *     crc(v) = K ^ S f(v)    (S: the sum of what each pixel of H adds to the CRC; K: the rest of the picture)
 *
 * for each value of the CRC, f being what the pipe makes of v in the components that change that value. A CRC
 * cannot be inverted without knowing it, and it is not documented: S is unknown, so f is known only up to an
 * invertible affine map of its bits (any such map, put in S, gives the same CRCs). What the 256 CRCs do tell,
 * whatever S is:
 * - which values of the input give the same output (the same CRC: a pipe that merges values, as a truncation
 *   or a range does; a CRC that could not tell two outputs apart would look the same, and is not expected:
 *   each bit of a pixel changes it);
 * - the affine rank of the outputs (at most 8 for 8 bits; more says that more bits change at the point of the
 *   CRC, as at the 12 bits of DCE's CRTC, or that the function is not the same at every pixel of H);
 * - for each function of a list (the identity, truncations, roundings, gains, ranges, curves, widenings, each
 *   a way that a stage of a display pipe can change a value), whether the 256 CRCs fit it: whether some S
 *   and K, the same for all 256 values, give exactly them (oc_fn_fits(); a fit, not a proof: two functions
 *   that differ by an affine map of their bits fit the same CRCs).
 * Every CRC is in the table of the report (function.txt), so that any other function can be tried later.
 *
 * And by position: 16 values (oc_fn_class_value(): one in each sixteenth of the range, 0 and 255 among them, whose
 * bits span all 8, so that no function of 8 bits carries more of them than the identity) on five classes of the
 * pixels of H, the
 * others 0: the pixels whose column and line are even and even, odd and even, even and odd, and the left and
 * the top half of the picture. With the picture of 0 everywhere (z) and picture v, the CRC of the remaining
 * class of each split is known without showing it (the CRC is affine: odd and odd = v ^ the other three ^ z,
 * the right half = v ^ the left ^ z). Two classes do the same to the values if their CRCs are the same function
 * of v up to an affine map (oc_fn_same()): a dither by position, or a stage that differs between parts of the
 * picture, makes them differ. Where one class gives fewer independent CRCs than the other and is a map of it,
 * it is not decided: a class that merges values, or a sum over its pixels that cannot tell two outputs apart
 * (for a CRC of 16 bits, about 1 in 250), look alike. Each half of the picture holds every phase, and each phase
 * both halves: where both splits show a difference, a function that changes with one of them shows as a mix in
 * the other, and the report says that which one changes is not decided (oc_fn_value.mixed). 332 pictures in all,
 * about a minute at 24 Hz.
 */
#ifndef HADES_OUTPUT_CHECK_H
#define HADES_OUTPUT_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* As DRM_MAX_CRC_NR: the most values that one CRC entry of debugfs carries */
#define OC_MAX_VALUES 10
/* Pairs of pictures that differ from Z on the same pixels */
#define OC_TRIALS 2

enum oc_kind {
	OC_Z,		/* the base picture: random bytes */
	OC_A,		/* Z ^ dA(trial) */
	OC_B,		/* Z ^ dB(trial) */
	OC_C,		/* Z ^ dA(trial) ^ dB(trial) */
	OC_D,		/* Z ^ dD: random bits on the pixels of one half (a random set) */
	OC_E,		/* Z ^ dE: random bits on the pixels of the other half */
	OC_F,		/* Z ^ dD ^ dE */
	OC_BIT,		/* Z with one bit of one component changed in a random half of the pixels */
	OC_ONE_A,	/* Z ^ dA1(channel): random bits of one component only, on every pixel */
	OC_ONE_B,	/* Z ^ dB1(channel) */
	OC_ONE_C,	/* Z ^ dA1(channel) ^ dB1(channel) */
	/* the sets of values that a widening keeps linear (the comment at the top): */
	OC_STEP_Z,	/* Zs(set): each component a random value of the set */
	OC_STEP_A,	/* Zs ^ dAs(set, trial), dAs a random value of the set in each component */
	OC_STEP_B,	/* Zs ^ dBs(set, trial) */
	OC_STEP_C,	/* Zs ^ dAs(set, trial) ^ dBs(set, trial) */
	/* the function of each component (the comment at the top): */
	OC_FN_LEVEL,	/* (value, value, value) on the pixels of the half H, 0 elsewhere */
	OC_FN_CLASS,	/* (value, value, value) on the pixels of H in class cls, 0 elsewhere */
};

/* The sets of OC_STEP_*: the values k * 0x11 (k 0 .. 15) and k * 0x55 (k 0 .. 3) of each component */
#define OC_SETS 2
#define OC_SET_0X11 0u
#define OC_SET_0X55 1u

/* The function of each component: the values of OC_FN_LEVEL, and the classes of pixels of OC_FN_CLASS, each shown
 * with the values oc_fn_class_value(k) for k 1 .. 15 (k 0 is value 0: the picture of 0 everywhere, OC_FN_LEVEL 0) */
#define OC_FN_VALUES 256u
#define OC_FN_CLASS_VALUES 16u
unsigned int oc_fn_class_value(unsigned int k);
enum oc_fn_class {
	OC_FN_EVEN_EVEN,	/* column even, line even */
	OC_FN_ODD_EVEN,		/* column odd, line even */
	OC_FN_EVEN_ODD,		/* column even, line odd */
	OC_FN_LEFT,		/* the left half of the picture */
	OC_FN_TOP,		/* the top half */
	OC_FN_CLASSES		/* those shown */
};
/* the classes whose CRCs are known from the others (the comment at the top) */
enum oc_fn_derived {
	OC_FN_ODD_ODD = OC_FN_CLASSES,	/* column odd, line odd */
	OC_FN_RIGHT,
	OC_FN_BOTTOM,
	OC_FN_ALL_CLASSES
};

struct oc_picture {
	enum oc_kind kind;
	unsigned int trial;	/* OC_A, OC_B, OC_C, OC_STEP_A to _C: 0 .. OC_TRIALS - 1 */
	unsigned int channel;	/* OC_BIT, OC_ONE_*: 0 red, 1 green, 2 blue */
	unsigned int bit;	/* OC_BIT: 0 (least significant) .. 7 */
	unsigned int variant;	/* OC_BIT: 0, or 1 for a second set of pixels */
	unsigned int set;	/* OC_STEP_*: OC_SET_0X11 or OC_SET_0X55 */
	unsigned int value;	/* OC_FN_*: 0 .. 255 */
	unsigned int cls;	/* OC_FN_CLASS: enum oc_fn_class */
	uint32_t width, height;	/* OC_FN_CLASS: the size of the picture */
};

/* Whether pixel index (y * width + x) is in the half H of the calibration (OC_D, OC_FN_*) */
bool oc_in_half(uint64_t seed, uint32_t index);
/* Line y of an OC_FN_* picture as oc_pixel() makes it, with 0xff in the top byte (XRGB8888), from the line of H
 * (half: one byte a pixel, 1 in H) without a hash a pixel */
void oc_fn_row(const struct oc_picture *p, const uint8_t *half, uint32_t y, uint32_t *row);

/* The colour of pixel index (y * width + x) of a picture: 0x00RRGGBB. */
uint32_t oc_pixel(const struct oc_picture *picture, uint64_t seed, uint32_t index);

/* What the card's CRC said of one picture: its values (as many as the driver gives). */
struct oc_crc {
	bool measured;
	uint32_t v[OC_MAX_VALUES];
};

struct oc_measure {
	unsigned int values;		/* values in each CRC entry (1 .. OC_MAX_VALUES) */
	struct oc_crc z;		/* Z, first */
	unsigned int z_entries;		/* entries read while Z was held */
	unsigned int z_changes;		/* of them, those unlike the one before */
	struct oc_crc z_end;		/* Z shown again at the end */
	struct oc_crc a[OC_TRIALS], b[OC_TRIALS], c[OC_TRIALS];
	struct oc_crc d, e, f;
	struct oc_crc bits[3][8][2];
	struct oc_crc one_a[3], one_b[3], one_c[3];	/* one component of the input changed */
	/* the sets that a widening keeps linear (OC_STEP_*); a measure without them is judged as before */
	struct oc_crc step_z[OC_SETS], step_a[OC_SETS][OC_TRIALS], step_b[OC_SETS][OC_TRIALS],
		step_c[OC_SETS][OC_TRIALS];
	unsigned int held;		/* pictures held for two frames, each compared with itself */
	unsigned int held_changes;	/* of them, those whose two frames gave two CRCs each time they were shown
					   (OC_SHOWINGS times: oc_hold()) */
	/* the stability measured again (oc_hold(), oc_z_round()): what a disturbed measure left, judged by its repeat */
	unsigned int showings_changed;	/* showings of a picture whose two frames gave two CRCs, then shown again */
	unsigned int held_repeated;	/* pictures that held when shown again, after one or more such showings */
	unsigned int z_rounds;		/* rounds of entries read while Z was held (1: the first held) */
	unsigned int z_round_changes;	/* changes in the rounds of Z read again before the one that counts */
};

/*
 * The stability, measured again before it may say "not-exact" (LibreELEC Hades 1.3.1, issues #271 and #273). A card
 * whose pipe changes the output in time (a dither in time, a filter over frames) does so on every showing of every
 * picture, and on Z held while nothing is flipped. A measure that was disturbed does so now and then: on the Radeon of a
 * Ryzen 5 6600H (DCN), 3 held pictures of 57 gave two CRCs, Z held for 6 entries gave one, and the relation of red
 * alone broke in the value of red only, while the two relations of all three components (the same red bits among
 * them), the calibration and both sets of a widening held: what the CRC of the picture shown before (one of red alone,
 * which differs from it in red only) taken for the first frame of a flip gives, and no pipe that changes red does. So
 * a picture whose two frames differ is shown again,
 * after another picture (so that a change of picture comes before it, as before the first showing), up to OC_SHOWINGS
 * times in all, and its CRC is that of the first showing whose two frames agree; only a picture that never holds counts
 * as unstable (held_changes). Z is read again the same way, a round of entries at a time.
 */
#define OC_SHOWINGS 4
enum oc_hold_step {
	OC_HOLD_TAKEN,	/* the two frames agree: out is the CRC of the picture */
	OC_HOLD_AGAIN,	/* they differ: show the picture again (showing + 1) */
	OC_HOLD_NEVER,	/* they differed on each of the OC_SHOWINGS showings: out is the second frame of the last one */
};
enum oc_hold_step oc_hold(struct oc_measure *m, unsigned int showing, const struct oc_crc *first,
			  const struct oc_crc *second, struct oc_crc *out);
/* A round of Z held (round 0 the first): its entries and the changes among them; true where another round is read.
 * z_entries and z_changes are those of the last round read. */
bool oc_z_round(struct oc_measure *m, unsigned int round, unsigned int entries, unsigned int changes);

enum oc_verdict {
	OC_EXACT,		/* the pipe passes the bytes unchanged, as far as a CRC can tell */
	OC_NOT_EXACT,		/* it changes them */
	OC_NOT_JUDGED,		/* the measure cannot tell */
};

/* Why (enum oc_verdict): bits of oc_result.reasons */
#define OC_R_UNSTABLE		(1u << 0)	/* one picture gave different CRCs on different frames */
#define OC_R_DRIFT		(1u << 1)	/* Z at the end gave another CRC than at the start */
#define OC_R_CRC_NOT_LINEAR	(1u << 2)	/* the calibration failed */
#define OC_R_TRANSFORMED	(1u << 3)	/* the exactness relation failed */
#define OC_R_BIT_LOST		(1u << 4)	/* a bit of a component did not change the CRC */
#define OC_R_CONSTANT		(1u << 5)	/* the CRC did not change with the picture */
#define OC_R_INCOMPLETE		(1u << 6)	/* a picture was not measured */

struct oc_result {
	enum oc_verdict verdict;
	unsigned int reasons;
	uint32_t lost_bits;		/* bit 8 * channel + bit: a bit that did not change the CRC */
	unsigned int trials_failed;	/* of the OC_TRIALS exactness relations */
	/* for each component, the CRC values (bit i: value i) that its bits changed */
	uint32_t changed_values[3];
	/* the values (bit i: value i) where the relation of an exactness trial broke */
	uint32_t values_broken;
	/* for each component of the input changed alone, the values where its relation broke */
	uint32_t channel_broken[3];
	/*
	 * The sets that a widening keeps linear (OC_STEP_*): measured, and for each set the trials whose relation
	 * broke and the values where it did. They never change the verdict or the reasons: they only say what
	 * a change that the exactness relation found fits (fit).
	 */
	bool steps_measured;
	unsigned int steps_failed[OC_SETS];
	uint32_t steps_broken[OC_SETS];
	enum oc_fit {
		OC_FIT_NONE,		/* no change found by the exactness relation alone, or the sets not measured */
		OC_FIT_WIDENING_12,	/* both sets hold: a widening of each component to 12 bits */
		OC_FIT_WIDENING_10,	/* k * 0x55 holds, k * 0x11 breaks: a widening to 10 bits, or a range */
		OC_FIT_VALUES,		/* k * 0x55 breaks: the 8 bits of a component change (a curve, a gain) */
	} fit;
};

void oc_analyse(const struct oc_measure *m, struct oc_result *r);

/*
 * Where amdgpu took the CRC of a Dolby Vision tunnel on DCE (linux-9889): one record of the kernel log read, what it
 * says of that, or before when it says nothing of it. The last such record of the log counts.
 */
enum oc_point {
	OC_POINT_UNKNOWN,	/* the log says nothing: DCN, Intel, or a kernel before 1.2.3 */
	OC_POINT_DCE_CRTC,	/* in the CRTC, before the formatter (amdgpu.dvbridge_dce_crc=0) */
	OC_POINT_DCE_FORMATTER,	/* the formatter's own CRC, after it and before the HDMI encoder */
};

enum oc_point oc_crc_point_line(const char *line, enum oc_point before);

/* The names of the components, for the report */
const char *oc_channel_name(unsigned int channel);

/* ---- the function of each component (the comment at the top) ---- */
struct oc_fn_measure {
	unsigned int values;					/* values in each CRC entry */
	struct oc_crc level[OC_FN_VALUES];			/* OC_FN_LEVEL of each value */
	struct oc_crc cls[OC_FN_CLASSES][OC_FN_CLASS_VALUES];	/* OC_FN_CLASS of oc_fn_class_value(k) (k 0: unused) */
	struct oc_crc zero_end;					/* OC_FN_LEVEL 0 again, after the 256 values */
};

/* The functions that the CRCs are tried against: how many, the name of each, and what it makes of a value (at most
 * 16 bits) */
#define OC_FN_MAX_CANDIDATES 64u
unsigned int oc_fn_candidates(void);
const char *oc_fn_candidate_name(unsigned int i);
uint32_t oc_fn_candidate(unsigned int i, unsigned int v);

/* Two classes of pixels compared (oc_fn_same()) */
enum oc_fn_compare {
	OC_FN_NOT_MEASURED,
	OC_FN_SAME,		/* the same function of the value, up to an affine map of its bits */
	OC_FN_DIFFERENT,	/* not the same */
	OC_FN_UNDECIDED,	/* one gives fewer independent CRCs than the other, and is a map of it (the CRC may not
				   tell every output apart on one of them), or every CRC of both is independent of the
				   others, so that no relation can be compared (a class that mixes many functions) */
};
/* The comparisons: each phase with even-even, the right half with the left, the bottom with the top */
enum oc_fn_comparison {
	OC_FN_CMP_ODD_EVEN,
	OC_FN_CMP_EVEN_ODD,
	OC_FN_CMP_ODD_ODD,
	OC_FN_CMP_LEFT_RIGHT,
	OC_FN_CMP_TOP_BOTTOM,
	OC_FN_CMPS
};

struct oc_fn_value {
	bool measured;				/* the 256 values, and 0 at the end like 0 at the start */
	bool drift;				/* 0 at the end gave another CRC than 0 at the start: nothing is judged */
	unsigned int distinct;			/* different CRCs among the 256 */
	unsigned int rank;			/* affine rank of the 256 CRCs */
	bool beyond;				/* above the bits given: not one function of the value at every pixel */
	bool neighbours_only;			/* values that share a CRC are runs of neighbouring values */
	uint8_t first[OC_FN_VALUES];		/* for each value, the smallest value with the same CRC */
	uint64_t fits;				/* bit i: candidate i fits */
	bool classes_measured;
	enum oc_fn_compare compare[OC_FN_CMPS];
	bool mixed;				/* the phases and the halves both show a difference */
	unsigned int class_rank[OC_FN_ALL_CLASSES];	/* affine rank of the 16 CRCs of each class */
};

struct oc_fn_result {
	unsigned int values;
	unsigned int bits;		/* the bits of a component at the point of the CRC, as given */
	struct oc_fn_value v[OC_MAX_VALUES];
};

/*
 * bits: how many bits of a component the CRC sees (8 after a formatter, 12 in DCE's CRTC). A rank above it says that
 * the outputs are not one function of the value (oc_fn_value.beyond), and a class whose 16 CRCs have a rank above it
 * holds more than one function: it is compared with no other (OC_FN_UNDECIDED).
 */
void oc_fn_analyse(const struct oc_fn_measure *m, unsigned int bits, struct oc_fn_result *r);

/* The CRC of class cls (enum oc_fn_class or oc_fn_derived) for oc_fn_class_value(k), value i of the entry, measured or known
 * from the others; false where a picture it needs was not measured */
bool oc_fn_class_crc(const struct oc_fn_measure *m, unsigned int cls, unsigned int k, unsigned int i, uint32_t *out);

/* The rank over GF(2) of n words (also for the tests) */
unsigned int oc_rank(const uint64_t *w, unsigned int n);
/* Whether the n words a[] are an affine image of the n words g[] and the other way round (the fit of oc_fn_value) */
bool oc_fn_fits(const uint32_t *g, const uint32_t *a, unsigned int n);
/* Two families of n words compared as two classes are (enum oc_fn_compare) */
enum oc_fn_compare oc_fn_same(const uint32_t *a, const uint32_t *b, unsigned int n);

/*
 * The form of the Dolby Vision tunnel in which the output is measured. Standard (DVBRIDGE_DV_STANDARD_LAB alone), and
 * Low-Latency (DVBRIDGE_DV_LOW_LATENCY_LAB with it) for a display that offers Dolby Vision Low-Latency only: an LG TV
 * in its game mode, a device between the card and the display that offers that form alone. The scanout and every
 * check of the tunnel are the same in both (linux-9949 for amdgpu, linux-9950 for i915 and xe): only the InfoFrames
 * and the rule for the display differ, so what is measured is the same.
 */
enum oc_form { OC_FORM_NONE = -1, OC_FORM_STANDARD = 0, OC_FORM_LOW_LATENCY = 1 };
#define OC_FORMS 2
const char *oc_form_name(enum oc_form form);
/* What a pass over the modes in one form found: a mode taken, the modes tried, the bits of DVBRIDGE_REFUSED of
 * its refusals */
struct oc_pass {
	bool taken;
	unsigned int tried;
	uint64_t refused;
};
typedef struct oc_pass (*oc_pass_fn)(void *ctx, enum oc_form form);
/* The form in which the check measures: the Standard form; where the driver took it in no mode, refused it for the
 * display's EDID (edid_bit among the bits of its refusals) and has the Low-Latency form, that form. Returns the form
 * taken, or OC_FORM_NONE; passes[] has what each pass found (a form that was not tried: all zero). */
enum oc_form oc_form_search(bool has_low_latency, uint64_t edid_bit, oc_pass_fn pass, void *ctx,
			    struct oc_pass passes[OC_FORMS]);

/*
 * The graphics input path of the Dolby Vision tunnel on AMD DCE 11.2 and 12 (Radeon RX 400, RX 500 and Vega; linux-9281,
 * issue #20). Its pipe has two blocks on its input, the prescale and the input gamma LUT, and the kernel knows three ways
 * to set them so that each byte goes through as it is (the comment of dce_ipp_set_byte_passthrough()); which one does on
 * a card is measured, not assumed: amdgpu.dvbridge_dce_input is "none" until a check of the output chooses one, and the
 * kernel refuses the tunnel there while it is (Dolby Vision plays converted to HDR10). The check tries them in the order
 * of oc_dce_input_name(), each with the tunnel made again, and keeps the first that the kernel set as asked (its log says
 * which it set: oc_dce_log_line()) and that measures exact (oc_dce_choose()); otherwise none. The start of the system
 * writes that one again while the report of the check holds for the running kernel, the card and the other parameters of
 * the driver (oc_dce_report()).
 *
 * Where no report holds, the start makes the check by itself (oc_dce_auto()): on a new system and after each update, which
 * brings another kernel. Only with a display that takes Dolby Vision (oc_edid_dolby()): nobody else is shown test pictures,
 * or waits for them. It takes about twenty seconds where the first path is exact. One that does not end (the power went,
 * the display could not be taken), or that could not judge, is made once more at the next start and then no more for that
 * kernel, card, parameters and display: the start keeps the count, before it takes the display, in a file of its own (the
 * marker). Until a check measures a path exact, Dolby Vision plays converted to HDR10.
 */
#define OC_DCE_INPUTS 3u
#define OC_DCE_INPUT_PARAM "amdgpu.dvbridge_dce_input"
/* "prescale-unity", "lut-identity", "prescale-8bit" (as amdgpu names them); NULL beyond */
const char *oc_dce_input_name(unsigned int i);

/* What the kernel log said of the tunnel of one CRTC since its change of mode (linux-9281, linux-9280) */
struct oc_dce_log {
	bool input_seen;	/* "[CRTC:<id>:...] Dolby Vision tunnel, DCE <v>: input path <held> (asked for: <asked>, ..." */
	char held[32], asked[32];
	bool not_as_needed;	/* its pipe read back not as the tunnel needs, or not read back: the kernel refuses this
				   tunnel, and every other one until the driver is loaded again where its output had been
				   set up whole (linux-9907) */
};
/* One record of the kernel log (as /dev/kmsg gives it) into log, where it is one of those of CRTC crtc_id */
void oc_dce_log_line(const char *line, uint32_t crtc_id, struct oc_dce_log *log);
/* Whether the log says that the pipe holds input path name, as asked, and read back as the tunnel needs */
bool oc_dce_log_holds(const struct oc_dce_log *log, const char *name);

/* One input path tried: whether the kernel set it (oc_dce_log_holds()), and the verdict of its measure */
struct oc_dce_try {
	bool tried;
	bool set;
	enum oc_verdict verdict;
};
/* The input path that the check keeps: the first tried that the kernel set and that measured exact; -1 where none did */
int oc_dce_choose(const struct oc_dce_try *t, unsigned int n);
/* Where none is kept, the try whose result the report gives: the first that measured not-exact, else the first tried;
 * -1 where none was tried */
int oc_dce_head(const struct oc_dce_try *t, unsigned int n);

/* What a report of the check (its text) holds for the card as it is now */
enum oc_dce_held {
	OC_DCE_HELD_NONE,	/* nothing: no measure, or one with another kernel, card or parameter of the driver */
	OC_DCE_HELD_EXACT,	/* "result: exact", with the input path that it measured exact */
	OC_DCE_HELD_MEASURED,	/* a measure, not-exact, that kept no input path */
	OC_DCE_HELD_UNJUDGED,	/* a measure that could not judge (not-judged), and kept none */
};
/*
 * system: the text of the line "system: " as the check writes it now; cards: the text of the line "card: " of each card of
 * the driver now, one a line; params: the text after "parameters:" as the check writes it now. The report holds where its
 * kernel is this one, its card one of these and each of its parameters, but OC_DCE_INPUT_PARAM, as now (in the same
 * order); the input path that an exact one measured goes to input.
 */
enum oc_dce_held oc_dce_report(const char *report, const char *system, const char *cards, const char *params, char *input,
			       size_t size);
/* Whether a display says in its EDID that it takes Dolby Vision (its Dolby vendor-specific video data block) */
bool oc_edid_dolby(const uint8_t *edid, size_t size);
/* The display that an EDID is of: its maker, product, serial number and date ("1e6d:5b77 01010101 0122"), "unknown" where
 * it is none. The rest of an EDID can change with a receiver in between, or with a setting of the display */
void oc_edid_display(const uint8_t *edid, size_t size, char *buf, size_t bsize);

/* How many times the start tries the check by itself for one key */
#define OC_DCE_TRIES 2u
/* What a check made by itself at the start is made for: the kernel, the card, the parameters but the input path, and the
 * display (oc_edid_display()) */
void oc_dce_key(const char *system, const char *card, const char *params, const char *display, char *key, size_t size);
/* The marker of the n-th time that the start tries it for key */
void oc_dce_marker(const char *key, unsigned int n, char *marker, size_t size);
/* How many times the marker says that the start tried it for key; 0 for another key, or no marker (NULL, "") */
unsigned int oc_dce_tried(const char *marker, const char *key);
/* Whether the start makes the check by itself: no measure that says something holds for the card, and it was tried less
 * than OC_DCE_TRIES times for key */
bool oc_dce_auto(enum oc_dce_held held, const char *key, const char *marker);

#endif
