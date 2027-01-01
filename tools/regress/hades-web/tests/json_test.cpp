// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What comes in as JSON, and what the phones are told: Kodi's own CVariant with its reader and its writer, and Told.h.
//   json_test <rounds> <seed> <file of JSON>...     (some of Kodi's own: what is good reads as it did, and what is
//                                                    changed at random is no JSON, or is the same once written)
#include "changed.h"

#include "network/hadesweb/Orders.h"
#include "network/hadesweb/SettingsCopy.h"
#include "network/hadesweb/Told.h"
#include "utils/JSONVariantParser.h"
#include "utils/JSONVariantWriter.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include <nlohmann/json.hpp>

using namespace HADESWEB;

static int failed = 0, checks = 0;
static void Check(bool good, const std::string& what)
{
  ++checks;
  if (!good)
  {
    ++failed;
    printf("FAIL: %s\n", what.c_str());
  }
}

static std::string Nested(size_t levels, const std::string& open, const std::string& close, bool ends = true)
{
  std::string out;
  for (size_t i = 0; i < levels; ++i)
    out += open;
  for (size_t i = 0; ends && i < levels; ++i)
    out += close;
  return out;
}

static bool Reads(const std::string& text)
{
  CVariant v;
  return CJSONVariantParser::Parse(text, v);
}

//! As what the page does with it: whether it is JSON, and the same as `text` once read
static bool Is(const std::string& json, const std::string& text)
{
  const auto a = nlohmann::json::parse(json, nullptr, false), b = nlohmann::json::parse(text, nullptr, false);
  return !a.is_discarded() && !b.is_discarded() && a == b;
}

// The copy of the settings that a phone kept: it was out of the house, and it is read as if anybody had written it
static void Copy(long rounds, uint64_t seed)
{
  SettingsCopy copy;
  copy.version = "3.1";
  copy.when = 1767052800;
  copy.settings = {{"videoscreen.hadesdvmode", "1", false}, {"audiooutput.volumesteps", "90", true}, {"subtitles.color", "FFFFFFFF", false}};
  copy.profiles = "{\"profiles\":[{\"name\":\"Noche, \xC3\xB1\"}]}";
  copy.curves = "a\n\"b\"\n";
  const std::string text = JsonOf(AsJson(copy));
  const auto back = ReadCopy(text);
  Check(back && back->version == copy.version && back->when == copy.when && back->settings == copy.settings && back->profiles == copy.profiles &&
            back->curves == copy.curves,
        "copy: read as it was written");
  Check(!ReadCopy("") && !ReadCopy("[]") && !ReadCopy("{}") && !ReadCopy("null") && !ReadCopy(text + "x"), "copy: what is not one");
  const auto with = [&text](const std::string& from, const std::string& to)
  {
    const size_t at = text.find(from);
    Check(at != std::string::npos, "copy: the test looks for " + from);
    std::string changed = text;
    return changed.replace(at, from.size(), to);
  };
  // (as it is written: with a space after each, or with none)
  const std::string gap = text.find("\"format\":1") == std::string::npos ? " " : "";
  for (const auto& [from, to] : std::initializer_list<std::pair<std::string, std::string>>{
           {"LibreELEC Hades settings", "Another program"}, {"\"format\":" + gap + "1", "\"format\":" + gap + "2"},
           {"\"format\":" + gap + "1", "\"format\":" + gap + "\"1\""}, {"\"curves\"", "\"run\":\"reboot\",\"curves\""},
           {"\"curves\"", "\"others\""}, {"\"when\":" + gap + "1767052800", "\"when\":" + gap + "-1"}, {"\"3.1\"", "7"},
           {"\"3.1\"", "\"3.1\\n\""}, {"\"3.1\"", "\"" + std::string(41, '3') + "\""}, {"videoscreen.hadesdvmode", "videoscreen/hadesdvmode"},
           {"videoscreen.hadesdvmode", "subtitles.color"}, {"videoscreen.hadesdvmode", ""}, {"\"FFFFFFFF\"", "\"FF\\u0000FF\""}, {"\"FFFFFFFF\"", "\"a\\nb\""},
           {"\"FFFFFFFF\"", "7"}, {"\"FFFFFFFF\"", "[\"a\"]"}, {"true", "1"}, {"true", "true,true"}, {"\"FFFFFFFF\"", ""}})
    Check(!ReadCopy(with(from, to)), "copy: " + from + " as " + to);
  SettingsCopy many = copy;
  many.settings.clear();
  for (size_t i = 0; i < MOST_OF_COPY; ++i)
    many.settings.push_back({"a.b" + std::to_string(i), "1", false});
  Check(ReadCopy(JsonOf(AsJson(many))).has_value(), "copy: as many settings as fit");
  many.settings.push_back({"a.c", "1", false});
  Check(!ReadCopy(JsonOf(AsJson(many))), "copy: one more");
  SettingsCopy large = copy;
  large.profiles = std::string(MOST_COPY, 'x');
  Check(!ReadCopy(JsonOf(AsJson(large))), "copy: larger than a phone may send");
  // ... changed at random: none, or one that is whole
  uint64_t n = seed * 2654435761u + 1;
  const auto next = [&n](size_t most)
  {
    n = n * 6364136223846793005u + 1442695040888963407u;
    return static_cast<size_t>((n >> 33) % most);
  };
  long read = 0;
  for (long i = 0; i < rounds; ++i)
  {
    std::string changed = text;
    for (size_t j = 0; j <= next(3); ++j)
      changed[next(changed.size())] = static_cast<char>(next(2) ? next(256) : "\"[]{},:0-e\\"[next(11)]);
    if (const auto one = ReadCopy(changed))
    {
      ++read;
      const auto again = ReadCopy(JsonOf(AsJson(*one)));
      if (!again || again->settings != one->settings || again->profiles != one->profiles || !IsLine(one->version))
        Check(false, "copy: changed at random, " + changed);
    }
  }
  Check(rounds < 100 || read > 0, "copy: some that were changed at random are still whole");
}

