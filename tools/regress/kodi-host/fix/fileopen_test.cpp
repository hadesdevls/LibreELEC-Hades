/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * fileopen_test.cpp: a CFile whose opening failed can be opened again (File.cpp, CFile::Open()). The CFile of the
 * tree (File.cpp), with the CFileCache of the tree and its thread (FileCache.cpp, CacheStrategy.cpp, CircularCache.cpp)
 * and the reader of a disc image of the tree (UDFBlockInput.cpp), opens files whose implementation (the one that
 * CFileFactory::CreateLoader() gives, here a file of the test) opens, fails to open, throws, or hands over to another
 * implementation that fails (CRedirectException), in the order the test sets.
 * - fails-then-opens, throws-then-opens, redirect-fails-then-opens, cached-source-fails-then-opens: an Open() that
 *   failed, then an Open() of the same CFile that must open it and read it right (the reader of a disc image over the
 *   network opens its CFile again after a failure).
 * - failed-open-releases: the implementation of an Open() that failed is released at once, not when the CFile goes.
 * - open-refuses-second-open: a CFile that is open still refuses an Open() without READ_REOPEN, and stays readable.
 * - closed-then-fails-then-opens: open, close, fail, open: the CFile of a disc image that was closed while nothing read
 *   it (CUDFBlockInput::Suspend()).
 * - udf-image-read-after-failure: CUDFBlockInput: the image is opened, read, closed while nothing reads it, the server
 *   fails once when it is opened again for a read, and the next read must open it and read the right blocks.
 * - cached-position: whether a place of the file is in the cache (IOControl::CACHED_POSITION): what was just read, what
 *   the cache cannot hold yet, and a file without a cache, which does not say (-1).
 * Prints one line a check, "FAIL: <check>: <what>" for each failed one, and "ALL PASSED: <n> of <n>".
 */
#include "filesystem/Directory.h"
#include "filesystem/DirectoryCache.h"
#include "filesystem/File.h"
#include "filesystem/FileFactory.h"
#include "filesystem/IFile.h"
#include "filesystem/SpecialProtocol.h"
#include "filesystem/UDFBlockInput.h"
#include "platform/posix/ConvUtils.h"
#include "utils/BitstreamStats.h"
#include "utils/log.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

// --------------------------------------------------------------------------------------- what the tree's code names
std::string CSpecialProtocol::TranslatePath(const std::string& path)
{
  return path;
}

namespace
{
thread_local DWORD t_lastError = 0;
}
DWORD GetLastError()
{
  return t_lastError;
}
void SetLastError(DWORD error)
{
  t_lastError = error;
}

BitstreamStats::BitstreamStats(unsigned int)
{
}
void BitstreamStats::AddSampleBytes(unsigned int)
{
}
void BitstreamStats::Start()
{
}

// (the directory cache is never filled here: its lists are empty)
class CFileItemList
{
};
XFILE::CDirectoryCache::CDir::~CDir() = default;
XFILE::CDirectoryCache::CDirectoryCache() = default;
XFILE::CDirectoryCache::~CDirectoryCache() = default;
bool XFILE::CDirectoryCache::FileExists(const CURL&, bool& foundInCache)
{
  foundInCache = false;
  return false;
}
void XFILE::CDirectoryCache::AddFile(const CURL&)
{
}
void XFILE::CDirectoryCache::ClearFile(const CURL&)
{
}
XFILE::CDirectoryCache g_directoryCache;

bool XFILE::CDirectory::Create(const CURL&)
{
  return true;
}
bool XFILE::CDirectory::Create(const std::string&)
{
  return true;
}

// ------------------------------------------------------------------------------------------- the files of the test
namespace
{
// what the next implementation that CreateLoader() gives does when it is opened
enum class How
{
  OPENS,
  FAILS,
  THROWS,
  REDIRECT_FAILS, // throws a CRedirectException with an implementation that fails
};
std::deque<How> g_next;
int g_alive = 0; // implementations alive
int g_created = 0;

constexpr int64_t LENGTH = 8 * 1024 * 1024;
uint8_t ByteAt(int64_t pos)
{
  return static_cast<uint8_t>((pos * 7 + pos / 251) & 0xff);
}

class CTestFile : public XFILE::IFile
{
public:
  explicit CTestFile(How how) : m_how(how)
  {
    g_alive++;
    g_created++;
  }
  ~CTestFile() override { g_alive--; }

