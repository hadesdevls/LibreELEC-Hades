// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The languages of Kodi that the build brings: addons/BuildLanguages.h as it is, and what uses it in CAddonMgr,
// CAddonInstaller and CLangInfo, over real folders and a made-up database.
// - only what is a language, by the name of its folder, is taken from the build;
// - one is taken into use without a repository, a question or a file in the home folder, also with a full disk, and
//   the next start has it because the setting names it; the others are not installed;
// - a newer one in the home folder is used from there, an older one or the same is not;
// - they can be chosen without a repository, each once, and nothing else changes for the other kinds of add-on;
// - a language without langinfo.xml has that of the build, and the language of one that names none, or another, is
//   that of its add-on.
#include "buildlang_world.h"

#include "addons/BuildLanguages.h"

using Names = std::set<std::string, std::less<>>;

namespace ADDON
{
struct Database
{
  std::map<std::string, std::string, std::less<>> origin;
  std::map<std::string, AddonDisabledReason, std::less<>> disabled;
  Names optional; // as it was told of them last
  bool writable = true;
  bool AddInstalledAddon(const AddonInfoPtr& info, const std::string& from, bool& inserted)
  {
    if (writable)
      inserted = origin.emplace(info->id, from).second;
    return writable;
  }
  bool GetInstallData(const AddonInfoPtr& info, bool missing = false)
  {
    const auto it = origin.find(info->id);
    if (it != origin.end())
      info->origin = it->second;
    return missing || it != origin.end();
  }
  bool SyncInstalled(const Names& ids, const Names& system, const Names& enabled)
  {
    if (!writable)
      return false;
    optional = enabled;
    std::erase_if(origin, [&ids](const auto& item) { return !ids.contains(item.first); });
    for (const auto& id : ids)
      if (origin.emplace(id, system.contains(id) || enabled.contains(id) ? ORIGIN_SYSTEM : "").second &&
          !system.contains(id) && !enabled.contains(id))
        disabled[id] = AddonDisabledReason::USER;
    return true;
  }
  bool GetDisabled(auto& out)
  {
    out = disabled;
    return writable;
  }
};
struct Rules
{
  void RefreshRulesMap(Database&) {}
};
struct Events
{
  std::vector<std::string> told;
  void Publish(const AddonEvents::ReInstalled& event) { told.push_back(event.id); }
};

class CAddonMgr
{
public:
  bool GetInstallableAddons(VECADDONS& addons, AddonType type);
  bool UseBuildLanguage(const std::string& id);
  bool RegisterAddon(const std::string& addonId, const std::string& origin, const CAddonVersion& addonVersion, AddonPtr* load);
  bool FindAddons();
  bool IsBundledAddon(const std::string& id) const;
  void FinishChange(const std::string& id);
  void FindAddons(AddonInfoMap& found, const std::string& path) const
  {
    if (!XFILE::CDirectory::Exists(path))
      return;
    CFileItemList items;
    XFILE::CDirectory::GetDirectory(path, items, "", 0);
    for (const auto& item : items)
      if (auto info = CAddonInfoBuilder::Generate(item->GetPath()))
        found[info->id] = info;
  }
  bool IsAddonInstalled(const std::string& id) const { return m_installedAddons.contains(id); }
  bool IsAddonInstalled(const std::string& id, const auto&) const { return IsAddonInstalled(id); }
  bool IsAddonInstalled(const std::string& id, const auto&, const auto&) const { return IsAddonInstalled(id); }
  bool CanAddonBeInstalled(const AddonPtr& addon) const { return !IsAddonInstalled(addon->id); }
  bool GetAddon(const std::string& id, AddonPtr& addon, auto) const
  {
    const auto it = m_installedAddons.find(id);
    if (it != m_installedAddons.end())
      addon = it->second;
    return it != m_installedAddons.end();
  }

