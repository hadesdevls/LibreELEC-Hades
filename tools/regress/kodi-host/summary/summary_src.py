#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# summary_src.py <Kodi tree>: the playback summary (xbmc/utils/PlaybackSummary.h) in the source, what
# summary_test.cpp cannot run: it is looked at with what is published of Dolby Vision, after the throttle of that
# pass (twice a second at most), never from the pass of every frame; its facts are read from memory (nothing asked
# of the kernel, the card or a file), and among them what settles by itself after the video began (what became of VRR,
# HDR10 adapted, the 3D signal, the size, the sound as its decoder says it); its values are worked out by the code of
# the player information, once, the
# page closed or not, and its keys alone are published then; they are emptied when the video ends or another
# begins, before the state and the video that say whose they are, which are published after the values; the keys
# stay when only the page closes; what a skin read of the video stream (hades.src.hdrtype) is said only while a
# video plays; the lost frames and the speakers named by nothing keep to the page's passes; each key is one of the
# page's; and the pass is timed in kodi.log.
# Prints FAIL lines and SUMMARY-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


C = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
H = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.h')
S = read('xbmc/utils/PlaybackSummary.h')
dvinfo = body(C, 'void CWinSystemGbmGLESContext::PublishDVInfo(bool force)')
summ = body(C, 'void CWinSystemGbmGLESContext::PublishPlaybackSummary(')
pinfo = body(C, 'void CWinSystemGbmGLESContext::PublishPlayerInfo(')
present = body(C, 'void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)')
sound = body(C, 'PlayingSound ReadPlayingSound(')
audio = read('xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp')

# ---- where it is looked at
calls = [l for l in C.split('\n') if 'PublishPlaybackSummary(' in l and not l.strip().startswith('//')]
throttle = dvinfo.find('m_dvPublishTime = now;')
call = dvinfo.find('PublishPlaybackSummary(info, now);')
need(len(calls) == 2 and summ and throttle > 0 and call > throttle and
     0 <= dvinfo.find('if (!force && now - m_dvPublishTime < std::chrono::milliseconds(500))') < throttle,
     'the summary is looked at in PublishDVInfo() alone, after its throttle of 500 ms (its definition and one call)')
need('PublishPlaybackSummary' not in present and 'm_playSummary' not in present,
     'nothing of the summary in the pass of every frame (PresentRender())')
need(present.count('PublishPlayerInfo(') == 1 and
     '#ifndef HAVE_DVBRIDGE\n  PublishPlayerInfo();\n#endif' in present and
     present.count('PublishDVInfo(false);') == 1 and
     0 < dvinfo.find('if (m_checkRunning.Value() || !PlayerInfoRequested(m_checkRunning, now))') <
     dvinfo.find('PublishPlayerInfo(false, std::nullopt, false, m_dvPublishTime);') < throttle and
     0 < dvinfo.find('home->FinishPlayerInfo(*outputEpoch, false);') <
     dvinfo.find('if (!force)\n    PublishPlayerInfo(false, page);') < call,
     'regular frames update the readers once, after output and before the summary')
need(re.search(r'if \(!summary && !publishing\.values && !m_playerInfoShown\)\n\s+return;', pinfo) is not None and
     'const auto tick = checking ? outputTime : now;' in pinfo and 'm_playerInfoTime = tick;' in pinfo and
     re.search(r'if \(!summary && publishing\.values && m_playerInfoShown &&\n\s+tick - m_playerInfoTime < '
               r'std::chrono::milliseconds\(500\)\)\n\s+return;', pinfo) is not None,
     'the player information still returns at once with the page closed and nothing due (its call at every frame)')

# ---- its facts: from memory
for bad in ('drmModeGetPropertyBlob', 'ReadPropertyValue', 'drmGetVersion', 'ifstream', 'fopen', 'ioctl',
            'ReadOutputEotf', 'GetConnector', 'Edid', 'SoundOutputs'):
    need(bad not in summ and bad not in sound, 'the facts of the summary are not read with ' + bad)
