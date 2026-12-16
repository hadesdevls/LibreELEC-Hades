# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Kodi, settings.xml: "Fast name lookups for add-ons" off by default. kodi_delay_src.py: "on by default" fails.
PAIRS = [('''<setting id="network.hadesaddonlookup" type="boolean" label="63150" help="63151">
          <level>3</level>
          <default>true</default>''', '''<setting id="network.hadesaddonlookup" type="boolean" label="63150" help="63151">
          <level>3</level>
          <default>false</default>''')]
