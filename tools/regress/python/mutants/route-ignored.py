# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Python3-9927, socketmodule.c: the IPv4 answer used without a route to it. dns_test.py, a network of IPv6 alone: "AAAA
# 300 ms after A: both families after 300 ms, as before" fails.
PAIRS = [('            int routable = hades_ipv4_routable(ipv4);',
          '            int routable = hades_ipv4_routable(ipv4) || 1;')]
