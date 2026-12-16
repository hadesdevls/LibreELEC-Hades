# tools/regress/conc

Races between Kodi's threads, found by ThreadSanitizer in the real Kodi of an image: a `kodi.bin` built with
`-fsanitize=thread` from the build folder's own Kodi build, bound over the image's in QEMU, and scenarios that drive it
the way the interface, JSON-RPC and Python add-ons do. Nothing here goes into an image. It is not a stage of
`run-regress.sh`: one check costs a build of Kodi and a virtual machine (below).

## What it checks

| Check (`REGRESS-ITEM conc/…`) | Scenario | The race |
| --- | --- | --- |
| `settings-logger-startup` | Kodi starts, with its service add-ons | the loggers of the settings library (`static Logger s_logger` of `xbmc/settings/lib`), set on the main thread before any other thread exists, read later by any |
| `playlist-artjob-musicart` | an album of the music library is queued and plays; its art is changed twice from its information dialog while a Python add-on reads the playlist | the art job (`CSetArtJob`, `CApplication::UpdateCurrentPlayArt()`) and the songs of the playlist |
| `playlist-guiinfo-musicart`, `playlist-guiinfo-videoplaylist` | a Python add-on asks for the labels of the next entries (`xbmc.getInfoLabel()`, `xbmc.getInfoImage()`) | the playlist's items, loaded by that thread while the main thread reads them |
| `playlist-dir-musicart`, `playlist-dir-videoplaylist` | the video playlist window is shown while the playlist plays, moves on and changes; a Python add-on lists `playlistvideo://` and `playlistmusic://` (JSON-RPC may not: `CFileUtils::RemoteAccessAllowed()`) | the two properties that a listing sets on the playlist's items, and the list that frees the items' layouts as it ends, while the main thread draws them |
| `player-item-mitem` | another file is asked for 30 times while a video plays, while a Python add-on shows and hides the subtitles without a pause | the player's item (`CVideoPlayer::m_item`), replaced by the player's thread while the add-on's thread reads it |
| `player-destroy-stop` | 48 stops (by `kodi-send`) while a Python add-on and a JSON-RPC connection seek without a pause | a player whose last copy was another thread's: destroyed on that thread, its renderer waiting 2 s (`timed out waiting for renderer to uninit`). It passes when the case happened (`another thread still holds the player`) with no such wait and no report |
| `playlist-window-videoplaylist` | the same, after each of the 12 changes | no race: the number of entries the video playlist window shows (`Container.NumItems`) against the playlist's (`Playlist.Length(video)`), since the window lists a playlist on the main thread. It is `NOT-RUN` with fewer than 6 changes read with the window shown, or with a playlist whose length never changed |
| `kodi-lives` | all | Kodi did not die (a report of ThreadSanitizer that ends it, or a second Kodi started). A death also fails every check of its scenario |

