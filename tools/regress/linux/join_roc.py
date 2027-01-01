#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The channel that MediaTek's mt7921e and mt7925e keep for a join (linux-9911); see run-linux.sh, stage joinroc.

join_roc.py patch <source>             what the patches of the recipe in $RG_TREE change in the two drivers, in the order of
                                       scripts/unpack, with -F0
join_roc.py check <source> [<mutant>]  join_roc_test.c with the code of each driver cut out of it. <mutant>: one of MUTANTS made
                                       first, in both (status 2 where its text is not there exactly once)
join_roc.py mutants                    their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import dp_hdr10plus as recipe  # noqa: E402

D = 'drivers/net/wireless/mediatek/mt76/'
DRIVERS = {'mt7921': '&mvif', 'mt7925': '&mvif.bss_conf'}
FILES = tuple(D + n + '/main.c' for n in DRIVERS)
FUNCTIONS = ('roc_iter', 'roc_work', 'abort_roc', 'set_roc', 'roc_of_join', 'mgd_prepare_tx', 'mgd_complete_tx')
KEPT = '\t\tmvif->roc_join_held = N_roc_of_join(vif, info);\n'

MUTANTS = (  # (N: the driver)
    ('kept-as-the-join-is-complete', '\tif (info->success && N_roc_of_join(vif, info))\n\t\treturn;\n',
     '\tif (info->success && N_roc_of_join(vif, info)) {\n\t\tmvif->roc_join_held = true;\n\t\treturn;\n\t}\n'),
    ('never-kept', KEPT, '\t\tmvif->roc_join_held = false;\n'),
    ('any-frame-kept', KEPT, '\t\tmvif->roc_join_held = true;\n'),
    ('refused-kept', '\tif (info->success && N_roc_of_join(', '\tif (N_roc_of_join('),
    ('its-end-not-noted', '\tmvif->roc_join_held = false;\n\tN_mcu_abort_roc(', '\tN_mcu_abort_roc('),
    ('that-of-another-taken', ' N_ROC_REQ_JOIN))\n' + KEPT, ' N_ROC_REQ_JOIN) || true)\n' + KEPT),
    ('the-work-before-the-mutex', '\tmt792x_mutex_acquire(phy->dev);\n\tif (!test_and_clear_bit(MT76_STATE_ROC, &phy->mt76->state)) {\n'
     '\t\tmt792x_mutex_release(phy->dev);\n\t\treturn;\n\t}\n',
     '\tif (!test_and_clear_bit(MT76_STATE_ROC, &phy->mt76->state))\n\t\treturn;\n\n\tmt792x_mutex_acquire(phy->dev);\n'),
    ('no-reassociation', '\t       (info->subtype == IEEE80211_STYPE_ASSOC_REQ ||\n\t\tinfo->subtype == IEEE80211_STYPE_REASSOC_REQ);',
     '\t       (info->subtype == IEEE80211_STYPE_ASSOC_REQ);'),
)


def of(name, text):
    """the text of a mutant for this driver"""
    text = re.sub(r'\bN_ROC_REQ', '%s_ROC_REQ' % name.upper(), text)
    return re.sub(r'(?<![A-Z_])N_(?=[a-z])', name + '_', text).replace(' %s_ROC_REQ_JOIN)' % name.upper(),
                                                                      '\t\t\t    %s_ROC_REQ_JOIN)' % name.upper())


def run(name, text, tmp):
    body = '\n'.join(recipe.func(text, '%s_%s' % (name, x)) for x in FUNCTIONS)
    event = recipe.func(text, name + '_mac_sta_event')
    i = event.index('\tif (mvif->roc_join_held && !sta->tdls &&')
    for f, what in (('roc.inc', body), ('event.inc', event[i:event.index('\n\t}\n', i) + 4])):
        with open(os.path.join(tmp, f), 'w', encoding='utf-8') as h:
            h.write(what)
    r = subprocess.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-I', tmp, '-DDRIVER="%s"' % name, '-DCONF=' + DRIVERS[name],
                        '-DMLO=%d' % (name == 'mt7925'), '-DPREPARE=%s_mgd_prepare_tx' % name,
                        '-DCOMPLETE=%s_mgd_complete_tx' % name, '-DWORK=%s_roc_work' % name, '-DSET_ROC=%s_set_roc' % name,
                        '-o', os.path.join(tmp, 't'), os.path.join(HERE, 'join_roc_test.c')],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print('FAILED not built: ' + r.stdout.decode(errors='replace')[:3000])
        return 1, 1
    r = subprocess.run([os.path.join(tmp, 't')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
    out = r.stdout.decode(errors='replace').strip()
    print(out)
    last = re.search(r'^checks (\d+) failed (\d+)$', out, re.M)
    if not last or (r.returncode != 0) != (last.group(2) != '0'):
        print('FAILED no verdict, exit %d' % r.returncode)
        return 1, 1
    return int(last.group(1)), int(last.group(2))


def check(src, mutant):
    checks = failed = 0
    for name in DRIVERS:
        text = open(os.path.join(src, D, name, 'main.c'), encoding='utf-8', errors='surrogateescape').read()
        if mutant:
            m = [x for x in MUTANTS if x[0] == mutant]
            if len(m) != 1 or text.count(of(name, m[0][1])) != 1:
                print('MUTANT %s cannot be made' % mutant)
                sys.exit(2)
            text = text.replace(of(name, m[0][1]), of(name, m[0][2]))
        with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
            c, f = run(name, text, tmp)
        if mutant and not f:
            print('MUTANT %s not seen on %s' % (mutant, name))
            sys.exit(0)
        checks, failed = checks + c, failed + f
    print('join roc: %d checks, %d failed' % (checks, failed))
    sys.exit(1 if failed else 0)


if len(sys.argv) == 3 and sys.argv[1] == 'patch':
    recipe.patch(sys.argv[2], FILES, 'static bool mt7925_roc_of_join(', 'keep the channel of a join')
elif len(sys.argv) in (3, 4) and sys.argv[1] == 'check':
    check(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
elif len(sys.argv) == 2 and sys.argv[1] == 'mutants':
    print('\n'.join(m[0] for m in MUTANTS))
else:
    sys.exit(__doc__)
