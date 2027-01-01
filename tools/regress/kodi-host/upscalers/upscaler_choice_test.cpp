/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  upscaler_choice_test.cpp: the choice of the upscalers of Hades (UpscalerChoice.h), run: which setting decides a
 *  video (animation first, then above 30 frames per second, then by size), the folder of animation (whole folders,
 *  with case), whether the shaders of each upscaler run at a size (their //!WHEN lines), and the genres of animation;
 *  (2.0) a change of the settings while a video goes out natively (ChangedForVideo()): handed over only where a
 *  setting changed and gives the video another upscaler than it was given; the size a video is drawn at for the
 *  choice where it is drawn at two sizes in a frame (CDrawnSize).
 *  Built against the Kodi tree under test (-I <tree>/xbmc). Prints FAIL lines and "ALL PASSED: n of n" last.
 */

#include "cores/VideoPlayer/VideoRenderers/UpscalerChoice.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace U = KODI::UPSCALER;

static int g_checks = 0;
static int g_failed = 0;

static void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static const char* Name(U::From f)
{
  switch (f)
  {
    case U::From::HD:
      return "HD";
    case U::From::SD:
      return "SD";
    case U::From::ANIME:
      return "ANIME";
    case U::From::FAST:
      return "FAST";
  }
  return "?";
}

static void Chose(const U::Settings& s,
                  int w,
                  int h,
                  bool anime,
                  float fps,
                  int wantMethod,
                  U::From wantFrom,
                  const char* what)
{
  U::From from = U::From::SD;
  const int m = U::Choose(s, w, h, anime, fps, &from);
  char line[300];
  std::snprintf(line, sizeof(line), "%s: %dx%d%s at %.3f fps: %d from %s (wanted %d from %s)", what, w, h,
                anime ? " animation" : "", static_cast<double>(fps), m, Name(from), wantMethod,
                Name(wantFrom));
  Need(m == wantMethod && from == wantFrom, line);
}

// ChangedForVideo(): want -1 where nothing is handed over (which setting gave it is then not said: from stays as it
// was, FAST here)
static void Changed(const U::Settings& before,
                    int given,
                    const U::Settings& now,
                    int w,
                    int h,
                    bool anime,
                    float fps,
                    int want,
                    U::From wantFrom,
                    const char* what)
{
  U::From from = U::From::FAST;
  const int m = U::ChangedForVideo(before, given, now, w, h, anime, fps, &from);
  const U::From expected = want < 0 ? U::From::FAST : wantFrom;
  char line[300];
  std::snprintf(line, sizeof(line), "ChangedForVideo, %s: %d from %s (wanted %d from %s)", what, m, Name(from), want,
                Name(expected));
  Need(m == want && from == expected, line);
}

int main()
{
  // the defaults: nothing changes, and the size decides which setting is read
  U::Settings d;
  Chose(d, 1920, 1080, false, 23.976f, U::OFF, U::From::HD, "defaults, 1080p");
  Chose(d, 1280, 720, false, 59.94f, U::OFF, U::From::SD, "defaults, 720p at 60");
  Chose(d, 1920, 1080, true, 23.976f, U::OFF, U::From::HD, "defaults, animation");

  // by size
  U::Settings s;
  s.hd = U::FSRCNNX16;
  s.sd = U::RAVU;
  Chose(s, 1920, 800, false, 23.976f, U::FSRCNNX16, U::From::HD, "a scope film is 1080p");
  Chose(s, 1440, 1080, false, 25.0f, U::FSRCNNX16, U::From::HD, "1440x1080 is 1080p");
  Chose(s, 1879, 999, false, 25.0f, U::RAVU, U::From::SD, "below 1880x1000");
  Chose(s, 720, 576, false, 25.0f, U::RAVU, U::From::SD, "a DVD");

  // above 30 frames per second
  s.fast = U::OFF;
  Chose(s, 1920, 1080, false, 59.94f, U::OFF, U::From::FAST, "59.94 fps");
  Chose(s, 1920, 1080, false, 50.0f, U::OFF, U::From::FAST, "50 fps");
  Chose(s, 1280, 720, false, 48.0f, U::OFF, U::From::FAST, "48 fps");
  Chose(s, 1920, 1080, false, 30.0f, U::FSRCNNX16, U::From::HD, "30 fps is not above 30");
  Chose(s, 1920, 1080, false, 29.97f, U::FSRCNNX16, U::From::HD, "29.97 fps");
  Chose(s, 1920, 1080, false, 31.0f, U::FSRCNNX16, U::From::HD, "a rate given a little high (31)");
  Chose(s, 1920, 1080, false, 0.0f, U::FSRCNNX16, U::From::HD, "a rate not known");
  U::Settings same = s;
  same.fast = U::SAME_AS_OTHERS;
  Chose(same, 1920, 1080, false, 60.0f, U::FSRCNNX16, U::From::HD, "60 fps, the same as the others");
  Chose(same, 1280, 720, false, 60.0f, U::RAVU, U::From::SD, "720p60, the same as the others");

  // animation first
  s.anime = U::ARTCNN;
  Chose(s, 1920, 1080, true, 59.94f, U::ARTCNN, U::From::ANIME, "an anime of 60 fps keeps the choice for animation");
  Chose(s, 1920, 1080, true, 23.976f, U::ARTCNN, U::From::ANIME, "an anime");
  Chose(s, 1920, 1080, false, 23.976f, U::FSRCNNX16, U::From::HD, "not animation");
  s.anime = U::ACNET;
  Chose(s, 1920, 1080, true, 23.976f, U::ACNET, U::From::ANIME, "an anime, with ACNet");
  Chose(s, 1920, 1080, false, 23.976f, U::FSRCNNX16, U::From::HD, "not animation, with ACNet for animation");
  s.anime = U::SAME_AS_OTHERS;
  Chose(s, 1920, 1080, true, 59.94f, U::OFF, U::From::FAST, "animation left to the others, at 60 fps");
  Chose(s, 1280, 720, true, 23.976f, U::RAVU, U::From::SD, "animation left to the others");

  // (2.0) a change of the settings while a video goes out natively: handed over only where a setting changed and
  // gives the video another upscaler than it was given
  U::Settings was;
  was.hd = U::RAVU;
  U::Settings now = was;
  Changed(was, U::RAVU, now, 1920, 1080, false, 23.976f, -1, U::From::HD, "no setting changed");
  Changed(was, U::OFF, now, 1920, 1080, false, 23.976f, -1, U::From::HD,
          "no setting changed, though it was given another one");
  was.fast = U::OFF;
  now = was;
  Changed(was, U::RAVU, now, 1920, 1080, false, 59.94f, -1, U::From::FAST,
          "no setting changed, though its rate now gives another one");
  now.sd = U::FSRCNNX16;
  Changed(was, U::RAVU, now, 1920, 1080, false, 23.976f, -1, U::From::SD,
          "the setting for smaller videos, on a 1080p one");
  now = was;
  now.hd = U::FSRCNNX16;
  Changed(was, U::RAVU, now, 1920, 1080, false, 23.976f, U::FSRCNNX16, U::From::HD,
          "the setting for 1080p, on a 1080p one");
  now.hd = U::OFF;
  Changed(was, U::RAVU, now, 1920, 1080, false, 23.976f, U::OFF, U::From::HD, "the setting for 1080p turned off");
  now = was;
  now.sd = U::AIUPSCALE;
  Changed(was, U::OFF, now, 1280, 720, false, 23.976f, U::AIUPSCALE, U::From::SD,
          "the setting for smaller videos, on a 720p one");
  now = was;
  now.anime = U::FSRCNNX16;
  Changed(was, U::RAVU, now, 1920, 1080, true, 23.976f, U::FSRCNNX16, U::From::ANIME,
          "the setting for animation, on animation");
  Changed(was, U::RAVU, now, 1920, 1080, false, 23.976f, -1, U::From::ANIME, "the setting for animation, on a film");
  now = was;
  now.fast = U::FSRCNNX8;
  Changed(was, U::OFF, now, 1920, 1080, false, 59.94f, U::FSRCNNX8, U::From::FAST,
          "the setting above 30 fps, at 59.94 fps");
  Changed(was, U::RAVU, now, 1920, 1080, false, 23.976f, -1, U::From::FAST, "the setting above 30 fps, at 23.976 fps");
  Changed(now, U::FSRCNNX8, was, 1920, 1080, false, 59.94f, U::OFF, U::From::FAST, "back to the setting before");

  // the folder of animation
  struct F
  {
    const char* path;
    const char* folder;
    bool in;
  };
  const F folders[] = {
      {"/storage/videos/Anime/Show/S01E01.mkv", "/storage/videos/Anime", true},
      {"/storage/videos/Anime/Show/S01E01.mkv", "/storage/videos/Anime/", true},
      {"/storage/videos/Anime/1.mkv", "/storage/videos/Anime/", true},
      {"smb://nas/share/Anime/Film.mkv", "smb://nas/share/Anime/", true},
      {"/storage/videos/Anime 2/1.mkv", "/storage/videos/Anime", false},
      {"/storage/videos/Anime2/1.mkv", "/storage/videos/Anime/", false},
      {"/storage/videos/Anime2/1.mkv", "/storage/videos/Anime", false},
      {"/storage/videos/anime/1.mkv", "/storage/videos/Anime", false},
      {"/storage/videos/Anime", "/storage/videos/Anime", false},
      {"/storage/videos/Anime/", "/storage/videos/Anime/", false},
      {"/storage/videos/Film.mkv", "", false},
      {"", "/storage/videos/Anime", false},
  };
  for (const auto& f : folders)
    Need(U::InFolder(f.path, f.folder) == f.in,
         std::string("InFolder(\"") + f.path + "\", \"" + f.folder + "\") is " + (f.in ? "true" : "false"));

  // the conditions of the shaders: RAVU below 0.707106 of the output, FSRCNNX and ArtCNN above 1.3 times, AiUpscale
  // above 1.4 times, ACNet above 1.2 times, in width and in height
  struct R
  {
    int method;
    float w, h, dw, dh;
    bool runs;
  };
  const R runs[] = {
      {U::RAVU, 1920, 1080, 3840, 2160, true},     {U::RAVU, 1920, 1080, 2560, 1440, false},
      {U::RAVU, 1280, 720, 1920, 1080, true},      {U::RAVU, 1920, 1080, 3840, 1440, false},
      {U::FSRCNNX8, 1920, 1080, 2500, 1405, true}, {U::FSRCNNX16, 1920, 1080, 2496, 1404, false},
      {U::ARTCNN, 1920, 1080, 2500, 1405, true},   {U::ARTCNN, 1920, 1080, 2496, 1404, false},
      {U::ARTCNN, 1920, 1080, 3840, 1080, false},  {U::AIUPSCALE, 1920, 1080, 2700, 1520, true},
      {U::AIUPSCALE_LINEART, 1920, 1080, 2688, 1512, false},
      {U::AIUPSCALE_LINEART, 1920, 1080, 2600, 1500, false},
      {U::ACNET, 1920, 1080, 2310, 1300, true},      {U::ACNET, 1920, 1080, 2304, 1296, false},
      {U::ACNET, 1920, 1080, 3840, 1080, false},
      {U::OFF, 1920, 1080, 3840, 2160, false},     {U::FSRCNNX16, 0, 1080, 3840, 2160, false},
  };
  for (const auto& r : runs)
  {
    char line[200];
    std::snprintf(line, sizeof(line), "ShadersRun(%d, %gx%g to %gx%g) is %s", r.method, static_cast<double>(r.w),
                  static_cast<double>(r.h), static_cast<double>(r.dw), static_cast<double>(r.dh),
                  r.runs ? "true" : "false");
    Need(U::ShadersRun(r.method, r.w, r.h, r.dw, r.dh) == r.runs, line);
  }

  // (2.0) the size drawn, for the choice: two sizes in each frame hold the larger, whichever is drawn last; a larger
  // one no longer drawn gives way after HOLD_MS; a larger one is taken at once
  {
    U::CDrawnSize p, e;
    for (int64_t t = 1000; t < 3000; t += 17)
    {
      p.Drawn(3840, 2160, t);
      p.Drawn(640, 360, t + 1);
      e.Drawn(640, 360, t);
      e.Drawn(3840, 2160, t + 1);
    }
    Need(p.Width() == 3840 && p.Height() == 2160, "two sizes in each frame, the smaller drawn last: the larger holds");
    Need(e.Width() == 3840 && e.Height() == 2160, "two sizes in each frame, the larger drawn last: the larger holds");
    Need(U::ShadersRun(U::RAVU, 1920, 1080, p.Width(), p.Height()),
         "a 1080p video in full screen at 2160p with a window of 360p drawn too: RAVU runs");
    U::CDrawnSize f;
    f.Drawn(3840, 2160, 1000);
    f.Drawn(640, 360, 1000 + U::CDrawnSize::HOLD_MS);
    Need(f.Width() == 3840, "a smaller size within HOLD_MS of the larger: the larger holds");
    f.Drawn(640, 360, 1001 + U::CDrawnSize::HOLD_MS);
    Need(f.Width() == 640 && f.Height() == 360, "the larger not drawn for more than HOLD_MS: the smaller");
    U::CDrawnSize g;
    g.Drawn(640, 360, 1000);
    g.Drawn(1920, 1080, 1001);
    Need(g.Width() == 1920 && g.Height() == 1080, "a larger size is taken at once");
  }

  // (3.0) the four settings as whoever asks gives them, and which of them can change what a video has
  {
    const U::Settings each = U::SettingsBy([](const std::string& id)
                                           { return id.ends_with("hd") ? 1 : id.ends_with("sd") ? 2 : id.ends_with("anime") ? 7 : 4; });
    Need(each.hd == 1 && each.sd == 2 && each.anime == 7 && each.fast == 4, "each setting takes its own value");
    const auto of = [](const U::Settings& w, int width, int height, bool animation, float fps)
    {
      std::string text;
      for (const U::From from : {U::From::HD, U::From::SD, U::From::ANIME, U::From::FAST})
        text += U::IsFor(from, w, width, height, animation, fps) ? '1' : '0';
      return text;
    };
    const U::Settings none;
    U::Settings anime, fast;
    anime.anime = U::ACNET;
    fast.fast = U::OFF;
    Need(of(none, 1920, 800, false, 23.976f) == "1000" && of(none, 720, 576, false, 25.0f) == "0100",
         "a film: the setting of its size and no other");
    Need(of(none, 1920, 1080, true, 23.976f) == "1010" && of(anime, 1920, 1080, true, 59.94f) == "0010",
         "animation: also its own, and only that one once it has a choice of its own");
    Need(of(none, 1280, 720, false, 59.94f) == "0101" && of(fast, 1280, 720, false, 59.94f) == "0001" &&
             of(fast, 1280, 720, false, 25.0f) == "0100",
         "above 30 frames per second: also theirs, and only that one once it has a choice of its own");
    Need(of(none, 720, 480, true, 59.94f) == "0111", "a fast animation without a choice for either: three may change it");
    // (it says yes exactly where another value changes the choice)
    bool alike = true;
    for (const int a : {U::SAME_AS_OTHERS, 0, 7})
      for (const int f : {U::SAME_AS_OTHERS, 0, 4})
        for (const bool animation : {false, true})
          for (const float fps : {24.0f, 60.0f})
            for (const int width : {1920, 720})
              for (const U::From from : {U::From::HD, U::From::SD, U::From::ANIME, U::From::FAST})
              {
                const U::Settings w{1, 2, a, f};
                bool changes = false;
                for (int v = 0; v < 8; ++v)
                {
                  U::Settings other = w;
                  (from == U::From::HD ? other.hd : from == U::From::SD ? other.sd : from == U::From::ANIME ? other.anime
                                                                                                            : other.fast) = v;
                  changes = changes || U::Choose(other, width, 540, animation, fps) != U::Choose(w, width, 540, animation, fps);
                }
                alike = alike && changes == U::IsFor(from, w, width, 540, animation, fps);
              }
    Need(alike, "a setting is said to be for a video exactly where a value of it changes the upscaler");
  }

  // The renderer can configure 50 or 59.94 even when the decoder outputs only one picture per frame.
  {
    U::CPlayingPicture playing;
    const U::Settings settings{U::FSRCNNX16, U::RAVU, U::SAME_AS_OTHERS, U::OFF};
    playing.Begin(1);
    Need(!playing.Ready(1) && !playing.Get(1).Ready(), "wait for the first configured picture");
    for (const float fps : {50.0f, 59.94f})
    {
      playing.Configured({1, 1920, 1080, fps, false});
      const auto picture = playing.Get(1);
      Need(playing.Ready(1) && picture.Ready() && picture.fps == fps, "the rate used by the renderer");
      Chose(settings, picture.width, picture.height, picture.animation, picture.fps, U::OFF, U::From::FAST,
            "half-rate deinterlacing, fast scaling explicitly off");
      const auto applies = [&](U::From which, const U::Settings& choices)
      {
        return U::IsFor(which, choices, picture.width, picture.height, picture.animation, picture.fps);
      };
      Need(applies(U::From::FAST, settings) && !applies(U::From::HD, settings),
           "the browser offers the fast setting for the same picture");
      Need(applies(U::From::FAST, same) && applies(U::From::HD, same),
           "when fast inherits, the browser can edit either setting");
      playing.Configured({1, 1920, 1080, fps / 2, false});
      const auto film = playing.Get(1);
      Need(!picture.SameControls(film), "a rate correction that changes the controls refreshes the page");
      Chose(settings, film.width, film.height, film.animation, film.fps, U::FSRCNNX16, U::From::HD,
            "progressive video or reconstructed film at its own rate");
    }
    const auto last = playing.Get(1);
    Need(last.SameControls({1, 1920, 800, 31.0f, false}) &&
             !last.SameControls({1, 1920, 800, 31.01f, false}) &&
             !last.SameControls({1, 1280, 720, 25, false}) &&
             !last.SameControls({1, 1920, 1080, 25, true}),
         "only changes of video or category affect the controls");
    playing.Begin(2);
    playing.Configured({1, 1920, 1080, 60, false});
    Need(!playing.Ready(1) && !playing.Ready(2) && !playing.Get(1).Ready() &&
             !playing.Get(2).Ready(), "a late picture cannot cross into another video");
    playing.Configured({2, 720, 576, 0, true});
    const auto cartoon = playing.Get(2);
    Need(playing.Ready(2) && cartoon.animation && cartoon.fps == 0 && !last.SameControls(cartoon),
         "a reused renderer starts with the new video, including unknown frame rate and animation");
    Chose({U::FSRCNNX16, U::RAVU, U::ARTCNN, U::OFF}, cartoon.width, cartoon.height, cartoon.animation,
          cartoon.fps, U::ARTCNN, U::From::ANIME, "animation still takes precedence");
  }

  // the genres of animation
  Need(U::IsAnimation({"Drama", "Animation"}), "Animation among other genres");
  Need(U::IsAnimation({" anime "}), "anime with spaces and without case");
  Need(U::IsAnimation({"Animación"}), "Animación");
  Need(!U::IsAnimation({"Drama", "Animated documentary"}), "no genre of animation");
  Need(!U::IsAnimation({}), "no genre");

  if (g_failed)
    std::printf("FAILED: %d of %d\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