  struct Change
  {
    AddonInfoPtr previous;
    bool loaded{false};
    bool inserted{false};
    bool disabled{false};
  };
  mutable std::recursive_mutex m_critSection;
  Database db;
  Database* m_database = &db;
  Rules rules;
  Rules* m_updateRules = &rules;
  AddonInfoMap m_installedAddons;
  std::map<std::string, Change, std::less<>> m_changing;
  std::map<std::string, uint64_t, std::less<>> m_changedThrough;
  uint64_t m_latestScan{0};
  uint64_t m_publishedScan{0};
  std::map<std::string, AddonDisabledReason, std::less<>> m_disabled;
  Names m_systemAddons{"resource.language.en_gb", "skin.estuary"};
  Names m_optionalSystemAddons{"game.controller"};
  Events m_events;
};
enum class OnlyEnabled
{
  CHOICE_YES,
  CHOICE_NO
};
enum class InstallModalPrompt
{
  CHOICE_YES,
  CHOICE_NO
};
struct Lock
{
  bool CheckMenuLock(int) { return true; }
} g_passwordManager;
constexpr int WINDOW_ADDON_BROWSER = 1;
int g_asked = 0;
bool AskRepository()
{
  ++g_asked;
  return false;
}
struct CAddonInstaller
{
  bool InstallModal(const std::string& addonID, ADDON::AddonPtr& addon, InstallModalPrompt promptForInstall);
};
} // namespace ADDON

struct CLocale
{
  std::string language;
  std::string GetLanguageCode() const { return language; }
};
namespace ADDON
{
struct CLanguageResource
{
  static std::string GetAddonId(const std::string& language)
  {
    return language.starts_with("resource.language.") ? language : "resource.language." + language;
  }
};
} // namespace ADDON
constexpr const char* LANGUAGE_OVERLAY_FOLDER = "special://xbmc/system/language-overlay/";
std::string GetLanguageInfoPath(const std::string& language)
{
  ADDON::AddonPtr addon;
  return CServiceBroker::GetAddonMgr().GetAddon(ADDON::CLanguageResource::GetAddonId(language), addon, 0)
             ? URIUtils::AddFileToFolder(addon->path, "resources", "langinfo.xml")
             : "";
}

using namespace ADDON;
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "buildlang.inc"

static std::unique_ptr<CAddonMgr> g_manager;
CAddonMgr& CServiceBroker::GetAddonMgr()
{
  return *g_manager;
}

static int g_failed = 0;
static int g_checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::cout << "FAIL: " << what << "\n";
  }
}

static void Put(const std::string& folder, const std::string& id, int version, const std::string& kind = "language",
                bool langinfo = true, const std::string& name = {})
{
  const fs::path path = g_root / folder / (name.empty() ? id : name);
  fs::create_directories(path / "resources");
  std::ofstream(path / "addon.xml") << "<addon id=\"" << id << "\" version=\"" << version << "\" type=\"" << kind << "\"/>";
  if (langinfo)
    std::ofstream(path / "resources/langinfo.xml") << "<language/>";
}

static const std::string L = "resource.language.";
static const std::string BUILD = "xbmc/system/language-addons";
static const std::string HOME = "home/addons";

// another start of Kodi, with the same folders and the same database
static CAddonMgr& Start(bool sameDatabase = false)
{
  const Database db = sameDatabase ? g_manager->db : Database{};
  g_manager = std::make_unique<CAddonMgr>();
  g_manager->db = db;
  g_asked = g_read = 0;
  return *g_manager;
}
static void Clean()
{
  fs::remove_all(g_root);
  Put("xbmc/addons", L + "en_gb", 5);
  Put("xbmc/addons", "skin.estuary", 4, "skin");
  for (const char* code : {"de_de", "es_es", "ja_jp"})
    Put(BUILD, L + code, 20);
  g_language = L + "en_gb";
  g_settings = true;
  g_repository.reset();
}
static std::string Used(const CAddonMgr& manager, const std::string& id)
{
  const auto it = manager.m_installedAddons.find(id);
  return it == manager.m_installedAddons.end()
             ? "none"
             : it->second->path.substr(std::string("special://").size(), 4) + std::to_string(it->second->version);
}
static Names Ids(const VECADDONS& addons)
{
  Names ids;
  for (const auto& addon : addons)
    ids.insert(addon->id + ":" + std::to_string(addon->version));
  return ids;
}

