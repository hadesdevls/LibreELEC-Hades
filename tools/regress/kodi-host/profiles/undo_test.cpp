/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Faults while installing the copy for Undo. Only the call to rename in this translation
 *  unit can be made to fail. All other operations use a private directory.
 */
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace KODI::SETTINGS::PROFILES::FILES
{
static bool failRename = false;

static int rename(const char* src, const char* dst)
{
  if (!failRename)
    return ::rename(src, dst);
  errno = ENOSPC;
  return -1;
}
} // namespace KODI::SETTINGS::PROFILES::FILES

#include "settings/HadesProfilesFile.h"

namespace P = KODI::SETTINGS::PROFILES;
namespace F = P::FILES;

static int checks = 0;
static int failed = 0;

static void Need(bool ok, const char* what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what);
  }
}

static bool Directory(const std::string& name)
{
  struct stat st{};
  return lstat(name.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool Missing(const std::string& name)
{
  struct stat st{};
  return lstat(name.c_str(), &st) != 0 && errno == ENOENT;
}

int main()
{
  const char* tmp = std::getenv("TMPDIR");
  std::string folder = std::string(tmp ? tmp : "") + "/profileundo.XXXXXX";
  if (!tmp || !*tmp || !mkdtemp(folder.data()))
  {
    std::printf("FAIL: no private directory\n");
    return 1;
  }
  const std::string incoming = folder + "/incoming.txt";
  const std::string backup = folder + "/" + F::BACKUP_NAME;
  const std::string slot = backup + ".import";
  const std::string previous = "v1;Older,dv,*,*,videoscreen.hadesdvcm40=0";
  const std::string before = "v1;Day,dv,*,*,videoscreen.hadesdvcm40=1";
  const std::string after = "v2;Film,dv,*,*,*:*:23976:p,videoscreen.hadesdvcm40=2";
  std::string stored = before;
  int saves = 0;
  int restores = 0;
  bool saveFails = false;
  bool restoreFails = false;
  bool removeCopy = false;
  const auto yes = [](const auto&) { return F::Answer::YES; };
  const auto valid = [](const auto& key, int n)
  { return key == "videoscreen.hadesdvcm40" && n >= 0 && n <= 4; };
  const auto save = [&](const auto& list)
  {
    ++saves;
    if (saveFails)
      return false;
    stored = P::Serialize(list);
    if (removeCopy)
      unlink(slot.c_str());
    return true;
  };
  const auto restore = [&](const std::string& text)
  {
    ++restores;
    if (restoreFails)
      return false;
    stored = text;
    return true;
  };
  const auto attempt = [&]()
  {
    saves = restores = 0;
    return F::Import(incoming, backup, stored, valid, yes, save, restore);
  };
  const auto failedCleanly = [](const F::Result& r)
  { return r.outcome == F::Outcome::FAILED && !r.restorationFailed && r.path.empty(); };
  Need(F::CreateLocal(incoming, after + "\n"), "profiles to import");

  Need(mkdir(backup.c_str(), 0700) == 0, "a directory in place of Undo");
  Need(failedCleanly(attempt()) && !saves && !restores && stored == before,
       "a directory in place of Undo stops before saving");
  Need(Directory(backup) && Missing(slot) && rmdir(backup.c_str()) == 0,
       "the directory remains intact and no temporary file was left");
  Need(mkdir(slot.c_str(), 0700) == 0, "a directory in the temporary slot");
  Need(failedCleanly(attempt()) && !saves && !restores && stored == before && Directory(slot),
       "an unavailable temporary slot stops before saving");
  Need(rmdir(slot.c_str()) == 0 && Missing(backup), "no directory was moved");

  Need(F::CreateLocal(backup, previous + "\n") && chmod(backup.c_str(), 0400) == 0,
       "a previous Undo with restricted permissions");
  struct stat prior{};
  Need(lstat(backup.c_str(), &prior) == 0, "record the previous Undo");
  const auto untouched = [&]()
  {
    struct stat now{};
    return lstat(backup.c_str(), &now) == 0 && now.st_ino == prior.st_ino &&
           now.st_dev == prior.st_dev && now.st_mode == prior.st_mode &&
           F::ReadLocal(backup).bytes == previous + "\n";
  };
  saveFails = true;
  auto result = attempt();
  Need(failedCleanly(result) && result.notSaved && saves == 1 && !restores &&
           stored == before && untouched() && Missing(slot),
       "a rejected save leaves the previous Undo as it was");
  saveFails = false;
  F::failRename = true;
  for (const std::string& spelling : {before, std::string(), std::string("v1")})
  {
    stored = spelling;
    result = attempt();
    Need(failedCleanly(result) && !result.notSaved && saves == 1 && restores == 1 &&
             stored == spelling && untouched() && Missing(slot),
         "a failed rename restores the exact setting and leaves the previous Undo");
  }
  stored = before;
  saves = restores = 0;
  result = F::Import(incoming, backup, stored, valid, yes, save);
  Need(failedCleanly(result) && stored == before && saves == 2 && !restores &&
           untouched() && Missing(slot),
       "without a separate restore callback the previous profiles are saved again");
  F::failRename = false;
  removeCopy = true;
  result = attempt();
  Need(failedCleanly(result) && saves == 1 && restores == 1 && stored == before &&
           untouched() && Missing(slot),
       "the temporary copy disappeared during the settings change");
  removeCopy = false;
  stored = before;

  F::failRename = true;
  restoreFails = true;
  result = attempt();
  Need(result.outcome == F::Outcome::FAILED && result.restorationFailed && !result.notSaved &&
           saves == 1 && restores == 1 && stored == after && untouched(),
       "a second failure is reported and never presented as a successful import");
  Need(result.path == slot && F::ReadLocal(slot).bytes == before + "\n",
       "the recovery copy remains available");
  F::failRename = false;
  restoreFails = false;
  stored = before;
  result = attempt();
  Need(result.outcome == F::Outcome::DONE && !result.restorationFailed &&
           saves == 1 && !restores && stored == after && F::ReadLocal(backup).bytes == before + "\n",
       "another import saves a working Undo");
  Need(F::ReadLocal(slot).bytes == before + "\n" && Missing(slot + "-2"),
       "a later import never discards a recovery copy");
  struct stat now{};
  Need(lstat(backup.c_str(), &now) == 0 && (now.st_mode & 0777) == 0400,
       "the copy cannot become more widely readable");
  Need(F::Undo(backup, valid, yes, save).outcome == F::Outcome::DONE &&
           stored == before && Missing(backup),
       "normal Undo restores the previous profiles");
  Need(unlink(slot.c_str()) == 0 && unlink(incoming.c_str()) == 0 && rmdir(folder.c_str()) == 0,
       "the directory is empty again");
  if (failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", failed, checks);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failed ? 1 : 0;
}
