/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * mp4_first: MP4 films whose first one or two pictures have lost their composition offset (ffmpeg-9999-08), made here
 * in memory. Each film is written whole and then again with those offsets at 0, and read both times:
 *  - the whole one comes out with the times that were written, and nothing is said of it;
 *  - the other one comes out as the whole one, packet by packet: times and flags.
 * The films: pictures in pyramids of 2 to 16, with the first group closed early or not at all; the time scale of the
 * pictures, and scales where their length is rounded, to one side or to the other; some that last longer than others;
 * with an edit list that begins at the first picture, and without one; offsets that are counted from the first picture,
 * where some are negative and only the second one is missed.
 * Where the others do not say where the two go, the film comes out as it was written: see odd().
 */
#include <libavformat/avformat.h>

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

enum { MOST = 400, SIZE = 24 };

typedef struct Film {
	int n;
	int scale, num, den; /* a picture lasts num / den of the time scale */
	int uneven; /* and one of each five, so many more of that */
	int dts[MOST + 1], offset[MOST], key[MOST];
	int edit; /* where the edit list begins, -1 without one */
	const char *tag;
} Film;

typedef struct Packet {
	int64_t pts, dts;
	int flags;
} Packet;

typedef struct Bytes {
	uint8_t at[65536];
	int size;
	int64_t where;
} Bytes;

static int checks, failed, said;
static char scene[240];

/* One line for each film that is read wrong, with the first thing that is. */
static void check(int ok, const char *what, int at, int64_t got, int64_t want)
{
	static char told[sizeof(scene)];
	++checks;
	if (ok)
		return;
	++failed;
	if (!strcmp(told, scene))
		return;
	strcpy(told, scene);
	printf("FAIL: %s: %s (%d): %" PRId64 ", not %" PRId64 "\n", scene, what, at, got, want);
}

static void hear(void *from, int level, const char *format, va_list args)
{
	(void)from, (void)args;
	if (level <= AV_LOG_WARNING && strstr(format, "composition offsets are missing"))
		++said;
}

/* the file */

static void put(Bytes *b, uint32_t value)
{
	for (int i = 24; i >= 0; i -= 8)
		b->at[b->size++] = value >> i;
}

static int box(Bytes *b, const char *name)
{
	const int at = b->size;
	put(b, 0);
	memcpy(b->at + b->size, name, 4);
	b->size += 4;
	return at;
}

static void end(Bytes *b, int at)
{
	const uint32_t size = b->size - at;
	for (int i = 0; i < 4; i++)
		b->at[at + i] = size >> (24 - 8 * i);
}

static void zeros(Bytes *b, int words)
{
	while (words--)
		put(b, 0);
}

static void write_film(Bytes *b, const Film *film)
{
	int moov, trak, mdia, minf, stbl, in, entry, keys = 0;

	b->size = b->where = 0;
	in = box(b, "ftyp"), put(b, MKBETAG('i', 's', 'o', 'm')), put(b, 0), end(b, in);
	in = box(b, "mdat");
	for (int i = 0; i < film->n; i++) {
		put(b, SIZE - 4), put(b, 0x02010000 | i);
		zeros(b, SIZE / 4 - 2);
	}
	end(b, in);
	moov = box(b, "moov");
	in = box(b, "mvhd"), zeros(b, 3), put(b, film->scale), put(b, film->dts[film->n]), zeros(b, 20), end(b, in);
	trak = box(b, "trak");
	in = box(b, "tkhd"), put(b, 7), zeros(b, 2), put(b, 1), zeros(b, 15), put(b, 1920 << 16), put(b, 1080 << 16), end(b, in);
	if (film->edit >= 0) {
		const int edts = box(b, "edts");
		in = box(b, "elst"), put(b, 0), put(b, 1), put(b, film->dts[film->n]), put(b, film->edit), put(b, 1 << 16);
		end(b, in), end(b, edts);
	}
	mdia = box(b, "mdia");
	in = box(b, "mdhd"), zeros(b, 3), put(b, film->scale), put(b, film->dts[film->n]), put(b, 0), end(b, in);
	in = box(b, "hdlr"), zeros(b, 2), put(b, MKBETAG('v', 'i', 'd', 'e')), zeros(b, 4), end(b, in);
	minf = box(b, "minf");
	stbl = box(b, "stbl");
	in = box(b, "stsd"), put(b, 0), put(b, 1);
	entry = box(b, film->tag), put(b, 0), put(b, 1), zeros(b, 4), put(b, 1920 << 16 | 1080), zeros(b, 12), put(b, 0x18ffff);
	end(b, entry), end(b, in);
	in = box(b, "stts"), put(b, 0), put(b, film->n);
	for (int i = 0; i < film->n; i++)
		put(b, 1), put(b, film->dts[i + 1] - film->dts[i]);
	end(b, in);
	in = box(b, "ctts"), put(b, 1 << 24), put(b, film->n);
	for (int i = 0; i < film->n; i++)
		put(b, 1), put(b, film->offset[i]);
	end(b, in);
	for (int i = 0; i < film->n; i++)
		keys += film->key[i];
	in = box(b, "stss"), put(b, 0), put(b, keys);
	for (int i = 0; i < film->n; i++)
		if (film->key[i])
			put(b, i + 1);
	end(b, in);
	in = box(b, "stsz"), put(b, 0), put(b, SIZE), put(b, film->n), end(b, in);
	in = box(b, "stsc"), put(b, 0), put(b, 1), put(b, 1), put(b, film->n), put(b, 1), end(b, in);
	in = box(b, "stco"), put(b, 0), put(b, 1), put(b, 24), end(b, in);
	end(b, stbl), end(b, minf), end(b, mdia), end(b, trak), end(b, moov);
}