  bool Open(const CURL& url) override
  {
    switch (m_how)
    {
      case How::OPENS:
        m_open = true;
        m_pos = 0;
        return true;
      case How::FAILS:
        return false;
      case How::THROWS:
        throw 42;
      case How::REDIRECT_FAILS:
        throw new XFILE::CRedirectException(new CTestFile(How::FAILS), new CURL(url.Get()));
    }
    return false;
  }
  bool Exists(const CURL&) override { return true; }
  int Stat(const CURL&, struct __stat64*) override { return -1; }
  ssize_t Read(void* buffer, size_t size) override
  {
    if (!m_open)
      return -1;
    const int64_t n = std::min<int64_t>(static_cast<int64_t>(size), LENGTH - m_pos);
    if (n <= 0)
      return 0;
    auto* out = static_cast<uint8_t*>(buffer);
    for (int64_t i = 0; i < n; i++)
      out[i] = ByteAt(m_pos + i);
    m_pos += n;
    return static_cast<ssize_t>(n);
  }
  int64_t Seek(int64_t position, int whence) override
  {
    if (!m_open)
      return -1;
    const int64_t to = whence == SEEK_SET ? position : whence == SEEK_CUR ? m_pos + position : LENGTH + position;
    if (to < 0 || to > LENGTH)
      return -1;
    m_pos = to;
    return m_pos;
  }
  void Close() override { m_open = false; }
  int64_t GetPosition() override { return m_pos; }
  int64_t GetLength() override { return m_open ? LENGTH : 0; }
  int IoControl(XFILE::IOControl request, void*) override
  {
    return request == XFILE::IOControl::SEEK_POSSIBLE ? 1 : -1;
  }

private:
  How m_how;
  bool m_open = false;
  int64_t m_pos = 0;
};
} // namespace

XFILE::IFile* XFILE::CFileFactory::CreateLoader(const CURL&)
{
  if (g_next.empty())
    return nullptr;
  const How how = g_next.front();
  g_next.pop_front();
  return new CTestFile(how);
}

// ---------------------------------------------------------------------------------------------------- the checks
namespace
{
const std::string IMAGE = "http://server/movie.iso";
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

// the bytes of the file read from where the CFile is, and compared
bool ReadsRight(XFILE::CFile& file, int64_t from, size_t size)
{
  if (file.Seek(from, SEEK_SET) != from)
    return false;
  std::vector<uint8_t> data(size);
  size_t done = 0;
  while (done < size)
  {
    const ssize_t got = file.Read(data.data() + done, size - done);
    if (got <= 0)
      return false;
    done += static_cast<size_t>(got);
  }
  for (size_t i = 0; i < size; i++)
    if (data[i] != ByteAt(from + static_cast<int64_t>(i)))
      return false;
  return true;
}

bool LoggedAlreadyOpen()
{
  std::unique_lock lock(CLogStub::Lock());
  for (const auto& line : CLogStub::Lines())
    if (line.text.find("already open") != std::string::npos)
      return true;
  return false;
}

void ClearLog()
{
  std::unique_lock lock(CLogStub::Lock());
  CLogStub::Lines().clear();
}

// an Open() that fails as 'first' does, then an Open() of the same CFile that opens
void FailsThenOpens(const char* name, How first, unsigned int flags)
{
  ClearLog();
  g_next = {first, How::OPENS};
  XFILE::CFile file;
  const bool firstOpened = file.Open(IMAGE, flags);
  const bool secondOpened = file.Open(IMAGE, flags);
  const bool reads = secondOpened && ReadsRight(file, 3 * 1024 * 1024 + 17, 64 * 1024);
  Check(name, !firstOpened && secondOpened && reads && !LoggedAlreadyOpen(),
        std::string("first open ") + (firstOpened ? "opened" : "failed") + ", second open " +
            (secondOpened ? "opened" : "failed") + (LoggedAlreadyOpen() ? " (logged: already open)" : "") +
            ", read " + (reads ? "right" : "wrong"));
  file.Close();
}
} // namespace

