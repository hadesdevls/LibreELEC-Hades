# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""player_says.py <Kodi source>: what the player says of what plays.

Its logotype, made ready to be seen on what is dark, in the bar of the player and in the pause, and nothing downloaded for
the pause; that of a channel in every list, which reads its rows again once one is ready, and of a group of channels,
made of theirs; and its list, which is not that of a
film from before when a channel plays. The code of Kodi that says it against
doubles of the texture cache and of the lists, and the conditions of the two skins in what may be playing. Each of the
changes listed below must be seen."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

LOADER = 'xbmc/imagefiles/TitleLogoImageFileLoader.cpp'
PLAYER, LISTS, VIDEO = ('xbmc/guilib/guiinfo/PlayerGUIInfo.cpp', 'xbmc/GUIInfoManager.cpp', 'xbmc/guilib/guiinfo/VideoGUIInfo.cpp')
PAUSE = 'xbmc/dialogs/GUIDialogHadesPause.cpp'
ROWS = 'xbmc/guilib/GUIListItemLayout.cpp'
DOUBLES = r'''#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
struct CVideoInfoTag { std::string m_type; int m_iDbId = 0; };
struct Tv { std::string icon; std::shared_ptr<Tv> channel; std::string IconPath() const { return icon; } std::string ChannelIconPath() const { return icon; }
  std::string ChannelIcon() const { return icon; } std::shared_ptr<Tv> Channel() const { return channel; } };
struct StringUtils { static bool StartsWith(const std::string& s, const char* with) { return s.starts_with(with); } };
struct CFileItem
{
  std::shared_ptr<Tv> tv, epg, timer, recording;
  bool HasPVRChannelInfoTag() const { return !!tv; } std::shared_ptr<Tv> GetPVRChannelInfoTag() const { return tv; }
  bool HasEPGInfoTag() const { return !!epg; } std::shared_ptr<Tv> GetEPGInfoTag() const { return epg; }
  bool HasPVRTimerInfoTag() const { return !!timer; } std::shared_ptr<Tv> GetPVRTimerInfoTag() const { return timer; }
  bool HasPVRRecordingInfoTag() const { return !!recording; } std::shared_ptr<Tv> GetPVRRecordingInfoTag() const { return recording; }
  std::map<std::string, std::string> art; CVideoInfoTag tag;
  CFileItem(std::string type, std::map<std::string, std::string> a) : art(std::move(a)), tag{std::move(type)} {}
  bool HasVideoInfoTag() const { return !tag.m_type.empty(); }
  const CVideoInfoTag* GetVideoInfoTag() const { return &tag; }
  std::string GetArt(const std::string& n) const { const auto it = art.find(n); return it == art.end() ? "" : it->second; }
  void SetArt(const std::string& n, const std::string& v) { art[n] = v; }
};
inline std::set<std::string> cached, disk; // what the texture cache and this computer have
inline std::vector<std::string> made;      // what was asked for: a download when it is not here
inline std::deque<std::function<void()>> jobs;
inline int64_t now_ms = 1000000;
inline int told = 0; // how many times the lists were told of a picture
struct CGUIListItemLayout { static void PictureMade() { ++told; } };
struct FakeClock { using time_point = std::chrono::steady_clock::time_point; using duration = std::chrono::steady_clock::duration;
  static time_point now() { return time_point(std::chrono::milliseconds(now_ms)); } };
inline std::map<std::string, uint8_t> pictures; // what is at an address: a picture of one point
struct CTexture { uint8_t point = 0; std::vector<uint8_t> made; static std::unique_ptr<CTexture> CreateTexture() { return std::make_unique<CTexture>(); }
  const uint8_t* GetPixels() const { return &point; } unsigned GetWidth() const { return 1; } unsigned GetHeight() const { return 1; } unsigned GetPitch() const { return 4; }
  bool LoadFromMemory(int w, int, int, int, bool, const uint8_t* p) { made.assign(p, p + w); return true; } };
enum { XB_FMT_A8R8G8B8 };
namespace IMAGE_FILES { struct CImageFileURL { std::string type, target;
  explicit CImageFileURL(const std::string& s) : target(s) { if (s.starts_with("image://")) { const auto at = s.find('@'); type = s.substr(8, at - 8), target = s.substr(at + 1, s.size() - at - 2); } }
  std::string GetTargetFile() const { return target; } std::string GetSpecialType() const { return type; } };
struct ISpecialImageFileLoader { virtual ~ISpecialImageFileLoader() = default; virtual bool CanLoad(const std::string&) const = 0;
  virtual std::unique_ptr<CTexture> Load(const CImageFileURL&) const = 0; }; }
struct CTextureCacheJob { static std::unique_ptr<CTexture> LoadImage(const IMAGE_FILES::CImageFileURL& url, unsigned, unsigned)
  { const auto it = pictures.find(url.target); if (it == pictures.end()) return {}; auto t = CTexture::CreateTexture(); t->point = it->second; return t; } };
namespace PVR { struct CPVRChannelGroupImageFileLoader { static std::vector<std::string> GetChannelGroupIcons(const std::string& group)
  { std::vector<std::string> all; for (const auto& [name, point] : pictures) if (name.starts_with(group)) all.push_back(name); return all; } }; }
// (one made ready is its point and 100 more; several together, all of theirs in a row: what they do is title_logo.py's)
namespace KODI::HADES::LOGO { struct Image { int width, height; std::vector<uint8_t> pixels; }; constexpr size_t TOGETHER = 4;
inline std::optional<Image> Ready(const uint8_t* p, unsigned, unsigned, unsigned) { if (!*p) return {}; return Image{1, 1, {static_cast<uint8_t>(*p + 100)}}; }
inline std::optional<Image> Together(const std::vector<Image>& l) { if (l.empty()) return {}; Image all{static_cast<int>(l.size()), 1, {}}; for (const auto& i : l) all.pixels.push_back(i.pixels[0]); return all; } }
struct CURL { std::string p, u, h; void SetProtocol(const std::string& s) { p = s; } void SetUserName(const std::string& s) { u = s; }
  void SetHostName(const std::string& s) { h = s; } std::string Get() const { return p + "://" + u + "@" + h + "/"; } };
struct URIUtils { static bool IsHD(const std::string& s) { return s[0] == '/'; } };
struct CFileUtils { static bool Exists(const std::string& s) { return disk.contains(s); } };
struct Cache { bool HasCachedImage(const std::string& s) { return cached.contains(s); }
  std::string CacheImage(const std::string& s, const std::string&) { made.push_back(s); cached.insert(s); return "x"; } void ClearCachedImage(const std::string& s) { cached.erase(s); } };
struct CJob { enum { PRIORITY_NORMAL }; };
struct Jobs { template<class F> void Submit(F f, int) { jobs.emplace_back(std::move(f)); } };
namespace PLAYLIST { enum class Id { TYPE_NONE = -1, TYPE_MUSIC, TYPE_VIDEO }; }
inline PLAYLIST::Id current = PLAYLIST::Id::TYPE_NONE;
struct Lists { PLAYLIST::Id GetCurrentPlaylist() const { return current; } };
struct CServiceBroker { static std::shared_ptr<Cache> GetTextureCache() { return std::make_shared<Cache>(); }
  static Jobs* GetJobManager() { static Jobs j; return &j; } static Lists& GetPlaylistPlayer() { static Lists l; return l; } };
enum { PLAYER_ITEM_ART, PLAYLIST_LENGTH, PLAYLIST_POSITION, PLAYLIST_RANDOM, PLAYLIST_REPEAT, LISTITEM_ART, VIDEOPLAYER_PLAYLISTLEN,
       VIDEOPLAYER_PLAYLISTPOS, PLAYLIST_ELSE };
namespace GUIINFO { inline std::string GetPlaylistLabel(int, PLAYLIST::Id id = PLAYLIST::Id::TYPE_NONE) { return std::to_string(static_cast<int>(id)); } }
struct Info { int info, one, two; std::string three; int GetInfo() const { return info; } int GetData1() const { return one; }
  int GetData2() const { return two; } const std::string& GetData3() const { return three; } };
'''
CHECKS = r'''
#include "TitleLogoImageFileLoader.h"
#include <cstdio>
int bad, total;
void Is(const char* what, bool ok) { ++total; if (!ok) ++bad, std::fprintf(stderr, "Player says: %s\n", what); }
using Item = std::shared_ptr<CFileItem>;
Item Make(std::string type, std::map<std::string, std::string> art) { return std::make_shared<CFileItem>(std::move(type), std::move(art)); }
void Work() { while (!jobs.empty()) { auto job = std::move(jobs.front()); jobs.pop_front(); job(); } }
std::string Logo(const std::string& of) { return "image://titlelogo@" + of + "/"; }
bool Player(std::string& value, const Info& info, const CFileItem* item)
{ switch (info.GetInfo()) { PLAYER_CASES default: break; } return false; }
bool List(std::string& value, const Info& info, const CFileItem* item)
{ switch (info.GetInfo()) { LIST_CASES default: break; } return false; }
std::string Of(const Info& info, const CFileItem* item = nullptr) { std::string value; return Player(value, info, item) ? value : "?"; }
struct CGUIListItem { bool IsFileItem() const { return true; } bool IsSelected() const { return false; } };
struct Group { int read = 0; std::function<void()> during; void SetInvalid() {} void UpdateInfo(const void*) { ++read; if (during) during(); } };
struct Playing { void Update(int, const CGUIListItem*) {} };
struct Every { bool set = false; bool IsTimePast() const { return false; } void Set(unsigned) { set = true; } };
struct Rows
{
  std::atomic_bool m_invalidated{true}; ROWS_MEMBERS Group m_group; Playing m_isPlaying; Every m_infoUpdateTimeout; unsigned m_infoUpdateMillis = 0;
  void Process(CGUIListItem* item) { ROWS_READ }
};
struct Details { bool there = false; Item logo; };
struct Pause
{
  std::shared_ptr<Details> m_details = std::make_shared<Details>(); std::map<std::string, std::string> said;
  void Set(const char* name, const std::string& value) { said[name] = value; }
  static void Find(const Item& item, Details& details) { FIND }
  std::string Look() { WANTED return said["logo"]; }
};

int main()
{
  const auto film = Make("movie", {{"clearlogo", "http://film/logo.png"}, {"poster", "p"}});
  Is("the logotype is there before it is ready", Of({PLAYER_ITEM_ART, 0, 0, "hades.logo"}, film.get()).empty());
  Is("nobody waits for it", Of({PLAYER_ITEM_ART, 0, 0, "hades.logo.wait"}, film.get()) == "1");
  Work();
  Is("it is not the one made ready", Of({PLAYER_ITEM_ART, 0, 0, "hades.logo"}, film.get()) == Logo("http://film/logo.png"));
  Is("it waits for ever", Of({PLAYER_ITEM_ART, 0, 0, "hades.logo.wait"}, film.get()).empty());
  Is("another picture is another one", Of({PLAYER_ITEM_ART, 0, 0, "poster"}, film.get()) == "p");
  std::string listed;
  Is("a list says another thing", List(listed, {LISTITEM_ART, 0, 0, "hades.logo"}, film.get()) && listed == Logo("http://film/logo.png"));
  const auto episode = Make("episode", {{"tvshow.clearlogo", "/show.png"}, {"clearlogo", "/one.png"}});
  Of({PLAYER_ITEM_ART, 0, 0, "hades.logo"}, episode.get()), Work();
  Is("an episode has not that of its show", Of({PLAYER_ITEM_ART, 0, 0, "hades.logo"}, episode.get()) == Logo("/show.png"));

  // a channel: its logotype may be black too
  const auto icon = [](const Item& item, const char* name = "hades.icon") { std::string value; List(value, {LISTITEM_ART, 0, 0, name}, item.get()); return value; };
  const auto channel = Make("", {{"icon", "http://tv/one.png"}});
  Is("a channel is drawn twice, black and then light", icon(channel).empty());
  now_ms += 701;
  Is("a slow one is not as it comes", icon(channel) == "http://tv/one.png");
  told = 0;
  Work();
  Is("a channel has not that made ready", icon(channel) == Logo("http://tv/one.png"));
  Is("the lists do not know that it is ready", told == 1);
  made.clear();
  Is("a drawing of the skin is made again", icon(Make("", {{"icon", "DefaultTVShows.png"}})) == "DefaultTVShows.png" && icon(Make("", {})).empty() && jobs.empty());
  const auto of = [&](std::shared_ptr<Tv> CFileItem::*tag, std::shared_ptr<Tv> what)
  { auto item = Make("", {{"icon", "http://its/own.png"}}); (*item).*tag = std::move(what); return icon(item, "hades.channel"); };
  const auto tv = std::make_shared<Tv>(Tv{"http://tv/one.png", {}});
  const std::string ready = Logo("http://tv/one.png");
  Is("the channel of a programme, a timer or a channel is another one",
     of(&CFileItem::tv, tv) == ready && of(&CFileItem::epg, tv) == ready && of(&CFileItem::timer, tv) == ready);
  Is("the channel of a recording is another one", of(&CFileItem::recording, std::make_shared<Tv>(Tv{"http://its/own.png", tv})) == ready);
  Is("a recording without its channel has one", of(&CFileItem::recording, std::make_shared<Tv>(Tv{"http://its/own.png", {}})).empty() && jobs.empty());

  // the icon of a recording is a picture of it, or without one the logotype of its channel
  const auto still = [&](const char* its) { auto item = Make("", {{"icon", its}}); item->recording = std::make_shared<Tv>(Tv{its, tv}); return icon(item, "hades.still"); };
  Is("the picture of a recording is another one", still("http://its/photo.jpg") == "http://its/photo.jpg");
  Is("the logotype of its channel is a picture of it", still("http://tv/one.png").empty() && still("DefaultTVShows.png").empty() && icon(Make("", {}), "hades.still").empty());

  // a group of channels has only a thumbnail, that Kodi makes of theirs: it is made again, of the same ones
  using Loader = IMAGE_FILES::CTitleLogoImageFileLoader;
  const std::string group = "image://pvr@pvr://channels/tv/news/";
  const auto news = Make("", {{"thumb", group}});
  icon(news), Work();
  Is("a group has the picture as it comes", icon(news) == Logo(group));
  const auto drawn = [](const std::string& of) { const auto t = Loader().Load(IMAGE_FILES::CImageFileURL(Logo(of))); return t ? t->made : std::vector<uint8_t>{}; };
  pictures = {{"one", 1}, {"empty", 0}, {"pvr://channels/tv/news/1", 1}, {"pvr://channels/tv/news/2", 0}, {"pvr://channels/tv/news/3", 3}, {"pvr://channels/tv/other/1", 9}};
  Is("a logotype is not made ready", drawn("one") == std::vector<uint8_t>{101});
  Is("one that is not there is a picture", drawn("gone").empty() && drawn("empty").empty());
  Is("a group is not of the logotypes of its channels", drawn(group) == std::vector<uint8_t>{101, 103});
  for (const char* name : {"4", "5", "6", "7"}) pictures["pvr://channels/tv/news/" + std::string(name)] = 5;
  Is("a group is of all its channels", drawn(group) == std::vector<uint8_t>{101, 103, 105, 105});

  // one that is forgotten is made again
  cached.insert(Logo(group)), Loader::Forget(group);
  Is("one that is forgotten is kept", !cached.contains(Logo(group)) && icon(news).empty() && (Work(), icon(news)) == Logo(group));

  // a list reads its rows once, and again after each picture that is made
  Rows rows;
  CGUIListItem row;
  const auto reads = [&](int frames) { rows.m_group.read = 0; for (int i = 0; i < frames; ++i) rows.Process(&row); return rows.m_group.read; };
  Is("a row is not read once", reads(5) == 1);
  Is("a row is read all the time", reads(50) == 0);
  Rows::PictureMade();
  Is("a row is not read again when a picture is made", reads(5) == 1);
  rows.m_group.during = [] { Rows::PictureMade(); }, Rows::PictureMade();
  Is("one that is made while a row is read is not seen", reads(1) == 1 && (rows.m_group.during = {}, reads(5)) == 1);

  const auto pause = [](const Item& item, bool here)
  {
    made.clear();
    Pause one;
    Pause::Find(item, *one.m_details);
    const bool before = one.Look().empty();
    Work();
    const std::string after = one.Look();
    return one.m_details->there && before && (here ? made.size() == 1 && !after.empty() : made.empty() && after.empty());
  };
  Is("the pause downloads a logotype", pause(Make("movie", {{"clearlogo", "http://other/logo.png"}}), false));
  Is("the pause is without one that is not here", pause(Make("movie", {{"clearlogo", "/gone.png"}}), false) && pause(Make("movie", {}), false));
  cached.insert("http://kept/logo.png"), disk.insert("/here.png");
  Is("the pause has not one that Kodi keeps", pause(Make("movie", {{"clearlogo", "http://kept/logo.png"}}), true));
  Is("the pause has not one of this computer", pause(Make("movie", {{"clearlogo", "/here.png"}}), true));
  disk.insert("/addon.png");
  Is("the pause has not that of an add-on", pause(Make("movie", {{"movie.clearlogo", "/addon.png"}}), true));
  cached.insert(Logo("http://ready/logo.png"));
  Is("one made ready before is not here", IMAGE_FILES::CTitleLogoImageFileLoader::IsAtHand(*Make("", {{"clearlogo", "http://ready/logo.png"}})));
  made.clear();
  Pause known;
  Pause::Find(film, *known.m_details);
  Is("the title is written first though it is ready", known.Look() == Logo("http://film/logo.png") && made.empty());

  using enum PLAYLIST::Id;
  const std::string none = "-1", music = "0", video = "1";
  for (const int what : {PLAYLIST_LENGTH, PLAYLIST_POSITION, PLAYLIST_RANDOM, PLAYLIST_REPEAT})
  {
    Is("a list without a name is that of the music", Of({what, 0, 0, ""}) == none);
    Is("a list by its name is another one", Of({what, 0, 1, ""}) == music && Of({what, 1, 1, ""}) == video);
  }
  current = TYPE_VIDEO;
  Is("the player has no list", Of({VIDEOPLAYER_PLAYLISTLEN, 0, 0, ""}) == none && Of({VIDEOPLAYER_PLAYLISTPOS, 0, 0, ""}) == none);
  current = TYPE_NONE;
  Is("a channel has a list", Of({VIDEOPLAYER_PLAYLISTLEN, 0, 0, ""}) == "?" && Of({VIDEOPLAYER_PLAYLISTPOS, 0, 0, ""}) == "?");
  current = TYPE_MUSIC;
  Is("the music has that of the films", Of({VIDEOPLAYER_PLAYLISTLEN, 0, 0, ""}) == "?");
  std::printf("%d %d\n", bad, total);
}
'''
# What may be playing: what Kodi says of it, with the list of the films still full of what was seen before
OLD = {'Playlist.Length(video)': 3, 'Playlist.Position(video)': 1}
STATES = {
    'a channel': ({**OLD, 'VideoPlayer.Content(livetv)': True, 'Player.SeekEnabled': False}, False),
    'a film alone': ({**OLD, 'Playlist.Length(video)': 1, 'VideoPlayer.PlaylistLength': 1, 'VideoPlayer.PlaylistPosition': 1}, False),
    'a film without a list': (OLD, False),
    'the first of three': ({**OLD, 'VideoPlayer.PlaylistLength': 3, 'VideoPlayer.PlaylistPosition': 1}, True),
}
BUTTONS = {'VideoOSD.xml': ('70042', '600', '607')}
CHANGES = {
    'the pause asks for any': (PAUSE, '  if (IMAGE_FILES::CTitleLogoImageFileLoader::IsAtHand(*item))\n', ''),
    'the pause has the picture as it comes': (PAUSE, 'IMAGE_FILES::CTitleLogoImageFileLoader::Of(*m_details->logo)', 'm_details->logo->GetArt("clearlogo")'),
    'the pause does not know those of the add-ons': (PAUSE, '    item->SetArt("clearlogo", item->GetArt("movie.clearlogo"));\n', '    {}\n'),
    'one that Kodi keeps is not here': (LOADER, '|| cache->HasCachedImage(source)', ''),
    'one made ready before is not': (LOADER, 'cache->HasCachedImage(Address(source)) || ', ''),
    'one of this computer is not': (LOADER, 'URIUtils::IsHD(source) && ', 'false && '),
    'one that is gone is here': (LOADER, ' && CFileUtils::Exists(source)', ''),
    'the player has the picture as it comes': (PLAYER, 'IMAGE_FILES::CTitleLogoImageFileLoader::Art(*item, info.GetData3())', 'item->GetArt(info.GetData3())'),
    'so has a list': (LISTS, 'IMAGE_FILES::CTitleLogoImageFileLoader::Art(*item, info.GetData3())', 'item->GetArt(info.GetData3())'),
    'a channel is black first': (LOADER, 'ready.empty() && !IsAwaited(icon) ? icon : ready', 'ready.empty() ? icon : ready'),
    'a slow channel has nothing': (LOADER, 'ready.empty() && !IsAwaited(icon) ? icon : ready', 'ready'),
    'a channel as it comes': (LOADER, 'return Channel(icon.empty() ? item.GetArt("thumb") : icon);', 'return icon.empty() ? item.GetArt("thumb") : icon;'),
    'a group without a picture': (LOADER, 'Channel(icon.empty() ? item.GetArt("thumb") : icon)', 'Channel(icon)'),
    'a group as one logotype': (LOADER, 'source.GetSpecialType() == GROUP ? OfGroup(source) : OfOne(source)', 'OfOne(source)'),
    'a group of all its channels': (LOADER, 'if (logos.size() == KODI::HADES::LOGO::TOGETHER)', 'if (false)'),
    'one that is forgotten stays in the memory': (LOADER, '    logos.erase(source);\n', ''),
    'one that is forgotten stays on the disk': (LOADER, '    cache->ClearCachedImage(Address(source));', '    {}'),
    'the drawings of the skin too': (LOADER, ' || StringUtils::StartsWith(icon, "Default")', ''),
    'the picture of a recording for its channel': (LOADER, 'item.GetPVRRecordingInfoTag()->Channel()', 'item.GetPVRRecordingInfoTag()'),
    'the logotype of a channel for the picture of its recording': (LOADER, ' || icon == IconOfChannel(item) ? "" : icon', ' ? "" : icon'),
    'the lists are not told': (LOADER, '        CGUIListItemLayout::PictureMade();\n', ''),
    'the lists do not listen': (ROWS, ' || m_picturesSeen != pictures', ''),
    'a list reads for ever': (ROWS, '  m_picturesSeen = pictures;\n', ''),
    'one made meanwhile is lost': (ROWS, '  m_picturesSeen = pictures;\n', '  m_picturesSeen = m_picturesMade;\n'),
    'nobody waits': (LOADER, 'return IsAwaited(item) ? "1" : "";', 'return {};'),
    'a list without a name is that of the music': (PLAYER, 'info.GetData2() > 0\n                                            ? PLAYLIST::Id{', 'info.GetData2() >= 0\n                                            ? PLAYLIST::Id{'),
}