need('ReadPlayingSound(*player)' in summ and 'ae->GetCurrentSinkFormat(sound.sink)' in sound and
     'std::to_string(sound.ticket)' in summ and
     'm_DRM->GetSelectedMode()' in summ and 'DVBRIDGE::VideoNumber()' in summ and
     'value("hades.dv.layers")' in summ and 'value("hades.out.hdrtype")' in summ,
     'the facts: the sink, the stream of sound, the mode as set, the video, the badge with its layers, the output')
need('VideoBadge(' in summ, 'the layers count as the badge names them (a FEL missing for a moment is no change)')
need('VrrVideoApplied()' in summ and 'VrrVideoMeasuredHz() > 0.0' in summ and 'm_hdr10Adapt.Read()' in summ and
     'm_hdr10AdaptShownNs.load(' in summ and 'HDR10PlusInVideo() ? "hdr10plus"' in summ and
     'm_stereo3dSignal.load(' in summ and 'cache.GetVideoWidth()' in summ,
     'what settles by itself after the video began is among the facts: what became of VRR and its measured rate, '
     'HDR10 adapted and whether it was drawn in the last second, HDR10+, the 3D signal, the size of the video')
need('sound.track.codecName' in summ and 'sound.track.channels' in summ and 'sound.channels' in summ and
     'cache.GetAudioChannels()' in sound and 'sound.presentation.bedName' in summ,
     'the sound as its decoder says it is among the facts: its codec, its channels and the bed of its objects')

# An idle output can still be PCM. A dropped frame can still have a sample rate.
need('player.GetAudioStreamInfo(CURRENT_STREAM, sound.track);' in sound and
     'if (!sound.track.valid)\n    return {};' in sound and 'GetAudioStream()' not in sound + summ + pinfo,
     'use the current track under the player lock, never the cached index')
need('sound.ticket = cache.StartedPlayerAudio(&sound.syncToDisplay);' in sound and
     'if (!sound.missing && sound.ticket)\n      sound.ready = ae->GetCurrentSinkFormat(sound.sink)' in sound and
     'if (sound.ticket != cache.StartedPlayerAudio())\n      return {};' in sound,
     'the selected stream owns the output throughout the read, including audio-only VideoPlayer')
need('if (ae && !ae->IsSuspended())' in sound and 'sound.missing = ae->HasNoSink();' in sound and
     'sound.sink.m_dataFormat != AE_FMT_INVALID && sound.sink.m_sampleRate &&' in sound and
     'sound.sink.m_channelLayout.Count();' in sound and 'ReadPlayingSound(*player)' in pinfo and
     'if (sound.missing)\n        info["hades.audio.path"] = "none";\n      else if (sound.ready)' in pinfo and
     'if (sound.ready)\n    {\n      info["hades.sum.abadge"] =' in pinfo,
     'a usable output and its badge, an unavailable output or an unknown route')
need(audio.count('ReportOutput(true);') == 1 and
     'framesOutput = m_audioSink.AddPackets(audioframe);\n\n    if (framesOutput > 0)\n    {\n      ReportOutput(true);' in audio
     and audio.count('m_audioSink.Destroy(') == len(re.findall(r'ReportOutput\(false\);\s+m_audioSink\.Destroy\(', audio)) > 0,
     'only a frame actually accepted starts the output, every destruction retires it')
need(0 < audio.find('const uint64_t ticket = CServiceBroker::GetDataCacheCore().BeginPlayerAudio(syncKeeps);') <
     audio.find('m_messageQueue.Put(std::make_shared<CDVDMsgAudioCodecChange>') and
     'm_outputTicket = msg->m_ticket;\n      OpenStream(msg->m_hints' in audio and
     'm_outputTicket = ticket;\n    OpenStream(hints' in audio and
     'm_processInfo.ResetAudioCodecInfo();\n  m_outputReported = false;' in audio and
     'if (m_outputReported != started)' in audio,
     'the new ticket precedes the queued codec change and starts fresh even with the same output')
music = read('xbmc/cores/paplayer/PAPlayer.cpp')
pa_info = body(music, 'void PAPlayer::GetAudioStreamInfo(')
pa_queue = body(music, 'bool PAPlayer::QueueData(')
pa_start = body(music, 'inline bool PAPlayer::ProcessStream(')
pa_switch = body(music, 'void PAPlayer::ProcessAudioStreamChange(')
pa_data = body(music, 'void PAPlayer::UpdateGUIData(')
need('index == CURRENT_STREAM ? m_currentStream : PlayingStream();' in pa_info and
     'if (index != si->m_audioStream)' in pa_info and
     'if (si != m_currentStream || !si->m_outputTicket)' in pa_info,
     'music: only a current stream can speak for playback, numbered queries can still see the queue')
