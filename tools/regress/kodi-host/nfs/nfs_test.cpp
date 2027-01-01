// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// nfs_test.cpp: Kodi's NFS client (NFSFile.cpp, NFSDirectory.cpp, NFSLinkPaths.cpp) with the libnfs of the image, over
// an NFSv3 server of this host (nfsd3.py) in a network of its own (nfs_run.sh), whose link, connections and answers the
// test sets. The rest of Kodi is made in world.h.

#include "NFSDirectory.h"
#include "NFSFile.h"
#include "WaitForServer.h"
#include "world.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>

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
  for (const char* line : {"rtt 0", "mbit 0", "limit 0 close", "stall 0", "hold 0", "mute 0", "deaf 0", "reset"})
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
void NoPrefetch()
{
  Step step("reading without prefetch", 15s);
  const std::string film = Local("film.bin");
  auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  const int saved = settings->chunk;
  for (const int configured : {0, -1})
  {
    Fresh();
    settings->chunk = configured;
    CNFSFile file;
    const bool opened = file.Open(CURL(ROOT + "film.bin"));
    Check(opened && file.GetChunkSize() == 0, "a nonpositive chunk disables prefetch");
    if (!opened)
      continue;
    std::vector<char> data(32768);
    bool same = true;
    for (int i = 0; i < 12; ++i)
    {
      const auto n = file.Read(data.data(), data.size());
      same &= n == static_cast<ssize_t>(data.size()) &&
              film.compare(i * data.size(), data.size(), data.data(), data.size()) == 0;
    }
    Check(same && Count("bytes") == 12 * static_cast<long>(data.size()),
          "each read gets exactly the requested bytes without speculation");
    file.Close();
    CNFSFile out;
    Check(out.OpenForWrite(CURL(ROOT + "transfer.bin"), true) &&
              out.Write(data.data(), data.size()) == static_cast<ssize_t>(data.size()),
          "a nonpositive chunk does not stop writes");
    out.Close();
    Check(Local("transfer.bin") == std::string(data.begin(), data.end()) &&
              out.Delete(CURL(ROOT + "transfer.bin")),
          "the server stored the complete data");
  }
  settings->chunk = saved;
  Fresh();
}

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

// ---- a server that answers no more after it has answered
// the call ends at the timeout of a second, and not much later
bool Ends(const std::string& what, const std::function<bool()>& call, int most = 1900)
{
  const auto start = Clock::now();
  const bool failed = !call();
  const int ms = Ms(start);
  Check(failed && ms < most, std::format("{} ends without an answer ({} ms)", what, ms));
  return failed;
}

