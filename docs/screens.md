# Help with what the screen says

You are probably here because a screen of LibreELEC Hades showed a code for your phone. Find the words at the top of that screen below and follow the steps. Nothing on this page erases anything unless the step says so.

- [The interface is taking a while to start](#the-interface-is-taking-a-while-to-start)
- [Going back to the previous version](#going-back-to-the-previous-version)
- [LibreELEC Hades stopped before it started](#libreelec-hades-stopped-before-it-started)
- [The drive needs a repair](#the-drive-needs-a-repair)
- [The drive could not be repaired](#the-drive-could-not-be-repaired)
- [The installation did not finish](#the-installation-did-not-finish)
- [Other screens](#other-screens)

**To answer a question at the PC,** press its power button once, briefly, for yes. Or type on the keyboard or the remote the arrows that the screen shows, then OK or Enter. For no, do nothing.

<a id="the-interface-is-taking-long-to-start"></a>

## The interface is taking a while to start

LibreELEC Hades is running and the interface (Kodi) has stopped three times in a row. It keeps trying by itself.

**If the screen says that the previous version is on its way back,** there is nothing to do: this happened right after an update, and the PC restarts by itself to put the version that you had back ([more](#going-back-to-the-previous-version)).

1. **Wait a minute.** If the interface appears, there is nothing else to do.
2. **Turn the PC off and on again.** Press its power button once. If it is still on after half a minute, hold the button down for five seconds. Wait ten seconds, then turn it on.
3. **Say yes to a clean start.** After three starts in which the interface did not appear, the next one asks at the PC whether to start with nothing of yours. It is for one start only: nothing is deleted, and the next start has everything again.
4. **If the clean start works,** something that you installed or set is what stops the interface. In that start, open *Settings > LibreELEC > System > Seal > Startup items*, turn off what you added last and restart. Or put back a copy of your settings from before the problem.
5. **If the clean start does not work either,** try another HDMI socket and another cable, and take out the USB devices that you do not need to start. Then [report it](#reporting-it): this one is for LibreELEC Hades to solve, not for you.

**From a phone.** A phone that you let in before ([Hades in your browser](features.md#hades-in-your-browser)) works also now: *Now > No picture on the TV* says what happens, starts the interface or the PC again, and saves a report in the phone.

To ask for a clean start without waiting for the question, put the drive in another computer and make an empty folder named `clean-start` on the partition `LIBREELEC`. More in [A clean start](security-and-defaults.md#a-clean-start).

<a id="going-back-to-the-version-before"></a>

## Going back to the previous version

Since 3.1. The last update did not get to show its interface on this PC, so the version that you had before it comes back, with your settings, add-ons and files as they were. When the minute on the screen ends, it is put in place and the PC restarts.

- **Let it go on.** Keep the PC on until the interface is there. If the power goes in the middle, the next start finishes it.
- **To give the new version one more try,** press Enter on a keyboard, or OK on a remote with its own USB receiver, before the minute ends. Do it if you think that something else was wrong: a display that was off, a cable, a USB device. If the interface does not appear this time either, the question comes again.
- **If the screen asks you to allow it at the PC,** as it does with Secure Boot, do so: otherwise the new version stays and is tried again.

Automatic updates leave that version alone, and the next one is offered as always. If you like, [report it](#reporting-it): a version that does not start on a PC is something for LibreELEC Hades to solve.

**The other way round:** the new version works, but you want the one before, or the TV stays black with it. [How to go back](updates.md#a-new-version-is-on-trial-until-you-see-it).

## LibreELEC Hades stopped before it started

The start had to be allowed at the PC and nobody allowed it, or something was not as it has to be. The third line of the screen says which. Nothing of yours was deleted.

1. Turn the PC off with Enter, or let the count end.
2. Turn it on again. If it asked a question, it asks again: read it, and answer yes if it was you who made the change.
3. If you did not make any change, unplug the drives that you do not know, and turn the PC on again.
4. If it stops again with the same line, put the drive in a Windows PC and open the installer of LibreELEC Hades: *Tools > Check and repair* looks at the system of the drive and puts it right without touching your settings. For a disk inside the PC, start Windows on that PC and do the same.
5. If it still stops, [report it](#reporting-it) with a photo of the screen.

## The drive needs a repair

The PC was turned off, or the drive unplugged, while something was being written, and the quick check of the start could not put it right. A longer repair starts by itself when the count ends, after two minutes.

- **Let it run.** It can take several minutes, more on a large or slow drive. Keep the PC on; it restarts at the end.
- **Press a key only if you want to copy your files first:** the PC turns off, and nothing is repaired. The partition of your settings and add-ons can be read from any Linux.

To avoid it, turn the PC off from the menu on screen and wait until it is off before you unplug the drive.

## The drive could not be repaired

The repair ran and the drive still has errors. That is often a drive at the end of its life, and sometimes only a bad connection.

1. Press Enter to turn the PC off. Connect the drive to another USB socket, without a hub, and try once more.
2. If it says the same, put the drive in a Windows PC and open the installer of LibreELEC Hades. *Tools > Copy the settings* saves your add-ons, accounts and settings if they can still be read.
3. Write the drive again with the installer. **This erases the drive.** You can bring the copy of your settings back at the end.
4. If it happens again soon, use another drive: this one is failing.

## The installation did not finish

The installer of the USB drive could not go on. The lines under the title say why, and whether something was written to the disk.

- **"Nothing was written":** the disk is as it was. If you moved or unplugged a disk in the meantime, go back and choose it again.
- **"What was on the disk was erased, and it does not start yet":** the installer had already begun. Nothing else in the PC was touched. Install again, on this disk or on another one.
- **"Your other system is not affected"** (when you install beside another system): it starts as always. Choose the same disk again to finish what was begun, or to remove it.

What usually helps:

1. **The disk could not be written.** Turn the PC off, check how the disk is connected, or try another one. A disk that fails again is often at the end of its life.
2. **This PC does not see the new partitions yet.** Restart the PC and install again.
3. **The system could not be copied whole.** Try another USB port, without a hub. If it happens again, write the USB drive again with the installer for Windows or Linux.
4. **The backup could not be restored.** Install again and answer *No* to the backup. Check that the file opens on another computer.

*See the log* shows the details. To keep them, let it save a copy on the USB drive, in the folder `logs`, and [report it](#reporting-it).

## Other screens

These have no code, as they say what to do by themselves:

| It says | What it is |
| --- | --- |
| Updating LibreELEC Hades | The new version is being put in place. Keep the PC on until it restarts. If the power goes, the next start puts the version of before back. |
| LibreELEC Hades starts without the update | The file of the update was not whole, or was not for this PC. Your system is as it was: look for the update again in *Settings > LibreELEC > Updates*. |
| Getting your drive ready | The first start of a new drive. It happens once, and the PC restarts at the end. |
| Is this your LibreELEC Hades drive? | The PC cannot tell whether it started this drive before, as happens the first time in another PC. If you connected it, say yes. |
| Is the system on this drive yours? | Something in the system is not as it was signed. If you put another build there, or changed it, say yes. If not, write the drive again with the installer. |
| A blue screen comes next | The firmware of the PC asks for a code to accept the Secure Boot key. The screen says which buttons to choose. |
| LibreELEC Hades uses only one screen | With several displays connected, the interface shows on one of them, normally the TV connected over HDMI. *Settings > System > Display > Monitor* chooses another. |
| Clean start | This start has nothing of yours, because somebody asked for it. The next one is as always. |

## Reporting it

After the interface fails three times, LibreELEC Hades turns its diagnostics on by itself and saves what it saw on the drive, in the folder `hades-diag`. They turn off again once the interface has been up for a minute. Nothing is sent anywhere.

1. Put the drive in a Windows PC and open the installer of LibreELEC Hades: *Tools > Save the diagnostics here*. For a disk inside the PC, do it from the Windows of that PC. Without the installer, copy the folder `hades-diag` of the partition `LIBREELEC`.
2. [Open a report](https://github.com/hadesdevls/LibreELEC-Hades/issues/new/choose) and attach it. Say what the screen showed (a photo helps), the graphics card, and how the TV is connected.

To keep the diagnostics from turning on by themselves, delete the file `DIAG-OFF.TXT` at the top of the partition `LIBREELEC`. What they save, and what is taken out of it, is in [Diagnostics and logs](diagnostics.md).