need(pa_queue.count('accepted = added > 0;') == 2 and
     0 < pa_queue.find('if (added != size)') < pa_queue.rfind('accepted = added > 0;') and
     'if (accepted && !si->m_outputAccepted)' in pa_queue and
     'if (si->m_started && si->m_outputTicket)' in pa_queue and
     'if (si->m_outputAccepted)' in pa_start and
     'if (!sameStream && si->m_started && si->m_outputAccepted)' in pa_data and
     all('SetPlayerAudioStarted(si->m_outputTicket, true);' in text for text in (pa_queue, pa_start, pa_data)),
     'music: first accepted PCM data or complete bitstream, primed or already started')
need(0 < pa_switch.find('SetPlayerAudioStarted(si->m_outputTicket, false);') <
     pa_switch.find('si->m_outputTicket = 0;') < pa_switch.find('si->m_outputAccepted = false;') <
     pa_switch.find('= RecreateStream(si, lock);') and
     0 < pa_data.find('si->m_outputTicket = dataCache.BeginPlayerAudio();') <
     pa_data.find('dataCache.SetAudioPresentation({});') < pa_data.find('SetPlayerAudioStarted('),
     'music: withdraw the previous stream before recreation and refresh its metadata before publication')
need('if (sound.syncToDisplay)' in pinfo and
     0 < audio.find('if(!codec)') < audio.find('BeginPlayerAudio(syncKeeps)'),
     'a failed codec cannot change an active display sync reason')
reset = body(read('xbmc/cores/DataCacheCore.cpp'), 'bool CDataCacheCore::ResetForPlayer(')
need(reset.count('m_timeInfo = {};') == 1 and
     re.search(r'\{\s*std::unique_lock lock\(m_stateSection\);\s*m_stateInfo = \{\};\s*m_timeInfo = \{\};', reset),
     'a clock reset uses the same lock as position and duration reads')
release = body(music, 'void PAPlayer::ReleaseCurrentStream(')
need(music.count('ReleaseCurrentStream();') == 5 and
     0 < release.find('SetPlayerAudioStarted(m_currentStream->m_outputTicket, false);') <
     release.find('m_currentStream->m_outputTicket = 0;') < release.find('m_currentStream = nullptr;'),
     'music: withdraw the current stream while its ticket is still valid')
need('UpdateGUIData(m_currentStream, true);' in music and
     'if (!sameStream)\n    si->m_outputTicket = dataCache.BeginPlayerAudio();' in pa_data,
     'music: refreshing a duration leaves the current track intact')
music_h = read('xbmc/cores/paplayer/PAPlayer.h')
loop = body(music, 'void PAPlayer::PlayLoop(')
for field,method in (('m_newForcedPlayerTime', 'ApplyPendingTime'),
                     ('m_newForcedTotalTime', 'ApplyPendingDuration')):
    apply_time = body(music, 'void PAPlayer::' + method + '(')
    need('std::atomic<int64_t> ' + field + '{-1};' in music_h and
         field + '.store(time, std::memory_order_relaxed);' in music and
         field + '.load(std::memory_order_relaxed) != -1)' in loop and
         0 < apply_time.find('if (!m_currentStream)') <
         apply_time.find(field + '.exchange(-1, std::memory_order_relaxed);') <
         apply_time.find('if (time == -1)') and music.count(field) == 3,
         'music: take a pending time once and leave later updates for the next pass in ' + method)
air = read('xbmc/network/AirTunesServer.cpp')
session = body(air, 'void* CAirTunesServer::AudioOutputFunctions::audio_init(')
progress = body(air, 'void CAirTunesServer::InformPlayerAboutPlayTimes(')
need(0 < session.find('m_cachedEndTime = 0;') < session.find('PostMsg(TMSG_MEDIA_PLAY') and
     'if (m_cachedEndTime > 0 && m_sampleRate > 0)' in progress and
     all('RtpMilliseconds(m_cachedStartTime, ' + stamp + ', m_sampleRate)' in progress
         for stamp in ('m_cachedCurrentTime', 'm_cachedEndTime')),
     'AirTunes: scale position and duration in the current session only')
