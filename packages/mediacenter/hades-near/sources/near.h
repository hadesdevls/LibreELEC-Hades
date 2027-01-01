/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What hades-near (hades-near.c) knows of a receiver: what it says that it plays, in words of a closed list.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MOST_TEXT 48 /* of what a receiver says in its own words */
#define MOST_NAME 64 /* of a receiver */

/* What the sound comes in as. The words are those that the player knows (FORMATS of formats.c, ReceiverLink.h of Kodi) */
enum format
{
  UNKNOWN, /* it says something that is none of these, or that it does not know */
  SILENCE, /* no signal */
  ANALOG,
  PCM,
  DD,
  DDP,
  DDP_ATMOS,
  TRUEHD,
  TRUEHD_ATMOS,
  MAT,
  MAT_ATMOS,
  ATMOS, /* and it does not say in what */
  DTS,
  DTS_ES,
  DTS_96,
  DTS_EXPRESS,
  DTSHD,
  DTSHD_HR,
  DTSHD_MA,
  DTSX,
  IMAX,
  AURO,
  AAC,
  DSD,
  FORMATS_COUNT
};
extern const char* const FORMATS[FORMATS_COUNT];

/* Where a speaker is, with the names that the player has for its own */
enum speaker
{
  FL, FR, FC, LFE, SL, SR, BL, BR, BC, FLW, FRW, TFL, TFR, TSL, TSR, TBL, TBR, TC, TFC, LFE2,
  SPEAKERS_COUNT
};
extern const char* const SPEAKERS[SPEAKERS_COUNT];

struct heard
{
  enum format format;
  bool standby;      /* it is off, and says so */
  unsigned int rate; /* Hz; 0: not said */
  uint8_t in[3];     /* 7.1.4; all 0: not said */
  uint8_t out[3];
  uint32_t speakers; /* that have sound, a bit each; 0: not said */
  unsigned int more; /* how many others have it, which it does not say in a way that is the same in every model */
  char mode[MOST_TEXT]; /* how it plays it, as it says it */
  char said[MOST_TEXT]; /* the format, as it says it */
};

/* formats.c */
enum format format_of(const char* text);
unsigned int rate_of(const char* text);
bool layout_of(const char* text, uint8_t out[3]);
/* UTF-8 that a screen can show, with no spaces at the ends nor two together, and round brackets in place of the square
   ones; the names of XML are what they stand for */
void clean(char* out, size_t size, const char* text, size_t length);

/* brands.c. What is asked of each brand, which is all that is ever sent to it: no question changes anything in it */
struct question
{
  const char* bytes;
  size_t length;
};
enum reading
{
  NOT_ONE, /* what answers is no such receiver */
  MORE,    /* there is more to come */
  WHOLE,
};
struct brand
{
  const char* name;
  uint16_t port;
  const struct question* questions; /* they end with one of no bytes */
  /* Reads all that has come, from the start each time. heard is as empty as it comes */
  enum reading (*read)(const char* bytes, size_t length, struct heard* heard);
};
extern const struct brand BRANDS[];
extern const size_t BRANDS_COUNT;
const struct brand* brand_of(const char* name);
/* The first of a name in a text of XML, without its marks; false: there is none */
bool mark_of(const char* text, size_t length, const char* name, char* out, size_t size);

/* seek.c. Who says to be one of them when all are asked */
bool home(uint32_t address); /* one of a home network; in the order of the network */
/* A socket for each home network that this PC is in, to ask all of it, and the address of all there. How many */
size_t open_ways(int* ways, uint32_t* wide, size_t most);
struct found
{
  const struct brand* brand;
  char name[MOST_NAME];
};
/* Where it says that its description is, if that is in itself; false: it is of no use */
bool read_ssdp(const char* text, size_t length, uint32_t from, char* path, size_t size, uint16_t* port);
bool read_description(const char* text, size_t length, struct found* found);
bool read_iscp(const char* bytes, size_t length, struct found* found);
/* Asks, and says who there is as they answer (say), for at most this long */
void seek_all(long long ms, void (*say)(const struct found* found, uint32_t address));

/* hades-near.c */
long long clock_ms(void);
