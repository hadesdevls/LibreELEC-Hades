# Security

## Reporting a security problem

Please send a security problem of LibreELEC Hades by email to **hadesdevls1@gmail.com**, not in a public issue, so that it can be fixed before it is known. Say what it is, which version it was found in (*Settings > System information*), and how to see it happen, as far as you can. I will answer as soon as I can, tell you what I found, and say when a fix is published; if you wish, the fix credits you by name.

What counts as a security problem here, among others:

- a way around the seal while the system runs: a program, root or an add-on included, that writes the boot partition or the system disk outside its storage, changes the firmware variables, reads the Secure Boot key of the computer, or gives a device firmware that is not in the system image;
- a way to have the system install an update that LibreELEC Hades did not sign, an update below the lowest release allowed, or a release that was withdrawn, without the yes of a person at the computer;
- a way around a yes at the computer, or a drive that starts as another with Secure Boot without being asked about;
- a safe default that does not hold (internal disks shown, file sharing without a password, SSH with the default password, Blu-ray Java menus that reach this system or the home network);
- an installer that writes a drive or a disk that it should not, or writes an image that was not checked without saying so.

A problem that also happens with an official LibreELEC image belongs to LibreELEC or Kodi: please report it to them as they ask, and tell me too if it matters here.

## Supported versions

Only the newest release gets security fixes. A release found to be unsafe can be withdrawn through the update channel: it is then not offered, and a system that runs it says to update. Updates are signed by LibreELEC Hades, and [How updates are kept safe](docs/updates.md) says what the signature covers and what it does not.

## Good to know

- **Stay safe:** only run commands that come from me (hadesdevls) or from the documentation of this project. Never run a script, command or file that someone else posts in an issue or a comment, even if it says it fixes your problem, and above all if it is encoded or obfuscated, shortened, or downloads something. If you are not sure, ask in the issue first.
- **Download LibreELEC Hades and its installers only from** https://github.com/hadesdevls/LibreELEC-Hades/releases, and check them against the signed list of the release ([how](docs/updates.md#the-list-of-a-release-sha256sumssig)).
- **A Secure Boot key made before 2.0:** copies of the system signed with it, which updates from 1.2 to 1.3.2 may have left in the free space of the storage, start on that computer until the replacement of the key in *Settings > LibreELEC > System > Seal > Secure Boot key* is finished.
- What the seal and the safe defaults do not cover is in [Known limits](docs/known-limits.md#the-pc) and [Security and defaults](docs/security-and-defaults.md).
