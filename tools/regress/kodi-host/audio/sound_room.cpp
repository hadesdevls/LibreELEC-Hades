// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The room of the sound, on llvmpipe: its numbers (xbmc/cores/VideoPlayer/HadesSoundRoom.h) against room.txt, which the
// page of the phones is held to as well, and what HadesSoundRoomGL.cpp draws of them with system/hades/room.glsl.
//
// Usage: sound_room <room.txt> <room.glsl> <reference picture> [write | show <folder>]
#include "cores/VideoPlayer/HadesSoundRoomGL.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <unistd.h>

using namespace HADES_SOUND;
using namespace HADES_SOUND::ROOM;

namespace
{
int checks = 0, failed = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// ---- the numbers, that the page has too

const std::map<Kind, std::string> KINDS{{Kind::FRONT, "front"}, {Kind::CENTRE, "centre"}, {Kind::BESIDE, "beside"}, {Kind::LOW, "low"},
                                        {Kind::AROUND, "around"}, {Kind::ABOVE, "above"}, {Kind::BASS, "bass"}};
const std::map<Zone, std::string> ZONES{{Zone::FRONT, "front"}, {Zone::SIDES, "sides"}, {Zone::BACK, "back"},
                                       {Zone::ABOVE, "above"}, {Zone::BASS, "bass"}, {Zone::OTHER, "other"}};
const std::vector<AEChannel> EVERY = []
{
  std::vector<AEChannel> all;
  for (const Place& place : PLACES)
    if (all.size() < SPEAKERS)
      all.push_back(place.speaker);
  return all;
}();

std::vector<Standing> StandAll(std::span<const AEChannel> speakers)
{
  std::vector<Standing> all;
  for (const AEChannel speaker : speakers)
    all.push_back(Stand(*SpotOf(speaker, speakers)));
  return all;
}

// (in the order that a track has them)
const std::vector<AEChannel> STEREO{AE_CH_FL, AE_CH_FR};
const std::vector<AEChannel> FIVE_ONE{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR};
const std::vector<AEChannel> SEVEN_ONE_FOUR{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR, AE_CH_TFL, AE_CH_TFR, AE_CH_TBL, AE_CH_TBR};
const std::vector<AEChannel> NINE_ONE_SIX = []
{
  std::vector<AEChannel> all;
  for (const char* id : {"FL", "FR", "FC", "LFE", "BL", "BR", "SL", "SR", "WL", "WR", "TFL", "TFR", "TSL", "TSR", "TBL", "TBR"})
    all.push_back(PlaceOf(id)->speaker);
  return all;
}();
const std::vector<AEChannel> MOST = []
{
  std::vector<AEChannel> all;
  for (const char* id : {"FL", "FR", "FC", "LFE", "BL", "BR", "FLOC", "FROC", "BC", "SL", "SR", "TC", "TFL", "TFC", "TFR", "TBL", "TBC", "TBR", "LFE2", "TSL", "TSR",
                         "BFC", "BFL", "BFR"})
    all.push_back(PlaceOf(id)->speaker);
  return all;
}();

//! The names of some speakers, each letter of them seven wide
std::vector<std::optional<Label>> LabelsOf(std::span<const AEChannel> speakers, int first, double yaw, double pitch, const Point& size,
                                           std::span<const std::optional<Label>> before, std::span<const std::optional<Label>> then = {}, double letter = 7)
{
  std::vector<Point> sizes;
  for (const AEChannel speaker : speakers)
    sizes.push_back({static_cast<double>(std::string_view(SpotOf(speaker, speakers)->name).size()) * letter + 2, 11});
  return Labels(StandAll(speakers), Look(yaw, pitch, size[0] / size[1]), pitch, size, sizes, first, before, then);
}

using Numbers = std::vector<double>;
struct Line
{
  std::string name; // What it is of...
  Numbers in; // ... what it is worked out from...
  Numbers out; // ... and what comes.
};
Numbers Of(const Solid& s)
{
  return {s.at[0], s.at[1], s.at[2], s.round, s.half[0], s.half[1], s.half[2], s.made, s.yaw, s.down, s.who, s.open};
}

std::vector<Line> Lines()
{
  std::vector<Line> lines;
  const Mesh mesh = Box();
  Numbers box{static_cast<double>(mesh.vertices.size()), static_cast<double>(mesh.index.size()), 0, 0};
  for (size_t i = 0; i < mesh.vertices.size(); ++i)
    box[2] += static_cast<double>(mesh.vertices[i]) * static_cast<double>(i % 97 + 1) / 97;
  for (size_t i = 0; i < mesh.index.size(); ++i)
    box[3] += static_cast<double>(mesh.index[i]) * static_cast<double>(i % 89 + 1) / 89;
  lines.push_back({"box", {}, box});

  std::vector<Standing> speakers;
  for (const AEChannel speaker : EVERY)
  {
    const Spot spot = *SpotOf(speaker, EVERY);
    speakers.push_back(Stand(spot));
    lines.push_back({"speaker:" + KINDS.at(spot.kind), {spot.x, spot.y}, {}});
    const Vec3 light = LightOf(speakers.back()), look = Looks(speakers.back());
    for (const Vec3& one : {speakers.back().at, light, look})
      lines.back().out.insert(lines.back().out.end(), one.begin(), one.end());
  }
  for (const Solid& solid : Solids(speakers))
    lines.push_back({"solid", {}, Of(solid)});
  for (const Thing& thing : Things(speakers))
    lines.push_back({"thing", {}, {thing.on[0], thing.on[1], thing.on[2], thing.on[3], thing.yaw, thing.foot, thing.top, thing.who}});
  for (const auto& [yaw, pitch, wide] : {std::array{0.0, 0.42, 1.27}, std::array{-0.42, 0.60, 1.2}, std::array{2.4, 0.3, 2.0},
                                         std::array{0.0, 1.5, 1.0}, std::array{-1.2, 0.8, 0.8}})
  {
    const Camera camera = Look(yaw, pitch, wide);
    lines.push_back({"camera", {yaw, pitch, wide}, {camera.eye.begin(), camera.eye.end()}});
    lines.back().out.insert(lines.back().out.end(), camera.see.begin(), camera.see.end());
    for (const double up : {0.0, 0.86})
    {
      const auto seen = camera.Seen({0.62, -0.8, up});
      lines.back().out.insert(lines.back().out.end(), seen.begin(), seen.end());
    }
    for (const Solid& wall : Walls(camera.eye))
    {
      lines.push_back({"wall", {yaw, pitch, wide}, Of(wall)});
      lines.back().out.erase(lines.back().out.begin() + 8, lines.back().out.begin() + 11);
    }
  }
  // where the names are written: which one comes first, from where it is seen, how large, and by how much it has turned
  for (const auto& [set, first, seen] : std::initializer_list<std::tuple<std::vector<AEChannel>, int, std::array<double, 5>>>{
           {STEREO, -1, {-0.12, 0.86, 548, 442, 0}},
           {FIVE_ONE, 2, {-0.12, 0.86, 260, 200, 0}},
           {FIVE_ONE, -1, {0.9, 0.5, 620, 264, 0.05}},
           {SEVEN_ONE_FOUR, -1, {-0.12, 0.86, 548, 442, 0.3}},
           {SEVEN_ONE_FOUR, 8, {0, 1.52, 358, 309, 0}},
           {NINE_ONE_SIX, -1, {-0.12, 0.86, 620, 264, 0}},
           {NINE_ONE_SIX, 4, {-0.12, 0.86, 760, 376, 0.04}},
           {NINE_ONE_SIX, 12, {0, 1.52, 288, 248, 0}},
           {MOST, 0, {-0.12, 0.86, 760, 376, 0}},
           {MOST, -1, {2.4, 0.7, 548, 442, 0.02}}})
  {
    const auto& [yaw, pitch, wide, tall, turn] = seen;
    std::string names;
    for (const AEChannel speaker : set)
      names += (names.empty() ? "" : ",") + std::string(PlaceOf(speaker)->id);
    std::vector<std::optional<Label>> labels, then;
    if (turn != 0)
    {
      labels = LabelsOf(set, first, yaw, pitch, {wide, tall}, {});
      then = LabelsOf(set, first, yaw + 2 * turn, pitch, {wide, tall}, {});
    }
    labels = LabelsOf(set, first, yaw + turn, pitch, {wide, tall}, labels, then);
    lines.push_back({"written:" + names, {static_cast<double>(first), yaw, pitch, wide, tall, turn}, {}});
    for (const auto& one : labels)
      lines.back().out.insert(lines.back().out.end(), {one ? one->id : -1.0, one ? one->at[0] : 0, one ? one->at[1] : 0});
  }

  // two speakers for a second and a half, with a gap: one that starts and stops, and one that gets louder
  std::vector<Moment> past;
  lines.push_back({"columns", {}, {}});
  for (int i = 0; i < 30; ++i)
  {
    if (i > 11 && i < 19)
      continue;
    Moment moment{0.05 * i, {}};
    moment.level.fill(AE::SOUND::SILENT_DB);
    moment.level[0] = i % 10 < 4 ? -12.0f : -90.0f;
    moment.level[1] = -60.0f + 2.0f * static_cast<float>(i);
    past.push_back(moment);
    lines.back().in.insert(lines.back().in.end(), {moment.at, moment.level[0], moment.level[1]});
  }
  std::vector<uint8_t> columns(PAST * 3);
  Columns(past, 1.52, std::array{1, -1, 0}, columns);
  lines.back().out.assign(columns.begin(), columns.end());

  std::vector<float> levels;
  for (size_t i = 0; i < speakers.size(); ++i)
    levels.push_back(i % 5 == 0 ? -14.0f - static_cast<float>(i) : i % 5 == 1 ? -80.0f : -30.0f);
  const auto from = Towards(speakers, levels);
  lines.push_back({"from", {levels.begin(), levels.end()}, {from[0], from[1]}});

  // the light of a look: ours, a cold one, a rose one, a dark one and none
  for (const uint32_t color : {LIGHT, 0xC8DCFFu, 0xFFB7C5u, 0x7A5C2Eu, 0x000000u})
  {
    const Vec3 worn = WornLight(color);
    lines.push_back({"worn", {static_cast<double>(color >> 16), static_cast<double>(color >> 8 & 255), static_cast<double>(color & 255)}, {worn.begin(), worn.end()}});
  }

  // a picture of 6x3
  std::vector<uint8_t> film;
  for (int i = 0; i < 6 * 3 * 4; ++i)
    film.push_back(static_cast<uint8_t>(i * 37 % 256));
  lines.push_back({"glow", {film.begin(), film.end()}, {}});
  for (const Vec3& part : Glow(film, 6, 3, 4))
    lines.back().out.insert(lines.back().out.end(), part.begin(), part.end());

  // where each one is, its short name and its part of the room: all that there are, in the order that somebody reads them;
  // two pairs behind the front ones, and one, whichever of its names it has
  std::vector<AEChannel> all;
  for (const Place& place : PLACES)
    all.push_back(place.speaker);
  int set = 0;
  for (const std::vector<AEChannel>& some : {all, std::vector{AE_CH_FL, AE_CH_FR, AE_CH_SL, AE_CH_SR, AE_CH_BL, AE_CH_BR},
                                             std::vector{AE_CH_FL, AE_CH_FR, AE_CH_BL, AE_CH_BR}, std::vector{AE_CH_FL, AE_CH_FR, AE_CH_SL, AE_CH_SR}})
  {
    ++set;
    for (const AEChannel speaker : some)
    {
      const Spot spot = *SpotOf(speaker, some);
      lines.push_back({"spot:" + std::to_string(set) + ":" + PlaceOf(speaker)->id + ":" + spot.name + ":" + KINDS.at(spot.kind) + ":" + ZONES.at(spot.zone),
                       {}, {spot.x, spot.y}});
    }
  }
  return lines;
}

std::string Written(const Numbers& numbers)
{
  std::string all;
  for (const double number : numbers)
  {
    char text[32];
    std::snprintf(text, sizeof(text), " %.6g", std::abs(number) < 5e-7 ? 0.0 : number);
    all += text;
  }
  return all;
}

void TestNumbers(const std::string& path, bool write)
{
  const std::vector<Line> lines = Lines();
  if (write)
  {
    std::ofstream file(path, std::ios::binary);
    for (const Line& line : lines)
      file << line.name << Written(line.in) << " =" << Written(line.out) << "\n";
    return;
  }
  std::ifstream file(path);
  size_t count = 0, wrong = 0;
  for (std::string text; std::getline(file, text); ++count)
  {
    std::istringstream words(text.substr(text.find('=') + 1));
    const Numbers told{std::istream_iterator<double>(words), {}};
    if (count >= lines.size())
      break;
    const Line& line = lines[count];
    bool same = text.starts_with(line.name + (line.in.empty() ? " =" : " ")) && told.size() == line.out.size();
    for (size_t i = 0; same && i < told.size(); ++i)
      same = std::abs(told[i] - line.out[i]) <= 2e-4 * std::max(1.0, std::abs(told[i]));
    wrong += !same;
    if (!same && wrong < 4)
      std::printf("not the same as room.txt: %s%s =%s\n", line.name.c_str(), Written(line.in).c_str(), Written(line.out).c_str());
  }
  Check(count == lines.size() && wrong == 0,
        "the numbers of room.txt, which the page has: " + std::to_string(count) + " of " + std::to_string(lines.size()) + ", " +
            std::to_string(wrong) + " wrong");
}

void TestPlaces()
{
  // whatever is in it stands inside of it, and nothing is in another thing
  const std::vector<Standing> all = StandAll(EVERY);
  for (size_t i = 0; i < all.size(); ++i)
  {
    const Standing& s = all[i];
    const float c = std::abs(std::cos(s.yaw)), t = std::abs(std::sin(s.yaw));
    const float wide = c * s.half[0] + t * s.half[1], deep = t * s.half[0] + c * s.half[1];
    Check(std::abs(s.at[0]) + wide < HALF[0] && std::abs(s.at[1]) + deep < HALF[1] && s.at[2] - s.half[2] >= -1e-4f &&
              s.at[2] + s.half[2] <= TALL,
          "a speaker is inside of the room: " + std::to_string(i));
    for (size_t j = i + 1; j < all.size(); ++j)
      Check(std::hypot(s.at[0] - all[j].at[0], s.at[1] - all[j].at[1]) > 0.09f || std::abs(s.at[2] - all[j].at[2]) > s.half[2] + all[j].half[2],
            "two speakers are not one in the other: " + std::to_string(i) + " and " + std::to_string(j));
    const Vec3 look = Looks(s);
    if (s.made != ABOVE)
      Check(look[0] * (EARS[0] - s.at[0]) + look[1] * (EARS[1] - s.at[1]) > 0, "it looks to who listens: " + std::to_string(i));
  }
  // the whole room is in the picture, from everywhere, and it fills it
  for (const double wide : {0.7, 1.27, 2.2})
    for (double yaw = -3.1; yaw < 3.1; yaw += 0.31)
      for (const double pitch : {0.15, 0.45, 0.9, 1.5})
      {
        const Camera camera = Look(yaw, pitch, wide);
        double low = 1, high = 0, left = 1, right = 0;
        for (int k = 0; k < 8; ++k)
        {
          const auto [x, y] = camera.Seen({(k & 1 ? 1.0f : -1.0f) * HALF[0], (k & 2 ? 1.0f : -1.0f) * HALF[1], k & 4 ? 0.7f * TALL : 0});
          left = std::min(left, x), right = std::max(right, x), low = std::min(low, y), high = std::max(high, y);
        }
        Check(left > 0 && low > 0 && right < 1 && high < 1 && std::max(right - left, high - low) > 0.96f &&
                  std::abs(left + right - 1) < 0.02f && std::abs(low + high - 1) < 0.02f,
              "the whole room is seen, as large as it can be and in the middle: " + std::to_string(yaw) + " " + std::to_string(pitch) + " " + std::to_string(wide));
      }
}

//! The names: each beside its own speaker, and over nothing at all, as large as each room of the TV has them
void TestNames()
{
  struct Drawn
  {
    const char* what;
    Point size; // of the control, and how large its letters are for one of eleven
    double letter;
  };
  size_t rooms = 0, names = 0, over = 0, away = 0;
  std::array<size_t, 2> all{}, without{}; // of the rooms that somebody has, and of the one with every speaker that there is
  double longest = 0;
  std::string first;
  for (const auto& [what, size, letter] : {Drawn{"the panel", {548, 442}, 1.79}, Drawn{"the analyser, small", {620, 264}, 1.63}, Drawn{"the analyser", {760, 376}, 1.71}})
    for (const auto* set : {&STEREO, &FIVE_ONE, &SEVEN_ONE_FOUR, &NINE_ONE_SIX, &MOST})
      for (const auto& [yaw, pitch] : {std::pair{-0.12, 0.86}, std::pair{-0.56, 0.86}, std::pair{0.55, 0.5}, std::pair{-0.12, 0.2}, std::pair{2.4, 0.86}, std::pair{0.0, 1.52}})
        for (int chosen = -1; chosen < static_cast<int>(set->size()); chosen += 3, ++rooms)
        {
          const Point in{size[0] / letter, size[1] / letter};
          const auto begun = std::chrono::steady_clock::now();
          const auto labels = LabelsOf(*set, chosen, yaw, pitch, in, {});
          longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count());
          const std::vector<Standing> standing = StandAll(*set);
          const Camera camera = Look(yaw, pitch, in[0] / in[1]);
          std::vector<std::pair<int, Shape>> bodies;
          for (const Solid& one : Solids(standing))
            if (const auto made = static_cast<Made>(static_cast<int>(one.made)); made != STEM)
              bodies.emplace_back(made == SPEAKER || made == SUB || made == ABOVE ? static_cast<int>(one.who) : -1, Outline(camera, in, one));
          all[set == &MOST] += labels.size();
          for (size_t i = 0; i < labels.size(); ++i, ++names)
          {
            const auto wide = [&](size_t j) { return static_cast<double>(std::string_view(SpotOf((*set)[j], *set)->name).size()) * 7 + 2; };
            if (!labels[i])
            {
              ++without[set == &MOST];
              continue;
            }
            const Point at = labels[i]->at;
            bool bad = at[0] < wide(i) / 2 || at[0] > in[0] - wide(i) / 2 || at[1] < 5.5 || at[1] > in[1] - 5.5;
            double own = 1e9, other = 1e9;
            for (const auto& [who, shape] : bodies)
            {
              const double far = Between(shape, at, {wide(i), 11});
              bad |= far < 0;
              (who == static_cast<int>(i) ? own : other) = std::min(who == static_cast<int>(i) ? own : other, who < 0 ? 1e9 : far);
            }
            away += !labels[i]->far && own > other + 2;
            for (size_t j = 0; j < i; ++j)
              bad |= labels[j] && std::abs(at[0] - labels[j]->at[0]) < (wide(i) + wide(j)) / 2 && std::abs(at[1] - labels[j]->at[1]) < 11;
            // (and what leads from it to its speaker is over no other name)
            const auto body = std::ranges::find(bodies, static_cast<int>(i), [](const auto& one) { return one.first; });
            for (size_t j = 0; labels[i]->far && j < labels.size(); ++j)
              for (int part = 1; labels[j] && j != i && part < 20; ++part)
              {
                std::array<double, 2> on;
                for (size_t k = 0; k < 2; ++k)
                  on[k] = at[k] + ((body->second.from[k] + body->second.to[k]) / 2 - at[k]) * part / 20 - labels[j]->at[k];
                bad |= std::abs(on[0]) < wide(j) / 2 && std::abs(on[1]) < 5.5;
              }
            over += bad;
            if (bad && first.empty())
              first = std::string(what) + " " + PlaceOf((*set)[i])->id;
          }
        }
  std::printf("%zu rooms, %zu names, %zu and %zu of them without a place, %.2f ms at most\n", rooms, names, without[0], without[1], longest);
  Check(over == 0, "a name is over nothing: " + std::to_string(over) + " are, " + first);
  Check(away * 60 < names, "... and nearer to its speaker than to any other: " + std::to_string(away) + " of " + std::to_string(names));
  Check(without[0] * 50 < all[0] && without[1] * 5 < all[1],
        "... and there is a place for nearly all of them: " + std::to_string(without[0]) + " of " + std::to_string(all[0]) + ", " + std::to_string(without[1]) + " of " + std::to_string(all[1]));

