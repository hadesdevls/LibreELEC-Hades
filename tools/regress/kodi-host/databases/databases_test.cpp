// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// databases_test.cpp: what Kodi finds of its databases when it starts after the power went, or the disk was full, while it
// created them or brought them up to date. The start waits for this: it always has to end, with the library that there
// was. SQLite is the real one, stopped before each of the changes it makes to the disk.

#include "world.h"

#include "DatabaseManager.h"
#include "dbwrappers/Database.h"
#include "dbwrappers/sqlitedataset.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <fcntl.h>
#include <sqlite3.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace
{
std::string folder; //!< where the databases are
}

struct CProfileManager
{
  std::string GetDatabaseFolder() const { return folder; }
};
struct CSpecialProtocol
{
  static std::string TranslatePath(const std::string& path) { return path; }
};
struct CServiceBroker
{
  static CDatabaseManager& GetDatabaseManager() { return *manager; }
  static inline CDatabaseManager* manager{};
};
static CProfileManager profiles;
static int GetLastError()
{
  return errno;
}

CDatabase::CDatabase(const std::string& type) : m_profileManager(profiles), m_type(type)
{
}
bool CDatabase::BuildSQL(const std::string&, const std::string&, Filter&, std::string&, CDbUrl&)
{
  return false;
}
bool CDatabase::BuildSQL(const std::string&, const std::string&, Filter&, std::string&, CDbUrl&, SortDescription&)
{
  return false;
}
CDatabaseManager::CDatabaseManager() : m_bIsUpgrading(false)
{
}
CDatabaseManager::~CDatabaseManager() = default;

using namespace dbiplus;
#include "database.inc"
#include "manager.inc"

