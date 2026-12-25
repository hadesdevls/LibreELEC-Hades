<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/header-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/header-light.png">
    <img alt="LibreELEC Hades: an eclipse at the instant of its first light, beside the name" src="docs/images/header-light.png" width="100%">
  </picture>
</p>

<p align="center"><b>Native Dolby Vision, HDR10+, HD audio and 3D from your PC, on LibreELEC.</b></p>

<p align="center">
  <a href="https://github.com/hadesdevls/LibreELEC-Hades/releases/latest"><img alt="LibreELEC Hades, the latest version" src="docs/images/version.svg" height="28"></a>
</p>

<p align="center">
  <a href="https://github.com/hadesdevls/LibreELEC-Hades/releases/latest">Download</a> &nbsp;|&nbsp;
  <a href="#installing-and-starting">Install</a> &nbsp;|&nbsp;
  <a href="#what-it-does">What it does</a> &nbsp;|&nbsp;
  <a href="docs/settings.md">Settings</a> &nbsp;|&nbsp;
  <a href="https://forum.libreelec.tv/thread/30682-x86-64-hadesdevls-builds-libreelec-hades-native-dolby-vision-hdr10-and-3d/">Forum</a> &nbsp;|&nbsp;
  <a href="https://github.com/hadesdevls/LibreELEC-Hades/issues">Issues</a>
</p>

