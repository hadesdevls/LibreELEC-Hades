/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * bdlivenet_test.c: the C side of the test of BD-Live's address table (bdlive_net.c of libbluray with the patches
 * of the recipe), for bdlivenet_check.py:
 *   C-BLOCKS a.b.c.0-w.x.y.255   each run of blocks of 256 addresses that the rule refuses (every range of the table
 *                                is a /24 or wider, so the first and the last address of a block say for all of it;
 *                                a block where they differ is a failed check)
 *   C-PROBE i a.b.c.d refused|allowed why   the address that hades-bdj-netwall sends to for range i
 *   C-INTERNET a.b.c.d refused|allowed      the address it must reach (BDLIVE_PROBE_INTERNET)
 *   C-IPV6 refused|allowed                  an IPv6 address of the Internet (2001:4860::1)
 * The rule is the one without the subnets of a system (local NULL): the table alone.
 */

#include "bdlive_net.h"

#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>

static void dotted(uint32_t a, char *buf, size_t len)
{
    snprintf(buf, len, "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
}

int main(void)
{
    static const uint8_t v6[16] = { 0x20, 0x01, 0x48, 0x60, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    uint32_t block, start = 0;
    int in = 0, fails = 0;
    unsigned i, n, runs = 0;
    char a[16], b[16];
    const char *why;

    for (block = 0; block <= 0xffffffu; block++) {
        uint32_t first = block << 8, last = first | 255u;
        int r0 = bdlive_ipv4_refusal(first, NULL) != NULL, r1 = bdlive_ipv4_refusal(last, NULL) != NULL;
        if (r0 != r1) {
            dotted(first, a, sizeof(a));
            printf("FAIL the block of %s is refused in part\n", a);
            fails++;
        }
        if (r0 && !in) {
            start = first;
            in = 1;
        }
        if (!r0 && in) {
            dotted(start, a, sizeof(a));
            dotted(first - 1, b, sizeof(b));
            printf("C-BLOCKS %s-%s\n", a, b);
            runs++;
            in = 0;
        }
    }
    if (in) {
        dotted(start, a, sizeof(a));
        printf("C-BLOCKS %s-255.255.255.255\n", a);
        runs++;
    }
    n = bdlive_refused4_count();
    for (i = 0; i < n; i++) {
        uint32_t p = bdlive_refused4_probe(i, &why);
        dotted(p, a, sizeof(a));
        printf("C-PROBE %u %s %s %s\n", i, a, bdlive_ipv4_refusal(p, NULL) ? "refused" : "allowed", why);
    }
    why = NULL;
    if (bdlive_refused4_probe(n, &why) != 0 || why != NULL) {
        printf("FAIL bdlive_refused4_probe(%u) gives an address past the table\n", n);
        fails++;
    }
    dotted(BDLIVE_PROBE_INTERNET, a, sizeof(a));
    printf("C-INTERNET %s %s\n", a, bdlive_ipv4_refusal(BDLIVE_PROBE_INTERNET, NULL) ? "refused" : "allowed");
    printf("C-IPV6 %s\n", bdlive_addr_refusal(AF_INET6, v6, NULL) ? "refused" : "allowed");
    printf("C-DONE %u runs of blocks, %u ranges, %d failed\n", runs, n, fails);
    return fails ? 1 : 0;
}
