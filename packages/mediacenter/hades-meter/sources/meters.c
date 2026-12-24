/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 */
#include "usb.h"

/* (udev.d/70-hades-meter.rules has the same ones: only they can be opened by this program's user) */
const struct meter_id METERS[] = {
    {0x0765, 0x5020, METER_I1D3, false}, /* i1Display Pro, ColorMunki Display, ColorChecker Display and their other makes */
    {0x085c, 0x0300, METER_SPYD3, true}, /* Spyder3 (Express, Pro and Elite) */
    {0x085c, 0x0400, METER_SPYD4, true}, /* Spyder4 */
    {0x085c, 0x0500, METER_SPYD5, true}, /* Spyder5 */
    {0x085c, 0x0a00, METER_SPYDX, false}, /* SpyderX */
    {0x085c, 0x0a0a, METER_SPYDX2, false}, /* SpyderX2 */
    {0x085c, 0x0a0b, METER_SPYD2024, false}, /* Spyder, SpyderPro (2024) */
    {0x273f, 0x1001, METER_COLORHUG, false}, /* ColorHug */
    {0x273f, 0x1004, METER_COLORHUG2, false}, /* ColorHug2 */
};
const int METERS_COUNT = sizeof METERS / sizeof METERS[0];
