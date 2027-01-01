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
| `stack-progress-all` | 48 stops with seeks from both the add-on and JSON-RPC | a reader of stack playback state racing with a reset of the stack |
| `fullscreen-video-all` | the same stops, with the opening thread and full-screen write in the log | an unlocked read of the full-screen video flag during a mode change |
| `player-destroy-stop` | 48 stops (by `kodi-send`) while a Python add-on and a JSON-RPC connection seek without a pause | a player whose last copy was another thread's: destroyed on that thread, its renderer waiting 2 s (`timed out waiting for renderer to uninit`). It passes when the case happened (`another thread still holds the player`) with no such wait and no report |
| `playlist-window-videoplaylist` | the same, after each of the 12 changes | no race: the number of entries the video playlist window shows (`Container.NumItems`) against the playlist's (`Playlist.Length(video)`), since the window lists a playlist on the main thread. It is `NOT-RUN` with fewer than 6 changes read with the window shown, or with a playlist whose length never changed |
| `kodi-lives` | all | Kodi did not die (a report of ThreadSanitizer that ends it, or a second Kodi started). A death also fails every check of its scenario |

A check is `NOT-RUN` when its scenario did not do what it is for (no art changed, no round of the add-on's thread, a
stop that never met another thread's copy). Every report of the run is listed by `tsan-sort.py` with its scenario, also
those outside these checks (`other`). Review both stacks of those reports separately. A pass covers only
the named cases. The final mark and every file named in the marks must be present.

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
- In the ThreadSanitizer build only, a separate compilation unit raises the existing full-screen opening diagnostic
  to info. The source copy is unchanged. The driver counts the lines of the current Kodi log before and after the stop
  loop. Within those bounds, at least one thread must open a video stream, log the write and exit, in that order.
  Without this evidence the full-screen check is `NOT-RUN`. A race anywhere in the run still fails it.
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
only because the add-on made fewer rounds (it waits for the guard). That read is changed by `x86-4/kodi-9350` to
`9353`, and checked on the build host (below).

## The playing item on the build host (`guiinfo.sh`)

`CGUIInfoManager`'s playing item, and what its info providers keep of it, changed and read by several threads at
once, without QEMU: `guiinfo_bench.cpp` is compiled with the command of Kodi's `main.cpp` and linked with the objects
of the `kodi.bin` that `tsan-kodi.sh` built, in place of Kodi's `main()`. It starts Kodi's services as Kodi's unit
tests do (`InitForTesting()`), marks its main thread as the application's and makes a `CGUIInfoManager`. The main
thread changes the item as Kodi does (playback starts and stops, its information changes, the streams change, a slide
show moves on) and processes the application's messages; another thread changes the item 100 times a second as the
threads of ID3 tags, RDS, PVR's timers and AirTunes do; others read, as a Python add-on (`xbmc.getInfoLabel()`,
`xbmc.getInfoImage()`, 13 labels), JSON-RPC (a copy of the item's tags) and a job (`ListItem.IsPlaying`) do.

| Check (`REGRESS-ITEM conc/guiinfo-…`) | The race, or what is checked |
| --- | --- |
| `labels` | an add-on's labels of the playing item while it changes |
| `tags` | a copy of the item's tags (`GetCurrentMovieTag()`, `GetCurrentSongTag()`) while it changes |
| `isplaying` | `ListItem.IsPlaying` on a job's thread: the player provider's copy of the item |
| `writers` | the item changed by another thread while the main thread reads or changes it |
| `streams` | the labels of the playing streams (`VideoPlayer.VideoCodec`…) while they change |
| `slide` | the labels of the slide shown (`Slideshow.*`) while it changes |
| `other` | any report with none of the bench's functions in its stacks |
| `values` | every title the add-on read is one of those set (a torn read gives another) |
| `applied` | a change asked for on another thread is made when the main thread processes its messages |
| `order` | a change asked for on another thread before a change of the main thread comes before it |
| `lives` | the bench ended by itself |

```
export REGRESS_LE_BUILD=<build folder>
tsan-kodi.sh <kodi tree> list.txt <work>/kt [full]       # as above
guiinfo.sh build <work>/kt                               # the bench: <work>/kt/guiinfo_bench
guiinfo.sh race <work>/kt <new run dir> [ms]              # 3000 ms; the verdicts, and <run dir>/sort.txt
TSAN_KODI_PLAIN=1 tsan-kodi.sh <kodi tree> list.txt <work>/kp full   # the same build without the sanitizer, at -O3
guiinfo.sh build <work>/kp
guiinfo.sh measure <work>/kp <new run dir> [calls]        # the time of the reads, held to one processor
```

The bench runs with the build folder's loader and the libraries of its image's system tree, never the host's
(checked before each run), in a 6 GB scope. `guiinfo-sort.py` gives each report its check from the bench's
functions in its stacks. `GUIINFO_BENCH` runs a copy of the bench kept before `<work>/kt` was built again from
another tree (to measure two trees in turns). A header new in the tree has no line in the build folder's
dependencies: the objects that read it are compiled again only through a changed header of the build folder that
includes it (`tsan-kodi.sh` says so: `NEW HEADER`). A source new in the tree is compiled with the command of a unit
of its folder and goes into that unit's archive (the tree's `CMakeLists.txt` of that folder must name it), each run,
as the build folder knows nothing of what it reads; a library that the tree's CMake adds is in neither (`HdrGainMap.cpp`
is compiled as without libultrahdr). `TSAN_KODI_INC=<folder>` puts a folder of headers before the sysroot's, for a
tree whose series changed headers that the build folder installed: those of the tree's libplacebo, from its recipe
with its patches applied (`libplacebo-9100` adds `pl_color_map_params.target_gain`, which `dvbridge_render.c` reads).