LibreELEC Hades turns the PC you already have into the player of your home cinema. It is a build of [LibreELEC](https://libreelec.tv), which makes a 64-bit PC run Kodi and little else, and it keeps all of it. What it adds is what a home cinema asks of a PC: Dolby Vision sent to the TV over HDMI the way Dolby Vision players send it, including profile 7 with its full enhancement layer, HDR10+, 3D from Blu-ray and MV-HEVC, Dolby Atmos and the other HD sound formats passed to your receiver untouched, and the tools of a calibrated home cinema.

**Try it in three steps:** [download it](https://github.com/hadesdevls/LibreELEC-Hades/releases/latest), write it to a USB drive with the installer for Windows or Linux, and start the PC from that drive. It takes a few minutes and changes nothing in Windows.

<p align="center">
  <img alt="The player information of LibreELEC Hades over a Dolby Vision profile 7 film: the path of the signal from the film through Hades to the TV, the details of each part, and a bar with the graphics, the memory and the button for the output of the video" src="docs/images/player-information.jpg" width="100%">
  <br><sub>The player information (press O) says what the film carries, what LibreELEC Hades does with it and what reaches the TV.</sub>
  <br><sub>Sample film: Cosmos Laundromat, an <a href="CREDITS.md#the-films-in-the-pictures">open film</a> that is free to use and has a Dolby Vision master of its own, of 4000 nits. The light of the scene is its own; the enhancement layer (FEL), the other levels, the sound and the TV are an example, those of a 4K disc on a Dolby Vision TV.</sub>
</p>

## A look around

<table>
  <tr>
    <td width="50%" valign="top">
      <img alt="Home in the Hades look: the artwork of the selected film behind a row of rounded cards" src="docs/images/home.jpg" width="100%">
      <br><b>The Hades look.</b> A home screen led by the artwork of what you choose. Kodi's Estuary is there too, and stays the default.
      <br><sub>Sample library, of <a href="CREDITS.md#the-films-in-the-pictures">open films</a> that are free to use.</sub>
    </td>
    <td width="50%" valign="top">
      <img alt="The video analyzer over a film in HDR: the light of the picture, where each brightness goes, and its colors" src="docs/images/video-analyzer.jpg" width="100%">
      <br><b>The video analyzer.</b> The light of the film, what your screen can show of it, and where each brightness goes.
      <br><sub>Sample film: <a href="CREDITS.md#the-films-in-the-pictures">an open film</a>, free to use.</sub>
    </td>
  </tr>
  <tr>
    <td valign="top">
      <img alt="Hades in your browser on a phone: what plays, and the picture adjusted from the phone" src="docs/images/browser-phone.jpg" width="100%">
      <br><b>Hades in your browser.</b> Your phone, tablet or computer as the remote, with nothing to install.
      <br><sub>Sample library, of <a href="CREDITS.md#the-films-in-the-pictures">open films</a> that are free to use.</sub>
    </td>
    <td valign="top">
      <img alt="The picture by hand over a film: the list of what can be changed, from the midtones to a curve of your own, each with its value and what it does" src="docs/images/picture-by-hand.jpg" width="100%">
      <br><b>The picture by hand, and calibration.</b> Adjust it with the film in front of you, or let a color meter guide you.
      <br><sub>Sample film: <a href="CREDITS.md#the-films-in-the-pictures">an open film</a>, free to use.</sub>
    </td>
  </tr>
  <tr>
    <td valign="top">
      <img alt="The Audio page of the player information: the sound that goes out, and the speakers on a plan of the room" src="docs/images/player-information-audio.jpg" width="100%">
      <br><b>Your speakers.</b> A plan of the room with the ones that get sound, and what your receiver declares.
      <br><sub>The values are an example, of a film with Dolby TrueHD Atmos 7.1.</sub>
    </td>
    <td valign="top">
      <img alt="The installer for Windows: the version it installs, signed and complete, the drives to choose from, and what happens to the one you choose" src="docs/images/installer-windows.png" width="100%">
      <br><b>The installers.</b> For Windows and for Linux: they list only the drives that they may write, and read back what they wrote.
    </td>
  </tr>
</table>

<sub>Screens of LibreELEC Hades 3.0, taken in a virtual machine and, for the installer, in Windows. The films in them are open films of the Blender Foundation and Blender Studio, free to use under Creative Commons licenses and shown only as samples: <a href="CREDITS.md#the-films-in-the-pictures">their authors and licenses</a>. The profile 7 with FEL, the sound, the TV, the receiver and the projector are examples, filled in for the pictures.</sub>

**Seen on video:** [Lon.TV tried LibreELEC Hades](https://www.youtube.com/watch?v=l3ZxRpUobhc) on two PCs, with Dolby Vision FEL, Dolby TrueHD Atmos and DTS:X.

> **Unofficial.** LibreELEC Hades is a personal build, not made, supported or endorsed by Team LibreELEC, Team Kodi, Dolby, HDR10+ Technologies, NVIDIA, AMD or Intel, so please ask for help with it here and not there. [NOTICE.md](NOTICE.md) has the trademarks and licenses.

## What it does

The overview, by subject. **[Extras of Hades](docs/features.md) explains every feature, one by one, with the setting that controls it.**

[Dolby Vision](#dolby-vision) &nbsp;|&nbsp; [HDR and the picture](#hdr-and-the-picture) &nbsp;|&nbsp; [Motion](#motion-and-timing) &nbsp;|&nbsp; [Sound](#sound) &nbsp;|&nbsp; [3D](#3d) &nbsp;|&nbsp; [Subtitles, discs and streams](#subtitles-discs-and-streams) &nbsp;|&nbsp; [Menus and remote](#the-menus-and-a-remote-in-your-browser) &nbsp;|&nbsp; [Home cinema](#a-home-cinema) &nbsp;|&nbsp; [Safety](#safe-on-a-pc-that-also-runs-windows) &nbsp;|&nbsp; [Setting up](#easy-to-set-up-and-to-check)

### Dolby Vision

What the disc or the stream carries reaches the TV, and the TV does the rest.

- **Native Dolby Vision over HDMI.** Each picture is rebuilt as the Dolby Vision specification defines it, the full enhancement layer of profile 7 included, and sent with the metadata of every frame; the TV does its own Dolby Vision processing, as with a certified player. Profiles 5, 7 and 8.1, on NVIDIA, AMD and Intel graphics, also through a passive DisplayPort adapter and through DisplayPort to HDMI converters that leave the picture untouched.
- **For every kind of TV input:** Low-Latency Dolby Vision for an input in game mode, the older signaling that some TVs of 2016 ask for, and Dolby Vision for the menus, so the TV does not switch its picture mode when a film starts or ends.
- **Where Dolby Vision cannot go out natively,** it plays as HDR10 rebuilt from the Dolby Vision data, or as SDR, and the player information says why in one sentence.
- **HDR10, HDR10+ and HLG as Dolby Vision,** if you choose, for a TV without HDR10+ or whose Dolby Vision picture you prefer.
- **Native Dolby Vision in the shape of your screen,** if you choose: a film made smaller for a scope screen or a painted frame, with the metadata of every picture.
- **The light of a whole film** drawn as a graph, and **picture profiles** that give some films settings of their own.

### HDR and the picture

Every kind of HDR goes out as it should, and the picture can be fitted to the display you have, a projector included.

- **HDR as it should be sent:** HDR10+ with the metadata of each frame, HLG, and HDR at 10 or 12 bits where an HDMI 2.0 link would carry RGB at 8.
- **For projectors and displays that map HDR poorly,** LibreELEC Hades maps HDR10, HDR10+ and Dolby Vision to the peak, the colors and the black of your display, Dolby Vision with the studio's trims and HDR10, if you choose, scene by scene (dynamic tone mapping). A display without HDR gets HDR mapped to SDR with the reference method of ITU-R BT.2390.
- **Upscalers** for videos smaller than the screen: RAVU, FSRCNNX and AiUpscale, and ArtCNN and ACNet for animation.
- **Sharper color edges and smooth gradients** in what Kodi draws: the color of the video is put where the video places it, and fades show no steps.
- **The picture by hand:** white, greys, tone, gamma, saturation and color, adjusted with the film in front of you, kept for each display and each kind of video, and compared with the original while you hold a button.
- **Calibration:** a guide that measures the display with a USB color meter and makes the correction, on the TV or on your phone; a 3D LUT for each display (from Calman, ColourSpace, DisplayCAL or madVR); and test patterns in SDR, HDR10 and Dolby Vision that play the way your films do.
- **A video analyzer:** the light of the film and what the screen can show of it, waveforms, and the colors on the CIE chart, opened from the player information.
- **The film fitted to a screen of its own shape,** a film whose black is grey put right, and burnt-in subtitles that do not change the light of a scene.
- **The frame of a film saved alone,** without menus or subtitles, and **HDR photos** shown in HDR.

### Motion and timing

- **The refresh rate of each video:** progressive video at its exact rate (25 fps at 25 Hz, 29.97 fps at 29.97 Hz), and Dolby Vision never changes it. Films at 48 frames a second can play at 48 Hz on displays that take it and do not say so. On a display with variable refresh rate (VRR), an SDR or HDR10 video can play at its own rate without a change of mode.
- **Picture in step with its sound:** each frame is measured as it reaches the screen and shown with its sound.
- **Filmmaker Mode by itself:** the TV is told that a film is a film, so a TV with an automatic Filmmaker Mode switches to it.
- **DVDs and films stored as interlaced video** play at the rate of the film, each picture once.

### Sound

Your receiver gets the sound as the disc has it. What the PC decodes can be corrected for your room.

- **Dolby TrueHD and Dolby Digital Plus with Atmos, and DTS-HD, passed to your receiver untouched,** and kept through a pause and a seek.
- **A plan of your speakers** in the player information: which ones get sound, and what your receiver declares.
- **Passthrough, proposed:** LibreELEC Hades asks once whether to play test chimes in the formats that your receiver declares, and switches on only those you hear.
- **An equalizer, room correction and the settings of each speaker** for the sound that the PC decodes, from the files of REW, AutoEq, Peace or Equalizer APO.
- **Bluetooth headphones and speakers in aptX, aptX HD or LDAC.**
- **Surround on a TV that takes only stereo PCM,** encoded to Dolby Digital Plus 5.1 where the TV takes Dolby Digital.

### 3D

- **Blu-ray 3D (MVC) and MV-HEVC,** the spatial videos of an iPhone or a Vision Pro and Dolby Vision 3D films (profile 20) included, in frame packing, side by side or top and bottom, on 3D TVs and projectors, passive 3D TVs and AR glasses, with subtitles and menus placed in front of the picture.
- **The 3D picture as you like it:** nearer or farther, brighter, or with the eyes swapped, and a picture profile for 3D films alone.

### Subtitles, discs and streams

- **Subtitles out of the picture:** in the black bar under a wide film, kept where you move them, and matched to the speech when a subtitle file was made for another release.
- **Picture subtitles** (PGS, VobSub) dimmed where they are too bright, made for HDR or SDR as the film is, resized, and placed where text subtitles go.
- **Blu-ray Java menus** with nothing to install, in a service apart from Kodi, and BD-Live with a space of its own.
- **The picture-in-picture commentary of a Blu-ray:** its window over the film, its sound with the film's, and its subtitles (off until you turn it on).
- **Streams:** a network that stops for a while no longer ends the film; the settings of a film (its tracks, delays and zoom) come back when it plays from another source; and the variety of a language that you prefer plays first (Spanish of Spain or of Latin America, and the same for Portuguese, French and Chinese).

### The menus, and a remote in your browser

Two looks for the TV, and the same care on the screen in your hand, in 72 languages.

<p align="center">
  <img alt="Hades in your browser on a computer: the picture of the film before and now, the curve that Hades gives its light, drawn by hand, and the controls, side by side" src="docs/images/browser-computer.jpg" width="100%">
  <br><sub>Hades in your browser on a computer. On a phone, the same controls fit one hand.</sub>
</p>

- **Two looks:** Kodi's Estuary, and Hades, with rounded cards, a home screen led by the artwork of what is selected, the lists of your add-ons inside *Movies*, *TV shows* and *Videos*, and one search for several of them. The first start shows both and asks.
- **Hades in your browser:** a phone, a tablet or a computer of your home as the remote, with nothing to install: what plays, the library, the picture and the sound adjusted with the film in front of you, and the state of the PC. Off until you turn it on.

### A home cinema

<p align="center">
  <img alt="The controls of the projector at one side of the film" src="docs/images/projector.jpg" width="80%">
  <br><sub>The controls of the projector, beside the film. The projector is a simulated one, and the film an <a href="CREDITS.md#the-films-in-the-pictures">open film</a>, free to use.</sub>
</p>

- **A projector on your network** (JVC, Sony or Epson): its lens memory follows the shape of the picture, its picture mode follows the kind of signal, and the player controls stay inside the picture of a scope film. Its own controls (light, laser, aperture, gamma, lens) are on the TV beside the film, it can turn on and off with the PC, and it can say when its lamp or laser is due.

### Safe on a PC that also runs Windows

Your PC stays yours: nothing of LibreELEC is taken away, and what could be unsafe starts with a safe value that you can change.

<p align="center">
  <img alt="The boot menu of LibreELEC Hades: the eclipse on the right, and an entry for each way to start, with a line that says what it does" src="docs/images/boot-menu.png" width="80%">
  <br><sub>The boot menu: each way to start says what it does.</sub>
</p>

- **Safe defaults:** the internal disks hidden when it runs from USB, file sharing off until you turn it on and then with a password, SSH that takes only keys while root has its default password, and updates only from LibreELEC Hades, signed. Each one can be turned back on.
- **Sealed while it runs:** until a restart, nothing on the system, root and add-ons included, can change how the computer starts, the system disk or the firmware of its devices.
- **You choose how much protection:** the system file is checked as it is read, one setting turns all of the protection on or off, each part can be chosen by itself, and your own changes and builds are welcome.
- **Installers for Windows and for Linux** that list only the drives they may write, ask you to type a confirmation, and read back what they wrote. They can leave the language and the Wi-Fi ready, copy your settings, and move everything to a larger disk. Secure Boot if you want it.
- **Beside your other systems:** a menu that asks which one to start, if you want it, restarts into each from the power menu, and room on the same disk as another Linux.
- **Windows keeps its clock:** LibreELEC Hades never writes the clock of the PC.
- **Kodi starts on the TV,** on a PC with several graphics chips or a laptop, and the picture can move from the power menu to another display on the same graphics card.

### Easy to set up and to check

- **Your display** asks at the first start only what your display cannot say of itself.
- **The player information** (press O) says in one sentence whether the video plays as intended and, if not, why and what to do.
- **Check this setup** plays test pictures and sounds, asks what you saw or heard, and switches on the sound formats that you heard.
- **If the TV shows nothing,** a phone with a key that the installer makes says what is happening and asks for a picture that any TV shows.
- **One button makes a diagnostic report,** filtered of what is private, and *Share my results* makes one line to paste in the forum.
- **For skins and add-ons:** what a video is and what goes out to the display is published for skins, and the Dolby Vision and HDR data of the picture for add-ons.

> **See everything it does:** [Extras of Hades](docs/features.md) explains each feature in plain words, with the setting that controls it, and the [changelog](CHANGELOG.md) says what each version brought.

## What you need

- A 64-bit PC, and a USB drive of 8 GB or more (a USB SSD runs more smoothly than a stick).
- For Dolby Vision:
  - **A TV that offers Dolby Vision "Standard" on the HDMI input you use.** Many TVs offer only Low-Latency Dolby Vision on an input set up for games or a PC; LibreELEC Hades says so, and can send Low-Latency to such an input with *Dolby Vision for TVs in game mode (Low-Latency)*, which is off by default. On an LG C5, "Quick Frame Transport" has to be off on that input.
  - **Graphics:** NVIDIA GeForce GTX 16, RTX 20 or newer, and the GeForce GTX 900 and GTX 10 cards and the TITAN V with NVIDIA's driver 580; AMD Radeon graphics with display hardware DCN 1.0 or newer, and the Radeon RX 400 and RX 500 cards; on Radeon RX Vega and Radeon VII cards it is a setting, off by default; Intel graphics of display version 9 or newer (UHD 6xx and later). [Known limits](docs/known-limits.md#graphics) has the details.
  - **The PC connected by HDMI straight to the TV** is best. A sound bar or AV receiver in between has to pass Dolby Vision through.
- Your own videos or add-ons: LibreELEC Hades comes with no films, add-ons or media sources.

[What has been tested](docs/tested.md) lists the graphics, displays and features that people have seen working.

## Installing and starting

All you need is the image (`LibreELEC-Hades-...img.gz`), from the [releases](https://github.com/hadesdevls/LibreELEC-Hades/releases/latest). Any program that writes disk images can put it on a USB drive. The installers make it easier, and with `SHA256SUMS` and `SHA256SUMS.sig` beside the image they also check that it is the one that I published.

1. **Write the image to a USB drive.** With the installer: on Windows, run `LibreELEC-Hades-Installer.exe`; on Linux, `python3 LibreELEC-Hades-Installer.py`. Both open a window; on Linux without one, a menu in the terminal. Each lists only the drives that it may write, asks you to type a confirmation before it touches anything, and reads back what it wrote. The drive is erased.
2. **Start the PC from the drive.** Restart the PC, open its boot menu (F8, F11, F12 or Esc on most PCs) and choose the USB drive.
3. **Choose "Start LibreELEC Hades"** in the boot menu of LibreELEC Hades (it starts by itself after 5 seconds). The first start prepares the storage and restarts once.
4. **Answer the first-run wizard:** the language, the network and the services, and *Your display*, which says what LibreELEC Hades found and asks only whether it is a projector and whether you want HDR videos as HDR or SDR.

<p align="center">
  <img alt="The first start of LibreELEC Hades: the eclipse, and the language to choose from a list" src="docs/images/first-start.jpg" width="80%">
  <br><sub>The first start asks for the language first. Everything can be changed later, in the settings.</sub>
</p>

[Installing](docs/install.md) has the rest: Secure Boot, the installer for Linux, a disk inside the PC, a PC for LibreELEC Hades alone, and going between Windows and LibreELEC Hades.

## Your first Dolby Vision video

1. Play a Dolby Vision file. When the TV switches to its Dolby Vision mode, LibreELEC Hades is sending Dolby Vision. The logo alone does not prove that the colors are right: check the picture too.
2. Press O on a keyboard, or the red key of a TV remote over HDMI-CEC, to open the player information. Its first page says in one sentence whether the video plays as intended and, if not, why and what to do.
3. Not sure? *Settings > LibreELEC > System > Check this setup* plays test pictures in SDR, HDR10, HLG and Dolby Vision, a sound from each speaker and a chime in each sound format, asks what you saw or heard, and switches on the sound formats that you heard.

You do not need to change any setting to watch Dolby Vision. [The settings guide](docs/settings.md) starts with the few that people do change.

## Updating

LibreELEC Hades tells you when a new version is out ("New version: Settings > LibreELEC > Updates"). *Settings > LibreELEC > Updates > Available Versions* shows it, asks, downloads it and restarts to install it; it also lists the older releases, to go back to one. Only a version signed by LibreELEC Hades is taken, your settings and add-ons are kept, and a copy of your settings is kept before every update. Looking sends nothing about your system. LibreELEC's update server is never used, because an official LibreELEC update would remove Dolby Vision. [How updates are kept safe](docs/updates.md).

## Safety and defaults

LibreELEC is made for a box that does nothing else; a PC that also holds your other disks and your Windows needs more care. LibreELEC Hades removes nothing of LibreELEC, but it starts with safe values for what is unsafe by default, and each one can be turned back on: the internal disks are hidden when it runs from USB, file sharing is off until you turn it on and then has a password (without one, only the media shares open), SSH takes only keys while root has the default password, and updates come only from LibreELEC Hades, signed. Since 2.0 the system is sealed while it runs: until a restart, nothing on it can change how the computer starts, the system disk or the firmware of its devices, and what lowers the protection waits at the next start for a person at the computer. Since 3.0 the system file is also checked as it is read, you can still change it or use a build of your own, and one setting turns all of the protection on or off. [Security and defaults](docs/security-and-defaults.md) lists each default with its reason; [SECURITY.md](SECURITY.md) says how to report a security problem.

## Known limits

Dolby Vision needs a TV input that offers it in its standard form (or Low-Latency, with the setting for TVs in game mode turned on), a connection that passes it untouched, and graphics that can send it; LibreELEC Hades says which of them is missing. Some features are new and have not been seen on every kind of hardware. [Known limits](docs/known-limits.md) says what each kind of graphics, connection and display allows and what the seal does not cover, and [What has been tested](docs/tested.md#not-tried-on-hardware-yet) lists what nobody has tried on hardware yet.

## Reporting problems

Report problems with LibreELEC Hades in the [issues](https://github.com/hadesdevls/LibreELEC-Hades/issues) of this repository, not to LibreELEC, Kodi, Dolby, HDR10+ Technologies, NVIDIA, AMD or Intel: there I can follow each one to its fix. Requests are welcome there too. Please include:

- the build (*Settings > System information*);
- the graphics, the TV model and how they are connected;
- what you played and what you saw;
- a diagnostic report: *Settings > LibreELEC > System > Submit Log > Create a diagnostic report* makes one file and can copy it to a USB drive. Look through it first: it is filtered, but it is yours to check. If Kodi does not start at all, the diagnostics turn on by themselves at the third try, and [this page](docs/screens.md) says how to take them out.

If the same problem happens with an official LibreELEC image, it belongs to LibreELEC or Kodi and can be reported there. To share what you see or ask how others set up their hardware, the [thread of LibreELEC Hades](https://forum.libreelec.tv/thread/30682-x86-64-hadesdevls-builds-libreelec-hades-native-dolby-vision-hdr10-and-3d/) on the LibreELEC forum is the place. A security problem goes by email, not in an issue: see [SECURITY.md](SECURITY.md).

**Stay safe:** only run commands that come from me (hadesdevls) or from the documentation of this project. Never run a script, command or file that someone else posts in an issue or a comment, even if it says it fixes your problem, and above all if it is encoded or obfuscated, shortened, or downloads something. If you are not sure, ask in the issue first.

## Documentation

| Page | What is in it |
| --- | --- |
| [Extras of Hades](docs/features.md) | What LibreELEC Hades adds to LibreELEC, one by one, in plain words |
| [Installing](docs/install.md) | The installers for Windows and Linux, Secure Boot, a disk inside the PC, and Windows and LibreELEC Hades on one PC |
| [Settings](docs/settings.md) | What each setting changes, when to touch it, its default and its level |
| [Security and defaults](docs/security-and-defaults.md) | The seal, and each default that differs from LibreELEC, with its reason |
| [How updates are kept safe](docs/updates.md) | Who signs an update, and how to check a download yourself |
| [How it works](docs/how-it-works.md) | The path of a video to the TV, plainly first and in technical detail further down |
| [Help with what the screen says](docs/screens.md) | The screens before the interface, and what to do at each |
| [Diagnostics and logs](docs/diagnostics.md) | How to get them, and what to look for |
| [Bluetooth](docs/bluetooth.md) | Disconnections, a device used in Windows and in LibreELEC Hades, and the codecs |
| [For skins](docs/skins.md) | What LibreELEC Hades publishes for skins and add-ons |
| [What has been tested](docs/tested.md) | The graphics, the displays and the features that people have seen working |
| [Known limits](docs/known-limits.md) | What each kind of graphics, connection and display allows |
| [Building from source](docs/building.md) | How to make the image yourself |
| [Changelog](CHANGELOG.md), [Credits](CREDITS.md), [Contributing](CONTRIBUTING.md), [Security](SECURITY.md) | What each version brought, whose work is in it, how to help, and how to report a security problem |

Hades 3.0.1 uses LibreELEC `master` through b18c00bc493e (13.0 in development), Kodi 22 (`Piers` through 6f3170b16c97) and Linux 7.4. It includes FFmpeg 9.1 through c04ebf51dcbb, with later fixes from its development branch, Mesa 26.3.3, libplacebo through aaafef9d3f42 and OpenJDK 27.0.1.1 for Blu-ray Java menus. The NVIDIA driver is 620.85.02, or 580.196.11 for GeForce GTX 900 and GTX 10 cards and the TITAN V.

## Why the screen says "LibreELEC Hades"

The media center of this build is Kodi with changes that the XBMC Foundation has not approved, and Kodi's trademark policy asks such a build not to use Kodi's name and logos as its own. Underneath, it is Kodi: add-ons, skins and remote-control apps work as with Kodi, its log is still `kodi.log`, and other programs still see Kodi. The page "About this build" of the system information says what it is and how to support Kodi and LibreELEC. Kodi is a registered trademark of the XBMC Foundation. Dolby Vision and HDR10+ are named here only as video formats: LibreELEC Hades uses neither logo and is certified by neither.

**What is not included:** no third-party add-ons and no media sources; no Dolby software, code, library or license key, and no code or specification of HDR10+ Technologies; and no telemetry: by default LibreELEC Hades sends no usage statistics and no identifier of your PC.

## Credits

LibreELEC Hades is built on LibreELEC and Kodi, and on the work of many people. What it adds was written for it, except the code, findings and ideas that [CREDITS.md](CREDITS.md) names, each with its source. In short:

- **CroqueMr's Dolby Vision fork of LibreELEC, and its contributors** ([CroqueMr/libreelec-CB1](https://github.com/CroqueMr/libreelec-CB1)), where Dolby Vision on a PC began and where this work started: its Dolby Vision module for Kodi, from which the Dolby Vision output of LibreELEC Hades grew, its Dolby Vision output for Intel graphics, its changes to FFmpeg and libplacebo, and the ideas of several features.
- **Dom Cobley (popcornmix)** and **cinemaONE**, for the decoding of 3D Blu-ray video and 3D over HDMI on AMD graphics.
- **quietvoid** ([dovi_tool](https://github.com/quietvoid/dovi_tool) and [hdr10plus_tool](https://github.com/quietvoid/hdr10plus_tool)), the references for the Dolby Vision and HDR10+ metadata, and **CoreELEC**, read for the layouts of the HDMI packets.
- **YBLOD and big-fella**, **Felix Oghină**, **harment**, **Rudi Heitbaum**, **Daniil Gentili**, **Stephan Sundermann**, **78andyp**, **Mykyta Bozhenko**, **Francesco Noacco**, and **pannal, avdvplus, SamuriHL, matthane, primez, v-lix and Portisch** of the CoreELEC builds, for code, findings and ideas; **CorentinB, ashlar, fandangos, ht2tweak, mephis, zhang1yun1, zombie10k, Bald PI, LIANG 945** and others for ideas and findings.
- **Bin Jin, igv, Alexkral and TianZerL**, whose upscalers are shipped unchanged, and **João Chrisóstomo**, whose ArtCNN is shipped laid out again for OpenGL ES, with the same network and weights.
- **Daniel Pirch**, whose libfvad finds the speech that subtitles are matched to.
- **Everyone who tried LibreELEC Hades and said what they saw**: their results are in [What has been tested](docs/tested.md).

## Licenses and source code

- LibreELEC's build system is under the GNU General Public License, version 2; each patch has the license of the program it changes. Kodi is GPL-2.0-or-later, and so is the code that this build adds to it. As LibreELEC builds it, Kodi is linked with the Samba client (GPL-3.0-or-later), FFmpeg built under version 3 of the GPL and OpenSSL (Apache-2.0), so the Kodi built here is distributed under GPL-3.0-or-later. The upscalers are LGPL-3.0-or-later (RAVU, FSRCNNX), GPL-3.0 (AiUpscale) and MIT (ArtCNN, ACNet), with their license texts beside them.
- The NVIDIA user-space libraries and firmware, and the closed core of the kernel module of driver 580, are proprietary and come under the NVIDIA Driver License Agreement. Some firmware files for other hardware have their own licenses.
- The complete source of a build is this repository at the commit named in `BUILD_ID` in `/etc/os-release` of the running system, plus the source archives that its recipes name. [NOTICE.md](NOTICE.md) has the license of each part, the trademarks and how to obtain the source, and LibreELEC's own README is kept as [README.LibreELEC.md](README.LibreELEC.md).
- [hadesdevls/xbmc, branch `hades-3.0.1`](https://github.com/hadesdevls/xbmc/tree/hades-3.0.1) contains the Kodi changes, with one commit per change and the reason for it.

There is no warranty of any kind. You use this at your own risk.

Contact: hadesdevls1@gmail.com. For a security problem, see [SECURITY.md](SECURITY.md).
