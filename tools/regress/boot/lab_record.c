// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
/*
 * lab_record.c: all that the kernel of a test (User-Mode Linux, uml_pc.py) writes to its disks, in order, for what the
 * power going at any of those writes would leave (crypt_cut_test.py). Loaded before the kernel's own libraries (LD_PRELOAD).
 * LAB_TARGETS: the files of the disks, "path:path"; LAB_LOG: where each record goes: what it was (W written, with its bytes
 * after it; Z zeros, for a discard too; S flushed), the number of the file, and where and how much.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

#define REAL(f) ({ static __typeof__(&f) r; if (!r) r = dlsym(RTLD_NEXT, #f); r; })

static int to = -1;
static unsigned char of[1024];	/* the number of the file of a descriptor, from 1 */

struct record {
	uint32_t what, file;
	uint64_t at, size;
};

static void put(int what, int fd, uint64_t at, const void *data, uint64_t size)
{
	struct record r = { what, of[fd] - 1, at, size };
	struct iovec v[2] = { { &r, sizeof(r) }, { (void *)data, data ? size : 0 } };
	int e = errno;

	if (REAL(writev)(to, v, 2) != (ssize_t)(sizeof(r) + v[1].iov_len))
		abort();
	errno = e;
}

static int opened(int fd, int flags)
{
	const char *targets = getenv("LAB_TARGETS");
	struct stat a, b;
	char path[4096], *at, *save;
	int e = errno, n = 0;

	if (fd < 0 || fd >= 1024 || !targets)
		return fd;
	of[fd] = 0;
	if ((flags & O_ACCMODE) != O_RDONLY && !fstat(fd, &a)) {
		strncpy(path, targets, sizeof(path) - 1);
		path[sizeof(path) - 1] = 0;
		for (at = strtok_r(path, ":", &save); at; at = strtok_r(NULL, ":", &save)) {
			n++;
			if (!stat(at, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino)
				of[fd] = n;
		}
		if (of[fd] && to < 0)
			to = fcntl(REAL(open)(getenv("LAB_LOG"), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600), F_DUPFD_CLOEXEC, 900);
	}
	errno = e;
	return fd;
}

#define OPEN(name) \
int name(const char *path, int flags, ...) \
{ \
	mode_t mode = 0; \
	va_list a; \
	if (flags & (O_CREAT | O_TMPFILE)) { \
		va_start(a, flags); \
		mode = va_arg(a, mode_t); \
		va_end(a); \
	} \
	return opened(REAL(name)(path, flags, mode), flags); \
}
OPEN(open)
OPEN(open64)

#define ON(fd) ((fd) >= 0 && (fd) < 1024 && of[fd])

ssize_t pwrite(int fd, const void *data, size_t size, off_t at)
{
	ssize_t got = REAL(pwrite)(fd, data, size, at);

	if (ON(fd) && got > 0)
		put('W', fd, at, data, got);
	return got;
}

ssize_t pwrite64(int fd, const void *data, size_t size, off64_t at)
{
	ssize_t got = REAL(pwrite64)(fd, data, size, at);

	if (ON(fd) && got > 0)
		put('W', fd, at, data, got);
	return got;
}

int fallocate(int fd, int mode, off_t at, off_t size)
{
	int got = REAL(fallocate)(fd, mode, at, size);

	if (ON(fd) && !got)
		put('Z', fd, at, NULL, size);
	return got;
}

int fallocate64(int fd, int mode, off64_t at, off64_t size)
{
	int got = REAL(fallocate64)(fd, mode, at, size);

	if (ON(fd) && !got)
		put('Z', fd, at, NULL, size);
	return got;
}

int fsync(int fd)
{
	int got = REAL(fsync)(fd);

	if (ON(fd) && !got)
		put('S', fd, 0, NULL, 0);
	return got;
}

int fdatasync(int fd)
{
	int got = REAL(fdatasync)(fd);

	if (ON(fd) && !got)
		put('S', fd, 0, NULL, 0);
	return got;
}

int close(int fd)
{
	if (fd >= 0 && fd < 1024)
		of[fd] = 0;
	return REAL(close)(fd);
}
