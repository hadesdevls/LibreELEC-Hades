# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise the display code of a patched Kodi tree, including the negative controls."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import resource
import signal
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent

# Each named test must actually reach every group of checks.
GROUPS = {"sdr_menu": 6, "converter_trial": 4, "converter_flow": 23,
          "processing": 5, "processing_cache": 1, "display_dolby": 5}
# Verify why a change fails. A compiler or sanitizer failure is never a successful control.
MUTATIONS = [
    ("SDR white", "processing_cache", "cache_write.inc",
     "to_sdr ? m->peak", "to_sdr ? 203.0f", "p->sdr_white == white"),
    ("SDR bright gamma", "processing_cache", "cache_write.inc",
     "m->gamma22 ? 2.2f", "m->gamma22 ? 2.4f", "p->sdr_gamma == gamma"),
    ("SDR custom gamma", "processing_cache", "cache_write.inc",
     "m->gamma != 0.0f ? m->gamma", "m->gamma != 0.0f ? 2.4f", "p->sdr_gamma == gamma"),
    ("SDR target", "processing_cache", "cache_write.inc",
     "m->enabled && m->target == DVBRIDGE_HDR10_TARGET_SDR", "m->enabled", "p->mapped && p->hdr && !p->sdr_white"),
    ("SDR partial", "processing", "processing_method.inc",
     "&& picture->sdr_gamma > 0.0f", "", 'label("hades.video.sdrwhite")==white'),
    ("SDR profile", "processing", "processing_types.inc",
     "? DVBRIDGE_HDR10_CURVE_ST2094_10", "? DVBRIDGE_HDR10_CURVE_BT2390", 'w.window.fields.at("hades.video.tonemap")==curve'),
    ("SDR close", "processing", "processing_call.inc",
     "if (publishing.values)", "if (true)", 'label("hades.video.sdrwhite")==white'),
    ("unrecognized interface", "display_dolby", "DVDisplaySignal.h",
     'return "unread";', 'return "lowlatency";', 'player.at("hades.dv.display") == state'),
    ("system declaration", "display_dolby", "dolby_declared.inc",
     'dv.ModeUnknown()', 'false', 'declared.at("hades.tv.dv") == tv'),
    ("override settings", "display_dolby", "dolby_player.inc",
     'reason == "display" || reason == "legacy"', 'true', 'Player(display, "settings").at("hades.dv.reason") == "settings"'),
    ("cache selection", "processing_cache", "cache_write.inc",
     "if (kept < 0)", "if (kept < 5)", "dvbridge_render_picture_info(&r)==p"),
    ("drawn at once in the place of a view", "processing_cache", "cache_write.inc",
     "*(direct ? &r->direct_info : &r->picture_info[into])", "r->picture_info[into]", "p->upscaler==5"),
    ("drawn at once and still a view", "processing_cache", "cache_write.inc",
     "r->direct_drawn = direct != NULL;", "r->direct_drawn = direct || r->direct_drawn;", "p==&r.picture_info[1]"),
    ("unused scaler", "processing", "processing_method.inc",
     "if (!small)", "if (true)", "expected 64569 /"),
    ("absent reader", "processing", "picture_call.inc",
     "if (checking && publishing.values)", "if (publishing.values)", "details().empty()"),
    ("picture reset", "processing", "picture_epoch.inc",
     "m_readerPicture.clear();", "", "details()==automatic"),
    ("picture summary", "processing", "picture_publish.inc",
     "(!summary || publishing.values)", "true", "details(false,true)==automatic"),
    ("picture release", "processing", "picture_publish.inc",
     "(!summary || publishing.values)", "!readerPicture.empty()", "details().empty()"),
    ("picture transport", "processing", "processing_method.inc",
     "processing.transport = detail.transport == 3 ? 2 : 1;", "processing.transport = 1;",
     "details()==lowLatency"),
    ("profile source", "processing", "picture_call.inc",
     "modeHz, decision.get()", "modeHz, nullptr", "details()==automatic"),
    ("scene curve", "processing", "processing_method.inc",
     "dynamic = picture->hdr10plus;", "dynamic = false;", "expected 64568 / 64577"),
    ("changed display", "converter_trial", "DVConverter.h",
     "display == edid;", "display.size() == edid.size();", '!link.Matches(115, 9, 12, "chip-A", "display-B")'),
    ("playback time", "converter_flow", "converter_methods.inc",
     "Clock::now() - asked;", "Clock::now() - asked + start + 1s;", "state.writes==int(expected>=0)"),
    ("replaced question", "converter_flow", "converter_methods.inc",
     "lastText == texts.question;", "!lastText.empty();", "state.writes==int(expected>=0)"),
    ("1080p before the answer", "converter_flow", "converter_methods.inc",
     "  settings->SetBool(tried.id, false);\n\n", "\n", "!raster || !state.on"),
    ("1080p for any display", "converter_flow", "converter_methods.inc",
     "on && !DVTrialKept(way)", "false", "win.DVRasters()"),
    ("1080p of the display before", "converter_flow", "converter_methods.inc",
     "  // (the answers of the trials are of the display)\n  m_dvRaster1080On = -1;\n", "", "win.DVRasters()"),
    ("1080p in every signal", "converter_flow", "converter_methods.inc",
     "TriedSettingOn(DV_TRIAL::Way::RASTER_1080) &&\n      NativeDVSignal() == DV_DISPLAY::Signal::STANDARD",
     "TriedSettingOn(DV_TRIAL::Way::RASTER_1080)", "win.DVRasters()"),
    ("1080p read with each frame", "converter_flow", "converter_methods.inc",
     "      latched = on;\n", "      latched = -1;\n", "state.settingReads==3"),
    ("1080p file read while off", "converter_flow", "converter_methods.inc",
     "on && !DVTrialKept(way)", "!DVTrialKept(way) || !on",
     "state.fileReads==0"),
    ("1080p after any end", "converter_flow", "converter_methods.inc",
     "end == DV_TRIAL::End::YES && KeepDVTrial(", "KeepDVTrial(", "state.on[RASTER]==expected"),
    ("trial within the change", "converter_flow", "converter_methods.inc",
     "  messenger->PostMsg(TMSG_CALLBACK, -1, -1, &call->message);\n",
     "  call->message.callback(call);\n", "state.callback && !state.starts"),
    ("Yes that starts a trial", "converter_flow", "converter_methods.inc",
     "|| m_dvTrialAnswered)", ")", "!state.callback"),
    ("HDR10+ of the display before", "converter_flow", "converter_methods.inc",
     "  m_dvProfile20On = -1;\n  m_hdr10PlusDpOn = -1;\n  m_dvDisplayOn = -1;\n}",
     "  m_dvProfile20On = -1;\n  m_dvDisplayOn = -1;\n}", "win.HDR10PlusSends(port)"),
    ("HDR10+ over DisplayPort by itself", "converter_flow", "converter_methods.inc",
     "!HDR10PlusOnRequest(connector) || ", "true || ", "win.HDR10PlusSends(win.m_DRM->port)==plus"),
    ("HDR10+ on request everywhere", "converter_flow", "converter_methods.inc",
     "!HDR10PlusOnRequest(connector) || ", "", "win.HDR10PlusSends(port)"),
    ("HDR10+ on request over HDMI", "converter_flow", "HDR10PlusOutput.h",
     '!connectorType.starts_with("HDMI")', "!connectorType.empty()", "state.on[PLUS]==expected"),
    ("HDR10+ on request on every driver", "converter_flow", "HDR10PlusOutput.h",
     '(driver == "i915" || driver == "xe")', "!driver.empty()", "state.on[PLUS]==expected"),
    ("HDR10+ tried in Dolby Vision", "converter_flow", "converter_methods.inc",
     "DV_TRIAL::IsNative(way)        ? DV_TRIAL_PATTERN\n                                          : HDR10PLUS_TRIAL_PATTERN;",
     "DV_TRIAL_PATTERN;", "item->path==TrialPattern()"),
    ("HDR10+ taken as out", "converter_flow", "converter_plus.inc",
     "HDR10PlusSent().has_value()", "true", "state.on[PLUS]==expected"),
    ("HDR10+ kept once turned off", "converter_flow", "converter_methods.inc",
     "      m_hdr10PlusDpOn = 0;\n", "      m_hdr10PlusDpOn = 1;\n", "!win.HDR10PlusSends(port) && state.answers.empty()"),
    ("HDR10+ tried with any display", "converter_flow", "converter_methods.inc",
     "way == DV_TRIAL::Way::HDR10PLUS_DP && !SupportsHdr10PlusDpChoice()", "false", "state.on[PLUS]==expected"),
    ("3D films tried with the usual pattern", "converter_flow", "converter_methods.inc",
     "way == DV_TRIAL::Way::PROFILE_20 ? DV_PROFILE20_TRIAL_PATTERN", "false ? DV_PROFILE20_TRIAL_PATTERN",
     "item->path==TrialPattern()"),
    ("3D films of the display before", "converter_flow", "converter_methods.inc",
     "  // (the answers of the trials are of the display)\n  m_dvRaster1080On = -1;\n  m_dvProfile20On = -1;\n",
     "  // (the answers of the trials are of the display)\n  m_dvRaster1080On = -1;\n", "win.SendsDVProfile20()==yes"),
    ("3D films by the setting of another trial", "converter_flow", "converter_methods.inc",
     "way == DV_TRIAL::Way::PROFILE_20 ? m_dvProfile20On", "false ? m_dvProfile20On", "state.settingReads==3 && state.fileReads==0"),
    ("3D films tried where nothing goes out", "converter_flow", "converter_methods.inc",
     "(DVTurnedOff() || (!m_dvDisabled && !SupportsNativeDVOutput(true)))", "DVTurnedOff()", "state.on[FILM]==expected"),
    ("3D films not tried again", "converter_flow", "converter_methods.inc",
     "(!m_dvDisabled && !SupportsNativeDVOutput(true))", "!SupportsNativeDVOutput(true)", "state.on[FILM]==expected"),
    ("unknown display of the display before", "converter_flow", "converter_methods.inc",
     "  m_hdr10PlusDpOn = -1;\n  m_dvDisplayOn = -1;\n}", "  m_hdr10PlusDpOn = -1;\n}",
     "info->DolbyVisionTried()==yes"),
    ("unknown display by itself", "converter_flow", "converter_methods.inc",
     "|| !TriedSettingOn(DV_TRIAL::Way::DISPLAY))", ")", "info->DolbyVisionTried()==yes"),
    ("setting read for every display", "converter_flow", "converter_methods.inc",
     "if (!info || !info->DolbyVisionUnknownVersion() || !TriedSettingOn(DV_TRIAL::Way::DISPLAY))",
     "if (!info || !TriedSettingOn(DV_TRIAL::Way::DISPLAY) || !info->DolbyVisionUnknownVersion())",
     "state.settingReads==0 && state.fileReads==0"),
    ("a copy for each question", "converter_flow", "converter_methods.inc",
     "    m_dvTriedOf = info;\n", "", "win.DVDisplayInfo()==first"),
    ("the copy of another display", "converter_flow", "converter_methods.inc",
     "if (m_dvTriedOf != info)", "if (!m_dvTried)", "info->Edid()==raw->Edid()"),
    ("unknown display tried with any display", "converter_flow", "converter_methods.inc",
     "(DVTurnedOff() || !SupportsDVTryDisplayChoice())", "DVTurnedOff()", "win.DVDisplayInfo()->DolbyVisionTried()==display"),
    ("unknown display without the RGB range", "converter_flow", "converter_methods.inc",
     " &&\n         m_dvInfo->SupportsRGBQuantizationSelection();", ";", "state.on[TRY]==expected"),
    ("unknown display kept while nothing plays", "converter_flow", "converter_methods.inc",
     "way == DV_TRIAL::Way::DISPLAY && !(player && player->IsPlaying())", "way == DV_TRIAL::Way::DISPLAY && !player",
     "win.DVDisplayInfo()==win.m_dvInfo && !state.callback"),
    ("unknown display let go under a video", "converter_flow", "converter_methods.inc",
     "way == DV_TRIAL::Way::DISPLAY && !(player && player->IsPlaying())", "way == DV_TRIAL::Way::DISPLAY && (player || true)",
     "win.DVDisplayInfo()->DolbyVisionTried()"),
    ("report of any trial", "converter_flow", "converter_methods.inc",
     "if (kept && way == DV_TRIAL::Way::DISPLAY)", "if (way == DV_TRIAL::Way::DISPLAY)", "state.offered==int(expected)"),
    ("report after Esc", "converter_flow", "converter_methods.inc",
     "0) ||\n      closed)", "0))", "state.saved.empty() && !state.shown && state.notices==1"),
    ("report with the whole EDID", "converter_flow", "converter_methods.inc",
     "info->EdidShape()", "std::string(info->Edid().begin(), info->Edid().end())", "not known"),
    ("block taken for a known one", "display_dolby", "DVDisplaySignal.h",
     """  if (info->GetDolbyVideoBlock().ModeUnknown())
    return "unread";
  if (info->SupportsStandardDolbyVision())
    return "standard";
""", """  if (info->SupportsStandardDolbyVision())
    return "standard";
  if (info->GetDolbyVideoBlock().ModeUnknown())
    return "unread";
""", "DV::DisplayState(before.get())"),
    ("trial left allowed", "converter_flow", "converter_methods.inc",
     "  m_dvTrial = DV_TRIAL::Way::NONE;\n", "", "win.m_dvTrial==DV_TRIAL::Way::NONE"),
    ("link after the answer", "converter_flow", "converter_methods.inc",
     "player->IsPlayingVideo() && sameLink() &&\n                     m_dvTrialNative;",
     "player->IsPlayingVideo() &&\n                     m_dvTrialNative;", "state.writes==int(expected>=0)"),
    ("unknown gamut", "sdr_menu", "menu_methods.inc",
     "facts.test = false;", "facts.test = true;", "m_sdrMenus==active"),
    ("timeout", "sdr_menu", "menu_methods.inc",
     "Answered(accepted,", "Answered(accepted || dialog->IsAutoClosed(),", "m_sdrMenus==active"),
]


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(kodi, ffmpeg, work):
    xbmc = kodi / "xbmc"
    drm = xbmc / "windowing/gbm/drm"
    require((ffmpeg / "libavutil/pixfmt.h").is_file(), "FFmpeg headers missing")
    setting = "videoscreen.hadessdrmenus"
    settings = ET.parse(kodi / "system/settings/settings.xml").findall(f".//setting[@id='{setting}']")
    require(len(settings) == 1 and settings[0].findtext("default") == "false"
            and settings[0].findtext("level") == "3", "SDR menu mode must be off and expert")
    require((xbmc / "settings/DisplaySettings.cpp").read_text().count('"' + setting + '"') == 1,
            "SDR menu mode missing from reset")
    subprocess.run([sys.executable, "-I", "-B", HERE / "display_fixture.py", kodi, work], check=True)

    def test(case):
        name, unit, include, old, new, error = case
        with tempfile.TemporaryDirectory(dir=work) as temp:
            out = Path(temp)
            if include:
                base = drm if include == "DVConverter.h" else work
                original = (base / include).read_text()
                require(original.count(old) == 1, "stale mutation: " + name)
                (out / include).write_text(original.replace(old, new))
            c = unit == "processing_cache"
            source = HERE / (unit + ("_test.c" if c else "_test.cpp"))
            args = ["gcc", "-std=c11"] if c else ["g++", "-std=c++20"]
            args += ["-Wall", "-Wextra", "-Werror", "-O1", "-fsanitize=address,undefined",
                     "-fno-sanitize-recover=all", "-I", out, "-I", work, "-I", xbmc, "-I", drm,
                     "-idirafter", ffmpeg, source, "-o", out / "run"]
            subprocess.run(args, check=True, timeout=180)
            result = subprocess.run([out / "run"], capture_output=True, text=True, cwd=out, timeout=30)
            if include:
                require(result.returncode == -signal.SIGABRT and error in result.stderr
                        and not any(s in result.stderr for s in ("AddressSanitizer", "runtime error:",
                                                                "DEADLYSIGNAL")), name + ": " + result.stderr)
                return "rejected " + name + " (" + error + ")"
            lines = result.stdout.splitlines()
            require(result.returncode == 0 and not result.stderr and len(lines) == GROUPS[unit]
                    and all(line.startswith("ok: ") for line in lines), name + ": " + result.stderr + result.stdout)
            return result.stdout.strip()

    cases = [(unit, unit, "", "", "", "") for unit in GROUPS] + MUTATIONS
    with ThreadPoolExecutor(max_workers=min(6, len(os.sched_getaffinity(0)))) as pool:
        for report in pool.map(test, cases):
            print(report, flush=True)
    print("DISPLAY PASSED")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit("usage: display_test.py KODI_TREE FFMPEG_INCLUDE WORK_DIR")
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    with tempfile.TemporaryDirectory(dir=Path(sys.argv[3]).resolve()) as folder:
        run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(folder))
