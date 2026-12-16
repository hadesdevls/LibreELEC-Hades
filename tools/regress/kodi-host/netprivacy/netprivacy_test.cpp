/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
// netprivacy_test.cpp <nothing>: what Kodi's debug log writes of a request (utils/LogPrivacy.h: headers, addresses, the
// lines of HTTP of libcurl and FFmpeg) and the headers that the options of an address set in a CCurlFile
// (filesystem/OptionHeaders.h), as CCurlFile uses them: an address with
// Authorization or an API key in its options, then another address on the same file; a header that the user of the
// file sets; a file cleared by its user; the same address opened again. (2.0) Kodi's user agent (utils/UserAgent.h):
// the full one as it is with the setting off, and with it on, its name, version and platform alone, for the user agent
// of Kodi on each platform; one not written so as it is. One line per check, "ok: <check>" or
// "FAIL: <check>: <why>", then "ALL PASSED: <n> of <n>" or "FAILED (<n>)".
#include "filesystem/OptionHeaders.h"
#include "utils/LogPrivacy.h"
#include "utils/UserAgent.h"

#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace
{
int checks = 0;
int failed = 0;

void Check(bool ok, const std::string& name, const std::string& why)
{
  ++checks;
  if (ok)
    std::printf("ok: %s\n", name.c_str());
  else
  {
    ++failed;
    std::printf("FAIL: %s: %s\n", name.c_str(), why.c_str());
  }
}

using Headers = std::map<std::string, std::string>;

std::string Show(const Headers& headers)
{
  std::string out = "{";
  for (const auto& [name, value] : headers)
    out += " " + name + "=" + value;
  return out + " }";
}

// what CCurlFile::ParseAndCorrectUrl() does with the options of an address: what the address before set undone,
// then its own set
void Options(XFILE::COptionHeaders& options, Headers& headers, const Headers& ofTheAddress)
{
  options.Undo(headers);
  for (const auto& [name, value] : ofTheAddress)
    options.Set(headers, name, value);
}
} // namespace

