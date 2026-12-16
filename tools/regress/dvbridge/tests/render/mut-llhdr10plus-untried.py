# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llhdr10plus): the tone curve of HDR10+ never tried in Low-Latency
PAIRS = [('        r->ll_curve_tried = curve && !r->ll_curve_failed;\n',
          '        r->ll_curve_tried = false;\n')]
