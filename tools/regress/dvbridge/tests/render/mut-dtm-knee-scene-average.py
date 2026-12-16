# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for dtm_test.c (rg_edit): the CIE Y average of a scene (map_scene(),
# where libplacebo puts the spline's knee) taken from the scene's own average, as measured, instead of where
# libplacebo puts the knee of a film whose peak is the scene's brightest: the spline draws the scene unlike that film.
PAIRS = [
    ('    source->hdr.avg_pq_y = knee * p->scene.max_pq;\n',
     '    source->hdr.avg_pq_y = p->scene.avg_pq;\n'),
]
