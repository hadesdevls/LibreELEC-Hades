/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * httpaddress_test.cpp: an address of HTTP as libcurl takes it (HttpAddress.h, with the HttpSourceMemory.cpp of the
 * tree). libcurl 8.23 refuses an address with a space (badoctets() of lib/urlapi.c) and sends the bytes outside ASCII
 * of the path as %XX in upper case (url.c: the path asked with CURLU_URLENCODE, the query without it). Encoded():
 * each space after the server as %20, each byte outside ASCII of the path as %XX; nothing else changes (the server,
 * the user details, a '%' already there, the query's other bytes, any address not of HTTP or HTTPS), and its result is
 * its own result. CHttpSourceMemory::Key(): the address written with them and the one libcurl reports are the same.
 * Prints one line a check, "FAIL: <check>: <what>" for each failed one, and "ALL PASSED: <n> of <n>".
 */
#include "filesystem/HttpAddress.h"
#include "filesystem/HttpSourceMemory.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace XFILE;

namespace
{
int g_checks = 0;
int g_failed = 0;

void Check(const char* name, bool ok, const std::string& what)
{
  g_checks++;
  if (ok)
    std::printf("ok: %s\n", name);
  else
  {
    g_failed++;
    std::printf("FAIL: %s: %s\n", name, what.c_str());
  }
}

void Same(const char* name, const std::string& in, const std::string& expected)
{
  const std::string out = HTTP_ADDRESS::Encoded(in);
  Check(name, out == expected, "'" + in + "' gave '" + out + "', not '" + expected + "'");
}
} // namespace

int main()
{
  // what made a file of a .strm written by hand impossible to open: a space and a letter outside ASCII
  Same("space-and-letter-in-the-path", "http://resolver:8080/play/Pel\xc3\xad" "cula de prueba.ts",
       "http://resolver:8080/play/Pel%C3%ADcula%20de%20prueba.ts");
  // the query: a space as %20, its bytes outside ASCII as they are (libcurl sends them so)
  Same("query-space-only", "https://h.example/a.mkv?name=caf\xc3\xa9 noir&t=1",
       "https://h.example/a.mkv?name=caf\xc3\xa9%20noir&t=1");
  Same("fragment-space", "http://h/a b.ts#x y", "http://h/a%20b.ts#x%20y");
  // what libcurl takes today is unchanged
  const std::vector<std::string> taken = {
      "http://h.example/a.ts", "https://cdn.example:8443/f/a%20b.ts?t=1&x=%41",
      "http://h/a%.ts?q=%zz", "http://h/%c3%ad.ts", "http://h?x=1", "http://h", "https://h/",
      "http://user:pass@h.example/a.ts", "http://h/a+b.ts?q=a+b"};
  bool unchanged = true;
  std::string which;
  for (const auto& a : taken)
    if (HTTP_ADDRESS::Encoded(a) != a)
    {
      unchanged = false;
      which += "'" + a + "' -> '" + HTTP_ADDRESS::Encoded(a) + "' ";
    }
  Check("taken-today-unchanged", unchanged, which);
  // the server and its user details are not touched; a space before the path is left to libcurl
  Same("server-not-touched", "http://us er@h\xc3\xa9.example/a b", "http://us er@h\xc3\xa9.example/a%20b");
  Same("no-path-with-query", "http://h?x y", "http://h?x%20y");
  // the scheme in any case; other protocols as they are
  Same("scheme-any-case", "HTTPS://h/a b", "HTTPS://h/a%20b");
  Same("not-http", "smb://nas/Pel\xc3\xad" "cula de prueba.mkv", "smb://nas/Pel\xc3\xad" "cula de prueba.mkv");
  Same("not-http-dav", "dav://nas/a b.iso", "dav://nas/a b.iso");
  Same("not-an-address", "/storage/videos/a b.mkv", "/storage/videos/a b.mkv");
  // every byte outside ASCII, in upper case hexadecimal
  Same("bytes-0x80-0xff", "http://h/\x80\xff", "http://h/%80%FF");
  // its result is its own result
  bool fixed = true;
  for (const auto& a : std::vector<std::string>{"http://resolver:8080/play/Pel\xc3\xad" "cula de prueba.ts",
                                                "https://h.example/a.mkv?name=caf\xc3\xa9 noir&t=1",
                                                "http://h/a b.ts#x y"})
    fixed = fixed && HTTP_ADDRESS::Encoded(HTTP_ADDRESS::Encoded(a)) == HTTP_ADDRESS::Encoded(a);
  Check("encoded-once-is-encoded", fixed, "Encoded(Encoded(a)) differs");

  // the memory of the addresses: written by hand, or as libcurl reports it, the same address
  const std::string written = "http://resolver:8080/play/Pel\xc3\xad" "cula de prueba.ts";
  const std::string reported = "http://resolver:8080/play/Pel%C3%ADcula%20de%20prueba.ts";
  Check("key-written-is-reported",
        CHttpSourceMemory::Key(written + "|User-Agent=Kodi") == CHttpSourceMemory::Key(reported),
        CHttpSourceMemory::Key(written) + " / " + CHttpSourceMemory::Key(reported));
  // an address that is not a redirect is not remembered as one to itself
  CHttpSourceMemory::Clear();
  CHttpSourceMemory::RememberRedirect(written, reported, "video/mp2t", "");
  Check("no-redirect-to-itself",
        !CHttpSourceMemory::FindByOrigin(written, std::chrono::seconds(30), "").has_value(),
        "a redirect from the address to its own encoded form was kept");
  // a redirect learned from the address as it is written is found by the one libcurl reports, and back
  CHttpSourceMemory::RememberRedirect(written, "http://cdn.example:8081/f/x.ts?t=1", "video/mp2t", "");
  const auto byReported = CHttpSourceMemory::FindByOrigin(reported, std::chrono::seconds(30), "");
  const auto target = CHttpSourceMemory::FindByTarget("http://cdn.example:8081/f/x.ts?t=1", "");
  Check("redirect-found-either-way",
        byReported.has_value() && byReported->target == "http://cdn.example:8081/f/x.ts?t=1" &&
            target.has_value() && target->origin == reported,
        std::string(byReported.has_value() ? "found" : "not found by the reported address") +
            (target.has_value() ? ", origin " + target->origin : ", not found by its target"));

  if (g_failed == 0)
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  else
    std::printf("NOT PASSED: %d of %d failed\n", g_failed, g_checks);
  return g_failed == 0 ? 0 : 1;
}
