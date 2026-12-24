// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
/*
 * Hades: the Secure Boot key of this computer kept in its TPM, for the init of the initramfs. Only the C library, and the
 * TPM through the kernel (/dev/tpmrm0); no TPM software of others.
 *
 * An option, off by default. Without it the private key is in its slot in the storage as it is, and any other system that
 * is started on the computer can read it. With it the slot holds the key encrypted, and what decrypts it is given by the
 * TPM only to a start whose PCRs are the ones of when it was kept:
 *   PCR 7    Secure Boot is on, with the same keys and the same list of what is not allowed, and what was started was
 *            signed by the same: shim, then GRUB and the kernel with the key of this computer, whose initramfs is in it
 *   PCR 11   nothing has been added to it: the init adds to it before it hands over to the system ("close"), and from then
 *            on, until a restart, the TPM gives the key to nobody, whatever runs
 *
 * The TPM is of the computer, and other systems (Windows among them) keep things in it. So nothing of this is kept in it:
 * the encrypted key is on the drive, and what the TPM needs to give its secret back too, wrapped by the TPM itself. No
 * object is made permanent, no index, no password, no owner; nothing is cleared. The parent of what is wrapped is the
 * storage root key that Windows and Linux leave at 0x81000001, where there is one that can be used without a password;
 * otherwise a primary key of the owner that the TPM makes again each time (the template that the TCG gives), only where the
 * owner has no password. Nothing is ever asked with a password that could be wrong, and what is wrapped has noDA, so that no
 * failed try is ever counted (what makes a TPM lock itself). And it is never asked for what it would refuse: what is
 * different is found out by reading it first.
 *
 * The slot of the key (/storage/.hades-secureboot/key, 4096 bytes: hades-sb-renew) keeps its first line and its two places,
 * at 24 and at 2048 (the second one for the new key while a key is replaced). A place holds a key in the clear (PEM), nothing,
 * or this, whose length leaves room for two of what the TPM wraps:
 *   "hades-tpm-key 1\n"
 *   u16   the length of all of it
 *   u16   the parent: 1, the one at 0x81000001; 2, the primary key made again
 *   2B    the name of the parent (what tells this TPM, not cleared since, from any other)
 *   32    the SHA-256 of the public key (SubjectPublicKeyInfo) of the key
 *   32    PCR 11
 *   2 x   { 32: PCR 7; 32: "unique" of the object; 2B: its private part, wrapped by the TPM }, zeros where it is not there
 *   2B    the key (PKCS#8, DER), encrypted
 *   32    HMAC-SHA256 of everything before but the two wrappings
 * All numbers big-endian. The secret is 32 random bytes, used once: HMAC-SHA256 with it of "encrypt" and of "check" gives the two
 * keys; the key stream is HMAC-SHA256 with the first of a counter of 32 bits, and the last field is with the second.
 * There can be two wrappings of the same secret because PCR 7 is another once the key of the computer is another: a new key is
 * wrapped for the start that makes it, and for the ones that the new key signs, whose PCR 7 hades-sb-renew works out from the
 * log of the firmware. Once a start is of the second kind the first wrapping is of no use, and is written over ("close").
 *
 * usage:
 *   hades-tpm seal ID [PCR7]     the key in the standard input (PEM, as openssl writes it) made into what a place of the slot
 *                                holds, in the standard output. ID, PCR7: 64 hexadecimal digits. What was made is tried
 *   hades-tpm open SLOT OUT      a slot with its keys in the clear, as far as this start can: to OUT, which must be in memory.
 *                                Prints for each place that the TPM keeps "first given" or "first not given CODE: why" (or
 *                                "second ..."). 0: at least one was given
 *   hades-tpm pcr                PCR 7 of this start, 64 hexadecimal digits
 *   hades-tpm close [SLOT]       nobody is given the key any more until a restart. Prints before it, for the first place of
 *                                the slot, "given" or "not given CODE: why", as this start would be; and writes over a first
 *                                wrapping that is of no use
 * and for a storage that a person encrypted (hades-crypt), whose key slots hold a secret of 32 random bytes for each computer that
 * is to open it by itself. It is kept in the same way, in a token of the LUKS2 header in the place of a slot:
 *   hades-tpm wrap ID [PCR7]     the 32 bytes in the standard input made into the record of a token: hexadecimal digits, one line
 *   hades-tpm give ID            the record of a token in the standard input: its 32 bytes, in the standard output
 * CODE: none (no TPM 2.0), slow (it did not answer, or not in time), closed (closed in this start already), start (this
 * start is not of the kind of when it was kept: PCR 7), other (another TPM, or cleared since), damaged, unfit (this TPM
 * cannot keep it, and why), failed (the TPM answered with an error).
 * Exit status: 0; 1, with why; 2: usage.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "hades-sha256.h"

#ifndef GATE
#define GATE "/sys/kernel/security/hades/tpm"
#define DEVICE "/dev/tpmrm0"
/* (there where the firmware says that the computer has a TPM 2.0) */
#define TABLE "/sys/firmware/acpi/tables/TPM2"
#endif
/* (seconds: a TPM that needs longer is taken as one that does not answer. Each is of the whole of what is asked) */
#ifndef LIMIT_OPEN
#define LIMIT_OPEN 12
#define LIMIT_SEAL 60
#define LIMIT_CLOSE 8
#endif

#define SLOT 4096
#define SLOT_LINE "hades-secureboot-slot 1\n"
#define FIRST 24
#define SECOND 2048
#define MAGIC "hades-tpm-key 1\n"
#define HASH 32
#define NAME_MAX_LEN 66
#define PRIV_MAX 256
#define DER_MAX 1400
#define PLACE_MAX (SECOND - FIRST)

#define SRK 0x81000001u
#define OWNER 0x40000001u
#define SHA256_ALG 0x000b
#define PCR_KEYS 7
#define PCR_INIT 11
/* (what is added to PCR 11: only that it is no longer what it was matters) */
#define DONE "LibreELEC Hades: the init is done"
/* fixedTPM, fixedParent, adminWithPolicy, noDA: only with the policy, never with a password, and no try is counted */
#define SEALED_ATTRS 0x00000492u

