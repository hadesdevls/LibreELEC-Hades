# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# What a phone with the remote control alone may not do has no window of its own everywhere: it is refused in the code
# of Kodi that does it (xbmc/network/hadesweb/InputLevel.h). A later Kodi can move that code, or add to it, and then
# nothing else would say so: here each of those places is looked for in the source.
#   guards_check.py <Kodi tree>
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from orders_table import BY_KEY, ORDERS

ROOT = sys.argv[1]
FILES = ('xbmc/addons/ContextMenus.cpp', 'xbmc/addons/AddonInstaller.cpp', 'xbmc/interfaces/builtins/AddonBuiltins.cpp',
         'xbmc/interfaces/legacy/Dialog.cpp', 'xbmc/interfaces/legacy/Keyboard.cpp', 'xbmc/interfaces/legacy/Window.cpp',
         'xbmc/application/Application.cpp', 'xbmc/dialogs/GUIDialogHadesPhone.cpp')
if len(sys.argv) > 2:  # for the runner: what it has to take out of the repository
    print('\n'.join(FILES))
    sys.exit(0)
failed = total = 0


def check(good, what):
    global failed, total
    total += 1
    if not good:
        failed += 1
        print(f'FAIL: {what}')


def functions(name):
    """The functions of a file, by their name with its class: (what they are given, their body). By the braces."""
    text = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', lambda m: '""' if m[0][0] == '"' else ' ',
                  open(f'{ROOT}/{name}', encoding='utf-8').read(), flags=re.S)
    found = {}
    for head in re.finditer(r'^[ \w:<>,*&]*?\b(\w+(?:::\w+)?)\(([^;{}]*?)\)\s*(?:const\s*)?(?::[^{};]*)?\n\s*\{', text, re.M):
        depth, at = 1, head.end()
        while depth and at < len(text):
            depth += {'{': 1, '}': -1}.get(text[at], 0)
            at += 1
        found.setdefault(head[1], []).append((head[2], text[head.end():at - 1]))
    return found


MAY = '!CHadesWeb::MaySetUp()'
menus = functions(FILES[0])
doing = sorted(name for name in menus if name.endswith('::Execute'))
check(len(doing) >= 5, f'menus: the entries over an add-on ({doing})')
for name in doing:
    # (the information of an add-on is a window, and it has its place in Windows.h)
    if name != 'CAddonInfo::Execute':
        check(menus[name][0][1].lstrip().startswith(f'if ({MAY})'), f'menus: {name} asks first whether it may')
for name, at in (('CAddonInstaller::InstallModal', 1), ('EnableAddon', 2)):
    body = functions(FILES[at]).get(name, [('', '')])[0][1]
    # before the question, and after it: somebody else may have answered
    check(f'if ({MAY})' in body and body.count('CHadesWeb::MaySetUp()') >= 2 and
          body.index(MAY) < body.index('ShowYesNoDialogLines') < body.rindex('MaySetUp()'), f'{name}: asks before its question and after it')

asks = 'CInputLevel::CSystemAsks asks(IsOfSystem(languageHook));'
dialogs = functions(FILES[3])
own = [name for name in dialogs if name.startswith('Dialog::')]
check(len(own) >= 12, f'dialogs: those of an add-on ({own})')
for name in own:
    for given, body in dialogs[name]:
        if 'DelayedCallGuard' in body and name != 'Dialog::notification':
            check(asks in body and body.index(asks) < body.index('DelayedCallGuard'), f'dialogs: {name} says whether it is of the system')
keyboard = functions(FILES[4]).get('Keyboard::doModal', [('', '')])[0][1]
check(asks in keyboard and keyboard.index(asks) < keyboard.index('DelayedCallGuard'), 'dialogs: the keyboard says whether it is of the system')
check(re.search(r'if \(!existingWindow\)\s*\{\s*HADESWEB::CInputLevel::Made\(iWindowId, ofSystem\);',
                functions(FILES[5]).get('Window::setWindow', [('', '')])[0][1]), 'windows: one that an add-on makes says whose it is')
taken = functions(FILES[6]).get('CApplication::OnAction', [('', '')])[0][1]
check(taken.lstrip().startswith('HADESWEB::CInputLevel::Taken();'), 'actions: each one says whose it is before anything else')

# (3.0) a clone of a setting tells Kodi what becomes of it, as if it were the setting: the list of a phone, which asks
# each one for its values and for how it comes, would change the resolution of the TV
clones = {}
for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')):
    if name.endswith(('.cpp', '.h')):
        clones.update({(name, f): body for f, all_ in functions(f'xbmc/network/hadesweb/{name}').items() for _, body in all_ if 'Clone(' in body})
check(list(clones) == [('WebSettings.cpp', 'CopyOf')] and 'copy->SetCallback(nullptr);' in next(iter(clones.values())),
      f'settings: only a copy that tells nobody is asked what it could be ({list(clones)})')

