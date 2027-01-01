/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The direct backend of the driver, whole, for va_driver_test.c: what copies a decoded picture to its
 * surface is exportCudaPtr() of DIRECT_BACKEND. The other backend is not built (it is not the one used).
 */
#include "direct/direct-export-buf.c"

const NVBackend EGL_BACKEND = {.name = "none"};

// (for the EGL display of a client: there is none)
__eglMustCastToProperFunctionPointerType EGLAPIENTRY eglGetProcAddress(const char *name) {
    return NULL;
}
