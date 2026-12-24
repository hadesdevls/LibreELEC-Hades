#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Changes of Hades to GRUB, compiled for this computer with stand-ins for the firmware and the disk.

grub-9028 (video/efi_gop.c): which of the outputs of the graphics the boot menu is drawn on. The function that chooses it
runs here on lists of outputs: with and without a screen, with no usable mode, the console of the firmware.
grub-9029 (gfxmenu/icon_manager.c): the picture that the selected item has of its own, and what is taken without one.
grub-9030 (normal/menu.c): what an entry is told of who chose it, a key or the end of the wait.
grub-9031 (commands/date.c): unixtime, the seconds of the clock, and what it does without a clock or with a date that there
is not.
grub-9032 (disk/efi/efidisk.c): a write ends when it is on the disk, and one that does not get there is an error.
grub-9033 (commands/efi/efibootnext.c): bootentry, the number of the boot entry with that SHA-256, or none.
grub-9034 (video/efi_gop.c): the mode that gfxmode=auto takes where the firmware is in one of 4:3 on a wide screen, on
firmwares that offer one thing or another, with and without the EDIDs of the screens; and what is said of it to the system.

Each mutation must fail a check. No firmware and no disk: only the work folder.

usage: grub_patches_test.py <sources of GRUB> <folder of the patches> <work folder>
"""
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys

SOURCES, PATCHES, WORK = [os.path.abspath(a) for a in sys.argv[1:4]]
failed = 0


def say(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what, flush=True)
    failed += 0 if ok else 1


COMMON = r'''
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int live;                        /* what is allocated and not freed */
static int fail_print;                  /* the next grub_xasprintf has no memory */
static int grub_errno;
#define GRUB_ERR_NONE 0
#define GRUB_ERR_OUT_OF_MEMORY 1
static void *grub_malloc (size_t n) { live++; return malloc (n); }
static void grub_free (void *p) { if (p) live--; free (p); }
'''

GOP = COMMON + r'''
typedef void *grub_efi_handle_t;
typedef unsigned long grub_efi_uintn_t;
typedef struct { int id; } grub_guid_t;
struct grub_video_mode_info { int unused; };
struct grub_efi_active_edid { unsigned size_of_edid; unsigned char *edid; };
struct grub_efi_gop { int output; };
#define GRUB_EFI_OPEN_PROTOCOL_GET_PROTOCOL 2
#define GRUB_EFI_BY_PROTOCOL 2
#define grub_dprintf(...) ((void) 0)
static grub_guid_t graphics_output_guid = { 1 }, active_edid_guid = { 2 }, discovered_edid_guid = { 3 };
static struct grub_efi_gop *gop;
static grub_efi_handle_t gop_handle;
/* an output: a device or not, with a usable mode or not, and its EDIDs (-1: none) */
struct output { int device, usable, active, discovered; struct grub_efi_gop gop; struct grub_efi_active_edid a, d; };
static struct output outputs[8];
static int count;
static grub_efi_handle_t *grub_efi_locate_handle (int t, grub_guid_t *g, void *k, grub_efi_uintn_t *n)
{
  (void) t; (void) g; (void) k;
  *n = count;
  if (!count) return 0;
  grub_efi_handle_t *h = grub_malloc (count * sizeof (*h));
  for (int i = 0; i < count; i++) h[i] = &outputs[i];
  return h;
}
static void *grub_efi_open_protocol (grub_efi_handle_t h, grub_guid_t *g, int how)
{
  struct output *o = h;
  (void) how;
  if (g->id == 1) return &o->gop;
  if (g->id == 2) { o->a.size_of_edid = o->active; return o->active < 0 ? 0 : &o->a; }
  o->d.size_of_edid = o->discovered;
  return o->discovered < 0 ? 0 : &o->d;
}
static void *grub_efi_get_device_path (grub_efi_handle_t h) { return ((struct output *) h)->device ? h : 0; }
static int grub_video_gop_iterate (int (*hook) (const struct grub_video_mode_info *, void *), void *arg)
{
  struct grub_video_mode_info info = { 0 };
  return outputs[gop->output].usable ? hook (&info, arg) : 0;
}
static int check_protocol_hook (const struct grub_video_mode_info *info, void *arg) { (void) info; *(int *) arg = 1; return 1; }
@CODE@
int main (int argc, char **argv)
{
  for (count = 0; count + 1 < argc; count++)
    {
      struct output *o = &outputs[count];
      o->gop.output = count;
      sscanf (argv[count + 1], "%d,%d,%d,%d", &o->device, &o->usable, &o->active, &o->discovered);
    }
  int found = check_protocol ();
  if (!found) printf ("none%s", gop || gop_handle ? " but one is kept" : "");
  else printf ("%d%s", (int) ((struct output *) gop_handle - outputs), gop == &((struct output *) gop_handle)->gop ? "" : " with the protocol of another");
  printf ("%s\n", live ? ", memory is lost" : "");
  return 0;
}
'''

# (a firmware: <list|-> <the output in use> <refuses a mode: 0|1> <mode now>:<mode>,<mode>... <output>...; an output is
# d (a device) or c (the console) and the size in its EDID, with ! for one that is broken, i for an interlaced one, or - for none)
MODE = COMMON + r'''
#include <stdint.h>
typedef void *grub_efi_handle_t;
typedef unsigned long grub_efi_uintn_t;
typedef uint8_t grub_uint8_t;
typedef uint64_t grub_uint64_t;
typedef size_t grub_size_t;
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } grub_guid_t;
struct grub_efi_active_edid { unsigned size_of_edid; grub_uint8_t *edid; };
struct grub_efi_gop_mode_info { unsigned width, height, bpp; };
struct grub_efi_gop_mode { unsigned max_mode, mode; struct grub_efi_gop_mode_info *info; };
struct grub_efi_gop
{
  int (*query_mode) (struct grub_efi_gop *, unsigned, grub_efi_uintn_t *, struct grub_efi_gop_mode_info **);
  int (*set_mode) (struct grub_efi_gop *, unsigned);
  struct grub_efi_gop_mode *mode;
};
#define ARRAY_SIZE(a) (sizeof (a) / sizeof (a[0]))
#define GRUB_EFI_OPEN_PROTOCOL_GET_PROTOCOL 2
#define GRUB_EFI_BY_PROTOCOL 2
#define GRUB_EFI_VARIABLE_BOOTSERVICE_ACCESS 2
#define GRUB_EFI_VARIABLE_RUNTIME_ACCESS 4
#define grub_dprintf(...) ((void) 0)
#define grub_strlen strlen
#define grub_strchr strchr
#define grub_strncmp strncmp
static int grub_snprintf (char *s, size_t n, const char *f, ...)
{
  va_list l;
  va_start (l, f);
  size_t r = vsnprintf (s, n, f, l);
  va_end (l);
  return r < n ? r : n - 1;
}
static grub_uint64_t grub_divmod64 (grub_uint64_t n, grub_uint64_t d, grub_uint64_t *r) { (void) r; return n / d; }
static grub_guid_t graphics_output_guid = { 1 }, active_edid_guid = { 2 }, discovered_edid_guid = { 3 }, hades_guid = { 4 };
struct output { int device; struct grub_efi_active_edid edid; grub_uint8_t bytes[128]; };
static struct output outputs[12];
static int count, refuses, sets, said;
static const char *list;
static struct grub_efi_gop_mode_info offered[64], is;
static struct grub_efi_gop_mode mode = { .info = &is };
static grub_efi_handle_t gop_handle;
static const char *grub_env_get (const char *n) { return strcmp (n, "gfxmode_auto") ? "wrong" : list; }
static int query (struct grub_efi_gop *g, unsigned m, grub_efi_uintn_t *n, struct grub_efi_gop_mode_info **i)
{
  (void) g;
  *n = sizeof (**i);
  if (m >= mode.max_mode || !offered[m].width) return 1;
  *i = &offered[m];
  return 0;
}
/* (one that refuses says 1 and is in none of the two, or says 2 and says nothing of it: it stays where it was) */
static int set (struct grub_efi_gop *g, unsigned m)
{
  (void) g;
  sets++;
  if (refuses == 1 && sets == 1) { is.width = is.height = 0; return 1; }
  if (refuses == 2 && sets == 1) return 0;
  mode.mode = m; is = offered[m];
  return 0;
}
static struct grub_efi_gop the_gop = { query, set, &mode }, *gop = &the_gop;
static unsigned grub_video_gop_get_bpp (struct grub_efi_gop_mode_info *i) { return i->bpp; }
static grub_efi_handle_t *grub_efi_locate_handle (int t, grub_guid_t *g, void *k, grub_efi_uintn_t *n)
{
  (void) t; (void) g; (void) k;
  *n = count;
  grub_efi_handle_t *h = grub_malloc (count * sizeof (*h));
  for (int i = 0; i < count; i++) h[i] = &outputs[i];
  return h;
}
static void *grub_efi_open_protocol (grub_efi_handle_t h, grub_guid_t *g, int how)
{
  struct output *o = h;
  (void) how;
  /* (the first has it as the one in use, the others as the one that was read) */
  return o->edid.edid && g->a == (o == outputs ? 2 : 3) ? &o->edid : 0;
}
static void *grub_efi_get_device_path (grub_efi_handle_t h) { return ((struct output *) h)->device ? h : 0; }
static int grub_efi_set_variable_to_string (const char *n, grub_guid_t *g, const char *v, unsigned a)
{
  printf ("%s%s(%s=%s)", said++ ? ", said again " : "", a == 6 && g == &hades_guid ? "" : "not in memory alone ", n, v);
  return grub_errno = 3;
}
@CODE@
int main (int argc, char **argv)
{
  char *s = argv[4], *m;
  list = strcmp (argv[1], "-") ? argv[1] : 0;
  refuses = atoi (argv[3]);
  mode.mode = strtoul (s, &s, 10);
  for (m = strtok (s + 1, ","); m; m = strtok (0, ","), mode.max_mode++)
    {
      struct grub_efi_gop_mode_info *i = &offered[mode.max_mode];
      i->bpp = m[strlen (m) - 1] == '?' ? 0 : 32;      /* (a mode with colours that GRUB does not know) */
      sscanf (m, "%ux%u", &i->width, &i->height);
    }
  is = offered[mode.mode];
  for (; count + 5 < argc; count++)
    {
      struct output *o = &outputs[count];
      const char *a = argv[count + 5];
      unsigned w, h;
      o->device = a[0] == 'd';
      if (sscanf (a + 1, "%ux%u", &w, &h) != 2) continue;
      if (strchr (a, 'i')) { h /= 2; o->bytes[54 + 17] = 0x80; }
      o->edid.edid = o->bytes; o->edid.size_of_edid = 128;
      memset (o->bytes + 1, 0xff, 6);
      o->bytes[54] = 1; o->bytes[56] = w; o->bytes[58] = w >> 8 << 4; o->bytes[59] = h; o->bytes[61] = h >> 8 << 4;
      for (int k = 0; k < 127; k++) o->bytes[127] -= o->bytes[k];
      if (strchr (a, '!')) o->bytes[127]++;
    }
  gop_handle = &outputs[atoi (argv[2])];
  leave_narrow_mode ();
  int first = sets;
  leave_narrow_mode ();
  if (sets != first) printf (", another one the second time");
  printf ("%s%ux%u%s%s\n", said ? " " : "", is.width, is.height, live ? ", memory is lost" : "", grub_errno ? ", an error is left" : "");
  return 0;
}
'''

ICON = COMMON + r'''
struct grub_video_bitmap { char name[128]; };
typedef struct grub_gfxmenu_icon_manager *grub_gfxmenu_icon_manager_t;
struct grub_menu_entry_class { char *name; struct grub_menu_entry_class *next; };
typedef struct grub_menu_entry { struct grub_menu_entry_class *classes; } *grub_menu_entry_t;
#define GRUB_VIDEO_BITMAP_SCALE_METHOD_BEST 0
#define grub_strcmp strcmp
#define grub_strlen strlen
#define grub_stpcpy stpcpy
#define grub_env_get(n) ((const char *) 0)
static char *grub_strdup (const char *s) { live++; return strdup (s); }
static char *grub_xasprintf (const char *f, ...)
{
  va_list l;
  char *s;
  if (fail_print) { grub_errno = GRUB_ERR_OUT_OF_MEMORY; return 0; }
  va_start (l, f);
  if (vasprintf (&s, f, l) < 0) s = 0;
  va_end (l);
  live++;
  return s;
}
static char *grub_get_dirname (const char *p) { char *s = grub_strdup (p); *(strrchr (s, '/') + 1) = 0; return s; }
static char *grub_resolve_relative_path (const char *b, const char *p) { return grub_xasprintf ("%s%s", b, p); }
static const char *there;               /* the pictures of the theme, between blanks */
static int loads;
static void grub_video_bitmap_load (struct grub_video_bitmap **b, const char *path)
{
  char word[200];
  loads++;
  snprintf (word, sizeof (word), " %s ", strrchr (path, '/') + 1);
  *b = 0;
  if (!strstr (there, word)) { grub_errno = 2; return; }
  *b = grub_malloc (sizeof (**b));
  snprintf ((*b)->name, sizeof ((*b)->name), "%s", strrchr (path, '/') + 1);
}
static void grub_video_bitmap_destroy (struct grub_video_bitmap *b) { grub_free (b); }
static void grub_video_bitmap_create_scaled (struct grub_video_bitmap **n, int w, int h, struct grub_video_bitmap *b, int m)
{ (void) w; (void) h; (void) m; *n = grub_malloc (sizeof (**n)); **n = *b; }
void grub_gfxmenu_icon_manager_clear_cache (grub_gfxmenu_icon_manager_t mgr);
@CODE@
/* <pictures of the theme> <classes, by commas> [no memory] */
int main (int argc, char **argv)
{
  struct grub_menu_entry_class c[8];
  struct grub_menu_entry e = { 0 };
  int n = 0;
  there = argv[1];
  for (char *s = strtok (argv[2], ","); s; s = strtok (0, ",")) { c[n].name = s; c[n].next = 0; if (n) c[n - 1].next = &c[n]; n++; }
  e.classes = n ? c : 0;
  grub_gfxmenu_icon_manager_t m = grub_gfxmenu_icon_manager_new ();
  grub_gfxmenu_icon_manager_set_theme_path (m, "/boot/theme.txt");
  struct grub_video_bitmap *a = grub_gfxmenu_icon_manager_get_icon (m, &e);
  fail_print = argc > 3;
  struct grub_video_bitmap *b = grub_gfxmenu_icon_manager_get_selected_icon (m, &e, "-on");
  fail_print = 0;
  int before = loads;
  int again = a == grub_gfxmenu_icon_manager_get_icon (m, &e) && (argc > 3 || b == grub_gfxmenu_icon_manager_get_selected_icon (m, &e, "-on"));
  printf ("%s %s%s%s%s", a ? a->name : "-", b ? b->name : "-", again ? "" : ", another one the second time",
          a && b && loads != before ? ", read again from the disk" : "", grub_errno ? ", an error is left" : "");
  grub_gfxmenu_icon_manager_destroy (m);
  printf ("%s\n", live ? ", memory is lost" : "");
  return 0;
}
'''

# (what a command of GRUB needs)
COMMAND = COMMON + r'''
#include <stdint.h>
#include <ctype.h>
#include <errno.h>
typedef int grub_err_t;
typedef int64_t grub_int64_t;
typedef uint32_t grub_uint32_t;
typedef uint16_t grub_uint16_t;
typedef uint8_t grub_uint8_t;
typedef size_t grub_size_t;
typedef void *grub_command_t;
enum { GRUB_ERR_BAD_ARGUMENT = 10, GRUB_ERR_BAD_DEVICE, GRUB_ERR_OUT_OF_RANGE, GRUB_ERR_BAD_NUMBER, GRUB_ERR_TEST_FAILURE, GRUB_ERR_WRITE_ERROR };
#define N_(s) s
#define grub_dprintf(...) ((void) 0)
#define grub_snprintf snprintf
#define grub_memcpy memcpy
#define grub_memcmp memcmp
#define grub_isxdigit(c) isxdigit ((unsigned char) (c))
static const char *names[] = { [10] = "bad argument", "no clock", "too large", "bad number", "false", "not written" };
static int grub_error (int e, const char *f, ...) { (void) f; return grub_errno = e; }
static unsigned long grub_strtoul (const char *s, const char **end, int base)
{
  char *e;
  errno = 0;
  unsigned long v = *s == '-' ? (e = (char *) s, 0) : strtoul (s, &e, base);
  if (end) *end = e;
  if (e == s) grub_error (GRUB_ERR_BAD_NUMBER, "");
  else if (errno) grub_error (GRUB_ERR_OUT_OF_RANGE, "");
  return v;
}
static int grub_env_set (const char *n, const char *v) { printf ("%s=%s ", n, v); return 0; }
static int ended (int err)
{
  printf ("%s%s%s\n", err ? names[err] : "true", (err != 0) != (grub_errno != 0) ? ", an error is left" : "", live ? ", memory is lost" : "");
  return 0;
}
'''

MENU = COMMAND + r'''
typedef struct grub_menu_entry { int n; } *grub_menu_entry_t;
typedef struct grub_menu { struct grub_menu_entry e[4]; } *grub_menu_t;
static char **turn;                     /* what happens in the menu, one after another: <entry>k (a key) or <entry>w (the wait) */
static int exported;
static struct { int unused; } execution_callback;
static int run_menu (grub_menu_t m, int nested, int *auto_boot, int *notify_boot)
{
  (void) m; (void) nested;
  if (!*turn) return -1;
  *notify_boot = 1;
  *auto_boot = (*turn)[1] == 'w';
  return *(*turn++) - '0';
}
static grub_menu_entry_t grub_menu_get_entry (grub_menu_t m, int n) { return n < 4 ? &m->e[n] : 0; }
static int quiet_start (void) { return 0; }
static void grub_cls (void) { }
static int grub_env_export (const char *n) { exported = !strcmp (n, "chosen_by"); return 0; }
static void started (grub_menu_entry_t e) { printf ("entry %d%s; ", e->n, exported ? "" : " (not exported)"); exported = 0; }
static void grub_menu_execute_with_fallback (grub_menu_t m, grub_menu_entry_t e, int a, void *c, void *d) { (void) m; (void) a; (void) c; (void) d; started (e); }
static void grub_menu_execute_entry (grub_menu_entry_t e, int a) { (void) a; started (e); }
@CODE@
int main (int argc, char **argv)
{
  struct grub_menu m = { { { 0 }, { 1 }, { 2 }, { 3 } } };
  (void) argc;
  turn = argv + 1;
  return ended (show_menu (&m, 0, 0));
}
'''

DATE = COMMAND + r'''
#include <stdbool.h>
@DATETIME@
static const char *clock_says;          /* year-month-day-hour-minute-second, or "none" */
static int grub_get_datetime (struct grub_datetime *d)
{
  int v[6];
  if (sscanf (clock_says, "%d-%d-%d-%d-%d-%d", v, v + 1, v + 2, v + 3, v + 4, v + 5) != 6) return grub_error (GRUB_ERR_BAD_DEVICE, "");
  d->year = v[0]; d->month = v[1]; d->day = v[2]; d->hour = v[3]; d->minute = v[4]; d->second = v[5];
  return 0;
}
@CODE@
/* <what the clock says> <arguments of unixtime> */
int main (int argc, char **argv) { clock_says = argv[1]; return ended (grub_cmd_unixtime (0, argc - 2, argv + 2)); }
'''

DISK = COMMAND + r'''
typedef unsigned long long grub_disk_addr_t;
typedef int grub_efi_status_t;
enum { GRUB_EFI_SUCCESS, GRUB_EFI_UNSUPPORTED = 3, GRUB_EFI_DEVICE_ERROR = 7, GRUB_EFI_NO_MEDIA = 12 };
typedef struct grub_efi_block_io { grub_efi_status_t (*flush_blocks) (struct grub_efi_block_io *); } grub_efi_block_io_t;
struct grub_efidisk_data { grub_efi_block_io_t *block_io; };
struct grub_disk { const char *name; void *data; };
static int writes, flushes;
static grub_efi_status_t grub_efidisk_readwrite (struct grub_disk *d, grub_disk_addr_t s, grub_size_t n, char *b, int wr)
{ (void) d; (void) s; (void) n; (void) b; printf (wr ? "write " : "READ "); return writes; }
static grub_efi_status_t flush (grub_efi_block_io_t *io) { (void) io; printf ("flush "); return flushes; }
@CODE@
/* <what the firmware says of the write> <and of the flush> */
int main (int argc, char **argv)
{
  grub_efi_block_io_t io = { flush };
  struct grub_efidisk_data data = { &io };
  struct grub_disk disk = { "hd0", &data };
  (void) argc;
  writes = atoi (argv[1]); flushes = atoi (argv[2]);
  return ended (grub_efidisk_write (&disk, 1, 1, "x"));
}
'''

BOOT = COMMAND + r'''
typedef int grub_efi_status_t;
typedef uint32_t grub_efi_uint32_t;
typedef struct { int unused; } grub_guid_t;
#define GRUB_EFI_SUCCESS 0
#define GRUB_EFI_NOT_FOUND 14
#define GRUB_EFI_GLOBAL_VARIABLE_GUID { 0 }
#define GRUB_MD_SHA256 0
static char **vars;                     /* <name>=<attributes>:<contents in hexadecimal> */
static int grub_efi_get_variable_with_attributes (const char *name, const grub_guid_t *g, grub_size_t *size, void **data, grub_uint32_t *attributes)
{
  (void) g;
  *data = 0; *size = 0;
  for (char **v = vars; *v; v++)
    {
      size_t n = strlen (name);
      unsigned a, byte;
      if (strncmp (*v, name, n) || (*v)[n] != '=') continue;
      const char *hex = strchr (*v, ':') + 1;
      sscanf (*v + n + 1, "%u", &a);
      if (attributes) *attributes = a;
      unsigned char *b = grub_malloc (strlen (hex) / 2);
      for (; sscanf (hex, "%2x", &byte) == 1; hex += 2) b[(*size)++] = byte;
      *data = b;
      return GRUB_EFI_SUCCESS;
    }
  grub_errno = GRUB_ERR_BAD_DEVICE;
  return GRUB_EFI_NOT_FOUND;
}
static int grub_efi_get_variable (const char *name, const grub_guid_t *g, grub_size_t *size, void **data)
{ return grub_efi_get_variable_with_attributes (name, g, size, data, 0); }
/* (SHA-256 of the computer that runs this test) */
static void grub_crypto_hash (int md, void *out, const void *in, grub_size_t n)
{
  char line[80] = "";
  char order[4096] = "printf '";
  unsigned byte;
  (void) md;
  for (grub_size_t i = 0; i < n; i++) sprintf (order + strlen (order), "\\%03o", ((const unsigned char *) in)[i]);
  strcat (order, "' | sha256sum");
  FILE *f = popen (order, "r");
  if (!f || !fgets (line, sizeof (line), f)) abort ();
  pclose (f);
  for (int i = 0; i < 32; i++) { sscanf (line + 2 * i, "%2x", &byte); ((unsigned char *) out)[i] = byte; }
}
@CODE@
/* <arguments of bootentry>, between blanks, and the variables of the firmware */
int main (int argc, char **argv)
{
  char *a[8];
  int n = 0;
  (void) argc;
  vars = argv + 2;
  for (char *s = strtok (argv[1], " "); s; s = strtok (0, " ")) a[n++] = s;
  return ended (grub_cmd_bootentry (0, n, a));
}
'''

# an output: a device, a usable mode, the size of the EDID in use and of the one that was read (-1: none)
SCREEN, EMPTY, CONSOLE, OFF = '1,1,128,128', '1,1,-1,-1', '0,1,-1,-1', '1,0,128,128'
GOPS = (
    ('one output, without an EDID', [EMPTY], '0'),
    ('the screen is on the second output', [EMPTY, SCREEN], '1'),
    ('the screen is on the third output', [EMPTY, EMPTY, SCREEN], '2'),
    ('two screens: the first', [SCREEN, SCREEN], '0'),
    ('no output has an EDID: the first, as before', [EMPTY, EMPTY], '0'),
    ('the first output has no usable mode', [OFF, EMPTY], '1'),
    ('a screen on an output without a usable mode is not taken', [EMPTY, OFF], '0'),
    ('the console of the firmware is first: it draws on all of them, as before', [CONSOLE, EMPTY, SCREEN], '0'),
    ('the console of the firmware has no usable mode', ['0,0,-1,-1', EMPTY, SCREEN], '2'),
    ('an empty EDID is no screen', ['1,1,0,0', SCREEN], '1'),
    ('the EDID that was read, where none is in use', [EMPTY, '1,1,0,256'], '1'),
    ('no output', [], 'none'),
    ('no output with a usable mode', [OFF, OFF], 'none'),
)
# (what theme.cfg asks for: make-boot-theme.py, INSTEAD; and what firmwares offer: a monitor of 1440p, one that offers only
# what every screen has, a TV)
LIST = '1920x1080,1280x720,1280x800,1360x768,1366x768,1440x900,1600x900,1680x1050,1920x1200,2560x1080,2560x1440,2560x1600'
QHD, FEW, UHD = '3:640x480,800x600,1280x1024,1024x768,1920x1080,2560x1440', '2:640x480,800x600,1024x768', '1:640x480,1024x768,1280x720,1920x1080,2560x1440,3840x2160'


def offers(modes):
    return 'modes ' + ' '.join(modes.partition(':')[2].split(','))


MODES = (
    ('a monitor of 1440p', [LIST, '0', '0', QHD, 'd2560x1440'], f'(HadesScreen=outputs 1; screens 2560x1440; {offers(QHD)}; mode 1024x768 to 2560x1440) 2560x1440'),
    ('a TV of 2160p: the half of it, and not 1440p', [LIST, '0', '0', UHD, 'd3840x2160'], f'(HadesScreen=outputs 1; screens 3840x2160; {offers(UHD)}; mode 1024x768 to 1920x1080) 1920x1080'),
    ('a monitor of 1080p that is offered more', [LIST, '0', '0', UHD, 'd1920x1080'], f'(HadesScreen=outputs 1; screens 1920x1080; {offers(UHD)}; mode 1024x768 to 1920x1080) 1920x1080'),
    ('a monitor of 21:9: the shape before the size', [LIST, '0', '0', '0:1024x768,2560x1440,2560x1080,1920x1080', 'd3440x1440'], '1024x768 to 2560x1080) 2560x1080'),
    ('a monitor of 16:10', [LIST, '0', '0', '0:800x600,1920x1080,1680x1050', 'd1920x1200'], '800x600 to 1680x1050) 1680x1050'),
    ('no mode of its shape: the nearest that is wider than what there is', [LIST, '0', '0', '0:1024x768,1280x800', 'd1920x1080'], '1024x768 to 1280x800) 1280x800'),
    ('a monitor of 5:4', [LIST, '0', '0', '0:1024x768,1280x1024,1280x720', 'd1280x1024'], '; mode 1024x768) 1024x768'),
    ('a monitor of 4:3', [LIST, '0', '0', '0:1024x768,1600x1200,1920x1080', 'd2048x1536'], '; mode 1024x768) 1024x768'),
    ('a screen without an EDID', [LIST, '0', '0', QHD, 'd-'], f'(HadesScreen=outputs 1; screens; {offers(QHD)}; mode 1024x768) 1024x768'),
    ('a screen with a broken EDID', [LIST, '0', '0', QHD, 'd2560x1440!'], '; mode 1024x768) 1024x768'),
    ('an EDID with an interlaced timing', [LIST, '0', '0', QHD, 'd1920x1080i'], '; screens 1920x1080;'),
    ('the firmware offers no wide mode', [LIST, '0', '0', FEW, 'd2560x1440'], f'{offers(FEW)}; mode 1024x768) 1024x768'),
    ('a wide mode already: it stays, and is said', [LIST, '0', '0', QHD.replace('3:', '4:'), 'd2560x1440'], '; mode 1920x1080) 1920x1080'),
    ('a wide mode of another shape: it stays', [LIST, '0', '0', '0:1280x800,1920x1080', 'd1920x1080'], '; mode 1280x800) 1280x800'),
    ('a mode larger than the screen is not taken', [LIST, '0', '0', '0:1024x768,2560x1440', 'd1366x768'], '; mode 1024x768) 1024x768'),
    ('a mode without a theme is not taken', [LIST, '0', '0', UHD.replace('1920x1080,', '').replace('2560x1440,', ''), 'd3840x2160'], 'to 1280x720) 1280x720'),
    ('a mode with colours that GRUB does not know is not taken', [LIST, '0', '0', '0:1024x768,1920x1080?,1280x720', 'd1920x1080'], 'to 1280x720) 1280x720'),
    ('a mode that cannot be asked for is passed over', [LIST, '0', '0', '0:1024x768,0x0,1280x720', 'd1920x1080'], 'modes 1024x768 1280x720; mode 1024x768 to 1280x720) 1280x720'),
    ('the console of the firmware: what fits all of its screens', [LIST, '3', '0', UHD, 'd3840x2160', 'd2560x1440', 'd1920x1080', 'c-'],
     f'(HadesScreen=outputs 4 with the console; screens 3840x2160 2560x1440 1920x1080; {offers(UHD)}; mode 1024x768 to 1920x1080) 1920x1080'),
    ('the console, and one of its screens is of 5:4', [LIST, '2', '0', UHD, 'd3840x2160', 'd1280x1024', 'c-'], '; mode 1024x768) 1024x768'),
    ('the console, and one of its screens is of 4:3, not the smallest', [LIST, '2', '0', UHD, 'd1920x1080', 'd2048x1536', 'c-'], '; mode 1024x768) 1024x768'),
    ('one output of several: the screens of the others do not count', [LIST, '1', '0', QHD, 'd1280x1024', 'd2560x1440'], '; screens 2560x1440;'),
    ('the firmware refuses the mode: the one of before', [LIST, '0', '1', QHD, 'd2560x1440'], '; mode 1024x768 to 2560x1440 refused) 1024x768'),
    ('the firmware says yes and does nothing', [LIST, '0', '2', QHD, 'd2560x1440'], '; mode 1024x768 to 2560x1440 refused) 1024x768'),
    ('nobody asks for it (a theme of before)', ['-', '0', '0', QHD, 'd2560x1440'], '1024x768'),
    ('a size that begins as one of the list is another', ['1920x10800,11920x1080', '0', '0', QHD, 'd2560x1440'], '; mode 1024x768) 1024x768'),
    ('more modes than there is room to say', [LIST, '0', '0', '0:1024x768' + ',1234x5678' * 60 + ',1920x1080,1280x720', 'd1920x1080'], '1234x5678 1234x5678'),
)
ICONS = (
    ('its own picture, and the usual one stays the usual one', [' run.png run-on.png ', 'run'], 'run.png run-on.png'),
    ('no picture of its own: none, and the item keeps its icon', [' run.png ', 'run'], 'run.png -'),
    # (GRUB does not remember that a picture is missing: it looks for a-on.png each time, as it does for any class)
    ('the first class that has one', [' a.png b.png b-on.png ', 'a,b'], 'a.png b-on.png, read again from the disk'),
    ('no class', [' a.png a-on.png ', ''], '- -'),
    ('no memory: none, and no error is left behind', [' a.png a-on.png ', 'a', 'x'], 'a.png -'),
)
MENUS = (
    ('the end of the wait', ['1w'], 'chosen_by=timeout entry 1; true'),
    ('a key', ['1k'], 'chosen_by=person entry 1; true'),
    ('a key after an entry that came back, and the other way round', ['1w', '2k', '0w'],
     'chosen_by=timeout entry 1; chosen_by=person entry 2; chosen_by=timeout entry 0; true'),
    ('no such entry', ['7w', '1k'], 'chosen_by=person entry 1; true'),
)
DATES = (
    ('the seconds since 1970', ['2026-12-22-19-28-51', 'x'], 'x=1797967731 true'),
    ('and ten minutes more', ['2026-12-22-19-28-51', 'x', '600'], 'x=1797968331 true'),
    ('the end of February in a leap year', ['2028-2-29-0-0-0', 'x'], 'x=1835395200 true'),
    ('beyond 2038', ['2040-1-1-0-0-0', 'x'], 'x=2208988800 true'),
    ('the clock begins anew without its battery', ['2000-1-1-0-0-10', 'x'], 'x=946684810 true'),
    ('a clock that cannot be read', ['none', 'x'], 'no clock'),
    ('a month that there is not', ['2026-0-1-0-0-0', 'x'], 'no clock'),
    ('an hour that there is not', ['2026-1-1-31-0-0', 'x'], 'no clock'),
    ('no variable', ['2026-1-1-0-0-0'], 'bad argument'),
    ('too many words', ['2026-1-1-0-0-0', 'x', '1', '2'], 'bad argument'),
    ('seconds that are no number', ['2026-1-1-0-0-0', 'x', 'ten'], 'bad number'),
    ('seconds with something after them', ['2026-1-1-0-0-0', 'x', '10m'], 'bad argument'),
)
WRITES = (
    ('written, and then on the disk', ['0', '0'], 'write flush true'),
    ('a disk without a cache to empty', ['0', '3'], 'write flush true'),
    ('it does not get to the disk', ['0', '7'], 'write flush not written'),
    ('it is not written', ['7', '0'], 'write not written'),
)


def variable(name, contents, attributes=7):
    """(the variable for the stand-in, the SHA-256 of its file in efivarfs)"""
    return f'{name}={attributes}:{contents.hex()}', hashlib.sha256(attributes.to_bytes(4, 'little') + contents).hexdigest()


STEAM, STEAM_SUM = variable('Boot0001', b'\1\0\0\0SteamOS')
WINDOWS, WINDOWS_SUM = variable('Boot0002', b'\1\0\0\0Windows')
MOVED, _ = variable('Boot00AB', b'\1\0\0\0SteamOS')
OTHER, _ = variable('Boot0001', b'\1\0\0\0Another')
HIDDEN, _ = variable('Boot0001', b'\1\0\0\0SteamOS', 6)
ENTRIES = (
    ('the entry, under its number', [f'x {STEAM_SUM} 0001', 'BootOrder=7:02000100', STEAM, WINDOWS], 'x=0001 true'),
    ('the entry, without a number', [f'x {WINDOWS_SUM}', 'BootOrder=7:01000200', STEAM, WINDOWS], 'x=0002 true'),
    ('its SHA-256 in capitals', [f'x {STEAM_SUM.upper()} 0001', 'BootOrder=7:0100', STEAM], 'x=0001 true'),
    ('the firmware gave it another number', [f'x {STEAM_SUM} 0001', 'BootOrder=7:0200AB00', MOVED, WINDOWS], 'x=00AB true'),
    ('that number is another entry now, and the one that is meant has another', [f'x {STEAM_SUM} 0001', 'BootOrder=7:0100AB00', OTHER, MOVED], 'x=00AB true'),
    ('two that are the same: the number that was given', [f'x {STEAM_SUM} 0001', 'BootOrder=7:AB000100', STEAM, MOVED], 'x=0001 true'),
    ('two that are the same, without a number: the first of the order', [f'x {STEAM_SUM}', 'BootOrder=7:AB000100', STEAM, MOVED], 'x=00AB true'),
    ('that number is another entry now', [f'x {STEAM_SUM} 0001', 'BootOrder=7:0100', OTHER], 'false'),
    ('the same contents with other attributes', [f'x {STEAM_SUM} 0001', 'BootOrder=7:0100', HIDDEN], 'false'),
    ('the entry is there and not in the order', [f'x {STEAM_SUM} 0001', 'BootOrder=7:0200', STEAM, WINDOWS], 'false'),
    ('the order names an entry that is not there', [f'x {STEAM_SUM} 0001', 'BootOrder=7:01000200', WINDOWS], 'false'),
    ('no order', [f'x {STEAM_SUM} 0001', STEAM], 'false'),
    ('an order cut short', [f'x {STEAM_SUM} 0001', 'BootOrder=7:01', STEAM], 'false'),
    ('no SHA-256', ['x', 'BootOrder=7:0100', STEAM], 'bad argument'),
    ('a SHA-256 cut short', [f'x {STEAM_SUM[:-1]}', 'BootOrder=7:0100', STEAM], 'bad argument'),
    ('a SHA-256 with something after it', [f'x {STEAM_SUM}0', 'BootOrder=7:0100', STEAM], 'bad argument'),
    ('a number that is none', [f'x {STEAM_SUM} 00g1', 'BootOrder=7:0100', STEAM], 'bad argument'),
    ('a number that is too large', [f'x {STEAM_SUM} 10001', 'BootOrder=7:0100', STEAM], 'bad argument'),
)
# (what, the file, the text, its replacement)
MUTATIONS = (
    ('the EDID is not looked at', 'gop', '      if (has_edid (gop_handle))\n', '      if (0)\n'),
    ('the console of the firmware is left for a screen', 'gop', '	  if (!grub_efi_get_device_path (gop_handle))\n', '	  if (0)\n'),
    ('without an EDID there is no output', 'gop', '      if (!best)\n', '      if (0)\n'),
    ('an empty EDID is a screen', 'gop', 'size_of_edid >= 128', 'size_of_edid + 1 > 0'),
    ('an output without a usable mode is taken', 'gop', '      if (!have_usable_mode)\n	continue;\n', ''),
    ('the protocol is the one of the last output', 'gop', '  gop = best ? grub_efi_open_protocol (best, &graphics_output_guid,\n				       GRUB_EFI_OPEN_PROTOCOL_GET_PROTOCOL) : 0;\n', '  gop = best ? gop : 0;\n'),
    ('a mode is taken without an EDID', 'mode', '  return 0;\n}\n\n/* Whether that is wider', '  *width = 4080, *height = 2295;\n  return 1;\n}\n\n/* Whether that is wider'),
    ('a screen of 4:3 gets a wide mode', 'mode', '	all_wide &= is_wide (width[screens], height[screens]);\n', ''),
    ('a mode larger than the screen is taken', 'mode', 'if (info->width > width[i] || info->height > height[i])', 'if (0)'),
    ('a mode without a theme is taken', 'mode', '	  || !is_listed (list, info->width, info->height))', '	  || 0)'),
    ('the start of a size is taken for it', 'mode', "	&& (list[len] == ',' || list[len] == '\\0'))", '	&& 1)'),
    ('a wide mode is left', 'mode', ' || is_wide (was_width, was_height)', ''),
    ('the size goes before the shape', 'mode', 'if (off < best_off', 'if ((off < best_off && best == was) || (best != was && info->width * info->height > best_width * best_height)'),
    ('a mode with in-betweens is taken for being larger', 'mode', 'exact > best_exact', '0'),
    ('only the first screen of the console counts', 'mode', '((console || handles[i] == gop_handle)', '(((console && i == 0) || handles[i] == gop_handle)'),
    ('the screens of the other outputs count', 'mode', '((console || handles[i] == gop_handle)', '(1'),
    ('a mode that was refused is not left', 'mode', '	  gop->set_mode (gop, was);\n', ''),
    ('a mode that was refused is asked for again', 'mode', '	  refused = 1;\n', ''),
    ('what set_mode says is believed', 'mode', """ || !gop->mode->info
	  || gop->mode->info->width != best_width
	  || gop->mode->info->height != best_height)""", ')'),
    ('a broken EDID is believed', 'mode', 'if (sum || ', 'if ('),
    ('half the lines of an interlaced screen', 'mode', '	*height *= 2;\n', '	;\n'),
    ('it is said each time', 'mode', '      told = 1;\n', ''),
    ('it is written into the memory that stays', 'mode', 'GRUB_EFI_VARIABLE_BOOTSERVICE_ACCESS\n', '1 | GRUB_EFI_VARIABLE_BOOTSERVICE_ACCESS\n'),
    ('an error is left behind', 'mode', '      grub_errno = GRUB_ERR_NONE;\n', ''),
    ('the list of the outputs is not freed', 'mode', '  grub_free (handles);\n', ''),
    ('the selected item gets the usual picture', 'icon', '("%s%s", c->name, suffix)', '("%s", c->name)'),
    ('the name of the picture is not freed', 'icon', '      icon = get_icon_by_class (mgr, name);\n      grub_free (name);\n', '      icon = get_icon_by_class (mgr, name);\n'),
    ('an error is left behind', 'icon', '	  grub_errno = GRUB_ERR_NONE;\n	  return 0;\n', '	  return 0;\n'),
    ('the end of the wait is a person', 'menu', 'auto_boot ? "timeout" : "person"', '"person"'),
    ('the entry is told of the one before', 'menu', '      grub_env_set ("chosen_by", auto_boot ? "timeout" : "person");\n      grub_env_export ("chosen_by");\n', ''),
    ('the variable stays in that menu', 'menu', '      grub_env_export ("chosen_by");\n', ''),
    ('a date that there is not is a time', 'date', '  if (! grub_datetime2unixtime (&datetime, &nix))\n', '  if ((nix = 0, grub_datetime2unixtime (&datetime, &nix), 0))\n'),
    ('a clock that cannot be read is a time', 'date', '  if (grub_get_datetime (&datetime))\n    return grub_errno;\n', '  memset (&datetime, 1, sizeof (datetime)); datetime.year = 2026; grub_get_datetime (&datetime); grub_errno = 0;\n'),
    ('the seconds are left out', 'date', '(nix + more)', '(nix)'),
    ('the write is not on the disk yet', 'disk', '  status = d->block_io->flush_blocks (d->block_io);\n', ''),
    ('a write that does not get to the disk is one that did', 'disk', 'if (status != GRUB_EFI_SUCCESS && status != GRUB_EFI_UNSUPPORTED)\n    return grub_error', 'if (0)\n    return grub_error'),
    ('a disk without a cache is a failure', 'disk', ' && status != GRUB_EFI_UNSUPPORTED', ''),
    ('the number is taken for the entry', 'boot', '      same = grub_memcmp (is, sum, sizeof (is)) == 0;\n', '      same = 1;\n'),
    ('the attributes are not looked at', 'boot', '      grub_memcpy (whole, &attributes, sizeof (attributes));\n', '      grub_memcpy (whole, "\\7\\0\\0", sizeof (attributes));\n'),
    ('only the number that was given is looked at', 'boot', 'i < 2 * (size / 2); i++', 'i < size / 2; i++'),
    ('the number that was given does not come first', 'boot', 'argc == 3 ? 0 : size / 2', 'size / 2'),
    ('the variable of the firmware is not freed', 'boot', '  grub_free (whole);\n  grub_free (data);\n', '  grub_free (whole);\n'),
    ('half a number of the order is read', 'boot', 'argc == 3 ? 0 : size / 2; i < 2 * (size / 2); i++)\n    {\n      grub_size_t at = i % (size / 2);',
     '0; i < 2 * ((size + 1) / 2); i++)\n    {\n      grub_size_t at = i % ((size + 1) / 2);'),
)


def between(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i)]


def c_function(text, name):
    """the function, from the line of its type to its end"""
    m = re.search(r'(?ms)^(?:static )?[a-z_0-9]+\n' + re.escape(name) + r' \(.*?^\}\n', text)
    return m.group(0)


def no_includes(text):
    return re.sub(r'(?m)^#include .*$', '', text)


# name: (what it is, the number of the patch, the file, what only the patched file has, the code of it that is tested, the
# frame, the cases)
PARTS = {
    'gop': ('the output', 9028, 'grub-core/video/efi_gop.c', 'has_edid',
            lambda t: between(t, 'static int\nhas_edid (', 'static grub_err_t\ngrub_video_gop_init (void)'), GOP, GOPS),
    'mode': ('the mode', 9034, 'grub-core/video/efi_gop.c', 'leave_narrow_mode',
             lambda t: between(t, '/* The size that the screen of HANDLE is made for', 'static grub_err_t\ngrub_video_gop_setup ('), MODE, MODES),
    'icon': ('the picture of the selected item', 9029, 'grub-core/gfxmenu/icon_manager.c', 'get_selected_icon', no_includes, ICON, ICONS),
    'menu': ('who chose the entry', 9030, 'grub-core/normal/menu.c', 'chosen_by', lambda t: c_function(t, 'show_menu'), MENU, MENUS),
    'date': ('unixtime', 9031, 'grub-core/commands/date.c', 'unixtime', lambda t: c_function(t, 'grub_cmd_unixtime'), DATE, DATES),
    'disk': ('a write', 9032, 'grub-core/disk/efi/efidisk.c', 'flush_blocks', lambda t: c_function(t, 'grub_efidisk_write'), DISK, WRITES),
    'boot': ('bootentry', 9033, 'grub-core/commands/efi/efibootnext.c', 'bootentry',
             lambda t: '#define SHA256_SIZE 32\n' + c_function(t, 'entry_is') + c_function(t, 'grub_cmd_bootentry'), BOOT, ENTRIES),
}


def sources():
    """The code of each of them, with the patches of the tree where the sources do not have them."""
    os.makedirs(WORK)
    code = {}
    for name, (_, number, n, sign, take, _, _) in PARTS.items():
        to = os.path.join(WORK, n)
        os.makedirs(os.path.dirname(to), exist_ok=True)
        shutil.copy(os.path.join(SOURCES, n), to)
        if sign not in open(to, encoding='utf-8').read():
            patch, = glob.glob(f'{PATCHES}/grub-{number}-*.patch')
            # (only the part of this file: the others are not here)
            parts = re.split(r'(?m)^(?=diff --git )', open(patch, encoding='utf-8').read())
            part = next(p for p in parts if p.startswith(f'diff --git a/{n} '))
            r = subprocess.run(['patch', '-p1', '--fuzz=0', '--no-backup-if-mismatch'], cwd=WORK, input=part, text=True, capture_output=True)
            assert r.returncode == 0, r.stdout + r.stderr
        code[name] = take(open(to, encoding='utf-8').read())
    return code


def run(name, code, which):
    """The checks of one of them on that code: [(what, right, what came out)]."""
    frame, cases = PARTS[which][5:]
    if '@DATETIME@' in frame:  # (the arithmetic of the dates is the one of GRUB)
        h = open(os.path.join(SOURCES, 'include/grub/datetime.h'), encoding='utf-8').read()
        frame = frame.replace('@DATETIME@', between(h, 'struct grub_datetime', '};') + '};\n' + re.search(
            r'(?ms)^static inline int\ngrub_datetime2unixtime.*?^\}\n', h).group(0))
    at = os.path.join(WORK, name)
    with open(at + '.c', 'w', encoding='utf-8') as f:
        f.write('#define _GNU_SOURCE\n' + frame.replace('@CODE@', code))
    subprocess.run(['gcc', '-O1', '-Wall', '-Wno-unused', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-o', at, at + '.c'], check=True)
    out = []
    for what, args, want in cases:
        r = subprocess.run([at, *args], capture_output=True, text=True, env={'ASAN_OPTIONS': 'detect_leaks=0', 'PATH': os.environ['PATH']}, timeout=60)
        got = r.stdout.strip() if r.returncode == 0 else f'ended with {r.returncode}: {r.stderr.strip()[:200]}'
        out.append((what, want in got and got.startswith('(') and ', ' not in got if which == 'mode' and want != got else got == want, got))
    return out


def short(got):
    """What came out of a mutant: a report of the sanitizer is what stopped it, and not one of the code of GRUB."""
    m = re.search(r'AddressSanitizer: ([\w-]+)|runtime error: ([^\n]*)', got)
    return f'stopped: {m[1] or m[2]}' if m else got


def main():
    shutil.rmtree(WORK, ignore_errors=True)
    code = sources()
    for which, part in PARTS.items():
        for what, right, got in run(which, code[which], which):
            say(right, f'{part[0]}: {what} ({got})')
    for i, (what, which, a, b) in enumerate(MUTATIONS, 1):
        if a not in code[which]:
            say(False, f'mutation G{i} does not apply: {what}')
            continue
        wrong = [(w, got) for w, right, got in run(f'mutation-G{i}', code[which].replace(a, b), which) if not right]
        say(wrong, f'mutation G{i} ' + (f'caught: {what} -> {wrong[0][0]}: {short(wrong[0][1])}' if wrong else f'NOT CAUGHT: {what}'))
    if not failed:
        shutil.rmtree(WORK, ignore_errors=True)
    print('ALL PASSED' if not failed else f'{failed} FAILED')
    sys.exit(1 if failed else 0)


main()
