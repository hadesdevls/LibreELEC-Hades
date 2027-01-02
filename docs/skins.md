# For skins

LibreELEC Hades publishes what a video is, what goes out to the display and the receiver, and what the display declares, as properties of the Home window, so that any skin or add-on can show them: `$INFO[Window(Home).Property(hades.sum.vbadge)]` in a skin, or `xbmc.getInfoLabel('Window(Home).Property(hades.sum.vbadge)')` in an add-on. They are the values of the player information, worked out by the same code, and are read from what LibreELEC Hades already holds: reading them asks nothing of the graphics card or the kernel, except for the shape of the film (`hades.video.area`): its pictures are measured twice a second while the player information is open or an add-on asks.

## Opening the player information

During video playback, press **O** to open the skin's player information. If the skin includes the full Hades pages, press **O** again to close them. With the original Kodi dialog or a partial layout, the second press opens the Hades pages and a third closes them. Audio alone stays with the skin's dialog.

To open the Hades pages directly, assign `ActivateWindow(hadesplayerinfo)` to a remote button or a keyboard shortcut. A skin can supply `DialogHadesPlayerInfo.xml`. Hades supplies the dialog when that file is absent.

With *Show Hades player information first* on (`videoscreen.hadesplayerinfofirst`, 3.0), **O** opens the Hades pages in such a skin, the second press the skin's own dialog, and the third closes it. `ActivateWindow(hadesplayerinfo,playback)` opens them on the Playback page.

In 3.0 a skin that provides the full set of pages, including the overview and Dolby Vision, can use `<window hadesplayerinfo="full">` in `DialogPlayerProcessInfo.xml`. Set `hadesplayerinfo="partial"` to keep the second press available, for example when a page depends on an optional add-on. Without this attribute Hades recognizes the original Estuary and standalone page layouts after resolving includes. A badge or a single property alone keeps the second press available.

### Picture profiles in player information

`hades.pic.reason` describes the current selection in the language of the interface. It includes the position in the list for a selected profile. For an automatic match it gives the conditions that mattered, such as 23.976 fps or the mastering peak range. A manual choice can apply even if the video does not meet those conditions. If no profile applies, the line distinguishes an automatic miss from a manual choice to keep each setting as it is.