  // a room that turns: with what there was and what there will be, a name goes to another side less often, and at the end
  // it is where it goes
  const auto last = LabelsOf(SEVEN_ONE_FOUR, -1, -0.12, 0.86, {306, 247}, {});
  const auto changes = [&](bool holds, bool knows)
  {
    size_t all = 0;
    std::vector<std::optional<Label>> before;
    for (double yaw = -0.56; yaw < -0.12; yaw += 0.01)
    {
      const auto now = LabelsOf(SEVEN_ONE_FOUR, -1, yaw, 0.86, {306, 247}, holds ? before : std::vector<std::optional<Label>>{},
                                knows ? last : std::vector<std::optional<Label>>{});
      for (size_t i = 0; i < before.size(); ++i)
        all += before[i].has_value() != now[i].has_value() || (before[i] && before[i]->id != now[i]->id);
      before = now;
    }
    size_t late = 0;
    for (size_t i = 0; i < before.size(); ++i)
      late += before[i].has_value() != last[i].has_value() || (before[i] && before[i]->id != last[i]->id);
    return std::array{all, late};
  };
  const auto free = changes(false, false), holds = changes(true, false), knows = changes(true, true);
  Check(holds[0] * 2 < free[0], "a name stays where it is while it can: " + std::to_string(holds[0]) + " changes, and " + std::to_string(free[0]));
  Check(knows[0] * 2 < free[0] && knows[1] <= 2 && knows[1] < holds[1],
        "... and one that turns by itself has them where they go: " + std::to_string(knows[1]) + " at the end, and " + std::to_string(holds[1]));

