LIBREELEC HADES: how to install it
==================================
(Versión en español: LEEME.txt)

LibreELEC Hades is a system for watching films on your PC with real Dolby Vision over HDMI. You start it
instead of Windows when you want to watch something, and when you restart you are back in Windows. It
changes nothing in Windows.

In this folder
  LibreELEC-Hades-Installer.exe  the installer: double-click it
  LibreELEC-...img.gz            the Hades image (there is no need to unpack it)
  LibreELEC-...img.gz.sha256     its checksum: with it the installer checks that the image arrived complete
  SHA256SUMS, SHA256SUMS.sig     the list of the files of the release and its signature: with them the
                                 installer checks that the image is the one LibreELEC Hades published
  LEEME.txt                      this same text, in Spanish
  If you only have the installer, its main button is "Download and install" ("Download and update" on a
  drive that has Hades): it gets the newest image from the releases of LibreELEC Hades on GitHub, checks
  it, and goes on with the drive that you chose, with the same question as always before it erases
  anything. You can stop it at any moment. "Download..." (next to "Choose...") gets the newest or an
  earlier one that has not been withdrawn, and changes the folder. Both keep it in your Downloads folder
  unless you choose another, with the signed list of the releases next to it, and only once it matches
  that list. An image that is there already is not downloaded again: the button is then "Use this one".

What you need
  - Windows 10 or 11.
  - A USB stick or a USB disk of 8 GB or more that can be erased. With an SSD on USB it runs much more
    smoothly than with a stick.
  - For Dolby Vision: a TV that supports it and NVIDIA graphics (a GeForce GTX 900 or later), or recent
    AMD or Intel graphics, connected by HDMI straight to the TV.

Installing
  1. Double-click LibreELEC-Hades-Installer.exe. Windows warns you twice, and that is normal:
       - "Windows protected your PC": click "More info" and then "Run anyway". It appears because the
         program does not carry a paid signature.
       - "Do you want to allow this app to make changes to your device?": Yes. It is needed to write to
         the drive.
     The installer speaks 18 languages. It opens in the one of Windows where it is one of them, and in
     English otherwise; the name of the language, at the bottom left, changes it. In Arabic, Hebrew and
     Persian the whole window goes from right to left. It also follows Windows, light or dark.
  2. Choose where you want it:
       - "USB" (recommended). The whole drive is erased. No disk of the PC is touched, and from
         there Hades does not even see the disks of the PC.
       - "Internal disk": a secondary one, never that of Windows. There are two ways: making room without
         erasing anything, or using the whole disk ("What this means" explains them). Installed there,
         Hades does not see the other NVMe and SATA disks of the PC either, and it does not open the
         partitions that it shares its disk with. The entry "Start and see the disks of the PC" of its start
         menu shows them all, without being able to change them. A switch in the settings (LibreELEC,
         System, Internal disks) makes that entry the one that starts by itself: it is off until you turn
         it on, it explains what it means first, and updating with this installer turns it off again.
  3. The program asks you to type a word before it touches anything, writes, and reads back what it wrote
     to check it. Each drive in the list shows its model, size and serial number, and the question shows
     what that drive holds now and what it will hold, to be sure it is the right one. If this PC has
     Secure Boot turned on, it asks first whether Hades is to start with it: see "Secure Boot", below.
     At the end, "Now, try it" has the steps one by one, with the key of the boot menu of PCs like yours,
     and how fast the drive is. "Take the steps with you" is a code for the camera of your phone: it opens
     the guide there, because this window goes when the PC restarts. "Good to know" says what each entry of
     the Hades menu does.
  To leave it ready: "More options", "Leave it ready". There you choose the language of Hades, the time
  zone, its name on your network, the Wi-Fi and whether it shares its folders, and Hades does not ask for
  them on the TV: what you leave empty, it asks. You type the password of the Wi-Fi: the installer does
  not read the ones that Windows keeps. All of it goes only onto the drive, and Hades deletes it once it
  has used it, in its first start. It is for a new installation: an update keeps what your Hades has.
  Films on a USB disk or stick: plug it in. Hades opens USB drives by itself, however it was installed.
  Films on the same USB drive as Hades: "More options", "Space for films". Part of the drive is for Hades,
  and the rest is one more drive, named "Films", which Windows, Mac and Hades open. It is for a USB drive
  of 16 GB or more and for a new installation, and it is off unless you turn it on. How the drive is
  shared out is chosen once: to change it, the drive is installed from scratch.

