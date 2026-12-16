/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * credentials_test.cpp: the credentials of an address go to its own server only (CredentialOrigin.h, with the
 * HttpSourceMemory.cpp of the tree). An address of an add-on may carry a user and a password, and the options
 * Authorization and Cookie; where a redirect sends it to another server (another scheme, host or port, as libcurl
 * compares them before it sends credentials on a redirect), the address it led to gets its other options (the user
 * agent, the referer, the headers of the add-on) and not the credentials, which are kept for the first address (2.0:
 * that address as CCurlFile asks for it, AddressAsAsked(), and no other address of its server; and for the same
 * credentials only, by their fingerprint, FingerprintOf(): a request for that address with other credentials, another
 * session, never gets them); on the same server, all of it. The fingerprint is the same for the same credentials
 * however the address is written, another for any other, none without credentials, and it is not the credentials.
 * Prints one line a check, "FAIL: <check>: <what>" for each failed one, and "ALL PASSED: <n> of <n>".
 */
#include "filesystem/CredentialOrigin.h"
#include "filesystem/HttpSourceMemory.h"
#include "utils/Digest.h"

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

std::string Kept(const std::string& address, const std::string& fingerprint)
{
  const auto kept = CHttpSourceMemory::FindCredentials(address, fingerprint);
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
              to.GetPassWord() == "secret" && Kept(AddressAsAsked(from), FingerprintOf(from)) == "(none)",
          to.Get() + (left ? " (said left out)" : ""));
  }

  {
    CHttpSourceMemory::Clear();
    const CURL from("https://user:secret@api.example/play/1|" + OPTIONS);
    const std::string session = FingerprintOf(from);
    CURL to("https://cdn.other/t/abcdef/movie.iso");
    const bool left = CarryOver(from, to);
    Check("other-host-leaves-credentials-out",
          left && to.GetProtocolOptions() == WITHOUT && to.GetUserName().empty() && to.GetPassWord().empty() &&
              Kept("https://api.example/play/1", session) == from.Get() &&
              Kept(AddressAsAsked(to), session) == "(none)" &&
              Kept("https://api.example/play/2", session) == "(none)" &&
              Kept("https://api.example:443", session) == "(none)",
          to.Get() + ", kept for https://api.example/play/1: " + Kept("https://api.example/play/1", session) +
              ", for another address of its server: " + Kept("https://api.example/play/2", session));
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
          !left && to.GetProtocolOptions() == "User-Agent=Kodi&Referer=r" && FingerprintOf(from).empty() &&
              Kept("https://api.example/play/1", FingerprintOf(from)) == "(none)",
          to.Get() + (left ? " (said left out)" : ""));
  }

  {
    CHttpSourceMemory::Clear();
    const std::string session = CHttpSourceMemory::Fingerprint("cookie:1:x\n");
    for (int i = 0; i <= static_cast<int>(CHttpSourceMemory::MAX_CREDENTIALS); i++)
      CHttpSourceMemory::RememberCredentials("https://s" + std::to_string(i) + ".example/", session,
                                             "https://s" + std::to_string(i) + ".example/|cookie=" +
                                                 std::to_string(i));
    CHttpSourceMemory::RememberCredentials("https://s5.example/", session, "https://s5.example/|cookie=new");
    Check("kept-credentials-bounded-and-latest",
          Kept("https://s0.example/", session) == "(none)" && Kept("https://s1.example/", session) != "(none)" &&
              Kept("https://s5.example/", session) == "https://s5.example/|cookie=new",
          "s0: " + Kept("https://s0.example/", session) + ", s5: " + Kept("https://s5.example/", session));
  }

  // (2.0) two addresses of one server, each with credentials of its own, both led to another server: each keeps
  // its own, and asking one again finds its own (they were kept for the server, the second in place of the first)
  {
    CHttpSourceMemory::Clear();
    const CURL first("https://one:p1@api.example/play/1|Authorization=Bearer%20a");
    const CURL second("https://api.example/play/2|Authorization=Bearer%20b&cookie=c%3D2");
    CURL toFirst("https://cdn.other/t/1/movie.mkv");
    CURL toSecond("https://cdn.other/t/2/movie.mkv");
    const bool leftFirst = CarryOver(first, toFirst);
    const bool leftSecond = CarryOver(second, toSecond);
    Check("each-address-keeps-its-own",
          leftFirst && leftSecond && Kept("https://api.example/play/1", FingerprintOf(first)) == first.Get() &&
              Kept("https://api.example/play/2", FingerprintOf(second)) == second.Get() &&
              Kept("https://api.example/play/3", FingerprintOf(first)) == "(none)",
          "play/1: " + Kept("https://api.example/play/1", FingerprintOf(first)) +
              ", play/2: " + Kept("https://api.example/play/2", FingerprintOf(second)));
  }

  // (2.0) the address as CCurlFile asks for it (ParseAndCorrectUrl()): the scheme translated, no options, no user
  // and password where it has both (libcurl is given them apart), a user alone kept, encoded as libcurl takes it;
  // the credentials of a redirect are kept for it, and found by it however the address was written
  {
    const std::string dav = AddressAsAsked(CURL("dav://user:pw@nas.local:8080/a b/\xc3\xa9.iso|User-Agent=x"));
    const std::string token = AddressAsAsked(CURL("https://tok@api.example/x?k=v|Authorization=Bearer%20a"));
    const std::string password = AddressAsAsked(CURL("https://:pw@api.example/x"));
    Check("address-as-asked",
          dav == "http://nas.local:8080/a%20b/%C3%A9.iso" && token == "https://tok@api.example/x?k=v" &&
              password == "https://:pw@api.example/x" && AddressAsAsked(CURL("https://api.example/x")) ==
                                                              "https://api.example/x",
          dav + ", " + token + ", " + password);
    CHttpSourceMemory::Clear();
    const CURL from("davs://user:pw@nas.local/a b.iso|Cookie=s%3D1");
    const std::string session = FingerprintOf(from);
    CURL to("https://cdn.other/a.iso");
    CarryOver(from, to);
    Check("kept-for-the-address-asked",
          Kept("https://nas.local/a%20b.iso", session) == from.Get() &&
              Kept("https://nas.local/a b.iso", session) == from.Get() &&
              Kept("davs://user:pw@nas.local/a b.iso", session) == "(none)",
          Kept("https://nas.local/a%20b.iso", session));
  }

  // ---- (2.0) the fingerprint of the credentials of an address: what the memory keeps in their place
  {
    const std::string one = FingerprintOf(CURL("https://u:p@api.example/play/1|Authorization=Bearer%20tok1&"
                                               "User-Agent=a&cookie=sid%3D42"));
    const std::string same = FingerprintOf(CURL("https://u:p@cdn.other/other.iso|!Cookie=sid=42&Referer=r&"
                                                "!authorization=Bearer+tok1"));
    Check("fingerprint-same-credentials", !one.empty() && one == same,
          "the same user, password, Authorization and cookie, written otherwise, give two fingerprints");
    const std::string tok2 = FingerprintOf(CURL("https://u:p@api.example/play/1|Authorization=Bearer%20tok2&"
                                                "cookie=sid%3D42"));
    const std::string user2 = FingerprintOf(CURL("https://u2:p@api.example/play/1|Authorization=Bearer%20tok1&"
                                                 "cookie=sid%3D42"));
    const std::string asCookie = FingerprintOf(CURL("https://api.example/x|Cookie=x"));
    const std::string asAuthorization = FingerprintOf(CURL("https://api.example/x|Authorization=x"));
    const std::string userAb = FingerprintOf(CURL("https://ab@api.example/x"));
    const std::string userAPasswordB = FingerprintOf(CURL("https://a:b@api.example/x"));
    Check("fingerprint-other-credentials",
          one != tok2 && one != user2 && asCookie != asAuthorization && userAb != userAPasswordB &&
              !tok2.empty() && !user2.empty() && !asCookie.empty() && !userAb.empty(),
          "other credentials give the same fingerprint");
    const CURL none("https://api.example/play/1|User-Agent=Kodi&X-Api-Key=k&Referer=r");
    Check("fingerprint-none-without-credentials", CredentialsOf(none).empty() && FingerprintOf(none).empty(),
          "'" + CredentialsOf(none) + "'");
    const CURL secret("https://api.example/play/1|Authorization=Bearer%20secret123");
    const std::string fingerprint = FingerprintOf(secret);
    Check("fingerprint-is-not-the-credentials",
          fingerprint.find("secret123") == std::string::npos && fingerprint != CredentialsOf(secret) &&
              fingerprint != KODI::UTILITY::CDigest::Calculate(KODI::UTILITY::CDigest::Type::SHA256,
                                                               CredentialsOf(secret)),
          "the fingerprint shows the credentials, or is their digest alone (no key of this run)");
  }

  // (2.0) credentials kept for an address are taken by a request with the same credentials only
  {
    CHttpSourceMemory::Clear();
    const CURL a("https://api.example/play/1|Authorization=Bearer%20a");
    const CURL b("https://api.example/play/1|Authorization=Bearer%20b");
    CURL toA("https://cdn.other/t/a/movie.iso");
    CarryOver(a, toA);
    Check("kept-for-its-session-only",
          Kept("https://api.example/play/1", FingerprintOf(a)) == a.Get() &&
              Kept("https://api.example/play/1", FingerprintOf(b)) == "(none)" &&
              Kept("https://api.example/play/1", "") == "(none)",
          "another session: " + Kept("https://api.example/play/1", FingerprintOf(b)));
    CURL toB("https://cdn.other/t/b/movie.iso");
    CarryOver(b, toB);
    Check("kept-for-each-session",
          Kept("https://api.example/play/1", FingerprintOf(a)) == a.Get() &&
              Kept("https://api.example/play/1", FingerprintOf(b)) == b.Get(),
          Kept("https://api.example/play/1", FingerprintOf(a)) + ", " +
              Kept("https://api.example/play/1", FingerprintOf(b)));
    CHttpSourceMemory::RememberCredentials("https://x.example/a", "", "https://x.example/a|cookie=1");
    Check("kept-never-without-fingerprint", Kept("https://x.example/a", "") == "(none)",
          Kept("https://x.example/a", ""));
  }

  if (g_failed == 0)
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  else
    std::printf("NOT PASSED: %d of %d failed\n", g_failed, g_checks);
  return g_failed == 0 ? 0 : 1;
}