static void Random(long rounds, uint64_t seed, std::vector<std::string> good)
{
  good.emplace_back(R"({"n":"Película de noche","s":[["videoscreen.hadesdvmode",1],["audiooutput.volume",-12.5]],"at":{"h":22,"m":30,"d":[1,2,5]},"p":true,"x":null})");
  good.emplace_back(R"([{"jsonrpc":"2.0","method":"Player.Open","params":{"item":{"file":"plugin://a.b/?c=d&e=\u00e9\ud83c\udfac"}},"id":1},{"id":18446744073709551615}])");
  CChanged changed(seed, std::move(good),
                   {"{", "}", "[", "]", "[[[[", "]]]]", ",", ":", "\"", "\\", "\\u0000", "\\ud800", "\\udfff", "null", "true", "-0", "1e308", "1e-400", "0.1", "\xEF\xBB\xBF", "\xFF", "\xC0\x80",
                    "\xED\xA0\x80", "\xF4\x90\x80\x80", std::string(1, '\0'), "\n", "/*", "*/", "//", "{\"a\":", "\"a\":\"a\","},
                   256 * 1024);
  long read = 0;
  for (long i = 0; i < rounds; ++i)
  {
    const std::string text = changed.Next();
    CVariant one, again;
    if (!CJSONVariantParser::Parse(text, one))
      continue;
    ++read;
    std::string out, same;
    // (by what is written, and by what another reader says: -0 is read as a signed 0, and written as 0)
    if (!CJSONVariantWriter::Write(one, out, true) || !IsUtf8(out) || !Is(out, text.c_str()) || !CJSONVariantParser::Parse(out, again) ||
        !CJSONVariantWriter::Write(again, same, true) || same != out || JsonOf(one) != out ||
        !IsUtf8(JsonToTell(one)) || !nlohmann::json::accept(JsonToTell(one)))
      Check(false, "random: " + std::to_string(i) + " of " + std::to_string(seed) + ": " + text.substr(0, 200) + " is " + out.substr(0, 200));
  }
  Check(rounds < 1000 || read > rounds / 50, "random: hardly any was read: " + std::to_string(read) + " of " + std::to_string(rounds));
  printf("random: %ld of %ld were JSON, seed %llu\n", read, rounds, static_cast<unsigned long long>(seed));
}

int main(int count, char** files)
{
  const long rounds = count > 2 ? std::atol(files[1]) : 0;
  const uint64_t seed = count > 2 ? std::strtoull(files[2], nullptr, 10) : 1;
  std::vector<std::string> samples;
  // how deep
  for (const auto& [open, close] : {std::pair<std::string, std::string>{"[", "]"}, {"{\"a\":", "}"}, {"[{\"a\":", "}]"}, {"[1,", "]"}})
  {
    const std::string end = open == "[" || open == "[1," ? "[]" : "1";
    const size_t each = open == "[{\"a\":" ? 2 : 1, own = end == "[]" ? 1 : 0;
    const auto with = [&](size_t levels) { return Nested((levels - own) / each, open, "") + end + Nested((levels - own) / each, close, ""); };
    Check(Reads(with(256)), "deep: 256 levels of " + open);
    Check(!Reads(with(256 + each)), "deep: more than 256 levels of " + open);
    Check(!Reads(with(400000)), "deep: 400000 levels of " + open);
    Check(!Reads(Nested(1000000, open, close, false)), "deep: 1000000 levels that never end of " + open);
  }
  CVariant before("before");
  Check(!CJSONVariantParser::Parse(Nested(300, "[", "]"), before) && before.asString() == "before", "deep: what is refused changes nothing");
  std::string many = "[";
  for (int i = 0; i < 5000; ++i)
    many += "[[]],{\"a\":[]},";
  CVariant all;
  Check(CJSONVariantParser::Parse(many + "\"" + std::string(5000, '[') + "\"]", all) && all.size() == 10001, "deep: many, side by side");

  // the same name twice: the last one, whatever the first was
  for (const std::string first : {"null", "1", "\"x\"", "[1,[2]]", "{\"b\":{\"c\":3}}"})
    for (const std::string last : {"null", "2", "\"y\"", "[]", "[1,[],[]]", "{\"b\":1,\"c\":{}}", "{\"a\":null,\"a\":[{},[]]}"})
    {
      CVariant twice;
      std::string out;
      Check(CJSONVariantParser::Parse("[{\"a\":" + first + ",\"a\":" + last + ",\"d\":[" + first + "," + last + "]}]", twice) &&
                CJSONVariantWriter::Write(twice, out, true) && Is(out, "[{\"a\":" + last + ",\"d\":[" + first + "," + last + "]}]"),
            "twice: " + first + " and " + last + ": " + out);
    }

  // what is good is as it was
  Check(count >= 6, "same: no files");
  for (int i = 3; i < count; ++i)
  {
    std::ifstream file(files[i], std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(file), {});
    CVariant read;
    std::string out;
    Check(text.size() > 1000 && CJSONVariantParser::Parse(text, read) && CJSONVariantWriter::Write(read, out, true) && Is(out, text) &&
              JsonOf(read) == out,
          std::string("same: ") + files[i]);
    int n = 0;
    for (auto of = read.begin_map(); of != read.end_map() && n < 20; ++of, ++n)
      if (std::string piece; CJSONVariantWriter::Write(of->second, piece, true))
        samples.push_back(std::move(piece));
  }
  Random(rounds, seed, std::move(samples));

  // what an order may bring
  Check(FindRule(static_cast<uint8_t>(Op::MOMENT_SAVE))->takes == 64 * 1024, "size: a moment is of 64 KB at most");

  // names of any bytes, and of any length
  const std::string bad = "\xFFPel\355cula \xE2\x82 [B]", sign = "\xEF\xBF\xBD";
  CVariant told(CVariant::VariantTypeObject), names(CVariant::VariantTypeArray);
  told["title"] = bad;
  told["t"] = 5;
  names.push_back("Zo\xC3\xAB \xF0\x9F\x8E\xAC");
  names.push_back(bad);
  told["names"] = names;
  told[std::string("k\xFF")] = true;
  const std::string good = "{\"title\":\"" + sign + "Pel" + sign + "cula " + sign + sign + " [B]\",\"t\":5,\"names\":[\"Zo\xC3\xAB \xF0\x9F\x8E\xAC\",\"" +
                           sign + "Pel" + sign + "cula " + sign + sign + " [B]\"],\"k" + sign + "\":true}";
  Check(Is(JsonOf(told), good) && Is(JsonToTell(told), good), "names: of bytes that are not text: " + JsonOf(told));
  Check(JsonOf(CVariant(CVariant::VariantTypeNull)) == "null" && JsonOf(CVariant(CVariant::VariantTypeArray)) == "[]", "names: of nothing");
  for (int first = 0; first < 256; ++first)
    for (int second = 0; second < 256; ++second)
    {
      const std::string two{static_cast<char>(first), static_cast<char>(second), 'x'};
      if (const std::string tidy = Tidy(std::string_view(two), 100); !IsUtf8(tidy) || (IsUtf8(two) && tidy != two) || tidy.back() != 'x')
        Check(false, "names: the bytes " + std::to_string(first) + " and " + std::to_string(second));
    }
  CVariant tracks(CVariant::VariantTypeArray);
  for (int i = 0; i < 256; ++i)
  {
    CVariant one(CVariant::VariantTypeObject);
    one["n"] = std::string(i % 3 ? 0 : 1, 'x') + std::string(5000, 'x') + "\xC3\xAB";
    one["i"] = i;
    tracks.push_back(std::move(one));
  }
  Copy(rounds / 40, seed);
  const auto cut = nlohmann::json::parse(JsonToTell(tracks), nullptr, false);
  Check(JsonToTell(tracks).size() < 48 * 1024 && cut.size() == 256 && cut[255]["i"] == 255 && cut[0]["n"] == std::string(120, 'x') + "\xE2\x80\xA6",
        "long: names of 5000 letters: " + std::to_string(JsonToTell(tracks).size()));
  Check(JsonOf(tracks).size() > 1000000, "long: what a phone asks for goes whole");
  for (size_t most = 0; most < 12; ++most)
    Check(IsUtf8(Tidy(std::string_view("\xC3\xAB\xE2\x82\xAC\xF0\x9F\x8E\xAC"), most)), "long: half a letter at " + std::to_string(most));

  printf("%s: %d failed of %d checks\n", failed ? "FAILED" : "PASSED", failed, checks);
  return failed != 0;
}