Starting Hades
  1. Restart, and as soon as the PC turns on press the key of its boot menu several times. Common keys:
       ASUS F8 (laptops Esc); MSI and ASRock F11; Gigabyte, Dell, Lenovo and Acer F12; HP F9;
       Intel NUC F10; many mini PCs F7
     It can change from one model to another: the manual of the PC says it for sure. The installer tells you
     the one of your make of PC at the end.
  2. Choose the USB drive (the entry that says UEFI) or the disk where you installed it. If the drive is
     not in that menu, connect it to another USB port: some older PCs start only from a USB 2.0 one.
  3. The first time it prepares its space and restarts by itself, back into Hades (on a PC that starts in
     legacy mode, by BIOS, choose it again in the menu).
  Hades shows its own boot menu, which starts its first entry by itself after 5 seconds (a key stops it, to
  choose another one); how long it waits is changed in the LibreELEC settings (System, Boot menu: 10, 5,
  3 or 1 second), and updating with this installer keeps it. If you turned on "Choose the system at
  startup" there, updating keeps that too: the first start after it goes to Hades, and from the
  next one on the menu with the systems of your PC is back.
  To go back to Windows: shut Hades down and turn the PC on without pressing anything, or choose "Restart
  into Windows" in the power menu of Hades (it appears when the PC has Windows; the next start is
  Windows, whatever comes first in the PC).

Starting Hades from Windows, without the key
  In the installer, "Restart into Hades" restarts the PC into Hades once: the next time the PC starts,
  Windows starts as always. It is in the bar at the left, above the language, and on the last page after
  installing or updating. It asks first. There, the box "Also put a shortcut for this on the desktop"
  (off unless you tick it) puts there, when the PC restarts, a shortcut that does the same (Windows asks
  for permission every time); ticking it makes nothing by itself. It only works when the PC lists the
  drive with Hades in its boot menu: most PCs list a USB drive that was plugged in when they started; if
  yours does not, the window says so and which key to press. It changes nothing else in the PC: it does
  not add or remove anything in its boot menu, and the order of that menu stays as it is.
  If the PC comes back to Windows without starting Hades (some USB drives are not ready in time when the
  PC starts), the installer says so the next time you open it or its shortcut, with the key of the boot
  menu. For that it keeps a small note next to its log (LibreELEC-Hades-Installer.restart.txt) and reads,
  without changing anything, whether the drive's storage was used since.

Updating to a new version
  1. Put the new image (.img.gz and its .sha256, with SHA256SUMS and SHA256SUMS.sig of its release) in
     this folder, or pick it with "Choose...", or get it with "Download...". With only the installer in the
     folder, "Download and update" does this step and the ones below.
  2. Open the installer and choose the drive or the disk that already has Hades (it has the mark
     "Hades"). The button "Update" appears.
  3. Updating replaces only the system. Your settings, your add-ons and whatever you have saved stay as
     they were. "Install from scratch", on the other hand, erases everything.
  If a program has the Hades partition of that drive open (Windows calls it LIBREELEC), nothing is
  written and the installer asks what to do: close the program (a File Explorer window that shows it,
  for example) and press Update again, or let the installer take that partition from the program. WSL,
  the Linux of Windows, keeps open the disk drives that were connected when it started, without showing
  it anywhere: close WSL first, or finish what you are doing there and let the installer take the
  partition. Do not let it take the partition while you are copying something from it.
  If another connected drive is a copy of the one that you update (made with a program that clones
  drives, for example), the installer names both before it starts: the PC can mix them up when it
  starts. The drive that is updated gets a new identifier of its own; unplug the other one before you
  restart.

