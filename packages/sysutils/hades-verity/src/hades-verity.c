// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
/*
 * Hades: SYSTEM checked as it is read, and the decisions of the boot partition, for the init of the initramfs. Only the
 * C library and the kernel: its device mapper (dm-verity), its keyrings and its RSA. Nothing of the drive runs for it.
 *
 * SYSTEM is a squashfs, and after it, in the same file, the hash tree of its blocks and a last block that says what they
 * are (scripts/system-verity writes them at the build, "seal" here for the owner of a system that was changed):
 *
 *   [squashfs, N blocks of 4096][hash tree of dm-verity, version 1, SHA-256][last block, 4096 bytes]
 *
 *   last block:  hades-verity 1\n
 *                blocks N\n
 *                root <64 hexadecimal digits>\n
 *                by build\n                 (or: by owner)
 *                sig LENGTH\n
 *                \n
 *                <signature, LENGTH bytes>, zeros, and in its last 32 bytes the SHA-256 of the 4064 before them
 *
 * A squashfs says its own size, so whatever mounts the file without looking at the end reads the same system.
 * The salt of the tree is the SHA-256 of "hades-system 1 N\n": the number of blocks is part of every hash, and the
 * root says it. "by build": the signature is a detached PKCS#7 of the root, in hexadecimal, with the key that signs the
 * modules of the kernel of the same build; the kernel itself checks it, against the certificate that it was built with
 * (root_hash_sig_key_desc of dm-verity). "by owner": RSA (PKCS#1 v1.5, SHA-256) of "hades-system 1\nblocks N\nroot R\n"
 * with the Secure Boot key of this computer, once a person said at the computer that this system starts always.
 *
 * A decision is a small text kept in two copies, NAME and NAME.2, in one folder of the boot partition:
 *
 *   hades-decision 1\n
 *   name NAME\n
 *   count C\n                    (one more at each change: the copy with the highest one is the last)
 *   size L\n                     (bytes of the text)
 *   sig BASE64\n                 (or: sig -)
 *   \n
 *   <the text, L bytes>
 *   end <SHA-256 of everything above, 64 hexadecimal digits>\n
 *
 * Its signature is RSA (PKCS#1 v1.5, SHA-256) of the file up to the text and with it, without the "sig" line, with the
 * same key. It counts only with a certificate that shim lists as enrolled at this start (MokListRT).
 *
 * usage:
 *   hades-verity open NAME FILE [ignore] [CERT EFIVARS]
 *            the device of the checked system: prints "/dev/dm-N build" or "/dev/dm-N owner". ignore: a block that does
 *            not match is given all the same, and said in the kernel log. CERT EFIVARS: what an owner's one is checked
 *            with. 0; 10: nothing after the squashfs; 11: a last block that is not whole, or of other sizes; 12: the
 *            signature is not of this kernel's build; 13: the tree is not the one of the root; 14: the signature is not
 *            of this computer's key; 20: something of the system failed
 *   hades-verity close NAME          the device taken away, and its file let go (5 seconds at most)
 *   hades-verity state NAME          good, or damaged (a block that did not match was read)
 *   hades-verity seal FILE KEY CERT  the tree and the last block of an owner added to FILE (what it had of them goes)
 *   hades-verity sum FILE...         SHA-256 of each
 *   hades-verity get DIR NAME [EFIVARS]
 *            the text of the last whole copy. With EFIVARS, only a copy signed for this computer (DIR/HADES-SB.CER).
 *            0; 1: there is none; 2: none of the copies is whole; 3: whole, not signed for this computer; 4: a file
 *            of before 3.0, printed as it is
 *   hades-verity put DIR NAME [KEY CERT]
 *            the standard input kept as the text, signed where KEY is given. 0; 5: only one copy; 6: none
 *   hades-verity drop DIR NAME       both copies away. 0; 6: one is still there
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/dm-ioctl.h>
#include <linux/fs.h>
#include <linux/keyctl.h>
#include <linux/loop.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#define BLOCK 4096
#define HASH 32
#define PER_BLOCK (BLOCK / HASH)
#define MAX_LEVELS 8
#define TEXT_MAX (64 * 1024) /* the most a decision holds */
#define SIG_MAX 1024	     /* RSA of up to 8192 bits */

enum {
	OK = 0,
	NONE = 1,
	BROKEN = 2,
	NOT_SIGNED = 3,
	OLD = 4,
	ONE_COPY = 5,
	NO_COPY = 6,
	NO_FOOTER = 10,
	BAD_FOOTER = 11,
	NOT_THIS_BUILD = 12,
	BAD_TREE = 13,
	NOT_THIS_OWNER = 14,
	FAILED = 20,
};

static void say(const char *f, ...)
{
	va_list a;

	fputs("hades-verity: ", stderr);
	va_start(a, f);
	vfprintf(stderr, f, a);
	va_end(a);
	fputc('\n', stderr);
}

/*
 * A power cut in the middle of a write, for tools/regress/boot (never in the image): HADES_CUT=N ends the program at the
 * Nth step that changes the disk, a write half done.
 */
#ifdef HADES_TEST
static bool cut(void)
{
	static int left = -1;

	if (left < 0)
		left = getenv("HADES_CUT") ? atoi(getenv("HADES_CUT")) : 0;
	return left > 0 && --left == 0;
}
#define CUT()                                                                                                          \
	do {                                                                                                           \
		if (cut())                                                                                             \
			_exit(99);                                                                                     \
	} while (0)
