/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 */

// An add-on is installed with all that it needs, or nothing changes: with a package that isn't
// there, any step that fails, a cancellation, the end of Kodi or a power cut at any step, and the
// same again while the next start undoes it. The dependency search, the transaction, its journal and
// the folder operations are the files of the tree under test; the job and the add-on manager are the
// functions that replacement_gen.py takes from it. install_world.h has the rest.
#include "AddonDependencies.h"
#include "AddonInstallJournal.h"
#include "AddonInstallTransaction.h"
#include "install_world.h"

#include <atomic>
#include <cstdarg>
#include <linux/ext4.h>

using namespace std::chrono_literals;
Steps steps;

// The disk. What is in a file gets there by syncfs(), or by sync_file_range() of that file and later the sync of a
// folder, which on ext4 commits where all of it is.
namespace disk
{
bool journal = true; // ext4 with a journal
int whole = 0, folders = 0; // how many times all of it was synced, and only the metadata
bool Sync(const char* what)
{
  try
  {
    return steps.Next(what);
  }
  catch (const Ended&) // so will the next step
  {
    return false;
  }
}
std::string Name(int fd)
{
  return fs::read_symlink("/proc/self/fd/" + std::to_string(fd));
}
} // namespace disk
extern "C" int syncfs(int) noexcept
{
  ++disk::whole;
  if (!disk::Sync("syncfs"))
    return -1;
  steps.dirty.clear();
  steps.written.clear();
  return 0;
}
extern "C" int fsync(int fd)
{
  ++disk::folders;
  assert(fs::is_directory(disk::Name(fd)));
  if (!disk::Sync("fsync"))
    return -1;
  steps.written.clear();
  return 0;
}
extern "C" int sync_file_range(int fd, off64_t from, off64_t size, unsigned int how)
{
  assert(!from && !size);
  if (how & SYNC_FILE_RANGE_WAIT_AFTER)
    if (auto file = steps.dirty.extract(disk::Name(fd)))
      steps.written.insert(std::move(file));
  return 0;
}
extern "C" int ioctl(int, unsigned long request, ...) noexcept
{
  va_list args;
  va_start(args, request);
  const bool dry = *va_arg(args, const __u32*) == EXT4_IOC_CHECKPOINT_FLAG_DRY_RUN;
  va_end(args);
  assert(request == EXT4_IOC_CHECKPOINT && dry);
  return disk::journal ? 0 : -1;
}
// What is made here for Kodi's code is for one thread at a time: installations take turns, and change as they wait.
namespace turns
{
std::mutex lock;
thread_local bool mine = false;
struct Turn
{
  Turn() { lock.lock(); mine = true; }
  ~Turn() { mine = false; lock.unlock(); }
};
void Wait(std::chrono::milliseconds time)
{
  if (mine)
    lock.unlock();
  std::this_thread::sleep_for(time);
  if (mine)
    lock.lock();
}
} // namespace turns
namespace KODI::TIME
{
void Sleep(std::chrono::milliseconds time)
{
  static std::atomic<int> waits;
  if (++waits > 3000)
  {
    std::cout << "FAIL: installations wait for each other for ever" << std::endl;
    _exit(1);
  }
  turns::Wait(time / 25);
}
} // namespace KODI::TIME

namespace ADDON
{
class CAddonInstaller
{
public:
  static CAddonInstaller& GetInstance()
  {
    static CAddonInstaller installer;
    return installer;
  }
  enum class Reservation
  {
    DONE,
    BUSY,
    MUTUAL
  };
  Reservation ReserveDependencies(const std::string&, const std::vector<std::string>&);
  void ReleaseDependencies(const std::vector<std::string>&);
  bool TakeBack(const std::string&);
  struct CDownloadJob
  {
    explicit CDownloadJob(unsigned int id) : jobID(id) {}
    unsigned int jobID;
    std::string waitsFor;
    bool gaveWay = false, taken = false;
  };
  using JobMap = std::map<std::string, CDownloadJob, std::less<>>;
  void RemoveJob(JobMap::iterator);
  std::recursive_mutex m_critSection;
  JobMap m_downloadJobs;
  struct
  {
    void Set() { ++set; }
    int set{0};
  } m_idle;
};
class CReservation;

class CAddonInstallJob
{
public:
  static constexpr const char* TYPE_DOWNLOAD = "DOWNLOAD";
  static constexpr const char* TYPE_INSTALL = "INSTALL";
  CAddonInstallJob(AddonPtr addon, RepositoryPtr repo)
    : m_addon(std::move(addon)), m_repo(std::move(repo))
  {
  }
  bool DoWork();

  std::string noPackage; // this one can't be fetched
  std::string error; // what the user is told
  std::map<std::string, std::string> recorded; // the repository that its first record gives each one
  std::function<void()> onFetch;
  int cancelAt{0};
  int asked{0};
  std::vector<std::string> fetched, after;

private:
  bool FindDependencies(CAddonDependencies& dependencies, CReservation& reservation);
  bool IsInstalled() const;
  void ReportPackageError(const AddonPtr& addon, const std::string& fileName);
  std::string GetParentRepoId() const;

