LibreELEC Hades installer for Linux
===================================

One Python program (Python 3.8 or newer, nothing else to install) that:

  - opens a window with all of this, or a menu in a terminal where there is no window;
  - writes LibreELEC Hades to a USB drive, a memory card or a disk inside the PC that your Linux does not use (the
    whole drive is erased);
  - updates LibreELEC Hades on a drive, or repairs it, from the image of a release (repair), or leaves the update file
    of a release (.tar) on it for its next start (update); your settings and add-ons stay;
  - removes LibreELEC Hades from a drive (remove);
  - leaves it ready, if you like: the language, the time zone, the name, the Wi-Fi and the shared folders are answered
    here, and LibreELEC Hades does not ask for them on the TV (write --leave-ready);
  - keeps part of a USB drive as a space for films, if you like (write --films);
  - moves LibreELEC Hades, with everything it has, to another disk (move);
  - puts a code for one phone into a drive, which says why the TV shows nothing (phone-code);
  - asks a drive to go back to the version that it had before its last update (go-back);
  - says what you will have on this PC (this-pc), checks a drive (check), copies its settings into a file with a
    password (copy-settings) and the diagnostics that it saved (diagnostics), without writing anything to it;
  - downloads a release from GitHub, checked against its signature before it is kept;
  - takes a drive out of the list of drives that this PC starts with Secure Boot without asking (forget);
  - restarts the PC once into LibreELEC Hades (boot-next).

What writes to a drive or to the firmware, and what reads a whole drive, needs the rights of root. Downloading,
checking a file and this-pc do not.


The window
----------

  python3 LibreELEC-Hades-Installer.py

Start it without sudo. It needs the Tk of Python, which many systems have and the others give in a package: python3-tk
(Debian, Ubuntu, Mint, openSUSE), python3-tkinter (Fedora), tk (Arch). Without it, or without a display, the same
command shows a menu in the terminal, and every command below works as well.

The window runs as you, and never as root. When you press a button that works on a drive, your system asks for your
password in its own window (pkexec), for that one thing and while it lasts; this program never sees it. The part that
then has the rights looks at the drive once more by itself (its model, serial number and size, and that your system
does not use it), and does nothing if it is not the one that the window showed. Where your system has no way to ask,
the window gives you the command to type in a terminal.

Appearance (below, on the left) has light and dark, and 100 to 200 %; at first it follows your system. --scale 150
starts it at that size. All of it can be used with the keyboard: Tab, Enter, the space bar and Esc.


Write a USB drive
-----------------

  1. Download the image of the release (LibreELEC-Hades-<version>-Generic.x86_64.img.gz) together with SHA256SUMS and
     SHA256SUMS.sig, into the same folder. Or let the program download it:

       python3 LibreELEC-Hades-Installer.py download

  2. Plug in the USB drive and run:

       sudo python3 LibreELEC-Hades-Installer.py write LibreELEC-Hades-<version>-Generic.x86_64.img.gz

     The program lists the drives of the PC and offers only those it may write. To confirm, you type the name of the
     drive (for example sdb). Everything on it is erased.

  3. Restart, and as soon as the PC turns on press the key of its boot menu several times; then choose the drive, the
     entry that says UEFI. Common keys: ASUS F8 (laptops Esc); MSI and ASRock F11; Gigabyte, Dell, Lenovo and Acer F12;
     HP F9; Intel NUC F10; many mini PCs F7. It can change from one model to another: the manual of the PC says it for
     sure. At the end the program tells you the one of your make of PC, and "Take the steps with you", in the window, is
     a code for the camera of your phone: it opens the guide of the first start there. If the drive is not in that
     menu, connect it to another USB port: some older PCs start only from a USB 2.0 one.

If this PC has Secure Boot turned on, the program says so before it writes. To start LibreELEC Hades with it, choose
"Start with Secure Boot" in the window, or add --secure-boot to the command: you accept its key once, on the first
start, and the program tells you how. For a drive that is for another PC, go on without it.

With --leave-ready the program first asks you for the language of LibreELEC Hades, the time zone, its name on your
network, the Wi-Fi and whether it shares its folders (in the window: More options, Leave it ready). LibreELEC Hades puts
that in place in its first start and asks on the TV only for what you left empty. You type the password of the Wi-Fi: the
program does not read the ones that your system keeps. All of it goes only onto the drive, and LibreELEC Hades deletes it
once it has used it.