def once(pattern, text, what):
    found = re.findall(pattern, text, re.M | re.S)
    if len(found) != 1:
        raise ValueError(f'{what} is written in another way ({len(found)})')
    return found[0]


def code(tree, edit=None):
    texts = {name: (tree / name).read_text(encoding='utf-8') for name in (LOADER, PLAYER, LISTS, VIDEO, PAUSE, ROWS)}
    if edit:
        name, old, new = edit
        if texts[name].count(old) != 1:
            raise ValueError(f'expected once in {name}: {old!r}')
        texts[name] = texts[name].replace(old, new)
    # (what these cases say, up to the next one)
    cases = once(r'(    case PLAYER_ITEM_ART:\n.*?      return true;\n)', texts[PLAYER], 'the picture of what plays')
    cases += once(r'(    case PLAYLIST_LENGTH:\n.*?      return true;\n)', texts[PLAYER], 'the list by its name')
    cases += ''.join(once(r'(    case %s:\n.*?      break;\n)' % name, texts[VIDEO], name)
                     for name in ('VIDEOPLAYER_PLAYLISTLEN', 'VIDEOPLAYER_PLAYLISTPOS'))
    listed = once(r'(    case LISTITEM_ART:\n.*?      return true;\n|    case LISTITEM_ART:\n.*?      return [^\n]*;\n)', texts[LISTS], 'the picture of a list')
    if 'value =' not in listed:
        listed = re.sub(r'return (.*?);\n$', r'return value = \1, true;\n', listed, flags=re.S)
    found = once(r'(  if \(item->GetArt\("clearlogo"\)\.empty\(\)\)\n.*?  details\.there = true;\n)', texts[PAUSE], 'what the pause finds')
    said = once(r'(  Set\("logo", .*?;\n)', texts[PAUSE], 'what the pause says')
    rows = once(r'^void CGUIListItemLayout::Process\([^)]*\)\n\{\n(.*?)\n  // update visibility, and render\n', texts[ROWS], 'how a list reads a row')
    rows = rows.replace('INFO::DEFAULT_CONTEXT', '0').replace('static_cast<CFileItem*>(item) : new CFileItem(*item)', 'item : nullptr').replace('CFileItem *fileItem', 'CGUIListItem* fileItem')
    members = (tree / ROWS).with_suffix('.h').read_text(encoding='utf-8')
    members = '\n'.join(once(pattern, members, 'what a list knows of the pictures') for pattern in (
        r'^(  static void PictureMade\(\) \{.*?\})$', r'^(  static inline std::atomic_uint m_picturesMade\{0\};)$', r'^(  unsigned int m_picturesSeen\{0\};)$'))
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'doubles.h').write_text(DOUBLES)
        header = (tree / LOADER).with_suffix('.h').read_text(encoding='utf-8')
        for name in re.findall(r'#include "([^"]+)"', header + texts[LOADER]):
            (work / name).parent.mkdir(parents=True, exist_ok=True)
            (work / name).write_text('#pragma once\n#include "doubles.h"\n')
        (work / 'TitleLogoImageFileLoader.h').write_text(header, encoding='utf-8')
        (work / 'loader.cpp').write_text(texts[LOADER].replace('std::chrono::steady_clock', 'FakeClock'), encoding='utf-8')
        (work / 'checks.cpp').write_text(CHECKS.replace('PLAYER_CASES', cases).replace('LIST_CASES', listed)
                                         .replace('FIND', found).replace('WANTED', said)
                                         .replace('ROWS_MEMBERS', members).replace('ROWS_READ', rows), encoding='utf-8')
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-I', work, work / 'checks.cpp', work / 'loader.cpp', '-o', work / 'says'], check=True)
        got = subprocess.run([work / 'says'], timeout=30, capture_output=True, text=True)
        if not edit:
            sys.stderr.write(got.stderr)
        return [int(n) for n in got.stdout.split()]


