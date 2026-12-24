// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#pragma once
extern "C" {
#include <libavcodec/avcodec.h>
}
class CDVDStreamInfo
{
public:
  AVCodecID codec{AV_CODEC_ID_EAC3};
  int profile{AV_PROFILE_UNKNOWN};
};
