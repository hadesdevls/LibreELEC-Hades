# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage scenebright) of tools/dvbridge/dvbridge_placebo.c: the strength of a scene given to SDR too, whatever its
# white. scenebright_test must fail its check of SDR.
PAIRS = [
    ('    if (!sdr && !params->inverse_tone_mapping && params->tone_mapping_function == &pl_tone_map_spline &&\n'
     '        m->peak >= DVBRIDGE_SCENE_ADAPTATION_PEAK && ',
     '    if (!params->inverse_tone_mapping && params->tone_mapping_function == &pl_tone_map_spline &&\n'
     '        (sdr || m->peak >= DVBRIDGE_SCENE_ADAPTATION_PEAK) && '),
]
