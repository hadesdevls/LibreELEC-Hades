# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage brighter) of tools/dvbridge/dvbridge_render.c: the serializer told of brighter than mastered in
# Low-Latency as well, as before it was kept to standard output. The pixels of Low-Latency stay as they are
# (brighter_codes()), but the serializer takes the scene up and says so: the player information would show a scene
# taken up that is not. The Low-Latency check of the stage must fail it.
# mutant: the serializer told of brighter than mastered in Low-Latency
PAIRS = [
    ('    dvbridge_set_brighter(r->context, r->low_latency ? DVBRIDGE_BRIGHTER_OFF : r->brighter);\n',
     '    dvbridge_set_brighter(r->context, r->brighter);\n'),
]
