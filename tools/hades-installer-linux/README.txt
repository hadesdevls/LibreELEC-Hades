LibreELEC Hades installer for Linux
===================================

One Python program (Python 3.8 or newer, nothing else to install) that:

  - writes LibreELEC Hades to a USB drive, a memory card or a disk inside the PC that your Linux does not use (the
    whole drive is erased);
  - updates LibreELEC Hades on a drive with the update file of a release (.tar), keeping your settings and add-ons;
  - downloads a release from GitHub, checked against its signature before it is kept;
  - takes a drive out of the list of drives that this PC starts with Secure Boot without asking (forget);
  - restarts the PC once into LibreELEC Hades (boot-next).

Writing, updating, forget and boot-next need the rights of root (sudo). Downloading and checking do not.


Write a USB drive
-----------------

  1. Download the image of the release (LibreELEC-Hades-<version>-Generic.x86_64.img.gz) together with SHA256SUMS and
     SHA256SUMS.sig, into the same folder. Or let the program download it:

       python3 LibreELEC-Hades-Installer.py download

  2. Plug in the USB drive and run:

       sudo python3 LibreELEC-Hades-Installer.py write LibreELEC-Hades-<version>-Generic.x86_64.img.gz

     The program lists the drives of the PC and offers only those it may write. To confirm, you type the name of the
     drive (for example sdb). Everything on it is erased.

  3. Start the PC from the drive (the boot menu of the PC: F8, F11, F12 or Esc, depending on the maker).


Install on a disk inside the PC
-------------------------------

The same command writes a disk inside the PC (NVMe, SATA), whole, as the installer for Windows does when you give
LibreELEC Hades the whole disk. The program offers such a disk only when your Linux does not use it: not the disk it
starts from (its root, /boot or the EFI system partition), and not a disk with anything mounted, a swap, something
built on it (LVM, RAID, an encrypted volume), or a serial number that cannot be read. It shows the model, the serial
number, the size and the partitions of the disk, and to confirm you type ERASE, a space and the last 4 characters of
its serial number. Installed there, LibreELEC Hades does not see the other NVMe and SATA disks of the PC (an entry of
its boot menu shows them, read only).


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

It speaks 15 languages and takes the one of the system, as gettext reads it (English where a text has no translation);
--language chooses one: en, es, de, fr, it, pt_br, pt_pt, nl, pl, ru, tr, zh_cn, zh_tw, ja or ko.

License: GPL-2.0-or-later.