  Check(Between(Around({{0, 0}, {10, 0}, {0, 10}, {2, 2}}), {20, 5}, {4, 4}) == 8 && Between(Around({{0, 0}, {10, 0}, {0, 10}}), {8, 8}, {2, 2}) > 2 &&
            Between(Around({{0, 0}, {10, 0}, {0, 10}}), {3, 3}, {2, 2}) < 0,
        "how far a shape is from a rectangle");
}

void TestHeard()
{
  std::vector<uint8_t> out(PAST * SPEAKERS, 7);
  Columns({}, 5, std::array{0, 1}, out);
  Check(std::ranges::all_of(out, [](uint8_t v) { return v == 0; }), "nothing heard, nothing lit");
  std::vector<Moment> past(1);
  past[0].at = 10;
  past[0].level.fill(AE::SOUND::SILENT_DB);
  past[0].level[1] = 0;
  Columns(past, 10.0, std::array{-1, 1}, out);
  Check(out[0] == 0 && out[PAST] == 0 && out[PAST + 5] == 0, "what is before the first reading is not known");
  Columns(past, 10.02, std::array{-1, 1}, out);
  Check(out[PAST] > 245 && out[PAST + 1] == 0, "... and what is after it, is: " + std::to_string(out[PAST]));
  Columns(past, 10.8, std::array{-1, 1}, out);
  Check(out[PAST] > 85 && out[PAST] < 115 && out[PAST + 20] > out[PAST], "a light goes out by itself: " + std::to_string(out[PAST]));

  const std::vector<Standing> two{Stand(*SpotOf(AE_CH_FL, EVERY)), Stand(*SpotOf(AE_CH_FR, EVERY))};
  const auto from = [&](float l, float r) { return Towards(two, std::array{l, r}); };
  Check(from(-200, -200) == std::array{0.0f, 0.0f}, "silence comes from nowhere");
  Check(from(-20, -90)[0] < -0.4f && from(-90, -20)[0] > 0.4f && std::abs(from(-20, -20)[0]) < 1e-3f && from(-20, -20)[1] > 0.5f,
        "it comes from where it is loud");

  // the objects of a track (the walls of its room are 0 and 1): one that is where a speaker is, in its place
  const std::array<std::tuple<const char*, float, float, float>, 15> AT{
      {{"FL", 0, 0, 0}, {"FR", 1, 0, 0}, {"FC", 0.5f, 0, 0}, {"WL", 0, 0.16129f, 0}, {"WR", 1, 0.16129f, 0}, {"SL", 0, 0.5f, 0}, {"SR", 1, 0.5f, 0},
       {"BL", 0, 1, 0}, {"BR", 1, 1, 0}, {"TFL", 0, 0, 1}, {"TFR", 1, 0, 1}, {"TSL", 0, 0.5f, 1}, {"TSR", 1, 0.5f, 1}, {"TBL", 0, 1, 1}, {"TBR", 1, 1, 1}}};
  for (const auto& [speaker, x, y, z] : AT)
  {
    const Vec3 at = Stand(*SpotOf(PlaceOf(speaker)->speaker, NINE_ONE_SIX)).at, is = WhereOf(x, y, z);
    // (the three of the front stand lower than the ears, where the sound of a track is)
    Check(std::hypot(at[0] - is[0], at[1] - is[1]) < 0.01f && std::abs((speaker[0] == 'F' ? 0.46f : at[2]) - is[2]) < 0.01f,
          "an object where the speaker " + std::string(speaker) + " is: " + std::to_string(is[0]) + " " + std::to_string(is[1]) +
              " " + std::to_string(is[2]) + ", and it is at " + std::to_string(at[0]) + " " + std::to_string(at[1]) + " " + std::to_string(at[2]));
  }
  float step = 0;
  bool inside = true;
  for (int i = 0; i <= 62; ++i)
    for (int j = 0; j <= 62; ++j)
      for (int k = -15; k <= 15; ++k)
      {
        const float x = static_cast<float>(i) / 62, y = static_cast<float>(j) / 62, z = static_cast<float>(k) / 15;
        const Vec3 at = WhereOf(x, y, z);
        inside = inside && std::abs(at[0]) < HALF[0] && std::abs(at[1]) < HALF[1] && at[2] > 0.04f && at[2] < TALL;
        for (const Vec3& next : {WhereOf(x + 1.0f / 62, y, z), WhereOf(x, y + 1.0f / 62, z)})
          step = std::max(step, std::hypot(at[0] - next[0], at[1] - next[1], at[2] - next[2]));
      }
  Check(inside, "an object is never through a wall of the room");
  Check(step < 0.06f, "... nor does it jump: " + std::to_string(step));
  Check(WhereOf(0.5f, 0.5f, -1)[2] < 0.1f && WhereOf(0.5f, 0.5f, 0)[2] > 0.4f, "what is under the ears is near the floor");

  std::vector<uint8_t> film(30 * 6 * 3);
  for (size_t i = 0; i < film.size(); i += 3)
    film[i + ((i / 3) % 30 < 10 ? 0 : (i / 3) % 30 < 20 ? 1 : 2)] = 255;
  const auto glow = Glow(film, 30, 6, 3);
  Check(glow[0] == Vec3{1, 0, 0} && glow[1] == Vec3{0, 1, 0} && glow[2] == Vec3{0, 0, 1}, "the light of each part of the picture");
  Check(Glow(film, 60, 6, 3)[0] == Vec3{0, 0, 0}, "... and none of one that is not whole");
  std::ranges::fill(film, uint8_t{128});
  Check(std::abs(Glow(film, 30, 6, 3)[1][1] - 0.2195f) < 1e-3f, "... which is light, and not the numbers of a picture");
}

