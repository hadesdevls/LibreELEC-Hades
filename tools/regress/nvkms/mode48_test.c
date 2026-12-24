/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of nvHadesIs48HzOf() (nvkms-hades-48hz.h of nvidia-open-kernel-modules-9089 and of
 * nvidia-legacy-open-9103): the 48 Hz modes made of a mode of the EDID that NVKMS takes over a digital link, as Kodi
 * sets them ("Try 48 Hz on this display": its clocks come in kHz), and every near miss that it goes on refusing.
 * Built by run-nvkms.sh (build_48).
 */
#include <stdio.h>
#include <string.h>
#include "nvkms-hades-48hz.h"

static int fails, checks;
#define CHECK(cond, what)                                                                                        \
    do {                                                                                                         \
        checks++;                                                                                                \
        if (!(cond)) {                                                                                           \
            fails++;                                                                                             \
            printf("FAIL (line %d) %s\n", __LINE__, (what));                                                     \
        }                                                                                                        \
    } while (0)

static NvModeTimings mode(NvU32 kHz, int h, int hs, int he, int ht, int v, int vs, int ve, int vt)
{
    NvModeTimings t;
    memset(&t, 0, sizeof(t));
    t.pixelClockHz = (NvU64)kHz * 1000;
    t.hVisible = h; t.hSyncStart = hs; t.hSyncEnd = he; t.hTotal = ht;
    t.vVisible = v; t.vSyncStart = vs; t.vSyncEnd = ve; t.vTotal = vt;
    t.hSyncPos = t.vSyncPos = NV_TRUE;
    return t;
}

static NvModeTimings at(NvModeTimings t, NvU32 kHz)
{
    t.pixelClockHz = (NvU64)kHz * 1000;
    return t;
}

int main(void)
{
    /* the modes of an EDID: VIC 97, 102, 16 at 60 Hz, VIC 93, 32 at 24 Hz */
    const NvModeTimings uhd60 = mode(594000, 3840, 4016, 4104, 4400, 2160, 2168, 2178, 2250);
    const NvModeTimings dci60 = mode(594000, 4096, 4184, 4272, 4400, 2160, 2168, 2178, 2250);
    const NvModeTimings fhd60 = mode(148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125);
    const NvModeTimings uhd24 = mode(297000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250);
    const NvModeTimings fhd24 = mode(74250, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 1125);
    const struct { const char *what; NvModeTimings base; NvU32 kHz48, kHz47952, kHzNtsc; } made[] = {
        { "3840x2160 of 60 Hz", uhd60, 475200, 474725, 593407 },
        { "4096x2160 of 60 Hz", dci60, 475200, 474725, 593407 },
        { "1920x1080 of 60 Hz", fhd60, 118800, 118681, 148352 },
        { "3840x2160 of 24 Hz", uhd24, 594000, 593407, 296703 },
        { "1920x1080 of 24 Hz", fhd24, 148500, 148352, 74176 },
    };
    unsigned int i;

    for (i = 0; i < sizeof(made) / sizeof(made[0]); i++) {
        const NvModeTimings ntsc = at(made[i].base, made[i].kHzNtsc);
        NvModeTimings m = at(made[i].base, made[i].kHz48);
        CHECK(nvHadesIs48HzOf(&m, &made[i].base), made[i].what);
        CHECK(nvHadesIs48HzOf(&m, &ntsc), "... of its 1000/1001 variant too");
        m = at(made[i].base, made[i].kHz47952);
        CHECK(nvHadesIs48HzOf(&m, &made[i].base), "... at 47.952 Hz");
        CHECK(nvHadesIs48HzOf(&m, &ntsc), "... of its 1000/1001 variant");
        /* the mode itself, which the EDID lists, is none of this */
        CHECK(!nvHadesIs48HzOf(&made[i].base, &made[i].base), "the mode of the EDID is not 48 Hz");
    }

    {
        const NvModeTimings good = at(uhd60, 475200);
        NvModeTimings m, b;
        /* other rates of the same timing */
        const NvU32 other[] = { 0, 297000, 470000, 474000, 475500, 480000, 495000, 594000 };
        for (i = 0; i < sizeof(other) / sizeof(other[0]); i++) {
            m = at(uhd60, other[i]);
            CHECK(!nvHadesIs48HzOf(&m, &uhd60), "a rate that is not 48 or 47.952 Hz");
        }
        /* bases at other rates */
        b = at(uhd60, 495000);
        CHECK(!nvHadesIs48HzOf(&good, &b), "a base of 50 Hz");
        b = at(uhd60, 297000);
        CHECK(!nvHadesIs48HzOf(&good, &b), "a base of 30 Hz");
        b = at(uhd60, 1188000);
        CHECK(!nvHadesIs48HzOf(&good, &b), "a base of 120 Hz");
        /* another timing in any one of its values */
#define ONE(field, d, what)                                                                                      \
        m = good; m.field = (m.field + (d));                                                                     \
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), what)
        ONE(hVisible, -8, "another width");
        ONE(hSyncStart, 8, "another front porch");
        ONE(hSyncEnd, 8, "another sync width");
        ONE(vVisible, -8, "another height");
        ONE(vSyncStart, 1, "another vertical front porch");
        ONE(vSyncEnd, 1, "another vertical sync width");
        m = good; m.hSyncNeg = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "another horizontal polarity");
        m = good; m.vSyncNeg = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "another vertical polarity");
        /* totals that keep the rate at 48 Hz */
        m = mode(475200, 3840, 4016, 4104, 4125, 2160, 2168, 2178, 2400);
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "other totals at 48 Hz");
        m = mode(594000, 3840, 5116, 5204, 5500, 2160, 2168, 2178, 2250);
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "the 48 Hz mode of CTA-861 where the EDID has no 24 Hz mode");
        /* interlaced, double scan, frame packed */
        m = good; m.interlaced = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "interlaced");
        m = good; m.doubleScan = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "double scan");
        m = good; m.hdmi3D = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&m, &uhd60), "frame packed");
        b = uhd60; b.interlaced = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&good, &b), "an interlaced base");
        b = uhd60; b.hdmi3D = NV_TRUE;
        CHECK(!nvHadesIs48HzOf(&good, &b), "a frame packed base");
        /* no timing at all */
        memset(&m, 0, sizeof(m));
        CHECK(!nvHadesIs48HzOf(&m, &m), "nothing is no mode");
        CHECK(!nvHadesIs48HzOf(&good, &m), "nothing is no base");
    }

    printf("%d checks, %d failures\n%s\n", checks, fails, fails ? "FAILED" : "PASSED");
    return fails ? 1 : 0;
}