A space for films on the same drive
-----------------------------------

  sudo python3 LibreELEC-Hades-Installer.py write LibreELEC-Hades-<version>-Generic.x86_64.img.gz --films 32

keeps 32 GB of the USB drive or the memory card for LibreELEC Hades and what it saves; the rest is one more drive, named
Films (exFAT), which your system, Windows, Mac and LibreELEC Hades open (in the window: More options, Space for films).
It takes a drive of 16 GB or more, and it is for a new installation. How the drive is divided is chosen once: to
change it, the drive is written again from scratch. Without --films the whole drive is for LibreELEC Hades, as always.


Install on a disk inside the PC
-------------------------------

The same command writes a disk inside the PC (NVMe, SATA), whole, as the installer for Windows does when you give
LibreELEC Hades the whole disk. The program offers such a disk only when your Linux does not use it: not the disk it
starts from (its root, /boot or the EFI system partition), and not a disk with anything mounted, a swap, something
built on it (LVM, RAID, an encrypted volume), or a serial number that cannot be read. It shows the model, the serial
number, the size and the partitions of the disk, and to confirm you type ERASE, a space and the last 4 characters of
its serial number. Installed there, LibreELEC Hades does not see the other NVMe and SATA disks of the PC (an entry of
its boot menu shows them, read only).


What you will have on this PC
-----------------------------

  python3 LibreELEC-Hades-Installer.py this-pc

reads the graphics card and what each connected display or TV says that it takes, and tells you what picture and
sound LibreELEC Hades gives with them. It changes nothing. What it could not read, it says so; to see it for certain,
start the PC from a USB drive with LibreELEC Hades: nothing on the PC changes.


Check, update and repair a drive
--------------------------------

  sudo python3 LibreELEC-Hades-Installer.py check --to <drive>

looks at a drive that has LibreELEC Hades: whether what starts it is in place, whether its files are as they were
written, its settings, its speed and its free space. The drive is opened only to read. With the image of its release
(check <image> --to <drive>) it compares with that one.

  sudo python3 LibreELEC-Hades-Installer.py repair LibreELEC-Hades-<version>-Generic.x86_64.img.gz --to <drive>

writes the system partition of the drive again from the image, of the same release or of another one, and leaves the
storage as it is: your settings, add-ons and library stay, and so do the choices of the boot menu, the diagnostics that
were saved, and Secure Boot when the drive had it. If it is cut short, run it again.


Copy the settings of a drive
----------------------------

  sudo python3 LibreELEC-Hades-Installer.py copy-settings --to <drive> --folder <folder>

copies your add-ons with their accounts, the settings, the library and the Wi-Fi into one file of that folder, and
checks it. It asks for a password, because that file has the passwords of your add-ons: nobody opens it without it, not
even you. --without-password leaves it out. It needs the program openssl, which most systems have. The drive is opened
only to read: turn LibreELEC Hades off from its menu first. The films and the music are not copied.

To put it back, take the file on a USB drive to LibreELEC Hades, and in the LibreELEC settings choose System, "Restore
Backup". The file can also be opened with OpenSSL, without any program of LibreELEC Hades: docs/settings-copy.md, in the
page of the project, says how.


Move LibreELEC Hades to another disk
------------------------------------

  sudo python3 LibreELEC-Hades-Installer.py move --from <drive> --to <drive>

copies LibreELEC Hades with your settings, your add-ons and their accounts, your library and your space for films to
another disk: from a USB stick to an SSD, for example, or to a disk inside the PC that your Linux does not use. Turn
LibreELEC Hades off from its menu first. The disk that it goes to is erased, after the same questions as for write; the
drive that it comes from is opened only to read, and stays as it is. What is written is read back. The other disk has no
partitions until the very end: if the power goes, it does not start by halves; run the command again. On a larger disk,
LibreELEC Hades makes its space larger by itself, the first time that it starts there. With Secure Boot there is nothing
to accept again on the same PC.

Your accounts and the Secure Boot key are then on both drives. Before you give the old one to somebody, remove LibreELEC
Hades from it with "remove --overwrite", which writes over everything it held: "remove" alone does not, nor does a quick
format.


