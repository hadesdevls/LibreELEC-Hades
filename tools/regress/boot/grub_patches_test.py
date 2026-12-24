#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Two changes of Hades to GRUB, compiled for this computer with stand-ins for the firmware and the disk.

grub-9028 (video/efi_gop.c): which of the outputs of the graphics the boot menu is drawn on. The function that chooses it
runs here on lists of outputs: with and without a screen, with no usable mode, the console of the firmware.
grub-9029 (gfxmenu/icon_manager.c): the picture that the selected item has of its own, and what is taken without one.

Each mutation must fail a check. No firmware and no disk: only the work folder.

usage: grub_patches_test.py <sources of GRUB> <folder of the patches> <work folder>
"""
import glob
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
ICONS = (
    ('its own picture, and the usual one stays the usual one', [' run.png run-on.png ', 'run'], 'run.png run-on.png'),
    ('no picture of its own: none, and the item keeps its icon', [' run.png ', 'run'], 'run.png -'),
    # (GRUB does not remember that a picture is missing: it looks for a-on.png each time, as it does for any class)
    ('the first class that has one', [' a.png b.png b-on.png ', 'a,b'], 'a.png b-on.png, read again from the disk'),
    ('no class', [' a.png a-on.png ', ''], '- -'),
    ('no memory: none, and no error is left behind', [' a.png a-on.png ', 'a', 'x'], 'a.png -'),
)
# (what, the file, the text, its replacement)
MUTATIONS = (
    ('the EDID is not looked at', 'gop', '      if (has_edid (gop_handle))\n', '      if (0)\n'),
    ('the console of the firmware is left for a screen', 'gop', '	  if (!grub_efi_get_device_path (gop_handle))\n', '	  if (0)\n'),
    ('without an EDID there is no output', 'gop', '      if (!best)\n', '      if (0)\n'),
    ('an empty EDID is a screen', 'gop', 'size_of_edid >= 128', 'size_of_edid + 1 > 0'),
    ('an output without a usable mode is taken', 'gop', '      if (!have_usable_mode)\n	continue;\n', ''),
    ('the protocol is the one of the last output', 'gop', '  gop = best ? grub_efi_open_protocol (best, &graphics_output_guid,\n				       GRUB_EFI_OPEN_PROTOCOL_GET_PROTOCOL) : 0;\n', '  gop = best ? gop : 0;\n'),
    ('the selected item gets the usual picture', 'icon', '("%s%s", c->name, suffix)', '("%s", c->name)'),
    ('the name of the picture is not freed', 'icon', '      icon = get_icon_by_class (mgr, name);\n      grub_free (name);\n', '      icon = get_icon_by_class (mgr, name);\n'),
    ('an error is left behind', 'icon', '	  grub_errno = GRUB_ERR_NONE;\n	  return 0;\n', '	  return 0;\n'),
)


def sources():
    """The code of each of the two, with the patches of the tree where the sources do not have them."""
    os.makedirs(WORK)
    names = {'gop': 'grub-core/video/efi_gop.c', 'icon': 'grub-core/gfxmenu/icon_manager.c'}
    for number, n, sign in ((9028, names['gop'], 'has_edid'), (9029, names['icon'], 'get_selected_icon')):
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
    gop = open(os.path.join(WORK, names['gop']), encoding='utf-8').read()
    gop = gop[gop.index('static int\nhas_edid ('):gop.index('static grub_err_t\ngrub_video_gop_init (void)')]
    icon = open(os.path.join(WORK, names['icon']), encoding='utf-8').read()
    return {'gop': gop, 'icon': re.sub(r'(?m)^#include .*$', '', icon)}


def run(name, code, which):
    """The checks of one of the two on that code: [(what, right, what came out)]."""
    frame, cases = (GOP, GOPS) if which == 'gop' else (ICON, ICONS)
    at = os.path.join(WORK, name)
    with open(at + '.c', 'w', encoding='utf-8') as f:
        f.write('#define _GNU_SOURCE\n' + frame.replace('@CODE@', code))
    subprocess.run(['gcc', '-O1', '-Wall', '-Wno-unused', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-o', at, at + '.c'], check=True)
    out = []
    for what, args, want in cases:
        r = subprocess.run([at, *args], capture_output=True, text=True, env={'ASAN_OPTIONS': 'detect_leaks=0'}, timeout=60)
        got = r.stdout.strip() if r.returncode == 0 else f'ended with {r.returncode}: {r.stderr.strip()[:200]}'
        out.append((what, got == want, got))
    return out


def main():
    shutil.rmtree(WORK, ignore_errors=True)
    code = sources()
    for which, title in (('gop', 'the output'), ('icon', 'the picture of the selected item')):
        for what, right, got in run(which, code[which], which):
            say(right, f'{title}: {what} ({got})')
    for i, (what, which, a, b) in enumerate(MUTATIONS, 1):
        if a not in code[which]:
            say(False, f'mutation G{i} does not apply: {what}')
            continue
        wrong = [(w, got) for w, right, got in run(f'mutation-G{i}', code[which].replace(a, b), which) if not right]
        say(wrong, f'mutation G{i} ' + (f'caught: {what} -> {wrong[0][0]}: {wrong[0][1]}' if wrong else f'NOT CAUGHT: {what}'))
    if not failed:
        shutil.rmtree(WORK, ignore_errors=True)
    print('ALL PASSED' if not failed else f'{failed} FAILED')
    sys.exit(1 if failed else 0)


main()
