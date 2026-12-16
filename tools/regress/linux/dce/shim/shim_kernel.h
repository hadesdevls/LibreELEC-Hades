/* SPDX-License-Identifier: MIT */
/*
 * Hades: host test of the DCE byte tunnel. What the kernel headers give the display core, for a
 * userspace build of DC's own C files. Only what those files use; nothing here programs a register:
 * dm_read_reg_func() and dm_write_reg_func() are the fake register file of the test (fakereg.c).
 */
#ifndef HADES_SHIM_KERNEL_H
#define HADES_SHIM_KERNEL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef uint8_t __u8;
typedef uint16_t __u16;
typedef uint32_t __u32;
typedef uint64_t __u64;
typedef int8_t __s8;
typedef int16_t __s16;
typedef int32_t __s32;
typedef int64_t __s64;
typedef uint16_t __le16;
typedef uint32_t __le32;
typedef uint64_t __le64;
typedef uint16_t __be16;
typedef uint32_t __be32;
typedef uint64_t __be64;
typedef uint64_t dma_addr_t;
typedef uint64_t phys_addr_t;
typedef uint64_t resource_size_t;
typedef long long ktime_t;
typedef unsigned int gfp_t;
typedef _Bool bool_t;

#define __iomem
#define __user
#define __force
#define __packed __attribute__((packed))
#define __aligned(x) __attribute__((aligned(x)))
#define __maybe_unused __attribute__((unused))
#define __always_unused __attribute__((unused))
#undef __always_inline
#define __always_inline inline __attribute__((always_inline))
#define noinline __attribute__((noinline))
#define __printf(a, b) __attribute__((format(printf, a, b)))
#define __must_check
#define __init
#define __exit
#define __counted_by(x)
#define __nonstring
#define fallthrough __attribute__((__fallthrough__))
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define barrier() __asm__ __volatile__("" ::: "memory")

#define BIT(n) (1UL << (n))
#define BIT_ULL(n) (1ULL << (n))
#define GENMASK(h, l) (((~0UL) << (l)) & (~0UL >> (63 - (h))))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define container_of(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define DIV_ROUND_CLOSEST(x, d) (((x) + ((d) / 2)) / (d))
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))
#define rounddown(x, y) ((x) - ((x) % (y)))
#define lower_32_bits(n) ((u32)((n) & 0xffffffff))
#define upper_32_bits(n) ((u32)(((n) >> 16) >> 16))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min3(a, b, c) min(min(a, b), c)
#define max3(a, b, c) max(max(a, b), c)
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define max_t(t, a, b) ((t)(a) > (t)(b) ? (t)(a) : (t)(b))
#define clamp(v, lo, hi) min(max(v, lo), hi)
#define clamp_t(t, v, lo, hi) min_t(t, max_t(t, v, lo), hi)
#define clamp_val(v, lo, hi) clamp(v, lo, hi)
#define swap(a, b) do { __typeof__(a) __t = (a); (a) = (b); (b) = __t; } while (0)
#define abs(x) ({ __typeof__(x) __x = (x); __x < 0 ? -__x : __x; })
#define div_u64(a, b) ((u64)(a) / (u32)(b))
#define div_s64(a, b) ((s64)(a) / (s32)(b))
#define div64_u64(a, b) ((u64)(a) / (u64)(b))
#define div64_s64(a, b) ((s64)(a) / (s64)(b))
#define div64_u64_rem(a, b, r) ({ u64 __a = (a), __b = (b); *(r) = __a % __b; __a / __b; })
#define div_u64_rem(a, b, r) ({ u64 __a = (a); *(r) = __a % (b); __a / (b); })
#define do_div(n, base) ({ u32 __rem = (u32)((n) % (base)); (n) = (n) / (base); __rem; })
/*
 * As the kernel's: 1 for an option defined as 1 (flags.sh: CONFIG_DRM_AMD_DC_DCE, which the image has, and
 * which Linux 7.4 asks for in dce110_hw_sequencer_construct()), 0 for any other
 */
#define __ARG_PLACEHOLDER_1 0,
#define __take_second_arg(__ignored, val, ...) val
#define ____is_defined(arg1_or_junk) __take_second_arg(arg1_or_junk 1, 0)
#define ___is_defined(val) ____is_defined(__ARG_PLACEHOLDER_##val)
#define __is_defined(x) ___is_defined(x)
#define IS_ENABLED(option) __is_defined(option)
#define IS_BUILTIN(option) 0
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define MODULE_LICENSE(x)
#define static_assert(e, ...) _Static_assert(e, #e)
#define BUILD_BUG_ON(e) ((void)sizeof(char[1 - 2 * !!(e)]))

/* warnings: counted, never fatal (a DC ASSERT in a path under test is reported by the test) */
extern int shim_warnings;
#define WARN_ON(c) ({ int __c = !!(c); if (__c) { shim_warnings++; fprintf(stderr, "WARN_ON %s:%d %s\n", __FILE__, __LINE__, #c); } __c; })
#define WARN_ON_ONCE(c) WARN_ON(c)
#define WARN(c, ...) WARN_ON(c)
#define WARN_ONCE(c, ...) WARN_ON(c)
#define BUG_ON(c) do { if (c) abort(); } while (0)
#define BUG() abort()

