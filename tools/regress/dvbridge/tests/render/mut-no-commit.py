# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Keep readiness, overlay handling and the true return value. Only skip the
# serializer update so the next video frame reuses the id of the black frame.
PAIRS = [
    ('    if (!r || !r->ready || !r->pending || !dvbridge_commit(r->context, r->pending))',
     '    if (!r || !r->ready || !r->pending)'),
]
