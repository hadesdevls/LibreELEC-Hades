/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * knownredirect_test.cpp: where a disc image is read without asking its address again
 * (CHttpSourceMemory::FindRecentRedirect(), with the HttpSourceMemory.cpp of the tree). Kodi opens a disc image again
 * each time it reads its volume after a pause, and the address of an add-on's image is its resolver, which redirects
 * to a CDN: CCurlFile takes where the address led for a moment (knownredirect_src_check.py checks how). What it takes
 * is the latest of what was learned of the address, only if that is a redirect (not that the address was reached as
 * it is), not older than the age asked, found by the address with or without the options Kodi adds after '|'; and
 * finding it does not make it newer, so that the address itself is asked again once that age is over. Prints one line
 * a check, "FAIL: <check>: <what>" for each failed one, and "ALL PASSED: <n> of <n>".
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

std::string Found(const std::string& url, std::chrono::steady_clock::duration maxAge)
{
  const auto found = CHttpSourceMemory::FindRecentRedirect(url, maxAge);
  return found.has_value() ? found->target : "(none)";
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

  CHttpSourceMemory::RememberRedirect(RESOLVER + "a.iso", CDN + "a.iso?t=1", "application/octet-stream");
  Check("redirect-taken", Found(RESOLVER + "a.iso", 30s) == CDN + "a.iso?t=1", Found(RESOLVER + "a.iso", 30s));

  Check("address-with-options",
        Found(RESOLVER + "a.iso|User-Agent=Kodi&Authorization=Bearer%20x", 30s) == CDN + "a.iso?t=1",
        Found(RESOLVER + "a.iso|User-Agent=Kodi&Authorization=Bearer%20x", 30s));

  Check("other-address", Found(RESOLVER + "b.iso", 30s) == "(none)", Found(RESOLVER + "b.iso", 30s));

  CHttpSourceMemory::RememberDirect(RESOLVER + "c.iso", "application/octet-stream");
  Check("reached-as-it-is-not-taken", Found(RESOLVER + "c.iso", 30s) == "(none)",
        Found(RESOLVER + "c.iso", 30s));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "d.iso", CDN + "d.iso?t=1", "");
  Later();
  CHttpSourceMemory::RememberDirect(RESOLVER + "d.iso", "");
  Check("reached-as-it-is-after-a-redirect", Found(RESOLVER + "d.iso", 30s) == "(none)",
        Found(RESOLVER + "d.iso", 30s));

  CHttpSourceMemory::RememberDirect(RESOLVER + "e.iso", "");
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "e.iso", CDN + "e.iso?t=1", "");
  Check("redirect-after-reached-as-it-is", Found(RESOLVER + "e.iso", 30s) == CDN + "e.iso?t=1",
        Found(RESOLVER + "e.iso", 30s));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "f.iso", CDN + "f.iso?t=1", "");
  Later();
  CHttpSourceMemory::RememberRedirect(RESOLVER + "f.iso", CDN + "f.iso?t=2", "");
  Check("latest-redirect", Found(RESOLVER + "f.iso", 30s) == CDN + "f.iso?t=2", Found(RESOLVER + "f.iso", 30s));

  CHttpSourceMemory::RememberRedirect(RESOLVER + "g.iso", CDN + "g.iso?t=1", "");
  std::this_thread::sleep_for(50ms);
  Check("older-than-the-age", Found(RESOLVER + "g.iso", 20ms) == "(none)" &&
                                  Found(RESOLVER + "g.iso", 30s) == CDN + "g.iso?t=1",
        Found(RESOLVER + "g.iso", 20ms) + ", " + Found(RESOLVER + "g.iso", 30s));

  // found again and again within the age: it does not become newer, the address is asked once the age is over
  CHttpSourceMemory::RememberRedirect(RESOLVER + "h.iso", CDN + "h.iso?t=1", "");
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

  if (g_failed)
  {
    std::printf("SOME FAILED: %d of %d\n", g_failed, g_checks);
    return 1;
  }
  std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return 0;
}
