/* SPDX-License-Identifier: MIT */
/*
 * Hades: host test of the DCE byte tunnel. Stands in for dc/os_types.h in the staged copy of the
 * display core: the same DC macros (ASSERT, BREAK_TO_DEBUGGER, DC_ERR...), on shim_kernel.h instead
 * of the kernel headers.
 */
#ifndef _OS_TYPES_H_
#define _OS_TYPES_H_

#include "shim_kernel.h"
#include "cgs_common.h"

#if defined(__BIG_ENDIAN) && !defined(BIGENDIAN_CPU)
#define BIGENDIAN_CPU
#elif !defined(LITTLEENDIAN_CPU)
#define LITTLEENDIAN_CPU
#endif

#undef FRAME_SIZE

#define dm_output_to_console(fmt, ...) DRM_DEBUG_KMS(fmt, ##__VA_ARGS__)

#define dm_error(fmt, ...) DRM_ERROR(fmt, ##__VA_ARGS__)

#define dc_breakpoint()		do {} while (0)

#define ASSERT_CRITICAL(expr) do {		\
		if (WARN_ON(!(expr)))		\
			dc_breakpoint();	\
	} while (0)

#define ASSERT(expr) do {			\
		if (WARN_ON_ONCE(!(expr)))	\
			dc_breakpoint();	\
	} while (0)

#define BREAK_TO_DEBUGGER() \
	do { \
		shim_warnings++; \
		fprintf(stderr, "BREAK_TO_DEBUGGER %s():%d\n", __func__, __LINE__); \
	} while (0)

#define DC_ERR(...)  do { \
	dm_error(__VA_ARGS__); \
	BREAK_TO_DEBUGGER(); \
} while (0)

#endif /* _OS_TYPES_H_ */
