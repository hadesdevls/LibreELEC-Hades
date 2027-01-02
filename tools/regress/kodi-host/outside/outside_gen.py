# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# outside_gen.py <Kodi tree> <folder>: what JSON-RPC does with the settings, the skin and the profiles, and the messenger of
# the application, over world.h instead of the rest of Kodi
import os
import re
import sys

tree, out = sys.argv[1:3]
X = os.path.join(tree, 'xbmc')


def read(name):
    with open(os.path.join(X, name), encoding='utf8') as f:
        return f.read()


def write(name, text):
    with open(os.path.join(out, name), 'w', encoding='utf8') as f:
        f.write('#include "world.h"\n' + text)


def bare(text):
    return re.sub(r'^#include "[^"]*".*\n', '', text, flags=re.M)


def function(text, name):
    """a whole function of a file, from its name to the brace on the first column"""
    found = re.search((r'^' if name.startswith('CProfile* ') else r'^[\w:<>&* ]*') + re.escape(name), text, re.M)
    if not found:
        return ''
    return text[found.start():text.index('\n}\n', found.start()) + 3] + '\n'


write('messenger.cpp', bare(read('messaging/ApplicationMessenger.cpp')))
here = os.path.exists(os.path.join(X, 'interfaces/json-rpc/OnApplication.cpp'))  # (a tree of before does not have it)
if here:
    write('onapplication.cpp', '#include "interfaces/json-rpc/OnApplication.h"\n' + bare(read('interfaces/json-rpc/OnApplication.cpp')))

text = read('interfaces/json-rpc/SettingsOperations.cpp')
own = re.search(r'^namespace\n\{\n/\*!\n \* Hades: a setting changes.*?^\} // namespace\n', text, re.M | re.S)
write('settings.cpp', ('#include "interfaces/json-rpc/OnApplication.h"\n' if here else '') + 'using namespace JSONRPC;\n' + (own[0] if own else '') +
      ''.join(function(text, 'CSettingsOperations::%s(' % f)
              for f in ('SetSettingValue', 'ResetSettingValue', 'GetSkinSettings', 'GetSkinSettingValue', 'SetSkinSettingValue')))

text = read('profiles/Profile.cpp')
manager = read('profiles/ProfileManager.cpp')
case = re.search(r'    case TMSG_LOADPROFILE:\n(    \{\n.*?\n    \}\n)', read('application/ApplicationMessageHandling.cpp'), re.S)
write('profiles.cpp', ''.join(function(text, f) for f in ('CProfile::CLock::CLock(', 'CProfile::CLock::Validate(', 'CProfile::CProfile(',
                                                         'CProfile::setDate(', 'CProfile::SetLocks(')) +
      'CProfile::~CProfile() = default;\nstatic const CProfile EmptyProfile;\n' +
      ''.join(function(manager, f) for f in ('CProfileManager::GetMasterProfile(', 'CProfileManager::GetCurrentProfile(',
                                             'CProfile* CProfileManager::GetProfile(', 'const CProfile* CProfileManager::GetProfile(',
                                             'CProfileManager::GetProfileIndex(', 'CProfileManager::GetProfileIndexById(',
                                             'CProfileManager::CopyProfiles(', 'CProfileManager::UpdateProfile(')) +
      'void HandleLoadProfile(const KODI::MESSAGING::ThreadMessage* pMsg)\n' + re.sub(r'^    ', '', case[1], flags=re.M))
write('profilesoperations.cpp', bare(read('interfaces/json-rpc/ProfilesOperations.cpp')))
