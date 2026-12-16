# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Kodi, HadesResolutionDelay.h: the delay set on the socket module, which socket.getaddrinfo() does not read.
# kodi_delay_test.cpp: "the socket module that the add-on imports afterwards: 0" fails.
PAIRS = [('PyImport_ImportModule("_socket")', 'PyImport_ImportModule("socket")')]
