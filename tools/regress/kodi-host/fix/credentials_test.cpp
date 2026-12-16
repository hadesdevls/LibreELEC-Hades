/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * credentials_test.cpp: the credentials of an address go to its own server only (CredentialOrigin.h, with the
 * HttpSourceMemory.cpp of the tree). An address of an add-on may carry a user and a password, and the options
 * Authorization and Cookie; where a redirect sends it to another server (another scheme, host or port, as libcurl
 * compares them before it sends credentials on a redirect), the address it led to gets its other options (the user
 * agent, the referer, the headers of the add-on) and not the credentials, which are kept for the server of the first
 * one; on the same server, all of it. Prints one line a check, "FAIL: <check>: <what>" for each failed one, and
 * "ALL PASSED: <n> of <n>".
 */
#include "filesystem/CredentialOrigin.h"
#include "filesystem/HttpSourceMemory.h"

#include <cstdio>
#include <string>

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

std::string Kept(const std::string& origin)
{
  const auto kept = CHttpSourceMemory::FindCredentials(origin);
  return kept.has_value() ? *kept : "(none)";
}

const std::string OPTIONS = "User-Agent=Kodi%2F22&Authorization=Bearer%20abc&cookie=sid%3D42&Referer=https%3A%2F"
                            "%2Fapp.example&!Cookie=b%3D1&X-Api-Key=k";
const std::string WITHOUT = "User-Agent=Kodi%2F22&Referer=https%3A%2F%2Fapp.example&X-Api-Key=k";
} // namespace

int main()
{
  using namespace CREDENTIALS;

  Check("origin-default-ports",
        Origin("HTTP", "Example.COM", 0) == "http://example.com:80" &&
            Origin("https", "cdn.example", 0) == "https://cdn.example:443" &&
            Origin("https", "cdn.example", 8443) == "https://cdn.example:8443" &&
            OriginOf(CURL("dav://nas.local/a.iso")) == "http://nas.local:80",
        Origin("HTTP", "Example.COM", 0) + ", " + Origin("https", "cdn.example", 0) + ", " +
            OriginOf(CURL("dav://nas.local/a.iso")));

  Check("credential-names",
        IsCredential("Authorization") && IsCredential("authorization") && IsCredential("!Authorization") &&
            IsCredential("COOKIE") && IsCredential("cookie") && IsCredential("!cookie") &&
            !IsCredential("User-Agent") && !IsCredential("X-Api-Key") && !IsCredential("Cookies") &&
            !IsCredential("!Referer") && !IsCredential("") && !IsCredential("auth"),
        "a name is taken wrongly");

  Check("options-without-credentials",
        WithoutCredentials(OPTIONS) == WITHOUT && WithoutCredentials("") == "" &&
            WithoutCredentials("%41uthorization=x&a=b") == "a=b" && WithoutCredentials("a=b&") == "a=b" &&
            WithoutCredentials("Cookie") == "" && WithoutCredentials("seekable=0") == "seekable=0",
        "'" + WithoutCredentials(OPTIONS) + "', '" + WithoutCredentials("%41uthorization=x&a=b") + "'");

  {
    CHttpSourceMemory::Clear();
    const CURL from("https://user:secret@api.example/play/1|" + OPTIONS);
    CURL to("https://api.example/files/movie.iso");
    const bool left = CarryOver(from, to);
    Check("same-server-carries-all",
          !left && to.GetProtocolOptions() == OPTIONS && to.GetUserName() == "user" &&
              to.GetPassWord() == "secret" && Kept(OriginOf(from)) == "(none)",
          to.Get() + (left ? " (said left out)" : ""));
  }

  {
    CHttpSourceMemory::Clear();
    const CURL from("https://user:secret@api.example/play/1|" + OPTIONS);
    CURL to("https://cdn.other/t/abcdef/movie.iso");
    const bool left = CarryOver(from, to);
    Check("other-host-leaves-credentials-out",
          left && to.GetProtocolOptions() == WITHOUT && to.GetUserName().empty() && to.GetPassWord().empty() &&
              Kept("https://api.example:443") == from.Get() && Kept(OriginOf(to)) == "(none)",
          to.Get() + ", kept for api.example: " + Kept("https://api.example:443"));
  }

  {
    CHttpSourceMemory::Clear();
    const CURL from("http://api.example/play/1|Authorization=Basic%20eA");
    CURL toPort("http://api.example:8080/movie.iso");
    CURL toScheme("https://api.example/movie.iso");
    const bool leftPort = CarryOver(from, toPort);
    const bool leftScheme = CarryOver(from, toScheme);
    Check("other-port-or-scheme-is-another-server",
          leftPort && leftScheme && toPort.GetProtocolOptions().empty() && toScheme.GetProtocolOptions().empty(),
          toPort.Get() + ", " + toScheme.Get());
  }

  {
    CHttpSourceMemory::Clear();
    const CURL from("https://api.example/play/1|User-Agent=Kodi&Referer=r");
    CURL to("https://cdn.other/movie.iso");
    const bool left = CarryOver(from, to);
    Check("no-credentials-carries-the-options",
          !left && to.GetProtocolOptions() == "User-Agent=Kodi&Referer=r" &&
              Kept("https://api.example:443") == "(none)",
          to.Get() + (left ? " (said left out)" : ""));
  }

  {
    CHttpSourceMemory::Clear();
    for (int i = 0; i <= static_cast<int>(CHttpSourceMemory::MAX_CREDENTIALS); i++)
      CHttpSourceMemory::RememberCredentials("https://s" + std::to_string(i) + ".example:443",
                                             "https://s" + std::to_string(i) + ".example/|cookie=" +
                                                 std::to_string(i));
    CHttpSourceMemory::RememberCredentials("https://s5.example:443", "https://s5.example/|cookie=new");
    Check("kept-credentials-bounded-and-latest",
          Kept("https://s0.example:443") == "(none)" && Kept("https://s1.example:443") != "(none)" &&
              Kept("https://s5.example:443") == "https://s5.example/|cookie=new",
          "s0: " + Kept("https://s0.example:443") + ", s5: " + Kept("https://s5.example:443"));
  }

  if (g_failed == 0)
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  else
    std::printf("NOT PASSED: %d of %d failed\n", g_failed, g_checks);
  return g_failed == 0 ? 0 : 1;
}
