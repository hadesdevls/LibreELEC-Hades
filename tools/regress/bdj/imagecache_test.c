/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * imagecache_test <image.iso> <its folder>: libbluray's cache of an image that the application reads
 * (BLURAY_PLAYER_SETTING_IMAGE_CACHE, src/libbluray/disc/udf_fs.c) and its read ahead, from udf_fs.c of two trees
 * (imagecache_side.c): AFTER, libbluray with every patch of its recipe, and BEFORE, the same without the patch of
 * the read ahead. The reads of the image (read_blocks()) are counted and checked:
 *   - over an image of 128 MiB that ends 13 blocks into a chunk: 20000 reads here and there, in order, of 1 to 64
 *     blocks, give what the image holds, with 16 MiB, 4 MiB, 256 KiB and no chunks kept; with 256 KiB (too few
 *     chunks to read ahead) and with none, the same reads of the image in the same order as before;
 *   - a clip read in order, 3 blocks at a time as libbluray reads one: one chunk, then each read of the image twice
 *     as long, following the one before, up to 2 MiB with 16 MiB kept and 512 KiB with 4 MiB; before, one chunk
 *     a read; after a seek, one chunk again; two clips read by turns each read ahead; five, no more reads than before;
 *     a read ahead stops before a chunk kept, and the stream goes on past it;
 *   - to the end of the image, a block that cannot be read (as Kodi's reads fail: the whole read) and reads that give
 *     fewer blocks than asked: every read gives what it gave before, its result and its bytes; a chunk that cannot be
 *     read costs at most one read of the image more than before (the read ahead that meets it), and the chunks
 *     around it are kept as before;
 *   - through libudfread, as libbluray reads its files, over an image of genisoimage: a clip of 40 MiB in order, and
 *     two clips by turns, give the bytes of the files, in fewer reads of the image than before.
 * Prints "ok:" or "FAIL:" for each check, CALLS lines with the reads counted, and "ALL PASSED: n of n" at the end.
 */

#include "blockinput.h"
#include "file/file.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct udfread_block_input BI;
typedef int (*RB)(void *, void *, int, int);

BI *after_input(void *handle, RB read_blocks, unsigned cache_kib);
BI *before_input(void *handle, RB read_blocks, unsigned cache_kib);
void *after_udf_image_open(const char *img, void *handle, RB read_blocks, unsigned cache_kib);
void *before_udf_image_open(const char *img, void *handle, RB read_blocks, unsigned cache_kib);
BD_FILE_H *after_udf_file_open(void *udf, const char *name);
BD_FILE_H *before_udf_file_open(void *udf, const char *name);
void after_udf_image_close(void *udf);
void before_udf_image_close(void *udf);

#define BS 2048
#define CHUNK 32
#define IMAGE_BLOCKS (65536 + 13)

enum side { BEFORE, AFTER };

static int g_checks, g_fails;

static void check(int ok, const char *fmt, ...)
{
    va_list ap;
    g_checks++;
    if (!ok)
        g_fails++;
    printf("%s: ", ok ? "ok" : "FAIL");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

/* ------------------------------------------------------------------------------------------- the image read */

typedef struct {
    int lba, n;
} CALL;

typedef struct {
    const uint8_t *data;
    uint32_t blocks;
    int cap;     /* a read gives at most this many blocks (0: all) */
    int64_t bad; /* a read that meets this block fails, whole (-1: none) */
    CALL *calls;
    size_t ncalls, room;
} SRC;

static int src_read(void *handle, void *buf, int lba, int n)
{
    SRC *s = handle;
    if (s->ncalls == s->room) {
        s->room = s->room ? s->room * 2 : 4096;
        s->calls = realloc(s->calls, s->room * sizeof(CALL));
        if (!s->calls)
            abort();
    }
    s->calls[s->ncalls].lba = lba;
    s->calls[s->ncalls].n = n;
    s->ncalls++;
    if (lba < 0 || n <= 0)
        return -1;
    if ((uint32_t)lba >= s->blocks)
        return 0;
    if ((uint32_t)n > s->blocks - (uint32_t)lba)
        n = (int)(s->blocks - (uint32_t)lba);
    if (s->cap && n > s->cap)
        n = s->cap;
    if (s->bad >= lba && s->bad < (int64_t)lba + n)
        return -1;
    memcpy(buf, s->data + (size_t)lba * BS, (size_t)n * BS);
    return n;
}

static SRC src(const uint8_t *data, uint32_t blocks)
{
    SRC s;
    memset(&s, 0, sizeof(s));
    s.data = data;
    s.blocks = blocks;
    s.bad = -1;
    return s;
}

static BI *input(enum side side, SRC *s, unsigned kib)
{
    BI *bi = (side == AFTER ? after_input : before_input)(s, src_read, kib);
    if (!bi) {
        printf("FAIL: no block input\n");
        exit(1);
    }
    return bi;
}

static const char *name(enum side side)
{
    return side == AFTER ? "after" : "before";
}

/* ---------------------------------------------------------------------------------------------- the image */

static uint8_t *g_image;

static void make_image(void)
{
    uint64_t x = 0x9E3779B97F4A7C15ull;
    size_t ii;
    g_image = malloc((size_t)IMAGE_BLOCKS * BS);
    if (!g_image)
        abort();
    for (ii = 0; ii < (size_t)IMAGE_BLOCKS * BS / 8; ii++) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        memcpy(g_image + ii * 8, &x, 8);
    }
}

/* what a read of the plain image gives */
static int plain(uint32_t lba, uint32_t n)
{
    if (lba >= IMAGE_BLOCKS)
        return 0;
    return (int)(n < IMAGE_BLOCKS - lba ? n : IMAGE_BLOCKS - lba);
}

/* one read; 1 where it gives what the plain image holds */
static int read_plain(BI *bi, uint32_t lba, uint32_t n, uint8_t *buf)
{
    int r = bi->read(bi, lba, buf, n, 0);
    return r == plain(lba, n) && (r <= 0 || !memcmp(buf, g_image + (size_t)lba * BS, (size_t)r * BS));
}

/* ----------------------------------------------------------------------------------- reads here and there */

typedef struct {
    uint32_t lba, n;
} READ;

/* the reads of the stress: three readers in order, jumps, small reads anywhere, reads of a chunk or more */
static READ *stress_reads(size_t count)
{
    READ *r = malloc(count * sizeof(READ));
    uint32_t cur[3] = {100, 20000, 50000};
    uint64_t x = 88172645463325252ull;
    size_t ii;
    for (ii = 0; ii < count; ii++) {
        unsigned op, c;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        op = (unsigned)(x % 10);
        c = (unsigned)((x >> 8) % 3);
        if (op < 6) {
            r[ii].lba = cur[c];
            r[ii].n = op < 4 ? 3 : (uint32_t)((x >> 16) % 8) + 1;
            cur[c] += r[ii].n;
            if (cur[c] >= IMAGE_BLOCKS + 64)
                cur[c] = (uint32_t)((x >> 24) % IMAGE_BLOCKS);
        } else if (op < 8) {
            cur[c] = (uint32_t)((x >> 24) % (IMAGE_BLOCKS + 64));
            r[ii].lba = cur[c];
            r[ii].n = 3;
            cur[c] += 3;
        } else if (op < 9) {
            r[ii].lba = (uint32_t)((x >> 24) % (IMAGE_BLOCKS + 64));
            r[ii].n = (uint32_t)((x >> 16) % 31) + 1;
        } else {
            r[ii].lba = (uint32_t)((x >> 24) % (IMAGE_BLOCKS + 64));
            r[ii].n = (uint32_t)((x >> 16) % 33) + 32;
        }
    }
    return r;
}

#define STRESS 20000

static void stress(void)
{
    static const struct {
        enum side side;
        unsigned kib;
    } configs[] = {{AFTER, 16384}, {AFTER, 4096}, {AFTER, 256}, {AFTER, 0}, {BEFORE, 16384}, {BEFORE, 256},
                   {BEFORE, 0}};
    READ *reads = stress_reads(STRESS);
    uint8_t *buf = malloc(64 * BS);
    SRC kept[7];
    size_t ii, jj;
    for (ii = 0; ii < sizeof(configs) / sizeof(configs[0]); ii++) {
        SRC s = src(g_image, IMAGE_BLOCKS);
        BI *bi = input(configs[ii].side, &s, configs[ii].kib);
        size_t wrong = 0;
        for (jj = 0; jj < STRESS; jj++)
            wrong += !read_plain(bi, reads[jj].lba, reads[jj].n, buf);
        bi->close(bi);
        check(!wrong, "%d reads here and there give what the image holds (%s, %u KiB kept; %zu wrong; %zu reads of "
              "the image)", STRESS, name(configs[ii].side), configs[ii].kib, wrong, s.ncalls);
        kept[ii] = s;
    }
    /* with too few chunks to read ahead, and with none: the reads of the image of before */
    for (ii = 0; ii < 2; ii++) {
        SRC *a = &kept[2 + ii], *b = &kept[5 + ii];
        check(a->ncalls == b->ncalls && !memcmp(a->calls, b->calls, a->ncalls * sizeof(CALL)),
              "with %s: the same reads of the image in the same order as before (%zu and %zu)",
              ii ? "no chunks kept" : "256 KiB kept, too few chunks to read ahead", a->ncalls, b->ncalls);
    }
    for (ii = 0; ii < 7; ii++)
        free(kept[ii].calls);
    free(reads);
    free(buf);
}

/* ------------------------------------------------------------------------------------------ reads in order */

/* reads of 3 blocks from lba to end; the number of reads that do not give what the image holds */
static size_t in_order(BI *bi, uint32_t lba, uint32_t end)
{
    uint8_t buf[3 * BS];
    size_t wrong = 0;
    for (; lba < end; lba += 3)
        wrong += !read_plain(bi, lba, 3, buf);
    return wrong;
}

/* whether the reads of the image from call from on, of the blocks [lo, hi), are a stream read ahead: one chunk at
   the chunk of lo, then each following the one before and twice as long, up to most blocks; *count, how many */
static int doubling(const SRC *s, size_t from, uint32_t lo, uint32_t hi, int most, size_t *count)
{
    int want = CHUNK, at = (int)(lo - lo % CHUNK), ok = 1;
    size_t ii;
    *count = 0;
    for (ii = from; ii < s->ncalls; ii++) {
        if (s->calls[ii].lba < (int)(lo - lo % CHUNK) || s->calls[ii].lba >= (int)hi)
            continue;
        if (s->calls[ii].lba != at || s->calls[ii].n != want)
            ok = 0;
        at = s->calls[ii].lba + s->calls[ii].n;
        want = want * 2 < most ? want * 2 : most;
        (*count)++;
    }
    return ok && *count > 0;
}

static void clip_in_order(void)
{
    const uint32_t lo = 1000, hi = 1000 + 20480;
    size_t n16 = 0, n4 = 0, wrong, ii;
    int ok;
    SRC s;
    BI *bi;

    s = src(g_image, IMAGE_BLOCKS);
    bi = input(AFTER, &s, 16384);
    wrong = in_order(bi, lo, hi);
    bi->close(bi);
    ok = doubling(&s, 0, lo, hi + 1024, 1024, &n16);
    check(!wrong && ok,
          "a clip of 40 MiB read in order, 16 MiB kept: one chunk, then each read of the image twice as long as the "
          "one before and following it, up to 2 MiB (%zu reads; %zu wrong)", n16, wrong);
    free(s.calls);

    s = src(g_image, IMAGE_BLOCKS);
    bi = input(AFTER, &s, 4096);
    wrong = in_order(bi, lo, hi);
    bi->close(bi);
    ok = doubling(&s, 0, lo, hi + 256, 256, &n4);
    check(!wrong && ok, "the same, 4 MiB kept: up to 512 KiB, an eighth of the chunks (%zu reads; %zu wrong)", n4,
          wrong);
    free(s.calls);

    s = src(g_image, IMAGE_BLOCKS);
    bi = input(BEFORE, &s, 16384);
    wrong = in_order(bi, lo, hi);
    bi->close(bi);
    ok = !wrong;
    for (ii = 0; ii < s.ncalls; ii++)
        ok = ok && s.calls[ii].n == CHUNK;
    check(ok, "before: one chunk a read (%zu reads; %zu wrong)", s.ncalls, wrong);
    printf("CALLS a clip of 40 MiB read in order: before %zu, after %zu (16 MiB kept), %zu (4 MiB kept)\n", s.ncalls,
           n16, n4);
    free(s.calls);

    /* a seek: one chunk again, then twice as many */
    s = src(g_image, IMAGE_BLOCKS);
    bi = input(AFTER, &s, 16384);
    wrong = in_order(bi, lo, lo + 8192);
    {
        size_t at = s.ncalls, count;
        wrong += in_order(bi, 40001, 40001 + 4096);
        ok = doubling(&s, at, 40001, 40001 + 4096 + 1024, 1024, &count) && s.calls[at].n == CHUNK &&
             s.calls[at + 1].n == 2 * CHUNK;
        check(!wrong && ok, "after a seek: one chunk, then twice as many (%zu reads after it; %zu wrong)", count,
              wrong);
    }
    bi->close(bi);
    free(s.calls);
}

static void by_turns(int streams, size_t *after_calls, size_t *before_calls, int *each_ahead, size_t *wrong)
{
    static const uint32_t starts[5] = {1000, 14000, 27000, 40000, 53000};
    const uint32_t len = 8192;
    int side;
    *wrong = 0;
    for (side = 0; side < 2; side++) {
        SRC s = src(g_image, IMAGE_BLOCKS);
        BI *bi = input(side ? AFTER : BEFORE, &s, 16384);
        uint8_t buf[3 * BS];
        uint32_t off;
        int ii;
        for (off = 0; off < len; off += 3)
            for (ii = 0; ii < streams; ii++)
                *wrong += !read_plain(bi, starts[ii] + off, 3, buf);
        bi->close(bi);
        if (side) {
            *after_calls = s.ncalls;
            *each_ahead = 1;
            for (ii = 0; ii < streams; ii++) {
                size_t count;
                *each_ahead = *each_ahead && doubling(&s, 0, starts[ii], starts[ii] + len + 1024, 1024, &count);
            }
        } else {
            *before_calls = s.ncalls;
        }
        free(s.calls);
    }
}

static void streams(void)
{
    size_t a, b, wrong;
    int ahead;
    by_turns(2, &a, &b, &ahead, &wrong);
    check(!wrong && ahead, "two clips of 16 MiB read by turns: each read ahead, up to 2 MiB (%zu wrong)", wrong);
    printf("CALLS two clips of 16 MiB read by turns: before %zu, after %zu\n", b, a);
    by_turns(4, &a, &b, &ahead, &wrong);
    check(!wrong && ahead, "four clips read by turns: each read ahead (%zu wrong)", wrong);
    printf("CALLS four clips of 16 MiB read by turns: before %zu, after %zu\n", b, a);
    by_turns(5, &a, &b, &ahead, &wrong);
    check(!wrong && a <= b, "five clips read by turns: no more reads of the image than before (%zu, before %zu; %zu "
          "wrong)", a, b, wrong);
}

static void past_kept(void)
{
    const uint32_t k = 2048;
    const CALL want[] = {{k + 5 * CHUNK, CHUNK}, {k, CHUNK}, {k + CHUNK, 2 * CHUNK}, {k + 3 * CHUNK, 2 * CHUNK},
                         {k + 6 * CHUNK, 8 * CHUNK}, {k + 14 * CHUNK, 16 * CHUNK}};
    SRC s = src(g_image, IMAGE_BLOCKS);
    BI *bi = input(AFTER, &s, 16384);
    uint8_t buf[3 * BS];
    size_t wrong = !read_plain(bi, k + 5 * CHUNK, 3, buf), ii;
    int ok;
    wrong += in_order(bi, k, k + 16 * CHUNK);
    bi->close(bi);
    ok = !wrong && s.ncalls == sizeof(want) / sizeof(want[0]);
    for (ii = 0; ok && ii < s.ncalls; ii++)
        ok = s.calls[ii].lba == want[ii].lba && s.calls[ii].n == want[ii].n;
    printf("CALLS past a kept chunk:");
    for (ii = 0; ii < s.ncalls; ii++)
        printf(" %d+%d", s.calls[ii].lba - (int)k, s.calls[ii].n);
    printf("\n");
    check(ok, "a read ahead stops before a chunk kept, and the stream goes on past it, its window grown (%zu wrong)",
          wrong);
    free(s.calls);
}

/* ------------------------------------------------------------------------ what a read gives, as before */

/* the reads of the stress and a run in order, by both sides over the same source; *diff, the reads whose result
   or bytes differ, *wrong, those whose bytes are not the image's */
static void same_as_before(int cap, int64_t bad, uint32_t from, size_t *diff, size_t *wrong, size_t *calls)
{
    READ *reads = stress_reads(STRESS);
    uint8_t *a = malloc(64 * BS), *b = malloc(64 * BS);
    SRC sa = src(g_image, IMAGE_BLOCKS), sb = src(g_image, IMAGE_BLOCKS);
    BI *ba, *bb;
    size_t ii;
    uint32_t lba;
    sa.cap = sb.cap = cap;
    sa.bad = sb.bad = bad;
    ba = input(AFTER, &sa, 16384);
    bb = input(BEFORE, &sb, 16384);
    *diff = *wrong = 0;
    for (ii = 0; ii < STRESS + 4000; ii++) {
        uint32_t at, n;
        int ra, rb;
        if (ii < 4000) {
            at = from + (uint32_t)ii * 3;
            n = 3;
        } else {
            at = reads[ii - 4000].lba;
            n = reads[ii - 4000].n;
        }
        ra = ba->read(ba, at, a, n, 0);
        rb = bb->read(bb, at, b, n, 0);
        if (ra != rb || (ra > 0 && memcmp(a, b, (size_t)ra * BS)))
            (*diff)++;
        lba = at;
        if (ra > 0 && memcmp(a, g_image + (size_t)lba * BS, (size_t)ra * BS))
            (*wrong)++;
    }
    ba->close(ba);
    bb->close(bb);
    *calls = sa.ncalls;
    free(sa.calls);
    free(sb.calls);
    free(reads);
    free(a);
    free(b);
}

static void as_before(void)
{
    size_t diff, wrong, calls;
    same_as_before(0, -1, IMAGE_BLOCKS - 12000, &diff, &wrong, &calls);
    check(!diff && !wrong, "to the end of an image that ends within a chunk: every read gives what it gave before "
          "(%zu differ, %zu wrong)", diff, wrong);
    same_as_before(0, 7013, 1000, &diff, &wrong, &calls);
    check(!diff && !wrong, "a block that cannot be read, read in order and here and there: every read gives what it "
          "gave before (%zu differ, %zu wrong)", diff, wrong);
    same_as_before(7, -1, 1000, &diff, &wrong, &calls);
    check(!diff && !wrong, "reads of the image that give at most 7 blocks: every read gives what it gave before (%zu "
          "differ, %zu wrong)", diff, wrong);
    same_as_before(7, 7013, 1000, &diff, &wrong, &calls);
    check(!wrong, "both: the bytes given are the image's (%zu wrong)", wrong);
}

/* a chunk of which nothing can be read, read in order: the reads of the image that start in it, after and before */
static void cannot_be_read(void)
{
    const uint32_t bad = 7013, chunk = bad - bad % CHUNK;
    size_t starts[2] = {0, 0}, small[2] = {0, 0}, wrong = 0, ii;
    int side;
    for (side = 0; side < 2; side++) {
        SRC s = src(g_image, IMAGE_BLOCKS);
        uint8_t buf[3 * BS];
        uint32_t lba;
        BI *bi;
        s.bad = bad;
        bi = input(side ? AFTER : BEFORE, &s, 16384);
        for (lba = 1000; lba < 1000 + 12000; lba += 3) {
            int r = bi->read(bi, lba, buf, 3, 0);
            if (r > 0 && memcmp(buf, g_image + (size_t)lba * BS, (size_t)r * BS))
                wrong++;
        }
        bi->close(bi);
        for (ii = 0; ii < s.ncalls; ii++) {
            starts[side] += s.calls[ii].lba >= (int)chunk && s.calls[ii].lba < (int)(chunk + CHUNK);
            small[side] += s.calls[ii].n < CHUNK;
        }
        free(s.calls);
    }
    check(!wrong && starts[1] <= starts[0] + 1,
          "a chunk that cannot be read, read in order: at most one read of the image more than before starts in it "
          "(the read ahead that meets it; %zu, before %zu; %zu wrong)", starts[1], starts[0], wrong);
    check(small[1] == small[0], "... and the chunks around it are kept as before: as many reads as asked (of fewer "
          "blocks than a chunk) as before (%zu, before %zu)", small[1], small[0]);
}

/* -------------------------------------------------------------------------------- through libudfread */

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)n + 1);
    if (!data || fread(data, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(data);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

static const char *const g_files[2] = {"BDMV/STREAM/00001.m2ts", "BDMV/STREAM/00002.m2ts"};

/* the files read as libbluray reads a clip (6144 bytes a read) by turns, from the image opened by one side with
   kib kept; the reads of the image while they are read, or -1 where a byte is not the file's */
static long through_udfread(enum side side, unsigned kib, int nfiles, const uint8_t *iso, size_t iso_size,
                            uint8_t *const *want, const size_t *want_size)
{
    SRC s = src(iso, (uint32_t)(iso_size / BS));
    void *udf = (side == AFTER ? after_udf_image_open : before_udf_image_open)(NULL, &s, src_read, kib);
    BD_FILE_H *f[2] = {NULL, NULL};
    size_t at[2] = {0, 0}, opened;
    uint8_t buf[6144];
    long wrong = 0;
    int ii, more = 1;
    if (!udf)
        return -1;
    for (ii = 0; ii < nfiles; ii++) {
        f[ii] = (side == AFTER ? after_udf_file_open : before_udf_file_open)(udf, g_files[ii]);
        if (!f[ii])
            return -1;
    }
    opened = s.ncalls;
    while (more) {
        more = 0;
        for (ii = 0; ii < nfiles; ii++) {
            int64_t r;
            if (at[ii] >= want_size[ii])
                continue;
            r = f[ii]->read(f[ii], buf, sizeof(buf));
            if (r <= 0 || memcmp(buf, want[ii] + at[ii], (size_t)r)) {
                wrong++;
                at[ii] = want_size[ii];
                continue;
            }
            at[ii] += (size_t)r;
            more = 1;
        }
    }
    for (ii = 0; ii < nfiles; ii++)
        f[ii]->close(f[ii]);
    (side == AFTER ? after_udf_image_close : before_udf_image_close)(udf);
    free(s.calls);
    return wrong ? -1 : (long)(s.ncalls - opened);
}

static void udfread(const char *iso_path, const char *folder)
{
    size_t iso_size = 0, sizes[2] = {0, 0};
    uint8_t *iso = load(iso_path, &iso_size), *files[2];
    char path[4096];
    int ii;
    long before, after, plain_calls;
    for (ii = 0; ii < 2; ii++) {
        snprintf(path, sizeof(path), "%s/%s", folder, g_files[ii]);
        files[ii] = load(path, &sizes[ii]);
    }
    if (!iso || !files[0] || !files[1]) {
        check(0, "the image %s and its files in %s", iso_path, folder);
        return;
    }
    before = through_udfread(BEFORE, 16384, 1, iso, iso_size, files, sizes);
    after = through_udfread(AFTER, 16384, 1, iso, iso_size, files, sizes);
    plain_calls = through_udfread(AFTER, 0, 1, iso, iso_size, files, sizes);
    check(after >= 0 && before >= 0 && plain_calls >= 0,
          "through libudfread, a clip of %zu MiB read in order gives the bytes of the file (after, before, no chunks "
          "kept)", sizes[0] >> 20);
    check(after >= 0 && before >= 0 && after * 8 <= before,
          "... in fewer reads of the image than before: %ld, before %ld (with no chunks kept %ld)", after, before,
          plain_calls);
    printf("CALLS through libudfread, a clip of %zu MiB in order: no chunks kept %ld, before %ld, after %ld\n",
           sizes[0] >> 20, plain_calls, before, after);
    before = through_udfread(BEFORE, 16384, 2, iso, iso_size, files, sizes);
    after = through_udfread(AFTER, 16384, 2, iso, iso_size, files, sizes);
    check(after >= 0 && before >= 0 && after * 4 <= before,
          "through libudfread, two clips read by turns give the bytes of the files, in fewer reads of the image: "
          "%ld, before %ld", after, before);
    printf("CALLS through libudfread, two clips by turns: before %ld, after %ld\n", before, after);
    free(iso);
    free(files[0]);
    free(files[1]);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc != 3) {
        printf("usage: imagecache_test <image.iso> <its folder>\n");
        return 2;
    }
    make_image();
    stress();
    clip_in_order();
    streams();
    past_kept();
    as_before();
    cannot_be_read();
    udfread(argv[1], argv[2]);
    free(g_image);
    if (g_fails) {
        printf("FAILED: %d of %d\n", g_fails, g_checks);
        return 1;
    }
    printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
    return 0;
}