#else
#define CUT()                                                                                                          \
	do {                                                                                                           \
	} while (0)
#endif

/* ---- SHA-256 (FIPS 180-4) */

struct sha {
	uint32_t h[8];
	uint64_t n;
	uint8_t b[64];
};

static const uint32_t K[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
	0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
	0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
	0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
	0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
	0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static uint32_t ror(uint32_t x, int n)
{
	return x >> n | x << (32 - n);
}

static void sha_block(uint32_t *h, const uint8_t *p)
{
	uint32_t w[64], s[8], a, b;
	int i;

	for (i = 0; i < 16; i++)
		w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
	for (; i < 64; i++)
		w[i] = w[i - 16] + w[i - 7] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) +
		       (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
	memcpy(s, h, sizeof(s));
	for (i = 0; i < 64; i++) {
		a = s[7] + (ror(s[4], 6) ^ ror(s[4], 11) ^ ror(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i];
		b = (ror(s[0], 2) ^ ror(s[0], 13) ^ ror(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
		memmove(s + 1, s, 7 * sizeof(*s));
		s[4] += a;
		s[0] = a + b;
	}
	for (i = 0; i < 8; i++)
		h[i] += s[i];
}

static void sha_start(struct sha *s)
{
	static const uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
				       0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };

	memcpy(s->h, h, sizeof(h));
	s->n = 0;
}

static void sha_add(struct sha *s, const void *data, size_t n)
{
	const uint8_t *p = data;
	size_t have = s->n % 64, k;

	s->n += n;
	if (have) {
		k = n < 64 - have ? n : 64 - have;
		memcpy(s->b + have, p, k);
		p += k;
		n -= k;
		if (have + k < 64)
			return;
		sha_block(s->h, s->b);
	}
	for (; n >= 64; p += 64, n -= 64)
		sha_block(s->h, p);
	memcpy(s->b, p, n);
}

static void sha_end(struct sha *s, uint8_t *out)
{
	uint64_t bits = s->n * 8;
	size_t have = s->n % 64;
	int i;

	s->b[have++] = 0x80;
	if (have > 56) {
		memset(s->b + have, 0, 64 - have);
		sha_block(s->h, s->b);
		have = 0;
	}
	memset(s->b + have, 0, 56 - have);
	for (i = 0; i < 8; i++)
		s->b[56 + i] = bits >> (56 - 8 * i);
	sha_block(s->h, s->b);
	for (i = 0; i < 32; i++)
		out[i] = s->h[i / 4] >> (24 - 8 * (i % 4));
}

static void sha_of(const void *a, size_t an, const void *b, size_t bn, uint8_t *out)
{
	struct sha s;

	sha_start(&s);
	sha_add(&s, a, an);
	if (bn)
		sha_add(&s, b, bn);
	sha_end(&s, out);
}

static void hex(const uint8_t *in, char *out)
{
	int i;

	for (i = 0; i < HASH; i++)
		sprintf(out + 2 * i, "%02x", in[i]);
}

/* ---- files */

static bool read_at(int fd, void *buf, size_t n, off_t at)
{
	uint8_t *p = buf;
	ssize_t r;

	while (n) {
		r = pread(fd, p, n, at);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0) {
			if (!r)
				errno = EIO;
			return false;
		}
		p += r;
		at += r;
		n -= r;
	}
	return true;
}

static bool write_at(int fd, const void *buf, size_t n, off_t at)
{
	const uint8_t *p = buf;
	ssize_t r;

#ifdef HADES_TEST
	if (cut()) {
		if (pwrite(fd, p, n / 2, at) < 0)
			_exit(98);
		_exit(99);
	}
#endif
	while (n) {
		r = pwrite(fd, p, n, at);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return false;
		p += r;
		at += r;
		n -= r;
	}
	return true;
}

/* a whole regular file of up to max bytes (not a link), with a zero after it; NULL, and errno */
static uint8_t *read_file(const char *path, size_t max, size_t *n)
{
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC), e;
	struct stat st;
	uint8_t *b = NULL;

	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (size_t)st.st_size > max) {
		errno = EFBIG;
	} else if ((b = malloc(st.st_size + 1)) && !read_at(fd, b, st.st_size, 0)) {
		free(b);
		b = NULL;
	}
	e = errno;
	close(fd);
	errno = e;
	if (b) {
		b[st.st_size] = 0;
		*n = st.st_size;
	}
	return b;
}

/* a variable of efivarfs is not a regular file of a size to trust: read to its end */
static uint8_t *read_var(const char *path, size_t *n)
{
	static uint8_t b[256 * 1024];
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t r;

	*n = 0;
	if (fd < 0)
		return NULL;
	while (*n < sizeof(b) && (r = read(fd, b + *n, sizeof(b) - *n)) > 0)
		*n += r;
	close(fd);
	return b;
}

/* ---- the key of this computer, with the RSA of the kernel */

static long add_key(const char *type, const char *desc, const void *data, size_t n)
{
	return syscall(SYS_add_key, type, desc, data, n, KEY_SPEC_PROCESS_KEYRING);
}

static const char HOW[] = "enc=pkcs1 hash=sha256";

