/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Exercise both per-film stores with Kodi's methods and in-memory profile folders.
#include "settings/HadesProfiles.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVOutputMemory.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include <sys/types.h>

namespace
{
int checks = 0, failed = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failed;
}
constexpr int LOGWARNING = 1, LOGINFO = 0;
struct CLog
{
  template<typename... T>
  static void Log(int, const char*, T&&...) {}
};
struct StringUtils
{
  static std::string Format(const char*, const std::string&) { return {}; }
};
std::string folder;
std::map<std::string, std::string> files;
int loads = 0, writes = 0;
int64_t bias = 0;
size_t chunk = 1024;
bool failRead = false, readError = false, shortWrite = false, renameError = false;
std::string switchOnClose;
std::string Resolve(const std::string& name)
{
  constexpr std::string_view prefix = "special://profile/";
  return name.starts_with(prefix) ? folder + name.substr(prefix.size()) : name;
}
} // namespace

struct CSpecialProtocol
{
  static void SetPath(const char*, const std::string& value) { folder = value; }
  static std::string GetPath(const char*) { return folder; }
  static std::string TranslatePath(const std::string& name) { return Resolve(name); }
  inline static void* m_profileManager{nullptr};
  static void UnregisterProfileManager();
  static void SetProfilePath(const std::string& dir);
  static std::shared_ptr<const std::string> ProfileDirectory();
};
struct URIUtils
{
  static std::string AddFileToFolder(const std::string& dir, const std::string& name)
  {
    return dir + (dir.ends_with('/') ? "" : "/") + name;
  }
};

namespace XFILE
{
class CFile
{
  std::string path;

public:
  static bool Exists(const std::string& name, bool) { return files.contains(Resolve(name)); }
  size_t cursor{0};
  bool Open(const std::string& name)
  {
    ++loads;
    path = Resolve(name);
    return !readError && files.contains(path);
  }
  int64_t GetLength() const { return static_cast<int64_t>(files.at(path).size()) + bias; }
  ssize_t Read(char* data, size_t size)
  {
    if (failRead)
      return -1;
    const size_t n = files.at(path).copy(data, std::min(size, chunk), cursor);
    cursor += n;
    return static_cast<ssize_t>(n);
  }
  bool OpenForWrite(const std::string& name, bool overwrite)
  {
    ++writes;
    path = Resolve(name);
    if (overwrite)
      files[path].clear();
    return true;
  }
  ssize_t Write(const char* text, size_t size)
  {
    const size_t bytes = shortWrite && size ? size - 1 : size;
    files[path].assign(text, bytes);
    return static_cast<ssize_t>(bytes);
  }
  void Close()
  {
    if (!switchOnClose.empty())
      CSpecialProtocol::SetProfilePath(std::exchange(switchOnClose, {}));
  }
  static bool Rename(const std::string& from, const std::string& to)
  {
    if (renameError || !files.contains(Resolve(from)))
      return false;
    files[Resolve(to)] = files.at(Resolve(from));
    files.erase(Resolve(from));
    return true;
  }
};
} // namespace XFILE

namespace KODI::UTILITY
{
struct CDigest
{
  enum class Type { SHA256 };
  static std::string Calculate(Type, const std::string& path) { return path; }
};
} // namespace KODI::UTILITY

// PROFILE_DIRECTORY

// FILE_STORE

namespace KODI::SETTINGS::PROFILES
{
constexpr const char* SETTING_ON = "profiles";
std::string switchDuringDecision;
struct CSettings
{
  bool GetSetting(const char*) const { return true; }
  bool GetBool(const char*) const { return true; }
};
std::shared_ptr<CSettings> SettingsNow() { return std::make_shared<CSettings>(); }
std::vector<Profile> Saved(const CSettings&, std::string*)
{
  Profile warm, cool;
  warm.name = "Warm";
  warm.sets.push_back({"brightness", 4});
  cool.name = "Cool";
  cool.sets.push_back({"brightness", 2});
  return {warm, cool};
}
bool ValidFor(const CSettings&, const std::string&, int) { return true; }
std::optional<int> CurrentOf(const CSettings&, const std::string&)
{
  if (!switchDuringDecision.empty())
    CSpecialProtocol::SetProfilePath(std::exchange(switchDuringDecision, {}));
  return 0;
}
// PICTURE_STORE
} // namespace KODI::SETTINGS::PROFILES

namespace DVBRIDGE
{
std::atomic<int> g_dvOutputChoice = 0;
int GetOutputChoice() { return g_dvOutputChoice.load(); }
std::string DVChoiceName(int) { return {}; }
// OUTPUT_STORE
} // namespace DVBRIDGE

