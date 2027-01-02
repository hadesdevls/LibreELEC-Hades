# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# docs/phone-protocol.md is what somebody who writes an app goes by: its tables are made here of the source of the player,
# and this fails where they are not the same. It fails too where an order that 3.0 had is another one now: an app that was
# written for that Hades would do something else with this one.
#   contract_check.py <Kodi tree> <hades-web.c> <phone-protocol.md> [--write]
import os
import re
import sys

tree, porter, document = sys.argv[1:4]
H = os.path.join(tree, 'xbmc/network/hadesweb')
failed = total = 0


def check(good, what):
    global failed, total
    total += 1
    if not good:
        failed += 1
        print('FAIL: ' + what)
    return good


def text_of(name):
    return open(os.path.join(H, name), encoding='utf-8').read()


orders = text_of('Orders.h')

# ------------------------------------------------------------------------------- the numbers of the source
NAMES = {'INT32_MAX': 2**31 - 1}


def value(words):
    """A number as the source has it: 60 * 1000, -DAY, MOST_FILE"""
    words = re.sub(r'\b[A-Z][A-Z0-9_]+\b', lambda m: str(NAMES[m[0]]), words)
    if not re.fullmatch(r'[-0-9* ()]+', words):
        raise ValueError(words)
    return eval(words, {'__builtins__': {}})


def take(of, source):
    for name, words in re.findall(r'constexpr (?:size_t|u?int\d+_t|int|double) (\w+)\s*(?:=\s*|\{)([^;}]+)\}?;', source):
        try:
            NAMES[of + name] = NAMES[name] = value(words)
        except (KeyError, ValueError):
            pass


for name in ('Orders.h', 'Phones.h', 'Channel.h', 'Channel.cpp', 'App.h'):
    take(name.partition('.')[0] + '.', text_of(name))
for name, words in re.findall(r'^#define (\w+) (\(?[0-9][0-9* ]*\)?)', open(porter, encoding='utf-8').read(), re.M):
    NAMES.setdefault(name + '_OF_PORTER', value(words))


def size(n):
    return '%d MB' % (n >> 20) if n >= 1 << 20 and n % (1 << 20) == 0 else '%d KB' % (n >> 10) if n >= 1024 and n % 1024 == 0 else '%d' % n


# ------------------------------------------------------------------------------- the orders
#: Those of 3.0 and 3.0.1, frozen: number: (permission, argument, least, most)
OF_30 = {}
for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'orders_30.txt'), encoding='ascii'):
    if not line.startswith('#'):
        n, *rest = line.split()
        OF_30[int(n)] = tuple(rest)
#: What those are that need no word in the source
PLAIN = {
    'UP': 'up', 'DOWN': 'down', 'LEFT': 'left', 'RIGHT': 'right', 'OK': 'OK', 'BACK': 'back', 'HOME': 'the first screen',
    'OPTIONS': 'the menu of what has the focus', 'INFO': 'the information of it', 'NAV_UP': 'up, whatever the keymap says',
    'NAV_DOWN': 'down, the same', 'NAV_LEFT': 'left, the same', 'NAV_RIGHT': 'right, the same', 'NAV_OK': 'OK, the same', 'NAV_BACK': 'back, the same',
    'PLAY_PAUSE': 'pauses what plays, or goes on', 'STOP': 'stops it', 'MUTE': 'the sound off, or on', 'AUDIO_TRACK': 'which audio track',
    'ROWS': 'what there is to watch: the rows of the first screen', 'ART': 'the picture of one', 'CARD': 'all of one; 0: what plays',
    'PLAY_ANEW': 'from the beginning', 'QUEUE_OUT': 'takes one off what comes next', 'QUEUE_PLAY': 'plays one of what comes next',
    'FIND': 'searches', 'TRY_DROP': 'drops what is being tried', 'RULE_OUT': 'deletes a rule', 'EQUALIZER': 'the equalizer that is in use',
    'EQUALIZER_ON': 'on, off', 'EQUALIZER_UNDO': 'the one before', 'PC': 'how the PC is', 'REPORT_PART': 'a piece of the report',
    'PHONES': 'the phones that were let in', 'PHONE_LEVEL': 'gives one another permission', 'PHONE_OUT': 'takes one off',
    'CALIBRATION_OUT': 'deletes one of the files', 'MOMENTS': 'the moments that were saved', 'MOMENT': 'puts one', 'MOMENT_OUT': 'deletes one',
    'KEY_OUT': 'takes a key away', 'SCENES': 'the scenes that are kept', 'SCENE_PICTURE': 'the picture of one',
}
#: And those that came after 3.1
SINCE = {'DARK': '3.1.1'}
LEVELS = {'GUEST': 'guest', 'REMOTE': 'remote', 'PICTURE': 'picture', 'ADMINISTER': 'administer'}


