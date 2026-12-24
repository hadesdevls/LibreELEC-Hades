/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What makes the readings of a meter right for a kind of display: the light of its red, green and blue, or a matrix.
 */
#ifndef HADES_METER_CORRECTION_H
#define HADES_METER_CORRECTION_H

#include "drivers.h"

#define CORRECTION_MOST_BYTES (1024 * 1024)
#define CORRECTION_MOST_SPECTRA 100

struct correction
{
  bool matrix; /* else spectra */
  xspect* spectra; /* count of them, malloc()ed */
  int count;
  double m[3][3]; /* of a matrix: from the XYZ that the meter says to the right one */
  int base; /* the kind of display of the driver that the matrix is made over (0: the file does not say) */
  char instrument[96]; /* of a matrix: the meter that it is of */
  char name[128]; /* of the display, as the file says it: printable, without quotes */
};

/*
 * Reads a file that somebody gave: a .ccss (the spectra of a display) or a .ccmx (a matrix for a meter and a display)
 * of ArgyllCMS, or an .edr of the software that came with an i1Display Pro. It is read for exactly what it has to be,
 * and refused, with the reason in a few words, for anything else.
 */
bool correction_read(const unsigned char* data, size_t size, struct correction* out, const char** why);
void correction_free(struct correction* c);

/*
 * The kinds of display that this program knows the light of, for a meter that says how it sees each wavelength. Made
 * of what is published of each technology (spectra.c), not of a measurement of one display.
 */
struct known_light
{
  const char* word;
  const char* name;
};
extern const struct known_light KNOWN_LIGHTS[];
extern const int KNOWN_LIGHTS_COUNT;

/* The light of its red, green, blue and white, every nm from 380 to 730; and, with a move that is not 0, that of another
   display of the same kind, whose light is some nm from there */
#define KNOWN_LIGHT_SPECTRA 4
#define KNOWN_LIGHT_MOVES 9
void known_light_spectra(int which, int move, xspect out[KNOWN_LIGHT_SPECTRA]);

#endif
