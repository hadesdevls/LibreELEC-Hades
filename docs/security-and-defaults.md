# Security and defaults

Nothing from LibreELEC is removed. LibreELEC is made for a box that does nothing else. A PC that also holds your other disks and your Windows needs more care, so LibreELEC Hades starts with safe values for what is unsafe by default. Each one can be turned back on, and each is explained here. To report a security problem, see [SECURITY.md](../SECURITY.md).

## The seal

Since 2.0, just before the system starts, its first program seals it, and only a restart takes the seal away. Until then the kernel refuses, to every program, root and add-ons included:

- writes to the boot partition (except its diagnostics) and to the system disk outside its storage partition;
- changes to the firmware variables other than the next start (LibreELEC Hades or Windows);
- reads of the computer's Secure Boot key;
- new firmware for devices: a device gets only the firmware file of its name from the system image.

Changes to the boot menu that you ask for in the settings are made at the next start, which then restarts by itself. What lowers the protection waits at that start for a person at the computer: showing the internal disks, a start without the seal, write access to a partition of an internal disk, going back to an older release, an update placed by hand that is not checked, the *Installer* entry of the boot menu and a line of the boot menu edited by hand. The yes is the power button, or a code of 12 arrows drawn at random and shown only on the screen, typed with the arrows of a keyboard or of a remote with its own USB receiver and then OK or Enter, within 60 seconds. After 3 wrong codes in a start, or 10 since a person last allowed something, only the power button can allow it. The remote of the TV over HDMI-CEC does not reach that screen.

