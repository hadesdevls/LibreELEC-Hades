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
         'xbmc/application/Application.cpp', 'xbmc/dialogs/GUIDialogHadesPhone.cpp', 'xbmc/video/HadesScenes.cpp')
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
# runs: what a phone changed was not saved
early = [name for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')) if name.endswith(('.cpp', '.h')) and
         re.search(r'->Stop\(\s*false\s*\)', open(f'{ROOT}/xbmc/network/hadesweb/{name}', encoding='utf-8').read())]
check(not early, f'timers: each one has stopped before it is started again ({early})')

# The code of Kodi for the videos of a profile is asked for by its windows, and a phone opens none of them
library = functions('xbmc/network/hadesweb/WebLibrary.cpp')
locked = library.get('Locked', [('', '')])[0][1]
check('videoLocked()' in locked and 'IsMasterLockUnlocked(false)' in locked and
      library.get('Library', [('', '')])[0][1].lstrip().startswith('if (Locked())') and
      'if (!Locked())' in library.get('TellLibrary', [('', '')])[0][1], 'library: nothing of it is told while its videos are locked')

# What the player has of a channel is only until now, and not how long it is
gather = ' '.join(functions('xbmc/network/hadesweb/HadesWeb.cpp').get('CHadesWeb::Gather', [('', '')])[0][1].split())
programme = ' '.join(functions('xbmc/network/hadesweb/HadesWeb.cpp').get('CHadesWeb::Programme', [('', '')])[0][1].split())
check('live = item.HasPVRChannelInfoTag() || player->IsLiveStream(); live) { now[""] = Programme(item, time); now[""] = 0; } else '
      'now[""] = player->GetTotalTime();' in gather, 'live: what has no end is not told one')
check('if (!programme || CServiceBroker::GetPVRManager().IsParentalLocked(programme)) return out;' in programme,
      'live: a channel that is locked does not tell its programme')
check('title = CGUIInfoLabel::GetLabel("", INFO::DEFAULT_CONTEXT); if (title.empty()) title = CGUIInfoLabel::GetLabel("", INFO::DEFAULT_CONTEXT);'
      in gather, 'live: the title of what is on comes once')

# What is on in this house is for who may use its TV: a guest is told of no channel and of no recording, not even by its number, and
# nobody of what is behind the code of the parents
body = {name: ' '.join(library.get(name, [('', '')])[0][1].split()) for name in ('Library', 'Look', 'Card', 'Broadcast')}
check('Look(order.text, order.level >= Level::REMOTE, answer);' in body['Library'] and
      'Look(order.text, order.level >= Level::REMOTE, answer, page);' in body['Library'], 'tv: a guest does not find it')
check('const bool ofTv = group.name == "" || group.name == ""; if (!most || (ofTv && !tv) ||' in body['Look'], 'tv: it is not told to who may not see it')
check('if (!item || (order.number && order.level < Level::REMOTE && OfTv(*item))) return answer(Result::NOTHING); switch (order.op)' in
      body['Library'], 'tv: a guest who says its number')
check('Card(item, order.number != 0, order.level >= Level::REMOTE)' in body['Library'] and
      'else if (!tv) { out.erase(""); out.erase(""); }' in body['Card'], 'tv: a guest is not told what is on in the channel that plays')
check('if (pvr.IsParentalLocked(channel) || pvr.IsParentalLocked(programme)) { out[""] = Text(19266); out[""] = true; } else if (programme) {' in
      body['Broadcast'], 'tv: what is locked is not told')

# The window with the code: the network that comes while it is open is seen, and a code of an address that is gone ends
window = {name.partition('::')[2]: all_[0][1] for name, all_ in functions(FILES[7]).items()}
check(window.get('FrameMove', '').lstrip().startswith('LookAtTheNetwork();') and
      re.search(r'if \(CHadesWeb::Address\(\) != m_address\)\s*Begin\(\);', window.get('LookAtTheNetwork', '')) and
      re.search(r'if \(m_address\.empty\(\)\)\s*CHadesWeb::Get\(\)\.CloseWindow\(\);', window.get('Begin', '')),
      'code: it is of the network that there is')

# The generic keyboard does not implement CGUIKeyboard::SetTextToKeyboard. It takes a
# message, including the submit flag, even when the focus is on one of its letter keys.
web = functions('xbmc/network/hadesweb/HadesWeb.cpp')
write = ' '.join(web.get('CHadesWeb::Write', [('', '')])[0][1].split())
check('const bool whole = order.op == Op::TEXT_DONE;' in write and
      'if (windows.GetTopmostModalDialog() != WINDOW_DIALOG_KEYBOARD || !windows.IsWindowActive(WINDOW_DIALOG_KEYBOARD)) return Result::NOTHING;' in write and
      'CGUIMessage text(GUI_MSG_SET_TEXT, 0, 0, whole ? 1 : 0); text.SetLabel(order.text);' in write and
      'return windows.SendMessage(text, WINDOW_DIALOG_KEYBOARD) ? Result::DONE : Result::NOTHING;' in write,
      'keyboard: type and submit only to the active keyboard')

