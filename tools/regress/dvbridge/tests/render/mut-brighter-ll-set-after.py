# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage brighter) of tools/dvbridge/dvbridge_render.c: Low-Latency set after brighter than mastered without
# telling the serializer again, which then keeps the setting of standard output. The Low-Latency check of the stage
# must fail it where Low-Latency is set after it (FB_LL=1).
# mutant: Low-Latency set after it, the serializer not told again
PAIRS = [
    ('    /* Hades: more brightness, in standard output only */\n    brighter_to_serializer(r);\n', ''),
]