struct wrap {
	uint8_t pcr7[HASH], unique[HASH], priv[PRIV_MAX];
	size_t privn;
};

struct record {
	unsigned parent;
	uint8_t name[NAME_MAX_LEN];
	size_t namen;
	uint8_t id[HASH], pcr11[HASH];
	struct wrap w[2];
	uint8_t key[DER_MAX];
	size_t keyn;
	uint8_t check[HASH];
};

/* what the one that talks to the TPM leaves for the one that waits for it */
struct place {
	bool there, given;
	struct record r;
	uint8_t der[DER_MAX];
	char why[256];
};

static struct shared {
	bool done;
	int status;
	char why[256];
	uint8_t pcr7[HASH], pcr11[HASH];
	struct place p[2];
	uint8_t secret[HASH];
	uint8_t pcr7_too[HASH];
	bool two;
} *S;

static void wipe(void *p, size_t n)
{
	explicit_bzero(p, n);
}

/* ---- buffers */

struct buf {
	uint8_t b[4096];
	size_t n, at;
	bool bad;
};

static void put(struct buf *m, const void *p, size_t n)
{
	if (m->n + n > sizeof(m->b)) {
		m->bad = true;
		return;
	}
	if (n)
		memcpy(m->b + m->n, p, n);
	m->n += n;
}

static void put8(struct buf *m, uint8_t v)
{
	put(m, &v, 1);
}

static void put16(struct buf *m, uint16_t v)
{
	put(m, (uint8_t[]){ v >> 8, v }, 2);
}

static void put32(struct buf *m, uint32_t v)
{
	put(m, (uint8_t[]){ v >> 24, v >> 16, v >> 8, v }, 4);
}

static void put2b(struct buf *m, const void *p, size_t n)
{
	put16(m, n);
	put(m, p, n);
}

static const uint8_t *take(struct buf *m, size_t n)
{
	const uint8_t *p = m->b + m->at;

	if (m->bad || n > m->n - m->at) {
		m->bad = true;
		return NULL;
	}
	m->at += n;
	return p;
}

static uint32_t get(struct buf *m, int bytes)
{
	const uint8_t *p = take(m, bytes);
	uint32_t v = 0;

	while (p && bytes--)
		v = v << 8 | *p++;
	return v;
}

static void copy(struct buf *m, void *out, size_t n)
{
	const uint8_t *p = take(m, n);

	if (p && n)
		memcpy(out, p, n);
}

/* a TPM2B of at most max bytes */
static size_t get2b(struct buf *m, void *out, size_t max)
{
	size_t n = get(m, 2);

	if (n > max) {
		m->bad = true;
		return 0;
	}
	copy(m, out, n);
	return m->bad ? 0 : n;
}

/* ---- HMAC-SHA256 (RFC 2104), and the encryption of the key */

static void hmac(const uint8_t *key, const void *a, size_t an, const void *b, size_t bn, uint8_t *out)
{
	uint8_t pad[64], in[HASH];
	struct sha s;
	int i;

	memset(pad, 0x36, sizeof(pad));
	for (i = 0; i < HASH; i++)
		pad[i] ^= key[i];
	sha_start(&s);
	sha_add(&s, pad, sizeof(pad));
	sha_add(&s, a, an);
	if (bn)
		sha_add(&s, b, bn);
	sha_end(&s, in);
	for (i = 0; i < 64; i++)
		pad[i] ^= 0x36 ^ 0x5c;
	sha_start(&s);
	sha_add(&s, pad, sizeof(pad));
	sha_add(&s, in, sizeof(in));
	sha_end(&s, out);
	wipe(pad, sizeof(pad));
	wipe(&s, sizeof(s));
}

/* in and out may be the same */
static void crypt_key(const uint8_t *secret, const uint8_t *in, uint8_t *out, size_t n)
{
	uint8_t k[HASH], block[HASH], c[4];
	size_t i;

	hmac(secret, "encrypt", 7, NULL, 0, k);
	for (i = 0; i < n; i++) {
		if (i % HASH == 0) {
			uint32_t v = i / HASH;

			memcpy(c, (uint8_t[]){ v >> 24, v >> 16, v >> 8, v }, 4);
			hmac(k, c, 4, NULL, 0, block);
		}
		out[i] = in[i] ^ block[i % HASH];
	}
	wipe(k, sizeof(k));
	wipe(block, sizeof(block));
}

/* ---- what a place of the slot holds */

static void put_head(struct buf *m, const struct record *r, size_t total)
{
	put(m, MAGIC, sizeof(MAGIC) - 1);
	put16(m, total);
	put16(m, r->parent);
	put2b(m, r->name, r->namen);
	put(m, r->id, HASH);
	put(m, r->pcr11, HASH);
}

static size_t record_size(const struct record *r)
{
	return sizeof(MAGIC) - 1 + 4 + 2 + r->namen + 2 * HASH + 2 * (2 * HASH + 2) + r->w[0].privn + r->w[1].privn + 2 +
	       r->keyn + HASH;
}

/* whether there is a wrapping: one that was written over keeps its place and its length, with zeros in it */
static bool wrapped(const struct wrap *w)
{
	static const uint8_t none[HASH];

	return w->privn && memcmp(w->unique, none, HASH);
}

/* the last field: of what does not change when a wrapping is written over */
static void check_of(const uint8_t *secret, const struct record *r, uint8_t *out)
{
	uint8_t k[HASH];
	struct buf m = { .n = 0 };

	put_head(&m, r, record_size(r));
	put2b(&m, r->key, r->keyn);
	hmac(secret, "check", 5, NULL, 0, k);
	hmac(k, m.b, m.n, NULL, 0, out);
	wipe(k, sizeof(k));
}

