# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llhdr10plus): the tone curve of HDR10+ applied outside Low-Latency (Dolby Vision Standard too), and
# said so
PAIRS = [('    return r->low_latency && !r->ll_pattern && r->base_transfer == DVBRIDGE_BASE_PQ && h->present && h->curve &&\n',
          '    return !r->ll_pattern && r->base_transfer == DVBRIDGE_BASE_PQ && h->present && h->curve &&\n'),
         ('        r->from.trims = trim_prepare(r, &r->ll_mapping, metadata, bytes, &trim);\n    }\n',
          '        r->from.trims = trim_prepare(r, &r->ll_mapping, metadata, bytes, &trim);\n'
          '    } else if (ll_curve_usable(r)) {\n'
          '        ll_color = pl_color_map_default_params;\n'
          '        r->ll_curve_tried = true;\n'
          '        map_hdr10plus(r, &r->ll_mapping, &image.color, &ll_color, &r->ll_hdr10plus, true);\n'
          '        params.color_map_params = &ll_color;\n'
          '    }\n'),
         ('    r->ll_curve_drawn = r->ready && mask.low_latency && r->ll_curve_tried;\n',
          '    r->ll_curve_drawn = r->ready && r->ll_curve_tried;\n')]
