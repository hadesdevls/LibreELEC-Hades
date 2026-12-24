# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): the curve that is said is the one of the film without what the user drew.
PAIRS = [
    ('    shape_apply(shape, &from, &to, &how, &own);\n    pl_color_space_infer_map(&from, &to);\n    struct pl_tone_map_params tone;', '    shape_apply(&(struct dvbridge_shape){0}, &from, &to, &how, &own);\n    pl_color_space_infer_map(&from, &to);\n    struct pl_tone_map_params tone;'),
]
