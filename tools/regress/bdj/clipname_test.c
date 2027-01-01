/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * clipname_test: the clip that a playlist names, looked for in a disc whose files are those of the test
 * (disc_open_stream() of src/libbluray/disc/disc.c, cut out of it: clipname.inc). An FMTS clip that a copy of the
 * disc holds as .m2ts opens too; every other name is only itself.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char name[64]; int plain; } BD_FILE_H;
typedef struct { void *dec; const char *files; char asked[256]; int clip; } BD_DISC;
#define DIR_SEP "/"
#define DBG_FILE 1
#define BD_DEBUG(...) ((void)0)

static int g_checks, g_fails;
static void check(int ok, const char *what)
{
    g_checks++;
    if (!ok) {
        g_fails++;
        printf("FAIL: %s\n", what);
    }
}

static BD_FILE_H *disc_open_file(BD_DISC *d, const char *dir, const char *file)
{
    char is[80];
    BD_FILE_H *fp;

    snprintf(d->asked + strlen(d->asked), sizeof(d->asked) - strlen(d->asked), "%s ", file);
    snprintf(is, sizeof(is), " %s ", file);
    if (strcmp(dir, "BDMV/STREAM") || !strstr(d->files, is))
        return NULL;
    fp = calloc(1, sizeof(*fp));
    snprintf(fp->name, sizeof(fp->name), "%s", file);
    return fp;
}
static BD_FILE_H *_open_stream(BD_DISC *d, BD_FILE_H *fp, const char *file)
{
    if (!fp)
        abort();
    d->clip = atoi(file);
    return fp;
}

#include "clipname.inc"

static void one(const char *files, const char *named, const char *opened, const char *asked, const char *what)
{
    BD_DISC d = { NULL, files, "", -1 };
    BD_FILE_H *fp = disc_open_stream(&d, named);
    char say[400];

    snprintf(say, sizeof(say), "%s: %s", what, fp ? fp->name : "nothing opened");
    check(opened ? fp && !strcmp(fp->name, opened) : !fp, say);
    snprintf(say, sizeof(say), "%s: asked for %s", what, d.asked);
    check(!strcmp(d.asked, asked), say);
    snprintf(say, sizeof(say), "%s: the keys of clip %d", what, d.clip);
    check(d.clip == (opened ? atoi(named) : -1), say);
    free(fp);
}

int main(void)
{
    one(" 00800.fmts ", "00800.fmts", "00800.fmts", "00800.fmts ", "a disc");
    one(" 00800.fmts 00800.m2ts ", "00800.fmts", "00800.fmts", "00800.fmts ", "both there: the one that is named");
    one(" 00800.m2ts ", "00800.fmts", "00800.m2ts", "00800.fmts 00800.m2ts ", "a copy");
    one(" 00800.m2ts ", "00800.m2ts", "00800.m2ts", "00800.m2ts ", "an ordinary clip");
    one(" 00800.fmts ", "00800.m2ts", NULL, "00800.m2ts ", "an ordinary clip that is not there");
    one(" 00801.m2ts ", "00800.fmts", NULL, "00800.fmts 00800.m2ts ", "neither there");
    one(" 00800.m2ts ", "00800.ssif", NULL, "00800.ssif ", "a 3D clip that is not there");
    one(" 0800.m2ts ", "0800.fmts", NULL, "0800.fmts ", "a name that is no clip's");
    one(" 000800.m2ts ", "000800.fmts", NULL, "000800.fmts ", "a longer one");
    one(" x ", "", NULL, " ", "no name");
    printf("CLIPNAME %s: %d checks, %d failed\n", g_fails ? "FAILED" : "PASSED", g_checks, g_fails);
    return g_fails != 0;
}