void TestScreenLit()
{
  ScreenLit screen;
  Check(!screen.GoesOut(100.0, false), "a screen that never had anything does not go out");
  for (double t = 100.0; t < 110.0; t += 0.5)
    screen.Came(t);
  Check(!screen.GoesOut(112.0, false), "a picture late now and then leaves it lit");
  Check(screen.GoesOut(112.6, false), "with no more pictures of a film that goes on, it goes out");
  Check(!screen.GoesOut(113.0, false) && !screen.GoesOut(200.0, false), "... once");
  screen.Came(201.0);
  Check(!screen.GoesOut(203.0, false) && !screen.GoesOut(900.0, true), "that of a film that is paused stays");
  Check(!screen.GoesOut(902.0, false) && screen.GoesOut(903.5, false), "... and its time begins when it goes on");
}

void TestPace()
{
  const auto count = [](Pace& pace, double from, double to, double hz)
  {
    int drawn = 0;
    for (double t = from; t < to; t += 1 / hz)
      if (pace.Due(t))
        pace.Drawn(t), ++drawn;
    return drawn;
  };
  Pace pace;
  pace.Look(0, 14, 41.7, 2, 0);
  Check(pace.Now() == Pace::Step::FULL, "where there is time for it, it moves");
  for (const double hz : {60.0, 59.94, 120.0, 50.0, 24.0})
  {
    pace.Restart();
    const int drawn = count(pace, 0, 10, hz);
    Check(drawn <= 302 && drawn >= (hz < 30 ? 238 : hz == 50 ? 245 : 295), "thirty times a second at most: " + std::to_string(drawn));
  }
  pace.Look(20, 37, 41.7, 2, 0);
  Check(pace.Now() == Pace::Step::STILL && count(pace, 20, 30, 60) <= 11, "where the film leaves no time, it does not");
  pace.Look(31, 35.7, 41.7, 1.8, 0);
  Check(pace.Now() == Pace::Step::STILL, "... nor by a hair, which would be now and then");
  pace.Look(32, 14, 41.7, 2, 0);
  Check(pace.Now() == Pace::Step::FULL, "... and it does again when there is");
  pace.Look(33, -1, 41.7, 2, 0);
  Check(pace.Now() == Pace::Step::FULL, "not known, it moves");
  pace.Drawn(39.9);
  pace.Look(40, 14, 41.7, 2, 1);
  Check(pace.Now() == Pace::Step::FULL, "one lost picture says nothing");
  pace.Drawn(41.9);
  pace.Look(42, 14, 41.7, 2, 2);
  Check(pace.Now() == Pace::Step::SLOW, "two of them: slower");
  Check(count(pace, 43, 53, 60) <= 101, "ten times a second");
  pace.Look(53, 14, 41.7, 2, 3);
  pace.Drawn(53.9);
  pace.Look(54, 14, 41.7, 2, 4);
  Check(pace.Now() == Pace::Step::STILL, "... and still losing them, only what is asked");
  pace.Look(60, 14, 41.7, 2, 9);
  Check(pace.Now() == Pace::Step::STILL, "with nothing drawn, they are not of the room");
  pace.Look(175, 14, 41.7, 2, 9);
  Check(pace.Now() == Pace::Step::SLOW, "after a while it tries again");
}

