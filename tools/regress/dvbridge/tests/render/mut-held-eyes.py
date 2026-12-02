# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_render.c for stereo3d_repeat_test.c (rg_edit): a texture taken for the picture
# it holds whatever the place, the textures and the settings it was drawn from: the first texture of the same picture
# is taken for both eyes, one of which then shows the other one's view.
PAIRS = [
    ('            !memcmp(&r->hdr10_held[i], k, sizeof(*k)) && !memcmp(r->hdr10_held_meta[i], blob, bytes))',
     '            r->hdr10_held[i].picture == k->picture && !memcmp(r->hdr10_held_meta[i], blob, bytes))'),
]