int main()
{
  FailsThenOpens("fails-then-opens", How::FAILS, 0);
  FailsThenOpens("throws-then-opens", How::THROWS, 0);
  FailsThenOpens("redirect-fails-then-opens", How::REDIRECT_FAILS, 0);
  FailsThenOpens("cached-source-fails-then-opens", How::FAILS, XFILE::READ_CACHED);

  {
    g_next = {How::FAILS};
    XFILE::CFile file;
    const bool opened = file.Open(IMAGE);
    Check("failed-open-releases", !opened && g_alive == 0,
          std::to_string(g_alive) + " implementation(s) alive after an Open() that failed");
  }

  {
    ClearLog();
    g_next = {How::OPENS, How::OPENS};
    const int created = g_created;
    XFILE::CFile file;
    const bool first = file.Open(IMAGE);
    const bool second = file.Open(IMAGE);
    const bool reads = ReadsRight(file, 12345, 4096);
    Check("open-refuses-second-open",
          first && !second && reads && LoggedAlreadyOpen() && g_created - created == 1,
          std::string("first ") + (first ? "opened" : "failed") + ", second " + (second ? "opened" : "refused") +
              ", read " + (reads ? "right" : "wrong") + ", implementations created " +
              std::to_string(g_created - created));
    file.Close();
    g_next.clear();
  }

  {
    ClearLog();
    g_next = {How::OPENS, How::FAILS, How::OPENS};
    XFILE::CFile file;
    const bool a = file.Open(IMAGE);
    file.Close();
    const bool b = file.Open(IMAGE);
    const bool c = file.Open(IMAGE);
    const bool reads = c && ReadsRight(file, 7 * 1024 * 1024, 8192);
    Check("closed-then-fails-then-opens", a && !b && c && reads,
          std::string("opens ") + (a ? "1" : "0") + (b ? "1" : "0") + (c ? "1" : "0") + ", read " +
              (reads ? "right" : "wrong"));
    file.Close();
  }

  {
    // the image opened and read; closed while nothing reads it; the server fails once when it is opened again
    ClearLog();
    g_next = {How::OPENS};
    CUDFBlockInput input;
    udfread_block_input* bi = input.GetBlockInput(IMAGE);
    std::vector<uint8_t> block(2048);
    auto blockRight = [&block](uint32_t lba)
    {
      for (size_t i = 0; i < block.size(); i++)
        if (block[i] != ByteAt(static_cast<int64_t>(lba) * 2048 + static_cast<int64_t>(i)))
          return false;
      return true;
    };
    const int first = bi ? bi->read(bi, 16, block.data(), 1, 0) : -1;
    const bool firstRight = first == 1 && blockRight(16);
    input.Suspend();
    g_next = {How::FAILS, How::OPENS};
    // a block of another piece (128 KiB): the image must be read
    const int failed = bi ? bi->read(bi, 3000, block.data(), 1, 0) : -1;
    const int again = bi ? bi->read(bi, 3000, block.data(), 1, 0) : -1;
    const bool againRight = again == 1 && blockRight(3000);
    // a large read (not through the pieces) after that
    std::vector<uint8_t> large(64 * 2048);
    const int big = bi ? bi->read(bi, 1024, large.data(), 64, 0) : -1;
    bool bigRight = big == 64;
    for (size_t i = 0; bigRight && i < large.size(); i++)
      bigRight = large[i] == ByteAt(1024 * 2048 + static_cast<int64_t>(i));
    Check("udf-image-read-after-failure", bi && firstRight && failed < 0 && againRight && bigRight,
          std::string("block input ") + (bi ? "given" : "none") + ", first read " + std::to_string(first) +
              (firstRight ? " right" : " wrong") + ", read while the server fails " + std::to_string(failed) +
              ", next read " + std::to_string(again) + (againRight ? " right" : " wrong") + ", large read " +
              std::to_string(big) + (bigRight ? " right" : " wrong") +
              (LoggedAlreadyOpen() ? " (logged: already open)" : ""));
    if (bi)
      bi->close(bi);
  }

  {
    g_next = {How::OPENS, How::OPENS};
    XFILE::CFile cached, plain;
    const bool open = cached.Open("http://server/film.mkv", XFILE::READ_CACHED) && plain.Open(IMAGE);
    const bool reads = open && ReadsRight(cached, 0, 64 * 1024);
    const auto at = [](XFILE::CFile& file, int64_t position)
    { return file.IoControl(XFILE::IOControl::CACHED_POSITION, &position); };
    const int read = at(cached, 32 * 1024), end = at(cached, LENGTH - 1), none = at(plain, 0);
    Check("cached-position", reads && read == 1 && end == 0 && none == -1,
          "read " + std::to_string(read) + ", the end of the file " + std::to_string(end) + ", without a cache " +
              std::to_string(none));
    cached.Close();
    plain.Close();
  }

  if (g_failed == 0)
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  else
    std::printf("NOT PASSED: %d of %d failed\n", g_failed, g_checks);
  return g_failed == 0 ? 0 : 1;
}
