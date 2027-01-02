# Extras of Hades

What LibreELEC Hades adds to LibreELEC, one by one, in plain words. Each entry says what it does, when you would want it and where to control it. What has been seen on which hardware, and what nobody has tried on hardware yet, is in [What has been tested](tested.md). For the exact behavior of a setting, see the [settings guide](settings.md). For how a video travels to the TV, see [how it works](how-it-works.md).

Nothing here replaces anything that LibreELEC does. Without a Dolby Vision TV, most of this does nothing at all, and a video plays as it does in LibreELEC.

## Words used in these pages

- **HDR10, HDR10+, HLG.** Ways to carry a brighter picture with richer colors than ordinary video (SDR). HDR10 sends one description for the whole film. HDR10+ sends a new description for each scene. HLG is the form that broadcasters use.
- **Dolby Vision.** Another form of HDR. Its description changes frame by frame, and the TV uses it to show each scene as the film's colorist intended.
- **Profile 5, 7, 8.1.** The kinds of Dolby Vision file. Profile 5 is what streaming services use. Profile 7 is what UHD Blu-ray discs use, in two layers. Profile 8.1 is single-layer Dolby Vision with an HDR10 picture underneath, common in files. Profile 10 is Dolby Vision in AV1: 10.0 like profile 5, 10.1 like 8.1.
- **FEL and MEL.** Profile 7 has a base layer and an enhancement layer. The full enhancement layer (FEL) adds real picture detail to the base layer. The minimal one (MEL) adds none. Hades rebuilds the FEL picture in the PC, because the TV cannot. In the **Layers** row, BL means the base layer and EL means the enhancement layer. **BL (MEL, EL not needed)** is normal. The Dolby Vision metadata still applies and the second layer has no picture detail to add. **BL + EL (FEL)** means Hades added that detail. **BL (FEL, EL omitted)** means the sampled frame lacks that detail. Since 3.1 the page says when that is for the whole film, because the file was converted without its FEL layer: the picture then has everything that its metadata describe, but not that detail. With native Dolby Vision output, **FEL residual** shows how many FEL frames included that detail out of all the FEL frames presented in the last 10-second sample.
- **Standard, or TV-led.** The normal way a Dolby Vision player works: the player sends the picture and the metadata, and the TV decides how to show it. **Low-Latency, or player-led,** is a second form for game modes, in which the player does that work.
- **Trims.** The colorist's fine adjustments for how each scene should look on displays of a few given brightnesses.
- **Tone mapping.** Squeezing a picture that is brighter than your display can show into what it can show.
- **Passthrough.** Sending the sound to the receiver exactly as it is on the disc, so that the receiver decodes it (Dolby Atmos, DTS-HD).
- **EDID.** The description that a TV or monitor gives the PC of what it can show.
- **Settings level.** Kodi hides the settings that few people need. The level (Basic, Standard, Advanced, Expert) is set at the bottom of the left-hand list of a settings screen. Hades puts what most people want at Advanced and the rest at Expert.

## Dolby Vision

### Native Dolby Vision over HDMI

**What it does.** Sends a Dolby Vision video to the TV as Dolby Vision, in the TV-led mode, with the metadata of every frame. For profile 7 the PC combines the base and enhancement layers, so the full picture of a UHD Blu-ray reaches the TV.

**You would want it** whenever you have a Dolby Vision TV: it is on by default.

**Where.** *Settings > System > Dolby Vision > Native Dolby Vision output*. In the player, *Dolby Vision output (this video)* chooses for one video.

**Seen working** on NVIDIA, AMD and Intel graphics ([what has been tested](tested.md)).

**Safe by design.** Hades uses it only when the video, the TV, the HDMI link and the graphics driver all qualify. If anything is in doubt, or it fails during a video, the video goes on as HDR10 or SDR, and the player information says why.

### The player information page

**What it does.** Opens a panel over the video. Its first line is a sentence: either that the video plays as intended, or what is wrong and what to do. Lost frames count there only where the loss is steady, since a start, a seek or a pause loses a few by design, and the sentence names the cause where it can: the graphics busy, or a video that buffers. Below it, the path of the signal: what the film carries, what Hades does with it, and what reaches your TV. More pages hold the details: the video, every level of the Dolby Vision metadata and which of them are used and sent, the sound with a plan of the speakers, and the system, with how the TV is connected (the link and its speed, the depth, whether variable refresh rate is on) and the versions of Hades, of the graphics driver and of the kernel. A bar at the bottom of every page gives the use and temperature of the processor and of the graphics, the memory, the pictures dropped and skipped, and the button *Output of this video*.

*Picture area* is the shape of the film without the black bars that are in its pictures, such as *3840x1608 (2.39:1)*. Since 3.1 it is there for every video: from the Dolby Vision metadata of the film where they say it and the picture bears it out, else measured in the picture itself, and the line at the foot says which of the two. A dark scene proves nothing, so until a clear one comes it says that it is not known yet. It is measured only while the panel is open, or a phone looks.

What it says of the signal is what the graphics driver says that it sends (the format, the bits, the colors and the range, since 3.0 in SDR too), not what was asked of it. Where the two differ, one line names both: *The display is being sent ..., not ...*.

<p align="center">
  <img alt="The overview of the player information over a film: the path of the signal from the film through Hades to the TV, the details of each part, and a bar with the use of the PC and the button for the output of the video" src="images/player-information.jpg" width="760">
  <br><sub>The overview. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>. The profile 7, the sound, the TV and the figures of the PC are an example.</sub>
</p>

On the Dolby Vision page, a row for each part says where each level of the metadata is: *In the file*, *Used by Hades* and *Sent to the TV*. With native Dolby Vision, Hades uses few of them on purpose: the TV applies the rest itself, and what counts is that they reach it.

<p align="center">
  <img alt="The Dolby Vision page of the player information: how the video goes out, the light of the scene, the brightness of the whole film drawn as a graph, and the levels of the metadata in the file, used by Hades and sent to the TV" src="images/player-information-dolby-vision.jpg" width="760">
  <br><sub>The Dolby Vision page. The brightness is that of the Dolby Vision master of the film (<a href="../CREDITS.md#the-films-in-the-pictures">an open film</a>); the enhancement layer, the other levels and the TV are an example.</sub>
</p>

**You would want it** to check that Dolby Vision is really on, or to see why it is not, and to change how a video goes out while it plays: O, then OK, opens the choice of output.

**Where.** Press O on a keyboard, or the red key of a TV remote that sends keys over HDMI-CEC. On a remote without color keys (a Fire TV remote over Bluetooth, for one), hold Menu while the video plays; a short press of Menu still opens the on-screen controls. On a game controller, hold Start while the video plays: the Menu button of an Xbox controller, Options on a PlayStation one, over USB or Bluetooth; on another controller, the button set as Start in *Settings > System > Input*. A short press of Start still shows the information of the video, as in Kodi. Inside the information, holding Start again does what pressing O again does. There is also a button in the video's on-screen controls. Down from the tabs goes to the button, with a remote, a keyboard or Yatse.

**Status.** Seen working on an RTX 4080 SUPER with an LG C5 (author), and, with changing the output from the on-screen controls, on a Ryzen 7 5800H (user); see [what has been tested](tested.md).

### What arrives, and what happened: the Playback page

**What it does.** The last page of the player information is about the playback itself. *Connection* says where the video is read from (this device, the home network or the Internet), and in plain words whether what arrives is more than enough, just enough or not enough. Beside it, two bars compare what arrives with what the film needs, and under it is how much is held ahead; if the video ran out of data, when. What cannot be known is not shown: an HLS stream or an input stream add-on does not say what it reads. *Dropped frames* says how many and in how long ("8 in 8 min"), and how many of them were at the start or just after a jump or a pause, which is normal. Under it is what happened with the film under way, with its minute (pictures lost, waits for data, a new synchronization of sound and picture, another output and, since 3.1, a drawing that was simplified because the graphics card did not keep up, and when it was faithful again).

Some films open their picture in some scenes, as those with parts made for IMAX do. Since 3.1 that is there too, with its minute (*The picture changes to 1.90:1*), in blue, because it is the film and no fault. A cut of a few seconds is not told, and it takes no place from a fault. Like the shape itself, it is known while somebody looks, or all the time where the metadata of the film say it.