/* the signature of the digest with the private key: its length, or -1 */
static int key_sign(long key, const uint8_t *digest, uint8_t *sig)
{
	struct keyctl_pkey_query q = { 0 };
	struct keyctl_pkey_params p = { .key_id = key, .in_len = HASH };

	/* (the kernel takes no larger room for the signature than the key makes) */
	if (syscall(SYS_keyctl, KEYCTL_PKEY_QUERY, key, 0, HOW, &q) || q.max_sig_size > SIG_MAX)
		return -1;
	p.out_len = q.max_sig_size;
	return syscall(SYS_keyctl, KEYCTL_PKEY_SIGN, &p, HOW, digest, sig);
}

static bool key_verify(long key, const uint8_t *digest, const uint8_t *sig, size_t n)
{
	struct keyctl_pkey_params p = { .key_id = key, .in_len = HASH, .in2_len = n };

	return n && !syscall(SYS_keyctl, KEYCTL_PKEY_VERIFY, &p, HOW, digest, sig);
}

static int b64(int c)
{
	const char *s = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", *p = c ? strchr(s, c) : NULL;

	return p ? p - s : -1;
}

/* base64 of the text up to end, white space passed: the bytes, or -1 */
static ssize_t unbase64(const char *s, const char *end, uint8_t *out)
{
	uint32_t v = 0;
	ssize_t n = 0;
	int k = 0, d;

	for (; s < end && *s != '='; s++) {
		if (isspace((unsigned char)*s))
			continue;
		d = b64(*s);
		if (d < 0)
			return -1;
		v = v << 6 | d;
		if (++k % 4 == 0) {
			out[n++] = v >> 16;
			out[n++] = v >> 8;
			out[n++] = v;
			v = 0;
		}
	}
	for (; s < end; s++)
		if (*s != '=' && !isspace((unsigned char)*s))
			return -1;
	k %= 4;
	if (k == 1)
		return -1;
	if (k >= 2)
		out[n++] = v << (24 - 6 * k) >> 16;
	if (k == 3)
		out[n++] = v << 6 >> 8;
	return n;
}

static void base64(const uint8_t *in, size_t n, char *out)
{
	const char *s = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t i;

	for (i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);

		*out++ = s[v >> 18];
		*out++ = s[v >> 12 & 63];
		*out++ = i + 1 < n ? s[v >> 6 & 63] : '=';
		*out++ = i + 2 < n ? s[v & 63] : '=';
	}
	*out = 0;
}

/*
 * The digest signed with the key of the slot file whose certificate is cert: the slot may hold more than one while a
 * renewal is half way, and a signature is kept only when the certificate verifies it. The length, or 0.
 */
static int slot_sign(const char *slot, const char *cert, const uint8_t *digest, uint8_t *sig)
{
	static const char begin[] = "-----BEGIN PRIVATE KEY-----", end[] = "-----END PRIVATE KEY-----";
	size_t n, cn;
	uint8_t *raw = read_file(slot, 1 << 20, &n), *c = read_file(cert, 1 << 16, &cn), *der = NULL;
	char *p, *e, *next;
	long pub, key;
	int len = 0;

	if (!raw || !c) {
		say("%s: %s", raw ? cert : slot, strerror(errno));
		goto out;
	}
	pub = add_key("asymmetric", "hades-cert", c, cn);
	if (pub < 0) {
		say("%s: not a certificate for the kernel: %s", cert, strerror(errno));
		goto out;
	}
	der = malloc(n + 3);
	for (p = memmem(raw, n, begin, sizeof(begin) - 1); der && p && !len; p = next) {
		size_t left = (char *)raw + n - (p + 1);
		ssize_t dn;

		next = memmem(p + 1, left, begin, sizeof(begin) - 1);
		e = memmem(p, left + 1, end, sizeof(end) - 1);
		if (!e || (next && next < e))
			continue;
		dn = unbase64(p + sizeof(begin) - 1, e, der);
		key = dn > 0 ? add_key("asymmetric", "hades-key", der, dn) : -1;
		if (key < 0)
			continue;
		len = key_sign(key, digest, sig);
		if (len <= 0 || !key_verify(pub, digest, sig, len))
			len = 0;
		syscall(SYS_keyctl, KEYCTL_REVOKE, key);
	}
	if (!len)
		say("%s: no private key of the certificate %s that the kernel can sign with", slot, cert);
out:
	if (raw)
		explicit_bzero(raw, n);
	if (der)
		explicit_bzero(der, n + 3);
	free(raw);
	free(der);
	free(c);
	return len;
}