static int give(void *of, uint8_t *to, int size)
{
	Bytes *b = of;
	size = FFMIN(size, b->size - b->where);
	if (size <= 0)
		return AVERROR_EOF;
	memcpy(to, b->at + b->where, size);
	b->where += size;
	return size;
}

static int64_t go(void *of, int64_t to, int whence)
{
	Bytes *b = of;
	if (whence == AVSEEK_SIZE)
		return b->size;
	return b->where = to;
}

static int read_film(const Film *film, Packet *packets)
{
	static Bytes b;
	AVFormatContext *f = avformat_alloc_context();
	AVPacket *packet = av_packet_alloc();
	AVIOContext *io;
	int n = 0;

	write_film(&b, film);
	said = 0;
	io = f->pb = avio_alloc_context(av_malloc(4096), 4096, 0, &b, give, NULL, go);
	if (avformat_open_input(&f, NULL, NULL, NULL) < 0 || f->nb_streams != 1) {
		printf("FAIL: %s does not open\n", scene);
		exit(2);
	}
	for (; n < MOST && av_read_frame(f, packet) >= 0; n++) {
		packets[n] = (Packet){packet->pts, packet->dts, packet->flags};
		av_packet_unref(packet);
	}
	av_packet_free(&packet);
	avformat_close_input(&f);
	av_freep(&io->buffer);
	avio_context_free(&io);
	return n;
}

/* the films */

static int length(const Film *film, int pictures, int slip)
{
	pictures += pictures / 5 * film->uneven;
	return ((int64_t)pictures * film->num + (slip ? 0 : film->den / 2)) / film->den;
}

/* the order that a pyramid is decoded in: its last picture, and then the middle of each part */
static void pyramid(int *order, int *n, int from, int to)
{
	const int middle = (from + to) / 2;
	if (middle == from)
		return;
	order[(*n)++] = middle;
	pyramid(order, n, from, middle);
	pyramid(order, n, middle, to);
}

/* plain: so many pictures after the first one that are shown as they are decoded; slip: the times that the pictures are
 * shown at are rounded down, and not to the nearest one */
static void make(Film *film, int n, int group, int keys, int plain, int slip, int negative)
{
	int order[MOST + 64], count = 0, delay = 0;

	film->n = n;
	while (count < n) {
		const int start = count;
		const int stop = FFMIN(start + keys, n);
		order[count++] = start;
		for (int i = 0; i < plain && count < stop; i++, count++)
			order[count] = count;
		while (count < stop) {
			const int last = count - 1, to = FFMIN(last + group, stop - 1);
			order[count++] = to;
			pyramid(order, &count, last, to);
		}
	}
	for (int i = 0; i < n; i++)
		delay = FFMAX(delay, i - order[i]);
	for (int i = 0; i <= n; i++)
		film->dts[i] = length(film, i, 0);
	for (int i = 0; i < n; i++) {
		const int shown = order[i] + delay;
		film->offset[i] = length(film, shown, slip) - film->dts[i] - (negative ? length(film, delay, 0) : 0);
		film->key[i] = i % keys == 0;
	}
	film->edit = -1;
}

static void as_written(const Film *film, const Packet *packets, int n)
{
	const int64_t start = packets[0].pts - film->offset[0];
	check(n == film->n, "pictures", 0, n, film->n);
	check(!said, "left as it is", 0, said, 0);
	for (int i = 0; i < n; i++)
		check(packets[i].pts == start + film->dts[i] + film->offset[i], "the time that was written", i, packets[i].pts,
		      start + film->dts[i] + film->offset[i]);
}

static void lose(Film *film, int lost)
{
	memset(film->offset, 0, lost * sizeof(*film->offset));
}

static void whole_and_lost(Film *film, const char *name)
{
	static Packet whole[MOST], packets[MOST];
	static Film less;

	for (int edit = 0; edit < 2; edit++) {
		film->edit = edit ? film->offset[0] : -1;
		snprintf(scene, sizeof(scene), "%s%s", name, edit ? ", edit list" : "");
		const int n = read_film(film, whole);
		as_written(film, whole, n);
		for (int lost = 1; lost <= 2; lost++) {
			/* (a first picture that is at 0 cannot lose it) */
			if (lost == 1 && !film->offset[0])
				continue;
			less = *film;
			lose(&less, lost);
			snprintf(scene, sizeof(scene), "%s%s, %d lost", name, edit ? ", edit list" : "", lost);
			const int got = read_film(&less, packets);
			check(got == n, "pictures", 0, got, n);
			check(said == 1, "it is said", 0, said, 1);
			for (int i = 0; i < FFMIN(n, got); i++) {
				/* how what was lost was rounded is not known, but for the first one where an edit list tells */
				const int off = i < 2 && (i || !edit) && (strstr(name, "down") || strstr(name, "from the first"));
				check(FFABS(packets[i].pts - whole[i].pts) <= off, "its time", i, packets[i].pts, whole[i].pts);
				check(packets[i].dts == whole[i].dts, "its decoding time", i, packets[i].dts, whole[i].dts);
				check(packets[i].flags == whole[i].flags, "its flags", i, packets[i].flags, whole[i].flags);
			}
		}
	}
}

