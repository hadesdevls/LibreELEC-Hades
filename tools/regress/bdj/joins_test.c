// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// joins_test.c: joins <disc> <playlist> <read|ext> <ticks> <out>: what libbluray gives of a playlist, from its start or
// (ticks, 90 kHz) from there on after a second of it was read. read: as a player that plays the playlist itself; ext:
// as one with the menus of the disc, which hears of each play item with a read of nothing.
#include "bluray.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    static unsigned char buf[6144 * 4 + 192 * 3]; // (not a whole number of units: a read ends anywhere)
    BD_EVENT ev;
    BLURAY *bd;
    FILE *out;
    int ext, r, items = 0;

    if (argc != 6 || !(bd = bd_open(argv[1], NULL)) || !(out = fopen(argv[5], "wb")))
        return 2;
    ext = !strcmp(argv[3], "ext");
    if (ext)
        bd_get_event(bd, NULL);
    if (!bd_get_titles(bd, 0, 0) || !bd_select_playlist(bd, (uint32_t)atoi(argv[2])))
        return 3;
    if (atoll(argv[4])) {
        if (bd_read(bd, buf, 6144) <= 0 || bd_seek_time(bd, (uint64_t)atoll(argv[4])) < 0)
            return 4;
    }
    for (;;) {
        r = ext ? bd_read_ext(bd, buf, sizeof(buf), &ev) : bd_read(bd, buf, sizeof(buf));
        if (r < 0)
            return 5;
        if (r > 0 && fwrite(buf, 1, (size_t)r, out) != (size_t)r)
            return 6;
        if (ext && ev.event == BD_EVENT_PLAYITEM) {
            items++;
            if (r)
                return 7;
        }
        if (ext ? ev.event == BD_EVENT_END_OF_TITLE : r == 0)
            break;
    }
    printf("JOINS READ %ld bytes, %d play items told\n", ftell(out), items);
    fclose(out);
    bd_close(bd);
    return 0;
}