position = body(music, 'void PAPlayer::ApplyPendingTime(')
need(0 < position.find('if (!rate)') < position.find('m_newForcedPlayerTime.exchange(') <
     position.find('AudioTime::FrameForPosition(time, rate, delay)') and
     'AudioTime::Milliseconds(' in body(music, 'int64_t PAPlayer::GetTimeInternal('),
     'music: take the request when a rate exists and use the same clock to read it back')
need(all('int64_t ' + name + ';' in music_h
         for name in ('m_framesSent', 'm_prepareNextAtFrame', 'm_playNextAtFrame',
                      'm_seekNextAtFrame', 'm_seekFrame')) and
     'static_cast<int64_t>(rate) * (m_playbackSpeed - 1)' in music and
     'AudioTime::FrameForPosition(time - si->m_startOffset, rate)' in music and
     'AudioTime::FrameForPosition(currentTime - si->m_startOffset,' in pa_switch,
     'music: wide frame counters, signed rewind and track-relative time after a seek or switch')
opening = body(music, 'bool PAPlayer::QueueNextFileEx(')
need(0 < opening.find('if (cuePercent)\n    si->m_fileItem->SetStartOffset(cueStart);') <
     opening.find('AudioTime::CuePosition(cueStart, file.GetEndOffset(), percent)') <
     opening.find('si->m_decoder.Create(file, initialTime,') <
     opening.find('AudioTime::CuePosition(cueStart, si->m_decoder.TotalTime(), percent)') <
     opening.find('si->m_decoder.Start();') <
     opening.find('AudioTime::FrameForPosition(initialTime - si->m_startOffset,') and
     '!(cuePercent && percent > 0)' in opening and 'if (!cuePercent)' in opening,
     'CUE: restore the song offset, prepare at its requested position and skip a second seek')
direct = pa_start
need(0 < direct.find('AudioTime::TrackPosition(time - si->m_startOffset,') <
     direct.find('time = si->m_startOffset + position;') <
     direct.find('if (si == m_currentStream)\n      {\n        m_playerGUIData.m_time = position;\n'
                 '        CDataCacheCore::GetInstance().SetPlayTimes(0, position, 0, m_playerGUIData.m_totalTime);\n'
                 '      }') <
     direct.find('if (si->m_decoder.Seek(time))\n    {\n      si->m_decoder.PrepareCue(*si->m_fileItem, time);'),
     'CUE: only publish the current track and keep the decoder in file time')
absolute = body(music, 'void PAPlayer::SeekPercentage(')
need(0 < absolute.find('if (std::isnan(fPercent))') <
     absolute.find('std::unique_lock lock(m_streamsLock);') <
     absolute.find('SeekTime(AudioTime::CuePosition(0, GetTotalTime64(), std::clamp(fPercent, 0.0f, 100.0f)))'),
     'music: scale a percentage seek with one track and the same arithmetic used when opening')
relative = body(music, 'void PAPlayer::Seek(bool')
need(0 < relative.find('std::unique_lock lock(m_streamsLock);') <
     relative.find('if (!m_currentStream)') <
     relative.find('const int64_t pending = m_currentStream->PendingSeek();') <
     relative.find('const int64_t from = pending >= 0 ? pending : m_playerGUIData.m_time;') <
     relative.find('SeekTime(AudioTime::RelativeSeek(from, m_playerGUIData.m_totalTime,') <
     relative.find('settings->m_musicUseTimeSeeking,') <
     relative.find('settings->m_musicTimeSeekForwardBig, seconds, percent)') and
     'AudioTime::TrackPosition(iTime, m_playerGUIData.m_totalTime)' in body(music, 'void PAPlayer::SeekTime('),
     'music: a relative jump reads the position and duration of the same track')