void Silent()
{
  std::vector<char> buffer(1 << 20);
  const std::string film = Local("film.bin");
  {
    Step step("calls to a server that has gone silent", 60s);
    Fresh();
    Advanced().m_nfsTimeout = 1;
    // each beside two files that are open: a call that isn't on one of them asks for a connection of its own first,
    // which takes as long again
    const auto after = [&](const std::string& what, auto call, int most = 1900)
    {
      gNfsConnection.Deinit();
      CNFSFile file, out;
      const ssize_t chunk = file.Open(CURL(ROOT + "film.bin")) ? file.GetChunkSize() : -1;
      const bool ready = chunk > 0 && file.Read(buffer.data(), chunk) == chunk &&
                         out.OpenForWrite(CURL(ROOT + "silent.bin"), true);
      Check(ready, what + ": the server answers first");
      Server("stall 1");
      Ends(what, [&] { return call(file, out); }, most);
      Server("stall 0");
    };
    struct __stat64 stat;
    after("a read", [&](CNFSFile& in, CNFSFile&) { return in.Read(buffer.data(), buffer.size()) >= 0; });
    after("the size of a file", [&](CNFSFile& in, CNFSFile&) { return in.Stat(&stat) == 0; });
    after("the search for a file",
          [&](CNFSFile&, CNFSFile&) { return CNFSFile().Exists(CURL(ROOT + "scan/1/v1.mkv")); }, 2900);
    after("a file that is opened",
          [&](CNFSFile&, CNFSFile&) { return CNFSFile().Open(CURL(ROOT + "scan/1/v1.mkv")); }, 2900);
    after("a listing", [&](CNFSFile&, CNFSFile&) { return !List(ROOT + "scan/").contains("no listing"); }, 2900);
    // libnfs itself fails what isn't to be sent twice, and looks at the times once a second
    after("a write", [&](CNFSFile&, CNFSFile& out) { return out.Write(film.data(), 1000) >= 0; }, 3400);
    after("a new folder", [&](CNFSFile&, CNFSFile&) { return CNFSDirectory().Create(CURL(ROOT + "made/")); }, 4400);
    after("a file that is deleted",
          [&](CNFSFile&, CNFSFile&) { return CNFSFile().Delete(CURL(ROOT + "silent.bin")); }, 4400);
    Check(!List(ROOT).contains("made") && List(ROOT).contains("silent.bin"),
          "what was given up isn't done once the server is back");
    CNFSFile().Delete(CURL(ROOT + "silent.bin"));

    Fresh();
    Advanced().m_nfsTimeout = 1;
    CNFSFile file;
    file.Open(CURL(ROOT + "film.bin"));
    Server("stall 1");
    List(ROOT + "scan/");
    Server("stall 0");
    Check(!List(ROOT + "scan/").contains("no listing") && Count("open") == 1,
          "a server that was silent is asked for no other connection at once");
    std::this_thread::sleep_for(2s);
    Check(!List(ROOT + "scan/").contains("no listing") && Count("open") == 2, "but a while later it is");
  }

  for (const char* how : {"dead", "half"})
  {
    Step step(std::string("a connection that is ") + how, 30s);
    Fresh();
    Advanced().m_nfsTimeout = 2;
    CNFSFile file;
    file.Open(CURL(ROOT + "film.bin"));
    std::string got;
    int slowest = 0;
    for (int i = 0; got.size() < film.size(); ++i)
    {
      if (i == 3 || i == 20) // before and after it reads ahead
        Server(how);
      const auto start = Clock::now();
      const ssize_t n = file.Read(buffer.data(), file.GetChunkSize());
      slowest = std::max(slowest, Ms(start));
      if (n <= 0)
        break;
      got.append(buffer.data(), n);
    }
    Check(got == film && slowest < 1900,
          std::format("a film goes on over a new connection when its own is {} ({} ms)", how, slowest));
    if (!std::strcmp(how, "dead"))
    {
      Server("dead");
      Check(!List(ROOT + "scan/").contains("no listing"), "and so does a listing");
    }
  }

  {
    Step step("a long listing", 60s);
    Fresh();
    Advanced().m_nfsTimeout = 1;
    List(ROOT + "scan/");
    Server("rtt 300");
    const auto start = Clock::now();
    const size_t files = List(ROOT + "many/").size();
    Check(files == 800 && Ms(start) > 1200,
          std::format("a listing that takes longer than the timeout, but is answered, is whole ({} in {} ms)", files, Ms(start)));
    Fresh();
    Advanced().m_nfsTimeout = 1;
    Check(List(ROOT + "links/").contains("abs"), "the links of a folder are read");
    Server("mute 5");
    Check(List(ROOT + "links/").contains("no listing"), "one that isn't answered leaves no listing that lacks it");
    Server("mute 0");
    Check(List(ROOT + "links/").contains("abs"), "which has them all again once it is");
  }

  {
    Step step("a server that takes no connection for a while", 30s);
    Fresh();
    Advanced().m_nfsTimeout = 1;
    Advanced().m_nfsRetries = 2;
    CNFSFile file;
    file.Open(CURL(ROOT + "film.bin"));
    file.Read(buffer.data(), file.GetChunkSize());
    Server("deaf 1");
    const bool lost = file.Read(buffer.data(), file.GetChunkSize()) < 0 && file.Read(buffer.data(), file.GetChunkSize()) < 0;
    Server("deaf 0");
    const ssize_t n = file.Read(buffer.data(), file.GetChunkSize());
    Check(lost && n > 0 && !film.compare(n, n, buffer.data(), n),
          "a file is read again when it does, however often it was tried meanwhile");

    // nobody listens there, as while a server starts: a try to connect is refused at once, and they are all used up
    Server("gone 1");
    const auto gone = Clock::now();
    bool none = true;
    while (Ms(gone) < 5000)
      none = file.Read(buffer.data(), file.GetChunkSize()) < 0 && none;
    Server("gone 0");
    const auto back = Clock::now();
    const int64_t at = file.GetPosition();
    ssize_t again = -1;
    while (again < 0 && Ms(back) < 4000)
      again = file.Read(buffer.data(), file.GetChunkSize());
    Check(none && again > 0 && !film.compare(at, again, buffer.data(), again),
          std::format("nor does one stay lost once a server that was gone is there ({} ms)", Ms(back)));
  }
}

