# How updates are kept safe

An update replaces the whole system of LibreELEC Hades, so nothing that reaches your PC can change more. This page says, first in plain words and then in detail, how LibreELEC Hades makes sure that what it installs is a version that its maintainer published, and what you can choose.

## In plain words

**There are three ways a new version gets in:**

1. **From the system itself** (*Settings > LibreELEC > Updates*). Every six hours, while nothing plays, LibreELEC Hades looks on GitHub for a newer version, tells you ("New version: Settings > LibreELEC > Updates"), and installs it only after you say yes. This is the default.
2. **A file that you copy into the `Update` folder** (`/storage/.update`, a share on the network when file sharing is on), as in LibreELEC.
3. **The installers for Windows and for Linux**, which write the new version from Windows or from Linux, after they check that the image is the one that was published (below).

**Who signs a version.** Each version is signed by the maintainer of LibreELEC Hades with a private key that is never stored on GitHub or on any server. Your system carries, inside its read-only system image, the two public keys that may sign: the one in use and a spare one kept apart, so that the first can be replaced without a new installation. Nothing else is trusted: not GitHub, not the network, not a file's name. Since 2.0 the image also carries root keys, kept offline, which sign only a policy: which keys sign the releases, the lowest release that may be installed, and the releases withdrawn, usually for a security problem. With them a signing key can be replaced, and a release withdrawn, without a new installation. A withdrawn release is not offered, and a system that runs one says to update.

**What is checked before anything is installed.** A version from the system itself is taken only when:

- its signature holds for one of those two keys;
- it is newer than the version you run (an older one only when you choose it, below);
- the publisher has not withdrawn it, and it is not below the lowest release that the publisher allows;
- it is for this kind of system;
- the update file arrives whole, with exactly the size and fingerprint (SHA-256) that the signature covers.

Anything else is refused, and nothing of it is kept. It is downloaded over HTTPS only, and looking sends nothing about your system: no identifier, no hardware, no version.

**And again at the next start.** A version is installed by the system itself at its next start. Before that start reads or runs anything of the update, it checks the update file again, with the programs and the keys of the version you run, not those of the update (unless you turned off the question for files copied by hand, below).

<a id="a-new-version-is-on-trial-until-you-see-it"></a>
**A new version is on trial until you see it.** Since 3.1, for an update made from the system itself or from the `Update` folder:

