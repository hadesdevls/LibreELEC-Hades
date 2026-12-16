# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): settings.xml: the trim pass for an HDR display off by default
PAIRS = [
    ('      <setting id="videoscreen.hadesdvtrimpasshdr" type="boolean" label="60350" help="60351">\n        <requirement>\n          <and>\n            <condition>HAVE_GBM</condition>\n            <condition>HAS_GLES</condition>\n          </and>\n        </requirement>\n        <level>3</level>\n        <default>true</default>\n',
     '      <setting id="videoscreen.hadesdvtrimpasshdr" type="boolean" label="60350" help="60351">\n        <requirement>\n          <and>\n            <condition>HAVE_GBM</condition>\n            <condition>HAS_GLES</condition>\n          </and>\n        </requirement>\n        <level>3</level>\n        <default>false</default>\n'),
]