pending = body(music, 'int64_t PAPlayer::StreamInfo::PendingSeek() const')
seek_time = body(music, 'void PAPlayer::SeekTime(')
need(0 < pending.find('if (m_pausedSeek >= 0)') < pending.find('return m_pausedSeek;') <
     pending.find('if (m_seekFrame < 0 || !m_audioFormat.m_sampleRate)') < pending.find('return -1;') <
     pending.find('AudioTime::Milliseconds(m_seekFrame, m_audioFormat.m_sampleRate)') <
     pending.find('AudioTime::TrackPosition(time - m_startOffset, AudioTime::TrackDuration(m_startOffset, end))'),
     'music: a queued frame gives a track position, including position zero')
need(0 < seek_time.find('std::unique_lock lock(m_streamsLock);') <
     seek_time.find('const int64_t pending = m_currentStream->PendingSeek();') <
     seek_time.find('iTime - (pending >= 0 ? pending : GetTimeInternal())') <
     seek_time.find('m_currentStream->m_seekFrame = frame;') <
     seek_time.find('m_callback.OnPlayBackSeek(iTime, seekOffset);'),
     'music: publish the new seek with an offset from the previous request')
need(0 < pa_switch.find('if (const int64_t pending = si->PendingSeek(); pending >= 0)') <
     pa_switch.find('currentTime = si->m_startOffset + pending;') <
     pa_switch.find('if (!si->m_decoder.SetStream(iStream))') <
     pa_switch.find('if (si->m_decoder.Seek(currentTime))\n    si->m_decoder.PrepareCue(*si->m_fileItem, currentTime);') < pa_switch.find('si->m_seekFrame = -1;'),
     'music: carry the requested file position into a new stream before clearing it')
need('if (bLargeStep)' in relative and all(
     f'{variable} = bPlus ? settings->m_music{kind}SeekForward{suffix} : '
     f'settings->m_music{kind}SeekBackward{suffix};' in relative
     for variable, kind in (('seconds', 'Time'), ('percent', 'Percent')) for suffix in ('Big', '')),
     'music: retain separate small and large steps in both directions')
need('std::atomic<int> m_cacheLevel{0};' in music_h and
     'std::atomic<bool> m_canSeek{false};' in music_h and
     'memset(&m_playerGUIData' not in music and
     music.count('m_playerGUIData.m_cacheLevel.store(') == 2 and
     music.count('m_playerGUIData.m_canSeek.store(') == 1,
     'music: seekability and cache level are safe to read without waiting on the audio thread')
need('si->m_framesSent += AudioTime::PacketFrames(info.GetDuration(), info.m_sampleRate);' in
     pa_queue,
     'music: count whole passthrough units before adding them to the track position')
app = read('xbmc/application/ApplicationPlayer.cpp')
video = body(read('xbmc/cores/VideoPlayer/VideoPlayer.cpp'), 'bool CVideoPlayer::CloseFile(')
upnp = body(read('xbmc/network/upnp/UPnPPlayer.cpp'), 'bool CUPnPPlayer::CloseFile(')  # before every way out of it
need('SetPlayerOwner(m_pPlayer.get());' in body(app, 'void CApplicationPlayer::CreatePlayer(') and
     'SetPlayerOwner(nullptr);' in body(app, 'std::shared_ptr<IPlayer> CApplicationPlayer::LetGoOfPlayer(') and
     'if (CServiceBroker::GetDataCacheCore().ResetForPlayer(this))\n    m_processInfo->SetDataCache(' in video and
     'ResetForPlayer(this);' in body(music, 'bool PAPlayer::CloseFile(') and
     'ResetForPlayer(this);' in body(read('xbmc/cores/ExternalPlayer/ExternalPlayer.cpp'),
                                    'bool CExternalPlayer::CloseFile(') and
     upnp.count('return ') == len(re.findall(r'ResetForPlayer\(this\);\n +return ', upnp)) > 0,
     'a late close resets only the cache it still owns')
for path in ('addons/skin.estuary/xml/Variables.xml', 'system/hades/HadesIncludes.xml'):
    overview = read(path).partition('<variable name="HadesOvAudioOutVar">')[2].partition('</variable>')[0]
    need('condition="!String.IsEmpty(Window(Home).Property(hades.audio.path))">$VAR[HadesAudioOutVar]' in overview and
         '<value>' not in overview, 'no guessed output on the overview in ' + path)

