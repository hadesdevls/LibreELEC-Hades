# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Python3-9927, socketmodule.c: no resolution delay; the lookup of both families is waited for (the IPv4 answer never
# used). dns_test.py, IPv6 off: "no AAAA answer: getaddrinfo() gives the IPv4 address at once" fails.
PAIRS = [('''pthread_cond_timedwait(&lookup->answered, &lookup->mutex,
                                         &until) == 0''', 'pthread_cond_wait(&lookup->answered, &lookup->mutex) == 0')]
