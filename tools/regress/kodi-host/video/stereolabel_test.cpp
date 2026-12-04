// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// stereolabel_test.cpp (issue #33, Khazar321, 2026-12-01: "a self converted 2D movie into Full-SBS is being auto
// recognized as over/under by Hades"): how the 3D mode in use is named while a side-by-side video goes out as frame
// packing. The video is detected side by side (his kodi.log: "3D video (7680x2160, left_right)"); the automatic mode
// draws it over/under because that is what gives frame packing (StereoOutputChoice.h), and Kodi names that mode
// "Over / Under". The notification said so in 1.2.3 (fixed with the point 101); the list of 3D modes still
// preselected "Over / Under", the setting of the mode and JSON-RPC still named it so, because what SetStereoMode()
// decided was kept for the notification alone.
//
// A model of CStereoscopicsManager (SetStereoMode(), OnSettingChanged(), GetStereoModeByUserChoice(), LabelOfOutput(),
// the setting's list and JSON-RPC) as the tree has it, with the rules of StereoOutputChoice.h of the tree, next to a
// model of the code before the change. Checked:
//  - the case of the issue: Full-SBS, Half-SBS, MVC and MV-HEVC (which Kodi decodes side by side) in the automatic
//    mode on a display that takes frame packing are named "Frame packing" by every reader, and the list preselects
//    "Same as movie (Frame packing)" and keeps the automatic mode when it is closed without a choice;
//  - every other row of the table (video layout x mode asked x frame packing or not) is drawn, notified, preselected
//    and named as before; but (1.3.1, issue #33) every row of the automatic mode preselects "Same as movie", named
//    with the output, and keeps it when the list is closed without a choice (StereoOutputChoice.h, EntryOfModeInUse());
//  - sequences: a change of the setting from elsewhere is the mode it is; over/under chosen by the user is named
//    "Over / Under"; the end of the playback; the same mode asked again;
//  - (1.3.2, issue #33, Khazar321 with 1.3.1) the automatic mode is named for what goes out
//    (StereoOutputChoice.h, NameOfAutomatic()): in use and drawn for frame packing, "Same as movie (sent to the display
//    as frame packing)"; not in use, for a side-by-side video, "Same as movie (Side by side; sent as frame packing if
//    the display takes it)"; every other name as before;
//  - in the source of the tree, that the code calls the rules so, the English strings, and the row "Change mode" of
//    the 3D settings of Estuary, which names the layout of the video with Kodi's names of its 3D modes.
// Built with -DOLD_RULE the model of the tree decides as the code before did, which must fail.
// Prints a FAIL line for each failed check, then "STEREO-LABEL PASSED|FAILED (<n> failed)".
#include "guilib/StereoOutputChoice.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  if (!ok || std::getenv("STEREO_LABEL_VERBOSE"))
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

using M = RenderStereoMode;
namespace SO = KODI::GUILIB::STEREO_OUTPUT;

// GetLabelForStereoMode() (the English strings)
std::string Name(M m)
{
  switch (m)
  {
    case M::OFF:
      return "Disabled";
    case M::SPLIT_HORIZONTAL:
      return "Over / Under";
    case M::SPLIT_VERTICAL:
      return "Side by side";
    case M::MONO:
      return "Monoscopic (2D)";
    case M::AUTO:
      return "Same as movie";
    default:
      return "other";
  }
}

// One model of CStereoscopicsManager: the code of the tree (now = true) or the code before (now = false)
struct Manager
{
  explicit Manager(bool isNow) : now(isNow) {}
  bool now;
  M setting = M::OFF; // videoscreen.stereoscopicmode, the mode in use (GetStereoMode())
  bool drawnForFramePacking = false;
  bool automatic = false; // (1.3.1: m_automaticInUse)
  bool settingFromHere = false;
  std::string notification;

  // LabelOfOutput() (side by side with each eye whole is not modelled: it is not in these rows)
  std::string LabelOfOutput(M mode) const
  {
    return mode == M::SPLIT_HORIZONTAL && drawnForFramePacking ? "Frame packing" : Name(mode);
  }

