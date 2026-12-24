# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The other direction of each check of run-hades-meter.sh: one exact edit that takes out what a check protects, the test
# that must fail then, and the failed checks that it may have (an ERE; SANITIZER: a report of one).
#   mutants.py list <test>            the names of the mutants of a test
#   mutants.py own <name>             the ERE
#   mutants.py apply <name> <tree>    makes the edit in a tree with package/ and argyll/ (patched)
import sys

P = 'package/sources/'
M = 'kodi/measure/'
G = 'tools/regress/hades-meter/codes_gate.py'
MUTANTS = {
    # name: (test, file, text, in its place, failed checks)
    'another-file': ('lists', 'package/package.mk', 'HADES_METER_DRIVERS="i1d3 ', 'HADES_METER_DRIVERS="i1disp i1d3 ',
                     '^FAIL: (the files of ArgyllCMS are|spectro/i1disp)'),
    'number-of-the-table': ('lists', P + 'observer.h', '0.2718079, ', '0.2781079, ', '^FAIL: and each of its values'),
    'meter-not-allowed': ('lists', 'package/udev.d/70-hades-meter.rules', 'ATTR{idProduct}=="0a0b"', 'ATTR{idProduct}=="0a0c"',
                          '^FAIL: its user may open the meters'),
    'not-told-of': ('lists', M + 'Plugged.cpp', '    {"085c:0a0b"', '    {"085c:0a0c"', '^FAIL: the player knows the same ones'),
    'for-everybody': ('lists', 'package/system.d/hades-meter.socket', 'SocketMode=0600', 'SocketMode=0666', '^FAIL: only its socket'),

    'any-source': ('codes', 'packages/graphics/argyll/without_codes.py',
                   """    if sha256(source) != before:
        raise Unexpected(name + ' is not the one that was read')
    done = emptied(source) if name == DRIVER else example(source)
    if sha256(done) != after:
""", '    done = emptied(source) if name == DRIVER else example(source)\n    if False:\n', '^FAIL: (it stops at a driver with a (row more|code changed)|[.]{3} and leaves it)'),
    'one-order': ('codes', G, "[word.to_bytes(4, 'little'), word.to_bytes(4, 'big')]", "[word.to_bytes(4, 'little')]", '^FAIL: .*it finds a code (in a program, the most first|jar in)'),
    'not-inside': ('codes', G, 'DEEP = 6 ', 'DEEP = 0 ', '^FAIL: (--others: it finds a code|the original has them|and in the archive of the sources|an archive that is broken|'
                   'in a file with holes|[.]{3} (in the tests|of every kind|and what comes after))'),
    'the-seam': ('codes', G, 'window = window[-OVERLAP:] + more if more', 'window = more if more', '^FAIL: .*between two parts of what is read'),
    'only-the-last': ('codes', G, "'rev-list', '--objects', ", "'rev-list', '--objects', '--max-count=1', ", '^FAIL: the commits that had them once'),
    'says-it': ('codes', G, '            while name and self.codes.look(', '            while False and self.codes.look(', '^FAIL: (it says no code|in the name of a folder)'),
    'the-holes': ('codes', G, '    if m.issparse():', '    if False:', '^FAIL: [.]{3} of which the holes are not read'),
    'only-old-ones': ('codes', G, '    BROKEN += (zstd.ZstdError,)', '    pass', '^FAIL: [.]{3} (of every kind|and what comes after them)'),
    'a-mark': ('codes', G, 'where or name', "(where or name).split('!')[0]", '^FAIL: in a folder with the mark'),
    'a-yes-anyway': ('codes', G, '1 if found else 2 if closed else 0', '1 if found else 0', '^FAIL: (an archive that is broken|.* is not a yes)'),

    'first-of-two': ('reader', M + 'Codes.cpp', 'if (head == std::string_view::npos || source.find(HEAD, head + 1) != std::string_view::npos)',
                     'if (head == std::string_view::npos)', '^FAIL: two are not read'),
    'the-other-half': ('reader', M + 'Codes.cpp', "' ' + first + ' ' + second + '\\n';", "' ' + second + ' ' + first + '\\n';",
                       '^FAIL: (a table is read|the player reads them)'),
    'for-who-looks': ('reader', M + 'Codes.cpp', 'O_CLOEXEC | O_NOFOLLOW, 0600);', 'O_CLOEXEC | O_NOFOLLOW, 0644);', '^FAIL: [.]{3} for nobody else'),

    # (the first three, and command-for-answer: without the patches of ArgyllCMS)
    'no-room': ('meters', 'argyll/spectro/spydX2.h', 'cinfo[SPYD2024_NOCALIBS]', 'cinfo[SPYDX2_NOCALIBS]', 'SANITIZER'),
    'black-of-red': ('meters', 'argyll/spectro/i1d3.c', 'p->black[i] = (double)t1/6e6;', 'p->black[0] = (double)t1/6e6;',
                     '^FAIL: (i1d3|colormunki)'),
    'by-itself': ('meters', 'argyll/spectro/spydX2.c', '\t\tp->usehl = 1;\n', '\t\tp->usehl = 0;\n', '^FAIL: spyder2024'),
    'spectra-for-all': ('meters', P + 'hades-meter.c', '    return spyder3_sees();', '    return spyder_sees();', '^FAIL: spyder3'),
    'fitted-too': ('meters', P + 'hades-meter.c', 'has_to_end() && (g_meter.can & inst2_ccss))', 'has_to_end())', '^FAIL: spyder3'),
    'covers-nothing': ('meters', P + 'hades-meter.c', '    return BLACK_MUST;', '    return BLACK_NO;', '^FAIL: spyderx'),

    'command-for-answer': ('faults', 'argyll/spectro/colorhug.c', '\tif (se != ICOM_OK && se != ICOM_SHORT)\n', '\tif (0)\n', '^FAIL: colorhug'),
    'any-reading': ('faults', P + 'hades-meter.c', '!value.XYZ_v || !possible(xyz)', '!value.XYZ_v', '^FAIL: '),
    'any-spyder': ('faults', P + 'hades-meter.c', '    if (!(fabs(said - true_one[i]) < 60.0))\n      return false;\n', '',
                   '^FAIL: a spyder[345] whose memory has'),
    'of-any-version': ('faults', 'argyll/spectro/spyd2.c', '\tif (p->dtype == instSpyder3 ? p->hwver != 4 : p->hwver != 7 && p->hwver != 10)\n', '\tif (0)\n',
                       '^FAIL: (a spyder[345] whose memory has [a-z ]*version|spyder3, garbage when it is opened)'),
    'leaves-the-rest': ('faults', P + 'hades-meter.c', 'if (left && !(deadline && has_to_end()))', 'if (left)', '^FAIL: spyder[345]: ends what it reads'),
    'does-not-wait': ('faults', P + 'hades-meter.c', 'id && id->controlled && clock_ms() < until', 'false && clock_ms() < until',
                      '^FAIL: a Spyder 5 whose program'),
    'any-matrix': ('faults', P + 'hades-meter.c', '    if (!(most > 0.0))\n      return false;\n', '', '^FAIL: a spyder3 whose memory has (nothing for|less than)'),
    'any-memory': ('faults', P + 'hades-meter.c', '  if (g_meter.id->driver != METER_I1D3)\n    return true;\n  i1d3* p',
                   '  if (g_meter.id)\n    return true;\n  i1d3* p', '^FAIL: an i1Display whose memory has'),
    'any-code': ('faults', P + 'hades-meter.c', "    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))\n      return false;\n", '',
                 '^FAIL: no codes, '),
    'too-many': ('faults', P + 'hades-meter.c', 'if (count == MOST_CODES || ', 'if (', 'SANITIZER'),
    'none-that-are': ('faults', P + 'hades-meter.c', 'return g_codes ? "locked" : "codes";', 'return "locked";', '^FAIL: (one that asks for a code|no codes, )'),
    'stays': ('faults', P + 'hades-meter.c', '500) > 0 && one.revents;', '500) > 0 && false;', '^FAIL: .*ends when the player goes away'),

    'matrix-of-another': ('corrections', P + 'hades-meter.c', '      return strstr(instrument, "SpyderX2") != NULL;', '      return true;',
                          '^FAIL: spyderx2: a matrix of a '),
    'matrix-of-any': ('corrections', P + 'hades-meter.c', 'strstr(instrument, "Spyder3")', 'strstr(instrument, "Spyder")', '^FAIL: spyder3: a matrix of a '),
    'no-observer': ('corrections', P + 'drivers.c', '    p->base.observer[c] = p->sensitivities ? customObserver[c] : *standard[c];\n', '    ;\n',
                    '^FAIL: spyder[45]: (takes spectra|until another kind)'),
    'one-colour': ('corrections', P + 'correction.c', '  return best > 0.01 ? true :', '  return best >= 0.0 ? true :', '^FAIL: .*: refused'),
    'cut-short': ('corrections', P + 'correction.c', '  if (!next(&t, &word) || !is(&word, "END_DATA"))\n    return fail(why, "it has more',
                  '  if (next(&t, &word) && false)\n    return fail(why, "it has more', '^FAIL: .*: refused'),

    'a-line': ('corrections', P + 'drivers.c', '> 5.01 * (s->spec_n - 1)', '> 5000.0 * (s->spec_n - 1)', '^FAIL: (ccss of every 10 nm|spyder[45]: takes spectra)'),

    'other-light': ('lights', P + 'hades-meter.c', '    known_light_spectra(g_types[which].light, 0, spectra);',
                    '    known_light_spectra((g_types[which].light + 3) % KNOWN_LIGHTS_COUNT, 0, spectra);', '^FAIL: i1Display'),
    'one-display': ('lights', P + 'spectra.c', 'light->lasers ? moves[i % 3] : 0.0', 'light->lasers ? 0.0 * moves[i % 3] : 0.0', '^FAIL: Spyder'),
    'that-kind-alone': ('lights', P + 'hades-meter.c', 'told && i != light ? 0.1 : 1.0', 'told && i != light ? 0.0001 : 1.0', '^FAIL: Spyder: told another'),

    'beyond': ('fuzz', P + 'correction.c', '    if (size - at < SET + (size_t)bands * 8)', '    if (size - at < SET)', 'SANITIZER'),

    'opens': ('filter', P + 'hades-meter.c', '      SCMP_SYS(exit_group),\n', '      SCMP_SYS(exit_group), SCMP_SYS(openat),\n',
              '^FAIL: (open|make) a file'),
    'runs': ('filter', P + 'hades-meter.c', '      SCMP_SYS(exit_group),\n', '      SCMP_SYS(exit_group), SCMP_SYS(execve),\n',
             '^FAIL: run a program'),
    'splits': ('filter', P + 'hades-meter.c', 'SCMP_SYS(clone), 1,\n                                  SCMP_A0(SCMP_CMP_MASKED_EQ, CLONE_THREAD | CLONE_VM, CLONE_THREAD | CLONE_VM)',
               'SCMP_SYS(clone), 0', '^FAIL: another process'),
    'any-request': ('filter', P + 'hades-meter.c', 'SCMP_SYS(ioctl), 1, SCMP_A1(SCMP_CMP_EQ, USB_REQUESTS[i], 0)', 'SCMP_SYS(ioctl), 0',
                    '^FAIL: (write in a terminal|any other request|take another part|change the driver)'),

    'any-number': ('link', M + 'MeterLink.cpp', ' ||\n      !(value >= least && value <= most))', ')', '^FAIL: (one that is|a reading that is not|sixty kinds|1500 programs)'),
    'any-letter': ('link', M + 'MeterLink.cpp', 'return c >= 0x20 && c < 0x7f;', 'return true;', '^FAIL: a name with a letter'),
    'waits-on': ('link', M + 'MeterLink.cpp', '    if (m_cancelled)\n    {\n      // (the', '    if (false)\n    {\n      // (the', '^FAIL: somebody ends it'),
    'forgets': ('link', M + 'MeterLink.cpp', 'wrong.empty() && !file.empty()', 'wrong.empty() && file.empty()', '^FAIL: (it went away|[.]{3} with its kind|[.]{3} and once more when|and once it is)'),
    'loses-it-waiting': ('link', M + 'MeterLink.cpp', '    m_meter = meter;\n', '', '^FAIL: (it is not there yet|and once it is)'),
    'keeps-the-last': ('link', M + 'MeterLink.cpp', '  m_chosen.clear();\n  m_file.clear();\n  m_codes = codes;', '  m_codes = codes;', '^FAIL: opened anew'),
    'tells-anybody': ('link', M + 'MeterLink.cpp', 'std::string wrong = Greet(false);', 'std::string wrong = m_codes.empty() ? Greet(false) : "codes";',
                      '^FAIL: (with them it opens|[.]{3} and once more|one that does not ask|none of them is its own|they are no codes)'),
    'all-alike': ('link', M + 'MeterLink.cpp', '!m_meter.lights && m_types.size() == 1 && ', 'm_types.size() == 1 && ', '^FAIL: spyder4: can be told'),
    'only-once': ('link', M + 'MeterLink.cpp', 'if (wrong != "busy" || m_cancelled)', 'if (true)', '^FAIL: (with them it opens|[.]{3} and once more)'),
    'each-time': ('link', M + 'Plugged.cpp', 'was == before.end() || was->second != name', 'was == before.end() || was->second == name',
                  '^FAIL: (nothing new|one goes|another meter in the same place)'),

    'cold': ('calibration', M + 'Calibration.cpp', 'facts.fade = std::max(Settle(Grey(1.0), {}), facts.rise);', 'facts.fade = 0.2;', '^FAIL: '),
    'backwards': ('calibration', M + 'Calibration.cpp', 'std::log(light) / std::log(signal)', 'std::log(signal) / std::log(light)', '^FAIL: [.]{3} it says what it has'),
    'same-light': ('calibration', M + 'Calibration.cpp', 'm_references.back().light[c] - 1.0) < 0.12', 'm_references.back().light[c] - 1.0) < 12.0',
                   '^FAIL: the (meter falls|brightness is changed)'),
    'always-better': ('calibration', M + 'Calibration.cpp', '  return after.mean < before.mean - ', '  return true || after.mean < before.mean - ',
                      '^FAIL: a display that is right'),
    'right-anyway': ('guide', M + 'GuideWords.cpp', 's.result.before.mean > RIGHT', 's.result.before.mean < 0.0',
                     r'^FAIL: (that a display was right already|hades-web/tests/page/sheets\.json)'),
    'greys-pay': ('calibration', M + 'Calibration.cpp', 'constexpr double GREYS_MAY_COST = 0.3;', 'constexpr double GREYS_MAY_COST = 0.0;',
                  '^FAIL: the greys alone'),
    'believes-all': ('calibration', M + 'Calibration.cpp', '  if (judged.size() < 4)\n    return {};', '  if (judged.size() < 4 || true)\n    return {};',
                     '^FAIL: a colour in twenty that gets to the screen late'),
    'not-proved': ('calibration', M + 'Calibration.cpp', '  if (!m_result.greys)\n    m_result.correction.greys = Greys{};\n', '', '^FAIL: '),
    'to-its-white': ('calibration', M + 'Calibration.cpp', 'constexpr double OWN_CENTRE = 0.5;', 'constexpr double OWN_CENTRE = 0.0;',
                     '^FAIL: [.]{3} [0-9]+ of them are further'),
    'as-the-signal-says': ('calibration', M + 'Calibration.cpp', '  if (m_wanted.ownWhite)\n    m_aim = {', '  if (m_wanted.ownWhite && false)\n    m_aim = {',
                           '^FAIL: SDR, [0-9]+ displays and a meter that cannot say'),
    'its-light-is-right': ('calibration', M + 'Calibration.cpp', '    m_light = std::exp(OWN_CENTRE * light / lit);', '    m_light = 1.0;',
                           '^FAIL: [.]{3} [0-9]+ of them are further'),
    'the-first-light': ('calibration', M + 'Calibration.cpp', 'light[c] *= now[c] / then[c];', 'light[c] *= 1.0;',
                        '^FAIL: a display that warms up'),

    'as-any-other': ('guide', M + 'Guide.cpp', '  wanted.ownWhite = now.Own();\n', '',
                     '^FAIL: ([.]{3} and so does the report|it is kept as what it is|it says how far its greys|by the display itself)'),
    'its-colours-too': ('guide', M + 'Guide.cpp', ' &&\n        !(pressed.number == 2 && Now().Own())', '', '^FAIL: [.]{3} (nor taken from who asks|and nor is how many)'),
    'told-all-the-same': ('guide', M + 'Guide.cpp', '(Now().alike ? unknown : 0)', '0',
                          '^FAIL: ([.]{3} |a file that is not for it|the greys are what is chosen|it is kept as what it is|'
                          'with a correction for it|a Spyder3: the picture is)'),
    'written-as-its-own': ('guide', M + 'Kept.cpp', '!wanted.ownWhite && (keeping.hdr', '(keeping.hdr', '^FAIL: the colours that a Spyder3 sees'),
    'written-late': ('guide', M + 'Kept.cpp', "  if (!shelf.Write(records.Text()))\n    return false;\n  bool good = true;\n  for (const Value& value : after)",
                     '  bool good = true;\n  for (const Value& value : after)', '^FAIL: '),
    'long-and-black': ('guide', M + 'GuideWords.cpp', 'IsSlow(s.meter) ? 67289\n' + ' ' * 59 + ': 67058', '67058', '^FAIL: a Spyder[345]: that its check takes minutes'),
    'another-one': ('guide', M + 'GuideWords.cpp', 's.trouble == "another"', 's.trouble != "absent"',
                    r'^FAIL: (that it is another meter is said|hades-web/tests/page/sheets\.json)'),
    'none-at-first': ('guide', M + 'Guide.cpp', '  Clean();\n  for (bool there = false;; there = true)', '  Clean();\n  Enter(Step::WELCOME);\n  for (bool there = false;; there = true)',
                      r'^FAIL: (\.\.\. from the first moment|[a-z]+ says ")'),
    'by-the-first': ('guide', M + 'Guide.cpp', 'constexpr double SAID = 0.3;', 'constexpr double SAID = 0.0;',
                     '^FAIL: ... and what is left, while it measures'),
    'wakes-another': ('guide', M + 'Kept.cpp', 'keeping.asleep = shelf.Get(LUT_ON) != "true" && !shelf.Get(LutOf(!keeping.hdr)).empty();',
                      'keeping.asleep = false;', '^FAIL: '),
    'any-setting': ('guide', M + 'Kept.cpp', 'at == std::string_view::npos || std::ranges::find(SettingsFor(one.hdr), id) == SettingsFor(one.hdr).end()',
                    'at == std::string_view::npos', '^FAIL: '),
    'something-over-it': ('guide', M + 'Guide.cpp', 'm_world.Alone(step == Step::MEASURING || step == Step::CHECKING);', 'm_world.Alone(false);',
                          '^FAIL: '),
    'lit-while-waiting': ('guide', M + 'Guide.cpp', '  const bool shown = m_playing < 0 || m_world.Show({});', '  const bool shown = true;', '^FAIL: '),
    'no-way-back': ('guide', M + 'Guide.cpp', '        return back || m_quit;\n', '        return m_quit || false;\n', '^FAIL: '),
    'old-keys': ('guide', M + 'Guide.cpp', 'if (m_quit || (screen && screen != m_state.screen))', 'if (m_quit)', '^FAIL: '),
    'leaves-it': ('guide', M + 'Guide.cpp', '  m_meter.Close();\n  m_world.End();\n', '  m_meter.Close();\n', '^FAIL: '),
    'as-if-it-played': ('guide', M + 'Guide.cpp', 'Start(hdr, Step::MODE); m_playing != static_cast<int>(hdr))', 'Start(hdr, Step::MODE); step != Step::MODE)',
                        '^FAIL: a video that does not start, on the way to HDR'),

    'cannot-and-does': ('guide', M + 'GuideWords.cpp', 'return c.can && NameOf(c.does) == name && c.does.text == text;',
                        'return NameOf(c.does) == name && c.does.text == text;', '^FAIL: ... and not what is there to say why'),
    'any-file': ('guide', M + 'GuideWords.cpp', 'return c.can && NameOf(c.does) == name && c.does.text == text;',
                 'return c.can && NameOf(c.does) == name;', '^FAIL: only what is on that screen'),
    'a-line-more': ('guide', M + 'GuideWords.cpp', '"\\n\\n" + w(67042)', '"\\n\\n\\n" + w(67042)',
                    r'^FAIL: (of "|hades-web/tests/page/sheets\.json)'),
    'room-for-four': ('guide', 'kodi/DialogHadesMeter.xml', '<height>226</height>\n\t\t\t\t<label>$INFO[Window.Property(note)]',
                      '<height>210</height>\n\t\t\t\t<label>$INFO[Window.Property(note)]', '^FAIL: (of "|hades-web/tests/page/sheets\\.json)'),
    'always-a-point': ('guide', M + 'GuideWords.cpp', "std::replace(text.data(), end.ptr, '.', mark);", '',
                       r'^FAIL: (its numbers have the mark of the language|hades-web/tests/page/sheets\.json)'),
    'whose-file': ('guide', M + 'Guide.cpp', '"a file of the user"', 'now.file', '^FAIL: a report does not say how somebody named'),
    'given-and-asked': ('guide', M + 'Guide.cpp', 'if (word.starts_with("codes-") && m_world.HasCodes())', 'if (word.empty())',
                        '^FAIL: (... and given from the page|there is no correction of this meter yet|... one that comes from the page is|'
                        'only what is on that screen)'),  # (it stays there, and what comes after is of the next screens)

    'any-kind': ('player', M + 'MeterLink.cpp', 'auto one = has(kind);', 'auto one = has("any");', '^FAIL: (i1d3 on a display of laser, told that it is laser|saying what)'),

    'open-to-all': ('vm', 'package/udev.d/70-hades-meter.rules', 'ATTR{idProduct}=="5020", GROUP="hadesmeter", MODE="0660"',
                    'ATTR{idProduct}=="5020", GROUP="hadesmeter", MODE="0666"', '^FAIL: (i1d3-b: is given to its user|its unit lets it reach nothing)'),
    'sees-the-storage': ('vm', 'package/system.d/hades-meter@.service', 'TemporaryFileSystem=/storage:ro /flash:ro ',
                         'TemporaryFileSystem=/flash:ro ', '^FAIL: its unit lets it reach nothing'),
    'any-device': ('vm', 'package/system.d/hades-meter@.service', 'DevicePolicy=closed\nDeviceAllow=char-usb_device rw\n', '',
                   '^FAIL: its unit lets it reach nothing'),
}

if __name__ == '__main__':
    what, name = sys.argv[1:3]
    if what == 'list':
        print('\n'.join(m for m, about in MUTANTS.items() if about[0] == name))
    elif what == 'own':
        print(MUTANTS[name][4])
    else:
        path = sys.argv[3] + '/' + MUTANTS[name][1]
        source = open(path, encoding='utf-8').read()
        if source.count(MUTANTS[name][2]) != 1:
            sys.exit('%s: the text of the mutant is there %d times' % (name, source.count(MUTANTS[name][2])))
        open(path, 'w', encoding='utf-8').write(source.replace(MUTANTS[name][2], MUTANTS[name][3]))
