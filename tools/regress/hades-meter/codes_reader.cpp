// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The player's reader of the codes of the meters (Kodi: Codes.h).
//   codes_reader ARCHIVE    what it takes from it, for codes_test.py, which does not show it
//   codes_reader            its own checks, with a table that is made up
#include "Codes.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

using namespace KODI::WINDOWING::GBM::MEASURE;

namespace
{
int g_checks = 0, g_failed = 0;

void Check(const std::string& what, bool good)
{
  ++g_checks;
  if (!good)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string With(std::string text, const std::string& what, const std::string& other)
{
  text.replace(text.find(what), what.size(), other);
  return text;
}
} // namespace

int main(int argc, char** argv)
{
  if (argc > 1)
  {
    std::ifstream file(argv[1], std::ios::binary);
    const std::string archive{std::istreambuf_iterator<char>(file), {}};
    std::fputs(CODES::FromArchive(archive).c_str(), stdout);
    return 0;
  }

  const std::string row = "\t{ \"One \",    { 0x1a2B3c, 0xFFFFFFFF }, i1d3_disppro, i1d3_nec_ssp }, \n";
  const std::string other = "\t{ \"Two\", { 0x00000001, 0x89abcdef }, i1d3_munkdisp, i1d3_unk },\n";
  const std::string free = "\t{ NULL, { 0x5, 0x6 }, i1d3_unk, i1d3_unk },\n\t{ NULL, { 0.0, 0.0 }, 0, 0 }\n};\n";
  const std::string head = "static struct {\n\tint a;\n} i1d3_codes[] = {\n";
  const std::string source = head + row + other + "\t/* Free */\n" + free;
  const std::string codes = "disppro nec_ssp 001a2b3c ffffffff\nmunkdisp unk 00000001 89abcdef\n";
  Check("a table is read", CODES::FromSource(source) == codes);
  Check("what is read is codes", CODES::AreCodes(codes));
  Check("one with nothing in it has none", CODES::FromSource(head + free).empty());
  Check("nor has one that is not there", CODES::FromSource("int a;\n").empty() && CODES::FromSource({}).empty());
  Check("two are not read", CODES::FromSource(source + source).empty());
  Check("one without its end", CODES::FromSource(source.substr(0, source.find("\t/*"))).empty());
  for (const auto& [what, with] : {std::pair<std::string, std::string>{"0x1a2B3c", "1a2B3c"},
                                   {"0x1a2B3c", "0x1a2B3c4d5"},
                                   {"0x1a2B3c", "0x"},
                                   {"0x1a2B3c", "KEY"},
                                   {"\"One \"", "One"},
                                   {"i1d3_nec_ssp", "nec_ssp"},
                                   {"i1d3_nec_ssp", "i1d3_"},
                                   {"i1d3_nec_ssp", "i1d3_nec ssp"},
                                   {" }, \n", " }, 1\n"},
                                   {"{ \"Two", "\"Two"},
                                   {", i1d3_munkdisp", " i1d3_munkdisp"}})
    Check("a row with " + with + " in place of " + what, CODES::FromSource(With(source, what, with)).empty());
  std::string many = head;
  for (size_t i = 0; i < CODES::MOST + 1; ++i)
    many += other;
  Check("too many", CODES::FromSource(many + free).empty());

  for (const char* bad : {"", "\n", "disppro unk 00000001 0000002\n", "disppro unk 00000001 00000002", "disppro unk 00000001 00000002 \n",
                          "disppro 00000001 00000002\n", "disppro unk 0000000A 00000002\n", "disppro  unk 00000001 00000002\n",
                          "disppro unk 00000001 00000002\n\n", "a_kind_that_is_too_long unk 00000001 00000002\n"})
    Check(std::string("not codes: ") + bad, !CODES::AreCodes(bad));
  Check("not codes: with a zero in them", !CODES::AreCodes(With(codes, "unk", std::string("u\0k", 3))));

  Check("an archive that is not one has none", CODES::FromArchive({}).empty() && CODES::FromArchive(source).empty());

  // on the disk
  char folder[] = "/tmp/codes-XXXXXX";
  Check("a folder to try it in", mkdtemp(folder) != nullptr);
  const std::string path = std::string(folder) + "/codes";
  Check("there are none", CODES::Load(path).empty() && CODES::Forget(path));
  umask(0);
  Check("they are kept", CODES::Save(path, codes) && CODES::Load(path) == codes);
  struct stat about{};
  Check("... for nobody else", stat(path.c_str(), &about) == 0 && (about.st_mode & 0777) == 0600);
  Check("what is no codes is not kept, and they stay", !CODES::Save(path, "anything") && CODES::Load(path) == codes);
  std::ofstream(path, std::ios::app) << "more";
  Check("a file that somebody changed is none", CODES::Load(path).empty());
  Check("... and may be written again", CODES::Save(path, codes) && CODES::Load(path) == codes);
  Check("they are taken away", CODES::Forget(path) && CODES::Load(path).empty() && access(path.c_str(), F_OK) != 0);
  Check("a folder in their place", mkdir(path.c_str(), 0700) == 0 && CODES::Load(path).empty() && !CODES::Save(path, codes));
  rmdir(path.c_str());
  Check("nothing is left", rmdir(folder) == 0);

  // anything at all: with the sanitizers
  std::mt19937 any(1);
  for (int i = 0; i < 20000; ++i)
  {
    std::string text = source;
    for (unsigned n = any() % 6 + 1; n; --n)
      text[any() % text.size()] = static_cast<char>(any() % 3 ? any() % 95 + 32 : any() % 256);
    const std::string got = CODES::FromSource(text.substr(0, any() % 4 ? text.size() : any() % text.size()));
    if (!got.empty() && !CODES::AreCodes(got))
      Check("what is read of a table that was changed is codes", false);
  }

  std::printf("%s: %d failed of %d checks\n", g_failed ? "FAILED" : "PASSED", g_failed, g_checks);
  return g_failed != 0;
}