/* whether the certificate is one that shim says is enrolled at this start: its volatile copies MokListRT, MokListRT1... */
static bool enrolled(const char *efivars, const uint8_t *cert, size_t n)
{
	static const uint8_t x509[16] = { 0xa1, 0x59, 0xc0, 0xa5, 0xe4, 0x94, 0xa7, 0x4a,
					  0x87, 0xb5, 0xab, 0x15, 0x5c, 0x2b, 0xf0, 0x72 };
	uint8_t *all = NULL, *b, *p, *grown;
	size_t total = 0, got, i, at;
	uint32_t f[3];
	char path[512], num[12] = "";
	bool found = false;
	int k;

	for (k = 0; k < 64; k++) {
		if (k)
			snprintf(num, sizeof(num), "%d", k);
		snprintf(path, sizeof(path), "%s/MokListRT%s-605dab50-e046-4300-abb6-3dd810dd8b23", efivars, num);
		b = read_var(path, &got);
		if (!b || got < 4)
			break;
		/* boot services and runtime, not kept: what shim leaves. Anything else was put there by another hand */
		if (memcmp(b, "\x06\0\0\0", 4)) {
			total = 0;
			break;
		}
		grown = realloc(all, total + got - 4);
		if (!grown)
			break;
		all = grown;
		memcpy(all + total, b + 4, got - 4);
		total += got - 4;
	}
	/* EFI_SIGNATURE_LIST: its type, its size, the sizes of its head and of each entry; an entry: its owner, then the data */
	for (at = 0; !found && at + 28 <= total; at += f[0]) {
		p = all + at;
		memcpy(f, p + 16, 12);
		if (f[0] < 28 || f[0] > total - at || f[2] <= 16 || f[1] > f[0] - 28)
			break;
		if (memcmp(p, x509, 16) || f[2] - 16 != n)
			continue;
		for (i = 28 + f[1]; !found && i + f[2] <= f[0]; i += f[2])
			found = !memcmp(p + i + 16, cert, n);
	}
	free(all);
	return found;
}

/* the digest signed for this computer: by the certificate, which shim says is enrolled */
static bool owner_signed(const char *certfile, const char *efivars, const uint8_t *digest, const uint8_t *sig, size_t n)
{
	size_t cn;
	uint8_t *cert = read_file(certfile, 1 << 16, &cn);
	bool good = false;
	long key;

	if (cert && enrolled(efivars, cert, cn)) {
		key = add_key("asymmetric", "hades-cert", cert, cn);
		good = key >= 0 && key_verify(key, digest, sig, n);
	}
	free(cert);
	return good;
}

/* ---- the last block of SYSTEM */

struct footer {
	uint64_t blocks;
	char root[65];
	bool owner;
	size_t sign;
	uint8_t sig[BLOCK];
};

static void salt_of(uint64_t blocks, uint8_t *salt)
{
	char s[64];

	sha_of(s, snprintf(s, sizeof(s), "hades-system 1 %" PRIu64 "\n", blocks), NULL, 0, salt);
}

static void owner_digest(uint64_t blocks, const char *root, uint8_t *digest)
{
	char s[160];

	sha_of(s, snprintf(s, sizeof(s), "hades-system 1\nblocks %" PRIu64 "\nroot %s\n", blocks, root), NULL, 0, digest);
}

/* the blocks of each level of the tree, the one over the data first: their number */
static int levels_of(uint64_t blocks, uint64_t *n, uint64_t *total)
{
	int k = 0;

	*total = 0;
	do {
		blocks = (blocks + PER_BLOCK - 1) / PER_BLOCK;
		n[k++] = blocks;
		*total += blocks;
	} while (blocks > 1 && k < MAX_LEVELS);
	return k;
}

static int footer_read(int fd, struct footer *f)
{
	uint8_t b[BLOCK], sum[HASH];
	uint64_t n[MAX_LEVELS], tree;
	struct stat st;
	char by[8] = "", nl[2] = "";
	int at = 0;

	if (fstat(fd, &st))
		return FAILED;
	if (st.st_size < 4 * BLOCK || st.st_size % BLOCK)
		return NO_FOOTER;
	if (!read_at(fd, b, BLOCK, st.st_size - BLOCK))
		return FAILED;
	if (memcmp(b, "hades-verity ", 13))
		return NO_FOOTER;
	sha_of(b, BLOCK - HASH, NULL, 0, sum);
	if (memcmp(sum, b + BLOCK - HASH, HASH))
		return BAD_FOOTER;
	b[BLOCK - HASH] = 0;
	memset(f, 0, sizeof(*f));
	if (sscanf((char *)b, "hades-verity 1\nblocks %" SCNu64 "\nroot %64[0-9a-f]\nby %7[a-z]\nsig %zu%1[\n]%n", &f->blocks,
		   f->root, by, &f->sign, nl, &at) != 5 ||
	    b[at] != '\n' || strlen(f->root) != 64 || !f->sign || f->sign > (size_t)(BLOCK - HASH - at - 1))
		return BAD_FOOTER;
	if (strcmp(by, "build") && strcmp(by, "owner"))
		return BAD_FOOTER;
	f->owner = !strcmp(by, "owner");
	memcpy(f->sig, b + at + 1, f->sign);
	if (f->blocks < 2 || f->blocks > (uint64_t)st.st_size / BLOCK)
		return BAD_FOOTER;
	levels_of(f->blocks, n, &tree);
	return (f->blocks + tree + 1) * BLOCK == (uint64_t)st.st_size ? OK : BAD_FOOTER;
}

/* ---- the device */

struct dm {
	struct dm_ioctl h;
	char data[8192];
};

static int dm_fd = -1;

