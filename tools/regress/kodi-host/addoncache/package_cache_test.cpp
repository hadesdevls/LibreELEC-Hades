/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
// package_cache_test.cpp <nothing>: when a package of the add-on cache that its repository gave no digest for is
// installed as it is (addons/PackageCacheMark.h): only for the add-on, version, repository and address it was fetched
// for, and while it is the same file; never with no mark (a package from before, or of another add-on), a digest of a
// repository, or a mark of another add-on, version, repository, address or file; and no two sources given the same
// mark. One line per check, "ok: <check>" or "FAIL: <check>: <why>", then "ALL PASSED: <n> of <n>" or "FAILED (<n>)".
#include "addons/PackageCacheMark.h"

#include <cstdio>
#include <functional>
#include <string>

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

using ADDON::PACKAGE_CACHE::Mark;
using ADDON::PACKAGE_CACHE::MayReuse;
using ADDON::PACKAGE_CACHE::Source;

const Source asked{"plugin.video.example", "1.2.3", "repository.example",
                   "https://example.org/zips/plugin.video.example/plugin.video.example-1.2.3.zip"};

Source With(const std::function<void(Source&)>& change)
{
  Source source = asked;
  change(source);
  return source;
}
} // namespace

int main()
{
  // two digests of SHA-256 in hexadecimal, as CUtil::GetFileDigest() gives them
  const std::string sha = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08";
  const std::string otherSha = "60303ae22b998861bce3b28f33eec1be758a213c86c93c076dbe9f558c11c752";
  const std::string kept = Mark(asked, sha);

  // ---- the package that was fetched for this: installed as it is, as before
  Check(!kept.empty(), "a package fetched without a digest is given a mark", "no mark");
  Check(MayReuse(kept, asked, sha),
        "the same add-on, version, repository, address and file: installed as it is", kept);
  Check(Mark(asked, sha) == kept, "the same package is given the same mark each time", Mark(asked, sha));
  Check(kept.rfind("hades-fetched:1 ", 0) == 0 && kept.size() > sha.size(),
        "a mark is never taken for a digest of a repository (the versions to go back to are the packages whose "
        "digest is that of the file)",
        kept);

  // ---- anything else: fetched again
  Check(!MayReuse(kept, With([](Source& s) { s.id = "plugin.video.other"; }), sha),
        "another add-on with a package of that name: fetched again", "installed as it is");
  Check(!MayReuse(kept, With([](Source& s) { s.version = "1.2.4"; }), sha),
        "another version: fetched again", "installed as it is");
  Check(!MayReuse(kept, With([](Source& s) { s.repository = "repository.other"; }), sha),
        "the same add-on and version from another repository: fetched again", "installed as it is");
  Check(!MayReuse(kept, With([](Source& s) { s.repository.clear(); }), sha),
        "the same add-on and version, not from a repository: fetched again", "installed as it is");
  Check(!MayReuse(kept,
                  With([](Source& s)
                       { s.location = "https://mirror.example.net/plugin.video.example-1.2.3.zip"; }),
                  sha),
        "another address with the same file name: fetched again", "installed as it is");
  Check(!MayReuse(kept, asked, otherSha), "the file changed since it was fetched: fetched again",
        "installed as it is");
  Check(!MayReuse(kept, asked, ""), "a file whose digest could not be read: fetched again",
        "installed as it is");
  Check(!MayReuse("", asked, sha),
        "no mark kept (a package from before, or one kept for another add-on): fetched again",
        "installed as it is");
  Check(!MayReuse(sha, asked, sha), "a digest that a repository gave is not a mark: fetched again",
        "installed as it is");

  // ---- a source that cannot be told: never a mark, never installed as it is
  Check(Mark(With([](Source& s) { s.id.clear(); }), sha).empty(), "no add-on: no mark",
        Mark(With([](Source& s) { s.id.clear(); }), sha));
  Check(Mark(With([](Source& s) { s.version.clear(); }), sha).empty(), "no version: no mark",
        Mark(With([](Source& s) { s.version.clear(); }), sha));
  Check(Mark(With([](Source& s) { s.location.clear(); }), sha).empty(), "no address: no mark",
        Mark(With([](Source& s) { s.location.clear(); }), sha));
  Check(Mark(asked, "").empty(), "no digest of the file: no mark", Mark(asked, ""));
  {
    const Source noId = With([](Source& s) { s.id.clear(); });
    Check(!MayReuse(Mark(noId, sha), noId, sha), "a source that gives no mark is never installed as it is",
          "installed as it is");
  }
  Check(!Mark(With([](Source& s) { s.repository.clear(); }), sha).empty(),
        "no repository: a mark all the same (a package installed from an address of its own)", "no mark");

  // ---- no two sources given the same mark: a value that holds the name of the field after it
  {
    const Source a = With([](Source& s) { s.id = "plugin.a version:1"; s.version = "2"; });
    const Source b = With([](Source& s) { s.id = "plugin.a"; s.version = "1 version:2"; });
    Check(Mark(a, sha) != Mark(b, sha) && !MayReuse(Mark(a, sha), b, sha),
          "a value that holds the next field: another mark", Mark(a, sha) + " | " + Mark(b, sha));
  }

  if (failed)
    std::printf("FAILED (%d)\n", failed);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failed ? 1 : 0;
}
