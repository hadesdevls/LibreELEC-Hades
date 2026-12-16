# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Python3-9927, socketmodule.c: the IPv4 answer used even when the lookup of both families came in time. dns_test.py,
# IPv6 off: "both answered: the same answer as before" fails.
PAIRS = [('''    if (lookup->finished) {
        /* the answer of both families, or its error, as before */''', '''    if (lookup->finished && ipv4 == NULL) {
        /* the answer of both families, or its error, as before */''')]
