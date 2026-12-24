#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""A name of a server that waited in vain for the name server is not asked for again for a minute.

CUnansweredNames and CSMB::GetResolvedUrl() are Kodi's own text, with a clock of the test and a name
cache whose looks take what the test says. Each broken copy has to fail.
"""

from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(sys.argv[1]) / "xbmc/platform/posix/filesystem"
names = (root / "UnansweredNames.h").read_text()
source = (root / "SMBFile.cpp").read_text()
start = source.index("\nCURL CSMB::GetResolvedUrl(")
resolve = source[start:source.index("\n}\n", start) + 3]

code = r"""
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>
struct TestClock
{
  using duration = std::chrono::milliseconds;
  using rep = duration::rep;
  using period = duration::period;
  using time_point = std::chrono::time_point<TestClock>;
  static constexpr bool is_steady = true;
  static inline time_point value{std::chrono::hours(1)};
  static time_point now() { return value; }
};
//NAMES
struct CURL
{
  std::string host;
  const std::string& GetHostName() const { return host; }
  void SetHostName(const std::string& h) { host = h; }
};
struct CDNSNameCache
{
  std::map<std::string, std::string> cached, known;
  std::chrono::milliseconds takes{0};
  int asked = 0;
  bool GetCached(const std::string& name, std::string& address) const
  {
    if (!cached.contains(name))
      return false;
    address = cached.at(name);
    return true;
  }
  bool Lookup(const std::string& name, std::string& address)
  {
    if (GetCached(name, address))
      return true;
    ++asked;
    TestClock::value += takes;
    if (!known.contains(name))
      return false;
    address = known.at(name);
    return true;
  }
};
struct CServiceBroker
{
  static inline std::shared_ptr<CDNSNameCache> names = std::make_shared<CDNSNameCache>();
  static std::shared_ptr<CDNSNameCache> GetDNSNameCache() { return names; }
};
struct CSMB { static CURL GetResolvedUrl(const CURL& url); };
using namespace XFILE;
//RESOLVE

int checks = 0, failed = 0;
void Check(bool good, const char* what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  std::printf("FAIL %s\n", what);
}
std::string Of(const char* name) { return CSMB::GetResolvedUrl({name}).host; }

int main()
{
  using namespace std::chrono_literals;
  auto& dns = *CServiceBroker::names;
  dns.takes = 10s;
  Check(Of("nas") == "nas" && dns.asked == 1, "a name without an answer stays as it is");
  Check(Of("nas") == "nas" && Of("nas") == "nas" && dns.asked == 1, "and is not asked for again");
  Check(Of("other") == "other" && dns.asked == 2, "another name is");
  dns.cached["nas"] = "192.168.1.5";
  Check(Of("nas") == "192.168.1.5" && dns.asked == 2, "unless its address is known by then");
  dns.cached.clear();
  TestClock::value += 49s; // (a minute, but for the 10 s of the other name)
  Check(Of("nas") == "nas" && dns.asked == 2, "for a minute");
  TestClock::value += 2s;
  dns.known["nas"] = "192.168.1.5";
  Check(Of("nas") == "192.168.1.5" && dns.asked == 3, "after it, it is");
  Check(Of("nas") == "192.168.1.5" && dns.asked == 4, "an answer that took long is one");

  dns.takes = 20ms;
  Check(Of("off") == "off" && Of("off") == "off" && dns.asked == 6,
        "a name that the network does not know is asked for each time");
  dns.known["off"] = "192.168.1.6";
  Check(Of("off") == "192.168.1.6", "and is there as soon as the server is on");
  CServiceBroker::names.reset();
  Check(Of("nas") == "nas", "nothing without a name cache");
  if (!failed)
    std::printf("PASS %d checks of the names without an answer\n", checks);
  return failed != 0;
}
"""

names = names[names.index("namespace XFILE"):].replace("std::chrono::steady_clock", "TestClock")

BROKEN = (
    ("asked for each time", "if (unanswered.Has(name, from))", "if (false)"),
    ("nor the cache", "found = names->GetCached(name, resolvedHostName);", "found = false;"),
    ("for ever", "if (now < it->second)", "if (true)"),
    ("not for a minute", "LEFT{60}", "LEFT{30}"),
    ("one that is not known too", "!found && to - from >= WAITED", "!found"),
    ("one with an answer too", "!found && to - from >= WAITED", "to - from >= WAITED"),
    ("every name", "m_until[name] = to + LEFT;", 'm_until[name] = m_until["other"] = to + LEFT;'),
)


def run(directory, name, names, resolve):
    exe = Path(directory) / name
    text = code.replace("//NAMES", names).replace("//RESOLVE", resolve)
    subprocess.run(["g++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-x", "c++", "-", "-o", exe],
                   input=text, text=True, check=True, capture_output=True)
    return subprocess.run([exe], timeout=20, text=True, capture_output=True)


with tempfile.TemporaryDirectory() as directory:
    result = run(directory, "whole", names, resolve)
    print(result.stdout, end="")
    if result.returncode:
        sys.exit(1)
    caught = 0
    for number, (name, old, new) in enumerate(BROKEN):
        assert (names + resolve).count(old) == 1, name
        broken = run(directory, "broken%d" % number, names.replace(old, new), resolve.replace(old, new))
        if broken.returncode == 1 and broken.stdout.startswith("FAIL "):
            caught += 1
        else:
            print("FAIL a broken copy passes: " + name)
    print("PASS %d of %d broken copies fail" % (caught, len(BROKEN)))
    sys.exit(caught != len(BROKEN))