static bool dm_do(unsigned long cmd, struct dm *d, const char *name, uint32_t flags)
{
	if (dm_fd < 0)
		dm_fd = open("/dev/mapper/control", O_RDWR | O_CLOEXEC);
	if (dm_fd < 0)
		return false;
	d->h.version[0] = DM_VERSION_MAJOR;
	d->h.version[1] = 0;
	d->h.version[2] = 0;
	d->h.data_size = sizeof(*d);
	d->h.data_start = offsetof(struct dm, data);
	d->h.flags = flags;
	snprintf(d->h.name, sizeof(d->h.name), "%s", name);
	return !ioctl(dm_fd, cmd, d);
}

static void nap(int ms)
{
	struct timespec t = { ms / 1000, ms % 1000 * 1000000L };

	nanosleep(&t, NULL);
}

/* the file as a read-only loop device that goes by itself once nothing holds it: its descriptor, and its number */
static int loop_open(int file, int *number)
{
	struct loop_config c = { .fd = file, .info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR };
	int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC), fd = -1, try;
	char path[32];

	for (try = 0; ctl >= 0 && try < 64; try++) {
		*number = ioctl(ctl, LOOP_CTL_GET_FREE);
		if (*number < 0)
			break;
		snprintf(path, sizeof(path), "/dev/loop%d", *number);
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			break;
		if (!ioctl(fd, LOOP_CONFIGURE, &c))
			break;
		close(fd);
		fd = -1;
		if (errno != EBUSY)
			break;
	}
	if (ctl >= 0) {
		int e = errno;

		close(ctl);
		errno = e;
	}
	return fd;
}

static int close_device(const char *name)
{
	static struct dm d;
	unsigned int major = 0, minor = 0;
	struct loop_info64 info;
	char path[32], *p;
	int i, fd;

	/* the loop device under it, for the wait for its end */
	memset(&d, 0, sizeof(d));
	if (dm_do(DM_TABLE_STATUS, &d, name, DM_STATUS_TABLE_FLAG) && d.h.target_count) {
		p = (char *)&d + d.h.data_start + sizeof(struct dm_target_spec);
		if (sscanf(p, "%*u %u:%u", &major, &minor) != 2)
			major = 0;
	}
	for (i = 0;; i++) {
		memset(&d, 0, sizeof(d));
		if (dm_do(DM_DEV_REMOVE, &d, name, 0) || errno == ENXIO)
			break;
		if (errno != EBUSY || i == 50) {
			say("%s could not be taken away: %s", name, strerror(errno));
			return FAILED;
		}
		nap(100);
	}
	if (major != 7)
		return OK;
	snprintf(path, sizeof(path), "/dev/loop%u", minor);
	for (i = 0; i < 50; i++) {
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			return OK;
		if (ioctl(fd, LOOP_GET_STATUS64, &info)) {
			close(fd);
			return OK;
		}
		close(fd);
		nap(100);
	}
	say("%s still holds its file", path);
	return FAILED;
}

static int open_device(const char *name, const char *path, bool ignore, const char *cert, const char *efivars)
{
	static struct dm d;
	static uint8_t block[BLOCK] __attribute__((aligned(BLOCK)));
	struct dm_target_spec *t = (void *)d.data;
	uint8_t salt[HASH], digest[HASH];
	char salthex[65], opt[128] = "", dev[32];
	struct footer f;
	int file = open(path, O_RDONLY | O_CLOEXEC), loop, number, rc, fd, i, e;

	if (file < 0) {
		say("%s: %s", path, strerror(errno));
		return FAILED;
	}
	rc = footer_read(file, &f);
	if (rc) {
		if (rc != NO_FOOTER)
			say("%s: its last block is not whole", path);
		return rc;
	}
	if (f.owner) {
		owner_digest(f.blocks, f.root, digest);
		if (!cert || !owner_signed(cert, efivars, digest, f.sig, f.sign)) {
			say("%s: not signed with a key of this computer", path);
			return NOT_THIS_OWNER;
		}
	} else if (add_key("user", "hades-system-root", f.sig, f.sign) < 0) {
		say("the signature could not be given to the kernel: %s", strerror(errno));
		return FAILED;
	}
	loop = loop_open(file, &number);
	if (loop < 0) {
		say("%s: no loop device: %s", path, strerror(errno));
		return FAILED;
	}
	memset(&d, 0, sizeof(d));
	if (!dm_do(DM_DEV_CREATE, &d, name, 0)) {
		say("no device %s: %s", name, strerror(errno));
		return FAILED;
	}
	snprintf(dev, sizeof(dev), "/dev/dm-%u", minor((dev_t)d.h.dev));
	salt_of(f.blocks, salt);
	hex(salt, salthex);
	i = (ignore ? 1 : 0) + (f.owner ? 0 : 2);
	if (i)
		snprintf(opt, sizeof(opt), " %d%s%s", i, ignore ? " ignore_corruption" : "",
			 f.owner ? "" : " root_hash_sig_key_desc hades-system-root");
	memset(&d, 0, sizeof(d));
	t->sector_start = 0;
	t->length = f.blocks * (BLOCK / 512);
	strcpy(t->target_type, "verity");
	snprintf((char *)(t + 1), sizeof(d.data) - sizeof(*t),
		 "1 /dev/loop%d /dev/loop%d %d %d %" PRIu64 " %" PRIu64 " sha256 %s %s%s", number, number, BLOCK, BLOCK, f.blocks,
		 f.blocks, f.root, salthex, opt);
	d.h.target_count = 1;
	if (!dm_do(DM_TABLE_LOAD, &d, name, DM_READONLY_FLAG)) {
		e = errno;
		close_device(name);
		if (e == ENOKEY || e == EKEYREJECTED || e == EBADMSG || e == EKEYEXPIRED || e == EKEYREVOKED) {
			say("%s: its signature is not of the build of this kernel: %s", path, strerror(e));
			return NOT_THIS_BUILD;
		}
		say("%s: the kernel does not take it: %s", path, strerror(e));
		return FAILED;
	}
	/* (the table holds it from here on, and it goes with the table) */
	close(loop);
	memset(&d, 0, sizeof(d));
	if (!dm_do(DM_DEV_SUSPEND, &d, name, 0)) {
		say("%s: the device could not start: %s", path, strerror(errno));
		close_device(name);
		return FAILED;
	}
	/* its first and last block, now: a tree that is not the one of the root is said here, not at the mount */
	for (i = 0; (fd = open(dev, O_RDONLY | O_CLOEXEC)) < 0 && i < 50; i++)
		nap(20);
	if (fd < 0) {
		say("%s: %s", dev, strerror(errno));
		close_device(name);
		return FAILED;
	}
	rc = read_at(fd, block, BLOCK, 0) && read_at(fd, block, BLOCK, (f.blocks - 1) * BLOCK) ? OK : BAD_TREE;
	close(fd);
	if (rc) {
		say("%s: its blocks are not those that its root says", path);
		close_device(name);
		return rc;
	}
	printf("%s %s\n", dev, f.owner ? "owner" : "build");
	return OK;
}

