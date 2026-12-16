/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * knownredirect_test.cpp: where a disc image is read without asking its address again
 * (CHttpSourceMemory::FindRecentRedirect(), with the HttpSourceMemory.cpp of the tree). Kodi opens a disc image again
 * each time it reads its volume after a pause, and the address of an add-on's image is its resolver, which redirects
 * to a CDN: CCurlFile takes where the address led for a moment (knownredirect_src_check.py checks how). What it takes
 * is the latest of what was learned of the address, only if that is a redirect (not that the address was reached as
 * it is), not older than the age asked, found by the address with or without the options Kodi adds after '|'; and
 * finding it does not make it newer, so that the address itself is asked again once that age is over.
 * (2.0) What is learned of an address is taken by a request with the same credentials only (their fingerprint,
 * CHttpSourceMemory::Fingerprint()): another session asking the same address never reads where it led for the first,
 * and a request without credentials finds what was learned without them, as before. The same for the stream factory
 * (FindByOrigin()) and for the address a refused one came from (FindByTarget(): with credentials, a redirect asked
 * with the same; without, the latest, unless redirects of other credentials led there too).
 * Prints one line a check, "FAIL: <check>: <what>" for each failed one, and "ALL PASSED: <n> of <n>".
 */
#include "filesystem/HttpSourceMemory.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

using namespace XFILE;
using namespace std::chrono_literals;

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

std::string Found(const std::string& url,
                  std::chrono::steady_clock::duration maxAge,
                  const std::string& fingerprint = "")
{
  const auto found = CHttpSourceMemory::FindRecentRedirect(url, maxAge, fingerprint);
  return found.has_value() ? found->target : "(none)";
}

std::string Origin(const std::string& target, const std::string& fingerprint)
{
  const auto found = CHttpSourceMemory::FindByTarget(target, fingerprint);
  return found.has_value() ? found->origin : "(none)";
}

// the steady clock moves on before the next record (each record is newer than the one before)
void Later()
{
  std::this_thread::sleep_for(5ms);
}

const std::string RESOLVER = "http://resolver.example:8080/play/";
const std::string CDN = "https://cdn.example/f/";
} // namespace

