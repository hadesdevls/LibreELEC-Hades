# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Python3-9927, socketmodule.c: _socket._hades_resolution_delay not read (always 50). dns_test.py, IPv6 off: "the
# delay 0: as before, the same address after the timeouts" fails.
PAIRS = [('        delay = PyLong_AsLong(setting);', '        (void)PyLong_AsLong(setting);')]
