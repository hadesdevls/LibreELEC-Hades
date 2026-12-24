// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The places of the photos in the picture of a folder, and what is seen of each (pictures/PictureMosaic.h).

#include "pictures/PictureMosaic.h"

#include <iostream>
#include <string>

using namespace KODI::PICTURES::MOSAIC;

namespace
{
int failures = 0;
int checks = 0;

void Check(bool good, const std::string& what)
{
  ++checks;
  failures += !good;
  std::cout << (good ? "ok: " : "FAIL: ") << what << '\n';
}

// How much of the square each place covers, in pixels: none twice, and what is left are the gaps
bool Fills(const std::vector<Area>& places, unsigned int size, unsigned int gap)
{
  std::vector<int> covered(size * size, 0);
  for (const auto& place : places)
  {
    if (!place.width || !place.height || place.x + place.width > size || place.y + place.height > size)
      return false;
    for (unsigned int y = place.y; y < place.y + place.height; ++y)
      for (unsigned int x = place.x; x < place.x + place.width; ++x)
        if (++covered[y * size + x] > 1)
          return false;
  }
  // what nothing covers is no farther than a gap from a photo
  const auto near = [&](unsigned int px, unsigned int py)
  {
    for (unsigned int y = py > gap ? py - gap : 0; y < std::min(size, py + gap + 1); ++y)
      for (unsigned int x = px > gap ? px - gap : 0; x < std::min(size, px + gap + 1); ++x)
        if (covered[y * size + x])
          return true;
    return false;
  };
  for (unsigned int y = 0; y < size; ++y)
    for (unsigned int x = 0; x < size; ++x)
      if (!covered[y * size + x] && !near(x, y))
        return false;
  return true;
}
} // namespace

int main()
{
  Check(Places(0, 512, 4).empty() && Places(3, 0, 4).empty(), "no photos or no square: no places");
  Check(Places(1, 512, 4) == std::vector<Area>{{0, 0, 512, 512}}, "one photo has all of it");
  Check(Places(2, 512, 4) == std::vector<Area>{{0, 0, 254, 512}, {258, 0, 254, 512}},
        "two share it side by side");
  Check(Places(3, 512, 4) ==
            std::vector<Area>{{0, 0, 254, 512}, {258, 0, 254, 254}, {258, 258, 254, 254}},
        "of three, one is tall and two are small");
  Check(Places(4, 512, 4) == std::vector<Area>{{0, 0, 254, 254},
                                               {258, 0, 254, 254},
                                               {0, 258, 254, 254},
                                               {258, 258, 254, 254}},
        "four take a quarter each");
  bool full = true;
  for (size_t count = 1; count <= 9; ++count)
    for (const unsigned int size : {256u, 333u, 720u})
      for (const unsigned int gap : {0u, 2u, 5u})
        full = full && Places(count, size, gap).size() == count && Fills(Places(count, size, gap), size, gap);
  Check(full, "with one to nine photos, nothing is left empty but the gaps");

  Check(Middle(4000, 3000, 100, 100) == Area{500, 0, 3000, 3000}, "a wide photo loses its sides alike");
  Check(Middle(3000, 4000, 100, 100) == Area{0, 500, 3000, 3000}, "a tall one, its top and bottom");
  Check(Middle(1000, 1000, 254, 512) == Area{252, 0, 496, 1000}, "a tall place shows the middle of a square one");
  Check(Middle(640, 360, 640, 360) == Area{0, 0, 640, 360}, "a photo of the shape of its place is seen whole");
  Check(Middle(5000, 1, 100, 100).width >= 1 && Middle(1, 5000, 100, 100).height >= 1,
        "a photo that is a line is still seen");
  Check(Middle(0, 10, 10, 10) == Area{} && Middle(10, 10, 0, 10) == Area{}, "nothing of nothing");

  // CTexture::GetOrientation() is that of EXIF less one: 5 to 8 of EXIF turn the photo a quarter
  bool side = true;
  for (int exif = 1; exif <= 8; ++exif)
    side = side && IsOnItsSide(exif - 1) == (exif >= 5);
  Check(side, "the orientations 5 to 8 of EXIF are those that lie on a side");
  if (failures)
    std::cout << "NOT ALL PASSED: " << failures << " of " << checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << checks << " of " << checks << '\n';
  return failures ? 1 : 0;
}