If the TV shows nothing: see why from your phone
------------------------------------------------

  sudo python3 LibreELEC-Hades-Installer.py phone-code --to <drive>

puts a code for one phone into a drive that has LibreELEC Hades 3.0, and shows it here for the camera of the phone, with
its address below. Leave the page open in the phone, start LibreELEC Hades with that drive, wait two minutes (five after
an installation) and load the page again: it says what is happening with the picture, and it can ask for the safe one
(1080p, which any TV shows) and save a report. The phone has to be on the home network of that PC. It is no remote
control, and it does not reach your settings, your accounts or your files.

One small file (hades-key.txt) goes into the drive, and LibreELEC Hades deletes it when it starts. The code is for the
first phone that opens it, and for 24 hours of that PC being on: do not leave it where others see it. "phone-code --to
<drive> --remove" takes off one that nobody used. A version before 3.0 does not know it: nothing is written, and it says
how to update.


Go back to the previous version
-------------------------------

  sudo python3 LibreELEC-Hades-Installer.py go-back --to <drive>

is for an update that gives you trouble. When LibreELEC Hades updates itself, since version 3.1, it keeps the version that
was there, on the same drive, for as long as there is room to spare. This says which one it is and, after a yes, leaves
one small note in the drive. The next time that LibreELEC Hades starts with that drive it asks for a yes, and its screen
says how to give it: the power button of that PC is enough. Only the system goes back: your settings, your add-ons, your
accounts and your library stay, and LibreELEC Hades makes a copy of them first. "go-back --to <drive> --cancel" takes the
note out again.

If a new version cannot show anything on the TV, there is nothing to do here: LibreELEC Hades goes back by itself after
three starts. Turn the PC off and on, and give it a couple of minutes each time. A drive that does not keep the previous
version can get any other one with "repair" and its image, and your settings and add-ons stay.


Get the diagnostics out of a drive
----------------------------------

  sudo python3 LibreELEC-Hades-Installer.py diagnostics --to <drive> --folder <folder>

copies what the diagnostics of LibreELEC Hades saved on the drive into a new folder of yours, and checks it. It takes
only what LibreELEC Hades has already taken the names and the addresses out of. The drive is opened only to read, and
nothing is sent anywhere.


A drive whose storage is encrypted
----------------------------------

LibreELEC Hades can encrypt its storage (LibreELEC settings, System, "Storage encryption"). This program never opens
one, nor asks for its key. "check" says that it is encrypted, and checks the rest. The copy of the settings is made inside
LibreELEC Hades, and so is an update; "repair" works as always, except on a drive that starts with Secure Boot, whose key
is in that storage. "move" copies it whole and closed, to a disk where all of its space fits: have its recovery key at hand
if that disk goes to another PC. "remove" writes over its keys: nobody opens what it held after that.


Remove LibreELEC Hades
----------------------

  sudo python3 LibreELEC-Hades-Installer.py remove --to <drive>

shows what it deletes and asks you to type REMOVE. From a drive that has LibreELEC Hades alone, everything goes; a
USB drive becomes a normal one again, with one empty exFAT volume when your system can make it (mkfs.exfat). From a
disk that has something else, only the two partitions of LibreELEC Hades go, and the rest stays as it is, a space for
films among it. It does not do it on a disk that your Linux is using: start LibreELEC Hades from a USB drive, and its
installer takes it off that disk.

If you are giving the drive away or selling it, say yes when it asks whether to overwrite everything it held too, or add
--overwrite to the command. "remove" alone or a quick format leaves the bytes where they were, and a recovery program could
find your accounts. With it, everything that LibreELEC Hades held is written over with random data and part of it is read
back; on a drive that has LibreELEC Hades alone, the whole drive. It takes as long as filling the drive, from minutes to
hours. Ctrl+C, or "Stop overwriting" in the window, ends it at any time, and LibreELEC Hades is removed all the same. An SSD
or a memory stick can keep old pieces where no program reaches: change the passwords that matter too. These are ordinary
writes, as when the drive is filled with files. If the power or the cable goes meanwhile, the drive is not lost: either
LibreELEC Hades is still on it, without working, and you remove it again, or the drive is empty and you format it.