int main()
{
  CHttpSourceMemory::Clear();

  CHttpSourceMemory::RememberRedirect(RESOLVER + "a.iso", CDN + "a.iso?t=1", "application/octet-stream", "");
  Check("redirect-taken", Found(RESOLVER + "a.iso", 30s) == CDN + "a.iso?t=1", Found(RESOLVER + "a.iso", 30s));

  Check("address-with-options",
        Found(RESOLVER + "a.iso|User-Agent=Kodi&Referer=https%3A%2F%2Fapp.example", 30s) == CDN + "a.iso?t=1",
        Found(RESOLVER + "a.iso|User-Agent=Kodi&Referer=https%3A%2F%2Fapp.example", 30s));

  Check("other-address", Found(RESOLVER + "b.iso", 30s) == "(none)", Found(RESOLVER + "b.iso", 30s));

  CHttpSourceMemory::RememberDirect(RESOLVER + "c.iso", "application/octet-stream", "");
  Check("reached-as-it-is-not-taken", Found(RESOLVER + "c.iso", 30s) == "(none)",
        Found(RESOLVER + "c.iso", 30s));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "d.iso", CDN + "d.iso?t=1", "", "");
  Later();
  CHttpSourceMemory::RememberDirect(RESOLVER + "d.iso", "", "");
  Check("reached-as-it-is-after-a-redirect", Found(RESOLVER + "d.iso", 30s) == "(none)",
        Found(RESOLVER + "d.iso", 30s));

  CHttpSourceMemory::RememberDirect(RESOLVER + "e.iso", "", "");
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "e.iso", CDN + "e.iso?t=1", "", "");
  Check("redirect-after-reached-as-it-is", Found(RESOLVER + "e.iso", 30s) == CDN + "e.iso?t=1",
        Found(RESOLVER + "e.iso", 30s));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "f.iso", CDN + "f.iso?t=1", "", "");
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "f.iso", CDN + "f.iso?t=2", "", "");
  Check("latest-redirect", Found(RESOLVER + "f.iso", 30s) == CDN + "f.iso?t=2", Found(RESOLVER + "f.iso", 30s));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "g.iso", CDN + "g.iso?t=1", "", "");
  std::this_thread::sleep_for(50ms);
  Check("older-than-the-age", Found(RESOLVER + "g.iso", 20ms) == "(none)" &&
                                  Found(RESOLVER + "g.iso", 30s) == CDN + "g.iso?t=1",
        Found(RESOLVER + "g.iso", 20ms) + ", " + Found(RESOLVER + "g.iso", 30s));

  // found again and again within the age: it does not become newer, the address is asked once the age is over
  CHttpSourceMemory::RememberRedirect(RESOLVER + "h.iso", CDN + "h.iso?t=1", "", "");
  bool always = true;
  for (int i = 0; i < 4; i++)
  {
    always = always && Found(RESOLVER + "h.iso", 200ms) == CDN + "h.iso?t=1";
    std::this_thread::sleep_for(20ms);
  }
  std::this_thread::sleep_for(250ms);
  Check("finding-it-does-not-make-it-newer", always && Found(RESOLVER + "h.iso", 200ms) == "(none)",
        std::string(always ? "found within the age" : "not found within the age") + ", then " +
            Found(RESOLVER + "h.iso", 200ms));

  // ---- (2.0) sessions: two accounts of an add-on (two sets of credentials) asking the same address
  const std::string A = CHttpSourceMemory::Fingerprint("authorization:8:Bearer a\n");
  const std::string B = CHttpSourceMemory::Fingerprint("authorization:8:Bearer b\n");
  Check("fingerprints-of-two-sessions", !A.empty() && !B.empty() && A != B &&
                                            A == CHttpSourceMemory::Fingerprint("authorization:8:Bearer a\n"),
        "the same credentials give another fingerprint, or two credentials the same");

  CHttpSourceMemory::RememberRedirect(RESOLVER + "s.iso", CDN + "s.iso?t=a", "", A);
  Check("same-credentials-taken", Found(RESOLVER + "s.iso", 30s, A) == CDN + "s.iso?t=a",
        Found(RESOLVER + "s.iso", 30s, A));
  Check("other-credentials-not-taken", Found(RESOLVER + "s.iso", 30s, B) == "(none)",
        Found(RESOLVER + "s.iso", 30s, B));
  Check("without-credentials-not-taken-with-them", Found(RESOLVER + "s.iso", 30s) == "(none)",
        Found(RESOLVER + "s.iso", 30s));
  CHttpSourceMemory::RememberRedirect(RESOLVER + "n.iso", CDN + "n.iso?t=0", "", "");
  Check("with-credentials-not-taken-without", Found(RESOLVER + "n.iso", 30s, A) == "(none)",
        Found(RESOLVER + "n.iso", 30s, A));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "t.iso", CDN + "t.iso?t=a", "", A);
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "t.iso", CDN + "t.iso?t=b", "", B);
  Check("each-session-its-own",
        Found(RESOLVER + "t.iso", 30s, A) == CDN + "t.iso?t=a" &&
            Found(RESOLVER + "t.iso", 30s, B) == CDN + "t.iso?t=b",
        Found(RESOLVER + "t.iso", 30s, A) + ", " + Found(RESOLVER + "t.iso", 30s, B));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "u.iso", CDN + "u.iso?t=a", "", A);
  Later();
  CHttpSourceMemory::RememberDirect(RESOLVER + "u.iso", "", B);
  Check("reached-as-it-is-of-another-session",
        Found(RESOLVER + "u.iso", 30s, A) == CDN + "u.iso?t=a" && Found(RESOLVER + "u.iso", 30s, B) == "(none)",
        Found(RESOLVER + "u.iso", 30s, A) + ", " + Found(RESOLVER + "u.iso", 30s, B));

  // the stream factory (DVDFactoryInputStream.cpp) asks the same memory where the address led a moment ago
  const auto factoryA = CHttpSourceMemory::FindByOrigin(RESOLVER + "s.iso", 30s, A);
  Check("factory-same-credentials-only",
        factoryA.has_value() && factoryA->target == CDN + "s.iso?t=a" &&
            !CHttpSourceMemory::FindByOrigin(RESOLVER + "s.iso", 30s, B).has_value() &&
            !CHttpSourceMemory::FindByOrigin(RESOLVER + "s.iso", 30s, "").has_value(),
        factoryA.has_value() ? factoryA->target : "(none)");

  // where a refused address came from (CCurlFile::Open() and AfterRefusal())
  const auto fromA = CHttpSourceMemory::FindByTarget(CDN + "t.iso?t=a", A);
  Check("target-same-credentials",
        fromA.has_value() && fromA->origin == CHttpSourceMemory::Key(RESOLVER + "t.iso") && fromA->fingerprint == A &&
            Origin(CDN + "t.iso?t=a", B) == "(none)",
        Origin(CDN + "t.iso?t=a", A) + ", " + Origin(CDN + "t.iso?t=a", B));
  const auto fromNone = CHttpSourceMemory::FindByTarget(CDN + "t.iso?t=a", "");
  Check("target-without-credentials-one-session",
        fromNone.has_value() && fromNone->origin == CHttpSourceMemory::Key(RESOLVER + "t.iso") &&
            fromNone->fingerprint == A,
        Origin(CDN + "t.iso?t=a", ""));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "v.iso", CDN + "shared.iso", "", A);
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "w.iso", CDN + "shared.iso", "", B);
  Check("target-of-two-sessions",
        Origin(CDN + "shared.iso", "") == "(none)" &&
            Origin(CDN + "shared.iso", A) == CHttpSourceMemory::Key(RESOLVER + "v.iso") &&
            Origin(CDN + "shared.iso", B) == CHttpSourceMemory::Key(RESOLVER + "w.iso"),
        Origin(CDN + "shared.iso", "") + ", " + Origin(CDN + "shared.iso", A) + ", " +
            Origin(CDN + "shared.iso", B));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "x1.iso", CDN + "one.iso", "", A);
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "x2.iso", CDN + "one.iso", "", A);
  Check("target-one-session-latest", Origin(CDN + "one.iso", "") == CHttpSourceMemory::Key(RESOLVER + "x2.iso"),
        Origin(CDN + "one.iso", ""));

  if (g_failed)
  {
    std::printf("SOME FAILED: %d of %d\n", g_failed, g_checks);
    return 1;
  }
  std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return 0;
}
