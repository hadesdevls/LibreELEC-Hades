/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Exercise both per-film stores with Kodi's methods and in-memory profile folders, and (3.0) two profiles compared
// in the place of the video's own decision.
#include "settings/HadesProfileCompare.h"
#include "settings/HadesProfileTrial.h"
#include "settings/HadesProfiles.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVOutputMemory.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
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
std::string profileFolder, broken;
std::map<std::string, std::string> files;
int loads = 0, writes = 0;
int64_t bias = 0;
size_t chunk = 1024;
bool failRead = false, readError = false, shortWrite = false, renameError = false;
std::string switchOnClose;
std::string Resolve(const std::string& name)
{
  constexpr std::string_view prefix = "special://profile/";
  return name.starts_with(prefix) ? profileFolder + name.substr(prefix.size()) : name;
}
} // namespace

struct CSpecialProtocol
{
  static void SetPath(const char*, const std::string& value) { profileFolder = value; }
  static std::string GetPath(const char*) { return profileFolder; }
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
    return !readError && path != broken && files.contains(path);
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
  // The original per-film tests supply keys. Give each distinct synthetic folder and
  // serialized profile its own valid opaque key without involving a filesystem or TLS.
  static std::string Calculate(Type, const std::string& path)
  {
    if (KODI::SETTINGS::PROFILES::CChosenMemory::ValidKey(path))
      return path;
    static std::map<std::string, std::string> ids;
    if (!ids.contains(path))
    {
      const std::string id = std::to_string(ids.size() + 1);
      ids.emplace(path, std::string(64 - id.size(), '0') + id);
    }
    return ids.at(path);
  }
};
} // namespace KODI::UTILITY

// PROFILE_DIRECTORY

// FILE_STORE

// (the window system told that the video's decision changed: with no lock held, from here or from any thread)
#define HAVE_DVBRIDGE
namespace DVBRIDGE
{
int told = 0;
bool toldUnderLock = false;
void PictureProfileChanged();
} // namespace DVBRIDGE

namespace KODI::SETTINGS::PROFILES
{
constexpr const char* SETTING_ON = "profiles";
std::string switchDuringDecision;
bool enabled = true;
struct CSettings
{
  bool GetSetting(const char*) const { return true; }
  bool GetBool(const char*) const { return enabled; }
  void SetBool(const char*, bool on) const { enabled = on; }
  static constexpr const char* SETTING_VIDEOPLAYER_HADES3DBRIGHTER = "videoplayer.hades3dbrighter";
};
int brighter = 0; // the light of 3D that the settings say
std::optional<int> Override(const char* setting, unsigned int video);
std::shared_ptr<CSettings> SettingsNow() { return std::make_shared<CSettings>(); }
std::vector<Profile> TwoProfiles()
{
  Profile warm, cool;
  warm.name = "Warm";
  warm.sets.push_back({"videoscreen.hadesdvcm40", 4});
  cool.name = "Cool";
  cool.sets.push_back({"videoscreen.hadesdvcm40", 2});
  return {warm, cool};
}
std::vector<Profile> saved = TwoProfiles();
std::vector<Profile> Saved(const CSettings&, std::string*) { return saved; }
// (what is tried in a film and kept in a profile: ../../hades-web/tests/trial_test.inc)
bool refuse = false;
namespace LIST
{
std::vector<Profile> All() { return saved; }
bool Replace(const std::vector<Profile>& profiles)
{
  if (!refuse)
    saved = profiles;
  return !refuse;
}
} // namespace LIST
bool ValidFor(const CSettings&, const std::string&, int) { return true; }
std::optional<int> CurrentOf(const CSettings&, const std::string& id)
{
  if (id == CSettings::SETTING_VIDEOPLAYER_HADES3DBRIGHTER)
    return brighter;
  if (!switchDuringDecision.empty())
    CSpecialProtocol::SetProfilePath(std::exchange(switchDuringDecision, {}));
  return 0;
}
// PICTURE_STORE
// END_OF_PICTURE_STORE
std::optional<int> Override(const char* setting, unsigned int video)
{
  std::unique_lock lock(g_lock);
  for (const Kept& k : g_kept)
    if (k.decision && k.video == video)
      return ValueFor(*k.decision, setting);
  return std::nullopt;
}
} // namespace KODI::SETTINGS::PROFILES