- The previous version is kept on the drive while the new one is on trial. The trial ends once the interface has been on the screen for half a minute.
- If the new version does not get to show its interface in three starts in a row, the next one puts the previous version back by itself, with everything of yours as it was. For one minute the screen says so, and OK or Enter tries the new version once more. A version whose interface keeps closing goes back sooner, and restarts the PC by itself to do it.
- A start with no display on, or that you turn off before the interface is up, does not count.
- Automatic updates then leave that version alone, and offer the next one as always.
- The screens that you may see, and what to do with each, are in [Help with what the screen says](screens.md#going-back-to-the-previous-version).
- With Secure Boot, or when the previous version has been withdrawn, going back asks you to allow it at the computer, as always.
- If the new version works and you would still rather have the one before, it stays in *Available Versions* ("previous version, kept on this drive") while there are 4 GB or more free. If the screen stays black with the new one, make an empty file or folder named `go-back` on the partition `LIBREELEC` from another computer, start LibreELEC Hades, and say yes on its screen with the power button.

The first update that is protected this way is the one made *from* 3.1: it is the version that you leave that keeps itself. An update written by an installer has no previous version to go back to.

**A file that you copy by hand.** From 1.2.3, an update copied into the `Update` folder is installed without a question only when it is signed:

- the `.tar` file of a release copied together with its two small files `hades-manifest.json` and `hades-manifest.json.sig` (they are published with every release);
- or the `.tar` file alone, when it is the newest release and the system can reach GitHub: LibreELEC Hades recognizes it and keeps its signature next to it.

The version you run can be put back the same way, to repair it (for example when Kodi no longer starts): its own `.tar` with its two files is installed again at the next start. An older version is not.

The `Update` folder is for compatible updates of the same variant. By default, if Hades cannot verify a file there, Kodi shows its name and offers *Install*, *Not now* (preselected) or *Remove*. If you restart before answering, the file stays in the folder. On a sealed system, an unverified update also needs your confirmation at startup. To change variants, use [Install another build](#switching-builds).

**Your choices**, in *Settings > LibreELEC > Updates*:

- *Automatic Updates*: "manual" (the default) tells you and asks; "auto" downloads a new version by itself and installs it at the next start, as LibreELEC does.
- To stop looking for new versions: keep "manual" and turn off *Show Update Notifications*. *Available Versions* still looks when you choose it.
- *Ask before installing a manually copied update* is on by default. Turning it off skips the Kodi question for files in `Update`. The compatibility check still applies. A sealed system still asks for confirmation on the PC at startup for an unverified file. With Hades Secure Boot, only signed Hades updates are accepted.
- *Available Versions* lists the newer and the older releases of the signed list, the newest first. Going back to an older one asks first ("No" preselected), says that settings saved by this version may not all work in the older one, and offers the copy of the settings kept when this system left that version. The next start asks you to allow it at the computer. With automatic updates, the release that you left is not installed again by itself; a newer one is.
- *Keep a copy of the settings before an update*: on by default. Before each update the system keeps a copy of the settings (as *Backup* makes it, without the thumbnails) in a folder that file sharing does not show; the two newest are kept, and *Restore the settings kept before an update* puts one back. From 3.0, the images, containers and volumes of the Docker add-on are not copied, and restoring the copy leaves them as they are; 2.0 and 2.0.1 do not restore a copy made that way, and say so. A copy that would leave out a folder that cannot be read is not made, and the copies before it are kept. Turn it off for a small storage.

## Switching builds

You can try official LibreELEC or another compatible build without changing how Hades normally updates. To keep both installations separate, write the other image to a spare USB drive.

To replace Hades on this drive, start from an installed system without Hades Secure Boot. Save important files separately. Check that the other build supports your PC, library, add-ons and Kodi version. Its software will have access to your data.

1. Open *Settings > LibreELEC > Updates > Install another build*. Select the Generic x86-64 `.tar` or `.img.gz` file on a USB drive, in your downloads or on a network share. Use a simple file name. Finish any pending update first.
2. Check the name, size and SHA-256 against the file you chose. Hades cannot vouch for another publisher. Choose *Restart to confirm* only if you trust the file.
3. Check the details again on the PC. Follow the prompt there to confirm. A keyboard or a remote with a USB receiver works at startup. The TV remote over HDMI-CEC does not. Without confirmation Hades leaves the system in place.
4. Hades checks the selected file again and makes a backup of the settings in `/storage/.hades-update/backups` before replacing the system. If it cannot make the backup, it stops. The new system uses the same storage. It may handle some settings differently.

*Settings > LibreELEC > System > Seal > Prepare this PC for another build* explains your current setup. Reading it changes nothing. You can review *Settings > LibreELEC > Services > Network access* separately.

**On a drive prepared for Secure Boot** (since 3.0; before, this was refused):

- **Secure Boot is off on your PC:** the build is installed as on any other drive, without a signature. The computer's key stays on the drive. To use Secure Boot again, write the drive with the installer of LibreELEC Hades.
- **Secure Boot is on:** the start asks twice, once for the build and once to sign it with the key of your own computer, so that it starts there. Before the second yes the screen says what changes: whether that build signs its own updates, and whether its kernel says that it stays closed with Secure Boot on. Most builds do neither. After its next update, such a build starts only with Secure Boot off, and the key of your computer is erased from the drive when it is installed, as nothing would keep it safe there. To go back to LibreELEC Hades with Secure Boot, write the drive with its installer again.
- If you do not allow it, nothing changes, and a power cut leaves either the previous system or the new one, whole.

If you would rather keep your drive as it is, try the other build on a separate one. LibreELEC Hades leaves the settings of the firmware alone either way.

## Checking an installer image

**The image that the installers write.** From 1.2.3 every release has `SHA256SUMS`, the list of its files with their fingerprints, and `SHA256SUMS.sig`, its signature by the same keys. Download them with the image and keep the three files in one folder: the installer for Windows, and the installer for Linux, checks the signature and looks for the image in the list before it writes anything, and says what it found:

- **signed by LibreELEC Hades** (green): the image is the one that was published, and it arrived whole;
- **not signed** (orange): there is no signature next to it (an image of an older release, a download without those two files, a build of your own). It is written only after a question that explains this and asks you to type a word;
- **not the image that LibreELEC Hades signed** (red): the list or its signature was changed, or the list gives the image another fingerprint. It is not written; download the release again.

**With Secure Boot** (the box in the installers), only a signed update is installed from the `Update` folder, whatever that setting says, because the system signs the new version for your PC as it installs it. Install anything else with an installer.

**What a signature does not cover:**

- **The installers themselves.** From 1.2.3 the list of the files of each release, `SHA256SUMS`, is signed with the same keys (`SHA256SUMS.sig`), and the installer checks it before it writes an image (below). An installer cannot vouch for itself, though, and the one for Windows carries no paid Windows signature: download them only from https://github.com/hadesdevls/LibreELEC-Hades/releases, and check their SHA-256 against the signed list as shown below.
- **Programs that already run on your system.** Kodi and its add-ons run with full rights, and so does anyone who can sign in over SSH or write to the shares of file sharing (`Configfiles`, for one, holds what the system runs at start). Such a program or person can change the system in other ways than an update. Since 2.0 the seal keeps them from writing the system disk outside its storage, the boot partition and the firmware of the devices while the system runs, but not from changing the settings, the add-ons or `autostart.sh` in the storage ([Known limits](known-limits.md#the-pc)). Install add-ons only from sources you trust, and keep file sharing with a password, as *Network access: Recommended* has it.
- **Being told about a new version.** Someone who controls your network can keep you from reaching GitHub, and then you are not told of a new version. They cannot make the system install an older or a changed one.

## In detail

### The update channel

The image carries, in `/usr/share/hades/update` (inside the read-only system image):

- `channel.conf`: the address of the manifest, `https://github.com/hadesdevls/LibreELEC-Hades/releases/latest/download/hades-manifest.json`, and the channel, `stable`;
- `keys/hades-1.pub` and `keys/hades-2.pub`: the two Ed25519 public keys;
- `release-serial`: the number of this version (MAJOR times 1000000, plus MINOR times 10000, plus PATCH times 100, plus 99 for a final version; 1.2.3 is 1020399).

Every release on GitHub carries `hades-manifest.json` and its signature `hades-manifest.json.sig`. The manifest is a small JSON file: format, channel, its own serial, when it was issued and when it expires, and the release: version, serial, the oldest serial it can be installed over (`min_serial`), architecture (`Generic.x86_64`), and the update file with its name, address, size and SHA-256.

The client (`hades_update.py` in the LibreELEC settings add-on) checks, in this order:

1. **The signature, before the manifest is read.** Ed25519 (RFC 8032), verified with pycryptodome, over the fixed label `hades-update-manifest-1` followed by the bytes of the manifest, so that a signature made for anything else does not fit. The signature file names its key; a key that is not one of the two of the image is refused.
2. **The form.** Exactly the fields of its format: none missing, none more, none twice; whole numbers only; a manifest of 64 KiB and a signature of 4 KiB at most.
3. **Channel and architecture** must be this system's.
4. **No going back.** A manifest older (by its serial) than the newest one this system has taken is refused; that serial is kept on the system and never lowered. Since 2.0 the SHA-256 of that manifest is kept next to its serial, and another manifest with the same serial is refused (the same bytes are taken again); a renewed manifest gets a new serial. The release is offered only when its serial is higher than the image's, and installed from the system only when the image's is at least its `min_serial`.
5. **Expiry.** A manifest expires 365 days after it is signed. Whether it has expired is judged only once the clock has been set over the network in that start; before that, nothing is taken.
6. **The file.** Downloaded over HTTPS only, with the certificates of the system, never more than its signed size, and kept only when its size and SHA-256 match, both as it arrives and as it was written to the disk. It goes to Kodi's temporary folder first and into `/storage/.update` only once checked, together with the signed manifest and its signature, and with no other update left there that the next start could take instead.

Requests are plain GETs with the user agent `LibreELEC-Hades-update`, without cookies, without a proxy from the environment and without anything about the system. A redirect is followed only over HTTPS, at most four in a row, and only to the same host and port or to GitHub's hosts of release files on port 443 (`github.com`, `release-assets.githubusercontent.com`, `objects.githubusercontent.com`); anything else is refused before it is asked. A manifest has to arrive whole within 60 seconds, and a download that brings less than 64 KiB in two minutes is given up.

### The newest app for a phone (`hades-app.json`)

A release may have two more files next to its manifest, `hades-app.json` and `hades-app.json.sig`, once there is an app for phones to say something about. They are read since 3.1, only while *Hades in your browser* is on, right after the manifest and from the same place, so that no phone has to ask anybody. With no such files, as now, nothing is shown.

```json
{"format": "hades-update-app-1", "channel": "stable", "serial": 1, "issued": "2027-01-15T10:00:00Z",
 "app": {"package": "io.github.hadesdevls.hades", "version": "1.0", "code": 1, "page": "https://..."}}
```

The rules are those of the manifest: signed by one of the two keys, over the label `hades-update-app-1` and a line break followed by the bytes of the file, with `{"format": "hades-update-app-signature-1", "key": "<id>", "signature": "<base64>"}` as its signature; exactly these fields; nothing older than the newest one taken. It has the name, the version and the page of the app and nothing to install: the phone opens that page in its browser, if whoever has it says so. The page of *Hades in your browser* offers to go on in the app only while there is one, and the link says which app may open it.

### The list of a release (`SHA256SUMS.sig`)

From 1.2.3, `SHA256SUMS` lists every file of the release (the image, the update file, the installer, the source code and its lists) with its SHA-256, and `SHA256SUMS.sig` is its signature: Ed25519 over the fixed label `hades-sha256sums-1` and a line break, followed by the bytes of `SHA256SUMS`. The label is not the manifest's, so neither signature can be passed off as the other. The list leaves out itself, its signature and the manifest of the update channel with its signature: the manifest holds by its own signature, and a renewed one can replace it later without touching the list. `SHA256SUMS.sig` is a line of JSON, like the manifest's: `{"format": "hades-sha256sums-signature-1", "key": "<id>", "signature": "<base64>"}`, where the id is the first 16 hexadecimal digits of the SHA-256 of the public key (`444378a0ca23e565` for key 1, `da5e1e82124a210e` for key 2).

The installer for Windows carries the two public keys in its code (`tools/hades-installer/Signature.cs`) and checks the signature itself (Ed25519 written out with .NET's big integers, and tested against RFC 8032, against the signature of the manifest of 1.2.2 and against lists signed by the publication tools). Then it looks for the SHA-256 of the image in the list, by its value, so a renamed copy of a published image is still recognized. It does not use the network.

**To check a download yourself** (Linux or macOS with OpenSSL 3, or WSL on Windows), in the folder with the files:

```sh
# key 1 of LibreELEC Hades (for key 2, da5e1e82124a210e: XPICry2F28eC7zSIT5rfVPhSCjBTBUE7Zeb0jnu9qzs= in place of the last part)
printf -- '-----BEGIN PUBLIC KEY-----\nMCowBQYDK2VwAyEAxNiCz47zKLov6jSe9VicYhfNCA/v+rPBjEAzQsnwcww=\n-----END PUBLIC KEY-----\n' > hades-1.pem
{ printf 'hades-sha256sums-1\n'; cat SHA256SUMS; } > SHA256SUMS.tosign
sed -n 's/.*"signature": "\([A-Za-z0-9+/=]*\)".*/\1/p' SHA256SUMS.sig | openssl base64 -d -A > SHA256SUMS.sig.bin
openssl pkeyutl -verify -rawin -pubin -inkey hades-1.pem -in SHA256SUMS.tosign -sigfile SHA256SUMS.sig.bin
sha256sum -c --ignore-missing SHA256SUMS
```

The fourth line must say `Signature Verified Successfully`, and the last one `OK` for each file you downloaded. On Windows alone, `Get-FileHash <file>` gives a file's SHA-256 to compare with the list; the signature itself is what the installer checks.

### At the next start

The start of the system (the `init` of its initramfs) installs what it finds in `/storage/.update`: the first `.tar` by name, else an `.img.gz` or `.img`, else a `KERNEL` and `SYSTEM`. Before it reads or runs anything of it, it runs, from the system that is installed now (its Python, its client and its keys, never those of the update):

- **without Secure Boot:** `hades_update.py check-update`. The update is installed when it is the `.tar` named by a manifest signed for this system, for a newer release that can be installed over it or for the release that runs (the same signed bytes, put back to repair it), with that file's name, size and SHA-256 (the manifest and its signature next to it); or when it is, byte for byte and file for file, the update approved on this system. An approval holds the name, size and SHA-256 of each file, is written only when you say *Install* on the TV or choose a version from a channel that you added by hand, is kept outside the folders that file sharing offers, and is used once. Otherwise the update is not installed and is left where it is, and the screen and the kernel log say why (lines that start with `hades-update:`). With *Ask before installing a manually copied update* off, every update is installed, as in LibreELEC;
- **with Secure Boot:** `hades_update.py check-kept`, which takes only a signed `.tar`, as above; no approval counts. Anything else is removed and not installed (kernel log: `hades-secureboot:`).

Since 2.0, an update approved on the screen that is not signed, going back to an older release, and every update with *Ask before installing a manually copied update* off, also wait at that start for a person at the computer to allow them (the power button, or the code of 12 arrows shown on the screen and then OK or Enter, within 60 seconds); without it the approval is used up and the update stays in the folder. Before it writes the update, the start checks that the system of the update keeps the update channel of this one (its channel, by name and by address, its signed release number, its client and the root keys trusted: `hades_update.py check-incoming`), and keeps a copy of the settings (`hades_update.py backup`). A signed update whose system asks another channel, by name or by address, is refused as a publication gone wrong, and one approved on this system is installed with a warning; so a release that moves the channel will first need that move in a form this check can verify. Where that check cannot be made (no folder can be made for it in the storage), the update is not installed at that start, and the screen, the kernel log and Kodi say so.

Since 2.0, an update folder that is a link (to another folder of the storage, or to the storage itself) gets no update, and nothing in it is removed: the screen, the kernel log and Kodi say why. Once a `.tar` is unpacked, its kernel and system are the only ones taken: those left in the update folder before are removed first, and a removal or a move that fails stops the update, which is reported as damaged. With Secure Boot, a boot partition that has only some of the three files of Secure Boot (`HADES-SB.CER`, `EFI/BOOT/mmx64.efi` and `EFI/BOOT/grubx64.efi`) gets no update until the installer for Windows repairs it: nothing is written, the update waits in its folder, and the screen, the kernel log and Kodi name the files that are missing. An update replaces shim and MokManager only once the new GRUB is in place; otherwise the shim and the GRUB that started the system stay together.

The expiry and the newest manifest taken are not checked again at start, because the clock is not set over the network yet; the client checked both before it downloaded the file.

### A version on trial

Since 3.1 the update is not closed when it has been written and read back, but when it has been seen alive. Everything is done by the init of the initramfs, before anything of the storage runs; the seal keeps every other program away from the boot partition.

- **Before the new version starts,** the kernel and the system of the previous version are left in `/storage/.hades-before`, and the boot partition gets a record of them, `.hades-trial`, with their checksums: a copy whose checksums are not those of the record is never used. An update cut short goes back as it did, by its journal.
- **The starts are counted** in `/storage/.hades-starts`: the init adds one, and the interface sets it to 0 once it has been up for half a minute. A clean shutdown before that, a start with no display connected, a clean start, *Live*, the installer, a restore and a reset do not count. Kodi ending three times in one start counts as two, and the PC restarts by itself.
- **At the fourth start** the init waits 60 seconds with a question on the screen, and then writes the previous version back with the same code that undoes an update cut short: its kernel first and its system after it, each read back, with a journal, so that a power cut at any point ends at the next start. The previous version then puts its own boot files in place, says in Kodi what happened, and the version that failed is held back for automatic updates. It happens once for each update: there is no going round in circles.
- **A new kernel that never gets to its init** cannot count anything, so GRUB does: the update leaves `EFI/BOOT/hades-trial` with the kernel before, a count of 1024 bytes that GRUB can write, and a file that `theme.cfg` of the boot menu reads. The init takes that folder away the first time it runs. At the fourth start without it, GRUB starts the kernel of before, which goes back as above. Not on a PC that starts by BIOS, whose boot loader cannot write, nor with Secure Boot.
- **No trial is opened** where the previous version could not take part (3.0.1 and older, other builds), where the interface of the previous version was not coming up either, with Kodi turned off by hand, or on a system started from the network. That the copy cannot be kept never stops an update.
- `/flash/.hades-kept` is that record once the new version has shown its interface: the copy is kept for *Available Versions* while the storage has 4 GB free.

### What is not covered, and why

- **Root.** Kodi, its add-ons, SSH and the shares of file sharing all act with full rights on the system, as in LibreELEC. What they can do is not limited to the `Update` folder, so the check at start is a guard against a file that is not what it claims to be, not a wall against a program that already runs as root.
- **The installers.** They check the signed list before they write an image, but nothing checks an installer before it runs but you: its SHA-256 is in the signed list (below). Releases before 1.2.3 have no signed list, and the installer says so of their images.
- **Clock.** Network time is not authenticated: someone who controls the network could move the clock back so that an expired manifest seems current. They still cannot make a system take a manifest older than the newest one it has seen, a version that is not newer, or a file that was not signed.
- **Forgetting.** A reset to defaults forgets the newest manifest seen; the signature, the expiry and the version of the image still hold.
- **A key that leaks** can be replaced since 2.0 by a policy signed by the root keys, which are kept offline; a system takes it the next time it looks at the channel. Until then, and on systems before 2.0, it stays valid. A root key that leaked would need a new image.
