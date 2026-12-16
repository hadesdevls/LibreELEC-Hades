# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutants of HDR10 mapped by its own scene (dvbridge_scene_map.c, and the brightest of the scene so far and of the
# pictures measured ahead that dvbridge_measured.c gives it), for the stage scenes of run-dvbridge-meta.sh: each takes
# out one rule of the mapping.
DIRS = ['tools/dvbridge']
MUTANTS = [
    ('scenes-no-bound', 'tools/dvbridge/dvbridge_scene_map.c',
     [('    const unsigned bound = dvbridge_scene_map_peak_code(picture->static_peak);',
       '    const unsigned bound = 4095;')],
     'scenes', '-', 'the brightest not bounded by the peak of the static metadata'),
    ('scenes-slow-rise', 'tools/dvbridge/dvbridge_scene_map.c',
     [('            s->max = next;\n', '            s->max = next > s->max + 4 ? s->max + 4 : next;\n')],
     'scenes', '-', 'a rise within a scene followed by at most 4 codes a picture, as earlier builds did'),
    ('scenes-falls', 'tools/dvbridge/dvbridge_scene_map.c',
     [('        unsigned next = shown > s->max ? shown : s->max;', '        unsigned next = shown;'),
      ('        if (next > s->max) {', '        if (next != s->max) {')],
     'scenes', '-', 'within a scene the brightest also follows the scene so far down'),
    ('scenes-rise-early', 'tools/dvbridge/dvbridge_scene_map.c',
     [('                const unsigned share = s->max + (a - s->max + k + 1) / (k + 2);',
       '                const unsigned share = a;')],
     'scenes', '-', 'the whole of a light measured ahead taken at once: before the light is there'),
    ('scenes-no-ramp', 'tools/dvbridge/dvbridge_scene_map.c',
     [('            if (a > s->max) {', '            if (a > s->max && k > DVBRIDGE_SCENE_MAP_AHEAD_MAX) {')],
     'scenes', '-', 'no step toward a light measured ahead: the whole rise on the light\'s own picture'),
    ('scenes-peak-floor', 'tools/dvbridge/dvbridge_scene_map.c',
     [('    *max_out = s->max >= bound ? (float)peak_pq(picture->static_peak) : (float)s->max / 4095.0f;',
       '    *max_out = (float)s->max / 4095.0f;')],
     'scenes', '-', 'a scene at the mastering peak mapped from the 12-bit code under the peak'),
    ('scenes-shown-ahead', 'tools/dvbridge/dvbridge_measured.c',
     [('        m->sent.shown_max_pq = shown[1];', '        m->sent.shown_max_pq = shown[1] > m->sent.max_pq ? shown[1] : m->sent.max_pq;')],
     'scenes', '-', 'the brightest of the scene so far taken with the pictures measured ahead of it'),
    ('scenes-avg-every-scene', 'tools/dvbridge/dvbridge_scene_map.c',
     [('        const bool keep = s->present && picture->ahead_cut;', '        const bool keep = false;')],
     'scenes', '-', 'every scene takes its own average, also one that ends within the pictures measured ahead'),
    ('scenes-no-cut-ahead', 'tools/dvbridge/dvbridge_measured.c',
     [('            m->sent.ahead_cut = true;\n', '')],
     'scenes', '-', 'no cut told among the pictures measured ahead'),
    ('scenes-ahead-own', 'tools/dvbridge/dvbridge_measured.c',
     [('            m->sent.ahead_max_pq[m->sent.ahead_n++] = c[1];',
       '            m->sent.ahead_max_pq[m->sent.ahead_n++] = code(m->kept[j].max) < 2081 ? 2081 : code(m->kept[j].max);')],
     'scenes', '-', 'each picture measured ahead told by its own brightest, not by the brightest of the scene up to it'),
]
