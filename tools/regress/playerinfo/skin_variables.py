# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
"""skin_variables.py <Variables.xml of Estuary> <Variables.xml of the Hades skin> <page>...: the pages of the player
information are the ones of Estuary in the Hades skin too, with variables of its own. A variable of Hades (Hades...) that both
skins have must have the same values in the two, in the same order, and each one that a page uses must be in the Hades skin: a
reason that only Estuary knows leaves the page of the other with a sentence that says less."""
import re
import sys
from xml.etree import ElementTree as ET


def variables(path):
    return {v.get('name'): [(''.join((x.get('condition') or '').split()), x.text or '') for x in v.findall('value')]
            for v in ET.parse(path).getroot().iter('variable')}


estuary, hades = variables(sys.argv[1]), variables(sys.argv[2])
bad, both = 0, sorted(n for n in set(estuary) & set(hades) if n.startswith('Hades'))
for name in both:
    if estuary[name] != hades[name]:
        bad += 1
        print(f'FAIL {name}: only in Estuary {[x for x in estuary[name] if x not in hades[name]]}, '
              f'only in Hades {[x for x in hades[name] if x not in estuary[name]]}'
              f'{"" if sorted(estuary[name]) != sorted(hades[name]) else ", in another order"}')
used = set()
for page in sys.argv[3:]:
    used |= set(re.findall(r'\$(?:ESC)?VAR\[(Hades\w+)', open(page, encoding='utf-8').read()))
for name in sorted(used - set(hades)):
    bad += 1
    print(f'FAIL {name}: a page uses it and the Hades skin does not have it')
if len(both) < 20 or len(used) < 20:
    bad += 1
    print(f'FAIL only {len(both)} variables in both and {len(used)} used by the pages: this looks at the wrong files')
print(f'SKIN-VARIABLES {"FAILED" if bad else "ALL PASSED"}: {len(both)} variables of Hades in both skins, {len(used)} used by the pages')
sys.exit(1 if bad else 0)
