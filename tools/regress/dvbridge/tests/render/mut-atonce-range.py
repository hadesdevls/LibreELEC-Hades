# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): the picture always in full range.
PAIRS = [
    ('    const struct pl_shader_var vars[] = {\n        {.var = pl_var_float("dvbridge_form_levels")',
     '    static const int full = 0;\n    const struct pl_shader_var vars[] = {\n        {.var = pl_var_float("dvbridge_form_levels")'),
    ('.data = &d->form.range, .dynamic',
     '.data = &full, .dynamic'),
]