# ---- the order: emptied, the values, then the video and the state
clear = summ.find('if (step.clear)')
values = summ.find('if (step.publish)\n    PublishPlayerInfo(true);')
idp = summ.find('home->SetProperty(SUM::ID_PROPERTY, id);')
state = summ.find('home->SetProperty(SUM::STATE_PROPERTY, state);')
need(0 < clear < values < idp < state, 'emptied first, then the values, then the video and the state')
need(len(re.findall(r'PublishPlayerInfo\(true\)', C)) == 1,
     'the values of the summary are worked out from one place, when it is due')
need(re.search(r'for \(const std::string_view key : SUM::KEYS\)\n\s+\{\n\s+auto& published = '
               r'm_playerInfoPublished\[std::string\(key\)\];\n\s+if \(!published\.empty\(\)\)\n\s+\{\n\s+'
               r'home->SetProperty\(std::string\(key\), ""\);\n\s+published\.clear\(\);', summ) is not None,
     'emptied: each key of the summary, with what the page holds as published')

# ---- the pass of the player information for the summary
need('const bool shown = publishing.values || summary;' in pinfo,
     'a pass for the summary works the values out, the page closed or not')
need(re.search(r'if \(!publishing\.values\)\n\s+\{\n\s+const bool ofSummary = '
               r'KODI::UTILS::PLAYBACK_SUMMARY::IsKey\(key\);\n\s+if \(summary \? !ofSummary : '
               r'\(ofSummary && summaryKept\)\)\n\s+continue;', pinfo) is not None and
     'm_playSummary.GetState() != KODI::UTILS::PLAYBACK_SUMMARY::State::NONE' in pinfo,
     'the page closed: a pass for the summary publishes its keys alone; closing the page keeps them while a video '
     'has a summary')
need(re.search(r'if \(publishing\.values \|\| !summary\)\n\s+\{\n\s+m_playerInfoShown = publishing\.values;', pinfo)
     is not None, 'a pass for the summary alone is not taken for the page (its next frame returns at once)')
need('if (videoPlaying && publishing.values && Speakers(channels, bed).empty()' in pinfo,
     'kodi.log on the speakers named by nothing counts 3 s of the page open, not passes of the summary')
need(re.search(r'if \(publishing\.values && m_lostFramesVideo == DVBRIDGE::VideoNumber\(\)\)\n\s+\{\n\s+'
               r'const CLostFrames::Lost lost =', pinfo) is not None,
     'the lost frames are read with the page\'s passes alone')
need('"Playback summary: its values published in {:.1f} ms' in pinfo and 'if (summary && !publishing.values)' in pinfo,
     'kodi.log times a pass for the summary (INFO the first time and from 12 ms)')

# ---- what the video stream is: while a video plays
need(re.search(r'if \(const auto videoPlayer = CServiceBroker::GetAppComponents\(\)\.GetComponent<CApplicationPlayer>'
               r'\(\);\n\s+videoPlayer && videoPlayer->IsPlayingVideo\(\)\)\n\s+\{\n\s+const int decodedTransfer',
               dvinfo) is not None and '{"hades.src.hdrtype", ""},' in dvinfo,
     'hades.src.hdrtype and hades.src.dv: empty with no video (not the last one\'s)')

# ---- the keys: each one of the page's
keys = re.findall(r'^\s+"(hades\.[a-z0-9.]+)",$', S[S.find('KEYS{'):S.find('};', S.find('KEYS{'))], re.M)
page = set(re.findall(r'\{"(hades\.[a-z0-9.]+)", ""\}', pinfo)) | \
    set(re.findall(r'info\["(hades\.[a-z0-9.]+)"\] = "";', pinfo))
need(len(keys) == 24 and all(k in page for k in keys),
     f'the {len(keys)} keys of the summary are the page\'s own (not in it: {[k for k in keys if k not in page]})')
need('#include "utils/PlaybackSummary.h"' in H and 'PlaybackSummary.h' in read('xbmc/utils/CMakeLists.txt'),
     'the header is included and listed')
need('LOGINFO' in summ and '"Playback summary of video {}: {}; the display is sent {} ({} bits); the sound "' in summ,
     'kodi.log says the summary of each video when it is ready')

print('SUMMARY-SRC', 'PASSED' if not fails else f'FAILED ({len(fails)})')
sys.exit(1 if fails else 0)
