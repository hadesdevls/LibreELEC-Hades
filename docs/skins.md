# For skins

LibreELEC Hades publishes what a video is, what goes out to the display and the receiver, and what the display declares, as properties of the Home window, so that any skin or add-on can show them: `$INFO[Window(Home).Property(hades.sum.vbadge)]` in a skin, or `xbmc.getInfoLabel('Window(Home).Property(hades.sum.vbadge)')` in an add-on. They are the values of the player information, worked out by the same code, and are read from what LibreELEC Hades already holds: reading them asks nothing of the graphics card or the kernel.

## Opening the player information

During video playback, press **O** to open the skin's player information. If the skin includes the full Hades pages, press **O** again to close them. With the original Kodi dialog or a partial layout, the second press opens the Hades pages and a third closes them. Audio alone stays with the skin's dialog.

To open the Hades pages directly, assign `ActivateWindow(hadesplayerinfo)` to a remote button or a keyboard shortcut. A skin can supply `DialogHadesPlayerInfo.xml`. Hades supplies the dialog when that file is absent.

With *Show the player information of Hades first* on (`videoscreen.hadesplayerinfofirst`, 3.0), **O** opens the Hades pages in such a skin, the second press the skin's own dialog, and the third closes it. `ActivateWindow(hadesplayerinfo,playback)` opens them on the Playback page.

In 3.0 a skin that provides the full set of pages, including the overview and Dolby Vision, can use `<window hadesplayerinfo="full">` in `DialogPlayerProcessInfo.xml`. Set `hadesplayerinfo="partial"` to keep the second press available, for example when a page depends on an optional add-on. Without this attribute Hades recognizes the original Estuary and standalone page layouts after resolving includes. A badge or a single property alone keeps the second press available.

### Picture profiles in player information

`hades.pic.reason` describes the current selection in the language of the interface. It includes the position in the list for a selected profile. For an automatic match it gives the conditions that mattered, such as 23.976 fps or the mastering peak range. A manual choice can apply even if the video does not meet those conditions. If no profile applies, the line distinguishes an automatic miss from a manual choice to keep each setting as it is.