static void left_alone(Film *film, const char *name)
{
	static Packet packets[MOST];
	snprintf(scene, sizeof(scene), "%s", name);
	film->edit = -1;
	as_written(film, packets, read_film(film, packets));
}

static const struct {
	const char *name;
	int scale, num, den;
} SCALES[] = {
	{"24000", 24000, 1001, 1},      {"25", 25, 1, 1},          {"90000", 90000, 15015, 4},
	{"1000", 1000, 1001, 24},       {"1000 at 60", 1000, 1001, 60}, {"1000 at 120", 1000, 1001, 120},
};

static void odd(void)
{
	static Film film, other;
	const Film plain = {.scale = 24000, .num = 1001, .den = 1, .tag = "hvc1"};

	film = plain;
	make(&film, 60, 1, 24, 0, 0, 0);
	left_alone(&film, "nothing in another order");

	for (int i = 0; i < (int)FF_ARRAY_ELEMS(SCALES); i++)
		for (int slip = 0; slip < 2; slip++) {
			film = plain;
			film.scale = SCALES[i].scale, film.num = SCALES[i].num, film.den = SCALES[i].den;
			make(&film, 200, 8, 48, 0, slip, 1);
			left_alone(&film, "counted from the first picture");
			make(&film, 200, 4, 48, 3, slip, 1);
			left_alone(&film, "counted from the first picture, and the second one right after it");
		}

	/* one film after another: without another order until the second one, which is shown a picture later */
	film = other = plain;
	make(&film, 120, 1, 120, 0, 0, 0);
	make(&other, 120, 2, 120, 0, 0, 0);
	for (int i = 3; i < 120; i++)
		film.offset[i] = other.offset[i - 3];
	film.key[3] = 1;
	left_alone(&film, "two films, one after the other");

	film = plain;
	make(&film, 120, 8, 120, 0, 0, 0);
	lose(&film, 3);
	left_alone(&film, "three of them lost");

	make(&film, 120, 8, 120, 0, 0, 0);
	lose(&film, 2);
	film.offset[5] += 1001;
	left_alone(&film, "two pictures at a time");

	make(&film, 120, 8, 120, 0, 0, 0);
	lose(&film, 2);
	film.offset[5] += 500;
	left_alone(&film, "one between two places");

	make(&film, 120, 8, 120, 0, 0, 0);
	lose(&film, 2);
	for (int i = 4; i <= 120; i++)
		film.dts[i] += 3003;
	left_alone(&film, "a picture that lasts longer, before the place is known");

	make(&film, 120, 32, 120, 0, 0, 0);
	lose(&film, 2);
	left_alone(&film, "a place farther than any decoder keeps a picture");

	make(&film, 120, 4, 12, 3, 0, 0);
	lose(&film, 2);
	left_alone(&film, "too few to know that there is no place among them");

	make(&film, 3, 2, 120, 0, 0, 0);
	lose(&film, 1);
	left_alone(&film, "three pictures");
}

int main(void)
{
	static const int GROUPS[] = {2, 3, 4, 8, 16};
	static Film film;
	char name[160];

	setvbuf(stdout, NULL, _IOLBF, 0);
	av_log_set_callback(hear);
	for (int i = 0; i < (int)FF_ARRAY_ELEMS(SCALES); i++)
		for (int j = 0; j < (int)FF_ARRAY_ELEMS(GROUPS); j++)
			for (int kind = 0; kind < 7; kind++) {
				const int group = GROUPS[j], slip = kind == 1, plain = kind == 2 ? 1 : 0;
				film = (Film){.scale = SCALES[i].scale, .num = SCALES[i].num, .den = SCALES[i].den,
				              .tag = kind == 4 ? "avc1" : "hvc1", .uneven = kind == 5 ? 8 : 0};
				/* (after a closed group of 24 another one begins; without others, one that lasts all the film) */
				make(&film, kind == 3 ? 40 : 300, group, kind == 3 ? 24 : 300, plain, slip, kind == 6);
				snprintf(name, sizeof(name), "%s, groups of %d%s%s%s%s", SCALES[i].name, group, slip ? ", down" : "",
				         plain ? ", the second one right after the first" : "", kind == 3 ? ", short" : "",
				         kind == 4 ? ", H.264" : kind == 5 ? ", uneven" : kind == 6 ? ", from the first picture" : "");
				whole_and_lost(&film, name);
			}
	odd();
	printf("MP4-FIRST %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
	return !!failed;
}
