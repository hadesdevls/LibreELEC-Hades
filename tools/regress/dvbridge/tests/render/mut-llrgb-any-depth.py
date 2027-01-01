# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage llrgb): a framebuffer of any depth taken
PAIRS = [('            if (!r->ll_copier || r->ll_gui || dvbridge_gl_copy_levels(framebuffer) != 255)\n',
          '            if (!r->ll_copier || r->ll_gui)\n')]
