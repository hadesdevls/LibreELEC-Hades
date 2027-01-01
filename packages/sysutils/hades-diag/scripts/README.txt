LIBREELEC HADES  -  DIAGNOSTICS
===============================

While a file named DIAG-ON.TXT is at the top of this drive (the boot partition of LibreELEC Hades), LibreELEC
Hades leaves in this folder what is needed to find out why something does not work on a PC. It changes no
setting and turns nothing off. To stop it, turn off "Save diagnostics at every start" in the settings of
LibreELEC Hades (System), put OFF back in the name of that file (DIAG-OFF.TXT), or delete it. (Any name that
starts with DIAG-ON counts as on.) LibreELEC Hades turns it on by itself when its interface could not start three
times in a row, and off again once it runs. "Create a diagnostic report", in the same place, makes one file with what
is in this folder and what the system is doing at that moment.

The boot entry that installs LibreELEC Hades on a disk is the exception: it leaves what it did here, in the folder
installer of its start, with DIAG-ON or without it. Such a start keeps nothing else, and when it stops or shows
nothing it is too late to turn this on. It stays on this drive: nothing is sent anywhere.

It only reads what the system is doing, with three exceptions, all of them a minute after each start and
all for a TV that is plugged in and not seen:
  - it asks the HDMI and DisplayPort sockets that have nothing connected once more, as the media centre
    does when it starts. Not once a video has been opened;
  - it lists the devices of the PC, which wakes a graphics card that was asleep;
  - where no TV or monitor is seen on any socket, the kernel writes down more about the displays for about
    three minutes, or until a video is opened. Where a TV or monitor is seen, this is not done.