  bool FetchPackage(const AddonPtr& addon, const RepositoryPtr&, std::string& package)
  {
    if (onFetch)
      onFetch();
    fetched.push_back(addon->ID());
    if (addon->ID() == noPackage || ShouldCancel(0, 1))
    {
      ReportPackageError(addon, addon->ID() + ".zip");
      return false;
    }
    package = steps.root + "/packages/" + addon->ID() + "-" + addon->Version().asString();
    return true;
  }
  void AfterInstall(const AddonPtr& addon, const RepositoryPtr& repo, bool update, DependencyJob dependency)
  {
    after.push_back(std::format("{} {} {}{}", addon->ID(), addon->Version().asString(),
                                update ? "updated" : "new",
                                dependency == DependencyJob::CHOICE_YES ? " dependency" : ""));
    CAddonMgr& manager = CServiceBroker::GetAddonMgr();
    recorded[addon->ID()] = manager.m_database->rows[addon->ID()].origin;
    manager.SetAddonOrigin(addon->ID(), addon->m.id.starts_with("repository.") ? addon->ID() : repo ? repo->ID() : "",
                           update);
  }
  bool ShouldCancel(unsigned int, unsigned int) { return cancelAt && ++asked >= cancelAt; }
  void ReportInstallError(const std::string&, const std::string& file, const std::string& message = "")
  {
    error = message.empty() ? "failed: " + file : message;
  }
  void SetTitle(const std::string&) {}
  void SetText(const std::string&) {}
  void SetProgress(int) {}
  void MarkFinished() {}

  AddonPtr m_addon;
  RepositoryPtr m_repo;
  const char* m_currentType{TYPE_DOWNLOAD};
  bool m_gaveWay{false};
};

#include <install.inc>

void OnPreInstall(const AddonPtr& addon)
{
  CServiceBroker::GetAddonMgr().events.push_back("PreInstall " + addon->ID());
}

Manifest ReadManifest(const std::string& folder)
{
  Manifest m;
  std::ifstream in(folder + "/addon.xml");
  if (!(in >> m.id >> m.version >> m.binary))
    return {};
  std::string id;
  int version, optional;
  while (in >> id >> version >> optional)
    m.needs.emplace_back(id, version, optional != 0);
  return m;
}

void CAddonMgr::FindAddons(AddonInfoMap& result, const std::string& path) const
{
  if (path != "special://home/addons")
    return;
  for (const auto& entry : fs::directory_iterator(steps.root + "/home/addons"))
  {
    auto info = std::make_shared<CAddonInfo>();
    info->m = ReadManifest(entry.path());
    if (!info->m.id.empty())
      result[info->m.id] = info;
  }
}

CAddonRepos::CAddonRepos() : m_addonMgr(CServiceBroker::GetAddonMgr())
{
  for (const auto& [repo, content] : all)
  {
    for (const auto& [id, manifest] : content)
    {
      auto addon = std::make_shared<IAddon>();
      addon->m = manifest;
      addon->origin = repo;
      m_latestVersionsByRepo[repo][id] = addon;
      auto& latest = (IsOfficialRepo(repo) ? m_latestOfficialVersions : m_latestPrivateVersions)[id];
      if (!latest || addon->Version() > latest->Version())
        latest = addon;
    }
  }
}

bool CAddonMgr::FindInstallableById(const std::string& id, AddonPtr& addon) const
{
  const CAddonRepos repos;
  return repos.GetLatestVersionByMap(id, repos.m_latestOfficialVersions, addon) ||
         repos.GetLatestVersionByMap(id, repos.m_latestPrivateVersions, addon);
}
} // namespace ADDON
using namespace ADDON;

int failures = 0;
void check(const std::string& name, bool good, const std::string& detail = "")
{
  std::cout << (good ? "ok: " : "FAIL: ") << name << '\n';
  if (!good && !detail.empty())
    std::cout << "    " << detail.substr(0, 3000) << '\n';
  failures += !good;
}

const std::string OFFICIAL = "repository.xbmc.org", LE = "repository.libreelec.tv",
                  THIRD = "repository.third", OTHER = "repository.other", X = "plugin.x";

void Put(const std::string& folder, const Manifest& m)
{
  fs::create_directories(folder);
  std::ofstream out(folder + "/addon.xml");
  out << m.id << ' ' << m.version << ' ' << m.binary << '\n';
  for (const auto& need : m.needs)
    out << need.id << ' ' << need.version.asString() << ' ' << need.optional << '\n';
  std::ofstream(folder + "/code") << m.id << ' ' << m.version;
}

// The files below a folder, with what they hold
std::string Files(const std::string& folder)
{
  std::map<std::string, std::string> files;
  for (const auto& entry : fs::recursive_directory_iterator(folder))
    if (entry.is_regular_file())
    {
      std::ifstream in(entry.path());
      files[entry.path().string().substr(folder.size())] = {std::istreambuf_iterator<char>(in), {}};
    }
  std::string text;
  for (const auto& [name, content] : files)
    text += name + "=" + content + "|";
  return text;
}

class World
{
public:
  static inline int serial = 0;
  std::string root;
  std::unique_ptr<CAddonMgr> manager;

  World()
  {
    root = std::format("{}/w{}", base, ++serial);
    steps = {};
    steps.root = root;
    IAddon::inUse.clear();
    CAddonRepos::all.clear();
    CAddonSystemSettings::GetInstance().mode = AddonRepoUpdateMode::OFFICIAL_ONLY;
    fs::create_directories(root + "/home/addons/temp");
    fs::create_directories(root + "/packages");
    for (const char* profile : {"/profile0", "/profile1"})
      fs::create_directories(root + profile);
  }
  ~World()
  {
    manager.reset();
    fs::remove_all(root);
  }
  static inline std::string base;

