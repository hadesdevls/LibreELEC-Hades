# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for dtm_test.c (rg_edit): a scene held at the static peak given to
# libplacebo as CIE Y, from the peak the scene map converts, instead of the static metadata themselves (map_scene()).
# The scene map's peak is in double precision where libplacebo converts the static peak in single: the picture is no
# longer drawn as with the static metadata, byte for byte.
PAIRS = [
    ('    if (!p->scene.present || p->scene.at_peak || !value_within(p->scene.max_pq, 0.0f, 1.0f) ||\n',
     '    if (!p->scene.present || !value_within(p->scene.max_pq, 0.0f, 1.0f) ||\n'),
]
