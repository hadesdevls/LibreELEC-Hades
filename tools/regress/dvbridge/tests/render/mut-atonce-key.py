# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for atonce_test.c (rg_edit): a picture held in a texture taken for one of
# another form.
PAIRS = [
    ('    k->formed = r->formed;\n    k->flip = r->form_flip;\n    k->form.levels = r->form.levels;\n    k->form.range = r->form.range;\n    k->form.noise = r->form.noise;\n',
     ''),
]

