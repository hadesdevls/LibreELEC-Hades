# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# What hades-meter takes of ArgyllCMS, and the lists that have to say the same in two places.
# Usage: lists_check.py PACKAGE ARGYLL (its source, with the patches) KODI (measure/; or nothing there) COMPILER [OPTION...]
import os
import re
import subprocess
import sys

from bench import Checks

package, argyll, kodi = (os.path.realpath(a) for a in sys.argv[1:4])
compiler = sys.argv[4:]
check = Checks()
read = lambda path: open(path, encoding='utf-8', errors='replace').read()

# ---- the files of ArgyllCMS that are in the program: these and no other, each read and with its licence
TAKEN = {
    'cgats/cgats.h': 'MIT', 'cgats/pars.h': 'MIT', 'numlib/numsup.h': 'GPL2', 'xicc/xspect.h': 'GPL2',
    'spectro/colorhug.c': 'GPL2', 'spectro/colorhug.h': 'GPL2', 'spectro/conv.h': 'GPL2', 'spectro/dev.h': 'GPL2',
    'spectro/disptechs.h': 'GPL2', 'spectro/hidio.h': 'GPL2', 'spectro/i1d3.c': 'GPL2', 'spectro/i1d3.h': 'GPL2',
    'spectro/icoms.h': 'GPL2', 'spectro/inst.h': 'GPL2', 'spectro/insttypes.h': 'GPL2', 'spectro/iusb.h': 'GPL2',
    'spectro/rspec.h': 'GPL2', 'spectro/sa_conv.h': 'GPL2', 'spectro/spyd2.c': 'GPL2', 'spectro/spyd2.h': 'GPL2',
    'spectro/spydX.c': 'GPL2', 'spectro/spydX.h': 'GPL2',
    'spectro/spydX2.c': 'GPL2', 'spectro/spydX2.h': 'GPL2', 'spectro/usbio.h': 'GPL2', 'spectro/xdg_bds.h': 'MIT',
}
recipe = read(package + '/package.mk')
drivers = re.search(r'^HADES_METER_DRIVERS="([^"]*)"', recipe, re.M).group(1).split()
sources = [argyll + '/spectro/%s.c' % d for d in drivers]
sources += [package + '/sources/' + f for f in os.listdir(package + '/sources') if f.endswith('.c')]
used = set()
for source in sources:
    out = subprocess.run(compiler + ['-M', source], check=True, stdout=subprocess.PIPE).stdout.decode()
    for f in out.replace('\\\n', ' ').split()[1:]:
        f = os.path.realpath(f)
        if f.startswith(argyll + '/'):
            used.add(os.path.relpath(f, argyll))
check('the files of ArgyllCMS are the ones that were read', used == set(TAKEN), sorted(used ^ set(TAKEN)))
for f in sorted(used):
    head = ' '.join(read(argyll + '/' + f)[:4000].replace('*', ' ').split())
    says = ('GPL2' if re.search(r'GNU GENERAL PUBLIC LICENSE Version 2 or later', head) else
            'AGPL' if re.search('AFFERO', head) else
            'MIT' if re.search(r'Permission is hereby granted, free of charge|licensed with an "MIT" free use license:- see the License4', head)
            else 'none')
    check('%s has the licence that was read' % f, says == TAKEN.get(f), says)
mine = ' '.join(read(s) for s in sources[len(drivers):])
check('nothing of the program starts another', not re.search(r'\b(system|popen|exec[lv]\w*|posix_spawn\w*|fork)\s*\(', mine))

# ---- the CIE's table is ArgyllCMS's
numbers = lambda text: [float(v) for v in re.findall(r'(?<![\w.])\d+(?:\.\d+)?(?:[eE][-+]?\d+)?(?![\w.])', text)]
theirs = read(argyll + '/xicc/xspect.c')
theirs = theirs[theirs.index('static xspect ob_CIE_1931_2[3] = {'):]
theirs = numbers(re.sub(r'/\*.*?\*/', '', theirs[theirs.index('{'):theirs.index('\n};')], flags=re.S))
ours = numbers(read(package + '/sources/observer.h').split('= {', 1)[1])
count = 471
check('the table of the observer has its size', len(ours) == 3 * count and len(theirs) >= 3 * count, (len(ours), len(theirs)))
each = len(theirs) // 3
check('and each of its values', all(ours[c * count:(c + 1) * count] == theirs[(c + 1) * each - count:(c + 1) * each] for c in range(3)))

# ---- the meters: what the program looks for, what its user may open, and what the tests are
ids = lambda text, form: sorted(re.findall(form, text))
known = ids(read(package + '/sources/meters.c'), r'\{0x([0-9a-f]{4}), 0x([0-9a-f]{4}), METER_')
rule = read(package + '/udev.d/70-hades-meter.rules')
allowed = ids(rule, r'ATTR\{idVendor\}=="([0-9a-f]{4})", ATTR\{idProduct\}=="([0-9a-f]{4})", GROUP="hadesmeter", MODE="0660"')
check('its user may open the meters that it knows, and no other device', known == allowed and len(known) == 8 and rule.count('GROUP') == 8,
      (known, allowed))
if os.path.isdir(kodi):
    seen = ids(read(kodi + '/measure/Plugged.cpp'), r'\{"([0-9a-f]{4}):([0-9a-f]{4})", "')
    check('the player knows the same ones when they are plugged in', seen == known, (seen, known))

# ---- the units: its user is the one of the recipe, and nothing of it starts by itself
unit, sock = (read(package + '/system.d/hades-meter' + e) for e in ('@.service', '.socket'))
check('its user is one that the recipe makes', re.search(r'^User=(\w+)$', unit, re.M).group(1) == re.search(r'add_user (\w+)', recipe).group(1) and
      re.search(r'^Group=(\w+)$', unit, re.M).group(1) == re.search(r'add_group (\w+)', recipe).group(1))
check('only its socket is there before it is asked', re.findall(r'enable_service (\S+)', recipe) == ['hades-meter.socket'] and
      '[Install]' not in unit and re.search(r'^Accept=yes$', sock, re.M) and re.search(r'^SocketMode=0600$', sock, re.M))
check.end()