  void Installed(const Manifest& m, const std::string& origin, int disabled = 0)
  {
    Put(root + "/home/addons/" + m.id, m);
    std::ofstream(root + "/profile0/addons", std::ios::app)
        << m.id << ' ' << !disabled << ' ' << disabled << ' ' << origin << '\n';
  }
  void Offered(const std::string& repo, const Manifest& m)
  {
    CAddonRepos::all[repo][m.id] = m;
    Put(std::format("{}/packages/{}-{}", root, m.id, m.version), m);
  }
  void Start()
  {
    const int before = steps.count;
    manager = std::make_unique<CAddonMgr>();
    CServiceBroker::manager = manager.get();
    manager->m_systemAddons = {"xbmc.python", "xbmc.addon"};
    CAddonInstallJournal::Recover(*manager->m_database);
    assert(manager->FindAddons());
    manager->events.clear();
    if (!steps.endAt)
      steps.count = before;
  }
  CAddonInstallJob Job(const std::string& id, const std::string& repo) const
  {
    AddonPtr tmp;
    assert(manager->GetAddon(repo, tmp, AddonType::REPOSITORY, OnlyEnabled::CHOICE_YES));
    auto addon = std::make_shared<IAddon>();
    addon->m = CAddonRepos::all.at(repo).at(id);
    addon->origin = repo;
    return {addon, std::static_pointer_cast<CRepository>(tmp)};
  }
  //! What the add-ons are, on the disk and in the database
  std::string Disk() const
  {
    std::set<std::string> parts;
    std::ifstream in(root + "/profile0/addons");
    for (std::string line; std::getline(in, line);)
      parts.insert(line);
    for (const auto& part : StringUtils::Split(Files(root + "/home/addons"), "|"))
      if (!part.starts_with("/temp/"))
        parts.insert(part);
    for (const auto& entry : fs::directory_iterator(root + "/home/addons"))
      parts.insert(entry.path().filename().string() + "/");
    std::string text;
    for (const auto& part : parts)
      text += part + "|";
    return text;
  }
  //! And what Kodi says that they are
  std::string Memory() const
  {
    std::string text;
    for (const auto& [id, info] : manager->m_installedAddons)
      text += std::format("{} {} {} {}|", id, info->m.version, info->origin,
                          manager->m_disabled.contains(id) ? int(manager->m_disabled.at(id)) : -1);
    return text + (manager->m_changing.empty() ? "" : "CHANGING");
  }
  std::string All() const { return Disk() + "\n    " + Memory(); }
  std::string Temp() const
  {
    std::string text;
    for (const auto& entry : fs::directory_iterator(root + "/home/addons/temp"))
      text += entry.path().filename().string() + " ";
    return text;
  }
};

// An update that needs one add-on that the user has turned off, one that is too old, and two that
// aren't there. The last one is needed by the one before, and only the third repository has it.
void Prepare(World& w)
{
  w.Installed({"xbmc.python", 3, {}}, "b6a50484");
  w.Installed({"xbmc.addon", 22, {}}, "b6a50484");
  w.Installed({OFFICIAL, 1, {{"xbmc.addon", 12}}}, "b6a50484");
  w.Installed({LE, 1, {{"xbmc.addon", 12}}}, "b6a50484");
  w.Installed({THIRD, 1, {{"xbmc.addon", 12}}}, THIRD);
  w.Installed({OTHER, 1, {{"xbmc.addon", 12}}}, OTHER);
  w.Installed({"module.off", 1, {{"module.off2", 1}}}, OFFICIAL, 1);
  w.Installed({"module.off2", 1, {}}, OFFICIAL, 2);
  w.Installed({"module.old", 1, {}}, OFFICIAL, 1);
  w.Installed({X, 1, {}}, THIRD);
  std::ofstream(w.root + "/profile0/addons", std::ios::app) << "pinned 0 0 " << X << '\n';
  w.Offered(OFFICIAL, {"module.old", 2, {}});
  w.Offered(OFFICIAL, {"module.new", 5, {{"xbmc.python", 3}}});
  w.Offered(THIRD, {"module.third", 7, {{"module.new", 5}}});
  w.Offered(THIRD, {X, 2,
                    {{"xbmc.python", 3}, {"module.off", 1}, {"module.old", 2}, {"module.third", 7},
                     {"module.absent", 1, true}}});
}

std::string whole; // the state after a complete installation
int all = 0; // and its number of steps

void complete()
{
  World w;
  Prepare(w);
  w.Start();
  auto job = w.Job(X, THIRD);
  disk::whole = disk::folders = 0;
  steps.dirty.insert("a large copy to the same disk");
  const bool done = job.DoWork();
  check("nothing else that is being copied is waited for",
        steps.dirty.contains("a large copy to the same disk") && !disk::whole && disk::folders == 1);
  whole = w.All();
  all = steps.count;
  auto& m = *w.manager;
  check("an add-on is installed with all that it needs",
        done && job.error.empty() && w.Temp().empty() &&
            job.after == std::vector<std::string>{"module.old 2 updated dependency",
                                                  "module.new 5 new dependency",
                                                  "module.third 7 new dependency",
                                                  "plugin.x 2 updated"},
        w.All());
  check("its package is the first one to be fetched", !job.fetched.empty() && job.fetched[0] == X);
  check("each one has the repository that it comes from",
        m.m_database->rows["module.new"].origin == OFFICIAL &&
            m.m_database->rows["module.third"].origin == THIRD &&
            m.m_database->rows["module.old"].origin == OFFICIAL);
  check("what it needs is enabled",
        m.m_disabled.empty() && m.m_database->rows["module.off"].enabled &&
            m.m_database->rows["module.off2"].enabled && m.m_database->rows["module.old"].enabled);
  const auto at = [&](const std::string& what) { return std::ranges::find(m.events, what) - m.events.begin(); };
  check("it starts after what it needs",
        at("ReInstalled " + X) < std::ssize(m.events) && at("Enabled module.off") < at("ReInstalled " + X) &&
            at("Enabled module.old") < at("ReInstalled " + X) &&
            at("ReInstalled module.new") < at("ReInstalled module.third") &&
            at("ReInstalled module.third") < at("ReInstalled " + X) &&
            at("ReInstalled module.old") == std::ssize(m.events));
  check("each one is told to stop before it is unloaded",
        std::ranges::all_of(std::vector<std::string>{"module.old", X}, [&](const std::string& id)
                            { return at("PreInstall " + id) < at("Unload " + id) && at("Unload " + id) < std::ssize(m.events); }));
  const auto live = w.All();
  w.Start();
  check("and it is all there at the next start", w.All() == live && w.Temp().empty(), w.All());
}