# Showing the address again must not create a pairing invitation.
reconnect = web.get('CHadesWeb::Reconnect', [('', '')])[0][1]
check('CloseWindow();' in reconnect and 'OpenWindow(' not in reconnect and
      'else if (m_reconnect) { CHadesWeb::Get().Reconnect(); m_code = SaveCode(m_address + "");' in
      ' '.join(window.get('Begin', '').split()), 'reconnect: no new phone may join')
# The phone that comes back is said, as one that is let in: else the window would stay in front of what it wants to do.
came = ' '.join(web.get('CHadesWeb::CameIn', [('', '')])[0][1].split())
check('if (!m_meeting.known) return;' in came and 'm_meeting.stage = Meeting::Stage::IN;' in came and
      'm_meeting.known = true;' in reconnect and 'm_meeting.known = false;' in web.get('CHadesWeb::CloseWindow', [('', '')])[0][1] and
      'else if (CHadesWeb::Get().Now().stage == Stage::IN) { RemoveCode(); Show(); }' in
      ' '.join(window.get('FrameMove', '').split()), 'reconnect: the phone that came is said')

# One for whom there is no place: the TV says so, and its button opens the list where one is taken away.
no_room = ' '.join(web.get('CHadesWeb::NoRoom', [('', '')])[0][1].split())
clicks = ' '.join(window.get('OnMessage', '').split())
check('m_meeting.stage = Meeting::Stage::FULL;' in no_room and '++m_meeting.serial;' in no_room and
      'case Stage::FULL: RemoveCode();' in ' '.join(window.get('Show', '').split()) and
      0 <= clicks.find('if (button == BUTTON_AGAIN && GetProperty("").asString() == "") { Close(true); ShowPhones(); return true; }') <
      clicks.find('if (button == BUTTON_AGAIN || button == BUTTON_RECONNECT)'), 'full: the TV says it and shows the list')

# Both routes go through the normal permission check, screen wake and input attribution.
direct = dict(re.findall(r'case Op::(\w+):\s*return (ACTION_\w+);', web.get('NavigationAction', [('', '')])[0][1]))
check(direct == {'NAV_UP': 'ACTION_MOVE_UP', 'NAV_DOWN': 'ACTION_MOVE_DOWN', 'NAV_LEFT': 'ACTION_MOVE_LEFT',
                 'NAV_RIGHT': 'ACTION_MOVE_RIGHT', 'NAV_OK': 'ACTION_SELECT_ITEM', 'NAV_BACK': 'ACTION_NAV_BACK'},
      'navigation: the six direct actions')
route = ' '.join(web['CHadesWeb::Perform'][0][1].split())
steps = ['return Done(ticket, allowed);', 'const int navigation = NavigationAction(order.op);',
         'if (!key && navigation == ACTION_NONE)', 'if (key || navigation != ACTION_NONE || order.op == Op::HOME)',
         'if (power->WakeUpScreenSaverAndDPMS()) return Done(ticket, Result::DONE);',
         'if (can) Act(level, action);', 'if (navigation != ACTION_NONE) return act(true, CAction(navigation));',
         'return act(key != nullptr, OfKey(key ? key : ""));']
check(all(route.count(step) == 1 for step in steps) and steps == sorted(steps, key=route.index),
      'navigation: the same permission, wake and owner for mapped and direct keys')

# A hold can outlive the window which received the first press, even across
# two instances of one dialog. The current keymap still decides the action.
held = ' '.join(web.get('RepeatArrow', [('', '')])[0][1].split())
check(held == 'return (action != ACTION_SELECT_ITEM && action != ACTION_ENTER) || number / 4 == ArrowActivation(activation);',
      'navigation: only a confirmation needs the original window')
directions = ' '.join(web.get('ArrowDirection', [('', '')])[0][1].split())
check('arrows{Op::UP, Op::DOWN, Op::LEFT, Op::RIGHT}; return arrows[number & 3];' in directions,
      'navigation: a held arrow is one of four mapped directions')