Forget a drive, or restart into LibreELEC Hades
-----------------------------------------------

  sudo python3 LibreELEC-Hades-Installer.py forget --to <drive>       (or --all)

takes the drive out of the list that this PC keeps in its firmware of the drives of LibreELEC Hades that start with
Secure Boot without asking. Nothing else of the PC is changed, and the drive keeps LibreELEC Hades and everything on
it: to use it for something else, format it with the tools of your system.

  sudo python3 LibreELEC-Hades-Installer.py boot-next

asks before it restarts the PC once into LibreELEC Hades, through the entry of the boot menu of the PC that names its
partition. It makes no entry and changes no boot order; the start after that one is as always. When the boot menu has
no such entry, it says so and changes nothing.


Update LibreELEC Hades on a drive
---------------------------------

  sudo python3 LibreELEC-Hades-Installer.py update LibreELEC-Hades-<version>-Generic.x86_64.tar

The file goes to the folder of updates of LibreELEC Hades on the drive. At its next start, LibreELEC Hades installs it
and starts again. When the file came from "download" (or the signed hades-manifest.json of the release is next to it),
LibreELEC Hades installs it by itself; otherwise it asks on its screen first, and with Secure Boot it does not install
it. An older release is not installed this way: go back from LibreELEC Hades (Settings > LibreELEC > Updates >
Available Versions), or write the image of that release.

If another connected drive is a copy of the one that you update (made with a program that clones drives, for example),
the program names both before it asks: the PC can mix them up when it starts. The drive that is updated gets a new
identifier of its own, in its boot partition and, where that is safe, in its storage; unplug the other one before you
restart.


What it never does
------------------

  - It never writes the disk that your Linux runs from, nor any disk that your system uses (a mounted file system, a
    swap), nor the drive that holds the image or this program.
  - It never writes a disk inside the PC without the serial number of that disk typed, and never one that your
    system uses in any way.
  - It never sees nor keeps a password, nor reads one that your system keeps.
  - It never makes or changes an entry of the boot menu of the PC, nor its boot order.
  - Nothing runs in the background and nothing is installed. It goes to the network only for "download", and only to
    the release page of LibreELEC Hades on GitHub (through the HTTPS proxy that https_proxy names, when it names one).


If something does not work: diagnostics
---------------------------------------

  sudo python3 LibreELEC-Hades-Installer.py write LibreELEC-Hades-<version>-Generic.x86_64.img.gz --diagnostics

writes the drive with the diagnostics of LibreELEC Hades on, from its very first start. LibreELEC Hades then keeps
what is needed to find out why something does not work: which graphics cards and displays the PC has, the logs of the
system with passwords, keys, network addresses and the names of your files replaced by markers, and what is sent to
the TV during Dolby Vision. It sends nothing anywhere: it all stays on the drive, in the folder hades-diag of the part
named LIBREELEC. To get it out: Settings > LibreELEC > System, "Copy the diagnostics to a USB drive". To turn the
diagnostics off, or on by hand on a drive already written: on LIBREELEC, the file DIAG-OFF.TXT is the switch; name it
DIAG-ON.TXT to turn them on, and back to DIAG-OFF.TXT to turn them off.


How it checks what it writes
----------------------------

Each release has its list of files signed (SHA256SUMS and SHA256SUMS.sig). The program checks the signature with the
public keys of LibreELEC Hades written in it (the same that LibreELEC Hades and its installer for Windows have), and
then looks for the SHA-256 of the image in that list. A file that nothing signed vouches for (your own build, for one)
is written only after you type CONTINUE. Everything written to the drive is read back and compared before the program
says it is done.

  python3 LibreELEC-Hades-Installer.py verify <file>     says what vouches for a file
  python3 LibreELEC-Hades-Installer.py list              the drives of this PC, and which can be written

It speaks 18 languages and takes the one of the system, as gettext reads it (English where a text has no translation);
--language chooses one: en, es, de, fr, it, pt_br, pt_pt, nl, pl, ru, tr, zh_cn, zh_tw, ja, ko, ar, he or fa. In Arabic,
Hebrew and Persian the whole window goes from right to left. In a terminal, how those three look depends on that
terminal: where their words come out turned around, add --language en. The text screen of Linux has no letters for them,
and there the program speaks English by itself.

License: GPL-2.0-or-later.