def clean(words):
    return ' '.join(re.sub(r'\s*//[!<]*\s*', ' ', words).split()).replace('|', '\\|')


ops = orders[orders.index('enum class Op'):orders.index('enum class Arg')]
numbers, words = {}, {}
for before, name, n, after in re.findall(r'((?:^ *//!(?!<).*\n)*)^  (\w+) = (\d+),(.*\n(?: +//!<.*\n)*)', ops, re.M):
    numbers[name] = int(n)
    words[name] = clean(before + ' ' + after).lstrip('. ').strip() or PLAIN.get(name, '')
rules = {}
for name, level, arg, rest in re.findall(r'Rule\{Op::(\w+), Level::(\w+), Arg::(\w+), Needs::\w+((?:, [^,{}]+)*)\}', re.sub(r'//[^\n]*', '', orders)):
    given = [value(x) for x in rest.split(',')[1:]]
    rules[name] = (level, arg, *(given + [0, 0, 0][len(given):]))
check(len(rules) == orders.count('Rule{') and rules.keys() == numbers.keys() and len(rules) > 170,
      'orders: %d rules, %d numbers' % (len(rules), len(numbers)))
rows = []
for name, n in sorted(numbers.items(), key=lambda x: x[1]):
    if name not in rules:
        continue
    level, arg, least, most, takes = rules[name]
    check(words[name], 'orders: nobody says what %d (%s) is: say it in Orders.h' % (n, name))
    if n in OF_30:
        check(OF_30[n] == (level, arg, str(least), str(most)), 'orders: %d (%s) is not as 3.0 had it: %s, and now %s' % (n, name, OF_30[n], rules[name]))
    show = {'NONE': 'none', 'NUMBER': 'number', 'WORDS': 'text', 'NAMED': 'name + text', 'PIECE': 'piece'}[arg]
    if arg == 'NUMBER':
        show += ', %d to %s' % (least, 'the largest' if most == 2**31 - 1 else most) if least > -2**31 + 1 else ', any'
    if takes:
        show += ', with a file (up to %s)' % size(takes)
    rows.append('| %d | `%s` | %s | %s | %s | %s |' % (n, name, LEVELS[level], show, '3.0' if n in OF_30 else SINCE.get(name, '3.1'), words[name]))
check(OF_30.keys() <= set(numbers.values()), 'orders: some of 3.0 are gone: %s' % sorted(OF_30.keys() - set(numbers.values())))
made = {'orders': ['| Number | Name | Permission | Argument | Since | What it does |', '| --- | --- | --- | --- | --- | --- |', *rows]}