WHAT IS WRITTEN HERE

  Each start of the PC has a folder of its own: start-1, start-2, and so on. The number goes on from the start
  before, also after an update of the system or once the folders have been deleted, so a name is never given
  to two starts. The last eight are kept, so a drive that is taken from one PC to the next keeps what each of
  them had to tell. In each of them:

  start.txt
      Which start the folder is of: its number, the build of LibreELEC Hades, when the PC started, and
      where the time came from then (the clock of the PC, or the internet once it has set it: before
      that, a PC whose clock keeps another time than the one it is read as starts with that time).
      What is in a folder is always of that one start: a folder of the same name that is of another start
      (for example, left by an earlier version) is emptied before this start writes there, and start.txt
      then says what it was.

  previous-boot
      Written right at the start: the journal of the start BEFORE this one (journal.txt.gz, and its
      kernel lines in journal-kernel.txt.gz), up to its last line. It tells how a start ended that hung or
      lost its power before it could save anything. So the journal of a start that stopped is in the
      folder of the start AFTER it: after a start that stops, start the PC once more with the switch on
      and look there. ended.txt says if that start ended with a shutdown or was cut (it hung, it lost its
      power, or the drive that Hades runs from stopped answering), and at what time. While the switch is on, the journal of each start is kept in the PC's storage for
      this (16 MiB at most); once it is off, that journal is deleted. Where there is no journal of the
      start before, NONE.txt says why (for example: the switch was off in that start, or it was the very
      first start of a new installation, which only makes room for your data and keeps nothing) and lists
      the starts that the journal has.
      The journal of a start gets to the storage a few seconds into it. Until then, while the switch is on,
      the kernel's log of the start is copied to the storage every second, and deleted once the journal is
      there. A start that stopped before that leaves its copy in early-kernel-log.txt.gz: its first lines
      say which start it was and how far it got (a step of the start, or that the system had started but
      its journal was not in the storage yet).
      While the switch is on, the boot menu also starts the system with initcall_debug=1 (and a larger
      log for the kernel, log_buf_len=1M, so that its first lines stay): it writes a line in the journal
      when it starts each driver and one when the driver is ready, so that the journal of a start that
      stopped while drivers started says which one never came back: not-returned.txt lists the
      drivers that the journal of that start shows starting and not back by its last line, each with
      the last line it wrote (early-not-returned.txt, the same from early-kernel-log.txt.gz). Turned on in
      the settings, or by the installer for Windows, that holds from the next start; with the name of the
      file changed by hand, from the start after the next one. Turned off, the menu goes back to 0.

  1-minute, 4-minutes
      About 1 and 4 minutes after the media centre starts: the graphics cards and what is connected to
      each (with the EDID of every display, without its serial number), the kernel log, the last of the
      media centre's log (kodi.log), the warnings of the system, sound devices, USB devices and
      controllers (USB4 and Thunderbolt too), the state of the network, services, the clock (the setting
      Hardware clock and how this start reads the clock; once the time is taken from the internet,
      whether the clock of the PC keeps local time, as Windows does, or UTC, and a verdict that changed
      in this start; and what the kernel keeps time with), the interrupts of the devices and which of them
      share one (interrupts.txt), how LibreELEC Hades is set up (what the protection of the system
      found, the menu of systems, the screens and the modes that the firmware had for the boot menu,
      the last update that was not installed, the free space, how many phones are let in to Hades in
      your browser, the keyboards and remote controls, and which settings of the media centre were
      changed: with their value where it is a number, yes or no, or names your hardware, and without it
      for anything that somebody wrote, such as a password or an address), and
      Bluetooth (bluetooth.txt: the controllers and their firmware, the settings, and of each paired
      device its kind, its state and the connection that it asked for; never a key, and its name only as
      a marker, below). The first of the two also has:
        - redetect.txt: what the kernel said when the HDMI and DisplayPort sockets with nothing connected
          were asked again, and whether a graphics card was asleep. An AMD graphics card answers from what
          it last saw: it looks at a socket when it starts, when it wakes up and when something is plugged
          in or out;
        - lspci.txt: the devices of the PC;
        - acpi-tables.tar.gz: the description of the PC that its firmware gives (how its sockets are wired
          and switched, and the kinds of sleep it offers). It is much the same for every PC of that model;
        - boot-time.txt: how long the start took, and what it waited for (systemd-analyze). Where the
          start had not finished by then, the second has it too.
      Both begin with perf.txt: what the PC did for 10 seconds, in the menus or while a video played (it
      says which): how much each program and each part of the media centre used the processor and how
      often each was woken, how hot the processor, the graphics card and the drives were, the clocks of
      the processor and how long it slept, the power of the graphics card and of the processor, where
      the PC can measure it, and the fans that the system can read.
      With an AMD graphics card, both also say how much memory it uses: its video memory (on an integrated
      graphics chip, the part of the PC's memory that the firmware sets aside for it) and the PC's memory
      that it has taken for itself (GTT).
      With some PCs there is also gpio.txt: the state of the lines that the firmware uses for its sockets
      and buttons. Where the kernel drives CEC (the remote of the TV through HDMI or a DisplayPort adapter),
      also cec-status.txt: the state of each CEC adapter; its counts of failed sends are those since the
      snapshot before. What the graphics cards answer (drm-state.txt, nvidia-smi.txt, vainfo.txt,
      modetest-connectors.txt, redetect.txt) is copied as soon as each answer has come, so it is there
      even if the PC is turned off in the half minute after it.

  during-dv-1 to during-dv-6
      About 15 seconds after each Dolby Vision playback starts: what is really sent to the TV. With an
      NVIDIA graphics card, also nvidia-smi.txt: its clocks, what holds them down, its power, its
      temperature and its video memory (and what each program takes of it) at that moment (state.txt
      says when; the rest is taken 12 seconds later). With an AMD graphics card, also gpu-amd.txt: five
      readings a second apart of its load, clocks, temperature, power and memory. Also perf.txt, as in
      1-minute and 4-minutes, for 10 seconds of the playback.

      On a Radeon RX 400, RX 500 or Vega with "Dolby Vision on this Radeon" on, also crc.txt:
      the graphics card's own check (CRC) of what leaves it, for 12 frames. Turning that check on for half a
      second does not change the picture.

  after-dv-1 to after-dv-6
      5 and 30 seconds after each Dolby Vision playback ends. Written at once, so it is there even if the
      PC has to be turned off by force (for example, when the TV is left without a picture).

  shutdown
      When the PC is turned off or restarted from the menu on the screen: the logs of that session, what
      was connected to each socket at that moment, and how the drive and the graphics card were doing
      second by second (every 10 seconds, also the processor: its use, the media centre's, its clocks,
      its temperature, and whether a video played). Always turn the PC off from that menu, not with its button.

  output-check
      The report of each check of the output that was asked for in the settings (System > Submit Log, "Check the
      Dolby Vision output"): whether the graphics card sends the bytes of Dolby Vision unchanged, as its own
      CRC of what leaves it measured them, and the details of the measure. Where it found the output not
      exact, also the table of the function of each component (function-*.txt): the card's CRC of each
      of 332 more test pictures, from which the report says what the card does to each value of each
      colour. The last report is also in the file results.txt of 1-minute and 4-minutes.

  installer
      In a start of the boot entry "Install on a disk" of this drive: what the system said, from its first
      line (journal.txt), and the log of the installer (install.txt). Written every two seconds as it goes, so
      it is there also when the PC hangs or has to be turned off by force: what a start of the installer
      that shows nothing, or stops, had to tell. 8 MB of the journal and the last 1 MB of the installer's
      log at most. Its start.txt says that it was a start of the installer. The system that the installer
      puts on another disk starts with the diagnostics off.

  Each of these folders also has build.txt: the build of LibreELEC Hades that wrote it.
  Of the two kinds of Dolby Vision, the first six playbacks of a start are kept.
  Nothing is written when this drive has less than 128 MB free: a note in this folder, NO-ROOM.txt, then
  says so.
  Folders named 1-minute, shutdown-1 and the like beside the start folders are of an earlier version.
  Folders that a version before this one wrote without the filter below, or put through an earlier
  version of it, are put through it once, when this version starts; each folder that has been through it
  has a file named .filtered, in which this version writes 6. Every folder that it writes but shutdown
  also has filter.txt, which says how many times the name of this PC is left in its files (below).

PRIVACY

  Everything that is written here goes through a filter first. Without the filter nothing is copied.
    - Addresses of your network and of the internet (IPv4 and IPv6), MAC and Bluetooth addresses, the
      names of Wi-Fi networks, the name of this PC on the network and those of the computers of your home
      network in addresses, the serial numbers of displays, graphics cards and USB devices (also inside
      the EDID of a display), the UUIDs of disks and partitions, SSH keys and their fingerprints, and the
      names of the Bluetooth devices that this PC knows (those that are paired, and those that it saw when
      it looked for devices: a keyboard or a phone is often named after its owner, as in "Magic Keyboard
      de Juan") become markers, such as [lan-ip-1a2b.3c4d], [mac-5e6f70] or [bt-name-7a8b9c]. A marker is
      the same for the same value on this PC, so the files still tell which lines are about the same
      device or the same network, but it cannot be turned back into the value: it is made with a secret
      that never leaves this PC.
    - The name of this PC is taken where a line names it as such and, unless it is a word that the logs
      use themselves (such as "media" or "kodi") or a very short one, wherever it stands as a word of
      its own, in capitals or not. filter.txt says how many times it is left as a word (none is
      expected) and inside longer words.
    - From the logs of the media centre and of the system, the path of every address (only the name of
      the server stays), the names of films, songs and searches (only the extension stays, as in
      [redacted].mkv), e-mail addresses, and what looks like a token, a key or a password are removed.
    - So are the title of a film or a search that an add-on writes with its data, the user of an
      account with what the service knows of them (their name, where they live), a profile of the media
      centre, the computers and shares of your network that a line names with no address, and a place on
      the map.
    - From the other files (what the system says of itself, such as the kernel's command line in
      results.txt and the kernel log), the value of an option named as a password, a passphrase, a
      token, a secret or a key of a network or a service, and the password in an address, are removed.
  No filter is perfect: look at the files before you give them to anyone.

  What does stay, because it is what tells one PC from another:
    - the names of your add-ons, and the name of a drive or of a film where a line writes it in the
      middle of a sentence of its own (in a path, in the data of an add-on, and as the label of a drive,
      it is a marker);
    - the make and model of your displays, sound devices, disks, USB devices, graphics card and PC;
    - the names of public servers (for example, of the services that your add-ons use), and which
      services of this PC were listening;
    - your time zone.
  And a name of a Bluetooth device that is short or one plain word, such as "TV", "K" or "Keyboard",
  stays where it stands as an ordinary word: it becomes a marker only where a line names an input device
  by it. So does the name of a profile of the media centre: only where a line says "profile".

  Nothing is sent anywhere: the files stay on this drive.

GOOD TO KNOW

  With some graphics drivers the files drm-state are nearly empty. That is expected.

  If a TV or monitor that is plugged in shows nothing:
    1. Start the PC with it plugged in and turned on, and wait two minutes.
    2. Pull its cable out of the PC, wait ten seconds, and plug it back in.
    3. Wait three more minutes, and turn the PC off from the menu (on the screen that does work).
  The folder of that start then tells what each socket saw: at the start (1-minute), when the cable went
  back in (4-minutes) and at the end (shutdown). Asking a socket again can make a display appear that had
  been missed: redetect.txt then shows it as connected.
