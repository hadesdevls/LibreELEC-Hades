/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * A television with Google TV (TCL, Hisense and others), by the way of Google's app for the phone, the remote service of
 * Android TV: messages of protobuf over TLS, at port 6467 to know each other, with a code that the television shows, and
 * at 6466 after that. Each one is known by its certificate: this PC makes its own the first time, for that television
 * alone. It is a remote: it takes buttons, and it says whether it is on and its volume, and nothing of its picture or of
 * the input that it shows.
 */
#include "tv.h"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <stdlib.h>
#include <string.h>

#define PORT 6466
#define PORT_PAIR 6467
#define MOST_MESSAGE 4096

/* What each side can do, in bits: that it is there, buttons, power, volume */
#define FEATURES (1 | 2 | 32 | 64)

static struct own g_own;
static struct
{
  bool ready, on;
  unsigned int both; /* what the two of them can do */
  int volume, most, muted; /* -1: it has not said it */
} g_said;

/* --------------------------------------------------------------------------------------------------------- the messages */

struct message
{
  unsigned char bytes[2048];
  size_t length;
};
static void number(struct message* m, uint64_t value)
{
  do
  {
    if (m->length == sizeof m->bytes)
      abort();
    m->bytes[m->length++] = (unsigned char)((value & 127) | (value > 127 ? 128 : 0));
  } while (value >>= 7);
}
static void put(struct message* m, unsigned int field, uint64_t value)
{
  number(m, field << 3);
  number(m, value);
}
static void put_bytes(struct message* m, unsigned int field, const void* bytes, size_t length)
{
  number(m, field << 3 | 2);
  number(m, length);
  if (length > sizeof m->bytes - m->length)
    abort();
  memcpy(m->bytes + m->length, bytes, length);
  m->length += length;
}
static void put_message(struct message* m, unsigned int field, const struct message* inside)
{
  put_bytes(m, field, inside->bytes, inside->length);
}

struct field
{
  unsigned int number;
  uint64_t value;             /* of a number */
  const unsigned char* bytes; /* of anything else; NULL: it is a number */
  size_t length;
};
static bool take(const unsigned char** at, const unsigned char* end, uint64_t* value)
{
  *value = 0;
  for (unsigned int shift = 0; *at < end && shift < 64; shift += 7)
  {
    const unsigned char c = *(*at)++;
    *value |= (uint64_t)(c & 127) << shift;
    if (!(c & 128))
      return true;
  }
  return false;
}
/* 1: one more; 0: there are no more; -1: this is not written so */
static int next(const unsigned char** at, const unsigned char* end, struct field* f)
{
  uint64_t tag, length;
  if (*at == end)
    return 0;
  if (!take(at, end, &tag) || tag >> 3 == 0 || tag >> 3 > 4096)
    return -1;
  *f = (struct field){.number = (unsigned int)(tag >> 3)};
  switch (tag & 7)
  {
    case 0:
      return take(at, end, &f->value) ? 1 : -1;
    case 1:
      length = 8;
      break;
    case 2:
      if (!take(at, end, &length))
        return -1;
      break;
    case 5:
      length = 4;
      break;
    default:
      return -1;
  }
  if (length > (uint64_t)(end - *at))
    return -1;
  f->bytes = *at;
  f->length = (size_t)length;
  *at += length;
  return 1;
}
/* The number at a field of a message, or another */
static uint64_t number_at(const struct field* in, unsigned int which, uint64_t otherwise)
{
  struct field f;
  if (in->bytes)
    for (const unsigned char *at = in->bytes, *const end = in->bytes + in->length; next(&at, end, &f) > 0;)
      if (f.number == which && !f.bytes)
        return f.value;
  return otherwise;
}

/* Each message goes after its length */
static bool tell(struct wire* w, const struct message* m, long long until)
{
  struct message all = {.length = 0};
  number(&all, m->length);
  if (m->length > sizeof all.bytes - all.length)
    abort();
  memcpy(all.bytes + all.length, m->bytes, m->length);
  return wire_write(w, all.bytes, all.length + m->length, until);
}
static bool hear_one(struct wire* w, struct field* whole, long long until, bool* late)
{
  *late = false;
  for (;;)
  {
    const unsigned char *at = (const unsigned char*)w->bytes + w->at, *const from = at, *const end = (const unsigned char*)w->bytes + w->got;
    uint64_t length;
    const bool has = take(&at, end, &length);
    if ((has && length > MOST_MESSAGE) || (!has && end - from >= 5))
      return false;
    if (has && (uint64_t)(end - at) >= length)
    {
      *whole = (struct field){.bytes = at, .length = (size_t)length};
      w->at += (size_t)(at - from) + (size_t)length;
      return true;
    }
    if (!wire_more(w, until, late))
      return false;
  }
}

