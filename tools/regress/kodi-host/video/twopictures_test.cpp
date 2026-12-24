// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// twopictures_test.cpp (1.3.1, NTM-3D, AR glasses and a GTX 1080 with the 580 driver, 2026-12-03): AR glasses that
// are a 1920x1200 display in 2D come back, switched to 3D, as another display whose EDID names one mode, 3840x1200,
// and no HDMI 3D: each half of the frame goes to one eye. His reports, and what each check holds:
//  - "the movie plays over/under, not SBS": the automatic setting of the two views read the second view of a 3D
//    Blu-ray only where the display says that it takes 3D, so the film was its 2D base view, given a top-and-bottom
//    layout, and its top and bottom went to the two eyes. A display that shows two pictures
//    (STEREO_OUTPUT::ShowsTwoPictures(): every 2D mode it names is a frame of two whole pictures, and it does not say
//    that it takes 3D) shows 3D too, for discs (MultiviewDisc.cpp) and files (DVDDemuxFFmpeg.cpp); a 32:9 monitor, a
//    TV that takes 7680x2160 and the glasses in 2D are not such a display;
//  - "Full SBS is missing from the active stereoscopic mode list": the filler of the setting of the mode in use
//    (DisplaySettings.cpp) names it, and OnSettingChanged() takes the choice as the user's;
//  - "no difference between SBS and SBS full width": on a frame of two whole pictures both are each eye whole; the
//    change between them says so and sets no resolution again;
//  - side by side by itself on such a display, and back when it goes ("Side by side on AR glasses", on by default):
//    no 3D and the automatic mode are drawn side by side (STEREO_OUTPUT::OnTwoPictureDisplay()), a mode that the user
//    chose as chosen; the manager follows the display on GUI_MSG_WINDOW_RESIZE and the setting;
//  - a 3D mode set in its setting (System > Display, JSON-RPC) on such a display: OnSettingChanged() alone applied
//    it, so over/under set there became 2D when the glasses went back to 2D (the mode asked before side by side was
//    set over it), and no 3D set there stayed across the whole frame; it now ends side by side for the display and
//    follows the display again once the change is over;
//  - "when I set interlaced output it outputs over/under" (NVIDIA 580, Kodi's own buffers of 10 bits): the lines
//    are interleaved in the framebuffer that goes out (KODI::RENDERING::OutputFramebuffer()), not in framebuffer 0;
//  - "the MV-HEVC DV files play ... the wrong colors": the Dolby Vision bridge draws into that framebuffer too; it
//    refused every picture there, and the stream fell back to Kodi's shaders with its IPT base layer.
//  - (1.3.2, issue #47, an Xreal Air 1) "I stop the movie and the UI is now 32:9 superwide 2D", and the next 3D movie
//    started broken: a playback that stopped turned 3D off in the graphics context (CGraphicContext::
//    SetFullScreenVideo()), and the manager, whose no 3D is side by side on such a display, found its mode unchanged
//    and set nothing; the menus now go back as the manager draws no 3D (STEREO_OUTPUT::MenusAfterStop()).
// A model of the rules, with those of StereoOutputChoice.h of the tree, and the source of the tree for the rest.
// Built with -DOLD_RULE the model decides as the code before did (no display shows two pictures, nothing is drawn
// side by side for it), which must fail.
// Prints a FAIL line for each failed check, then "TWO-PICTURES PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  if (!ok || std::getenv("TWO_PICTURES_VERBOSE"))
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
bool Has(const std::string& text, const std::string& what)
{
  return text.find(what) != std::string::npos;
}
size_t Count(const std::string& text, const std::string& what)
{
  size_t n = 0;
  for (size_t i = text.find(what); i != std::string::npos; i = text.find(what, i + 1))
    ++n;
  return n;
}
//! the text of a file without its line comments: a comment may name what no code calls
std::string Code(const std::string& text)
{
  std::string code;
  for (size_t at = 0; at < text.size();)
  {
    const size_t end = std::min(text.find('\n', at), text.size());
    code.append(text, at, std::min(text.find("//", at), end) - at).push_back('\n');
    at = end + 1;
  }
  return code;
}
//! the text of a function of a file, from its definition to the next one at the start of a line
std::string Function(const std::string& text, const std::string& head)
{
  const size_t from = text.find(head);
  if (from == std::string::npos)
    return {};
  const size_t to = text.find("\n}\n", from);
  return text.substr(from, to == std::string::npos ? std::string::npos : to - from);
}

