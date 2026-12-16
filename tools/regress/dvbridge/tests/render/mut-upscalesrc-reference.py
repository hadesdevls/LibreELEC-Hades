# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscalesrc): the reference of the check of the bytes does not take the upscaler of the renderer it
# checks (dvbridge_render_reference())
PAIRS = [('    if (ref->upscaler != main->upscaler)\n        dvbridge_render_set_upscaler(ref, main->upscaler);\n', '')]
