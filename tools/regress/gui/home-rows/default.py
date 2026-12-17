# SPDX-License-Identifier: GPL-2.0-or-later
"""Publish home rows and look up the real home menu without a modal window."""

import os
import threading
import traceback

import xbmc
import xbmcgui

ROOT = os.path.dirname(os.path.abspath(__file__))


def mark(step):
    xbmc.log("Home test: " + step, xbmc.LOGINFO)
    with open(os.path.join(ROOT, "progress"), "a", encoding="utf-8") as out:
        print(step, file=out)


def require(ok, reason):
    if not ok:
        raise AssertionError(reason)


def run():
    with open(os.path.join(ROOT, "progress"), "x", encoding="utf-8"):
        pass
    require(xbmcgui.getCurrentWindowId() == 10000, "home not active")
    require(xbmc.getSkinDir() == "skin.estuary", "unexpected skin")
    require(not xbmc.Player().isPlaying(), "unexpected playback")
    mark("home")
    home = xbmcgui.Window(10000)
    prefix = "hades.home.test.row."
    errors = []
    ready = threading.Event()
    stop = threading.Event()

    def service():
        try:
            visitor = xbmcgui.Window(10000)
            while not stop.is_set():
                xbmc.getInfoLabel("System.CurrentWindow")
                xbmc.getCondVisibility("Window.IsActive(home)")
                visitor.getProperty(prefix + "19")
                ready.set()
                stop.wait(0.008)
        except Exception:
            errors.append(traceback.format_exc())
            ready.set()

    thread = threading.Thread(target=service)
    thread.start()
    try:
        require(ready.wait(4) and not errors, "service failed to start")
        for row in range(20):
            home.setProperty(prefix + str(row), "row %02d" % row)
        for row in range(20):
            require(home.getProperty(prefix + str(row)) == "row %02d" % row, "row property")
        mark("20 rows")
        mark("getControl")
        for visit in range(20):
            # Cross frame boundaries instead of doing all requests in the
            # short interval just opened for a service's visibility query.
            xbmc.sleep(19 + visit % 7)
            view = xbmcgui.Window(10000)
            menu = view.getControl(9000)
            require(menu.getId() == 9000 and view.getControl(9000).getId() == 9000, "home menu")
            require(xbmc.getCondVisibility("Window.IsActive(home)"), "home was replaced")
        mark("20 uncached and 20 cached")
    finally:
        stop.set()
        thread.join(4)
        require(not thread.is_alive() and not errors, "service failed " + str(errors))
        for row in range(20):
            home.clearProperty(prefix + str(row))
    xbmc.executebuiltin("Dialog.Close(busydialognocancel)", True)
    mark("PASS")


try:
    run()
except Exception:
    mark("FAIL " + traceback.format_exc())
