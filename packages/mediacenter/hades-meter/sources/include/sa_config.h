/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What the drivers of ArgyllCMS read first (they are built with SALONEINSTLIB, its "instrument library" alone): which
 * parts of its headers there are, and the names of the C library that they may not have. drivers.c has the rest.
 */
#ifndef SA_CONFIG_H
#define SA_CONFIG_H

#include <stdio.h>
#include <stdlib.h>

#ifndef UNIX
#define UNIX
#endif
#define UNIX_X11
#define ENABLE_USB

#define ARGYLL_VERSION 0x03050
#define ARGYLL_VERSION_STR "3.5.0"
#define MAXNAMEL 1024

/* its header leaves these two out */
void sa_Clamp3(double out[3], double in[3]);
unsigned int sa_rand32(unsigned int seed);

/* The drivers take nothing from the environment and nothing from a file: what they would look for there (a code to
   unlock a meter of another make, a calibration kept for the next time, a shorter time) is not there. */
#define getenv(name) ((char*)NULL)
#define fopen(name, mode) ((FILE*)NULL)

#endif