using M = RenderStereoMode;
namespace SO = KODI::GUILIB::STEREO_OUTPUT;
#ifdef OLD_RULE
// (built against a tree before the change too, whose StereoOutputChoice.h has no FrameSize)
struct FrameSize
{
  int width{0};
  int height{0};
};
using Sizes = std::vector<FrameSize>;
#else
using Sizes = std::vector<SO::FrameSize>;
#endif

bool Two(const Sizes& modes, bool takesStereo)
{
#ifdef OLD_RULE
  (void)modes;
  (void)takesStereo;
  return false; // (1.3: no display was taken for one that shows two pictures)
#else
  return SO::ShowsTwoPictures(modes, takesStereo);
#endif
}

M Floor(M drawn, bool twoPictures, bool automatic)
{
#ifdef OLD_RULE
  (void)twoPictures;
  (void)automatic;
  return drawn;
#else
  return SO::OnTwoPictureDisplay(drawn, twoPictures, automatic);
#endif
}

//! the way of drawing of the menus once a playback stopped, 3D turned off then (CGraphicContext::SetFullScreenVideo())
M MenusAfterStop(bool twoPictures)
{
#ifdef OLD_RULE
  (void)twoPictures;
  return M::OFF; // (1.3.1: 3D off at every stop)
#else
  return SO::MenusAfterStop(twoPictures);
#endif
}

//! KODI::MULTIVIEW::Allowed() as the call sites ask it: the automatic setting reads the second view where the display
//! shows 3D
bool SecondViewRead(bool takesStereo, const Sizes& modes)
{
  return takesStereo || Two(modes, takesStereo);
}

//! CStereoscopicsManager as the tree has it, for the floor of a display that shows two pictures: SetStereoMode()
//! (no frame packing on such a display: it does not take 3D) and FollowTwoPictures()
struct Manager
{
  bool twoPicturesDisplay{false};
  bool settingOn{true};
  M setting{M::OFF}; //!< videoscreen.stereoscopicmode: the layout drawn
  bool inUse{false};
  M asked{M::OFF};
  int switches{0}; //!< the lines of kodi.log that say it starts or ends
  M gfx{M::OFF}; //!< the way of drawing of the graphics context (CGraphicContext::GetStereoMode())
  int stopSets{0}; //!< the changes of it at the stops of the playbacks
  bool stopping{false};

  M VideoLayout{M::OFF}; //!< what the automatic mode resolves to (the video's layout)

  bool Followed() const { return twoPicturesDisplay && settingOn; }
  void SetStereoMode(M mode)
  {
    M apply = mode == M::AUTO ? VideoLayout : mode;
    apply = SO::DrawnFor(apply);
    const M floored = Floor(apply, Followed(), mode == M::AUTO);
    const bool two = floored != apply;
    if (two)
      asked = mode;
    if (inUse != two)
      ++switches;
    inUse = two;
    // (a change of the setting applies it: OnSettingChanged(), ApplyStereoMode())
    if (floored != setting)
    {
      setting = floored;
      Apply();
    }
  }
  //! ApplyStereoMode(): the graphics context set to the mode, where it differs
  void Apply()
  {
    if (gfx == setting)
      return;
    gfx = setting;
    if (stopping)
      ++stopSets;
  }
  //! the end of a playback, videoplayer.quitstereomodeonstop on (its default): CGraphicContext::SetFullScreenVideo()
  //! sets the menus' way of drawing with their resolution, then OnPlaybackStopped() turns 3D off
  void Stop()
  {
    stopping = true;
    const M menus = MenusAfterStop(Followed());
    if (gfx != menus)
    {
      gfx = menus;
      ++stopSets;
    }
    if (setting != M::OFF)
      SetStereoMode(M::OFF);
    stopping = false;
  }
  void Follow()
  {
    if (Followed() && !inUse && setting == M::OFF)
      SetStereoMode(M::OFF);
    else if (!Followed() && inUse)
      SetStereoMode(asked);
  }
  //! OnSettingChanged(): a mode set in the setting, not by SetStereoMode() (System > Display, JSON-RPC), drawn as
  //! set: side by side for the display ends (said), and the display is followed again once the change is over
  void SetInSetting(M mode)
  {
    setting = mode;
    Apply();
    if (inUse)
      ++switches;
    inUse = false;
    if (Followed())
      Follow();
  }
};

