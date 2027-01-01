/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Check the packed level 11 byte in each direction independently. Exercise
 * the private FFmpeg entry points in the build tree without adding an API.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef TEST_WRITER
#include "libavcodec/dovi_rpuenc.c"
#else
#include "libavcodec/dovi_rpudec.c"
#include "mpv_dvbridge_cm4.h"
#endif

/* Put an exact bit pattern at a known position, independent of the codec. */
static unsigned place(uint8_t *p, unsigned at, unsigned width, unsigned pattern)
{
    while (width) {
        p[at / 8] |= ((pattern >> --width) & 1u) << (7 - at % 8);
        ++at;
    }
    return at;
}

#ifdef TEST_WRITER
static int encode(unsigned offset, unsigned type, unsigned wp, unsigned ref)
{
    AVDOVIDmData dm = { .level = 11 };
    uint8_t actual[32] = {0}, expected[32] = {0};
    PutBitContext pb;
    unsigned at;

    dm.l11.content_type = type;
    dm.l11.whitepoint = wp;
    dm.l11.reference_mode_flag = ref;
    init_put_bits(&pb, actual, sizeof(actual));
    if (offset)
        put_bits(&pb, offset, 0);
    generate_ext_v2(&pb, &dm);
    if (put_bits_count(&pb) != offset + 45)
        return 1;
    put_bits(&pb, 8, 0xa5);
    flush_put_bits(&pb);

    at = place(expected, offset, 5, 5);  /* ue(4) */
    at = place(expected, at, 8, 11);
    at = place(expected, at, 8, type);
    at = place(expected, at, 4, ref);
    at = place(expected, at, 4, wp);
    place(expected, at + 16, 8, 0xa5);
    return memcmp(actual, expected, sizeof(actual)) != 0;
}
#else
static int decode(unsigned prefix, unsigned type, unsigned flags, unsigned *alignments)
{
    /* 2..9 blocks. Each preceding level 3 advances by 53 bits, so the
     * following level 11 starts at each possible position in a byte. */
    static const uint8_t counts[] = {0x60, 0x20, 0x28, 0x30, 0x38, 0x10, 0x12, 0x14};
    const uint8_t raw[4] = {type, flags, 0xa5, 0};
    uint8_t data[96 + AV_INPUT_BUFFER_PADDING_SIZE] = {counts[prefix]};
    uint8_t wire[32] = {0};
    DOVIContext s = {0};
    GetBitContext gb;
    unsigned at = 8;
    int result = 1;
    const AVDOVIDmData *dm;

    for (unsigned i = 0; i < prefix; ++i) {
        at = place(data, at, 5, 6); /* ue(5) */
        at = place(data, at, 8, 3) + 40;
    }
    at = place(data, at, 5, 5);
    at = place(data, at, 8, 11);
    *alignments |= 1u << (at % 8);
    for (unsigned i = 0; i < sizeof(raw); ++i)
        at = place(data, at, 8, raw[i]);
    at = place(data, at, 3, 3); /* ue(2) */
    at = place(data, at, 8, 254);
    at = place(data, at, 16, 2);

    if (init_get_bits(&gb, data, at) < 0 ||
        parse_ext_blocks(&s, &gb, 2, 0, AV_EF_EXPLODE) < 0 ||
        get_bits_count(&gb) != (int)at || !s.ext_blocks ||
        s.ext_blocks->num_dynamic != (int)prefix + 1 ||
        s.ext_blocks->num_static != 1 || s.ext_blocks->dm_static[0].level != 254 ||
        s.ext_blocks->dm_static[0].l254.dm_version_index != 2)
        goto end;
    dm = &s.ext_blocks->dm_dynamic[prefix];
    if (dm->level != 11 || dm->l11.content_type != type ||
        dm->l11.whitepoint != flags % 16 || dm->l11.reference_mode_flag != (flags / 16) % 2 ||
        dm->dvbridge_raw_magic != 0x41424456 || dm->dvbridge_original_length != sizeof(raw) ||
        memcmp(dm->dvbridge_original_bytes, raw, sizeof(raw)) != 0 ||
        dvbridge_cm4_wire(11, dm->dvbridge_original_bytes, sizeof(raw), wire) != 4 ||
        memcmp(wire, raw, sizeof(raw)) != 0)
        goto end;
    result = 0;
end:
    ff_dovi_ctx_unref(&s);
    return result;
}
#endif

int main(void)
{
    unsigned count = 0, errors = 0;
#ifndef TEST_WRITER
    unsigned alignments = 0;
#endif
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned type = 0; type < 16; ++type) {
#ifdef TEST_WRITER
            for (unsigned wp = 0; wp < 16; ++wp)
                for (unsigned ref = 0; ref < 2; ++ref) {
                    errors += encode(i, type, wp, ref);
                    ++count;
                }
#else
            for (unsigned flags = 0; flags < 256; ++flags) {
                errors += decode(i, type, flags, &alignments);
                ++count;
            }
#endif
        }
#ifdef TEST_WRITER
    printf("L11 write: %u cases, %u errors\n", count, errors);
    return count != 4096 || errors;
#else
    printf("L11 read and wire: %u cases, %u errors\n", count, errors);
    return count != 32768 || alignments != 255 || errors;
#endif
}
