# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# databases_gen.py <Kodi tree> <folder>: what opens, creates and updates a database in the tree, over world.h instead of the
# rest of Kodi: the files that talk to SQLite whole, and the functions of CDatabase and CDatabaseManager that use them
import os
import re
import sys

tree, out = sys.argv[1:3]
X = os.path.join(tree, 'xbmc')


def read(name):
    with open(os.path.join(X, name), encoding='utf8') as f:
        return f.read()


def write(name, text):
    os.makedirs(os.path.dirname(os.path.join(out, name)), exist_ok=True)
    with open(os.path.join(out, name), 'w', encoding='utf8') as f:
        f.write(text)


def function(text, name):
    """a whole function of a file, from its name to the brace on the first column"""
    found = re.search(r'^[\w:<>&* ]*' + re.escape(name), text, re.M)
    if not found:
        sys.exit('databases_gen: no %s' % name)
    return text[found.start():text.index('\n}\n', found.start()) + 3]


for name in ('sqlitedataset.cpp', 'dataset.cpp', 'qry_dat.cpp'):
    text = re.sub(r'^#include "(?!utils/Map\.h)[^"]*".*\n', '', read('dbwrappers/' + name), flags=re.M)
    # (whose own warnings are those of Kodi)
    write(name, '#pragma GCC diagnostic ignored "-Wunused-parameter"\n#include "world.h"\n#include "dbwrappers/%s"\n%s' % (name.replace('.cpp', '.h'), text))

# (the test asks the manager for one database, which it has no need to offer)
header = read('DatabaseManager.h')
assert header.count('\nprivate:\n') == 1
write('kodi/DatabaseManager.h', '#include "world.h"\n' + header.replace('#include "threads/CriticalSection.h"\n', '').replace('\nprivate:\n', '\npublic:\n'))

settings = read('settings/AdvancedSettings.h')
settings = settings[settings.index('class DatabaseSettings\n'):]
write('databasesettings.inc', settings[:settings.index('\n};\n') + 4])

text = read('DatabaseManager.cpp')
write('manager.inc', ''.join(function(text, 'CDatabaseManager::%s(' % f) for f in
      ('CanOpen', 'UpdateDatabase', 'Update', 'UpdateVersion', 'UpdateStatus', 'UpdateDetails')))
text = read('dbwrappers/Database.cpp')
wanted = ['PrepareSQL(', 'Open(const DatabaseSettings', 'Open()', 'InitSettings(', 'CopyDB(', 'DropAnalytics(', 'Connect(', 'GetDBVersion(', 'IsOpen(',
          'Close(', 'BeginTransaction(', 'CommitTransaction(', 'RollbackTransaction(', 'InTransaction(', 'CreateDatabase(', 'UpdateVersionNumber(',
          '~CDatabase(']
if 'CDatabase::IsEmpty(' in text:
    wanted.append('IsEmpty(')
write('database.inc', ''.join(function(text, 'CDatabase::' + f) for f in wanted))
