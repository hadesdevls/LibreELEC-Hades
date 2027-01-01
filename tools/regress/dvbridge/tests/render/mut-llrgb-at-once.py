# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llrgb): the way that draws into the framebuffer at once
PAIRS = [('!direct_target(target) || ll_as_rgb(r) ||', '!direct_target(target) ||'),
         ('        return r->fragment_quad && !r->ll_rgb && ', '        return r->fragment_quad && ')]
