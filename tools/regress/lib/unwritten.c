// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// To be loaded before a test that draws with the software GPU (rg_unwritten in regress.sh): the memory that malloc() and
// mmap() give is of 0xFF, not of zeros or of what was there, and so is that of a texture or a buffer as the driver makes
// it. As floats that is no number, as codes the greatest: what a table, a texture or a buffer leaves unwritten, and is
// read, changes the picture every time, and not one time in thousands (libplacebo-9991).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

__attribute__((constructor)) static void blocks(void)
{
    mallopt(M_PERTURB, 0x100); // (a block is given of the complement of the lowest byte)
}

void *mmap(void *at, size_t bytes, int prot, int flags, int fd, off_t offset)
{
    static void *(*real)(void *, size_t, int, int, int, off_t);
    if (!real)
        real = dlsym(RTLD_NEXT, "mmap");
    void *p = real(at, bytes, prot, flags, fd, offset);
    if (p == MAP_FAILED || !(prot & PROT_WRITE) || bytes < 65536 || bytes > ((size_t)512 << 20) ||
        (flags & (MAP_FIXED | MAP_STACK | MAP_NORESERVE)))
        return p;
    if (!(flags & MAP_ANONYMOUS)) {
        // memory with a descriptor, as lavapipe makes that of its textures; never a file
        char link[64], name[16] = "";
        snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
        if (readlink(link, name, sizeof name - 1) < 7 || memcmp(name, "/memfd:", 7))
            return p;
    }
    memset(p, 0xFF, bytes);
    return p;
}

void *mmap64(void *at, size_t bytes, int prot, int flags, int fd, off_t offset)
{
    return mmap(at, bytes, prot, flags, fd, offset);
}