void missing()
{
  for (const std::string name : {X.c_str(), "module.old", "module.new", "module.third"})
  {
    World w;
    Prepare(w);
    w.Start();
    const auto before = w.All();
    auto job = w.Job(X, THIRD);
    job.noPackage = name;
    const bool done = job.DoWork();
    const auto version = std::to_string(name == X ? 2 : name == "module.old" ? 2 : name == "module.new" ? 5 : 7);
    check("nothing changes without the package of " + name,
          !done && w.All() == before && w.Temp().empty() && w.manager->events.empty() && job.after.empty(),
          w.All());
    check("and the user is told that it is " + name,
          job.error == (name == X ? "failed: " + X + ".zip"
                                  : "The dependency on " + name + " version " + version +
                                        " could not be satisfied."),
          job.error);
  }
  {
    World w;
    Prepare(w);
    CAddonRepos::all[THIRD].erase("module.third");
    w.Start();
    const auto before = w.All();
    auto job = w.Job(X, THIRD);
    check("an add-on that nobody has stops it before anything is fetched",
          !job.DoWork() && job.fetched.empty() && w.All() == before &&
              job.error == "The dependency on module.third version 7 could not be satisfied.",
          job.error);
  }
  {
    World w;
    Prepare(w);
    CAddonRepos::all[OFFICIAL].erase("module.new");
    w.Start();
    const auto before = w.All();
    auto job = w.Job(X, THIRD);
    check("so does what an add-on not installed yet needs",
          !job.DoWork() && job.fetched.empty() && w.All() == before &&
              job.error == "The dependency on module.new version 5 could not be satisfied.",
          job.error);
  }
}

void failing()
{
  int undone = 0, installed = 0;
  std::string bad;
  for (int step = 1; step <= all; ++step)
  {
    World w;
    Prepare(w);
    w.Start();
    const auto before = w.All();
    steps.failAt = step;
    auto job = w.Job(X, THIRD);
    const bool done = job.DoWork();
    steps.failAt = 0;
    const auto what = std::format(" [step {}: {}] ", step, steps.failed);
    const auto after = w.All();
    // The origin is written after the installation. What was there may stay disabled, as always.
    const bool good = done ? after == whole || steps.failed.starts_with("database: origin") ||
                                 steps.failed.starts_with("database: enable module.off")
                           : after == before && !job.error.empty();
    w.Start();
    const auto next = w.All();
    if (!good || next != after || !w.Temp().empty())
      bad += what + (done ? "" : "not ") + "installed: " + after + " next: " + next + " temp: " + w.Temp();
    (done ? installed : undone) += 1;
  }
  check(std::format("whatever step fails, all or nothing changes ({} steps)", all), bad.empty(), bad);
  check("and both happen", undone > 10 && installed > 3, std::format("{} {}", undone, installed));
}

// Run something that ends at a step. \return false if it got to its own end
bool Ends(int step, bool power, const std::function<void()>& run)
{
  steps.count = 0;
  steps.endAt = step;
  steps.power = power;
  try
  {
    run();
  }
  catch (const Ended&)
  {
  }
  const bool ended = steps.ended;
  steps.endAt = 0;
  steps.ended = false;
  if (ended)
  {
    steps.dirty.clear();
    steps.written.clear();
  }
  return ended;
}

void ending(bool power)
{
  const std::string how = !power ? "the end of Kodi"
                          : disk::journal ? "a power cut" : "a power cut without a journal in the disk";
  int undone = 0, installed = 0;
  std::string bad, again;
  for (int step = 1; step <= all; ++step)
  {
    // if there is something to undo, the start after it ends as well, at each of its steps
    for (int next = 0;; ++next)
    {
      World w;
      Prepare(w);
      w.Start();
      const auto before = w.All();
      assert(Ends(step, power, [&] { w.Job(X, THIRD).DoWork(); }));
      const bool undo = w.Temp().find(".journal") != std::string::npos;
      const bool twice = next && Ends(next, power, [&] { w.Start(); });
      if (next && !twice)
        break;
      w.Start();
      const auto after = w.All();
      const bool good = (after == before || after == whole) && w.Temp().empty();
      if (!good)
        (next ? again : bad) += std::format(" [step {}/{}] {} temp: {}", step, next, after, w.Temp());
      if (!next)
        (after == before ? undone : installed) += 1;
      if (!undo)
        break;
    }
  }
  check(how + " at any step leaves all or nothing", bad.empty(), bad);
  check(how + " again while that is undone changes nothing", again.empty(), again);
  check(how + ": both happen", undone > 10 && installed > 3, std::format("{} {}", undone, installed));
}