# ------------------------------------------------------------------------------- what is told
PARTS = {
    'ask': 'a text that the TV asks for: `id`, `kind` (`text`, `password`, `number`, `code`), `head`, and what there is in it unless it is hidden; `null` with none. '
           'Its permission is that of the window that asks',
    'back': 'the versions and the copies: how what was asked is going', 'brought': 'what became of the settings that a phone brought',
    'buttons': 'the buttons for the TV: which there are now, and which are on', 'can': 'what the PC can do: suspend, turn off, restart, and in which systems; and whether its picture is off (since 3.1.1)',
    'ears': 'the head of the headphones, and what goes on with it',
    'focus': 'what has the focus on the TV: `window`, `text`, whether it is a film (`full`) or a question, and `needs`: the permission for OK there',
    'lut': 'the calibration of the display', 'marks': 'the chapters: `[ms, name, token]` each one', 'measure': 'the room measured with a microphone',
    'meter': 'the guide of the color meter', 'moments': 'the moments', 'next': 'what comes next, and what guests propose', 'now': 'what plays (below)',
    'out': 'what the TV is sent', 'pc': 'the report, a new version of Hades, and what is asked at the TV', 'pic': 'the profiles and what is being tried',
    'projector': 'the projector', 'rescue': '`null`; an object where the player does not answer (below)', 'room': 'the correction of the room',
    'scenes': 'the scenes that are kept', 'screen': 'what is wrong with the picture of the TV, if something is', 'set': 'the settings that changed',
    'sleep': 'when it goes to sleep', 'sound': 'the equalizer and the sound', 'speakers': 'the speakers', 'subs': 'the search of subtitles',
    'television': 'the television over the network', 'theme': 'the look of the TV: its code, for the same colors',
    'tracks': 'the audio and subtitle tracks, and their delays', 'tv': '`name`: the name of the PC',
    'vol': 'the volume: `form` (`level`, `steps`, `theirs`), `level` (0 to 100), `muted`',
}
PARTS_30 = set('ask can focus lut marks meter moments next now out pc pic projector rescue room screen set sleep sound speakers subs tracks tv vol'.split())
told = {}
for name in sorted(os.listdir(H)):
    if name.endswith('.cpp'):
        for part, level in re.findall(r'(?:\btell\(|sections\.emplace_back\(|sections\.push_back\(\{)"(\w+)", ([^,]+),', text_of(name)):
            told[part] = 'remote' if level == 'static_cast<Level>(needs)' else LEVELS.get(level.replace('Level::', ''))
check(len(told) > 30 and told.keys() == PARTS.keys(), 'parts: told %s, and said here %s' % (sorted(told.keys() - PARTS.keys()), sorted(PARTS.keys() - told.keys())))
check(PARTS_30 <= told.keys(), 'parts: some of 3.0 are gone: %s' % sorted(PARTS_30 - told.keys()))
made['parts'] = ['| Part | Permission | Since | What it is |', '| --- | --- | --- | --- |'] + [
    '| `%s` | %s | %s | %s |' % (p, told[p], '3.0' if p in PARTS_30 else '3.1', PARTS.get(p, '')) for p in sorted(told)]

# ------------------------------------------------------------------------------- why not, and what came of it
source = text_of('Channel.h')
why = re.findall(r'^  (\w+) = (\d+),(?: *//!< (.*))?$', source[source.index('enum class Refusal'):source.index('struct Candidate')], re.M)
check([int(n) for _, n, _ in why] == [1, 2, 3, 4, 5, 6], 'refusals: %s' % why)
made['refusals'] = ['| Number | Name | Why |', '| --- | --- | --- |'] + ['| %s | `%s` | %s |' % (n, name.lower(), clean(about) or 'too much at once: try again in a second')
                                                                       for name, n, about in why]
results = dict(re.findall(r'case Result::(\w+):\s*(?:return|break;\s*\}\s*return) "(\w+)";', orders))
about = {name: clean(more) for name, more in re.findall(r'^  (\w+),(?: *//!< (.*))?$', orders[orders.index('enum class Result'):orders.index('ResultName')], re.M)}
check(len(results) == 7 and results.keys() == about.keys(), 'results: %s, %s' % (sorted(results), sorted(about)))
made['results'] = ['| Result | What it means |', '| --- | --- |'] + ['| `%s` | %s |' % (results[n], about[n] or 'it was done') for n in results]

