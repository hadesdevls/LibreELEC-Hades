# Installing LibreELEC Hades

How to write LibreELEC Hades to a drive and start it, from Windows or from Linux, with or without Secure Boot, and how it lives next to Windows on one PC. The short version is in the [README](../README.md#installing-and-starting).

## What to download

**The image is all you need:** `LibreELEC-Hades-<version>-Generic.x86_64.img.gz`, from the [releases](https://github.com/hadesdevls/LibreELEC-Hades/releases/latest). Any program that writes disk images can put it on a USB drive.

The rest is for whoever wants the image checked, or an easier way:

- **An installer:** `LibreELEC-Hades-Installer.exe` for Windows, which comes with its own README, or `LibreELEC-Hades-Installer.py` for Linux. It offers only the drives that it may write and reads back what it wrote.
- **`SHA256SUMS` and `SHA256SUMS.sig`,** the signed list of the files of the release. Keep them in the same folder as the image, and the installer checks that the image is the one that I published ([how](updates.md#the-list-of-a-release-sha256sumssig)). *Download...* in the installer brings the three files by itself.

A USB drive of 8 GB or more is enough; a USB SSD runs more smoothly than a stick.

## With Windows

Run `LibreELEC-Hades-Installer.exe`. It lists your drives with their model, size and serial number, asks you to type a word before it touches anything, writes the image, and checks what it wrote. It can also update LibreELEC Hades on a drive without touching your settings, [move it to another disk](#move-to-another-disk) with everything it has (since 3.0), download a release (*Download...*, the newest or an earlier one that has not been withdrawn, kept only when it matches the signed list), restart the PC once into LibreELEC Hades, [ask a drive to go back to the previous version](#go-back-to-the-previous-version) (since 3.1), and remove LibreELEC Hades. It speaks 18 languages; in Arabic, Hebrew and Persian its window goes from right to left.

When it is done, *Now, try it* has the steps one by one, with the key of the boot menu of PCs like yours. *Take the steps with you* is a code for the camera of your phone: it opens [the first start](#the-first-start) of this page there, because the window goes when the PC restarts.

<p align="center">
  <img alt="The installer for Windows: the version it installs, signed and complete, the drives to choose from, and what happens to the one you choose" src="images/installer-windows.png" width="760">
  <br><sub>The installer for Windows. The drives in it are an example.</sub>
</p>

The program alone is enough. Since 3.0, with no image next to it, its main button is *Download and install* (*Download and update* on a drive that has LibreELEC Hades): it gets the newest release, checks its signature and its checksum, and goes on with the drive that you chose, with the same question before anything is erased.

## With Linux

`LibreELEC-Hades-Installer.py` is one Python program (Python 3.8 or newer, nothing else to install). Since 3.0, started with nothing else (`python3 LibreELEC-Hades-Installer.py`, without sudo) it opens a window where Python has Tk (`python3-tk`, `python3-tkinter` or `tk`, by the distribution), and a menu in the terminal where it has not. The window runs as you: only what works on a drive has the rights of root, and your system asks for them. What follows are its commands; those that write to a drive or read a whole one need root (sudo).

1. Download the image with `SHA256SUMS` and `SHA256SUMS.sig` into one folder, or let the program do it: `python3 LibreELEC-Hades-Installer.py download`.
2. Plug in the USB drive and run `sudo python3 LibreELEC-Hades-Installer.py write LibreELEC-Hades-<version>-Generic.x86_64.img.gz`. The program offers only the drives that it may write; to confirm, you type the name of the drive (for example `sdb`). Everything on it is erased, and what is written is read back and compared.
3. Start the PC from the drive, as [below](#the-first-start).

It also does, as the installer for Windows does:

- `--secure-boot` with `write`: the drive starts with Secure Boot on this PC ([below](#secure-boot-optional)); it needs the `openssl` program of your system;
- `repair` and an image (since 3.0): the system of a drive is written again from it, of the same release or of another one, keeping its settings, add-ons, boot choices and Secure Boot;
- `update` and an update file (`.tar`): LibreELEC Hades on a drive is updated at its next start, keeping its settings and add-ons;
- `remove` (since 3.0): takes LibreELEC Hades off a drive, and with `--overwrite` also [writes over everything it held](#before-you-give-a-drive-away). Where the disk has something else, only its two partitions go;
- `--leave-ready` with `write` (since 3.0): asks you here for what the first start would ask on the TV ([below](#leave-it-ready));
- `--films` and a number of GB with `write` (since 3.0): that much of a USB drive is for LibreELEC Hades, and the rest is [a space for films](#a-space-for-films);
- `move` (since 3.0): LibreELEC Hades goes [to another disk](#move-to-another-disk) with everything it has;
- `phone-code` (since 3.0): puts into a drive a code for one phone, which says why [the TV shows nothing](diagnostics.md#a-key-for-a-phone-that-was-never-let-in), and with `--remove` takes off one that nobody used;
- `go-back` (since 3.1): asks a drive to [go back to the previous version](#go-back-to-the-previous-version) its last update, and with `--cancel` takes that back;
- `this-pc`, `check`, `copy-settings` and `diagnostics` (since 3.0): what you will have with the graphics card and the display of this PC; whether a drive with LibreELEC Hades is whole, and its speed; [a copy of its settings](#copy-the-settings); and a copy of the diagnostics that it saved. None of them writes anything to a drive;
- `write` to a whole disk inside the PC that your Linux does not use (not the disk it starts from, nor one with anything mounted, a swap, LVM, RAID or an encrypted volume on it): it shows the model, serial number, size and partitions of the disk, and to confirm you type ERASE, a space and the last 4 characters of its serial number;
- `forget`: this PC forgets a drive that it starts with Secure Boot without asking (the drive keeps everything on it);
- `boot-next`: the PC restarts once into LibreELEC Hades, through an entry that its boot menu already lists; it makes no entry and changes no boot order;
- `--diagnostics` with `write`: the diagnostics are on from the first start ([diagnostics](diagnostics.md));
- `verify` says what vouches for a file, and `list` lists the drives and which can be written.

It speaks 18 languages and follows the language of the system; `--language` chooses one. It never writes the disk that your Linux runs from, nor the drive that holds the image or the program, and goes to the network only for `download`, only to the release page of LibreELEC Hades on GitHub.

## From a Mac

LibreELEC Hades runs on 64-bit PCs, with a processor of Intel or AMD. It does not run on a Mac with an Apple chip, and there is no installer for macOS.

A Mac can still prepare the drive for your PC:

1. Download the image and `SHA256SUMS` into one folder.
2. Check the image: `shasum -a 256` and its name in the Terminal must give the same number as its line in `SHA256SUMS`.
3. Write it to the USB drive with any program for macOS that writes disk images. Choose the drive with care: everything on it is erased.
4. Start the PC from the drive.

A drive made so starts with Secure Boot turned off. For Secure Boot, use the installer for Windows or for Linux.

## Leave it ready

*Since 3.0, optional.* In *More options > Leave it ready* of both installers, or with `--leave-ready` in a terminal, you answer before you install what the first start would ask on the TV: the language, the time zone, the name on your network, the Wi-Fi and whether its folders are shared. LibreELEC Hades puts it in place in its first start and asks only for what you left empty. *The ones of this PC* fills in the language and the time zone.

- **You type the password of the Wi-Fi.** The installers do not read the networks or the passwords that Windows or your Linux keep.
- **Where it goes:** only onto the drive, inside its storage. LibreELEC Hades uses it once and overwrites it: the first-run wizard removes what is left. From then on the password of the Wi-Fi is where it would be if you had typed it on the TV.
- **Who has the drive in hand** before its first start could read those answers or change them. They are data with a closed list: at most, another language, name, network or sharing; they cannot run anything, with Secure Boot or without it.
- **Shared folders without a password of yours:** LibreELEC Hades makes one and shows it, as the wizard does.
- **If the power goes** in the first start, at worst the answers are lost and the wizard asks on the TV, as always.
- It is for a new installation. An update keeps what your LibreELEC Hades has, and an image from before 3.0 has no place for the answers: the installer says so and installs it as it is.

## A space for films

*Since 3.0, optional.* In *More options > Space for films* of both installers, or with `--films` in a terminal, part of the USB drive or the memory card is for LibreELEC Hades and the rest is one more drive, named *Films*, that you fill from your computer. Without it the whole drive is for LibreELEC Hades, and what the installers write is what they have always written.

- **Where you see it:** Windows, macOS and Linux open it as any other drive (it is exFAT, so a film of more than 4 GB fits). In LibreELEC Hades it is among the drives when you add a folder with your videos, and it can be written there too.
- **The sizes:** it takes a drive of 16 GB or more. The installers offer a quarter of the drive for LibreELEC Hades, from 16 to 64 GB, and you choose. The library, the thumbnails and the add-ons are in the part of LibreELEC Hades.
- **It is chosen once,** when you install from scratch. Updating does not touch it, and does not offer it. To share the drive out in another way, copy your films somewhere else and install from scratch.
- **Only on a USB drive or a memory card.** On a disk inside the PC, LibreELEC Hades leaves the rest of the disk to the system that shares it.
- **To take LibreELEC Hades off** such a drive, use the installer: its two partitions go, and the space for films stays with what it holds.
- **If the power goes** while the installer writes, the drive has no partitions yet: start again. After that, treat it as any USB drive: eject it in your computer, and turn LibreELEC Hades off from its menu.

## The first start

1. **Start the PC from the drive.** Restart, and as soon as the PC turns on press the key of its boot menu several times. Then choose the entry of the drive that says UEFI. Common keys: ASUS F8 (laptops Esc); MSI and ASRock F11; Gigabyte, Dell, Lenovo and Acer F12; HP F9; Intel NUC F10; many mini PCs F7. It can change from one model to another: the manual of the PC says it for sure. If the drive is not in that menu, connect it to another USB port: some older PCs start only from a USB 2.0 one.
2. **Choose "Start LibreELEC Hades"** in the boot menu of LibreELEC Hades (it starts by itself after 5 seconds). The first start prepares the storage and restarts once.
3. **Answer the first-run wizard** (only what you did not [leave ready](#leave-it-ready)): language (since 3.1.1 everything speaks it from the next page on, with or without a network), the network, the name of the system and the services. If you want to copy files to the system over the network, turn Samba on here; the wizard then shows the address, the user and the password that you need. SSH is a separate switch.
4. **Tell LibreELEC Hades about your display.** *Your display* says what it found (the display, what it takes, a sound bar or receiver in between, the TV remote over HDMI-CEC) and asks only whether it is a projector (and how bright) and whether you want HDR videos as HDR or SDR. Going on without an answer changes nothing.

**If the TV shows nothing,** your phone can say why, and ask for a picture that any TV shows. Open the installer on a computer, choose the drive in *Tools*, then *No picture on the TV*, and read its code with the camera of the phone ([how](diagnostics.md#a-key-for-a-phone-that-was-never-let-in), since 3.0).

<p align="center">
  <img alt="The first start of LibreELEC Hades: the eclipse, and the language to choose from a list" src="images/first-start.jpg" width="760">
  <br><sub>The first page of the wizard: the language.</sub>
</p>

<p align="center">
  <img alt="The boot menu of LibreELEC Hades: the eclipse on the right, and four entries with a line each: Start LibreELEC Hades, Start and see the disks of the PC, Try without saving anything and Install on a disk, with the ring that counts the wait of 5 seconds" src="images/boot-menu.png" width="760">
  <br><sub>The boot menu on a UEFI PC (a capture of the real menu in a virtual machine).</sub>
</p>

| Entry | What it does |
| --- | --- |
| Start LibreELEC Hades | The normal start. The PC's internal disks stay hidden, and each device reaches only its own memory. |
| Start and see the disks of the PC | Shows the internal disks, mounted read-only, and starts devices as LibreELEC does. Since 2.0 you have to allow it at the computer; since 3.1, whoever types its code can tick there that it is [not to be asked again](security-and-defaults.md#the-question-of-start-and-see-the-disks-of-the-pc). |
| Try without saving anything | Settings and add-ons stay in memory only and are gone at power off. |
| Install on a disk | Installs LibreELEC Hades on a disk that you choose, erasing it, or, since 3.0, in the free space of a disk that has [another Linux](#beside-another-linux-on-one-disk). It asks twice first, it is never the entry that starts by itself, and since 2.0 you have to allow it at the computer. |

The menu is in English until you choose another language in LibreELEC Hades; from the next start it is in yours. An arrow stops the count. Where the menus are written as plain text ([*Boot menus as plain text*](settings.md)), and up to 2.0, the entries are called *Run*, *Run (internal disks read-only)*, *Live* and *Installer*, in the same order. If a screen of the start shows a code for your phone, it leads to [Help with what the screen says](screens.md).

## A PC for LibreELEC Hades alone

Without Windows: write the image to a USB drive, start the PC from it and choose *Install on a disk* in the boot menu. It installs LibreELEC Hades on the internal disk that you choose, erasing it, and from then on the PC starts from that disk, without the USB drive. [What it shows and asks](#the-installer-of-the-usb-drive) is below. From Linux, the installer for Linux can write a whole disk inside the PC that Linux does not use ([above](#with-linux)).

### The installer of the USB drive

Since 3.0 its screens look like the rest of LibreELEC Hades and are in the language that you chose on that drive, or in English if you have not chosen one. Move with the arrows of a keyboard, choose with Enter, go back with Esc. A mouse or a phone does nothing here, and a remote only if it works as a keyboard.

- **Each disk says which one it is:** its model, size and serial number, how it is connected, and what it holds. The serial number is on the label of the disk, which helps when two are alike.
- **Empty disks come first,** then those with data, and last those with a system, which say which one in orange. The row that is chosen when the list opens is an empty disk or, if there is none, *Back*: never a disk with something on it. A disk that cannot be read does not count as empty.
- **If a disk has Windows or another system, the question says it:** *This disk has Windows. Erase all of it?* If its contents cannot be read, as with BitLocker or an encrypted Linux, it says that it cannot tell what is there. Do not take that for an empty disk.
- **A disk that it does not offer is listed with the reason,** such as the USB drive that you started from, a disk of a RAID or one that cannot be written.
- **It asks twice before it erases,** and the answer that is chosen both times is to go back. Nothing is done because time passes: it waits for you.
- **Right before it writes** it looks at the disk again. If it is no longer the one that you chose, because somebody unplugged it or changed it, it stops and writes nothing.
- **At the end** it says to take the USB drive out and restart. If something fails, it says what, whether anything was written, and what to do. *See the log* has the details, and saves them on the drive.

If your screen cannot show drawings, the same questions come in windows of text.

## Windows and LibreELEC Hades on one PC

- **Back to Windows:** shut LibreELEC Hades down and start the PC normally, or choose *Restart into Windows* in the power menu.
- **Into another system** (since 3.0), such as SteamOS or another Linux installed on the same PC: the power menu has *Restart into SteamOS*, with the name that your PC's firmware gives it, or *Restart into another system* with a list where there are several. It starts that system once, and the start after that goes by the PC's boot order again. The first time for each system, the PC restarts and asks on its screen for a press of its power button, or for a code typed with the arrows of a keyboard or remote. From then on it goes there directly, as it does from the start where the seal is off. The entry is there only if the other system has a boot entry of its own in the firmware, as installed systems have. *System > Seal* in the LibreELEC settings takes the permission away.
- **A menu at every start** (since 3.0, off by default): *System > Boot menu > Choose the system at startup* in the LibreELEC settings shows LibreELEC Hades and the other systems of the PC each time the PC starts LibreELEC Hades. Choose what starts when the timer runs out, or select *Default system > Wait for a choice* (since 3.1) to turn off the countdown. Use a keyboard or a controller that works in the firmware. A restart back into Hades can skip this menu once. With a timed choice, if the selected system cannot start, LibreELEC Hades starts. To see the menu every time, LibreELEC Hades has to be first in the BIOS: the setting says how to put it there, and LibreELEC Hades never does it for you. The menu is drawn before any system has started. If your screen stays black that long, as it does behind some soundbars and receivers, use the question below instead.
- **A question on the screen of LibreELEC Hades** (since 3.0, off by default): *Settings > System > Power saving > Ask which system to use at startup*. It comes once LibreELEC Hades is up, so you see it on any screen that shows LibreELEC Hades, and any controller that works there answers it. If your PC starts the other system first, see [how to be asked every time](#asking-every-time-where-the-other-system-starts-first).
- **Into LibreELEC Hades from Windows:** *Restart into LibreELEC Hades* in the installer (and a shortcut on the desktop, if you want one) starts it once, without the boot menu key. *Restart LibreELEC Hades* in the power menu comes back to it even where Windows comes first. When a restart meant for LibreELEC Hades came back to Windows, the installer says so the next time it is opened, with the key of the boot menu.
- **Started from USB, LibreELEC Hades changes nothing in Windows.** Of the PC's boot settings it only sets which entry starts next, once. It never adds, removes or reorders the PC's boot entries.
- **On an internal disk instead of a USB drive:** the installer for Windows explains the two ways, making room without erasing anything, or using a whole secondary disk, never the one Windows starts from.
- **From the GRUB of another Linux:** let that GRUB hand over to the loader of LibreELEC Hades, with the entry below, instead of starting its kernel with a line of your own. The seal knows the lines of its own boot menu, and asks at the PC, at every start, about any other.

```
menuentry "LibreELEC Hades" {
  insmod part_gpt
  insmod fat
  search --no-floppy --fs-uuid --set=root XXXX-XXXX
  chainloader /EFI/BOOT/bootx64.efi
}
```

`XXXX-XXXX` is the UUID of the first partition of the drive, the one named `LIBREELEC` in `lsblk -o NAME,LABEL,UUID`. In most distributions the entry goes at the end of `/etc/grub.d/40_custom`, and `update-grub` or `grub2-mkconfig` adds it to the menu.

### Asking every time where the other system starts first

The question of LibreELEC Hades comes when the PC starts LibreELEC Hades. On a PC whose boot order starts the other system first, and has to stay so, each system can name LibreELEC Hades for the next start when it shuts down:

- **LibreELEC Hades** (since 3.1): turn on *Start Hades again after a shutdown*, under *Ask which system to use at startup*.
- **SteamOS, or another Linux with systemd:** make the service below in that system. `efibootmgr` lists the entries of the PC with their numbers; write the number of LibreELEC Hades in place of `0001`. It may change if you connect the drive to another port.

```
[Unit]
Description=Start LibreELEC Hades the next time this PC is turned on
DefaultDependencies=no
Before=shutdown.target

[Service]
Type=oneshot
ExecStart=/usr/bin/efibootmgr -n 0001

[Install]
WantedBy=poweroff.target
```

Save it as `/etc/systemd/system/hades-next.service` and turn it on with `sudo systemctl enable hades-next.service`. To undo it, `sudo systemctl disable hades-next.service`. Neither way touches the boot order: each start uses the note up, and a restart goes where it always did. sandrojpsantos found this way and uses it on a Steam Machine.

## Beside another Linux on one disk

Since 3.0 the entry *Install on a disk* of the boot menu can put LibreELEC Hades in the free space of a disk that already has another Linux, and take it away again. Make a copy of what you do not want to lose first. A USB drive does the same without touching that disk, and stays the easiest way to have both.

1. **Make room.** The installer uses only space that belongs to no partition, 9.7 GB or more (32 GB is a good size), and never makes that space itself. [How to make room](#how-to-make-room-on-a-disk) is below, and also in the installer.
2. **Start the PC from the USB drive** of LibreELEC Hades, choose *Install on a disk*, then *Install beside another system*. It lists the disks, and says of each one that it leaves alone why it does.
3. **Choose the disk and how much to use,** and read what stays and what is added before you say yes. It asks twice.

What it does to the PC:

- It adds two partitions in the free space, after a copy of the partition table on the USB drive (the folder `hades-beside`). The partitions that were there are not changed, moved or made smaller.
- It adds one entry to the boot menu of the PC, the last of the list, so your other system keeps starting by default. This is the only time that LibreELEC Hades adds an entry, and it says so before you confirm. Some PCs put their entries in another order by themselves: if LibreELEC Hades starts first afterwards, change the order in the firmware settings of the PC.
- To start it, choose *LibreELEC Hades* in the boot menu of the PC ([its key](#the-first-start)).
- If the power goes while it installs, your other system still starts. Start the installer again and choose the disk: it finishes what was begun, or removes it.

**To remove it,** start the PC from the USB drive, choose *Install on a disk*, then *Remove LibreELEC Hades from a disk*. Its two partitions and its entry go away, with its settings and add-ons, and the space is free again. If you have no USB drive of LibreELEC Hades any more, make one again: LibreELEC Hades cannot remove itself from the disk that it runs from.

It leaves alone a disk with Windows on it (the installer for Windows has [its own ways](#windows-and-libreelec-hades-on-one-pc)), a disk that is part of a RAID, any SATA disk of a motherboard with an AMD chipset that is in RAID mode, a disk with an old partition table (MBR), and a disk whose two copies of the partition table are damaged or do not agree. LibreELEC Hades from a USB drive works on those PCs too.

**With Secure Boot on,** make the USB drive with [Secure Boot](#secure-boot-optional) first and start the PC from it once. LibreELEC Hades then starts from the disk with the same key.

**SteamOS** counts on the layout of its disk, and an update of it may expect to find it as it was. On such a PC the better way is the USB drive.

### How to make room on a disk

1. **Make a copy** of what you do not want to lose, on another drive.
2. **Make a partition smaller** with the disk tool of your system: Disks (GNOME), KDE Partition Manager, or GParted, which also starts from a USB drive of its own.
   - ext4 becomes smaller only while it is not in use. For the partition that your system runs from, start GParted from a USB drive.
   - Btrfs becomes smaller while it is in use.
   - XFS cannot be made smaller.
   - An encrypted partition needs more steps: follow the guide of your system.
3. **Leave the space without a partition.** LibreELEC Hades makes its own.
4. **Start your system once** to see that all is well, and then start the installer of LibreELEC Hades.

## Secure Boot (optional)

If your PC keeps Secure Boot on, as many Windows 11 PCs do, tick **Start with Secure Boot** in the installer for Windows, or add `--secure-boot` to `write` in the installer for Linux. Without it nothing changes, and LibreELEC Hades needs Secure Boot turned off. Since 3.1 both installers say before they write that this PC has Secure Boot turned on, if you did not choose it: *Go on without it* is for a drive that is for another PC.

- The installer makes a key for that PC alone and signs the boot loader and the kernel with it. The private key stays in the storage of the drive.
- On the first start the PC shows a blue screen once: choose **Enroll MOK**, **Continue**, **Yes**, type the 4-digit code that the installer showed, and **Reboot**. Updates do not ask for it again.
- From then on LibreELEC Hades starts with Secure Boot on, and the kernel loads only signed drivers. An update made inside LibreELEC Hades is signed in memory on the PC itself.
- It starts through shim and MokManager of Debian 13, signed by Microsoft. It never changes the Secure Boot keys of your PC, its boot order or Windows.
- A drive that this PC cannot tell is its own (one it has not started before, one whose storage was made again, or a copy) starts once you allow it at the computer, within 60 seconds, once the screen has said which disk it is: press the power button, or type the 6 arrows that the screen shows and then OK or Enter. If the PC keeps no list of its drives (it was deleted, or its firmware did not keep it), it asks once. Before 3.0 the Enter key was enough, and a PC without a list did not ask.
- You can change the system on the drive, or put a build of your own there: the start asks at the computer, and you can allow it for every start ([Security and defaults](security-and-defaults.md#the-system-file)).
- To take the key away from the PC again: *Settings > LibreELEC > System > Seal > Remove a Secure Boot key* (since 3.0).
- To have the security chip of the PC keep the key, instead of the drive (since 3.0, off by default): *Settings > LibreELEC > System > Seal > Keep the Secure Boot key in the TPM* ([what it means](security-and-defaults.md#the-secure-boot-key-in-the-tpm)).
- On a PC whose key was made by a LibreELEC Hades before 2.0, *Settings > LibreELEC > System > Seal > Secure Boot key* offers to replace it ([Extras](features.md#a-new-secure-boot-key)).

Good to know before you choose it:

- Another Linux on the same PC should be up to date (from February 2025 or later): with Secure Boot on, shim keeps older Linux boot loaders from starting. Windows is not affected.
- Some PCs, laptops above all, come with *Allow Microsoft 3rd Party UEFI CA* turned off in their firmware settings. Turn it on, or LibreELEC Hades will not start with Secure Boot; Windows starts as before either way.
- Turning Secure Boot itself on or off in the firmware settings can make Windows ask for its BitLocker recovery key. Enrolling the key of LibreELEC Hades does not.

## Copy the settings

*Since 3.0.* *Tools > Copy the settings* of both installers, or `copy-settings` in a terminal, copies what is yours of a drive with LibreELEC Hades into one file of the computer: the add-ons with their accounts, the settings of LibreELEC Hades and of Kodi, the library and the Wi-Fi. The films and the music are not copied, nor what the system makes again (the thumbnails) nor the data of the Docker add-on.

1. Turn LibreELEC Hades off from its menu, so that everything is saved, and connect the drive.
2. Write a password twice and choose a folder. The file, `LibreELEC-Hades-settings-<date>.hades-copy`, is read back before the installer says that it is done. The drive is only read.
3. To put it back, take the file on a USB drive to LibreELEC Hades and choose *Settings > LibreELEC > System > Restore Backup*. It asks for the password, and restores the settings at the next start, with the same checks as any other backup.

- **Why a password:** add-ons keep the passwords of their accounts in their settings. Without it nobody opens the copy, not even you; there is no way around it. In *Advanced* there is a copy without a password, an ordinary `.tar.gz`.
- **It does not depend on LibreELEC Hades:** OpenSSL opens it on any system ([how, and what is inside](settings-copy.md)).
- **The installers never write settings into a drive.** Only LibreELEC Hades restores them.
- **If it is stopped,** or the power goes, nothing changes on the drive. A copy that did not end is deleted; after a power cut its file can stay, and LibreELEC Hades does not take it: the line that vouches for it is written last.
- **In Linux** the password needs the `openssl` program, which most distributions have. The installer for Windows needs nothing.

<a id="go-back-to-the-version-before"></a>

## Go back to the previous version

*Since 3.1.* For an update that gives you trouble. When LibreELEC Hades updates itself, it keeps the version that was there, on the same drive, for as long as there is room to spare. *Tools > Go back to the previous version* of both installers, or `go-back` in a terminal, says which one it is.

1. Turn LibreELEC Hades off from its menu and connect the drive to your computer.
2. Choose the drive in *Tools*, then *Go back to the previous version*, and press the button with that version. One small note goes into the drive, and nothing else on it changes. *Do not go back* takes the note out again.
3. Start LibreELEC Hades with this drive. It asks you to allow it first, and its screen says how: the power button of that PC is enough.

- **What stays:** your settings, your add-ons, your accounts and your library. LibreELEC Hades makes a copy of them before it goes back.
- **If the TV shows nothing** with a new version, you do not need this: LibreELEC Hades goes back by itself after three starts in which the new version could not show anything. Turn the PC off and on, and give it a couple of minutes each time ([how it works](updates.md#a-new-version-is-on-trial-until-you-see-it)).
- **A drive that only has the current version** can get any other one: *Download...* in the installer has the earlier ones, and updating with it keeps your settings and add-ons.

## Move to another disk

*Since 3.0.* *Tools > Move to another disk* of both installers, or `move` in a terminal, takes LibreELEC Hades with everything it has to another disk: from a USB stick to an SSD, to a larger drive, or to a disk inside the PC that no other system uses, and back.

1. Turn LibreELEC Hades off from its menu, so that everything is saved, and connect both drives.
2. Choose the disk that it goes to. It is erased, after the same questions as for an installation. The installer says how much it needs, and why it leaves a disk alone.
3. Start the PC from the other disk. Keep the old drive until you have seen that all is well.

- **What is moved:** the system of that version, your settings, the add-ons and their accounts, the library, the Wi-Fi, the choices of the boot menu and of *Seal*, the diagnostics, and the space for films with what it holds.
- **What is made new:** the identifiers of the disk, its partitions and its file systems, so that both drives can be connected without the PC taking one for the other, and the lines of the boot menu that name them. A disk inside the PC gets the boot menu of such a disk, and a USB drive that of a USB drive.
- **With Secure Boot** there is nothing to enroll again on the same computer: the key goes with the storage. The secret with which that computer knows the drive stays behind, and the new one gets its own.
- **On a larger disk** LibreELEC Hades makes its storage larger by itself, while it runs, the first time that it starts there. An older version does so once it is updated to 3.0. With a space for films, that space gets what the new disk has more.
- **The old drive is only read,** and stays as it is, so your accounts and the Secure Boot key are on both. Before you give it to somebody, [overwrite what it held](#before-you-give-a-drive-away). If both are connected, their two spaces for films are shown as *Films* and *Films-2*.
- **With an [encrypted storage](security-and-defaults.md#an-encrypted-storage)** it is moved whole and closed, to a partition as large or larger; for a smaller one, take the encryption off first. Have the recovery key at hand: on another computer the first start asks for it. A drive whose encryption has not finished has to be started once more before it can be moved.
- **It is one LibreELEC Hades that moved,** not a second one: both drives have the same name on the network and the same keys. For a second PC, install from scratch and [take your settings there](#copy-the-settings).
- **If it is stopped, or the power goes,** the other disk has no partition table, so it does not start by halves. Start the move again. The old drive has not been written to.
- **What stays behind:** other partitions that you made on that drive.
- **From a LibreELEC Hades that shares its disk** with Windows or another Linux, the new drive starts on PCs with UEFI, not on those that start by BIOS.

## Before you give a drive away

*Since 3.0.* Removing LibreELEC Hades, or a quick format, leaves the bytes of a drive where they were, and a recovery program could find your accounts and the Secure Boot key. If you are giving the drive away or selling it, turn on *Overwrite everything it held too* in the question of *Remove LibreELEC Hades*, in *Tools* of both installers. In a terminal it asks, or takes `--overwrite`.

- **What is overwritten:** everything in the two partitions of LibreELEC Hades, also what had been deleted there. On a drive that has LibreELEC Hades alone, the whole drive (its two ends, with the partition tables, are filled with zeros). Another partition, or a space for films, is not touched.
- **How:** once, with random data, and part of it is read back. If the drive does not take it, the installer says so.
- **How long:** as long as filling the drive, from minutes to hours. The computer does not go to sleep by itself meanwhile. *Stop overwriting*, or Ctrl+C in a terminal, ends it at any time: LibreELEC Hades is removed all the same, and the installer says how much was overwritten.
- **These are ordinary writes,** as when a drive is filled with files. Nothing is sent to its firmware.
- **If it is cut short,** by the power or the cable, the drive is not lost. Until the end LibreELEC Hades is still on it, though it no longer works: remove it again, and it starts over. In the last part, the new partition of the drive is already there and empty: Windows asks to format it.
- **What it cannot reach:** an SSD or a memory stick can keep old pieces in cells that no program can read or write. Change the passwords that matter too.

## Updating without the update channel

From 1.2, LibreELEC Hades finds its new versions itself (*Settings > LibreELEC > Updates*). 1.0 and 1.1 do not, so they are updated one of these ways, which also work on any version:

- **With an installer:** the installer for Windows ("Update" on the drive that has LibreELEC Hades), or `update` of the installer for Linux. It writes the new system and keeps everything else.
- **As in LibreELEC, with the `.tar` file** of the new version: copy it to the `Update` folder (`/storage/.update`) and restart. Over the network that folder is a share of the system, and file sharing (Samba) is off until you turn it on:
  1. In *Settings > LibreELEC > Services* turn Samba on. A window shows the name of the system, the user (`libreelec`) and the password that LibreELEC Hades generates for it; the same page keeps them if you need them again.
  2. On your computer open `\\<name of the system>\Update` (Windows) or `smb://<name of the system>/Update` (Mac, Linux), and sign in with that user and password.
  3. Copy the `.tar` file there and restart the system.

  A `.tar` that LibreELEC Hades cannot confirm as signed is installed only after you say yes on the TV, and since 2.0 once you allow it at the computer at the next start. To skip the question, copy the release's `hades-manifest.json` and `hades-manifest.json.sig` with it, or let the system reach GitHub: it recognizes the newest release by itself. [How updates are kept safe](updates.md).
- **SSH is a separate switch.** While root still has LibreELEC's default password, SSH only accepts keys: set a password first (the first-run wizard asks for it when you turn SSH on) if you want to log in with one.
