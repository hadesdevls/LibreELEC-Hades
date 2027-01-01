# Security and defaults

Nothing from LibreELEC is removed. LibreELEC is made for a box that does nothing else. A PC that also holds your other disks and your Windows needs more care, so LibreELEC Hades starts with safe values for what is unsafe by default. Each one can be turned back on, and each is explained here. To report a security problem, see [SECURITY.md](../SECURITY.md).

## The seal

Since 2.0, just before the system starts, its first program seals it, and only a restart takes the seal away. Until then the kernel refuses, to every program, root and add-ons included:

- writes to the boot partition (except its diagnostics) and to the system disk outside its storage partition;
- changes to the firmware variables other than the next start (LibreELEC Hades or Windows);
- reads of the computer's Secure Boot key;
- new firmware for devices: a device gets only the firmware file of its name from the system image.

Changes to the boot menu that you ask for in the settings are made at the next start, which then restarts by itself. What lowers the protection waits at that start for a person at the computer: showing the internal disks, a start without the seal, write access to a partition of an internal disk, going back to an older release (except, since 3.1 and without Secure Boot, to the version just before a new one that [never showed its interface](updates.md#a-new-version-is-on-trial-until-you-see-it)), an update placed by hand that is not checked, the *Install on a disk* entry of the boot menu and a line of the boot menu edited by hand. The yes is the power button, or a code of 12 arrows drawn at random and shown only on the screen, typed with the arrows of a keyboard or of a remote with its own USB receiver and then OK or Enter, within 60 seconds. After 3 wrong codes in a start, or 10 since a person last allowed something, only the power button can allow it. The remote of the TV over HDMI-CEC does not reach that screen.

*Settings > LibreELEC > System > Seal* says whether this start is sealed, and can ask for one start without the seal, or every start without it, as in LibreELEC. While the system is sealed, firmware that a device did not get (from `/storage/.config/firmware` or a driver add-on) is named when Kodi starts, with the setting that loads it as before. The storage partition (settings, add-ons, `autostart.sh`) is not part of the seal; [Known limits](known-limits.md#the-pc) says what the seal does not cover. [How it works](how-it-works.md#the-boot-seal) has the details.

*Protection status*, in the same place (since 3.0), says line by line what protects this start, and what LibreELEC Hades keeps in the computer outside its own drive.

## One choice for all of it

Since 3.0, *Settings > LibreELEC > System > Seal > Protection level* is one choice for the whole of it. Each part has its own setting below it, for whoever wants to choose.

<p align="center">
  <img alt="The settings of LibreELEC Hades on the System page: the protection, the seal of this start, the notices of what starts by itself and the memory protection" src="images/protection.jpg" width="760">
  <br><sub><i>Protection level</i> and the settings below it, in the Hades look.</sub>
</p>

| Protection level | The seal, and the questions at the start | A notice of what is new and starts by itself | A question before it starts | Memory protection with the internal disks shown |
| --- | --- | --- | --- | --- |
| **Default** | On | On | Off | Off |
| **Maximum** | On | On | On | On |
| **Everything off, as in LibreELEC** | Off | Off | Off | Off |

- **An update changes nothing of yours.** Your add-ons, your `autostart.sh`, Docker, SSH and Samba run as before, and nothing of what you had on the day of the update is asked about or told.
- **To lower the protection** the next start asks at the computer once, for all that you chose: its power button, or the code on the screen. Raising it asks nothing.
- **Off means off.** With *Everything off, as in LibreELEC*, no check of LibreELEC Hades acts: a changed system file, the scripts of the boot partition, an update placed by hand, and whatever is new in the storage start without a question and without a notice, as in LibreELEC. Secure Boot itself belongs to the firmware of your computer, which goes on asking for a signed kernel until you turn it off there.
- The internal disks, Samba, SSH and the firewall keep their own settings with any of the three.

### The question of "Start and see the disks of the PC"

That entry, chosen by hand in the boot menu, asks each time at the computer. Since 3.1, whoever uses it every day can say there that it is not to be asked again:

1. Type the code of 12 arrows.
2. Press the right arrow. It ticks *Do not ask again on this drive*, and the left one takes the tick off. The screen says what it means: from then on, whoever chooses that entry sees the internal disks without being asked, on any PC that starts from this drive.
3. Press OK or Enter.

Only the code gives that answer. The power button allows that start alone, and a wrong code takes the tick off, so a device that types by itself cannot tick it for you. It changes that entry and nothing else: the disks are still shown read-only, the other entries hide them, and every other question stays. Programs cannot turn the question off either: from the settings (*System > Seal > Ask when the internal disks are chosen in the boot menu*) it waits until you allow it at the computer, and to turn it on again nothing is asked. *Default* and *Maximum* turn it on again too. With Secure Boot, a new key of the computer brings the question back.

## What starts by itself

Some things run at every start without anybody opening them: scripts such as `autostart.sh`, services and timers of systemd, rules for devices, scheduled tasks, settings that name a command (a `samba.conf` of your own, the advanced settings of Kodi, a key that runs a script), the keys and the password that let someone in over SSH, and the add-ons that work in the background or that Kodi runs because they are chosen, such as the skin or the weather. Any add-on can leave one of them behind, and most have a good reason to.

Since 3.0, when something of that kind is **new or has changed**, a notice names it once, when Kodi starts. The screen of that start says it too, in a line of text in the place of the picture, where no add-on can hide it. That is all it does: it judges nothing, it stops nothing, and nothing is sent anywhere. A script counts with the files of the storage that it names: if your `autostart.sh` runs another script, a change in that one is told too. An update of an add-on that you already have is not told. If a start cannot look at all of it, it says so once and goes on, and the next ones try again.

- *Settings > LibreELEC > System > Seal > Startup items* lists all of it, with the new ones first. Turning one off keeps its files (their names get `.off` at the end), and it is turned on again in the same place.
- *Notify about new startup items* turns the notices off.
- *Ask before allowing new startup items* (off by default) goes further: what is new waits at the start until you allow it at the computer. Without one it stays turned off, nothing of it is deleted, and it is not asked about again unless it changes.

## A clean start

Since 3.0 the system can start **once with nothing of yours**: no add-ons, no scripts, no services and no settings of yours. It is for when something misbehaves, and for looking at things calmly. Nothing is deleted, and the start after it is as always.

Three ways to ask for it:

- **In the settings:** *Settings > LibreELEC > System > Seal > Clean start (once only)*.
- **From any other computer,** also when Kodi does not come up: put the drive in it and make an empty folder named `clean-start`, or a file named `CLEAN-START.TXT`, on the partition `LIBREELEC`. The start uses it up.
- **By itself, as an offer:** when the interface did not come up in the last three starts, the next one asks at the computer whether to start clean. With no answer it starts as always, and it does not ask again until the interface has come up.

In a clean start your files are in the folder `your-storage`. From there you can turn off something that starts by itself, put back a copy of your settings, or copy files to a USB drive. What else you change in that start is not kept. It has no Wi-Fi password, as that is one of your settings; a cable works.

**The copies of your settings** that are made before an update have, since 3.0, their fingerprint noted on the boot partition. When you put one back, the settings say whether it is as LibreELEC Hades made it. That says that nobody changed it afterwards, not that everything in it was good on that day.

## The system file

Since 3.0 the system file (`SYSTEM`) is checked as it is read: each block, when something needs it, against a list that was signed when the build was made. Nothing is read in advance, so the start does not wait for it. A file that you did not touch asks for nothing, and an update brings its own list.

**The computer is yours, and so is the system on it.** If you change the system file, or put a build of somebody else in its place:

- **Without Secure Boot** it starts as it always did. *Protection status* says that it is not checked, and nothing else happens.
- **With Secure Boot** the start asks at the computer, before anything of it runs. The power button, or the 6 arrows that the screen shows and then OK or Enter, start it that time. A second set of 6 arrows starts it that time and every time after: that very file is signed with the key of your own computer, so it is not asked about again and is checked as it is read from then on. If it changes again, the start asks again. If nobody allows it within 60 seconds, the start stops, and the next one asks again; nothing is lost. Where you chose *Always start without the seal*, it starts without the question.
- **A build of your own**, made from these sources, starts checked, with every protection and without a question. Each build makes its own key and signs its own system with it; no key of LibreELEC Hades takes part.

A block that does not match what was signed is not used in a start with Secure Boot, and its program fails instead. Without Secure Boot it is read all the same, and Kodi says once that the drive may be wearing out.

**Scripts of the boot partition.** LibreELEC runs `post-flash.sh`, `mount-storage.sh` and `post-sysroot.sh` as root, before everything else, where somebody put them on the partition LIBREELEC. That stays as it is. Since 3.0, with Secure Boot, the first start that finds one asks at the computer once for its content; once allowed, it runs at every start from then on, and is asked about again only if it changes. One that nobody allowed does not run, the system starts without it, and *Settings > LibreELEC > System > Seal > Ask again about the scripts of the boot partition* asks again. Without Secure Boot they run as always.

## The Secure Boot key in the TPM

Since 3.0, off by default. A drive that starts with Secure Boot has a key made for that computer alone, with which LibreELEC Hades signs its own start and its updates. The key is on the drive. While LibreELEC Hades runs, the seal keeps every program from reading it; another system on the same computer, or whoever holds the drive, can read it there.

*Settings > LibreELEC > System > Seal > Keep the Secure Boot key in the TPM* gives it to the security chip of the computer to keep, where there is a TPM 2.0. What stays on the drive is of no use without that chip, and the chip gives the key only while LibreELEC Hades starts on that computer, with Secure Boot on. Before anything else runs, the first program of LibreELEC Hades closes it until the next start.

- **It makes a new key,** because the old one was on the drive: the blue screen of the firmware asks to enroll the new one, and then to delete the old one, with the codes that the settings show.
- **If the power goes while the blue screen is open,** it comes back once without the question, and goes on by itself after ten seconds. Press nothing there: its *Reset MOK* takes away every key that was accepted, also those of another system. LibreELEC Hades starts with the key of before, says so, and the settings ask for the new one again.
- **Nothing of anybody else in the TPM changes.** LibreELEC Hades keeps nothing in it, does not clear it, does not change its password or its owner, and spends none of the tries that it counts. The PIN of Windows and BitLocker go on as they were.
- **It never stops the start.** The TPM does not give the key where what the firmware checks at the start has changed: after an update of the list of programs that may not start, which Windows brings now and then, with Secure Boot turned off, or with another motherboard. LibreELEC Hades then starts as always. It only cannot sign an update or a permission until a new key is confirmed, and the settings say so once.
- **With Secure Boot turned on again,** nothing needs to be done: the TPM gives the key as before.
- **The installers** cannot read a key that the TPM keeps. The installer for Windows says it before it updates such a drive and, with your yes, makes a new key, to be confirmed at the first start; the option can be turned on again afterwards. The installer for Linux leaves the update to be signed by the start on that computer.
- **To turn it off,** the same setting: the key goes back to the drive at the next start, and everything is as before. A release before 3.0 does not know how to ask the TPM: going back to one from the settings puts the key back on the drive as well.

It is off as it comes because it gives something only where another system on the computer, or a drive that leaves your hands, matters to you, and it can ask for a new key one day. What it does not cover is in [known limits](known-limits.md#the-pc).

## An encrypted storage

Since 3.0, off by default. The storage has your settings, your add-ons with their passwords, the Wi-Fi password and the files that you keep there. The seal keeps them from other programs while LibreELEC Hades runs, but whoever takes the drive out of the computer, or copies it, can read all of it. With *Settings > LibreELEC > System > Storage encryption > Encrypt the storage* they cannot.

**How it goes:**

1. The settings say what it means, offer to make a [copy of the settings](install.md#copy-the-settings) first, and ask what opens the storage at each start.
2. They show a **recovery key** of 48 digits, once. Write it down, on paper or in a password manager of another device.
3. The next start asks for it. Until it is typed right, nothing changes: so you know that you have it, and that your keyboard or remote works on that screen. That screen takes a keyboard, or a remote with its own USB receiver: not Bluetooth, nor the remote of the TV over HDMI-CEC.
4. That start encrypts what is there, in its place. It works on what the storage holds, not on all of the drive: a storage with settings and add-ons takes a minute or two, and one that is more than half full, as long as reading and writing the whole drive. You can press OK to use LibreELEC Hades meanwhile, and the rest is done in the next starts.

**What it needs:** 64 MB free in the storage and 64 MB in the boot partition. Taking the encryption off needs 48 MB in the boot partition. If something is missing, it says so and changes nothing.

**If the power goes,** in any moment of it, the next start goes on from there. The same holds for taking the encryption off, in the same place, which leaves every file where it was.

**What gives something away is asked at the computer.** To take the encryption off, or to have a computer open the storage by itself from then on, the start asks you to allow it on its screen, with the keyboard or the remote. Without one nothing changes, so an add-on cannot do it on its own, nor can somebody who had the drive for a while and wrote in its boot partition that it was already under way.

**How to open it at startup,** your choice:

| | At each start | Good for |
| --- | --- | --- |
| **Automatically on this computer** | Asks for nothing. The TPM 2.0 of the computer, its security chip, keeps a key of the storage and gives it only to a LibreELEC Hades that was checked | A drive that is lost, or stolen without the computer |
| **With a PIN** | 10 digits or more | The computer being taken with the drive in it too |
| **With the recovery key** | Its 48 digits | A computer without a TPM 2.0 that starts now and then |

- **On another computer** the storage asks for the recovery key, and offers to open by itself there too. *Forget the other computers* takes that back.
- **Keep the recovery key.** One day the TPM may not give its key: after an update of the firmware or of its list of programs that may not start, which Windows brings now and then, with Secure Boot turned on or off, or with another motherboard. The start then asks for the recovery key once, and whether to go on opening by itself. Without that key nobody can open the storage, I included. *New recovery key* makes another, and the one of before stops working.
- **The PIN** works together with a secret that the TPM keeps, so a copy of the drive is not enough to try PINs. On a computer without a TPM 2.0 the PIN is alone, and whoever copies the drive can try as many as they like: choose a long one. PINs that anybody would try first are refused. A wrong one makes you wait, longer each time, after five the recovery key is asked for, and nothing is ever deleted.
- **Nothing of anybody else in the TPM changes,** as with the Secure Boot key: nothing is kept in it, and none of the tries that it counts for Windows is spent.
- **It never stops the start.** Without the key, or if the storage cannot be opened, LibreELEC Hades starts without your settings and files, says so, and asks again the next time.
- **What stays outside:** the boot partition (the system itself, and the diagnostics that you make) and the [space for films](install.md#a-space-for-films).
- **What cannot open it:** any LibreELEC Hades before 3.0, and LibreELEC. The settings do not install one of them while the storage is encrypted. A Linux with `cryptsetup` opens it with the recovery key, without spaces: it is an ordinary LUKS2 volume.

What it does not cover is in [known limits](known-limits.md#the-pc), and how it is made, in [How it works](how-it-works.md#the-encrypted-storage).

## What LibreELEC Hades keeps outside its drive

The computer is yours, and the other systems on it start the same with LibreELEC Hades and without it. Take the drive out, and the computer is as it was.

**What it never touches:** the entries of other systems and the order in which they start, the keys that came with the computer, the partitions of others, the clock, and anything of Windows. It sends nothing to anyone.

**What it does write outside its drive** is in the memory of the firmware of the computer, and there are three things:

| What | When it is written | How to take it away |
| --- | --- | --- |
| Which system starts next, one time (`BootNext`) | When you restart into Windows, into another system or back into LibreELEC Hades, from the power menu or an installer | The firmware removes it as it uses it |
| The Secure Boot key of your drive | When you accept it on the blue screen of the first start with Secure Boot (*Enroll MOK*) | *Settings > LibreELEC > System > Seal > Remove a Secure Boot key* (since 3.0), and then the blue screen of the firmware |
| The list of the drives of LibreELEC Hades that this computer knows (`HadesDrives`): a number for each, which says nothing of you or of the drive | When an installer writes a drive on it, or a drive starts on it | The installers take a drive off it when they remove LibreELEC Hades |

*Protection status* shows what there is of the three on your computer. It lists every Secure Boot key of LibreELEC Hades that the computer has, also one left by a drive that you no longer use, and any of them can be removed there. A drive that was written without *Start with Secure Boot* cannot see those keys, and does not list them. While a key is being added or removed, that request is in the firmware too, until the next start.

**Only if you ask for it,** and told before you say yes:

- **On a disk that has another Linux.** *Install beside another system* adds two partitions in space that belongs to none, and one entry at the end of the boot menu of the computer, so that the other system goes on starting first. *Remove LibreELEC Hades from a disk* takes away the partitions and the entry ([how](install.md#beside-another-linux-on-one-disk)).
- **On a partition of an internal disk** that you gave [write access](#your-pcs-disks) to: what you, Kodi or your add-ons save there.
- **On a drive that you chose in an installer:** it is erased, after you type a word.

Nothing is kept in the TPM, also with [the key in the TPM](#the-secure-boot-key-in-the-tpm) turned on.

## Your PC's disks

- **Started from USB, the internal disks are hidden.** In the entries "Start LibreELEC Hades" and "Try without saving anything" LibreELEC Hades does not start any internal storage controller, whatever its kind, until the next start ([how](settings.md#outside-the-settings-screens)). "Start and see the disks of the PC" shows them, read-only. USB drives and SD cards are mounted as usual.
- **Installed on an internal disk,** LibreELEC Hades does not see the PC's other NVMe and SATA disks either, and does not mount the other partitions of its own disk, except the [space for films](install.md#a-space-for-films) of a drive that was moved there.
- **To show the internal disks by default,** turn on *Settings > LibreELEC > System > Internal disks > Show the internal disks (read-only)*. It is off, and it explains what it means before it is turned on: shown disks can be read by everything that runs in Kodi, add-ons included; "read-only" is how they are mounted, not a lock; and that entry starts the kernel without lock-down. Choosing "Start LibreELEC Hades" once in the boot menu, a reset to defaults or an update with the installer turns it off again.
- **To show only some of them,** *Visible internal disks* keeps the NVMe and SATA disks that you untick (the one of Windows, a disk of personal files) away from the kernel. Disks are told by their model and serial number; one that cannot be told apart is kept away too while any is, and so is every disk if the list cannot be read. *Visible internal partitions* keeps the partitions that you untick from being mounted. A partition that is not mounted is still on its disk, where a program with full rights could read it.
- **Write access to a partition, if you choose it.** Under *Settings > LibreELEC > System > Internal disks*, open *Visible internal partitions*. Select the media partitions by name and press **OK**. If any qualify, the next list is *Partitions with write access*. By default, none are selected. On a sealed system, confirm new write access at the PC on the next start. Each time such a partition is mounted it is checked first, and it is mounted read-only, with a notice, if Windows or the system it belongs to did not close it cleanly (Fast Startup, hibernation, a power cut) or it has errors. It also stays read-only if Hades cannot verify its state. An unrecognized NTFS flag alone does not establish that Windows shut down improperly. File sharing writes to it only with a password. The internal disks shown read-only are not written to: a Linux file system whose journal was left half applied is shown as it was left, and an NTFS drive that Windows did not close cleanly is mounted read-only, on USB as well.
- **Kernel lock-down.** The entries that hide the disks start the kernel in "integrity" lock-down, and a start that keeps internal disks away locks it down before the system starts: it loads only the modules signed for that build. With the seal, every start is locked down to confidentiality.
- **Devices keep to their own memory.** "Start LibreELEC Hades" and "Try without saving anything" start the kernel with DMA translation: where the PC has an IOMMU, a network card, a USB controller or the graphics card can use only the memory that the kernel gives it, so a device whose firmware was replaced cannot read the rest. On Intel, the integrated graphics are left out, as Debian does. "Start and see the disks of the PC" starts devices as LibreELEC does, and is the way back if a device misbehaves. If the USB drive of the system is not found with DMA translation, the USB controllers go without it for that start, and the screen says so. *Settings > LibreELEC > System > Seal > Keep the memory protection when the internal disks are shown* (since 3.0, off by default) keeps it with that entry too; if a device stops working, turn it off again.
- **The installer entry** of the boot menu is there, but the entry that starts by itself is "Start LibreELEC Hades".
- **A copy of a drive.** Each drive written by the installers gets identifiers of its own. When a drive that carries the identifiers of the system drive is plugged in, Kodi says so at its start: if you did not make it, unplug it and do not start the computer from it.

## Network and logins

- **One choice for all of it:** *Network access* in *Settings > LibreELEC > Services* (and in the first-run wizard) is "Recommended (safer)", the defaults below, or "As in LibreELEC": file sharing without a password, SSH with the default password, no firewall and AirPlay on. It shows what will change and asks first, each setting stays adjustable on its own, and an update never changes it.
- **Samba (file sharing) is off.** When you turn Samba on, in the first-run wizard or in *Settings > LibreELEC > Services*, a window shows the address, the user (`libreelec`) and a password that LibreELEC Hades generates; *How to connect* shows them again at any time, with what Windows and macOS ask for. Sharing without a password can still be chosen, after a question that says what it opens; a guest then reaches the media shares only (videos, music, pictures and the other media folders, and the drives you plug in), and the shares that can change the system (the settings of Kodi and of its add-ons, the backups, the update folder and the start-up scripts) still ask for the user and the password. On a standard setup, guests can read `Update - Help` for sign-in instructions. *Settings > LibreELEC > Services > Samba > Open all shares without a password* is off by default. Turning it on opens the system shares too. Files cross the network unencrypted, as in LibreELEC; *Encryption* in the same place encrypts them for the devices that support it, or refuses the others.
- **SSH is off,** as in LibreELEC, and while the root password is the default one it accepts only keys, and says so before the login. Set a password first if you want to log in with one.
- **The firewall** starts in "home" mode on a new installation, and **AirPlay** is off. Since 2.0 its rules are loaded before the network starts, and a family (IPv4 or IPv6) whose rules cannot be loaded gets the rules of a home network: custom rules for IPv4 alone leave IPv6 with those rules, not without a filter, and a file of custom rules that is refused makes the service fail, so that `systemctl` shows it and *Settings > LibreELEC > Network* names the setting *Firewall (some rules not loaded)*.
- **Phone apps such as Kore and Yatse** need Kodi's own remote control, which is off. *Set up a phone app (Kore, Yatse)* turns it on with a password and says what it opens: whoever gets in with it can do everything on the TV, and port 9090 asks programs for no password.
- **Keys for home automation** (*Hades in your browser*, since 3.0) do only what was ticked when they were made. The line of a key is shown once, for ten minutes, on the phone that made it, and nobody can see it again: not another phone, nor one that may administer. The TV asks before a key is made, and when you take a phone off the TV, the page names the keys that still work.
- **Hades in your browser is off,** and with it its port and, since 3.1, what it announces in the home network: the name of the PC and the port, and neither the version nor anything to know the PC by. The one other way to open a port of it is a [key for one phone](diagnostics.md#a-key-for-a-phone-that-was-never-let-in) that somebody with the drive in their hands leaves on it: it lets one phone see why the TV shows nothing, for a day, and the TV says so.
- **Bluetooth** uses stricter pairing rules, with an option for older input devices.
- **An AV receiver, if you choose one** (since 3.1), is asked what sound it gets by a program of its own that can reach your home network and nothing else: not the Internet, not your files ([how](how-it-works.md#asking-the-receiver-what-it-gets)). It is off until you choose a receiver, and it never changes anything in it.
- **A television, if you connect one** (since 3.1), is spoken to by a program of its own, shut in the same way ([how](how-it-works.md#your-tv-over-the-network)). Nothing is looked for or asked until you press *Connect a TV*. The television is known by its certificate, its key is in a file that only root reads, and neither is in a log or in a report.
- **Blu-ray Java (BD-J) menus** run in a service of their own, apart from Kodi, with no network. *Player > Discs > BD-Live: Internet for disc menus* gives them the Internet, and only the Internet ([how](how-it-works.md#bd-live)).
- **Credentials** of an address go only to its own server, and the headers that an add-on gives a stream only to its origin, not to a server that a redirect leads to. Since 2.0 the options of an address (its headers, its cookie, its ciphers and `verifypeer=false`) stay with that address when one of Kodi's HTTP clients goes on to the next one, and the debug log leaves out the secrets of requests: the values of headers other than those that describe a request, cookies, the query of an address, and the headers that Kodi's web server receives, its password among them.

## Updates and privacy

- **Updates** come only from LibreELEC Hades on GitHub, signed, and never from LibreELEC's update server, because an official LibreELEC update would remove Dolby Vision. LibreELEC Hades tells you of a new version and installs it after your yes ("manual", the default); "auto" downloads it by itself. Looking sends nothing about your system: no identifier, no hardware, no version. The `Update` folder keeps the normal compatibility checks. [Switching builds](updates.md#switching-builds) is a separate choice that requires confirmation at startup and a backup of the settings. [How updates are kept safe](updates.md).
- **No usage statistics** are sent by default, and LibreELEC Hades adds no telemetry. Like LibreELEC and Kodi, it contacts the services they use (add-on repositories, time servers and the like), which the page "Privacy policy" of the system information lists. The diagnostics stay on your drive. Since 2.0, *Minimal user agent* (*Settings > System > Internet access*, Expert, off) makes the requests of Kodi tell servers only Kodi, its version and the platform, not the system and the exact build; if a server stops answering, turn it off.

## The rest

- **Clock.** The PC's hardware clock is never written, so Windows keeps the right time. Once the time has been taken from the internet, LibreELEC Hades measures whether the clock keeps local time, as Windows keeps it, or UTC, as a PC without Windows does, and reads it that way from the next start (*Settings > LibreELEC > System > OS Configuration > Hardware clock*, Automatic). "Local time" and "UTC" set it by hand.
- **Hardening.** Kernel and sysctl settings that make attacks harder (a file in `/storage/.config/sysctl.d` can change the sysctl ones back), BusyBox not setuid root, and the add-ons' data, network passphrases and other secrets readable by root only. Since 2.0 every program of the system that is built from source, those of its initramfs included, is a position-independent executable, and every program and library built from source resolves the functions it calls when it is loaded and then makes that table read-only (full RELRO); NVIDIA's prebuilt driver files stay as NVIDIA ships them. 32-bit programs are off (`ia32_emulation=1` on the kernel line turns them on). With Secure Boot, the kernel ignores `init=` and `rdinit=` and passes nothing from its command line to the init.
- **SSD trim.** Once a week, at the lowest priority, the unused blocks of the storage partition are given back to the drive. `systemctl mask fstrim.timer` turns it off.
- **RGB range on AMD.** AMD graphics send limited-range RGB to a TV that cannot select the range, as the TV expects. If you set *System > Display > Colour range* to Limited for such a TV, set it back to Auto.
- **Tone mapping.** On a display without HDR, Kodi's tone mapping method is "Reference (BT.2390)" instead of Kodi's Hable, and a saved Hable or "Off" is switched to it once.