  // OnSettingChanged() with ApplyStereoMode() and its notification
  void OnSettingChanged()
  {
    if (now)
    {
#ifndef OLD_RULE
      drawnForFramePacking = SO::KeptForFramePacking(drawnForFramePacking, settingFromHere);
      if (!settingFromHere)
        automatic = false;
#endif
      notification = LabelOfOutput(setting);
#ifdef OLD_RULE
      drawnForFramePacking = false;
#endif
    }
    else
    {
      notification = LabelOfOutput(setting);
      drawnForFramePacking = false;
    }
  }

  // a change of the setting from anywhere (the setting's list, JSON-RPC; SetStereoMode() with settingFromHere)
  void SetSetting(M mode)
  {
    if (mode == setting)
      return; // (a setting set to its value is no change)
    setting = mode;
    OnSettingChanged();
  }

  // SetStereoMode(): the automatic mode resolved to the video's layout, the arrangement of the window system
  // (GetStereoOutputArrangement(): over/under where the display takes frame packing, automatic mode only)
  void SetStereoMode(M asked, M video, bool framePacking)
  {
    const M current = setting;
    const M wanted = asked == M::AUTO ? video : asked;
    const M apply =
        SO::MayDrawForFramePacking(wanted, asked == M::AUTO) && framePacking ? M::SPLIT_HORIZONTAL : wanted;
#ifndef OLD_RULE
    if (now && apply == current)
      drawnForFramePacking = SO::DrawnForFramePacking(apply, wanted);
    if (now)
      automatic = asked == M::AUTO;
#endif
    if (apply != current)
    {
      drawnForFramePacking = SO::DrawnForFramePacking(apply, wanted);
      settingFromHere = true;
      SetSetting(apply);
      settingFromHere = false;
    }
  }

  // GetStereoModeByUserChoice(): the entry preselected (AUTO is "Same as movie")
  M Preselected(M video) const
  {
    M mode = setting;
    if (mode == M::OFF)
      mode = video;
#ifndef OLD_RULE
    if (now)
      return SO::EntryOfModeInUse(mode, drawnForFramePacking, automatic);
#endif
    return mode;
  }
  // the entry "Same as movie" of the list (1.3.2: LabelOfAutomatic(), the rule NameOfAutomatic())
  std::string AutoEntryLabel(M video) const
  {
    std::string label = Name(M::AUTO);
    if (!now)
      return label;
    const bool inUse = Preselected(video) == M::AUTO;
#ifndef OLD_RULE
    switch (SO::NameOfAutomatic(video, inUse, drawnForFramePacking))
    {
      case SO::AutomaticName::SENT_AS_FRAME_PACKING:
        return label + " (sent to the display as frame packing)";
      case SO::AutomaticName::OUTPUT:
        return label + " (" + LabelOfOutput(setting) + ")";
      case SO::AutomaticName::MOVIE_FRAME_PACKING_IF_TAKEN:
        return label + " (" + Name(video) + "; sent as frame packing if the display takes it)";
      case SO::AutomaticName::MOVIE:
        return label;
    }
#endif
    if (inUse)
      label += " (" + LabelOfOutput(setting) + ")";
    return label;
  }
  // ... and closed without a choice: what SetStereoModeByUser() is given
  M ClosedWithoutChoice(M video) const
  {
    if (now && Preselected(video) == M::AUTO)
      return M::AUTO;
    return setting;
  }

  // JSON-RPC GUI.GetProperties "stereoscopicmode", and the label of the option in use in the setting's list
  std::string JsonLabel() const { return now ? LabelOfOutput(setting) : Name(setting); }
  std::string SettingLabel() const { return now ? LabelOfOutput(setting) : Name(setting); }
};

