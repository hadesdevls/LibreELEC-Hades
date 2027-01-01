/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  What Kodi says of the streams of a video and of the items of a folder (cut out by streamsaid_gen.py): the layout of
 *  the speakers as the stream has it, not the one that its count usually has; the codec of an external VobSub; and
 *  "Information", which does nothing in a folder of TV shows for what is not in the library, and shows what is.
 */
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

extern "C"
{
#include <libavutil/channel_layout.h>
}

static int failures = 0, checks = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
    std::printf("FAIL: %s\n", what.c_str());
  failures += !ok;
}

struct StreamUtils
{
  static std::string GetDefaultLayout(unsigned int channels);
  static std::string GetLayout(unsigned int channels)
  {
    const std::string usual = GetDefaultLayout(channels);
    return usual.empty() ? std::to_string(channels) + " channels" : usual;
  }
  static std::string GetLayout(unsigned int channels, uint64_t layout);
};

enum class ContentType { TVSHOWS, MOVIES, MUSICVIDEOS };
struct Scraper
{
  ContentType Content() const { return ContentType::TVSHOWS; }
};
struct Settings
{
  bool parent_name{false}, parent_name_root{false};
  int recurse{0};
};
struct Tag
{
  int m_iDbId;
};
struct CFileItem
{
  bool addon;
  const Tag* tag;
  bool IsPlugin() const { return addon; }
  bool IsScript() const { return false; }
  bool HasVideoInfoTag() const { return tag != nullptr; }
  const Tag* GetVideoInfoTag() const { return tag; }
};

#include "streamsaid_cut.h"

static void Layout(unsigned int channels, uint64_t layout, const std::string& says)
{
  const std::string got = StreamUtils::GetLayout(channels, layout);
  Check(got == says, "the layout " + says + " of " + std::to_string(channels) + " channels, said " + got);
}

int main()
{
  Layout(1, AV_CH_LAYOUT_MONO, "1.0");
  Layout(2, AV_CH_LAYOUT_STEREO, "2.0");
  Layout(3, AV_CH_LAYOUT_SURROUND, "3.0");
  Layout(3, AV_CH_LAYOUT_2POINT1, "2.1");
  Layout(4, AV_CH_LAYOUT_4POINT0, "4.0");
  Layout(4, AV_CH_LAYOUT_3POINT1, "3.1");
  Layout(4, AV_CH_LAYOUT_QUAD, "4.0");
  Layout(5, AV_CH_LAYOUT_5POINT0, "5.0");
  Layout(5, AV_CH_LAYOUT_4POINT1, "4.1");
  Layout(6, AV_CH_LAYOUT_5POINT1, "5.1");
  Layout(6, AV_CH_LAYOUT_5POINT1_BACK, "5.1");
  Layout(6, AV_CH_LAYOUT_6POINT0, "6.0");
  Layout(7, AV_CH_LAYOUT_6POINT1, "6.1");
  Layout(7, AV_CH_LAYOUT_7POINT0, "7.0");
  Layout(8, AV_CH_LAYOUT_7POINT1, "7.1");
  Layout(8, AV_CH_LAYOUT_7POINT1_WIDE, "7.1");
  Layout(8, AV_CH_LAYOUT_5POINT1 | AV_CH_TOP_FRONT_LEFT | AV_CH_TOP_FRONT_RIGHT, "5.1.2");
  Layout(12, AV_CH_LAYOUT_7POINT1POINT4_BACK, "7.1.4");
  Layout(6, AV_CH_LAYOUT_5POINT1 ^ AV_CH_LOW_FREQUENCY ^ AV_CH_LOW_FREQUENCY_2, "5.1");
  // nothing said of them, or not all of them, or something that is none of the three: as before
  Layout(6, 0, "5.1");
  Layout(8, AV_CH_LAYOUT_5POINT1, "7.1");
  Layout(2, AV_CH_LAYOUT_STEREO_DOWNMIX, "2.0");
  Layout(9, 0, "9 channels");

  Check(LAYOUT_TOLD, "the layout goes with the count, from the stream to the skin");

  Check(std::string(VOBSUB) == "dvd_subtitle", "an external VobSub has the name of the subtitles of a DVD");

  const Tag episode{102}, scanned{-1};
  const CFileItem inLibrary{false, &episode}, notInLibrary{false, &scanned}, plain{false, nullptr}, addon{true, nullptr};
  // (as in a library: <root>/<show>/<season>/, the content set at the root)
  Check(!DoesNothing(inLibrary, false, 3), "an episode of a show below the root: its information");
  Check(!DoesNothing(plain, false, 2), "the folder of a show below the root: its information");
  Check(DoesNothing(plain, false, 1), "what lies at the root of the source and is not in the library: nothing, as before");
  Check(DoesNothing(notInLibrary, false, 1), "... nor what has a tag and is not in the library");
  Check(!DoesNothing(inLibrary, false, 1), "an episode of the library whose own folder was given its content: its information");
  Check(!DoesNothing(plain, true, 1), "the folder of a single show: its information");
  Check(!DoesNothing(addon, false, 1), "what an add-on lists there: its information");

  Check(REMOTE_FIRST, "after a sleep, the remote is back before the video that goes on");
  std::printf("STREAM SAID %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