/* memory */
#define GFP_KERNEL 0
#define GFP_ATOMIC 0
#define __GFP_ZERO 0
#define kzalloc(size, gfp) calloc(1, size)
#define kmalloc(size, gfp) malloc(size)
#define kcalloc(n, size, gfp) calloc(n, size)
#define kvzalloc(size, gfp) calloc(1, size)
#define kvmalloc(size, gfp) malloc(size)
#define kvcalloc(n, size, gfp) calloc(n, size)
#define vzalloc(size) calloc(1, size)
#define kfree(p) free((void *)(p))
#define kvfree(p) free((void *)(p))
#define vfree(p) free((void *)(p))
#define kmemdup(p, size, gfp) memcpy(malloc(size), p, size)
#define kzalloc_obj(x, ...) ((__typeof__(x) *)calloc(1, sizeof(x)))
#define kzalloc_objs(x, n, ...) ((__typeof__(x) *)calloc(n, sizeof(x)))
#define kmalloc_obj(x, ...) ((__typeof__(x) *)malloc(sizeof(x)))
#define kmalloc_array(n, size, gfp) calloc(n, size)

/* time */
#define udelay(x) do { } while (0)
#define ndelay(x) do { } while (0)
#define mdelay(x) do { } while (0)
#define msleep(x) do { } while (0)
#define usleep_range(a, b) do { } while (0)
#define fsleep(x) do { } while (0)
static inline ktime_t ktime_get(void) { return 0; }
static inline ktime_t ktime_get_raw(void) { return 0; }
static inline u64 ktime_get_raw_ns(void) { return 0; }
static inline u64 ktime_get_ns(void) { return 0; }
static inline s64 ktime_to_us(ktime_t t) { return t; }
static inline s64 ktime_to_ns(ktime_t t) { return t; }
static inline s64 ktime_us_delta(ktime_t a, ktime_t b) { return a - b; }
#define jiffies 0UL
#define HZ 100

/* printing */
#define printk(...) fprintf(stderr, __VA_ARGS__)
#define pr_info(...) fprintf(stderr, __VA_ARGS__)
#define pr_err(...) fprintf(stderr, __VA_ARGS__)
#define pr_warn(...) fprintf(stderr, __VA_ARGS__)
#define pr_debug(...) do { } while (0)
#define DRM_DEBUG_KMS(...) do { } while (0)
#define DRM_DEBUG_DRIVER(...) do { } while (0)
#define DRM_DEBUG(...) do { } while (0)
#define DRM_INFO(...) fprintf(stderr, __VA_ARGS__)
#define DRM_ERROR(...) fprintf(stderr, __VA_ARGS__)
#define DRM_WARN(...) fprintf(stderr, __VA_ARGS__)
#define DRM_DEBUG_ATOMIC(...) do { } while (0)
#define drm_dbg(d, ...) do { } while (0)
#define drm_dbg_kms(d, ...) do { } while (0)
#define drm_dbg_driver(d, ...) do { } while (0)
#define drm_dbg_atomic(d, ...) do { } while (0)
#define drm_dbg_dp(d, ...) do { } while (0)
#define drm_info(d, ...) fprintf(stderr, __VA_ARGS__)
#define drm_err(d, ...) fprintf(stderr, __VA_ARGS__)
#define drm_warn(d, ...) fprintf(stderr, __VA_ARGS__)
#define drm_warn_once(d, ...) fprintf(stderr, __VA_ARGS__)

static inline int scnprintf(char *buf, size_t size, const char *fmt, ...)
	__attribute__((format(printf, 3, 4)));
static inline int scnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (!size)
		return 0;
	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	if (n < 0)
		return 0;
	return (size_t)n >= size ? (int)size - 1 : n;
}

static inline const char *str_yes_no(bool v) { return v ? "yes" : "no"; }

/* locking and the rest: nothing runs concurrently in the test */
struct mutex { int dummy; };
struct kref { int refcount; };
struct list_head { struct list_head *next, *prev; };
struct work_struct { int dummy; };
struct delayed_work { int dummy; };
struct completion { int dummy; };
typedef struct { int counter; } atomic_t;
typedef struct { int dummy; } spinlock_t;
#define mutex_lock(m) do { } while (0)
#define mutex_unlock(m) do { } while (0)
#define kref_init(k) ((k)->refcount = 1)
#define kref_get(k) ((k)->refcount++)
#define kref_put(k, rel) (--(k)->refcount == 0 ? (rel(k), 1) : 0)
#define kref_read(k) ((k)->refcount)
#define cpu_to_le16(x) (x)
#define cpu_to_le32(x) (x)
#define le16_to_cpu(x) (x)
#define le32_to_cpu(x) (x)
#define cpu_to_be16(x) __builtin_bswap16(x)
#define cpu_to_be32(x) __builtin_bswap32(x)
#define be16_to_cpu(x) __builtin_bswap16(x)
#define be32_to_cpu(x) __builtin_bswap32(x)

static inline int ilog2(unsigned long v) { return v ? 63 - __builtin_clzl(v) : 0; }
#define is_power_of_2(n) ((n) != 0 && (((n) & ((n) - 1)) == 0))
#define hweight32(x) __builtin_popcount(x)
#define fls(x) ((x) ? 32 - __builtin_clz(x) : 0)
#define ffs(x) __builtin_ffs(x)

#define kgdb_breakpoint() do { } while (0)


/* Hades, Linux 7.4 tree: what the packet log of dc_resource.c (linux-9980) uses */
#define ATOMIC_INIT(i) { (i) }
static inline int atomic_inc_return(atomic_t *v) { return ++v->counter; }
static inline int atomic_read(const atomic_t *v) { return v->counter; }
#define time_before(a, b) ((long)((a) - (b)) < 0)
#define time_after(a, b) time_before(b, a)

#endif
