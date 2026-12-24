#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# settle_src_check.py <kodi tree>: in the source of the projector control (1.3, list point 58), what the host test of
# ProjectorPolicy.h (projector_settle_test.cpp) cannot run: that the control feeds the output's mode to its signal
# follower, that a failed talk is first asked whether it is one to try again quietly (before it is counted or said),
# that a command's refusal is CommandRefused(), that the next talk waits for the gap after the last one, and that the
# window system gives the mode of the output. Prints "ok/FAIL" per check and "SETTLE-SRC PASSED" or "... FAILED (n)".
import re, sys

tree = sys.argv[1]
fails = 0


def check(ok, what):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + what)
    if not ok:
        fails += 1


def body(text, head):
    m = re.search('^' + re.escape(head) + r'.*?^\}\n', text, re.S | re.M)
    return m.group(0) if m else ''


pc = open(tree + '/xbmc/network/ProjectorControl.cpp').read()
tick = body(pc, 'void CProjectorControl::Tick()')
send = body(pc, 'void CProjectorControl::Send(')
failed = body(pc, 'void CProjectorControl::Failed(')
test = body(pc, 'std::string CProjectorControl::RunTest(')
check(bool(tick) and bool(send) and bool(failed) and bool(test), 'Tick(), Send(), Failed() and RunTest() found')
check(re.search(r'm_signal\.Update\(now, kind, fed\.mode\)', tick) is not None,
      'Tick() gives the signal follower the mode of the output')
check(re.search(r'now >= m_retryAt\)\s*\n\s*\{[^{}]*EndTalk\(\);\s*\n\s*if \(now >= m_talkAfter\)\s*\n\s*Send\(', tick) is not None and
      tick.count('Send(') == 1,
      'Tick() sends nothing before the gap after the last talk')
check('const TalkEnd end(*this);' in send and 'const TalkEnd end(*this);' in test,
      'Send() and the test of the connection set the gap when their talk ends')
check(re.search(r'const bool settling = m_signal\.Settling\(Now\(\)\);', send) is not None and
      len(re.findall(r'Failed\([^;]*,\s*settling\);', send)) == 5,
      'Send() knows whether its talk began while the output settled, and gives it to each of its five failures')
check(re.search(r'CommandRefused\(r\.failure, settling\)', send) is not None,
      'a command refused is CommandRefused() (one not answered while the output settled is sent again)')
q = failed.find('QuietRetry(result.failure, settling)')
check(q >= 0 and q < failed.find('m_failures++') and q < failed.find('Notify(') and
      q < failed.find('m_blocked = true'),
      'Failed() asks QuietRetry() before it counts a failure, blocks or gives a notice')
check(re.search(r'QuietRetry\(result\.failure, settling\)\)\s*\{\s*m_retryAt = Now\(\) \+ SETTLE_RETRY_SECONDS;', failed)
      is not None, 'a talk tried again quietly is tried again SETTLE_RETRY_SECONDS later, not after RetryAfter()')
pol = open(tree + '/xbmc/network/ProjectorPolicy.h').read()
m1 = re.search(r'constexpr double SETTLE_SECONDS = ([0-9.]+);', pol)
m2 = re.search(r'constexpr double SETTLE_RETRY_SECONDS = ([0-9.]+);', pol)
check(bool(m1 and m2) and float(m1.group(1)) >= 13.0 and float(m2.group(1)) < 5.0,
      'the output settles for longer than a JVC was seen to lock onto a signal (13 s), and is asked again sooner than '
      'after a failure (5 s)')
win = open(tree + '/xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp').read()
check(re.search(r'PROJECTOR::FeedSignal\([^;]*m_nWidth, m_nHeight, m_fRefreshRate\)\);', win, re.S) is not None,
      'the window system gives the mode of the output with the signal')
print('SETTLE-SRC FAILED (%d)' % fails if fails else 'SETTLE-SRC PASSED')
sys.exit(1 if fails else 0)