static void WhatIsOne()
{
  Clean();
  Start();
  Put(BUILD, L + "fr_fr", 20, "language", true, L + "fr_ca"); // another one than its folder says
  Put(BUILD, L + "xx_xx", 20, "skin"); // not a language
  Put("xbmc", "resource.language.out", 20); // out of the folder
  Put(BUILD, "skin.other", 20, "skin");
  Check("a language of the build is found", BUILD_LANGUAGES::Has(L + "de_de") && BUILD_LANGUAGES::Get(L + "de_de"));
  for (const std::string& id : {L + "fr_ca", L + "xx_xx", L + "nn_no", L, std::string{}, std::string("skin.other"),
                               L + "../../../resource.language.out", L + "..\\..", std::string("../language-addons/") + L + "de_de"})
    Check("no language of the build: '" + id + "'", !BUILD_LANGUAGES::Get(id));
  for (const std::string& id : {L + "de_de/../" + L + "de_de", L + "de_de/../../../resource.language.out"})
    Check("nor a path for a name: '" + id + "'", !BUILD_LANGUAGES::Has(id));
  const auto all = BUILD_LANGUAGES::All();
  Check("all of them, and only them", Ids(all) == Names{L + "de_de:20", L + "es_es:20", L + "ja_jp:20"});
  fs::remove_all(g_root / BUILD);
  Check("a build without any", BUILD_LANGUAGES::All().empty() && !BUILD_LANGUAGES::Has(L + "de_de"));
}

static void TakenIntoUse()
{
  Clean();
  CAddonMgr& m = Start();
  Check("a start in English", m.FindAddons() && m.m_installedAddons.size() == 2 && Used(m, L + "en_gb") == "xbmc5");
  Check("what the build has is not installed", Used(m, L + "de_de") == "none" && g_read == 2);
  Check("no language of the build, nothing changes",
        !m.UseBuildLanguage(L + "nn_no") && !m.UseBuildLanguage("skin.other") && m.m_installedAddons.size() == 2 && m.m_events.told.empty());
  Check("it is there at once", m.UseBuildLanguage(L + "de_de") && Used(m, L + "de_de") == "xbmc20");
  Check("as one of the system", m.db.origin[L + "de_de"] == ORIGIN_SYSTEM && m.m_installedAddons[L + "de_de"]->origin == ORIGIN_SYSTEM && !m.db.disabled.contains(L + "de_de"));
  Check("nothing in the home folder", !fs::exists(g_root / HOME));
  Check("Kodi is told once", m.UseBuildLanguage(L + "de_de") && m.m_events.told == std::vector<std::string>{L + "de_de"});
  Check("the one in English is there already", m.UseBuildLanguage(L + "en_gb") && Used(m, L + "en_gb") == "xbmc5");
  Check("the build's can't be uninstalled", m.IsBundledAddon(L + "de_de") && m.IsBundledAddon(L + "en_gb") && !m.IsBundledAddon(L + "nn_no"));
  g_language = L + "de_de";
  CAddonMgr& next = Start(true);
  Check("the next start has it", next.FindAddons() && Used(next, L + "de_de") == "xbmc20" && next.m_installedAddons.size() == 3);
  Check("of the build it reads that one only", g_read == 3);
  Check("enabled, as an optional one of the system", next.db.optional == Names{L + "de_de", "game.controller"} && next.m_disabled.empty());
  Check("and the list of those stays", next.m_optionalSystemAddons == Names{"game.controller"});
  g_language = L + "es_es";
  CAddonMgr& other = Start(true);
  Check("with another language, that one and not the one before",
        other.FindAddons() && Used(other, L + "es_es") == "xbmc20" && Used(other, L + "de_de") == "none" && !other.db.origin.contains(L + "de_de"));
  g_settings = false;
  CAddonMgr& early = Start();
  Check("before there are settings", early.FindAddons() && early.m_installedAddons.size() == 2);
  g_settings = true;

  Clean();
  CAddonMgr& full = Start();
  full.FindAddons();
  full.db.writable = false;
  Check("also with a full disk", full.UseBuildLanguage(L + "ja_jp") && Used(full, L + "ja_jp") == "xbmc20");
  CAddonMgr& busy = Start();
  busy.FindAddons();
  busy.m_changing[L + "ja_jp"];
  Check("one that is being installed is left alone", !busy.UseBuildLanguage(L + "ja_jp") && Used(busy, L + "ja_jp") == "none");
  CAddonMgr& scan = Start();
  scan.FindAddons();
  ++scan.m_latestScan; // (one that has read the folders already)
  scan.UseBuildLanguage(L + "ja_jp");
  Check("a scan under way knows of it", scan.m_changedThrough.contains(L + "ja_jp"));
  CAddonMgr& off = Start();
  off.FindAddons();
  off.m_disabled[L + "ja_jp"] = AddonDisabledReason::USER;
  Check("a disabled one is not told of", off.UseBuildLanguage(L + "ja_jp") && off.m_events.told.empty());
}

