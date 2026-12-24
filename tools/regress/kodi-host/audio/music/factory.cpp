// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Run both Kodi music factories against a deterministic add-on registry.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
enum class SourceType { LOCAL, OPTICAL_DISC };
namespace URIUtils
{
bool IsHD(const std::string& path) { return path.starts_with("/"); }
bool IsOnDVD(const std::string& path) { return path.starts_with("cdda://"); }
bool IsOnLAN(const std::string& path) { return path.starts_with("smb://"); }
std::string GetExtension(const std::string& path)
{
  auto i = path.rfind('.');
  return i == std::string::npos ? "" : path.substr(i);
}
}
struct CFileItem
{
  std::string path, mime;
  std::string dyn{}; // what a library item or an add-on's item plays
  SourceType drive{SourceType::LOCAL};
  const std::string& GetDynPath() const { return dyn.empty() ? path : dyn; }
  const std::string& GetPath() const { return path; }
  const std::string& GetMimeType() const { return mime; }
  SourceType GetDriveType() const { return drive; }
  bool IsHD() const { return URIUtils::IsHD(path); }
  bool IsOnDVD() const { return URIUtils::IsOnDVD(path) || drive == SourceType::OPTICAL_DISC; }
};
namespace StringUtils
{
void ToLower(std::string& s)
{
  for (auto& c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}
void TrimLeft(std::string& s, const std::string& chars)
{
  s.erase(0, s.find_first_not_of(chars));
}
}
struct CURL
{
  explicit CURL(const std::string& file) : name(file) {}
  std::string name;
  std::string GetFileType() const
  {
    auto ext = URIUtils::GetExtension(name);
    return ext.empty() ? ext : ext.substr(1);
  }
  bool IsProtocol(const std::string& p) const { return name.starts_with(p + "://"); }
  bool IsFileType(const std::string& p) const { return p == GetFileType(); }
};
namespace NETWORK
{
bool IsInternetStream(const CFileItem& item) { return item.path.starts_with("https://"); }
}
namespace MUSIC
{
bool IsMusicDb(const CFileItem& item) { return item.path.starts_with("musicdb://"); }
}
namespace ADDON
{
enum class AddonType { AUDIODECODER, OTHER };
}
using List = std::vector<std::pair<ADDON::AddonType, int>>;
List mime, extension;
struct CExtsMimeSupportList
{
  enum class FilterSelect { all, hasTags };
  List GetExtensionSupportedAddonInfos(const std::string&, FilterSelect) { return extension; }
  List GetMimetypeSupportedAddonInfos(const std::string&, FilterSelect) { return mime; }
};
struct CSettings
{
  enum Id
  {
    SETTING_CACHE_HARDDISK = 1,
    SETTING_CACHEAUDIO_DVDROM,
    SETTING_CACHEAUDIO_LAN,
    SETTING_CACHEAUDIO_INTERNET
  };
  int GetInt(Id id) const { return id; }
};
struct CSettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() const { return std::make_shared<CSettings>(); }
};
struct CServiceBroker
{
  static CExtsMimeSupportList GetExtsMimeSupportList() { return {}; }
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent() { return std::make_shared<CSettingsComponent>(); }
};
struct ICodec
{
  std::string type;
  virtual ~ICodec() = default;
};
struct IMusicInfoTagLoader
{
  virtual ~IMusicInfoTagLoader() = default;
};
struct CMusicInfoTagLoaderDatabase : IMusicInfoTagLoader {};
struct CTagLoaderTagLib : IMusicInfoTagLoader {};
struct CMusicInfoTagLoaderCDDA : IMusicInfoTagLoader {};
struct CMusicInfoTagLoaderSHN : IMusicInfoTagLoader {};
struct CMusicInfoTagLoaderMatroska : IMusicInfoTagLoader {};
struct CMusicInfoTagLoaderFFmpeg : IMusicInfoTagLoader {};
int calls = 0, probes = 0;
bool compressed = false;
struct CAudioDecoder : ICodec, IMusicInfoTagLoader
{
  explicit CAudioDecoder(int id) : number(id) {}
  int number;
  bool created = false;
  bool CreateDecoder()
  {
    ++calls;
    created = number > 0;
    return created;
  }
  bool SupportsFile(const std::string&)
  {
    ++probes;
    return created || CreateDecoder();
  }
};
struct VideoPlayerCodec : ICodec
{
  static inline std::vector<VideoPlayerCodec*> active;
  static inline int inspections = 0;
  VideoPlayerCodec() { active.push_back(this); }
  ~VideoPlayerCodec() override { std::erase(active, this); }
  void SetContentType(const std::string& s) { type = s; }
  bool Init(const CFileItem&, unsigned int cache)
  {
    ++inspections;
    return cache == 512 && compressed;
  }
};
struct CodecFactory
{
  static ICodec* CreateCodec(const CURL& url);
  static ICodec* CreateCodecDemux(const CFileItem& item, unsigned int cache);
};
struct CMusicInfoTagLoaderFactory
{
  static IMusicInfoTagLoader* CreateLoader(const CFileItem& item);
};
#include "factory.inc"