stroke = ['return Done(ticket, allowed);',
          'const char* key = KeyOf(order.op == Op::HELD_ARROW ? ArrowDirection(order.number) : order.op);',
          'if (power->WakeUpScreenSaverAndDPMS()) return Done(ticket, Result::DONE);',
          'case Op::HELD_ARROW: { const CAction action = OfKey(key);',
          'if (!RepeatArrow(order.number, action.GetID(), gui->GetWindowManager().GetInputActivation())) '
          'return Done(ticket, Result::DONE); return act(true, action);']
check(all(route.count(step) == 1 for step in stroke) and stroke == sorted(stroke, key=route.index),
      'navigation: a held arrow keeps its map and cannot accept the next dialog')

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
# (3.1) another system that nobody allowed, a version, a copy of the PC and the settings that a phone brings: nothing of it
# is done before somebody at the TV says yes, and each one is looked for again among those that there are
back = {name: ' '.join(all_[0][1].split()) for name, all_ in functions('xbmc/network/hadesweb/WebCopies.cpp').items()}
asked = 'if (TvIsAsked()) return answer(Result::BUSY); answer(Result::QUESTION); '
start = back.get('StartIn', '')
check('if (!windows && other == others.end()) return answer(Result::NOT_THAT);' in start and
      'if (windows || other->allowed) return answer(restart() ? Result::DONE : Result::NOTHING); ' + asked + 'if (AskTheTv(' in start and
      re.search(r'if \(AskTheTv\([^;]*\) && !restart\(\)\)', start) and start.count('restart()') == 2 and
      'NextStart' not in start.replace('SetWindowsForNextStart()', '', 1),
      'back: another system that nobody has allowed is asked about at the TV')
check(re.search(r'if \(!found \|\| .*?\) return answer\(Result::NOT_THAT\);.*' + re.escape(asked) + r'.*if \(AskTheTv\(question\)\) '
                r'TellSettingsOfSystem\("" \+ order\.text\);$', back.get('GoTo', '').strip()) and back.get('GoTo', '').count('TellSettingsOfSystem(') == 1,
      'back: who is at the TV says yes to a version, and only to one of those that there are')
whole = back.get('WholeCopy', '')
check(whole.count('TellSettingsOfSystem(') == 2 and whole.strip().startswith('if (order.name == "" && order.text.empty()) return answer(TellSettingsOfSystem("")') and
      asked + 'if (AskTheTv(question)) TellSettingsOfSystem(' in whole and
      'if (question.empty()) return answer(Result::NOT_THAT); ' + asked in whole and 'if ((*one)[""].asString() == order.text) question = ' in whole,
      'back: who is at the TV says yes to a copy of the PC that is put back, or undone')
bring = back.get('Bring', '')
check(bring.strip().startswith('const auto copy = ReadCopy(order.Text()); if (!copy) return answer(Result::NOT_THAT);') and
      re.search(re.escape(asked) + r'if \(!AskTheTv\([^;]*\)\) return SayWhatBecame\([^;]*\); .*Put\(\*copy, now\)', bring) and
      'copy->version' not in bring and sum(b.count('Put(*copy') for b in back.values()) == 1, 'back: who is at the TV says yes to the settings that a phone brings')
check(all(back.get('GoingBack', '').count(f'{name}(order, answer)') == 1 for name in ('StartIn', 'GoTo', 'WholeCopy', 'Bring')),
      'back: each order goes to who asks')

# (3.1) what opens a scene may have the key of an account in it: no phone is told, and the log is not either
scenes = open(f'{ROOT}/xbmc/network/hadesweb/WebScenes.cpp', encoding='utf-8').read()
check(re.findall(r'\b\w+(?:\(\))?(?:\.|->)path\b', scenes) == ['scene.path'] and 'if (HADES_SCENES::Expires(scene.path))' in scenes,
      'scenes: a phone is told whether a link ends, and never which one')
kept = open(f'{ROOT}/xbmc/video/HadesScenes.cpp', encoding='utf-8').read()
lines = re.findall(r'CLog::Log\w*\((?:"(?:\\.|[^"\\])*"|[^;"])*;', kept)
check(lines and not [line for line in lines if re.search(r'\b(path|title|item|scene)\b', re.sub(r'"(?:\\.|[^"\\])*"', '""', line))],
      'scenes: the log does not say which film they are of')
check('0600' in kept and 'mkdir(folder.c_str(), 0700)' in kept, 'scenes: nobody else on the system reads them')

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
check('const int take = page->Take(source, static_cast<int>(found->size()));' in shelf.get('Look', '') and
      'filter.limit = StringUtils::Format("", page->start[source], take);' in shelf.get('Look', '') and
      'db.GetItems(url, items, filter)' in shelf.get('Look', ''), 'library: limit each page in the database')
