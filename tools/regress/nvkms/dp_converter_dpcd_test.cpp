/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What NVKMS reads of the DPCD of a DisplayPort to HDMI converter (run-nvkms.sh, stage dpconverter):
 * nvHadesDPReadConverter() of nvdp-device.cpp, cut out by dp_converter.py, on DPCDs of converters and displays. In place of
 * the DisplayPort library, a device that answers from a table, or not at all.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>

#include "nvkms-types.h"
#include "nvctassert.h"

namespace DisplayPort {
struct AuxBus { enum status { success, defer, nack }; };
struct Device {
    std::map<unsigned, std::map<unsigned, NvU8> > at;
    unsigned fails, half, calls, tooLong;
    Device() : fails(~0u), half(~0u), calls(0), tooLong(0) {}
    void set(unsigned offset, const NvU8 *p, unsigned n) { for (unsigned i = 0; i < n; i++) at[0][offset + i] = p[i]; }
    AuxBus::status getDpcdData(unsigned offset, NvU8 *buffer, unsigned asked, unsigned *done, unsigned *why)
    {
        calls++;
        tooLong += asked > 16; /* the limit of the library */
        *done = 0;
        if (offset == fails) return AuxBus::nack;
        if (offset == half) asked /= 2;
        for (unsigned i = 0; i < asked; i++) buffer[i] = at[0].count(offset + i) ? at[0][offset + i] : 0;
        *done = asked;
        return AuxBus::success;
    }
};
}
struct _nv_dplibdevice { DisplayPort::Device *device; NvBool isPlugged; };

void *nvkms_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void *nvkms_memset(void *d, NvU8 c, size_t n) { return memset(d, c, n); }

#include "dp_converter_dpcd.inc"

static unsigned checks, failed;
static void check(bool ok, const char *what)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL: the DPCD: %s\n", what);
    }
}

static const NvU8 CAPS[15] = {0x14, 0x1e, 0x84, 0x80, 0x01, 0x11, 0x01, 0x81, 0, 0, 0, 0, 0, 0, 0x80};
static const NvU8 EXTENDED[15] = {0x14, 0x1e, 0xc4, 0x80, 0x01, 0x11, 0x01, 0x81, 1, 0, 0, 0, 0, 0, 0x80};
static const NvU8 PORTS[16] = {0x0b, 0x78, 0x00, 0x05, 9, 8, 7, 6, 5, 4, 3, 2, 1, 2, 3, 4};
static const NvU8 BRANCH_ID[12] = {0x00, 0x1c, 0xf8, '1', '7', '5', 'I', 'X', 0, 0x10, 7, 3};
static const NvU8 SINK_ID[12] = {0x00, 0xe0, 0x91, 'T', 'V', 0, 0, 0, 0, 0x21, 1, 2};
static const NvU8 CONTROL[3] = {0x01, 0x00, 0x02};
static const NvU8 READ = NV_HADES_DP_CONVERTER_READ | NV_HADES_DP_CONVERTER_SST | NV_HADES_DP_CONVERTER_PACKETS;

struct Port {
    NVDpyEvoRec *dpy;
    NVConnectorEvoRec *connector;
    NVDispEvoRec *disp;
    _nv_dplibdevice lib;
    DisplayPort::Device device;
    Port()
    {
        dpy = new NVDpyEvoRec();
        connector = new NVConnectorEvoRec();
        memset(dpy, 0, sizeof(*dpy));
        memset(connector, 0, sizeof(*connector));
        disp = (NVDispEvoRec *)calloc(1, sizeof(*disp));
        dpy->pDispEvo = disp;
        dpy->id = nvNvU32ToDpyId(0x100);
        connector->pDpLibConnector = (NVDPLibConnectorPtr)connector;
        dpy->pConnectorEvo = connector;
        lib.device = &device;
        lib.isPlugged = TRUE;
        dpy->dp.pDpLibDevice = &lib;
        device.set(0x000, CAPS, 15);
        device.set(0x2200, EXTENDED, 15);
        device.set(0x080, PORTS, 16);
        device.set(0x500, BRANCH_ID, 12);
        device.set(0x400, SINK_ID, 12);
        device.set(0x3050, CONTROL, 3);
    }
    ~Port() { delete dpy; delete connector; free(disp); }
    const NvHadesDpConverter &read(NvBool packets = TRUE) { nvHadesDPReadConverter(dpy, packets); return dpy->hadesDpConverter; }
    void rev(NvU8 r) { device.at[0][0] = r; }
    void branch(bool b) { device.at[0][5] = device.at[0][0x2205] = b ? 0x11 : 0x00; }
    bool nothing() const
    {
        static const NvHadesDpConverter none = {};
        return memcmp(&dpy->hadesDpConverter, &none, sizeof(none)) == 0;
    }
};

