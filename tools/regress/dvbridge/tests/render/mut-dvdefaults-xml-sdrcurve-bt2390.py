# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage dvdefaults): settings.xml: the curve of Dolby Vision mapped to SDR BT.2390 by default, as before 2.0
PAIRS = [
    ('        <default>3</default> <!-- automatic -->\n        <constraints>\n          <options>\n            <option label="64102">3</option> <!-- automatic -->\n            <option label="59847">1</option> <!-- BT.2390 -->\n',
     '        <default>1</default> <!-- automatic -->\n        <constraints>\n          <options>\n            <option label="64102">3</option> <!-- automatic -->\n            <option label="59847">1</option> <!-- BT.2390 -->\n'),
]
