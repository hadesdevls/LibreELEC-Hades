# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The other direction of each check of run-hades-web.sh: one exact edit of the source that takes out what a check
# protects, the test that must fail then, and the failed checks that it may have (an ERE).
#   mutants.py list <test>            the names of the mutants of a test
#   mutants.py own <name>             the ERE
#   mutants.py apply <name> <tree>    makes the edit; an error when its text is not there exactly once
import sys

H = 'xbmc/network/hadesweb/'
C = 'hades-web.c'
MUTANTS = {
    # name: (test, file, text, in its place, failed checks)
    'addons': ('core', H + 'Windows.h', 'Window{WINDOW_ADDON_BROWSER, Place::SETUP}', 'Window{WINDOW_ADDON_BROWSER, Place::REMOTE}',
               '^FAIL: table: a remote control sets up window 10040'),
    'unknown-window': ('core', H + 'Windows.h', '    return Place::REMOTE;\n  return Place::SETUP;',
                       '    return Place::REMOTE;\n  return Place::REMOTE;', '^FAIL: windows: '),
    'missing-window': ('core', H + 'Windows.h', '    Window{WINDOW_DIALOG_ADDON_INFO, Place::SETUP},\n', '',
                       '^FAIL: windows: WINDOW_DIALOG_ADDON_INFO'),
    'system-question': ('core', H + 'Windows.h', 'front.systemAsks && level < SETTINGS_AND_ADDONS', 'false',
                        '^FAIL: table: (a remote control answers an add-on of the system|writing)'),
    'own-question': ('core', H + 'Windows.h', '        return Result::QUESTION;', '        break;',
                     '^FAIL: table: a phone (answers|closes)'),
    'last-window': ('core', H + 'Windows.h', '  for (const InFront& window : front.windows)',
                    '  for (const InFront& window : front.windows.last(1))', '^FAIL: table: '),
    'last-hands': ('core', H + 'InputLevel.h', 'm_last = m_next.exchange(NOT_A_PHONE);', 'm_last = m_next.load();',
                   '^FAIL: hands: the remote control of the TV after a phone'),
    'window-of-another': ('core', H + 'InputLevel.h', '    std::erase(m_windows, window);\n', '',
                          '^FAIL: hands: a number that another add-on uses later'),
    'menu-unguarded': ('guards', 'xbmc/addons/ContextMenus.cpp', '  if (!CHadesWeb::MaySetUp())\n    return false;\n\n  return CServiceBroker',
                       '  return CServiceBroker', '^FAIL: menus: CDisableAddon::Execute'),
    'answered-by-another': ('guards', 'xbmc/addons/AddonInstaller.cpp', ' != DialogResponse::CHOICE_YES ||\n        !CHadesWeb::MaySetUp())',
                            ' != DialogResponse::CHOICE_YES)', '^FAIL: CAddonInstaller::InstallModal'),
    'dialog-unsaid': ('guards', 'xbmc/interfaces/legacy/Dialog.cpp', '      const HADESWEB::CInputLevel::CSystemAsks asks(IsOfSystem(languageHook));\n'
                      '      DelayedCallGuard dcguard(languageHook);\n      return HELPERS::ShowOKDialogText',
                      '      DelayedCallGuard dcguard(languageHook);\n      return HELPERS::ShowOKDialogText', '^FAIL: dialogs: Dialog::ok'),
    'action-unsaid': ('guards', 'xbmc/application/Application.cpp', '  HADESWEB::CInputLevel::Taken();\n', '', '^FAIL: actions: '),
    'guest-forever': ('core', H + 'Phones.cpp', '(guest ? GUEST_LASTS : UNUSED_LASTS)', 'UNUSED_LASTS', '^FAIL: end: a guest'),
    'mid-film': ('core', H + 'Phones.cpp', 'watching >= CLOCK_IS_SET && watching <= now ? watching : now', 'now',
                 '^FAIL: end: .*in the middle of a film'),
    'markup': ('core', H + 'Phones.cpp', ': Shows(c))', ': true)', '^FAIL: names: '),
    'psk': ('core', H + 'Noise.cpp', 'if (!CRYPTO::Hkdf(m_chain, m_psk, out)', 'if (!CRYPTO::Hkdf(m_chain, Key{}, out)',
            '^FAIL: handshake XXpsk0'),
    'again': ('channel', H + 'Channel.cpp', 'if (n < session->in || n >> 56 ||', 'if (n >> 56 ||', '^FAIL: again: '),
    'two-nonces': ('channel', H + 'Channel.cpp', 'm_window->sid != session.sid || session.compared ||', 'm_window->sid != session.sid ||',
                   '^FAIL: middle: (a second nonce|asked about again)'),
    'level': ('channel', H + 'Channel.cpp', 'if (!phone || !May(phone->level, order->op))', 'if (!phone)',
              '^FAIL: orders: what a phone may not do'),
    'told': ('channel', H + 'Channel.cpp', 'if (phone->level < section.least)', 'if (false)', '^FAIL: told: '),
    'removed': ('channel', H + 'Channel.cpp', '  for (const SessionId& sid : sessions)\n    Drop(sid, why);\n', '', '^FAIL: '),
    'two-phones': ('channel', H + 'Channel.cpp', 'if (m_window->candidate && (m_window->candidate->scanned || !meeting.scanned))',
                   'if (false)', '^FAIL: in: '),
    'off-stays': ('channel', H + 'Service.cpp', '  m_channel.End();\n', '', '^FAIL: on again: '),
    'old-phones': ('channel', H + 'Service.cpp', '  m_phones = CPhones();\n', '', '^FAIL: on again: a phone that is not in the file'),
    'serial': ('channel', H + 'Channel.cpp', ' || m_window->candidate->serial != serial)', ' || serial == 0)', '^FAIL: in: '),
    'fuzz-again': ('fuzz', H + 'Channel.cpp', 'if (n < session->in || n >> 56 ||', 'if (n >> 56 ||',
                   '^FAIL: an order that nobody gave, or twice'),
    'fuzz-serial': ('fuzz', H + 'Channel.cpp', ' || m_window->candidate->serial != serial)', ' || serial == 0)',
                    '^FAIL: let in by an answer that is not one'),
    'fuzz-level': ('fuzz', H + 'Channel.cpp', 'if (!phone || !May(phone->level, order->op))', 'if (!phone)',
                   '^FAIL: an order that the permission does not allow'),
    'fuzz-short': ('fuzz', H + 'Channel.cpp', 'if (box.size() < HEAD + 8 + 16 || box[0] != type)', 'if (box[0] != type)', 'SANITIZER'),
    'name': ('porter', C, 'if (!names_us(host, &local))', 'if (!host)', '^FAIL: who: by the name'),
    'network': ('porter', C, '((peer ^ g_nets[i].address) & g_nets[i].mask) == 0', '(peer | 1) != 0', '^FAIL: who: an address'),
    'container': ('porter', C, '        !is_card(i->ifa_name, 3))', '        false)', '^FAIL: who: the network of a container'),
    'origin': ('porter', C, 'if (!from_this_page(connection, host))', 'if (false)', '^FAIL: box: '),
    'body': ('porter', C, 'if (r->bodySize + *uploadSize > sizeof r->body)', 'if (false)', 'SANITIZER'),
    'goes-away': ('porter', C, 'fds[used++] = (struct pollfd){r->fd, POLLRDHUP, 0};', 'fds[used++] = (struct pollfd){r->fd, 0, 0};',
                  '^FAIL: phone: one that goes away'),
    'address': ('porter', C, 'if (known != (m->nlmsg_type == RTM_NEWADDR))', 'if (false)', '^FAIL: end: '),
    'open-file': ('confine', C, 'SCMP_SYS(exit), SCMP_SYS(exit_group),', 'SCMP_SYS(exit), SCMP_SYS(exit_group), SCMP_SYS(openat),',
                  '^FAIL: open: '),
    'program': ('confine', C, 'SCMP_SYS(exit), SCMP_SYS(exit_group),', 'SCMP_SYS(exit), SCMP_SYS(exit_group), SCMP_SYS(execve),',
                '^FAIL: exec: '),
    'reach': ('confine', C, 'SCMP_SYS(exit), SCMP_SYS(exit_group),',
              'SCMP_SYS(exit), SCMP_SYS(exit_group), SCMP_SYS(socket), SCMP_SYS(connect),', '^FAIL: (tcp|udp|unix|connect): '),
    'no-filter': ('confine', C, 'good = good && seccomp_load(filter) == 0;', '', '^FAIL: '),
    'text-gone': ('page', 'lang/es_ar.json', ' "stop": "Detener",\n', '', '^FAIL: texts: es_ar has not the texts of English'),
    'mark-gone': ('page', 'lang/es_es.json', '"Volumen {level}"', '"Volumen"', '^FAIL: texts: es_es: volume.at has not the marks'),
    'text-unknown': ('page', 'act.js', "t('no.level')", "t('no.such')", '^FAIL: texts: (the page asks for no.such|nobody asks for no.level)'),
    'from-text': ('page', 'dom.js', 'node.textContent = value;', 'node.innerHTML = value;', '^FAIL: policy: innerHTML in dom.js'),
    'inline': ('page', 'index.html', '<body>', '<body onload="begin()">', '^FAIL: policy: something inline'),
    'elsewhere': ('page', 'link.js', "post('/k'", "post('https://example.org/k'", '^FAIL: elsewhere: '),
    'one-side': ('page', 'page.css', '.corner{position:fixed;top:calc(var(--top) + 12px);inset-inline-end:', '.corner{position:fixed;top:0;right:',
                 '^FAIL: sides: .corner'),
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