Label the reason **Picture profile** even when `hades.pic.profile` (the name) is empty. Both are details of the current video. A match can leave `hades.pic.changed` empty. Use the [same sample](#reading-details-from-a-python-add-on) for all three fields. Treat the reason as display text and leave room for it to scroll.

### The sentence of the overview

While the player information is open, or while an add-on [asks for the details](#reading-details-from-a-python-add-on), these say what the first page says in its sentence. They hold codes, not text: a skin gives each code its own words.

| Property | What it holds |
| --- | --- |
| `hades.sum.state` | `ok`, `note` (something worth knowing) or `warn` (something is wrong) |
| `hades.sum.head` | The heading: what goes out, against what the video is. `dv`, `hdr10plus`, `hdr10`, `hlg` and `sdr` for a video that goes out as it was made; since 3.0.1, `hdr10_adapted` for HDR10 whose light is fitted to the display, and `sdr_as_hdr10` for SDR that goes out in HDR10; since 3.1, `sdr_as_dv` for SDR that goes out in Dolby Vision; `dv_hdr10`, `dv_sdr` or `hdr10plus_hdr10` for one that goes out as something else; `hdr_as_sdr` and `hdr_lost` for HDR sent as SDR, by choice or not |
| `hades.sum.code` | What the sentence says, such as `ok`, `dv_not_native`, `hdr_to_sdr`, `frames_dropped`, `frames_gpu`, `rate_mismatch`, `audio_decoded` or `hdr10plus_not_sent` |
| `hades.sum.arg` | The reason or the number that the sentence has in it, or empty |
| `hades.sum.todo` | What to do about it, such as `tv`, `mode`, `rate`, `hdr` or `system`, or empty |
| `hades.sum.more` | How many other things are worth saying |

A code that a skin does not know can appear in a later version: show the state and a general sentence for it. The pages of LibreELEC Hades in `system/hades` have the words for every code.

### What is done with the video, and why

Since 3.1, for as long as a video plays, with the player information open or not. Every sentence is in the language of the interface, ready to be shown as it is. They change only when what is done changes, and never more than twice a second.

| Property | What it holds |
| --- | --- |
| `hades.now.state` | `full` (it goes out as it was made), `other` (it goes out in another way) or `less` (its fidelity was lowered); empty while it is not known, such as the first seconds of a video |
| `hades.now.what` | What is done: "Dolby Vision with its enhancement layer (FEL), at full quality", "Dolby Vision rebuilt, sent as HDR10" |
| `hades.now.why` | Why, in one sentence or two; empty where there is nothing to explain, or it is not known. Leave room for it to scroll |
| `hades.now.code` | The reason as a code: one of those of `hades.dv.reason`, or `step` (the graphics card does not keep up with the faithful drawing), `guistep` (only while something is over the video), `felgap` (the enhancement layer is missing), `upscaler` (the upscaler was turned off), `mapped` (HDR10 fitted to the display) and others. A later version can have more |
| `hades.now.since` | The time of the video at which it began; empty where the video began so |
| `hades.now.was` | What was done before that, in the words of `hades.now.what`; empty where the video began so |

`state` speaks of what LibreELEC Hades does by itself. What the viewer changed in the picture is in `hades.pic.changed`.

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
| `hades.ev.1.time`, `hades.ev.1.text` to `hades.ev.8.*` | The last events, the newest first. Since 3.1, `hades.ev.1.why` to `hades.ev.8.why` say why each one happened, empty where it is not known, and `hades.ev.1.kind` to `hades.ev.8.kind` are `shape` where the film itself changed the shape of its picture, which is no fault: give it another color. Those have the lines that the faults leave |
| `hades.video.area`, `hades.video.areafrom` | Since 3.1 for every video: the film without the black bars that are in its pictures ("3840x1608 (2.39:1)"), and who says it: `film` (its metadata), `measured` (its pictures) or `wait`, where it is not known yet and `hades.video.area` is empty. Empty where nothing can say it |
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

<a id="controlling-the-video-analyzer"></a>

## Controlling the video analyser

The analyser is a window of Hades, the same in every skin: a skin does not have to draw it, only to offer it. Since 3.0 a skin or a remote can also open one view directly. Play a video full screen. Its setting comes on. Where somebody turned it off (*Settings > Player > Videos*, Expert), `HadesScopes` and the button of the player information ask whether to turn it on, and open it; the others do nothing.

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
| `PlayerControl(HadesScopesSound)` | Show the sound: each speaker, the voices and the loudness (since 3.1) |
| `PlayerControl(HadesScopesClose)` | Close the analyser if open |

While it is open, Left and Right change the view, Up and Down the size, OK marks the limits on the picture (in the view of the sound, it makes the voices louder) and Back closes it. Small in a corner, it leaves Left, Right and OK to the video, and Down moves it to the next corner. The other keys keep their use. Disc menus and modal dialogs keep their normal controls.

Use `Window.IsActive(hadesscopes)` for the dialog. While it is open, `Window(hadesscopes).Property(hades.scopes.view)` is `light`, `wave`, `colours`, `film`, `all` or `sound`, `hades.scopes.size` is `small`, `normal` or `large`, and `hades.scopes.mode` says what the waveform shows: `luma`, `rgb` or `apart`. To offer the control, check `System.GetBool(videoplayer.hadesscopes)`, `Player.HasVideo` and `Window.IsActive(fullscreenvideo)`.

Read `Window(hadesscopes).Property(hades.scopes.measurement)` before showing any of its figures elsewhere. The dialog clears its properties when it closes. The view of the sound has figures of its own, `hades.scopes.sound.*`, and `hades.scopes.say` is its sentence: what `measurement` says is of the picture.

| Value | Meaning |
| --- | --- |
| `waiting` | The first plot for this view has yet to arrive. The previous plot can still be visible with its own title. |
| `measured` | The displayed plot matches the requested view. |
| `late` | The last plot is still visible while late frames hold off measurements. |
| `separate-plane` | The video is on a separate plane that the analyser cannot read. |
| `no-compute` | The graphics driver could not start the measurement. |
| `stopped` | The analyser stopped measuring to protect playback. |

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
| `hades.out.adapt` and `hades.out.adaptpeaks` | Adapt HDR10 and HDR10+ to my display: `always`, `brighter`, `notbrighter` or `no`, empty where nothing is to be said; and the peaks, such as `4000 > 800` |
| `hades.sum.abadge` | The badge of the sound, such as `TrueHD Atmos 7.1.2`, `DTS-HD MA 5.1`, `DD+ 5.1, no Atmos` or `DTS-HD MA 7.1, no DTS:X` (objects decoded here, without them). Since 3.1 its words are in the language of the interface; `hades.sum.abadge.en` has them in English, for the conditions of a skin |
| `hades.audio.path` | `bitstream` (passed through), `pcm` (decoded) or `none` |
| `hades.audio.format` | The format passed through |
| `hades.av.state` and `hades.av.offset` | Since 3.0.1. Whether the picture leaves together with its sound: `together`, `late` or `early` (the picture, against the sound), and how far from it in ms. What the display or the receiver delays is not in it. Empty until it is measured |
| `hades.audio.channels`, `hades.audio.rate` and `hades.audio.bits` | What goes out: the channels, the sample rate, and the bits of PCM (`float` for floating point) |
| `hades.audio.why` | Why the sound is decoded: `syncdisplay` (Kodi's *Sync playback to display* keeps it from passing through), `passthroughoff` (passthrough is off), `codecoff` (passthrough is off for this format) or, since 3.1, `notdeclared` (the display or receiver declares other formats that are passed through, and not this one) |
| `hades.audio.objects`, `hades.audio.spk` and `hades.audio.spkobj` | The plan of the speakers of the player information: what it says of the objects of the sound, and the speakers that it marks |
| `hades.room` | Since 3.1. Whether [the room of the speakers](#the-room-of-the-speakers) can be drawn: `room` while it is, `plan` where the graphics card cannot draw it, and empty until one of the two is known |

`hades.src.*`, `hades.dv.*`, `hades.out.hdrtype` (`dolbyvision`, `hdr10plus`, `hdr10`, `hlg` or `sdr`, from what the driver holds) and `hades.out.eotf` are published as before 2.0.

## The room of the speakers

Since 3.1. `<control type="hadesroom">` draws the speakers of what plays as they stand in a room, each one lit by the sound that it has at that moment. It needs nothing but its place:

```xml
<control type="hadesroom">
	<left>0</left>
	<top>0</top>
	<width>548</width>
	<height>442</height>
	<font>HadesPanelSmall</font>
	<textcolor>FFF7F6F2</textcolor>
	<visible>!String.IsEqual(Window(Home).Property(hades.room),plan)</visible>
</control>
```

The font and the color are those of the short name over each speaker. It takes no focus. It turns a little when it appears and then stays, and while it can be seen it is drawn up to thirty times a second, or less often if the film needs the graphics card. Hidden, it costs nothing. Its background is clear, so put it over a dark one.

A graphics card that cannot draw it sets `Window(Home).Property(hades.room)` to `plan`. Offer something else there, as the `Audio` page of the player information in Estuary does with its speakers seen from above.

## What a skin can ask of the lists

Since 3.0. A skin that asks for none of this, as Estuary, works as it does in Kodi.

**The view that a content opens with.** While nobody has chosen a view for a folder, Kodi opens the first one that the skin names. A `<viewtype>` can say which content it is for, as a condition: `<viewtype label="31102" default="Container.Content(movies) | Container.Content(albums)">icon</viewtype>`. The first view of the window whose condition is met opens. A view that somebody has chosen always stays.

**The first item instead of "..".** With `<views skipparent="true">50,500</views>` in the XML of a window, a folder that is opened for the first time has the first item after ".." selected. The selection of a folder that one comes back to is kept, and the first unwatched episode still comes first where that is set.

**No ".." among the covers.** `<views hideparent="movies,tvshows">50,500</views>` leaves ".." out of the lists with that content, where it would be a card without a cover among the others. *Back* goes up as always, a list with nothing else keeps it, and the setting *Show parent folder items* still rules in the rest.

**A list that is longer than its row.** Since 3.1, a list can say with its property `node.row` that only its first items are for a row, as `videodb://continuewatching/` does with what was left long ago. A row of a skin shows that many, and with `browse="auto"` a last one that opens the whole list. With `sortby` it is not taken into account.

**The letters of a list, with its scroll bar.** Since 3.1. With `<letters>Container.SortMethod(1)</letters>` in a control of the type `scrollbar`, a condition, the arrows on the bar go from each letter of the list to the next while the condition is true, and `Control.GetLabel(id)` of the bar is the letter of now. Past the last letter, and while it is false, it goes by pages. A control of the type `hadesletters` draws them:

```xml
<control type="hadesletters" id="601">
	<right>50</right>
	<width>44</width>
	<height>760</height>
	<orientation>vertical</orientation>
	<pagecontrol>60</pagecontrol>
	<texturesliderbackground border="28" colordiffuse="F215171C">hades/r28.png</texturesliderbackground>
	<texturesliderbarfocus>hades/round.png</texturesliderbarfocus>
	<font>font12</font>
	<textcolor>grey</textcolor>
	<focusedcolor>black</focusedcolor>
	<visible>Control.HasFocus(60)</visible>
</control>
```

`<pagecontrol>` is the id of the bar, which has to be the one of the list. The background is as long as the letters take, and the other picture goes behind the current letter, as a square. Where they do not all fit, the ones around it are drawn. A click, a finger or the wheel of a mouse go to a letter; give the control an id of its own for that. The arrows are always those of the bar.

**The language of a track by its name.** `System.LanguageName(ListItem.AudioLanguage)` is what the language of the interface calls the language of a code: "Inglés" and not "eng". It takes a code, a tag or another label. `VideoPlayer.AudioLanguageEx` and `VideoPlayer.SubtitleLanguageEx` say the same of what plays. The labels without it keep the code, for the conditions of a skin.

**A row with one line or with several.** In the selection dialog (`DialogSelect.xml`), each row of the list with details has the property `hades.oneline`: true where the text under its name fits in one line, so that a skin can center the two. To measure it with your own letter, give the dialog a label with the id 9 that nobody sees, with the font and the width of that line. Without it, Kodi goes by the number of letters.

**A row that does not fit whole.** With `<fadepartial>true</fadepartial>` in a control of the type `grouplist`, a row of which only a part fits fades while the list moves, and is gone before the edge of the list reaches its text. The row that has the focus is always seen, and so is one that is taller than the list. With `<wholeonly>true</wholeonly>` (since 3.1) nothing is seen of a control until all of it fits, for a row of badges, whose frames show any cut.

## The picture on another display

Since 3.0. The built-in function `Action(switchdisplay)` moves the picture to the next display of the same graphics card. `System.CanSwitchDisplay` is true while there is one, and `System.SwitchDisplayLabel` is the text for its button, such as "Show on LG TV", empty while there is none. The power menu of Estuary has it so.

Since 3.0.1. The built-in function `Action(resendsignal)` sends the signal to the display again, for one that shows no picture, or a wrong one, after a change of mode: the output goes off for half a second and on again, and a video that plays waits and goes on. It works with any graphics card. Since 3.1, called again within a minute it may change the form of Dolby Vision of that video, and ask the person ([more](features.md#resend-the-signal-to-the-display)).

Since 3.1. The built-in function `Action(secondscreen)` turns the second display on, with what it showed last, or off. `System.SecondScreenLabel` is the text for its button, such as "Show on LG TV too" or "Stop showing on LG TV", empty while no other display is connected. `System.SecondScreen` says what the second display shows now, with its size, its refresh rate and SDR or HDR10, and is empty while it is off. The power menus of Estuary and of the Hades look have the button.

With *Menus, with only the film on the main display*, a skin has nothing to do. Its windows are drawn once, on the second display, and `VideoWindow` controls keep their place there. The main display shows no window of the skin while a video plays. `System.MenusOnSecondScreen` is true meanwhile: the copy of the video under the menus has its subtitles where the main display has them, and Estuary and Hades put them out behind their controls (`VideoFullScreen.xml`).

## The screen off, with the sound on

Since 3.1.1. The built-in function `Action(screenoff)` makes the picture black, over everything and with the display awake, until any key. It is drawn by Kodi and not by the skin, so there is nothing to add but a button: the power menus of Estuary and of the Hades look have one, *Turn off the screen*. The same action can be put on a button of a remote, in a keymap: `<red>screenoff</red>`.

## Turning the PC off by itself

Since 3.1. The built-in function `TurnOffLater` asks when the PC turns off by itself: after the film, after its chapter or in some minutes. It is the same timer that the phone sets. `System.TurnsOff` says when that is, such as "After the film", and is empty while nobody asked for it. A minute before, Kodi says it over whatever is on the screen, and any key keeps the PC on. The power menu of the Hades look has the button.

## Restarting into another system

`System.CanRebootToWindows` is true where the next start of the PC can be Windows, for this once, and the built-in function `RebootToWindows` does it. Since 3.0 there is the same for another system, such as SteamOS or another Linux: `System.CanRebootToOtherSystem` says whether there is one, `System.RebootToOtherSystemLabel` is the text for its button, with the name of the system, or "Restart into another system" where there are several, and `RebootToOtherSystem` does it, after a list where there are several. A system that nobody has allowed yet is asked about at the PC first.

The rows of Home, the page of a series and the search are parts of the Hades look and work only in it ([below](#folders-of-add-ons-on-home-and-the-search-in-several-add-ons)). Home of any other skin can list a folder of an add-on as in Kodi.

## The commentary of a disc

Since 3.0. Where a Blu-ray has a picture-in-picture commentary and its setting is on, `Player.Process(disccommentary)` is which one is on: "Off", "On", or "1 of 2" where there are several. It is empty anywhere else, so it also says when to show the button. The action `disccommentary` turns the next one on, and after the last one none. `Player.Process(disccommentarystate)` is what is seen and heard of it now, such as "Window and sound".

## The main menu of a disc

Since 3.1. `Player.Process(disctopmenu)` is true while a disc plays whose main menu is not the one that `PlayerControl(ShowVideoMenu)` opens: a Blu-ray film with a pop-up menu of its own. The action `disctopmenu` opens the main menu and `discpopupmenu` the pop-up menu alone, so a skin can have a button for each: `<onclick>Action(DiscTopMenu)</onclick>`.

## System information in two columns

Since 3.0. `SettingsSystemInfo.xml` has the lines of each page in the labels 2 to 13, with the name and the value in one text. If the skin also has the label 202, the names go to 2 to 13 and their values to 202 to 213, so that each has a column of its own. For the disks the name is the folder where each one is mounted, and the value is what is used of its size.

## The film that plays, and what can be changed of it

Since 3.1, `PlayerControl(hadesfilm)` opens a window over the video that says how it goes out, its sharpness, its sound and its subtitles, with the reason for each, and changes them. It works in every skin. `PlayerControl(hadesfilm,output)` opens it at that part of it; the others are `profile`, `sharpness`, `sound` and `subtitles`. Without a video that plays it does nothing.

A skin can draw it itself with a window `DialogHadesFilm.xml`; without it, it is drawn by the window in `system/hades/overlays`. The list 100 has the parts, with the property `part` (one of those names), the value in `Label2` and the reason in the property `why`. The list 200 has what can be chosen in the part that is open: `on` for the one in use, and `denied` where it cannot be, with the reason in `Label2`. The buttons 300 and 301 undo the changes and show the picture as it was. The window has the properties `heading`, `part` and `partname` (empty while the parts are listed), `changing`, `changed`, `tried` and `see` (the text of the button 301).

## What a file is, in words

**The names of the codecs.** Since 3.1, a map of `Includes_Maps.xml` with `names="codecs"` has the name of every codec that Kodi can say, such as "TrueHD Atmos" for `truehd_atmos` or "H.265" for `hevc`: `<map name="DefaultCodecMap" names="codecs" />`. An `<entry>` in it goes before those names, and a codec that has none is written in capitals.

**The age rating.** Since 3.1, `ListItem.ContentRating` is `ListItem.Mpaa` without what says nothing: "PG-13" for "Rated PG-13", "R" for "US:R". `ListItem.Mpaa` stays as the library has it.

**Where the file comes from.** Since 3.1, `ListItem.VideoSource` and `VideoPlayer.VideoSource` say it: "UHD Blu-ray Remux", "Blu-ray disc", "WEB-DL" ([how it is known](features.md#where-a-file-comes-from)). They are empty where it is not clear.

**The versions of a film.** Since 3.1, each item of the list of versions and of the list of extras (`DialogVideoManager.xml`, list 50) says what it is in properties: `version.source`, `.picture`, `.hdr`, `.aspect`, `.codec`, `.sound`, `.languages`, `.length` and `.size`. In a list of several versions each one has another name: `version.sound.own` where it is not the same in all of them, and `version.sound.same` where it is, so that a skin can dim the second. The size of a file on a server comes a moment later.

## The logo of a title

Since 3.1, `ListItem.Art(hades.logo)` is the logo of a film, a series or an episode ready to stand as its title: without the empty edges that such pictures have, and with the letters of a dark one made light. It is empty until the picture is there, and where there is none. `ListItem.Art(hades.logo.wait)` is not empty while it is about to come, so that a skin does not write the title for an instant first. They work with the art of the library and with that of add-ons, in every skin. `Player.Art(hades.logo)` and `Player.Art(hades.logo.wait)` are the same for what plays, and the pause window has it in `hades.pause.logo`.

The logos of TV channels are made ready in the same way. `ListItem.Art(hades.icon)` is the icon of a channel, a program or a recording in a list, and `ListItem.Art(hades.channel)` is the logo of its channel. `Player.Art(hades.icon)` is that of the channel that plays. Where such a logo cannot be had or takes long, they give the icon as it comes.

## Putting the settings of a skin back

Since 3.1. `Skin.HadesReset(page)` puts the settings of one page of `SkinSettings.xml` of the Hades look back as they come, after a question that names those that change. `Skin.HadesChanged(page)` is true while there is one to put back. The pages are `general`, `pictures`, `menu`, `rows` and `player`.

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

## Texts that do not fit

Since 3.1 a skin can say, in `Font.xml`, which font takes the place of another where a text does not fit: `<smaller>HadesMeta</smaller>` in the font `HadesAction`, for example, with the name of a font of the same set. A label, a button or a row of a list tries its own font first, then that one, then two lines of it if there is height for them, and only then is the text cut, or moves while it has the focus. A font without `<smaller>` is as in Kodi.

## A button that is as wide as what it says

Since 3.1 a `radiobutton` with `<hadespill>true</hadespill>` holds a picture and one or two texts, and is as wide as them. Its picture is that of the radio, at the left, and its texts are `label` and `label2`, on the same base line. The second one has a font and colors of its own, so what matters less can be smaller and softer:

```xml
<control type="radiobutton" id="70046">
	<hadespill>true</hadespill>
	<width max="640">auto</width>
	<height>56</height>
	<font>HadesMeta</font>
	<textoffsetx>12</textoffsetx>
	<label>$VAR[HadesLineSound]</label>
	<font2>HadesKicker</font2>
	<textcolor2>silver</textcolor2>
	<focusedcolor2>on_focus_soft</focusedcolor2>
	<label2>$VAR[HadesLineLanguage]</label2>
	<radiowidth>28</radiowidth>
	<radioheight>28</radioheight>
	<radioposx>20</radioposx>
	<radioposy>14</radioposy>
</control>
```

`radioposx` is the room at both ends, and `textoffsetx` the room after the picture and between the texts. Without a second text there is no room for it. Where the words do not fit in `max`, the first text gives way, as in any button. A `radiobutton` without `hadespill` is drawn as Kodi draws it.

## Windows on a wide screen

Since 3.1 the windows of the Hades look take the whole width of a screen of 2.35:1 or 2.40:1, where its shape is [set](features.md#screen-shape-and-position) and *Menus shaped for your screen* is on. The files are the same: they are written for 1920 x 1080, and each control goes, grows or stays by where it is. What reaches from margin to margin grows, what is on the right goes with that side, what is in the middle stays there, a wall of posters gets more of them in each line. Where that is not what a control should do, its attribute `hadeswide` says it: `<control type="group" hadeswide="move">`.

| `hadeswide` | What the control does |
| --- | --- |
| `stay` | Keeps its distance to the left |
| `move` | Goes with the right side |
| `middle` | Stays in the middle |
| `grow` | Gets all the width that there is of more |
| `share` | Of a list: as many cards in each line as before, and wider |
| `keep` | It is not touched, nor what it has inside |

A file has no need of any of this for 16:9, where nothing is changed. Other skins are made smaller, as before.

## The first page, the page of a series and the search

Since 3.1. These windows are of the Hades look, as those in the [next part](#folders-of-add-ons-on-home-and-the-search-in-several-add-ons), and are listed here for whoever changes it.

**The first page of Home** has its rows as the sections have theirs, with the name `first`: `Hades.Home.first.N.Label`, `.Look`, `.State` and the others, and the ids 37000 + 10 × N. Those of the library have no `.AddOn`. `Hades.Home.first.Shows` is `rows`, `nothing` (there is nothing to show yet, and the page says how to begin), `off` (the profile has its videos locked) or empty, until the library answers. The lists 28210 and 28211 have one item each, the title that the page tells of: the first one for its words, that changes at once, and the second one for the picture behind, that changes when the focus rests. Since 3.1.1 `.Look` can also be `worded`: a list of posters with two lines of words below, in a list of its own with the id 100000 higher than that of the posters of the row (137011 for 37011), which *Continue watching* and the rows of episodes have after *Show posters*. In *Continue watching*, an item has the properties `Continue.Why` (`resume`, `next` or `fresh`), `Continue.Text` (what the card says) and `Continue.Left`.

**The page of a series, a person or a collection** is `HadesPage.xml`, and `ActivateWindow(HadesPage,videodb://tvshows/titles/3/)` opens it. `Hades.Page.Of` is `series`, `person` or `collection`, `Hades.Page.Name` its name, and `Hades.Page.State` is `loading`, `ready` or `empty`. These are its lists, filled by Kodi:

| Id | What it has |
| --- | --- |
| 28300 | One item: the series, the person or the collection, with the properties `Page.Line` (years, seasons, genres) and `Page.Left` (how much is still to watch) |
| 28301 | One item: what to watch now, with `Page.Play`, the text for the button |
| 28320, 28325, 28330 | The seasons, the stretches of a long one, and the episodes |
| 28340, 28350 | Who is in it, and more like it |
| 28360 | What there is of a person, with `Person.Role`, or the films of a collection |

Its buttons are 28311 (watch), 28313 (play all in order), 28314 (look for more), 28315 (as a list) and 28316 (information). 28317 plays the trailer of a series.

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
| `Hades.Home.S.N.Label`, `.AddOn`, `.Icon` | The name of the row, and the name and the picture of its add-on. For a folder of Kodi itself, since 3.1, `.AddOn` is empty |
| `Hades.Home.S.N.Look` | `poster`, `landscape` or `tiles`: which list it uses |
| `Hades.Home.S.N.State` | `waiting`, `loading`, `slow`, `ready`, `failed`, `again` (the user pressed the button), `calls` (the add-on wants the user), `empty`, or `hidden` (empty, and the section has other rows) |
| `Hades.Home.S.N.Message`, `.Action` | What to tell the user about that state, and the text of the button; empty where there is nothing |

**The page where the rows are chosen** is a window of its own, `HadesRows.xml`, with a list, 28300, and two buttons, 28301 and 28302. `Hades.Rows.Page` is `rows`, `addons` or `folders`; `Hades.Rows.Title` and `.Text` are what to say at the side, `.Button` and `.Other` the texts of the buttons, and `.Waits` is not empty while the add-on is asked. An entry of the list has the property `Kind` (`row`, `addon`, `folder`, `titles`, `tiles` or `search`) and, where they apply, `Mark` (`on` or `off`), `Open` (`yes` or `no`), `Depth` (0 to 3), `State` (`waits` or `away`), `Section`, `Place` and `Moving`.

**The search** is a window of its own, `HadesSearch.xml`. A button with the id 28200 has the words. Each row N has a list with the id 28200 + N and a button with the id 28220 + N, and from the 19th row on 28300 + N and 28320 + N: first those of the library, the music and the settings, up to 10 since 3.1, and then those of the add-ons, up to 12. The window fills the lists of the add-ons two at a time, as the user gets near them. `ActivateWindow(HadesSearch)` opens it with the last searches.

| Property | Value |
| --- | --- |
| `Hades.Search.Text`, `Hades.Search.Count` | The words, and in how many add-ons they are looked for |
| `Hades.Search.Start` | `1` while there are no words: the page has the last searches, in `Hades.Search.Last.1` to `.8`, and where it looks, in `Hades.Search.N.In.Label` and `.In.Icon` |
| `Hades.Search.Looking`, `Hades.Search.Nothing` | `1` while nothing is known yet, and where nothing was found |
| `Hades.Search.N.Group` | Of a row that is of no add-on: `films`, `series`, `sets`, `people`, `episodes`, `artists`, `albums`, `songs`, `musicvideos` or `settings` |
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

## The next episode over the credits

Since 3.1 Hades offers the next episode over the credits of the one that plays, and to go past its introduction. The window is `DialogHadesNext.xml` of the skin; without it, the one in `system/hades/overlays`. Kodi opens and closes it, takes OK and Back for it while it is there, and keeps it closed under any other window over the video. For the pointer of a mouse or a remote, a click on the control 100, 101 or 102 of the window is OK.

| Property of the window | What it holds |
| --- | --- |
| `hades.next.kind` | `intro` (the introduction can be skipped), `next` (the next episode) or `still` (is anybody there?) |
| `hades.next.episode` | Its number, such as `2×06`, or empty |
| `hades.next.title` | Its name |
| `hades.next.picture` | Its picture, or one of its series where the pictures of episodes that are still to watch are hidden; or empty |
| `hades.next.left` | How long until it plays by itself, such as `0:24`; empty where it does not |

If your window has subtitles under it, give its highest line in [`HadesSubtitlesAbove`](#subtitles-above-your-controls), with `Window.IsVisible(hadesnext)`.

## What a paused film tells

Since 3.1 a skin with a window `DialogHadesPause.xml` can say more of a video that has been paused for eight seconds. Kodi opens and closes it, and Back closes it until the next pause. A skin without that file has nothing of this. `Skin.HasSetting(hades_no_pause_details)` turns it off.

| Property of the window | What it holds |
| --- | --- |
| `hades.pause.left` | How much is left, such as `48 min left` |
| `hades.pause.plot` | The plot, or empty where Kodi was told to hide it |
| `hades.pause.logo` | The logo of the title, if this device has it already, or empty |
| `hades.pause.actor.N`, `.role`, `.picture` | Who is in it, for N from 1 to 4: `hades.pause.actor.1.role` |
| `hades.pause.rest` | Not empty after a minute and a half, to dim what stands still |

## The episodes of the series that plays

Since 3.1 `ActivateWindow(hadesepisodes)` shows the episodes of the series that plays, over the video, in every skin. `Window(Home).Property(hades.episodes)` is not empty while there are some to show, for the button that opens it. A skin can draw the window itself in `DialogHadesEpisodes.xml`; without it, it is the one in `system/hades/overlays`.

Its list is the control 11. Each item has the number and the name of the episode as its label, its minutes as the second one, its picture in `Art(thumb)`, and `Property(hades.now)` on the one that plays. `hades.episodes.state` of the window is `loading` while the add-on or the library answers, `none` if there is nothing to show, and empty once the list is full, which is when it gets the focus.

## The picture behind the music

Since 3.1. `Window(visualisation).Property(Hades.Music.Ground)` is the picture to draw behind the song that plays: the one that Kodi takes by itself (`Player.Art(fanart)`), and, where the library keeps more than one of the artist (`fanart`, `fanart1`, `fanart2`…), another with each song and every two minutes. With less motion in the look of Hades it changes only with the song. It is empty when there is none. Give the image a `<fadetime>` of its own, and `background="true"`.

## The queue beside the music

Since 3.1. `ActivateWindow(hadesqueue)` opens a dialog of Hades (`DialogHadesQueue.xml`, id 10204) with the queue of the music, more of the same artist and what the library tells of them. A skin without that file does not have the window. `ActivateWindow(hadesqueue,artist)` opens it at a part: `queue`, `artist` or `about`. The lyrics (`DialogHadesLyrics.xml`) are the fourth, `lyrics`, and the two windows hand over to each other.

`Window(visualisation).Property(Hades.Music.lyrics)`, `.queue`, `.artist` and `.about` say which parts there are for the song that plays: empty for one that has nothing. The last one is `album` or `artist`, by what it has.

| Control | What it is |
| --- | --- |
| 50 | The list of the queue |
| 51 | The list of the artist |
| 54 | The text |
| 60, 65, 66 | Their bars |
| 53 | A button as large as the screen, behind the rest, that closes the sheet |
| 71 to 74 | A button for each part: lyrics, queue, artist and text |

In the window, `Property(Hades.Sheet.Part)` is the part that is seen and `Property(Hades.Sheet.Text)` the text. `Property(Hades.Queue.Left)` is how many songs are left after this one, and `Property(Hades.Queue.Ends)` when the last one ends, empty while the length of one is not known. A song has its length in `ListItem.Label2`, its cover in `ListItem.Art(thumb)`, its artist or its album in `ListItem.Property(Hades.Second)`, and `past`, `now` or nothing in `ListItem.Property(Hades.State)`.

## The groups of channels over the picture

Since 3.1. `Window(pvrosdchannels).Property(Hades.Groups)` is `true` while there is another group of channels to go to, so that a skin shows that `PreviousChannelGroup` and `NextChannelGroup` do something in `DialogPVRChannelsOSD.xml`.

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
