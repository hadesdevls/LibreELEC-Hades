/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades, host test: what libbluray takes out of a clip after a seek, or past its end, is padding and nothing else
 * (src/libbluray/decoders/m2ts_filter.c). A block of 32 packets of video, two audio, a PG and an IG stream, with every
 * value of the three flags beside the PID and of the bits for scrambling and an adaptation field, before a PAT and after
 * it; and packets of a stream past its OUT time. A packet taken out has the header of a null packet (ISO/IEC 13818-1),
 * PID 0x1fff, no flag, not scrambled, payload only: FFmpeg reads the start of a unit in one as a stream of its own. Every
 * other byte, and every packet that stays, is as it was.
 * usage: padding_test; each failure prints FAIL, the last line says PADDING PASSED or FAILED
 */
#include "libbluray/decoders/m2ts_filter.h"
#include "util/logging.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

uint32_t debug_mask = 0;
void bdpriv_debug(const char *file, int line, uint32_t mask, const char *format, ...)
{
    (void)file; (void)line; (void)mask; (void)format;
}

static int checks, failures;
static void check(int ok, const char *what, int n)
{
    ++checks;
    if (!ok && ++failures <= 20)
        printf("FAIL: %s (%d)\n", what, n);
}

static void packet(uint8_t *p, unsigned pid, unsigned flags, unsigned seed)
{
    for (unsigned i = 0; i < 192; ++i)
        p[i] = (uint8_t)(seed * 37 + i * 11);
    p[4] = 0x47;
    p[5] = (uint8_t)(flags << 5 | pid >> 8);
    p[6] = (uint8_t)pid;
    p[7] = (uint8_t)((seed >> 1) << 4 | (seed & 15));
}

/* the start of a unit with a time, in 90 kHz */
static void timed(uint8_t *p, unsigned pid, int64_t pts, unsigned seed)
{
    packet(p, pid, 2, seed);
    p[7] = 0x10 | (seed & 15);
    static const uint8_t start[] = {0, 0, 1, 0xe0, 0, 0, 0x80, 0x80, 5};
    memcpy(p + 8, start, sizeof(start));
    p[17] = (uint8_t)(0x21 | (pts >> 29 & 0x0e));
    p[18] = (uint8_t)(pts >> 22);
    p[19] = (uint8_t)(1 | (pts >> 14 & 0xfe));
    p[20] = (uint8_t)(pts >> 7);
    p[21] = (uint8_t)(1 | (pts << 1 & 0xfe));
}

static int is_null(const uint8_t *now, const uint8_t *was)
{
    return now[5] == 0x1f && now[6] == 0xff && now[7] == (0x10 | (was[7] & 15)) && !memcmp(now, was, 5) &&
           !memcmp(now + 8, was + 8, 184);
}

int main(void)
{
    static const unsigned PIDS[5] = {0x1011, 0x1100, 0x1101, 0x1200, 0x1400};
    uint8_t block[6144], was[6144];

    /* after a seek: out until the PAT */
    for (unsigned pat = 0; pat <= 32; ++pat) {
        M2TS_FILTER *f = m2ts_filter_init(0, -1, 1, 2, 1, 1, 0);
        if (!f)
            return 2;
        for (unsigned i = 0; i < 32; ++i)
            packet(block + i * 192, i == pat ? 0 : PIDS[i % 5], i == pat ? 2 : (i + pat) % 8, i);
        memcpy(was, block, sizeof(was));
        m2ts_filter_seek(f, 32, 0);
        m2ts_filter(f, block);
        for (unsigned i = 0; i < 32; ++i) {
            const uint8_t *now = block + i * 192, *before = was + i * 192;
            if (i < pat)
                check(is_null(now, before), "before the PAT: a null packet, its payload as it was", (int)i);
            else if (i == pat)
                check(!memcmp(now, before, 192), "the PAT stays", (int)i);
        }
        m2ts_filter_close(&f);
    }

    /* past the OUT time: out from the unit that begins after it */
    M2TS_FILTER *f = m2ts_filter_init(90000, 180000, 1, 1, 0, 0, 0);
    if (!f)
        return 2;
    for (unsigned i = 0; i < 32; ++i)
        timed(block + i * 192, PIDS[i % 2], 100000 + (int64_t)i * 5000, i);
    memcpy(was, block, sizeof(was));
    m2ts_filter(f, block);
    int out = 0;
    for (unsigned i = 0; i < 32; ++i) {
        const uint8_t *now = block + i * 192, *before = was + i * 192;
        if (100000 + (int64_t)i * 5000 > 180000) {
            ++out;
            check(is_null(now, before), "past the OUT time: a null packet, its payload as it was", (int)i);
        } else
            check(!memcmp(now, before, 192), "up to the OUT time: as it was", (int)i);
    }
    check(out == 15, "packets past the OUT time", out);
    m2ts_filter_close(&f);

    printf("PADDING %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
    return failures ? 1 : 0;
}
