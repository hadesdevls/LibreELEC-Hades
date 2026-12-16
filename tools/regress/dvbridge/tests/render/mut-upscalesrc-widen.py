# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutant (stage upscalesrc): a luma drawn larger than the place of the picture is brought to it by Lanczos 3 not
# widened (dvbridge_source_axis_wide())
PAIRS = [('        if (widen && scale > 1.0 + 1e-6) {\n', '        if (false && widen && scale > 1.0 + 1e-6) {\n')]