namespace
{
namespace P = KODI::SETTINGS::PROFILES;
namespace D = DVBRIDGE;
const std::string film(64, 'a'), other(64, 'b');
const std::string picture = "hades-picture-profile.txt", output = "hades-dv-output.txt";
const std::string a = "/alice/", b = "/bob/", c = "/guest/";
const P::Chosen warm{false, "Warm"}, cool{false, "Cool"}, none{true, {}};
void Open(const std::string& key)
{
  D::g_dvOutputChoice = 0;
  D::g_dvChoiceKept = false;
  D::g_dvFileKey.clear();
  // OPEN_STORES
}
std::optional<P::Chosen> Choice()
{
  uint64_t generation;
  return P::ChosenForFile(generation);
}
void Choose(const std::optional<P::Chosen>& chosen)
{
  uint64_t generation;
  P::ChosenForFile(generation);
  P::ChooseForFile(chosen, generation);
}
void Pick(const std::optional<P::Chosen>& chosen, int value)
{
  Choose(chosen);
  D::g_dvOutputChoice = value;
  D::KeepOutputChoice();
}
bool Matches(const std::optional<P::Chosen>& expected, int value)
{
  return Choice() == expected && D::GetOutputChoice() == value &&
         D::g_dvChoiceKept == (value > 0);
}
} // namespace