struct Video
{
  const char* what;
  M layout; // what ConvertVideoToGuiStereoMode() gives for the video's stereo mode
  bool sideBySide;
};
const Video videos[] = {
    {"Full-SBS 7680x2160 (left_right)", M::SPLIT_VERTICAL, true},
    {"Half-SBS 3840x2160 (left_right)", M::SPLIT_VERTICAL, true},
    {"MVC, decoded side by side", M::SPLIT_VERTICAL, true},
    {"MV-HEVC, decoded side by side", M::SPLIT_VERTICAL, true},
    {"Full-TAB 3840x4320 (top_bottom)", M::SPLIT_HORIZONTAL, false},
    {"2D", M::OFF, false},
};
const M asks[] = {M::AUTO, M::SPLIT_VERTICAL, M::SPLIT_HORIZONTAL, M::MONO, M::OFF};

const char* AskName(M m)
{
  return m == M::AUTO ? "automatic" : m == M::SPLIT_VERTICAL ? "side by side" : m == M::SPLIT_HORIZONTAL ? "over/under" : m == M::MONO ? "2D" : "off";
}
} // namespace

int main()
{
  // 1. the table: each row from a mode off, as a video starts
  int rows = 0, changed = 0, automaticRows = 0;
  for (const Video& v : videos)
    for (M a : asks)
      for (bool fp : {false, true})
      {
        ++rows;
        Manager before{false}, after{true};
        before.SetStereoMode(a, v.layout, fp);
        after.SetStereoMode(a, v.layout, fp);
        const std::string row = std::string(v.what) + ", asked " + AskName(a) + (fp ? ", frame packing" : "");
        check(after.setting == before.setting, row + ": drawn as before");
        check(after.notification == before.notification, row + ": notified as before (" + before.notification + ")");
        const bool issue = a == M::AUTO && v.sideBySide && fp;
        if (issue)
        {
          ++changed;
          check(before.Preselected(v.layout) == M::SPLIT_HORIZONTAL && before.JsonLabel() == "Over / Under",
                row + ": before, the list preselected Over / Under and JSON-RPC named it so (the fault)");
          check(after.Preselected(v.layout) == M::AUTO, row + ": the list preselects Same as movie");
          check(after.AutoEntryLabel(v.layout) == "Same as movie (sent to the display as frame packing)",
                row + ": named \"Same as movie (sent to the display as frame packing)\" (" +
                    after.AutoEntryLabel(v.layout) + ")");
          check(after.JsonLabel() == "Frame packing", row + ": JSON-RPC names it Frame packing (" + after.JsonLabel() + ")");
          check(after.SettingLabel() == "Frame packing", row + ": the setting's list names it Frame packing");
          check(after.ClosedWithoutChoice(v.layout) == M::AUTO,
                row + ": the list closed without a choice keeps the automatic mode");
          Manager kept = after;
          kept.SetStereoMode(kept.ClosedWithoutChoice(v.layout), v.layout, fp);
          check(kept.setting == M::SPLIT_HORIZONTAL && kept.JsonLabel() == "Frame packing",
                row + ": ... still frame packing, still named so");
        }
        else if (a == M::AUTO)
        {
          // (1.3.1) the mode that the automatic mode set is its entry, named with the output
          ++automaticRows;
          check(after.Preselected(v.layout) == M::AUTO, row + ": the list preselects Same as movie");
          check(after.AutoEntryLabel(v.layout) == "Same as movie (" + after.LabelOfOutput(after.setting) + ")",
                row + ": named with the output (" + after.AutoEntryLabel(v.layout) + ")");
          check(after.JsonLabel() == before.JsonLabel(), row + ": JSON-RPC as before (" + before.JsonLabel() + ")");
          check(after.SettingLabel() == before.SettingLabel(), row + ": the setting's list as before");
          check(after.ClosedWithoutChoice(v.layout) == M::AUTO,
                row + ": the list closed without a choice keeps the automatic mode");
        }
        else
        {
          check(after.Preselected(v.layout) == before.Preselected(v.layout), row + ": preselected as before");
          // (1.3.2) for a side-by-side video, what the automatic mode would send; for any other, as before
          const std::string expected =
              v.sideBySide ? "Same as movie (Side by side; sent as frame packing if the display takes it)"
                           : "Same as movie";
          check(after.AutoEntryLabel(v.layout) == expected,
                row + ": Same as movie named \"" + expected + "\" (" + after.AutoEntryLabel(v.layout) + ")");
          check(after.JsonLabel() == before.JsonLabel(), row + ": JSON-RPC as before (" + before.JsonLabel() + ")");
          check(after.SettingLabel() == before.SettingLabel(), row + ": the setting's list as before");
          check(after.ClosedWithoutChoice(v.layout) == before.ClosedWithoutChoice(v.layout),
                row + ": closed without a choice as before");
        }
      }
  check(rows == 60 && changed == 4 && automaticRows == 8,
        "60 rows, 4 of them the case of the issue (" + std::to_string(changed) + "), 8 more of the automatic mode (" +
            std::to_string(automaticRows) + ")");

  // 2. sequences from the case of the issue: Full-SBS, automatic mode, the display takes frame packing
  {
    Manager m{true};
    m.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL, true);
    check(m.notification == "Frame packing", "sequence: the notification says Frame packing");
    // the same mode asked again (a stream change)
    m.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL, true);
    check(m.JsonLabel() == "Frame packing", "sequence: asked again, still Frame packing");
    // over/under chosen by the user (the list, a key): the same layout drawn, now the user's choice
    m.SetStereoMode(M::SPLIT_HORIZONTAL, M::SPLIT_VERTICAL, true);
    check(m.setting == M::SPLIT_HORIZONTAL && m.JsonLabel() == "Over / Under" &&
              m.Preselected(M::SPLIT_VERTICAL) == M::SPLIT_HORIZONTAL,
          "sequence: over/under chosen by the user is named and preselected Over / Under");
    // back to the automatic mode
    m.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL, true);
    check(m.JsonLabel() == "Frame packing", "sequence: the automatic mode again, Frame packing again");
    // a change of the setting from elsewhere: side by side, then over/under, each the mode it is
    m.SetSetting(M::SPLIT_VERTICAL);
    check(m.notification == "Side by side" && m.JsonLabel() == "Side by side",
          "sequence: side by side set from elsewhere is Side by side");
    m.SetSetting(M::SPLIT_HORIZONTAL);
    check(m.notification == "Over / Under" && m.JsonLabel() == "Over / Under",
          "sequence: over/under set from elsewhere is Over / Under");
    // the automatic mode, then the end of the playback (SetStereoMode(OFF))
    m.SetStereoMode(M::AUTO, M::SPLIT_VERTICAL, true);
    m.SetStereoMode(M::OFF, M::OFF, true);
    check(m.setting == M::OFF && !m.drawnForFramePacking && m.JsonLabel() == "Disabled",
          "sequence: the end of the playback leaves nothing named frame packing");
    // the next video over/under in the automatic mode, frame packing taken: Over / Under as before
    m.SetStereoMode(M::AUTO, M::SPLIT_HORIZONTAL, true);
    check(m.JsonLabel() == "Over / Under", "sequence: an over/under video is Over / Under");
  }

  // 3. the rules of StereoOutputChoice.h