int main(void)
{
    {
        Port p;
        const NvHadesDpConverter &c = p.read();
        check(c.flags == (READ | NV_HADES_DP_CONVERTER_CONTROL_READ), "a converter that declares itself is read whole");
        check(memcmp(c.caps, EXTENDED, 15) == 0, "with its extended capabilities where it says that they are there");
        check(memcmp(c.ports, PORTS, 16) == 0 && memcmp(c.id, BRANCH_ID, 12) == 0 && memcmp(c.control, CONTROL, 3) == 0,
              "its ports, its identity and its control registers");
        check(p.device.tooLong == 0, "in reads that the library takes");
        p.device.fails = 0x080;
        NvHadesDpConverter before = c;
        p.device.at[0][0x500] = 0x77;
        p.read();
        check(memcmp(&before, &p.dpy->hadesDpConverter, sizeof(before)) == 0, "a later read that fails leaves what was known, whole");
        p.dpy->dp.pDpLibDevice->isPlugged = FALSE;
        p.read();
        check(p.nothing(), "a display that is gone leaves nothing");
    }
    {
        Port p;
        p.device.at[0][0x0E] = 0;
        check(memcmp(p.read().caps, CAPS, 14) == 0 && p.dpy->hadesDpConverter.caps[14] == 0, "without that bit, the capabilities of 0x000");
    }
    {
        Port p;
        p.device.at[0][0x2200] = 0x12;
        check(memcmp(p.read().caps, CAPS, 15) == 0, "extended ones of an older revision are not taken");
    }
    {
        Port p;
        p.device.half = 0x2200;
        check(memcmp(p.read().caps, CAPS, 15) == 0, "nor half of them");
    }
    {
        Port p;
        p.branch(false);
        const NvHadesDpConverter &c = p.read();
        check(c.flags == READ && memcmp(c.id, SINK_ID, 12) == 0, "a port that declares no branch device: the identity of the display");
        check(c.ports[0] == 0 && c.control[2] == 0, "and no ports nor control registers");
    }
    {
        Port p;
        p.rev(0x12);
        p.device.at[0][0x0E] = 0;
        const NvHadesDpConverter &c = p.read();
        check(c.flags == READ && c.control[2] == 0, "no control registers are read before DPCD 1.3");
    }
    {
        Port p;
        p.device.fails = 0x3050;
        check(p.read().flags == READ, "control registers that do not answer are said not to be read");
    }
    static const unsigned need[] = {0x000, 0x080, 0x500};
    for (unsigned i = 0; i < 3; i++) {
        Port p;
        p.device.fails = need[i];
        p.read();
        check(p.nothing(), "without its capabilities, ports or identity nothing is known");
        Port q;
        q.device.half = need[i];
        q.read();
        check(q.nothing(), "nor with half of one");
    }
    {
        Port p;
        p.rev(0);
        p.read();
        check(p.nothing(), "a DPCD that nobody answers");
    }
    {
        Port p;
        p.read(FALSE);
        check(p.nothing() && p.device.calls == 0, "a GPU without the slots reads nothing");
        p.connector->pDpLibConnector = NULL;
        p.read();
        check(p.nothing() && p.device.calls == 0, "nor the TMDS output of the port");
    }
    {
        Port p;
        p.disp->displayPortMSTIds = nvAddDpyIdToDpyIdList(p.dpy->id, nvEmptyDpyIdList());
        p.read();
        check(p.nothing() && p.device.calls == 0, "nor a display of an MST topology");
        p.disp->displayPortMSTIds = nvEmptyDpyIdList();
        p.dpy->dp.pDpLibDevice = NULL;
        p.read();
        check(p.nothing(), "nor a port without a display");
    }
    printf("%u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