void cancel()
{
  std::string bad;
  int canceled = 0;
  for (int at = 1; at <= all; ++at)
  {
    World w;
    Prepare(w);
    w.Start();
    const auto before = w.All();
    auto job = w.Job(X, THIRD);
    job.cancelAt = at;
    if (job.DoWork())
      break;
    ++canceled;
    if (w.All() != before || !w.Temp().empty() || !w.manager->events.empty() || !job.error.empty())
      bad += std::format(" [{}] {} {}", at, w.All(), job.error);
  }
  check("a cancellation leaves what there was, and is no error", bad.empty(), bad);
  check("it can be canceled until the last package is unpacked", canceled == 5, std::to_string(canceled));
}

void inUse()
{
  {
    World w;
    Prepare(w);
    CAddonRepos::all[OFFICIAL]["module.old"].binary = true;
    Put(w.root + "/home/addons/module.old", {"module.old", 1, {}, true});
    IAddon::inUse = {"module.old"};
    w.Start();
    const auto before = w.All();
    auto job = w.Job(X, THIRD);
    check("an add-on in use can't be updated for another one",
          !job.DoWork() && w.All() == before && w.Temp().empty() &&
              job.error == "The dependency on module.old version 2 could not be satisfied.",
          job.error + w.All());
    check("and that one isn't stopped for it",
          std::ranges::find(w.manager->events, "Unload " + X) == w.manager->events.end() &&
              std::ranges::find(w.manager->events, "PreInstall " + X) == w.manager->events.end());
  }
  {
    World w;
    Prepare(w);
    Put(w.root + "/home/addons/" + X, {X, 1, {}, true});
    IAddon::inUse = {X};
    w.Start();
    const auto before = w.All();
    auto job = w.Job(X, THIRD);
    check("an add-on in use is updated another time, without a word",
          !job.DoWork() && w.All() == before && w.Temp().empty() && job.error.empty(), job.error);
  }
}

void provenance()
{
  const auto from = [](World& w, const std::string& id, const std::string& repo)
  {
    w.Start();
    auto job = w.Job(id, repo);
    const bool done = job.DoWork();
    if (!done)
      return job.error;
    std::string text;
    for (const auto& [name, row] : w.manager->m_database->rows)
      if (name.starts_with("dep."))
        text += name + "<" + row.origin + " ";
    return text;
  };
  const auto fill = [](World& w)
  {
    Prepare(w);
    w.Offered(LE, {"dep.controller", 9, {}});
    CAddonRepos::all[LE].erase("dep.controller");
    w.Offered(OFFICIAL, {"dep.controller", 1, {}});
    w.Offered(OFFICIAL, {"dep.requests", 2, {}});
    w.Offered(LE, {"game.core", 1, {{"dep.controller", 1}}});
    w.Offered(THIRD, {"plugin.requests", 1, {{"dep.requests", 1}, {"dep.own", 1}}});
    w.Offered(THIRD, {"dep.own", 1, {{"dep.requests", 1}}});
    w.Offered(OTHER, {"dep.elsewhere", 1, {}});
    w.Offered(THIRD, {"plugin.elsewhere", 1, {{"dep.elsewhere", 1}}});
    w.Offered(OTHER, {"dep.requests", 3, {}});
  };
  {
    World w;
    fill(w);
    const auto got = from(w, "game.core", LE);
    check("one official repository gives what an add-on of the other needs",
          got == "dep.controller<repository.xbmc.org ", got);
  }
  {
    World w;
    fill(w);
    const auto got = from(w, "plugin.requests", THIRD);
    check("a third-party add-on gets official modules, and those of its own repository",
          got == "dep.own<repository.third dep.requests<repository.xbmc.org ", got);
  }
  {
    World w;
    fill(w);
    const auto got = from(w, "plugin.elsewhere", THIRD);
    check("nothing comes from a repository that has nothing to do with it",
          got == "The dependency on dep.elsewhere version 1 could not be satisfied.", got);
  }
  {
    World w;
    fill(w);
    CAddonSystemSettings::GetInstance().mode = AddonRepoUpdateMode::ANY_REPOSITORY;
    const auto got = from(w, "plugin.requests", THIRD);
    check("a newer one of any repository, if the user has asked for it",
          got == "dep.own<repository.third dep.requests<repository.other ", got);
  }
  {
    World w;
    fill(w);
    // it also says so if it is a file: without a repository, only the official ones
    w.Start();
    auto addon = std::make_shared<IAddon>();
    addon->m = CAddonRepos::all[THIRD]["plugin.requests"];
    CAddonInstallJob job(addon, nullptr);
    check("an add-on from a file gets no module of a third-party repository",
          !job.DoWork() && job.error == "The dependency on dep.own version 1 could not be satisfied.",
          job.error);
  }
}

void repositories()
{
  const auto install = [](std::vector<DependencyInfo> needs)
  {
    World w;
    Prepare(w);
    w.Start();
    auto addon = std::make_shared<IAddon>();
    addon->m = {"repository.new", 1, std::move(needs)};
    Put(w.root + "/packages/repository.new-1", addon->m);
    CAddonInstallJob job(addon, nullptr);
    if (!job.DoWork())
      return job.error;
    std::string text;
    for (const auto& [id, origin] : job.recorded)
      text += id + (origin == id ? " of its own " : " ");
    return text;
  };
  check("a repository is installed, and gives its own updates", install({{"xbmc.addon", 12}}) == "repository.new of its own ");
  check("one that needs nothing too", install({}) == "repository.new of its own ");
  check("one that needs only other add-ons isn't", install({{"module.new", 1}}) == "#24088");
  check("one that also needs other add-ons is, as always",
        install({{"xbmc.addon", 12}, {"module.new", 1}}) == "module.new repository.new of its own ");
}

