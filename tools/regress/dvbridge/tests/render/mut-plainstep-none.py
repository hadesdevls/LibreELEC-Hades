# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage plainstep): no level is drawn: each of them is the whole fidelity
PAIRS = [('    const bool least = plain_step >= 2 && !r->least_failed;\n', '    const bool least = false;\n'),
         ('    if (plain_step >= 1)\n        params.min_fbo_precision = 16;\n', '')]
