#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""vpaudio_src_check.py <kodi tree>: the audio thread of the video player, checked in the source (CVideoPlayerAudio
runs in no host test). While its stream is paused for a speed without sound (a pause, fast forward or rewind:
PLAYER_SETSPEED pauses it), a timeout of the message queue outputs nothing: the paused stream takes nothing, and
AddPackets() waited for it up to its delay and 2 s more, the thread hearing no order meanwhile, the resume among them
(CoreELEC's M4). The packets are left out in that state as before (DEMUXER_PACKET). And the player that closes its
audio stream for another one (a join of a disc with a cut, the next stream of the input, a track chosen by the user)
frees it as not the end, CAudioSinkAE::Destroy(false): the engine keeps the output for the stream that follows instead
of giving it back to the sounds of the interface (PCM 2.0) and opening it again, which a receiver locks on to twice
(engine_seek_raw.cpp, JoinRaw, runs the engine's side). At the end of the playback it is freed as the end, as before.
One line per check, "ok: <check>" or "FAIL: <check>: <why>", then VPAUDIO-SRC PASSED or VPAUDIO-SRC FAILED."""
import os
import re
import sys

K = sys.argv[1]
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


src = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp')).read()
SILENT = (r'!m_processInfo\.IsTempoAllowed\(static_cast<float>\(m_speed\)\s*/\s*DVD_PLAYSPEED_NORMAL\)\s*&&\s*'
          r'm_syncState\s*==\s*IDVDStreamPlayer::SYNC_INSYNC')

# The player's stall check runs concurrently with the audio thread's timeout,
# even with no stream changes. The flag publishes no other player state.
header = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayerAudio.h')).read()
check('the stall flag is atomic', 'std::atomic_bool m_stalled;' in header,
      'the player can read a plain flag while the audio thread writes it')
check('the player reads only the flag', bool(re.search(
      r'bool IsStalled\(\) const override\s*\{\s*return m_stalled\.load\(std::memory_order_relaxed\);\s*\}',
      header)), 'IsStalled() does not read the published stall flag')
stores = re.findall(r'm_stalled\.store\(([^,]+),\s*std::memory_order_relaxed\);', src)
# Construction, opening, timeout, reset, flush, resume and the first buffered frame.
check('the audio thread updates the flag without exchanges', stores == [
      'true', 'm_messageQueue.GetPacketCount(CDVDMsg::DEMUXER_PACKET) == 0', 'true', 'true',
      'true', 'false', 'false'] and src.count('m_stalled') == len(stores) + 1 and
      '!m_stalled.load(std::memory_order_relaxed)' in src,
      'the stall transitions changed or require a stronger store')

# the branch of a timeout: from "ret == MSGQ_TIMEOUT" to its first ProcessDecoderOutput()
m = re.search(r'else if \(ret == MSGQ_TIMEOUT\)\s*\{(.*?)ProcessDecoderOutput\(audioframe\)', src, re.S)
check('the timeout branch is there', m is not None, 'no "ret == MSGQ_TIMEOUT" branch that outputs the decoder')
before = m.group(1) if m else ''
g = re.search(r'if \(' + SILENT + r'\)\s*continue;', before)
check('a timeout outputs nothing while the stream is paused for the speed', g is not None,
      'ProcessDecoderOutput() is reached on a timeout while the stream is paused (the thread waits in AddPackets())')
# The packet path shares its decision with the E-AC-3 discontinuity check.
# Match both the condition and the skip before the packet reaches the decoder.
p = re.search(r'else if \(pMsg->IsType\(CDVDMsg::DEMUXER_PACKET\)\)\s*\{(.*?)'
              r'm_pAudioCodec->AddData\(\*pPacket\)', src, re.S)
skip = p and re.search(r'const bool skipAudio\s*=\s*' + SILENT + r';.*?if \(skipAudio\)\s*continue;',
                       p.group(1), re.S)
check('the packets are left out in the same state', bool(skip),
      'DEMUXER_PACKET no longer leaves its packets out while the stream is paused for the speed')
# SETSPEED pauses the stream exactly where the tempo is not allowed
s = re.search(r'IsType\(CDVDMsg::PLAYER_SETSPEED\)\).*?if \(m_processInfo\.IsTempoAllowed\(static_cast<float>\(speed\)'
              r'/DVD_PLAYSPEED_NORMAL\)\).*?else\s*\{\s*m_audioSink\.Pause\(\);', src, re.S)
check('SETSPEED pauses the stream where the tempo is not allowed', s is not None,
      'the stream is no longer paused for a speed without sound: the rule above would leave frames out')

# What the stream is, for the player information: told again once its output is made again for another format (passed
# through and then decoded, the heights of DTS:X for the headphones), with the first frame that it takes
made = re.search(r'void CVideoPlayerAudio::SetupOutput\(const DVDAudioFrame& audioframe\)\s*\{(.*?)\n\}', src, re.S)
told = re.search(r'else if \(\(!m_streamInfoSaid \|\| m_streamInfoChanged\) && !drop && framesOutput > 0\)\s*\{.*?'
                 r'PublishStreamInfo\(audioframe\);', src, re.S)
done = re.search(r'void CVideoPlayerAudio::PublishStreamInfo\(const DVDAudioFrame& audioframe\)\s*\{(.*?)\n\}', src, re.S)
check('a stream that changes while it plays is told again', bool(
      made and 'm_streamInfoChanged = m_streamInfoSaid;' in made.group(1) and told and
      done and 'm_streamInfoChanged = false;' in done.group(1)),
      'the player information goes on with the layout and the decoder of before')

# (3.1.1) the end of a track: a decoder that keeps samples of it is asked for them, and no other one is
e = re.search(r'IsType\(CDVDMsg::GENERAL_EOF\)\)\s*\{(.*?)\n    \}', src, re.S)
check('the end of a track takes what its decoder keeps', bool(e and re.search(
      r'else if \(m_pAudioCodec && m_pAudioCodec->HasRest\(\)\)\s*\{\s*m_pAudioCodec->EndOfStream\(\);\s*'
      r'onlyPrioMsgs = true;', e.group(1))), 'the last 12 ms of a track whose objects are played are lost')

# the close for another stream, in the audio thread of the player
c = re.search(r'void CVideoPlayerAudio::CloseStream\(bool bWaitForBuffers\)\s*\{\s*Close\(bWaitForBuffers, true\);\s*\}',
              src)
check('CloseStream() closes as the end', c is not None, 'CloseStream() is no longer Close(bWaitForBuffers, true)')
n = re.search(r'void CVideoPlayerAudio::CloseStreamForNext\(bool bWaitForBuffers\)\s*\{\s*'
              r'Close\(bWaitForBuffers, false\);\s*\}', src)
check('CloseStreamForNext() closes as not the end', n is not None,
      'CloseStreamForNext() is no longer Close(bWaitForBuffers, false): the output goes back to the interface at a join')
body = re.search(r'void CVideoPlayerAudio::Close\(bool bWaitForBuffers, bool end\)\s*\{(.*?)\n\}', src, re.S)
destroys = re.findall(r'm_audioSink\.Destroy\(([^)]*)\);', body.group(1)) if body else []
check('Close() frees the stream as the end only where it is the end', destroys == ['end'],
      'Close() frees the stream with %s, not Destroy(end)' % (destroys or 'nothing'))

vp = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayer.cpp')).read()
close = re.search(r'bool CVideoPlayer::CloseStream\(CCurrentStream& current, bool bWaitForBuffers, bool nextFollows\)'
                  r'\s*\{(.*?)\n\}', vp, re.S)
forward = close and re.search(r'if \(nextFollows && current\.player == VideoPlayer_AUDIO && !m_bAbortRequest\)\s*'
                              r'static_cast<IDVDStreamPlayerAudio\*>\(player\)->CloseStreamForNext\(bWaitForBuffers\);'
                              r'\s*else\s*player->CloseStream\(bWaitForBuffers\);', close.group(1))
check('the player closes its audio for the next stream with CloseStreamForNext()', bool(forward),
      'CVideoPlayer::CloseStream() no longer passes nextFollows on to the audio, outside a stop')
better = re.search(r'void CVideoPlayer::CheckBetterStream\(.*?\n\}', vp, re.S)
check('the stream of a join is closed for the next one', bool(better and re.search(
      r'player->IsStalled\(\)\)\)\s*CloseStream\(current, true, true\);', better.group(0))),
      'CheckBetterStream() closes the stream that a join replaced as the end')
# (only a jump of the disc's program does not wait for the players; the audio is closed for the next stream either way)
nxt = re.search(r'NEXTSTREAM_OPEN\)\s*\{(?:(?!NEXTSTREAM_).)*?const bool jumped = std::exchange\(m_dvd\.discJump, false\);'
                r'(?:(?!NEXTSTREAM_).)*?CloseStream\(m_CurrentAudio, !jumped(, true)?\);', vp, re.S)
check('the audio of the input\'s next stream is closed for it', bool(nxt and nxt.group(1)),
      'NEXTSTREAM_OPEN closes the audio as the end')
chosen = re.search(r'IsType\(CDVDMsg::PLAYER_SET_AUDIOSTREAM\)\)(.*?)IsType\(CDVDMsg::', vp, re.S)
closes = re.findall(r'CloseStream\(m_CurrentAudio, false(, true)?\);', chosen.group(1)) if chosen else []
check('the audio is closed for the track the user chose', len(closes) == 2 and all(closes),
      'PLAYER_SET_AUDIOSTREAM closes the audio %s' % (closes or 'nowhere'))
onexit = re.search(r'void CVideoPlayer::OnExit\(\)(.*?)\n\}', vp, re.S)
check('the end of the playback closes the audio as the end', bool(onexit and re.search(
      r'\n  CloseStream\(m_CurrentAudio, !m_bAbortRequest\);', onexit.group(1))),
      'OnExit() no longer closes the audio as the end: the output stays away from the interface after the playback')

# The clock starts from the delay that the audio has as it starts, not from the one that its start message told: the
# output takes silence meanwhile, a period (50 ms) after another (engine_sinkae.cpp, StartOfTheClock)
handled = re.search(r'void CVideoPlayer::HandlePlaySpeed\(\)(.*?)\n\}', vp, re.S)
check('the clock starts from the delay of that moment', bool(handled and re.search(
      r'std::optional<double> delay;\s*if \(m_playSpeed != DVD_PLAYSPEED_PAUSE &&\s*'
      r'm_CurrentAudio\.syncState == IDVDStreamPlayer::SYNC_WAITSYNC\)\s*'
      r'delay = m_VideoPlayerAudio->GetStartDelay\(\);\s*'
      r'clock = m_CurrentAudio\.starttime - delay\.value_or\(m_CurrentAudio\.cachetime\);', handled.group(1))),
      'HandlePlaySpeed() starts it from the delay of the start message alone')
check('the audio thread tells the delay that the start goes on from', src.count('msg.cachetime = ') == 1 and
      'msg.cachetime = m_audioSink.GetDelayToStart(' in src,
      'the start message has a delay that GetStartDelay() does not know of')
# and to the time that the message has: the one of the frame in hand, not the one that comes after it
check('the delay is told to the time of the message', bool(re.search(
      r'msg\.cachetime = m_audioSink\.GetDelayToStart\(audioframe\.duration \*\s*'
      r'static_cast<double>\(audioframe\.framesOut\) /\s*audioframe\.nb_frames\);\s*msg\.timestamp =\s*'
      r'\(audioframe\.hasTimestamp \|\| m_hasAudioTimestamp\) \? audioframe\.pts : DVD_NOPTS_VALUE;', src)),
      'the frame whose time it tells is counted before it: every start and every seek is a frame ahead')

print('VPAUDIO-SRC %s' % ('PASSED' if fails == 0 else 'FAILED'))
sys.exit(1 if fails else 0)