A check is `NOT-RUN` when its scenario did not do what it is for (no art changed, no round of the add-on's thread, a
stop that never met another thread's copy). Every report of the run is listed by `tsan-sort.py` with its scenario, also
those of no check here (`other`): Kodi's model lets the threads of a window's background loaders write into the
window's items while the main thread draws them, and those reports are expected.

## How to run it

```
export REGRESS_WORK=<work folder> REGRESS_LE_BUILD=<build folder of the tree whose image is tested>
# BASE: the Kodi commit the build folder was built from (the recipe's archive with every patch of the tree)
git -C <kodi repository> diff --name-only BASE <ref under test> > list.txt
tsan-kodi.sh <tree of the ref> list.txt $REGRESS_WORK/kt full    # the first time: the copy, and every object
tsan-kodi.sh <another tree> list.txt $REGRESS_WORK/kt             # then only the objects that read a changed file
bash cq.sh <label> $REGRESS_WORK/kt/kodi.bin [image base name]
```

- `tsan-kodi.sh` only reads the build folder: it copies its Kodi build into `<work>/src` and compiles every object of
  `kodi.bin` with the build folder's own command (`ninja -t commands kodi.bin`), changed to `-fsanitize=thread -O1 -g1
  -fno-omit-frame-pointer` without LTO, in a 6 GB scope with `TSAN_JOBS` jobs (4). With `BASE_REPO` and `BASE` set, the
  full run first checks that the build folder has `BASE`'s version of every listed file. A tree whose code needs a newer
  library than the build folder has does not compile: test such a change on the build folder's commit.
- `cq.sh` makes the image's storage larger, writes the TSan `kodi.bin`, the toolchain's `libtsan.so.2`, four tagged WAV
  songs (`mkmedia.py`) and the scripts into it, binds the `kodi.bin` over the image's at start (checked by SHA256 in the
  guest), and drives it through a root shell on the second serial port (`cq.py`, with `rpc.py` for JSON-RPC and
  `loop.py`, `sub.py` and `hold.py` as the add-ons). The reports go to `/storage/tsan/race.<pid>` in the guest; after
  the run they are read from the disk image with `debugfs`, with `kodi.log`, into `q/<label>/out/guest`.
  `tsan-sort.py` gives each report its scenario and its race; its lines are in `q/<label>/sort.txt`.
- `CQ_SCENARIOS` (a comma list of `musicart`, `videoplaylist`, `mitem`, `stop`) runs only those; the checks of the
  others are `NOT-RUN`. A build without the playlists' change dies or hangs in `videoplaylist` (the race of that
  check), so its later scenarios are run on their own.
- **Both directions:** the same scenarios with a `kodi.bin` built from the tree without the change must fail the check
  that the change is for (the race reported, or the renderer's wait logged). The results of 2.0 are below.

## Results of 2.0

"Before": the build folder's Kodi without the change each check is for (for the player, without the item's lock and
without the player kept for the application thread; for the playlists, without the frame move guard). "After": with
it. The counts are reports of ThreadSanitizer.

| Check | Before | After |
| --- | --- | --- |
| `settings-logger-startup` | PASSED, 0 | PASSED, 0 |
| `playlist-dir-videoplaylist` | FAILED: Kodi died (38 reports); in a second run, 99 reports, two of them a heap use after free in the drawing of the playlist window, and the main thread hung | PASSED, 0 (545 rounds of the add-on) |
| `playlist-dir-musicart` | PASSED, 0 (not shown in this scenario) | PASSED, 0 (861 rounds) |
| `playlist-artjob-musicart` | FAILED, 12 | PASSED, 0 |
| `playlist-guiinfo-*` | PASSED, 0: not shown by these scenarios (the race is shown by reading the code) | PASSED, 0 |
| `player-item-mitem` | FAILED, 14 (9976 changes of the subtitles) | PASSED, 0 (7785 changes) |
| `player-destroy-stop` | FAILED: 4 waits of 2 s and 1 report (the player destroyed on a JSON-RPC thread) | PASSED: 7 players kept and destroyed by the application thread, no wait, no report |
| `playlist-window-videoplaylist` | not run (added after; Kodi without the change dies or hangs in this scenario) | PASSED: 12 of 12 changes, the playlist of 4 to 6 entries (`videoplaylist` alone) |
| `kodi-lives` | FAILED in the first run, PASSED in the others | PASSED |

The reports of no check here are Kodi's own, before and after: none names the changed code, and no lock-order
inversion has the frame move guard in it. Among them, before, an add-on's `xbmc.getInfoLabel()` of any label read
the item that plays (`CGUIInfoManager`'s other providers) while the main thread replaced it; none came after, but
only because the add-on made fewer rounds (it waits for the guard): that read is Kodi's model, not changed here.

## Cost (2.0, build host of 32 threads shared with other work)

- `tsan-kodi.sh`, full (1704 objects, 4 jobs, 6 GB scope): 15 min 40 s; then only the objects that read a changed
  file: 1 min 44 s for 100 objects, 7 min 20 s for 491; the archives and the link, 8 s. The `kodi.bin` is 223 MB, and
  the copy of the build with its objects (`<work>/kt`) 1.6 GB.
- `cq.sh`, every scenario: 9 min (preparation, the virtual machine and the reading of the reports); `mitem` and `stop`
  alone: 6 min; `videoplaylist` alone: 2 min 30 s. The virtual machine runs in its own 6 GB scope and needs 8 GB available.