// ---- the pictures

struct Picture
{
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;
  // over a dark card, as the panel shows it
  Vec3 At(float x, float y) const
  {
    const auto px = static_cast<size_t>(std::clamp(static_cast<int>(x * static_cast<float>(width)), 0, width - 1));
    const auto py = static_cast<size_t>(std::clamp(static_cast<int>(y * static_cast<float>(height)), 0, height - 1));
    const uint8_t* p = &rgba[(py * static_cast<size_t>(width) + px) * 4];
    const float a = static_cast<float>(p[3]) / 255;
    return {static_cast<float>(p[0]) * a + 33 * (1 - a), static_cast<float>(p[1]) * a + 35 * (1 - a), static_cast<float>(p[2]) * a + 40 * (1 - a)};
  }
  float Alpha(float x, float y) const
  {
    const auto px = static_cast<size_t>(x * static_cast<float>(width)), py = static_cast<size_t>(y * static_cast<float>(height));
    return static_cast<float>(rgba[(py * static_cast<size_t>(width) + px) * 4 + 3]) / 255;
  }
  // The mean of a square around there
  Vec3 Around(Point where, float half = 0.02f) const
  {
    const std::array at{static_cast<float>(where[0]), static_cast<float>(where[1])};
    Vec3 sum{};
    for (int j = -3; j <= 3; ++j)
      for (int i = -3; i <= 3; ++i)
        for (size_t c = 0; c < 3; ++c)
          sum[c] += At(at[0] + half * static_cast<float>(i) / 3, at[1] + half * static_cast<float>(j) / 3)[c] / 49;
    return sum;
  }
  float Light(Point at, float half = 0.02f) const
  {
    const Vec3 all = Around(at, half);
    return (all[0] + all[1] + all[2]) / 3;
  }
};

