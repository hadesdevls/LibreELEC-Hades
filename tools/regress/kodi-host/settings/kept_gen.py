# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# kept_gen.py <Kodi tree> <folder>: the files of the tree that save and read what somebody has set, over world.h instead of
# the rest of Kodi, and the functions of the list of profiles and of the settings that use them
import os
import re
import sys

tree, out = sys.argv[1:3]
X = os.path.join(tree, 'xbmc')
SELF = {'XBMCTinyXML.cpp': 'utils/XBMCTinyXML.h', 'XBMCTinyXML2.cpp': 'utils/XBMCTinyXML2.h', 'KeptXml.cpp': 'utils/KeptXml.h',
        'XMLUtils.cpp': 'utils/XMLUtils.h', 'Profile.cpp': 'profiles/Profile.h'}


def read(name):
    with open(os.path.join(X, name), encoding='utf8') as f:
        return f.read()


def write(name, text):
    with open(os.path.join(out, name), 'w', encoding='utf8') as f:
        f.write(text)


def function(text, name, n=0):
    """a whole function of a file, from its name to the brace on the first column"""
    found = [m for m in re.finditer(r'^[\w:<>&* ]*' + re.escape(name), text, re.M)]
    if len(found) <= n:
        sys.exit('kept_gen: no %s' % name)
    return text[found[n].start():text.index('\n}\n', found[n].start()) + 3]


for name, header in SELF.items():
    folder = 'profiles' if name == 'Profile.cpp' else 'utils'
    text = re.sub(r'^#include "[^"]*".*\n', '', read('%s/%s' % (folder, name)), flags=re.M)
    more = {'KeptXml.cpp': '#include "utils/XBMCTinyXML.h"\n#include "utils/XBMCTinyXML2.h"\n#include "utils/XmlSalvage.h"\n'
                           '#include "platform/posix/filesystem/SafeFile.h"\n',
            'Profile.cpp': '#include "utils/XMLUtils.h"\n',
            'XBMCTinyXML.cpp': '#include "utils/KeptXml.h"\n', 'XBMCTinyXML2.cpp': '#include "utils/KeptXml.h"\n'}.get(name, '')
    write(name, '#include "world.h"\n#include "%s"\n%s%s' % (header, more, text))

text = read('profiles/ProfileManager.cpp')
write('profiles.inc', '\n'.join(re.findall(r'^#define (?:XML|PROFILES|MASTER|INVALID)_.*$', text, re.M)) + '\n' +
      ''.join(function(text, 'CProfileManager::%s(' % f) for f in ('Load', 'Save', 'AddProfile', 'InsertProfile', 'SetCurrentProfileId')))
text = read('settings/Settings.cpp')
write('settings.inc', ''.join(function(text, 'CSettings::%s' % f) for f in ('Load(const std::string &file)', 'Save(const std::string& file)', 'ToXml(')))


def without(file, name, said):
    """what a part of the settings does where the file does not have it: its function up to there"""
    text = read(file)
    body = function(text, name + '::Load(const TiXmlNode')
    at = body.index(said)
    return ('\n'.join(re.findall(r'^#define XML_VIEWSTATESETTINGS.*$', text, re.M)) + '\n' +
            body[:body.index('\n  }\n', at) + 5].replace('%s::Load' % name, name) + '  return true;\n}\n')


write('parts.inc', without('view/ViewStateSettings.cpp', 'CViewStateSettings', 'no <viewstates>') +
      without('settings/DisplaySettings.cpp', 'CDisplaySettings', 'contain <resolutions>'))
