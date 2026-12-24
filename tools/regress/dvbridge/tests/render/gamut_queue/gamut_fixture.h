// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
struct dvbridge_renderer {
    void *gpu;
    struct gamut_ahead ahead;
    struct dvbridge_gamut_made gamut_made;
    uint64_t gamut_held;
    size_t gamut_held_bytes;
    bool gamut_other, gamut_ahead_off, gamut_fine_failed;
    int gamut_asked;
};
