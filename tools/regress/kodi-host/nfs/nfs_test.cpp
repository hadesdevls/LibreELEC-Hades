// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// nfs_test.cpp: Kodi's NFS client (NFSFile.cpp, NFSDirectory.cpp, NFSLinkPaths.cpp) with the libnfs of the image, over
// an NFSv3 server of this host (nfsd3.py) in a network of its own (nfs_run.sh), whose link, connections and answers the
// test sets. The rest of Kodi is made in world.h.

#include "NFSDirectory.h"
#include "NFSFile.h"
#include "world.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace XFILE;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace XFILE
{
IDirectory::IDirectory() = default;
IDirectory::~IDirectory() = default;
bool IDirectory::IsAllowed(const CURL&) const
{
  return true;
}
} // namespace XFILE

namespace
{
const std::string ROOT = "nfs://nas/export/";
int failed = 0, checks = 0;

void Check(bool ok, const std::string& what)
{
  ++checks;
  failed += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  std::fflush(stdout);
}

int Ms(Clock::time_point since)
{
  return static_cast<int>(
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count());
}

// A step that does not come back is a failed check, and the last one.
class Step
{
public:
  Step(std::string what, std::chrono::seconds most)
    : m_thread(
          [this, what, most]
          {
            std::unique_lock lock(m_lock);
            if (!m_wake.wait_for(lock, most, [this] { return m_done; }))
            {
              Check(false, what + ": it does not come back");
              std::_Exit(1);
            }
          })
  {
  }
  ~Step()
  {
    {
      std::unique_lock lock(m_lock);
      m_done = true;
    }
    m_wake.notify_all();
    m_thread.join();
  }

private:
  std::mutex m_lock;
  std::condition_variable m_wake;
  bool m_done{false};
  std::thread m_thread;
};

std::string Server(const std::string& line)
{
  static std::mutex lock;
  static int fd = -1;
  std::unique_lock guard(lock);
  if (fd < 0)
  {
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strncpy(address.sun_path, std::getenv("NFSD_CONTROL"), sizeof(address.sun_path) - 1);
    if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
    {
      std::perror("the control of the server");
      std::_Exit(2);
    }
  }
  const std::string out = line + "\n";
  if (write(fd, out.data(), out.size()) != static_cast<ssize_t>(out.size()))
    std::_Exit(2);
  std::string in;
  for (char c; read(fd, &c, 1) == 1 && c != '\n';)
    in += c;
  return in;
}

long Count(const std::string& what)
{
  const std::string stats = Server("stats");
  const size_t at = stats.find('"' + what + "\": ");
  return at == stats.npos ? -1 : std::atol(stats.c_str() + at + what.size() + 4);
}

std::string Local(const std::string& file)
{
  std::ifstream in(std::string(std::getenv("NFSD_FOLDER")) + "/" + file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::string Read(const std::string& url)
{
  CNFSFile file;
  std::string all;
  if (!file.Open(CURL(url)))
    return "not opened";
  std::vector<char> buffer(file.GetChunkSize());
  for (ssize_t n; (n = file.Read(buffer.data(), buffer.size())) > 0;)
    all.append(buffer.data(), n);
  return all;
}

std::map<std::string, std::string> List(const std::string& url)
{
  CFileItemList items;
  std::map<std::string, std::string> list;
  CNFSDirectory folder;
  if (!folder.GetDirectory(CURL(url), items))
    return {{"no listing", ""}};
  for (const auto& item : items.items)
    list[item->label] = item->path;
  return list;
}

CAdvancedSettings& Advanced()
{
  return *CServiceBroker::GetSettingsComponent()->advanced;
}

void Fresh()
{
  gNfsConnection.Deinit();
  while (CServiceBroker::GetJobManager()->running)
    std::this_thread::sleep_for(1ms);
  Advanced() = {};
  Advanced().m_nfsTimeout = 10;
  for (const char* line : {"rtt 0", "mbit 0", "limit 0 close", "stall 0", "hold 0", "reset"})
    Server(line);
}

// ---- the reads ahead
void ReadAhead()
{
  Step step("reading a film", 60s);
  Fresh();
  const std::string film = Local("film.bin");
  Server("rtt 5");
  Check(Read(ROOT + "film.bin") == film, "a film read from start to end has its bytes");
  Check(Count("ahead") >= 3, "its reads are asked for ahead of the reader");

  // a video whose tracks are in several places of the file
  CNFSFile file;
  Check(file.Open(CURL(ROOT + "film.bin")), "a film opens");
  Server("rtt 0");
  std::vector<char> buffer(file.GetChunkSize());
  const auto places = [&](int chunks)
  {
    Server("reset");
    int64_t at[3] = {1, 3000000, 6000000}, got = 0;
    bool same = true;
    for (int turn = 0; turn < 12; ++turn)
    {
      int64_t& place = at[turn % 3];
      file.Seek(place);
      for (int i = 0; i < chunks; ++i)
      {
        const ssize_t n = file.Read(buffer.data(), buffer.size());
        same &= n > 0 && !film.compare(place, n, buffer.data(), n);
        place += n;
        got += n;
      }
    }
    Check(same, std::format("{} chunks at a time in three places have their bytes", chunks));
    return static_cast<double>(Count("bytes")) / got;
  };
  Check(places(2) == 1.0, "read 2 chunks at a time, nothing is asked for that is not read");
  const double four = places(4);
  Check(four <= 1.26, std::format("4 at a time, no more than a quarter ({:.2f})", four - 1));

  // the end of the file, a seek into what is in flight, and a file that is written
  file.Seek(-300000, SEEK_END);
  std::string end;
  for (ssize_t n; (n = file.Read(buffer.data(), buffer.size())) > 0;)
    end.append(buffer.data(), n);
  Check(film.ends_with(end) && end.size() == 300000, "the end of the file is read once");
}

// ---- a file written and read again
void Writing()
{
  Step step("writing a file", 60s);
  Fresh();
  const std::string data = Local("film.bin").substr(0, 300001);
  {
    CNFSFile file;
    Check(file.OpenForWrite(CURL(ROOT + "new.bin"), true) &&
              file.Write(data.data(), data.size()) == static_cast<ssize_t>(data.size()),
          "a file is written");
  }
  Check(Read(ROOT + "new.bin") == data, "and read again");
  Check(CNFSFile().Delete(CURL(ROOT + "new.bin")) && !CNFSFile().Exists(CURL(ROOT + "new.bin")),
        "and deleted");
}

// ---- several connections
void Several()
{
  Step step("a folder while a film waits for the server", 15s);
  Fresh();
  std::vector<char> buffer(1 << 20);
  CNFSFile film;
  film.Open(CURL(ROOT + "film.bin"));
  Check(!gNfsConnection.IsBusy(), "a film that is open and not read keeps no one waiting");
  List(ROOT + "scan/");

  const auto holdRead = [&]
  {
    Server("hold 1");
    std::thread reader([&] { film.Read(buffer.data(), film.GetChunkSize()); });
    while (Count("held") < 1)
      std::this_thread::sleep_for(1ms);
    return reader;
  };
  std::thread reader = holdRead();
  const auto start = Clock::now();
  const bool listed = !List(ROOT + "scan/").contains("no listing");
  Check(listed, "a folder is listed while a read of a film waits for the server");
  std::thread release(
      [&]
      {
        std::this_thread::sleep_until(start + 400ms);
        Check(gNfsConnection.IsBusy(), "a read that has waited for 400 ms is of a stalled server");
        Server("hold 0");
      });
  release.join();
  reader.join();
  Check(!gNfsConnection.IsBusy(), "answered, it keeps no one waiting");
  Check(Count("most") >= 2, "over a connection of its own");

  // (the read is new: another context of the export is free, and a call takes that one)
  bool early = true, seen = false;
  for (int attempt = 0; attempt < 20 && !seen; ++attempt)
  {
    const auto from = Clock::now();
    reader = holdRead();
    const bool busy = gNfsConnection.IsBusy();
    if (Ms(from) < 150)
    {
      seen = true;
      early = busy;
    }
    Server("hold 0");
    reader.join();
  }
  Check(seen && !early, "a read that has just begun leaves the other connection for the interface");

  film.Close();
  Fresh();
  Advanced().m_nfsMaxConnections = 1;
  film.Open(CURL(ROOT + "film.bin"));
  reader = holdRead();
  Check(gNfsConnection.IsBusy(), "with one connection for the export, its reader keeps others waiting");
  Server("hold 0");
  reader.join();
}

// ---- a server that takes one connection
void OneConnection()
{
  for (const char* how : {"close", "later", "refuse", "silent"})
  {
    const std::string who = std::string("a server that takes one connection (") + how + "): ";
    Step step(who, 15s);
    Fresh();
    Server(std::string("limit 1 ") + how);
    CNFSFile film;
    std::vector<char> buffer(1 << 20);
    const bool open = film.Open(CURL(ROOT + "film.bin"));
    int read = 0;
    const auto start = Clock::now();
    for (const char* folder : {"scan/1/", "scan/2/"})
      for (const auto& [name, path] : List(ROOT + folder))
        read += Read(path) == Local(folder + name);
    Check(open && read == 4, who + "its files are read while a film is open");
    if (std::strcmp(how, "silent") != 0)
      Check(Ms(start) < 1500, who + "without waiting for the one it turns down");
    Check(film.Read(buffer.data(), film.GetChunkSize()) == film.GetChunkSize(),
          who + "and so is the film");
    Check(Count("refused") == 1, who + "it is asked for another one once");
  }

  {
    Step step("the server drops the connections", 30s);
    Fresh();
    const std::string whole = Local("film.bin");
    CNFSFile films[2];
    std::vector<char> buffer(1 << 20);
    std::string got[2];
    bool open = true;
    for (int i : {0, 1})
    {
      open = films[i].Open(CURL(ROOT + "film.bin")) && open;
      const ssize_t n = films[i].Read(buffer.data(), films[i].GetChunkSize());
      got[i].append(buffer.data(), std::max<ssize_t>(n, 0));
    }
    Check(open && Count("open") == 2, "two films are read over two connections");
    Server("drop");
    for (int i : {0, 1})
      for (ssize_t n; (n = films[i].Read(buffer.data(), films[i].GetChunkSize())) > 0;)
        got[i].append(buffer.data(), n);
    Check(got[0] == whole && got[1] == whole, "and both go on when the server drops them");
  }

  Step step("a server that is gone", 30s);
  Fresh();
  Advanced().m_nfsTimeout = 1;
  Server("stall 1");
  CNFSFile film, other;
  Check(!film.Open(CURL(ROOT + "film.bin")), "nothing opens from a server that does not answer");
  Server("stall 0");
  Check(film.Open(CURL(ROOT + "film.bin")) && other.Open(CURL(ROOT + "scan/1/v1.mkv")) &&
            Count("open") == 2,
        "back, it is asked for several connections again");
}

// ---- the links of a folder, and what the libraries know of them
void Links()
{
  Step step("a folder with links", 60s);
  const std::string own = ROOT + "links/", server = "nfs://127.0.0.1:2049/";
  const std::string folder = server + "export//links/real/", file = server + "export//links/real/film.mkv";
  const std::string absolute = server + "export/links/real/";
  const CVideoDatabase video;
  const CMusicDatabase music;
  const CViewDatabase view;
  const auto run = [](const CDatabase& database, const std::string& sql)
  {
    if (sqlite3_exec(database.Handle(), sql.c_str(), nullptr, nullptr, nullptr) != 0)
      Check(false, "SQL of the test: " + sql);
  };
  const auto clean = [&]
  {
    run(video, "DELETE FROM path; DELETE FROM files");
    run(music, "DELETE FROM path; DELETE FROM song");
    run(view, "DELETE FROM view");
    CDatabase::canOpen = true;
  };
  const auto listed = [&](const std::string& dir, const std::string& single, const std::string& what)
  {
    auto list = List(own);
    Check(list["rel"] == dir && list["relfile.mkv"] == single && list["real"] == own + "real/" &&
              list["abs"] == absolute && !list.contains("dangling"),
          what);
  };
  Fresh();
  clean();
  listed(own + "rel/", own + "relfile.mkv", "relative links have their own path in a new library");
  Check(Read(own + "relfile.mkv") == Local("links/real/film.mkv") &&
            List(own + "rel/")["film.mkv"] == own + "rel/film.mkv" &&
            Read(own + "rel/film.mkv") == Local("links/real/film.mkv"),
        "and are read by it");

  run(video, "INSERT INTO path VALUES (1, 'nfs://nas/export/films/'), (2, '" + folder +
                 "Season 1/'); INSERT INTO files VALUES (1, 2, 'one.mkv')");
  listed(folder, own + "relfile.mkv", "a linked folder that was scanned stays where the library has it");
  Check(List(folder)["film.mkv"] == folder + "film.mkv", "with what is in it");
  run(video, "INSERT INTO path VALUES (3, '" + own + "rel/'), (4, '" + own + "rel/Season 1/')");
  listed(folder, own + "relfile.mkv", "known as well by both, it stays");
  run(video, "INSERT INTO files VALUES (2, 4, 'one.mkv')");
  listed(own + "rel/", own + "relfile.mkv", "known better by its own path, it has that one");

  clean();
  run(video, "INSERT INTO path VALUES (1, '" + folder + "'); INSERT INTO files VALUES (1, 1, 'film.mkv')");
  listed(folder, file, "a linked film that was watched stays where its state is");
  clean();
  run(video, "INSERT INTO path VALUES (1, '" + server + "export//links/other/'), (2, 'nfs://127.0.0.1:20490/a/')");
  listed(own + "rel/", own + "relfile.mkv", "another folder of that server that is known changes nothing");
  clean();
  run(music, "INSERT INTO path VALUES (1, '" + folder + "'); INSERT INTO song VALUES (1, 1, 'film.mkv')");
  run(video, "INSERT INTO path VALUES (1, '" + server + "x/')");
  listed(folder, file, "so do the songs");
  clean();
  run(view, "INSERT INTO view VALUES (1, 10025, '" + folder + "')");
  listed(folder, own + "relfile.mkv", "and a folder whose view was chosen");
  clean();
  CDatabase::canOpen = false;
  listed(folder, file, "without the libraries to ask, the links stay as they were");
  clean();
}
} // unnamed namespace

int main(int, char**)
{
  ReadAhead();
  Writing();
  Several();
  OneConnection();
  Links();
  Fresh();
  Check(!CLog::Said("SQL that fails"), "every question to the libraries is well made");
  std::printf(failed ? "FAILED: %d of %d\n" : "ALL PASSED: %d of %d\n", failed ? failed : checks, checks);
  std::fflush(stdout);
  return failed != 0;
}