Label the reason **Picture profile** even when `hades.pic.profile` (the name) is empty. Both are details of the current video. A match can leave `hades.pic.changed` empty. Use the [same sample](#reading-details-from-a-python-add-on) for all three fields. Treat the reason as display text and leave room for it to scroll.

### The sentence of the overview

While the player information is open, or while an add-on [asks for the details](#reading-details-from-a-python-add-on), these say what the first page says in its sentence. They hold codes, not text: a skin gives each code its own words.

| Property | What it holds |
| --- | --- |
| `hades.sum.state` | `ok`, `note` (something worth knowing) or `warn` (something is wrong) |
| `hades.sum.head` | The heading: what goes out, against what the video is. `dv`, `hdr10plus`, `hdr10`, `hlg` and `sdr` for a video that goes out as it was made; since 3.0.1, `hdr10_adapted` for HDR10 whose light is fitted to the display, and `sdr_as_hdr10` for SDR that goes out in HDR10; `dv_hdr10`, `dv_sdr` or `hdr10plus_hdr10` for one that goes out as something else; `hdr_as_sdr` and `hdr_lost` for HDR sent as SDR, by choice or not |
| `hades.sum.code` | What the sentence says, such as `ok`, `dv_not_native`, `hdr_to_sdr`, `frames_dropped`, `frames_gpu`, `rate_mismatch`, `audio_decoded` or `hdr10plus_not_sent` |
| `hades.sum.arg` | The reason or the number that the sentence has in it, or empty |
| `hades.sum.todo` | What to do about it, such as `tv`, `mode`, `rate`, `hdr` or `system`, or empty |
| `hades.sum.more` | How many other things are worth saying |

A code that a skin does not know can appear in a later version: show the state and a general sentence for it. The pages of LibreELEC Hades in `system/hades` have the words for every code.

### The Playback page

Since 3.0, while the player information is open:

| Property | What it holds |
| --- | --- |
| `hades.conn.code` | `plenty`, `tight`, `short`, `waiting` (the player waits for it) or `complete` (all of the file is here); empty where the source does not say. `hades.conn.state` is the same in words |
| `hades.conn.from`, `.arriving`, `.takes`, `.fastest`, `.ahead`, `.least`, `.emptyin`, `.out`, `.note` | Where the video is read from, what arrives, what the film takes on average, the most that arrived, how much is held ahead, the least that was, when it would run out, the times it did, and why nothing is known |
| `hades.conn.room` | Since 3.0.1. `yes` where the video arrives as fast as it is asked for and no faster: the connection can give more than `hades.conn.arriving` says. Empty otherwise |
| `hades.conn.arrivingbar`, `.takesbar` | What arrives and what the film takes, as two bars of the same scale: whole numbers from 0 to 100, the larger one 100. A `progress` control takes them with `<info>Window(Home).Property(...)</info>` |
| `hades.ev.lost` | The pictures lost since the video began, and the time played, in words |
| `hades.ev.lostearly` | How many of them were at the start or just after a jump or a pause, in words; empty where none was |
| `hades.ev.1.time`, `hades.ev.1.text` to `hades.ev.8.*` | The last events, the newest first |
| `hades.fix.name`, `hades.fix.value` | The setting that decides what the first line says, and its value; empty where there is none to change |
| `hades.mini.corner`, `hades.mini.gaveway` | The corner of the line over the video, and `yes` where it went away for this video |
| `hades.share.file`, `hades.share.image` | The text of this playback that was saved, and the picture of its QR code |

| Built-in function | What it does |
| --- | --- |
| `PlayerControl(HadesRemedy)` | Opens the setting of `hades.fix.name` over the video |
| `PlayerControl(HadesMiniLine)` | Asks for the corner of the line over the video |
| `PlayerControl(HadesSharePlayback)` | Saves the text of this playback and shows its QR code, opening the page first where it is closed |

The line over the video is the dialog `DialogHadesMiniInfo.xml`, which a skin can supply. Its text is the property `hades.mini.text` of that dialog. The dialog is moved to the corner that is set, and `hades.mini.right` is `yes` where the line ends at that corner instead of beginning at it.

### SDR output in the Video tab

While the player information is open, `hades.video.sdrwhite` gives the white in cd/m² and `hades.video.sdrgamma` gives the display gamma used to convert the picture to SDR. For example, the Projector preset gives `100` and `2.4`. These values describe the target of the last picture drawn by the bridge. They do not measure the screen. Both are empty when Hades has no such conversion to report, including video that was already SDR.

Since 3.0, also while the player information is open: `hades.video.bands` (the bands of an 8-bit SDR video), `hades.video.edges` (the edges of the color), `hades.video.sharpness` and `hades.video.stretch` say in the language of Kodi what the picture is given besides being drawn as it is, such as `Smoothed`, `Cleaned`, `0.40` or `More at the sides`, or why not where it was asked for (`Off: slow graphics`, `Not in native Dolby Vision`). Each one is empty for the videos that it is not for.

## Reading details from a Python add-on

For a badge or an overview, use [the playback summary](#the-playback-summary). It stays available with the dialog closed. An add-on with its own details page can request the player information that **O** shows, including `hades.video.scaling` and `hades.video.tonemap`. An empty field means there is no value to report. When the player information is closed, this request leaves the GPU sampler off.

In 3.0, start with `home = xbmcgui.Window(10000)`. Check `home.getProperty('hades.info.api') == '1'` before writing anything. Older versions can echo a property even when they have no support for it. The following controls belong to the Python window object. Read them with `getProperty`.

- For a dialog or a short check, call `home.setProperty('hades.info.request', '1')` once. Keep that object for the entire request and call `home.clearProperty('hades.info.request')` in `finally`. Releasing the object also ends its request. Other objects can keep reading.
- For a periodic reader, use a distinct key such as `hades.info.request.example.status`. Set it to `'1'` once a second while in use and clear it on close. Each name expires after three seconds without renewal. Use 1 to 64 characters from `a-z`, `0-9`, `.`, `_` and `-`. Names ignore case. Home accepts up to 16 active names. A read of the key returns `'1'` while it is active.
- If Home is cleared or replaced, get a fresh window object, check the API and request the values again. Leave the older shared property `hades.check.running` to existing clients.

Kodi checks requests up to twice a second. Let the next update arrive without holding the interface. For video, read `hades.play.id`, `hades.play.state` and `hades.info.revision` before and after the fields. Accept the details only when both reads agree, the ID and revision are nonempty, and the state is `ready`. For a fresh sample, wait for a revision different from the one you saw when you requested details. The revision covers a completed set of player details. The display, source and Dolby Vision properties update separately.

For audio or a check that needs the first pictures, compare the nonempty `hades.info.sample` before and after reading. It changes when Kodi finishes publishing details or updates the source and output fields. An empty sample means a complete reading is unavailable. For video, check the ID and state on both sides too. A sample during `starting` or `changing` records a transition. Only `ready` with a valid revision gives a settled result.

### Reading one picture in another language

A local reader can show the same picture information as Kodi in a different language. While a reader has requested details, `hades.video.picture` gives one snapshot. It covers the input, the last reported processing, the selected output and the picture rule. It has no file, profile or display names. These readings describe the player. Measuring the signal at the TV requires separate equipment.

Keep the request alive as described above. For a new picture, wait for a new revision. Read the video ID, state, sample and revision on both sides of the property. Keep the result only if the two readings match, the same video is still `ready` and the sample and revision are equal and nonempty. Clear the view on a change. A separate output update can change the sample before the next set of details. Never fill a missing field with one from a previous video.

Version 1 has five parts separated by `|`. Fields inside each part use `:`. Skip unrecognized versions and incomplete records.

| Part | Fields in order |
| --- | --- |
| Version | `1` |
| Source | Signal, DV profile, compatibility ID for profile 8, layers, width, height, frames per second x 1,000 |
| Processing | Scaling label, method, tone mapping label, curve |
| Output | Signal, DV transport, refresh rate in Hz x 1,000 |
| Picture profile | `-`, or `manual` or `auto` followed by profile number and total count. A matched automatic rule also includes format, width, height, scan, frame rate x 1,000, exclusive lower and inclusive upper mastering peaks in cd/m² and a flag for a display condition. |

- Signals are `sdr`, `hlg`, `hdr10plus`, `dv`, `hdr10` (source), `pq` or `hdrgamma` (output), or `-` if unknown. Zero means no reading for a size, rate or DV profile. Transport is 1 for TV-led DV, 2 for low latency or 0 when neither is confirmed.
- Layers are `BL`, `FEL`, `FELGAP`, `MEL`, `MELSKIP` or `-`. A gap means the FEL residual was omitted for that picture. A skipped MEL needs no residual.
- The label numbers refer to Hades' Estuary strings 64566 to 64580. Method 1 through 7 follows `dvbridge_upscale_method`. Curve 1 through 5 is libplacebo spline, BT.2390, BT.2390 (libplacebo), SMPTE ST 2094-10 or, since 3.0, the spline with the shadows kept. Zero indicates that there is no specific method or curve to name.
- Profile numbers start at one. Zero means no profile was chosen. Automatic conditions describe the rule that selected this profile. Formats are `any` (any HDR), `dv`, `dv5`, `dv7`, `dv8`, `hdr10`, `hdr10plus` and `hlg`. Scan 1 is progressive and 2 is interlaced. Zero omits a condition or bound. The display flag is 1 when the rule requires a particular display.

For example, `1|sdr:0:0:-:1920:1080:23976|64568:3:64574:0|sdr:0:47952|-` describes 1920x1080 SDR at 23.976 fps upscaled with FSRCNNX x2 (16-0-4-1), with no Hades tone curve, sent as SDR at 47.952 Hz. The source dimensions alone do not specify the scan.

## Controlling the video analyzer

The analyzer is a window of Hades, the same in every skin: a skin does not have to draw it, only to offer it. Since 3.0 a skin or a remote can also open one view directly. Play a video full screen. Its setting comes on. Where somebody turned it off (*Settings > Player > Videos*, Expert), `HadesScopes` and the button of the player information ask whether to turn it on, and open it; the others do nothing.

| Action | Result |
| --- | --- |
| `PlayerControl(HadesScopes)` or **Shift+V** | Open as it was last, or close |
| `PlayerControl(HadesScopesOpen)` | Open as it was last, or keep the current view if already open |
| `PlayerControl(HadesScopesLight)` | Show where the light goes |
| `PlayerControl(HadesScopesLuma)` | Show the waveform of the light |
| `PlayerControl(HadesScopesRGB)` | Show the waveform with red, green and blue together |
| `PlayerControl(HadesScopesParade)` | Show the waveform of the light, red, green and blue, side by side |
| `PlayerControl(HadesScopesColours)` | Show the colors on the CIE 1931 chart |
| `PlayerControl(HadesScopesFilm)` | Show the light of the whole film, as far as it was seen |
| `PlayerControl(HadesScopesAll)` | Show all of it at once |
| `PlayerControl(HadesScopesClose)` | Close the analyzer if open |

While it is open, Left and Right change the view, Up and Down the size, OK marks the limits on the picture and Back closes it. Small in a corner, it leaves Left, Right and OK to the video, and Down moves it to the next corner. The other keys keep their use. Disc menus and modal dialogs keep their normal controls.

Use `Window.IsActive(hadesscopes)` for the dialog. While it is open, `Window(hadesscopes).Property(hades.scopes.view)` is `light`, `wave`, `colours`, `film` or `all`, `hades.scopes.size` is `small`, `normal` or `large`, and `hades.scopes.mode` says what the waveform shows: `luma`, `rgb` or `apart`. To offer the control, check `System.GetBool(videoplayer.hadesscopes)`, `Player.HasVideo` and `Window.IsActive(fullscreenvideo)`.

Read `Window(hadesscopes).Property(hades.scopes.measurement)` before showing any of its figures elsewhere. The dialog clears its properties when it closes.

| Value | Meaning |
| --- | --- |
| `waiting` | The first plot for this view has yet to arrive. The previous plot can still be visible with its own title. |
| `measured` | The displayed plot matches the requested view. |
| `late` | The last plot is still visible while late frames hold off measurements. |
| `separate-plane` | The video is on a separate plane that the analyzer cannot read. |
| `no-compute` | The graphics driver could not start the measurement. |
| `stopped` | The analyzer stopped measuring to protect playback. |

## Subtitles above your controls

Since 3.0 Hades draws the subtitles above the controls of the player while they are over the video, if the skin says where they begin. Define the variable `HadesSubtitlesAbove` with the highest line of your controls, on a screen 1080 high, for as long as they are shown:

```xml
<variable name="HadesSubtitlesAbove">
	<value condition="Window.IsVisible(playerprocessinfo)">-</value>
	<value condition="Window.IsVisible(videoosd)">828</value>
</variable>
```

Only the lines that the controls would cover go up, and they come back by themselves. A sign or a line higher on the screen stays where it is. Anything that is not a whole number between 361 and 1079 means that nothing is in the way, and a skin without the variable changes nothing. If the controls go inside the picture of a scope film (`hades.osd.inset`), give the line without that: Hades adds it.

## The playback summary

Since 2.0 these are published with the player information closed too: once the playback has settled (1.5 seconds after what they say last changed, or 8 seconds after the video began or changed, whichever comes first) and again after each change, never at every frame. With no video, they are all empty.

| Property | What it holds |
| --- | --- |
| `hades.play.state` | Whose the values are: `ready` (the summary of this video, settled), `starting` (a video began, and the values are empty until its summary is published), `changing` (what the summary says changed, and the values still say it until it settles again), or empty with no video |
| `hades.play.id` | A number that changes with each video, the next one of a playlist too |
| `hades.sum.vbadge` | The badge of the picture: `Dolby Vision, FEL`, `Dolby Vision, MEL`, `Dolby Vision, P7`, `Dolby Vision, P5`, `Dolby Vision, P8.1` and the other profiles so, `Dolby Vision`, `HDR10+`, `HDR10`, `HLG` or `SDR` |
| `hades.video.size` | The size of the video, such as `3840x2160` |
| `hades.video.hdr10plus` | `yes` where its frames carry HDR10+ metadata |
| `hades.out.mode` | The mode of the output, such as `3840x2160 @ 23.976 Hz`; with VRR following a video at its own rate, the rate of its flips as measured; in frame packing, the raster that the display gets |
| `hades.out.signal` | The signal reported for the display. Values are `dv` (native Dolby Vision), `pq`, `hdr10plus`, `hlg`, `hdrgamma` or `sdr`. If HDR metadata are present but unreadable, the value is empty unless native Dolby Vision identifies the signal. |
| `hades.out.sdrashdr10` | Since 3.0. An SDR video that goes out in HDR10: `exact` (as mastered), `highlights` or `midtones`; empty for any other |
| `hades.out.depth` and `hades.out.depthkind` | The bit depth of the output, and how it is known: `reported` by the driver, `fixed` at 8, `upto` a limit, or left to the `driver` |
| `hades.out.linkformat` | The format on the link: `RGB`, `YCbCr 4:4:4`, `YCbCr 4:2:2` or `YCbCr 4:2:0` |
| `hades.out.colour`, `hades.out.said` and `hades.out.differs` | Since 3.0. The colors and the range that the driver says it sends; all that it says, in the words of `kodi.log`; and, where that is not what was asked for and stays so, a sentence with both, ready to show. Empty where the driver does not say |
| `hades.out.vrr` | VRR: `follows` (a video at its own rate), `repeats` (each picture shown more than once, below the display's VRR minimum), `dv` (native Dolby Vision, which changes the mode), `on`, `nomode`, `setting`, `held`, `offered`, `none` or `unknown` |
| `hades.out.stereo` and `hades.out.stereo3d` | How a 3D output goes: `fp` (frame packing), `tab`, `sbs` or `other`, empty for 2D; and what a 3D video goes out as there |
| `hades.video.eye` and `hades.out.eye` | Since 3.0.1. What each eye has of a 3D video, such as `3840x2160`, and what each eye gets of a 3D output, such as `1920x2160`; the second is empty in 2D |
| `hades.out.adapt` and `hades.out.adaptpeaks` | HDR10 and HDR10+ adapted to the display: `always`, `brighter`, `notbrighter` or `no`, empty where nothing is to be said; and the peaks, such as `4000 > 800` |
| `hades.sum.abadge` | The badge of the sound, such as `TrueHD Atmos 7.1.2`, `DTS-HD MA 5.1` or `DD+ 5.1, no Atmos` (Atmos decoded here, without its objects) |
| `hades.audio.path` | `bitstream` (passed through), `pcm` (decoded) or `none` |
| `hades.audio.format` | The format passed through |
| `hades.av.state` and `hades.av.offset` | Since 3.0.1. Whether the picture leaves together with its sound: `together`, `late` or `early` (the picture, against the sound), and how far from it in ms. What the display or the receiver delays is not in it. Empty until it is measured |
| `hades.audio.channels`, `hades.audio.rate` and `hades.audio.bits` | What goes out: the channels, the sample rate, and the bits of PCM (`float` for floating point) |
| `hades.audio.why` | Why the sound is decoded: `syncdisplay` (Kodi's *Sync playback to display* keeps it from passing through), `passthroughoff` (passthrough is off) or `codecoff` (passthrough is off for this format) |
| `hades.audio.objects`, `hades.audio.spk` and `hades.audio.spkobj` | The plan of the speakers of the player information: what it says of the objects of the sound, and the speakers that it marks |

`hades.src.*`, `hades.dv.*`, `hades.out.hdrtype` (`dolbyvision`, `hdr10plus`, `hdr10`, `hlg` or `sdr`, from what the driver holds) and `hades.out.eotf` are published as before 2.0.

## What a skin can ask of the lists

Since 3.0. A skin that asks for none of this, as Estuary, works as it does in Kodi.

**The view that a content opens with.** While nobody has chosen a view for a folder, Kodi opens the first one that the skin names. A `<viewtype>` can say which content it is for, as a condition: `<viewtype label="31102" default="Container.Content(movies) | Container.Content(albums)">icon</viewtype>`. The first view of the window whose condition is met opens. A view that somebody has chosen always stays.

**The first item instead of "..".** With `<views skipparent="true">50,500</views>` in the XML of a window, a folder that is opened for the first time has the first item after ".." selected. The selection of a folder that one comes back to is kept, and the first unwatched episode still comes first where that is set.

**No ".." among the covers.** `<views hideparent="movies,tvshows">50,500</views>` leaves ".." out of the lists with that content, where it would be a card without a cover among the others. *Back* goes up as always, a list with nothing else keeps it, and the setting *Show parent folder items* still rules in the rest.

**The language of a track by its name.** `System.LanguageName(ListItem.AudioLanguage)` is what the language of the interface calls the language of a code: "Inglés" and not "eng". It takes a code, a tag or another label. `VideoPlayer.AudioLanguageEx` and `VideoPlayer.SubtitlesLanguageEx` say the same of what plays. The labels without it keep the code, for the conditions of a skin.

**A row with one line or with several.** In the selection dialog (`DialogSelect.xml`), each row of the list with details has the property `hades.oneline`: true where the text under its name fits in one line, so that a skin can center the two. To measure it with your own letter, give the dialog a label with the id 9 that nobody sees, with the font and the width of that line. Without it, Kodi goes by the number of letters.

**A row that does not fit whole.** With `<fadepartial>true</fadepartial>` in a control of the type `grouplist`, a row of which only a part fits fades while the list moves, and is gone before the edge of the list reaches its text. The row that has the focus is always seen, and so is one that is taller than the list.

## The picture on another display

Since 3.0. The built-in function `Action(switchdisplay)` moves the picture to the next display of the same graphics card. `System.CanSwitchDisplay` is true while there is one, and `System.SwitchDisplayLabel` is the text for its button, such as "Show on LG TV", empty while there is none. The power menu of Estuary has it so.

Since 3.0.1. The built-in function `Action(resendsignal)` sends the signal to the display again, for one that shows no picture, or a wrong one, after a change of mode: the output goes off for half a second and on again, and a video that plays waits and goes on. It works with any graphics card.

## Restarting into another system

`System.CanRebootToWindows` is true where the next start of the PC can be Windows, for this once, and the built-in function `RebootToWindows` does it. Since 3.0 there is the same for another system, such as SteamOS or another Linux: `System.CanRebootToOtherSystem` says whether there is one, `System.RebootToOtherSystemLabel` is the text for its button, with the name of the system, or "Restart into another system" where there are several, and `RebootToOtherSystem` does it, after a list where there are several. A system that nobody has allowed yet is asked about at the PC first.

The rows of add-ons on Home and the search in several of them are parts of the Hades look and work only in it ([below](#folders-of-add-ons-on-home-and-the-search-in-several-add-ons)). Home of any other skin can list a folder of an add-on as in Kodi.

## The commentary of a disc

Since 3.0. Where a Blu-ray has a picture-in-picture commentary and its setting is on, `Player.Process(disccommentary)` is which one is on: "Off", "On", or "1 of 2" where there are several. It is empty anywhere else, so it also says when to show the button. The action `disccommentary` turns the next one on, and after the last one none. `Player.Process(disccommentarystate)` is what is seen and heard of it now, such as "Window and sound".

## System information in two columns

Since 3.0. `SettingsSystemInfo.xml` has the lines of each page in the labels 2 to 13, with the name and the value in one text. If the skin also has the label 202, the names go to 2 to 13 and their values to 202 to 213, so that each has a column of its own. For the disks the name is the folder where each one is mounted, and the value is what is used of its size.

## The windows of Hades in a skin

The windows that Hades supplies to every skin, such as the player information, use five fonts by name. A skin that defines them in its `Font.xml` chooses their letter. In any other they are made, since 3.0, from the letter of its `font13`, at the size that the windows are drawn for.

| Font | Size in Estuary | Where |
| --- | --- | --- |
| `HadesPanel` | 23 | Names and notes |
| `HadesPanelValue` | 25 | Values |
| `HadesPanelHead` | 23, bold | The heading of each group |
| `HadesPanelSmall` | 18, bold | The speakers on their plan, and marks |
| `HadesHeading` | 33, bold | The main line of a card |

Their rounded shapes are the pictures in `special://xbmc/system/hades/shapes`. A skin can use them too, with the border that is in the name of each one: `r37.png` with `border="37"`.

## Folders of add-ons on Home, and the search in several add-ons

Since 3.0. Kodi fills these only in the Hades look (`skin.hades`), and not while a profile has its videos, its files or its add-ons locked. They are listed here for whoever changes that look. What an add-on says of itself reaches them as plain text.

**On the first page of Home,** the folder of an add-on that is shown now is in properties of the Home window. The group or button that names it has the id 28112, and the list of a row 28113.

| Property | Value |
| --- | --- |
| `Hades.Home.Count` | How many folders the profile has on that page; empty with none |
| `Hades.Home.Search` | `1` where the profile has a folder in the search |
| `Hades.Home.Index` | The position of the folder that is shown, from 1; empty with none |
| `Hades.Home.Type` | `row` or `shortcut` |
| `Hades.Home.Label`, `Hades.Home.Icon` | Its name and its picture |
| `Hades.Home.State` | Of a row: `loading`, `slow` (after 8 seconds), `ready`, `empty` or `failed` |
| `Hades.Home.Message` | What to tell the user about that state, in the language of Kodi; empty where there is nothing to say |

`Skin.HadesHome(...)` works them: `next` and `previous` change the folder, `open` opens it, `retry` asks the add-on again, `back` and `clear` leave the folders (`back` moves the focus too), `search` asks for the words and searches, and `edit` and `add` open the page where the rows are chosen, the second one at the choice of an add-on.

**In the sections of Home,** since 3.0.1, each section S has rows of add-ons, from 1 to 12. S is `movies`, `tvshows`, `videos`, or `own1` to `own3`, which are the entries that an add-on has in the main menu. Kodi finds the controls of row N by their ids: 30000 + 1000 for each section, in that order from 1, + 10 × N, and then 1 for the list of posters, 2 for the list of wide pictures, 3 for the one of tiles, and 4 for the button. The row 2 of TV shows has 32021 to 32024. It fills the list that the row uses.

| Property of the Home window | Value |
| --- | --- |
| `Hades.Home.S.Count` | How many rows the section has; empty with none |
| `Hades.Home.S.Slots` | For how many rows the file needs a place. Read it in the condition of an `<include>`: Home is loaded again when it grows |
| `Hades.Home.S.Label`, `.Icon`, `.Path` | Of an entry of its own: the name and the picture of the add-on, and its first folder |
| `Hades.Home.S.N.Label`, `.AddOn`, `.Icon` | The name of the row, and the name and the picture of its add-on |
| `Hades.Home.S.N.Look` | `poster`, `landscape` or `tiles`: which list it uses |
| `Hades.Home.S.N.State` | `waiting`, `loading`, `slow`, `ready`, `failed`, `again` (the user pressed the button), `calls` (the add-on wants the user), `empty`, or `hidden` (empty, and the section has other rows) |
| `Hades.Home.S.N.Message`, `.Action` | What to tell the user about that state, and the text of the button; empty where there is nothing |

**The page where the rows are chosen** is a window of its own, `HadesRows.xml`, with a list, 28300, and two buttons, 28301 and 28302. `Hades.Rows.Page` is `rows`, `addons` or `folders`; `Hades.Rows.Title` and `.Text` are what to say at the side, `.Button` and `.Other` the texts of the buttons, and `.Waits` is not empty while the add-on is asked. An entry of the list has the property `Kind` (`row`, `addon`, `folder`, `titles`, `tiles` or `search`) and, where they apply, `Mark` (`on` or `off`), `Open` (`yes` or `no`), `Depth` (0 to 3), `State` (`waits` or `away`), `Section`, `Place` and `Moving`.

**The search** is a window of its own, `HadesSearch.xml`. A button with the id 28200 has the words. Each add-on N, from 1 to 12, has a list with the id 28200 + N and a button with the id 28220 + N. The window fills the lists, two at a time, as the user gets near them.

| Property | Value |
| --- | --- |
| `Hades.Search.Text`, `Hades.Search.Count` | The words, and how many rows there are |
| `Hades.Search.N.Label`, `Hades.Search.N.Icon` | The name and the picture of row N |
| `Hades.Search.N.State` | `waiting`, `loading`, `slow`, `ready`, `empty`, `failed`, `open` (the search opens in the add-on, as the first time) or `gone` (the add-on was removed or turned off) |
| `Hades.Search.N.Message` | What to tell the user about that state |
| `Hades.Search.N.Action` | The text of the button of the row; empty where it has nothing to do |

## The badges of a video that starts

*Show badges when a video starts* (off by default) shows the formats that go out over the video for six seconds. A skin can draw them itself with a window `DialogHadesBadges.xml`; without it, they are drawn by the window in `system/hades/overlays`, in every skin. Kodi opens and closes the window. It takes no action, so its controls get no focus.

| Property of the window | What it holds |
| --- | --- |
| `hades.badges.picture` | `Dolby Vision`, `HDR10+`, `HDR10`, `HLG` or `SDR` (only for a video that is not SDR), or empty |
| `hades.badges.picturedetail` | `FEL` or `MEL`, while that layer is in the picture, or empty |
| `hades.badges.sound` | `Dolby Atmos`, `Dolby TrueHD`, `Dolby Digital+`, `Dolby Digital`, `DTS:X`, `DTS-HD MA`, `DTS-HD`, `DTS` or `MLP`, passed through; `PCM`, decoded; or empty |
| `hades.badges.sounddetail` | What carries the objects, such as `TrueHD`, or the channels of PCM, such as `7.1`, or empty |

## Two picture profiles compared

While *Compare two picture profiles* is on, Kodi opens the window `DialogHadesCompare.xml` of the skin, or, without it, the one in `system/hades/overlays`. It takes no action and its controls get no focus.

| Property of the window | What it holds |
| --- | --- |
| `hades.compare.a` and `hades.compare.b` | The names of the two profiles |
| `hades.compare.on` | `a` or `b`: the one that the video has now |

## What the display declares

Published when Kodi starts, after each hot-plug event and each new output, and when the display is another one; every key is set, empty where it does not apply, and all are empty where no EDID could be read.

| Property | What it holds |
| --- | --- |
| `hades.tv.hdr` | The HDR formats that it declares, such as `HDR10, HLG, HDR10+`, or `none` |
| `hades.tv.dv` and `hades.tv.dvversion` | Its Dolby Vision: `stdll` (Standard and Low-Latency), `std`, `ll`, `old` (only the HDMI 1.4b signaling), `unread` (a block that is not taken) or `none`; and the version of its block |
| `hades.tv.hdrpeak` | Since 3.0.1. The peak that its HDR block declares, in nits, or empty |
| `hades.tv.dvpeak` and `hades.tv.dvblack` | Since 3.0.1. The peak and the black that its Dolby Vision block declares, in nits, or empty |
| `hades.tv.vrrmin` and `hades.tv.vrrmax` | Its VRR range in Hz, or `none` |
| `hades.tv.frl`, `hades.tv.frllanes`, `hades.tv.frlgbps` and `hades.tv.tmdsmhz` | Its fastest link: `frl` with its lanes and Gbps, `tmds` with its MHz, or `none` |
| `hades.tv.features` | `ALLM`, `QMS` and `FreeSync` where it declares them, or `none` |
| `hades.tv.path` and `hades.tv.address` | `direct`, or `through` a sound bar, an AV receiver or a switch, by its HDMI address |
| `hades.tv.audio` | The sound formats that it declares, or `none` |
| `hades.tv.converter` and `hades.tv.converterdv` | The DisplayPort to HDMI converter behind the output, and what *Automatic* does with it for Dolby Vision; empty without a converter |

An unrecognized Dolby Vision interface sets `hades.tv.dv` to `unread`. If Hades could read the block version, `hades.tv.dvversion` still gives it. During playback, `hades.dv.display` stays empty because there is no known mode to name. When the interface prevents native output, `hades.dv.reason` is `unread`. A different reason, such as the viewer's choice, takes precedence.

The player information of LibreELEC Hades for other skins is made from these (`system/hades/`); its files show how a skin can draw them.
