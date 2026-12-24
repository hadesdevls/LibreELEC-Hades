# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The users and groups that the recipes make (add_user and add_group of config/functions): two names with one number are
# one user to the kernel, and what each of the two was shut away from is then open to the other. Neither the build nor the
# image says so: each recipe writes its own lines, and they are put together.
# Usage: users_check.py TREE
import os
import re
import sys

tree = sys.argv[1]
names = {'user': {}, 'group': {}}
for folder in ('packages', 'projects/Generic'):
    for at, _, files in os.walk(os.path.join(tree, folder)):
        for f in files:
            # (the recipes, and the pieces that some of them take their steps from)
            if f != 'package.mk' and not f.endswith('.inc'):
                continue
            path = os.path.join(at, f)
            for line in open(path, encoding='utf-8', errors='replace'):
                said = re.match(r'\s*add_(user|group)\s+(.*)', line)
                if not said:
                    continue
                words = [w.strip('"\'') for w in re.findall(r'"[^"]*"|\'[^\']*\'|\S+', said.group(2))]
                number = words[2 if said.group(1) == 'user' else 1]
                if not number.isdigit():
                    sys.exit('BAD %s: a number that cannot be read: %s' % (os.path.relpath(path, tree), line.strip()))
                names[said.group(1)].setdefault(int(number), {}).setdefault(words[0], os.path.relpath(path, tree))

bad = 0
for kind, all_of in names.items():
    for number, who in sorted(all_of.items()):
        if len(who) > 1:
            bad += 1
            print('WRONG %s %d is %s' % (kind, number, ' and '.join('%s (%s)' % one for one in sorted(who.items()))))
print('%d users and %d groups, %d numbers with two names' % (len(names['user']), len(names['group']), bad))
sys.exit(1 if bad or len(names['user']) < 5 else 0)
