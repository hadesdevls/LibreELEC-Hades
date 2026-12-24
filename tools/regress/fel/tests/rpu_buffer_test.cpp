/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */
#include "DVMetadataBuffer.h"

extern "C"
{
#include <libavutil/frame.h>
}

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main()
{
  unsigned failures = 0;
  auto check = [&](bool ok, const char* name)
  {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", name);
    failures += !ok;
  };

  AVFrame* frame = av_frame_alloc();
  if (!frame)
    return 2;
  AVFrameSideData* side = av_frame_new_side_data(frame, AV_FRAME_DATA_DOVI_METADATA, 9128);
  if (!side || !side->buf)
    return 2;
  std::memset(side->data, 123, side->size);
  CDVMetadataBuffer original, section, copy;
  check(original.Assign(side->data, side->size, side->buf) &&
            original.Data() == side->data && original.Size() == side->size,
        "retain a complete side data buffer");
  check(av_buffer_get_ref_count(side->buf) == 2, "two owners before the frame is released");
  check(section.Assign(side->data + 4, 6, side->buf) && section.Data() != side->data + 4 &&
            section.Size() == 6 && section.Data()[5] == 123,
        "copy only the requested subset");
  check(copy.Assign(side->data, side->size) && copy.Data() != side->data &&
            !std::memcmp(copy.Data(), original.Data(), side->size),
        "a borrowed pointer is still copied");
  check(av_buffer_get_ref_count(side->buf) == 2, "no reference retained by the copies");

  CDVMetadataBuffer bad = original;
  check(!bad.Assign(nullptr, 1, side->buf) && !bad.Data() && !bad.Size(), "null data");
  bad = original;
  check(!bad.Assign(side->data, 0, side->buf) && !bad.Data(), "empty data");
  bad = original;
  check(!bad.Assign(side->data, 1024 * 1024 + 1, side->buf) && !bad.Data(), "oversized data");
  bad = original;
  check(!bad.Assign(side->data + 1, side->size, side->buf) && !bad.Data(), "range outside the owner");

  CDVMetadataBuffer picture = original;
  original.Reset();
  check(av_buffer_get_ref_count(side->buf) == 2, "pictures share their retained reference");
  if (av_buffer_make_writable(&side->buf) < 0)
    return 2;
  side->data = side->buf->data;
  std::memset(side->data, 87, side->size);
  check(picture.Data() && picture.Data()[0] == 123 && picture.Data() != side->data,
        "writing through FFmpeg leaves the picture unchanged");
  check(original.Assign(side->data, side->size, side->buf), "reuse a released picture");
  av_frame_free(&frame);
  check(original.Size() == 9128 && original.Data()[9127] == 87 && picture.Size() == 9128 &&
            picture.Data()[9127] == 123,
        "both pictures outlive the frame");
  original.Reset();
  picture.Reset();
  check(section.Size() == 6 && section.Data()[5] == 123 && copy.Size() == 9128 &&
            copy.Data()[9127] == 123,
        "copies outlive both pictures");
  std::printf("RPU BUFFER %s (%u failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