int main()
{
  namespace LP = KODI::UTILS::LOG_PRIVACY;

  // ---- the log: the values of headers that describe a request, never one that can be a secret
  for (const char* name : {"Content-Type", "content-type", "ACCEPT-LANGUAGE", "Range", "User-Agent", "accept",
                           "Content-Length", "If-None-Match", "Icy-MetaData"})
    Check(LP::ValueIsPublic(name), std::string("log: the value of ") + name + " is written",
          "it is left out");
  for (const char* name : {"Authorization", "authorization", "Cookie", "cookie", "Set-Cookie", "X-Api-Key",
                           "X-CSRF-Token", "x-auth-token", "X-Forwarded-For", "From", "Referer", "Location",
                           "Proxy-Authorization", "X-Device-Id", "Api-Key", "!Content-Type", "!x-plex-token", "",
                           "content-type ", "content-typ"})
    Check(!LP::ValueIsPublic(name), std::string("log: the value of '") + name + "' is left out", "it is written");
  Check(LP::ValueForLog("Authorization", "Bearer s3cr3t") == LP::HIDDEN &&
            LP::ValueForLog("x-api-key", "s3cr3t") == LP::HIDDEN &&
            LP::ValueForLog("Accept-Language", "es-ES") == "es-ES",
        "log: ValueForLog() hides a secret and keeps a language", "a value is not as it must be");
  Check(LP::HIDDEN == "***********", "log: what is hidden reads as Kodi wrote Authorization", "another text");
  Check(LP::WithoutQuery("/jsonrpc?request=%7B%22token%22%7D") == "/jsonrpc?..." &&
            LP::WithoutQuery("/vfs/movie.mkv") == "/vfs/movie.mkv" &&
            LP::WithoutQuery("/image/a#key=1") == "/image/a?..." && LP::WithoutQuery("?t=1") == "?..." &&
            LP::WithoutQuery("").empty(),
        "log: an address without its query and its fragment, '?...' where it had one", "a query is written");

  // ---- a line of HTTP of libcurl's debug callback or of FFmpeg's HTTP protocol
  const std::pair<const char*, const char*> lines[] = {
      {"Authorization: Bearer s3cr3t", "Authorization: ***********"},
      {"Cookie: session=abc; other=def\r", "Cookie: ***********"},
      {"Set-Cookie: session=abc; Path=/", "Set-Cookie: ***********"},
      {"X-Api-Key:s3cr3t", "X-Api-Key: ***********"},
      {"Location: https://cdn.example/f.mkv?token=abc", "Location: ***********"},
      {":authority: api.example", ":authority: ***********"},
      {"Content-Type: application/json", "Content-Type: application/json"},
      {"Host: api.example:443", "Host: api.example:443"},
      {"Accept: */*\r", "Accept: */*"},
      {"GET /api/link?apikey=abc&id=1 HTTP/1.1", "GET /api/link?... HTTP/1.1"},
      {"POST /unrestrict HTTP/2", "POST /unrestrict HTTP/2"},
      {"HTTP/1.1 302 Found", "HTTP/1.1 302 Found"},
      {"HTTP reply header: ", "HTTP reply header: "},
      {"Statistics: 1 connection, 2 requests", "Statistics: ***********"},
      {"Will reconnect at 5 in 0 second(s), error=Server returned 403: Forbidden",
       "Will reconnect at 5 in 0 second(s), error=Server returned 403: Forbidden"},
      {"", ""}};
  for (const auto& [line, logged] : lines)
  {
    const std::string got = LP::HttpLineForLog(line);
    Check(got == logged, std::string("http line: '") + logged + "'", "written as '" + got + "'");
  }

  // ---- the headers of the options of an address
  {
    // an add-on asks address A with Authorization and an API key, then address B without options, on one file
    XFILE::COptionHeaders options;
    Headers headers;
    Options(options, headers, {{"Authorization", "Bearer A"}, {"X-Api-Key", "keyA"}});
    Check(headers == Headers{{"Authorization", "Bearer A"}, {"X-Api-Key", "keyA"}},
          "options: address A has its Authorization and its key", Show(headers));
    Options(options, headers, {});
    Check(headers.empty(), "options: address B after A has none of A's headers", Show(headers));
    // and B with a key of its own
    Options(options, headers, {{"X-Api-Key", "keyA"}});
    Options(options, headers, {{"X-Api-Key", "keyB"}});
    Check(headers == Headers{{"X-Api-Key", "keyB"}}, "options: B's own key in place of A's", Show(headers));
    Options(options, headers, {});
    Check(headers.empty(), "options: the address after B has no key", Show(headers));
  }
  {
    // a header that the user of the file sets (CCurlFile::SetRequestHeader()) stays for every address, and an
    // option of the same name is that address's only
    XFILE::COptionHeaders options;
    Headers headers{{"Accept", "application/json"}, {"X-Session", "user"}};
    Options(options, headers, {{"X-Session", "fromA"}});
    Check(headers.at("X-Session") == "fromA" && headers.at("Accept") == "application/json",
          "user's header: the option of A in its place at A", Show(headers));
    Options(options, headers, {});
    Check(headers == Headers{{"Accept", "application/json"}, {"X-Session", "user"}},
          "user's header: back at the next address, the other one kept", Show(headers));
    // the user sets a header that an option had set: it is the user's from then on (Forget())
    Options(options, headers, {{"X-Other", "fromC"}});
    headers["X-Other"] = "user2";
    options.Forget("X-Other");
    Options(options, headers, {});
    Check(headers.count("X-Other") == 1 && headers.at("X-Other") == "user2",
          "user's header: set over an option, kept for the next address", Show(headers));
  }
  {
    // the user clears the headers (CCurlFile::ClearRequestHeaders()): nothing of the options comes back
    XFILE::COptionHeaders options;
    Headers headers{{"X-User", "u"}};
    Options(options, headers, {{"X-User", "opt"}, {"Authorization", "Bearer A"}});
    headers.clear();
    options.Clear();
    Options(options, headers, {});
    Check(headers.empty(), "cleared by its user: nothing comes back at the next address", Show(headers));
  }
  {
    // the same address opened again (a retry of CFile, a second Open()): its options again, as the first time
    XFILE::COptionHeaders options;
    Headers headers;
    Options(options, headers, {{"Authorization", "Bearer A"}});
    Options(options, headers, {{"Authorization", "Bearer A"}});
    Check(headers == Headers{{"Authorization", "Bearer A"}}, "the same address again: its options again",
          Show(headers));
    // an option given twice (in two cases) is undone to what was there before the first
    options.Set(headers, "X-Twice", "1");
    options.Set(headers, "X-Twice", "2");
    Options(options, headers, {});
    Check(headers.empty(), "an option set twice: undone to before the first", Show(headers));
    // Undo() twice changes nothing more
    headers["X-User"] = "u";
    options.Undo(headers);
    Check(headers == Headers{{"X-User", "u"}}, "a second Undo() changes nothing", Show(headers));
  }

  // ---- (2.0) Kodi's user agent: in full, or minimal where the user chose it
  {
    namespace UA = KODI::UTILS::USER_AGENT;
    const std::string full = "Kodi/22.0 (X11; Linux x86_64) LibreELEC/13.0 App_Bitness/64 "
                             "Version/22.0-ALPHA1-Git:20261201-abcdef0123";
    Check(UA::Choose(full, false) == full, "user agent off: the full one, byte for byte", UA::Choose(full, false));
    const std::string minimal = UA::Choose(full, true);
    Check(minimal == "Kodi/22.0 (X11; Linux x86_64)", "user agent on: Kodi, its version and the platform", minimal);
    Check(minimal.find("LibreELEC") == std::string::npos && minimal.find("13.0") == std::string::npos &&
              minimal.find("Version/") == std::string::npos && minimal.find("Git:") == std::string::npos &&
              minimal.find("App_Bitness") == std::string::npos,
          "user agent on: neither the system nor the build", minimal);
    const std::string windows = "Kodi/22.0 (Windows NT 10.0; Win64; x64) App_Bitness/64 Version/22.0-ALPHA1";
    const std::string android = "Kodi/22.0 (Linux; Android 12; SHIELD Android TV Build/SQ3A) Android/12.0.0 "
                                "Sys_CPU/aarch64 App_Bitness/64 Version/22.0-ALPHA1";
    Check(UA::Minimal(windows) == "Kodi/22.0 (Windows NT 10.0; Win64; x64)" &&
              UA::Minimal(android) == "Kodi/22.0 (Linux; Android 12; SHIELD Android TV Build/SQ3A)",
          "user agent on: the platform of Kodi on other systems as Kodi writes it",
          UA::Minimal(windows) + " / " + UA::Minimal(android));
    Check(UA::Minimal("Kodi/22.0") == "Kodi/22.0" && UA::Minimal("Kodi 22.0 (X11) x") == "Kodi 22.0 (X11) x" &&
              UA::Minimal("Kodi/22.0 (X11; Linux") == "Kodi/22.0 (X11; Linux" && UA::Minimal("").empty(),
          "a user agent not written as Kodi writes its own: as it is",
          UA::Minimal("Kodi 22.0 (X11) x") + " / " + UA::Minimal("Kodi/22.0 (X11; Linux"));
  }

  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failed ? 1 : 0;
}
