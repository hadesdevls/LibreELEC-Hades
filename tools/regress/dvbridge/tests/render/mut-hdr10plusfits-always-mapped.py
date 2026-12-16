# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage hdr10plusfits): every pass of libplacebo read as mapping by the HDR10+ tone curve (pass_info()):
# nothing is ever said to fit
PAIRS = [('        r->curve_mapped = curve_step(d->shader);\n', '        r->curve_mapped = true;\n')]
