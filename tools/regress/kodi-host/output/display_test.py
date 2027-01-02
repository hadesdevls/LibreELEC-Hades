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
GROUPS = {"sdr_menu": 6, "converter_trial": 4, "converter_flow": 36,
          "processing": 5, "processing_cache": 1, "display_dolby": 9}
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
    ("PQ white taken as nits", "display_dolby", "dolby_declared.inc",
     "KODI::UTILS::PqLevelToNits(dv.targetMaxPq)", "dv.targetMaxPq", 'second.at("hades.tv.dvpeak") == "897"'),
    ("PQ black taken as nits", "display_dolby", "dolby_declared.inc",
     "KODI::UTILS::PqLevelToNits(dv.targetMinPq)", "dv.targetMinPq", 'second.at("hades.tv.dvblack") == "0.0083"'),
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
    ("window over the tunnel", "processing", "processing_method.inc",
     "m_outputHandover.HeldHdr10Tunnel() && !m_tunnelWindow;", "m_outputHandover.HeldHdr10Tunnel();", "expected 64568 / 64576"),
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
    ("HDR10+ of the stream", "processing", "picture_plus.inc",
     "stream.hdr10Plus || ", "", "details()==\"1|hdr10plus:"),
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
     "asked ? DVTrialKept(way) : DV_TRIAL::Way::NONE", "asked ? way : DV_TRIAL::Way::NONE", "win.DVRasters()"),
    ("1080p of the display before", "converter_flow", "converter_methods.inc",
     "  // (the answers of the trials are of the display)\n  m_dvRaster1080On = -1;\n", "", "win.DVRasters()"),
    ("1080p in every signal", "converter_flow", "converter_methods.inc",
     "TriedSettingOn(DV_TRIAL::Way::RASTER_1080) &&\n      NativeDVSignal() == DV_DISPLAY::Signal::STANDARD",
     "TriedSettingOn(DV_TRIAL::Way::RASTER_1080)", "win.DVRasters()"),
    ("1080p read with each frame", "converter_flow", "converter_methods.inc",
     "      latched = on;\n", "      latched = -1;\n", "state.settingReads==3"),
    ("1080p file read while off", "converter_flow", "converter_methods.inc",
     "asked ? DVTrialKept(way) : DV_TRIAL::Way::NONE;",
     "DVTrialKept(way);\n    if (!asked)\n      return DV_TRIAL::Way::NONE;",
     "state.fileReads==0"),
    ("1080p after any end", "converter_flow", "converter_methods.inc",
     "end == DV_TRIAL::End::YES && KeepDVTrial(", "KeepDVTrial(", "state.on[RASTER]==expected"),
    ("trial within the change", "converter_flow", "converter_methods.inc",
     "  messenger->PostMsg(TMSG_CALLBACK, -1, -1, &call->message);\n",
     "  call->message.callback(call);\n", "state.callback && !state.starts"),
    ("Yes that starts a trial", "converter_flow", "converter_methods.inc",
     "|| m_dvTrialAnswered)", ")", "!state.callback"),
    ("HDR10+ of the display before", "converter_flow", "converter_methods.inc",
     "  m_dvProfile20On = -1;\n  m_hdr10PlusDpOn = -1;\n  m_dvDisplayOn = -1;\n  m_dvStandardOn = -1;\n  m_dvStandardAside",
     "  m_dvProfile20On = -1;\n  m_dvDisplayOn = -1;\n  m_dvStandardOn = -1;\n  m_dvStandardAside", "win.HDR10PlusSends(port)"),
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
     "      m_hdr10PlusDpOn = 0;\n", "      m_hdr10PlusDpOn = static_cast<int>(tried->way);\n", "!win.HDR10PlusSends(port) && state.answers.empty()"),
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
     "  m_hdr10PlusDpOn = -1;\n  m_dvDisplayOn = -1;\n  m_dvStandardOn = -1;\n  m_dvStandardAside",
     "  m_hdr10PlusDpOn = -1;\n  m_dvStandardOn = -1;\n  m_dvStandardAside",
     "info->DolbyVisionTried()==yes"),
    ("unknown display by itself", "converter_flow", "converter_methods.inc",
     "  if (way == DV_TRIAL::Way::NONE)\n    return info;\n", "", "info->DolbyVisionTried()==yes"),
    ("setting read for every display", "converter_flow", "converter_methods.inc",
     "if (!unknown && !lowLatencyOnly)\n    return info;",
     "if (!info || TriedWay(DV_TRIAL::Way::DISPLAY) == DV_TRIAL::Way::NONE || (!unknown && !lowLatencyOnly))\n"
     "    return info;",
     "state.settingReads==0 && state.fileReads==0"),
    ("a copy for each question", "converter_flow", "converter_methods.inc",
     "    m_dvTriedOf = info;\n", "", "win.DVDisplayInfo()==first"),
    ("the copy of another display", "converter_flow", "converter_methods.inc",
     "if (m_dvTriedOf != info || m_dvTriedWay != way)", "if (!m_dvTried || m_dvTriedWay != way)", "info->Edid()==raw->Edid()"),
    ("the copy of the other form", "converter_flow", "converter_methods.inc",
     "if (m_dvTriedOf != info || m_dvTriedWay != way)", "if (m_dvTriedOf != info)",
     "info->LowLatencyDolbyVisionTried()==(way==Way::DISPLAY_LL)"),
    ("Low-Latency tried as Standard", "converter_flow", "converter_methods.inc",
     "TakeDolbyVisionAsTried(way == DV_TRIAL::Way::DISPLAY_LL)", "TakeDolbyVisionAsTried()",
     'sent(A)==(kept?kept:"") && sent(B)==(kept?"displayll":"")'),
    ("both forms at once", "converter_flow", "DVTrial.h",
     """  if (IsDisplay(way))
  {
    std::erase(kept, EntryOf(Way::DISPLAY, display));
""", """  if (IsDisplay(way))
  {
""", 'kept.size()==1 && DV_TRIAL::KeptOf(kept,W::DISPLAY,A)==is'),
    ("Low-Latency left by the setting", "converter_flow", "DVTrial.h",
     "    std::erase(kept, EntryOf(Way::DISPLAY_LL, display));\n", "", "state.answers.empty()"),
    ("Low-Latency tried first", "converter_flow", "DVTrial.h",
     """  if (standard)
    ways.push_back(Way::DISPLAY);
  if (lowLatency)
    ways.push_back(Way::DISPLAY_LL);
""", """  if (lowLatency)
    ways.push_back(Way::DISPLAY_LL);
  if (standard)
    ways.push_back(Way::DISPLAY);
""", 'state.answers==(kept?before+kept'),
    ("no second form after a No", "converter_flow", "DVTrial.h",
     "return end == End::NO || end == End::NO_NATIVE ||", "return end == End::NO_NATIVE ||", "state.on[TRY]==(kept!=nullptr)"),
    ("no second form where the first did not go out", "converter_flow", "DVTrial.h",
     "return end == End::NO || end == End::NO_NATIVE ||", "return end == End::NO ||", "state.on[TRY]==(kept!=nullptr)"),
    ("no second form where the display left the link", "converter_flow", "DVTrial.h",
     "(end == End::INTERRUPTED && sameDisplay && !playing)", "(end == End::NO && sameDisplay && !playing)",
     "state.on[TRY]==(kept!=nullptr)"),
    ("a second form to another display", "converter_flow", "DVTrial.h",
     "(end == End::INTERRUPTED && sameDisplay && !playing)", "(end == End::INTERRUPTED && (sameDisplay || true) && !playing)", "state.said==said"),
    ("a second form over another video", "converter_flow", "DVTrial.h",
     "(end == End::INTERRUPTED && sameDisplay && !playing)", "(end == End::INTERRUPTED && sameDisplay && (playing || true))", "state.said==said"),
    ("a second form after a Yes", "converter_flow", "DVTrial.h",
     "return end == End::NO || end == End::NO_NATIVE ||", "return end != End::LEFT ||", "state.said==said"),
    ("a second form after Esc", "converter_flow", "DVTrial.h",
     "return end == End::NO || end == End::NO_NATIVE ||", "return end != End::YES ||", "state.on[TRY]==(kept!=nullptr)"),
    ("a display that comes back while the text is read", "converter_flow", "converter_methods.inc",
     "    if (DV_TRIAL::IsDisplay(way))\n    {", "    if (false)\n    {", "state.on[TRY]==(kept!=nullptr)"),
    ("the answer of a form for the first one", "converter_flow", "converter_methods.inc",
     "    way = form;\n", "", 'state.answers==(kept?before+kept'),
    ("a trial that waits for a failure before", "converter_flow", "converter_methods.inc",
     "      m_dvRetryWait = 0;\n", "", "!win.m_dvRetryWait && !win.m_dvRetryBackoff"),
    ("Low-Latency tried where the output has none", "converter_flow", "converter_methods.inc",
     "SupportsRGBQuantizationSelection(), m_dvTryDisplayLl)", "SupportsRGBQuantizationSelection(), true)", "state.stops==1 && state.notices==1"),
    ("report of Low-Latency as Standard", "converter_flow", "converter_methods.inc",
     "info->LowLatencyDolbyVisionTried(),", "false,", 'state.saved.find("Sent: Dolby Vision Low-Latency at 3840x2160'),
    ("unknown display tried with any display", "converter_flow", "converter_methods.inc",
     "(DVTurnedOff() || !SupportsDVTryDisplayChoice())", "DVTurnedOff()", "!state.starts && state.unavailable==1"),
    ("unknown display without the RGB range", "converter_flow", "converter_methods.inc",
     "DisplayWays(m_dvInfo->SupportsRGBQuantizationSelection(),", "DisplayWays(true,", "state.on[TRY]==expected"),
    ("unknown display kept while nothing plays", "converter_flow", "converter_methods.inc",
     "tried->way == DV_TRIAL::Way::DISPLAY && !(player && player->IsPlaying())", "tried->way == DV_TRIAL::Way::DISPLAY && !player",
     "win.DVDisplayInfo()==win.m_dvInfo"),
    ("unknown display let go under a video", "converter_flow", "converter_methods.inc",
     "tried->way == DV_TRIAL::Way::DISPLAY && !(player && player->IsPlaying())",
     "tried->way == DV_TRIAL::Way::DISPLAY && (player || true)",
     "win.DVDisplayInfo()->DolbyVisionTried()"),
    ("report of any trial", "converter_flow", "converter_methods.inc",
     "if (kept && DV_TRIAL::IsDisplay(way))", "if (DV_TRIAL::IsDisplay(way))", "state.offered==int(expected)"),
    ("report after Esc", "converter_flow", "converter_methods.inc",
     "0) ||\n      closed)", "0))", "state.saved.empty() && !state.shown && state.notices==1"),
    ("report with the whole EDID", "converter_flow", "converter_methods.inc",
     "info->EdidShape()", "std::string(info->Edid().begin(), info->Edid().end())", "not known"),
    ("block taken for a known one", "display_dolby", "DVDisplaySignal.h",
     "if (info->GetDolbyVideoBlock().ModeUnknown())",
     "if (info->GetDolbyVideoBlock().ModeUnknown() && !info->SupportsStandardDolbyVision())",
     "DV::DisplayState(before.get())"),
    ("Low-Latency that asks its other setting", "display_dolby", "DVDisplaySignal.h",
     "if (info && info->LowLatencyDolbyVisionTried())", "if (info && info->LowLatencyDolbyVisionTried() && lowLatencyOn())",
     "signal == S::LOW_LATENCY"),
    ("target of a trial told as declared", "display_dolby", "dolby_declared.inc",
     "peak > 0.0 && !dv.tried", "peak > 0.0", "Declared(before.get()) == Declared(after.get())"),
    ("trial left allowed", "converter_flow", "converter_methods.inc",
     "  m_dvTrial = DV_TRIAL::Way::NONE;\n", "", "win.m_dvTrial==DV_TRIAL::Way::NONE"),
    ("link after the answer", "converter_flow", "converter_methods.inc",
     "player->IsPlayingVideo() && sameLink() &&\n                     m_dvTrialNative;",
     "player->IsPlayingVideo() &&\n                     m_dvTrialNative;", "state.writes==int(expected>=0)"),
    # Low-Latency through a display converter
    ("the answer for the other form", "converter_flow", "converter_methods.inc",
     "lowLatency ? DV_CONVERTER::Form::LOW_LATENCY", "false ? DV_CONVERTER::Form::LOW_LATENCY", "v.size()==1u+state.lowLatencySent"),
    ("the form of the setting, not of what went out", "converter_flow", "converter_methods.inc",
     "lowLatency = m_dvTrialLowLatency;", "lowLatency = lowLatencyOn;", "v.size()==1u+state.lowLatencySent"),
    ("a trial of Low-Latency while it is off", "converter_flow", "converter_methods.inc",
     "info->SupportsLowLatencyDolbyVisionOnly(), lowLatencyOn,", "info->SupportsLowLatencyDolbyVisionOnly(), lowLatencyOn || true,",
     "state.writes==expected"),
    ("Low-Latency off told as no Dolby Vision", "converter_flow", "converter_methods.inc",
     'refused == "lloff" ? ', 'refused == "" ? ', 'state.toast=="66290"'),
    # "Try standard Dolby Vision on this TV"
    ("60 Hz without its own Yes", "converter_flow", "converter_methods.inc",
     "TakeStandardDolbyVisionAsTried(way == DV_TRIAL::Way::STANDARD_60)", "TakeStandardDolbyVisionAsTried(true)",
     "DV_DISPLAY::Takes2160p60(*info,DV_DISPLAY::Signal::STANDARD)==(way==Way::STANDARD_60)"),
    ("60 Hz tried after a No", "converter_flow", "DVTrial.h",
     "return end == End::YES && sameDisplay;", "return end >= End::NO && sameDisplay;", "state.said==said"),
    ("60 Hz never tried", "converter_flow", "DVTrial.h",
     "return end == End::YES && sameDisplay;", "return end == End::NO && sameDisplay;", "state.answers==(kept?before+kept"),
    ("60 Hz first", "converter_flow", "DVTrial.h",
     """  if (upTo30)
    ways.push_back(Way::STANDARD);
  if (above30)
    ways.push_back(Way::STANDARD_60);
""", """  if (above30)
    ways.push_back(Way::STANDARD_60);
  if (upTo30)
    ways.push_back(Way::STANDARD);
""", "state.answers==(kept?before+kept"),
    ("the first Yes lost with the second question", "converter_flow", "converter_methods.inc",
     "  if (seen != DV_TRIAL::Way::NONE)\n  {", "  if (false)\n  {", "state.on[STD]==on"),
    ("the first Yes for another display", "converter_flow", "converter_methods.inc",
     "end = DVTrialOutputNow().link.display == output.link.display ? DV_TRIAL::End::YES", "end = true ? DV_TRIAL::End::YES",
     "state.on[STD]==on"),
    ("60 Hz told by a mode of 30 Hz", "converter_flow", "converter_methods.inc",
     "const bool native = m_dvTrialNative && rateTaken;", "const bool native = m_dvTrialNative;", "state.answers==(kept?before+kept"),
    ("60 Hz at the rate of the film", "converter_flow", "converter_methods.inc",
     "if (connector && m_dvTrial.load() == DV_TRIAL::Way::STANDARD_60)", "if (false && connector)", "state.answers==(kept?before+kept"),
    ("a second trial over the end of the first", "converter_flow", "converter_methods.inc",
     "Clock::now() - quiet < 2s", "Clock::now() - quiet < 0s", "state.questions==1 && state.stops==1"),
    ("a No that is not kept", "converter_flow", "converter_methods.inc",
     "if (rates && end == DV_TRIAL::End::NO)", "if (false)", "state.answers==(kept?before+kept"),
    ("a No taken as a way", "converter_flow", "DVTrial.h",
     ": setting == Way::STANDARD ? Way::STANDARD_60\n", ": setting == Way::STANDARD ? Way::STANDARD_NO\n",
     "info->StandardDolbyVisionTried()==(!way.empty() && !aside)"),
    ("the notice after a No", "converter_flow", "converter_methods.inc",
     "return !DV_TRIAL::IsKept(ReadDVTrialAnswers(), DV_TRIAL::Way::STANDARD_NO, m_dvConverterDisplay);", "return true;",
     "!win.DVStandardOffered()"),
    ("the notice where it cannot be tried", "converter_flow", "converter_methods.inc",
     "bool CWinSystemGbm::DVStandardOffered() const\n{\n  if (!SupportsDVTryStandardChoice())\n    return false;\n",
     "bool CWinSystemGbm::DVStandardOffered() const\n{\n", "!win.DVStandardOffered()"),
    ("two answers for one display", "converter_flow", "DVTrial.h",
     "    std::erase(kept, EntryOf(Way::STANDARD, display));\n    std::erase(kept, EntryOf(Way::STANDARD_60, display));\n",
     "    std::erase(kept, EntryOf(Way::STANDARD, display));\n", "state.answers.empty()"),
    ("a No left by the setting", "converter_flow", "DVTrial.h",
     "    std::erase(kept, EntryOf(Way::STANDARD_NO, display));\n", "",
     "DV_TRIAL::Answer(kept,W::STANDARD,A,false).empty()"),
    ("Standard on an output that cannot", "converter_flow", "converter_methods.inc",
     "return m_dvTryDisplayChoice && m_dvInfo && m_dvInfo->StandardDolbyVisionTriable();",
     "return m_dvInfo && m_dvInfo->StandardDolbyVisionTriable();", "info->StandardDolbyVisionTried()==standard"),
    ("Standard with no mode for it", "converter_flow", "converter_methods.inc",
     "(DVTurnedOff() || DVStandardWays().empty())", "(DVTurnedOff() || !SupportsDVTryStandardChoice())",
     "!state.starts && state.unavailable==1"),
    ("Standard without the RGB range", "converter_flow", "utils/DisplayInfo.h",
     "return SupportsLowLatencyDolbyVisionOnly() && m_dolbyVideo.qs;", "return SupportsLowLatencyDolbyVisionOnly();",
     "win.DVStandardWays().empty()"),
    ("Standard of the display before", "converter_flow", "converter_methods.inc",
     "  m_dvDisplayOn = -1;\n  m_dvStandardOn = -1;\n  m_dvStandardAside = false;\n}",
     "  m_dvDisplayOn = -1;\n  m_dvStandardAside = false;\n}", "win.DVDisplayInfo()->SupportsStandardDolbyVision2160p60()"),
    ("the rate of the display before", "converter_flow", "converter_methods.inc",
     "  m_dvStandardOn = -1;\n  m_dvStandardAside = false;\n}", "  m_dvStandardOn = -1;\n}",
     "win.DVDisplayInfo()->SupportsStandardDolbyVision2160p60()"),
    ("a video of 60 fps in the Standard mode", "converter_flow", "converter_methods.inc",
     "m_dvTryDisplayChoice && !m_dvStandardAside &&", "m_dvTryDisplayChoice &&",
     "info->StandardDolbyVisionTried()==(!way.empty() && !aside)"),
    ("Low-Latency while it is off", "converter_flow", "converter_methods.inc",
     "TriedWay(DV_TRIAL::Way::STANDARD) != DV_TRIAL::Way::STANDARD || !DVLowLatencyOn())",
     "TriedWay(DV_TRIAL::Way::STANDARD) != DV_TRIAL::Way::STANDARD)",
     "info->StandardDolbyVisionTried()==(!way.empty() && !aside)"),
    ("Low-Latency where 60 Hz was seen", "converter_flow", "converter_methods.inc",
     "TriedWay(DV_TRIAL::Way::STANDARD) != DV_TRIAL::Way::STANDARD || !DVLowLatencyOn())",
     "TriedWay(DV_TRIAL::Way::STANDARD) == DV_TRIAL::Way::NONE || !DVLowLatencyOn())",
     "info->StandardDolbyVisionTried()==(!way.empty() && !aside)"),
    ("a signal that changes under a video", "converter_flow", "converter_methods.inc",
     "if (fps <= 0.0f || m_dvVideoRateTold.exchange(true))", "if (fps <= 0.0f)", "win.DVDisplayInfo()==info"),
    ("the whitelist not asked", "converter_flow", "converter_methods.inc",
     "    if (!whitelist.empty())\n      keep(listed);\n", "", "state.said==said"),
    ("an interlaced mode of the whitelist", "converter_flow", "converter_methods.inc",
     "(info.dwFlags & D3DPRESENTFLAG_INTERLACED) != 0,", "false,", "state.said==said"),
    ("the menus under a video that opens", "converter_flow", "converter_methods.inc",
     "if (m_dvVideoRateTold || !player || !player->IsPlaying())", "if (player)", "win.DVDisplayInfo()->StandardDolbyVisionTried()"),
    ("one setting read for every display", "converter_flow", "converter_methods.inc",
     "if (DV_TRIAL::IsStandard(m_dvTrial) || !SupportsDVTryStandardChoice() ||\n      TriedWay(DV_TRIAL::Way::STANDARD) != DV_TRIAL::Way::STANDARD ||",
     "if (DV_TRIAL::IsStandard(m_dvTrial) || TriedWay(DV_TRIAL::Way::STANDARD) != DV_TRIAL::Way::STANDARD ||\n      !SupportsDVTryStandardChoice() ||",
     "state.settingReads==0 && state.fileReads==0"),
    ("a known display that says it takes both", "display_dolby", "dolby_declared.inc",
     ': dv.standardTried             ? "ll"\n', "", "Declared(before.get()) == Declared(after.get())"),
    ("the state of a display as sent", "display_dolby", "DVDisplaySignal.h",
     '  if (info->StandardDolbyVisionTried())\n    return "lowlatency";\n', "", "DV::DisplayState(before.get())"),
    ("60 Hz whatever was seen", "display_dolby", "utils/DisplayInfo.h",
     "m_dolbyVideo.at2160p60 && !m_dolbyVideo.standardUpTo30;", "m_dolbyVideo.at2160p60;",
     "DV::Takes2160p60(*after, signal) == at60"),
    ("Low-Latency held to 30 Hz with it", "display_dolby", "utils/DisplayInfo.h",
     "    m_dolbyVideo.standardUpTo30 = !at60;\n", "    m_dolbyVideo.standardUpTo30 = !at60;\n    m_dolbyVideo.at2160p60 = at60;\n",
     "SupportsLowLatencyDolbyVision2160p60()"),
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
                base = drm if include in ("DVConverter.h", "DVTrial.h") else xbmc if "/" in include else work
                original = (base / include).read_text()
                require(original.count(old) == 1, "stale mutation: " + name)
                (out / include).parent.mkdir(exist_ok=True)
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