static int state_of(const char *name)
{
	static struct dm d;
	char *p;

	if (!dm_do(DM_TABLE_STATUS, &d, name, 0) || !d.h.target_count)
		return FAILED;
	p = (char *)&d + d.h.data_start + sizeof(struct dm_target_spec);
	puts(*p == 'V' ? "good" : "damaged");
	return OK;
}

/* ---- the tree and the last block of an owner */

static int seal_file(const char *path, const char *slot, const char *cert)
{
	uint64_t blocks, n[MAX_LEVELS], total, i, at;
	uint8_t salt[HASH], digest[HASH], *lev[MAX_LEVELS] = { 0 }, b[BLOCK], *data;
	struct footer f;
	struct stat st;
	struct sha s;
	char root[65];
	int fd = open(path, O_RDWR | O_CLOEXEC), k, l, len, rc = FAILED;

	if (fd < 0 || fstat(fd, &st)) {
		say("%s: %s", path, strerror(errno));
		return FAILED;
	}
	/* (a last block that is not whole, or its tree, is part of the data: a squashfs passes what comes after it) */
	blocks = (st.st_size + BLOCK - 1) / BLOCK;
	if (footer_read(fd, &f) == OK)
		blocks = f.blocks;
	if (blocks < 2)
		return FAILED;
	l = levels_of(blocks, n, &total);
	salt_of(blocks, salt);
	data = malloc(256 * BLOCK);
	for (k = 0; k < l; k++)
		if (!(lev[k] = calloc(n[k], BLOCK)))
			goto out;
	if (!data)
		goto out;
	for (i = 0; i < blocks; i++) {
		if (i % 256 == 0) {
			uint64_t want = blocks - i < 256 ? blocks - i : 256, there = st.st_size - i * BLOCK;

			memset(data, 0, 256 * BLOCK);
			if (!read_at(fd, data, want * BLOCK < there ? want * BLOCK : there, i * BLOCK)) {
				say("%s cannot be read whole: %s", path, strerror(errno));
				goto out;
			}
		}
		sha_start(&s);
		sha_add(&s, salt, HASH);
		sha_add(&s, data + i % 256 * BLOCK, BLOCK);
		sha_end(&s, lev[0] + i * HASH);
	}
	for (k = 1; k < l; k++)
		for (i = 0; i < n[k - 1]; i++)
			sha_of(salt, HASH, lev[k - 1] + i * BLOCK, BLOCK, lev[k] + i * HASH);
	sha_of(salt, HASH, lev[l - 1], BLOCK, digest);
	hex(digest, root);
	memset(b, 0, sizeof(b));
	memset(&f, 0, sizeof(f));
	owner_digest(blocks, root, digest);
	len = slot_sign(slot, cert, digest, f.sig);
	if (!len)
		goto out;
	at = snprintf((char *)b, sizeof(b), "hades-verity 1\nblocks %" PRIu64 "\nroot %s\nby owner\nsig %d\n\n", blocks, root, len);
	memcpy(b + at, f.sig, len);
	sha_of(b, BLOCK - HASH, NULL, 0, b + BLOCK - HASH);
	/* the top of the tree first, the last block at the very end, once the tree is on the disk */
	at = blocks;
	for (k = l - 1; k >= 0; k--) {
		if (!write_at(fd, lev[k], n[k] * BLOCK, at * BLOCK))
			goto full;
		at += n[k];
	}
	CUT();
	if (fsync(fd) || !write_at(fd, b, BLOCK, at * BLOCK) || ftruncate(fd, (at + 1) * BLOCK) || fsync(fd))
		goto full;
	rc = OK;
	goto out;
full:
	say("%s: the tree could not be written: %s", path, strerror(errno));
	/* as it was: what was written after the data goes */
	if (ftruncate(fd, st.st_size) || fsync(fd))
		say("%s: %s", path, strerror(errno));
out:
	for (k = 0; k < l; k++)
		free(lev[k]);
	free(data);
	close(fd);
	return rc;
}

