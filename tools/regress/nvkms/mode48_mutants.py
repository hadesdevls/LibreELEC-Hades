# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The mutants of mode48_test.c (run-nvkms.sh, stage mode48hz): each one changes one rule of nvHadesIs48HzOf() in a copy
# of src/nvidia-modeset/include/nvkms-hades-48hz.h, and the test must fail on it with exactly that many failed checks.
#   mode48_mutants.py list               the names, one a line, with their counts ("<name> <count>")
#   mode48_mutants.py <name> <out.py>    the edit of that mutant, as rg_edit takes it (PAIRS)
import sys

MUTANTS = {
    # any rate of the timing is taken
    'any-rate': (13, [('    if (!nvHadesRateIsNear(pMode, 47952, 48000) ||\n', '    if (\n')]),
    # 48 Hz only, not 47.952
    'no-ntsc': (10, [('nvHadesRateIsNear(pMode, 47952, 48000)', 'nvHadesRateIsNear(pMode, 48000, 48000)')]),
    # a base of any rate
    'any-base': (12, [('nvHadesRateIsNear(pBase, 59940, 60000)', 'nvHadesRateIsNear(pBase, 0, 900000)')]),
    # no base of 24 Hz
    'no-24': (8, [('nvHadesRateIsNear(pBase, 23976, 24000)', 'nvHadesRateIsNear(pBase, 24, 24)')]),
    # no base of 60 Hz
    'no-60': (12, [('nvHadesRateIsNear(pBase, 59940, 60000)', 'nvHadesRateIsNear(pBase, 60, 60)')]),
    # 1 Hz to spare
    'wide': (4, [('(lowHz1k - 10)', '(lowHz1k - 1000)'), ('(highHz1k + 10)', '(highHz1k + 1000)')]),
    # the porches not compared
    'porches': (1, [('           pMode->hSyncStart == pBase->hSyncStart &&\n', '')]),
    # the totals not compared
    'totals': (1, [('           pMode->hTotal     == pBase->hTotal     &&\n', ''),
                   ('           pMode->vTotal     == pBase->vTotal     &&\n', '')]),
    # the polarity not compared
    'polarity': (1, [('           pMode->hSyncNeg   == pBase->hSyncNeg   &&\n', '')]),
    # interlaced taken
    'interlaced': (1, [('    if (pMode->interlaced || ', '    if (')]),
    # frame packed taken
    'frame-packed': (1, [('pMode->hdmi3D ||', '0 ||')]),
    # no timing taken for one
    'nothing': (1, [('(total != 0) &&', '1 &&')]),
}

if __name__ == '__main__':
    if sys.argv[1] == 'list':
        for name, (count, _) in MUTANTS.items():
            print(name, count)
    else:
        with open(sys.argv[2], 'w', encoding='utf-8') as out:
            out.write('PAIRS = %r\n' % (MUTANTS[sys.argv[1]][1],))
