# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise uncached XML control wrappers and GUI calls from script threads."""

import os
import threading
import traceback

import xbmc
import xbmcgui

ROOT = os.path.dirname(os.path.abspath(__file__))
done = threading.Event()
started = threading.Event()
failures = []
counts = [0, 0]


def mark(line):
    xbmc.log("Dialog test: " + line, xbmc.LOGINFO)
    with open(os.path.join(ROOT, "progress"), "a", encoding="utf-8") as out:
        print(line, file=out)


def require(ok, reason):
    if not ok:
        raise AssertionError(reason)


def service(index):
    try:
        while not done.is_set():
            xbmc.getInfoLabel("System.CurrentWindow")
            xbmc.getCondVisibility("Window.IsActive(home)")
            xbmc.executebuiltin("Dialog.Close(busydialognocancel)")
            counts[index] += 1
            started.set()
            done.wait(0.012)
    except Exception:
        failures.append(traceback.format_exc())
        started.set()


def concurrent_windows():
    # Keep the objects on their creating threads. A duplicate ID would leave
    # at least one marker unreachable through the window manager.
    workers = 2
    count = 8
    barrier = threading.Barrier(workers, timeout=6)
    ready = [threading.Event() for _ in range(workers)]
    release = threading.Event()
    key = "dialog.test.marker"

    def create(index):
        live = []
        try:
            for number in range(count):
                barrier.wait()
                kind = (xbmcgui.WindowXMLDialog, xbmcgui.WindowXML,
                        xbmcgui.WindowDialog, xbmcgui.Window)[number % 4]
                args = ("Results.xml", ROOT, "Default", "1080i") if number % 4 < 2 else ()
                window = kind(*args)
                window.setProperty(key, "%d:%d" % (index, number))
                live.append(window)
            ready[index].set()
            require(release.wait(8), "window inspection timed out")
        except Exception:
            failures.append(traceback.format_exc())
            ready[index].set()
        finally:
            live.clear()

    threads = [threading.Thread(target=create, args=(index,)) for index in range(workers)]
    for thread in threads:
        thread.start()
    try:
        require(all(event.wait(8) for event in ready), "window construction timed out")
        require(not failures, "construction failed")
        expected = {"%d:%d" % (i, n) for i in range(workers) for n in range(count)}
        found = []
        for wid in range(13000, 13100):
            try:
                marker = xbmcgui.Window(wid).getProperty(key)
            except RuntimeError as error:
                if "Window id does not exist" not in str(error):
                    raise
                continue
            if marker:
                found.append(marker)
                if len(found) == len(expected):
                    break
        require(len(found) == len(expected) and set(found) == expected, "window ID collision")
    finally:
        release.set()
        for thread in threads:
            thread.join(3)
        require(not any(thread.is_alive() for thread in threads), "window thread did not stop")
    require(not failures, "window retirement failed")
    mark("16 distinct windows")


class Results(xbmcgui.WindowXMLDialog):
    passed = False

    def onInit(self):
        try:
            self.setFocusId(2000)
            mark("empty focus")
            xbmc.executebuiltin("Dialog.Close(busydialognocancel)")
            mark("getControl")
            items = self.getControl(2000)
            mark("wrapped")
            require(items.size() == 0, "expected an empty list")
            before = counts.copy()
            for batch in range(8):
                items.addItems([xbmcgui.ListItem("Choice %d" % n)
                                for n in range(50 * batch, 50 * (batch + 1))])
                xbmc.sleep(10)
                if batch == 6:
                    for _ in range(100):
                        if all(now > old for now, old in zip(counts, before)):
                            break
                        xbmc.sleep(20)
                    else:
                        raise AssertionError("services made no progress while filling the list")
            self.setFocusId(2000)
            for _ in range(100):
                xbmc.sleep(20)
                if xbmc.getCondVisibility("Control.HasFocus(2000)") and items.size() == 400:
                    break
            require(items.size() == 400 and self.getFocusId() == self.getFocus().getId() == 2000,
                    "list size or focus")
            require(self.getControl(2000).getListItem(399).getLabel() == "Choice 399", "last item")
            mark("filled 400")

            # The second XML list has never been requested by ID.
            self.setFocusId(2001)
            for _ in range(100):
                xbmc.sleep(20)
                if self.getFocusId() == 2001:
                    break
            require(self.getFocus().getId() == 2001, "first lookup by focus")
            mark("wrapped by focus")

            labels = [xbmcgui.ControlLabel(0, 0, 50, 30, str(i)) for i in range(3)]
            self.addControl(labels[0])
            self.addControls(labels[1:])
            ids = [label.getId() for label in labels]
            require(len(set(ids)) == 3 and min(ids) > 0, "added controls")
            for cid in ids:
                require(self.getControl(cid).getId() == cid, "cache lookup")
            self.removeControl(labels[0])
            self.removeControls(labels[1:])
            require(all(label.getId() == 0 for label in labels), "detached controls")
            mark("removed controls")
            self.passed = True
        except Exception:
            failures.append(traceback.format_exc())
        finally:
            self.close()


def run():
    with open(os.path.join(ROOT, "progress"), "x", encoding="utf-8"):
        pass
    mark("begin")
    threads = [threading.Thread(target=service, args=(i,)) for i in range(len(counts))]
    for thread in threads:
        thread.start()
    try:
        require(started.wait(3), "services did not start")
        dialog = Results("Results.xml", ROOT, "Default", "1080i")
        dialog.doModal()
        require(dialog.passed, "dialog checks failed")
        del dialog
        concurrent_windows()
    finally:
        done.set()
        for thread in threads:
            thread.join(3)
        require(not any(thread.is_alive() for thread in threads), "service did not stop")
    require(not failures and min(counts) >= 2, "service failure")
    xbmc.executebuiltin("Dialog.Close(busydialognocancel)", True)
    mark("services %d %d" % tuple(counts))
    mark("PASS")


try:
    run()
except Exception:
    mark("FAIL " + "\n".join(failures + [traceback.format_exc()]))