/* ---- the decisions of the boot partition */

struct decision {
	bool there;  /* the file is there */
	bool old;    /* a file of before 3.0 */
	bool whole;  /* its sum is right */
	bool signed_; /* signed for this computer */
	uint64_t count;
	uint8_t *raw, *text;
	size_t rawn, n;
};

static void path_of(char *out, size_t max, const char *dir, const char *name, int copy, const char *more)
{
	snprintf(out, max, "%s/%s%s%s", dir, name, copy ? ".2" : "", more);
}

static bool good_name(const char *s)
{
	return *s && strlen(s) < 64 && s[strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789-")] == 0;
}

/* what is signed: the head without its "sig" line, and the text */
static void text_digest(const char *name, uint64_t count, const uint8_t *text, size_t n, uint8_t *digest)
{
	char head[192];

	sha_of(head, snprintf(head, sizeof(head), "hades-decision 1\nname %s\ncount %" PRIu64 "\nsize %zu\n\n", name, count, n),
	       text, n, digest);
}

static void decision_read(const char *dir, const char *name, int copy, const char *efivars, struct decision *d)
{
	char path[512], got[64] = "", sig64[2 * SIG_MAX] = "", sum[65], head[8], *end;
	uint8_t digest[HASH], sig[2 * SIG_MAX];
	ssize_t n;
	int at = 0;

	memset(d, 0, sizeof(*d));
	path_of(path, sizeof(path), dir, name, copy, "");
	d->raw = read_file(path, TEXT_MAX + 8192, &d->rawn);
	d->there = d->raw || errno != ENOENT;
	if (!d->raw)
		return;
	if (d->rawn < 15 || memcmp(d->raw, "hades-decision ", 15)) {
		d->old = true;
		return;
	}
	if (sscanf((char *)d->raw, "hades-decision 1\nname %63[a-z0-9-]\ncount %" SCNu64 "\nsize %zu\nsig %2047s%7[\n]%n", got, &d->count,
		   &d->n, sig64, head, &at) != 5 ||
	    strcmp(got, name) || d->n > TEXT_MAX)
		return;
	/* (the blank line after the head may run into line ends of the text: the head ends with exactly two) */
	end = strstr((char *)d->raw, "\nsig ");
	end = end ? strstr(end, "\n\n") : NULL;
	if (!end)
		return;
	at = end + 2 - (char *)d->raw;
	if (d->rawn != at + d->n + 4 + 64 + 1)
		return;
	sha_of(d->raw, at + d->n, NULL, 0, digest);
	hex(digest, sum);
	if (memcmp(d->raw + at + d->n, "end ", 4) || memcmp(d->raw + at + d->n + 4, sum, 64) || d->raw[d->rawn - 1] != '\n')
		return;
	d->text = d->raw + at;
	d->whole = true;
	if (!efivars || !strcmp(sig64, "-"))
		return;
	n = unbase64(sig64, sig64 + strlen(sig64), sig);
	if (n <= 0)
		return;
	text_digest(name, d->count, d->text, d->n, digest);
	path_of(path, sizeof(path), dir, "HADES-SB.CER", 0, "");
	d->signed_ = owner_signed(path, efivars, digest, sig, n);
}

static int decision_get(const char *dir, const char *name, const char *efivars)
{
	struct decision d[2], *best = NULL;
	int k;

	for (k = 0; k < 2; k++) {
		decision_read(dir, name, k, efivars, &d[k]);
		if (d[k].whole && (!efivars || d[k].signed_) && (!best || d[k].count > best->count))
			best = &d[k];
	}
	if (best) {
		fwrite(best->text, 1, best->n, stdout);
		return fflush(stdout) ? FAILED : OK;
	}
	if (d[0].whole || d[1].whole)
		return NOT_SIGNED;
	if (!d[0].there && !d[1].there)
		return NONE;
	if (d[0].old && !d[1].there) {
		fwrite(d[0].raw, 1, d[0].rawn, stdout);
		return fflush(stdout) ? FAILED : OLD;
	}
	return BROKEN;
}

/* one copy written: next to its name, through to the disk, read back from there, and then in its place */
static bool copy_write(const char *dir, const char *name, int copy, const uint8_t *data, size_t n)
{
	char path[512], new[512];
	uint8_t *back = NULL;
	size_t got = 0;
	int fd, held, dfd;
	bool ok;

	path_of(path, sizeof(path), dir, name, copy, "");
	path_of(new, sizeof(new), dir, name, copy, ".new");
	if (unlink(new) && errno != ENOENT)
		return false;
	CUT();
	fd = open(new, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	if (fd < 0)
		return false;
	CUT();
	ok = write_at(fd, data, n, 0) && !fsync(fd) && !posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
	ok = !close(fd) && ok;
	CUT();
	if (ok)
		back = read_file(new, n, &got);
	ok = ok && back && got == n && !memcmp(back, data, n);
	free(back);
	if (!ok) {
		unlink(new);
		return false;
	}
	/* (the file of before is held until the rename is on the disk: a FAT frees its clusters once nothing holds it, and
	 * a disk with a write cache could keep that and lose the rename) */
	held = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (rename(new, path)) {
		if (held >= 0)
			close(held);
		unlink(new);
		return false;
	}
	CUT();
	fd = open(path, O_RDONLY | O_CLOEXEC);
	ok = fd >= 0 && !fsync(fd);
	if (fd >= 0)
		close(fd);
	dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd >= 0) {
		ok = !fsync(dfd) && ok;
		close(dfd);
	}
	if (held >= 0)
		close(held);
	CUT();
	return ok;
}

static int decision_put(const char *dir, const char *name, const char *slot, const char *cert)
{
	static uint8_t text[TEXT_MAX + 1], out[TEXT_MAX + 8192];
	struct decision d[2];
	uint8_t digest[HASH], sig[SIG_MAX];
	char sig64[2 * SIG_MAX] = "-", sum[65];
	uint64_t count = 0;
	size_t n = 0, at;
	ssize_t r;
	int k, first, done = 0, len;

	while (n < sizeof(text) && (r = read(0, text + n, sizeof(text) - n)) > 0)
		n += r;
	if (n > TEXT_MAX)
		return NO_COPY;
	for (k = 0; k < 2; k++) {
		decision_read(dir, name, k, NULL, &d[k]);
		if (d[k].whole && d[k].count > count)
			count = d[k].count;
	}
	/* (the copy that is not the last one goes first: what a cut leaves is a whole one of before or of now) */
	first = d[1].whole && (!d[0].whole || d[1].count > d[0].count) ? 0 : 1;
	if (!d[0].whole && !d[1].whole && !d[0].old)
		first = 0;
	count++;
	if (slot) {
		text_digest(name, count, text, n, digest);
		len = slot_sign(slot, cert, digest, sig);
		if (!len)
			return NO_COPY;
		base64(sig, len, sig64);
	}
	at = snprintf((char *)out, sizeof(out), "hades-decision 1\nname %s\ncount %" PRIu64 "\nsize %zu\nsig %s\n\n", name, count, n,
		      sig64);
	memcpy(out + at, text, n);
	at += n;
	sha_of(out, at, NULL, 0, digest);
	hex(digest, sum);
	at += sprintf((char *)out + at, "end %s\n", sum);
	/* (each takes the place of the one of before only once it was read back from the disk) */
	done += copy_write(dir, name, first, out, at);
	done += copy_write(dir, name, !first, out, at);
	if (done < 2)
		say("%s: %s", name, done ? "only one of its two copies could be written" : "it could not be written");
	return done == 2 ? OK : done ? ONE_COPY : NO_COPY;
}

static int decision_drop(const char *dir, const char *name)
{
	char path[512];
	int k, dfd, rc = OK;

	/* (the second copy first: what a cut leaves is the first, whole) */
	for (k = 1; k >= 0; k--) {
		path_of(path, sizeof(path), dir, name, k, ".new");
		unlink(path);
		path_of(path, sizeof(path), dir, name, k, "");
		CUT();
		if (unlink(path) && errno != ENOENT)
			rc = NO_COPY;
	}
	dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd < 0 || fsync(dfd))
		rc = NO_COPY;
	return rc;
}

