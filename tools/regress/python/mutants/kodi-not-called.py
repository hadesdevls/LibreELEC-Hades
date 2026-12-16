# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Kodi, PythonInvoker.cpp: the setting off sets 50, not 0. kodi_delay_src.py: "SetResolutionDelay(0) when the setting
# is off" fails.
PAIRS = [('!KODI::PYTHON::SetResolutionDelay(0))', '!KODI::PYTHON::SetResolutionDelay(50))')]
