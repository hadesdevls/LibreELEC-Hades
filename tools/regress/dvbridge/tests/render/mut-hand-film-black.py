# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A mutant of tools/dvbridge/dvbridge_shape.c for hand_test.c (rg_edit): the black of the film is worked out and the curve
# of the mapping is given the film with its raised black.
PAIRS = [
    ('                out[i] = pl_hdr_rescale(PL_HDR_PQ, sc, in[i]);\n', ''),
]