The tools
  "Tools", in the bar at the left. None of them changes anything until you say so.
  - "What you will have on this PC": which graphics card each display is on, and what Hades gives there:
    Dolby Vision, HDR10+, HDR10 and HLG, the resolutions and rates, and the sound that the display says it
    takes. It reads that from Windows, shows it, and keeps nothing.
  - "Check and repair", for a drive that has Hades: whether its partitions, all that starts it and the
    system are whole, how its storage is, the space and the speed. The drive is only read. It compares the
    system with the checksums that Hades keeps on the drive and, when the image of the same version is
    chosen in "Install", with those of the image. To repair is to update it with that image: the same
    questions, and your settings and add-ons stay as they are.
  - "Copy the settings", for a drive that has Hades: your add-ons with their accounts, the settings, the
    library and the Wi-Fi, in one file in the folder that you choose. It asks for a password, because that
    file has the passwords of your add-ons; nobody opens it without it, not even you. ("Advanced" has a
    copy without one.) The drive is only read: turn Hades off from its menu first. The films and the music
    are not copied. To put it back, take the file on a USB drive to Hades, and in the LibreELEC settings
    choose System, "Restore Backup". The file can also be opened with OpenSSL, without any program of
    LibreELEC Hades: docs/settings-copy.md, in the page of the project, says how.
  - "Move to another disk", for a drive that has Hades: Hades with your settings, your add-ons and their
    accounts, your library and your space for films, from a USB stick to an SSD, for example, or to a
    secondary disk inside the PC. Turn Hades off from its menu first. The disk that it goes to is erased,
    after the same questions as an installation; the drive that it comes from is only read, and stays as
    it is. What is written is read back. The other disk has no partitions until the very end: if the
    power goes, it does not start by halves, and you start again. On a larger disk Hades makes its space
    larger by itself, the first time that it starts there. With Secure Boot there is nothing to accept
    again on the same PC. Your accounts and the Secure Boot key are then on both drives. Before you give the
    old one to somebody, remove Hades from it with "Overwrite everything it held too" on: see "Removing it".
  - "The TV shows nothing", for a drive that has Hades 3.0: a code for the camera of your phone. The phone then
    says what is happening with the picture, asks Hades for the safe one (1080p, which any TV shows) and
    saves a report. It is no remote control, and it does not reach your settings, your accounts or your files.
    1. "Make the code", and read it with the camera. The page does not load yet: leave it open in the phone.
    2. Start Hades with that drive and wait two minutes; after an installation, five.
    3. Load the page again in the phone, which has to be on the home network of that PC.
    One small file (hades-key.txt) goes into the drive, and Hades deletes it when it starts. The code is for
    one phone, the first that opens it, and for 24 hours of that PC being on: do not leave it where others
    see it. If nobody used it, "Remove the code" takes it off the drive.
  - "Go back to the previous version", for a drive that has Hades: for an update that gives you trouble. When
    Hades updates itself, since version 3.1, it keeps the version that was there, on the same drive, for as
    long as there is room to spare. The page says which one it is, and its button leaves one small note in the
    drive. The next time that Hades starts with this drive, it asks for a yes, and its screen says how to give
    it: the power button of that PC is enough. Only the system goes back: your settings, your add-ons, your
    accounts and your library stay, and Hades makes a copy of them first. "Do not go back" takes the note out
    again.
    If a new version cannot show anything on the TV, there is nothing to do here: Hades goes back by itself
    after three starts. Turn the PC off and on, and give it a couple of minutes each time.
    A drive that does not keep the previous version can get any other one: "Download..." has the earlier ones, and
    updating with it keeps your settings and add-ons.
  - "Save the diagnostics here": see below.
  - "Remove LibreELEC Hades...": see "Removing it".

  A drive whose storage you encrypted in Hades (System, "Storage encryption"): no tool opens it, nor asks
  you for its key. "Check and repair" says that it is encrypted, and checks the rest. The copy of the settings is
  made inside Hades, and so is an update when that drive starts with Secure Boot, whose key is in there. "Move to
  another disk" copies it whole and closed, to a disk where all of its space fits; have its recovery key at hand
  if that disk goes to another PC. Removing Hades writes over its keys: nobody opens what it held after that.