void Rules()
{
  const Sizes glasses3d{{3840, 1200}};
  const Sizes glasses3d1080{{3840, 1080}};
  const Sizes glasses2d{{1920, 1200}, {1920, 1200}, {1920, 1200}}; // (60, 90 and 120 Hz)
  const Sizes tv8k{{7680, 2160}, {3840, 2160}, {1920, 1080}};
  const Sizes monitor329{{5120, 1440}, {3840, 1080}, {2560, 1440}, {1920, 1080}};
  const Sizes both{{3840, 1200}, {1920, 1200}};

  check(Two(glasses3d, false), "AR glasses in 3D (3840x1200 alone, no 3D) show two pictures");
  check(Two(glasses3d1080, false), "AR glasses in 3D (3840x1080 alone) show two pictures");
  check(!Two(glasses3d, true), "a display that says that it takes 3D is not taken for one");
  check(!Two(glasses2d, false), "the glasses in 2D (1920x1200) do not show two pictures");
  check(!Two(tv8k, false), "a TV that takes 7680x2160 names 3840x2160 too: not one");
  check(!Two(monitor329, false), "a 32:9 monitor names 16:9 modes too: not one");
  check(!Two(both, false), "a frame of two pictures next to an ordinary mode: not one");
  check(!Two({}, false), "a display that names no mode: not one");

  // the second view, on automatic
  check(SecondViewRead(false, glasses3d), "the second view is read on the glasses in 3D (the issue)");
  check(SecondViewRead(true, tv8k), "... on a display that takes 3D, as before");
  check(!SecondViewRead(false, glasses2d), "... not on the glasses in 2D, as before");
  check(!SecondViewRead(false, monitor329), "... not on a 32:9 monitor, as before");

  // what is drawn
  check(Floor(M::OFF, true, false) == M::SPLIT_VERTICAL, "no 3D on such a display is drawn side by side");
  check(Floor(M::OFF, true, true) == M::SPLIT_VERTICAL,
        "the automatic mode of a 2D video on such a display is drawn side by side");
  check(Floor(M::SPLIT_HORIZONTAL, true, true) == M::SPLIT_VERTICAL,
        "the automatic mode of an over/under video on such a display is drawn side by side");
  check(Floor(M::SPLIT_VERTICAL, true, true) == M::SPLIT_VERTICAL, "... and of a side-by-side one");
  for (int i = static_cast<int>(M::OFF); i < static_cast<int>(M::COUNT); ++i)
  {
    const M m = static_cast<M>(i);
    if (m != M::OFF)
      check(Floor(m, true, false) == m,
            "a mode that the user chose is drawn as chosen on such a display (" + std::to_string(i) + ")");
    check(Floor(m, false, false) == m && Floor(m, false, true) == m,
          "nothing changes on any other display (" + std::to_string(i) + ")");
  }
}