static bool record_put(struct buf *m, const struct record *r)
{
	int i;

	put_head(m, r, record_size(r));
	for (i = 0; i < 2; i++) {
		put(m, r->w[i].pcr7, HASH);
		put(m, r->w[i].unique, HASH);
		put2b(m, r->w[i].priv, r->w[i].privn);
	}
	put2b(m, r->key, r->keyn);
	put(m, r->check, HASH);
	return !m->bad && m->n <= PLACE_MAX;
}

static bool record_get(const uint8_t *p, size_t max, struct record *r)
{
	struct buf m = { .n = max };
	size_t total;
	int i;

	memset(r, 0, sizeof(*r));
	if (max < sizeof(MAGIC) - 1 || max > sizeof(m.b))
		return false;
	memcpy(m.b, p, max);
	if (memcmp(take(&m, sizeof(MAGIC) - 1), MAGIC, sizeof(MAGIC) - 1))
		return false;
	total = get(&m, 2);
	r->parent = get(&m, 2);
	r->namen = get2b(&m, r->name, sizeof(r->name));
	copy(&m, r->id, HASH);
	copy(&m, r->pcr11, HASH);
	for (i = 0; i < 2; i++) {
		copy(&m, r->w[i].pcr7, HASH);
		copy(&m, r->w[i].unique, HASH);
		r->w[i].privn = get2b(&m, r->w[i].priv, PRIV_MAX);
	}
	r->keyn = get2b(&m, r->key, DER_MAX);
	copy(&m, r->check, HASH);
	return !m.bad && m.at == total && r->keyn && r->namen && (r->parent == 1 || r->parent == 2);
}

/* ---- the TPM. What is from here to "waiting for it" runs in a process of its own */

static int tpm = -1;

static bool fail(const char *f, ...)
{
	va_list a;

	va_start(a, f);
	vsnprintf(S->why, sizeof(S->why), f, a);
	va_end(a);
	return false;
}

/*
 * One command: m is it from its handles on, r its answer from its handles or its parameters on. The answer of the TPM (0:
 * done), or -1 where there was none (fail() said why).
 */
static int64_t ask(uint32_t what, bool session, struct buf *m, struct buf *r)
{
	struct buf c;
	ssize_t n;
	uint32_t rc;
	int tries;

	for (tries = 0; tries < 50; tries++) {
		c.n = c.at = 0;
		c.bad = m->bad;
		put16(&c, session ? 0x8002 : 0x8001);
		put32(&c, 10 + m->n);
		put32(&c, what);
		put(&c, m->b, m->n);
		if (c.bad)
			return fail("failed: a command that is too long (%#x)", what), -1;
		n = write(tpm, c.b, c.n);
		if (n != (ssize_t)c.n)
			return fail("failed: the TPM could not be asked (%#x: %s)", what, n < 0 ? strerror(errno) : "cut short"), -1;
		r->at = 0;
		r->bad = false;
		n = read(tpm, r->b, sizeof(r->b));
		wipe(&c, sizeof(c));
		if (n < 10)
			return fail("failed: the TPM gave no answer (%#x: %s)", what, n < 0 ? strerror(errno) : "cut short"), -1;
		r->n = n;
		get(r, 2);
		if (get(r, 4) != (uint32_t)n)
			return fail("failed: the answer of the TPM is not whole (%#x)", what), -1;
		rc = get(r, 4);
		/* TPM_RC_YIELDED, TPM_RC_TESTING, TPM_RC_RETRY: again, a little later */
		if (rc != 0x908 && rc != 0x90a && rc != 0x922)
			return rc;
		usleep(100 * 1000);
	}
	return fail("slow: the TPM was busy for too long"), -1;
}

/* the same, where only "done" is an answer */
static bool must(uint32_t what, bool session, struct buf *m, struct buf *r, const char *to)
{
	int64_t rc = ask(what, session, m, r);

	if (rc > 0)
		return fail("failed: the TPM answered %#x when it was asked to %s", (unsigned)rc, to);
	return !rc;
}

static struct buf *new(struct buf *m)
{
	m->n = m->at = 0;
	m->bad = false;
	return m;
}

/* the authorization of one handle with an empty password, or with a session of a policy */
static void auth(struct buf *m, uint32_t session)
{
	put32(m, 9);
	put32(m, session);
	put16(m, 0);
	put8(m, 0);
	put16(m, 0);
}
#define PASSWORD 0x40000009u

static void forget(uint32_t handle)
{
	struct buf m, r;

	put32(new(&m), handle);
	ask(0x165, false, &m, &r); /* TPM2_FlushContext */
}

static void put_pcrs(struct buf *m)
{
	put32(m, 1);
	put16(m, SHA256_ALG);
	put8(m, 3);
	put(m, (uint8_t[]){ 1 << PCR_KEYS, 1 << (PCR_INIT - 8), 0 }, 3);
}

/* PCR 7 and PCR 11 of SHA-256; a TPM without them can keep nothing for this */
static bool read_pcrs(void)
{
	struct buf m, r;
	uint32_t n, i, size;
	uint16_t alg;
	uint8_t sel[8];
	bool bank = false;

	put32(new(&m), 5); /* TPM2_GetCapability, TPM_CAP_PCRS */
	put32(&m, 0);
	put32(&m, 1);
	if (!must(0x17a, false, &m, &r, "say which PCRs it has"))
		return false;
	get(&r, 1);
	get(&r, 4);
	for (n = get(&r, 4), i = 0; i < n && !r.bad; i++) {
		alg = get(&r, 2);
		size = get(&r, 1);
		memset(sel, 0, sizeof(sel));
		if (size > sizeof(sel))
			r.bad = true;
		else
			copy(&r, sel, size);
		if (alg == SHA256_ALG && sel[0] & 1 << PCR_KEYS && sel[1] & 1 << (PCR_INIT - 8))
			bank = true;
	}
	if (r.bad)
		return fail("failed: the TPM did not say well which PCRs it has");
	if (!bank)
		return fail("unfit: its PCRs of SHA-256 are off in the firmware of this computer");
	put_pcrs(new(&m));
	if (!must(0x17e, false, &m, &r, "read its PCRs")) /* TPM2_PCR_Read */
		return false;
	get(&r, 4);
	if (get(&r, 4) != 1 || get(&r, 2) != SHA256_ALG || get(&r, 1) != 3)
		r.bad = true;
	copy(&r, sel, 3);
	if (sel[0] != 1 << PCR_KEYS || sel[1] != 1 << (PCR_INIT - 8) || get(&r, 4) != 2)
		r.bad = true;
	if (get2b(&r, S->pcr7, HASH) != HASH || get2b(&r, S->pcr11, HASH) != HASH)
		return fail("failed: the TPM did not give its PCRs well");
	return true;
}