Results of 2.0 (its Kodi before them, then with the four changes of `x86-4/kodi-9350` to `9353`; ThreadSanitizer's
reports, 3000 ms):

| Check | Before | After |
| --- | --- | --- |
| `labels` | FAILED, 106 | PASSED, 0 (17635 rounds of the add-on, 869 of the main thread) |
| `tags` | FAILED, 546 | PASSED, 0 (2279776 copies) |
| `isplaying` | FAILED, 1 | PASSED, 0 (544054 rounds of the job) |
| `writers` | FAILED, 446 | PASSED, 0 (296 changes of the other thread) |
| `streams` | FAILED, 8 | PASSED, 0 |
| `slide` | FAILED, 8 | PASSED, 0 |
| `other` | FAILED, 11: mutexes of items destroyed while locked, and the item's path, with Kodi's own threads on the other side | PASSED, 0 |
| `values`, `applied`, `order` | FAILED: no line, the bench died first | PASSED: 6086 titles read, every one of them set |
| `lives` | FAILED: a SEGV on the other thread, in `SetCurrentItem()` → `CGamesGUIInfo::InitCurrentItem()` → `CFileItem::IsGame()`: the main thread had reset the item meanwhile (no video tag any more), so `IsGame()` went on to the add-on cache, which the bench does not start | PASSED |

In a first run, with the other thread changing the item every 200 µs instead of 10 ms, the bench without the change
ended (110, 663, 1, 623, 9, 9 and 21 reports; `values`, `applied` and `order` PASSED, since Kodi without the change
makes each change on the thread that asks for it). With the change, at that pace the queue grew faster than the main
thread applied it (5.4 GB in 3 s): the main thread now takes the whole queue at once, so a fast thread cannot hold it,
and the bench asks 100 times a second, still more often than any thread of Kodi (those of ID3, RDS and PVR change the
item when a song, a radio text or a program changes).

Both directions of each part of the change, built from the tree with the change and one mutant:

