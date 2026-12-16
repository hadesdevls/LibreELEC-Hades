// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// pcon_common_test.c: what every driver says in the same way of Dolby Vision through a DisplayPort
// to HDMI converter (drm_dvbridge_pcon.h, as the patches of the recipe make it), on the host: the
// route to the HDMI sink from the port's DPCD and the sink's EDID, the verdict, the list of
// converters, the 47 bytes of DVBRIDGE_DV_CONVERTER_ID with the capabilities that the DPCD declares,
// why a request is refused through a converter, and the InfoFrame SDP that carries an HDMI
// InfoFrame to it. Built by run-linux.sh
// against the header (POLICY_H) with shims of linux/types.h and linux/string.h; prints one line per
// failed check and a summary; status 1 if one failed.
#include <stdio.h>
#include <string.h>

#include POLICY_H

static int checks, failed;

#define CHECK(cond)                                                    \
  do                                                                   \
  {                                                                    \
    ++checks;                                                          \
    if (!(cond))                                                       \
    {                                                                  \
      ++failed;                                                        \
      printf("FAILED line %d: %s\n", __LINE__, #cond);                 \
    }                                                                  \
  } while (0)

#define W_NONE DRM_DVBRIDGE_PCON_WHERE_NONE
#define W_BRANCH DRM_DVBRIDGE_PCON_WHERE_BRANCH
#define W_HIDDEN DRM_DVBRIDGE_PCON_WHERE_HIDDEN

// a list of one converter, for drm_dvbridge_pcon_converter_in(): the one of the kernel is empty
static const struct drm_dvbridge_pcon_converter test_list[] = {
  {.oui = {0x00, 0x1c, 0xf8}, .device_id = {'1', '7', '5', 'I', 'X', 0}, .hw_rev = 0x10,
   .sw_major_rev = 7, .sw_minor_rev = 3, .seen = "test"},
  {.seen = NULL},
};

static struct drm_dvbridge_pcon_id listed_id(void)
{
  struct drm_dvbridge_pcon_id id = {.where = W_BRANCH, .dpcd_rev = 0x14,
                                    .oui = {0x00, 0x1c, 0xf8},
                                    .device_id = {'1', '7', '5', 'I', 'X', 0},
                                    .hw_rev = 0x10, .sw_major_rev = 7, .sw_minor_rev = 3};
  return id;
}

int main(void)
{
  // the route: (branch, downstream port of the HDMI type, HDMI sink, the driver trains FRL, the
  // port can go to 128b/132b, the EDID takes Dolby Vision Standard)
  CHECK(drm_dvbridge_pcon_route(true, true, true, false, false, true) == W_BRANCH);
  CHECK(drm_dvbridge_pcon_route(true, true, true, false, false, false) == W_BRANCH); // no DV: the stream says it
  CHECK(drm_dvbridge_pcon_route(true, false, true, false, false, true) == W_NONE);  // a DP-to-VGA or DVI one
  CHECK(drm_dvbridge_pcon_route(true, true, true, true, false, true) == W_NONE);    // trained to FRL
  CHECK(drm_dvbridge_pcon_route(true, true, true, false, true, true) == W_NONE);    // 128b/132b
  CHECK(drm_dvbridge_pcon_route(true, true, false, false, false, true) == W_NONE);  // a DVI sink
  CHECK(drm_dvbridge_pcon_route(false, false, true, false, false, true) == W_HIDDEN); // the cable
  CHECK(drm_dvbridge_pcon_route(false, false, true, false, false, false) == W_NONE); // a DP monitor's HDMI EDID
  CHECK(drm_dvbridge_pcon_route(false, false, true, false, true, true) == W_NONE);   // 128b/132b
  CHECK(drm_dvbridge_pcon_route(false, false, false, false, false, true) == W_NONE);

  // the verdict: (parameter, where, listed)
  CHECK(drm_dvbridge_pcon_verdict(-1, W_BRANCH, false) == DRM_DVBRIDGE_PCON_UNLISTED);
  CHECK(drm_dvbridge_pcon_verdict(-1, W_BRANCH, true) == DRM_DVBRIDGE_PCON_LISTED);
  CHECK(drm_dvbridge_pcon_verdict(1, W_BRANCH, false) == DRM_DVBRIDGE_PCON_FORCED);
  CHECK(drm_dvbridge_pcon_verdict(1, W_BRANCH, true) == DRM_DVBRIDGE_PCON_LISTED);
  CHECK(drm_dvbridge_pcon_verdict(0, W_BRANCH, true) == DRM_DVBRIDGE_PCON_NONE);
  CHECK(drm_dvbridge_pcon_verdict(1, W_NONE, true) == DRM_DVBRIDGE_PCON_NONE);
  CHECK(drm_dvbridge_pcon_verdict(-1, W_HIDDEN, false) == DRM_DVBRIDGE_PCON_UNLISTED);
  CHECK(!strcmp(drm_dvbridge_pcon_verdict_name(DRM_DVBRIDGE_PCON_NONE), "none"));
  CHECK(!strcmp(drm_dvbridge_pcon_verdict_name(DRM_DVBRIDGE_PCON_UNLISTED), "unlisted"));
  CHECK(!strcmp(drm_dvbridge_pcon_verdict_name(DRM_DVBRIDGE_PCON_LISTED), "listed"));
  CHECK(!strcmp(drm_dvbridge_pcon_verdict_name(DRM_DVBRIDGE_PCON_FORCED), "forced"));
  // the values of the enum property are those of i915's
  CHECK(DRM_DVBRIDGE_PCON_NONE == 0 && DRM_DVBRIDGE_PCON_UNLISTED == 1 &&
        DRM_DVBRIDGE_PCON_LISTED == 2 && DRM_DVBRIDGE_PCON_FORCED == 3);

  // the list: every field, the firmware too; a branch device only; an OUI of zero never
  {
    struct drm_dvbridge_pcon_id id = listed_id();

    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == &test_list[0]);
    CHECK(drm_dvbridge_pcon_converter_listed(&id) == NULL); // the kernel's list is empty
    id.sw_minor_rev = 4;
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == NULL); // another firmware
    id = listed_id();
    id.sw_major_rev = 8;
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == NULL);
    id = listed_id();
    id.hw_rev = 0x11;
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == NULL);
    id = listed_id();
    id.device_id[4] = 'Y';
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == NULL);
    id = listed_id();
    id.oui[2] = 0xf9;
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == NULL);
    id = listed_id();
    id.where = W_HIDDEN; // the identity of a sink, not of a converter
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == NULL);
    id = listed_id();
    id.dpcd_rev = 0x12; // the DPCD revision is not part of it
    CHECK(drm_dvbridge_pcon_converter_in(test_list, &id) == &test_list[0]);
    CHECK(drm_dvbridge_pcon_converter_in(test_list, NULL) == NULL);
  }
  {
    // a list whose entry has an OUI of zero, and a device that gives none
    static const struct drm_dvbridge_pcon_converter zero_list[] = {
      {.seen = "zero"},
      {.seen = NULL},
    };
    struct drm_dvbridge_pcon_id id = {.where = W_BRANCH};

    CHECK(drm_dvbridge_pcon_converter_in(zero_list, &id) == NULL);
  }
  {
    // an OUI of all ones, as a DPCD that nobody filled in reads, names no maker either (linux-9880);
    // one that is not all ones still matches
    static const struct drm_dvbridge_pcon_converter ones_list[] = {
      {.oui = {0xff, 0xff, 0xff}, .device_id = {'1', '7', '5', 'I', 'X', 0}, .hw_rev = 0x10,
       .sw_major_rev = 7, .sw_minor_rev = 3, .seen = "all ones"},
      {.oui = {0xff, 0xff, 0xfe}, .device_id = {'1', '7', '5', 'I', 'X', 0}, .hw_rev = 0x10,
       .sw_major_rev = 7, .sw_minor_rev = 3, .seen = "not all ones"},
      {.seen = NULL},
    };
    struct drm_dvbridge_pcon_id id = listed_id();

    id.oui[0] = id.oui[1] = id.oui[2] = 0xff;
    CHECK(drm_dvbridge_pcon_converter_in(ones_list, &id) == NULL);
    id.oui[2] = 0xfe;
    CHECK(drm_dvbridge_pcon_converter_in(ones_list, &id) == &ones_list[1]);
  }

  // DVBRIDGE_DV_CONVERTER_ID: 47 bytes in the order of the header, in its second format
  {
    struct drm_dvbridge_pcon_id id = listed_id();
    u8 b[DRM_DVBRIDGE_PCON_ID_SIZE + 1];
    static const u8 want[16] = {2, 1, 0x14, 0x00, 0x1c, 0xf8, '1', '7', '5', 'I', 'X', 0,
                                0x10, 7, 3, 1};
    int i;

    CHECK(DRM_DVBRIDGE_PCON_ID_SIZE == 47);
    CHECK(DRM_DVBRIDGE_PCON_ID_FORMAT == 2);
    CHECK(DRM_DVBRIDGE_PCON_CAPS_SIZE == 15 && DRM_DVBRIDGE_PCON_PORTS_SIZE == 16);
    id.flags = DRM_DVBRIDGE_PCON_ID_ON_BOARD | 0x80; // a bit that is not defined is not given
    for (i = 0; i < DRM_DVBRIDGE_PCON_CAPS_SIZE; i++)
      id.caps[i] = 0x40 + i;
    for (i = 0; i < DRM_DVBRIDGE_PCON_PORTS_SIZE; i++)
      id.ports[i] = 0x80 + i;
    memset(b, 0xee, sizeof(b));
    drm_dvbridge_pcon_id_pack(&id, b);
    CHECK(!memcmp(b, want, sizeof(want)));
    CHECK(b[0] == DRM_DVBRIDGE_PCON_ID_FORMAT);
    CHECK(b[1] == W_BRANCH);
    CHECK(b[15] == DRM_DVBRIDGE_PCON_ID_ON_BOARD);
    CHECK(b[16] == 0x40 && b[30] == 0x4e && !memcmp(&b[16], id.caps, 15));  // DPCD 0x000-0x00E
    CHECK(b[31] == 0x80 && b[46] == 0x8f && !memcmp(&b[31], id.ports, 16)); // DPCD 0x080-0x08F
    CHECK(b[47] == 0xee); // nothing past them
  }

  // the capabilities in the identity (drm_dvbridge_pcon_id_caps()): the receiver capabilities as
  // they are; of the downstream ports what the receiver capabilities declare, as
  // drm_dp_read_downstream_info() reads it, and the rest zero, whatever the driver read past it
  {
    static const u8 zero[DRM_DVBRIDGE_PCON_PORTS_SIZE];
    // DPCD 1.4, HBR3, four lanes; 0x005: a downstream port; 0x007: one port, and the OUI
    u8 caps[DRM_DVBRIDGE_PCON_CAPS_SIZE] = {0x14, 0x1e, 0xc4, 0x81, 0x01, 0x01, 0x01, 0x81};
    u8 ports[DRM_DVBRIDGE_PCON_PORTS_SIZE];
    struct drm_dvbridge_pcon_id id, other;
    u8 a[DRM_DVBRIDGE_PCON_ID_SIZE], b[DRM_DVBRIDGE_PCON_ID_SIZE];
    int i;

    for (i = 0; i < DRM_DVBRIDGE_PCON_PORTS_SIZE; i++)
      ports[i] = 0xa0 + i;
    // a branch device of DPCD 1.4, one port without detailed capabilities: one byte
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.caps, caps, sizeof(caps)));
    CHECK(id.ports[0] == 0xa0 && !memcmp(&id.ports[1], zero, 15));
    // two ports: two bytes
    caps[7] = 0x82;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(id.ports[0] == 0xa0 && id.ports[1] == 0xa1 && !memcmp(&id.ports[2], zero, 14));
    // one port with detailed capabilities: four bytes
    caps[5] = 0x11;
    caps[7] = 0x81;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, ports, 4) && !memcmp(&id.ports[4], zero, 12));
    // four ports with detailed capabilities: all 16; five: still 16
    caps[7] = 0x84;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, ports, 16));
    caps[7] = 0x85;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, ports, 16));
    // fifteen ports without detailed capabilities: fifteen bytes
    caps[5] = 0x01;
    caps[7] = 0x8f;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, ports, 15) && id.ports[15] == 0);
    // a downstream port declared, but no port counted: nothing
    caps[7] = 0x80;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, zero, 16));
    // no branch device: nothing of the ports, the receiver capabilities as they are
    caps[5] = 0x00;
    caps[7] = 0x81;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, zero, 16) && !memcmp(id.caps, caps, sizeof(caps)));
    // a branch device of DPCD 1.0: nothing of the ports; of DPCD 1.1: its port
    caps[5] = 0x01;
    caps[0] = 0x10;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(!memcmp(id.ports, zero, 16));
    caps[0] = 0x11;
    memset(&id, 0xee, sizeof(id));
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    CHECK(id.ports[0] == 0xa0 && !memcmp(&id.ports[1], zero, 15));

    // the same converter twice, the same bytes; what a driver read past the declared ports changes
    // nothing; the same identity with other capabilities, other bytes
    caps[0] = 0x14;
    id = listed_id();
    other = listed_id();
    drm_dvbridge_pcon_id_caps(&id, caps, ports);
    ports[5] = 0x55;
    drm_dvbridge_pcon_id_caps(&other, caps, ports);
    drm_dvbridge_pcon_id_pack(&id, a);
    drm_dvbridge_pcon_id_pack(&other, b);
    CHECK(!memcmp(a, b, sizeof(a)));
    caps[1] = 0x14; // HBR2
    drm_dvbridge_pcon_id_caps(&other, caps, ports);
    drm_dvbridge_pcon_id_pack(&other, b);
    CHECK(memcmp(a, b, sizeof(a)) != 0 && !memcmp(a, b, 16));
    caps[1] = 0x1e;
    ports[0] = 0x0b; // another type of the one port
    drm_dvbridge_pcon_id_caps(&other, caps, ports);
    drm_dvbridge_pcon_id_pack(&other, b);
    CHECK(memcmp(a, b, sizeof(a)) != 0 && !memcmp(a, b, 31));
  }

  // why a request is refused through a converter
  {
    struct drm_dvbridge_pcon_request r = {0};

    CHECK(drm_dvbridge_pcon_refused_why(&r) == NULL);
    r.converts = true;
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "convert"));
    r = (struct drm_dvbridge_pcon_request){.mst = true, .converts = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "MST"));
    r = (struct drm_dvbridge_pcon_request){.dsc = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "DSC"));
    r = (struct drm_dvbridge_pcon_request){.low_latency = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "Low-Latency"));
    r = (struct drm_dvbridge_pcon_request){.hdmi14b = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) != NULL);
    r = (struct drm_dvbridge_pcon_request){.hdr10t = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "HDR"));
    r = (struct drm_dvbridge_pcon_request){.hdr10plus = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "HDR10+"));
    r = (struct drm_dvbridge_pcon_request){.no_packets = true};
    CHECK(drm_dvbridge_pcon_refused_why(&r) && strstr(drm_dvbridge_pcon_refused_why(&r), "packet"));
  }

  // the InfoFrame SDP
  {
    // an AVI InfoFrame: type 0x82, version 2, length 13, checksum, 13 payload bytes
    u8 avi[17] = {0x82, 0x02, 0x0d, 0x5a, 0x10, 0x28, 0x00, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x77};
    // the Dolby vendor InfoFrame: type 0x81, version 1, length 27; OUI 00-D0-46; the last byte zero
    u8 dv[31] = {0x81, 0x01, 0x1b, 0x00, 0x46, 0xd0, 0x00, 0x03};
    u8 h[4], d[28];
    size_t n;

    n = drm_dvbridge_pcon_sdp(avi, sizeof(avi), h, d, sizeof(d));
    CHECK(n == 2 + 13);
    CHECK(h[0] == 0 && h[1] == 0x82 && h[2] == 0x1d && h[3] == 0x4c);
    CHECK(d[0] == 0x02 && d[1] == 0x0d);
    CHECK(!memcmp(&d[2], &avi[4], 13)); // the payload, without the checksum
    CHECK(d[15] == 0 && d[27] == 0);    // the rest is zero

    dv[29] = 0x5a; // a payload byte that fits
    n = drm_dvbridge_pcon_sdp(dv, sizeof(dv), h, d, sizeof(d));
    CHECK(n == 2 + 26); // 26 of the 27: the last one is reserved and zero
    CHECK(h[1] == 0x81 && d[0] == 0x01 && d[1] == 0x1b);
    CHECK(d[2] == 0x46 && d[3] == 0xd0 && d[4] == 0x00 && d[5] == 0x03 && d[27] == 0x5a);
    dv[30] = 0x01; // the last byte not zero: it does not fit
    CHECK(drm_dvbridge_pcon_sdp(dv, sizeof(dv), h, d, sizeof(d)) == 0);
    dv[30] = 0;
    CHECK(drm_dvbridge_pcon_sdp(dv, 30, h, d, sizeof(d)) == 0); // shorter than its length says
    CHECK(drm_dvbridge_pcon_sdp(dv, 3, h, d, sizeof(d)) == 0);  // no header
    CHECK(drm_dvbridge_pcon_sdp(dv, sizeof(dv), h, d, 1) == 0); // no room
    CHECK(drm_dvbridge_pcon_sdp(dv, sizeof(dv), h, d, sizeof(d)) == 28);
  }

  printf("pcon common: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
