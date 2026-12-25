// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// See pairing_shim.h. The file under test is DVPairingTime.h as Kodi compiles it.
#include <cstdint>

#include "DVPairingTime.h"

#include "pairing_shim.h"

#include <cmath>
#include <vector>

struct pairing
{
  CDVPairingTime times;
};

extern "C" struct pairing* pairing_new(void) { return new pairing; }
extern "C" void pairing_free(struct pairing* p) { delete p; }
extern "C" void pairing_next(struct pairing* p, int64_t pts, int64_t dts) { p->times.Next(pts, dts); }
extern "C" int64_t pairing_time(const struct pairing* p) { return p->times.Time(); }
extern "C" uint64_t pairing_number(const struct pairing* p) { return p->times.Number(); }
extern "C" int64_t pairing_zero(const struct pairing* p) { return p->times.Zero(); }
extern "C" void pairing_taken(struct pairing* p) { p->times.Taken(); }
extern "C" int64_t pairing_time_of(const struct pairing* p, uint64_t number) { return p->times.TimeOf(number); }
extern "C" void pairing_flush(struct pairing* p) { p->times.Flush(); }
extern "C" unsigned pairing_joins(const struct pairing* p) { return p->times.Joins(); }

extern "C" void pairing_units(void (*check)(int ok, const char* what))
{
  constexpr int64_t NONE = AV_NOPTS_VALUE;
  constexpr int64_t PICTURE = 41708;
  constexpr int64_t SECOND = AV_TIME_BASE;
  // the time that a packet gets
  const auto give = [](CDVPairingTime& times, int64_t pts, int64_t dts)
  {
    times.Next(pts, dts);
    times.Taken();
    return times.Time();
  };
  {
    CDVPairingTime times;
    int same = 1;
    for (int64_t i = 0; i < 100; ++i)
      same &= give(times, (i + 2) * PICTURE, i * PICTURE) == (i + 2) * PICTURE && times.Zero() == 0;
    check(same && !times.Joins(), "the times of a stream that go on are the ones the pictures are paired by");
    // a jump forward: a gap in the stream
    check(give(times, 3600 * SECOND, 3600 * SECOND) == 3600 * SECOND && !times.Joins(), "a jump forward stays one");
    // three clips
    int64_t last = 3600 * SECOND;
    int later = 1;
    for (int clip = 0; clip < 3; ++clip)
      for (int64_t i = 0; i < 50; ++i)
      {
        const int64_t time = give(times, i * PICTURE, i * PICTURE);
        later &= time >= last + (i ? 1 : CDVPairingTime::GAP) && time == i * PICTURE + times.Zero();
        last = time;
      }
    check(later && times.Joins() == 3, "where the times go back every time after is later than all before, by the gap at least");
    // a seek
    times.Flush();
    check(give(times, 5 * SECOND, 5 * SECOND) == 5 * SECOND && !times.Zero() && times.Joins() == 3,
          "after a flush the times are those of the stream again, wherever it goes on");
  }
  {
    // a packet that the decoder does not take is given again
    CDVPairingTime times;
    give(times, 9 * SECOND, 9 * SECOND);
    times.Next(PICTURE, 0);
    const int64_t time = times.Time();
    const uint64_t number = times.Number();
    times.Next(PICTURE, 0);
    times.Next(PICTURE, 0);
    const bool same = times.Time() == time && times.Number() == number && !times.Joins();
    times.Taken();
    check(same && times.Joins() == 1 && times.TimeOf(number) == time, "a packet given again keeps its time and its number");
  }
  {
    CDVPairingTime times;
    give(times, 10 * SECOND, 10 * SECOND);
    const int64_t back = give(times, 10 * SECOND - PICTURE, 10 * SECOND - PICTURE);
    const int64_t none = give(times, NONE, NONE);
    const int64_t noDts = give(times, PICTURE, NONE);
    check(back == 10 * SECOND - PICTURE && none == NONE && noDts == PICTURE && !times.Joins(),
          "a step back of a picture starts no run, nor do packets without decoding times, and one without a time has none");
    // the times go back after them
    check(give(times, PICTURE, 0) == 10 * SECOND + CDVPairingTime::GAP + PICTURE && times.Joins() == 1,
          "times that go back after a packet without any are seen");
  }
  {
    // the numbers
    CDVPairingTime times;
    std::vector<uint64_t> numbers;
    int right = 1;
    for (int64_t i = 0; i < 2000; ++i)
    {
      times.Next(i * PICTURE, i * PICTURE);
      numbers.push_back(times.Number());
      times.Taken();
      right &= numbers.back() != 0 && times.TimeOf(numbers.back()) == i * PICTURE;
      if (i >= static_cast<int64_t>(CDVPairingTime::PACKETS))
      {
        const size_t oldest = static_cast<size_t>(i) + 1 - CDVPairingTime::PACKETS;
        right &= times.TimeOf(numbers[oldest]) == static_cast<int64_t>(oldest) * PICTURE && times.TimeOf(numbers[oldest - 1]) == NONE;
      }
    }
    check(right && times.TimeOf(0) == NONE, "a picture finds the time of its packet by its number, and an old one, or none, no time");
    times.Flush();
    check(times.TimeOf(numbers.back()) == NONE, "nor one from before a flush");
    times.Next(0, 0);
    check(times.Number() > numbers.back(), "and the numbers go on after it");
  }
  {
    // from the demuxer to the bridge, as CDVDVideoCodecFFmpeg does it: the base picture has the time that Kodi gives its
    // packet (cut to whole microseconds, after what the player takes off), the layer is found by the demuxer's (rounded),
    // and the bridge adds it only where the two times it gets are one (dvbridge_render.c). A film of Matroska, whose
    // times are whole milliseconds, for two hours and three quarters; and the same after a jump that the player joined
    // to its clock, by an offset that is not whole.
    constexpr double PLAYER_BASE = 1000000.0;
    AVFrame* layer = av_frame_alloc();
    for (const double offset : {0.0, 1234567.8, -5000000.0})
    {
      CDVPairingTime times;
      unsigned apart = 0;
      unsigned without = 0;
      constexpr unsigned PICTURES = 238537;
      for (unsigned i = 0; layer && i < PICTURES; ++i)
      {
        const double given = std::round(i * 1001 / 24.0) * 1000.0;
        const double moved = given - offset;
        times.Next(std::llround(given / PLAYER_BASE * AV_TIME_BASE), NONE);
        times.Taken();
        const int64_t picture = static_cast<int64_t>(moved / PLAYER_BASE * AV_TIME_BASE);
        layer->pts = times.TimeOf(times.Number());
        apart += layer->pts != picture ? 1 : 0;
        CDVPairingTime::Paired(*layer, picture);
        without += std::fabs(static_cast<double>(picture) - static_cast<double>(layer->pts)) < 0.00001 ? 0 : 1;
      }
      check(layer && (offset == 0.0 ? apart > PICTURES / 100 && apart < PICTURES / 20 : apart == PICTURES) && !without,
            offset == 0.0 ? "every picture of a Matroska film goes to the bridge with its layer, one to five in a "
                            "hundred of them in times a microsecond apart"
                          : "and every picture after a jump that the player joined, whose times are all apart");
    }
    av_frame_free(&layer);
  }
}