# A timer of Kodi that was told to stop without waiting still runs for a moment, and Start() does nothing with one that
# runs: what a phone changed was not saved, and the PC did not go to sleep
early = [name for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')) if name.endswith(('.cpp', '.h')) and
         re.search(r'->Stop\(\s*false\s*\)', open(f'{ROOT}/xbmc/network/hadesweb/{name}', encoding='utf-8').read())]
check(not early, f'timers: each one has stopped before it is started again ({early})')

# The code of Kodi for the videos of a profile is asked for by its windows, and a phone opens none of them
library = functions('xbmc/network/hadesweb/WebLibrary.cpp')
locked = library.get('Locked', [('', '')])[0][1]
check('videoLocked()' in locked and 'IsMasterLockUnlocked(false)' in locked and
      library.get('Library', [('', '')])[0][1].lstrip().startswith('if (Locked())') and
      'if (!Locked())' in library.get('TellLibrary', [('', '')])[0][1], 'library: nothing of it is told while its videos are locked')

# The window with the code: the network that comes while it is open is seen, and a code of an address that is gone ends
window = {name.partition('::')[2]: all_[0][1] for name, all_ in functions(FILES[7]).items()}
check(window.get('FrameMove', '').lstrip().startswith('LookAtTheNetwork();') and
      re.search(r'if \(CHadesWeb::Address\(\) != m_address\)\s*Begin\(\);', window.get('LookAtTheNetwork', '')) and
      re.search(r'if \(m_address\.empty\(\)\)\s*CHadesWeb::Get\(\)\.CloseWindow\(\);', window.get('Begin', '')),
      'code: it is of the network that there is')

# That a phone was let in: the TV does not go on saying it over what the phone does, nor keeps its keys from it
perform = functions('xbmc/network/hadesweb/HadesWeb.cpp')['CHadesWeb::Perform'][0][1]
check(re.search(r'if \(May\(level, order\.op\) && !OnlyLooks\(order\.op\)\)\s*PutAwayNotice\(\);\s*'
                r'const std::vector<InFront> front = InFrontNow\(\);', perform),
      'notice: the first order of a phone puts it away, before what is in front is looked at')

# Every order there is, as it was decided (orders_table.py): with its number, its permission and what has to be in front
source = re.sub(r'//[^\n]*', '', open(f'{ROOT}/xbmc/network/hadesweb/Orders.h', encoding='utf-8').read())
numbers = {name: int(n) for name, n in re.findall(r'^\s*(\w+) = (\d+),', source[source.index('enum class Op'):source.index('enum class Arg')], re.M)}
rules = {name: tuple(rest) for name, *rest in re.findall(r'Rule\{Op::(\w+), Level::(\w+), Arg::(\w+), Needs::(\w+)[,}]', source)}
check(source.count('Rule{') == len(rules), f'orders: {source.count("Rule{")} rules, {len(rules)} of them whole')
for name in sorted(ORDERS.keys() | numbers.keys() | rules.keys()):
    want, got = ORDERS.get(name, ())[:4], (numbers.get(name), *rules.get(name, ()))
    check(want == got, f'orders: {name} is {got}, and was decided as {want}: orders_table.py')
by_key = re.search(r'BY_KEY\{([^}]*)\}', source)
check(by_key and re.findall(r'Op::(\w+)', by_key[1]) == BY_KEY, f'orders: a phone that came with a key has {by_key and by_key[1]}')

# ... and what more of some of them asks, where it is carried out
pc = {name: ' '.join(all_[0][1].split()) for name, all_ in functions('xbmc/network/hadesweb/WebPc.cpp').items()}
for what, name, does, times in (('makes an administrator', 'ChangeLevel', 'CHadesWeb::Get().SetLevel(', 2),
                                ('gives a key', 'AddKey', '{ g_newKeys.Made(key.id, order.from, Clock()); CHadesWeb::Get().AddKey(', 1),
                                ('installs a version', 'Update', 'TellSettingsOfSystem(', 2)):
    body = pc.get(name, '')
    check(body.count(does) == times and re.search(r'if \(AskTheTv\([^;]*\)\) ' + re.escape(does), body),
          f'orders: who is at the TV says yes to what {what}')
check(pc.get('AddKey', '').count('CHadesWeb::Get().AddKey(') == 1 and sum(b.count('Hex(key.secret)') for b in pc.values()) == 1 and
      'if (g_newKeys.Tells(key.id, order.from, Clock())) one[""] = Hex(key.secret);' in pc.get('Keys', ''),
      'orders: the secret of a key goes only to the phone that has just made it')
check('if (*level != Level::ADMINISTER) { CHadesWeb::Get().SetLevel(' in pc.get('ChangeLevel', '') and
      'if (order.number == 0) return answer(TellSettingsOfSystem(' in pc.get('Update', ''), 'orders: what is done without asking is the rest')
