/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */

/*
 * What of HarfBuzz the screens before the interface need, on top of its smallest build (HB_TINY, src/hb-config.hh of
 * HarfBuzz): the outlines of the glyphs, and typefaces of several weights in one file.
 */
#undef HB_NO_DRAW
#undef HB_NO_VAR
#define HB_NO_CFF
#define HB_NO_OT_FONT_CFF
#define HB_NO_AVAR2
#define HB_NO_VAR_COMPOSITES
#define HB_NO_CUBIC_GLYF
#define HB_NO_BASE