What happened stays after the film ends, until you watch another one, the profile changes or Kodi closes: on the [page in your browser](#hades-in-your-browser), with all of it, and under *Performance and stability* in [Check picture and sound](#check-picture-and-sound). It is kept in memory only, never in a file.

<p align="center">
  <img alt="The Playback page of the player information: whether what arrives is enough for the film, how much is held ahead, and what has gone wrong since it began" src="images/player-information-playback.jpg" width="760">
  <br><sub>The Playback page, with example figures. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>.</sub>
</p>

Where the first line of the panel names something that one setting of Kodi or Hades decides, *Change it here* opens that setting over the video, without stopping it. It is offered only for settings that the chosen level of settings shows, and asks for the code where the settings are locked.

Every row and every card of the six pages says in plain words what it is, at the foot of the panel, when it has the focus: press the "?" in the corner, and move through them with the arrows.

*Share playback report* writes what the panel shows in a short text, `/storage/logfiles/hades-playback-<date>.txt`, and shows it as a QR code for a phone. It has no title, file name, address, user name or network name, and nothing is sent anywhere.

**You would want it** when a film stops to load, to know whether the connection is the cause; to understand what a row says; or to tell somebody what you see without a photo of the screen.

**Where.** Press O while a video plays, then go right to *Playback*. In a skin without these pages, press O twice, or turn on *Settings > Player > Videos > Player information > Show Hades player information first* (Advanced) for them to open with the first press.

### A line that stays over the video

**What it does.** A small line in a corner says what plays while you watch: the format, the sound, the bitrate and the pictures lost. It goes away under menus and with the video paused under its controls. It stays inside the picture, never over a black bar, since the Dolby Vision metadata say where the bars are. Where the graphics chip has to draw the picture in a simpler way because something is over it, the line goes away for the rest of that video.

**Where.** The *Playback* page of the player information (O), or *Settings > Player > Videos > Player information > On-screen info line*: the corner, or off (the default).

While it shows, frames are composed with it over the picture, as with any menu.

<a id="the-video-analyzer"></a>

### The video analyser

**What it does.** Over a video that plays, it shows what happens to its light and its colors on the way to your screen. *Light*, the view it opens on, has the light of the film above and that of your screen below, on one scale, with a line from each brightness to where it goes: lines that lean and are warm are light that Hades moved, straight and dim ones go out as in the film. One sentence says the same in words, and two figures say how bright the brightest part and the average are, in the film and on your screen.

<p align="center">
  <img alt="The video analyser over a film, on its Light view: the light of the film above, that of the screen below, and the lines from each brightness to where it goes" src="images/video-analyzer.jpg" width="760">
  <br><sub>The analyser on its <i>Light</i> view: an HDR film on an SDR screen. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>.</sub>
</p>

The other views are *Waveform* (the light by areas, from left to right as the picture, together or with red, green and blue apart), *Colours* (the colors of the picture on the CIE 1931 chart, with the triangles of BT.709, P3 and BT.2020, how much of them is inside each, and a dot after the name of the one that your TV has, where its Dolby Vision data say so), *Film* (the brightest part and the average of each second that you have seen, with the chapters) and *All* (everything at once). OK marks on the picture where it is at the limit of what goes out, and says how much of it loses detail there. With the film paused you can go through it one frame at a time, and the graphs follow each one at once.

Since 3.1, two of them also speak of the film so far, and not only of this moment. *Colours* says in a sentence how much of the picture goes beyond BT.709, which is all that an HD TV had, and how much goes beyond P3, the colors of digital cinema: many films in BT.2020 use little or nothing of what it has to offer, and this tells you. *Film* says how much of the time there are highlights of more than 1,000 nits, if there are any.

*Sound* (since 3.1) is about what you hear. It shows a room with your speakers in it: each one stands where it is and lights the floor and the walls with what it plays, the ones in the ceiling hang above, and the screen of the room gives the light of the film. Turn the room with the arrows, or look at it from above. Choose a speaker to read its full name, its level, its highest peak and how long it has been silent. One sentence says whether the voices stand out from the rest, are about as loud as it, or are covered by the music and the effects.

Beside the room are the level of each speaker, with the highest it had; how loud the film is heard now and on average (in LUFS, as EBU R 128 measures it); how far it is from its quiet parts to its loud ones; and how loud each second of the film has been, with its loudest moments marked. Under them is what the film has had so far: how deep its bass goes ("Bass down to 24 Hz"), its highest peak and, only if there are any, how many samples were clipped, which is distortion that is already in the track. With more than twelve channels, up to 24, the levels are grouped by the part of the room, and a group opens when you reach it. If the track has channels that do not go out as they are, because Hades mixes them for the speakers that you have or plays them on headphones, you see both: what came in and what goes out, and the setting that is why. While your headphones play the objects of a Dolby Atmos track (since 3.1.1), the room shows them instead of the speakers: each one is a light in the air, larger and brighter the louder it is, with a thread down to its place on the floor. OK makes the voices louder, 1 dB with each press and up to 6 dB, and then leaves them as they were: it is the level of the center speaker, which stays, and which you can also change in [Speakers](settings.md#speakers).

It only shows what Hades can know. Where the sound goes untouched to your receiver, Hades measures the track itself, tells you to raise the center speaker on the receiver, and shows with an outline the speakers that only the receiver can hear, such as the ones that play the objects of Atmos. Where nothing can be measured, it says why and what you can do.

How these figures are made: a color counts as beyond BT.709 or P3 when it is clearly outside, and less than 1 % of the picture is said to be practically nothing, because that much is only what video compression leaves around a color. A peak is measured between the samples too, as ITU-R BS.1770 describes, so it can be above 0 dB. The bass is that of all the speakers together, the subwoofer included, down to the lowest notes that last, that can be heard at the level of a cinema, and that are in three seconds of the film at least: a click, or a hum that nobody hears, does not count. All of it is of what the analyser has measured, from when you opened it.

You can compare two moments, in the picture and in the sound: hold one, and what comes next is drawn beside it, with the figures of both.

The same room is on the *Audio* page of the player information (O). It is drawn up to thirty times a second, only while you look at it, and less often or not at all when the film needs the graphics card. A card that cannot draw it shows the speakers from above, as before.

<p align="center">
  <img alt="The video analyser on its Waveform view: the red, green and blue light of the picture from left to right, under the picture itself" src="images/video-analyzer-waveform.jpg" width="760">
  <br><sub><i>Waveform</i>: the light by areas, in the same order as the picture above it. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>.</sub>
</p>

The black bars above and below a film never count. For an SDR video the figures are in percent of the signal, for HDR in nits. With Dolby Vision that the TV itself adapts, it shows the film as it is sent and says so. It measures on the graphics card a few times a second and never changes the picture or the Dolby Vision signal. Closed, nothing of it runs.

**Where.** Shift+V on a keyboard, its button in the bar of the video in Estuary and LibreELEC Hades, or the one of the player information (O, page *Playback*). There is nothing to turn on first: until you open it, it does nothing. Who does not want it turns it off (*Settings > Player > Videos > Video analyser*, Expert), and then the same buttons ask before they open it. Left and right change the view, up and down the size (small in a corner, normal, large), and Back closes it. OK marks on the picture where it is at a limit; pressed again, it holds the reading, with the time of the film it is of, while the film goes on, so that there is time to look at it; and once more, all is as before. Ctrl+Shift+V holds it and lets it go too, at any size. It opens on the view you left it on. If it is open when you change the picture by hand over a film, it goes on small in a corner, so you see what each step does.

### The light of a whole film

**What it does.** The Dolby Vision page of the player information draws the light of a Dolby Vision film: the brightest frame and the average light of each moment, from the metadata of every frame, with the brightest frame and the average light of the film in nits and the place you are at. A film on a disk of this device is drawn whole: it is read once in the background, at the lowest priority, and kept for the next time. One from your network or from the internet is drawn as it plays (since 3.0), and nothing more is read for it.

**You would want it** to see at a glance how bright a film is mastered, and where its brightest scenes are.

**Where.** *Settings > System > Dolby Vision > Film brightness graph*, on by default. The Dolby Vision page opens with Shift+O on a keyboard, or by holding Y on a game controller.

<a id="check-this-setup"></a>

### Check picture and sound

**What it does.** Plays short test clips that the build of Hades makes itself: a test picture in SDR, HDR10, HLG and Dolby Vision (profiles 8.1 and 5), a soft noise from each speaker in turn, and a chime in each sound format that a receiver or TV may take as it is (Dolby Digital, Dolby Digital Plus, Dolby TrueHD). After each one it says in plain words what went out (the display mode, the HDR signal, whether Dolby Vision went out natively and why not, the sound format), asks what you saw or heard, and says what to do if it was wrong: for example, that pink and green colors mean the TV did not switch to Dolby Vision, and that a receiver in between may be the cause. On the SDR picture it also asks how many of the dark and light squares you can see, which tells whether the black level and the contrast of the TV are right.

**You would want it** after installing, after changing the TV or the receiver, or when a sound format plays silence. It switches on only the sound formats that you heard, and switches one off only if you say so; nothing of the picture settings changes. DTS cannot be checked this way: whether it is sent goes by what your TV or receiver declares, and by *Send DTS even if not declared*.

**Performance and stability** (since 3.1). In the same place, a page that says what has been noted since the PC started: pictures that were not ready in time (Intel), a video decoder that had to be started again (AMD), and how many times the PC came back from sleep. Each one with what you can do about it, and nothing to worry about where all is well. Under it is what happened in the last video you watched, for when something looked odd and the film is over.

**A PC that does not wake** (since 3.1). If a PC did not come back from a sleep, Kodi says so at the next start and offers the way out. On a PC whose AMD processor has a USB4 port, that port is what often keeps it from waking: it is turned off during sleep from then on, by itself, and is on again as soon as the PC wakes (*System > Sleep > USB4 port during sleep*). Since 3.1.1 the same is done for a PC that turns itself on again right after it is turned off, once it has slept.

**Projectors and video processors.** Before the first picture, the check asks how long each one stays on the screen: about 15 seconds, the length of its clip, or 45 seconds from when it comes up, for a projector or a video processor that takes several seconds to show a new picture mode. The longer time plays the same clip again from its start, so the picture mode and the HDR signal do not change and the check reads and says the same. The answer of the last check has the focus the next time.

**Frame packing.** Where the display says it takes 3D, the card first asks the graphics driver, without changing the picture, whether it takes frame packing with the buffers that a 3D video would use, and says what it answered and why. Then a 3D clip goes out in frame packing for 15 seconds (45 with the longer pictures), and the card says whether the driver took it, or what it went out as and why. It is skipped on a display without 3D.

**3D: HDR.** Nothing that a display sends says whether it shows HDR in 3D, and many 3D projectors and TVs do not. On a display that takes 3D and HDR, *3D: HDR* plays a short HDR10 clip in 3D, in the 3D layout of the display, and asks what you saw. The answer is kept for that display (by the make and model in its EDID): *3D video output* on *Automatic* then sends HDR in 3D where you saw it, and SDR where you did not. Until a display has been checked, an HDR 3D video goes out in SDR (in BT.2020 where the display takes it), the first one says once where to check it, and the player information says "HDR in 3D not checked yet".

**A/B comparison.** *Dolby Vision: Hades or licensed players (A/B)* shows a test clip as Hades sends it and as licensed players send it, and asks which looks right on your TV; it can also copy the clip to a USB drive, to see it first with the TV's own player. Your answer goes into the diagnostic report with the name of your TV; nothing changes unless you say so.

**Where.** *Settings > LibreELEC > System > Check picture and sound*. *Show the last result* shows what it found last time. A user ran it on an RX 550 with an LG G3 (issue #20), where it showed which of the paths broke on that card.

### A notice of the mode when a video starts

**What it does.** A short line appears a moment after a video starts: for example "Dolby Vision, FEL, 3840x2160 at 23.976 Hz".

**Where.** *Settings > Player > Videos > Show the playback mode when a video starts*. Off by default.

### Badges with the formats that go out

**What it does.** When a video starts, two badges appear in the upper left corner for six seconds: the format of the picture and that of the sound, for example "Dolby Vision FEL" and "Dolby Atmos TrueHD". They say what your display and your sound system are sent, not what the file has: if a Dolby Vision film goes out as HDR10, the badge says HDR10, and if Dolby Atmos is decoded in the PC, it says PCM.

**Where.** *Settings > Player > Videos > Show badges when a video starts*. Off by default.

### Dolby Vision for the menus

**What it does.** Keeps the TV in Dolby Vision while you browse, so that a Dolby Vision film starts without the TV changing its picture mode. The menus look as the TV shows Dolby Vision, which can differ from its SDR look.

**You would want it** to avoid the pause and flash when the TV changes mode.

**Where.** *Settings > System > Dolby Vision > Dolby Vision for the menus*. Off by default. The menus need 3840x2160 at 60 Hz or less, even if movies already play in Dolby Vision. At the Expert level you can see this switch in other modes too. Resolution and refresh rate are under *Settings > System > Display*. If you prefer the menus at 120 Hz, leave this off: your films, and your SDR videos if you want (below), still go out in Dolby Vision. When the menus first switch to Dolby Vision, confirm the picture. The setting goes back to Off by itself after 15 seconds unless you answer Yes. Since 2.0 it also goes out in Low-Latency and with the HDMI 1.4b signaling, and the question comes once for each signal.

### SDR videos in Dolby Vision

**What it does.** An SDR video plays in Dolby Vision. Your menus can stay in SDR, also at 120 Hz: the TV goes to Dolby Vision with the video, at the refresh rate of the video, and back to your menus when it ends. In a list of videos it stays in Dolby Vision from one to the next. With *Dolby Vision for the menus* on, the TV does not switch its picture mode at all. The video is converted as the menus are, its white at the white of *Menu and subtitle brightness in HDR*, and the TV shows it in its Dolby Vision picture mode, which may look different from its SDR one. A video in 3D or in BT.2020 colors, or whose mode cannot carry Dolby Vision, plays in SDR as before; the upscalers and the 3D LUT of the display are not used for such a video. *SDR videos expanded to HDR (not the most faithful)* takes the brighter tones of such a video up toward your TV's peak; the menus and subtitles over it keep their brightness.

**You would want it** if your TV looks better in its Dolby Vision mode than in its SDR one, or if you do not want it to change its picture mode between one video and the next.

**Where.** *Settings > System > Dolby Vision > SDR videos in Dolby Vision too*, Expert, off. The first video asks you to confirm the picture, and goes back to SDR by itself after 15 seconds unless you answer Yes. With the menus above 60 Hz, turn on *Settings > Player > Videos > Adjust display refresh rate* too: Hades never changes the refresh rate by itself, and Dolby Vision goes out at up to 60 Hz. If something is missing, the player information (O) says what.

### Dolby Vision Low-Latency (game-mode inputs)

**What it does.** Some TV inputs offer Dolby Vision only in its low-latency form, which is what they use in game mode. Hades can send that form. The PC then maps the picture to your display itself, with its own method and not Dolby's, which is not public.

**You would want it** if your TV offers only this form and you prefer Dolby Vision to HDR10. On some TVs, leaving game mode brings back Dolby Vision Standard, which is better.

**Where.** *Settings > System > Dolby Vision > Dolby Vision for TVs in game mode (Low-Latency)*. Off by default: such an input gets HDR10 and a notice.

**Displays whose values cannot be used.** Where the peak or the colors that the display gives for Low-Latency cannot be used, a display that also takes Standard gets Standard, and one that offers only Low-Latency gets the video rebuilt as HDR10, enhancement layer included. Colors that a display gives past BT.2020 (a laser projector) are taken to the edge of BT.2020 instead of refusing Low-Latency. *Low-Latency: use the display's declared black level* (Expert, on) lifts the darkest parts of the film to the black that the display gives, so that they do not sink into it; most OLED TVs give 0, and nothing changes.

### Older TVs (HDMI 1.4b)

**What it does.** Some TVs of 2016 (LG OLEDs among them) ask for an older way of signaling Dolby Vision. Hades can use it.

**Where.** *Dolby Vision for older TVs (HDMI 1.4b)*. Shown only for a TV that asks for it. Off by default. If the colors look wrong, turn it off.

### Dolby Vision at 1080p

**What it does.** Sends Dolby Vision at 1920x1080 where there is no 4K mode for the video. Without it, such a video plays as HDR10.

**You would want it** if your display or your connection has Dolby Vision but stops at 1080p, or if your TV takes Dolby Vision in 4K only up to 30 Hz and the video is at 50 or 60 Hz.

**Where.** *Settings > System > Dolby Vision > Dolby Vision at 1080p*, Expert, off by default. When you turn it on, a test pattern plays for a few seconds and Hades asks whether you see it well. If the screen stays dark, do nothing: everything goes back by itself and the setting stays off. Your Yes is kept for that display. Since 3.0.

### Dolby Vision on a display that Hades does not know yet

**What it does.** Some displays say that they have Dolby Vision in a form that Hades does not know yet, and Dolby Vision films play as HDR10 on them. This tries the two forms of Dolby Vision on yours, one after the other, and keeps the one that you see.

**You would want it** if your display has Dolby Vision and Hades shows this setting: it appears only for such a display.

**Where.** *Settings > System > Dolby Vision > Try Dolby Vision on this display*, off by default. When you turn it on, a test pattern plays for a few seconds and Hades asks whether you see it well. Dolby Vision goes out in two forms, Standard and Low-Latency, and if the first is not the one, the second is tried the same way (since 3.1). If the screen stays dark, do nothing: everything goes back by itself and, with no Yes, the setting stays off. The form that you said Yes to is kept for that display. After it, Hades offers to save a short report, so that a later version can know displays like yours by itself: you see it first, it says nothing about you, and nothing is sent. Since 3.0.

### HDR10+ through an adapter on Intel graphics

**What it does.** Sends HDR10+ to a TV that is connected to Intel graphics through a DisplayPort adapter, a USB-C hub or the HDMI port of a mini PC that makes it from DisplayPort. Without it, HDR10+ videos play as HDR10 there. The video starts as HDR10, and HDR10+ follows about two seconds later.

**You would want it** if your TV takes HDR10+ and says "HDR" or "HDR10" during a film that has HDR10+.

**Where.** *Settings > System > Display > HDR10+ over DisplayPort*, Expert, off by default, shown only where it can be tried. When you turn it on, a test pattern plays for a few seconds and Hades asks whether you see it well. If the screen stays dark, do nothing: everything goes back by itself and the setting stays off. Your Yes is kept for that display. Since 3.0.

### The output of one video

**What it does.** Chooses, for the video that plays, how it goes out: as the settings say, as native Dolby Vision, as HDR10 or HDR10+, without Dolby Vision, or "As SDR (without HDR)", for a projector or a TV whose SDR picture you prefer for that film. An HLG video gets the choice too ("HLG as Dolby Vision", "Without Dolby Vision", "As SDR"). The choice is remembered for the file.

**Where.** *Output of this video*, the button of the player information (O, then OK), the button of the video's on-screen controls, or the video settings of the player. For a video that is not Dolby Vision it is called *HDR output (this video)*.

### Change a film while you watch it

**What it does.** Since 3.1. *This film* is a window over the video with all that can be changed of it in one place: how it goes out, its picture profile, its sharpness, its sound and its subtitles. Each line says what it is now and why, such as *Your display does not support HDR10+* or *Reaches your TV or receiver untouched*. OK opens the choices, with what each one gives and what it loses, and the one that Hades recommends marked. What cannot be chosen is there too, with the reason.

The film goes on meanwhile, and the window stays open: you see and hear each change behind it. *Undo changes* puts everything back as it was when you opened the window, and *See it as it was* shows the picture of before for a comparison. The choice of the output is remembered for that video; a change of the sharpness lasts for it, until *Always use this* makes it the setting for videos of that kind.

**Falling asleep with a film.** The last line, *Sleep timer*, turns the PC off after the film, after the chapter or in some minutes. It is also in the power menu, and the phone shows and sets the same one. A minute before, the TV says so, and any key keeps the PC on. While it is set to the end of the film, no next episode starts or is offered. What the PC does then is what *Settings > System > Power saving > Shutdown function* says.

**Where.** In the Hades look, *This film*, *This episode* or *This video*, the first of the icons in the line under the title, when the controls of the player are open. In any other skin, give `PlayerControl(hadesfilm)` to a key.

### Dolby Vision sent as composed

**What it does.** The Dolby Vision picture of profiles 7 and 8 goes to the TV exactly as the composer of the specification makes it, in its own colors, bit for bit. Measured over the whole color of every pixel, that is as close to the film as the other way, IPT, or closer, however the TV fills in the color between the pixels. IPT, which licensed players are reported to send, stays as an expert choice.

**Where.** *Settings > System > Dolby Vision > Dolby Vision engine > Transport*, Expert.

### Dolby Vision shown as HDR10

**What it does.** When Dolby Vision cannot be sent (a display without it, or a TV input in game mode), Hades rebuilds the picture from the Dolby Vision data and sends it as HDR10. Profile 5 is always rebuilt, because its base picture cannot be watched on its own. Profile 7 and 8.1 normally play their own HDR10 picture; two settings rebuild them too.

**Where.** *Show Dolby Vision as HDR10 when the display cannot* (on by default), *Also with an enhancement layer*, and *Send as HDR10+ if the display supports it*.

### Your display

**What it does.** Hades sets the picture for a display from what the display declares. *Your display* asks the two things no display declares: whether it is a projector, and how bright (then it sets the mapping for it, as the settings guide says, by whether the projector takes Dolby Vision, HDR10 or SDR only), and whether HDR videos should go out as HDR, HLG as SDR, or everything as SDR. It also says what Hades found by itself: the display and its connector, what it takes, whether a sound bar or receiver is in between, and where the TV remote reaches the PC over HDMI-CEC (the adapter on the output of the picture, on another output, a USB-CEC adapter, or none). Going on without an answer changes nothing, and another answer later puts back what an earlier one changed.

**Where.** At the first start, a page of the wizard; later, *Settings > LibreELEC > System > Check picture and sound > Your display*.

### Share my results

**What it does.** Makes one line of LibreELEC Hades and its version, the processor, the graphics and their driver, each display (its name, its connector, what it takes, a sound bar or receiver in between) and the results of the last *Check picture and sound*, to paste in the forum or in an issue. It shows the line, keeps it as `hades-results.txt` in the folder `logfiles` (the share *Logfiles* of file sharing), and copies it to a USB drive. Without a USB drive, it says how to take it over the network ([diagnostics](diagnostics.md#without-a-usb-drive)). It names no serial number, no address and no network, and no name of the PC. A diagnostic report has the same line.

**Where.** *Settings > LibreELEC > System > Check picture and sound > Share my results*.

### Projectors and displays that map HDR poorly

**What it does.** A projector is much dimmer than a TV, and many map HDR badly. Hades can do the mapping in the PC, to the peak brightness, the colors and the black that you set: for Dolby Vision shown as HDR10 (*Adapt Dolby Vision to my display*), for HDR10 and HDR10+ (*Adapt HDR10 and HDR10+ to my display*, which follows the HDR10+ data of each scene), and for Low-Latency (its manual peak, colors and black). *Display black level* lifts the darkest parts of the film above a projector's own black. Since 3.1 the black bars of the film stay as dark as the display can make them, also in a film whose metadata do not say where they are: Hades finds them in the picture, and anything lit in a bar, such as a subtitle or a logo, is still shown. *Dolby Vision: ignore the studio's fine-tuning (trims)* stops sending the trims to a display that shows washed-out blacks. *HDR10: limit the declared peak brightness* tells the display a lower peak. *Play HDR videos as SDR* sends HLG, or every HDR video, as SDR to a display whose SDR picture you prefer.

**Where.** At the Expert level, but *Play HDR videos as SDR*, which is at Advanced. The [settings guide](settings.md#for-projectors-and-displays-that-map-hdr-poorly) has a short section for projectors.

**Trims.** Where Hades maps Dolby Vision to an HDR display itself (shown as HDR10 adjusted to the display, or in Low-Latency), it applies the colorist's trims made for your display's peak, the way a licensed Dolby Vision player applies them, as measured on one: compared with a studio's own HDR10 version of a film, they brought the picture closer (*Dolby Vision: apply the trims when adjusting to an HDR display*, Expert, on by default). Where Hades converts Dolby Vision to SDR, the trims for SDR are off by default, because there they took the darkest parts further away from the studios' own SDR versions (*Dolby Vision: apply the trims when converting to SDR*, Expert). Neither applies while *Dolby Vision: ignore the studio's fine-tuning (trims)* is on. Native Dolby Vision is not affected: the TV applies the trims itself.

### Your TV over the network

**What it does.** Since 3.1. Hades connects to your television over the home network and does what you would do with its remote: the picture mode and the panel brightness that you want for SDR, for HDR and for Dolby Vision are put when a film of that kind starts, and given back when it ends. It can also turn the television on and off with the PC, change it to the input of the PC, and take the volume keys. All of it is off until you choose it. Since 3.1.1, an LG or a Sony also turns off its panel when you [turn off the screen](#music-with-the-screen-off) from Hades.

**You would want it** if you go to the menu of the TV for films in the dark and again for the news in the morning. Or if your graphics card has no HDMI-CEC, as NVIDIA's, and you turn the TV on and off by hand.

**Connecting.** *Settings > System > TV > Connect a TV.* Hades looks for the ones in your home and you choose yours. An LG asks you on its screen whether Hades may connect. A TCL, a Hisense or another one with Google TV shows a code that you write. A Samsung, a Sony and one with Roku need one of their own settings turned on first, and Hades tells you which. Connecting changes nothing in the television.

**What each one allows** depends on its maker:

| TV | Picture | Power | Input | Volume |
| --- | --- | --- | --- | --- |
| LG (webOS) | Picture mode, panel brightness (OLED pixel brightness), contrast, black level, color and sharpness, and in HDR its peak brightness and tone mapping where it lets them be changed. Recent ones ask for the [code of IP Control](#the-code-of-an-lg) | Yes | Yes | Yes |
| Samsung (with IP Remote) | Picture mode, panel brightness, contrast, black level, color, sharpness, peak brightness and tone mapping, where it has them | Yes | Yes | Yes |
| Sony (Bravia) | Picture mode, panel brightness, contrast, color, sharpness and peak brightness, where it has them | Yes | Yes | Yes |
| TCL, Hisense, Philips and others, with Google TV or Android TV | No: they have no way for it | Yes | Yes, but it does not say which one it shows | Yes |
| TCL, Hisense and others, with Roku inside | No | Yes | Yes | Yes |

A Hisense with VIDAA, and any other television, has no control over the network that Hades can use. [HDMI-CEC](#hdmi-cec) turns many of them on and off with the PC, where the graphics card has it.

<a id="the-code-of-an-lg"></a>**The code of an LG.** LG closed the way that programs used to change the picture. Its own IP Control still does it, with a code of 8 characters that the television makes: open *Support > IP Control Settings* in the television, turn on *Network IP Control*, generate the code, and write it in *IP Control code*. With it, Hades offers the picture modes that have a name there: Vivid, Standard, Eco, Cinema, Sports, Game and Filmmaker. A television in any other mode, such as Cinema Home or an Expert one, is left in it, because there would be no way back.

**Its controls.** *TV controls* opens a panel at one side of the film, so you see what each control does. While a film plays it is also in the picture settings and in the sound settings of the player. It shows only what your television answers to. What you change goes back by itself after 15 seconds, unless you say *Keep changes* or *Use for all films of this type*. The same controls are in [Hades in your browser](#hades-in-your-browser), for a phone that may change the picture.

**What it does with care:**

- **What is yours stays yours.** Before it changes anything, Hades writes down what was there. When the film ends it looks again, and gives back only what it put itself: what you changed meanwhile with the remote stays. If the player stops, the power fails or the network is down in the middle of a film, it gives it back the next time.
- **The film never waits.** Hades talks to the television apart from the player. If the television does not answer, the film starts just the same.
- **Only your television, and only your PC.** The picture is changed only while the television shows this PC. It is turned off only when you turn off the PC or put it to sleep, and not if somebody is watching something else on it. If this PC is connected to another display, nothing is done by itself.
- **Never** its service menus, its factory calibration, its energy saving or its updates.
- **Nothing leaves your home,** and its key is kept where only the system reads it: it is in no log and in no report.

**Status.** Checked against televisions made of software that answer as each maker's documents, or the people who use them, say they do. Not tried with a real television yet ([what has been tested](tested.md)).

### Projector control over the network

**What it does.** For a home-cinema projector on your network, Hades selects its lens memory by the shape of the picture (on a JVC, its anamorphic mode too) and its picture mode by the kind of signal, and keeps the player controls inside the picture of a scope film. For a wide screen with constant image height, up to three lens memories (narrower pictures, wide pictures from 2.10:1, and the widest from a shape you set) are chosen by the shape of the picture without its black bars: from the Dolby Vision level 5 of the video where it has one, otherwise measured on the picture as *Subtitles in films with black bars* does. At the start of a video the lens moves after 2 seconds; in the middle of a video only when a new shape lasts (10 seconds by default), so an IMAX scene moves it once and not back and forth; when the video ends it goes back to the memory of the menus. A picture mode can be set for SDR, HDR10 and HDR10+, HLG, Dolby Vision and 3D, sent once when that signal starts: a mode that you then choose with the projector's remote stays until the signal changes. In 3D the lens does not move.

**The menus and SDR in BT.2020.** The menus can have a picture mode of their own (a user mode in Rec.709 or DCI, say), apart from the one of the videos (a user mode in BT.2020 for HDR that Hades maps to SDR in BT.2020): *Picture mode for the menus*, *Picture mode for SDR in BT.2020*, and *for SDR in DCI-P3*. Each takes the mode for SDR video until you set it, so nothing changes for anyone who does not. A paused video with its controls shown is still the video, and the next video of a playlist does not bring the mode of the menus in between.

**The anamorphic mode of a JVC.** With an anamorphic lens, each shape can have an anamorphic mode as well as a lens memory, or instead of one: Off, A, B, C or D, as the projector names them (A or C for a scope film, B or D for a 16:9 picture through a lens that stays in place, C and D for the DCR lens of Panamorph). It follows the shape with the same waits as the lens, and is sent after the lens memory, because a lens memory of a JVC holds an anamorphic mode of its own. The command is the one in JVC's External Command Communication Specification. Sony and Epson have no such command in Hades: their anamorphic settings stay on their own remote or in their lens memories.

**The player controls inside a scope picture.** When the projector zooms or stretches the 16:9 picture for a scope film, what Kodi draws above and below the film is off the screen. While the projector shows a scope picture, Hades keeps the player controls, the seek bar, the clock, the notices and the subtitles inside the picture of the film, in a band of 2.40:1 (or of the film's own shape, where it is wider). *Player controls inside a scope picture* can also keep them there always while a video plays, for a projector that you zoom by hand, with no projector control at all.

**The projector's own controls** (since 3.0). *Projector controls* opens a panel at one side of the film, so you see on the screen what each one does: the light or the laser, the aperture, the gamma, the color, the lens memories, and the hours of the lamp or laser. It shows only what your projector answers to, and what it says of the signal that it receives, which tells you whether something in between changes what Hades sends. When the projector does not take a value, the control goes back and says why. The same controls are in [Hades in your browser](#hades-in-your-browser). Moving the lens during a film and turning the projector off are asked first.

<p align="center">
  <img alt="The controls of a projector in a panel at one side of the film: the light, the laser power, the dynamic light control, the picture mode and the hours of its light" src="images/projector.jpg" width="760">
  <br><sub>The controls of the projector over the film, here with a simulator of a JVC projector. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>.</sub>
</p>

**By the kind of film, by itself.** In the panel, each kind of signal can have its own light, aperture, gamma or color, as it can have its picture mode: more light for HDR than for SDR, for example. What you leave alone stays as the projector has it.

**On and off with the PC** (JVC and Epson, both off by default). *Turn on with the PC* and *Turn off with the PC* do what they say, and a restart changes nothing. If somebody else had turned the projector on, Hades asks on the TV before it turns it off. *Light source hours reminder* tells you every 500 hours, and near the limit that you write from its manual.

**3D that the projector is not told of.** Some 3D goes out as an ordinary picture, and the projector shows the two halves until somebody switches it to 3D: side by side at 2160p on a projector that takes 3D only up to 1080p, or at a 48 Hz it does not announce. On a JVC that has the command (the documents of 2015, 2018 and 2025 have it; those of 2024, for the NZ700 and NZ500, do not), *Switch the projector to 3D* (on) does it: before the picture mode, once the signal has lasted as long as every other change needs, and read back afterwards, because the projector may accept the command and not follow it. What it had comes back when the film ends, when Hades closes, before the projector is turned off, or at the next start if the power went out in between; if you had set 3D yourself, or set it back to 2D, it is left alone. The first film for which this matters asks whether to keep 2160p, with the size that each eye gets at 1080p and at 2160p, once for each display.

JVC D-ILA (NZ, NX, NP, N, X, RS and V series), Sony ADCP (VPL-XW, and the VPL-VW models that have it), Sony SDCP (VPL-VW) and Epson ESC/VP.net. Hades connects only to the IP address that you write, never listens, and sends nothing while the setting is Off; an address outside a home network needs your confirmation. The password is kept like the password of Kodi's web server and is never written to the log. A projector that is off or warming up gets nothing until it is on, and a problem gives one notice, not one per try.

**Where.** *Settings > System > Projector* (Advanced, off by default): the projector, its address and password, *Test the connection* (its model and whether it is on), the lens memories and anamorphic modes, the picture modes, *Switch the projector to 3D* (on a JVC), and *Player controls inside a scope picture*. *Projector controls* is there from the Standard level on, and in the video settings of the player. While it is on, the System page of the player information shows what was selected ("JVC: memory 2 + A for 2.39:1 (measured), mode Natural", with the anamorphic mode after the number of the memory) or what stands in the way, and `kodi.log` has every command and every answer, without the password.

**Status.** On JVC projectors, users have seen the picture modes, the anamorphic mode by the shape of the picture, the picture modes of the menus and the controls inside a scope picture working. Sony, Epson, the lens memories, the switch to 3D and the projector's own controls have been checked only against simulators of their protocols ([what has been tested](tested.md)).

### HDR10, HDR10+ and HLG sent as Dolby Vision

**What it does.** For a TV that takes Dolby Vision but not HDR10+, an HDR10+ video can be sent as Dolby Vision, with metadata made from its HDR10+ data; and, if you prefer Dolby Vision, also to a TV that takes both, where the video's own HDR10+ is the more faithful picture. An HDR10 video can be sent as Dolby Vision with metadata that Hades measures from the picture as it plays. An HLG video can be sent as Dolby Vision, with its picture converted to PQ as ITU-R BT.2100 describes. Each is off by default, and each changes the picture on purpose: the TV then shows it with its Dolby Vision processing. These are not the studio's metadata. Where an output cannot send HDR10 or HLG at all but can carry Dolby Vision (as the HDMI of some Intel graphics), Hades does it on its own, so that the video keeps its HDR instead of being mapped to SDR.

**Where.** *Play HDR10+ videos as Dolby Vision*, *Play HDR10 videos as Dolby Vision (measured)*, *HLG as Dolby Vision*.

### HDR converted to SDR

**What it does.** On a display without HDR, Dolby Vision and HDR videos are mapped to SDR with the reference method of ITU-R BT.2390: everything the display can show goes out as it was mastered, and only what is brighter is squeezed in. You can say what kind of display the SDR is made for: a reference display (white at 203 nits), a bright room (300 nits), a projector (100 nits), or Custom, with the white and the gamma of your own display. If you preferred the look of before 1.0, with darker middle tones and a little more detail in the brightest highlights, choose "BT.2390, libplacebo's knee" as the tone mapping method of the video. Dolby Vision on a projector (100 nits) has a curve of its own since 3.0, which came closer to studios' own SDR versions of their films: it opens up the middle tones and the highlights without darkening the shadows. For a projector or a TV that takes SDR in a wider gamut, *HDR to SDR: output gamut* sends that SDR in BT.2020 or DCI-P3, the video mapped into it and the menus converted to match (Expert, BT.709 by default).

**Where.** *HDR to SDR: target display*. Reference by default. It applies to HDR10, HDR10+ and HLG as well, with the knee of the ITU-R report or a Custom display. Measured with the software bridge. A profile that still has Kodi's tone mapping method "Off", which left HDR washed out on a display without HDR, is switched to "Reference (BT.2390)" once.

**HDR10 mapped scene by scene**, a dynamic tone mapping for HDR10 (*System > HDR > HDR10 and HDR10+ for your display*, Expert, off). Where Hades maps an HDR10 video itself (to SDR, or adapted to a projector), it can measure each scene as it plays and map it by its own brightest and average light, as it does for Dolby Vision, instead of by the one brightness of the whole film. A dark scene keeps more of its highlights, and the mapping changes slowly within a scene, so the picture does not pump.

### Videos with both Dolby Vision and HDR10+

**What it does.** Some videos carry both. This chooses which one goes out on a display that takes the two.

**Where.** *Settings > System > Dolby Vision > Videos with both Dolby Vision and HDR10+*: Dolby Vision by default, or HDR10+. It also chooses between two video streams of one picture in a file, one with Dolby Vision and one with HDR10+. For one video, *Dolby Vision output (this video)* can choose either.

### Raise near-black tones, and brighter than mastered

**What they do.** Choices for experts that change the picture, so their names say "not the most faithful". *Raise near-black tones (Dolby Vision, not the most faithful)* raises the darkest shades of standard Dolby Vision in the signal itself, for TVs that crush them; black itself, the black bars and everything brighter are sent exactly as before (issue #37). *Brighter than mastered (not the most faithful)* takes scenes mastered below the display's peak up toward it where the player maps Dolby Vision (Low-Latency, and Dolby Vision shown as HDR10 mapped to the display), the highlights or the mid-tones too, and two settings choose where it starts and how much it rises. *Brighter than mastered, standard Dolby Vision (not the most faithful)* does the same in standard Dolby Vision, in the picture and in the metadata together, never above the peak of the display the film was mastered on.

**Where.** *Settings > System > Dolby Vision* (*Brighter than mastered* and its two settings) and *Settings > System > Dolby Vision > Dolby Vision engine* (the other two), Expert, off.

### Picture profiles

**What it does.** A profile gives some settings of the picture values of their own for the videos it is for, chosen by their format, the peak of the display they were mastered on, and the display they play on: for example another tone mapping curve, or *Brighter than mastered* only for films mastered above 1000 cd/m², or only on your projector. Since 3.0 a profile can be for SDR videos too, and set the bands, the color edges, the sharpness and how a 4:3 video fills the screen. The first profile in the list that a video meets applies; the player information and `kodi.log` say which. A profile can also be chosen by hand for one film (*Picture profile* in the video settings of the player), and is then remembered for it. The editor exports the profiles to a file, imports them and undoes the last import.

**Which videos.** Open *Edit picture profiles* and select a profile after adding it. You can match the width and height of the decoded picture separately, its initial playback rate and whether the video is progressive or interlaced. Leave a condition at *Any* to ignore it. For instance, choose a width of 3840 and leave the height at *Any* to include both 3840x2160 and 3840x1600. Put a more specific profile before a more general one if you want it to win.

*Shown in* takes a profile only for videos shown in 3D, or only for all the others. A projector is much dimmer through 3D glasses, so a profile for 3D can have its own brightness, midtones, curve or sharpness. A 3D film watched in 2D counts as 2D. This is the one condition that follows the film: change from 3D to 2D in the middle of it, and the profile changes too.

The rate is the one Kodi first gives the video renderer. When Kodi detects interlacing and presents 25 frames per second as 50, choose 50. For 29.97 presented as 59.94, choose 59.94. The display can refresh at another rate. A condition that needs an unknown value cannot match. Later changes in the picture or its timing do not switch profiles; only 3D does.

**For one film.** *Picture profile (this video)* in the player's video settings takes priority. *None* uses the saved settings and *Automatic* goes back to the rules. When different profiles share a name, the menu numbers the choices. The player remembers which one you picked even if you move it. Editing or removing that particular rule returns the film to automatic selection. Earlier choices saved by name still use the first match. The picture changes as soon as you choose, also where Hades maps it to your display.

**For one folder.** *Picture profile (this folder)*, in the same place, gives a profile to all the videos of the folder of the one that plays: a series, or a folder of old films. It counts for the videos in that folder, not in the folders inside it. What you choose for one video wins over its folder, and the folder wins over the conditions of the profiles. *Use the folder setting or automatic selection* in the list of the video goes back to that order. The list is there for videos on a disk of this system or on a network share (SMB or NFS), not for streams or the videos of add-ons.

**Comparing two.** *Compare two picture profiles*, below it, asks for a first and a second one (*None* is also in the list) and goes back to the video. OK switches between them, and a corner of the screen shows both names with the current one highlighted. Press Back to finish: leave the video as it was, keep one of the two for this film, or go on comparing. Nothing is saved until you keep one. If you pause, stop, open another film or leave the full screen, or if the display goes to sleep or is unplugged, the video has the profile it had before. When two profiles give the same picture with this video, because what they change is not used in the way it goes out, Hades says so instead of comparing them.

**Moving profiles.** Lists without the new conditions still use the previous file format. A list that uses any new condition, has a profile for SDR videos or sets one of the settings added in 3.0 requires Hades 3.0 or later. Older versions decline that whole file.

**Where.** *Settings > System > Dolby Vision > Picture profiles*, Expert, off.

### Tone mapping v4.0

**What it does.** Dolby Vision data has an older (2.9) and a newer (4.0) tone-mapping part. TVs with newer processing use the 4.0 part. Hades can add a neutral 4.0 part where a video has none, or leave it out for a TV that shows a wrong picture with it. This changes what the TV makes of the picture.

**Where.** *Dolby Vision: new tone mapping (v4.0)*, Expert. If your TV states its peak brightness wrongly, *Tone mapping v4.0: set the TV's peak manually* fixes what the automatic choices decide.

## HDR and the signal

### The refresh rate that Kodi would choose

**What it does.** Dolby Vision never changes the refresh rate that Kodi would choose. Progressive video gets its exact rate: 25 fps at 25 Hz, 29.97 fps at 29.97 Hz. On NVIDIA, the modes at exactly 24, 30, 60 and 120 Hz that the driver did not offer are added. With *Allow whole-number multiples of the frame rate (e.g. 24 fps at 120 Hz)*, 24 fps can play at 120 Hz without a change of mode.

### A 48 Hz mode that the display does not announce

**What it does.** A video of 47.952 or 48 frames a second, on a display that announces no 48 Hz mode at the size Kodi chooses, gets one made of a mode of the display's own, instead of a mode where some pictures stay on screen longer than others. Two forms are tried: the display's 60 Hz mode at four fifths of its clock, which needs less of the cable and the display, where its EDID allows it, and then its 24 Hz mode at twice its clock (the 48 Hz mode of CTA-861). It is for 2D video, and for 3D side by side or top and bottom on a display that is switched to 3D with its remote. The first time on a display, at a size and in SDR or HDR, Kodi asks whether the picture is right, and goes back to its own choice after 15 seconds without an answer; the answer is kept for that display. Native Dolby Vision is not sent at 48 Hz, and the driver of the GeForce GTX 900 and 10 takes only the modes that a display announces, so nothing changes there.

**Where.** *Settings > System > Display > Try 48 Hz on this display*, with the whitelist, Expert, off.

### A picture scrambled at 24, 25 and 50 Hz

**What it does.** Some computers make their HDMI port from DisplayPort, with a converter inside, and some of those converters scramble the picture at 24, 25 and 50 Hz while 30 and 60 are right. With this setting on, those rates go out with the same picture and the same number of pictures a second, in the shorter lines of 30 and 60 Hz.

**You would want it** if films come out as noise and the menus at 60 Hz do not. People described it on the Mac mini of 2018. Native Dolby Vision keeps its own lines, those of the standard.

**Where.** *Settings > System > Display > Fix a scrambled picture at 24, 25 and 50 Hz*, Expert, off by default, shown where the display is on a DisplayPort connector. Since 3.1. Nobody has tried it on such a computer yet.

### HDR10+

**What it does.** Sends HDR10+ with the metadata of each frame, where the graphics driver can send it. Where it cannot, the video goes out as HDR10. Nothing to set.

### Color depth and format

**What it does.** At 4K above 30 Hz, an HDMI 2.0 link carries RGB at only 8 bits, so HDR would lose two bits. Hades sends HDR in a format that carries 10 or more (YCbCr). On NVIDIA, 10-bit video goes out through the 16-bit path, without banding. *Colour format* and *Maximum bit depth* choose these by hand where the driver allows it, and a depth that another program left on the output is put back when Hades starts. Both at Expert level, Automatic by default.

### HDR above 8 bits on NVIDIA

**What it does.** Where an NVIDIA card would send HDR over HDMI in RGB at only 8 bits (the GeForce GTX 10, GTX 16 and RTX 20 cards, the TITAN V, and newer cards at 3840x2160 and 50 or 60 Hz without an HDMI 2.1 link), Hades sends it as YCbCr 4:2:2 at 12 bits (10 on the GTX 10 cards and the TITAN V), at the same link speed: less banding, and all the color detail of the video. If the TV does not lock onto it, that mode goes back to 8 bits by itself.

**Where.** *HDR above 8 bits when RGB is limited to 8 (NVIDIA)*, Expert, on by default. Seen working by users at 10 bits on a GeForce GTX 1060, and in YCbCr 4:2:2 at 12 bits on a GeForce GTX 1650 and a Quadro RTX 4000.

### HDR10 for the menus

**What it does.** Keeps the TV in HDR10 while the menus are on screen, so an HDR10 or HDR10+ video starts, and goes back to the menus, without the TV switching its picture mode. Any other video makes the TV switch at its start and again at its end. The menus go out at a fixed brightness, the white of *Menu and subtitle brightness in HDR*, and the TV shows them in its HDR picture mode, which may look different from its SDR one.

**Where.** *Settings > System > HDR > HDR10 for the menus*, Advanced, off.

### SDR videos in HDR10

**What it does.** For a TV with HDR10 and without Dolby Vision, since 3.0. An SDR video goes out in HDR10, either as it was mastered or with its brighter tones taken up toward your TV's peak, on the same curve as *SDR videos expanded to HDR* and *Brighter than mastered*. The menus and the subtitles over it keep their brightness. The refresh rate is the one that Kodi chooses for the video, as before. It is a matter of taste: a film in SDR was made to be seen in SDR, so SDR stays the most faithful, and that is why this is off.

**You would notice** the TV switching to its HDR picture mode for an SDR video, and, with *Highlights* or *Highlights and mid-tones*, brighter lights.

**Where.** *Settings > System > HDR > SDR videos in HDR10 (not the most faithful)*, Expert, off. The player information (key O) says *HDR10 (PQ), from SDR*, or *SDR > HDR10, brighter*. How it is done and what it does not cover: [how-it-works.md](how-it-works.md#sdr-videos-in-hdr10).

### HDR in 4:2:2 at 12 bits on Intel and AMD

**What it does.** At 3840x2160 and 50 or 60 Hz, Intel graphics and some AMD graphics (such as those of the Ryzen 7000 series) sent HDR in YCbCr 4:2:0, which halves the color detail of the menus and subtitles drawn over the video. Hades now sends HDR10, HLG and HDR10+ there as YCbCr 4:2:2 at 12 bits, inside the same signal that carries Dolby Vision, where the TV takes 4:2:2. The video arrives exactly as decoded, and the text over it keeps its color edges. The same goes for films at 24 Hz where the graphics or the display carry less than HDMI 2.0 (Intel HD and UHD 600 graphics, among others), which sent HDR in RGB at only 8 bits. Since 3.1.1, where the cable carries only 8 bits, the HDR10 that Hades makes goes the same way: Dolby Vision on a TV without it, and *SDR videos in HDR10*.

**You would notice** sharper color at the edges of subtitles and menus over an HDR video at 50 or 60 Hz, and smoother skies and shadows in films on those Intel graphics.

**Where.** *Settings > System > HDR > HDR in 4:2:2 at 12 bits over HDMI 2.0*, Advanced, on by default, shown only where the driver offers it. If the graphics cannot keep up, Hades goes back to the ordinary output by itself.

### The output after Dolby Vision

**What it does.** Native Dolby Vision changes how the graphics drive the TV (depth, color format, range and more). When the video ends, Hades puts back everything that it changed, checks that the driver took it, and uses the color settings that you have at that moment, also if you changed them during the video. It also tells the TV that Dolby Vision ended, because some TVs otherwise stay in it with a black screen. If Kodi stops during Dolby Vision, the next start puts the output back. Nothing to set.

### Dolby Vision on more graphics and connections

**What it does.** Native Dolby Vision on the newest Ryzen processors (display hardware DCN 4.2 and 4.2B), checked by reading the display pipe back each time it starts, and through a passive DisplayPort adapter (DP++) that identifies itself as HDMI, on Intel and AMD graphics (NVIDIA already did). An adapter that does not say HDMI gets no Dolby Vision, on NVIDIA too. The Radeon RX 400 and RX 500 cards send Dolby Vision by themselves since 3.0, after a check of about 20 seconds at the first start with a Dolby Vision TV and after each update, which a notice announces, and the RX Vega, RX Vega M and Radeon VII cards since 3.1, after the same check. Both are the setting *Dolby Vision on this Radeon*. The older Intel HD and UHD 6xx graphics can send HDR over HDMI with *HDR over HDMI on Intel graphics*, an expert setting. Each is shown only on that graphics and kept in the boot menus. *Check the Dolby Vision output* (*Settings > LibreELEC > System > Check picture and sound*) measures whether an AMD or Intel graphics card sends the Dolby Vision picture unchanged, and says which color of the output changes; where it finds a card not exact, Hades uses neither native Dolby Vision nor HDR in 4:2:2 at 12 bits on that output. The check was run by a user on an RX 550 (issue #20).

### Dolby Vision through a DisplayPort-to-HDMI converter

**What it does.** The HDMI socket of many mini PCs and NUCs is behind a converter that Linux treats as a DisplayPort output, and so is the HDMI socket of a USB-C hub or adapter, which is how a Chromebook reaches a TV. Most converters do not carry Dolby Vision. Hades uses one only where it was seen working, unless you tell it to try. The converter is found by asking the port itself, so a hub or adapter is offered too, and the kernel log names the converter.

Since 2.0, AMD graphics (Radeon RX 5000 and newer, and Ryzen processors with Vega graphics and newer) send Dolby Vision through a DisplayPort to HDMI adapter, a USB-C hub or dock, or the converter of a mini PC, with the picture untouched; a converter that changes or compresses the picture is not used. On Intel graphics, an adapter that can do HDMI 2.1 is no longer ruled out for that alone, and since 3.1.1 not with an HDMI 2.1 display either: on processors up to the 10th generation the adapter chooses its own link, as on AMD, and on newer ones Hades puts it in the HDMI 2.0 link for Dolby Vision, which has room for it up to 4K60, and back in HDMI 2.1 after it. Since 3.1, NVIDIA GeForce RTX 40 and RTX 50 cards can do it too; nobody has tried it yet, so there it waits for your Yes in the test, or for *On*. Two versions of the Chrontel CH7218, a converter inside many adapters, are used by themselves since 3.1: firmware 112.54 on AMD graphics, and 136.13 on AMD and Intel graphics. Any other one waits for your Yes.

Since 3.1 a TV input that takes Dolby Vision only as Low-Latency has it through a converter too: Hades maps the picture to the TV, as over HDMI, and sends it as RGB with 8 bits for each color. Turn on *Dolby Vision for TVs in game mode (Low-Latency)* first, then try it with the same test, which plays the form that your TV takes. Each form has an answer of its own. The HDMI 1.4b signaling does not go through a converter, and the player information says so.

**Where.** *Settings > System > Dolby Vision > Dolby Vision through a display converter*, Expert, Automatic by default, shown only where such a converter is behind the port. *On* tries any converter, also the converter chip behind the HDMI socket of NUC7 and NUC8 boards and of other PCs with Intel graphics of 2015 to 2020, and a USB-C to HDMI cable whose converter does not identify itself; on NUC7 and NUC8 boards with a MegaChips MCDP2800, Dolby Vision goes out up to 4K at 30 Hz. *Test Dolby Vision through this converter* plays a test pattern and asks whether you see it: if the screen stays black, do nothing, and everything goes back by itself after 15 seconds. A Yes is remembered for that converter and that display, and *Automatic* then uses it.

### SDR videos in wide colors

**What it does.** A few SDR videos (some Ultra HD Blu-rays and streams) are made in the wider colors of BT.2020. Kodi converts them to the ordinary colors of BT.709 and clips what lies outside. With *Keep the wide colours of SDR videos (BT.2020)* on, on a display whose EDID says that it takes BT.2020, they go out as they are, and the menus and subtitles are converted to match so that they keep their usual colors. The ordinary conversion to BT.709 keeps the grays and the black of the video.

**Where.** *Settings > System > HDR > Keep the wide colours of SDR videos (BT.2020)*, Advanced, off.

### Upscalers

**What it does.** When a video is smaller than your screen (1080p on a 4K TV, a DVD on a 1080p one), Kodi scales it up with a filter. An upscaler redraws it instead and rebuilds edges and fine lines: RAVU is the lightest, FSRCNNX 8 gives more detail, and FSRCNNX 16 the most and needs a strong graphics card. Measured against Kodi's Lanczos 3, they come closer to the original picture by 0.1 to 1.3 dB, 0.3 to 3.4 dB and 0.4 to 4.7 dB. AiUpscale (film) and AiUpscale (animation) ask a little less of the graphics card than FSRCNNX 16 and come closer than it to the original on animation and on SDR film (+1.1 dB and +3.9 to +4.1 dB against Lanczos 3), a little less close on HDR10 (+3.3 to +3.4 dB); the animation one is made for drawn lines. Since 2.0, two more are made for animation alone: ArtCNN, which overshoots hard edges the least, and ACNet, the closest to the original on animation made smaller with a bicubic filter (+1.19 dB against Lanczos 3). They change the picture, so they are off unless you choose one. RAVU and FSRCNNX 16 also draw Dolby Vision, native or converted to HDR10 or SDR, where it is drawn larger than it is, and on Dolby Vision animation only FSRCNNX 16 does: measured on Dolby Vision pictures, the others took the picture further from the original than the usual scaling. If the graphics cannot keep up, the upscaler turns itself off for that video and a message tells you. The upscaler is chosen for the largest size at which the video is drawn, so it stays on while a skin shows the video in a small window.

**Where.** *Settings > Player > Videos*, Expert: *Upscaler for videos of 1080p and above*, *Upscaler for videos below 1080p*, *Upscaler for videos above 30 frames per second* for 50 and 60 fps videos, and *Upscaler for animation* for the videos whose genre says Animation or Anime, or that are in the *Animation folder*. A change applies at once. Or, while a video plays, the button of the Video page of the player information (O): it names the upscaler of the videos like the one that plays and changes it, for all of them (OK on the button, or on the Video tab).

### Color edges, smooth gradients and sharpness

**What it does.** Most videos keep their color at half the resolution of their brightness. Where Kodi draws a video itself (SDR, HDR10 and HLG), Hades now puts the color where the video places it and fills it in with a sharper filter: color edges, red text on black for example, are cleaner and no longer slightly shifted. Measured against masters with full color, the color error goes down by 13 % on animation and 26 % on film. Where Hades maps or upscales a picture into 8 bits (an SDR screen, a laptop panel), it also adds a fine noise instead of rounding, so skies and fades show no steps.

Since 3.0, four more things, none of which touches native Dolby Vision:

- **Cleaner colour edges.** The faint line of another color that a sharp filter leaves along a saturated object or text is taken out. Fabrics, textures and thin colored lines stay as sharp as they were. On by default.
- **Smooth bands in 8-bit SDR.** Skies, fog and dark walls of ordinary videos often show steps, more so at a low bit rate. Hades finds those flat areas and fills in the values between the steps, never more than half a step away from what the video carries. Automatic by default.
- **Sharpness.** For those who want the fine detail stronger. It works at the size of the screen, puts no halos around edges and leaves grain alone. Off by default: with a video of the size of the screen, it moves away from the original.
- **Non-linear stretch.** For 4:3 shows on a wide screen: the middle keeps a more natural shape and the sides stretch more. Off by default.

**Where.** Nothing to set for the color, the edges and the bands. To compare: *Settings > Player > Videos*, *Reduce banding in 8-bit SDR videos* (Advanced) and *Cleaner colour edges* (Expert). *Sharpness* and *Non-linear stretch* are in the video settings of the player, for the video that plays, and *Display 4:3 videos as* is in *Settings > Player > Videos*. A picture profile can set all of them. The Video page of the player information (O) says what the picture has, or why not. If the graphics cannot keep up, Hades takes them back by itself for that video, one at a time, and `kodi.log` says so.

### Calibrate the display with a color meter

**What it does.** A color meter is a small USB device that reads the light of a screen. Plug one into the PC and Hades offers to calibrate the display with it (since 3.0): it shows colors, reads what the display really gives, works out the correction and puts it in place. There is no other computer, no other program and no file to copy, and you do not need to know anything about calibrating.

**You would want it** if you have one of these meters, or somebody can lend you one for an evening. Most displays come out of the box with whites a little blue or red and with colors that are not those of the film.

**How it goes.** Each step is a window with one question, in plain words:

1. Put the meter on the square that Hades shows. The window has what it reads, live, and says when its readings agree.
2. Hades checks that the meter sees the display well and that the room is dark enough. Nothing changes yet.
3. Say what kind of display it is, in the words of its box: OLED, QLED, Mini-LED and so on. Each kind makes its light in its own way, and the meter reads better when it knows. *I do not know* is an answer too: it goes on, and the colors may come out a little less exact.
4. Choose SDR or HDR. Each has a correction of its own.
5. Choose how much, with the time that each takes on your display: only measure, correct the grays, or all of it.
6. Leave it. There are only colors on the screen while it reads. Any button makes a pause.
7. See the result: how far off the colors were and how far off they are now, measured with colors that the correction was not made from, and a picture with one half as it was and the other corrected. Then keep it, or leave everything as it was.

**On the TV, on a phone, or on both.** The same steps are on [the page in your browser](#hades-in-your-browser), under *Picture*. When the guide opens on the TV it opens there as well, and you go on with whichever is at hand, so you can sit by the screen with the phone while the meter reads. The page also takes a correction file for your meter and keeps the report on the phone. A guest cannot do any of this, nor can a phone that may only use the remote control.

**If it does not come out better, nothing is kept,** and Hades says so. What there was before is written down first, so one button puts it back, today or next month. If the meter is unplugged, the PC is turned off or anything fails in the middle, the picture is the one that you had.

**The meters.** i1Display Pro, ColorMunki Display and the Calibrite ColorChecker Display family; Spyder3, Spyder4, Spyder5, SpyderX, SpyderX2 and Spyder 2024; ColorHug and ColorHug2. The i1Displays ask for a code before they read. The codes come with ArgyllCMS, a free program, and Hades has none of them: the first time, it asks whether to bring them from Debian, which publishes it, or takes them from the same file if you give it from [the page in your browser](#hades-in-your-browser). The Spyder3, Spyder4 and Spyder5 take longer than the others: the check of the meter alone lasts about two minutes, the first of them with a black screen. The brightness that a Spyder4 or a Spyder5 reads is a little less exact.

**With a Spyder3.** It was made for the displays of its time, and the color that it says depends on the display that it looks at. What it does see is whether all the grays have the same tint and how bright each one is, so that is what Hades corrects with it: the grays take the tint of your display's white, and shadows and lights go where they should. The white hardly changes, and the colors stay as they are. It takes between 10 and 20 minutes. With a correction file (`.ccmx`) made for a Spyder3 and a display like yours, given from [the page in your browser](#hades-in-your-browser), it corrects everything, as the others do.

**Where it does not act.** Native Dolby Vision goes out bit for bit and the TV makes that picture, so nothing of this touches it. HDR is corrected where Hades adapts it to your display (*Adapt HDR10 and HDR10+ to my display*, Dolby Vision adapted to it, Dolby Vision Low-Latency); if that is off, the guide offers to turn it on with what it measured. The correction is made for the picture mode that the TV has: if you change that mode, measure again.

**Where.** It opens by itself when you plug a meter in, unless something plays, and it is always in *Settings > System > Picture calibration > Calibrate with a colour meter*. *Save a report* writes what was read, for you or for somebody who helps you: it has the make and model of the display and of the meter, no serial number and nothing about you, and it is sent to nobody. No program for the meter runs unless you are using one. How it is done, and how far it is from the truth: [Calibrating with a color meter](how-it-works.md#calibrating-with-a-color-meter).

### A 3D LUT for each display

**What it does.** A calibration program (Calman, ColourSpace, DisplayCAL, madVR) measures a display in one picture mode and writes a 3D LUT that corrects its colors, or a 1D LUT, the curves that a calibration loads into the video card (the `.cal` of DisplayCAL and ArgyllCMS, or a `.cube` of `LUT_1D_SIZE`, alone or before a 3D LUT). Hades applies it as the last step of the color of the video, after the tone mapping and before the picture is turned into the codes that go out: a LUT for SDR on SDR videos, whether Kodi draws them or Hades does with an upscaler, and on HDR and Dolby Vision mapped to SDR (a projector, a display without HDR, *Play HDR videos as SDR*); a LUT for HDR on HDR10 and HDR10+ adapted to the display, Dolby Vision adapted to it, and Dolby Vision Low-Latency. Never on native Dolby Vision that the TV maps, nor on HDR that the display maps itself, whose own mapping comes after the LUT and changes with each film. Each display keeps its own LUTs, by the make and model in its EDID, so the LUT of a projector is never applied to the TV. A file made for another kind of picture (a LUT for PQ in the SDR place, for example) is refused with a notice. If the graphics cannot apply it, the picture goes out without it and Hades says so; it is never left out in silence.

**Where.** *Settings > System > Picture calibration > 3D LUT (display calibration)*, Expert, off by default: the LUT for SDR and the LUT for HDR on this display (`.cube`, `.3dl`, madVR's `.3dlut`, a `.cal` or, since 3.0, a `.clf`), the range of a `.cube` or `.3dl`, and the gamut that the SDR LUT was made for. The Video page of the player information names the LUT in use, or why it is not applied, and `kodi.log` says each file read and each decision. The menus and subtitles are not corrected, as in Kodi's own color management. The videos of the DRM PRIME decoder (hidden and off in LibreELEC Hades) go out without a pass that could apply it: the player information says so, and Hades asks once whether to turn that decoder off. See [how-it-works.md](how-it-works.md#a-3d-lut-of-the-display).

<a id="the-picture-by-hand"></a>

### Manual adjustments

**What it does.** Fine controls for the picture, in two groups that do not mix. *Display correction* corrects the display you have, for every film: its black, white and gamma, the red, green and blue of its bright and its dark parts, and the temperature and tint of its white, in finer steps than the menu of a TV has; a table of grays and a 3D LUT at once; and its own colors, for a display that was measured. Each display keeps its own, by the make and model in its EDID. *Film adjustments* changes the film to your taste: where the highlights start to be compressed, how bright they are and how much of their color they keep, the midtones, the shadows, how fast the picture follows a scene that gets brighter or dimmer, the maximum light that the film is taken to have, saturation and hue (all colors, or each of six), and a curve of your own. These can be given by a [picture profile](#picture-profiles), so they can be only for some films.

**You would want it** when a projector shows its darkest parts too dark or its whites a little blue, when you measured your display and want its own numbers used, or when you like a film with a little more light in the faces.

**Nothing changes until you change it.** Every value starts at its center, which is the most faithful picture that Hades makes. With all of them there, the picture that goes out is the same, byte for byte, and nothing more is drawn.

**Where it does not act.** Native Dolby Vision is never touched: the TV makes that picture. Neither is HDR that the display adapts by itself. The windows, the player information (O) and Hades in your browser say it, with the reason.

**Where.** *Settings > System > Picture calibration*, *Display correction* and *Film adjustments*. While a film plays, the video settings of the player have the same values in *Film adjustments* and *Display correction*: a window at the side of the film whose sliders change the picture as you move them. It says whether each value acts and, if not, why, and one press takes all of it back to normal. *Display correction* can also show the left half of the film without the adjustments of the display, for 15 seconds: the window moves out of the way meanwhile, and **OK** brings it back.

<p align="center">
  <img alt="Film adjustments, in Manual adjustments, over a film: the list of its controls at one side, with the midtones raised, and below what the chosen one does" src="images/picture-by-hand.jpg" width="760">
  <br><sub>The midtones of a film, raised by hand. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>.</sub>
</p>

How it is done, and how far it is from the exact result: [Manual adjustments](how-it-works.md#manual-adjustments).

**Films with grey blacks.** Some films were made with their black too light, and no scene of them is ever truly dark. *Films with grey blacks* (off by default) learns the black of the film over several minutes and many scenes, and then lowers it at a cut. A scene in fog stays as it is, because nothing is learned from one scene, and it all goes back at once if a darker picture appears. The film's window says what it has found: still learning, a true black with nothing to take out, or lowered.

**Subtitles that are part of the picture.** Where HDR10 is mapped scene by scene, a bright subtitle burnt into the film no longer decides how the whole scene is mapped, so the picture does not change when a line comes and goes.

<a id="the-shape-of-your-screen"></a>

### Screen shape and position

**What it does.** Tell Hades the shape of your screen, and everything goes inside it: the film, whole and as large as it can be, without the black bars it carries; the menus; the subtitles; the photographs. Choose 2.00, 2.20, 2.35, 2.37, 2.40, or type your own number. Say whether the screen is in the middle of the picture that the projector sends, at the top or at the bottom, and hide each edge on its own where a frame covers it. A film that changes shape from scene to scene stays inside in every scene.

**You would want it** with a projector and a screen wider than 16:9 that does not have a lens memory for each shape, or with a screen whose edges are covered.

**The film is always whole.** Nothing of it is cut: at an edge that you hide, the film becomes a little smaller. A subtitle that the film carries in its black bar is seen and kept too. 3D works the same, in each eye.

**Native Dolby Vision goes in too, where nothing of it is lost.** A film as wide as your screen keeps its size and every one of its pixels, and is only moved to where your screen is. A film in 1080p, which is enlarged anyway, is enlarged a little less. A film in 4K that fills a 16:9 picture would have to be made smaller, and that costs some of its finest detail, so it stays where it is and the menus and subtitles go inside. To have it whole and still in Dolby Vision, turn on *Shrink native Dolby Vision to fit* (off by default, at the Expert level). The player information, the window and Hades in your browser say what is being done. In 3D, native Dolby Vision is not used, and the film goes in as any other.

**Where.** *Settings > System > Picture calibration > Screen shape and position*. *Adjust over the picture* opens a small window with the same values, also in the video settings while a film plays, so that you see it move. Each display keeps its own.

### Test patterns

**What it does.** Plays calibration patterns made by LibreELEC Hades in SDR (BT.709, 1920x1080, 8 bits), HDR10 (PQ, BT.2020, 3840x2160, 10 bits) or Dolby Vision (profile 8.1): PLUGE, black and white clipping, a gray ramp, gray windows from black to white, window sizes, and the primary and secondary colors. They play as a video, through the same path as your videos, and every sample is coded without loss, so the player decodes exactly the codes in each pattern's name. *Dolby Vision black* has PLUGE, black clipping and steps near black from 0.005 to 1 cd/m², mastered for 4000 cd/m², so that a TV maps them and applies *Black adjustment (Dolby Vision)*.

**You would want it** to set the black level, the white level and the colors of a display, by eye or with a meter, with the picture going the way your films go.

**Where.** *Settings > System > Picture calibration > Show test patterns*, Advanced. Each pattern stays on the screen until you change it: Up and Down, or the next and previous chapter buttons, move between them, the chapter list shows them all with their codes, and Stop leaves.

<a id="video-at-its-own-rate-with-vrr"></a>

### Match VRR to the video frame rate

**What it does.** Each video normally changes the mode of the display to its own rate, and the screen goes black for a moment as it starts and stops. On a TV with variable refresh rate (VRR), Hades can play an SDR or HDR10 video at its own rate in the mode of the menus instead, each picture shown at its time: 23.976 fps goes out at 47.952 Hz, each picture twice. It cannot go out at 23.976 Hz itself: no display takes VRR that low (an LG C5 from 40 Hz, a Samsung Odyssey G60SD from 48 Hz), so each picture goes twice, or three times at 71.928 Hz on the monitor, for exactly the same motion. On NVIDIA GeForce GTX 16 and newer the display engine holds each picture until its time; on the RTX 50 series Media VRR keeps the rate; on AMD graphics Kodi times each picture. On the RTX 40 and RTX 50 series HDR10+ goes too, and so does Dolby Vision that is sent as HDR10, HDR10+ or SDR to a display without Dolby Vision. Dolby Vision sent as Dolby Vision, HLG and 3D change the mode to the rate of the video as always: Dolby Vision needs modes of its own of up to 60 Hz, and no display says that it takes it with VRR.

**You would want it** if your monitor has no mode of 24, 48 or 72 Hz, so a film goes out at 120 or 360 Hz with a picture held a refresh longer now and then (choose *Only if no display mode matches*); or if the black at the start of every video bothers you and your display has VRR (choose *Always*; on an LG TV, turn on "VRR & G-Sync" for NVIDIA graphics or "AMD FreeSync Premium" for AMD graphics). With VRR on, the display's own information shows the rate it gets (47 Hz on the LG C5, 72 Hz on the monitor), and the player information says the same, measured.

**Where.** *Settings > System > Display > Match VRR to the video frame rate*, Expert: *Off* (the default), *Only if no display mode matches*, or *Always*. On NVIDIA it leaves *HDMI variable refresh rate (VRR)* to the driver where it needs it. In the first second of each video Hades checks that the refresh really follows the video (on NVIDIA, as the driver says and by when each picture reached the output), and plays the video as with the setting off where it does not; the player information says which it was. `kodi.log` says how exact the timing was.

### Filmmaker Mode by itself: films said to be films

**What it does.** HDMI tells the TV what kind of picture it gets (the content type of the AVI InfoFrame). NVIDIA and AMD graphics said "computer graphics" for everything, films included, and Intel said nothing. Hades now says *Cinema* while a video plays and *Game* while a game of the game players (RetroPlayer) plays, each only where the TV declares in its EDID that it takes that kind; the menus go out as the graphics driver always said them. A TV that chooses its picture mode by it changes by itself: an LG TV with *Filmmaker Mode Auto Start* on shows a film in Filmmaker Mode and goes back for the menus. Dolby Vision that the TV processes itself says no content type, as licensed Dolby Vision players send it (the TV uses its Dolby Vision modes then); Dolby Vision Low-Latency is a video. Not a byte of the picture changes.

It changes only together with a change of the display mode that happens anyway (a video at its own refresh rate, with *Adjust display refresh rate*), never with a black screen of its own. So a video that plays in the mode of the menus (the same refresh rate, *Adjust display refresh rate* off, or *Match VRR to the video frame rate* at *Always*) keeps what the menus have, and `kodi.log` says so.

**You would want it** if your TV has an automatic Filmmaker Mode, or switches its picture mode by what it is shown (on an LG TV: *Filmmaker Mode Auto Start* in its picture settings). Without such a setting on the TV, nothing changes on the screen.

**Where.** *Settings > System > Display > Content type (Filmmaker Mode)*, Expert: *Automatic* (the default) or *Same as LibreELEC* (Hades does not set it, and the graphics driver says what it always said). The player information shows what the TV is told (Video page, Video output, *Content type*), and `kodi.log` each change. On NVIDIA graphics it needs Hades' own driver, which offers the content type (all the NVIDIA drivers of Hades do).

<a id="picture-in-step-with-its-sound"></a>

### Precise audio and video sync

**What it does.** On every driver, the picture left the PC one refresh before its sound: 42 ms at 24 Hz. Hades now measures when each frame really reaches the screen and shows it with its sound. Which frames are seen, and for how long, does not change. A film on a display that stays at 60 Hz cannot start every frame with its sound: since 3.0 each starts around it, 8 ms from it at most. If you had set *Audio offset* to make up for it, set it back to 0.

**Where.** *Settings > Player > Videos > Precise audio and video sync*, Advanced, on.

## Performance

### Integrated graphics

**What it does.** Where the graphics need most of the time of a frame to prepare a Dolby Vision picture (typically integrated graphics with 4K Blu-ray video), the next frame is prepared while the last one waits, and the picture under menus and subtitles is redrawn only where they are. If even that is not enough, an automatic step-down rebuilds the picture slightly less precisely, only as far as the video needs to play smoothly; so does Dolby Vision shown as HDR10 or SDR on a display without Dolby Vision, whose enhancement layer is still drawn. Graphics that keep up always show the exact picture. Since 3.1.1 that step-down is calmer: a film that almost fits no longer goes up and down, and one that was slow for a moment does not stay simplified for the rest of the evening.

**The clock of an AMD graphics chip first** (since 3.0). Some AMD graphics, above all those inside a processor, stay at a low clock while a demanding video plays. When Hades measures that pictures are lost and that the clock is low, it raises the clock for that video, keeps it only if that helped, and leaves everything as it was at the end. Only what a higher clock does not mend is stepped down. *Settings > Player > Videos > Raise the graphics clock when a video falls behind*, Advanced, on.

**Where.** *Prepare frames in advance*, *Fidelity reduction* and the other settings of the Dolby Vision engine group, all Expert. Leave them at Automatic unless a row of the settings guide says otherwise.

### A lighter interface

**What it does.** While Dolby Vision, HDR10 or HLG video plays, the menus are drawn again only where something changed. Opening the player information no longer redraws the whole interface for the values that change with every packet: they move twice a second. Dolby Vision made from HDR10, HDR10+ and profile 8.1 takes about a third less GPU time, and the color table that a mapping to the display needs is made ahead, so the first picture no longer waits for it.

## Sound

### Passthrough and Dolby Atmos

**What it does.** TrueHD with Atmos, Dolby Digital Plus with Atmos and DTS-HD go to the receiver untouched. This is Kodi's own passthrough, kept as in LibreELEC. Hades adds a few things around it: sound that Hades decodes goes out in no more channels than your TV says it takes, so that a multichannel track does not go silent; where a TV takes only stereo PCM but also takes Dolby Digital, surround sound is encoded to Dolby Digital Plus 5.1 so it stays surround; DTS is decoded where the TV or receiver says that it does not take it (since 3.1), so that it does not go silent; and *Dialogue normalisation at 0 dB in passthrough* (off) stops the receiver from lowering the sound.

<p align="center">
  <img alt="The Audio page of the player information: the sound of the film, the sound that goes out, and the speakers in a drawing of the room" src="images/player-information-audio.jpg" width="760">
  <br><sub>The Audio page. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>. The track and the receiver are an example.</sub>
</p>

**The speakers on the Audio page.** A plan of the room with four kinds of mark, explained under it: a full mark for a speaker that gets sound (passed through: the channels of the track; decoded: the channels sent, with the downmix said in words, such as "FC > FL+FR"); a ring of the same color for a speaker of the receiver that renders the Atmos objects (passed through to a receiver that declares Atmos, its declared speakers beyond the base); a gray ring for a speaker that the TV or receiver declares and that gets no sound; a faint ring where nothing is known. The declared speakers are read from the EDID of the display that Kodi plays to. The Dolby Atmos label says "+ objects" when it is passed through and "no Atmos" when it is decoded, which is when the heights are lost. The speakers your TV or receiver declares come from the EDID of the display that the sound goes to, on whichever output it is, with its Room Configuration and Speaker Location blocks where it has them, or from its ELD where no output has it, and they are worked out again as soon as the receiver says something new.

**The volume.** What goes out untouched has no volume to turn in the PC. In the Hades look, since 3.1, the volume keys say so ("Passthrough audio in use") where the bar and its number were, which never moved. To mute it does work.

**Also.** Dynamic range compression for Dolby Digital, the level of the dialogue when 5.1 plays on fewer speakers, and the choice of the audio output that follows the screen you use. When the display lists separate PCM capabilities for stereo and surround, Hades checks which sample rates and bit depths go with each channel count. A display that reports only 16 or 20 bits gets 16 bits, as in the [Philips TV report](https://github.com/hadesdevls/LibreELEC-Hades/issues/23). A 6.1 or 6.0 track keeps its back center on a receiver that has that speaker. Dolby Digital at 32 kHz is passed through.

### What the receiver gets

**What it does.** Since 3.1. Hades knows what it sends, and your AV receiver or sound bar knows what arrives. With this, Hades asks it and tells you both in one line: *Dolby Atmos (Dolby TrueHD), the same that Hades sends*, or *Dolby Digital, and Hades sends Dolby Atmos (Dolby TrueHD)*, which is what you see when a TV or a splitter in between changes the sound. The line after it says how the receiver plays it: its sound mode and its speakers, where it says them.

**You would want it** if a film should be in Dolby Atmos or DTS:X and you are not sure that it is, or to find out which device in the chain loses it.

**Where.** *Settings > System > Audio > AV receiver or sound bar on the network*, off until you choose one. Hades looks for the ones in your home and lists them, or you write its address. Then the two lines are on the *Audio* page of the player information (O), and so in the *Sound* view of the analyser and on the page of your phone.

**Which ones.** Those with a network connection by Denon, Marantz, Onkyo, Pioneer, Integra, Yamaha (MusicCast), Sonos, Anthem, Arcam and JBL Synthesis. How much each one says depends on its maker: a Denon or an Onkyo says the format, the mode and the speakers; a Yamaha says the format only. An Anthem is not found by the search and needs its address. With a receiver that leaves its network off in standby, it is seen when it is on.

**What it never does.** It only asks. It never changes a setting, the volume or the input of your receiver, and it asks only while you are looking at the answer. Nothing leaves your home.

### Surround on headphones

**What it does.** Plays 5.1 and 7.1 tracks, and those with some of their speakers (3.0 to 7.0), on headphones as if each speaker stood in its place around you, instead of mixing them down to stereo. A track that is decoded with speakers overhead (5.1.2 to 9.1.6) has them overhead. It uses measurements of what reaches each ear of a dummy head from each direction ([credits](../CREDITS.md)), and keeps the bass of every channel. It works on the output in use, a TV with headphones plugged in included.

**The objects of Dolby Atmos** (since 3.1.1). A film in Dolby Atmos has each of the sounds that move on its own, with the place where it is at each moment. On headphones, Hades plays each one from there: a helicopter goes around over your head instead of jumping from speaker to speaker. It does it for Dolby TrueHD, as on discs, and for Dolby Digital Plus, as in streaming. The player information then says "TrueHD 7.1 + objects", and the room of [the analyser](#the-video-analyser) shows each object moving through the air. If there is anything in the objects of a track that Hades cannot read for certain, you hear its 5.1 or 7.1 mix. *Settings > System > Audio > Play each object from its place* turns it off. The player of the music library plays the mix.

**Heights.** Since 3.1.1, the four height channels of a DTS:X track in its standard form are heard overhead. Without this setting they are in the speakers below them, as the disc mixes them.

**Listening profile.** A sound goes around you and over your head, and you choose the profile with which you hear it where it is: the standard one, one of four measured on real people, or your own measurements in a SOFA file. *Help me choose* does it for you with four questions at the most, on the TV or on the phone. [How it works](settings.md#listening-profile).

**Room for headphones** (since 3.1.1). Headphones have no room, and without one the sound tends to stay inside your head. This puts the speakers in one: a soft room, like a living room with a carpet and curtains, or a wide one, like a small screening room. You hear a few reflections, each from its own side, and a short end that comes from everywhere. Voices stay clear, and the tone and the volume of the film do not change. *Help me choose* asks about it at the end, with the three of them one after another. Off unless you choose one. [How it works](how-it-works.md#a-room-for-the-headphones).

**Where.** *Settings > System > Audio > Binaural audio for headphones*, Advanced, off; also in the audio settings of a video, where it does not stop the film. *Listening profile* and *Room for headphones* are below it. While you listen on the headphones nothing is passed through. If they are off or unplugged, the TV or receiver that plays instead sounds as if this were off, with passthrough and all its channels. Choosing another output turns it off.

### Equalizer, room correction and speakers

**What it does.** Tunes the sound that goes out as PCM to your speakers and your room, from one menu:

- **PCM equalizer.** Your own filters for each speaker, in a text file as REW, AutoEq, Peace or Equalizer APO write it. You see which filters go to which speaker before you use them. One equalizer serves every output, and an output such as your headphones can have its own.
- **Room correction.** Hades [measures your room](settings.md#measure-the-room-with-a-microphone) with a measurement microphone on USB: the level, the distance and a correction for each speaker, which you can compare by ear, check with the microphone and undo. Or load long filters made with REW, in a WAV file, or the text file of Convolver. The picture stays in step with the sound, films start and jump as fast as without it, and it turns itself off before a slow computer breaks up the sound.
- **Speakers.** The bass of small speakers goes to the subwoofer, and you set the level and distance of each speaker while you listen, with a test sound. It is for people whose speakers have no receiver in front.

Nothing gets louder than it was. A change is heard without a click, and can be undone. With everything off, the sound is the same, byte for byte, and sound that is passed through is never changed.

**Where.** *Settings > System > Audio > Equalizer, room and speakers*, Advanced, off; also in the audio settings of a video. [The settings guide](settings.md#equalizer-room-and-speakers) explains each part, and [how to make a room correction](settings.md#room-correction).

### Music

**Albums in one file with a cue sheet.** Each song starts where the sheet says and the next one follows with no gap. With ReplayGain for each song, every song now plays at the level that the sheet gives it; before, the whole file played at the level of the first one. With ReplayGain for the album, the level stays the same from start to end.

**Opus files at the level of the rest.** With ReplayGain on, as it is by default, an Opus file now plays at the level that its own tags give it (`R128_TRACK_GAIN` and `R128_ALBUM_GAIN`), so some Opus music will be louder or quieter than before. A file that also has `REPLAYGAIN_*` tags uses those and plays as it did. The titles and artists of Opus in a `.ogg` or `.oga` file are read too.

**The pictures of the artist.** Where your library has more than one background of an artist, the music screen of the Hades look shows them one after another since 3.1: another with each song, and every two minutes while one goes on. If you chose less motion, only with the song. With a single one it is as before, and the ArtistSlideshow add-on still comes first if you have it.

**The queue without leaving the music.** Since 3.1, on the music screen of the Hades look, press Down when the controls are shown: a sheet opens beside the cover, and the music goes on. Left and right go through its parts, and a part is only there when it has something:

- **Playlist** has the songs of the queue with their covers and lengths, how many are left and when the last one ends. The one that plays is marked and those already heard are dimmed. OK goes to a song. Its menu puts it next, moves it up or down, or takes it out.
- **Discography** has what else your library has of the artist: the albums, the latest first, and then the songs. OK on one asks whether to play it next, add it at the end of the queue, or play it now. None of them throws the queue away, and the first two do not cut what is playing.
- **Biography** says what your library tells of the album and the artist.
- **Lyrics,** below, are one more part of the same sheet.

The button of the queue in the player opens the sheet too. *Current playlist*, in the menu of a song, opens the whole window of the playlist.

**The lyrics of a song.** Since 3.1, the music screen of the Hades look shows the lyrics that the song carries in its own file, or those of a `.lrc` file with the same name beside it. If they say when each line is sung, the line of the moment is lit and they move with the song; up and down read ahead, and OK goes on from the line you choose. Without times you move them yourself. Nothing is asked to the internet. They are behind the lyrics button of the player; for a song without any, that button opens your lyrics add-on, as before.

**Which song a music video is.** In the Hades look, since 3.1, a music video of your library says its title, its artist, its album and its year at the bottom left, for eight seconds as it begins and for eight more before it ends. It has no bar and no buttons, it keeps above the subtitles and inside the picture on a scope screen, and it gives way to any other window.

**Music at 352.8 kHz.** Under *Settings > System > Audio* at the Expert level, *Downsampling from 352.8 kHz* lets you prefer 176.4 or 88.2 kHz for DSD64, high-rate PCM or both. It is off by default. On a compatible HDMI or DisplayPort connection you can use it for music and keep passthrough available for movies.

**Sample rates that your receiver does not list.** Some AV receivers play 88.2 or 176.4 kHz and do not tell the PC, so that music goes out converted to another rate. *Force PCM sample rates on this output* (since 3.1.1, same place, Expert, off by default) plays a soft hiss at each rate that is missing and asks whether you hear it. The ones that you hear are used from then on, on that output with that receiver, and everything else stays as it was.

### Bluetooth sound in aptX, aptX HD and LDAC

**What it does.** Bluetooth headphones and speakers that take aptX, aptX HD or LDAC get their sound in that codec instead of SBC. When a device connects, LDAC (high, standard, then mobile quality), aptX HD, aptX and SBC are offered in that order, and the first one that the device takes is used. [Bluetooth](bluetooth.md#codecs) says how to see and change it.

### Passthrough, proposed

**What it does.** While Kodi rests on its home screen, LibreELEC Hades looks at what the receiver, sound bar or TV that Kodi plays to declares. Where it declares a format that has a chime in *Check picture and sound* and that does not go out as passthrough now, it asks once, by the device's name and formats, whether to play those chimes ("No, thanks" has the focus). Yes plays them, and only the formats that you heard are switched on; nothing is switched off, and nothing changes by itself. Each device is asked once.

<a id="lip-sync-with-the-sound-on-another-output"></a>

### An AV receiver on an output of its own

**What it does.** Since 3.1. The picture goes to a projector or a TV by one output of the graphics card, and the AV receiver or sound bar is on another one, only for the sound. LibreELEC Hades keeps on only the output with the picture, and a graphics card says nothing of the sound of an output that is off, so the receiver was missing from the list. Now it is there by its name, as *DENON-AVR, HDMI (output off, turns on when you choose it)*. Choose it, and its output comes on, in black, and the sound plays there at once: you do not have to start a video or restart anything. It stays on from then on, also after a restart, and if you switch the receiver on later, the sound comes back by itself.

**What does not change.** The picture. The card is asked for that one output, in a request of its own, and the output with the picture is not set again. While a film plays in native Dolby Vision nothing is touched: a message says that the sound goes to the receiver when the video ends. If the card has no room for one more output, or no sound comes with it, the sound stays where it was, and a message says so. With one display you see the same list as before.

**Good to know.**

- Only what is connected and says that it takes sound is offered. If your receiver is not there, look at its cable and at the input where the PC is; `kodi.log` has a line for each output, with what the driver sees in it ([what to look for](diagnostics.md#what-to-look-for-in-kodilog)).
- Two devices of the same model are told apart by the output where each one is.
- The formats that go to it untouched are the ones that you turn on in *System > Audio*, as always. *Check picture and sound* tries them.

**Where.** *Settings > System > Audio > Audio output device*, and *Passthrough output device* below it. The page for a phone has the same two lists.

**What has been seen.** This was tried in a virtual machine with two displays, one of them passed off as a receiver. It has not been tried on a real graphics card with a real receiver yet.

### Lip sync when sound uses another output

**What it does.** Where the picture goes to a display and the sound to another output (an analog, S/PDIF or USB sound card, a Bluetooth device, or a receiver on an HDMI output of its own), the sound is delayed by the video latency that the display declares in its EDID, so that the two meet. Nothing changes where the display plays the sound itself or declares no latency (many do not). The latency a display declares may not be that of the picture mode in use: check with a lip sync test, and correct with the audio offset.

**Where.** *Settings > System > Audio > Lip sync when sound uses another output*, Expert, off.

### Waking the receiver

**What it does.** When passthrough sound starts after a while without sound, the receiver gets a moment of silence first, as plain zeros, and some receivers and sound bars take that for the end of a stream and miss the start of the sound. With this on, that silence goes out as pause signals of the coming format, as Kodi already sends during a pause.

**Where.** *Settings > System > Audio > Wake the receiver before the first sound (test)*, Expert, off.

### Surround sound through a USB-C adapter or hub

**What it does.** Some USB-C hubs and DisplayPort to HDMI adapters tell the computer that the TV takes stereo only, even when the TV or the sound bar behind them takes more. This setting tells the sound driver that what is behind the adapter takes PCM in 8 channels, Dolby Digital, Dolby Digital Plus and Dolby TrueHD. Use it only if your TV or sound bar takes them: if it does not, a film plays without sound.

**Where.** *Settings > System > Audio > Surround sound through this USB-C adapter or hub*, Expert, off, shown only where such an adapter is behind a port of Intel graphics. It takes effect from the next start.

### Passthrough through a pause and a seek

**What it does.** A pause keeps passthrough sound (TrueHD, Dolby Digital Plus, Dolby Digital, DTS): it goes on where it stopped, in sync, and the receiver stays on the stream while paused. After a start or a seek, the sound of TrueHD comes back after about 320 ms instead of 680. Several faults of DTS-HD passthrough that could stop the sound or close Kodi are fixed. Nothing to set. Measured on the host.

### Keeping an NVIDIA card at full speed during HD audio

**What it does.** On a laptop on its charger, the sound of TrueHD or DTS-HD could cut out every few seconds, because the graphics card changed speed. This setting holds the card at full speed while that sound plays.

**Where.** *Keep the graphics card at full speed during HD audio passthrough*. Off by default; shown only with an NVIDIA card. Seen working on a laptop with an RTX 3070 Laptop GPU on its charger (user, [issue #8](https://github.com/hadesdevls/LibreELEC-Hades/issues/8)).

## Discs, 3D and files

### Disc menus and your own subtitles

**What it does.** Played through its menus, a Blu-ray chooses the audio and the subtitles by itself, from its first part on, as in a player for the living room. A subtitle file of yours beside the film, of pictures or of text, stays on screen when the disc goes to its next part.

Since 3.1, each page of a disc's menu comes up with the picture that it belongs to, and not seconds before it; and a menu whose film repeats stays on screen from one round to the next.

**The two menu keys of a disc player.** A Blu-ray can have a pop-up menu over the film and a main menu. The menu button of the player's controls opens the pop-up menu, as before; since 3.1, while such a film plays, a second button beside it opens the main menu. The *Top menu* and *Pop-up menu* keys that some TV remotes have for disc players do the same over HDMI-CEC, and any key can be given either with the actions `DiscTopMenu` and `DiscPopupMenu` of a keymap. A notice says when the disc does not allow it.

### Blu-ray Java menus

**What it does.** Disc menus written in Java work with nothing to install. They run in a service apart from Kodi, with no network. With *BD-Live: Internet for disc menus* on, the disc's menus can reach the Internet and nothing else.

### Picture-in-picture commentary

**What it does.** Some Blu-ray discs have a commentary with video: the director, say, in a small window over the film. LibreELEC Hades shows the window where the disc puts it and adds the voice to the sound of the film, which goes down while somebody speaks where the disc asks for it. The subtitles of the commentary, if it has them, take the place of the film's while it lasts.

**When the sound passes through.** The film's sound goes to the receiver untouched, so the window has no voice, and a notice says so once. A second setting decodes the film's sound here while a commentary is on, so that you hear both.

**The film comes first.** If the PC does not keep up, the window closes and the sound of the commentary goes on.

**Where.** *Settings > Player > Discs > Show picture-in-picture commentary*, Advanced, off. Then turn the commentary on in the menu of the disc, or with the button that the video controls have where there is one: each press goes to the next commentary, and after the last one it is off. For a button of a remote, map the action `disccommentary`. So far it has been played with discs that I made ([known limits](known-limits.md#3d-and-discs)).

### 3D Blu-ray

**What it does.** Decodes both eyes of a 3D Blu-ray and switches a 3D display to 3D over HDMI. It needs a display that says it takes 3D. I have no 3D display; users have seen 3D Blu-ray video (MVC) and full side by side on a Ryzen 7 5800H, and frame packing on a Philips 3D TV from Intel graphics. In 1.0 the lines between the two eyes of frame packing are sent black, and the second view stays right after a picture that empties the decoder. Through an active DisplayPort or USB-C converter the graphics driver offers no 3D mode, and `kodi.log` says so.

The menus of a 3D Blu-ray written in Java are shown flat, at the depth that you choose, also those that draw a picture for each eye: both eyes see the left one.

**Side by side and top and bottom of 2160p** go out at 2160p where the display declares that 3D layout at 2160p. Where it declares 3D only up to 1080p, *Automatic* sends them at 1080p with the 3D signal, so that the TV switches to 3D by itself (each eye at 960x1080 in side by side); *Automatic, keep 2160p* keeps 2160p (each eye at 1920x2160), with the TV switched to 3D by hand. Never at fewer than 1080 lines. On NVIDIA, which lists no 3D modes, Hades reads the 3D layouts from the EDID, and the display is told of them where the EDID declares them, at 2160p at 24 to 30 Hz too: there the driver names the format by its CTA-861 number next to the layout, as Linux does on Intel and AMD. `kodi.log` lists what the EDID declares. Leaving a 3D video changes the display mode once, straight to the menus in 2D.

**Where.** *Decode both views of 3D video (Blu-ray MVC, MV-HEVC)*, *Switch the display to 3D (HDMI)* and *3D video output*, all Expert.

### 3D for passive TVs and AR glasses

**What it does.** Two more ways for a 3D video to go out. *Interlaced (passive 3D TV)* puts each eye on every other line of the screen, at the TV's own resolution, for TVs whose glasses have no batteries; the TV stays in 2D. *Side by side, full width* puts each eye whole in a picture twice as wide, for AR glasses (3840x1080 or 3840x1200) and displays that take 7680x2160; Hades switches to such a mode where the display has one at the same refresh rate, else it sends side by side.

**Where.** *Settings > System > Display > Stereoscopic 3D > Preferred mode*, Advanced. *Same as movie*, the default, does not change: frame packing where the display takes it, else the layout of the video. The list of 3D modes and the choice when a 3D video starts say when a side-by-side video goes out as frame packing. Side by side and Over / Under chosen there go out as such, with their HDMI signal, also where frame packing would be possible.

### 3D in MV-HEVC

**What it does.** Plays the 3D videos of an iPhone or a Vision Pro (spatial video) and 3D films made for the Vision Pro, in MP4, MOV or Matroska, in 3D, as a 3D Blu-ray plays. NVIDIA graphics with driver 620 (Turing and later) decode both views on the card; other graphics on the processor. Where the processor cannot keep up, AMD and Intel graphics decode the first view and the processor only the second, with exactly the same pictures (Hades compares the first ones, and a few now and then, bit for bit); only where that cannot keep up either does the video go on in 2D, and the player information says why. *MV-HEVC 3D: decode the first view on the graphics card* (Expert) can use the graphics card for every MV-HEVC video, or never. A spatial video keeps its intended depth, so far things sit behind the screen as on the Vision Pro. A Dolby Vision 3D film (profile 20) plays in 3D, with its colors right: each view rebuilt as HDR10 or mapped to SDR. *3D video output* (Expert) lets you choose HDR, SDR in BT.2020 or SDR in BT.709 for 3D video, to try what your 3D TV or projector takes.

**A 3D video that asks for more than the PC has** (since 3.0). A film with 4K for each eye at 48 pictures a second is the hardest that there is. Hades measures which part does not keep up (the decoder, the copies or the drawing) and mends that one. It leaves both eyes on the screen while the decoder keeps up. Where the graphics do not come to draw every pair of pictures, one of every two or three is shown, always at the same distance, instead of losing them at random, which shows as a stutter. The player information says which part is slow. Since 3.1.1, graphics that are short of time also try a second way of making each eye half as wide or half as high, just as faithful, which writes much less to memory, and keep the faster one. zombie10k, on AVS Forum, found where that time was going.

**The same film in 2D.** A Dolby Vision 3D film shown in 2D goes out as HDR10, rebuilt with its Dolby Vision, or as HLG where it is made over HLG. *Settings > System > Dolby Vision > Dolby Vision for 3D films shown in 2D* (Expert, off, since 3.0) sends it as native Dolby Vision, after a test pattern that you see on that display.

**Where.** The same settings as 3D Blu-ray. Seen in frame packing on a JVC projector with a Radeon RX 7600, both views decoded on the processor: a commercial film and a Dolby Vision profile 20 file, and HDR10 in 3D (issue #34); and on XGIMI projectors with a Ryzen 7 H 255 (Radeon 780M), a Dolby Vision profile 20 film in frame packing, also decoded on the processor. On the same Radeon RX 7600, the graphics card has decoded the first view of two films from start to end. On Intel graphics, that part is checked with the ITU-T test streams.

### The eyes of a 3D picture, swapped

**What it does.** Some active glasses (DLP-Link) take one eye for the other at random each time they are turned on: depth looks wrong, and what is near seems far. One key gives each eye the picture of the other one: the film, its subtitles and the menus together, in every 3D output (frame packing, side by side, top and bottom, interlaced and anaglyph) and for every kind of 3D video. It says so on the screen, lasts until it is pressed again or Kodi is closed, and is not kept with the film.

**Where.** Ctrl+Shift+E on a keyboard, or the blue key of a remote held down, while the video is on the screen; *Swap the eyes (until Kodi is closed)* in the 3D menu of the player and in its video settings; or the action `StereoSwapEyes` on any key of a keymap. For a film whose own two pictures are the wrong way round, use *Invert stereoscopic 3D mode (flip eyes)* in the player's video settings instead: it changes only the film, is kept with it, and works for every 3D video, also for 3D Blu-ray and MV-HEVC.

### Test patterns for 3D

**What it does.** Eight cards for a 3D television or projector and its glasses, with a sentence that says what each one must look like. Which eye sees what: an arrow to the left with an L, and an arrow to the right with an R, so nobody needs to tell colors apart. What leaks from one eye to the other: red against green, and white against black beside patches of 1, 2, 3, 5 and 10 % of the light of white, to read how much. Lines of one, two and four pixels, upright and lying, beside an even gray: where the lines look like the gray, that detail does not reach the eye. Five boxes from the farthest to the nearest. And black, white and a gray ramp, to set the picture as it is seen through the glasses.

**Where.** *System > Picture calibration > Show test patterns*. They come in the three shapes of 3D films: a whole 1920x1080 picture for each eye, side by side, and top and bottom. They are sent as any 3D film is, so they show what *Switch the display to 3D (HDMI)* does on your display.

### The depth of the whole 3D picture

**What it does.** Moves all of a 3D film nearer or farther, with its subtitles and menus. A film is made for one size of screen: on a wide one everything stands farther back, and on a small one nearer. Below 0 the picture goes back behind the screen, which also calms things that leave it too much or are cut by its edges; above 0 it comes toward you. It works for every 3D video (3D Blu-ray, MV-HEVC, side by side, top and bottom) and in every 3D output.

**How.** The pictures of the two eyes are moved apart by whole pixels, half to each eye, up to 2 % of the width. The pixels of the film are the same ones: nothing is made up at the edges and nothing is enlarged. Where one of the eyes would have no picture left, both show the same thin black strip, 1 % of the width at most. With *Screen shape and position* set, the film moves inside the place that it has there. At 0, the default, what goes out is what went out before.

**Where.** *Overall 3D depth* in the 3D menu of the player and in its video settings, where it is seen as it changes; also in *Player > Videos*, and as the action `StereoPictureDepth` for any key of a keymap.

### Brighter in 3D

**What it does.** 3D glasses take away more than half of the light. *Brighter in 3D* gives some of it back in the midtones while a film is shown in 3D: faces and rooms become lighter, black stays black, and the brightest white, which the display cannot raise, stays where it is. The fine adjustment of the display, its grays and its 3D LUT act on each eye exactly as they do in 2D.

**Where it does not act.** Where the display makes the picture itself: native Dolby Vision, and HDR that the display adapts. A 3D film sent as SDR, as every 3D Blu-ray is, has all of it.

**Where.** *Brighter in 3D* in the video settings of the player, where it is seen as it changes, and in *Player > Videos*, Advanced, 0 % by default. A [picture profile](#picture-profiles) can have its own value.

### Subtitles and menus over 3D

**What it does.** A 3D Blu-ray tells the player how far in front of the screen to put each subtitle. Where a 3D video does not (MV-HEVC, side by side, top and bottom, a remux without it), Hades measures how near the picture comes where the subtitle goes and puts the subtitle just in front, gliding forward when it has to and never jumping while it is shown, within a comfortable limit. The menus and the player information open in front of the picture too.

**Where.** *Player > Subtitles > Depth of subtitles and menus over 3D video*: Automatic, or Fixed, as in Kodi.

### Blu-ray jumps and seeks

**What it does.** Where a part of a Blu-ray starts at a picture that is not a key picture (the next part of a playlist, or where a menu jumps to), the pictures before it are decoded and not shown, so it plays from its first picture instead of up to a second later. After a jump or a seek in a film with a Dolby Vision full enhancement layer, the layer is there from the first picture. Chapter marks, joins and subtitles around a jump are kept right. The audio or subtitle stream that you choose is the one that plays, and the menus of an Ultra HD Blu-ray are drawn as the disc made them for its HDR picture, not gray. A disc image over the network opens with its menu, and faster.

### Play after fast forward

**What it does.** When you press play in fast forward, the film goes on from the picture that you saw, where that takes no wait that you would notice (a fifth of a second at most). Kodi went on at the next place where a decoder can begin: a second later in many films, up to ten in some files. Where going back would take longer than that, on a file with those places far apart or a slow decoder, it goes on at the next one, as before. For Matroska and MP4 files; nothing to set.

### Several editions in one file

**What it does.** Some Matroska files hold more than one cut of a film. Hades can ask which one to play. **Where:** *Ask which edition to play*. Off by default.

### Picture subtitles

**What it does.** Dims picture-based subtitles (PGS, VobSub) that are too bright, makes their colors paler if they are too vivid, resizes them, and moves them to where the text subtitles go. *Bitmap subtitle dynamic range* fixes subtitles made for SDR in an HDR film (they glare) or the other way round (they look gray). A subtitle now shows with its own frame, not one late. **Where:** *Player > Subtitles > Image based subtitles*.

Turn on *Apply position to bitmap subtitles* to choose which lines to move. For example, to put dialogue below a wide movie while leaving signs and lines already in the bars alone, set *When to move bitmap subtitles* to *Fully inside the picture* and *Bitmap subtitle placement* to *Just outside the picture*. If the whole group does not fit, it uses your normal position. Leave *Subtitles in films with black bars* at its default for this. Thanks to wright96d for the suggestion in [#40](https://github.com/hadesdevls/LibreELEC-Hades/issues/40).

### The extras of a film

**What it does.** Kodi can keep the extras of a film (deleted scenes, trailers, behind the scenes) with it in the library. It now also finds those of a Blu-ray that names them, those in an `extras` folder beside a disc, and a bonus disc. For a disc that does not name its extras, you can choose among the titles that its menu offers. An extra that is on two discs of the same film is added once, from the disc with the higher resolution.

**Where.** They are added in a scan with *Settings > Media > Library > Ignore video extras on scan* off. To add or change them by hand: *Manage > Manage extras* in the menu of the film. This comes from Kodi's own development, ahead of a release.

### The versions of a film, side by side

**What it does.** Kodi keeps the versions of a film together in the library, and has a window with the list of them. Since 3.1, in the Hades look, each row of that list says what the version is: where it comes from, its picture, its HDR with the profile of Dolby Vision, its sound, the languages of all its sound tracks, how long it is and how large its file is. What is not the same in every version is bright, and what they all share is dimmed, so the difference is what you see first.

The size of a file on a server appears a moment after the list opens, and is not asked for where Kodi wakes up your servers. While you watch, the name of the version is beside the title, and in the details of a paused film.

**Where.** *Versions* on the page of the film, or *Manage > Manage versions* in its menu. The list of its extras says the same of each extra, without dimming anything.

### Where a file comes from

**What it does.** Since 3.1 the page of a film says whether its file is the disc itself, a remux of it, a copy of a Blu-ray, a web download or a recording of the TV, such as "UHD Blu-ray Remux" or "WEB-DL". The list of versions and the *Playback* page of the player information say it too.

Hades knows it from the folders of a disc and from what Kodi read of its image. For any other file it reads the technical part of its name, which comes after the year or the resolution: "Charlotte's Web (2006)" is not taken for a web download. Where a name says nothing, or two things, nothing is shown. The HDR and the sound are never taken from a name: Kodi reads those in the file.

**Where.** In the Hades look, the line under the title in the information of a film or an episode. In the player information (`O`), the *Playback* page, in every skin.

### Discs whose menus make a sound

**What it does.** Some Blu-ray menus have a sound for each button, and now you hear it. The sound of the film is never touched for this, so with passthrough (Dolby Atmos, DTS) the buttons are silent. With *Settings > System > Audio > Play GUI sounds* on *Never* they are silent too.

### Network folders

**What it does.** Films and folders on another computer or a NAS open and seek faster, over SMB (Windows shares) and NFS. Hades uses several connections to a server at once, so the covers of a folder or a library scan no longer hold up the film that plays, and a second server that does not answer does not stop the first. *Windows network (SMB)* also lists the servers that announce themselves the way Macs and many Linux systems and NAS do (mDNS), without anything to install on them.

**Where.** Nothing to set. A server that takes few connections gets fewer by itself; to set the number, see [`advancedsettings.xml`](settings.md#advancedsettingsxml).

### Subtitles in the black bars

**What it does.** Many films are wider than the TV, and most UHD remuxes keep their black bars inside the 16:9 picture. With this on, the subtitles of such a film go into the bar under the picture, so that they never cover it. Hades finds the bar from the Dolby Vision data where the video has them, and otherwise by measuring the picture: only a bright scene can widen it, so dark scenes do not move the subtitles, and a scene that opens up to the full screen brings them back at once. Two lines must fit at your subtitle size.

**Where.** *Settings > Player > Subtitles > Subtitles in films with black bars*, under *Position on screen*: *As set in Position on screen* (the default), *In the black bar under the picture*, or *Inside the picture, next to the bars*, with its own *Margin from the black bars*.

### Subtitles where you move them

**What it does.** Kodi forgets where you moved the subtitles at each video, seek and change of mode. With *Keep subtitles where you move them* on, subtitles that you move up or down stay there, at the same height, for the next videos, after a seek and after a change of mode.

**Where.** *Settings > Player > Subtitles*, Advanced, off.

### Forced subtitles for you

**What it does.** With Kodi's subtitles set to *Forced only*, as they come, a film shows just the lines that translate what is said or written in another language. Kodi looked for them in one language alone and often found none. Since 3.1, Hades looks in the language you asked for the sound, the one that plays and the one of your Kodi, and shows a forced track that says no language where it is the only one. A complete subtitle file beside the film no longer hides the forced track inside it, and when you change the sound during the film, the forced lines go with it. A Blu-ray played through its menus shows just those lines too, also with *None*, until you or the menu of the disc choose others. With any other setting, subtitles are chosen as in Kodi.

**Where.** *Settings > Player > Language > Preferred subtitle language > Forced only*.

### Subtitles that follow the speech

**What it does.** Subtitles that you add from a file or download are often timed for another release of the film. With this on, they are moved while the video plays so that they appear with the dialogue: Hades listens to the speech in the sound and corrects a fixed delay, subtitles made for another frame rate (such as 25 fps against 23.976 fps) and the cuts of another version of the film. Nothing moves until the match is certain, usually within the first minutes of dialogue, and a message says what was done. The subtitle delay you set still adds to it. Subtitles inside the video are not changed.

**Where.** *Settings > Player > Subtitles > Sync subtitles to speech*, Advanced, off by default. It can also be turned on or off for one video while it plays, in the subtitle settings of the player.

### DVD and telecined films

**What it does.** A film on a DVD that is coded at 23.976 pictures per second with the flags to show it at 29.97 is shown at 23.976 Hz, each picture once, instead of in uneven steps. Hades tells it before the first picture, from the flags of the stream: in a file by what most of it is, and in a DVD image (ISO) or `VIDEO_TS` folder title by title. A disc in a drive is not read ahead, so it plays as before. Seeks in Matroska files start at the earliest key frame.

A film stored as interlaced video (3:2 pulldown on NTSC discs, a PAL film marked interlaced, a film at 25 in 29.97 frames) was deinterlaced at 59.94 or 50 Hz, softer and with uneven motion. With *Rebuild films from interlaced video* (*Settings > Player > Videos*, on), Hades looks at a few seconds at four places of a DVD title or an MPEG-2 file before it plays; where all of them show the same film, each picture is put back together from its own fields and the film plays at its own rate. Real interlaced video, mixed titles and anything uncertain play as before. The idea is CorentinB's.

### Streams and the library

**What it does.** A network or a streaming service that stops sending for a while no longer ends the film as if it had been watched: Hades waits, says "Connection interrupted", and goes on from where it stopped when the data is back (up to 5 minutes). A second video asked for while another opens no longer waits for it. When a video ends, the library keeps what its playback found of its HDR (the Dolby Vision profile and layer, HDR10+), also for a `.strm`, a disc or a stream, so the skin can show it.

For streaming add-ons: a Blu-ray image plays as a disc even when the address of the add-on does not end in `.iso`; a server that allows one connection per file no longer stalls each seek (61 s before, under 2 s measured); an address whose token ran out is asked again of the add-on; disc images on the internet open faster; and a change of subtitle track shows at once, from what was read.

Since 3.1.1, the languages and subtitles that you are not using are left unread where reading them costs: in MP4 films whose tracks lie far apart in the file, in HLS and DASH streams, and in some AVI files. Those films start and jump sooner from a network folder, and a server that is not fast no longer makes them stop to read. Another language or other subtitles are there as soon as you choose them.

### The settings of a film, by the film

**What it does.** Kodi keeps what you choose for a video (its audio and subtitle tracks, the delays, the zoom, the picture settings) by its file. For a film or an episode that an add-on plays, Hades also keeps it by its IMDb, TMDb or TVDb id (with the season and number of an episode), so it comes back when the same film plays from another source. Each setting is taken where it still fits: the tracks are found again by what they are (the language and its variety, forced, for the hearing impaired, commentary, name, codec, channels), never by their number, and only where the new file has them; subtitles that you turned off stay off; the zoom for a picture of the same shape; the picture settings for a video of the same format; the volume for the same cut; and the audio and subtitle delays only for the same release, the same length to the second and the same video. The Dolby Vision output chosen for it is taken again too. Two films are never mixed: what was kept under ids that disagree with those of the film is left out. A short notification says what was restored, and `kodi.log` says what was taken and why (lines `Film settings:`).

Files on this PC and on the local network, discs and the library keep their settings for their file, as in Kodi. The settings are kept in a table of their own in Kodi's video database, whose version does not change, so an older build opens the same database as before.

**Where.** *Settings > Player > Videos > Remember settings for films from add-ons*, on by default.

### The variety of a language

**What it does.** Some videos have the same language twice: Spanish from Spain (Castilian) and from Latin America, Portuguese from Portugal and from Brazil, French from France and from Canada, Chinese in simplified and in traditional characters. This says which one plays first, for the audio and for the subtitles. Automatic follows the region of your language settings (Spanish (Mexico) prefers Latin American Spanish); a track that you choose in a video is remembered for it and still comes first.

Hades knows the variety from the exact language of the track, where the file says it (since 3.1, Matroska and MP4 files too), from the name of a subtitle file (`film.pt-BR.srt`, `film.es-419.srt`), or from words in the title of the track, such as "Latino" or "Castellano".

A subtitle file for the deaf and hard of hearing is known by its name: `film.en.sdh.srt`, `film.en.cc.srt` or `film.en.hi.srt`. Hades marks it as such, and shows it by itself where it is the only file in your language. With another one beside it, *Prefer subtitles for the hearing impaired* decides which of the two goes first. `film.hi.srt`, without another language before it, is Hindi.

**Where.** *Settings > Player > Language > Regional variant (Spanish, Portuguese, French, Chinese)*.

## The interface

### The Hades look

**What it does.** Since 3.0 there are two looks to choose from. Estuary is Kodi's own and stays the default. Hades is made for this build: rounded cards and panels, a home screen led by the artwork of what is selected, its own pages for films, series, music, live TV and photos, its own player controls and settings, and the same player information as everywhere else. Its letters, shapes and icons are drawn for it and stay sharp at 4K. Everything Estuary has is there.

<p align="center">
  <img alt="The home screen of the Hades look: the artwork of the selected film behind its title, and a row of rounded cards" src="images/home.jpg" width="760">
  <br><sub>The home screen of the Hades look. The films are open films, as samples: <a href="../CREDITS.md#the-films-in-the-pictures">whose they are</a>.</sub>
</p>

<p align="center">
  <img alt="The films of the library in the Hades look: a wall of posters, and the details of the selected one" src="images/library.jpg" width="760">
  <br><sub>The library.</sub>
</p>

<p align="center">
  <img alt="The controls of the player in the Hades look over a film" src="images/player.jpg" width="760">
  <br><sub>The controls of the player.</sub>
</p>

The first start shows the two side by side, a picture of each, and asks once. A system that was updated asks once too, while Kodi rests on its home screen. Estuary is the one selected, and Back leaves it. If you already use another skin, it does not ask.

**Where.** *Settings > Interface > Skin*, at any time. Each look keeps its own options: *Settings > Interface > Skin > Configure skin*.

### Home your way

**What it does.** Since 3.1 the Hades look has more to choose from, each with its own switch, and all of them start as it was before:

- **The menu** at the bottom instead of the top, or as a list on the left that folds away while you browse. Both together work too. In the list on the left, search, settings and power come after the last entry, with their names: keep pressing down, or press up from the first entry.
- **Pause and stop from Home,** since 3.1.1, with the arrows of any remote. While something plays, the menu has a button that goes back to it. Go to that button and a card opens beside it, with the cover, the title and the time. Press the arrow toward the card: down with the menu at the top, up with it at the bottom, right with it on the left. There you can pause, go on, or stop. A film stopped there keeps its place, as if you had stopped it while you watched. A live channel that cannot be paused only has Stop.
- **The plot** can be left out of Home, so that it tells you nothing in advance, or be wide, for the longer ones.
- **The clock** can be left out of Home and the library. The player keeps its times.
- **The artwork** behind Home and the library can be dimmed, and the preview of the *Fanart* view made small, with room for the plot under it.
- **Folders of your own** as entries of the menu: up to four in each profile, from any video source that Kodi can add, such as a disk, a share, WebDAV or FTP. Home opens the folder when you select it, and never by itself. Taking the entry away leaves the source as it was.
- **On a wide screen,** such as one of 2.35:1 whose shape you [set in Hades](#screen-shape-and-position), the menus can use the width of it instead of being made smaller: Home, the library, the settings, the windows over a film. More posters fit in each line. It is *Menus shaped for your screen*.
- **The logo of a film or series** is its title where the library or the add-on has one. *Show the logo of a film or series as its title* can be turned off, and the title is written.
- **4K, Dolby Vision and Atmos on the posters,** since 3.1.1: in a corner of each one, what stands out in the video, as Kodi knows it from the file. An ordinary video shows nothing, and neither does a title from an add-on that is not in your library, because its format is not known until it plays.
- **Two more colors,** *Lunar* (cool blue) and *Solar* (warm amber).

**Where.** *Settings > Interface > Skin > Configure skin*: *General* for the menu, the plot, the clock, the logos and the shape; *Artwork* for the pictures; *Main menu items* for *Video folders on Home* and the order of the entries. The colors are in *Settings > Interface > Skin > Colors*.

### A long list by its letters

**What it does.** Since 3.1, in the Hades look, the bar of a list goes letter by letter when the list is sorted by name. The letters that the list really has are drawn beside it, with the one where you are lit, so a list of 5,000 songs is crossed in a few presses. "É" goes with "E", all the numbers and signs are one stop, and names in Greek, Cyrillic, Arabic, Hebrew, Japanese or Korean have the letters of their own alphabet; Chinese ones are one stop. An article that Kodi leaves out when it sorts ("The") is left out here too. With a mouse or a finger, a click on a letter goes to it.

**Where.** Press right from the list to go to its bar (down, where the covers go from side to side), and then up and down. Lists sorted in any other way, by date or by rating, go page by page as before.

### What to watch, on the first page

**What it does.** Since 3.1 the first page of the Hades look has the title in focus large at the top, with its logo, its rating, how long it is and what it carries (4K, Dolby Vision, Atmos), and below it rows of titles that you choose and put in order. The first ones are there from the start:

- **Continue watching.** What you left half way, with how much is left, and the next episode of each series that you began. It has the films and series of your library and also **what you play from your add-ons**, in one row, the last thing you watched first. When you finish an episode of an add-on, Hades looks for the next one in the folder where you were, in the background. OK goes on with it. The menu of a card takes it out of the row, or goes to its series. What you left more than half a year before the last thing you watched is not in the row but behind its last card, *More...*, where it goes on from the same place: nothing is forgotten. Since 3.1.1 you choose how long that is, from a month to always ([the setting](settings.md#media--videos)).
- **Your shortcuts,** the lists of your add-ons that you chose, and what arrived lately in your library.

You can add films in Dolby Vision, with Dolby Atmos, still to watch, of less than two hours, of one genre, or a few at random. With nothing in the library the page is about your add-ons, and with nothing at all it says in a sentence how to begin.

What you play from add-ons is noted in a file of your Kodi profile, on this device only: its title, its pictures and where it was. Nothing is sent anywhere and no add-on is asked to show the row. *Exclude add-ons* stops noting it, and *Clear add-on history* deletes the file.

**Posters or wide pictures.** Since 3.1.1, *Continue watching* and the rows of episodes can have posters in the place of their wide pictures: the poster of the series and not a picture of the episode, for whoever does not want to see more of it than that. The number of the episode is on the poster, and the name and how much is left are below it. Any other row of titles, also one of an add-on, can go from posters to wide pictures. Choose the row in *Edit home screen* and then *Show posters* or *Show wide pictures*. Each row has its own, in each profile.

**If you prefer the page of before,** with one film to resume and one row of recent titles, *Classic home screen* brings it back. The rows that you chose are kept.

**Where.** *Settings > Interface > Skin > Configure skin > Home > Edit home screen*, or hold OK on *Home*, *Movies* or any other entry of the main menu, or open the menu of a card in one of the rows (hold OK on it). To put a row in another place, press OK on it.

### Your add-ons on Home

**What it does.** Puts the lists of your video add-ons on the home screen of the Hades look: the latest, the most popular, your own list, the genres. They are rows inside *Movies*, *TV shows* and *Videos*, like those of the library: the poster or the picture of each title, its year and rating, what you have seen and where you stopped, and *See all* at the end. Genres are small tiles, and each one opens its films or its series. An add-on can also have an entry of its own in the main menu, or a row or a shortcut on the first page of Home.

You choose them on one page. It shows the lists as the add-on has them, you tick the ones you want, several at once, and Hades puts each one in its section. Where an add-on does not say whether a list has films or series, it asks. There you can also change their order, their names and their places, and take them off. Up to 12 in each section, and 48 in each Kodi profile.

**Among the rows of the section** (since 3.1.1). Your rows can go anywhere among those that *Movies*, *TV shows* and *Videos* have by themselves, such as right below *Recently added movies*, and those can change places too. In *Edit home screen* choose a row, then *Move*, and press up or down. *Remove* takes one of *Movies* or *TV shows* off Home, and *Add rows* has it again, with its place. Until you move one, yours come after the others, as before. Each profile has its own order.

Nothing is there until you add it, and no add-on runs when you turn the PC on. A row asks its add-on when you open its section, at most two add-ons at a time and never while a video plays. What it had the last time is there at once, also without a network, and is renewed while you look. If an add-on is slow or does not answer, its row says so, with a button to try again. If it wants something from you, such as to sign in, its row says that too: nothing of the add-on opens over Home. A locked profile does not show the rows.

**Your own folders too** (since 3.1). A folder of a disk or of a server, a playlist, a list of the library or a favourite that is one of them can be a row in the same way. The page has them in *Files*, after the add-ons, with the folders of video that you added to Kodi. They show what the Videos window shows there: the titles with their pictures and their marks, and the folders beside them. They are read again when you open their section. If the disk or the server is not there, the row says so, and tries again by itself. One behind a lock is not shown.

**Where.** In the Hades look, *Edit home screen* in the empty *Movies*, *TV shows* and *Videos*. Where there are rows already, hold OK on that entry of the main menu. It is also in *Settings > Interface > Skin > Configure skin > Home*. Choose the add-on, press OK on a folder to see what it has (*Movies*, then *Genres*, then *Horror*), tick what you want and choose *Save*. Or in the add-on itself, or in the Videos window for a folder of yours: open the menu of a folder (*C* on a keyboard, a long press of OK on many remotes) and choose *Show on Home*.

### One search for everything

**What it does.** You type the words once, and one page shows what your library has, in rows of their own: movies, TV shows, collections, people, episodes and, since 3.1, genres and music. It finds the settings too: those of Kodi and of Hades and, since 3.1, those of the skin and of *Settings > LibreELEC*. It also looks in the help of each one, and what is found only there comes after what has your words in its name. OK opens the page of the setting, on it. Below them, a row of results for each add-on that you chose for it, up to 12. A slow add-on does not hold up the others. From each row you can see all the results or open the search in the add-on itself.

Capitals and accents make no difference, in any alphabet, nor does the order of the words, and the beginning of a word is enough: *corazon* finds *Corazón de niebla*. While you type, the keyboard of the TV suggests names of your library. If you have the add-on *AutoCompletion* of Kodi's repository, what it suggests comes after them.

**Live TV** (since 3.1). If you have a TV add-on, the channels and the recordings have rows too. A channel is found by its name, by its number, by what is on now and by what comes next, with or without its accents. Each one shows its logo, what is on and how much of it has gone by; one that was found by what comes next shows that, with its hour. OK puts it on, and its menu is that of Kodi, with the timers. A channel with a parental lock is found by its name and its number only, and does not say what is on. With 2,000 channels and a guide of 385,000 programs, it takes a few hundredths of a second.

**Genres** (since 3.1). "Terror" finds the genre, for movies and for TV shows apart, with how many there are of each, and OK opens its list. They are called as in your library.

The page starts with your last eight searches, to choose one without typing it again, and with the places where it searches. *Clear recent searches* forgets them. Each Kodi profile has its own, only on this PC. *Type from your phone* opens the [page for your phone](#hades-in-your-browser), whose keyboard writes on the TV.

The first search in an add-on opens in it, because that is how Hades learns where its results are. The next ones show them on the page. Where an add-on gives no way to know, its search keeps opening in it.

**Where.** *Search* on the home screen of the Hades look. To add an add-on, *Use an add-on in Hades search* on the page, or open the menu of the folder of the add-on that searches, and choose *Use in Hades search*.

### A series, a person, a collection, each on one page

**What it does.** Since 3.1, in the Hades look, a series of your library opens on a page of its own. A button goes on where you left it, *Continue with 2×05*; below are its seasons and the episodes of the one you choose, with their pictures, what you have seen and where you stopped; then who is in it, and more like it. A long season is cut in stretches, so that episode 140 is a few presses away. Go to another season and come back, and you are on the episode where you were.

A person, from the cast of a film or a series, its director or its writer, opens a page with everything of theirs that you have, and who they play in each. A collection of films has its films in order, a button to start or go on with it, and *Play all in order*.

They come from your library and need no add-on. The series of an add-on open as the add-on has them.

After a trailer you are back on the page or the information where you started it, on the button that plays the film or the series. A trailer is not counted as watched, and does not go into *Continue watching*.

**If you prefer the folders of Kodi,** each page has *View as list*, and *Series, people and collections as lists* opens them always so.

**Where.** *Movies* and *TV shows*, the search, and the information of a film. The option is in *Settings > Interface > Skin > Configure skin > General*.

### When a film would end

**What it does.** Since 3.1, the Hades look says at what time a film or an episode would end if you started it now, from where you left it: on its page, in its information and under the big title of Home. A series or a collection has no such time.

### The next episode, and past the introduction

**What it does.** Since 3.1, when the credits of an episode begin, a card in the corner offers the next one with its picture and its name. OK plays it at once. Back puts the card away for the rest of that episode. If you touch nothing, the episode ends as always: Hades never cuts the credits. The one you left there counts as watched.

It works with the series of your library and with those of your add-ons, in every look. For an add-on it is the episode that the add-on names, and where it names none, the one that comes after it in the folder where you opened it. Subtitles go up while the card is there, and it stays inside the picture of a 2.35:1 film. While it is there, the button for the next video on [your phone](#hades-in-your-browser) plays that episode too.

Hades knows where the credits begin by the chapters of the file: one with that name, in the usual languages, or a short last one. Without chapters it is the last seconds. It never looks at the picture. If something comes after the credits, the card goes when it begins. A file with a chapter named as an introduction, such as *Intro* or *Opening credits*, also gets *Skip intro* while it plays: OK goes past it.

**Two of them never appear.** If your add-on has its own window for the next episode turned on, or you have the *Up Next* service, Hades stays silent. In a list that goes on by itself, the card only says what comes and in how long, and the list does the rest.

**If you want one after another,** *Play next* does that when the credits end. After three episodes without a touch of the remote it asks whether you are still there, and without an answer it stops.

**Where.** *Settings > Player > Videos > At the end of an episode*: *Ask* (the default), *Play next* or *No*.

### What a paused film tells you

**What it does.** Since 3.1, in the Hades look, a film or an episode that has been paused for eight seconds says on the left what you may want to know: how much is left and when it ends, the chapter, two or three lines of the plot, and who is in it, with whom they play. The right half of the picture is not touched, and the subtitles stay as bright as they were.

Back takes it away until the next pause. Any other key does what it always does. It comes from what your library or the add-on already gave Hades: nothing is downloaded for it. The plot of what you have not watched is left out if you told Kodi to hide it. After a minute and a half the words are dimmed, for the sake of an OLED screen, and the screensaver comes when it should.

**Where.** *Settings > Interface > Skin > Configure skin > Video OSD > Film details when you pause*. It is on.

### The episodes, without leaving the one you watch

**What it does.** Since 3.1 the controls of the player have a button with the episodes of the series that plays. They come over the picture in a row like that of the chapters, on the one that you are watching, with their pictures, what you have seen and how long each one is. OK changes to another one, from where you left it, and Back goes on with the one that plays.

They are those of your library, or those of the folder of the add-on where you opened the episode. The add-on is asked when you open the row, and not before.

**Where.** The button *Episodes* of the player, in the Hades look and in Estuary. It is there only while an episode plays and Hades knows where it was, and a disc has its own menu for that.

### From one film to the next

**What it does.** Since 3.1, in the Hades look, the page of a film or a series goes on below its cast with what your library has around it: the rest of its collection, more with the one who leads its cast, more from its director, and others alike. OK opens the page of the one you choose, and Back returns to where you were, as many steps as you went.

A row is there only when it has something, and the page never waits for them: they arrive while you read. They come from your library and need no add-on.

**Where.** The information of a film or a series: go down, past the cast. With a mouse or a finger, the small arrow at the bottom takes you there.

### Live television

**What it does.** Since 3.1, in the Hades look, the channel that is on is marked in every list of channels and in the guide, with its name in the accent color. The controls over the picture say its number and its name, then the episode, and when the program ends if there is a guide. The list of channels over the picture changes group with left and right, with the name of the group between its arrows; the card beside it shows how far the program is, what it is about and what comes next. In the guide of a channel, a program that is not of today says its day. A television or a radio without channels says so instead of leaving the page blank.

### See the views before you choose one

**What it does.** Since 3.1, in the Hades look, the view of a list is chosen from a strip of small drawings, one for each way to show it, with the one you have marked. Only the views that this list can have are there, and the list stays in sight behind the strip.

**Where.** *Viewtype*, in the options of a list (left, or *Menu* on a remote).

The menu of a title (*C* on a keyboard, a long press of OK on many remotes) now says at its top which one it is about, with its poster, its episode or its cover.

### A screensaver for OLED screens

**What it does.** *Eclipse*, since 3.1: on a screen that is truly black, a faint eclipse drifts slowly with the time inside the moon. The light at its edge goes round once an hour, with the minutes, and it takes the colors of the Hades look you chose. Nothing stays in one place: a point of the screen is lit for about a minute at most, and all of its light is less than a thousandth of that of a white screen. It works with any skin.

**Where.** *Settings > Interface > Screensaver > Screensaver mode*. The one of a new installation is still *Dim*, Kodi's.

### Music with the screen off

**What it does.** Since 3.1.1, *Turn off the screen* in the power menu makes the picture black and leaves the sound on. For four seconds it says how to come back, and then nothing moves and nothing is lit: on an OLED screen every pixel is off. Any key, the mouse or a phone lights it again, and that first press does nothing else. While something plays, no screensaver comes and the display is not put to sleep, because most displays and receivers stop the sound with it. When the music ends or you pause it, the display sleeps at its hour as always.

With a television that [Hades is connected to](#your-tv-over-the-network), an LG (webOS) or a Sony also turns off its panel, and the light behind it, with their own order for it; the sound goes on. It lights again with the picture, and if you light it with the remote of the television, the picture comes back too. For Samsung, Google TV and Roku no public order for the panel alone was found, so there the picture is black and nothing more. An LG that you connected with 3.1 may have to be connected once more to allow it.

With a video, its sound goes on and its picture is hidden; the film is where it should be when you come back. To stop it, pause it first.

**Where.** The power menu, on the TV and in [Hades in your browser](#hades-in-your-browser). For a button of a remote, map the action `screenoff`. What it does not change is the television: some turn themselves off after hours without a key of their own remote, or show a screensaver of theirs over a black picture ([known limits](known-limits.md#your-tv-over-the-network)).

### Show the picture on another display

**What it does.** With two displays on the same graphics card, a TV and a projector for example, the power menu has *Show on* and the name of the other one. The picture and the sound go there, also in the middle of a film, which goes on from where it was with the output that suits the new display. The first time on a display, Hades asks there whether you see it well, and without an answer in 60 seconds it comes back by itself. It also comes back if that display is unplugged.

It lasts until Kodi closes: the *Monitor* setting is never changed. A disc with its menu open and a 3D video stay on their display.

**Where.** The power menu, only while another display is connected. For a button of a remote, map the action `switchdisplay`.

### Two displays at once

**What it does.** Since 3.1, off until you turn it on. Shows Hades on two displays at the same time: the TV and a projector, for example, or the TV and a small screen beside the sofa. You choose what the second one shows:

- **Same picture.** Everything that the main display shows, the film and the menus.
- **Menus, with only the film on the main display.** While a video plays, the main display shows only the film, whole and with its subtitles, whatever you do with the remote. The second one shows the rest: the controls, the volume, the messages, and the menus while you look for the next film, with the film that plays behind them. When the video ends, both show the menus.

**The main display comes first.** It keeps the size, the refresh rate and the format that it would have by itself, and a Dolby Vision film goes there in Dolby Vision as always. The second one has a size and a refresh rate of its own, and shows a film in HDR10 or in SDR as it can. The menus go there in SDR. If the graphics card has no time for both, the second one gives way step by step: a smaller film behind the menus, then the menus alone, and then nothing, with a message that says so. If you unplug the second one or turn it off, the menus are back on the main display at once and the film goes on.

**Good to know.**

- With the menus on the second display, a question that waits for an answer is there too. Keep that display in sight, or use *Same picture*.
- The menu of a Blu-ray or a DVD is part of the film, so it is on the main display.
- The sound does not move. To take the sound along, use *Show the picture on another display*, above.
- Both displays have to be on the same graphics card. In a PC with two, such as many laptops, Hades offers only the displays of the one that it uses.

**Where.** *Settings > System > Display > Second display*, and *Which display* below it. With another display connected, the power menu turns it on and off, and so does that of the page for a phone, where you choose what the second one shows. For a button of a remote, map the action `secondscreen`.

**What has been seen.** The same picture on two displays has been seen on a laptop with Intel graphics, with a TV in Dolby Vision over HDMI and the screen of the laptop. The menus on the second one, and AMD and NVIDIA graphics, have not been tried on real displays yet: the first was tried in a virtual machine with two displays.

<a id="send-the-signal-to-the-display-again"></a>

### Resend the signal to the display

**What it does.** For a TV, a projector or an AV receiver that shows no picture, or a wrong one, after a change of mode. The output goes off for half a second and on again, as if the cable had been unplugged and plugged back, with any graphics card. The film waits a few seconds and goes on where it was.

**The second time, the other form of Dolby Vision.** Since 3.1. Some TVs take two forms of Dolby Vision, Standard and Low-Latency, and with some computer stay black in one of them while the sound goes on. Where a film goes out as Standard to a TV that takes both, asking for the signal again within a minute of the first time sends it as Low-Latency. A few seconds later Hades asks whether you see it. *Yes* keeps that form for the videos to come; without an answer the film goes back to Standard in 20 seconds. (*Yes* turns on *Dolby Vision for TVs in game mode (Low-Latency)* and *Low-Latency even if the TV supports Standard*, in *Settings > System > Dolby Vision*, where you can turn them off.) No TV that stays black in Standard has tried this yet.

**Where.** Ctrl+Shift+L on a keyboard, or the green key of a remote held down while a video is on the screen. Also in the video settings of the player, and on the page for a phone, which you can read while the TV shows nothing. For another button of a remote, map the action `resendsignal`.

<a id="start-the-sound-again"></a>

### Restart the sound

**What it does.** For a receiver or a soundbar that stays silent, for instance after a pause or a jump in the film. The sound output is closed for one second and opened again, so that the receiver has to find the sound anew. The film waits for it and goes on where it was. The picture stays on.

**Good to know.** Since 3.0, a pause keeps the link of passthrough sound (Dolby, DTS) alive, so that the sound is there at once when the film goes on. For a receiver that has gone silent, that also means that a pause does not wake it, and this does.

**Where.** Ctrl+Shift+U on a keyboard, *Restart the sound* in the audio settings of the player, and the page for a phone, in *Sound* and in the list of audio tracks. For a button of a remote, map the action `RestartSound`.

### Fans and temperatures

**What it does.** Shows the temperature of the motherboard, of the memory and of each drive, and the speed of the fans, when the PC gives them. It only reads: no fan is controlled.

**Where.** *Settings > System information > Hardware*.

### Emoji

**What it does.** Names, descriptions and chapter titles with emoji show them, in color. Before, they were missing. The drawings are Twemoji's.

## Hades in your browser

**What it does.** Turns a phone, a tablet or a computer of your home into a remote control and a second screen for the TV, in the browser it already has. There is nothing to install and no account. It is new in 3.0 and off until you turn it on.

<p align="center">
  <img alt="Four screens of Hades in your browser on a phone: what plays, the remote control, the library and the picture" src="images/browser-phone.jpg" width="760">
  <br><sub>On a phone. The films are open films, as samples: <a href="../CREDITS.md#the-films-in-the-pictures">whose they are</a>.</sub>
</p>

**What it is for:**

- **Now.** What is playing, how much is left, and in one sentence what the TV is getting ("Your TV is getting Dolby Vision, as it is in the film"). The sound track, the subtitles (those of the film, a search online, or a file from the phone), lips and voices, and *Sleep timer* after the film, the chapter or some minutes. Since 3.1, the bar of a TV channel is that of its program, from when it began to when it ends by the guide; a finger on the bar sees the name of the chapter it is over, and falls on its beginning if it stops beside it; and also what the TV shows over the film, with one touch: the picture menu, the video analyser and the technical information, each button lit while it is open; surround for headphones; the next episode; and *What did they say?*, which goes back ten seconds and shows the subtitles only until the film is where it was.
- **Remote.** Arrows, OK, Back and Home, the volume, pause and stop, and the keyboard of the phone when the TV asks for text. *Gestures* is a black screen that you use without looking: swipe for the arrows, tap for OK, two fingers for the volume. Since 3.1, holding OK opens the menu of what is selected on the TV, with a short vibration where the phone has one.
- **Library.** Your library and what your add-ons have on Home, to play now or next. A series opens on the phone with its seasons, its episodes and a button for the one that comes next, and a film with who is in it, whose films and series are one tap away. The search finds the channels and the recordings as well, with what is on, and the genres (since 3.1); a guest is told of no channel and no recording. The TV goes on with what it was showing, unless you choose *Open on the TV*. What nobody has watched keeps its story, and an episode its picture, for later where the TV does (*Show information for unwatched items*, since 3.1). What comes next can be put in another order, by dragging a title or with its buttons. A guest can propose a film; the TV says who proposed it, and a phone that may use the remote says yes or no.
- **Picture.** The settings that act on the film that plays, with a button to see the original while you hold it. [Manual adjustments](#manual-adjustments), with a curve that you draw with a finger or a mouse, and [the shape of your screen](#screen-shape-and-position). The light of the film and what is heard of it, in six views, as in [the video analyser](#the-video-analyser), which you can keep in a file for a spreadsheet (since 3.1: *Save what was measured*; the browser makes it, and you see what goes in it, the title of the film too, before you save it), and a small picture of the film while it plays, up to twice a second. The film goes first: the picture is made only where the graphics have time to spare beside it, and in pause otherwise. Picture profiles and their rules, test pictures, calibration files (`.cube`, `.3dl`, `.3dlut`, `.clf`, `.cal`) sent from the phone or the computer, and the guide of a [color meter](#calibrate-the-display-with-a-color-meter), step by step with the TV. Since 3.1, [*My scenes*](#my-scenes), and *See what it does* in the controls that change the light: a drawing of what that control does to the scene that is on the TV, made with the same function that makes the picture, over how much of the scene has each light. Nothing changes on the TV until you press *Use this value*.
- **Sound.** The equalizer band by band or from a file; each speaker on its own, with its level, its distance, a test sound and which ones have their bass sent to the subwoofer; the level of the voices; and a room correction, whose files you drop on the page, with a drawing of what it does before you use it. You can also [measure the room](settings.md#measure-the-room-with-a-microphone) from here, with a microphone on the PC or with the recorder of the phone, and choose [the head of your headphones](settings.md#listening-profile). Since 3.1 it opens with *Sound analyser*: the *Sound* view of [the video analyser](#the-video-analyser), live, with a button for louder voices. The room of the speakers is there too: turn it with a finger, touch a speaker to choose it, and in *Speakers* drag it to where it is in your room, which sets its distance and can be undone. A browser without WebGL 2, or a phone that asks for less movement, shows the speakers from above.
- **Picture tuning,** on the wide screen of a computer: the picture, the meters and the settings side by side, and two tries, A and B, to compare.
- **TV,** where one is connected (since 3.1): [its picture, its volume, its input and its power](#your-tv-over-the-network).
- **Projector,** where there is one: [its own controls](#projector-control-over-the-network), which part goes with each kind of film, and turning it on and off.
- **PC.** The signal from the film to the display, what happened in the film that plays or in the last one (since 3.1), the network, the log, a report of a fault, updates, what protects this computer, the phones that may come in, and *Moments*: several settings with one touch, or at an hour. Since 3.1, also [the versions, the copies and the log of the session before](#going-back-from-a-phone), and the other systems of the PC to restart in.
- **No picture on the TV.** What the PC knows of the picture, and what to try, one thing at a time: the signal that was seen last, a safe picture (1080p at 60 Hz, without Dolby Vision or HDR), the link made again, the other display, the player or the PC started again, and a start with everything as it comes. Your own settings are kept until you decide. It works also while the player does not start, and it can save a report in the phone, with your addresses, names and keys taken out. A phone that was never let in can use the essential part of it with [a key that you make on another computer](diagnostics.md#a-key-for-a-phone-that-was-never-let-in).

**On a computer** (since 3.1). The sections are at the left, what plays is always at the bottom with its buttons, and the remote control stays at the right where the window is wide enough. All of it works with the keyboard alone: 1 to 7 for the sections, the arrows and Enter for the TV, Space for pause, R for *What did they say?*, N for the next episode, and `?` for the list.

Changes are tried first. A setting that may leave the screen black asks whether it looks right, and goes back by itself after 15 seconds without an answer. What you like is saved for every film or in a picture profile, and can be undone.

<p align="center">
  <img alt="Hades in your browser on a computer, on Picture tuning: the picture of the film with the light of its scene, the curve that Hades gives that light, drawn by hand, and the controls, side by side, and below them the light of the film so far" src="images/browser-computer.jpg" width="760">
  <br><sub><i>Picture tuning</i> on the screen of a computer. An open film, as a sample: <a href="../CREDITS.md#the-films-in-the-pictures">whose it is</a>.</sub>
</p>

### My scenes

Since 3.1. Whoever adjusts the picture does it best with a scene that they know. In the middle of a film, *Save this scene* (on the phone, or in the picture menu of the player) keeps where it is, with its picture, its title and its minute. Later, *Picture > Test > My scenes* on the phone, or *My scenes* in the picture menu of the TV, opens it and repeats about twenty seconds of it while you change the picture, until you go to another place of the film or press *Stop repeating*.

- **What is kept, and where:** on the PC only, up to 24 scenes, in the profile of Kodi that kept them (`hades-scenes.json` and a small picture of each). Each one is taken off with its own button, or all of them at once.
- **A scene of an add-on** opens through the add-on again, so it needs the add-on and its service to work that day. One that came as a plain link says that its link can end, and a scene that does not open any more says so.
- **Who sees them:** the phones with *Picture and sound* or *Administrator*. A guest or a phone with only the remote control does not know that there are any. No phone is told what the video opens with, because the link of an add-on can have the key of an account in it.
- Looking at a scene does not change where you left the film.

### Going back from a phone

Since 3.1, in *PC*, for a phone that may administer:

- **Versions:** the one you have, the newer ones, and those from before that the update channel still offers. Going back to a version that this PC had can bring back the settings of that day too. It is the update of *Settings > LibreELEC > Updates*, with the same signatures and the same limits.
- **Backups.** Of this PC: make one, put one back, or undo the last one that was put back. They have all the settings, the add-ons and the library, and are the same ones that the TV lists. Of the phone: a small file with the settings that the page can change (picture, sound, subtitles, the picture profiles and the curves), which *Picture and sound* is enough for. The file never has passwords, keys, addresses, names or anything of the add-ons, and what a phone brings is checked value by value before it is used.
- **The log of the session before,** and the hour at which Kodi closed by itself, if it did.

A version, a copy that is put back and the settings that a phone brings wait for a *Yes* at the TV.

**Letting a phone in.** On the TV, *Add a phone* shows a code for the camera of the phone. The same number appears on the phone and on the TV, and you choose on the TV what that phone may do:

| Permission | Permissions |
| --- | --- |
| Guest | For one day: pause, change the volume and propose a film |
| Remote control | Use the whole TV, except changing settings and installing add-ons |
| Picture and sound | The same, and adjust the picture and the sound |
| Administrator | Everything, with the settings, the add-ons and the files |

*Phones with access* lists them, changes what each may do and removes them. A phone that is not used for three months has to ask again. There is room for 16 phones: when every place is taken, the next one is told so, on its screen and on the TV, and you choose which to take away.

**For home automation.** A program of your home can have a key of its own, which does only what you tick when you make it, such as pausing the film or (since 3.1.1) turning the screen off and on, and learns nothing of what plays. The TV asks before the key is made. The page shows it once, to the phone that made it.

**On the Home screen of the phone.** *This phone* says where the menu of your browser has it, and it gets an icon of its own. On an iPhone it opens as an app, without the bar of the browser; an iPhone keeps what an app knows apart from Safari, so the TV has to let it in once more. The browsers of other phones install only pages that come over https, which a page of your own home does not: there the icon opens the page in the browser, and *This phone > Full screen* takes the bars away. The browser asks for a touch each time, so that is when it happens, and if you leave the whole screen it stays so until you open the page again. On a computer, *This phone > Install Hades* says where the browser has it.

**Where.** *Settings > Services > Control > Hades in your browser*, off by default. The phone has to be on the same home network, and the firewall (*Settings > LibreELEC > Network*) must not be set to Public. The page opens in the language of the phone or of the computer, and you can choose another of its 72. It cannot turn the PC on: no browser can. Apps such as Kore and Yatse work as before and do not need this. [Known limits](known-limits.md#hades-in-your-browser) and [the settings](settings.md#services--control) have the details.

**The code.** It is open source, under GPL-2.0-or-later: the page and the program that gives it, [in this repository](../packages/mediacenter/hades-web), and the part inside the player, in `xbmc/network/hadesweb` of [the Kodi of this build](https://github.com/hadesdevls/xbmc). The three libraries that encrypt the connection, noble-curves, noble-ciphers and noble-hashes, are under the MIT license. It is made for this build and needs its player: as it is, it does not work with another Kodi. Whoever wants to write another client has [the protocol](phone-protocol.md) and a small one in Python to begin with.

## The system

### Your language from the first page

**What it does.** Since 3.1.1 the languages of Kodi come in the image: 79 besides English. You choose yours on the first page of the first start, and the rest of it, its keyboard, the menus and the settings speak it at once, without a network. Until 3.1 only English was there, and the others were downloaded once there was a network. The same goes for the language that you left ready in the installer, for a clean start, and for a language that you choose later in *Settings > Interface > Regional*.

**Newer translations.** Kodi still updates your language from its repository when there is a newer one. [More about them](languages.md).

### Safe defaults

Hades is made for a PC that also holds your other disks and your Windows. The internal disks are hidden when it runs from USB, file sharing is off until you turn it on and then has a password, and the update server of LibreELEC is not used. With guest access to media, the standard configuration also offers a read-only `Update - Help` share. *Settings > LibreELEC > Services > Samba > Open all shares without a password* opens the system shares too. *Minimal user agent* (*Settings > System > Internet access*, Expert, off) tells servers only Kodi, its version and the platform. Every one of these can be turned back on, and *Network access* (*Settings > LibreELEC > Services*) sets the network ones as LibreELEC has them in one choice, after showing what changes. The defaults are listed with the reason in [Security and defaults](security-and-defaults.md). Since 2.0 the system is also sealed while it runs (below).

### The boot seal

**What it does.** Just before the system starts, its first program seals it, and only a restart takes the seal away. Until then the kernel refuses, to every program, root and add-ons included: writes to the boot partition (except the diagnostics) and to the system disk outside its storage partition; changes to the firmware variables other than the next start; reads of the computer's Secure Boot key; and new firmware for devices. Changes to the boot menu that you ask for in the settings are made at the next start, which then restarts by itself. What lowers the protection (showing the internal disks, a start without the seal, going back to an older release, an update placed by hand that is not checked) waits at that start for a person at the computer: the power button, or a code of 12 arrows shown on the screen, typed with the arrows of a keyboard or of a remote with its own USB receiver and then OK or Enter, within 60 seconds. The remote of the TV over HDMI-CEC does not reach that screen.

**Where.** *Settings > LibreELEC > System > Seal* says whether this start is sealed, and can ask for one start without it, or every start without it, as in LibreELEC. What it does not cover: [Known limits](known-limits.md#the-pc).

### The system file checked as it is read, and what protects this computer

**What it does.** Since 3.0 each part of the system file is checked when it is read, against a list signed when the build was made; nothing is read in advance, so the start does not wait for it. You can change that file, or use a build of your own: a build of your own starts checked as well, and a changed file is asked about at the computer with Secure Boot on, where you can allow it for every start; with Secure Boot off it starts without a question. *Protection status* says line by line what protects the start, and what LibreELEC Hades keeps in the computer outside its drive, which you can take away.

**Where.** *Settings > LibreELEC > System > Seal > Protection status*. More in [Security and defaults](security-and-defaults.md#the-system-file).

### One choice for the protection

**What it does.** Since 3.0 one setting says how much LibreELEC Hades looks after: *Default*; *Maximum*, which also asks before anything new starts by itself; or *Everything off, as in LibreELEC*, with no seal, no checks and no questions. Each part can still be chosen by itself. The computer is yours, and off means off.

**Where.** *Settings > LibreELEC > System > Seal > Protection level*. More in [Security and defaults](security-and-defaults.md#one-choice-for-all-of-it).

### What starts by itself

**What it does.** Since 3.0 a notice names each new script, service or add-on that runs at every start without being opened, once, and a list shows all of them, where each can be turned off and on again with nothing deleted. If you choose it, what is new waits until you allow it at the computer. What you had on the day of the update counts as seen.

**Where.** *Settings > LibreELEC > System > Seal > Startup items*. More in [Security and defaults](security-and-defaults.md#what-starts-by-itself).

### A clean start

**What it does.** Since 3.0 the system can start once with nothing of yours, for when something misbehaves: from the settings, from another computer with an empty folder named `clean-start` on the partition `LIBREELEC`, or offered at the computer when Kodi did not come up three times in a row. From there you can turn something off or put back a copy of your settings. Nothing is deleted, and the start after it is as always.

**Where.** *Settings > LibreELEC > System > Seal > Clean start (once only)*. More in [Security and defaults](security-and-defaults.md#a-clean-start).

### Your settings after a power cut

**What it does.** Since 3.1.1 a power cut, a full drive or a crash while something is being saved no longer costs you your settings. Each file is written whole beside the one in use and takes its place in one step. That goes for the settings, the profiles, the sources, the passwords, the favorites, the settings of each add-on and those of LibreELEC. If one of them comes out damaged anyway, from a failing USB drive for example, its last good copy is used. Where there is no copy, everything that can still be read is used, and the rest is as on a new installation. A notice says which file it was, and the damaged one is kept beside it, with `.damaged` at the end of its name. A power cut while Kodi creates a library no longer leaves it unable to start.

**Where.** Nothing to set. More in [How it works](how-it-works.md#the-files-that-keep-your-settings).

### A new Secure Boot key

**What it does.** On a computer whose Secure Boot key was made by a LibreELEC Hades before 2.0, it makes a new key, signs its own start with it, and has the firmware delete the old one, so that nothing signed with the old key starts on that computer any longer. It takes three starts and two blue screens of the firmware, where you choose "Enroll MOK" and then "Delete MOK" and type a code that Kodi shows. If the blue screen offers "Reset MOK", do not choose it: choose "Continue boot". Nothing forces the change, and a power cut at any moment leaves a computer that starts.

**Where.** *Settings > LibreELEC > System > Seal > Secure Boot key*, shown only with Secure Boot and such a key.

### The Secure Boot key in the TPM

**What it does.** On a computer that starts with Secure Boot and has a TPM 2.0, its security chip keeps the key that signs LibreELEC Hades, and gives it only to LibreELEC Hades while it starts, so another system of the computer cannot read it from the drive. It is off until you turn it on. Nothing that Windows or another system keeps in the TPM changes, and a TPM that does not give the key never stops the start: a new key is confirmed at the computer before the next update. More in [Security and defaults](security-and-defaults.md#the-secure-boot-key-in-the-tpm).

**Where.** *Settings > LibreELEC > System > Seal > Keep the Secure Boot key in the TPM*.

### An encrypted storage

**What it does.** It encrypts the storage of LibreELEC Hades: settings, add-ons, their passwords and your files. Whoever takes the drive out of the computer, or copies it, cannot read any of it. Your computer opens it by itself with its TPM 2.0, or with a PIN that you type at each start, and you keep a recovery key of 48 digits for any other computer. What is there is encrypted in its place, a power cut does not lose it, and you can take the encryption off the same way. More in [Security and defaults](security-and-defaults.md#an-encrypted-storage).

**When you would want it.** With LibreELEC Hades on a USB drive that you carry, or with accounts in it that matter to you.

**Where.** *Settings > LibreELEC > System > Storage encryption*.

### Write access to a partition of an internal disk

**What it does.** The internal disks are hidden, or shown read-only. *Partitions with write access* lets you choose a partition that LibreELEC Hades may write to. It is off for every partition until you choose one. Each time the partition is mounted it is checked first, and it is mounted read-only, with a notice, if Windows or the system it belongs to did not close it cleanly (Fast Startup, hibernation, a power cut) or it has errors. It also stays read-only if Hades cannot verify its state. An unrecognized NTFS flag alone does not establish that Windows shut down improperly. File sharing writes to it only with a password.

**Where.** Open *Settings > LibreELEC > System > Internal disks*. If the disks are hidden, turn on *Show the internal disks (read-only)*, restart and confirm at the PC. Open *Visible internal partitions*, select the partitions you want to see and press **OK**. The next list, *Partitions with write access*, appears if any of those partitions qualify. Select only the ones you want to write to. Confirm the change and follow the prompt at the PC on the next start.

### Turning the PC on over the network

**What it does.** A phone, a remote control app or another computer of your network can turn the PC on, or wake it from sleep, with a Wake-on-LAN message. This was always on; now there is a switch for each network card that can do it, with the address that the message needs in its name.

**Where.** *Settings > LibreELEC > Network > Wired Networks > Turn On over the Network*, on by default. Its help says what to look at in the BIOS if the PC does not turn on.

### Add-ons installed whole

**What it does.** Installing or updating an add-on, with all that it needs, is one change: either everything is in place or nothing changed. If the power goes out in the middle, the next start puts back what there was, with its settings. An optional part that you turned off stays off. Nothing to set.

<a id="drivers-that-do-not-start"></a>

### Disabled drivers

**What it does.** A driver that you tick does not start, from the next start on and through updates, for a device that keeps the PC from starting (issue #14).

**Where.** *Settings > LibreELEC > System > Drivers*, Expert.

### Updates from Hades itself

**What it does.** From 1.2, Hades looks on GitHub every six hours for a newer version of itself and tells you when there is one; *Available Versions* shows it, asks, downloads it and restarts to install it. Only a version signed by LibreELEC Hades, newer than yours and whole is taken, and looking sends nothing about your system. "Auto" downloads by itself and installs at the next start.

**Where.** *Settings > LibreELEC > Updates*. How it is checked: [Updates from the system itself](how-it-works.md#updates-from-the-system-itself).

**From 2.0.** *Available Versions* lists the newer and the older releases, and installs an older one after a question, with a copy of your settings. A release that the publisher withdrew, usually for a security problem, is not offered, and a system that runs it says to update. Before each update the system keeps a copy of your settings (*Keep a copy of the settings before an update*, on by default): the two newest are kept, and *Restore the settings kept before an update* puts one back. A copy that would leave out a folder that cannot be read is not made, and the copies before it are kept.

**On trial until you see it.** Since 3.1, a new version that does not get to show its interface in three starts in a row goes away by itself: the next start puts back the version that you had, with everything of yours as it was, and says so. If the new one works but you would rather have the one before, *Available Versions* keeps it while there is room, with nothing to download. [How it works, and what it does not cover](updates.md#a-new-version-is-on-trial-until-you-see-it).

**A file copied by hand.** From 1.2.3, an update copied into the `Update` folder that is not signed by LibreELEC Hades is installed only once you allow it on the screen, which names the file; *Ask before installing a manually copied update* turned off installs any, as in LibreELEC. [How updates are kept safe](updates.md).

### The Windows installer

**What it does.** Writes the image to a USB drive or a secondary disk, updates it without touching your settings, and removes it. It shows each drive's model and serial number, asks you to type a word first, and checks what it wrote. It speaks 18 languages, and in Arabic, Hebrew and Persian its window goes from right to left. *Download...* gets the newest release, or an earlier one that has not been withdrawn, and keeps it only when it matches the signed list of releases. When a restart meant for LibreELEC Hades came back to Windows, it says so the next time it is opened, with the key of the boot menu. Since 2.0 it removes LibreELEC Hades only where its two partitions are one: the second holds an ext4 file system and the boot menus of the first start the system with it. Before it does, it names each partition that goes, with its number, its size and its label, and its log names the drives and partitions by names of its own for that run, not by their serial numbers and identifiers. Since 3.0 it can keep part of a USB drive as [a space for films](install.md#a-space-for-films), and [move LibreELEC Hades to another disk](install.md#move-to-another-disk) with your settings, your add-ons and your library. It can also leave the answers of the first start ready before the drive leaves the PC, copy your settings into a file with a password, which LibreELEC Hades puts back, and [overwrite everything that a drive held](install.md#before-you-give-a-drive-away) as it removes LibreELEC Hades, for a drive that you give away. Since 3.1 it asks a drive to [go back to the previous version](install.md#go-back-to-the-previous-version) its last update, says before it writes that this PC has Secure Boot turned on, and ends with the steps to follow, the key of the boot menu of PCs like yours and a code that takes the guide to your phone.

### The installer for Linux

**What it does.** `LibreELEC-Hades-Installer.py`, one Python file in each release, does on Linux what the installer for Windows does: it writes LibreELEC Hades to a USB drive or a memory card, optionally to start with Secure Boot, after it checks the image against the signed list of its release; it updates a drive with the update file of a release, keeping its settings; it downloads a release and checks it; it makes the PC forget a drive that it starts with Secure Boot; it starts LibreELEC Hades once at the next start from an entry that the firmware already lists; and it writes LibreELEC Hades to a whole disk inside the PC that this Linux does not use, after it shows the disk and you type a word and the last 4 characters of its serial number. Its log, readable by its owner only, names the drives and partitions by names of its own for that run. Since 3.0 it has a window (a menu in the terminal where there is no Tk or no display) that runs as you and asks your system for the rights of root only for what works on a drive; it takes the answers of the first start before you install, says what you will have with the graphics card and the display of this PC, checks and repairs a drive, copies its settings into a file with a password and its diagnostics, and takes LibreELEC Hades off a drive; it can keep part of a USB drive as [a space for films](install.md#a-space-for-films), and [move LibreELEC Hades to another disk](install.md#move-to-another-disk). Since 3.1 it also asks a drive to [go back to the previous version](install.md#go-back-to-the-previous-version). It speaks 18 languages, Arabic, Hebrew and Persian from right to left among them. See [Installing](install.md#with-linux).

### Boot menu

**What it does.** Four entries (start, start and see the disks of the PC, try without saving anything, install on a disk), a wait of 5 seconds by default (10, 5, 3 or 1, in *Settings > LibreELEC > System > Boot menu*, kept by every update), and no second menu after an update. The first and the third keep each device to its own memory where the PC has an IOMMU.

Since 1.1, on a UEFI PC, the picture of the start (the eclipse over the name, on black) stays on the screen from the moment an entry starts until Kodi shows its interface, with no black box, cursor or line of text, on every display at its own size, also where the NVIDIA driver loads after the start; the line of the version shows only with an error. If Kodi stops three times in a row, every display says so, with what to do and the version.

Since 3.0 everything that comes before the interface has the look of the rest: the boot menu, an update and how far it is, the first start of a drive, the factory settings, a backup put back, the questions at the PC and the notices. They are in the language that you chose, and in English before that. Where a screen may leave you without a next step, it has a code for your phone that leads to [the steps, one by one](screens.md). With several displays, the one that the interface takes says so, and the others name it, where that is known beforehand. No start is longer for it, and where a screen cannot be drawn there is the text of before. On a wide display that the firmware leaves in 1024x768, the boot menu takes a mode of the shape of the display where the firmware offers one, and a monitor that takes long to say what it is gets its picture in its own shape once it answers.

<p align="center">
  <img alt="The boot menu of LibreELEC Hades: the eclipse on the right, and an entry for each way to start, with a line that says what it does" src="images/boot-menu.png" width="760">
  <br><sub>The boot menu on a UEFI PC (a capture of the real menu in a virtual machine).</sub>
</p>

### LibreELEC Hades beside other systems

**What it does.** For a PC that also has Windows, SteamOS or another Linux (since 3.0):

- **Go to the other one from the power menu.** *Restart into Windows*, *Restart into SteamOS*, or *Restart into another system* with a list, for that one time. The start after it goes by the order that the PC has.
- **Choose at every start,** if you want to: a menu before anything starts (*Choose the system at startup*), or a question on the screen of LibreELEC Hades once it is up, which every controller that works there can answer (*Ask which system to use at startup*). Both are off by default. On a PC that starts the other system first, *Start Hades again after a shutdown* (since 3.1) brings the question back the next time too.
- **Share a disk with another Linux.** *Install on a disk*, in the boot menu, can use the free space of a disk that has another Linux, without touching its partitions, and take LibreELEC Hades away again.

LibreELEC Hades never puts itself first in the boot order of the PC, and never changes or removes the entries of other systems.

**Where.** The power menu; *Settings > LibreELEC > System > Boot menu*; and *Settings > System > Power saving* for the question. How each works: [Windows and LibreELEC Hades on one PC](install.md#windows-and-libreelec-hades-on-one-pc) and [beside another Linux](install.md#beside-another-linux-on-one-disk).

### HDMI-CEC

**What it does.** The remote of the TV controls Kodi over HDMI-CEC with a Pulse-Eight USB adapter, as in LibreELEC, and also through a DisplayPort-to-HDMI adapter that carries CEC over the DisplayPort cable, and on SECO boards (UDOO x86). Over DisplayPort on Intel graphics, CEC keeps working through changes of display mode and hot-plug storms: the kernel keeps reading it while the port's interrupts are off and no longer drops the CEC address at every check of the port, Kodi claims the address again when a claim fails, and `kodi.log` says when CEC is lost and when it is back. The keys work sooner after a start where an amplifier answers slowly, and faults of libCEC that could close Kodi are fixed. The red key of the remote opens the player information. Through an adapter on an output that does not carry the picture (an AV receiver for the sound only), Kodi no longer switches the TV's input; turning CEC off takes the PC off the bus at once; and an adapter that comes back, or is plugged in later, is found without restarting Kodi.

Since 3.1 it also works through the controller of the PC itself, on the Steam Machine and on the Chromeboxes that Linux knows. Nobody has tried either yet.

### The Steam Machine

**What it does.** The remote of your TV works in Hades through the HDMI port of the PC, with nothing else connected. The light bar on the front, which pulses from the moment you turn the PC on until a system says something else, goes out while a video plays and is steady in the menus, in the color that the PC starts with. SteamOS finds it as it left it.

**Where.** *Settings > System > Display > Light bar*: *Off during videos* (the default), *Always on*, *Always off* or *As this PC has it*, and its brightness. HDMI-CEC is in *Settings > System > Input > Peripherals*, as on any other PC. Since 3.1. Not tried on a Steam Machine yet: if you have one, tell me what the light and the remote do.

### PCs with several graphics chips, and laptops

**What it does.** Kodi starts on the TV, whichever chip it is connected to. If you connect the TV later, it moves there: on the same graphics without a restart (it asks first, and goes after a few seconds without an answer), on other graphics with one. *Settings > System > Display > Monitor* picks the display by hand. Outputs that Kodi does not draw on are turned off, except the one whose sound Kodi uses, and one that the file `hades-keep-outputs` keeps on, which keeps its sound too.

**Chromebooks** with Intel graphics: the drivers of the ChromeOS embedded controller and of the DisplayPort mode of USB-C load on Chromebooks, so a hub or an adapter on the USB-C port gets a picture. Based on the work of Felix Oghină.

### The clock of the PC

**What it does.** Hades never writes the clock of the PC, so Windows keeps the right time. Once the time has been taken from the internet, it measures whether that clock keeps local time, as Windows keeps it, or UTC, as a PC without Windows does, and reads it that way from the next start. **Where:** *Settings > LibreELEC > System > OS Configuration > Hardware clock*: Automatic by default, or "Local time" and "UTC" by hand.

### The frame of the video

**What it does.** Saves the frame of the film alone, without menus, the player information or subtitles, as `videoNNNNN.png` in the screenshot folder, with an SDR copy beside it when the video is HDR. It is saved at the video's own size wherever it can be drawn so (a 4K Dolby Vision film on a 4K output, and the videos that Kodi draws itself); a picture that Hades maps or upscales to the screen is saved at the size it is shown, and the notice says so. Asked for in issue #30.

**Where.** Shift+Print Screen on a keyboard, or *Save video frame* in the video settings of the player, which a remote reaches; any key can be mapped to `TakeScreenshot(video)`. Print Screen still saves the whole screen, as in Kodi. The screenshot folder is in *Settings > System > Logging*.

### HDR photos

**What it does.** An AVIF or HEIF photo in PQ or HLG is shown through the same output as HDR videos: as HDR10 or HLG on an HDR display, mapped to SDR otherwise, in the slideshow too. Since 2.0, a JPEG photo with a gain map (Ultra HDR, ISO 21496-1), and an AVIF or HEIF photo with an ISO 21496-1 gain map, are shown in HDR on an HDR display, made for its peak, and as before elsewhere. The output goes back to that of the menus when you leave it. Other photos are shown as before. HDR screenshots carry their mastering display and content light level in the PNG file, so HDR viewers show them as the TV showed the video.

### Photos that move, and photos in wide color

**What it does.** Phones save a clip of a few seconds with many photos (Live Photo on an iPhone, Motion Photo on Android). When you look at your photos one by one, the clip plays once in the place of the photo, with its sound. A slideshow shows the photo only. The clip of an HDR photo that goes out in HDR does not play.

A photo made in wider colors than SDR, such as the Display P3 of many phones, is now shown with the colors of the photo. Before, it looked a little pale.

**Where.** *Settings > Media > Pictures > Play the clip of moving photos*, on by default. The colors need no setting.

### Resetting the settings of Hades

**What it does.** Sets the options that LibreELEC Hades adds (picture, Dolby Vision, HDR, 3D, upscalers, subtitles, sound, the lens memories and picture modes of a projector, Hades in your browser and the question of which system to start) back to their defaults, after saying how many change. What Hades knows about your display or projector (its peak brightness and colors, the fine adjustments, the shape of the screen, the lens memories and picture modes) and *Hades in your browser* stay, unless you choose *Everything*. It does nothing while something plays, and says so if the settings could not be saved. The connection to a projector, the files of the 3D LUTs, the variety of a language, the phones you let in, the values that Hades measures and keeps, Kodi's own settings and the settings of LibreELEC are kept. **Where.** *Settings > System > Display > Reset LibreELEC Hades settings*, at the end of the page.

### The diagnostic report and switch

**What it does.** *Create a diagnostic report* makes one file, at once, with what is needed to find out why something does not work, every part of it through a filter that takes out what is private, and offers to copy it to a USB drive. *Save diagnostics at every start* keeps such a record of each start, for problems that only a start shows; the boot menus then also have the kernel write a line for each driver that it starts, so a start that stops while drivers load leaves the driver it was in. Both send nothing anywhere. **Where:** *Settings > LibreELEC > System > Submit Log*. See [diagnostics](diagnostics.md).

### For add-on authors

`Player.Process(video.sidedata)` gives the Dolby Vision and HDR payloads of the picture on screen, in the same format as the CoreELEC builds, so that add-ons that read them work. `Player.Process(videooutputhdrtype)` and the output transfer function now report what the graphics driver holds, not what Kodi asked for. Nothing is collected until an add-on reads the label.

### For skins

What a video is and what goes out to the display and the receiver (among them the badges of the picture and the sound, the mode, signal, depth and VRR of the output, and the speakers) is published as properties of the Home window once playback has settled and again after each change, with the player information closed too; and what the display declares, from the start and after each hot-plug event. [For skins](skins.md) lists them.