namespace
{
int checks = 0, failed = 0;
void check(bool good, const std::string& what)
{
  ++checks;
  if (!good)
  {
    ++failed;
    printf("FAIL: %s\n", what.c_str());
  }
}

//! A library of songs, as MyMusic is: 84 is the version of this Kodi, 83 that of the one before, without ratings
class CLibrary : public CDatabase
{
public:
  explicit CLibrary(int version = 84) : CDatabase("music"), m_version(version) {}
  std::string Songs()
  {
    std::string all;
    m_pDS->query("SELECT strTitle FROM song ORDER BY idSong");
    for (; !m_pDS->eof(); m_pDS->next())
      all += m_pDS->fv(0).get_asString() + ";";
    m_pDS->close();
    if (m_version == 84)
      m_pDS->query("SELECT rating FROM song"); // (throws where the table was not brought up to date)
    return all;
  }
  void Add(const std::string& title) { m_pDS->exec(PrepareSQL("INSERT INTO song (strTitle) VALUES ('%s')", title.c_str())); }

protected:
  void CreateTables() override
  {
    m_pDS->exec("CREATE TABLE song (idSong integer primary key, strTitle text" + std::string(m_version == 84 ? ", rating integer)" : ")"));
    m_pDS->exec("CREATE TABLE path (idPath integer primary key, strPath text)");
  }
  void CreateAnalytics() override { m_pDS->exec("CREATE INDEX ixSong ON song (strTitle)"); }
  void UpdateTables(int version) override
  {
    if (version < 84)
      m_pDS->exec("ALTER TABLE song ADD rating integer");
  }
  int GetMinSchemaVersion() const override { return 80; }
  int GetSchemaVersion() const override { return m_version; }
  const char* GetBaseDBName() const override { return "MyMusic"; }

private:
  int m_version;
};

struct Start
{
  bool ready{}, thrown{}, connecting{};
  std::string songs{"none"};
};

//! What Kodi does with a database when it starts, and the songs that it has then
Start start(int version = 84, const std::string& add = {})
{
  Start s;
  CDatabaseManager manager;
  CServiceBroker::manager = &manager;
  CLibrary library(version);
  try
  {
    s.ready = manager.UpdateDatabase(library);
  }
  catch (...)
  {
    s.thrown = true;
  }
  s.connecting = manager.IsConnecting();
  library.Close();
  CLibrary reader(version);
  try
  {
    if (static_cast<CDatabase&>(reader).Open(DatabaseSettings()))
    {
      if (!add.empty())
        reader.Add(add);
      s.songs = reader.Songs();
    }
  }
  catch (...)
  {
    s.songs = "unreadable";
  }
  reader.Close();
  return s;
}

std::string read(const std::string& name)
{
  std::ifstream f(folder + name, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
void write(const std::string& name, const std::string& text)
{
  std::ofstream(folder + name, std::ios::binary) << text;
}
void clean()
{
  for (const auto& e : fs::directory_iterator(folder))
    fs::remove_all(e.path());
}
void ok(const Start& s, const std::string& songs, const std::string& what)
{
  check(!s.thrown, what + ": the start ends");
  check(s.ready && s.songs == songs, what + ": it has " + (songs.empty() ? "an empty library" : songs) + " (" + s.songs + ")");
  if (!s.ready || s.songs != songs)
    for (const std::string& line : world::log)
      printf("  %s\n", line.c_str());
  world::log.clear();
}

// the changes that SQLite makes to the disk, counted: the program ends before number stopAt, as when the power goes
int steps = 0, stopAt = -1;
void step()
{
  if (stopAt >= 0 && steps++ == stopAt)
    _exit(7);
}
ssize_t stepWrite(int fd, const void* data, size_t size)
{
  step();
  return ::write(fd, data, size);
}
ssize_t stepPwrite(int fd, const void* data, size_t size, off_t at)
{
  step();
  return ::pwrite(fd, data, size, at);
}
int stepTruncate(int fd, off_t size)
{
  step();
  return ::ftruncate(fd, size);
}
int stepUnlink(const char* path)
{
  step();
  return ::unlink(path);
}
int stepOpen(const char* path, int flags, int mode)
{
  if (flags & O_CREAT)
    step();
  return ::open(path, flags, mode);
}
template<class F>
void replace(const char* name, F* f)
{
  sqlite3_vfs* vfs = sqlite3_vfs_find(nullptr);
  if (vfs->xSetSystemCall(vfs, name, reinterpret_cast<sqlite3_syscall_ptr>(f)) != SQLITE_OK)
  {
    printf("FAIL: this SQLite has no %s\n", name);
    exit(1);
  }
}

//! A start that ends before each of its changes, in turn, from what prepare() leaves; then a whole one
void cut(const std::string& what, const std::function<void()>& prepare, const std::string& songs)
{
  int n = 0, empty = 0;
  std::string bad;
  for (;; ++n)
  {
    clean();
    prepare();
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0)
    {
      stopAt = n;
      start();
      _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    if (status == 0)
      break;
    if (WEXITSTATUS(status) != 7 || n > 1000)
    {
      bad += std::to_string(n) + ": the program failed; ";
      break;
    }
    const bool none = fs::exists(folder + "MyMusic84.db") && fs::file_size(folder + "MyMusic84.db") == 0;
    empty += none;
    const Start s = start();
    if (s.thrown || !s.ready || s.songs != songs)
      bad += std::to_string(n) + (none ? " (no bytes)" : "") + ": " + (s.thrown ? "it waits for ever" : s.songs) + "; ";
  }
  check(bad.empty(), what + ": the next start has it, wherever the power goes. " + bad);
  check(n >= 10 && empty > 0, what + ": stopped at every step, and some leave a file of no bytes (" + std::to_string(n) + ", " +
                                  std::to_string(empty) + ")");
}
} // namespace

int main(int argc, char** argv)
{
  if (argc != 2)
    return 2;
  folder = std::string(argv[1]) + "/";
  fs::create_directories(folder);
  clean();
  replace("write", stepWrite);
  replace("pwrite", stepPwrite);
  replace("pwrite64", stepPwrite);
  replace("ftruncate", stepTruncate);
  replace("unlink", stepUnlink);
  replace("open", stepOpen);

  ok(start(), "", "the first start of all");
  ok(start(84, "one"), "one;", "a start with its library");

  clean();
  write("MyMusic84.db", "");
  ok(start(), "", "a database of no bytes");
  ok(start(84, "two"), "two;", "the start after that one");

  // a version before, which is the library of somebody
  const auto before = []
  {
    start(83, "one");
    start(83, "two");
  };
  clean();
  before();
  const std::string old = read("MyMusic83.db");
  ok(start(), "one;two;", "a library of the version before");
  check(read("MyMusic83.db") == old, "the one of the version before stays as it was");
  clean();
  before();
  write("MyMusic84.db", "");
  ok(start(), "one;two;", "a library of the version before, and this one of no bytes");
  check(read("MyMusic83.db") == old, "the one of the version before stays as it was, with this one of no bytes");
  clean();
  write("MyMusic83.db", "");
  ok(start(), "", "the one of the version before of no bytes");
  clean();
  start(82, "one");
  write("MyMusic83.db", "");
  write("MyMusic84.db", "");
  ok(start(), "one;", "the last two of no bytes");

  cut("the first start of all", [] {}, "");
  cut("a version after", before, "one;two;");

  // what cannot be used is said and left as it is: never for ever, and never another in its place
  const auto refused = [](const std::string& name, const std::string& text, const std::string& what)
  {
    write(name, text);
    const Start s = start();
    check(!s.thrown, what + ": the start ends");
    check(!s.ready && s.songs == "none" && !s.connecting, what + ": it is not in use, and nobody waits for it");
    check(read(name) == text, what + ": it is left as it was");
  };
  clean();
  refused("MyMusic84.db", std::string(40000, 'x'), "a damaged database");
  clean();
  {
    sqlite3* db{};
    sqlite3_open((folder + "MyMusic84.db").c_str(), &db);
    sqlite3_exec(db, "CREATE TABLE other (a integer)", nullptr, nullptr, nullptr);
    sqlite3_close(db);
  }
  refused("MyMusic84.db", read("MyMusic84.db"), "a database without its version");
  clean();
  start(84, "one");
  const std::string whole = read("MyMusic84.db");
  chmod((folder + "MyMusic84.db").c_str(), 0444);
  const Start r = start();
  check(!r.thrown && !r.ready && !r.connecting, "a database that cannot be written: the start ends, and nobody waits for it");
  check(read("MyMusic84.db") == whole, "a database that cannot be written: it is left as it was");
  clean();
  fs::create_directory(folder + "MyMusic84.db");
  const Start s = start();
  check(!s.thrown && !s.ready && !s.connecting, "a folder in its place: the start ends");

  // one that cannot be read is not one with nothing in it
  clean();
  write("bad.db", std::string(40000, 'x'));
  write("none.db", "");
  for (const auto& [name, empty] : {std::pair{"bad", false}, {"none", true}})
  {
    SqliteDatabase db;
    db.setHostName(folder.c_str());
    db.setDatabase(name);
    check(!db.empty(), std::string(name) + ": not empty before it is open");
    check(db.connect(false) == DB_CONNECTION_OK && db.empty() == empty, std::string(name) + (empty ? ": empty" : ": not empty"));
    db.disconnect();
  }
  clean();
  printf("DATABASES %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