/*
 * The storage root key at 0x81000001: 1, its name in r; 0, there is none that can be used as a parent without a password
 * that counts; -1. (restricted, decrypt, noDA, userWithAuth, fixedTPM and fixedParent, as Windows and Linux make it.)
 */
static int root_key(uint8_t *name, size_t *n)
{
	struct buf m, r, pub;
	uint32_t attrs;
	uint16_t type;
	int64_t rc;

	put32(new(&m), SRK);
	rc = ask(0x173, false, &m, &r); /* TPM2_ReadPublic */
	if (rc < 0)
		return -1;
	if (rc)
		return 0;
	new(&pub);
	pub.n = get2b(&r, pub.b, sizeof(pub.b));
	*n = get2b(&r, name, NAME_MAX_LEN);
	type = get(&pub, 2);
	get(&pub, 2);
	attrs = get(&pub, 4);
	if (r.bad || pub.bad || *n < 3)
		return fail("failed: the TPM did not give its storage root key well"), -1;
	return (type == 0x0001 || type == 0x0023) && (attrs & 0x00070452) == 0x00030452;
}

/* the primary key of the owner that the TCG gives as the storage root key (TCG TPM v2.0 Provisioning Guidance, ECC P-256) */
static bool primary(uint32_t *handle, uint8_t *name, size_t *n)
{
	static const uint8_t none[HASH];
	struct buf m, r, t;
	uint32_t owner;

	put32(new(&m), 6); /* TPM2_GetCapability, TPM_CAP_TPM_PROPERTIES, TPM_PT_PERMANENT */
	put32(&m, 0x200);
	put32(&m, 1);
	if (!must(0x17a, false, &m, &r, "say whether it has an owner"))
		return false;
	get(&r, 1);
	get(&r, 4);
	if (get(&r, 4) != 1 || get(&r, 4) != 0x200)
		r.bad = true;
	owner = get(&r, 4);
	if (r.bad)
		return fail("failed: the TPM did not say well whether it has an owner");
	if (owner & 1)
		return fail("unfit: its owner has a password, and there is no storage root key to use instead");
	new(&t);
	put16(&t, 0x0023); /* TPM_ALG_ECC */
	put16(&t, SHA256_ALG);
	put32(&t, 0x00030472); /* restricted, decrypt, noDA, userWithAuth, sensitiveDataOrigin, fixedParent, fixedTPM */
	put16(&t, 0);
	put16(&t, 0x0006); /* AES-128, CFB */
	put16(&t, 128);
	put16(&t, 0x0043);
	put16(&t, 0x0010);
	put16(&t, 0x0003); /* NIST P-256 */
	put16(&t, 0x0010);
	put2b(&t, none, HASH);
	put2b(&t, none, HASH);
	put32(new(&m), OWNER);
	auth(&m, PASSWORD);
	put16(&m, 4);
	put16(&m, 0);
	put16(&m, 0);
	put2b(&m, t.b, t.n);
	put16(&m, 0);
	put32(&m, 0);
	if (!must(0x131, true, &m, &r, "make its storage root key")) /* TPM2_CreatePrimary */
		return false;
	*handle = get(&r, 4);
	get(&r, 4);
	new(&t);
	t.n = get2b(&r, t.b, sizeof(t.b)); /* outPublic */
	t.n = get2b(&r, t.b, sizeof(t.b)); /* creationData */
	t.n = get2b(&r, t.b, sizeof(t.b)); /* creationHash */
	get(&r, 2);			   /* creationTicket */
	get(&r, 4);
	t.n = get2b(&r, t.b, sizeof(t.b));
	*n = get2b(&r, name, NAME_MAX_LEN);
	if (r.bad || !*n) {
		forget(*handle);
		return fail("failed: the TPM did not give its storage root key well");
	}
	return true;
}

static void parent_done(uint32_t parent)
{
	if (parent != SRK)
		forget(parent);
}

/* the parent that r names: its handle, or 0 (fail() said why) */
static uint32_t parent_of(const struct record *r)
{
	uint8_t name[NAME_MAX_LEN];
	size_t n = 0;
	uint32_t handle = SRK;
	int is = 1;

	if (r->parent == 1)
		is = root_key(name, &n);
	else if (!primary(&handle, name, &n))
		return 0;
	if (is < 0)
		return 0;
	if (!is || n != r->namen || memcmp(name, r->name, n)) {
		if (is)
			parent_done(handle);
		fail("other: the key was kept in another TPM, or this one was cleared since");
		return 0;
	}
	return handle;
}

/* the policy of the PCRs, as the TPM works it out (Part 3, TPM2_PolicyPCR) */
static void policy_of(const uint8_t *pcr7, const uint8_t *pcr11, uint8_t *values, uint8_t *out)
{
	static const uint8_t zero[HASH];
	struct buf m;
	struct sha s;

	sha_start(&s);
	sha_add(&s, pcr7, HASH);
	sha_add(&s, pcr11, HASH);
	sha_end(&s, values);
	new(&m);
	put(&m, zero, HASH);
	put32(&m, 0x17f);
	put_pcrs(&m);
	put(&m, values, HASH);
	sha_start(&s);
	sha_add(&s, m.b, m.n);
	sha_end(&s, out);
}

