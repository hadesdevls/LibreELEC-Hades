/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Hades
 *
 * rpu_crc_test: runs of RPUs through one context of FFmpeg's Dolby Vision RPU parser, as a decoder gives them
 * (ffmpeg-9980-20: a damaged RPU is left aside where the CRC32s of the stream hold). Built by run-rpu.sh as
 * rpu_parse_test.c is; the vectors are those of rpu_vectors.py.
 *
 * usage: rpu_crc_test <vectors>       last line: RPU-CRC PASSED|FAILED
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libavcodec/avcodec.h"
#include "libavcodec/dovi_rpu.h"
#include "libavutil/dovi_meta.h"
#include "libavutil/mem.h"

static struct rpu {
    uint8_t data[4096 + 64];
    size_t size;
} good, other, nopad, noterm;
static int failed, checks;

static void check(int ok, const char *what)
{
    checks++;
    failed += !ok;
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
}

static int load(const char *path, const char *name, struct rpu *r)
{
    char line[8192], n[64], hex[8000];
    FILE *f = fopen(path, "r");
    int found = 0;
    while (f && !found && fgets(line, sizeof(line), f))
        if (sscanf(line, "%63s %*d %*s %*s %*s %*s %7999s", n, hex) == 2 && !strcmp(n, name)) {
            r->size = strlen(hex) / 2;
            for (size_t i = 0; i < r->size; i++) {
                unsigned b;
                sscanf(hex + 2 * i, "%2x", &b);
                r->data[i] = b;
            }
            found = 1;
        }
    if (f)
        fclose(f);
    if (!found)
        fprintf(stderr, "no vector %s\n", name);
    return found;
}

/* the RPU with one bit of its level 6 block or its CRC32 changed: what the parser reads as it reads the good one */
static struct rpu damaged(const struct rpu *r, size_t from_end)
{
    struct rpu d = *r;
    d.data[d.size - from_end] ^= 0x04;
    return d;
}

static int give(DOVIContext *s, const struct rpu *r, int err)
{
    return ff_dovi_rpu_parse(s, r->data, r->size, err);
}

/* the metadata that a picture gets now */
static uint8_t *now(DOVIContext *s, size_t *size)
{
    AVDOVIMetadata *m = av_dovi_metadata_alloc(size);
    av_freep(&m);
    if (ff_dovi_get_metadata(s, &m) < 0)
        return NULL;
    return (uint8_t *) m;
}

static int same(uint8_t *a, uint8_t *b, size_t size)
{
    const int is = a && b && !memcmp(a, b, size);
    av_free(b);
    return is;
}

int main(int argc, char **argv)
{
    DOVIContext s = { 0 }, thread = { 0 };
    size_t size = 0;
    if (argc != 2 || !load(argv[1], "p8-ok", &good) || !load(argv[1], "p8-crc0-ok", &other) ||
        !load(argv[1], "p8-al-pad", &nopad) || !load(argv[1], "p8-noterm", &noterm))
        return 2;
    av_log_set_level(AV_LOG_FATAL);
    const struct rpu payload = damaged(&good, 10), crc = damaged(&good, 3);

    check(give(&s, &payload, 0) >= 0, "the first RPU of a stream is read whatever its CRC32 says");
    check(give(&s, &payload, 0) >= 0, "and so are the next ones: this stream's CRC32s say nothing");
    check(give(&s, &good, 0) >= 0, "a good RPU");
    uint8_t *first = now(&s, &size);
    check(first != NULL, "its metadata");
    check(give(&s, &payload, 0) < 0, "after a good RPU, one with a damaged payload is left aside");
    check(same(first, now(&s, &size), size), "and the metadata are still those of the last good one");
    check(give(&s, &crc, 0) < 0, "one with a damaged CRC32 too");
    check(same(first, now(&s, &size), size), "and nothing changed");
    check(give(&s, &other, 0) >= 0, "the next good RPU is read");
    uint8_t *second = now(&s, &size);
    check(second && memcmp(first, second, size), "and its metadata are its own");
    check(give(&s, &nopad, 0) >= 0, "a zero padding byte before the CRC32 is no damage");
    check(give(&s, &good, 0) >= 0 && give(&s, &noterm, 0) >= 0,
          "an RPU without its terminator whose CRC32 holds is kept (ffmpeg-9935)");
    check(give(&s, &payload, AV_EF_IGNORE_ERR) >= 0, "a decoder told to ignore errors reads it");

    ff_dovi_ctx_replace(&thread, &s);
    check(give(&thread, &payload, 0) < 0, "the next frame thread knows that the CRC32s of the stream hold");

    check(give(&s, &good, 0) >= 0, "a good RPU again");
    int aside = 0;
    for (int i = 0; i < 40; i++)
        aside += give(&s, &payload, 0) < 0;
    check(aside == 12, "of forty damaged ones in a row twelve are left aside, and the rest are read");
    check(give(&s, &good, 0) >= 0 && give(&s, &payload, 0) < 0, "a good one after them counts from the start again");
    ff_dovi_ctx_flush(&s);
    check(give(&s, &payload, 0) >= 0, "after a seek the first RPU is read whatever its CRC32 says");

    av_free(first);
    av_free(second);
    ff_dovi_ctx_unref(&s);
    ff_dovi_ctx_unref(&thread);
    printf("RPU-CRC %s (%d checks, %d failures)\n", failed ? "FAILED" : "PASSED", checks, failed);
    return failed != 0;
}