static int sum_file(const char *path)
{
	static uint8_t b[1 << 20];
	uint8_t digest[HASH];
	char text[65];
	struct sha s;
	ssize_t r;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return FAILED;
	sha_start(&s);
	while ((r = read(fd, b, sizeof(b))) > 0)
		sha_add(&s, b, r);
	close(fd);
	if (r < 0)
		return FAILED;
	sha_end(&s, digest);
	hex(digest, text);
	printf("%s  %s\n", text, path);
	return OK;
}

int main(int argc, char **argv)
{
	const char *c = argc > 1 ? argv[1] : "";
	bool ignore = argc > 4 && !strcmp(argv[4], "ignore");
	int more = argc - (ignore ? 5 : 4), i, rc = 0;

	umask(022);
	if (!strcmp(c, "open") && argc >= 4 && (more == 0 || more == 2))
		return open_device(argv[2], argv[3], ignore, more ? argv[argc - 2] : NULL, more ? argv[argc - 1] : NULL);
	if (!strcmp(c, "close") && argc == 3)
		return close_device(argv[2]);
	if (!strcmp(c, "state") && argc == 3)
		return state_of(argv[2]);
	if (!strcmp(c, "seal") && argc == 5)
		return seal_file(argv[2], argv[3], argv[4]);
	if (!strcmp(c, "sum") && argc > 2) {
		for (i = 2; i < argc; i++)
			rc |= sum_file(argv[i]);
		return rc;
	}
	if (!strcmp(c, "get") && (argc == 4 || argc == 5) && good_name(argv[3]))
		return decision_get(argv[2], argv[3], argc == 5 ? argv[4] : NULL);
	if (!strcmp(c, "put") && (argc == 4 || argc == 6) && good_name(argv[3]))
		return decision_put(argv[2], argv[3], argc == 6 ? argv[4] : NULL, argc == 6 ? argv[5] : NULL);
	if (!strcmp(c, "drop") && argc == 4 && good_name(argv[3]))
		return decision_drop(argv[2], argv[3]);
	fputs("usage: hades-verity open|close|state|seal|sum|get|put|drop ... (its source says how)\n", stderr);
	return 64;
}