/* the public part of the object that holds the secret: all of it is known but "unique" */
static void put_public(struct buf *m, const uint8_t *policy, const uint8_t *unique)
{
	struct buf t;

	put16(new(&t), 0x0008); /* TPM_ALG_KEYEDHASH */
	put16(&t, SHA256_ALG);
	put32(&t, SEALED_ATTRS);
	put2b(&t, policy, HASH);
	put16(&t, 0x0010);
	put2b(&t, unique, unique ? HASH : 0);
	put2b(m, t.b, t.n);
}

static bool wrap_make(uint32_t parent, const uint8_t *pcr7, const uint8_t *pcr11, struct wrap *w)
{
	struct buf m, r, pub, want;
	uint8_t values[HASH], policy[HASH];

	policy_of(pcr7, pcr11, values, policy);
	put32(new(&m), parent);
	auth(&m, PASSWORD);
	put16(&m, 2 + 2 + HASH);
	put16(&m, 0);
	put2b(&m, S->secret, HASH);
	put_public(&m, policy, NULL);
	put16(&m, 0);
	put32(&m, 0);
	if (!must(0x153, true, &m, &r, "wrap the secret of the key")) /* TPM2_Create */
		return false;
	wipe(&m, sizeof(m));
	get(&r, 4);
	w->privn = get2b(&r, w->priv, PRIV_MAX);
	new(&pub);
	pub.n = get2b(&r, pub.b, sizeof(pub.b));
	if (r.bad || !w->privn || pub.n < HASH + 2)
		return fail("failed: the TPM did not give the wrapped secret well");
	memcpy(w->unique, pub.b + pub.n - HASH, HASH);
	memcpy(w->pcr7, pcr7, HASH);
	/* (it is loaded from its parts as they are put together here: they have to be the ones that the TPM gave) */
	put_public(new(&want), policy, w->unique);
	if (want.n != pub.n + 2 || memcmp(want.b + 2, pub.b, pub.n))
		return fail("failed: the TPM changed what it was asked to wrap");
	return true;
}

/* the secret of r, where the PCRs are the ones of w. The PCRs were looked at first: nothing is asked that is refused */
static bool wrap_open(uint32_t parent, const struct record *r, const struct wrap *w, uint8_t *secret)
{
	static const uint8_t nonce[16];
	uint8_t values[HASH], policy[HASH];
	uint32_t object = 0, session = 0;
	struct buf m, a;
	bool ok = false;

	policy_of(w->pcr7, r->pcr11, values, policy);
	put32(new(&m), parent);
	auth(&m, PASSWORD);
	put2b(&m, w->priv, w->privn);
	put_public(&m, policy, w->unique);
	if (!must(0x157, true, &m, &a, "take the wrapped secret")) /* TPM2_Load */
		return false;
	object = get(&a, 4);
	put32(new(&m), 0x40000007); /* TPM2_StartAuthSession: no salt, no bind, a policy */
	put32(&m, 0x40000007);
	put2b(&m, nonce, sizeof(nonce));
	put16(&m, 0);
	put8(&m, 1);
	put16(&m, 0x0010);
	put16(&m, SHA256_ALG);
	if (!a.bad && must(0x176, false, &m, &a, "start a session")) {
		session = get(&a, 4);
		put32(new(&m), session);
		put2b(&m, values, HASH);
		put_pcrs(&m);
		if (!a.bad && must(0x17f, false, &m, &a, "look at its PCRs")) { /* TPM2_PolicyPCR */
			put32(new(&m), object);
			auth(&m, session);
			if (must(0x15e, true, &m, &a, "give the secret of the key")) { /* TPM2_Unseal */
				get(&a, 4);
				ok = get2b(&a, secret, HASH) == HASH;
				if (!ok)
					fail("failed: the TPM did not give the secret well");
				/* (the session ends with it, as it was not asked to go on) */
				session = 0;
			}
		}
		if (session)
			forget(session);
	}
	forget(object);
	wipe(&a, sizeof(a));
	return ok;
}

/* which wrapping of r is of this start, or -1 (fail() said why) */
static int wrap_now(const struct record *r)
{
	int i;

	if (memcmp(r->pcr11, S->pcr11, HASH))
		return fail("closed: the TPM is closed in this start already"), -1;
	for (i = 0; i < 2; i++)
		if (wrapped(&r->w[i]) && !memcmp(r->w[i].pcr7, S->pcr7, HASH))
			return i;
	return fail("start: what the firmware checked at this start is not what it was when the key was kept"), -1;
}

static bool do_seal(void)
{
	struct record *r = &S->p[0].r;
	uint8_t secret[HASH];
	uint32_t parent = SRK;
	bool ok;
	int is;

	if (!read_pcrs())
		return false;
	memcpy(r->pcr11, S->pcr11, HASH);
	is = root_key(r->name, &r->namen);
	if (is < 0)
		return false;
	r->parent = is ? 1 : 2;
	if (!is && !primary(&parent, r->name, &r->namen))
		return false;
	ok = wrap_make(parent, S->pcr7, r->pcr11, &r->w[0]) &&
	     (!S->two || wrap_make(parent, S->pcr7_too, r->pcr11, &r->w[1])) && wrap_open(parent, r, &r->w[0], secret);
	parent_done(parent);
	if (ok && memcmp(secret, S->secret, HASH))
		ok = fail("failed: the TPM gave back another secret");
	wipe(secret, sizeof(secret));
	return ok;
}