/* ------------------------------------------------------------------------------------------------- what this PC says to be */

static bool make_own(void)
{
  X509* c = X509_new();
  EVP_PKEY* key = EVP_RSA_gen(2048);
  unsigned char serial[8];
  random_bytes(serial, sizeof serial);
  serial[0] &= 127;
  serial[0] |= 1;
  BIGNUM* n = BN_bin2bn(serial, sizeof serial, NULL);
  X509_NAME* name = X509_NAME_new();
  bool good = c && key && n && name && X509_set_version(c, X509_VERSION_3) == 1 && BN_to_ASN1_INTEGER(n, X509_get_serialNumber(c)) != NULL &&
              /* (whatever the clock of this PC says) */
              ASN1_TIME_set_string(X509_getm_notBefore(c), "20200101000000Z") == 1 && ASN1_TIME_set_string(X509_getm_notAfter(c), "20990101000000Z") == 1 &&
              X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, (const unsigned char*)"LibreELEC Hades", -1, -1, 0) == 1 && X509_set_subject_name(c, name) == 1 &&
              X509_set_issuer_name(c, name) == 1 && X509_set_pubkey(c, key) == 1 && X509_sign(c, key, EVP_sha256()) > 0;
  X509_NAME_free(name);
  BN_free(n);
  if (good)
    g_own = (struct own){key, c};
  else
  {
    X509_free(c);
    EVP_PKEY_free(key);
  }
  return good;
}

/* Both, in letters, with a point in between: what the player keeps */
static bool write_own(char out[MOST_KEY + 1])
{
  unsigned char *key = NULL, *certificate = NULL;
  const int a = i2d_PrivateKey(g_own.key, &key), b = i2d_X509(g_own.certificate, &certificate);
  const bool good = a > 0 && b > 0 && (size_t)(a + b + 6) / 3 * 4 + 2 <= MOST_KEY;
  if (good)
  {
    const int n = EVP_EncodeBlock((unsigned char*)out, key, a);
    out[n] = '.';
    EVP_EncodeBlock((unsigned char*)out + n + 1, certificate, b);
  }
  OPENSSL_free(key);
  OPENSSL_free(certificate);
  return good;
}

static size_t letters(const char* text, size_t length, unsigned char* out)
{
  const int n = length && length % 4 == 0 ? EVP_DecodeBlock(out, (const unsigned char*)text, (int)length) : -1;
  if (n < 3)
    return 0;
  return (size_t)n - (text[length - 1] == '=') - (text[length - 2] == '=');
}

static bool read_own(const char* text)
{
  unsigned char bytes[MOST_KEY];
  const unsigned char* at = bytes;
  const char* point = strchr(text, '.');
  if (g_own.key)
    return true;
  if (!point)
    return false;
  size_t n = letters(text, (size_t)(point - text), bytes);
  EVP_PKEY* key = n ? d2i_AutoPrivateKey(NULL, &at, (long)n) : NULL;
  at = bytes;
  n = letters(point + 1, strlen(point + 1), bytes);
  X509* certificate = n ? d2i_X509(NULL, &at, (long)n) : NULL;
  if (key && certificate && X509_check_private_key(certificate, key) == 1)
  {
    g_own = (struct own){key, certificate};
    return true;
  }
  EVP_PKEY_free(key);
  X509_free(certificate);
  return false;
}

/* ----------------------------------------------------------------------------------------------------- to know each other */

static bool add_number(EVP_MD_CTX* sum, EVP_PKEY* key, const char* name)
{
  unsigned char bytes[1024];
  BIGNUM* n = NULL;
  const bool good = EVP_PKEY_get_bn_param(key, name, &n) == 1 && (size_t)BN_num_bytes(n) <= sizeof bytes && EVP_DigestUpdate(sum, bytes, (size_t)BN_bn2bin(n, bytes)) == 1;
  BN_free(n);
  return good;
}

/* The two keys and the last four of the six of the code. The first two of it are the start of the sum: a code that was
   not copied well is seen here, and the television is not told a wrong one */
bool google_secret(EVP_PKEY* mine, EVP_PKEY* its, const char* code, unsigned char out[32])
{
  unsigned char number_of[3];
  unsigned int size = 0;
  if (strlen(code) != 6)
    return false;
  for (int i = 0; i < 3; ++i)
  {
    const char two[3] = {code[2 * i], code[2 * i + 1], 0};
    char* end;
    number_of[i] = (unsigned char)strtoul(two, &end, 16);
    if (*end || two[0] == '-' || two[0] == '+' || two[0] == ' ')
      return false;
  }
  EVP_MD_CTX* sum = EVP_MD_CTX_new();
  const bool good = sum && EVP_DigestInit_ex2(sum, EVP_sha256(), NULL) == 1 && add_number(sum, mine, OSSL_PKEY_PARAM_RSA_N) && add_number(sum, mine, OSSL_PKEY_PARAM_RSA_E) &&
                    add_number(sum, its, OSSL_PKEY_PARAM_RSA_N) && add_number(sum, its, OSSL_PKEY_PARAM_RSA_E) && EVP_DigestUpdate(sum, number_of + 1, 2) == 1 &&
                    EVP_DigestFinal_ex(sum, out, &size) == 1 && size == 32;
  EVP_MD_CTX_free(sum);
  return good && out[0] == number_of[0];
}