If something does not work: diagnostics
  Hades can keep what is needed to find out why: which graphics cards and displays the PC has, the logs
  of the system and of Hades with passwords, keys, network addresses and the names of your files and
  folders replaced by markers, and what is sent to the TV during Dolby Vision. It is off unless you turn
  it on, and it sends nothing anywhere: it all stays on the drive, in a folder named hades-diag.
  1. Turn it on: "Save diagnostics", in "More options" of the installer, when you install or when you
     update. On a USB drive it can also be done by hand: Windows shows a part of the drive as LIBREELEC,
     and there the file DIAG-OFF.TXT is the switch. Change OFF to ON in its name, so that it is
     DIAG-ON.TXT. (If Windows shows it as DIAG-OFF, without the ending, name it DIAG-ON: the ending stays
     as it is.)
  2. Start Hades, do what does not work, wait five minutes, and turn the PC off from its menu. If what
     fails is the entry "Install on a disk" of the boot menu, start that entry with the diagnostics on: it
     keeps its log too, as it goes. If the PC stops while it starts, turn it off, start it once more and wait
     five minutes: the folder of that next start keeps, in previous-boot, how the start that stopped
     ended. While the diagnostics are on, the boot menu also has the system write down each driver as
     it starts it, so that this tells which one it was waiting for (with the box of the installer, from
     the very first start; turned on by hand, from the start after the first one).
  3. Back in Windows, open the installer, "Tools", choose the drive, and "Save the diagnostics here": it
     copies the folder hades-diag into a folder of this PC that you choose, also from an internal disk,
     whose part Windows does not show, and says first what is personal in it. (A USB drive also has that
     folder on LIBREELEC.) Without this program, Hades itself puts it on a USB stick (one that Windows
     reads: FAT32, exFAT or NTFS) in one of two ways:
       - in Hades: LibreELEC settings, System, "Copy the diagnostics to a USB drive", and choose the stick;
       - with nothing on the screen (when the TV stays dark): make a folder named hades-diag at the top of
         the stick in Windows, plug the stick into the PC while Hades is running, wait a minute, and pull
         it out. Hades copies its folder into that one, in a folder named after the date and time.
     In all three the copy is checked file by file, and nothing that is there already is overwritten.
  Each start of the PC has its own folder in there (start-1, start-2, and so on; the last eight are
  kept), so one drive can be taken to several PCs. A note in that folder (README.txt) says what each part
  is and what of it is personal. Read it before you give the folder to anyone.
  To turn it off: put OFF back in the name of the file, or update with the box unticked (for a drive
  that has the diagnostics on, the installer shows the box ticked, so that an update keeps them). Updating
  replaces the part of the drive where the folder is, and the installer keeps the folder: it copies it
  into the new part, checks it file by file, and says at the end what it kept (and what not, if anything
  could not be kept).

If the TV stays dark (a laptop, or a PC with two graphics cards)
  Hades shows itself on one screen: the TV on HDMI when it sees one, else a monitor, else the screen of a
  laptop itself. Connect the TV and turn it on before you start Hades.
  - If Hades comes up on the laptop's own screen, a note there says that it sees no TV, and on which
    sockets. A TV that is connected later is noticed: Hades asks whether to move to it, and restarts
    its menus to do so (with no answer in 20 seconds it moves by itself, unless something is playing).
  - Which screen is used can be fixed in its settings: Settings, System, Display, Monitor. Choosing the
    laptop's own screen there also turns that note off.
  - If Hades never sees the TV: turn the diagnostics on (above), start with the TV connected and turned
    on, wait two minutes, pull the TV's cable out of the PC and plug it back in, wait three more minutes,
    and turn the PC off from the menu of Hades. The folder hades-diag then tells what each socket saw.

