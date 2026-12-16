/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * For imagecache_test.c: udf_fs.c of one libbluray tree (-I <tree>/src), its functions under the names -D gives
 * them, and SIDE_INPUT(), its block input of an image that the application reads (_stream_input()).
 */

#include "libbluray/disc/udf_fs.c"

struct udfread_block_input *SIDE_INPUT(void *handle, int (*read_blocks)(void *, void *, int, int), unsigned cache_kib);

struct udfread_block_input *SIDE_INPUT(void *handle, int (*read_blocks)(void *, void *, int, int), unsigned cache_kib)
{
    return _stream_input(handle, read_blocks, cache_kib);
}
