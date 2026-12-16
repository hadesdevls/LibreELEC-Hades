# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscaledv): a picture refused for the upscaler is not drawn again without it
PAIRS = [('     * the composer of CCM 001 (render_hdr10()) */\n    if (upscale_retry(r, r->hdr10_ready))\n        r->hdr10_ready = render_hdr10(r, source, metadata, bytes, pts, el_pts, view, width, height,\n                                      NULL);\n',
          '     * the composer of CCM 001 (render_hdr10()) */\n')]