// ---- a reader that waits for the server, and one that doesn't any more
void Waiting()
{
  std::vector<char> buffer(1 << 20);
  const std::string film = Local("film.bin");
  Fresh();
  Advanced().m_nfsTimeout = 1;
  std::atomic<bool> stop{false};
  std::atomic<int> told{0}, longest{0}, busy{0};
  CNFSFile file;
  std::optional<bool> held;
  const std::function<void(std::chrono::milliseconds)> tell = [&](std::chrono::milliseconds waited)
  {
    ++told;
    longest = std::max<int>(longest, waited.count());
    if (held)
      return;
    // as the thread of the interface, which it may take a lock of, does with a file on the same connection
    std::packaged_task<int64_t()> ask([&] { return file.GetPosition(); });
    auto answer = ask.get_future();
    std::thread other(std::move(ask));
    held = answer.wait_for(1s) != std::future_status::ready;
    other.detach();
  };
  file.Open(CURL(ROOT + "film.bin"));
  // the interface has a connection of its own, which is free all the while
  List(ROOT + "scan/");
  Check(Count("open") == 2, "beside a file that is open, a listing has a connection of its own");
  const auto start = [&]
  {
    stop = false;
    file.IoControl(IOControl::READ_ABORT, &stop);
    file.Seek(0);
    const bool read = file.Read(buffer.data(), file.GetChunkSize()) == file.GetChunkSize();
    Server("stall 1");
    return read;
  };
  {
    Step step("Stop while the server is silent", 15s);
    const bool ready = start();
    CLog::said.clear();
    Clock::time_point stopped;
    std::thread other(
        [&]
        {
          std::this_thread::sleep_for(300ms);
          stopped = Clock::now();
          stop = true;
        });
    const bool nothing = file.Read(buffer.data(), file.GetChunkSize()) < 0;
    other.join();
    const int ms = Ms(stopped);
    Check(ready && nothing && ms < 250, std::format("Stop ends a read at once ({} ms)", ms));
    Check(!CLog::Said("CNFSFile::Read"), "which is no error");
    Server("stall 0");
  }
  Check(file.IoControl(IOControl::READ_WAIT, const_cast<std::function<void(std::chrono::milliseconds)>*>(&tell)) == 0,
        "a player that reads without a cache can be told that it waits");
  {
    Step step("a player that waits for the server", 15s);
    const bool ready = start();
    std::thread other(
        [&]
        {
          std::this_thread::sleep_for(500ms);
          for (int i = 0; i < 40; ++i)
          {
            busy += gNfsConnection.IsBusy();
            std::this_thread::sleep_for(50ms);
          }
          Server("stall 0");
        });
    const auto from = Clock::now();
    const ssize_t n = file.Read(buffer.data(), file.GetChunkSize());
    const int ms = Ms(from);
    other.join();
    Check(ready && n > 0 && !film.compare(n, n, buffer.data(), n) && ms > 2400,
          std::format("its read outlasts the timeout and goes on when the server is back ({} ms)", ms));
    Check(told >= 15 && longest > 2000, std::format("it was told all the while ({} times, up to {} ms)", told.load(), longest.load()));
    Check(held && !*held, "and what it is told with holds up no other user of the connection");
    Check(busy >= 38, "and the server counts as stalled for the interface meanwhile");
    Check(file.IoControl(IOControl::SOURCE_FAILED, nullptr) == 0, "the source hasn't failed");
  }
  {
    Step step("a server that stays silent", 15s);
    const bool ready = start();
    const auto from = Clock::now();
    const bool nothing = file.Read(buffer.data(), file.GetChunkSize()) < 0;
    const int ms = Ms(from);
    Check(ready && nothing && ms > 3500 && ms < 6000, std::format("it isn't waited for without end ({} ms)", ms));
    Check(file.IoControl(IOControl::SOURCE_FAILED, nullptr) == 1, "and the player knows that the source failed");
    Server("stall 0");
    Check(file.Read(buffer.data(), file.GetChunkSize()) > 0 && file.IoControl(IOControl::SOURCE_FAILED, nullptr) == 0,
          "until it is back");
  }
}