*Settings > LibreELEC > System > Seal* says whether this start is sealed, and can ask for one start without the seal, or every start without it, as in LibreELEC. While the system is sealed, firmware that a device did not get (from `/storage/.config/firmware` or a driver add-on) is named when Kodi starts, with the setting that loads it as before. The storage partition (settings, add-ons, `autostart.sh`) is not part of the seal; [Known limits](known-limits.md#the-pc) says what the seal does not cover. [How it works](how-it-works.md#the-boot-seal) has the details.

## Your PC's disks

- **Started from USB, the internal disks are hidden.** In the "Run" and "Live" entries LibreELEC Hades does not start any internal storage controller, whatever its kind, until the next start ([how](settings.md#outside-the-settings-screens)). "Run (internal disks read-only)" shows them, read-only. USB drives and SD cards are mounted as usual.
- **Installed on an internal disk,** LibreELEC Hades does not see the PC's other NVMe and SATA disks either, and does not mount the other partitions of its own disk.
- **To show the internal disks by default,** turn on *Settings > LibreELEC > System > Internal disks > Show the internal disks (read-only)*. It is off, and it explains what it means before it is turned on: shown disks can be read by everything that runs in Kodi, add-ons included; "read-only" is how they are mounted, not a lock; and that entry starts the kernel without lock-down. Choosing "Run" once in the boot menu, a reset to defaults or an update with the installer turns it off again.
- **To show only some of them,** *Internal disks that are shown* keeps the NVMe and SATA disks that you untick (the one of Windows, a disk of personal files) away from the kernel. Disks are told by their model and serial number; one that cannot be told apart is kept away too while any is, and so is every disk if the list cannot be read. *Internal partitions that are shown* keeps the partitions that you untick from being mounted. A partition that is not mounted is still on its disk, where a program with full rights could read it.
- **Write access to a partition, if you choose it.** Since 2.0, *Partitions with write access* gives write access to the partitions that you choose, none by default. Each time such a partition is mounted it is checked first, and it is mounted read-only, with a notice, if Windows or the system it belongs to did not close it cleanly (Fast Startup, hibernation, a power cut) or it has errors. File sharing writes to it only with a password. The internal disks shown read-only are not written to: a Linux file system whose journal was left half applied is shown as it was left, and an NTFS drive that Windows did not close cleanly is mounted read-only, on USB as well.
- **Kernel lock-down.** The entries that hide the disks start the kernel in "integrity" lock-down, and a start that keeps internal disks away locks it down before the system starts: it loads only the modules signed for that build. With the seal, every start is locked down to confidentiality.
- **Devices keep to their own memory.** "Run" and "Live" start the kernel with DMA translation: where the PC has an IOMMU, a network card, a USB controller or the graphics card can use only the memory that the kernel gives it, so a device whose firmware was replaced cannot read the rest. On Intel, the integrated graphics are left out, as Debian does. "Run (internal disks read-only)" starts devices as LibreELEC does, and is the way back if a device misbehaves. If the USB drive of the system is not found with DMA translation, the USB controllers go without it for that start, and the screen says so.
- **The installer entry** of the boot menu is there, but LibreELEC Hades starts in "Run".
- **A copy of a drive.** Each drive written by the installers gets identifiers of its own. When a drive that carries the identifiers of the system drive is plugged in, Kodi says so at its start: if you did not make it, unplug it and do not start the computer from it.

## Network and logins

- **One choice for all of it:** *Network access* in *Settings > LibreELEC > Services* (and in the first-run wizard) is "Recommended (safer)", the defaults below, or "As in LibreELEC": file sharing without a password, SSH with the default password, no firewall and AirPlay on. It shows what will change and asks first, each setting stays adjustable on its own, and an update never changes it.
- **Samba (file sharing) is off.** When you turn Samba on, in the first-run wizard or in *Settings > LibreELEC > Services*, a window shows the address, the user (`libreelec`) and a password that LibreELEC Hades generates; *How to connect* shows them again at any time, with what Windows and macOS ask for. Sharing without a password can still be chosen, after a question that says what it opens.
- **SSH is off,** as in LibreELEC, and while the root password is the default one it accepts only keys, and says so before the login. Set a password first if you want to log in with one.
- **The firewall** starts in "home" mode on a new installation, and **AirPlay** is off.
- **Bluetooth** uses stricter pairing rules, with an option for older input devices.
- **Blu-ray Java (BD-J) menus** run in a service of their own, apart from Kodi, with no network. *Player > Discs > BD-Live: Internet for disc menus* gives them the Internet, and only the Internet ([how](how-it-works.md#bd-live)).
- **Credentials** of an address go only to its own server, and the headers that an add-on gives a stream only to its origin, not to a server that a redirect leads to.

## Updates and privacy

- **Updates** come only from LibreELEC Hades on GitHub, signed, and never from LibreELEC's update server, because an official LibreELEC update would remove Dolby Vision. LibreELEC Hades tells you of a new version and installs it after your yes ("manual", the default); "auto" downloads it by itself. Looking sends nothing about your system: no identifier, no hardware, no version. Update files that are not LibreELEC Hades are refused, and one copied by hand that is not signed is installed only after a yes on the screen. [How updates are kept safe](updates.md).
- **No usage statistics** are sent by default, and LibreELEC Hades adds no telemetry. Like LibreELEC and Kodi, it contacts the services they use (add-on repositories, time servers and the like), which the page "Privacy policy" of the system information lists. The diagnostics stay on your drive.

## The rest

- **Clock.** The PC's hardware clock is never written, so Windows keeps the right time. Once the time has been taken from the internet, LibreELEC Hades measures whether the clock keeps local time, as Windows keeps it, or UTC, as a PC without Windows does, and reads it that way from the next start (*Settings > LibreELEC > System > OS Configuration > Hardware clock*, Automatic). "Local time" and "UTC" set it by hand.
- **Hardening.** Kernel and sysctl settings that make attacks harder (a file in `/storage/.config/sysctl.d` can change the sysctl ones back), BusyBox not setuid root, and the add-ons' data, network passphrases and other secrets readable by root only. Since 2.0 every program of the system that is built from source, those of its initramfs included, is a position-independent executable, and every program and library built from source resolves the functions it calls when it is loaded and then makes that table read-only (full RELRO); NVIDIA's prebuilt driver files stay as NVIDIA ships them. 32-bit programs are off (`ia32_emulation=1` on the kernel line turns them on). With Secure Boot, the kernel ignores `init=` and `rdinit=` and passes nothing from its command line to the init.
- **SSD trim.** Once a week, at the lowest priority, the unused blocks of the storage partition are given back to the drive. `systemctl mask fstrim.timer` turns it off.
- **RGB range on AMD.** AMD graphics send limited-range RGB to a TV that cannot select the range, as the TV expects. If you set *System > Display > Colour range* to Limited for such a TV, set it back to Auto.
- **Tone mapping.** On a display without HDR, Kodi's tone mapping method is "Reference (BT.2390)" instead of Kodi's Hable, and a saved Hable or "Off" is switched to it once.