static void NewerAndOlder()
{
  for (const auto& [version, used] : std::map<int, std::string>{{19, "xbmc20"}, {20, "xbmc20"}, {21, "home21"}})
  {
    Clean();
    g_language = L + "de_de";
    Put(HOME, L + "de_de", version);
    Put(HOME, L + "es_es", version);
    Put(HOME, L + "nn_no", 3);
    CAddonMgr& m = Start();
    const std::string at = " (home " + std::to_string(version) + ")";
    Check("the newer one is used" + at, m.FindAddons() && Used(m, L + "de_de") == used);
    Check("also of one that is installed and not spoken" + at, Used(m, L + "es_es") == used);
    Check("one that the build has not stays" + at, Used(m, L + "nn_no") == "home3");
    Check("only the build's are the system's" + at,
          m.db.optional == (used == "home21" ? Names{"game.controller"} : Names{"game.controller", L + "de_de", L + "es_es"}));
    Check("the files of the home folder stay" + at, fs::exists(g_root / HOME / (L + "de_de") / "addon.xml"));
  }
  Clean();
  g_language = L + "de_de";
  CAddonMgr& m = Start();
  m.FindAddons();
  Put(HOME, L + "de_de", 21);
  Check("an update from the repository is taken", m.RegisterAddon(L + "de_de", "repository.xbmc.org", {21}, nullptr) && Used(m, L + "de_de") == "home21");
  Put(HOME, L + "es_es", 19);
  Check("one older than the build's is not", !m.RegisterAddon(L + "es_es", "repository.xbmc.org", {19}, nullptr));
}