- **Mutant A**: every thread reads the main thread's own reference (`Read()` and `Get()` take the main thread's way
  on every thread), and the main thread's changes do not apply the queue first. All 11 FAILED: `labels` (225 reports),
  `tags` (952), `isplaying` (2), `streams` (13) and `other` (15) with races, and the bench hung after 1207 reports
  (`lives`: exit 124, the run's time limit), so `values`, `applied` and `order` have no line and `writers` and `slide`
  (0 reports) fail only because it did not end. The queue part (`order`) was shown by the same mutant of a first
  version, whose queue was the one of the final version: `order` FAILED, the other thread's change came after the main
  thread's reset.
- **Mutant B**: no wake message. `applied` FAILED (the change waits for the next change of the main thread); the rest
  PASSED.

Cost: the same bench, `measure`, built with `TSAN_KODI_PLAIN=1` (-O3 without LTO), held to one processor; the least
time per call of 6 runs of 7 x 2,000,000 calls each, Kodi before and after the four changes in turns:

| Call | Main thread, before | after | Another thread, before | after |
| --- | ---: | ---: | ---: | ---: |
| `VideoPlayer.Title` | 17.3 ns | 17.4 ns | 17.4 ns | 20.4 ns |
| `Player.Filename` | 51.0 | 50.4 | 51.1 | 53.8 |
| `MusicPlayer.Artist` | 22.4 | 22.8 | 22.6 | 26.0 |
| `VideoPlayer.VideoCodec` | 17.5 | 18.0 | 17.7 | 23.8 |
| `Slideshow.Filename` | 38.5 | 38.9 | 38.6 | 46.1 |
| `Player.Art(thumb)` | 55.7 | 53.5 | 56.0 | 57.2 |
| `ListItem.IsPlaying` | 57.0 | 58.8 | 57.4 | 61.7 |
| `GetCurrentMovieTag()` | 2.3 | 2.4 | 2.4 | 9.5 |
| `xbmc.getInfoLabel(VideoPlayer.Title)` | 203.8 | 194.8 | 203.1 | 198.7 |
| control: `TranslateString(VideoPlayer.Title)` | 177.4 | 171.0 | 177.3 | 168.7 |

On the main thread a read is the test of a `thread_local` flag and what it read before; `ListItem.IsPlaying` is 1.8 ns
slower there (the test, and the function that reads the copy set up before it). On another thread a read takes a
counted reference: a few ns more.

## The interface read by other threads (`guiinfo.sh windows`)

The same bench, with the interface: a Home window, a window with a group of controls and a focused list item, and a
window that the application's thread adds and deletes. The application's thread changes the windows' properties, the
group's visibility and the focused item, evaluates a condition and processes the application's messages, and lets
other threads into the interface once a round as `CApplication::FrameMove()` does (the frame move guard); others read
as a Python add-on (`Window(Home).Property()` and the property of the window that comes and goes), a job
(`Control.IsVisible()`), JSON-RPC (`ListItem.Label` of the focused item) and the job of a condition (an OR of three
`String.Contains(VideoPlayer.Title,…)`, whose parts the evaluation reorders as the title changes, evaluated as the
condition of a setting or of a library node is) do. The job of the condition starts half way: where conditions are not safe on two threads, what the two threads
reorder at once breaks the application's thread, and the other checks have had their half by then. A watchdog says
`BENCH hang` when the application's thread or a reader does not come back within 60 s of the end of the rounds.
Then two waits, each with a thread of its own:

- the interpreter lock: a Python thread that holds its interpreter lock (a timed mutex here) reads a window while the
  application's thread holds the guard, and the application's thread then takes the interpreter lock, as it does to
  stop a script (`XBPython::RunWithGil()`). The read must wait for the guard with the interpreter lock let go, or the
  two threads wait for each other for good (the bench gives up after 2 s);
- the wait of the application's thread: holding the guard, it waits for a thread as `CPythonInvoker::stop()` waits
  for a script, 15 ms at a time with the guard let go meanwhile (`CFrameMoveGuardExit`, when the tree has it): the
  thread gets in during the wait, and the guard is held again after it.

| Check (`REGRESS-ITEM conc/guiinfo-…`) | The race, or what is checked |
| --- | --- |
| `windows` | an add-on's window labels while the windows change and one is deleted |
| `control` | a control's visibility read on a job's thread while it changes |
| `listitem` | the focused list item read for JSON-RPC while it changes |
| `infobool` | a condition evaluated on a job's thread while the application's thread evaluates it |
| `other` | any report with none of the bench's functions in its stacks |
| `winvalues` | every window label and list item read is one of those set, or empty (a torn read gives another) |
| `gil` | the read waited for the guard, let go of the interpreter lock meanwhile, and the application's thread took it |
| `exit` | the thread got into the interface while the application's thread waited, and the guard was held again after |
| `lives` | the bench ended by itself |

```
guiinfo.sh windows <work>/kt <new run dir> [ms]           # 3000 ms; the verdicts, and <run dir>/sort.txt
```

Results of 2.0 (its Kodi with `x86-4/kodi-9350` to `9353`, then with `kodi-9354` to `9357` too;
ThreadSanitizer's reports, 3000 ms):

| Check | Before | After |
| --- | --- | --- |
| `windows` | FAILED, 5 (a window read while it is deleted) | PASSED, 0 (1260 rounds of the add-on, 1072 of the application) |
| `control` | FAILED, 1 | PASSED, 0 (2520 rounds) |
| `listitem` | FAILED, 3 | PASSED, 0 (2520 rounds) |
| `infobool` | FAILED, 14, then a crash: two threads reordered the lists of a condition at once | PASSED, 0 (102901 rounds) |
| `other` | FAILED, 1 (a use after free in the condition) | PASSED, 0 |
| `winvalues` | FAILED (the bench crashed) | PASSED: 5040 reads, all of them values set |
| `gil` | FAILED (the bench crashed; the tree let go of no interpreter lock) | PASSED |
| `exit` | FAILED (the bench crashed; the tree has no `CFrameMoveGuardExit`) | PASSED: in after 15 ms |
| `lives` | FAILED: the crash | PASSED |

Each change taken out of the tree after (the one object built again): the guard not taken for a read (`windows`,
`control` and `listitem` fail again, 5, 1 and 3 reports; `winvalues` with a value that was never set; `gil`, the
read did not wait; `exit`, the guard not held again); the interpreter lock kept while waiting (only `gil`: the
application's thread could not take it); the guard kept by the application's thread while it waits (only `exit`:
the thread got in after 1509 ms, when the wait was over); a condition evaluated on another thread that reorders what
it keeps (only `infobool`, 1 report) or writes the value it keeps (only `infobool`, 4 reports). The race mode on the
tree after: every check of the playing item passes as before.

In the build without the sanitizer, 12 runs, before and after in turns (the least of each run's least, in ns): on
the application's thread nothing moves (the code that the change does not touch moves by 2 ns between the two
builds); on another thread, a read of the interface takes the guard, 22 ns more when no one holds it
(`Window(Home).Property()`, `Control.IsVisible()`; the focused list item, 36 ns more of 1450), and a condition is
evaluated each time rather than read from what the application's thread keeps of it, 165 ns in place of 1. A read
of the interface on another thread also waits for the guard, up to a frame of the application's thread, as
`xbmc.getCondVisibility()` always has; the measure runs with no one holding it.

## What the interface shares with other threads (`guiinfo.sh shared`)

The same bench, with what the interface shares with every thread outside the windows. The application's thread, once
a round: sets `System.FPS` (`CSystemGUIInfo::UpdateFPS()`, as `CApplication::Render()` does for each frame shown),
changes the text of an edit control (`CGUIEditControl::SetLabel2()`, as a key or the virtual keyboard does), replaces
the skin every 20 rounds (`CGUIComponent::SetSkinInfo()`, as a skin loaded again does), walks the info providers
(`System.BuildVersion` and `System.Platform.Linux`), processes the application's messages, and lets other threads into
the interface as `CApplication::FrameMove()` does. Other threads, each in a loop: one registers a provider, waits
500 µs, unregisters it and lets it go, as PVR's info thread does when it starts and stops (`CPVRGUIInfo`); one walks
the providers as an add-on's `xbmc.getInfoLabel()` does; one reads `System.FPS`, one copies the skin as a `Skin.*`
info and `xbmc.getSkinDir()` do, and one gets the edit control's text as a script does
(`xbmcgui.ControlEdit.getText()`). The skin it sets is the bench's own (one resolution's folder, with a timer and the
default image of a button), let go, started and set as `CApplicationSkinHandling::LoadSkin()` does, then its includes
and timers loaded; once a round the application's thread also starts or stops the skin's timer and processes the
timers (`Skin.TimerStart()`, `Skin.TimerStop()`, each frame's `ProcessSkin()`). Two more threads: one reads the timer
as an add-on's `xbmc.getInfoLabel()` reads `Skin.TimerIsRunning()` and `Skin.TimerElapsedSecs()`, one gets a button's
default image from the skin's includes as a script's `xbmcgui.ControlButton()` without its textures does
(`XBMCAddonUtils::getDefaultImage()`). A watchdog says `BENCH hang` as in the windows mode. Then the busy wait:
holding the guard, the application's thread waits with the busy dialog for a job (`CGUIDialogBusy::WaitOnEvent()`,
100 ms before the dialog shows) that reads a window's property first, as a script that the application's thread runs
and waits for does. Then the script wait: holding the guard, the application's thread waits for a script it runs, as
for a plugin's folder or a script's dialog (`CScriptRunner::WaitOnScriptResult()`: 20 ms, then the busy dialog); the
script reads a window's label before it ends, and asks for the interface before the wait begins.

| Check (`REGRESS-ITEM conc/guiinfo-…`) | The race, or what is checked |
| --- | --- |
| `providers` | the info providers walked by another thread and by the application's while a provider is registered, unregistered and destroyed |
| `fps` | `System.FPS` read on another thread while the application's thread sets it |
| `skin` | the skin copied on another thread while the application's thread replaces it |
| `edit` | an edit control's text got by a script while the application's thread changes it; also every text got is one of those set (a torn read gives another) |
| `timers` | the skin's timer read by an add-on's info while the application's thread starts, stops and processes it, and replaces the skin |
| `includes` | the skin's includes resolved for a script's control while the application's thread loads them again; also every image got is the skin's |
| `other` | any report with none of the bench's functions in its stacks |
| `busy` | the job got into the interface while the application's thread waited (before 50 ms), read what was set, and the guard was held again after the wait |
| `script` | the script got into the interface and ended within the 20 ms that the application's thread waits before the busy dialog, read what was set, and the guard was held again after the wait |
| `lives` | the bench ended by itself |

```
guiinfo.sh shared <work>/kt <new run dir> [ms]            # 3000 ms; the verdicts, and <run dir>/sort.txt
```

Results of 2.0 (its Kodi with `x86-4/kodi-9354` to `9357`, then with `kodi-9358` to `9362` too; ThreadSanitizer's
reports, 3000 ms):

| Check | Before | After |
| --- | --- | --- |
| `providers` | FAILED, 19 (2 of them a provider called while its owner destroyed it), then the bench ended: "pure virtual method called", a walk called the provider destroyed | PASSED, 0 (5038 changes of the list, 631133 walks of another thread, 9749 rounds of the application's) |
| `fps` | FAILED, 1 | PASSED, 0 (6847778 reads) |
| `skin` | FAILED, 4 | PASSED, 0 (6991665 copies) |
| `edit` | FAILED, 7 | PASSED, 0 (768242 texts got, every one of them set) |
| `other` | FAILED: 0 reports, but the bench did not end | PASSED, 0 |
| `busy` | FAILED: no line, the bench ended first (the mutant below shows it) | PASSED: the job got in at once, during the wait |
| `lives` | FAILED: the end above (exit 134) | PASSED |

Each change taken out of the tree after, one at a time (the objects that read it built again), fails its own check
and no other: the list changed in place, as before (only `providers`, 25 reports); `System.FPS` stored and loaded
as a plain `float` (only `fps`, 1); the skin a plain `std::shared_ptr` again (only `skin`, 5); `getText()` without
the GUI lock (only `edit`, 8 reports and 960 texts got that were never set); the busy wait keeping the guard (only
`busy`: the job got in once the 100 ms were over). In a first version, the bench let each replaced skin go: the
skin mutant and the tree before then ended in a SEGV, a copy having taken a reference to a skin that its
replacement destroyed. It now keeps every skin it sets until its threads end, so that the race is reported and the
other checks run. `guiinfo-sort.py` also reads the stacks of a report's atomic accesses (`Atomic read`, `Atomic
write`), which it skipped: such a report had only the other side's functions. Sorted again with it, the runs of the
windows mode of 2.0 give the same verdicts and counts. The race and windows modes on the tree after: every check
passes as before (11 and 9).

In the build without the sanitizer, 12 runs, before and after in turns (the least of each run's least, in ns): on
the application's thread a walk of the providers takes what it took (`System.BuildVersion`, 89.3), `GetSkinInfo()`
takes 1.7 ns more (8.1 to 9.8: the lock bit of the atomic), and the busy wait 14 ns more when its event is already set
(35 to 49: the guard and the graphics context let go and taken again); `System.FPS` moves by -2.1. The label of the
focused list item, which makes a walk too, moves by 17 ns of 1450, where the walk alone moves by nothing: the place
of the code in this build, not verified further. On another thread a walk takes a counted reference to the list: a
label 1.1 to 5.4 ns more (more for those that walk it more than once), a condition of three parts 9.4 more;
`ControlEdit::getText()` takes the GUI lock, 17 ns more when no one holds it, and waits for the application's
thread to let it in, up to a frame, as the getters of the other controls do. The code that the changes do not touch
(`TranslateString()`) moves by 2.3 ns between the two builds.

Then the script wait and the skin's timers and includes (2.0, `x86-4/kodi-9500` and `9501`), on the tree with them
(ThreadSanitizer's reports, 3000 ms): every check of `shared` passes; `timers` 0 reports (7214 reads), `includes` 0
(14419 images, every one the skin's), `script`: the script got in and ended at once. Each change taken out of that
tree, one at a time (the objects that read it built again): the wait for a script holding the guard fails only
`script` (the script's end set 20 ms into the wait, once the wait was over); the timers read without the guard fail
`timers` (3 reports), and then the bench ends in a SEGV, a timer read while the skin that held it was let go, so the
checks after it fail too; the includes resolved without the guard fail only `includes` (17 reports, 5970 images that
are not the skin's). The default image kept for each thread (`thread_local`) has no check: the bench has one
script's thread.

## Cost (2.0, build host of 32 threads shared with other work)

- `tsan-kodi.sh`, full (1704 objects, 4 jobs, 6 GB scope): 15 min 40 s; then only the objects that read a changed
  file: 1 min 44 s for 100 objects, 7 min 20 s for 491; the archives and the link, 8 s. The `kodi.bin` is 223 MB, and
  the copy of the build with its objects (`<work>/kt`) 1.6 GB.
- `cq.sh`, every scenario: 9 min (preparation, the virtual machine and the reading of the reports); `mitem` and `stop`
  alone: 6 min; `videoplaylist` alone: 2 min 30 s. The virtual machine runs in its own 6 GB scope and needs 8 GB available.
- `guiinfo.sh` (only the 81 objects that read the changed files, 5 jobs): with the sanitizer, 1 min 12 s; without
  it (`TSAN_KODI_PLAIN=1`), 1 min 27 s; `race`, 3000 ms of bench and the sorting of its reports, 11 s; `measure`,
  11 s a run. With the changes of `kodi-9354` to `9357` (475 objects read a changed file, 5 jobs): with the
  sanitizer, 4 min 52 s; `windows`, 3000 ms of bench, the two waits and the sorting, 5 s; `measure`, 25 s a run.
  With those of `kodi-9358` to `9362` (425 objects, 5 jobs): with the sanitizer, 4 min 43 s; without it, 4 min
  56 s; `shared`, 3000 ms of bench, the busy wait and the sorting, 4 s; `measure`, 28 s a run.
- The build folder's toolchain compiles through its compiler cache: a full `tsan-kodi.sh` of a tree whose objects
  are in it (1709 objects, 6 jobs) took 49 s, the archives and the link included; a change of one file (6 or 7
  objects), with the bench built again and its `shared` run, 23 s.
