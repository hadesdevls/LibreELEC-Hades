// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What leds-steam-machine.c, cros-ec-cec.c and cec-notifier.c use of Linux, for steam_machine_test.c: memory, lists,
// locks that count, the LED class, the DMI of the PC and the ports of its controller, which the test makes up.
#pragma once
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#define __init
#define __exit
#define __maybe_unused __attribute__((unused))
#define GFP_KERNEL 0
#define BIT(n) (1UL << (n))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_LICENSE(x)
#define MODULE_DEVICE_TABLE(type, name)
#define EXPORT_SYMBOL_GPL(x) struct nothing_##x
#define module_init(f) static __maybe_unused int (*the_init)(void) = f;
#define module_exit(f) static __maybe_unused void (*the_exit)(void) = f;
#define IS_ENABLED(x) 1
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p) ((long)(p))
#define ERR_PTR(e) ((void *)(intptr_t)(e))
#define WARN_ON(x) (x)

struct device { struct device *parent; void *data; const char *name; };
struct device_driver_pm { int (*resume)(struct device *dev); };
struct attribute { const char *name; };
struct attribute_group { struct attribute **attrs; };
struct device_attribute {
	struct attribute attr;
	ssize_t (*store)(struct device *, struct device_attribute *, const char *, size_t);
};
#define DEVICE_ATTR_WO(n) struct device_attribute dev_attr_##n = { { #n }, n##_store }
#define ATTRIBUTE_GROUPS(n) \
	static const struct attribute_group n##_group = { n##_attrs }; \
	static const struct attribute_group *n##_groups[] = { &n##_group, NULL }

static inline void *dev_get_drvdata(struct device *dev) { return dev->data; }
#define dev_err(dev, ...) (said_error++)
#define dev_warn(dev, ...) ((void)0)
extern int said_error;

struct mutex { int held; };
extern int lock_errors;
#define DEFINE_MUTEX(n) struct mutex n
static inline void mutex_init(struct mutex *m) { m->held = 0; }
static inline int devm_mutex_init(struct device *d, struct mutex *m) { (void)d; m->held = 0; return 0; }
static inline void mutex_lock(struct mutex *m) { if (m->held++) lock_errors++; }
static inline void mutex_unlock(struct mutex *m) { if (--m->held) lock_errors++; }
static inline void mutex_let_go(struct mutex **m) { mutex_unlock(*m); }
#define guard(kind) guard_##kind
#define guard_mutex(m) struct mutex *held __attribute__((cleanup(mutex_let_go), unused)) = (m); mutex_lock(m)

struct list_head { struct list_head *next, *prev; };
#define LIST_HEAD(n) struct list_head n = { &(n), &(n) }
static inline void list_add_tail(struct list_head *e, struct list_head *h)
{ e->prev = h->prev; e->next = h; h->prev->next = e; h->prev = e; }
static inline void list_del(struct list_head *e) { e->prev->next = e->next; e->next->prev = e->prev; }
#define list_for_each_entry(p, h, m) \
	for (p = container_of((h)->next, __typeof__(*p), m); &p->m != (h); p = container_of(p->m.next, __typeof__(*p), m))

struct kref { int n; };
static inline void kref_init(struct kref *k) { k->n = 1; }
static inline void kref_get(struct kref *k) { k->n++; }
static inline int kref_put(struct kref *k, void (*f)(struct kref *)) { return --k->n ? 0 : (f(k), 1); }
#define kzalloc_obj(o) calloc(1, sizeof(o))
#define kstrdup(s, f) strdup(s)
#define kfree(p) free((void *)(p))
/* (what Linux frees when the device goes) */
static void *devices_have[64];
static int devices_have_n;
static inline void *devices_calloc(size_t size) { return devices_have[devices_have_n++] = calloc(1, size); }
static inline void devices_go(void) { while (devices_have_n) free(devices_have[--devices_have_n]); }
#define devm_kzalloc(dev, size, f) devices_calloc(size)
#define devm_kzalloc_obj(dev, o) devices_calloc(sizeof(o))

/* ---- the ports */
u8 inb(int port);
void outb(u8 value, int port);
bool devm_request_region(struct device *dev, int base, int count, const char *name);

/* ---- the DMI */
enum { DMI_SYS_VENDOR, DMI_PRODUCT_NAME };
struct dmi_system_id { struct { int slot; const char *what; } matches[4]; };
#define DMI_EXACT_MATCH(s, w) { s, w }
bool dmi_match(int slot, const char *what);
static inline int dmi_check_system(const struct dmi_system_id *list)
{
	int hits = 0;

	for (; list->matches[0].what; list++)
		hits += dmi_match(list->matches[0].slot, list->matches[0].what) &&
			dmi_match(list->matches[1].slot, list->matches[1].what);
	return hits;
}

/* ---- the LED class */
enum led_brightness { LED_OFF = 0 };
enum { LED_COLOR_ID_RED = 1, LED_COLOR_ID_GREEN, LED_COLOR_ID_BLUE };
#define LED_RETAIN_AT_SHUTDOWN BIT(22)
struct work_struct { int waiting; };
extern int flushed;
static inline void flush_work(struct work_struct *w) { w->waiting = 0; flushed++; }
struct led_classdev {
	const char *name;
	unsigned int brightness, max_brightness;
	unsigned long flags;
	int (*brightness_set_blocking)(struct led_classdev *, enum led_brightness);
	enum led_brightness (*brightness_get)(struct led_classdev *);
	struct work_struct set_brightness_work;
};
struct mc_subled { unsigned int color_index, brightness, intensity, channel; };
struct led_classdev_mc { struct led_classdev led_cdev; unsigned int num_colors; struct mc_subled *subled_info; };
static inline struct led_classdev_mc *lcdev_to_mccdev(struct led_classdev *l)
{ return container_of(l, struct led_classdev_mc, led_cdev); }
int led_classdev_multicolor_register(struct device *dev, struct led_classdev_mc *mc);
void led_classdev_multicolor_unregister(struct led_classdev_mc *mc);

/* ---- the platform device */
struct platform_device { struct device dev; };
struct dev_pm_ops { int (*suspend)(struct device *); int (*resume)(struct device *); };
#define DEFINE_SIMPLE_DEV_PM_OPS(n, s, r) const struct dev_pm_ops n = { s, r }
#define pm_sleep_ptr(p) (p)
struct platform_driver {
	int (*probe)(struct platform_device *);
	void (*remove)(struct platform_device *);
	struct { const char *name; const struct attribute_group **dev_groups; const struct dev_pm_ops *pm; } driver;
};
#define PLATFORM_DEVID_NONE (-1)
static inline void platform_set_drvdata(struct platform_device *p, void *d) { p->dev.data = d; }
static inline void *platform_get_drvdata(struct platform_device *p) { return p->dev.data; }
int platform_driver_register(struct platform_driver *driver);
void platform_driver_unregister(struct platform_driver *driver);
struct platform_device *platform_device_register_simple(const char *name, int id, const void *res, int n);
void platform_device_unregister(struct platform_device *p);