shelf = {name: ' '.join(all_[0][1].split()) for name, all_ in functions('xbmc/network/hadesweb/WebLibrary.cpp').items()}
check('order.level < Level::REMOTE ? Propose(order, item) : Next(item)' in shelf.get('Library', ''), 'orders: a guest only proposes what comes next')
check(re.search(r'const Result allowed = Check\(level, order\.op, [^;]*;\s*if \(allowed != Result::DONE\)\s*return Done\(ticket, allowed\);', perform),
      'orders: what is in front is looked at before anything is done')

carry = [' '.join(b.split()) for _, b in functions('xbmc/network/hadesweb/HadesWeb.cpp').get('CHadesWeb::Carry', [])]
check(any('order.op == Op::START_CLEAN) { if (!May(level, Op::RESTART)) return Done(ticket, Result::LEVEL);' in b for b in carry),
      'orders: Kodi, while it answers, is restarted by who may restart the PC')

# (3.0) what a phone may ask for again and again takes no more than the first time
film = {name: ' '.join(all_[0][1].split()) for name, all_ in functions('xbmc/network/hadesweb/WebFilm.cpp').items()}
check(re.search(r'if \(g_search\.waiting > 0 && [^;]*\) return answer\(Result::BUSY\); g_search = ', film.get('SearchSubtitles', '')),
      'again: the add-ons for subtitles are asked once at a time')
check('sent.Add(path);' in film.get('AddSubtitle', ''), 'again: only the last files of subtitles are kept')
check('rules[""] = MOST_IN_A_ROW;' in shelf.get('Rules', ''), 'again: the library is asked for no more than is shown')

# What plays is of the application thread, and changes there: no other thread looks at what it is
jobs = []
for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')):
    if name.endswith('.cpp'):
        for f, all_ in functions(f'xbmc/network/hadesweb/{name}').items():
            for _, body in all_:
                for job in body.split('->Submit(')[1:]:
                    # (what a job is given is looked at before, by who gives it)
                    job = job[job.find(']') + 1:].partition('OnApplication(')[0]
                    if 'g_application' in job or re.search(r'Subtitles::Keep\((?:[^,()]|\([^()]*\))*,(?:[^,()]|\([^()]*\))*\)', job):
                        jobs.append((name, f))
check(not jobs, f'threads: a job looks at what plays ({jobs})')

# What comes next, once the film was stopped: the player forgets its place in the list, and it is not to begin again
places = functions('xbmc/network/hadesweb/WebLibrary.cpp')['NextAt'][0][1]
check('g_played = {at,' in places and re.search(r'return there \? g_played\.at \+ 1 : 0;', places),
      'queue: a film that was stopped is not what comes next')

# ... nor is what is being watched moved from its place, whatever the phone says; and the list is never shuffled again
move = shelf.get('Move', '')
check('const int first = NextAt();' in move and 'for (int i = first; i < queue.size(); ++i) next.push_back(' in move and
      'const int to = first + places->second; for (int at = first + places->first; at != to;)' in move and
      not re.search(r'Insert|Remove|Shuffle', move) and 'order.op == Op::QUEUE_MOVE' in perform, 'queue: only what comes next is moved, from its place')

# What is told of each calibration file depends on the range that the setting says its values have
through = functions('xbmc/network/hadesweb/WebCalibration.cpp').get('LookThrough', [('', '')])[0][1]
check(' '.join(through.split()).startswith('if (std::exchange(g_foundRange, range) != range) g_found.clear();'),
      'calibration: the files are looked at again with another range')

# The Dolby Vision bridge is of C, and most of its headers do not say so to C++: with its functions taken for C++ ones, each
# file compiles and only the link of the whole of Kodi fails
mangled = []
for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')):
    if name.endswith(('.cpp', '.h')):
        text = open(f'{ROOT}/xbmc/network/hadesweb/{name}', encoding='utf-8').read()
        if re.search(r'#include\s*[<"]dvbridge_', re.sub(r'extern "C"\s*\{.*?^\}', '', text, flags=re.S | re.M)):
            mangled.append(name)
check(not mangled, f'bridge: its headers are of C ({mangled})')

# The log of Kodi is given to others: nothing in it says how somebody named a phone, a curve, a room or a file
told = []
for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')):
    if name.endswith('.cpp'):
        text = open(f'{ROOT}/xbmc/network/hadesweb/{name}', encoding='utf-8').read()
        for line in re.findall(r'CLog::Log\w*\((?:"(?:\\.|[^"\\])*"|[^;"])*;', text):
            given = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
            # (the name of the file of moments is Kodi's own)
            if re.search(r'\border\.(by|text|name)\b|(\.|->)name\b|\bNameOf\(', given) or name != 'WebMoments.cpp' and re.search(r', name\b', given):
                told.append((name, ' '.join(line.split())[:100]))
check(not told, f'log: a name that somebody gave is written ({told})')

print(f'{"FAILED" if failed else "PASSED"}: {failed} failed of {total} checks')
sys.exit(failed != 0)