/* One step: what is said, and the field that the answer must have. 200: all is well */
static const char* step(struct wire* w, unsigned int field, const struct message* inside, unsigned int answers, long long until)
{
  struct message m = {.length = 0};
  struct field whole, f;
  bool late, there = false;
  put(&m, 1, 2);
  put(&m, 2, 200);
  put_message(&m, field, inside);
  if (!tell(w, &m, until) || !hear_one(w, &whole, until, &late))
    return clock_ms() >= until ? "silent" : "other";
  uint64_t status = 0;
  for (const unsigned char *at = whole.bytes, *const end = at + whole.length; next(&at, end, &f) > 0;)
  {
    status = f.number == 2 && !f.bytes ? f.value : status;
    there = there || (f.number == answers && f.bytes);
  }
  return status != 200 ? "refused" : there ? NULL : "other";
}

static const char* meet(struct tv* tv, long long until);

static const char* google_pair(struct tv* tv, long long until)
{
  struct wire* w = &tv->wire;
  struct message a = {.length = 0}, encoding = {.length = 0}, b = {.length = 0}, c = {.length = 0}, d = {.length = 0};
  char line[64];
  unsigned char secret[32];
  if (!make_own() || !write_own(tv->key))
    return "internal";
  const char* wrong = wire_open(w, tv->address, PORT_PAIR, SECURE, "", &g_own, until);
  if (wrong)
    return wrong;
  put_bytes(&a, 1, "atvremote", 9);
  put_bytes(&a, 2, "LibreELEC Hades", 15);
  /* (a code of six, of 0 to 9 and A to F) */
  put(&encoding, 1, 3);
  put(&encoding, 2, 6);
  put_message(&b, 1, &encoding);
  put(&b, 3, 1);
  put_message(&c, 1, &encoding);
  put(&c, 2, 1);
  if ((wrong = step(w, 10, &a, 11, until)) != NULL || (wrong = step(w, 20, &b, 20, until)) != NULL || (wrong = step(w, 30, &c, 31, until)) != NULL)
    return wrong;
  X509* its = SSL_get1_peer_certificate(w->ssl);
  for (int tries = 0; !wrong; ++tries)
  {
    say(tries ? "ask again" : "ask code");
    if (!hear(line, sizeof line, until))
      wrong = "late";
    else if (strncmp(line, "code ", 5) != 0 || tries == 5)
      wrong = "refused";
    else if (google_secret(g_own.key, X509_get0_pubkey(its), line + 5, secret))
      break;
  }
  X509_free(its);
  if (wrong)
    return wrong;
  put_bytes(&d, 1, secret, sizeof secret);
  if ((wrong = step(w, 40, &d, 41, until)) != NULL)
    return wrong;
  /* (the other port may have another certificate: it is known from the first time on, which is now) */
  tv->pin[0] = 0;
  if ((wrong = meet(tv, until)) != NULL)
    return wrong;
  strcpy(tv->pin, w->pin);
  return NULL;
}

/* ------------------------------------------------------------------------------------------------------------ the remote */

/* What it says by itself, and what it has to be answered */
static bool take_in(struct wire* w, const struct field* whole, long long until)
{
  struct message inside = {.length = 0}, m = {.length = 0}, who = {.length = 0};
  struct field f;
  int one;
  for (const unsigned char *at = whole->bytes, *const end = at + whole->length; (one = next(&at, end, &f)) > 0;)
  {
    if (!f.bytes)
      continue;
    switch (f.number)
    {
      case 1: /* it says what it is, and asks the same */
        g_said.both = (unsigned int)(number_at(&f, 1, 0) & FEATURES);
        put(&inside, 1, g_said.both);
        put(&who, 3, 1);
        put_bytes(&who, 4, "1", 1);
        put_bytes(&who, 5, "atvremote", 9);
        put_bytes(&who, 6, "1.0.0", 5);
        put_message(&inside, 2, &who);
        put_message(&m, 1, &inside);
        return tell(w, &m, until);
      case 2:
        put(&inside, 1, g_said.both);
        put_message(&m, 2, &inside);
        g_said.ready = true;
        return tell(w, &m, until);
      case 8: /* whether there is still somebody here */
        put(&inside, 1, number_at(&f, 1, 0));
        put_message(&m, 9, &inside);
        return tell(w, &m, until);
      case 40:
        g_said.on = number_at(&f, 1, 0) != 0;
        break;
      case 50:
      {
        const uint64_t most = number_at(&f, 6, 0), now = number_at(&f, 7, 0);
        if (most > 0 && most <= 1000 && now <= most)
        {
          g_said.most = (int)most;
          g_said.volume = (int)now;
        }
        g_said.muted = number_at(&f, 8, 0) != 0;
        break;
      }
      default:
        break;
    }
  }
  return one == 0;
}

