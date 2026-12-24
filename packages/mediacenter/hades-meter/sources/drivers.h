/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * The drivers of ArgyllCMS, without the rest of it.
 */
#ifndef HADES_METER_DRIVERS_H
#define HADES_METER_DRIVERS_H

#include "usb.h"

#include "sa_config.h"
#include "numsup.h"
#include "cgats.h"
#include "xspect.h"
#include "insttypes.h"
#include "conv.h"
#include "icoms.h"
#include "inst.h"

#ifndef SLEEPS_FASTER /* (a test does not wait for so long: how many times less) */
#define SLEEPS_FASTER 1
#endif

/* The driver of a meter that usb_open() opened: NULL when there is no memory for it */
inst* driver_new(const struct meter_id* id);

/* Light as the CIE 1931 observer sees it, or as three given sensitivities do: the sum of the products every nm, in
   lumens (0.683002 a milliwatt); what the drivers compute their matrices with */
void spectrum_to_xyz(const xspect* spectrum, const xspect* sensitivities, double out[3]);

/* Light as one of those sensitivities sees it: the same sum, by itself */
double spectrum_through(const xspect* spectrum, const xspect* sensitivity);

/* The light of a spectrum at a wavelength, by a line between its bands, or a cubic where they are more than 5 nm from
   each other; its first and last hold beyond them */
double spectrum_at(const xspect* spectrum, double nm);

#endif