void Sequences()
{
  {
    Manager m;
    m.SetStereoMode(M::OFF); // (Initialize())
    check(m.setting == M::OFF && !m.inUse && m.switches == 0, "an ordinary display: 2D, as before");
    m.twoPicturesDisplay = true; // the glasses switched to 3D (GUI_MSG_WINDOW_RESIZE)
    m.Follow();
    check(m.setting == M::SPLIT_VERTICAL && m.inUse && m.switches == 1,
          "the glasses switched to 3D: the interface goes side by side, said once");
    m.VideoLayout = M::SPLIT_HORIZONTAL; // a 3D video over/under, "Same as movie"
    m.SetStereoMode(M::AUTO);
    check(m.setting == M::SPLIT_VERTICAL && m.inUse && m.asked == M::AUTO,
          "a 3D video in the automatic mode goes side by side on them");
    m.VideoLayout = M::OFF;
    m.SetStereoMode(M::OFF); // (the end of the playback)
    check(m.setting == M::SPLIT_VERTICAL && m.switches == 1, "the end of the playback stays side by side");
    m.Follow();
    check(m.setting == M::SPLIT_VERTICAL && m.switches == 1, "a resize that changes nothing changes nothing");
    m.twoPicturesDisplay = false; // the glasses back to 2D
    m.Follow();
    check(m.setting == M::OFF && !m.inUse && m.switches == 2, "the glasses back to 2D: 2D again, said once");
  }
  {
    Manager m;
    m.twoPicturesDisplay = true;
    m.SetStereoMode(M::OFF);
    check(m.setting == M::SPLIT_VERTICAL, "Kodi started on the glasses in 3D: side by side");
    m.settingOn = false;
    m.Follow();
    check(m.setting == M::OFF && !m.inUse, "\"Side by side on AR glasses\" turned off: 2D, as the user set it");
    m.settingOn = true;
    m.Follow();
    check(m.setting == M::SPLIT_VERTICAL && m.inUse, "... turned on again: side by side");
    m.SetStereoMode(M::ANAGLYPH_RED_CYAN);
    check(m.setting == M::ANAGLYPH_RED_CYAN && !m.inUse, "a mode chosen by the user is kept on them");
    m.twoPicturesDisplay = false;
    m.Follow();
    check(m.setting == M::ANAGLYPH_RED_CYAN, "... and when they go: it was the user's");
  }
  {
    Manager m;
    m.twoPicturesDisplay = true;
    m.SetStereoMode(M::OFF);
    m.SetInSetting(M::SPLIT_HORIZONTAL); // over/under set in System > Display on the glasses in 3D
    check(m.setting == M::SPLIT_HORIZONTAL && !m.inUse && m.switches == 2,
          "a mode set in its setting on the glasses is drawn as set, and side by side for them ends, said");
    m.twoPicturesDisplay = false;
    m.Follow();
    check(m.setting == M::SPLIT_HORIZONTAL, "... and kept when they go back to 2D: it was the user's");
    m.twoPicturesDisplay = true;
    m.Follow();
    m.SetInSetting(M::OFF); // "Disabled" set in System > Display on the glasses in 3D
    check(m.setting == M::SPLIT_VERTICAL && m.inUse,
          "no 3D set in its setting on the glasses: side by side, as from the list of 3D modes");
  }
}

//! (1.3.2, issue #47) a playback that stops on the glasses in 3D, and on an ordinary display
void StopOnGlasses()
{
  {
    Manager m;
    m.SetStereoMode(M::OFF); // (Initialize())
    m.twoPicturesDisplay = true;
    m.Follow();
    check(m.gfx == M::SPLIT_VERTICAL, "the glasses in 3D: the menus are drawn side by side");
    m.VideoLayout = M::SPLIT_VERTICAL; // a 3D Blu-ray, both views side by side, "Same as movie"
    m.SetStereoMode(M::AUTO);
    check(m.gfx == M::SPLIT_VERTICAL, "a 3D film plays side by side on them");
    m.Stop();
    check(m.gfx == M::SPLIT_VERTICAL && m.setting == M::SPLIT_VERTICAL,
          "the film stopped: the menus are side by side, as the manager has them (issue #47)");
    check(m.stopSets == 0, "... and nothing of the output changed for it");
    m.SetStereoMode(M::AUTO);
    check(m.gfx == M::SPLIT_VERTICAL, "the next 3D film is drawn side by side (issue #47)");
    m.Stop();
    m.VideoLayout = M::OFF; // a 2D film, "Same as movie"
    m.SetStereoMode(M::AUTO);
    m.Stop();
    check(m.gfx == M::SPLIT_VERTICAL && m.stopSets == 0,
          "a 2D film stopped on them: the menus side by side, nothing changed");
    m.VideoLayout = M::SPLIT_VERTICAL;
    m.SetStereoMode(M::AUTO);
    m.SetStereoMode(M::SPLIT_HORIZONTAL); // over/under chosen while it plays
    check(m.gfx == M::SPLIT_HORIZONTAL, "over/under chosen on them is drawn so");
    m.Stop();
    check(m.gfx == M::SPLIT_VERTICAL && m.setting == M::SPLIT_VERTICAL && m.stopSets == 1,
          "... and stopped: the menus side by side, in one change");
    m.twoPicturesDisplay = false; // the glasses back to 2D
    m.Follow();
    check(m.gfx == M::OFF && m.setting == M::OFF, "the glasses back to 2D after the films: 2D");
  }
  {
    Manager m;
    m.SetStereoMode(M::OFF);
    m.VideoLayout = M::SPLIT_VERTICAL;
    m.SetStereoMode(M::AUTO);
    m.Stop();
    check(m.gfx == M::OFF && m.setting == M::OFF && m.stopSets == 1,
          "an ordinary display: a 3D film stopped turns 3D off, in one change, as before");
  }
}