#ifndef OLD_RULE
  check(SO::KeptForFramePacking(true, true) && !SO::KeptForFramePacking(true, false) &&
            !SO::KeptForFramePacking(false, true),
        "KeptForFramePacking(): kept for a change made by SetStereoMode() only");
  check(SO::EntryOfModeInUse(M::SPLIT_HORIZONTAL, true) == M::AUTO &&
            SO::EntryOfModeInUse(M::SPLIT_HORIZONTAL, false) == M::SPLIT_HORIZONTAL &&
            SO::EntryOfModeInUse(M::SPLIT_VERTICAL, false) == M::SPLIT_VERTICAL &&
            SO::EntryOfModeInUse(M::MONO, false) == M::MONO,
        "EntryOfModeInUse(): Same as movie for over/under drawn for frame packing only");
  {
    using N = SO::AutomaticName;
    bool ok = SO::NameOfAutomatic(M::SPLIT_VERTICAL, true, true) == N::SENT_AS_FRAME_PACKING &&
              SO::NameOfAutomatic(M::SPLIT_VERTICAL, true, false) == N::OUTPUT &&
              SO::NameOfAutomatic(M::SPLIT_HORIZONTAL, true, false) == N::OUTPUT &&
              SO::NameOfAutomatic(M::OFF, true, false) == N::OUTPUT &&
              SO::NameOfAutomatic(M::SPLIT_VERTICAL, false, false) == N::MOVIE_FRAME_PACKING_IF_TAKEN &&
              SO::NameOfAutomatic(M::SPLIT_VERTICAL, false, true) == N::MOVIE_FRAME_PACKING_IF_TAKEN;
    for (M m : {M::OFF, M::SPLIT_HORIZONTAL, M::MONO, M::INTERLACED, M::CHECKERBOARD, M::ANAGLYPH_RED_CYAN})
      ok = ok && SO::NameOfAutomatic(m, false, false) == N::MOVIE && SO::NameOfAutomatic(m, false, true) == N::MOVIE;
    check(ok, "NameOfAutomatic(): sent as frame packing in use where drawn so; if the display takes it, side by side "
              "only; otherwise as before");
  }