/* All that it says until it has said nothing for that long */
static bool listen_for(struct tv* tv, long long quiet, long long until)
{
  struct field whole;
  bool late = false;
  for (;;)
  {
    const long long own = clock_ms() + quiet;
    if (!hear_one(&tv->wire, &whole, own < until ? own : until, &late))
      return late;
    if (!take_in(&tv->wire, &whole, until))
      return false;
  }
}

static const char* meet(struct tv* tv, long long until)
{
  g_said = (typeof(g_said)){.volume = -1, .muted = -1};
  const char* wrong = wire_open(&tv->wire, tv->address, PORT, SECURE, tv->pin, &g_own, until);
  if (wrong)
    return wrong;
  while (!g_said.ready)
  {
    struct field whole;
    bool late;
    /* (it hangs up at once on one that it does not know) */
    if (!hear_one(&tv->wire, &whole, until, &late) || !take_in(&tv->wire, &whole, until))
      return late ? "silent" : "key";
  }
  return listen_for(tv, 300, until) ? NULL : "other";
}

static const char* google_open(struct tv* tv, long long until)
{
  return read_own(tv->key) ? meet(tv, until) : "key";
}

static const char* google_read(struct tv* tv, long long until)
{
  struct state* s = &tv->state;
  if (tv->wire.fd < 0 || !listen_for(tv, 20, until))
    return "silent";
  memset(s, 0, sizeof *s);
  s->kind = NO_KIND;
  s->power = g_said.on ? POWER_ON : POWER_STANDBY;
  s->can[ON] = !g_said.on;
  if (!g_said.on)
    return NULL;
  s->can[OFF] = s->can[INPUT] = s->can[LOUDER] = s->can[QUIETER] = s->can[HUSH] = true;
  if (g_said.volume >= 0)
  {
    s->numbers[VOLUME].has = true;
    s->numbers[VOLUME].now = g_said.volume;
    s->numbers[VOLUME].high = g_said.most;
  }
  if (g_said.muted >= 0)
  {
    s->words[MUTE].has = true;
    s->words[MUTE].choices = "on,off";
    strcpy(s->words[MUTE].now, g_said.muted ? "on" : "off");
  }
  return NULL;
}

static const char* google_number(struct tv* tv, enum number which, int value, long long until)
{
  (void)tv;
  (void)which;
  (void)value;
  (void)until;
  return "cannot";
}

static const char* google_word(struct tv* tv, enum word which, const char* value, long long until)
{
  (void)tv;
  (void)which;
  (void)value;
  (void)until;
  return "cannot";
}

static const char* google_act(struct tv* tv, enum act what, int input, long long until)
{
  /* the buttons, with Android's numbers for them */
  static const unsigned int BUTTONS[ACTS] = {[OFF] = 26, [ON] = 26, [INPUT] = 242, [LOUDER] = 24, [QUIETER] = 25, [HUSH] = 164};
  struct message inside = {.length = 0}, m = {.length = 0};
  if (!listen_for(tv, 20, until))
    return "silent";
  /* (one button does both: it is only pressed when it does what is wanted) */
  if ((what == OFF && !g_said.on) || (what == ON && g_said.on))
    return NULL;
  put(&inside, 1, BUTTONS[what] + (what == INPUT ? (unsigned int)input : 0));
  put(&inside, 2, 3);
  put_message(&m, 10, &inside);
  if (!tell(&tv->wire, &m, until) || !listen_for(tv, 250, until))
    return "silent";
  if (what != OFF && what != ON)
    return NULL;
  for (const long long own = clock_ms() + 2500; g_said.on == (what == OFF) && clock_ms() < own;)
    if (!listen_for(tv, 100, until))
      return "silent";
  return g_said.on == (what == ON) ? NULL : "ignored";
}

static void google_heard(struct tv* tv)
{
  if (!listen_for(tv, 5, clock_ms() + 1000))
    wire_close(&tv->wire);
}

const struct brand_tv GOOGLE = {"google", google_pair, google_open, google_read, google_read, google_number, google_word, google_act, google_heard};