int main()
{
  files[a + picture] = film + " =Warm\n";
  files[a + output] = film + " 2\n";
  files[b + picture] = film + " =Cool\n";
  files[b + output] = film + " 4\n";
  CSpecialProtocol::SetProfilePath(a);
  Open(film);
  Check(Matches(warm, 2), "the first account's choices");
  Open(film);
  Pick(warm, 2);
  Check(loads == 2 && writes == 0, "no extra reads or writes for unchanged choices");
  CSpecialProtocol::SetProfilePath(b);
  Open(film);
  Check(Choice() == cool, "the second picture profile for the same film");
  Check(D::GetOutputChoice() == 4 && D::g_dvChoiceKept, "the second output for the same film");
  Open(other);
  Check(Matches({}, 0), "a different film starts in automatic mode");
  Pick(none, 8);
  Check(files[b + picture] == other + " -\n" + film + " =Cool\n", "keep the second profile list");
  Check(files[b + output] == other + " 8\n" + film + " 4\n", "keep the second output list");
  CSpecialProtocol::SetProfilePath(a);
  Open(other);
  Check(!Choice(), "no picture choice from the second user");
  Check(D::GetOutputChoice() == 0, "no output choice from the second user");
  Open(film);
  Check(Matches(warm, 2), "the first account still has both choices");
  CSpecialProtocol::SetProfilePath(c);
  Open(film);
  Check(Matches({}, 0), "no memory files in the new account");
  Pick(cool, 5);
  Check(files[c + picture] == film + " =Cool\n" && files[c + output] == film + " 5\n",
        "creating files in a new account starts with empty lists");
  CSpecialProtocol::SetProfilePath(b);
  Open(other);
  Check(Matches(none, 8), "restore both choices after switching back");
  Pick({}, 0);
  Check(files[b + picture] == film + " =Cool\n" && files[b + output] == film + " 4\n",
        "forgetting one title leaves the other intact");
  Open(film);
  Open("");
  Check(Matches({}, 0), "a missing film key drops the previous choices");
  const auto before = files;
  Pick(warm, 6);
  Check(files == before, "a missing film key cannot replace a previous choice");
  Open(film);
  CSpecialProtocol::SetProfilePath(a);
  Pick(none, 7);
  Check(files == before, "a delayed choice after logout cannot change either account");
  Check(!Choice(), "a closed profile's selection is not displayed");
  CSpecialProtocol::SetProfilePath(b);
  Pick(none, 6);
  Check(files == before, "returning to the same directory does not revive an old film");
  CSpecialProtocol::SetProfilePath("");
  Open(film);
  Pick(cool, 4);
  Check(files == before && !Choice(), "no access without a profile directory");
  constexpr const char* failures[] = {"open", "read", "one extra byte", "one byte short",
                                      "size limit"};
  for (int fault : {0, 1, 2, 3, 4})
  {
    const std::string reason = std::string(" (") + failures[fault] + ")";
    CSpecialProtocol::SetProfilePath(a);
    readError = fault == 0;
    failRead = fault == 1;
    bias = fault == 2 ? 1 : fault == 3 ? -1 : fault == 4 ? 1024 * 1024 : 0;
    Open(film);
    Check(Matches({}, 0), "do not restore choices from an unreadable or incomplete file" + reason);
    Pick(cool, 5);
    Check(files == before, "never replace an unreadable list" + reason);
    readError = failRead = false;
    bias = 0;
    chunk = 3;
    Open(film);
    Check(Matches(warm, 2), "retry after a read failure and assemble a fragmented read" + reason);
  }
  for (bool shortOnly : {true, false})
  {
    const std::string reason = shortOnly ? " (short write)" : " (rename)";
    const auto saved = files;
    shortWrite = shortOnly;
    renameError = !shortOnly;
    Pick(none, 6);
    Check(files.at(a + picture) == saved.at(a + picture) &&
          files.at(a + output) == saved.at(a + output), "a write error leaves both originals intact" + reason);
    shortWrite = renameError = false;
    Pick(none, 6);
    Check(files.at(a + picture) == film + " -\n" && files.at(a + output) == film + " 6\n",
          "retry an unchanged choice after a failed save" + reason);
    Pick(warm, 2);
    Check(files == before, "retry replaces the temporary files" + reason);
  }
  switchOnClose = b;
  Choose(cool);
  Check(files.at(a + picture) == film + " =Cool\n" && files.at(b + picture) == before.at(b + picture),
        "switching just before a picture rename cannot redirect it");
  CSpecialProtocol::SetProfilePath(a);
  Open(film);
  switchOnClose = b;
  D::g_dvOutputChoice = 8;
  D::KeepOutputChoice();
  Check(files.at(a + output) == film + " 8\n" && files.at(b + output) == before.at(b + output),
        "switching just before an output rename cannot redirect it");
  Open(film);
  Check(Matches(cool, 4), "read the account selected during a write");
  Pick({}, 0);
  Check(files[b + picture].empty() && files[b + output].empty(), "remove the last choices");
  CSpecialProtocol::SetProfilePath(b);
  Open(film);
  Check(Matches({}, 0), "empty files are valid lists");
  Pick(none, 8);
  CSpecialProtocol::SetProfilePath(b);
  Open(film);
  Check(Matches(none, 8), "remember new choices after clearing both lists");
  CSpecialProtocol::UnregisterProfileManager();
  const auto last = files;
  Pick(warm, 2);
  Check(files == last && !Choice(), "a closed manager retires the profile");
  CSpecialProtocol::SetProfilePath(a);
  Open(film);
  Choose(warm);
  P::DecideFor(1, {});
  Check(P::g_kept[0].video == 1 && P::g_kept[0].decision &&
        P::g_kept[0].decision->name == "Warm", "first picture uses the chosen profile");
  CSpecialProtocol::SetProfilePath(b);
  P::DecideFor(2, {});
  Check(P::g_kept[0].video != 2, "ignore a first picture from the previous account");
  Open(film);
  Choose(cool);
  P::switchDuringDecision = a;
  P::DecideFor(3, {});
  Check(P::switchDuringDecision.empty() && P::g_kept[0].video != 3,
        "ignore a decision interrupted by a profile switch");
  P::switchDuringDecision.clear();
  CSpecialProtocol::SetProfilePath(a);
  Open(film);
  P::DecideFor(4, {});
  Check(P::g_kept[0].video == 4 && P::g_kept[0].decision &&
        P::g_kept[0].decision->name == "Warm", "the next film still gets its own decision");
  Choose(cool);
  Check(P::g_kept[0].video == 4 && P::g_kept[0].decision &&
        P::g_kept[0].decision->name == "Cool", "changing a choice updates the current video");
  // A hand selection can arrive after another film, a profile change or another dialog.
  CSpecialProtocol::SetProfilePath("/screen/");
  Open(film);
  uint64_t menu = 0;
  int row = -3;
  const auto options = P::ChoicesInUse(row, menu);
  Check(options.size() == 2 && row == -1, "capture the automatic selection and the menu together");
  const auto clean = files;
  const auto oldWrites = writes;
  const auto oldLoads = loads;
  Open(other);
  Check(!P::ChooseForFile(warm, menu), "reject the previous film's dialog");
  Check(!Choice() && files == clean && writes == oldWrites, "a late choice cannot write to the next film");
  Check(loads == oldLoads, "switching films does not reload the two lists");
  P::DecideProfile(5, {}, menu);
  Check(!P::g_fileDecided && P::g_kept[0].video != 5, "ignore old picture facts after opening another film");
  P::ChoicesInUse(row, menu);
  CSpecialProtocol::SetProfilePath("/family/");
  Open(other);
  const auto family = files;
  Check(!P::ChooseForFile(none, menu), "reject the previous account's dialog for the same film");
  Check(files == family && !Choice(), "a late choice cannot write to the next account");
  P::ChoicesInUse(row, menu);
  uint64_t stale = menu;
  Check(P::ChooseForFile(warm, menu) && Choice() == warm, "the active menu can choose a profile");
  Check(!P::ChooseForFile(none, stale) && Choice() == warm, "an older dialog cannot undo a newer selection");
  Check(P::ChooseForFile(cool, menu) && Choice() == cool, "two choices from the same menu");
  Check(P::ChooseForFile({}, menu) && !Choice(), "automatic from the same menu");
  const auto resetWrites = writes;
  Open(other);
  Check(!P::ChooseForFile(cool, menu) && writes == resetWrites, "a reopened file needs a fresh dialog");
  if (checks != 65)
    return 2;
  std::printf("FILM CHOICES %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
