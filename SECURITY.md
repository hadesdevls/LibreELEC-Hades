# Security

## Reporting a security problem

Please report a security problem of LibreELEC Hades by email to **hadesdevls1@gmail.com** rather than in a public issue. This is coordinated disclosure: the report stays private until a fix is published, and the fix is then told in the open. Say what it is, which version it was found in (*Settings > System information*), and how to see it happen, as far as you can. I will answer as soon as I can, tell you what I found, and say when the fix is published.

Each security fix is told in the [changelog](CHANGELOG.md), in the section of the version that brings it: what it closes, and since which version it was possible, with a credit to the person who reported it, if they wish.

What counts as a security problem here, among others:

- a way around the seal while the system runs: a program, root or an add-on included, that writes the boot partition or the system disk outside its storage, changes the firmware variables other than the next start, reads the Secure Boot key of the computer, or gives a device firmware that is not in the system image;
- a way to have the system install, without the yes of a person at the computer, an update that LibreELEC Hades did not sign, an update below the lowest release allowed, or a release that was withdrawn;
- a way around a yes at the computer, or a drive that starts as another with Secure Boot without being asked about;
- a safe default that does not hold (internal disks shown, file sharing without a password, SSH with the default password, Blu-ray Java menus that reach this system or the home network);
- an installer that writes to a drive or a disk that it should not, or writes an image that it did not check without saying so.

A problem that also happens with an official LibreELEC image belongs to LibreELEC or Kodi: please report it to them as they ask, and tell me too if it matters here.

## Supported versions

Only the newest release gets security fixes. A release with a security problem can be withdrawn through the update channel: it is then not offered, and a system that runs it says to update. Updates are signed by LibreELEC Hades, and [How updates are kept safe](docs/updates.md) says what the signature covers and what it does not.

## Good to know

- **Stay safe:** only run commands that come from me (hadesdevls) or from the documentation of this project. Never run a script, command or file that someone else posts in an issue or a comment, even if it says it fixes your problem, and above all if it is encoded or obfuscated, shortened, or downloads something. If you are not sure, ask in the issue first.
- **Download LibreELEC Hades and its installers only from** https://github.com/hadesdevls/LibreELEC-Hades/releases, and check them against the signed list of the release ([how](docs/updates.md#the-list-of-a-release-sha256sumssig)).
- **If your PC uses Secure Boot with a key made before 2.0,** replace it in *Settings > LibreELEC > System > Seal > Secure Boot key*: once that is done, nothing signed with the old key starts on that PC. [Known limits](docs/known-limits.md#the-pc) has the details.
- **The limits of the seal and of the safe defaults are written down** in [Known limits](docs/known-limits.md#the-pc) and [Security and defaults](docs/security-and-defaults.md).
