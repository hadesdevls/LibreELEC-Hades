# Credits

LibreELEC Hades is LibreELEC and Kodi with additions for a home cinema PC. What Hades adds was written for it, except what this page names: code by other people, and ideas and findings that a feature or a fix of Hades follows.

- **Code** is taken with its authors: their names stay in the header of each patch and in the history of this repository. [NOTICE.md](NOTICE.md) gives the license of each part.
- **Ideas and findings** are written anew for Hades. Each person or project has one entry here, with what weighed most. The [CHANGELOG](CHANGELOG.md) thanks the people behind each version.

Patch names such as `kodi-9110` or `linux-9935` are files of the version in whose source they appear.

## Contents

- [The base](#the-base)
- [Code taken from others](#code-taken-from-others)
- [Read as data](#read-as-data)
- [Ideas and findings](#ideas-and-findings)
- [Asked for by users](#asked-for-by-users)
- [Reports and tests](#reports-and-tests)
- [The films in the pictures](#the-films-in-the-pictures)

## The base

- **[LibreELEC](https://github.com/LibreELEC/LibreELEC.tv)** (Team LibreELEC, and OpenELEC before it): the whole distribution and its build system.
- **[Kodi](https://github.com/xbmc/xbmc)** (Team Kodi and its contributors): the media center.
- **The authors of every program in the image**, each under its own license.

## Code taken from others

### Dolby Vision

- **CroqueMr's Dolby Vision fork of LibreELEC, and its contributors** ([CroqueMr/libreelec-CB1](https://github.com/CroqueMr/libreelec-CB1)), where Dolby Vision on a PC began and where this work started. Code: its Dolby Vision module for Kodi (`dvbridge`), from which the Dolby Vision output of Hades grew; its Dolby Vision output for Intel graphics in the Linux kernel; and its changes to FFmpeg and libplacebo, among them a faster scaler for profile 7. The Dolby vendor InfoFrame that its kernel patches added to `drivers/video/hdmi.c` was written again for Hades with the same interface, under the license of that file. Sixteen of its files are kept as the fork published them; [NOTICE.md](NOTICE.md) names them and gives the license of each file of the module.
- **Rudi Heitbaum**: the update of LibreELEC to OpenSSL 4 ([LibreELEC pull request 11104](https://github.com/LibreELEC/LibreELEC.tv/pull/11104)), taken as his commit.

### 3D

- **Dom Cobley (popcornmix)**: the decoding of the second view of 3D Blu-ray video, his series of changes to FFmpeg's H.264 decoder ([FFmpeg pull request 24303](https://code.ffmpeg.org/FFmpeg/FFmpeg/pulls/24303)), applied to a copy of that decoder; and, in Kodi, how the two clips of a 3D disc are read together and one change to how the 3D modes of a display are read.
- **cinemaONE** ([cinema-ONE/LibreELEC.tv](https://github.com/cinema-ONE/LibreELEC.tv)): four changes to AMD's kernel driver for 3D over HDMI (`linux-9911` to `linux-9914`) and the frame-packed 3D modes in Kodi (`kodi-9115`); the FFmpeg patch that decodes MV-HEVC 3D with frame threads, letting the next picture start before the slices of the current one are decoded (`ffmpeg-9974`, with his authorship, from [FFmpeg issue 26347](https://code.ffmpeg.org/FFmpeg/FFmpeg/issues/26347)), and the condition that keeps it to pictures of two layers (`ffmpeg-9978`, from his port of it to FFmpeg master, [pull request 26397](https://code.ffmpeg.org/FFmpeg/FFmpeg/pulls/26397)); with Dom Cobley, the subtitle depth of 3D remuxes and their plane offsets; and the lunasvg fixes that Hades carries.
- **Portisch**: full side by side and top and bottom in 3D file names, and one eye of a full 3D frame given the size of the whole frame, from his changes for CoreELEC ([CoreELEC/xbmc ae5090539e](https://github.com/CoreELEC/xbmc/commit/ae5090539edee29d72163a6091638167952d3492), [40f14dcdbe](https://github.com/CoreELEC/xbmc/commit/40f14dcdbef14b685b260fe8677f9e15195f9074)).

### Graphics and HDMI

- **cinemaONE**: the change to AMD's kernel driver that sends HDMI RGB in limited range on CTA modes, part of Linux 7.3, on which two patches of Hades build (`linux-9944`, `linux-9955`).
- **big-fella**: five changes to the HDMI and display code of the Intel and AMD kernel drivers (`linux-9932` to `linux-9936` of `projects/Generic/patches/linux`), from [YBLOD's tree](https://github.com/dangerouslaser/libreelec-yblod/commit/3b3a983f93), with his authorship.
- **harment**: the file that keeps chosen outputs on for their sound (`hades-keep-outputs`, `kodi-9631`), his patch, from [issue 24](https://github.com/hadesdevls/LibreELEC-Hades/issues/24).
- **The Linux kernel developers**: the fixes that Hades takes from mainline before a release has them, and five fixes of Intel's GMBUS for Panther Lake and Wildcat Lake by Ville Syrjälä, from Intel's development tree, drm-intel-next.
- **Valve, and Robert Beckett, Florian Zitzelsberger and NaKyle**: the kernel of SteamOS for the Steam Machine ([Valve's tree](https://github.com/evlaV/linux-integration)). The map of the registers of the light bar in `linux-9992` is that of their `leds-valve.c`, and what HDMI-CEC needs there (`linux-9990`) was learned from their changes to `cros-ec-cec.c`. The code of both patches is my own.
- **NVIDIA**: the [open GPU kernel modules](https://github.com/NVIDIA/open-gpu-kernel-modules), [egl-gbm](https://github.com/NVIDIA/egl-gbm) and the open parts of driver 580, compiled from their published source; and **nvidia-vaapi-driver** ([elFarto/nvidia-vaapi-driver](https://github.com/elFarto/nvidia-vaapi-driver)).
- **Graeme W. Gill**: five drivers of color meters of [ArgyllCMS](https://www.argyllcms.com) (GPL-2.0-or-later), with changes of Hades, in the program that reads the meter of *Calibrate with a colour meter*. Since 3.0.

### Sound

- **tanio99**: the fixes of DTS-HD passthrough ([Kodi pull request 30440](https://github.com/xbmc/xbmc/pull/30440), sent by samnazarko for OSMC).
- **heit88**: Dolby TrueHD passthrough after a seek ([Kodi pull request 30326](https://github.com/xbmc/xbmc/pull/30326)).
- **Martin Ellis (malard)**: a DTS core frame confirmed before it is taken as the stream (Kodi pull request 29641), and the JSON-RPC server changes of Kodi pull requests 29623 and 29636.
- **cinemaONE**: two fixes of the DTS-HD stream parser of Kodi.
- **Francesco Noacco**: the sound kept in step with the picture at other playback speeds (`kodi-9591` to `kodi-9596` and `kodi-9598`), with the authorship kept, taken before a release of Kodi has it.
- **sopparus**: a burst of audio device changes listed once, and the events taken out of the queue of the audio engine freed ([Kodi pull request 29331](https://github.com/xbmc/xbmc/pull/29331), taken before Kodi merges it).

### Blu-ray, DVD and subtitles

- **SamuriHL**: his changes to libbluray for Blu-ray Java menus, from [SamuriHL/CoreELEC bd95c331afe2](https://github.com/SamuriHL/CoreELEC/commit/bd95c331afe2), with his authorship, and the Kodi side of two of them, written with him (co-developed).
- **matthane**: two Blu-ray fixes of Kodi's `master` ([e5a50069a8](https://github.com/xbmc/xbmc/commit/e5a50069a8e038226ba7668c6b119135e7ce229a), [63362443735b](https://github.com/xbmc/xbmc/commit/63362443735bd151c803662927503085fd3e46d3)); the PGS fix `ffmpeg-9960`, which follows [his patch for CoreELEC](https://github.com/CoreELEC/CoreELEC/commit/0e28918fc1ca); and his fixes of external subtitles for CoreELEC's Kodi: a `.sup` file that seeks back to its start ([b8dbf95318](https://github.com/CoreELEC/xbmc/commit/b8dbf95318dc585ef986ba6ca87d04ace154eef8)), a chapter jump that moves the subtitle file ([1f443a651f](https://github.com/CoreELEC/xbmc/commit/1f443a651f248102895dd87ea8a1db6e8a0103c0)), the start of a seek ([ea33584d44](https://github.com/CoreELEC/xbmc/commit/ea33584d4425dd91e25931914e836c30c91820b2)), a subtitle file that is closed or replaced ([7be06c82f3](https://github.com/CoreELEC/xbmc/commit/7be06c82f3530e61ce0069121547939d69812180)), dense files read while the queues are full ([54a4a3f213](https://github.com/CoreELEC/xbmc/commit/54a4a3f2136300907d3524938fd1e818ced1940c)) and an atomic counter of demuxer ids ([ce-canary/xbmc 9414798e63](https://github.com/ce-canary/xbmc/commit/9414798e63e20903d3ca25f35ce7a878ebd31eb8)); and, for 2.0, the order in which Blu-ray Java applications stop, his change for CoreELEC (CoreELEC commit `a008edfd176e`, `libbluray-9116`).
- **cinemaONE**: [Kodi pull request 29060](https://github.com/xbmc/xbmc/pull/29060) (picture subtitles resized and moved) and the changes around it that tell picture subtitles from menu graphics.
- **Daniel Oberlin**: fixes of libbluray for Blu-ray Java menus.
- **78andyp**: Blu-ray images and titles opened with fewer reads ([Kodi pull requests 29894](https://github.com/xbmc/xbmc/pull/29894) and [30513](https://github.com/xbmc/xbmc/pull/30513)), with his authorship.
- **Stephan Sundermann**: the subtitle position kept when the video settings are applied ([Kodi pull request 30428](https://github.com/xbmc/xbmc/pull/30428)), with his authorship.
- **Saifelden Mohamed Ismail**: the change of libdvdcss that reads CPXM discs ([811ce97](https://code.videolan.org/videolan/libdvdcss/-/commit/811ce97)).
- **fandangos**: the libbluray change that lets the Java menus draw ([fandangos/libbluray 47726b99](https://github.com/fandangos/libbluray/commit/47726b99922899bb9c4ea688356199f2068d156a)).
- **Mario Holbe and Saifelden Mohamed Ismail**: the fix of libdvdread for DVD images that keep their file set at the end of the disc ([50009a0e36bb](https://code.videolan.org/videolan/libdvdread/-/commit/50009a0e36bb3c0d55fcbeb4837999ab8f4e657b)), taken into Kodi's build before a release of libdvdread has it.
- **Daniel Pirch and the WebRTC project authors**: [libfvad](https://github.com/dpirch/libfvad) (BSD-3-Clause), WebRTC's voice activity detector as a library, which finds the speech that subtitles are matched to.

### Network, files and the system

- **Ero Carrera and contributors** wrote [pefile](https://github.com/erocarrera/pefile/tree/4b3b1e2e568a88d4f1897d694d684f23d9e270c4) (MIT), which systemd's `ukify` uses to read and write PE files.
- **Rudi Heitbaum**: FTP sources with a user and password that no longer stop at the first seek with curl 8.23 ([Kodi pull request 30391](https://github.com/xbmc/xbmc/pull/30391)).
- **Daniil Gentili**: an HLS stream that loads only the variant it plays ([Kodi pull request 30046](https://github.com/xbmc/xbmc/pull/30046)), with its FFmpeg part written again for FFmpeg 9.1.
- **Portisch**: a font file with one broken face keeps the others ([Kodi pull request 30317](https://github.com/xbmc/xbmc/pull/30317)), and network shares that are not reopened while the system goes to sleep ([Kodi pull request 30662](https://github.com/xbmc/xbmc/pull/30662)); and his fix of Samba that closes a connection to a server that stopped answering within 1 second (Samba commit `933f1fbc0fb1`, after an idea of Ralph Boehme), taken before a release of Samba has it.
- **78andyp and Mykyta Bozhenko**: for 3.0, several connections to each SMB server, used at once (`kodi-9654` to `kodi-9661`; Kodi pull requests 30946, 31087 and 31266), and, by 78andyp, the same for NFS and the extras of a film; with their authorship, taken before a release of Kodi has them.
- **User65k**: a fix of Kodi's UPnP HTTP parser, from [CoreELEC's Kodi](https://github.com/CoreELEC/xbmc/commit/5e7435aa7f25687d8032edcbd29266ddd971748e).
- **pannal, Stuart Marks and CoreELEC**: the CEC fixes of [pannal's CoreELEC tree](https://github.com/pannal/CoreELEC) (`libcec-9001` to `libcec-9003`), taken unchanged.
- **The authors of the commits of Kodi's `Piers` branch and `master`** that Hades takes before a release of Kodi has them, among them André Valentin, Alex Lancaster, Alexander Golovanov, vincent71711, Garrett Brown, Marcin, ksooo, Malard, Kel Modderman, olympia, Chris, jjd-uk, 78andyp, Markus Härer, Dom Cobley, letrec, Clément Péron, Mykyta Bozhenko, Francesco Noacco, larena1, Daniel Golle, Martin Ellis, kontell, bluray nalor, TristanInSec, Louis Sautier, Kris Anderson, Keith Herrington, Erik Jerue, EbonyBirch, Lukas Rusak and Hitcher.
- **Fixes from the projects' own repositories**, with their authors: avahi (51 changes; `avahi-9043` follows the ideas of its advisory and of its pull request 808), expat, OpenSSL, curl, OpenSSH, glibc, GCC, Samba, wlroots, Python, iptables, libdrm, FFmpeg, BlueZ, BusyBox, libarchive, libtiff, libass, libnfs, libbluray, libaacs, libudfread, libxml2, e2fsprogs, SQLite and xz, and Debian's fix for tinyxml.

### Upscalers

- **Bin Jin**: RAVU ([bjin/mpv-prescalers](https://github.com/bjin/mpv-prescalers)), an mpv shader, shipped unchanged.
- **igv**: FSRCNNX 8 and 16 ([igv/FSRCNN-TensorFlow](https://github.com/igv/FSRCNN-TensorFlow)), mpv shaders, shipped unchanged.
- **Alexkral**: AiUpscale for film and for animation ([Alexkral/AviSynthAiUpscale](https://github.com/Alexkral/AviSynthAiUpscale)), mpv shaders, shipped unchanged.
- **João Chrisóstomo (Artoriuz) and Kacper Michajłow**: ArtCNN C4F16 for animation ([Artoriuz/ArtCNN](https://github.com/Artoriuz/ArtCNN), MIT), from the shader its authors publish, drawn as fragment passes with the same weights.
- **TianZerL and the authors of Anime4KCPP**: ACNet f8b8 for animation ([TianZerL/ACNetGLSL](https://github.com/TianZerL/ACNetGLSL), MIT), an mpv shader, shipped unchanged.

### Look, start and boot

- **Estuary**, Kodi's skin (phil65 and Team Kodi): the player information of Hades is made from its files for every skin, with two of its images.
- **Jost**, a typeface by indestructible type*: the name of the build in its pictures.
- **Noto** (the Noto project): nine fonts of Noto Sans, the fallback fonts of Kodi for the scripts that its own fonts do not have, and, since 3.0, Noto Sans Symbols 2, for symbols, as Kodi's `master` takes it.
- **HarfBuzz** and **GNU FriBidi**: since 3.0, the letters of the screens before the interface, in every script and direction.
- **Twemoji Mozilla** (Mozilla, with the drawings of Twemoji by Twitter and its contributors): the emoji in color, as Kodi's `master` takes them.
- **Little CMS** (Marti Maria and contributors): the colors of photos that carry their own profile.
- **shim and MokManager** (Red Hat and the contributors of shim), as Debian 13 builds and signs them, for the optional start with Secure Boot.

## Read as data

Sources that Hades read to learn a format or a rule, and then wrote its own code for:

- **quietvoid**: [dovi_tool](https://github.com/quietvoid/dovi_tool) and [hdr10plus_tool](https://github.com/quietvoid/hdr10plus_tool) (MIT), the references for the syntax of the Dolby Vision and HDR10+ metadata, the rules and defaults that Hades follows when it makes Dolby Vision metadata, the definitions of the HDR10+ percentiles, and the fields of level 254.
- **CoreELEC, and the GPL kernel code of Amlogic in it** ([CoreELEC](https://github.com/CoreELEC)): the layouts of the HDR10+ InfoFrame and of the Dolby vendor InfoFrames, the Low-Latency signal, and which Dolby Vision displays get which signal; and the format of the `Player.Process(video.sidedata)` label, which add-ons read, from [its Kodi branch](https://github.com/CoreELEC/xbmc/commit/6da7084a843b).
- **smp79**: [Kodi pull request 30099](https://github.com/xbmc/xbmc/pull/30099) and pull request 30192: the settings for the color format and the depth of the link, written again on the property of the Linux kernel.
- **REW, Equalizer APO, AutoEq, Peace and Convolver**: the text files in which these programs write their filters, which the PCM equalizer and the room correction read. The filters of the equalizer follow Robert Bristow-Johnson's *Audio EQ Cookbook*, and the crossover of small speakers is the one of Siegfried Linkwitz and Russ Riley.
- **Massimo Eynard**: [the patch for FFmpeg](https://ffmpeg.org/pipermail/ffmpeg-devel/2025-March/341429.html) that decodes the objects of a TrueHD track with Dolby Atmos (March 2025), for the syntax of its fourth substream. What Hades decodes of the sample of FFmpeg's tests is the same, bit for bit. And **MediaInfoLib** ([MediaArea](https://github.com/MediaArea/MediaInfoLib)), for where the track keeps the place of each object.
- **Public specifications**: the Dolby Vision output follows ETSI GS CCM 001, and the trims are applied as SMPTE ST 2094-10 and ETSI TS 103 572 publish them. The objects of Dolby Digital Plus, and the place of every object, are read as ETSI TS 103 420 and ETSI TS 102 366 publish them. The tone mapping, and the upscalers on Dolby Vision animation, were measured against films of Netflix Open Content under CC BY 4.0, among them Sol Levante; nothing of them is in the image or in this repository.
- **ht2tweak**: his [Full SBS 3D Converter](https://github.com/htfan8atic/Full-SBS-3D-Converter) (MIT), for the colors of Dolby Vision profile 20 without its Dolby Vision processing, and for taking the eye of each MV-HEVC view from what the stream says before the order of the views.
- **The network protocols of home-cinema projectors**, for *Projector control over the network*, written again from these descriptions; no code of any of them is in Hades:
  - **Steve Easley**: [pyjvcprojector](https://github.com/SteveEasley/pyjvcprojector) (MIT), the network handshake of JVC D-ILA projectors, the hashed password of the 2024 models and the command codes;
  - **Galala7**: [pySDCP](https://github.com/Galala7/pySDCP) (MIT), and the Sony projector binding of [openHAB](https://github.com/openhab/openhab-addons) (EPL-2.0): the framing of Sony SDCP and its item and value codes;
  - **kennymc-c**: [ucr-integration-sonyADCP](https://github.com/kennymc-c/ucr-integration-sonyADCP) (GPL-3.0), the authentication and the commands of Sony ADCP, taken as facts of the protocol only;
  - **pszafer**: [epson_projector](https://github.com/pszafer/epson_projector) (MIT), the header and status codes of Epson ESC/VP.net and the ESC/VP21 commands;
  - **JVCKENWOOD**: the External Command Communication Specifications of its D-ILA projectors (the models of 2015, 2018, 2024 and 2025), for the anamorphic modes (`INVS`).
- **The network protocols of AV receivers**, for asking a receiver over the network what it decodes, since 3.1. Written from these descriptions; no code of any of them is in Hades:
  - **Denon and Marantz**: [ioBroker.denon](https://github.com/iobroker-community-adapters/ioBroker.denon) and [Theater](https://github.com/morphx666/Theater) (MIT), and [DenonControl](https://github.com/ThijsWithaar/DenonControl) (GPL-2.0);
  - **Onkyo, Pioneer and Integra**: **miracle2k**, [onkyo-eiscp](https://github.com/miracle2k/onkyo-eiscp) (MIT);
  - **Yamaha**: **vigonotion**, [aiomusiccast](https://github.com/vigonotion/aiomusiccast) (MIT);
  - **Anthem**: **nugget**, [python-anthemav](https://github.com/nugget/python-anthemav) (MIT);
  - **Arcam and JBL Synthesis**: **elupus**, [arcam_fmj](https://github.com/elupus/arcam_fmj) (MIT);
  - **Sonos**: [SoCo](https://github.com/SoCo/SoCo) (MIT).
- **The network protocols of televisions**, for *Television control over the network*, since 3.1. Written from these descriptions and from what LG, Samsung, Sony and Roku publish of their own; no code of any of them is in Hades:
  - **Wes Souza**: [lgtv-ip-control](https://github.com/WesSouza/lgtv-ip-control) (MIT), the messages of LG's IP Control and how its code encrypts them;
  - **LG webOS**: [aiowebostv](https://github.com/home-assistant-libs/aiowebostv) (Apache-2.0) and [bscpylgtv](https://github.com/chros73/bscpylgtv) (MIT), what a television answers and which of its settings it lets be changed;
  - **Google TV**: **tronikos**, [androidtvremote2](https://github.com/tronikos/androidtvremote2) (Apache-2.0), the pairing and the messages of the remote service.
- **Bill Gardner and Keith Martin, MIT Media Laboratory** measured the [KEMAR impulse responses](https://sound.media.mit.edu/resources/KEMAR.html) used for headphone playback. The 24 directions, around the head and overhead, come from the diffuse-field equalized set at 44.1 kHz.
- **Fabian Brinkmann, Manoj Dinakaran, Robert Pelzer, Peter Grosche, Daniel Voss, Jan Joschka Wohlgemuth, Fabian Seipel and Stefan Weinzierl** measured 93 people and a dummy head, and published them as the [HUTUBS HRTF database](https://doi.org/10.14279/depositonce-8487) (CC BY 4.0). The four heads of real people for headphones come from it, and so does the choice of which ones, and of what *Find yours* asks. It is described in "A Cross-validated database of measured and simulated HRTFs including 3D head meshes and anthropometric features", J. Audio Eng. Soc., 2019.
- **Robert Baumgartner, Piotr Majdak and Bernhard Laback** published the model of how people tell front from behind and above that the choice of those heads is measured with ("Modeling sound-source localization in sagittal planes for human listeners", J. Acoust. Soc. Am. 136, 2014). Hades has its own implementation, in the tool that makes the choice.

## Ideas and findings

The code of everything below is Hades' own.

### Builds with Dolby Vision for a PC

- **CroqueMr** ([libreelec-CB1](https://github.com/CroqueMr/libreelec-CB1)), besides the code named above: the ideas of changing the output of a video while it plays, an upscaler for each size of video, the video analyser, the languages of Kodi in the image, Blu-ray Java menus with nothing to install, HDR10 for the menus, Low-Latency mapped to the black level of the display, and SDR videos kept in BT.2020; the request and the measurements behind SMPTE ST 2094-10 and the trims of level 8 ([issue 54](https://github.com/hadesdevls/LibreELEC-Hades/issues/54)); and faults of Kodi and of the Radeon RX 400, RX 500 and Vega cards that were found there first.
- **CorentinB** (pull requests to [libreelec-CB1](https://github.com/CroqueMr/libreelec-CB1)): films rebuilt from interlaced video ([101](https://github.com/CroqueMr/libreelec-CB1/pull/101)), each picture timed by when it reaches the screen ([106](https://github.com/CroqueMr/libreelec-CB1/pull/106)), the zoom to the active area of a Dolby Vision video ([136](https://github.com/CroqueMr/libreelec-CB1/pull/136)), subtitles moved by a fixed step ([120](https://github.com/CroqueMr/libreelec-CB1/pull/120)), and a pause that keeps the sound output open and shows a change of subtitles.
- **Kyrunner, nissel, skawr, KarlK90, ketchup67, Becker884, TheGed, skull-01 and dtop129**: reports in [libreelec-CB1](https://github.com/CroqueMr/libreelec-CB1) of faults that Hades had too.
- **YBLOD** ([dangerouslaser/libreelec-yblod](https://github.com/dangerouslaser/libreelec-yblod)): Dolby Vision through the DisplayPort to HDMI converter of a board, with the first board of its list and the lab reports on the MCDP2800; HDR as YCbCr 4:2:2 at 12 bits inside the Dolby Vision signal; Dolby Vision for the menus and a curve for the menus over HDR; the peak of the TV set by hand; labels and settings for skins; and, after **big-fella**, AMD's compute power profile while the picture is drawn. **Bald PI** ([skin.bald](https://github.com/dangerouslaser/skin.bald)): the light of a Dolby Vision film drawn as a graph.
- **fandangos**: what the licensed driver of an OPPO player sends, and measurements on an LG C1 and a Hisense TV, which the A/B comparison of *Check picture and sound* is built on ([oppo-dv-mkv](https://github.com/fandangos/oppo-dv-mkv), [pull request 212](https://github.com/CroqueMr/libreelec-CB1/pull/212)); and the range of a Blu-ray menu page.
- **ashlar**: neural upscalers in Kodi ([forum thread of Hades](https://forum.libreelec.tv/thread/30682-x86-64-hadesdevls-builds-libreelec-hades-native-dolby-vision-hdr10-and-3d/?postID=209632#post209632)).
- **cinemaONE**: how drawing into a transparent buffer changes the color of translucent menus over HDR ([Kodi pull request 29294](https://github.com/xbmc/xbmc/pull/29294)), 3D through a passive DisplayPort adapter, side by side at 1080p for a display that does not list it, and measurements of a licensed player on three HDR10+ films.
- **mephis** ([flhs0606/LibreELEC-Hades](https://github.com/flhs0606/LibreELEC-Hades)): disc images and servers that need care over the network, HDR10 mapped scene by scene, a change of subtitles without a jump, the two layers of a transport stream paired by their Blu-ray numbers, *Custom* white up to 1500 cd/m², and Low-Latency through a converter that the user accepted.
- **zhang1yun1** ([flhs0606/LibreELEC-Hades](https://github.com/flhs0606/LibreELEC-Hades)): display converters asked only for what they carry, HDR10+ over DisplayPort on Intel graphics after Ice Lake, and the sound of a Tiger Lake port behind a converter.
- **zombie10k**: where the time of 3D goes on a Radeon 890M, with the figures behind the lighter 3D of 3.1.1, and two timings at 48 Hz that some projectors take.
- **git-nerd**: whether HDMI on AMD has room for HDR10+ beside a variable refresh rate. **tarik0** and **Nullpntr1337**: the sleep of a Maxwell card. **ClipGuard** ([unplugged-VideoRenderer](https://github.com/spedagadi/unplugged-VideoRenderer)): a light that enters a scene taken on its own picture. **LIANG 945**: a screensaver that left the screen black after the skin was loaded again.

### CoreELEC and its builds

- **pannal** ([pannal/CoreELEC](https://github.com/pannal/CoreELEC)): audio settings that apply during playback, dialogue normalization, downmix and dynamic range settings, and faults of TrueHD, of Blu-ray menus and of how the player starts and stops. **primez**, **v-lix** and **Martin Ellis**: streams from the network that wait, drop or end.
- **SamuriHL** ([SamuriHL/CoreELEC](https://github.com/SamuriHL/CoreELEC)): VC-1 at its own rate, 3D discs that need a 3D display, the joins and the marks of Blu-ray menus, several faults of multichannel sound, and the order in which a crash report is written. **Jose Riha**: a crash report held up by a busy sound device.
- **matthane** (CoreELEC and its Canary): picture subtitles by the frame nearest their time, the video clock from the first picture, music that stops with the display disconnected, and faults of Kodi, libdvdnav and libbluray that Hades had too.
- **avdvplus**: the saturation of picture subtitles, an automatic choice of Low-Latency, and the rules of content mapping v4.0.
- **Portisch**: an amplifier asked over CEC only for what volume control needs, and subtitles whose two views differ by one pixel.
- **damnms**: nameservers of your own. **Pro-me3us**: a USB disk stopped as the system powers off. **Tyler Feldstein**: a crash of PulseAudio as Avahi stops. **MrPhenix007 and the CoreELEC Canary developers**: a single SDR screenshot for sharing.

### Kodi

- **78andyp**: NFS servers that stop answering or start again, versions, extras and stacks of discs in the library, and Blu-ray playlists, menus and joins.
- **Mykyta Bozhenko**: fewer texture lookups and text allocations, and several faults of skins and lists.
- **Snuffpig**: a picture chosen by its refresh ([31270](https://github.com/xbmc/xbmc/pull/31270)), the clock in a pause and after a still, and Dolby Vision where the clips of a Blu-ray join.
- **smp79**: the last pictures of VA-API and still DVD menus ([30853](https://github.com/xbmc/xbmc/pull/30853)).
- **Martin Penkava**: what stays queued when a Blu-ray menu jumps.
- **Kel Modderman** (kel-mo): files on NFS that could not be written over, and the background that shows through an interface drawn alone, which may be the green half of the screen seen on some AMD processors ([31353](https://github.com/xbmc/xbmc/pull/31353)).
- **Marth64**: the name `language_bcp47` for the exact language of a track, from a series for FFmpeg.
- One case each: **luuvasara** (NFS 4.0 refused), **Hitcher** (chapters outside the seek bar), **andresiko** (the year in lists), **Dom Cobley** (a KMS fence used again), **sjq42** (the copy of a picture without SSE4.1), **Arash** (menu sounds after a change of format), **kontell** (short reads of Blu-ray images), **neo1973** (the screen after a slide), **alephnot** (large JSON-RPC replies), **antonic901** (the padding of thumbnails), **alexlancaster** (from a song to its artist), **Chris** (ZIP folders), **David Heitman** (an HDMI preference lost), **Daniel Golle** (a missing DMA allocator), **letrec cadr** (a JSON string cut in two), **realcopacetic** (the variables of a skin), **Markus Härer** and **Andrew Bruce** (the video plane), **Alexander Golovanov** (artwork and tags).

### Measured by users of Hades

- **Felix Oghină**: what a Chromebook needs for its USB-C output, Dolby Vision through a hub and its surround sound ([pull request 29](https://github.com/hadesdevls/LibreELEC-Hades/pull/29)), done again for Hades with the author's name on each commit.
- **NTM-3D and Khazar321**: frame packing that NVIDIA's driver refuses, on five NVIDIA cards ([issue 33](https://github.com/hadesdevls/LibreELEC-Hades/issues/33)). NTM-3D also measured how a film is read after a jump ([issue 51](https://github.com/hadesdevls/LibreELEC-Hades/issues/51)).
- **corgeone**: how an Anthem receiver between an Intel PC and an LG G2 takes a new signal ([issue 28](https://github.com/hadesdevls/LibreELEC-Hades/issues/28)).
- **ameyap17, COMPsmith, codyrocco and fezster**: HDR and Dolby Vision through the converters of Intel PCs ([issue 56](https://github.com/hadesdevls/LibreELEC-Hades/issues/56), [issue 55](https://github.com/hadesdevls/LibreELEC-Hades/issues/55), [issue 27](https://github.com/hadesdevls/LibreELEC-Hades/issues/27)).
- **SunnySnacks**: the 256 levels of the output check on a Radeon RX 550 ([issue 20](https://github.com/hadesdevls/LibreELEC-Hades/issues/20)). **aeiouy12**: the signal of the menus after Dolby Vision on an RX 7800 XT ([issue 44](https://github.com/hadesdevls/LibreELEC-Hades/issues/44)). **harment**: two graphics cards, one for the sound and one for the picture ([issue 24](https://github.com/hadesdevls/LibreELEC-Hades/issues/24)).
- **wright96d**: the clicks of the menus, timed one by one ([issue 49](https://github.com/hadesdevls/LibreELEC-Hades/issues/49)). **lvasan**: native Dolby Vision compared on a Sony A80K. **JonnyVee and MrMagic**: what the graphics of small PCs have left during a film.

## Asked for by users

- **MrPhenix007**: surround sound on headphones, HDR screenshots that do not come out dark, and the frame of a video alone.
- **ht2tweak**: changing the output of a video while it plays.
- **JonnyVee**: SDR in BT.2020 or DCI-P3 when HDR is mapped to SDR; and, for a JVC projector, a picture mode for the menus, the anamorphic mode by the shape of the picture, and the controls inside a scope picture.
- **NTM-3D**: 3D for a passive TV, and side by side with each eye whole.
- **Ryudoadema**: a key for the Dolby Vision page, and 3D at 7680x2160.
- **lvasan**: a way to compare the brightness of native Dolby Vision, and 8-bit HLG videos as Dolby Vision.
- **wright96d**: the black of Dolby Vision lifted in the signal.
- **curttard**: the HDR and SDR settings in fewer places, and SDR menus in BT.2020.
- **Alaric**: test pictures that stay longer. **Meriadoc**: settings that say their default. **DMDreview**: a check of color in gray steps. **joemacjr1 and neo_2009**: the guide for an external video processor.
- **Mclaren**: the rows of Movies and TV shows in your own order, and rows with a name of their own. **siriusbox**: entries of your own in Home. **magpowerzip**: a smaller preview in Fanart. **phycoforce**: how long things stay in *Continue watching*, and posters in Home. **TheGed**: the open category of the settings easier to see.
- **thec0re3**: another system started from Hades. **sandrojpsantos**: HDMI-CEC and the light bar of the Steam Machine, and a boot menu that stays open. **pjg**: a menu that leaves by itself. **andywu920**: SDR videos in Dolby Vision without the menus. **frodo19**: the SDR button, and a waveform chosen directly.

## Reports and tests

Everyone who tried Hades and said what they saw shaped it. [What has been tested](docs/tested.md) gives their results with the source of each, and the [CHANGELOG](CHANGELOG.md) says what each version fixed.

- **On GitHub:** roronoazoro-blip, BigRedJim, cinemaONE, wright96d, sultan917, Iftuga, andrei-er, Levi741i, vinc-lab-creator, harment, bevigilant, Khazar321, pulento, sat4all1-dev, nissel, SunnySnacks, RaphS8, SeaMonkey82, NTM-3D, corgeone, MrPhenix007, Mibix, buckypat, doppingkoala, okvcos, valentinbadea, aeiouy12, zablo, Felix Oghină, codyrocco, ameyap17, Nullpntr1337, mibofra, daniel-rudnicki, tleanon, ChekTM, Skipp75, PnoT, mkelm326, error33-priv, 0nickbeale0-collab, fireanimal, frodo19, ddogishere, fezster, none12ragh, pjg, Thomiehawk, tianiue, thec0re3, VViktorr, ToadKing, dacoden, dandysmods, shjliu911, shaka3, Fin745, JK0666, lepetrel69, onur, stone403, ender1962-byte, andywu920 and zhang1yun1.
- **On the forums of LibreELEC and Kodi:** testmest, ht2tweak, lfemperor, vertox, astrotrain, louyeh, MrMagic, theged, JonnyVee, lvasan, Alaric, siriusbox, Ryudoadema, HomerJau, probyn, pawelg, ivankc, COMPsmith, Spider2k18, icic2018, brandon, curttard, MatteN, magpowerzip, Mclaren, Mentor1983, planc10, Iced_Coffee and old_bluffer.
- **On AVS Forum, Reddit and YouTube:** Ray Mondo, himey, zombie10k, Ramsete2, Salty01, DMDreview, Meriadoc, joemacjr1 and neo_2009; sandrojpsantos; and Lon.TV, whose [video review](https://www.youtube.com/watch?v=l3ZxRpUobhc) led to *Passthrough, proposed*.

## The films in the pictures

The pictures of LibreELEC Hades in the README, in `docs`, in the notes of a release and in the Hades skin for other Kodis show open films, which their authors let anyone use. They are samples only: no film comes with LibreELEC Hades, and the people who made them have no part in it and do not endorse it.

| Film | Whose it is | License |
| --- | --- | --- |
| *Cosmos Laundromat* (2015): [poster](https://commons.wikimedia.org/wiki/File:CosmosLaundromatPoster.jpg) | CC-BY 2015, Blender Foundation, cloud.blender.org; by Andy Goralczyk and the Blender Foundation | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0) |
| *Cosmos Laundromat*: the film that plays, and its Dolby Vision master | [Netflix Open Content](https://opencontent.netflix.com), from the film of the Blender Foundation | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0) |
| *Sintel* (2010): [poster](https://commons.wikimedia.org/wiki/File:Sintel_poster.jpg) and [frame](https://commons.wikimedia.org/wiki/File:Sintel_1920x1080.png) | © copyright Blender Foundation, durian.blender.org | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0) |
| *Tears of Steel* (2012): [poster](https://commons.wikimedia.org/wiki/File:Tos-poster.png) and [frame](https://commons.wikimedia.org/wiki/File:Tears_of_Steel_frame_01_2a.jpg) | (CC) Blender Foundation, Project Mango | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0) |
| *Big Buck Bunny* (2008): [poster](https://commons.wikimedia.org/wiki/File:Big_buck_bunny_poster_big.jpg) | (c) copyright Blender Foundation, www.bigbuckbunny.org | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0) |
| *Spring* (2019): [poster](https://commons.wikimedia.org/wiki/File:Spring2019AlphaPosterBlender.jpg) | Blender Foundation | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0) |
| *Sprite Fright* (2021): [poster](https://commons.wikimedia.org/wiki/File:Sprite_Fright-movie_poster.jpg) | Blender Studio | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0) |
| *Elephants Dream* (2006): [poster](https://commons.wikimedia.org/wiki/File:ElephantsDreamPoster.jpg) | Bassam Kurdali, Andy Goralczyk and the Blender Foundation | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0) |
| *Coffee Run* (2020): [poster](https://commons.wikimedia.org/wiki/File:Coffee_Run-movie_poster.png) | Hjalti Hjalmarsson (Blender Cloud) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0) |

What was changed: the pictures were made smaller or cropped and are seen under the menus, and *Cosmos Laundromat* was encoded again as Dolby Vision profile 8.1, with the light of each shot from its own master. Where a picture shows a disc with an enhancement layer, a TV, a receiver or a projector, those values are an example, and its caption says so.
