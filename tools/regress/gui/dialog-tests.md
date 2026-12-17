# XML dialog and GUI stall regression tests

## XML dialog

Run once on a fresh Kodi profile in an offline test VM with the GUI
running and the first-run wizard completed. Copy the whole `xml-dialog`
directory to a writable location in the guest. For example, with that
directory at `/storage/xml-dialog`, run the following in the guest.

```sh
kodi-send --action='RunScript(/storage/xml-dialog/default.py)'
```

Wait for the last line of `progress` in that directory to be `PASS` or a
failure, for at most 30 seconds. Capture the guest's Kodi log even on
timeout. On the host, from this directory, run
`python3 -I xml-dialog/check.py /path/to/kodi.log`. A timeout or a nonzero
exit is a failure. Use a new directory and log for each test.

With the regression the script stops at the first lookup of the empty
list. With the fix, two services make GUI calls while the script adds
400 items. The script checks the focused item list, looks up a second
list by focus first, adds and removes controls individually and in a
batch, and waits for a final GUI command. Two more threads each create
two instances of each of the four window classes. With all 16 windows
alive, the script checks their distinct properties by ID through the
window manager. No window is released until that inspection finishes.

For concurrency diagnostics, use a Kodi build with ThreadSanitizer and
inspect the reports after the script exits. Check for calls to the window
during construction and for an object mutex held across a call that takes
the frame move guard. A script result alone cannot detect either problem.

## Stall watcher

On Linux x86-64 with glibc 2.35 or newer, build the production watcher
with a test thread wrapper and a log sink. Set `KODI` to the absolute path
of the Kodi source tree. Run from this directory with a C++20 compiler
that supports `std::format`.

```sh
out=$(mktemp -d)
g++ -std=c++20 -pthread -rdynamic -O2 -Wall -Wextra -Werror -DTARGET_LINUX \
  -Istall -I"$KODI/xbmc" stall/test.cpp "$KODI/xbmc/application/GUIStallWatch.cpp" \
  -o "$out/stall_watch"
timeout 22 "$out/stall_watch" > "$out/full.log"
python3 -I stall/verify.py "$out/full.log"
```

The test first keeps the interface moving. It then pauses it with two
other threads waiting on the same mutex. The verifier checks the thread
IDs and call sites, and rejects incomplete reports and false alarms.

## Home menu during startup

Use another fresh offline guest with Estuary, the home screen active
and playback stopped. Copy the home-rows directory to /storage and run
`kodi-send --action='RunScript(/storage/home-rows/default.py)'`.
Collect the guest log on completion or after 30 seconds. Run
`python3 -I home-rows/check.py /path/to/kodi.log` on the host.

A service queries the active window while another thread publishes
20 properties and looks up the main menu on successive frames. Each
lookup checks both a fresh wrapper and an already cached control. The
script must finish without a stall. This exercises Kodi's home controls
without requiring a third-party skin.