static bool do_open(void)
{
	uint8_t secret[HASH], sum[HASH], diff = 0;
	struct place *p;
	uint32_t parent;
	int i, w, k;

	if (!read_pcrs())
		return false;
	for (i = 0; i < 2; i++) {
		p = &S->p[i];
		if (!p->there)
			continue;
		w = wrap_now(&p->r);
		if (w >= 0 && (parent = parent_of(&p->r))) {
			if (wrap_open(parent, &p->r, &p->r.w[w], secret)) {
				check_of(secret, &p->r, sum);
				for (diff = 0, k = 0; k < HASH; k++)
					diff |= sum[k] ^ p->r.check[k];
				if (diff) {
					fail("damaged: the key that the TPM keeps is damaged on the drive");
				} else {
					crypt_key(secret, p->r.key, p->der, p->r.keyn);
					p->given = true;
				}
				wipe(secret, sizeof(secret));
			}
			parent_done(parent);
		}
		if (!p->given)
			snprintf(p->why, sizeof(p->why), "%s", S->why);
		S->why[0] = 0;
	}
	return true;
}

static bool do_pcr(void)
{
	return read_pcrs();
}

/* PCR 11 added to: whoever asks for the key from now on is told no by the TPM itself */
static bool do_close(void)
{
	uint8_t before[HASH], name[NAME_MAX_LEN];
	struct place *p = &S->p[0];
	struct buf m, r;
	struct sha s;
	uint8_t sum[HASH];
	size_t n = 0;

	if (!read_pcrs())
		return false;
	if (p->there) {
		p->given = wrap_now(&p->r) >= 0;
		/* (where the parent is one that the TPM has to make again, that is not done only to say it) */
		if (p->given && p->r.parent == 1 &&
		    (root_key(name, &n) != 1 || n != p->r.namen || memcmp(name, p->r.name, n)))
			p->given = fail("other: the key was kept in another TPM, or this one was cleared since");
		if (!p->given)
			snprintf(p->why, sizeof(p->why), "%s", S->why);
	}
	memcpy(before, S->pcr11, HASH);
	sha_start(&s);
	sha_add(&s, DONE, sizeof(DONE) - 1);
	sha_end(&s, sum);
	put32(new(&m), PCR_INIT);
	auth(&m, PASSWORD);
	put32(&m, 1);
	put16(&m, SHA256_ALG);
	put(&m, sum, HASH);
	if (!must(0x182, true, &m, &r, "close it") || !read_pcrs()) /* TPM2_PCR_Extend */
		return false;
	return memcmp(before, S->pcr11, HASH) ? true : fail("failed: PCR 11 of the TPM did not change");
}

/* ---- waiting for it */

static void gate_order(const char *word)
{
	int fd = open(GATE, O_WRONLY | O_CLOEXEC);

	if (fd >= 0) {
		if (write(fd, word, strlen(word)) < 0)
			errno = 0;
		close(fd);
	}
}

static bool gate_is(const char *word)
{
	char b[16] = "";
	int fd = open(GATE, O_RDONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0)
		return false;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	return n > 1 && !strncmp(b, word, n - 1) && !word[n - 1];
}

/*
 * The TPM at hand: the drivers of the kernel look for it when they are told to (linux: security/hades/tpm.c), which the init
 * did early in a start that uses it
 */
static bool tpm_at_hand(void)
{
#ifdef HADES_TEST
	/* (tools/regress/boot: a TPM of software behind a socket, with no kernel in between) */
	if (getenv("HADES_TPM_FD")) {
		tpm = atoi(getenv("HADES_TPM_FD"));
		return true;
	}
#endif
	if (access(GATE, F_OK))
		return fail("none: this kernel has no way to the TPM");
	if (gate_is("waiting"))
		gate_order("open");
	while (gate_is("opening"))
		usleep(10 * 1000);
	if (!gate_is("open"))
		return fail("closed: the TPM is closed in this start already");
	tpm = open(DEVICE, O_RDWR | O_CLOEXEC);
	if (tpm >= 0)
		return true;
	/* (one that is there may answer in the next start: the settings ask for a new key only where it does not then either) */
	if (!access(TABLE, F_OK))
		return fail("slow: the TPM of this computer did not answer");
	return fail("none: this computer has no TPM 2.0");
}

/*
 * What talks to the TPM is a process of its own, because the kernel can hold it for as long as the TPM does not answer. Where
 * that is longer than the limit, the TPM is closed for the rest of the start, which has the kernel let go of it soon after,
 * and the start goes on without it.
 */
static bool with_tpm(bool (*what)(void), int limit)
{
	struct pollfd f = { .events = POLLIN };
	int end[2], i, r;
	pid_t child;

	if (pipe2(end, O_CLOEXEC))
		return fail("failed: %s", strerror(errno));
	child = fork();
	if (child < 0) {
		close(end[0]);
		close(end[1]);
		return fail("failed: %s", strerror(errno));
	}
	if (!child) {
		/* (nothing of the caller is held by it: a shell that reads what is printed does not wait for it) */
		int nul = open("/dev/null", O_RDWR);

		close(end[0]);
		for (i = 0; i < 3; i++)
			dup2(nul, i);
		S->status = tpm_at_hand() && what();
		S->done = true;
		_exit(0);
	}
	close(end[1]);
	f.fd = end[0];
	do
		r = poll(&f, 1, limit * 1000);
	while (r < 0 && errno == EINTR);
	close(end[0]);
	if (!r) {
		gate_order("close");
		kill(child, SIGKILL);
		for (i = 0; i < 300 && !waitpid(child, NULL, WNOHANG); i++)
			usleep(10 * 1000);
		for (i = 0; i < 2; i++)
			S->p[i].given = false;
		return fail("slow: the TPM did not answer in %d seconds", limit);
	}
	waitpid(child, NULL, 0);
	if (!S->done)
		return fail("failed: what asks the TPM ended before its time");
	return S->status;
}

/* ---- the key as text, and the slot */

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
#define BEGIN "-----BEGIN PRIVATE KEY-----\n"
#define END "-----END PRIVATE KEY-----\n"