// ---- the jobs of the libraries
void Jobs()
{
  std::atomic<bool> cancelled{false};
  struct Result
  {
    bool listed{false}, found{false}, gaveUp{false}, outer{false};
    int ms{0}, next{0}, open{0};
  };
  const auto job = [&](std::chrono::milliseconds patience, int back, int cancel)
  {
    Fresh();
    Advanced().m_nfsTimeout = 1;
    cancelled = false;
    CNFSFile film;
    film.Open(CURL(ROOT + "film.bin"));
    List(ROOT + "scan/");
    Server("stall 1");
    std::thread other(
        [&]
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(back ? back : cancel));
          if (back)
            Server("stall 0");
          if (cancel)
            cancelled = true;
        });
    Result result;
    {
      const CWaitForServer job([] { return false; }, 0ms);
      {
        const CWaitForServer wait([&] { return cancelled.load(); }, patience);
        auto from = Clock::now();
        result.listed = !List(ROOT + "scan/").contains("no listing");
        result.ms = Ms(from);
        result.gaveUp = CWaitForServer::GaveUp();
        if (result.gaveUp)
          other.join();
        from = Clock::now();
        result.found = CNFSFile().Exists(CURL(ROOT + "scan/1/v1.mkv"));
        result.next = Ms(from);
        from = Clock::now();
        struct __stat64 stat;
        film.Stat(&stat);
        result.open = Ms(from);
        Server("stall 0");
      }
      result.outer = CWaitForServer::GaveUp();
    }
    if (other.joinable())
      other.join();
    return result;
  };
  Step step("the jobs of the libraries", 60s);
  Result r = job(20s, 3300, 0);
  Check(r.listed && r.found && !r.gaveUp && r.ms > 3000,
        std::format("a job goes on when the server is back, however long after the timeout ({} ms)", r.ms));
  r = job(20s, 0, 1500);
  Check(!r.listed && r.gaveUp && r.ms < 2100, std::format("one that is cancelled doesn't wait for it ({} ms)", r.ms));
  Check(!r.found && r.next < 100, "nor makes any other call, and knows that what it missed may be there");
  Check(r.open < 100, std::format("not on a file that it has open either ({} ms)", r.open));
  r = job(2500ms, 0, 1);
  cancelled = false;
  Check(!r.listed && r.gaveUp && r.outer, "the job around it knows it too");
  r = job(0ms, 0, 100);
  Check(!r.listed && r.gaveUp && r.ms < 1900, std::format("one on the thread of the interface gives up at the timeout ({} ms)", r.ms));
  Check(!CWaitForServer::GaveUp() && CNFSFile().Exists(CURL(ROOT + "scan/1/v1.mkv")), "and after it a call is as any other");
  {
    Fresh();
    const CWaitForServer wait([] { return false; }, 0ms);
    const bool none = CNFSFile().Exists(CURL(ROOT + "scan/none.mkv"));
    Check(!none && !CWaitForServer::GaveUp(), "a file that isn't there is an answer");
  }
}

// ---- the rest of what is done to files
void Changes()
{
  Step step("files and folders that are changed", 30s);
  Fresh();
  const std::string data = Local("film.bin").substr(0, 200000);
  const auto write = [&](const std::string& name, const std::string& text)
  {
    CNFSFile file;
    return file.OpenForWrite(CURL(ROOT + name), true) &&
           file.Write(text.data(), text.size()) == static_cast<ssize_t>(text.size());
  };
  Check(write("again.bin", data) && write("again.bin", "short") && Local("again.bin") == "short",
        "a file written over one that is there has only its own data");
  {
    CNFSFile file;
    file.Open(CURL(ROOT + "again.bin"));
    std::ofstream(std::string(std::getenv("NFSD_FOLDER")) + "/again.bin", std::ios::app) << " and longer";
    Check(file.Seek(0, SEEK_END) == 16 && file.Seek(-6, SEEK_END) == 10, "the end of a file that has grown is its new one");
    char end[8]{};
    Check(file.Read(end, 6) == 6 && !std::strcmp(end, "longer"), "and is read from there");
  }
  {
    CNFSFile file;
    Check(file.OpenForWrite(CURL(ROOT + "again.bin"), true) && file.Write("0123456789", 10) == 10 &&
              file.Seek(2) == 2 && file.Write("ab", 2) == 2 && file.Write("cd", 2) == 2 && file.Truncate(8) == 0,
          "a file is written at a place of it and cut");
  }
  Check(Local("again.bin") == "01abcd67", "as it was asked for");
  Check(CNFSFile().Rename(CURL(ROOT + "again.bin"), CURL(ROOT + "moved.bin")) && Local("moved.bin") == "01abcd67" &&
            !CNFSFile().Exists(CURL(ROOT + "again.bin")) && CNFSFile().Delete(CURL(ROOT + "moved.bin")),
        "a file is renamed and deleted");
  CNFSDirectory folder;
  Check(folder.Create(CURL(ROOT + "made/")) && folder.Exists(CURL(ROOT + "made/")) && folder.Create(CURL(ROOT + "made/")) &&
            folder.Remove(CURL(ROOT + "made/")) && !folder.Exists(CURL(ROOT + "made/")),
        "a folder is made and removed");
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
  NoPrefetch();
  Writing();
  Several();
  OneConnection();
  Silent();
  Waiting();
  Jobs();
  Changes();
  Links();
  Fresh();
  Check(!CLog::Said("SQL that fails"), "every question to the libraries is well made");
  std::printf(failed ? "FAILED: %d of %d\n" : "ALL PASSED: %d of %d\n", failed ? failed : checks, checks);
  std::fflush(stdout);
  return failed != 0;
}