void shapes()
{
  {
    World w;
    Prepare(w);
    w.Offered(THIRD, {"plugin.ring", 1, {{"module.ring", 1}}});
    w.Offered(THIRD, {"module.ring", 1, {{"module.ring2", 1}, {"plugin.ring", 1}}});
    w.Offered(THIRD, {"module.ring2", 1, {{"module.ring", 1}}});
    w.Start();
    auto job = w.Job("plugin.ring", THIRD);
    check("add-ons that need each other are installed once",
          job.DoWork() && job.after.size() == 3 && w.manager->m_installedAddons.contains("module.ring2"));
  }
  {
    World w;
    Prepare(w);
    w.Offered(THIRD, {"plugin.two", 1, {{"module.one", 1}, {"module.new", 6}}});
    w.Offered(THIRD, {"module.one", 1, {{"module.new", 5}}});
    w.Start();
    const auto before = w.All();
    auto job = w.Job("plugin.two", THIRD);
    check("a version that one of them can't use stops it",
          !job.DoWork() && w.All() == before &&
              job.error == "The dependency on module.new version 6 could not be satisfied.",
          job.error);
  }
  {
    World w;
    Prepare(w);
    w.Installed({"module.lame", 1, {{"module.gone", 1}}}, THIRD);
    w.Offered(THIRD, {"plugin.lame", 1, {{"module.lame", 1}}});
    w.Start();
    auto job = w.Job("plugin.lame", THIRD);
    check("what an installed one lacks has to exist, as always",
          !job.DoWork() && job.error == "The dependency on module.gone version 1 could not be satisfied.",
          job.error);
    w.Offered(OTHER, {"module.gone", 1, {}});
    auto later = w.Job("plugin.lame", THIRD);
    check("wherever that is, and it isn't brought",
          later.DoWork() && !w.manager->m_installedAddons.contains("module.gone"), later.error);
  }
  {
    World w;
    Prepare(w);
    Put(w.root + "/home/addons/module.never", {"module.never", 1, {}});
    std::ofstream(w.root + "/profile0/addons", std::ios::app) << "module.never 0 0 " << OFFICIAL << '\n';
    w.Offered(THIRD, {"plugin.optional", 1,
                      {{"module.never", 1, true}, {"module.off2", 1, true}, {"module.new", 1, true}}});
    w.Start();
    auto job = w.Job("plugin.optional", THIRD);
    check("an optional one is enabled if it is there, and not brought if not, as always",
          job.DoWork() && !w.manager->IsAddonDisabled("module.never") &&
              !w.manager->IsAddonDisabled("module.off2") &&
              !w.manager->m_installedAddons.contains("module.new"));
  }
  {
    // (3.0) what a person has turned off: module.off, and module.old, which is too old too
    World w;
    Prepare(w);
    w.Offered(THIRD, {"plugin.optional", 1, {{"module.off", 1, true}, {"module.old", 2, true}}});
    w.Start();
    auto job = w.Job("plugin.optional", THIRD);
    const bool done = job.DoWork();
    check("an optional one that somebody has turned off doesn't stop it", done && job.error.empty(),
          job.error);
    check("it stays off, and what it needs is left as it was",
          w.manager->GetDisabledReason("module.off") == AddonDisabledReason::USER &&
              w.manager->GetDisabledReason("module.off2") == AddonDisabledReason::INCOMPATIBLE,
          w.Memory());
    check("nor is it updated",
          w.manager->GetDisabledReason("module.old") == AddonDisabledReason::USER &&
              w.manager->m_installedAddons.at("module.old")->m.version == 1,
          w.Memory());
    w.Start();
    check("and it is off at the next start",
          w.manager->GetDisabledReason("module.off") == AddonDisabledReason::USER &&
              w.manager->m_installedAddons.contains("plugin.optional"),
          w.Memory());
  }
  {
    World w;
    Prepare(w);
    w.Offered(THIRD, {"plugin.both", 1, {{"module.off", 1, true}, {"module.uses", 1}}});
    w.Offered(THIRD, {"module.uses", 1, {{"module.off", 1}}});
    w.Start();
    auto job = w.Job("plugin.both", THIRD);
    check("one that another add-on of the same installation can't do without is turned on for it",
          job.DoWork() && !w.manager->IsAddonDisabled("module.off"), job.error);
  }
}

void together()
{
  // What both bring is installed once, and the second one waits for it.
  for (const bool fails : {false, true})
  {
    World w;
    Prepare(w);
    w.Offered(THIRD, {"plugin.a", 1, {{"module.new", 5}}});
    w.Offered(THIRD, {"plugin.b", 1, {{"module.new", 5}}});
    w.Start();
    auto& installer = CAddonInstaller::GetInstance();
    auto a = w.Job("plugin.a", THIRD), b = w.Job("plugin.b", THIRD);
    installer.m_downloadJobs.emplace("plugin.a", 1);
    installer.m_downloadJobs.emplace("plugin.b", 2);
    bool second = false, alone = true;
    std::thread other;
    a.onFetch = [&]
    {
      if (!other.joinable())
        other = std::thread([&] { turns::Turn turn; second = b.DoWork(); });
      turns::Wait(20ms);
      alone = alone && b.fetched.empty();
    };
    a.noPackage = fails ? "module.new" : "";
    bool first = false;
    {
      turns::Turn turn;
      first = a.DoWork();
    }
    other.join();
    installer.m_downloadJobs.clear();
    if (fails)
      check("the one that waited tries if it fails",
            alone && !first && second && b.after.size() == 2 && !w.manager->m_installedAddons.contains("plugin.a"));
    else
      check("two installations bring what both need once",
            alone && first && second && a.after.size() == 2 && b.after.size() == 1 && b.fetched.size() == 1);
  }
}