/* as openssl writes it: 64 characters to a line */
static size_t pem_of(const uint8_t *der, size_t n, char *out)
{
	char *p = stpcpy(out, BEGIN);
	size_t i, line = 0;

	for (i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)der[i] << 16 | (i + 1 < n ? der[i + 1] << 8 : 0) | (i + 2 < n ? der[i + 2] : 0);

		*p++ = B64[v >> 18];
		*p++ = B64[v >> 12 & 63];
		*p++ = i + 1 < n ? B64[v >> 6 & 63] : '=';
		*p++ = i + 2 < n ? B64[v & 63] : '=';
		if ((line += 4) == 64 || i + 3 >= n) {
			*p++ = '\n';
			line = 0;
		}
	}
	return stpcpy(p, END) - out;
}

/* the key of a PEM that is written exactly so, or 0 */
static size_t der_of(const char *pem, size_t n, uint8_t *der)
{
	static char again[SLOT];
	size_t i, out = 0, k = 0;
	uint32_t v = 0;
	const char *d;

	if (n > PLACE_MAX || n < sizeof(BEGIN) + sizeof(END) || memcmp(pem, BEGIN, sizeof(BEGIN) - 1))
		return 0;
	for (i = sizeof(BEGIN) - 1; i < n && pem[i] != '=' && pem[i] != '-'; i++) {
		if (pem[i] == '\n')
			continue;
		d = pem[i] ? strchr(B64, pem[i]) : NULL;
		if (!d || out + 3 > DER_MAX)
			return 0;
		v = v << 6 | (d - B64);
		if (++k % 4 == 0) {
			der[out++] = v >> 16;
			der[out++] = v >> 8;
			der[out++] = v;
			v = 0;
		}
	}
	if (k % 4 == 3) {
		der[out++] = v >> 10;
		der[out++] = v >> 2;
	} else if (k % 4 == 2) {
		der[out++] = v >> 4;
	}
	i = pem_of(der, out, again);
	k = i == n && !memcmp(again, pem, n);
	wipe(again, sizeof(again));
	return k ? out : 0;
}

static bool unhex(const char *s, uint8_t *out)
{
	int i;

	if (strlen(s) != 2 * HASH || strspn(s, "0123456789abcdef") != 2 * HASH)
		return false;
	for (i = 0; i < HASH; i++)
		sscanf(s + 2 * i, "%2hhx", out + i);
	return true;
}

/* the 4096 bytes of a slot: its descriptor, or -1 (S->why says why) */
static int slot_read(const char *path, int flags, uint8_t *b)
{
	int fd = open(path, flags | O_NOFOLLOW | O_CLOEXEC);
	struct stat st;
	int i;

	if (fd < 0)
		return fail("damaged: the slot of the key: %s", strerror(errno)), -1;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size != SLOT || pread(fd, b, SLOT, 0) != SLOT ||
	    memcmp(b, SLOT_LINE, sizeof(SLOT_LINE) - 1)) {
		close(fd);
		return fail("damaged: the slot of the key is not one"), -1;
	}
	for (i = 0; i < 2; i++) {
		size_t at = i ? SECOND : FIRST;

		if (memcmp(b + at, MAGIC, sizeof(MAGIC) - 1))
			continue;
		S->p[i].there = record_get(b + at, (i ? SLOT : SECOND) - at, &S->p[i].r);
		if (!S->p[i].there)
			snprintf(S->p[i].why, sizeof(S->p[i].why), "damaged: the key that the TPM keeps is damaged on the drive");
	}
	return fd;
}

static int cmd_seal(const char *id, const char *too)
{
	struct record *r = &S->p[0].r;
	static char pem[SLOT];
	struct buf out = { .n = 0 };
	uint8_t *der = S->p[0].der;
	size_t n = 0, k;
	ssize_t got;
	int rc = 1;

	if (!unhex(id, r->id) || (too && !unhex(too, S->pcr7_too)))
		return 2;
	S->two = too;
	while (n < sizeof(pem) && (got = read(0, pem + n, sizeof(pem) - n)) > 0)
		n += got;
	k = der_of(pem, n, der);
	if (!k) {
		fail("failed: the key is not one that openssl wrote");
	} else if (getrandom(S->secret, HASH, 0) != HASH) {
		fail("failed: no random numbers");
	} else if (with_tpm(do_seal, LIMIT_SEAL)) {
		r->keyn = k;
		crypt_key(S->secret, der, r->key, k);
		check_of(S->secret, r, r->check);
		if (!record_put(&out, r))
			fail("unfit: what it wraps is too long for the slot");
		else if (write(1, out.b, out.n) == (ssize_t)out.n)
			rc = 0;
		else
			fail("failed: %s", strerror(errno));
	}
	wipe(pem, sizeof(pem));
	return rc;
}

/* the secret of a storage: what a place of the slot would hold, as text (hades-crypt keeps it in a token of LUKS2) */
static int cmd_wrap(const char *id, const char *too)
{
	struct record *r = &S->p[0].r;
	struct buf out = { .n = 0 };
	uint8_t *key = S->p[0].der;
	size_t i;

	if (!unhex(id, r->id) || (too && !unhex(too, S->pcr7_too)))
		return 2;
	S->two = too;
	if (read(0, key, HASH) != HASH || read(0, key + HASH, 1)) {
		fail("failed: a secret has 32 bytes");
		return 1;
	}
	if (getrandom(S->secret, HASH, 0) != HASH) {
		fail("failed: no random numbers");
		return 1;
	}
	if (!with_tpm(do_seal, LIMIT_SEAL))
		return 1;
	r->keyn = HASH;
	crypt_key(S->secret, key, r->key, HASH);
	check_of(S->secret, r, r->check);
	if (!record_put(&out, r)) {
		fail("unfit: what it wraps is too long");
		return 1;
	}
	for (i = 0; i < out.n; i++)
		printf("%02x", out.b[i]);
	putchar('\n');
	return 0;
}