static void TheList()
{
  Clean();
  CAddonMgr& m = Start();
  m.FindAddons();
  VECADDONS list;
  const Names build{L + "de_de:20", L + "es_es:20", L + "ja_jp:20"};
  Check("without a repository, the build's", m.GetInstallableAddons(list, AddonType::RESOURCE_LANGUAGE) && Ids(list) == build);
  list.clear();
  Check("of any kind, too", m.GetInstallableAddons(list, AddonType::UNKNOWN) && Ids(list) == build);
  list.clear();
  g_read = 0;
  Check("of another kind, as before, and none is read", !m.GetInstallableAddons(list, AddonType::SKIN) && list.empty() && g_read == 0);
  m.UseBuildLanguage(L + "de_de");
  list.clear();
  Check("the one in use is no more to be installed", m.GetInstallableAddons(list, AddonType::RESOURCE_LANGUAGE) && Ids(list) == Names{L + "es_es:20", L + "ja_jp:20"});

  const auto of = [](const std::string& id, int version, AddonType type)
  { return std::make_shared<CAddonInfo>(CAddonInfo{id, version, type, "repository", ""}); };
  using enum AddonType;
  g_repository = VECADDONS{of(L + "es_es", 21, RESOURCE_LANGUAGE), of(L + "ja_jp", 19, RESOURCE_LANGUAGE),
                           of(L + "nn_no", 7, RESOURCE_LANGUAGE), of("skin.other", 2, SKIN)};
  CAddonMgr& r = Start();
  r.FindAddons();
  list.clear();
  Check("with a repository each once, the newer", r.GetInstallableAddons(list, AddonType::RESOURCE_LANGUAGE) &&
                                                      Ids(list) == Names{L + "de_de:20", L + "es_es:21", L + "ja_jp:20", L + "nn_no:7"} && list.size() == 4);
  list.clear();
  Check("the other kinds as it has them", r.GetInstallableAddons(list, AddonType::SKIN) && Ids(list) == Names{"skin.other:2"});
  fs::remove_all(g_root / BUILD);
  g_repository.reset();
  list.clear();
  Check("a build without any and no repository: no list", !r.GetInstallableAddons(list, AddonType::RESOURCE_LANGUAGE));
}

static void Chosen()
{
  Clean();
  CAddonMgr& m = Start();
  m.FindAddons();
  CAddonInstaller installer;
  AddonPtr addon;
  Check("chosen in a list: there without a repository or a question",
        installer.InstallModal(L + "de_de", addon, InstallModalPrompt::CHOICE_YES) && addon && addon->id == L + "de_de" && g_asked == 0);
  addon.reset();
  Check("what the build has not is asked for as before", !installer.InstallModal(L + "nn_no", addon, InstallModalPrompt::CHOICE_YES) && g_asked == 1);
  const std::string file = LangInfoFile("de_de");
  Check("its langinfo.xml", file.ends_with("language-addons/" + L + "de_de/resources/langinfo.xml"));
  Put(BUILD, L + "ast_es", 3, "language", false);
  Put("xbmc/system/language-overlay", L + "ast_es", 1);
  m.UseBuildLanguage(L + "ast_es");
  Check("of one that has none, the build's", LangInfoFile(L + "ast_es") == LANGUAGE_OVERLAY_FOLDER + L + "ast_es/langinfo.xml");

  struct
  {
    const char *declared, *own, *want;
  } const files[] = {{"de", "de", "de"},       {"", "eu", "eu"},     {"", "lt", "lt"},         {"et", "gl", "gl"},
                     {"nz", "en", "en"},       {"za", "af", "af"},   {"no", "nb", "no"},       {"nb", "nb", "nb"},
                     {"pt-BR", "pt", "pt-BR"}, {"zh", "zh", "zh"},   {"DE", "de", "DE"},       {"szl", "szl", "szl"},
                     {"no", "sv", "sv"},       {"fr", "", "fr"},     {"", "", ""},             {"es_MX", "es", "es_MX"}};
  for (const auto& f : files)
    Check(std::string("the language of '") + f.declared + "' in the add-on of '" + f.own + "'", LanguageOfFile(f.declared, {f.own}) == f.want);
}

int main(int, char** argv)
{
  g_root = fs::path(argv[1]) / "kodi";
  WhatIsOne();
  TakenIntoUse();
  NewerAndOlder();
  TheList();
  Chosen();
  fs::remove_all(g_root);
  std::cout << g_checks << " checks, " << g_failed << " failed\n";
  if (!g_failed)
    std::cout << "BUILDLANG PASSED\n";
  return g_failed ? 1 : 0;
}