void Source()
{
  const std::string disc = Read("xbmc/cores/VideoPlayer/MultiviewDisc.cpp");
  const std::string demux = Read("xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp");
  const std::string gbm = Read("xbmc/windowing/gbm/WinSystemGbm.cpp");
  check(Has(disc, "winSystem->HasStereoDisplay() ||") && Has(disc, "winSystem->ShowsTwoPictures()"),
        "source: the second view of a disc is read on a display that shows two pictures");
  check(Has(demux, "(winSystem->HasStereoDisplay() || winSystem->ShowsTwoPictures())"),
        "source: ... and of a file");
  check(Has(Function(gbm, "bool CWinSystemGbm::ShowsTwoPictures()"), "STEREO_OUTPUT::ShowsTwoPictures(sizes, takes)") &&
            Has(Function(gbm, "bool CWinSystemGbm::ShowsTwoPictures()"), "LayoutOf(mode.flags) == STEREO::Layout::NONE"),
        "source: the window system asks the rule with the sizes of the display's 2D modes");

  const std::string filler = Function(Read("xbmc/settings/DisplaySettings.cpp"),
                                      "void CDisplaySettings::SettingOptionsStereoscopicModesFiller(");
  check(Has(filler, "OffersStereoWholeEyes()") && Has(filler, "RenderStereoMode::SPLIT_VERTICAL_FULL"),
        "source: the list of the 3D mode in use names side by side, full width");

  const std::string sm = Read("xbmc/guilib/StereoscopicsManager.cpp");
  const std::string changed = Function(sm, "void CStereoscopicsManager::OnSettingChanged(");
  check(Has(changed, "GetStereoMode() == RenderStereoMode::SPLIT_VERTICAL_FULL") &&
            Has(changed, "STEREO_STEP_WHOLE_EYES_CHOSEN") &&
            Has(sm, "SetStereoModeByUser(RenderStereoMode::SPLIT_VERTICAL_FULL)"),
        "source: full width chosen in that list is the user's choice of it");
  const std::string set = Function(sm, "void CStereoscopicsManager::SetStereoMode(");
  check(Has(set, "OnTwoPictureDisplay(\n      applyMode, TwoPicturesFollowed(), mode == RenderStereoMode::AUTO)"),
        "source: SetStereoMode() draws for a display that shows two pictures");
  check(Has(set, "applyMode = CServiceBroker::GetWinSystem()->GetStereoOutputArrangement(\n      applyMode, mode == "
                 "RenderStereoMode::AUTO);"),
        "source: the arrangement for frame packing is asked as before");
  const size_t whole = set.find("WholeEyesFrame(frame.iScreenWidth, frame.iScreenHeight)");
  const size_t reset = set.find("TMSG_SETVIDEORESOLUTION");
  const size_t elseAt = set.find("    else\n", whole == std::string::npos ? 0 : whole);
  check(whole != std::string::npos && reset != std::string::npos && whole < elseAt && elseAt < reset,
        "source: on a frame of two whole pictures, a change of full width sets no resolution again");
  check(Has(sm, "case GUI_MSG_NOTIFY_ALL:\n    if (message.GetParam1() == GUI_MSG_WINDOW_RESIZE)") &&
            Has(sm, "CGUIMessage(GUI_MSG_HADES_STEREO, 0, 0, STEREO_STEP_TWO_PICTURES)") &&
            Has(Function(sm, "void CStereoscopicsManager::FollowTwoPictures()"), "SetStereoMode(asked)"),
        "source: the manager follows the display and goes back to the mode asked before");
  check(Has(sm, "CSettings::SETTING_VIDEOSCREEN_HADESTWOPICTURES});"),
        "source: the manager follows the setting");
  {
    // (1.3.2, issue #47) the stop sets the menus as the manager draws no 3D, side by side on the glasses
    const std::string full = Function(Read("xbmc/windowing/GraphicContext.cpp"),
                                      "void CGraphicContext::SetFullScreenVideo(bool bOnOff, CEvent* abortEvent)");
    check(Has(full, "KODI::GUILIB::STEREO_OUTPUT::MenusAfterStop(\n"
                    "          gui && gui->GetStereoscopicsManager().TwoPicturesFollowed())") &&
              Has(full, "m_nextStereoMode != menus &&") &&
              Has(full, "m_stereoMode = menus;\n        m_nextStereoMode = menus;") &&
              !Has(full, "Mode = RenderStereoMode::OFF;"),
          "source: a playback that stops sets the menus as the manager draws no 3D (issue #47)");
  }
  {
    // (the step is posted twice in OnSettingChanged(): for the setting of the glasses, and for the mode set in its
    // setting)
    const size_t cleared = changed.find("if (!m_settingFromHere)\n    {\n      if (m_twoPicturesInUse.exchange(false))");
    const size_t posted =
        cleared == std::string::npos ? std::string::npos : changed.find("STEREO_STEP_TWO_PICTURES", cleared);
    const size_t applied = changed.find("ApplyStereoMode(mode);");
    check(cleared != std::string::npos && posted != std::string::npos && posted < applied &&
              Count(changed, "STEREO_STEP_TWO_PICTURES") == 2,
          "source: a mode set in its setting ends side by side for the display, which is followed again");
  }

  const std::string xml = Read("system/settings/settings.xml");
  const size_t at = xml.find("<setting id=\"videoscreen.hadestwopictures\" type=\"boolean\" label=\"63533\" help=\"63534\">");
  check(at != std::string::npos && Has(xml.substr(at, 400), "<default>true</default>"),
        "source: \"Side by side on AR glasses\", on by default");
  check(Has(Read("xbmc/settings/dialogs/GUIDialogSettingsBase.cpp"),
            "CGUIUtils::GetHadesString(labelId, 55534 + (labelId - 63533))"),
        "source: its label and help are translated in Estuary");
  const std::string core = Read("addons/resource.language.en_gb/resources/strings.po");
  check(Count(core, "msgctxt \"#63533\"\nmsgid \"Side by side on AR glasses\"") == 1 &&
            Count(core, "msgctxt \"#63534\"") == 1,
        "source: the core strings, once each");
  for (const char* lang : {"en_gb", "es_es", "es_ar", "es_mx"})
  {
    const std::string po =
        Read(std::string("addons/skin.estuary/language/resource.language.") + lang + "/strings.po");
    const bool english = std::string(lang) == "en_gb";
    // each entry: its msgid on the next line, not empty, and its msgstr on the line after, empty in en_gb alone
    int good = 0;
    for (const char* id : {"#55534", "#55535"})
    {
      const size_t at = po.find(std::string("msgctxt \"") + id + "\"\nmsgid \"");
      if (at == std::string::npos)
        continue;
      const size_t id1 = po.find('\n', at) + 1;
      const size_t str = po.find('\n', id1) + 1;
      const size_t end = po.find('\n', str);
      const std::string msgid = po.substr(id1, str - 1 - id1);
      const std::string msgstr = po.substr(str, end - str);
      if (msgid.size() > 9 && msgstr.rfind("msgstr \"", 0) == 0 && msgstr.back() == '"' &&
          english == (msgstr == "msgstr \"\""))
        ++good;
    }
    check(good == 2 && Count(po, "msgctxt \"#55534\"") == 1 && Count(po, "msgctxt \"#55535\"") == 1,
          std::string("source: Estuary ") + lang + " has #55534 and #55535 once, " +
              (english ? "untranslated" : "translated"));
  }

  const std::string rows = Read("xbmc/windowing/gbm/WinSystemGbmGLESStereo.cpp");
  check(Has(rows, "m_stereoRows->Apply(KODI::RENDERING::OutputFramebuffer(), m_width, m_height, why)") &&
            !Has(rows, "Apply(0,"),
        "source: interlaced interleaves the framebuffer that goes out");

  const std::string ctx = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  // (3.0: an SDR video sent in HDR10 is drawn into the framebuffer that is converted into it)
  check(Count(ctx, "if (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()))") == 2 &&
            Has(ctx, "if (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()) && !sdrAsHdr10)") &&
            !Has(ctx, "if (target != 0)") && !Has(ctx, "SetConversionTarget(0,") && !Has(ctx, "CopyConversion(0,"),
        "source: the Dolby Vision bridge draws into the framebuffer that goes out, in its three ways");
  const std::string gles = Read("xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp");
  check(!Has(gles, "target != 0)") && !Has(gles, "target == 0)") &&
            Count(gles, "static_cast<GLint>(KODI::RENDERING::OutputFramebuffer())") == 3 &&
            Has(Function(gles, "void CLinuxRendererGLES::Lut3dTake("),
                "if (!window || (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()) &&\n"
                "                  !(inHdr && window->SdrPictureInHdr())))") &&
            Has(Function(gles, "void CLinuxRendererGLES::LinkDitherTake("),
                "if (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()))") &&
            Has(Function(gles, "void CLinuxRendererGLES::ExtrasTake("),
                "if (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()))\n    return;"),
        "source: the renderer uses the output framebuffer for the 3D LUT, Intel link dither and what is added to a "
        "picture");

  // HDR10+ moved from the renderer's fallback to the copy of the rebuilt picture.
  const std::string conversion = Function(ctx, "int CWinSystemGbmGLESContext::RenderDVConversion(");
  const auto guard = conversion.find("if (target != static_cast<GLint>(KODI::RENDERING::OutputFramebuffer()))\n"
                                     "    return DVBRIDGE::CONVERSION_NOT_ASKED;");
  const auto copy = conversion.find("!m_dvConvertBridge->CopyConversion(KODI::RENDERING::OutputFramebuffer(),");
  const auto packet = conversion.find("SetHDR10Plus(m_dvPlusCopied);");
  check(guard < copy && copy < packet && packet != std::string::npos &&
            Count(conversion, "SetHDR10Plus(") == 1,
        "source: only a copy for the output can send the rebuilt picture's packet");
  const std::string capture = Function(gles, "bool CLinuxRendererGLES::CaptureVideoOwnSize(");
  check(Has(capture, "RenderSinglePass(index, FIELD_FULL);") && !Has(capture, "DrawFrame(") &&
            !Has(capture, "SetHDR") && Count(Code(gles), "DrawFrame(") == 3 &&
            Has(Function(gles, "void CLinuxRendererGLES::RenderUpdate("), "DrawFrame(flags, index, clear);") &&
            Has(Function(gles, "void CLinuxRendererGLES::RenderUpdateVideo("), "DrawFrame(flags, index, clear);"),
        "source: only the GUI and video output passes use the packet of a drawn picture");
}
} // namespace

int main()
{
  Rules();
  Sequences();
  StopOnGlasses();
  Source();
  std::printf("%s (%d failed)\n", failures ? "TWO-PICTURES FAILED" : "TWO-PICTURES PASSED", failures);
  return failures ? 1 : 0;
}