namespace DVBRIDGE
{
// OUTPUT_CHOICE
std::atomic<int> g_dvOutputChoice = 0;
int GetOutputChoice() { return g_dvOutputChoice.load(); }
std::string DVChoiceName(int) { return {}; }
// OUTPUT_STORE
void PictureProfileChanged()
{
  ++told;
  std::thread([] {
    if (KODI::SETTINGS::PROFILES::g_lock.try_lock())
      KODI::SETTINGS::PROFILES::g_lock.unlock();
    else
      toldUnderLock = true;
  }).join();
}
} // namespace DVBRIDGE

namespace
{
namespace P = KODI::SETTINGS::PROFILES;
namespace D = DVBRIDGE;
const std::string film(64, 'a'), other(64, 'b');
const std::string picture = "hades-picture-profile.txt", output = "hades-dv-output.txt";
const std::string a = "/alice/", b = "/bob/", c = "/guest/";
const P::Chosen warm{false, "Warm"}, cool{false, "Cool"}, none{true, {}};
void Open(const std::string& key, const std::string& parent = {})
{
  D::g_dvOutputChoice = 0;
  D::g_dvChoiceKept = false;
  D::g_dvFileKey.clear();
  // OPEN_STORES
}
std::optional<P::Chosen> Choice()
{
  uint64_t generation;
  return P::ChosenForFile(generation).video;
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

// (3.0) 3D shown or left while a film plays: decided again where a profile asks for it, and nothing is read again where
// nothing depends on it
void TestViews()
{
  using P::Views;
  const auto before = P::saved;
  CSpecialProtocol::SetProfilePath("/glasses/");
  const auto start = [](unsigned int video, bool two, bool stereo) {
    Open(film);
    P::Facts facts;
    facts.SetViews(two, stereo);
    P::DecideFor(video, facts);
    D::told = 0;
  };
  const auto name = []() { return P::g_kept[0].decision ? P::g_kept[0].decision->name : std::string(); };
  P::saved = P::TwoProfiles();
  for (auto& profile : P::saved)
    profile.format = P::Format::SDR;
  start(50, true, false);
  Check(name() == "Warm" && !P::ShownIn3D(50) && !P::ShownIn3D(51), "a 3D film starts in 2D");
  P::SetShownIn3D(true);
  Check(name() == "Warm" && P::ShownIn3D(50) && D::told == 0, "no profile asks for it: 3D is noted, and nothing is read again");
  P::brighter = 30;
  P::SetShownIn3D(false);
  Check(!P::ShownIn3D(50) && D::told == 1, "the light of 3D is taken back");
  P::brighter = 0;
  P::saved[0].video.views = Views::IN_3D;
  start(52, true, false);
  Check(name() == "Cool", "the first of the list is for 3D");
  P::SetShownIn3D(true);
  Check(name() == "Warm" && D::told == 1 && P::g_kept[0].video == 52 && P::g_kept[1].video == 50, "its profile, in the same film");
  P::SetShownIn3D(true);
  P::SetTwoViews(true);
  Check(D::told == 1, "told again: nothing");
  P::SetTwoViews(false);
  Check(name() == "Cool" && !P::ShownIn3D(52) && D::told == 2, "its two views taken for one by hand");
  P::SetTwoViews(true);
  Check(name() == "Warm" && D::told == 3, "and for two again");
  Choose(cool);
  P::SetShownIn3D(false);
  P::SetShownIn3D(true);
  Check(name() == "Cool" && P::g_kept[0].decision->forced, "what was chosen by hand stays");
  Choose({});
  Check(name() == "Warm", "and by the conditions again: as it is shown now");
  start(53, true, true);
  Check(name() == "Warm" && P::ShownIn3D(53), "a film that starts in 3D has it with its first picture");
  Open(other);
  P::SetShownIn3D(false);
  Check(D::told == 0 && P::ShownIn3D(53), "nothing is told to a film that has not started");
  start(54, false, true);
  Check(name() == "Cool" && !P::ShownIn3D(54), "a 2D film in an output of 3D is no 3D");
  Check(!D::toldUnderLock, "the window system is told with no lock held");
  P::enabled = false;
  start(55, true, false);
  P::SetShownIn3D(true);
  Check(P::ShownIn3D(55) && D::told == 0 && name().empty(), "with the profiles off it is known too");
  P::enabled = true;
  P::saved = before;
}

// Use only synthetic paths. No access to a media file, mount, server or real user profile.
void TestFolders()
{
  const auto parent = [](const std::string& path) { return P::PictureFolder(path, path, {}); };
  const std::string path = "smb://nas:445/Family/West/Film.mkv";
  const std::string west = "smb://nas:445/Family/West/";
  const std::string east = "smb://nas:445/Family/East/";
  const std::string nfs = "nfs://[2001:db8::1]/Family/West/";
  Check(parent(path) == west && parent(west + "Episode.mkv") == west, "exact SMB directory");
  Check(parent(nfs + "Film.mkv") == nfs, "NFS server and export stay in the folder key");
  Check(parent("/storage/Home, $/Film.mkv") == "/storage/Home, $/", "local folder is literal");
  Check(parent("smb://nas/Share/My%20Films/One") == "smb://nas/Share/My%20Films/",
        "unambiguous encoded folder");
  Check(P::PictureFolder("videodb://movies/titles/7", path, {}) == west &&
            P::PictureFolder(path, path, "videodb://movies/titles/7") == west,
        "a library movie uses its actual folder");
  Check(P::PictureFolder("plugin://example/", path, {}).empty() &&
            P::PictureFolder(path, path, "plugin://example/").empty() &&
            P::PictureFolder(path, east + "Film.mkv", {}).empty() &&
            P::PictureFolder(path, path, east + "Film.mkv").empty(),
        "no inherited setting for resolved add-ons or redirects");
  Check(parent("https://server/dir/1").empty() && parent("stack:///dir/1 , /dir/2").empty() &&
            parent("special://temp/1").empty() && parent("plugin://example/1").empty(),
        "no folder for streams or virtual paths");
  Check(parent("smb://name@server/share/file").empty() && parent(path + "?id=1").empty() &&
            parent(path + "|option=2").empty() && parent(path + "#chapter").empty(),
        "no folder for a session or URL options");
  Check(parent("smb://nas/film").empty() && parent("nfs:///root/file").empty() &&
            parent("/film").empty() && parent("dir/film").empty() && parent("").empty() &&
            parent(west).empty() && parent("/media//dir/file").empty() &&
            parent(std::string("/a/\0b", 5)).empty(),
        "no missing parent, root, directory or ambiguous file");
  Check(parent(west + "../file").empty() && parent(west + "./file").empty() &&
            parent(west + "%2e%2E/file").empty() && parent(west + "a%2Fb").empty() &&
            parent(west + "a%5cb").empty() && parent(west + "%252f").empty(),
        "ambiguous or escaped separators cannot change the folder");

  const std::string directory = "/viewer/";
  const std::string separate = "/second/";
  const std::string folders = "hades-picture-folder.txt";
  const auto digest = [](const std::string& source) {
    return KODI::UTILITY::CDigest::Calculate(KODI::UTILITY::CDigest::Type::SHA256, source);
  };
  const auto play = [](const std::string& key, const std::string& source) {
    Open(key, source);
    P::Facts facts;
    facts.kind = P::Kind::HDR10;
    P::DecideFor(42, facts);
  };
  const auto active = [](int expected, bool forced, bool inherited) {
    const auto& current = P::g_kept[0];
    return current.video == 42 && current.decision && current.decision->profile == expected &&
           current.decision->forced == forced && current.decision->byFolder == inherited;
  };
  const auto automatic = [&]() { return active(0, false, false); };
  int video = -3;
  std::optional<int> row;
  uint64_t revision = 0;
  const auto rows = [&](int wanted, std::optional<int> folderRow) {
    const auto entries = P::ChoicesInUse(video, revision, row);
    return entries.size() == 2 && video == wanted && row == folderRow;
  };
  const auto assign = [&](const std::optional<P::Chosen>& chosen, P::Scope scope) {
    return P::ChooseForFile(chosen, revision, scope);
  };
  using enum P::Scope;
  CSpecialProtocol::SetProfilePath(directory);
  const auto clean = files;
  play(film, parent(path));
  Check(automatic() && rows(-1, -1) && files == clean, "no folder rule by default");
  uint64_t stale = revision;
  Check(assign(cool, FOLDER) && active(1, true, true) && rows(-1, 1),
        "folder selection takes precedence over account rules");
  Check(files[directory + folders] == digest(west) + " =Cool\n" &&
            !files.contains(directory + picture) && !files.contains(directory + output),
        "only the folder digest and the selected rule are kept in a separate list");
  const auto explain = []() {
    const auto& decision = P::g_kept[0].decision;
    return decision ? P::ProfileReason(*decision, [](int, const std::string& word) {
      return word;
    }) : std::string{};
  };
  Check(explain().find("this folder") != std::string::npos &&
            explain().find("Family") == std::string::npos,
        "playback information explains the source without the path");
  Check(!P::ChooseForFile(none, stale) && active(1, true, true),
        "a folder edit retires the other menu's video selection");
  stale = revision;
  Check(assign(warm, VIDEO) && active(0, true, false) && rows(0, 1),
        "a movie wins over its folder");
  Check(!P::ChooseForFile(none, stale, FOLDER) && rows(0, 1),
        "a movie edit retires the other menu's folder selection");
  Check(assign(none, FOLDER) && active(0, true, false) && rows(0, -2),
        "editing the folder leaves the selected movie unchanged");
  play(other, west);
  Check(active(-1, true, true) && rows(-1, -2) && explain().find("None") != std::string::npos,
        "explicit folder None suppresses automatic matching for the next movie");
  Check(assign(cool, FOLDER) && assign(none, VIDEO) && active(-1, true, false) &&
            rows(-2, 1) && explain().find("this folder") == std::string::npos,
        "explicit movie None suppresses the folder");
  Check(assign({}, VIDEO) && active(1, true, true) && rows(-1, 1),
        "clearing just the movie restores the folder");
  play(film, west);
  Check(active(0, true, false) && rows(0, 1), "the first movie kept its override");
  Check(assign({}, VIDEO) && active(1, true, true), "the first movie now inherits again");
  const auto saved = files;
  const auto sameLoads = loads;
  play(other, west);
  Check(active(1, true, true) && files == saved && loads == sameLoads,
        "a sibling inherits without new reads or writes");
  for (const std::string& outside :
       {west + "Child/", east, std::string("smb://other:445/Family/West/"),
        std::string("smb://nas:446/Family/West/"), std::string("smb://nas:445/Other/West/"),
        std::string("smb://nas:445/Family/west/"), std::string("nfs://nas:445/Family/West/")})
  {
    play(other, outside);
    Check(automatic() && rows(-1, -1), "no inheritance for " + outside);
  }
  play(other, west);
  Check(rows(-1, 1), "return to the first source");
  stale = revision;
  play(film, east);
  Check(!P::ChooseForFile(none, stale, FOLDER) && files == saved && automatic(),
        "opening another movie retires the folder dialog");
  play(other, {});
  Check(rows(-1, {}) && !assign(cool, FOLDER) && automatic() && files == saved,
        "an ineligible source clears and cannot edit the previous folder");
  play("", west);
  Check(rows(-1, {}) && !assign(warm, FOLDER) && automatic() && files == saved,
        "no folder can outlive its file key");
  play(other, west);
  Check(active(1, true, true) && rows(-1, 1), "eligible playback resumes inheritance");
  CSpecialProtocol::SetProfilePath(separate);
  Check(!assign(none, FOLDER) && files == saved, "a signed-out user cannot edit a folder");
  play(other, west);
  Check(automatic() && rows(-1, -1) && assign(none, FOLDER) && active(-1, true, true),
        "the second account can set a different rule for the same directory");
  CSpecialProtocol::SetProfilePath(directory);
  play(other, west);
  Check(active(1, true, true) && rows(-1, 1), "return to the first account with its own folder rule");
  const auto separateList = files[separate + folders];
  switchOnClose = separate;
  Check(!assign(warm, FOLDER) && files[separate + folders] == separateList &&
            files[directory + folders] == digest(west) + " =Warm\n",
        "a switch while closing a folder list cannot redirect publication");
  switchOnClose.clear();
  play(other, west);
  Check(active(-1, true, true) && rows(-1, -2), "the second account retained None");
  Check(assign({}, FOLDER) && automatic() && rows(-1, -1) && files[separate + folders].empty(),
        "clearing just the folder restores the original account rules");

  CSpecialProtocol::SetProfilePath("/stored/");
  const std::string chosenFile = "/stored/" + picture;
  const std::string folderFile = "/stored/" + folders;
  files[chosenFile] = film + " =Retired\n";
  files[folderFile] = digest(west) + " =Cool\n" + digest(east) + " =Retired\n";
  play(film, west);
  Check(active(1, true, true) && rows(-1, 1), "a removed movie rule falls back to its folder");
  play(other, east);
  Check(automatic() && rows(-1, -1), "a removed folder rule falls back to automatic");
  play(film, west);
  Check(rows(-1, 1), "selection before disabling profiles");
  P::enabled = false;
  const auto disabled = files;
  Check(!assign(warm, FOLDER) && files == disabled, "no late folder edit while profiles are off");
  CSpecialProtocol::SetProfilePath("/stored/");
  const auto beforeOff = loads;
  play(other, west);
  Check(active(-1, false, false) && !P::g_kept[0].decision->on &&
            P::ChoicesInUse(video, revision, row).empty() && !row &&
            loads == beforeOff + 1 && files == disabled,
        "no folder read, override or picker when profiles are off");
  P::enabled = true;
  CSpecialProtocol::SetProfilePath("/stored/");
  broken = folderFile;
  play(other, west);
  Check(automatic() && rows(-1, {}) && !assign(warm, FOLDER) && files == disabled,
        "a failed folder read disables edits without replacing the list");
  broken.clear();
  play(other, west);
  Check(active(1, true, true) && rows(-1, 1), "retry the folder read on the next open");
  CSpecialProtocol::SetProfilePath("/stored/");
  files[chosenFile] = film + " -\n";
  broken = chosenFile;
  play(film, west);
  Check(automatic() && rows(-1, {}) && !assign(warm, FOLDER),
        "an unreadable movie list cannot silently grant precedence to a folder");
  broken.clear();
  play(film, west);
  Check(active(-1, true, false) && rows(-2, 1), "a restored movie list has priority again");
  play(other, west);
  const auto beforeRetry = files[folderFile];
  renameError = true;
  Check(rows(-1, 1) && assign(warm, FOLDER) && files[folderFile] == beforeRetry,
        "a failed folder rename leaves the saved list intact");
  renameError = false;
  Check(assign(warm, FOLDER) && files[folderFile] == digest(west) + " =Warm\n" +
                                                     digest(east) + " =Retired\n",
        "retry the same folder choice without overwriting other entries");

  P::Profile left, right;
  left.name = right.name = "Night";
  left.sets.push_back({"brightness", 1});
  right.sets.push_back({"brightness", 2});
  const P::Chosen first{false, left.name, P::VariantOf(left)};
  const P::Chosen second{false, right.name, P::VariantOf(right)};
  int target = -3;
  auto options = P::ManualChoices({left, left, right}, first, P::VariantOf, video, second, &target);
  Check(options.size() == 2 && video == 0 && target == 1 && first.variant != second.variant,
        "each picker maps its own namesake after identical rules are folded");
  options = P::ManualChoices({right, left}, first, P::VariantOf, video, second, &target);
  Check(options.size() == 2 && video == 1 && target == 0,
        "reordering namesakes preserves both selections");

  const auto beforeRows = P::saved;
  auto third = right;
  third.sets.front().value = 3;
  const P::Chosen last{false, third.name, P::VariantOf(third)};
  P::saved = {left, left, right, third};
  std::optional<P::Chosen> selected;
  const auto picks = [&](int at, const std::optional<P::Chosen>& expected)
  {
    return P::ChoiceForRow(at, revision, selected) && selected == expected;
  };
  Check(picks(0, first) && picks(1, first) && picks(2, second) && picks(3, last),
        "the browser counts full rows even when the menu folds identical copies");
  Check(!P::ChoiceForRow(4, revision, selected) && !selected &&
            !P::ChoiceForRow(-3, revision, selected) && !selected,
        "an invalid browser row must not select the last namesake");
  Check(picks(-2, P::Chosen{true, {}}) && picks(-1, std::nullopt),
        "browser choices without a profile and without an override stay distinct");
  P::saved = {third, right, left, right};
  Check(picks(0, last) && picks(1, second) && picks(2, first) && picks(3, second),
        "an identical copy at the end still selects that rule");
  P::saved = beforeRows;
}

// Two profiles compared in the video that plays: nothing of it is kept, and what the video had comes back
void TestCompare()
{
  namespace C = P::COMPARE;
  using enum C::Begun;
  constexpr auto ANY = C::Route::UNKNOWN;
  P::Facts facts;
  facts.kind = P::Kind::HDR10;
  size_t now = 9;
  uint64_t revision = 0;
  const auto play = [&](const std::string& key, unsigned int video) {
    Open(key);
    P::DecideFor(video, facts);
    return P::g_kept[0].decision;
  };
  const auto name = [](int slot) {
    const auto& kept = P::g_kept[slot];
    return !kept.decision ? "?" : kept.decision->profile < 0 ? "none" : kept.decision->name;
  };
  CSpecialProtocol::SetProfilePath("/compare/");
  const auto before = play(film, 70);
  const auto clean = files;
  const auto choices = C::Choices(now, revision);
  Check(choices == std::vector<P::Chosen>{warm, cool, none} && now == 0,
        "compare: the profiles and none, with the one that the video has now");
  DVBRIDGE::told = 0;
  Check(C::Begin(cool, none, revision, ANY) == YES && C::Active() && !C::Second() && name(0) == "Cool" &&
            DVBRIDGE::told == 1,
        "compare: the first takes the place of the video's own, and the output is told");
  C::Switch();
  const bool other1 = C::Second() && name(0) == "none";
  C::Switch();
  Check(other1 && !C::Second() && name(0) == "Cool" && DVBRIDGE::told == 3, "compare: each switch, the other");
  Check(!C::WasBefore(false) && !C::WasBefore(true) && Choice() == std::optional<P::Chosen>{} && files == clean,
        "compare: nothing of it is a choice of the film");
  C::End("test");
  Check(!C::Active() && P::g_kept[0].decision == before && DVBRIDGE::told == 4,
        "compare: ended, the very decision of before");
  C::End("test");
  C::Switch();
  Check(P::g_kept[0].decision == before && DVBRIDGE::told == 4 && !C::Keep(true), "compare: once ended, nothing more");

  Check(C::Begin(warm, cool, revision, C::Route::AS_IT_IS) == SAME && !C::Active() &&
            C::Begin(warm, cool, revision, C::Route::DV_AS_SDR) == SAME &&
            C::Begin(warm, cool, revision - 1, ANY) == NO && P::g_kept[0].decision == before && DVBRIDGE::told == 4,
        "compare: the same picture, or a video that is no longer that one, starts nothing");

  Check(C::Begin(warm, cool, revision, C::Route::DV_STANDARD) == YES && C::WasBefore(false) && !C::WasBefore(true) &&
            C::Keep(true) && !C::Active() && Choice() == cool && name(0) == "Cool" &&
            P::g_kept[0].decision->forced && files["/compare/" + picture] == film + " =Cool\n",
        "compare: the one kept is chosen for the film, as in the video settings");
  C::Choices(now, revision);
  Check(now == 1, "compare: ... and is the one that the video has");

  const auto kept = P::g_kept[0].decision;
  C::Begin(warm, none, revision, ANY);
  Open(other);
  Check(!C::Active() && P::g_kept[0].decision == kept, "compare: another file ends it");
  Check(C::Choices(now, revision).empty(), "compare: nothing to compare before its first picture");
  const auto next = play(other, 71);
  C::Choices(now, revision);
  C::Begin(cool, none, revision, ANY);
  P::DecideFor(72, facts);
  Check(!C::Active() && P::g_kept[0].video == 72 && name(0) == "Warm" && P::g_kept[1].decision == next,
        "compare: another video of the file ends it, and the one before keeps its own");
  C::Choices(now, revision);
  C::Begin(cool, none, revision, ANY);
  Check(P::ChooseForFile(none, revision) && !C::Active() && name(0) == "none" && Choice() == none,
        "compare: a choice in the video settings ends it, and is the one that counts");
  C::Choices(now, revision);
  Check(now == 2, "compare: none is the last of the list");
  P::enabled = false;
  Check(C::Choices(now, revision).empty() && C::Begin(warm, cool, revision, ANY) == NO, "compare: not without the profiles");
  P::enabled = true;
  C::Choices(now, revision);
  CSpecialProtocol::SetProfilePath("/another/");
  Check(C::Choices(now, revision).empty() && C::Begin(warm, cool, revision, ANY) == NO && !C::Active(),
        "compare: nor from another account");
  Check(!DVBRIDGE::toldUnderLock, "compare: the output is told with no lock held");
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
  std::optional<int> folderRow;
  const auto options = P::ChoicesInUse(row, menu, folderRow);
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
  P::ChoicesInUse(row, menu, folderRow);
  CSpecialProtocol::SetProfilePath("/family/");
  Open(other);
  const auto family = files;
  Check(!P::ChooseForFile(none, menu), "reject the previous account's dialog for the same film");
  Check(files == family && !Choice(), "a late choice cannot write to the next account");
  P::ChoicesInUse(row, menu, folderRow);
  uint64_t stale = menu;
  Check(P::ChooseForFile(warm, menu) && Choice() == warm, "the active menu can choose a profile");
  Check(!P::ChooseForFile(none, stale) && Choice() == warm, "an older dialog cannot undo a newer selection");
  Check(P::ChooseForFile(cool, menu) && Choice() == cool, "two choices from the same menu");
  Check(P::ChooseForFile({}, menu) && !Choice(), "automatic from the same menu");
  const auto resetWrites = writes;
  Open(other);
  Check(!P::ChooseForFile(cool, menu) && writes == resetWrites, "a reopened file needs a fresh dialog");
  // The clip of a moving photo is SDR while the slideshow plays it, and not when it is opened on its own.
  constexpr int SDR = static_cast<int>(D::OutputChoice::SDR);
  D::g_dvOutputChoice = 4;
  D::KeepOutputChoice();
  const auto kept = files;
  Open(other);
  D::PlayFileAsSdr();
  Check(D::GetOutputChoice() == SDR && D::g_dvChoiceKept && files == kept,
        "a photo's clip is SDR without changing what was kept for the file");
  Open(other);
  Check(D::GetOutputChoice() == 4, "the same clip opened as a video has its own output again");
  if (checks != 67)
    return 2;
  TestFolders();
  if (checks != 126)
    return 2;
  TestCompare();
  if (checks != 143)
    return 2;
  TestViews();
  if (checks != 158)
    return 2;
  std::printf("FILM CHOICES %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