Secure Boot (optional)
  Without this option Hades needs Secure Boot turned off in the BIOS. If your PC keeps Secure Boot on,
  as many Windows 11 PCs do, turn on "Start with Secure Boot" in "More options". The box is off unless you
  tick it, and with it off nothing changes. If you leave it off on a PC that has Secure Boot turned on, the
  installer asks before it writes: "Start with Secure Boot", or "Go on without it", for a drive that is for
  another PC. What it does:
  - The installer makes a key that belongs to this PC alone. It is kept in the Hades storage and nowhere
    else: not in Windows, not in a file of yours. GRUB and the kernel of Hades are signed with it, and
    Hades starts through "shim", the boot program that Debian publishes and Microsoft signs.
  - The first time Hades starts, a blue screen appears (it is MokManager, and it is normal). Choose
    "Enroll MOK", "Continue", "Yes", type the 4-digit code that the installer shows when it is done, and
    choose "Reboot". It is done once; after that Hades starts with no questions. If this PC did not take
    the request, the installer says so: then choose "Enroll key from disk", the disk of Hades and the file
    HADES-SB.CER (in the part of Hades that Windows calls LIBREELEC), and no code is asked for.
  - BitLocker: accepting the key does not ask for the recovery key. Turning Secure Boot itself on or off
    in the BIOS can, so keep the recovery key at hand if you change it.
  - Another Linux on this PC that starts with Secure Boot should be up to date (February 2025 or later):
    the boot program of Hades, from Debian 13, keeps older Linux boot loaders from starting (a list in
    the firmware, SbatLevel). Windows is not affected.
  - The BIOS has to trust the Microsoft certificate that Linux boot programs use ("Microsoft 3rd Party
    UEFI CA", or "Allow Microsoft 3rd Party UEFI CA" in some BIOS); the installer tells you if this PC's
    does not have it.
  - Updating: the box starts ticked for a drive whose Hades has its key. The update signs again with the
    key that Hades keeps in its storage, and there is nothing to accept again. If that key is not there
    any more, or the storage has not started with this version yet, the installer says what to do (it
    offers a new key, which has to be accepted again on the blue screen). Updating with the box unticked
    puts the plain boot back: then Secure Boot has to be off in the BIOS again.
  - Going back: untick the box when you update. The key accepted on the blue screen can stay: removing
    Hades deletes its storage, and with it the private key, and the certificate that stays in the firmware
    cannot sign anything alone. (To delete it too: from another Linux with Secure Boot, "mokutil --delete"
    with the file HADES-SB.CER, then "Delete MOK" on the blue screen of the next start.)
  - The installer never changes the keys of Secure Boot (PK, KEK, db, dbx) or the boot entries of the PC.
    The only things it can write in the firmware are the three variables with which shim is asked to offer
    the key at the next start (MokNew, MokAuth and MokTimeout) and the short list with which Hades
    recognizes its drive when it starts (HadesDrives), and only when this box is ticked; removing Hades
    takes its drive off that list again. The list keeps no secret: for each drive, the SHA-256 of a random
    secret that only the Hades storage of that drive holds.

Removing it
  Open the installer, "Tools", choose the drive or the disk, and "Remove LibreELEC Hades...".
  - A USB drive with a space for films keeps it, with what it holds; only the two parts of Hades go.
  - Any other USB drive is left as a normal USB drive, empty, in exFAT (Windows, Mac and most TVs read it). If
    Windows says that a part of the drive has to be formatted when you plug it in, that is the part of
    Hades, which Windows cannot read: do not format it if you want to keep Hades.
  - On an internal disk: if it shared the disk with your files, the partition gets its space back and your
    files are not touched.
  - If you are giving the drive away or selling it, turn on "Overwrite everything it held too" in the question.
    Removing Hades or a quick format leaves the bytes where they were, and a recovery program could find your
    accounts. With that switch, everything that Hades held is written over with random data and part of it is
    read back; on a drive that has Hades alone, the whole drive. It takes as long as filling the drive, from
    minutes to hours, and "Stop overwriting" ends it at any time: Hades is removed all the same. An SSD or a
    memory stick can keep old pieces where no program reaches: change the passwords that matter too.
    These are ordinary writes, as when the drive is filled with files. If the power or the cable goes meanwhile,
    the drive is not lost: either Hades is still on it, without working, and you remove it again, or Windows asks
    to format it, and you say yes.

What the installer never does
  - It does not offer the disk that Windows starts from.
  - It does not erase the disk where this program, the image or your user files are: on that disk it can
    make room ("Make room on the disk") and later update or remove Hades, but never "Use the
    whole disk".
  - It does not touch the boot of Windows or its boot partition.
  - It does not change the keys of Secure Boot or the boot entries of the PC (only, with the Secure Boot box
    ticked, the three variables that ask shim to offer the key of Hades, which it can delete again, and the
    list with which Hades recognizes its drive, from which removing Hades takes the drive off again).
  - It sends nothing anywhere. It uses the network only when you click one of its "Download"
    buttons, and then only to fetch from GitHub the signed list of the releases and the image.
  - It does not read your passwords, your documents or your browser, and it leaves nothing running or
    installed.
  What it does is written to LibreELEC-Hades-Installer.log, next to the program. That file names the
  disks of your PC: delete it before you pass this folder on to someone else.

The tests of the installer
  LibreELEC-Hades-Installer.exe is all you need. Its self-tests are in a second program for developers,
  built from the same source code (the folder tools/hades-installer of the project).

Licences
  This installer is free software under the GNU General Public License, version 2 or (at your option)
  any later version: COPYING.txt, next to it, is the text of that licence. It comes with no warranty.
  The typeface of its window is Jost, by the Jost Project Authors, under the SIL Open Font License 1.1
  (https://openfontlicense.org).
  LibreELEC Hades is LibreELEC (https://libreelec.tv) with changes, under the GPL-2.0 licence. Its media
  centre is Kodi (https://kodi.tv), modified: that is why it shows itself as LibreELEC Hades and not as
  Kodi, which is a registered trademark of the XBMC Foundation. It includes other free software as well,
  and the NVIDIA drivers under their own licence. It is not made or endorsed by LibreELEC, by Team Kodi or
  the XBMC Foundation, by Dolby, or by NVIDIA, AMD or Intel.
  The source code of LibreELEC Hades and of this installer (the folder tools/hades-installer) is in the
  repository of the project, which is where this folder is published. The image names the exact source
  it was built from (BUILD_ID in /etc/os-release) and carries the licence texts: the folder "licenses"
  and the file NOTICE.md on the part of the drive that Windows shows as LIBREELEC.
