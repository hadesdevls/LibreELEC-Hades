#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""hotplug_src.py <kodi tree>: in the source, what the host test of the outputs read again after a hot-plug event
(audio-kept: KEEP_OUTPUTS::OutputsChangedSince(), DecideSoundAgain()) cannot run (issue #43):

- CWinSystemGbm::RefreshModes(), which runs once for the hot-plug events of the device in use, reads the other
  outputs again (CDRMUtils::RefreshOtherOutputs()) before it looks at Kodi's own output, also where Kodi shows itself
  on no output, and has the outputs looked at again (CDRMDisplayWatch::LookAgain()) where one changed;
- RefreshOtherOutputs() probes each output other than Kodi's own (CDRMConnector::Refresh(): drmModeGetConnector() by
  the master), compares the reads with OutputsChangedSince(), and marks the decision of the sound to be made again;
- CDRMUtils::SoundOutputsChanged() takes that mark (DecideSoundAgain()), and DecideSoundOutputs() clears it;
- the look of CDRMDisplayWatch is owed again where LookAgain() was called;
- (issue #61) CDRMUtils::FindCrtc() takes the mode that the console left only where the display lists it
  (MODELIST::StartsInConsoleMode(), with the comparison of MakeResolutions(), MODELIST::SameResolution());
- (issue #61) the side by side drawn for a display that shows two pictures by itself does not hold the look at the
  modes back (CWinSystemGbm::ModesInTheWay());
- (issue #61) on a DisplayPort output of i915 or xe, the look turns the output of a display that went off
  (ReleaseGoneOutput()), looks again on its own, and turns it on again once the display is back, after its new modes
  are taken (TakeOutputBack());
- (issue #61) a dialog that is open holds that look back only while the display may still show it (DialogStillSeen():
  MODELIST::DialogSeen() with what a probe finds), and no question is put on a display that went;
- (issue #61) the moves that nobody asked for are counted anew once someone has used Kodi (UsedSince());
- (issue #61) a USB device that came or went has the display in use looked at where the driver told of nothing
  (LookForUsb(): CUsbLook, OtherThanKnown()), never under a video or a display asleep, and what is found counts as a
  hot-plug event of the device in use;
- (issue #61) the display watch is told of a display that went and of its return (InUseGone()), starts Kodi again on
  the panel of the machine only through its rule (GoneToPanel(): WhenInUseGone(), RoomToPanelAndBack(); MoveToPanel()
  notes the display down before it spends the count and restarts, and never under something that plays), and goes
  back to the same display without the question (ReturnsUnasked(), before the question of Offer()).
Prints HOTPLUG-SRC PASSED, or a line FAIL: for each thing that is not so.
"""
import os
import re
import sys

K = sys.argv[1]
G = os.path.join(K, 'xbmc/windowing/gbm')
fails = []


def read(rel):
    return open(os.path.join(G, rel), encoding='utf-8').read()


def body(text, signature):
    i = text.find(signature)
    if i < 0:
        return ''
    j = text.find('\n{\n', i)
    k = text.find('\n}\n', j)
    return text[j:k] if j >= 0 and k >= 0 else ''


def need(cond, what):
    if not cond:
        fails.append(what)


wsg = read('WinSystemGbm.cpp')
refresh = body(wsg, 'void CWinSystemGbm::RefreshModes()')
need(refresh, 'CWinSystemGbm::RefreshModes() not found')
counted = refresh.find('m_modesHotplugs = hotplugs;')
other = refresh.find('drm->RefreshOtherOutputs()')
own = refresh.find('drmModeGetConnector(')
need(counted >= 0 and other > counted, 'RefreshModes() does not read the other outputs again once per event')
need(own < 0 or other < own, "RefreshModes() reads the other outputs after Kodi's own output, not before")
before = refresh[:other] if other >= 0 else refresh
need(not re.search(r'if \(!m_displayWatch \|\| !connector\)', before),
     'RefreshModes() reads nothing again where Kodi shows itself on no output')
need(re.search(r'if \(drm->RefreshOtherOutputs\(\)\)\s*m_displayWatch->LookAgain\(\);', refresh),
     'RefreshModes() does not have the outputs looked at again where one changed')

utils = read('drm/DRMUtils.cpp')
roo = body(utils, 'bool CDRMUtils::RefreshOtherOutputs()')
need(roo, 'CDRMUtils::RefreshOtherOutputs() not found')
need(re.search(r'if \(connector\.get\(\) == m_connector\)\s*continue;', roo),
     "RefreshOtherOutputs() does not leave Kodi's own output to RefreshModes()")
need('connector->Refresh();' in roo, 'RefreshOtherOutputs() does not probe the outputs (CDRMConnector::Refresh())')
need('KEEP_OUTPUTS::OutputsChangedSince(before, now)' in roo, 'RefreshOtherOutputs() does not compare the reads')
need(re.search(r'if \(!changed\.empty\(\)\)\s*m_ownOutputsChanged = true;', roo),
     'RefreshOtherOutputs() does not mark the decision of the sound to be made again')
soc = body(utils, 'bool CDRMUtils::SoundOutputsChanged() const')
need('KEEP_OUTPUTS::DecideSoundAgain(' in soc and 'm_ownOutputsChanged' in soc,
     'SoundOutputsChanged() does not take an output that changed')
dso = body(utils, 'void CDRMUtils::DecideSoundOutputs(')
need('m_ownOutputsChanged = false;' in dso, 'DecideSoundOutputs() does not clear the mark')
conn = read('drm/DRMConnector.cpp')
need(re.search(r'bool CDRMConnector::Refresh\(\)\n\{[^}]*drmModeGetConnector\(m_fd,', conn),
     'CDRMConnector::Refresh() is not a probe (drmModeGetConnector())')

watch = read('drm/DRMDisplayWatch.cpp')
need(re.search(r'if \(m_lookAgain\.exchange\(false[^)]*\)\)\s*pending = true;', watch),
     'CDRMDisplayWatch does not look at the outputs again after LookAgain()')
header = read('drm/DRMDisplayWatch.h')
need(re.search(r'void LookAgain\(\) \{ m_lookAgain\.store\(true', header), 'CDRMDisplayWatch::LookAgain() not found')

# (issue #61) a start in a mode that the display lists
crtc = body(utils, 'bool CDRMUtils::FindCrtc()')
listed = crtc.find('!ConsoleModeListed(*m_orig_crtc->GetMode())')
taken = crtc.find('m_mode = m_orig_crtc->GetMode();')
need(listed >= 0 and taken > listed, 'FindCrtc() takes the mode the console left without asking whether the display lists it')
cml = body(utils, 'bool CDRMUtils::ConsoleModeListed(')
need('MODELIST::StartsInConsoleMode(console, modes,' in cml and 'GetResolutionInfo(&mode)' in cml,
     'ConsoleModeListed() does not ask MODELIST::StartsInConsoleMode() with the resolutions of the modes')
mres = body(wsg, 'void CWinSystemGbm::MakeResolutions(')
need('MODELIST::SameResolution(current, res)' in mres,
     'MakeResolutions() does not find the desktop resolution by MODELIST::SameResolution()')

# (issue #61) the 2D modes of AR glasses taken while they are in 3D
way = body(wsg, 'const char* CWinSystemGbm::ModesInTheWay(bool* onlyDialog)')
need('busy.twoPictures = ShowsTwoPictures();' in way,
     'ModesInTheWay() does not say when the display shows two pictures by itself')

# (issue #61) the output of a display that went, on a port that i915 or xe holds
look = body(wsg, 'void CWinSystemGbm::LookAtModes()')
need(re.search(r'if \(hotplugs == m_modesHotplugs && !GoneLookDue\(\)\)\s*return;', look),
     'LookAtModes() does not look again at a display that went')
need(re.search(r'const char\* inTheWay = ModesInTheWay\(&onlyDialog\);\s*'
               r'if \(\(hotplugs == m_modesHotplugs && !GoneLookDue\(\)\) \|\| \(inTheWay && !onlyDialog\)\)\s*return;',
               refresh),
     'RefreshModes() does not look again at a display that went, or looks with something in the way')
# (issue #61) a dialog that the display no longer shows does not hold the look back
need('*onlyDialog = MODELIST::OnlyDialogInTheWay(busy);' in way and
     re.search(r'busy\.dark = [^;]*;\s*if \(onlyDialog\)', way),
     'ModesInTheWay() does not say whether a dialog is all that is in the way, with all that it knows')
need('onlyDialog && (hotplugs != m_modesDialogHotplugs || GoneLookDue());' in look and
     'underDialog ? nullptr : inTheWay)' in look, 'LookAtModes() waits for a dialog without a look under it')
under = re.search(r'if \(onlyDialog\)\s*\{\s*m_modesDialogHotplugs = hotplugs;\s*if \(DialogStillSeen\(\)\)\s*return;', refresh)
need(under and under.start() < counted, 'RefreshModes() does not ask whether the display still shows a dialog that is '
                                        'open, before it counts the event as looked for')
seen = body(wsg, 'bool CWinSystemGbm::DialogStillSeen()')
need(re.search(r'if \(m_goneReleased\)\s*return false;', seen) and 'drmModeGetConnector(' in seen and
     'edid == m_modesEdid' in seen and
     re.search(r'MODELIST::HoldsGonePort\(drm->DriverName\(\), connector->GetType\(\) == "DP"\) && drm->IsActive\(\)', seen)
     and 'MODELIST::PlaceOf(modes, *screen) != -1' in seen,
     'DialogStillSeen() does not ask MODELIST::DialogSeen() with what a probe finds')
need('MODELIST::LookAgainMs(++m_goneLooks)' in refresh, 'RefreshModes() does not count the looks at a display that went')
nc = refresh.find('case MODELIST::Found::NOT_CONNECTED:')
nd = refresh.find('case MODELIST::Found::NO_EDID:')
gone = refresh[nc:nd] if 0 <= nc < nd else ''
need(re.search(r'if \(MODELIST::HoldsGonePort\(drm->DriverName\(\),\s*connector->GetType\(\) == "DP"\) &&\s*'
               r'drm->IsActive\(\)\)\s*\{\s*ReleaseGoneOutput\(output\);', gone),
     'RefreshModes() does not turn off the output of a display that went on a port that its driver holds')
need('back{this, output, MODELIST::TakesBack(m_goneReleased, found)};' in refresh,
     'RefreshModes() does not turn the output on again once the display is back')
need(re.search(r'GetGfxContext\(\)\.SetVideoResolution\(current, true\);\s*// [^\n]*\n\s*back\.Now\(\);\s*'
               r'if \(drm->LastCommitRefused\(\)\)', refresh),
     'RefreshModes() does not turn the output on in the new resolution before it reads whether the driver took it')
rel = body(wsg, 'void CWinSystemGbm::ReleaseGoneOutput(')
need('Hide();' in rel and 'm_goneReleased = true;' in rel and 'MODELIST::LookAgainMs(0)' in rel,
     'ReleaseGoneOutput() does not turn the output off and plan the next look')
tob = body(wsg, 'void CWinSystemGbm::TakeOutputBack(')
need(re.search(r'if \(!drm \|\| drm->IsActive\(\)\)\s*return;', tob) and 'Show(true);' in tob and
     'm_goneReleased = false;' in tob, 'TakeOutputBack() does not turn the output on again (once, where it is off)')

# (issue #61) Kodi on the panel of the machine while the display of its output is away
need('m_displayWatch->InUseGone(true);' in rel, 'ReleaseGoneOutput() does not tell the display watch')
need('m_displayWatch->InUseGone(false);' in tob, 'TakeOutputBack() does not tell the display watch')
wloop = body(watch, 'void CDRMDisplayWatch::Watch()')
need(re.search(r'if \(GoneToPanel\(\)\)\s*break;', wloop), 'the display watch does not ask GoneToPanel()')
gtp = body(watch, 'bool CDRMDisplayWatch::GoneToPanel()')
need(gtp.count('WhenInUseGone(facts, why)') == 2 and
     'RoomToPanelAndBack(MovesMade(), UNASKED_MOVES,' in gtp and
     'facts.playing = (state & (STATE_PLAYING | STATE_VIDEO)) != 0;' in gtp and
     'facts.dialog = (state & STATE_MODAL) != 0;' in gtp and
     'facts.spent = MovesMade().size() + 2 > UNASKED_MOVES;' in gtp and
     'm_videoSeen.load(' in gtp, 'GoneToPanel() does not decide by WhenInUseGone() with what plays and the count')
mtp = body(watch, 'int MoveToPanel(const DRMGoneNote& note, bool dialog)')
noted = mtp.find('file << GoneNoteText(note);')
spent = mtp.find('SpendUnaskedMove(note.panel)')
restart = mtp.find('PostMsg(TMSG_RESTARTAPP)')
need(0 <= noted < spent < restart, 'MoveToPanel() does not note the display down before it spends the count and restarts')
need('(state & (STATE_PLAYING | STATE_VIDEO | STATE_BUSY | STATE_DARK))' in mtp and
     '(!dialog && (state & STATE_MODAL))' in mtp and
     'RoomToPanelAndBack(MovesMade(), UNASKED_MOVES, note.panel, note.gone)' in mtp,
     'MoveToPanel() restarts under something that plays, or without room for the way back')
offer = body(watch, 'int CDRMDisplayWatch::Offer(')
back_at = offer.find('if (ReturnsUnasked(m_goneNote, m_inUse, output))')
asked_at = offer.find('PutQuestion(')
need(0 <= back_at < asked_at, 'Offer() does not go back to the same display before the question')
ret = body(watch, 'int ReturnUnasked(')
need('(state & (STATE_PLAYING | STATE_VIDEO | STATE_MODAL | STATE_BUSY))' in ret and
     ret.find('SpendUnaskedMove(qualified)') < ret.find('TakeDisplay(') and 'SpendUnaskedMove(qualified)' in ret,
     'ReturnUnasked() goes back under something that plays, or outside the count')
# (issue #61) nobody sees a question, nor a dialog, on a display that went
ques = body(watch, 'int PutQuestion(')
need(re.search(r'if \(unseen\)\s*state = \(state & ~STATE_MODAL\) \| STATE_DARK;', ques) and
     offer.find('const bool unseen = m_goneAt.load(') < offer.find('PutQuestion(plain, name, take, mover, unseen)') and
     'PutQuestion(plain, name, take, mover, unseen)' in offer, 'Offer() puts a question on a display that went')
need('((state & STATE_MODAL) && !unseen)' in wloop, 'the display watch waits for a dialog on a display that went')
# (issue #61) the moves that nobody asked for are counted anew once Kodi was used
used = body(watch, 'void ForgetMovesOnceUsed()')
need('UsedSince(now, power->GlobalIdleTime() * int64_t{1000}, movesSince.load())' in used and
     'unlink(MOVES_FILE)' in used and 'ForgetMovesOnceUsed();' in body(watch, 'int StateNow()'),
     'the moves unasked are not counted anew once Kodi was used')
need('movesSince.store(NowMs());' in body(watch, 'bool SpendUnaskedMove(') and
     'movesSince.store(Now());' in body(watch, 'CDRMDisplayWatch::CDRMDisplayWatch('),
     'a key pressed before a move, or before Kodi started, counts as a use of it')
# (issue #61) a USB device that came or went, and no word of the driver
usb = body(watch, 'bool CDRMDisplayWatch::LookForUsb()')
need(0 <= usb.find('sinceVideo < afterVideo') < usb.find('LookAtOutputs()') and
     0 <= usb.find('(state & (STATE_STOPPING | STATE_VIDEO | STATE_DARK))') < usb.find('LookAtOutputs()') and
     0 <= usb.find('CDRMUtils::OtherDevicesPending()') < usb.find('LookAtOutputs()'),
     'LookForUsb() asks a display under a video, asleep, or before the start is done')
need('if (!OtherThanKnown(connected, gone, EdidInLook(look, m_node, m_inUse.name), m_inUseEdid))' in usb and
     'm_usbLook.Looked(Now());' in usb and 'RememberInUseDisplay(look);' in usb,
     'LookForUsb() does not compare the display with the one known')
need('udev_monitor_filter_add_match_subsystem_devtype(monitor, "usb", "usb_device")' in wloop and
     'udev_monitor_filter_update(monitor)' in wloop and
     'CUsbLook::Applies(DriverOfDevice(m_inUse.device), m_inUse.type))' in wloop and
     'm_usbLook.Usb(Now());' in wloop and 'm_usbLook.Heard(Now());' in wloop,
     'the display watch does not hear the USB devices, or where the driver told of it itself')
need(re.search(r'if \(m_usbLook\.Due\(Now\(\)\) && LookForUsb\(\)\)\s*\{\s*pending = true;\s*m_lastHotplug\.store\([^;]*;'
               r'\s*m_hotplugs\.fetch_add\(1, [^;]*;', wloop),
     'a display found other than known after a USB device does not count as a hot-plug event')
desc = body(utils, 'DRMOutput Describe(')
need('output.edid = EdidSum(edid);' in desc, 'Describe() does not read what tells a display from another')

# AMD never releases the port. Only two fresh reads after USB removal can allow recovery.
need('output.disconnected = connector.IsDisconnected();' in desc and
     'm_connector->connection == DRM_MODE_DISCONNECTED' in read('drm/DRMConnector.h'),
     'AMD: an unknown connection could count as disconnected')
need('if (action && strcmp(action, "remove") == 0)' in wloop and 'm_amdPanel.Removed(' in wloop and
     'm_amdPanel.Cancel();' in wloop, 'AMD: removal and a later move are not tracked')
need(0 <= gtp.find('CDRMUtils::LookAtOutputs()') < gtp.find('m_amdPanel.Check(') <
     gtp.find('facts.amdConfirmed = true;') < gtp.rfind('WhenInUseGone(facts, why)') and
     'CAmdPanelCheck::Result::STOP' in gtp and 'CAmdPanelCheck::Result::AGAIN' in gtp and
     '!m_movedTo.name.empty()' in gtp, 'AMD: panel recovery lost its fresh disconnect checks')

for f in fails:
    print('FAIL: ' + f)
print('HOTPLUG-SRC PASSED' if not fails else 'HOTPLUG-SRC FAILED: %d' % len(fails))
sys.exit(1 if fails else 0)
