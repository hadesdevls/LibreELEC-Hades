# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of CDVPairingTime: the enhancement picture keeps the time that it was found by (Paired() changes nothing), as
# in 3.0: the bridge leaves it out where that is not, to the microsecond, the time that Kodi gives its base picture.
FILE = 'xbmc/cores/VideoPlayer/DVDCodecs/Video/DVPairingTime.h'
PAIRS = [
    ('static void Paired(AVFrame& layer, int64_t picture) { layer.pts = picture; }',
     'static void Paired(AVFrame&, int64_t) {}'),
]
