/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What hades-tv (hades-tv.c) knows of a television: what it says of itself, and the few things that it may be asked to do.
 */
#pragma once

#include "near.h"

#include <openssl/types.h>
#include <sys/types.h>

#define MOST_WORD 40    /* of the name that a television has for one of its modes */
#define MOST_CHOICES 24 /* of one of its controls */
#define MOST_KEY 3000   /* that a television gives, or that it knows this PC by */
#define MOST_ANSWER 65536

/* json.c. A value of a text of JSON is a part of that text */
struct json
{
  const char* at;
  size_t length; /* 0: there is none */
};
/* What is at a path, as in "payload/settings/backlight" or "result/0/1/target". Nothing: it has none, or it is no JSON */
struct json json_at(struct json whole, const char* path);
/* The text of a string, or a number or a word as it is written; as clean() leaves it. false: it has none */
bool json_text(struct json value, char* out, size_t size);
/* A number, or a text that is one; what is after the point is left out */
bool json_number(struct json value, int* out);
bool json_is(struct json value, const char* text); /* the text is that one, but for capitals */

/* wire.c. One connection to a television. Everything here has a time to be over, and ends the program if the player goes */
struct wire
{
  int fd; /* -1: none */
  SSL* ssl;
  char pin[65]; /* SHA-256 of the certificate of whoever is there; empty where there is none */
  size_t got, at; /* what came and is not read yet (ws_next(), http_ask(), google.c) */
  char bytes[MOST_ANSWER + 1];
};
enum secure { PLAIN, SECURE, SECURE_OLD /* what a television of 2019 or before can do */ };
struct own { EVP_PKEY* key; X509* certificate; }; /* what this PC says to be, to one that asks for it */
/* pin: whoever has another certificate is not told anything ("" the first time). A word of the errors; NULL: it is open */
const char* wire_open(struct wire* w, uint32_t address, uint16_t port, enum secure how, const char* pin, const struct own* own, long long until);
void wire_close(struct wire* w);
bool wire_write(struct wire* w, const void* bytes, size_t length, long long until);
/* More, after what there is; false: it hung up, or nothing came in time (late) */
bool wire_more(struct wire* w, long long until, bool* late);
/* One question of HTTP, and the body of its answer, which ends in 0. The number that it says; 0: it is no answer */
int http_ask(struct wire* w, const char* line, const char* head, const char* body, long long until, struct json* answer);
bool ws_open(struct wire* w, long long until);
bool ws_say(struct wire* w, const char* text, size_t length, long long until);
/* The next text that it sends. false as in wire_more() */
bool ws_next(struct wire* w, struct json* text, long long until, bool* late);
void wait_ms(long long ms);
void random_bytes(void* out, size_t size);

/* What can be asked of a television, by the names that the player has for it. Nothing else can */
enum number { VOLUME, BACKLIGHT, CONTRAST, BLACK, COLOUR, SHARPNESS, NUMBERS };
enum word { MUTE, MODE, PEAK, TONEMAP, PANEL /* its light alone: off, with the sound on, and back as it was */, WORDS };
enum kind { NO_KIND = -1, SDR, HDR, DV, KINDS };
enum act { OFF, ON, INPUT, LOUDER, QUIETER, HUSH /* mute the other way round */, ACTS };
enum power { POWER_UNKNOWN, POWER_ON, POWER_STANDBY };
#define OTHER_INPUT 9 /* something that is not an HDMI input; 0: it does not say */

struct state
{
  enum power power;
  int input;
  enum kind kind; /* that it says it shows */
  bool can[ACTS];
  struct { bool has, may; int now, low, high; } numbers[NUMBERS];
  struct { bool has, may; char now[MOST_WORD]; const char* choices; } words[WORDS]; /* "off,low,medium,high" */
  char modes[KINDS][512]; /* those that it can be put in with each kind, the same way */
  /* Whether its picture can be changed, where that needs something else (lg.c): "free", "wanted" (a code would do it),
     "good", "wrong" (the code is), "closed" (nobody answers there). NULL: there is nothing to say */
  const char* way;
};

struct tv
{
  uint32_t address;
  char pin[65], key[MOST_KEY + 1], code[16];
  struct wire wire;
  struct state state;
};
struct brand_tv
{
  const char* name;
  /* Has a television know this PC: tv->pin, tv->key */
  const char* (*pair)(struct tv* tv, long long until);
  const char* (*open)(struct tv* tv, long long until);
  const char* (*read)(struct tv* tv, long long until);
  /* Only the mode of its picture and its brightness, as they are now, in what the last read left: in little time */
  const char* (*peek)(struct tv* tv, long long until);
  const char* (*number)(struct tv* tv, enum number which, int value, long long until);
  const char* (*word)(struct tv* tv, enum word which, const char* value, long long until);
  const char* (*act)(struct tv* tv, enum act what, int input, long long until);
  void (*heard)(struct tv* tv); /* something came with nobody asking; NULL: it says nothing by itself */
};
extern const struct brand_tv LG, SAMSUNG, SONY, GOOGLE, ROKU;

/* look.c */
struct found_tv
{
  const char* brand;
  char id[MOST_NAME], name[MOST_NAME];
};
void look_for_all(long long ms, uint32_t only, void (*say)(const struct found_tv* found, uint32_t address));
bool read_tv_description(const char* text, size_t length, struct found_tv* found);
bool read_mdns(const unsigned char* bytes, size_t length, struct found_tv* found);

/* lg.c: what goes by its other way, for the test */
size_t lg_seal(const char* code, const unsigned char iv[16], const char* text, unsigned char* out, size_t size);
bool lg_unseal(const char* code, const unsigned char* bytes, size_t length, char* out, size_t size);
/* google.c: the secret of a code that it shows */
bool google_secret(EVP_PKEY* mine, EVP_PKEY* its, const char* code, unsigned char out[32]);

/* hades-tv.c */
void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
void gone(void) __attribute__((noreturn)); /* the player is */
bool hear(char* out, size_t size, long long until); /* a line of the player's; false: none in that time */
bool plain_word(const char* text); /* letters, numbers, - and _ */
bool one_of(const char* list, const char* word); /* of "a,b,c" */