def holds(condition, state):
    """A condition of a skin in a state: what is not said of it is not there"""
    def atom(m):
        text = m.group(0)
        two = re.fullmatch(r'Integer\.Is(Greater|Less)\(([\w.]+(?:\(\w+\))?),\s*([\w.]+(?:\(\w+\))?)\)', text)
        if two:
            a, b = (float(v) if v.isdigit() else float(state.get(v, 0)) for v in two.group(2, 3))
            return ' %s ' % (a > b if two.group(1) == 'Greater' else a < b)
        return ' %s ' % bool(state.get(text, False))
    text = re.sub(r'[A-Za-z][\w.]*(?:\((?:[^()]|\([^()]*\))*\))?', atom, condition)
    for a, b in (('!', ' not '), ('+', ' and '), ('|', ' or '), ('[', '('), (']', ')')):
        text = text.replace(a, b)
    return eval(text.strip(), {'__builtins__': {}})


def skins(folders, change=None):
    """The buttons of a list, in the player and beside the menus"""
    bad = []
    for skin, folder in folders.items():
        def read(name):
            text = (folder / name).read_text(encoding='utf-8')
            return change(text) if change else text
        osd = read('VideoOSD.xml')
        conditions = []
        for number in ('70042', '600', '607'):
            body = once(r'<control type="\w+" id="%s">(.*?)</control>' % number, osd, f'the button {number}')
            conditions.append((number, once(r'<visible>(.*?)</visible>', body, f'when the button {number} is there')))
        conditions.append(('the list', once(r'<visible>(!VideoPlayer\.Content\(livetv\) \+ \[Integer[^<]*)</visible>', read('PlayerControls.xml'), 'the button of the list')))
        found = re.findall(r'(Integer\.IsLess\([^"<]*MusicPlayer\.HasNext)', read('Includes_MediaMenu.xml'))
        conditions += [('next', condition) for condition in found] or [('next', 'nobody')]
        for name, condition in conditions:
            for state, (says, there) in STATES.items():
                if holds(condition, says) != there:
                    bad.append(f'{skin}: {name} with {state}')
    return bad


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    overlay = Path(__file__).resolve().parents[4] / 'packages/mediacenter/kodi-theme-Hades/overlay'
    bad, total = code(tree)
    folders = {'Estuary': tree / 'addons/skin.estuary/xml', 'Hades': overlay / 'xml'}
    wrong = skins(folders)
    for one in wrong:
        print('Player says: ' + one, file=sys.stderr)
    for skin, folder in folders.items():
        # The logotype as it comes is nowhere over a film
        for name in ('Custom_1109_TopBarOverlay.xml', 'Includes_Animations.xml', 'Variables.xml', 'VideoOSD.xml', 'DialogSeekBar.xml'):
            if (folder / name).is_file() and re.search(r'Player\.Art\((tvshow\.)?clearlogo\)', (folder / name).read_text(encoding='utf-8')):
                wrong.append(name)
                print(f'Player says: {skin}: the logotype as it comes in {name}', file=sys.stderr)
    # nor that of a channel in the windows of Hades
    for path in sorted((overlay / 'xml').glob('*PVR*.xml')) + [overlay / 'xml' / name for name in ('DialogSeekBar.xml', 'Includes_HadesSearch.xml')]:
        text = path.read_text(encoding='utf-8')
        if re.search(r'<texture[^>]*>\$INFO\[(?:Container\(\d+\)\.)?(?:ListItem\.(?:Icon|ActualIcon|ChannelLogo)|Player\.Icon)\]</texture>', text):
            wrong.append(path.name)
            print(f'Player says: Hades: a channel as it comes in {path.name}', file=sys.stderr)
    print(f'Player says failures: {bad + len(wrong)}/{total + len(STATES) * 11}')
    missed = [name for name, edit in CHANGES.items() if not code(tree, edit)[0]]
    if not skins(folders, lambda text: text.replace('VideoPlayer.PlaylistLength', 'Playlist.Length(video)')):
        missed.append('the list from before')
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) + 1 - len(missed)}/{len(CHANGES) + 1}')
    sys.exit(bool(bad or wrong or missed))
