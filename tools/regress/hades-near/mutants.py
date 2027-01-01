# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The other direction of each check of run-hades-near.sh: one exact edit that takes out what a check protects, the test that
# must fail then, and the failed checks that it may have (an ERE; SANITIZER: a report of one).
#   mutants.py list <test>            the names of the mutants of a test
#   mutants.py own <name>             the ERE
#   mutants.py apply <name> <tree>    makes the edit in a tree with package/, and kodi/
import sys

S = 'package/sources/'
U = 'package/system.d/hades-near@.service'
L = 'kodi/xbmc/network/ReceiverLink.cpp'
H = 'kodi/xbmc/network/HelperLink.cpp'
P = 'kodi/xbmc/network/ReceiverPlan.h'
MUTANTS = {
    # name: (test, file, text, in its place, failed checks)
    'surround-is-plus': ('words', S + 'formats.c', '" DD+ ", " D+ "', '" DD+", " D+ "', '^FAIL: Dolby Audio-DD[+]DSUR'),
    'any-dolby-is-digital': ('words', S + 'brands.c', '    heard->format = UNKNOWN;\n  if (power && heard->standby)', '    heard->format = DD;\n  if (power && heard->standby)',
                             '^FAIL: Anthem says Dolby and no more'),
    'short-rates': ('words', S + 'formats.c', '{{44, 44100}, {88, 88200}', '{{44, 44000}, {88, 88200}', '^FAIL: 44: '),
    'text-turned-around': ('words', S + 'formats.c', '(code >= 0x2028 && code <= 0x202e)', '(code >= 0x2028 && code <= 0x202d)', '^FAIL: (text [0-9]+: a|what is made of a broken)'),
    'half-of-a-pair': ('words', S + 'formats.c', ' || (code >= 0xd800 && code < 0xe000))', ')', '^FAIL: (text [0-9]+|what is made of a broken)'),
    'marks-of-the-player': ('words', S + 'formats.c', "else if (one[0] == '[' || one[0] == ']')", "else if (one[0] == '[' && one[0] == ']')", '^FAIL: text [0-9]+: '),
    'past-the-end-of-a-letter': ('words', S + 'formats.c', 'c > 0xf4 || length < size)', 'c > 0xf4)', 'SANITIZER'),
    'eiscp-of-any-size': ('words', S + 'brands.c', 'data < 5 || data > 8192)', 'data < 5)', 'SANITIZER'),
    'eiscp-head-of-any-size': ('words', S + 'brands.c', 'head < 16 || head > 64 || ', '', 'SANITIZER'),
    'half-a-packet': ('words', S + 'brands.c', 'if (left < head + data)', 'if (left < head)', 'SANITIZER'),
    'lists-without-end': ('words', S + 'brands.c', 'if (++j->depth > 8)', 'if (++j->depth > 800)', '^FAIL: lists inside lists'),
    'another-format': ('words', S + 'brands.c', 'strcmp(in, "audio") == 0 && strcmp(name, "format") == 0', 'strcmp(name, "format") == 0', '^FAIL: a format that is not the sound'),
    'second-zone': ('words', S + 'brands.c', 'if (a[1] != 1 || a[2] > 0x44)', 'if (a[2] > 0x44)', "^FAIL: an answer of Arcam's second zone"),
    'command-out-of-the-table': ('words', S + 'brands.c', 'if (a[1] != 1 || a[2] > 0x44)', 'if (a[1] != 1)', 'SANITIZER'),
    'tenth-speaker': ('words', S + 'brands.c', 'static const enum speaker PLACES[9] = {FL, FR, FC, LFE, SL, SR, BL, BR, BC};',
                      'static const enum speaker PLACES[10] = {FL, FR, FC, LFE, SL, SR, BL, BR, BC, TFL};', '^FAIL: Denon, TrueHD with Atmos'),
    'buttons-are-modes': ('words', S + 'brands.c', ' && !starts(line, "MSQUICK") && !starts(line, "MSSMART")', '', "^FAIL: Denon's buttons"),
    'something-that-it-sets': ('words', S + 'brands.c', 'Q("PW?\\r")', 'Q("PWON\\r")', '^FAIL: denon: something that is no question'),
    'another-address': ('words', S + 'seek.c', ' || said.s_addr != from)', ')', '^FAIL: (to another address|to the Internet)'),
    'a-name-that-starts-like-it': ('words', S + 'seek.c', "    for (n = 0; at < end && *at > 0x20", "    while (at < end && *at != '/' && *at > 0x20)\n      ++at;\n    for (n = 0; at < end && *at > 0x20",
                                   '^FAIL: (to a name that starts|with an @)'),
    'not-a-home': ('words', S + 'seek.c', 'a >> 20 == 0xac1', 'a >> 24 == 0xac', '^FAIL: 172[.](15|32)[.]0[.]1'),
    'bars-with-no-hdmi': ('words', S + 'seek.c', '    if (!bar)\n      return false;\n', '', '^FAIL: a Sonos with no HDMI'),

    'stays-connected': ('answers', S + 'hades-near.c', '  while (how == MORE && !over)', '  while (!over)', '^FAIL: ([a-z]+ in little time|one that is off)'),
    'all-at-once': ('answers', S + 'brands.c', 'Q("SYSMI ?\\r"),', 'Q("SYSMI ?\\rZM?\\r"),', '^FAIL: denon: what it is asked'),
    'older-ones-are-silent': ('answers', S + 'hades-near.c', " && !heard.said[0] && !heard.mode[0] && heard.format == UNKNOWN", '', '^FAIL: an older one'),

    'any-address': ('faults', S + 'hades-near.c', ' || !home(to.s_addr))', ')', '^FAIL: denon (203|127)'),
    'waits-for-ever': ('faults', S + 'hades-near.c', '#define MS_FOR_ALL 4000', '#define MS_FOR_ALL 40000', '^FAIL: one that never ends'),
    'waits-for-the-connection': ('faults', S + 'hades-near.c', '#define MS_TO_CONNECT 2000', '#define MS_TO_CONNECT 9000', '^FAIL: nobody at that address'),
    'stays-without-the-player': ('faults', S + 'hades-near.c', '  if (player->revents)\n    _exit(0);', '  (void)player;', '^FAIL: it ends with the player'),
    'more-than-there-is-room-for': ('faults', S + 'hades-near.c', 'recv(fd, g_answer + got, sizeof g_answer - got, 0)', 'recv(fd, g_answer + got, sizeof g_answer, 0)', '^FAIL: '),
    'a-line-of-any-length': ('faults', S + 'hades-near.c', 'for (int n = 0; n < MOST_LINE; ++n)', 'for (int n = 0; ; ++n)', '^FAIL: a line that is none'),

    'as-many-times-as-addresses': ('seek', S + 'seek.c', '    if (there)\n      continue;\n', '', '^FAIL: (once in each network|what it asks all|ten at once|and nobody out)'),
    'asks-once': ('seek', S + 'seek.c', 'if (asked < 3 && ', 'if (asked < 1 && ', '^FAIL: what it asks all, more than once'),
    'out-of-the-home': ('seek', S + 'seek.c', '    if (!home(own.sin_addr.s_addr))\n      continue;\n', '', '^FAIL: and nobody out of the home'),
    'twice-each': ('seek', S + 'seek.c', '    if (g_said[i] == address)\n      return;\n', '    if (g_said[i] == address)\n      break;\n', '^FAIL: (who there is, each one once|ten at once)'),
    'only-one-kind': ('seek', S + 'seek.c', 'for (size_t k = 0; k < 2; ++k)', 'for (size_t k = 0; k < 1; ++k)', '^FAIL: (who there is|what it asks all)'),
    'no-pioneer': ('seek', S + 'seek.c', "iscp[17] = 'p';", "iscp[17] = 'x';", '^FAIL: who there is'),

    'no-addresses': ('shut', S + 'hades-near.c', 'SCMP_A0(SCMP_CMP_EQ, AF_NETLINK, 0)', 'SCMP_A0(SCMP_CMP_EQ, AF_INET, 0)', '^FAIL: (looking for them|who there is|for as long|each page|what it asks|once in each|nobody|ten at once)'),
    'no-filter': ('filter', S + 'hades-near.c', '  good = good && seccomp_load(filter) == 0;\n', '', '^FAIL: (asking|looking): '),
    'any-socket': ('filter', S + 'hades-near.c', 'SCMP_SYS(socket), 1, SCMP_A0(SCMP_CMP_EQ, AF_INET, 0))', 'SCMP_SYS(socket), 0)', '^FAIL: looking: (a socket of this system|one of IPv6|one that sees)'),
    'sent-to-another': ('filter', S + 'hades-near.c', 'SCMP_SYS(sendto), 1, SCMP_A4(SCMP_CMP_EQ, 0, 0))) == 0', 'SCMP_SYS(sendto), 0)) == 0', '^FAIL: asking: send it to another'),
    'memory-to-run': ('filter', S + 'hades-near.c', 'SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),\n                                  SCMP_A3(',
                      'SCMP_SYS(mmap), 1,\n                                  SCMP_A3(', '^FAIL: (asking|looking): memory to run'),

    # the player's side
    'longer-than-any': ('player', H, 'if (m_have.size() > m_most || m_fd < 0)', 'if (m_fd < 0)', '^FAIL: a line without end'),
    'marks-in-its-labels': ('player', H, " || first == '[' || first == ']'", '', '^FAIL: (nonsense: hades-near 1|nobody that cannot be|at random)'),
    'turned-around-there': ('player', H, '(code >= 0x2028 && code <= 0x202e) ||\n', '', '^FAIL: nonsense: hades-near 1'),
    'overlong-letters': ('player', H, 'first < 0xc2', 'first < 0x80', '^FAIL: (nonsense: hades-near 1|at random)'),
    'any-format': ('player', L, '  if (std::ranges::find(FORMATS, format) == FORMATS.end())\n    return false;\n', '', '^FAIL: (nonsense: hades-near 1|at random)'),
    'the-same-speaker-twice': ('player', L, ' ||\n          std::ranges::find(heard.speakers, name) != heard.speakers.end()', '', '^FAIL: (nonsense: hades-near 1|at random)'),
    'half-an-answer-kept': ('player', L, '  if (wrong.empty())\n    heard = std::move(read);', '  heard = std::move(read);', '^FAIL: (nonsense: hades-near 1|at random|a text that is too long|error )'),
    'asks-what-it-is-given': ('player', L, '  if (!IsAddress(address))\n    return "address";\n', '', '^FAIL: nothing is (asked|said to the program)'),
    'more-than-anybody-has': ('player', L, ' || ++count > MOST_FOUND', '', '^FAIL: nobody that cannot be'),
    'cannot-be-stopped': ('player', H, '    if (m_stop)\n      return Next::STOPPED;\n', '', '^FAIL: ([.]{3} at once|stopped)'),
    'a-matrix-is-atmos': ('player', P, ' && !Contains(heard.mode, "MATRIX")', '', '^FAIL: sent Dolby Atmos'),
    'digital-is-plus': ('player', P, 'same(is({"ddp", "ddp-atmos", "atmos"}), atmos)', 'same(is({"dd", "ddp", "ddp-atmos", "atmos"}), atmos)', '^FAIL: sent Dolby (Atmos|Digital Plus)'),
    'its-core-is-the-same': ('player', P, 'same(is({"dtshd", "dtshd-hr",', 'same(is({"dts", "dtshd", "dtshd-hr",', '^FAIL: sent DTS'),
    'atmos-is-not-missed': ('player', P, 'sent.objects && !objects ? Told::NO_OBJECTS', 'false ? Told::NO_OBJECTS', '^FAIL: sent (Dolby Atmos|DTS:X)'),
    'takes-the-first-answer': ('player', P, 'if (steady || m_differs >= UNSTEADY)', 'if (true)', '^FAIL: another track'),
    'keeps-the-last-track': ('player', P, '    m_sent = sent;\n    m_known.reset();\n', '    m_sent = sent;\n', '^FAIL: ([.]{3} and it is not shown|another track)'),
    'asks-for-ever': ('player', P, '    if (now - m_seen > SEEN)\n      return std::nullopt;\n', '', '^FAIL: (nobody looks|another receiver starts again)'),
    'tries-as-often': ('player', P, 'EVERY * static_cast<double>(1 << std::min(m_failures, 4))', 'EVERY', '^FAIL: (it is tried less|one that says nothing)'),
    'a-track-asks-again': ('player', P, 'm_next = m_failures ? m_next : now + SETTLES;', 'm_next = now;', '^FAIL: (one that says nothing|another track|and it is asked)'),
    'looks-for-it-always': ('player', P, ' ||\n        now < m_searched + SEARCHES)', ')', '^FAIL: it is looked for once'),
    'waits-to-ask-again': ('player', P, '      m_next = std::min(m_next, std::max(now, m_asked + AGAIN));\n', '      m_next = now + EVERY;\n', '^FAIL: (somebody looks again|a film)'),

    'no-room-to-start': ('vm', U, 'TasksMax=4\n', 'TasksMax=2\n', '^FAIL: (.* says what it hears|it finds who there is|it is its own user|with no privileges|the journal has)'),
    'the-internet': ('vm', U, 'IPAddressDeny=any\n', '', '^FAIL: it does not reach (the Internet|what only this PC reaches)'),
    'its-files': ('vm', U, 'TemporaryFileSystem=/storage:ro ', 'TemporaryFileSystem=', "^FAIL: .*the player's files"),
}


def main():
    how = sys.argv[1]
    if how == 'list':
        print('\n'.join(name for name, m in MUTANTS.items() if m[0] == sys.argv[2]))
    elif how == 'own':
        print(MUTANTS[sys.argv[2]][4])
    else:
        test, name, text, other, own = MUTANTS[sys.argv[2]]
        path = sys.argv[3] + '/' + name
        with open(path, encoding='utf-8', newline='') as f:
            before = f.read()
        if before.count(text) != 1:
            sys.exit('%s: the text of %s is there %d times' % (name, sys.argv[2], before.count(text)))
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(before.replace(text, other))


main()