void rings()
{
  // Add-ons that need each other, asked for at once: one of them brings all, and the others wait for it. Its
  // package can be missing, or the user can take it back: then the next one brings them, or says why not.
  enum class Way { ALL, MISSING, CANCELLED, ELSEWHERE };
  for (const int ring : {2, 3})
    for (const auto way : {Way::ALL, Way::MISSING, Way::CANCELLED, Way::ELSEWHERE})
    {
      World w;
      Prepare(w);
      std::vector<std::string> ids;
      for (int i = 0; i < ring; ++i)
        ids.push_back("plugin.ring" + std::to_string(i));
      for (int i = 0; i < ring; ++i)
        for (const auto& repo : {THIRD, OTHER})
          w.Offered(repo, {ids[i], 1, {{ids[(i + 1) % ring], 1}}});
      w.Start();
      auto& installer = CAddonInstaller::GetInstance();
      std::vector<CAddonInstallJob> jobs;
      std::vector<char> done(ring);
      std::vector<std::thread> threads;
      std::atomic<int> waiting{0}, fetching{0};
      std::atomic<bool> fails{way == Way::MISSING || way == Way::CANCELLED};
      const auto gaveWay = [&]
      {
        std::unique_lock lock(installer.m_critSection);
        return std::ranges::count_if(installer.m_downloadJobs, [](const auto& job) { return job.second.gaveWay; });
      };
      for (int i = 0; i < ring; ++i)
      {
        installer.m_downloadJobs.emplace(ids[i], i + 1);
        jobs.push_back(w.Job(ids[i], way == Way::ELSEWHERE && i ? OTHER : THIRD));
      }
      for (int i = 0; i < ring; ++i)
        jobs[i].onFetch = [&, i]
        {
          // The first one goes on once all others have given way to it
          if (fetching++)
            return;
          for (int n = 0; n < 400 && gaveWay() < ring - 1; ++n)
            turns::Wait(5ms);
          waiting = gaveWay();
          if (fails && way == Way::MISSING)
            jobs[i].noPackage = ids[i];
          else if (fails)
            jobs[i].cancelAt = 1;
        };
      for (int i = 0; i < ring; ++i)
        threads.emplace_back(
            [&, i]
            {
              turns::Turn turn;
              done[i] = jobs[i].DoWork();
              std::unique_lock lock(installer.m_critSection);
              if (const auto job = installer.m_downloadJobs.find(ids[i]); job != installer.m_downloadJobs.end())
                installer.RemoveJob(job);
            });
      for (auto& thread : threads)
        thread.join();
      const auto how = std::format(" ({} of them, {})", ring, static_cast<int>(way));
      const int well = std::ranges::count(done, 1);
      const int told = std::ranges::count_if(jobs, [](const auto& job) { return !job.error.empty(); });
      size_t fetched = 0;
      for (const auto& job : jobs)
        fetched += job.fetched.size();
      check("those that need each other wait for the one that brings them" + how,
            waiting == ring - 1 && installer.m_downloadJobs.empty());
      const bool brought = std::ranges::all_of(ids, [&](const auto& id) { return w.manager->m_installedAddons.contains(id); });
      check("and all of them end, or say why not" + how, brought && well == (fails ? ring - 1 : ring) &&
                                                          told == (way == Way::MISSING ? 1 : 0));
      if (way == Way::ELSEWHERE) // each one from the repository that it was asked for from
        check("the same version of another repository is not taken for it" + how,
              std::ranges::all_of(ids, [&](const auto& id)
                                  { return w.manager->m_installedAddons.at(id)->Origin() ==
                                           (id == ids[0] ? "repository.third" : "repository.other"); }));
      else
        check("each one is brought once" + how, fetched == static_cast<size_t>(ring + (fails ? 1 : 0)));
    }
  {
    // While one that gave way is brought by another installation, nobody else installs it, also if the user takes
    // back what was asked for
    auto& installer = CAddonInstaller::GetInstance();
    using enum CAddonInstaller::Reservation;
    auto& jobs = installer.m_downloadJobs;
    for (const char* id : {"a", "b", "c", "d"})
      jobs.emplace(id, 1);
    bool good = installer.ReserveDependencies("a", {"b"}) == BUSY && installer.ReserveDependencies("b", {"a"}) == MUTUAL &&
                !installer.TakeBack("b");
    check("another one that needs them waits", installer.ReserveDependencies("d", {"a"}) == BUSY &&
                                                    installer.ReserveDependencies("d", {"b", "a"}) == BUSY);
    check("one that gives way is free for the others", good && installer.ReserveDependencies("c", {"b", "x"}) == DONE);
    check("and not once it is taken", installer.ReserveDependencies("d", {"b"}) == BUSY &&
                                          installer.ReserveDependencies("a", {"b"}) == BUSY && !installer.TakeBack("b"));
    installer.RemoveJob(jobs.find("b"));
    check("nor if it is taken back then", installer.ReserveDependencies("a", {"b"}) == BUSY && installer.TakeBack("b"));
    installer.ReleaseDependencies({"b", "x"});
    check("until that one ends", installer.ReserveDependencies("a", {"b"}) == DONE && !jobs.contains("x"));
    jobs.clear();
    jobs.emplace("a", 1);
    installer.ReserveDependencies("a", {"x"});
    installer.m_idle.set = 0;
    installer.ReleaseDependencies({"x"});
    const bool busy = !installer.m_idle.set;
    installer.ReserveDependencies("a", {"x"});
    installer.RemoveJob(jobs.find("a"));
    installer.ReleaseDependencies({"x"});
    check("who waits for all installations goes on after the last one", busy && installer.m_idle.set == 1 && jobs.empty());
    for (const char* id : {"a", "b", "c"})
      jobs.emplace(id, 1);
    installer.ReserveDependencies("a", {"b"});
    installer.ReserveDependencies("b", {"a"});
    installer.ReserveDependencies("c", {"b"});
    installer.RemoveJob(jobs.find("a"));
    good = !installer.TakeBack("b");
    installer.ReleaseDependencies({"b"});
    check("it goes on when it is free and the other has ended", good && jobs.contains("b") && installer.TakeBack("b") &&
                                                                     installer.ReserveDependencies("c", {"b"}) == BUSY);
    jobs.clear();
  }
}

