# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_source.c for the measured test (rg_edit): in pass 2, the weights of the odd rows of the
# chroma laid from the first row that the even ones read.
PAIRS = [('both[params->vfirst[k] - lo + i][k] = ', 'both[params->vfirst[0] - lo + i][k] = '),
         ('both[params->vfirst[k] - lo + i][2 + k] = ', 'both[params->vfirst[0] - lo + i][2 + k] = ')]

