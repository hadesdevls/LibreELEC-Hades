# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The other direction of each check of run-hades-tv.sh: one exact edit that takes out what a check protects, the test that
# must fail then, and the failed checks that it may have (an ERE; SANITIZER: a report of one).
#   mutants.py list <test>            the names of the mutants of a test
#   mutants.py own <name>             the ERE
#   mutants.py apply <name> <tree>    makes the edit in a tree with package/, near/, kodi/ and skin/
import sys

S = 'package/sources/'
U = 'package/system.d/hades-tv@.service'
K = 'kodi/xbmc/network/'
A = 'kodi/xbmc/application/'
MUTANTS = {
    # name: (test, file, text, in its place, failed checks)
    'lists-without-end': ('words', S + 'json.c', '#define MOST_DEPTH 24', '#define MOST_DEPTH 240', '^FAIL: lists inside lists'),
    'a-number-of-any-size': ('words', S + 'json.c', '    if ((number = number * 10 + (*at - \'0\')) > 100000)\n      return false;\n', '    number = number * 10 + (*at - \'0\');\n', 'SANITIZER'),
    'half-of-a-number': ('words', S + 'json.c', "  if (*at && *at != '.')\n    return false;\n", '', '^FAIL: a number: "(8 0|0x10)"'),
    'the-first-that-starts-so': ('words', S + 'json.c', 'name.length == length && memcmp', 'name.length >= length && memcmp', '^FAIL: (a|payload/settings/pictureMod): '),
    'a-question-of-any-size': ('words', S + 'wire.c', '(length > 125 || !(f[0] & 0x80))', '!(f[0] & 0x80)', 'SANITIZER'),
    'a-frame-of-any-size': ('words', S + 'wire.c', 'length > MOST_ANSWER - 16 - joined || ', '', '^FAIL: one longer than any, at once'),
    'bits-of-nobody': ('words', S + 'wire.c', 'if (f[0] & 0x70 || ', 'if (', '^FAIL: bits that nobody agreed on'),
    'turned-bytes-of-the-other': ('words', S + 'wire.c', 'f[1] & 0x80 || ', '', '^FAIL: one with its bytes changed'),
    'a-text-of-any-frame': ('words', S + 'wire.c', 'if (what != (open ? 0 : 1))', 'if (what > 2)', '^FAIL: (bytes and no text|what goes on with nothing)'),
    'parts-that-do-not-end': ('words', S + 'wire.c', "    if (body[at] != '\\r' || body[at + 1] != '\\n')\n      return -1;\n", '', '^FAIL: a part with another end'),
    'more-than-it-said': ('words', S + 'wire.c', '      whole = (size_t)says;\n', '', '^FAIL: (with its length|its length in small letters|with nothing)'),
    'a-message-of-any-size': ('words', S + 'google.c', '  if (length > (uint64_t)(end - *at))\n    return -1;\n', '', '^FAIL: longer than there is'),
    'numbers-without-end': ('words', S + 'google.c', '*at < end && shift < 64', '*at < end', 'SANITIZER'),
    'louder-than-it-goes': ('words', S + 'google.c', 'if (most > 0 && most <= 1000 && now <= most)', 'if (most > 0)', '^FAIL: messages changed at random'),
    'any-code': ('words', S + 'google.c', '  return good && out[0] == number_of[0];', '  return good;', '^FAIL: one that was not copied well'),
    'a-key-of-another': ('words', S + 'google.c', 'if (key && certificate && X509_check_private_key(certificate, key) == 1)', 'if (key && certificate)', '^FAIL: one that was changed'),
    'names-past-the-end': ('words', S + 'look.c', '    if (size > (size_t)(end - at))\n      return false;\n', '', 'SANITIZER'),
    'fridges': ('words', S + 'look.c', 'if (strcasestr(maker, MAKERS[i].maker) && (', 'if (strcasestr(maker, MAKERS[i].maker) || (', '^FAIL: (Fridge|LG Soundbar|TCL Roku TV|TV|webOS): '),
    'a-name-of-two-words': ('words', S + 'look.c', '    if (*c <= 0x20 || *c > 0x7e)\n      found->id[0] = 0;\n', '    ;\n', '^FAIL: who there is, changed at random'),
    'a-block-that-is-full': ('words', S + 'lg.c', "  if (n % 16 == 0)\n    plain[n++] = ' ';\n", '', '^FAIL: one that fills its block'),
    'answers-of-another-code': ('words', S + 'lg.c', '    if (*c < 0x20 || *c > 0x7e)\n      return false;\n', '    ;\n', '^FAIL: with what is no text in it'),

    'told-before-it-is-known': ('brands', S + 'wire.c', 'return *pin && strcmp(pin, w->pin) != 0 ? "changed" : NULL;', 'return NULL;', '^FAIL: (one with another certificate|nor is one that nobody|samsung with another certificate)'),
    'told-without-being-known': ('brands', S + 'hades-tv.c', 'if (!g_tv.pin[0] && brand != &SONY && brand != &ROKU)', 'if (false)', '^FAIL: nor is one that nobody has seen'),
    'believes-its-yes': ('brands', S + 'lg.c', 'return wrong ? wrong : until_it_is(tv, name, value, until);', 'return wrong;', '^FAIL: one that says yes and does nothing'),
    'over-the-user': ('brands', S + 'hades-tv.c', '  if (strcmp(now, ours) != 0)\n    return "touched";\n', '', '^FAIL: what (somebody else changed|is given back)'),
    'in-another-mode': ('brands', S + 'hades-tv.c', '    return "elsewhere";\n', '    ;\n', '^FAIL: what somebody else changed'),
    'tried-without-a-code': ('brands', S + 'lg.c', 's->numbers[i].may = g_writes || tv->code[0];', 's->numbers[i].may = true;', '^FAIL: (and what it does not take|a code that is wrong)'),
    'words-that-it-has-not': ('brands', S + 'lg.c', 'if (g_writes || written(one))', 'if (true)', '^FAIL: (only the modes that IP Control|a mode that it has no word for)'),
    'past-its-most': ('brands', S + 'hades-tv.c', ' || number < s->numbers[i].low || number > s->numbers[i].high)', ')', '^FAIL: backlight (101|-1)'),
    'the-key-is-asked-for-again': ('brands', S + 'lg.c', '|| !asks)\n      return asks ? "refused" : "key";', '|| false)\n      return asks ? "refused" : "key";', '^FAIL: one that does not know this PC'),
    'hangs-up-as-it-is-asked': ('brands', S + 'hades-tv.c', '  if (brand->heard && g_tv.wire.fd >= 0)\n    brand->heard(&g_tv);\n  if (brand->heard && g_tv.wire.fd < 0', '  if (brand->heard && g_tv.wire.fd < 0', '^FAIL: it hung up(,| as it was asked)'),
    'the-screen-with-its-sound': ('brands', S + 'lg.c', '{\\"standbyMode\\":\\"active\\"}', '{\\"standbyMode\\":\\"passive\\"}', '^FAIL: (its screen is off|and it says so|and it is lit|a screen that|a key of before|and it is known|.*lg)'),
    'asks-its-owner-for-more': ('brands', S + 'lg.c', 'asks || marked ?', 'true ?', '^FAIL: (a key of before|and it is known)'),
    'a-screen-that-stays-on': ('brands', S + 'lg.c', '      return "ignored";\n    wait_ms(150);\n  }\n  return wrong;', '      break;\n    wait_ms(150);\n  }\n  return wrong;', '^FAIL: a screen that says yes'),
    'dark-without-a-word': ('brands', S + 'lg.c', 's->words[PANEL].has = !wrong;', 's->words[PANEL].has = true;', '^FAIL: one that does not say whether'),
    'the-saving-of-another': ('brands', S + 'sony.c', '{"on-low", "low"}', '{"on-low", "off"}', '^FAIL: (its panel, with|and it has the saving|one without it|its panel alone)'),
    'nobody-is-there': ('brands', S + 'google.c', '        put_message(&m, 9, &inside);\n        return tell(w, &m, until);\n', '        put_message(&m, 9, &inside);\n        break;\n', '^FAIL: it is told that there is still somebody'),

    'any-address': ('faults', S + 'hades-tv.c', ' || !home(to.s_addr))', ')', '^FAIL: (203|127|8|224)[.0-9]* is no address of a home'),
    'waits-for-ever': ('faults', S + 'hades-tv.c', '#define MS_TO_OPEN 9000', '#define MS_TO_OPEN 20000', '^FAIL: one that says nothing'),
    'waits-for-the-connection': ('faults', S + 'wire.c', '#define MS_TO_CONNECT 1500', '#define MS_TO_CONNECT 6000', '^FAIL: nobody at that address'),
    'stays-without-the-player': ('faults', S + 'wire.c', '    if (both[1].revents)\n      gone();\n', '', '^FAIL: .*(without the player|it ends with the player|while its owner thinks|at once)'),
    'a-key-that-ends-the-text': ('faults', S + 'hades-tv.c', ' || !is_key(g_tv.key)))', '))', "^FAIL: a key with what is not of a key"),

    'twice-each': ('seek', S + 'look.c', 'if (said(address) || g_saidCount == MOST_ANSWERS)', 'if (g_saidCount == MOST_ANSWERS)', '^FAIL: who there is'),
    'not-those-of-google': ('seek', S + 'look.c', 'strcmp(name, "_androidtvremote2") == 0', 'strcmp(name, "_androidtvremote") == 0', '^FAIL: who there is'),
    'only-one-that-says-itself': ('seek', S + 'hades-tv.c', '    if (!g_there)\n      knock(g_tv.address);\n', '', '^FAIL: one (that|of LG that) does not say itself'),

    'no-addresses': ('shut', S + 'hades-tv.c', 'SCMP_A0(SCMP_CMP_EQ, AF_NETLINK, 0)', 'SCMP_A0(SCMP_CMP_EQ, AF_INET, 0)', '^FAIL: (who there is|for as long|and nobody|seeking|looking|the one at|one that does not|one of LG that|one that is no)'),
    'no-filter': ('filter', S + 'hades-tv.c', '  good = good && seccomp_load(filter) == 0;\n', '', '^FAIL: '),
    'any-socket': ('filter', S + 'hades-tv.c', 'SCMP_SYS(socket), 1, SCMP_A0(SCMP_CMP_EQ, AF_INET, 0))', 'SCMP_SYS(socket), 0)', '^FAIL: (a socket of this system|one of IPv6|one that sees)'),
    'memory-to-run': ('filter', S + 'hades-tv.c', 'SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),\n                                  SCMP_A3(',
                      'SCMP_SYS(mmap), 1,\n                                  SCMP_A3(', '^FAIL: memory to run'),
    'files-as-memory': ('filter', S + 'hades-tv.c', 'SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),\n                                  SCMP_A3(SCMP_CMP_MASKED_EQ, MAP_ANONYMOUS, MAP_ANONYMOUS))',
                        'SCMP_SYS(mmap), 1, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0))', '^FAIL: a file as memory'),

    # the player's side
    'no-modes-to-choose': ('player', K + 'TvLink.cpp', '    mode->choices = ModesNow(state);\n', '    ;\n', '^FAIL: (how it is|the modes to choose from)'),
    'the-modes-of-another-kind': ('player', K + 'TvPlan.h', '  if (tv.kind != Kind::NONE)\n    return tv.modes[static_cast<size_t>(tv.kind)];\n', '', '^FAIL: the modes to choose from'),
    'a-value-out-of-its-place': ('player', K + 'TvLink.cpp', ' || n.low > n.now || n.now > n.high)', ')', '^FAIL: (nonsense: number volume|at random)'),
    'any-input': ('player', K + 'TvLink.cpp', ' &&\n           (state.input == 0 || state.input == NO_HDMI || IsHdmi(state.input))', '', '^FAIL: (nonsense: input|at random)'),
    'anybody-is-a-brand': ('player', K + 'TvLink.cpp', 'if (!IsBrand(brand) || !IsAddress(address) || !IsId(id)', 'if (!IsAddress(address) || !IsId(id)', '^FAIL: nobody that cannot be: found denon'),
    'marks-in-its-id': ('player', K + 'TvLink.cpp', " && c != '[' && c != ']'", '', '^FAIL: nobody that cannot be'),
    'a-key-of-two-lines': ('player', K + 'TvLink.cpp', ' || !IsKey(tv.pin) || !IsKey(tv.key) ||\n      !IsKey(word(tv.code)))', ')', '^FAIL: (it is not opened|and nothing is said)'),
    'a-value-of-two-lines': ('player', K + 'TvLink.cpp', 'if (!known || !IsName(value))', 'if (!known)', '^FAIL: (not set|not done|its input is|and that is all)'),
    'a-code-of-two-lines': ('player', K + 'TvLink.cpp', '(IsName(code) ? code : "-")', 'code', '^FAIL: is not told as it is'),
    'another-one-at-that-address': ('player', K + 'TvLink.cpp', 'found.address != address ? "nonsense" : wrong', 'false ? "nonsense" : wrong', '^FAIL: another one is not it'),
    'the-pc-waits': ('player', K + 'TvLink.cpp', 'std::min(until, m_endBy)', 'until', '^FAIL: the PC goes'),
    'half-of-one': ('player', K + 'TvPlan.h', '  if (kept.brand.empty() || kept.address.empty() || kept.pin.empty() || kept.key.empty())\n    return {};\n', '', '^FAIL: (no half of a television|a file changed at random)'),
    'any-name-in-the-file': ('player', K + 'TvPlan.h', '          (!c.in.empty() && !IsName(c.in)) || !IsName(c.before) || !IsName(c.ours))', '          false)', '^FAIL: (no half of a television|a file changed at random)'),
    'everybody-reads-it': ('player', K + 'TvStore.cpp', 'O_NOFOLLOW, 0600)', 'O_NOFOLLOW, 0644)', '^FAIL: (only its owner|also where others)'),
    'reads-what-it-is-pointed-at': ('player', K + 'TvStore.cpp', 'O_RDONLY | O_CLOEXEC | O_NOFOLLOW', 'O_RDONLY | O_CLOEXEC', '^FAIL: nor reads it'),
    'writes-where-it-is-pointed-at': ('player', K + 'TvStore.cpp', '  unlink(next.c_str());\n  const int fd = open(next.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);',
                                      '  const int fd = open(next.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);', '^FAIL: (it does not write over|only its owner|also where|and it takes its place)'),
    'another-input': ('player', K + 'TvPlan.h', 'IsHdmi(input) && tv.input == input;', 'IsHdmi(input);', '^FAIL: (nothing is touched|it goes off with|not while it shows something else)'),
    'no-way-back': ('player', K + 'TvPlan.h', '    if (!hasMode && !may(mode))', '    if (false)', '^FAIL: (it stays in it|that goes back)'),
    'the-older-one-wins': ('player', K + 'TvPlan.h', 'has != changes.end() && has->ours == there ? has->before : there', 'has != changes.end() ? has->before : there', '^FAIL: (a brightness of the user.s is found|evening)'),
    'what-it-had-is-lost': ('player', K + 'TvPlan.h', 'hasMode && ours->ours == mode ? ours->before : mode', 'mode', '^FAIL: (and all of that goes back|evening|another wish)'),
    'only-in-the-menus-mode': ('player', K + 'TvPlan.h', ' && c.in == mode &&\n        (leaves ||', ' &&\n        (leaves ||', '^FAIL: '),
    'the-users-is-stray': ('player', K + 'TvPlan.h', ' && std::to_string(now->now) == c.before)', ')', '^FAIL: what is not of the film'),
    'a-trial-is-what-it-was': ('player', K + 'TvPlan.h', '      has->ours = t.ours;\n', '      *has = t;\n', '^FAIL: what is left of a trial'),
    'the-light-is-forgotten': ('player', K + 'TvPlan.h', ' || !kept.panel.empty();', ';', '^FAIL: a panel that is dark is owed'),
    'the-panel-of-another': ('player', K + 'TvPlan.h', 'return IsOurs(tv, input) && panel && panel->may', 'return panel && panel->may', '^FAIL: not while it shows something else'),
    'the-remote-lights-nothing': ('player', K + 'TvPlan.h', 'return dark ? PanelStep::USER : PanelStep::FORGET;', 'return PanelStep::FORGET;', '^FAIL: whoever lights it'),
    'a-dark-panel-is-lit': ('player', K + 'TvPlan.h', ' && panel->now != PANEL_OFF ? PanelStep::OFF', ' ? PanelStep::OFF', "^FAIL: one that is dark already"),
    'never-tired': ('player', K + 'TvPlan.h', 'std::clamp(failures - 1, 0,', 'std::clamp(0, 0,', '^FAIL: one that does not answer is tried'),

    'on-by-default': ('wires', 'kodi/system/settings/settings.xml', 'label="66420" help="67714">\n        <requirement>HAVE_GBM</requirement>\n        <dependencies>\n          <dependency type="visible" setting="videoscreen.hadestvbrand" operator="!is" />\n        </dependencies>\n        <level>1</level>\n        <default>false',
                      'label="66420" help="67714">\n        <requirement>HAVE_GBM</requirement>\n        <dependencies>\n          <dependency type="visible" setting="videoscreen.hadestvbrand" operator="!is" />\n        </dependencies>\n        <level>1</level>\n        <default>true', '^FAIL: poweron: as it always was'),
    'the-panel-is-not-told': ('wires', A + 'ApplicationPowerHandling.cpp', '    TV::PictureIsDark(false);\n', '', '^FAIL: its panel'),
    'dark-and-then-written': ('wires', K + 'TvControl.cpp', '      const std::string wrong = m_link.Put(PANEL, PANEL_OFF, m_tv);\n', '', '^FAIL: what its panel had'),
    'never-told-of-the-end': ('wires', A + 'ApplicationPlayer.cpp', '  TV::FilmEnds();\n', '', '^FAIL: it is told that a film ends'),
    'sleeps-at-once': ('wires', A + 'ApplicationMessageHandling.cpp', 'TV::HoldPower(TMSG_SUSPEND) || ', '', '^FAIL: (suspend: the television|and only then)'),
    'off-with-a-restart': ('wires', A + 'ApplicationMessageHandling.cpp', '    case TMSG_RESET:\n', '    case TMSG_RESET:\n      if (TV::HoldPower(TMSG_RESET))\n        break;\n', '^FAIL: and only then'),
    'before-the-network': ('wires', 'kodi/xbmc/powermanagement/PowerManager.cpp', '  TV::PcWoke();\n', '', '^FAIL: it is turned on once'),
    'a-key-for-two': ('wires', A + 'Application.cpp', 'action.GetID() != ACTION_VOLUME_SET && TV::', 'TV::', '^FAIL: its keys go'),
    'no-way-in-from-the-sound': ('wires', 'kodi/xbmc/video/dialogs/GUIDialogAudioSettings.cpp', '    AddButton(groupAudio, SETTING_AUDIO_HADES_TV, 67704, SettingLevel::Basic);\n', '    ;\n', '^FAIL: it opens from the audio settings'),
    'forgets-it-with-kodi': ('wires', K + 'TvControl.cpp', '  m_owes = Owes(m_kept);\n  // (which rows', '  // (which rows', '^FAIL: what a film left changed'),
    'a-trial-out-of-sight': ('wires', 'kodi/xbmc/dialogs/GUIDialogHadesTv.cpp', 'NOTHING, true, 67753', 'NOTHING, false, 67753', '^FAIL: what is on trial has'),
    'rows-of-before': ('wires', K + 'TvDialog.cpp', '    ConnectTo(*found);\n  done();\n', '    ConnectTo(*found);\n', '^FAIL: the settings show the rows'),
    'over-the-film': ('wires', 'skin/Includes_SettingsDialog.xml', ' | Window.IsActive(hadestv)', '', '^FAIL: Hades: at the side'),
    'under-the-player': ('wires', 'kodi/addons/skin.estuary/xml/VideoOSD.xml', ' | Window.IsVisible(hadestv)', '', '^FAIL: Estuary: the player controls'),
    'says-where-it-is': ('wires', K + 'TvControl.cpp', '"Television: {}: it answers", m_kept.brand', '"Television: {}: it answers", m_kept.address', '^FAIL: the log has nothing'),

    'no-room-to-start': ('vm', U, 'TasksMax=4\n', 'TasksMax=2\n', '^FAIL: '),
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