check('const int scanned = items.GetProperty("").asInteger32(-1);' in shelf.get('Look', '') and
      'scanned < items.Size() || scanned > take' in shelf.get('Look', '') and
      'page->Advance(source, scanned, take);' in shelf.get('Look', '') and
      'int queries = 4;' in shelf.get('Look', '') and 'while (queries > 0 && !failed)' in shelf.get('Look', '') and
      '--queries;' in shelf.get('Look', ''), 'library: advance over filtered rows within the same query budget')
for name in ('Rows', 'Look'):
    check(re.search(r'OnApplication\(.*?if \(Locked\(\) \|\| KODI::HOME::ActiveProfile\(\) != profile\) '
                    r'return answer\(CVariant\(CVariant::VariantTypeArray\)\); LookAtHome\(\);', shelf.get(name, '')),
          f'library: check profile and lock again before returning {name}')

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

# What a client that is not the page finds and is given (App.h, WebApp.cpp). Hades says where it is only while the setting
# is on, and nothing else of itself; the code on the TV only says that there is an app when there is one
hades = {name: ' '.join(all_[0][1].split()) for name, all_ in functions('xbmc/network/hadesweb/HadesWeb.cpp').items()}
found = [name for name, body in hades.items() if 'PublishService(' in body]
check(found == ['CHadesWeb::BeFound'] and 'PublishService(SERVICE, "", name, PORT, {})' in hades['CHadesWeb::BeFound'] and
      sorted(name for name, body in hades.items() if re.search(r'\bBeFound\(', body)) == ['CHadesWeb::Renamed', 'CHadesWeb::Start'] and
      hades.get('CHadesWeb::Renamed') == 'if (Running()) BeFound();' and 'RemoveService(SERVICE)' in hades['CHadesWeb::Stop'],
      f'found: only its name and its port, and only while the setting is on ({found})')
check('const bool app = PARTS::ThereIsAnApp();' in hades['CHadesWeb::OpenWindow'] and 'if (app) code += APP_MARK;' in hades['CHadesWeb::OpenWindow'] and
      sum(body.count('APP_MARK') for body in hades.values()) == 1, 'app: the code only says so when there is one')
says = hades.get('CHadesWeb::IsTheApp', '')
check('m_apps' in says and not re.search(r'SetLevel|\blevel\b|Phones::|m_phones\.\w*(?:Set|Add|Remove|Let)', says), 'app: what a phone says of itself gives it nothing')
app = open(f'{ROOT}/xbmc/network/hadesweb/WebApp.cpp', encoding='utf-8').read()
given = {name: ' '.join(all_[0][1].split()) for name, all_ in functions('xbmc/network/hadesweb/WebApp.cpp').items()}
check(set(re.findall(r'\bETHTOOL_\w+|\bSIOC\w+', app)) == {'ETHTOOL_GWOL', 'SIOCETHTOOL'} and not re.search(r'ofstream|fopen|system\(|SetProperty|ExecBuiltin', app),
      'app: the network card is asked, and nothing of it is changed')
check(re.search(r'if \(!page \|\| static_cast<size_t>\(number\) >= page->files\.size\(\)\) return .*?ReadPacked\(PAGE, page->files\[static_cast<size_t>\(number\)\]\)',
                given.get('GivePageFile', '')) and app.count('ReadPacked(') == 1 and 'ReadWhole(' not in app and
      not re.search(r'order\.(?:text|name)', re.sub(r'IsVersion\(order\.name\)|IsTheApp\(order\.from, order\.name\)', '', app)),
      'app: a file is one of the list, by its place, and never by a name that a phone gives')
check(re.search(r'text\.size\(\) > \d+ \|\| .*return IsNewestApp\(app, said\[""\]\.asString\(\)\) \?', given.get('Newest', '')), 'app: the newest one is looked at before it is offered')

# The log of Kodi is given to others: nothing in it says how somebody named a phone, a curve, a room or a file
told = []
for name in sorted(os.listdir(f'{ROOT}/xbmc/network/hadesweb')):
    if name.endswith('.cpp'):
        text = open(f'{ROOT}/xbmc/network/hadesweb/{name}', encoding='utf-8').read()
        for line in re.findall(r'CLog::Log\w*\((?:"(?:\\.|[^"\\])*"|[^;"])*;', text):
            given = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
            # (the name of the file of moments is Kodi's own)
            if re.search(r'\border\.(by|text|name)\b|(\.|->)name\b|\b(?:PhoneName|TitleOf|PathOf)\(', given) or name != 'WebMoments.cpp' and re.search(r', name\b', given):
                told.append((name, ' '.join(line.split())[:100]))
check(not told, f'log: a name that somebody gave is written ({told})')

print(f'{"FAILED" if failed else "PASSED"}: {failed} failed of {total} checks')
sys.exit(failed != 0)
