// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// bdpalette_test.cpp: why an image of HDMV without its palette is not drawn (DVDInputStreamBluray.cpp,
// OverlayCallback()). Kodi's CDVDOverlayImage (DVDOverlayImage.h of the tree) takes an image without a palette as
// ARGB, four bytes a pixel; the pixels of HDMV are one byte a pixel. Built with -DOLD_RULE it makes such an image as
// the callback did before (one byte a pixel, the palette cleared) and cuts it as OverlayClear() does when the disc
// draws over part of it: AddressSanitizer stops it reading past the pixels. Built as it is, the same cut of an image
// with its palette reads only its own pixels, as every image of a disc that the callback now makes has one.
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayImage.h"

#include <cstdio>
#include <memory>

int main()
{
  auto image = std::make_shared<CDVDOverlayImage>();
  const int w = 64, h = 32;
#ifndef OLD_RULE
  image->palette.assign(256, 0xff00ff00u);
#endif
  image->pixels.assign(static_cast<size_t>(w) * h, 7);
  image->linesize = w;
  image->x = 0;
  image->y = 0;
  image->width = w;
  image->height = h;
  // the right half stays when the disc wipes the left one (OverlayClear(): CRectInt::SubtractRect())
  CDVDOverlayImage right(*image, w / 2, 0, w / 2, h);
  const bool ok = right.width == w / 2 && right.height == h && right.pixels.size() == static_cast<size_t>(w / 2) * h &&
                  right.pixels[0] == 7 && right.pixels.back() == 7;
  std::printf("%s\n", ok ? "BD-PALETTE PASSED" : "BD-PALETTE FAILED");
  return ok ? 0 : 1;
}