static int cmd_give(const char *id)
{
	static char text[2 * PLACE_MAX + 2];
	uint8_t want[HASH], b[PLACE_MAX];
	struct buf again = { .n = 0 };
	struct place *p = &S->p[0];
	size_t n = 0, i;
	ssize_t got;

	if (!unhex(id, want))
		return 2;
	while (n < sizeof(text) - 1 && (got = read(0, text + n, sizeof(text) - 1 - n)) > 0)
		n += got;
	while (n && text[n - 1] == '\n')
		text[--n] = 0;
	if (n % 2 || n / 2 > sizeof(b) || strspn(text, "0123456789abcdef") != n) {
		fail("damaged: the record is not one");
		return 1;
	}
	for (i = 0; i < n / 2; i++)
		sscanf(text + 2 * i, "%2hhx", b + i);
	/* (and nothing after it) */
	p->there = record_get(b, n / 2, &p->r) && record_put(&again, &p->r) && again.n == n / 2;
	p->there = p->there && p->r.keyn == HASH && !memcmp(p->r.id, want, HASH);
	if (!p->there) {
		fail("damaged: the record is not one of this storage");
		return 1;
	}
	if (!with_tpm(do_open, LIMIT_OPEN))
		return 1;
	if (!p->given) {
		snprintf(S->why, sizeof(S->why), "%s", p->why);
		return 1;
	}
	return write(1, p->der, HASH) == HASH ? 0 : 1;
}

static int cmd_open(const char *slot, const char *to)
{
	static const char *const name[] = { "first", "second" };
	static uint8_t b[SLOT];
	int fd = slot_read(slot, O_RDONLY, b), i, given = 0;
	bool ok;

	if (fd < 0)
		return 1;
	close(fd);
	ok = (S->p[0].there || S->p[1].there) && with_tpm(do_open, LIMIT_OPEN);
	for (i = 0; i < 2; i++) {
		size_t at = i ? SECOND : FIRST, room = (i ? SLOT : SECOND) - at;
		static char pem[2 * DER_MAX];

		if (!S->p[i].there && !S->p[i].why[0])
			continue;
		memset(b + at, '\n', room);
		if (ok && S->p[i].given) {
			size_t n = pem_of(S->p[i].der, S->p[i].r.keyn, pem);

			if (n <= room)
				memcpy(b + at, pem, n);
			wipe(pem, sizeof(pem));
			printf("%s given\n", name[i]);
			given++;
		} else {
			printf("%s not given %s\n", name[i], S->p[i].why[0] ? S->p[i].why : S->why);
		}
	}
	S->why[0] = 0;
	if (given) {
		fd = open(to, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
		if (fd < 0 || write(fd, b, SLOT) != SLOT) {
			fail("failed: %s: %s", to, strerror(errno));
			given = 0;
		}
		if (fd >= 0)
			close(fd);
	}
	wipe(b, sizeof(b));
	return given ? 0 : 1;
}

static int cmd_pcr(void)
{
	int i;

	if (!with_tpm(do_pcr, LIMIT_OPEN))
		return 1;
	for (i = 0; i < HASH; i++)
		printf("%02x", S->pcr7[i]);
	putchar('\n');
	return 0;
}

/*
 * The first wrapping of the first place written over with zeros, once the second is the one of this start: it was for the
 * starts that the key of before signed. Only its own bytes change, so a power cut leaves nothing else half written.
 */
static void tidy(const char *path)
{
	struct record *r = &S->p[0].r;
	struct wrap *w = r->w;
	struct buf out = { .n = 0 };
	int fd;

	if (!wrapped(w) || !wrapped(w + 1) || memcmp(w[1].pcr7, S->pcr7, HASH) || !memcmp(w[0].pcr7, S->pcr7, HASH))
		return;
	memset(w[0].pcr7, 0, HASH);
	memset(w[0].unique, 0, HASH);
	memset(w[0].priv, 0, PRIV_MAX);
	fd = record_put(&out, r) ? open(path, O_WRONLY | O_NOFOLLOW | O_CLOEXEC) : -1;
	if (fd < 0)
		return;
	if (pwrite(fd, out.b, out.n, FIRST) == (ssize_t)out.n && !fsync(fd))
		printf("tidied\n");
	close(fd);
}

static int cmd_close(const char *slot)
{
	static uint8_t b[SLOT];
	bool ok;
	int fd;

	if (slot) {
		fd = slot_read(slot, O_RDONLY, b);
		if (fd >= 0)
			close(fd);
	}
	ok = with_tpm(do_close, LIMIT_CLOSE);
	/* (whatever came of it: from here on the kernel sends the TPM no command of a program until a restart) */
	gate_order("close");
	if (S->p[0].there || S->p[0].why[0]) {
		if (S->p[0].given)
			printf("given\n");
		else
			printf("not given %s\n", S->p[0].why[0] ? S->p[0].why : S->why);
		if (S->p[0].given)
			tidy(slot);
	}
	return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
	const char *what = argc > 1 ? argv[1] : "";
	int rc = 2;

	S = mmap(NULL, sizeof(*S), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (S == MAP_FAILED)
		return 1;
	if (!strcmp(what, "seal") && (argc == 3 || argc == 4))
		rc = cmd_seal(argv[2], argc == 4 ? argv[3] : NULL);
	else if (!strcmp(what, "open") && argc == 4)
		rc = cmd_open(argv[2], argv[3]);
	else if (!strcmp(what, "wrap") && (argc == 3 || argc == 4))
		rc = cmd_wrap(argv[2], argc == 4 ? argv[3] : NULL);
	else if (!strcmp(what, "give") && argc == 3)
		rc = cmd_give(argv[2]);
	else if (!strcmp(what, "pcr") && argc == 2)
		rc = cmd_pcr();
	else if (!strcmp(what, "close") && (argc == 2 || argc == 3))
		rc = cmd_close(argc == 3 ? argv[2] : NULL);
	if (rc == 2)
		fputs("usage: hades-tpm seal ID [PCR7] | open SLOT OUT | wrap ID [PCR7] | give ID | pcr | close [SLOT]\n", stderr);
	else if (rc && S->why[0])
		fprintf(stderr, "hades-tpm: %s\n", S->why);
	wipe(S, sizeof(*S));
	return rc;
}