# ------------------------------------------------------------------------------- the limits
seconds = lambda ms: '%d s' % (ms // 1000)
LIMITS = [('Phones that are let in', 'Phones.MOST', str), ('Sessions, of all the phones', 'MOST_SESSIONS', str), ('... of one phone', 'MOST_OF_A_PHONE', str),
          ('Time to let a phone in', 'WINDOW_MS', seconds), ('... and for each step of the handshake', 'HANDSHAKE_MS', seconds),
          ('A session that nobody listens to', 'UNUSED_MS', seconds), ('Something is said to who listens at least every', 'PULSE_MS', seconds),
          ('... with order 54', 'CALM_PULSE_MS', seconds), ('The rest of a long answer waits', 'REST_MS', seconds),
          ('Long answers of a session on the way', 'MOST_RESTS', str), ('A text', 'MOST_TEXT', lambda n: '%d bytes' % n),
          ('A piece of a file', 'MOST_PIECE', size), ('A file', 'MOST_UPLOAD', size), ('... of all the phones at once', 'MOST_KEPT', size),
          ('A guest is out after', 'GUEST_LASTS', lambda n: '%d hours' % (n // 3600)), ('... and any other that is not used for', 'UNUSED_LASTS', lambda n: '%d days' % (n // 86400)),
          ('Connections', 'MOST_CONNECTIONS_OF_PORTER', str), ('... of one address', 'MOST_OF_AN_ADDRESS_OF_PORTER', str),
          ('The body of a request', 'MOST_BODY_OF_PORTER', size)]
made['limits'] = ['| Limit | |', '| --- | --- |']
for name, of, show in LIMITS:
    if check(of in NAMES, 'limits: there is no %s in the source' % of):
        made['limits'].append('| %s | %s |' % (name, show(NAMES[of])))
check(NAMES.get('PROTOCOL') == 1, 'version: PROTOCOL is %s: is the document of that one?' % NAMES.get('PROTOCOL'))

# ------------------------------------------------------------------------------- against the document
said = open(document, encoding='utf-8').read()
now = said
for name, lines in made.items():
    mark = r'<!-- generated: %s -->\n(.*?)<!-- end -->' % name
    there = re.findall(mark, now, re.S)
    if not check(len(there) == 1, 'document: %s is in it %d times' % (name, len(there))):
        continue
    if '--write' not in sys.argv:
        had, want = there[0].splitlines(), lines
        odd = [line for line in want if line not in had] + ['(gone) ' + line for line in had if line not in want]
        check(had == want, '%s: the document has not what the source says: %s' % (name, (odd or ['their order'])[0][:200]))
    now = re.sub(mark, lambda m: '<!-- generated: %s -->\n%s\n<!-- end -->' % (name, '\n'.join(lines)), now, flags=re.S)
if '--write' in sys.argv and now != said:
    with open(document, 'w', encoding='utf-8', newline='\n') as f:
        f.write(now)
# (the numbers that its words say by themselves)
for n, where in ((NAMES['MOST_TEXT'], 'up to 2,048 bytes'), (NAMES['MOST_NAME_OF'], 'up to 80 bytes'), (NAMES['LONGEST_VERSION'], '16 bytes at most'),
                 (NAMES['UNUSED_MS'] // 1000, 'lasts 60 seconds after'), (NAMES['PULSE_MS'] // 1000, 'every 10 seconds'),
                 (NAMES['CALM_PULSE_MS'] // 1000, '(30 with order 54)'), (NAMES['WINDOW_MS'] // 1000, 'for 120 seconds'),
                 (NAMES['REST_MS'] // 1000, 'within 20 seconds'), (NAMES['MOST_WAITING'], 'at once, up to 4'), (NAMES['Channel.MOST_NAME'], 'up to 256 bytes'),
                 (NAMES['FILL'], 'multiple of 64'), (NAMES['LETTERS'], 'shows 24 letters'), (NAMES['MOST_DATA'] >> 20, 'Up to 4 MB in all'),
                 (NAMES['MOST_PIECE'] >> 10, 'up to 32 KB of it'), (NAMES['MOST_WAITING_OF_PORTER'] // 1024, '256 KB wait'),
                 (NAMES['MOST_CONNECTIONS_OF_PORTER'], 'There may be 48'), (NAMES['MOST_OF_AN_ADDRESS_OF_PORTER'], '24 of one address'),
                 (NAMES['MOST_BODY_OF_PORTER'] // 1024, 'more than 40 KB')):
    check(where in said and str(n) == re.search(r'\d[\d,]*', where)[0].replace(',', ''), 'words: "%s", and it is %d' % (where, n))
policy = re.search(r'"Content-Security-Policy",\s*((?:"[^"]*"\s*)+)', open(porter, encoding='utf-8').read())
policy = ''.join(re.findall(r'"([^"]*)"', policy[1])) if policy else ''
check(len(policy) > 100 and '`Content-Security-Policy: %s`' % policy in said, 'words: the policy of the page is another one: %s' % policy)
print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, total))
sys.exit(failed != 0)