void order()
{
  const auto sort = [](const std::vector<Manifest>& list)
  {
    World w;
    Prepare(w);
    w.Start();
    std::vector<AddonPtr> updates;
    for (const auto& m : list)
      updates.emplace_back(std::make_shared<IAddon>())->m = m;
    alarm(10);
    w.manager->SortByDependencies(updates);
    alarm(0);
    std::string text;
    for (const auto& addon : updates)
      text += addon->ID() + " ";
    return text;
  };
  auto got = sort({{"a", 1, {{"b", 1}}}, {"b", 1, {{"c", 1}}}, {"c", 1, {}}, {"d", 1, {{"x", 1}}}});
  check("an update comes after those that it needs", got == "c d b a ", got);
  got = sort({{"a", 1, {{"b", 1}}}, {"b", 1, {{"a", 1}}}, {"c", 1, {}}, {"d", 1, {{"d", 1}}}});
  check("updates that need each other, or themselves, come as well", got == "c a b d ", got);
}

void leftovers()
{
  {
    World w;
    Prepare(w);
    const auto temp = w.root + "/home/addons/temp/";
    Put(temp + "1.new", {"plugin.y", 1, {}});
    Put(temp + "2.old", {"plugin.z", 1, {}});
    Put(temp + "3f0c", {"plugin.before", 1, {}});
    std::ofstream(temp + "4.journal") << "install 5 plugin.x\n";
    w.Start();
    check("what an installation leaves is deleted at the next start, and only that",
          w.Temp() == "3f0c " && w.manager->m_installedAddons.contains(X), w.Temp());
  }
  for (const std::string line : {"install ../../x plugin.x", "install 1 ..", "update 1 a/b", "erase 1 plugin.x"})
  {
    World w;
    Prepare(w);
    std::ofstream(w.root + "/home/addons/temp/4.journal") << "database d\n" << line << "\nend\n";
    w.Start();
    check("a journal that says '" + line + "' does nothing",
          w.Temp().empty() && w.manager->m_installedAddons.size() == 10, w.Temp());
  }
  {
    // the first step that finds the second new add-on in its place
    int step = 1;
    for (bool there = false; !there && step < all; ++step)
    {
      World w;
      Prepare(w);
      w.Start();
      assert(Ends(step, false, [&] { w.Job(X, THIRD).DoWork(); }));
      there = fs::exists(w.root + "/home/addons/module.third");
    }
    World w;
    Prepare(w);
    w.Start();
    const auto before = w.All();
    assert(Ends(step, false, [&] { w.Job(X, THIRD).DoWork(); }));
    steps.failAt = steps.count + 1;
    w.Start();
    steps.failAt = 0;
    const bool waits = !w.Temp().empty();
    w.Start();
    check("what can't be put back at one start is put back at the next one",
          waits && w.All() == before && w.Temp().empty(), w.All() + w.Temp());
  }
  {
    World w;
    Prepare(w);
    w.Start();
    const auto temp = w.root + "/home/addons/temp/";
    std::ofstream(temp + "4.journal") << "database elsewhere\ndisabled 1 " << OTHER << "\nend\n";
    std::ofstream(temp + "5.journal")
        << "database " << w.root << "/profile0/\ndisabled 2 " << X << "\nend\n";
    w.Start();
    check("the state of an add-on goes back to the profile that has it",
          w.manager->GetDisabledReason(X) == AddonDisabledReason::INCOMPATIBLE &&
              !w.manager->IsAddonDisabled(OTHER) && w.Temp().empty(),
          w.Memory());
  }
}

int main(int argc, char** argv)
{
  CLog::print = getenv("INSTALL_LOG") != nullptr;
  World::base = fs::absolute(argv[0]).string() + ".worlds";
  fs::remove_all(World::base);
  const auto end = []
  {
    fs::remove_all(World::base);
    std::cout << "INSTALL " << (failures ? "FAILED" : "PASSED") << " (" << failures << " failed)\n";
    return failures ? 1 : 0;
  };
  // Apart, as a change of the code can make them wait for ever, or fail in more ways than one.
  if (argc > 1 && std::string_view(argv[1]) == "rings")
  {
    alarm(20);
    rings();
    return end();
  }
  complete();
  missing();
  failing();
  ending(false);
  ending(true);
  disk::journal = false;
  disk::whole = disk::folders = 0;
  ending(true);
  check("the whole disk is synced there", disk::whole && !disk::folders);
  disk::journal = true;
  cancel();
  inUse();
  provenance();
  repositories();
  shapes();
  together();
  order();
  leftovers();
  return end();
}
