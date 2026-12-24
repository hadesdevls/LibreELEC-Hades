/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026-present Hades */

/*
 * The writing of the boot menu of a UEFI computer. GRUB writes with letters of one bit, and in no other alphabet than
 * the one it is given, so what its theme says is in pictures: the names of its entries with the line under each, the
 * heading, and what the countdown says. They are drawn here, for every language, with the typefaces and the texts of the
 * screens (screens.h): the ones in English when the theme is made (packages/tools/grub/theme/src/make-boot-theme.py),
 * and those of another language by the init, once a person has chosen it.
 */
#ifndef HADES_MENU_H
#define HADES_MENU_H

#include "screens.h"

/* For each screen that the theme in the folder theme is made for (a folder 1920x1080 with its theme.txt, which says the
 * sizes): what it says in the language lang, into the folder of that name in out; and where out is not the theme itself,
 * its text files as well, which take from the theme what has no writing in it.
 * rows: not that but the names of the systems of the computer, a file with a line "<number><tab><name><tab><text>" for
 * each ("=..." is the text itself, a number names one), which the theme files systems.txt (up to four of them) or
 * systems-list.txt say how to draw; and a file "drawn" beside them.
 * How many screens were drawn, or -1 with why in err. cut: a text did not fit (it ends in "...") */
int menu_draw(struct studio *s, const char *lang, const char *theme, const char *out, const char *rows, bool *cut, char *err,
	      size_t errlen);

#endif