Picture Read(const Image& image)
{
  Picture picture{image.Width(), image.Height(), std::vector<uint8_t>(static_cast<size_t>(image.Width() * image.Height()) * 4)};
  GLuint into = 0;
  glGenFramebuffers(1, &into);
  glBindFramebuffer(GL_FRAMEBUFFER, into);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, image.Texture(), 0);
  glReadPixels(0, 0, image.Width(), image.Height(), GL_RGBA, GL_UNSIGNED_BYTE, picture.rgba.data());
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &into);
  return picture;
}

void Write(const Picture& picture, const std::string& path)
{
  std::ofstream file(path, std::ios::binary);
  file << "P6\n" << picture.width << " " << picture.height << "\n255\n";
  for (int y = 0; y < picture.height; ++y)
    for (int x = 0; x < picture.width; ++x)
      for (const float c : picture.At((static_cast<float>(x) + 0.5f) / static_cast<float>(picture.width),
                                      (static_cast<float>(y) + 0.5f) / static_cast<float>(picture.height)))
        file.put(static_cast<char>(static_cast<uint8_t>(std::lround(c))));
}

constexpr int W = 560, H = 440;
const std::vector<AEChannel> SEVEN_FOUR{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR, AE_CH_TFL, AE_CH_TFR, AE_CH_TBL, AE_CH_TBR};

struct Scene
{
  std::vector<AEChannel> speakers = SEVEN_FOUR;
  std::vector<Known> known;
  std::vector<uint8_t> heard = std::vector<uint8_t>(PAST * SPEAKERS);
  std::array<Vec3, 3> glow{};
  double yaw = 0, pitch = 0.52;
  int chosen = -1;
  std::array<float, 2> from{};
  float fade = 1;
  Vec3 worn{1, 1, 1};
  float lamp = 0;
  int width = W, height = H;

  // Each speaker as loud as this, 0 to 1, and before now too
  Scene& Loud(std::initializer_list<float> levels, size_t first = 0, size_t last = PAST)
  {
    size_t s = 0;
    for (const float level : levels)
      std::fill(heard.begin() + static_cast<ptrdiff_t>(PAST * s + first), heard.begin() + static_cast<ptrdiff_t>(PAST * s + last), static_cast<uint8_t>(level * 255)), ++s;
    return *this;
  }
  Camera Seen() const { return Look(yaw, pitch, static_cast<double>(width) / height); }
  Point Where(size_t s, float up = 0) const
  {
    const Vec3 at = Stand(*SpotOf(speakers[s], speakers)).at;
    return Seen().Seen({at[0], at[1], at[2] + up});
  }
  Picture Draw(Drawing& drawing, Image& image) const
  {
    drawing.Furnish(StandAll(speakers), known);
    const View view{Seen(), heard, glow, chosen, 1, from, 0, fade, worn, lamp};
    if (!drawing.Draw(image, width, height, view))
      return {};
    return Read(image);
  }
};