#endif

  // 4. the source of the tree
  const std::string sm = Read("xbmc/guilib/StereoscopicsManager.cpp");
  check(Has(sm, "  if (applyMode == currentMode)\n  {\n"
                "    m_drawnForFramePacking = KODI::GUILIB::STEREO_OUTPUT::DrawnForFramePacking(applyMode, wanted);\n"
                "    m_automaticInUse = mode == RenderStereoMode::AUTO;"),
        "SetStereoMode(): the mode in use asked again is named for what asks for it now");
  check(Has(sm, "    m_drawnForFramePacking =\n"
                "        KODI::GUILIB::STEREO_OUTPUT::KeptForFramePacking(m_drawnForFramePacking, m_settingFromHere);\n"
                "    // (Hades: ... and so is the mode that the automatic mode set)\n"
                "    if (!m_settingFromHere)\n      m_automaticInUse = false;\n"
                "    RenderStereoMode mode = GetStereoMode();"),
        "OnSettingChanged(): KeptForFramePacking() before the mode is applied");
  check(!Has(sm, "    ApplyStereoMode(mode);\n    // Hades: said once"),
        "OnSettingChanged(): no longer forgotten after the notification");
  check(Has(sm, "KODI::GUILIB::STEREO_OUTPUT::EntryOfModeInUse(mode, m_drawnForFramePacking, m_automaticInUse);") &&
            Has(sm, "      if (entryInUse == selectableMode &&\n") &&
            Has(sm, "        label += \" (\" + LabelOfAutomatic(GetStereoModeOfPlayingVideo(), true, mode) +\n") &&
            Has(sm, "                 \")\";\n"
                    "        pDlgSelect->SetSelected(pDlgSelect->Add(label));") &&
            Has(sm, "    mode = entryInUse == RenderStereoMode::AUTO ? RenderStereoMode::AUTO : GetStereoMode();"),
        "GetStereoModeByUserChoice(): the entry of the mode in use, named, kept when closed");
  check(Has(sm, "        if (KODI::GUILIB::STEREO_OUTPUT::NameOfAutomatic(movie, false, false) ==\n"
                "            KODI::GUILIB::STEREO_OUTPUT::AutomaticName::MOVIE_FRAME_PACKING_IF_TAKEN)\n"
                "          label += \" (\" + LabelOfAutomatic(movie, false, mode) + \")\";\n"
                "        pDlgSelect->Add(label);"),
        "GetStereoModeByUserChoice(): Same as movie not in use, for a side-by-side video, says it may be frame packing");
  check(Has(sm, "    case AutomaticName::SENT_AS_FRAME_PACKING:\n      return CGUIUtils::GetHadesString(63846, 55846);\n"
                "    case AutomaticName::OUTPUT:\n      return LabelOfOutput(mode);\n"
                "    case AutomaticName::MOVIE_FRAME_PACKING_IF_TAKEN:\n"
                "      return GetLabelForStereoMode(movie) + \"; \" + CGUIUtils::GetHadesString(63847, 55847);\n"),
        "LabelOfAutomatic(): the names of NameOfAutomatic()");
  check(Has(sm, "        preferredLabel += \"; \" + CGUIUtils::GetHadesString(63847, 55847);\n") &&
            Has(sm, "          + \" (\" + preferredLabel + \")\");") &&
            Has(sm, "            LabelOfAutomatic(playing, false, mode) + \")\");"),
        "OnStreamChange(): the choice when a 3D video starts names the automatic mode so");
  const std::string po = Read("addons/resource.language.en_gb/resources/strings.po");
  check(Has(po, "msgctxt \"#63846\"\nmsgid \"sent to the display as frame packing\"\n") &&
            Has(po, "msgctxt \"#63847\"\nmsgid \"sent as frame packing if the display takes it\"\n"),
        "the English strings 63846 and 63847");
  // the row "Change mode" of the 3D settings of Estuary: the layout of the video by name, not as Kodi stores it
  const std::string inc = Read("addons/skin.estuary/xml/Includes_SettingsDialog.xml");
  const std::string var = Read("addons/skin.estuary/xml/Variables.xml");
  check(Has(inc, "<label2>[B]$VAR[HadesVideoStereoModeVar][/B]</label2>") &&
            !Has(inc, "$INFO[VideoPlayer.StereoscopicMode]"),
        "Estuary: the row Change mode names the layout of the video (HadesVideoStereoModeVar)");
  check(Has(var, "<variable name=\"HadesVideoStereoModeVar\">") &&
            Has(var, "String.IsEqual(VideoPlayer.StereoscopicMode,left_right) | "
                     "String.IsEqual(VideoPlayer.StereoscopicMode,right_left)\">$LOCALIZE[36504]</value>") &&
            Has(var, "String.IsEqual(VideoPlayer.StereoscopicMode,top_bottom) | "
                     "String.IsEqual(VideoPlayer.StereoscopicMode,bottom_top)\">$LOCALIZE[36503]</value>") &&
            Has(var, "String.IsEqual(VideoPlayer.StereoscopicMode,mono)\">$LOCALIZE[36509]</value>") &&
            Has(var, "\t\t<value>$INFO[VideoPlayer.StereoscopicMode]</value>\n\t</variable>"),
        "Estuary: HadesVideoStereoModeVar, Kodi's names of side by side, over/under and 2D; any other as stored");
  check(Has(sm, "std::string CStereoscopicsManager::GetLabelOfModeInUse() const\n{\n"
                "  return LabelOfOutput(GetStereoMode());"),
        "GetLabelOfModeInUse(): LabelOfOutput() of the mode in use");
  const std::string smh = Read("xbmc/guilib/StereoscopicsManager.h");
  check(Has(smh, "std::atomic<bool> m_drawnForFramePacking{false};") &&
            Has(smh, "std::atomic<bool> m_wholeEyesShown{false};"),
        "the flags read by JSON-RPC's threads are atomic");
  const std::string rpc = Read("xbmc/interfaces/json-rpc/GUIOperations.cpp");
  check(Has(rpc, "    result[\"label\"] = stereoscopicsManager.GetLabelOfModeInUse();"),
        "JSON-RPC: the label of the mode in use");
  const std::string ds = Read("xbmc/settings/DisplaySettings.cpp");
  check(Has(ds, "        list.emplace_back(mode == inUse ? stereoscopicsManager.GetLabelOfModeInUse()\n"),
        "the setting's list: the label of the option in use");
  // the detection of a video's layout is not touched: the demuxer's stereo_mode (Matroska StereoMode), the file name,
  // the two views of MVC and MV-HEVC
  check(Has(Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp"),
            "hint.stereo_mode = stereoscopicsManager.DetectStereoModeByString(m_item.GetDynPath());"),
        "the file name is read where the container says nothing, as before");

  std::printf("%s (%d failed)\n", failures ? "STEREO-LABEL FAILED" : "STEREO-LABEL PASSED", failures);
  return failures ? 1 : 0;
}