bool wave(CFileItem file, bool accepts)
{
  compressed = accepts;
  VideoPlayerCodec::inspections = 0;
  const std::unique_ptr<ICodec> result(CodecFactory::CreateCodecDemux(file, 512));
  const auto expected = accepts ? "audio/x-spdif-compressed" : file.mime;
  return result && result->type == expected && VideoPlayerCodec::inspections == 1 &&
         VideoPlayerCodec::active.size() == 1 && VideoPlayerCodec::active.front() == result.get();
}

bool candidates(bool tags, bool byExtension, int first, int second)
{
  const List list{{ADDON::AddonType::OTHER, 8}, {ADDON::AddonType::AUDIODECODER, first},
                  {ADDON::AddonType::AUDIODECODER, second}};
  extension = tags || byExtension ? list : List{};
  mime = !tags && !byExtension ? list : List{};
  calls = probes = 0;
  const int expected = first > 0 ? first : second;
  const int count = first > 0 ? 1 : 2;
  const CFileItem item{"album.dsf", "audio/flac"};
  if (tags)
  {
    const std::unique_ptr<IMusicInfoTagLoader> result(CMusicInfoTagLoaderFactory::CreateLoader(item));
    const auto* addon = dynamic_cast<CAudioDecoder*>(result.get());
    return calls == count && probes == 0 &&
           (expected ? addon && addon->created && addon->number == expected
                     : dynamic_cast<CMusicInfoTagLoaderFFmpeg*>(result.get()) != nullptr);
  }
  const std::unique_ptr<ICodec> result(
      byExtension ? CodecFactory::CreateCodec(CURL(item.path))
                  : CodecFactory::CreateCodecDemux(item, 512));
  const auto* addon = dynamic_cast<CAudioDecoder*>(result.get());
  return calls == count && probes == 0 &&
         (expected ? addon && addon->created && addon->number == expected
                   : dynamic_cast<VideoPlayerCodec*>(result.get()) &&
                         result->type == (byExtension ? "" : item.mime));
}
} // namespace

int main()
{
  int wav = 0, tags = 0, audio = 0, ext = 0, cache = 0;
  for (const auto& file : std::vector<CFileItem>{{"a.wav", ""}, {"a.track", "audio/wav"},
                                                 {"a.track", "audio/x-wav"}})
    for (bool isCompressed : {false, true})
    {
      wav += !wave(file, isCompressed);
      // Free a leaked probe on a faulty build after recording the failed case.
      while (!VideoPlayerCodec::active.empty())
        delete VideoPlayerCodec::active.back();
    }
  for (int first : {0, 1})
    for (int second : {0, 2})
    {
      audio += !candidates(false, false, first, second);
      tags += !candidates(true, false, first, second);
      ext += !candidates(false, true, first, second);
    }
  // the cache is that of where the file is, played by its path or from the library
  for (const auto& [file, size] : std::vector<std::pair<std::string, CSettings::Id>>{
           {"/storage/music/a.flac", CSettings::SETTING_CACHE_HARDDISK},
           {"cdda://local/01.cdda", CSettings::SETTING_CACHEAUDIO_DVDROM},
           {"smb://server/music/a.flac", CSettings::SETTING_CACHEAUDIO_LAN},
           {"https://server/a.flac", CSettings::SETTING_CACHEAUDIO_INTERNET}})
  {
    cache += cacheSize({file, ""}) != size;
    cache += cacheSize({"musicdb://songs/1.flac", "", file}) != size;
  }
  cache += cacheSize({"disc://1.flac", "", "", SourceType::OPTICAL_DISC}) != CSettings::SETTING_CACHEAUDIO_DVDROM;
  std::printf("Music factory failures: WAV %d/6, MIME %d/4, tags %d/4, extension %d/4, cache %d/9\n",
              wav, audio, tags, ext, cache);
  return wav || audio || tags || ext || cache;
}
