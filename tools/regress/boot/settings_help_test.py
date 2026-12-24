# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The explanation under the list of the settings of LibreELEC is that of the row that is chosen, whatever moved the list,
# and no key stops on a heading. The window is the add-on's own; the list of Kodi is a stand-in that has moved already
# when the window hears of the key, as Kodi's has.
#   settings_help_test.py <sources of the add-on>
import runpy
import sys
from pathlib import Path
from types import SimpleNamespace as NS

sys.modules.update(
    oe=NS(CANCEL=(9, 10, 92), dictModules={}), modules=NS(Module=object), defaults=NS(),
    log=NS(DEBUG=0, INFO=1, log=lambda *a: None, log_function=lambda: lambda f: f), xbmc=NS(),
    xbmcaddon=NS(Addon=lambda **kw: NS(getAddonInfo=str)), xbmcgui=NS(WindowXMLDialog=object, Dialog=object, ListItem=object), ui_tools=NS(), regdomain=NS(), dbus_connman=NS(), dbussy=NS())
mainWindow = runpy.run_path(str(Path(sys.argv[1]) / 'resources/lib/oeWindows.py'))['mainWindow']
UP, DOWN, RIGHT, PAGE_UP, PAGE_DOWN, HOME, END, MOUSE, BACK = 3, 4, 2, 5, 6, 159, 160, 107, 92
failed = 0


class Rows:
    """A list: 'H' is a heading, and anything else a row with that explanation."""

    def __init__(self, rows, at):
        self.rows, self.at, self.chosen, self.looked = rows, at, 0, 0

    def getSelectedPosition(self):
        return self.at

    def size(self):
        return len(self.rows)

    def getListItem(self, n):
        self.looked += 1
        assert self.looked < 100, 'it goes round and round'
        return NS(getProperty={'typ': 'separator' if self.rows[n] == 'H' else 'bool', 'InfoText': '' if self.rows[n] == 'H' else self.rows[n]}.get)

    def selectItem(self, n):
        self.at, self.chosen = n, self.chosen + 1


def after(rows, was, to, key):
    """(the explanation, the row, how many times the window chose one, how many times it wrote the explanation)"""
    lst, said, written = Rows(rows, to), {'InfoText': rows[was]}, []
    w = mainWindow()
    w.lastGuiList, w.visible, w.closed = was, True, 0
    w.getFocusId, w.getControl, w.setFocusId = lambda: 1100, lambda n: lst, lambda n: None
    w.setProperty = lambda name, value: (said.update({name: value}), written.append(name))
    w.close = lambda: setattr(w, 'closed', w.closed + 1)
    w.onAction(NS(getId=lambda: key))
    return said['InfoText'], lst.at, lst.chosen, len(written)


def check(what, got, want):
    global failed
    print(f'ok: {what}' if got == want else f'FAIL: {what}: {got}, and not {want}')
    failed += got != want


PAGE = ['H', 'a', 'b', 'c', 'H', 'd', 'e', 'f', 'H', 'g']
check('down one row', after(PAGE, 1, 2, DOWN), ('b', 2, 0, 1))
check('up one row', after(PAGE, 3, 2, UP), ('b', 2, 0, 1))
check('down over a heading', after(PAGE, 3, 4, DOWN), ('d', 5, 1, 1))
check('up over a heading', after(PAGE, 5, 4, UP), ('c', 3, 1, 1))
check('up from the first row, to the last one', after(PAGE, 1, 0, UP), ('g', 9, 1, 1))
check('up over a heading to a first row that is not one', after(['a', 'H', 'b'], 2, 1, UP), ('a', 0, 1, 1))
check('into the list, on a heading', after(PAGE, 5, 0, RIGHT), ('a', 1, 1, 1))
check('a page down', after(PAGE, 1, 7, PAGE_DOWN), ('f', 7, 0, 1))
check('a page down, on a heading', after(PAGE, 2, 8, PAGE_DOWN), ('g', 9, 1, 1))
check('a page up', after(PAGE, 7, 2, PAGE_UP), ('b', 2, 0, 1))
check('a page up, on the heading at the top', after(PAGE, 5, 0, PAGE_UP), ('a', 1, 1, 1))
check('home', after(PAGE, 7, 0, HOME), ('a', 1, 1, 1))
check('end', after(PAGE, 1, 9, END), ('g', 9, 0, 1))
check('the mouse on a row', after(PAGE, 1, 6, MOUSE), ('e', 6, 0, 1))
check('the mouse on a heading: it stays there, with nothing explained', after(PAGE, 1, 4, MOUSE), ('', 4, 0, 1))
check('nothing that moved: nothing written', after(PAGE, 6, 6, MOUSE), ('e', 6, 0, 0))
check('a page of headings alone', after(['H', 'H'], 0, 1, DOWN)[2:], (0, 1))
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(bool(failed))