void TestPictures(const std::string& shader, const std::string& reference, const std::string& mode, const std::string& folder)
{
  Drawing drawing;
  Image image;
  Check(drawing.Look() == Drawing::State::NOTHING, "nothing is made before it is asked for");
  drawing.Make(shader);
  for (int i = 0; i < 2000 && drawing.Look() == Drawing::State::MAKING; ++i)
    usleep(5000);
  Check(drawing.Look() == Drawing::State::READY, "the programs are made: " + drawing.Why());
  if (drawing.Look() != Drawing::State::READY)
    return;

  // GL as it was
  GLuint texture = 0, buffer = 0, vao = 0;
  glGenTextures(1, &texture);
  glGenBuffers(1, &buffer);
  glGenVertexArrays(1, &vao);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, texture);
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, buffer);
  glEnable(GL_SCISSOR_TEST);
  glScissor(3, 4, 5, 6);
  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
  glViewport(1, 2, 13, 14);
  glFrontFace(GL_CW);
  glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
  glClearColor(0.5f, 0.25f, 0.5f, 0.25f);
  const auto state = []
  {
    std::string all;
    for (const GLenum which : {GL_ACTIVE_TEXTURE, GL_TEXTURE_BINDING_2D, GL_TEXTURE_BINDING_2D_ARRAY, GL_VERTEX_ARRAY_BINDING, GL_ARRAY_BUFFER_BINDING, GL_SCISSOR_TEST, GL_BLEND, GL_BLEND_SRC_RGB,
                               GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_VIEWPORT, GL_FRONT_FACE, GL_COLOR_WRITEMASK, GL_COLOR_CLEAR_VALUE, GL_CURRENT_PROGRAM,
                               GL_READ_FRAMEBUFFER_BINDING, GL_DRAW_FRAMEBUFFER_BINDING, GL_RENDERBUFFER_BINDING, GL_DEPTH_TEST, GL_CULL_FACE, GL_DEPTH_WRITEMASK, GL_UNPACK_ALIGNMENT})
    {
      GLint v[4]{};
      glGetIntegerv(which, v);
      all += std::to_string(v[0]) + "," + std::to_string(v[1]) + "," + std::to_string(v[2]) + "," + std::to_string(v[3]) + " ";
    }
    return all;
  };
  glUseProgram(0);
  const std::string before = state();
  const std::vector<uint8_t> film = []
  {
    std::vector<uint8_t> pixels(96 * 54 * 4, 255);
    for (size_t i = 0; i < pixels.size(); i += 4)
      pixels[i] = pixels[i + 1] = pixels[i + 2] = 20, pixels[i + ((i / 4) % 96 < 48 ? 0 : 2)] = 230;
    return pixels;
  }();
  drawing.Film(film, 96, 54, 4);
  Scene quiet;
  const View view{quiet.Seen(), quiet.heard, {}, -1, 1, {}, 0, 1, {1, 1, 1}};
  Check(!drawing.Draw(image, W, H, view), "without furniture there is no room");
  drawing.Furnish(StandAll(quiet.speakers), {});
  Check(drawing.Draw(image, W, H, view), "it is drawn");
  Check(state() == before, "GL is as it was\n  " + before + "\n  " + state());
  glDisable(GL_SCISSOR_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glBindVertexArray(0);
  Check(glGetError() == GL_NO_ERROR, "GL has nothing to say");

  const auto show = [&](const char* name, const Picture& picture)
  {
    if (mode == "show")
      Write(picture, folder + "/" + name + ".ppm");
  };

  const Picture silent = quiet.Draw(drawing, image);
  show("silent", silent);
  Check(silent.Alpha(0.004f, 0.996f) == 0 && silent.Alpha(0.996f, 0.996f) == 0 && silent.Alpha(0.5f, 0.6f) > 0.6f, "around the room there is nothing");
  // the screen is at the front, which is up in the picture, and it is not the other way round
  const Camera camera = quiet.Seen();
  const Vec3 left = silent.Around(camera.Seen({-0.25f, 0.97f, 0.49f})), right = silent.Around(camera.Seen({0.25f, 0.97f, 0.49f}));
  Check(left[0] > left[2] + 60 && right[2] > right[0] + 60, "what plays is on the screen, the right way round: " + std::to_string(left[0]) + " " + std::to_string(right[2]));
  Check(camera.Seen({0, 0.97f, 0.49f})[1] < 0.4f, "... which is behind");
  // (its upper half: one of those above is before the other)
  const Point front = quiet.Where(0, 0.13f);
  const float dark = silent.Light(front);
  Check(dark > 14 && dark < 90, "silent, a speaker is still seen: " + std::to_string(dark));

  // the front left alone
  const Picture one = Scene().Loud({0.95f}).Draw(drawing, image);
  show("left", one);
  Check(one.Light(front) > dark + 40, "the one that sounds is lit: " + std::to_string(one.Light(front)));
  const Point nearLeft = camera.Seen({-0.50f, 0.55f, 0}), nearRight = camera.Seen({0.50f, 0.55f, 0}), further = camera.Seen({0.02f, 0.32f, 0});
  Check(one.Light(nearLeft) > silent.Light(nearLeft) + 25, "... and so is the floor before it");
  Check(one.Light(nearLeft) > one.Light(nearRight) + 15, "... more than at the other side");
  Check(std::abs(one.Light(quiet.Where(1)) - silent.Light(quiet.Where(1))) < 12, "... and the other speakers are not");
  // in a cold look its light is cold, and there is as much of it; what has none is as it was
  Scene cold;
  cold.worn = WornLight(0xC8DCFF);
  const Picture chill = cold.Loud({0.95f}).Draw(drawing, image);
  show("cold", chill);
  const Vec3 warmer = one.Around(nearLeft), colder = chill.Around(nearLeft);
  Check(warmer[0] > warmer[2] + 10 && colder[2] > colder[0] + 4, "in a cold look the light is cold: " + std::to_string(warmer[0] - warmer[2]) + " " + std::to_string(colder[2] - colder[0]));
  Check(std::abs(chill.Light(nearLeft) - one.Light(nearLeft)) < 0.2f * one.Light(nearLeft), "... and as much of it: " + std::to_string(one.Light(nearLeft)) + " " + std::to_string(chill.Light(nearLeft)));
  cold.heard.assign(cold.heard.size(), 0);
  Check(cold.Draw(drawing, image).rgba == silent.rgba, "... but not where nothing sounds");
  // it goes across the room as sound does
  const Picture start = Scene().Loud({0.95f}, 0, 12).Draw(drawing, image);
  show("start", start);
  Check(start.Light(nearLeft) > silent.Light(nearLeft) + 25 && start.Light(further) < silent.Light(further) + 1.5f, "what has just sounded has not got further yet: " + std::to_string(start.Light(further) - silent.Light(further)));
  Check(one.Light(further) > silent.Light(further) + 6, "... and what sounded before has: " + std::to_string(one.Light(further) - silent.Light(further)));
  // and stops where something stands in the way: the sofa keeps the front from the floor behind it
  Scene centre;
  centre.speakers = {AE_CH_FC};
  const Point behind = camera.Seen({0, -0.42f, 0}), beside = camera.Seen({0.62f, -0.42f, 0});
  const Picture none = centre.Draw(drawing, image), shade = centre.Loud({1}).Draw(drawing, image);
  Check(shade.Light(beside, 0.01f) - none.Light(beside, 0.01f) > 1.5f * (shade.Light(behind, 0.01f) - none.Light(behind, 0.01f)),
        "the sofa gives a shadow: " + std::to_string(shade.Light(beside, 0.01f) - none.Light(beside, 0.01f)) + " and " + std::to_string(shade.Light(behind, 0.01f) - none.Light(behind, 0.01f)));

  // only the receiver knows: no light of sound, whatever the numbers say
  Scene known;
  known.known = {Known::RECEIVER, Known::DECLARED};
  const Picture receiver = known.Loud({1, 1}).Draw(drawing, image);
  show("receiver", receiver);
  Check(receiver.Light(nearLeft) < silent.Light(nearLeft) + 3, "one that only the receiver knows gives no light");
  Check(receiver.Light(known.Where(0)) > silent.Light(known.Where(0)) + 2, "... but it is not like one that is silent");
  // (what is behind it is seen through it)
  Check(std::abs(receiver.Light(known.Where(1)) - silent.Light(known.Where(1))) > 2, "one that is only declared is hardly there");

  // a video without sound: nobody stands in it, and it is the same room, with the film on its screen
  Scene nobody;
  nobody.speakers.clear();
  const Picture empty = nobody.Draw(drawing, image);
  show("nobody", empty);
  const Vec3 there = empty.Around(camera.Seen({-0.25f, 0.97f, 0.49f}));
  Check(empty.Light(front) < silent.Light(front) - 6 && there[0] > there[2] + 60, "without speakers the room is empty and its screen is not: " + std::to_string(empty.Light(front)));
  Check(empty.Light(nearRight) > 4, "... and it is still a room: " + std::to_string(empty.Light(nearRight)));

  Scene choice;
  choice.chosen = 6;
  const Picture chosen = choice.Draw(drawing, image);
  show("chosen", chosen);
  const Vec3 body = chosen.Around(choice.Where(6), 0.008f), was = silent.Around(choice.Where(6), 0.008f);
  Check(body[0] > was[0] + 40 && body[0] > body[2] + 25, "the one that is chosen is warm: " + std::to_string(body[0]) + " for " + std::to_string(was[0]));
  // (the way to it over the floor, from the carpet on: what is on it against what is beside it)
  const Vec3 to = Stand(*SpotOf(AE_CH_SL, SEVEN_FOUR)).at;
  const float away = std::hypot(to[0] - EARS[0], to[1] - EARS[1]), dx = (to[0] - EARS[0]) / away, dy = (to[1] - EARS[1]) / away;
  const float end = away - 0.22f;
  Scene high;
  high.pitch = 1.5;
  const Picture without = high.Draw(drawing, image);
  high.chosen = 6;
  const Picture with = high.Draw(drawing, image);
  const Camera over = high.Seen();
  const auto on = [&](float along, float aside) { return over.Seen({EARS[0] + dx * along - dy * aside, EARS[1] + dy * along + dx * aside, 0}); };
  const auto line = [&](const Picture& picture) { return picture.Light(on(end, 0), 0.002f) - picture.Light(on(end, 0.05f), 0.002f); };
  Check(end > RIM + 0.05f && line(with) > line(without) + 8, "... and there is a way to it: " + std::to_string(line(with)) + " and " + std::to_string(line(without)));

  Scene light;
  light.glow = {Vec3{1.0f, 0.1f, 0.05f}, Vec3{0.3f, 0.3f, 0.3f}, Vec3{0.05f, 0.1f, 1.0f}};
  const Picture lit = light.Draw(drawing, image);
  const Vec3 redder = lit.Around(camera.Seen({-0.55f, 0.99f, 0.72f}), 0.01f), bluer = lit.Around(camera.Seen({0.55f, 0.99f, 0.72f}), 0.01f);
  Check(redder[0] > redder[2] + 8 && bluer[2] > bluer[0] + 8, "the light of the film falls on the wall, of each side its own: " + std::to_string(redder[0] - redder[2]) + " " + std::to_string(bluer[2] - bluer[0]));
  show("film", lit);

  Scene gone;
  gone.fade = 0;
  const Picture nothing = gone.Draw(drawing, image);
  bool clear = true;
  for (size_t i = 3; i < nothing.rgba.size(); i += 4)
    clear &= nothing.rgba[i] == 0;
  Check(clear, "faded, nothing is left of it");

  // everything that a track can have, seen from above and from behind, and then a small one
  Scene every;
  every.speakers = EVERY;
  every.pitch = 1.5;
  const Point board = every.Seen().Seen({EARS[0] + 0.30f, EARS[1] - 0.55f, 0});
  const float unlit = every.Draw(drawing, image).Light(board, 0.01f);
  every.lamp = 1;
  const float lamp = every.Draw(drawing, image).Light(board, 0.01f);
  Check(lamp > unlit + 12, "seen from above, a room with nothing that sounds has a light of its own: " + std::to_string(lamp) + " and " + std::to_string(unlit));
  every.lamp = 0;
  show("above", every.Loud({0.8f, 0.5f, 0.9f, 0.4f, 0.7f, 0.3f, 0.2f, 0.1f, 0.3f, 0.6f, 0.7f, 0.5f, 0.4f}).Draw(drawing, image));
  every.yaw = 2.3;
  every.pitch = 0.5;
  every.width = 900;
  every.height = 520;
  const Picture turned = every.Draw(drawing, image);
  show("turned", turned);
  Check(turned.width == 900 && image.Width() == 900, "another size");
  Scene small;
  small.width = 232;
  small.height = 172;
  small.Loud({0.6f, 0.4f, 0.8f, 0.7f, 0.2f, 0.3f, 0.3f, 0.2f, 0.4f, 0.2f, 0.1f, 0.3f});
  small.glow = {Vec3{0.3f, 0.2f, 0.1f}, Vec3{0.2f, 0.2f, 0.2f}, Vec3{0.1f, 0.15f, 0.3f}};
  small.from = {0.05f, 0.6f};
  const Picture last = small.Draw(drawing, image);
  show("small", last);
  drawing.Rest();
  small.Draw(drawing, image);
  Check(quiet.Draw(drawing, image).rgba == silent.rgba, "larger again, with what it was drawn on let go meanwhile: as before");
  Check(glGetError() == GL_NO_ERROR, "GL has nothing to say at the end");

  // the reference: what it looked like when somebody looked at it
  if (mode == "write")
  {
    Write(last, reference);
    return;
  }
  std::ifstream file(reference, std::ios::binary);
  std::string magic;
  int width = 0, height = 0, most = 0;
  file >> magic >> width >> height >> most;
  file.get();
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
  double far = 0;
  int worst = 0;
  const bool whole = width == last.width && height == last.height && bytes.size() == static_cast<size_t>(width * height * 3);
  for (size_t i = 0; whole && i < bytes.size(); ++i)
  {
    const size_t p = i / 3;
    const float now = last.At((static_cast<float>(p % static_cast<size_t>(width)) + 0.5f) / static_cast<float>(width),
                              (static_cast<float>(p / static_cast<size_t>(width)) + 0.5f) / static_cast<float>(height))[i % 3];
    const int off = std::abs(static_cast<int>(static_cast<uint8_t>(bytes[i])) - static_cast<int>(std::lround(now)));
    far += off;
    worst = std::max(worst, off);
  }
  far /= static_cast<double>(std::max<size_t>(bytes.size(), 1));
  Check(whole && far < 0.6 && worst < 48, "as the reference: " + std::to_string(far) + " apart, " + std::to_string(worst) + " at most");
  image.Release();
  glDeleteTextures(1, &texture);
  glDeleteBuffers(1, &buffer);
  glDeleteVertexArrays(1, &vao);

  Drawing broken;
  broken.Make("this is no shader");
  for (int i = 0; i < 2000 && broken.Look() == Drawing::State::MAKING; ++i)
    usleep(5000);
  Check(broken.Look() == Drawing::State::BROKEN && !broken.Why().empty(), "one that cannot be made says so: " + broken.Why());
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 4)
    return 2;
  const std::string mode = argc > 4 ? argv[4] : "";
  TestNumbers(argv[1], mode == "write");
  TestPlaces();
  TestNames();
  TestHeard();
  TestScreenLit();
  TestPace();

  auto get = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
  EGLDisplay display = get ? get(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
  EGLint major = 0, minor = 0, count = 0;
  EGLConfig config{};
  const EGLint wanted[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
  const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
  EGLContext context = EGL_NO_CONTEXT;
  if (display != EGL_NO_DISPLAY && eglInitialize(display, &major, &minor) && eglBindAPI(EGL_OPENGL_ES_API) &&
      eglChooseConfig(display, wanted, &config, 1, &count) && count)
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
  Check(context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context), "a context of OpenGL ES 3");
  if (context != EGL_NO_CONTEXT)
  {
    std::ifstream file(argv[2]);
    TestPictures({std::istreambuf_iterator<char>(file), {}}, argv[3], mode, argc > 5 ? argv[5] : ".");
  }
  std::printf("SOUND ROOM %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
