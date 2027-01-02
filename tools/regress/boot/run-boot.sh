#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-boot.sh: the installer of the image (packages/tools/installer/scripts: installer-bootmenus, and the install steps
# of installer) on the boot menus of three media, with the busybox of the image (boot_test.sh: its sections 1 to 8):
#   today        the menus that scripts/mkimage of the tree writes (its two here-documents, with identifiers made here)
#   older-look   the menus of an image of 1.0 RC6 to 1.0 RC8 (ref/menus-older-look): the look of the menu, the kernel
#                found by its file
#   older-text   the menus of an image of 1.0 RC4 (ref/menus-older-text): a text menu, the kernel found by its file
# An installed system keeps the menus it was installed with when it is updated, and the installer is run from it
# (installer-bootmenus takes older menus and gives them the words of today), so the older forms stay under test.
# Also:
#   notice       kodi-failed-notice (packages/mediacenter/kodi/scripts) as kodi.service runs it, with the busybox of
#                the image (failed_notice_test.sh); a script that does nothing must fail 21 of its checks
#   themeupdate  the theme of the boot menu in an update in place (update.sh, theme_update) through the busybox of
#                the initramfs, the menus of today and the theme of REGRESS_LE_OLD (default v1.0) as the one updated
#                from (theme_update_test.sh), and with Secure Boot (sb_update) GRUB first, shim and MokManager only
#                once it is in place; the update.sh of REGRESS_LE_OLD, which has neither, must fail its 9 checks; (2.0, D5) menus that say the entry that shows the internal disks writes still say it
#                after the update, and an update.sh that gives that entry its read-only class back must fail 1 check
#   installer    what the init of the initramfs leaves for modprobe in a start of the boot entry "Installer"
#                (installer_modprobe_test.sh): no driver of NVIDIA or of Bluetooth loads by its alias, with the
#                busybox of the initramfs and the modules of the build folder; the init of REGRESS_LE_OLD (default
#                v1.0), which leaves out NVIDIA only, must fail its 3 checks
#   picture      the pictures of hades-picture (packages/sysutils/hades-picture/src/picture.c, picture-test.c), built
#                with the toolchain of the build folder together with ply-image.c of its plymouth-lite: each picture
#                on screens of 17 sizes pixel for pixel as ply-image draws it, each boot.png of the theme of GRUB,
#                and a picture that is not there; a picture.c that puts the picture one pixel off must fail
#   screens      (3.0) the screens that say what is going on before the interface, and the writing of the boot menu,
#                drawn for this computer (screens_build.sh, screens_test.py): every screen in every language on four sizes
#                with no text cut, the progress, the code for a phone read back, every text named and used, and the
#                pictures of the menu that the tree keeps
#   installerscreens  (3.0) the questions, the progress and the end of the installer of the image, as screens
#                (installer_screens_test.py: the shell and the program of the tree with the busybox of the image, on a
#                console of its own, with made up disks and steps that write nothing): every way through them and what
#                each answer does; that Enter alone, a key held down, or a screen that ends or stops, never erases or
#                installs anything, nor stops what is being installed; the windows of before where nothing can be
#                drawn; the lists of disks in their order, which open on an empty disk or on "back", for each kind of
#                disk and in their three forms; no text cut, in every language, with the longest words; and its mutations
#   termfont     the frame of GRUB's editor of an entry drawn as gfxterm draws it with the terminal's font of every
#                theme of the boot menu (term_font_test.py: packages/tools/grub/theme/hades, its theme.txt and
#                fonts/mono-*.pf2): every line glyph fills its cell, the top and bottom lines and the sides straight and
#                joined on every screen of the theme; a corner a row off and a line a column short must fail
#   scripts      what boot-picture, kodi-display-notice and kodi-failed-notice ask hades-picture to draw, with a
#                hades-picture of the test and the busybox of the image (picture_scripts_test.sh); scripts that do
#                nothing must fail 35 of its 49 checks
#   pictureask   (3.0) a display that had not said what it is when the pictures of the start were drawn: the service of
#                hades-picture itself, with a graphics device, a console and a clock of the test (picture_ask_test.c):
#                it is asked again while Kodi has not started, at longer and longer intervals and not for ever, it gets
#                its own mode once it answers, alone, and its picture is round before and after; displays that are fine
#                are not touched, and where a mode is refused nothing changes; release waits for a direct write to fb0
#                even with no display held; each of its 17 mutations must fail a check
#   netwait      the wait of "Wait for network before starting Kodi": network-wait (packages/sysutils/wait-time-sync)
#                and what clock-measure keeps for it (clock-trusted), with the busybox of the image and fakes of
#                wait-time-sync, connmand-wait-online and logger (network_wait_test.sh); each of its 7 mutations (a
#                rule of either script taken out) must fail a check
#   notreturned  the drivers that the journal of a start, or the copy of its kernel log, shows starting under
#                initcall_debug and not returned by its last line: not-returned.awk and not_returned() of collect.sh
#                (packages/sysutils/hades-diag/scripts), with the busybox of the image (not_returned_test.sh); an awk
#                that does not count the returns, and one that counts the PCI fixups, must fail 5 and 9 checks
#   codecs       what the diagnostics say of the sound: the state of each codec, node by node, and of each open stream
#                (codec-state.awk and collect.sh of packages/sysutils/hades-diag/scripts), on a /proc and a /sys of files
#                (codec_state_test.sh, with the busybox of the image); each of its 6 mutations must fail a check
#   afternvidia  after-nvidia (packages/graphics/nvidia/scripts), which kmod runs in place of loading snd_virtuoso:
#                the module is loaded once nvidia has started, at once where there is nothing to wait for, and within
#                its limits, with the busybox of the image, a /sys of files and a fake modprobe (after_nvidia_test.sh);
#                each of its 7 mutations must fail a check
#   nvidiasleep  NVIDIA's power management interface for the 580 driver (packages/graphics/nvidia/scripts): the sleep hook
#                writes suspend, hibernate and resume to /proc/driver/nvidia/suspend as systemd-sleep runs it, and nothing
#                with the 620 driver; stack-links writes the option that keeps the video memory for the legacy driver only
#                (nvidia_sleep_test.sh, with the busybox of the image); each of its 6 mutations must fail a check
#   sleepreport  the lines that each sleep leaves in the kernel log and that the diagnostics print (sleep.sh of
#                packages/sysutils/hades-diag/scripts): what the firmware offers (deep, a low-power S0 idle in the
#                FADT, an LPS0 device), what may wake the PC and the input devices that could and are not armed, how
#                the sleep went and what woke it, on a /sys and a /proc of files like the PC of issue 32 and one with
#                deep, with the busybox of the image (sleep_report_test.sh); each of its 12 mutations must fail its check
#   outputstart  the check of the output for Dolby Vision that the start makes by itself on a Radeon RX 400 or RX 500
#                (output-check.sh of packages/sysutils/hades-diag/scripts): only where it is due, after a notice, the
#                picture of the start back after it, what a person chose, also in 2.0.1 and where the boot menus lost it,
#                the safe picture of Kodi, that only who uses the screen waits for the picture of the start, and how the
#                unit ends (output_check_start_test.sh, with the busybox of the image); each of its 23 mutations must
#                fail a check
#   wake         what may wake the PC from sleep (wake.sh of packages/sysutils/hades-wake, which udev, the sleep hook and
#                the setting "Wake from sleep" run) on a /sys of files with the USB devices of issue 32 and others (a
#                Media Center IR receiver, a mouse, a game pad, a TV tuner with IR, an IR receiver on the board), each
#                HID interface with a report descriptor of bytes: each choice of the setting, a device plugged in, a
#                device seen before all its interfaces, the hook after a sleep, another device on a port, the list of
#                devices (on and off, by IDs, serial number or port; a wired Xbox controller of xpad), Bluetooth (a
#                stand-in for busctl: WakeAllowed of each paired input device, the adapters, the hook before a sleep)
#                and what sleep.sh then says of each device (wake_test.sh, with the busybox of the image); each of its
#                25 mutations must fail a check. And whether the PC comes back from its sleeps (sleep-return.sh of the same
#                package): the mark of each one, the start that finds it with what the kernel says of the reset, the sleep
#                without the driver of USB4 of a PC that hung with it, the choice of the person, another PC with the same
#                drive (sleep_return_test.sh); and (3.1.1) whether it turned itself on again after it was turned off: each of its 33
#                mutations must fail a check
#   wakesettings the setting "Wake from sleep" of the LibreELEC settings add-on and its list of devices
#                (LibreELEC-settings-9093 and 9094, system.py and its strings, with stand-ins for Kodi:
#                wake_settings_test.py) on the add-on of the recipe (archive checked against PKG_SHA256, every patch
#                with -F0), and the same with 9094 reversed, and with 9093 reversed, each of which must fail. And what the
#                add-on says and offers of a sleep that the PC did not come back from (LibreELEC-settings-9997, with
#                sleep-return.sh itself: sleep_settings_test.py), and with one of its rules changed, 9 times
#   logfilter    the filter of the diagnostics for a log in a file, in parts at once (redact.sh file, which the share
#                Logfiles uses): the same bytes as from standard input, nothing of what it takes out left, no part
#                left behind, a part that fails (log_filter_test.sh, with the busybox of the image); each of its 5
#                mutations must fail a check
#   netaccess    what sshd is told while root has the default password (no password logins, and a banner that says
#                why), not with the boot parameter ssh nor with Network access As in LibreELEC, and the line of the
#                diagnostic report that says the network access in effect, Samba without a password for the media
#                shares only or for every share (sshd_password_test.sh, with the busybox of the image); each of its 7
#                mutations must fail a check
#   servicessettings Services of the LibreELEC settings add-on: Samba's How to connect and the question before sharing
#                without a password, the button of the SSH password, Network access and its page of the wizard, the
#                media shares only or every share without a password, the control from a phone app, the encryption of
#                the shares, and the page of Hades for a phone (LibreELEC-settings-9095, 9096, 9545, 9880, 9882, 9891,
#                9912 and 9930, with stand-ins for Kodi:
#                services_settings_test.py); the same with each of them reversed must fail, and so must each of its 20
#                mutations of the add-on. ConnMan and Bluetooth notifications are also checked with fake Kodi
#                controls, with their fixes applied and reversed.
#   flash        how the init finds and mounts the boot partition and the storage (hades_find_disks and mount_flash of
#                packages/sysutils/busybox/scripts/init): the wait, the USB controllers taken out of DMA translation for
#                that start when it is not there (after the wait, or after a shorter one on a fault of the IOMMU for one
#                of them), what is left translated and why, and what the screen says when it is not found, or found and
#                not mounted (each USB device, three errors, USB4, the tables of ACPI that did not load or loaded past
#                errors of their code); which partition is /flash and which /storage when more
#                carry their identifier (once every USB disk is there: the one that the PC started from, the storage on
#                its disk, or the start stops), the disks looked at every tenth of a second, no wait for the USB disks
#                when the PC started from a partition on a disk of its own (an NVMe, or a SATA disk neither on USB nor
#                removable) and the storage is on that disk, on a /sys of files like the laptop of issue 35
#                (flash_test.sh, with the busybox of the initramfs), and kernel.iommu_group_type_locked set once it is
#                mounted, before /flash/post-flash.sh; each of its 56 mutations must fail a check
#   clockzone    (2.0) the time zone left at UTC on a computer whose clock keeps local time: zone_hint() of clock-measure
#                (packages/sysutils/busybox/scripts) with the busybox of the image and time zones as POSIX TZ strings
#                (clock_zone_test.sh: UTC with the clock 1 h ahead is said, 7 min or 0 is not, a zone with an offset
#                is not), each of its 6 mutations must fail a check; and the question of the LibreELEC settings add-on
#                (hades_clock.py of LibreELEC-settings-9441, with stand-ins for Kodi: clock_zone_notice_test.py) on the
#                add-on of the recipe, and the same with 9441 reversed, which must fail
#   twolooks     (3.0) the two looks, Estuary and Hades, that the settings add-on shows side by side once (hades_skin.py
#                of LibreELEC-settings-9926 and 9964, with stand-ins for Kodi: two_looks_test.py), without each and with copies
#                that ask it wrong
#   firstsetup   (3.0) what was answered in the installer (language, time zone, name, Wi-Fi, file sharing), put in place
#                before the wizard of the first start, which asks the rest (hades_setup.py of LibreELEC-settings-9945, with
#                stand-ins for Kodi and ConnMan: first_setup_test.py), without 9945 and with 12 copies that do it wrong
#   firstlanguage (3.0) the language chosen in that wizard, put in Kodi as soon as its repository can be read, and what
#                the page of the network says while there is none (hades_language.py of LibreELEC-settings-9989, and 9990,
#                with stand-ins for Kodi: first_language_test.py), without 9989 and with 13 copies that do it wrong
#   settingscopy (3.0) a copy of the settings with a password, as the installers make it, opened by System > Restore
#                Backup (hades_copy.py of LibreELEC-settings-9946: settings_copy_test.py), and the commands of
#                docs/settings-copy.md, without 9946 and with 7 copies that do it wrong; and what the two installers leave
#                for Hades: the copy that the one for Linux makes of a made-up storage (installer/settings_tree.py), opened
#                by Hades and by hand, what is answered for the first start, and the languages and time zones that both
#                offer (installer/settings_test.py), with 5 copies of the installer that do it wrong
#   wifips       (2.0) Wi-Fi power saving, off unless the user turns it on (issue 51): wifi-power-save of
#                packages/network/iwd/scripts with the busybox of the image, what iwd makes of the configuration that it
#                writes (iwd_quirk_check.c, built with the ell of the iwd of the build folder: as iwd reads its
#                configuration and gives the flag PowerSaveDisable), its drop-in of iwd.service and the recipe, and the
#                lines of the diagnostics on the access point (wifi_power_save_test.sh); each of its 7 mutations must
#                fail a check. And the setting of the LibreELEC settings add-on (LibreELEC-settings-9442, with
#                stand-ins for Kodi: wifi_power_save_settings_test.py) on the add-on of the recipe, and the same with
#                9442 reversed, which must fail
#   settingshelp (3.0) the explanation under the list of the settings of LibreELEC is that of the row that is chosen,
#                whatever moved the list, and no key stops on a heading (settings_help_test.py); and the same without 9969
#   settingswindows (3.0) the windows of the LibreELEC settings add-on in the drawing of Hades (LibreELEC-settings-9973 to
#                9978, settings_windows_test.py): every control that the program asks for is there, the arrows reach and leave
#                all that can be chosen (the pages of the first start with their real class), the letters, shapes and pictures
#                are there in any skin, no colour goes by its name or is the old blue, and the line of the steps has every
#                page; the first page has every language that the add-on has and the image can write, and its texts come whole,
#                in English the ones that a language does not have. Without 9973, and with 32 copies that do it wrong, it must
#                fail
#   checkfromskin (3.0) "Check picture and sound" asked for from the settings of the skin of Hades (LibreELEC-settings-9979,
#                check_from_skin_test.py): what the add-on asks of its service, the window instead of it where that is locked or
#                there is nothing to check with, one check at a time, and the window back only after a check started in it.
#                Without 9979, and with 9 copies that do it wrong, it must fail
#   findsettings (3.1) the settings of the add-on in the search of Kodi (LibreELEC-settings-9999, find_settings_test.py):
#                the pages and the lines that this PC has are told, once, and never what they are set to nor what is hidden;
#                the line that is chosen goes to the service and to the window, open or not, and to what brings it where it
#                is not there. Without 9999, and with 13 copies that do it wrong, it must fail
#   ownbus       (3.1.1) the settings add-on when Kodi changes of profile (LibreELEC-settings-9999-22, own_bus_test.py): two
#                interpreters of Python, one after the other in one process as in Kodi, with its service and its agents over the
#                real DBussy, libdbus and a bus of its own: the daemons reach the ones of both, and each ends at once, with
#                calls that are never answered, a daemon that hangs and a question on the screen. Only the thread of the loop
#                touches its connection. Without 9999-22, and with 16 copies that do it wrong, it must fail
#   dbussy       (3.1.1) what Hades changes in the library that speaks to the daemons (dbussy-9001 and 9002, dbussy_test.py):
#                messages made in several threads at once, and a bus that goes. Without either of them it must fail
#   slowserver   (3.1.1) the same add-on with servers that do not answer or stop in the middle (LibreELEC-settings-9999-23,
#                slow_server_test.py): it never waits without end, a download is whole or is not, and its window goes. Without
#                9999-23, and with 11 copies that do it wrong, it must fail
#   settingsfile (3.1.1) the file of its settings (LibreELEC-settings-9999-24, settings_file_test.py): saved whole or not at
#                all, whatever step it is stopped at or fails, and read from its copy where it is damaged. Without 9999-24, and
#                with 13 copies that do it wrong, it must fail
#   wakeonlan    (3.0) turning the computer on over the network: wake-on-lan of packages/network/ethtool/scripts, which
#                the rule of udev runs for each wired adapter, with the busybox of the image and a stand-in for ethtool:
#                on for every one without a choice, as the rule had it before, and off only for the adapter of the
#                choice (wake_on_lan_test.sh); each of its 10 mutations must fail a check. And the switches of the
#                LibreELEC settings add-on (LibreELEC-settings-9940, with stand-ins for Kodi and the same wake-on-lan:
#                wake_on_lan_settings_test.py) on the add-on of the recipe, and the same with 9940 reversed, which
#                must fail
#   firewallsettings (2.0) the firewall of the LibreELEC settings add-on when its service failed
#                (LibreELEC-settings-9881, with stand-ins for Kodi: firewall_settings_test.py): said in its name and
#                its help in every language, as before where it started well or is off; on the add-on of the
#                recipe, and the same with 9881 reversed, which must fail
#   internalwrite (2.0) write access to an internal partition in the LibreELEC settings add-on
#                (LibreELEC-settings-9540, with stand-ins for Kodi: internal_write_settings_test.py, which also reads
#                where /usr/lib/udevil/internal-mount of the tree leaves why a partition is read-only) on the add-on of
#                the recipe, and the same with 9540 reversed, which must fail
#   sealsettings (2.0) the seal in the LibreELEC settings add-on (LibreELEC-settings-9611, with stand-ins for Kodi:
#                seal_settings_test.py, which also reads the names and words of the requests and results in the init
#                of the tree) on the add-on of the recipe, and the same with 9611 reversed, which must fail; the
#                firmware that the seal refused, told at the start of Kodi (9740, the words of the kernel log read in
#                linux-9820 and linux-9825 of the tree), and the same with 9740 reversed, where only those checks fail;
#                the other systems that a person allowed as the next start, and what takes the permission away (9911),
#                the same with 9911 reversed, where only those checks fail, and each of its 13 mutations, which must
#                fail one of them
#   menulabel    (2.0, D5) what the entry of the boot menus that shows the internal disks says of itself, read-only or
#                that the partitions chosen in the settings are writable: internal-disks label on the menus of today
#                (stage menus), of 1.0 RC6 to RC8 and of 1.0 RC4, with the busybox of the image and stand-ins for mount
#                and internal-partitions (menu_label_test.sh); and an option whose word a menu has twice, put there
#                by hand: refused with the line and the word to take out, sealed or not, through kernel-line.sh of
#                hades-diag too, and no request left that every start would fail; and (3.0) an option whose default is
#                the card's (amdgpu.dvbridge_dce): on, off by hand and no choice are three things, and off by hand is
#                kept in the storage; each of its 27 mutations must fail a check
#   targetgen    (2.0) the target that libreelec-target-generator makes the default, from the files of the storage
#                (target_generator_test.sh, with the busybox of the image): a backup in /storage/.restore starts
#                the restore, another file there does not; the first start only as the init decided it
#                (/dev/.hades_first_start), never from the mark of the storage alone; the generator of REGRESS_LE_OLD
#                (default v1.0), which takes any file there and the mark of the storage, must fail its 2 checks of that
#   restorefilter (2.0) the restore of a backup reads it through before anything is changed
#                (usr/lib/libreelec/backup-restore: restore_filter_test.py, with stand-ins for the steps that change the
#                storage): a backup of every kind of entry of LibreELEC's backup is restored as always, and so are the
#                backups that LibreELEC's own code makes (tar_add_folder of the archive of the recipe, checked against
#                its PKG_SHA256, without the patches of Hades) of a storage of files, as LibreELEC 11 and 12 write them
#                and as 13 does, also unpacked for real by the script's own extraction; one with entries that it
#                never has, or that a symbolic link of the backup or of the storage would lead elsewhere, is not
#                restored and says them, and the extraction never writes through a link; the script runs in the
#                system's Python isolated (-I); each of its 16 mutations must fail a check. The backup of Hades (the add-on of the recipe with its patches) leaves out
#                the BD-Live store and the folders the stores of discs are mounted on (LibreELEC-settings-9720), and the
#                copies before an update and a restore all that it leaves out: without 9720, and with BACKUP_SKIP short
#                of the BD-Live store, each must fail its check
#   keycopies    (2.0) the old copies of the key of Secure Boot in the storage written over where no file reads them
#                (usr/lib/libreelec/hades-key-copies: key_copies_test.py, on ext4 file systems that mke2fs and debugfs of
#                the host make, with blocks of 1024 and of 4096 bytes, and a stand-in for FIEMAP): an old slot with
#                another key split over free blocks, the end and the body of an old key alone, an old slot in blocks
#                that a file holds unwritten, all written over; the slot, files and other text not changed, the file
#                system whole; each of its 10 mutations must fail a check
#   settingstexts  (3.1.1) what the settings add-on says (settings_texts_test.py): no text that reaches the screen is
#                written in its code, the questions of a Bluetooth pairing and the address of a connection are in the
#                words of the interface, and a question or a PIN pad that is left is not an error; without the patch of
#                it, and with each of 7 errors, it must fail
#   powerbutton  (3.1.1) what is the power button of the computer for hades-confirm and hades-ask, which must say the same
#                (power_button_test.py: hades-ask whole, on devices that are pipes and a /sys/class/input of files, and
#                look() of hades-confirm): that of the ACPI firmware and that of a driver of the board (intel-hid,
#                intel-vbtn, gpio-keys), and never what is plugged in or a program makes, whatever it says it is; those
#                drivers built into the kernel, and the same in the rule of udev that leaves the button to logind; each
#                of its 9 mutations must fail a check
#   confirm      (2.0) the yes of a person at the computer that the init asks for before the seal: hades-confirm
#                (projects/Generic/filesystem/usr/lib/libreelec: the power button of the computer, or a code of 12
#                arrows drawn for each attempt and shown only on the screen, 3 attempts, in the kernel's TER16x32
#                where the font is smaller, once fbcon has the screen; confirm_test.py, with stand-ins for the
#                devices, the clock, the console and its font) and its texts in the settings add-on of the recipe
#                (LibreELEC-settings-9613), each of its 35 mutations must fail a check, and so must the add-on
#                with 9613 reversed, and with 9798 reversed (the settings that send a person to that screen say what
#                it asks); and what the init counts of the attempts on the boot partition (3 in a start, 10
#                until a person says yes, in two copies: confirm_init_test.sh, with the busybox of the initramfs, which
#                runs the init), each of its 17 mutations must fail a check
#   sealinit     (2.0) what the init decides before the seal from the boot partition and the storage (seal_init_test.sh,
#                with the busybox of the initramfs): whether the kernel line is a line of the boot menus, and the one of
#                the entry that they start by themselves (the menus of scripts/mkimage of the tree and of older images,
#                as they are and with the entry that shows the internal disks as the default, against the kernel's
#                CONFIG_CMDLINE of projects/Generic/linux), a line edited at the menu in none; the first start only with
#                both marks and a new storage; the partitions of the internal disks that may be made writable; a
#                console of root before the seal only where allowed; the secret of the drive (linux-9930) made where the
#                start gives the drive one, a file that the seal cannot keep never given to it, and what of it goes to
#                fs-resize in a first start; the hard reset made before the seal (the key slot carried across, the file
#                of the drive's secrets written over before mke2fs, what failed told to Kodi), and the file of the drive's
#                secrets that scripts/mkimage puts in the image; (3.0) with what is decided kept by the hades-verity of
#                the tree; the space for films of its disk, which the seal lets be written; each of its 83 mutations
#                must fail a check
#   bootfonts    (2.0) the fonts of the theme of GRUB (packages/tools/grub/theme/hades/fonts) are what
#                make-boot-theme.py makes of Jost and of Liberation Mono (the archive of liberation-fonts-ttf, checked
#                against its PKG_SHA256): the theme made again and its fonts compared byte for byte, both ways
#                (boot_fonts_test.py); a byte of a font changed on either side, a font less and a font more must each
#                be seen. Needs Pillow and NumPy in the Python of the host
#   factoryreset (2.0) the partition that a reset makes anew (packages/mediacenter/LibreELEC-settings/scripts/factory-reset,
#                get_target; factory_reset_test.sh, with the busybox of the image): with disk=UUID= or LABEL=, the storage
#                mounted at /storage, which the start chose, also where blkid gives first another partition with the same
#                identifier (a second drive written with dd); a factory-reset that takes the first one blkid gives, as
#                before 2.0, must fail its 2 checks. And the whole script: what it could not do goes to the journal and
#                to Kodi, never "done!" in its place (what is left after a removal, as the find of busybox ends with 0
#                all the same), and the hard reset of an ext4 storage is the init's (nothing here writes the partition,
#                which the seal keeps from it); each of its 8 mutations must fail a check
#   fsresize     (2.0) the secret of the drive (linux-9930) when the first start makes the storage again
#                (packages/sysutils/busybox/scripts/fs-resize; fs_resize_test.sh, with the busybox of the image and
#                stand-ins for the tools that make the file system and for the kernel's file of the drive): the secret
#                there written over with zeros before mke2fs, never through a link, and a new one in the new file system
#                where the init said the drive gets one (the file of the drive's secrets: a map and 16 places, all of
#                it written over); the key slot of Secure Boot carried as before; and (3.0) what was answered in the
#                installer carried by hades-first-setup, or nothing at all where nothing was answered; each of its 19
#                mutations must fail a check
#   sbrenew      (2.0) a new Secure Boot key for a computer whose key was made before 2.0: hades-sb-renew and the signer
#                hades-sb-sign (packages/sysutils/hades-secureboot/scripts) with a stand-in for shim 16.1 and MokManager
#                (sb_renew_test.py): enrolled, used, the old key deleted in each copy and each certificate of it; each
#                refusal at the firmware, cancel, keep and retry; a power cut before each write and in the middle of a
#                write of the slot; the files of a renewal gone, and put back from its record in the storage (never
#                one that does not check with the key of the computer); (3.0) a key of LibreELEC Hades taken away from
#                the computer when the settings ask for it, and nothing else; the certificate byte for byte the
#                installer's (tools/hades-installer/TestVectors.cs); each of its 31 mutations must fail a check. And
#                what the init does with the key (sb_init_test.sh, with the busybox of the initramfs, in a user and mount
#                namespace of its own): the signatures of an update made in a file system in memory, never in the storage, with the
#                memory it needs or not at all; the request of the settings for a new key, read once, only in a start
#                that is to be sealed, with the boot partition and the EFI variables writable only while it runs, and
#                what was decided at the computer signed again when the certificate is another one; each of its 26
#                mutations must fail a check. And what the init does with a key that the TPM keeps (3.0, below): asked for
#                once, before anything of the drive runs, given to who signs and to nobody else, and the TPM closed before it
#                hands over, or before anything that is not verified runs; each of its 20 mutations must fail a check
#   tpmkey       (3.0) the Secure Boot key of the computer kept in its TPM, an option (packages/sysutils/hades-verity/src/
#                hades-tpm.c, compiled with AddressSanitizer), with a TPM 2.0 of software (swtpm; NOT-RUN without it): in
#                what starts the key is given and in what it is not; the TPM of a computer with Windows, with another
#                Linux and with nobody, everything that can be seen of it the same after each step, its count of failed
#                tries too, and what they keep in it opening as before; one that is slow, wrong, 1.2 or full; the record
#                damaged at every byte and cut at every write (tpm_test.py); and turned on, off and renewed with
#                hades-sb-renew, whose next PCR 7 is worked out from the log of the firmware, with the power cut before
#                and in the middle of every write (tpm_renew_test.py). And the kernel's gate (security/hades/tpm.c of
#                linux-9846, compiled for the host: tpm_gate_test.py): no driver looks for a TPM until the init says so,
#                and nothing is sent to it from the moment that the init closes it. Each of the 17, 14 and 11 mutations
#                must fail a check
#   sbkeysettings (2.0) the Secure Boot key in the LibreELEC settings add-on (LibreELEC-settings-9795, with stand-ins
#                for Kodi: sbkey_settings_test.py, which also reads the words of the request in the init of the tree and
#                the results and the status of its hades-sb-renew): System > Seal > Secure Boot key, hidden where there
#                is nothing to do and named after where a replacement is, its questions with "No" preselected and its
#                lists with nothing preselected, its requests, what came of them and the notice at the start of Kodi, on
#                the add-on of the recipe; (3.0) "Keep the Secure Boot key in the TPM", off as it comes, shown only where
#                it can be done, its two questions, what it says of a TPM that did not give the key, once, and an update
#                that could not be signed not downloaded; each of its 7 and 15 mutations must fail a check, and the same
#                with 9795 reversed, and with 9955 reversed, must fail
#   flashclear   (2.0) the free clusters of the boot partition written over with zeros before the seal, with Secure
#                Boot (usr/lib/libreelec/hades-flash-clear: flash_clear_test.py, on FAT12, FAT16 and FAT32 file systems
#                that the mkfs.fat and the mtools of the toolchain of the build folder make over random bytes, one as
#                scripts/mkimage makes the boot partition): every free cluster zero and every other byte as it was,
#                fsck.fat -n clean before and after; nothing written when the copies of the FAT differ, the volume is
#                marked dirty, the boot sector does not hold together, a chain is broken, loops, leaves the volume or is
#                shared, a file is longer than its chain, a folder is marked free, or the partition is mounted writable;
#                each of its 14 mutations must fail a check
#   sbroll       (2.0) the kernel of before that an update leaves behind, with Secure Boot (sb_roll_test.sh, with the
#                busybox of the initramfs and the hades-sb-sign of the tree, run by the Python of the host on the GRUB
#                of the build folder signed with a key made there): its copy in the storage kept without its signature,
#                signed again only with a yes at the computer, into the memory, and the restart into it; without the
#                yes the new system stays; the journal of an older init; without Secure Boot as before;
#                hades-flash-clear run before the seal only with Secure Boot, on the boot partition mounted once and
#                read-only, once for its files as they are; each of its 26 mutations must fail a check
#   sbclosed     (3.0) whether the kernel of another build says that it stays closed with Secure Boot (hades-sb-sign
#                closed, sb_closed_test.py), on kernels made here and on the one of the build folder; each of its 5
#                mutations must fail a check
#   powercut     (3.0) the power cut at every write of an update, of the return to the system of before and of a new GRUB
#                (flash_cuts.py): the functions of the init and of update.sh run in QEMU (it needs KVM) on the kernel of
#                the build folder, every write and every flush of the disk is logged, and the disk that each cut can
#                leave, also with the writes since the last flush lost in any order, must still have a KERNEL and a GRUB
#                that load, and a journal with its copies wherever KERNEL and SYSTEM are not of the same system; each of
#                its 5 mutations must fail its own rule
#   bootnext     (3.0) the next start of the PC, chosen once (usr/lib/libreelec/hades-bootnext: bootnext_test.py, with
#                the busybox of the image on a folder of variables made as efivarfs shows them): "Restart into Windows",
#                "Restart into another system" and the restart that comes back to this system: what each says, line by
#                line, and every variable byte by byte, as nothing but BootNext may change; the entries that are not of
#                another system never listed, and refused when asked for all the same; the name that people read of
#                each; while the system is sealed, only those that the seal names can be set, and for the others a
#                request is left for the init (root's only, through no link, not where the storage is in memory); where the
#                menu of the systems is on, the mark in the storage that has GRUB go past it for one start; each of its
#                30 mutations must fail the checks that it is about, and no other
#   bootallow    (3.0) another system of the PC allowed at the computer, once (the init: boot_allow_test.py, with the
#                busybox of the initramfs, and hades-bootnext with the one of the image): one start for each case, from
#                the requests to the seal or the restart: who is asked about what, the name coming from the firmware
#                and never run by a shell; what is kept on the boot partition, and what the settings are told; only an
#                entry that is still the one that was allowed goes to the seal, 10 at most; the restart goes where the
#                person chose, and every other variable stays as it was; taking a system away. (3.0) The menu of the systems of the
#                computer: turned on and off with a request, who is asked, made anew only when something changed, what
#                is told when a system does not start by itself, nothing changed in another computer; (3.0) the partitions that the seal lets be written, the space for films with them; each of its 32
#                mutations must fail
#   systemsmenu  the menu of the systems of this computer (hades-systems-menu of projects/Generic/filesystem), on a boot
#                partition that is a folder, with the menus of today and the theme of the tree (systems_menu_test.py):
#                grub.cfg differs only by the lines of the menu, and is the one of before once it is off; names of the
#                firmware with quotes and orders; which entry starts in each case, by the menus themselves; a failure at
#                each write; the pictures for the 16 screens; internal-disks and installer-bootmenus on the same menu;
#                a system that cannot start asked for twice and no more, with a clock that is right, goes back, stands
#                still or is not there; only the systems that the firmware has as they were; an update in place keeps
#                it; each of its 27 mutations, and the 2 of the update, must fail
#   systemssettings (3.0) that menu in the LibreELEC settings (systems_settings_test.py, with stand-ins for Kodi): its
#                texts in every language, what is shown in each start, the requests that the init takes and what it
#                answers; each of its 13 mutations must fail
#   grubpatches  the changes of Hades to GRUB, compiled for this computer with stand-ins for the firmware
#                (grub_patches_test.py): the output that the boot menu is drawn on (grub-9028), on lists of outputs, the
#                picture that the selected entry has of its own (grub-9029), and what the menu of the systems needs to
#                end (grub-9030 to grub-9033): who chose an entry, the seconds of the clock, a write that is on the disk
#                before the restart, and a boot entry found by its contents; each of its 24 mutations must fail
#   protectionsettings (3.0) the page "Protection status" of the LibreELEC settings add-on (its patches 9922,
#                9924 and 9925, with stand-ins for Kodi: protection_settings_test.py, with the hades-verity of the tree,
#                and the words of the init and of hades-sb-renew): its texts in every language; what the init keeps on
#                the boot partition read as the init reads it; a line for each thing that protects a start, and what is
#                kept in the computer outside the drive; the scripts of the boot partition asked about again; a system
#                file read damaged said once; a Secure Boot key removed with a code; each of its 22 mutations must fail a
#                check, and the same without 9922 and what came after it
#   protectionlevels (3.0) one choice for all of the protection ("Default", "Maximum", "Everything off, as in
#                LibreELEC") and each part of it, what starts by itself, a clean start, the copies of the settings and
#                another build with Secure Boot, in the settings add-on (its patches 9913 and 9927 to 9929, with stand-ins
#                for Kodi: protection_levels_test.py, with the hades-verity and the hades-autorun of the tree): the texts
#                in every language; what is asked of the next start for each choice, and what is said of it; one of the
#                things that start turned off and on without deleting it; what is new told once; each of its 47 mutations
#                must fail a check, and the same without 9929, without 9928 and without 9927
#   systemstart  (3.0) what a start does with a system that it can check and with one that it cannot, with the scripts of
#                the boot partition and with what was decided at the computer (system_start_test.py): the init of the
#                tree, whole, in User-Mode Linux (a kernel that runs as a program of the host: no virtual machine and no
#                right of root), with the programs of the system tree of the build folder, on a boot partition and a
#                storage in files, with two releases that are two builds with a key each; who is at the computer is an
#                input device of that kernel; each of its 32 mutations (of the init, of hades-verity and of hades-ask)
#                must fail a check
#   ownstart     (3.0) what a start does with what the person has and with what the person chose, in the same lab
#                (own_start_test.py): an update to this release finds add-ons, scripts, units and rules and says and asks
#                nothing; what is new is told once, or waits for a yes where a person chose so, and nothing is deleted;
#                with every protection off nothing checks, asks or tells; a clean start, by the settings, by a file on the
#                boot partition and after three starts without the interface; another build on a drive prepared for Secure
#                Boot, with it off and on; each of its 31 mutations of the init must fail a check
#   systemcut    (3.0) the power cut at every step of an update between releases that check their system, and from and
#                to 2.0.1, with Secure Boot and without it, in the same lab (system_cut_test.py): after each cut a
#                release starts by itself, with KERNEL and SYSTEM of one release and nothing left behind; each of its 3
#                mutations must fail. It takes about an hour with REGRESS_JOBS=6
#   trial        (3.1) a new version on trial after an update, in the same lab (trial_test.py): one that never shows its
#                interface goes back by itself to the version before, once, with everything of the person's as it was; one
#                that lives stays, with or without the copy of the one before; what is not counted; going back by hand;
#                with Secure Boot, a withdrawn version and a build of somebody; a kernel that never gets to its init; and
#                the power cut at every step of the update, of going back and after it; each of its 17 mutations must fail
#   trialgrub    (3.1) the starts that GRUB counts of a new version whose kernel never gets to its init, with the
#                firmware of QEMU (it needs KVM and OVMF), the GRUB and the kernel of the build folder, the menus of today,
#                the theme of the tree and what the init writes (trial_grub_test.py): three starts of the new version, each
#                one on the disk before its kernel runs; the fourth of the version before, with the words of its own start
#                and hades_before; a count that cannot be read; no trial; each of its 5 mutations must be caught
#   raiddisks    (3.0) the disks of a motherboard of AMD in RAID mode, outside the kernel (raid_disks_test.py, with the
#                busybox of the image, a /sys of files and stand-ins for Kodi): what internal-disk-choice and the settings
#                (LibreELEC-settings-9941, in every language) say of the ones that the kernel leaves alone, no write
#                access to any of them, none offered by the installer of the image, and nothing new on a computer
#                without them; each of its 13 mutations must fail a check
#   installerdisk  (3.0) what the installer of the image shows of a disk before it erases it whole: its serial number in
#                the menu; in both questions, the model, the connection, the size, the serial number and the partitions;
#                and that it asks and does what the one of 2.0.1 did (REGRESS_LE_OLD_INSTALLER). A mutation: without them
#   versionfile  (3.0) VERSION.TXT, by which the installers say which version a drive has, in an update in place
#                (update.sh, version_update) through the busybox of the initramfs: it says the version of the SYSTEM that
#                is there, also after the init puts the one of before back, and nothing where it cannot be compared; read
#                with the installer for Linux of the tree (version_file_test.sh); each of its 3 mutations must fail
#   owncut       (3.0) the same cuts at every write that a start makes for what a person chose, or for what is new in the
#                storage (own_cut_test.py): the protection turned off, on and back, something new that is told, refused or
#                allowed, a clean start, and another build on a drive prepared for Secure Boot. What was chosen is done, or
#                as it was, and never something in between; each of its mutations must fail
#   growstorage  (3.0) a storage that was moved to a larger disk takes the rest of it in a sealed start (hades-grow-storage of
#                packages/sysutils/busybox/scripts: grow_storage_test.py), on the kernel and the system of the last image
#                (REGRESS_LE_IMAGE: its path without .kernel and .system) in QEMU with KVM: nothing else of the disk can be
#                written, the space for films only when the seal names it, and the power cut at every write of it leaves a
#                storage that e2fsck takes, whole, which the next start ends; one without the check of the disks (nofsck) leaves
#                it as it is; its two mutations must fail
#   cryptstart   (3.0) a storage that a person encrypts, in the lab of systemstart (crypt_start_test.py): the init and
#                hades-crypt of the tree with the real cryptsetup, device mapper and ext4, on a storage with data that is
#                compared file by file: encrypted, opened by the TPM, by a PIN and by the recovery key, on this computer and
#                on another, stopped half way, reset, and taken off again; what somebody with the drive wrote in its header or
#                in the boot partition, or an add-on asks for; a start that does not open it; a boot partition without room;
#                and a system of before. The person types on an input device of that kernel. Each of its 43 mutations (of
#                hades-crypt and of the init) must fail a check. About an hour with REGRESS_JOBS=4
#   cryptcut     (3.0) the power cut while a storage with data is encrypted, while the encryption is taken off and while
#                what opens it changes (crypt_cut_test.py): what was written and not flushed is there or not, whichever, the
#                last write whole or torn, and one start in four that goes on with it is cut too. No file is lost, and one
#                of the keys always opens it; each of its 6 mutations must lose something. REGRESS_CRYPT_CUTS says how many
#                (default "encrypt:60 decrypt:60 keys:40 mutants", about an hour with REGRESS_JOBS=4; all of them, 300, 300
#                and 200, with "encrypt decrypt keys mutants"). cryptstart and cryptcut need a build folder with cryptsetup, or
#                REGRESS_CRYPT_FROM: the folders, with colons, of packages of cryptsetup, libdevmapper and json-c installed for
#                the image (NOT-RUN without them)
#   cryptseal    (3.0) an encrypted storage in a sealed start (linux-9989: crypt_seal_test.py), on the kernel and the system of
#                the last image (REGRESS_LE_IMAGE, as growstorage) in QEMU with KVM: the secret of the drive is made and
#                proven in the sectors of the partition, the key of the PC and that secret are not read by any device, the
#                device of the storage stays as it is, and those of a person are opened and closed as ever; also with the
#                storage half encrypted, and not encrypted. REGRESS_CRYPT_KERNELS: kernels, with colons, without that patch or
#                with a defect in it, each of which must fail. With an image older than cryptsetup, REGRESS_CRYPT_FROM has it
#                and the .ko of dm-crypt. REGRESS_CRYPT_REFERENCE: a different complete reference image. Check
#                both images and live access to ordinary test data on every start.
#   cryptsettings  (3.0) the encryption of the storage in the settings add-on (its patches 9956 and 9957, with stand-ins for
#                Kodi: crypt_settings_test.py): what it shows in each state, what it says and asks before it asks anything of
#                the next start, the recovery key, which is in no file and in no log, and the words that hades-crypt and the
#                init of the tree read and write; each of its 12 mutations must fail a check, and the same without 9956
#   cryptplaces  (3.0) what looks for the disk of the storage finds it under the mapping of an encrypted one
#                (crypt_places_test.sh): the disks that the settings may keep away, and the record of the drive in the
#                diagnostics; each of the two without it must fail (kodi-failed-notice is in notice)
# Not a stage (it needs an image and KVM): picture_race_qemu.sh, Kodi's "hades-picture release" that comes while a
# picture of the start is being drawn, in QEMU (its head says what it checks).
# Host test only: it writes under $REGRESS_WORK/boot and reads the tree at $REGRESS_LE_REF and the busybox of the build
# folder ($REGRESS_LE_BUILD/install_pkg/busybox-*).
# usage: run-boot.sh all | verdict [<log>] | <stage>...       stages: menus today olderlook oldertext notice themeupdate installer picture
#                                                              screens installerscreens scripts pictureask netwait notreturned codecs afternvidia nvidiasleep
#                                                              sleepreport outputstart wake wakesettings logfilter netaccess
#                                                              servicessettings flash clockzone twolooks firstsetup firstlanguage settingscopy wifips settingshelp settingswindows checkfromskin findsettings ownbus dbussy slowserver settingsfile wakeonlan
#                                                              internalwrite
#                                                              sealsettings menulabel targetgen restorefilter
#                                                              keycopies confirm sealinit bootfonts factoryreset
#                                                              fsresize sbrenew tpmkey sbkeysettings flashclear sbroll sbclosed
#                                                              powercut bootnext bootallow systemsmenu systemssettings grubpatches
#                                                              protectionsettings protectionlevels systemstart ownstart systemcut trial trialgrub owncut raiddisks
#                                                              installerdisk versionfile growstorage cryptstart cryptcut cryptseal
#                                                              cryptsettings cryptplaces
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init boot
MN=$RG_W/menus
LT=$RG_W/le

busybox_of_image() {
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"
  ls "$REGRESS_LE_BUILD"/install_pkg/busybox-*/usr/bin/busybox 2> /dev/null | sort | tail -n 1
}

# hades-verity of the tree $1, for this machine, into $2: its sums and its decisions run without the kernel of the image
HADES_VERITY=packages/sysutils/hades-verity/src
verity_here() {
  rg_log $RG_W/logs/hades-verity.build.log gcc -O1 -Wall -Werror -o "$2" "$1/$HADES_VERITY/hades-verity.c"
}

# the menus that scripts/mkimage writes for the Generic image: the variables of the boot entries (from
# HIDE_INTERNAL_DISKS to BOOT_OPTIONS) and the two here-documents of syslinux.cfg and grub.cfg (their first line with or
# without the "|| die ..." that mkimage writes after it), run with identifiers made here; status 1 when they are not
# where they were
menus_of_mkimage() {
  local out=$1 mk=$LT/scripts/mkimage
  rg_fresh "$out"
  awk '/^HIDE_INTERNAL_DISKS=/, /^BOOT_OPTIONS=/ { print }
       /^  cat <<EOF >"\$\{IMG_TMP\}\/(syslinux|grub)\.cfg"( \|\| die "[^"]*")?$/, /^EOF$/ { print }' "$mk" > "$out/menus.sh"
  [ "$(grep -c '^  cat <<EOF >' "$out/menus.sh")" = 2 ] && grep -q '^BOOT_OPTIONS=' "$out/menus.sh" ||
    { echo "the boot entries are not where they were in scripts/mkimage"; return 1; }
  ( IMG_TMP=$out UUID_SYSTEM=0A1B-2C3D UUID_STORAGE=0a1b2c3d-4e5f-4a6b-8c7d-9e0f1a2b3c4d KERNEL_NAME=KERNEL
    . "$out/menus.sh" ) < /dev/null || { echo "the boot entries of scripts/mkimage did not run"; return 1; }
  mv "$out/grub.cfg" "$out/EFI_BOOT_grub.cfg" || return 1
  echo "menus of scripts/mkimage: grub.cfg $(grep -c '^menuentry ' "$out/EFI_BOOT_grub.cfg") entries, syslinux.cfg $(grep -c '^LABEL ' "$out/syslinux.cfg") entries; $(head -n 1 "$out/syslinux.cfg")"
}

stage_menus() {
  rg_le_tree "$LT" scripts/mkimage packages/tools/installer/scripts || { rg_item menus FAILED "the tree at $REGRESS_LE_REF"; return 1; }
  rg_fresh "$MN"
  if rg_log "$RG_W/logs/menus.log" menus_of_mkimage "$MN/today" &&
     grep -q -E '^# hades-features:.* other-disks-hidden( |$)' "$MN/today/EFI_BOOT_grub.cfg" &&
     [ "$(grep -c '^menuentry ' "$MN/today/EFI_BOOT_grub.cfg")" = 4 ] && [ "$(grep -c '^LABEL ' "$MN/today/syslinux.cfg")" = 4 ]; then
    rg_item menus PASSED "$(grep -a '^menus of' "$RG_W/logs/menus.log")"
  else
    rg_item menus FAILED "$(grep -a -v '^== ' "$RG_W/logs/menus.log" | tail -n 1)"
  fi
  cp -a "$HERE/ref/menus-older-look" "$HERE/ref/menus-older-text" "$MN/"
  local bb
  bb=$(busybox_of_image)
  if [ -n "$bb" ] && "$bb" sh -c 'exit 0' 2> /dev/null; then rg_item busybox PASSED "$bb"
  else rg_item busybox FAILED "no busybox of the image in $REGRESS_LE_BUILD/install_pkg"; fi
}

# medium <name> <menus folder> <look 0|1>: boot_test.sh on that medium, one item a section and one for the whole
medium() {
  local n=$1 menus=$2 look=$3 L W bb x want s ok bad r total
  L=$RG_W/logs/$n.log W=$RG_W/run-$n
  bb=$(busybox_of_image)
  rg_fresh "$W"
  if [ ! -f "$menus/EFI_BOOT_grub.cfg" ] || [ -z "$bb" ]; then
    for s in s1 s2 s3 s4 s5 s6 s7 s8 total; do rg_item "$n-$s" FAILED "no menus ($menus) or no busybox of the image"; done
    return 1
  fi
  rg_log "$L" bash "$HERE/boot_test.sh" "$LT/packages/tools/installer/scripts" "$bb" "$menus" "$W" "$look"
  total=0
  for x in "1 2" "2 2" "3 2" "4 2" "5 7" "6 9" "7 $((12 + look))" "8 49"; do
    set -- $x
    s=$1 want=$2 total=$((total + want))
    ok=$(grep -a -c -E "^ok   $s " "$L"); bad=$(grep -a -c -E "^FAIL $s " "$L")
    if [ "$ok" = "$want" ] && [ "$bad" = 0 ]; then rg_item "$n-s$s" PASSED "$ok of $want"
    else rg_item "$n-s$s" FAILED "$ok of $want ok, $bad FAIL: $(grep -a -m2 -E "^FAIL $s " "$L" | tr '\n' ' ' | cut -c1-200)"; fi
  done
  r=$(grep -a -m1 '^RESULT ' "$L")
  if [ "$r" = "RESULT pass=$total fail=0" ]; then rg_item "$n-total" PASSED "$r"
  else rg_item "$n-total" FAILED "${r:-no RESULT line}, RESULT pass=$total fail=0 expected; $(rg_last "$L")"; fi
}

stage_today() { medium today "$MN/today" 1; }
stage_olderlook() { medium older-look "$MN/menus-older-look" 1; }
stage_oldertext() { medium older-text "$MN/menus-older-text" 0; }

stage_notice() {
  local bb L v m x S=$RG_W/le-notice/packages/mediacenter/kodi/scripts/kodi-failed-notice
  bb=$(busybox_of_image)
  rg_le_tree "$RG_W/le-notice" packages/mediacenter/kodi/scripts/kodi-failed-notice packages/sysutils/busybox/scripts/functions
  if [ -z "$bb" ] || [ ! -f "$S" ]; then
    rg_item failed-notice FAILED "no busybox of the image, or no kodi-failed-notice at $REGRESS_LE_REF"
    rg_item failed-notice.empty FAILED "no busybox of the image"; return 1
  fi
  L=$RG_W/logs/failed-notice.log
  rg_log "$L" bash "$HERE/failed_notice_test.sh" "$bb" "$S" "$RG_W/le-notice/packages/sysutils/busybox/scripts/functions"
  v=$(rg_pass "$L" '^failed-notice: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item failed-notice "$(rg_say "$v")" "$(rg_rest "$v")"
  : > "$RG_W/empty-notice"
  L=$RG_W/logs/failed-notice-empty.log
  rg_log "$L" bash "$HERE/failed_notice_test.sh" "$bb" "$RG_W/empty-notice" "$RG_W/le-notice/packages/sysutils/busybox/scripts/functions"
  v=$(rg_fails "$L" 21 "^FAIL ")
  rg_item failed-notice.empty "$(rg_say "$v")" "$(rg_rest "$v")"
  # (3.1) the count of the starts of a version on trial (trial_script_test.sh), and each of its rules changed
  S=projects/Generic/filesystem/usr/lib/libreelec/hades-trial
  rg_le_tree "$RG_W/le-notice" $S
  S=$RG_W/le-notice/$S
  L=$RG_W/logs/trial-script.log
  rg_log "$L" bash "$HERE/trial_script_test.sh" "$bb" "$S"
  v=$(rg_pass "$L" '^hades-trial: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item trial-script "$(rg_say "$v")" "$(rg_rest "$v")"
  while IFS='|' read -r m x; do
    sed -e "$x" "$S" > "$S.mut"
    cmp -s "$S" "$S.mut" && { rg_item trial-script.mut.$m FAILED "its text is no longer there"; continue; }
    L=$RG_W/logs/trial-script-$m.log
    rg_log "$L" bash "$HERE/trial_script_test.sh" "$bb" "$S.mut"
    v=$(rg_fails "$L" - '^FAIL ')
    rg_item trial-script.mut.$m "$(rg_say "$v")" "$(rg_rest "$v")"
  done <<'MUT'
counted-once|s/^    case "${n}" in 1 . 2) n=$((n + 1)) ;; 3) ;; \*) exit 1 ;; esac$/    :/
any-version|s/^    \[ -f ${TRIAL} \] || exit 1$/    :/
no-display|s/^    if ! connected; then$/    if false; then/
twice|s/^  : >${ABSENT}$/  :/
lived|s/then n=new; else n=0; fi ;;$/then n=0; else n=0; fi ;;/
link|s/ \&\& \[ ! -L ${STARTS} \]//
other-system|/hades-bootnext again/d
MUT
}

stage_themeupdate() {
  local bb m x old=${REGRESS_LE_OLD:-v1.0} T=$RG_W/le-theme O=$RG_W/le-old L v
  local U=projects/Generic/filesystem/usr/share/bootloader/update.sh TH=packages/tools/grub/theme/hades
  local G=$MN/today/EFI_BOOT_grub.cfg SY=$MN/today/syslinux.cfg
  bb=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}/initramfs/usr/bin/busybox
  if [ ! -x "$bb" ] || [ ! -f "$G" ] || [ ! -f "$SY" ] ||
     ! git -C "$REGRESS_LE_GIT" rev-parse --verify -q "$old^{commit}" > /dev/null; then
    rg_item theme-update FAILED "no busybox of the initramfs, no menus of today (stage menus) or no ref $old"
    rg_item theme-update.old FAILED "the same"; return 1
  fi
  rg_le_tree "$T" $U $TH
  rg_fresh "$O"
  git -C "$REGRESS_LE_GIT" archive "$old" $U $TH | tar -x -C "$O"
  L=$RG_W/logs/theme-update.log
  rg_log "$L" bash "$HERE/theme_update_test.sh" "$bb" "$T/$U" "$T/$TH" "$O/$TH" "$G" "$SY"
  v=$(rg_pass "$L" '^theme-update: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item theme-update "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/theme-update-old.log
  rg_log "$L" bash "$HERE/theme_update_test.sh" "$bb" "$O/$U" "$T/$TH" "$O/$TH" "$G" "$SY"
  v=$(rg_fails "$L" 13 '^FAIL ')
  rg_item theme-update.old "$(rg_say "$v")" "$(rg_rest "$v") (update.sh of $old)"
  # (2.0, D5) an update.sh that gives the entry that shows the internal disks its read-only class back, at its end
  rg_fresh "$RG_W/le-theme-d5"
  sed 's|^once_update$|once_update\nsed -i "s/ --class hades-internal-write {/ --class hades-internal {/" "$MENU"|' "$T/$U" \
    > "$RG_W/le-theme-d5/update.sh"
  L=$RG_W/logs/theme-update-d5.log
  if grep -q 'class hades-internal {/" "$MENU"$' "$RG_W/le-theme-d5/update.sh"; then
    rg_log "$L" bash "$HERE/theme_update_test.sh" "$bb" "$RG_W/le-theme-d5/update.sh" "$T/$TH" "$O/$TH" "$G" "$SY"
    v=$(rg_fails "$L" 1 '^FAIL ')
    rg_item theme-update.mut.d5 "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -m1 '^FAIL ' "$L" | cut -c6-120)"
  else rg_item theme-update.mut.d5 FAILED "the mutation does not apply to update.sh"; fi
  rg_rm "$RG_W/le-theme-d5"
  # (3.0) the files of before let go of before the names of the new ones are on the drive; and theme.cfg written though
  # something before it could not be
  for m in hold 's| 9<"\$dir/\$f"$||' last 's/^      \[ "\$f" = theme.cfg \] \&\& \[ -n "\$failed" \] \&\& break$//'; do
    case $m in hold | last) x=$m; continue ;; esac
    rg_fresh "$RG_W/le-theme-$x"
    sed "$m" "$T/$U" > "$RG_W/le-theme-$x/update.sh"
    L=$RG_W/logs/theme-update-$x.log
    if cmp -s "$T/$U" "$RG_W/le-theme-$x/update.sh"; then rg_item theme-update.mut.$x FAILED "the mutation does not apply to update.sh"
    else
      rg_log "$L" bash "$HERE/theme_update_test.sh" "$bb" "$RG_W/le-theme-$x/update.sh" "$T/$TH" "$O/$TH" "$G" "$SY"
      v=$(rg_fails "$L" 1 '^FAIL ')
      rg_item theme-update.mut.$x "$(rg_say "$v")" "$(rg_rest "$v"): $(grep -a -m1 '^FAIL ' "$L" | cut -c6-120)"
    fi
    rg_rm "$RG_W/le-theme-$x"
  done
}

stage_installer() {
  local bb old=${REGRESS_LE_OLD:-v1.0} T=$RG_W/le-installer O=$RG_W/le-installer-old L v mr kv
  local I=packages/sysutils/busybox/scripts/init
  bb=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}/initramfs/usr/bin/busybox
  mr=$(ls -d "$REGRESS_LE_BUILD"/install_pkg/linux-*/usr/lib/kernel-overlays/base 2> /dev/null | sort | tail -n 1)
  kv=$(ls "$mr/lib/modules" 2> /dev/null | sort | tail -n 1)
  if [ ! -x "$bb" ] || [ -z "$kv" ] || ! git -C "$REGRESS_LE_GIT" rev-parse --verify -q "$old^{commit}" > /dev/null; then
    rg_item installer-modprobe FAILED "no busybox of the initramfs, no modules in the build folder or no ref $old"
    rg_item installer-modprobe.old FAILED "the same"; return 1
  fi
  rg_le_tree "$T" $I
  rg_fresh "$O"
  git -C "$REGRESS_LE_GIT" archive "$old" $I | tar -x -C "$O"
  L=$RG_W/logs/installer-modprobe.log
  rg_log "$L" bash "$HERE/installer_modprobe_test.sh" "$bb" "$T/$I" "$mr" "$kv"
  v=$(rg_pass "$L" '^passed: [1-9][0-9]*, failed: 0, not run: 0$' '^(FAIL |PASSED, BUT)')
  rg_item installer-modprobe "$(rg_say "$v")" "$(rg_rest "$v") (modules of Linux $kv)"
  L=$RG_W/logs/installer-modprobe-old.log
  rg_log "$L" bash "$HERE/installer_modprobe_test.sh" "$bb" "$O/$I" "$mr" "$kv"
  v=$(rg_fails "$L" 3 '^FAIL ')
  rg_item installer-modprobe.old "$(rg_say "$v")" "$(rg_rest "$v") (the init of $old)"
}

stage_termfont() {
  local T=$RG_W/le-termfont L v
  rg_le_tree "$T" packages/tools/grub/theme/hades || { rg_item term-font FAILED "the tree at $REGRESS_LE_REF"; return 1; }
  L=$RG_W/logs/term-font.log
  rg_log "$L" $RG_PY "$HERE/term_font_test.py" "$T/packages/tools/grub/theme/hades"
  v=$(rg_pass "$L" '^term-font: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item term-font "$(rg_say "$v")" "$(rg_rest "$v")"
}

stage_picture() {
  local B=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder} T=$RG_W/le-picture L v cc sr ply ld S
  cc=$B/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
  sr=$B/toolchain/x86_64-libreelec-linux-gnu/sysroot
  ld=$sr/usr/lib/ld-linux-x86-64.so.2
  ply=$(ls -d "$B"/build/plymouth-lite-* 2> /dev/null | sort | tail -n 1)
  rg_le_tree "$T" packages/sysutils/hades-picture/src distributions/LibreELEC/splash packages/tools/grub/theme/hades \
    config/functions packages/tools/plymouth-lite/package.mk packages/sysutils/hades-picture/package.mk
  rg_fresh "$RG_W/splash-inputs"
  L=$RG_W/logs/splash-inputs.log
  rg_log "$L" bash "$HERE/splash_inputs_test.sh" "$T" "$RG_W/splash-inputs"
  v=$(rg_pass "$L" '^SPLASH INPUTS PASSED$' '^FAIL: ')
  rg_item splash-inputs "$(rg_say "$v")" "$(rg_rest "$v")"
  S=$T/packages/sysutils/hades-picture/src
  if [ ! -x "$cc" ] || [ ! -x "$ld" ] || ! grep -q ply_image_fit "$ply/ply-image.c" 2> /dev/null || [ ! -f "$S/picture.c" ]; then
    rg_item picture FAILED "no toolchain, no plymouth-lite with plymouth-lite-9000 in $B, or no hades-picture at $REGRESS_LE_REF"
    rg_item picture.mutant FAILED "the same"; return 1
  fi
  # (the mutant: the picture one pixel to the right of where ply-image puts it)
  sed 's#\*left = (sw - \*nw) / 2;#*left = (sw - *nw) / 2 + 1;#' "$S/picture.c" > "$RG_W/picture-mutant.c"
  cmp -s "$S/picture.c" "$RG_W/picture-mutant.c" && { rg_item picture.mutant FAILED "the mutant is not made"; return 1; }
  for x in picture:"$S/picture.c" mutant:"$RG_W/picture-mutant.c"; do
    "$cc" -O2 -std=gnu11 -I"$S" -I"$ply" "-DPLY_IMAGE_C=\"$ply/ply-image.c\"" -o "$RG_W/test-${x%%:*}" \
      "$S/picture-test.c" "${x#*:}" "$ply/ply-frame-buffer.c" -lpng16 -lz -lm > "$RG_W/logs/build-${x%%:*}.log" 2>&1 ||
      { rg_item picture FAILED "the test did not build: $(rg_last "$RG_W/logs/build-${x%%:*}.log")"; return 1; }
  done
  rg_fresh "$RG_W/tmp-picture"
  L=$RG_W/logs/picture.log
  rg_log "$L" "$ld" --library-path "$sr/usr/lib" "$RG_W/test-picture" "$T/distributions/LibreELEC" \
    "$T/packages/tools/grub/theme/hades" "$RG_W/tmp-picture"
  v=$(rg_pass "$L" '^picture: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item picture "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_fresh "$RG_W/tmp-picture"
  L=$RG_W/logs/picture-mutant.log
  rg_log "$L" "$ld" --library-path "$sr/usr/lib" "$RG_W/test-mutant" "$T/distributions/LibreELEC" \
    "$T/packages/tools/grub/theme/hades" "$RG_W/tmp-picture"
  v=$(rg_fails "$L" - '^FAIL ')
  rg_item picture.mutant "$(rg_say "$v")" "$(rg_rest "$v") (the picture one pixel off)"
}

# (3.0) what draws the screens before the interface, made of the tree at REGRESS_LE_REF for this computer (screens_build.sh),
# into $RG_W/screens: made once for the stages that need it, again when what it is made of changes. The reason that it
# cannot be made on stdout, and status 1
SCREENS_OF="packages/sysutils/hades-picture packages/mediacenter/LibreELEC-settings packages/mediacenter/kodi/brand/src packages/mediacenter/kodi/fonts tools/regress/boot/screens_build.sh"
screens_made() {
  local key T=$RG_W/le-screens-made O=$RG_W/screens p
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"
  key=$REGRESS_LE_BUILD$(for p in $SCREENS_OF; do git -C "$REGRESS_LE_GIT" rev-parse "$REGRESS_LE_REF:$p" 2>&1; done; sha256sum < "$HERE/screens_build.sh")
  [ "$(cat "$O/made" 2> /dev/null)" = "$key" ] && [ -x "$O/screens-test" ] && return 0
  rg_le_tree "$T" ${SCREENS_OF% *}
  rg_fresh "$O"; rg_fresh "$T.settings"
  addon_of_recipe "$T.settings" screens-made > "$O/why" || { sed 's/^REGRESS-ITEM [^|]*| *//' "$O/why"; return 1; }
  rg_log "$RG_W/logs/screens-build.log" bash "$HERE/screens_build.sh" "$T" "$T.settings" "$REGRESS_LE_BUILD" "$O" ||
    { echo "what draws the screens did not build: $(rg_last "$RG_W/logs/screens-build.log")"; return 1; }
  echo "$key" > "$O/made"
  rg_rm "$T" "$T.settings" "$T.settings.le"
}

stage_screens() {
  local L v why T=$RG_W/le-screens
  why=$(screens_made) || { rg_item screens FAILED "${why:-the build folder}"; return 1; }
  python3 -I -c 'import PIL' 2> /dev/null || { rg_item screens NOT-RUN "no Pillow in the Python of the host"; return 0; }
  rg_le_tree "$T" packages/sysutils packages/mediacenter projects/Generic/filesystem packages/tools/grub/theme packages/tools/installer docs
  L=$RG_W/logs/screens.log
  rg_log "$L" python3 -I -B "$HERE/screens_test.py" "$T" "$RG_W/screens/kit" "$RG_W/screens-work" "$RG_W/screens/screens-test"
  v=$(rg_pass "$L" '^screens: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item screens "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$RG_W/screens-work" "$T"
}

# (3.0) the screens of the installer of the image, all of them, as a person goes through them (installer_screens_test.py)
stage_installerscreens() {
  local bb L v why T=$RG_W/le-installerscreens
  bb=$(busybox_of_image)
  [ -n "$bb" ] || { rg_item installer-screens FAILED "no busybox of the image"; return 1; }
  why=$(screens_made) || { rg_item installer-screens FAILED "${why:-the build folder}"; return 1; }
  rg_le_tree "$T" packages/tools/installer projects/Generic/filesystem tools/hades-installer-linux
  L=$RG_W/logs/installer-screens.log
  rg_log "$L" python3 -I -B "$HERE/installer_screens_test.py" "$T" "$RG_W/screens/kit" "$RG_W/screens/screens-test" "$bb" "$RG_W/installer-screens"
  v=$(rg_pass "$L" '^installer screens: [1-9][0-9]* checks passed, 0 failed$' '^FAIL [^m]')
  rg_item installer-screens "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$RG_W/installer-screens" "$T"
}

# (3.0) the mutations of hades-picture.c: a name, its text (once in the file) and what is put in its place
PICTURE_ASK_MUTANTS="noask@	asks = 1;@	asks = 0;
directfb@r = flock(fb, LOCK_EX);@r = 0;
forever@if (!left || ask_at > ask_until) {@if (!left) {
often@ask_step > took * 10 ? ask_step : took * 10@ask_step
released@!(p[0].revents & POLLIN) && held_count() && !released &&@!(p[0].revents & POLLIN) && held_count() &&
narrow@int w = o->unsure ? o->h * 16 / 9 : o->w;@int w = o->w;
edid@\"EDID\", NULL, &edid) && !edid;@\"EDID\", NULL, &edid);
analogue@if (c->connector_type != DRM_MODE_CONNECTOR_HDMIA &&@if (0 && c->connector_type != DRM_MODE_CONNECTOR_HDMIA &&
shape@w * 3 == h * 4 && w <= 1024 &&@w && h &&
console@!held_count() && !unsures@!held_count()
again@if (failed && unsures) {@if (0 && unsures) {
back@if (c->out[i].mode_was &&@if (0 &&
other@which < 2 && r;@which < 1 && r;
interlaced@t->flags & (DRM_MODE_FLAG_INTERLACE | DRM_MODE_FLAG_DBLSCAN) ||@
preferred@if (!which && t->type & DRM_MODE_TYPE_PREFERRED)@if (!which)
carry@x->out[k].unsure |= held->out[j].unsure;@(void)0;
modewas@x->out[j].mode_was = c->out[k].mode_was;@(void)0;"

stage_pictureask() {
  local L v why m a b x cc sr hb S T=$RG_W/le-pictureask O=$RG_W/pictureask B=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}
  why=$(screens_made) || { rg_item picture-ask FAILED "${why:-the build folder}"; return 1; }
  cc=$B/toolchain/bin/x86_64-libreelec-linux-gnu-gcc
  sr=$B/toolchain/x86_64-libreelec-linux-gnu/sysroot
  hb=$(ls -d "$B"/build/harfbuzz-[0-9]* | sort | tail -n 1)/src
  rg_le_tree "$T" packages/sysutils/hades-picture/src
  S=$T/packages/sysutils/hades-picture/src
  rg_fresh "$O"
  set -- -O2 -std=gnu11 -ffunction-sections -I"$S" -I"$hb" -I"$sr/usr/include/fribidi" -I"$sr/usr/include/libdrm"
  for x in type paint screens menu; do
    "$cc" "$@" -c -o "$O/$x.o" "$S/$x.c" > "$RG_W/logs/picture-ask-build.log" 2>&1 ||
      { rg_item picture-ask FAILED "$x.c did not build: $(rg_last "$RG_W/logs/picture-ask-build.log")"; return 1; }
  done
  cp "$S/hades-picture.c" "$O/tree.c"
  # (the name of a log: the tree, then each mutation)
  while IFS=@ read -r m a b; do
    if [ "$m" != tree ] && ! python3 -I -c 'import sys
s = open(sys.argv[1]).read()
sys.exit(s.count(sys.argv[3]) != 1 or not open(sys.argv[2], "w").write(s.replace(sys.argv[3], sys.argv[4])))' \
      "$O/tree.c" "$O/$m.c" "$a" "$b"; then
      rg_item picture-ask.mut.$m FAILED "the mutant is not made (its text is not once in hades-picture.c)"; continue
    fi
    L=$RG_W/logs/picture-ask-$m.log
    if ! "$cc" "$@" -static -Wl,--gc-sections "-DPROGRAM=\"$O/$m.c\"" -o "$O/$m" "$HERE/picture_ask_test.c" "$O"/{type,paint,screens,menu}.o \
      "$RG_W/screens/hb.o" "$sr/usr/lib/libfribidi.a" -lpng16 -lz -lm > "$L" 2>&1; then
      rg_item picture-ask$([ $m = tree ] || echo .mut.$m) FAILED "the test did not build: $(rg_last "$L")"; continue
    fi
    rg_log "$L" timeout 120 "$O/$m"
    if [ $m = tree ]; then
      v=$(rg_pass "$L" '^picture-ask: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
      rg_item picture-ask "$(rg_say "$v")" "$(rg_rest "$v")"
    else
      v=$(rg_fails "$L" - '^FAIL ')
      rg_item picture-ask.mut.$m "$(rg_say "$v")" "$(rg_rest "$v")"
    fi
  done <<< "tree@@
$PICTURE_ASK_MUTANTS"
  rg_rm "$T" "$O"
}

stage_scripts() {
  local bb L v T=$RG_W/le-scripts E=$RG_W/empty-scripts
  local BP=packages/sysutils/hades-picture/scripts/boot-picture K=packages/mediacenter/kodi/scripts
  bb=$(busybox_of_image)
  local F=packages/sysutils/busybox/scripts/functions D=packages/sysutils/hades-diag/scripts/switch.sh
  rg_le_tree "$T" $BP $K/kodi-display-notice $K/kodi-failed-notice $F $D
  if [ -z "$bb" ] || [ ! -f "$T/$BP" ]; then
    rg_item picture-scripts FAILED "no busybox of the image, or no boot-picture at $REGRESS_LE_REF"
    rg_item picture-scripts.empty FAILED "the same"; return 1
  fi
  L=$RG_W/logs/picture-scripts.log
  rg_log "$L" bash "$HERE/picture_scripts_test.sh" "$bb" "$T/$BP" "$T/$K/kodi-display-notice" "$T/$K/kodi-failed-notice" \
    "$T/$F" "$T/$D"
  v=$(rg_pass "$L" '^picture-scripts: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item picture-scripts "$(rg_say "$v")" "$(rg_rest "$v")"
  # a program that the image does not have (it was "timeout", with a stand-in in this test: only a whole start saw it)
  sed 's/"$(sh ${DIAG} on by-itself/"$(timeout 60 sh ${DIAG} on by-itself/' "$T/$K/kodi-failed-notice" > "$T/absent"
  L=$RG_W/logs/picture-scripts-absent.log
  rg_log "$L" bash "$HERE/picture_scripts_test.sh" "$bb" "$T/$BP" "$T/$K/kodi-display-notice" "$T/absent" "$T/$F" "$T/$D"
  v=$(rg_fails "$L" 4 '^FAIL ')
  rg_item picture-scripts.mut.absent "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_fresh "$E"
  : > "$E/bp"; : > "$E/dn"; : > "$E/fn"
  L=$RG_W/logs/picture-scripts-empty.log
  rg_log "$L" bash "$HERE/picture_scripts_test.sh" "$bb" "$E/bp" "$E/dn" "$E/fn" "$T/$F" "$T/$D"
  v=$(rg_fails "$L" 43 '^FAIL ')
  rg_item picture-scripts.empty "$(rg_say "$v")" "$(rg_rest "$v")"
}

stage_netwait() {
  local bb L v m T=$RG_W/le-netwait
  local NW=packages/sysutils/wait-time-sync/scripts/network-wait CM=packages/sysutils/busybox/scripts/clock-measure
  bb=$(busybox_of_image)
  rg_le_tree "$T" $NW $CM
  if [ -z "$bb" ] || [ ! -f "$T/$NW" ] || [ ! -f "$T/$CM" ]; then
    rg_item network-wait FAILED "no busybox of the image, or no network-wait or clock-measure at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/network-wait.log
  rg_log "$L" bash "$HERE/network_wait_test.sh" "$bb" "$T/$NW" "$T/$CM"
  v=$(rg_pass "$L" '^network-wait: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item network-wait "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M7; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item network-wait.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item network-wait.mut.$m FAILED "$(grep -a -m1 "MUTATION $m" "$L" || echo 'no line of it')"; fi
  done
}

stage_notreturned() {
  local bb L v T=$RG_W/le-notreturned S=packages/sysutils/hades-diag/scripts
  bb=$(busybox_of_image)
  rg_le_tree "$T" $S/not-returned.awk $S/collect.sh
  if [ -z "$bb" ] || [ ! -f "$T/$S/not-returned.awk" ] || [ ! -f "$T/$S/collect.sh" ]; then
    rg_item not-returned FAILED "no busybox of the image, or no not-returned.awk or collect.sh at $REGRESS_LE_REF"
    rg_item not-returned.returns FAILED "the same"; rg_item not-returned.fixups FAILED "the same"; return 1
  fi
  L=$RG_W/logs/not-returned.log
  rg_log "$L" bash "$HERE/not_returned_test.sh" "$bb" "$T/$S/not-returned.awk" "$T/$S/collect.sh"
  v=$(rg_pass "$L" '^not-returned: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item not-returned "$(rg_say "$v")" "$(rg_rest "$v")"
  # (the mutants: the returns not counted; the PCI fixups of initcall_debug counted as starts of drivers)
  sed 's/^\t\tpend\[k\]--$/\t\tpend[k] += 0/' "$T/$S/not-returned.awk" > "$RG_W/nr-returns.awk"
  sed 's/index(\$0, "kernel: " s)/index($0, s)/' "$T/$S/not-returned.awk" > "$RG_W/nr-fixups.awk"
  for x in returns:5 fixups:9; do
    if cmp -s "$T/$S/not-returned.awk" "$RG_W/nr-${x%%:*}.awk"; then
      rg_item "not-returned.${x%%:*}" FAILED "the mutant is not made"; continue
    fi
    L=$RG_W/logs/not-returned-${x%%:*}.log
    rg_log "$L" bash "$HERE/not_returned_test.sh" "$bb" "$RG_W/nr-${x%%:*}.awk" "$T/$S/collect.sh"
    v=$(rg_fails "$L" "${x#*:}" '^FAIL ')
    rg_item "not-returned.${x%%:*}" "$(rg_say "$v")" "$(rg_rest "$v")"
  done
}

stage_afternvidia() {
  local bb L v m T=$RG_W/le-afternvidia AN=packages/graphics/nvidia/scripts/after-nvidia
  bb=$(busybox_of_image)
  rg_le_tree "$T" $AN
  if [ -z "$bb" ] || [ ! -f "$T/$AN" ]; then
    rg_item after-nvidia FAILED "no busybox of the image, or no after-nvidia at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/after-nvidia.log
  rg_log "$L" bash "$HERE/after_nvidia_test.sh" "$bb" "$T/$AN"
  v=$(rg_pass "$L" '^AFTER-NVIDIA PASSED$' '^  FAIL ')
  rg_item after-nvidia "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M7; do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item after-nvidia.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item after-nvidia.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

stage_nvidiasleep() {
  local bb L v m T=$RG_W/le-nvidiasleep SL=packages/graphics/nvidia/scripts/sleep LK=packages/graphics/nvidia/scripts/stack-links
  bb=$(busybox_of_image)
  rg_le_tree "$T" $SL $LK
  if [ -z "$bb" ] || [ ! -f "$T/$SL" ] || [ ! -f "$T/$LK" ]; then
    rg_item nvidia-sleep FAILED "no busybox of the image, or no sleep hook or stack-links at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/nvidia-sleep.log
  rg_log "$L" bash "$HERE/nvidia_sleep_test.sh" "$bb" "$T/$SL" "$T/$LK"
  v=$(rg_pass "$L" '^NVIDIA-SLEEP PASSED$' '^  FAIL ')
  rg_item nvidia-sleep "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6; do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item nvidia-sleep.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item nvidia-sleep.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

stage_sleepreport() {
  local bb L v m T=$RG_W/le-sleepreport SC=packages/sysutils/hades-diag/scripts/sleep.sh
  bb=$(busybox_of_image)
  rg_le_tree "$T" $SC
  if [ -z "$bb" ] || [ ! -f "$T/$SC" ]; then
    rg_item sleep-report FAILED "no busybox of the image, or no sleep.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/sleep-report.log
  rg_log "$L" bash "$HERE/sleep_report_test.sh" "$bb" "$T/$SC"
  v=$(rg_pass "$L" '^SLEEP-REPORT PASSED$' '^  FAIL ')
  rg_item sleep-report "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M7 M8 M9 M10 M11 M12; do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item sleep-report.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item sleep-report.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

stage_outputstart() {
  local bb L v m T=$RG_W/le-outputstart D=packages/sysutils/hades-diag F=packages/sysutils/busybox/scripts/functions
  bb=$(busybox_of_image)
  rg_le_tree "$T" $D $F
  if [ -z "$bb" ] || [ ! -f "$T/$D/scripts/output-check.sh" ]; then
    rg_item output-check-start FAILED "no busybox of the image, or no output-check.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/output-check-start.log
  rg_log "$L" bash "$HERE/output_check_start_test.sh" "$bb" "$T/$D/scripts/output-check.sh" "$T/$F" \
    "$T/$D/system.d/hades-output-check.service"
  v=$(rg_pass "$L" '^output-check-start: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item output-check-start "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M{1..23}; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item output-check-start.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item output-check-start.mut.$m FAILED "$(grep -a -m1 "MUTATION $m" "$L" || echo 'no line of it')"; fi
  done
}

stage_wake() {
  local bb L m v T=$RG_W/le-wake W=packages/sysutils/hades-wake SC=packages/sysutils/hades-diag/scripts/sleep.sh
  bb=$(busybox_of_image)
  rg_le_tree "$T" $W $SC
  if [ -z "$bb" ] || [ ! -f "$T/$W/scripts/wake.sh" ]; then
    rg_item wake FAILED "no busybox of the image, or no wake.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/wake.log
  rg_log "$L" bash "$HERE/wake_test.sh" "$bb" "$T/$W/scripts/wake.sh" "$T/$SC" "$T/$W/udev.d/70-hades-wake.rules" \
    "$T/$W/sleep.d/hades-wake"
  v=$(rg_pass "$L" '^WAKE PASSED$' '^  FAIL ')
  rg_item wake "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(seq -f 'M%g' 1 33); do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item wake.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item wake.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
  # (3.1) whether the PC comes back from its sleeps
  L=$RG_W/logs/sleep-return.log
  rg_log "$L" bash "$HERE/sleep_return_test.sh" "$bb" "$T/$W/scripts/sleep-return.sh"
  v=$(rg_pass "$L" '^SLEEP RETURN PASSED: [0-9]* checks$' '^  FAIL ')
  rg_item sleep-return "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(seq -f 'M%g' 1 33); do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item sleep-return.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item sleep-return.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

# the filter of the diagnostics for a log in a file, in parts at once (redact.sh file)
stage_logfilter() {
  local bb L m v T=$RG_W/le-logfilter SD=packages/sysutils/hades-diag/scripts
  bb=$(busybox_of_image)
  rg_le_tree "$T" $SD
  if [ -z "$bb" ] || [ ! -f "$T/$SD/redact.sh" ]; then
    rg_item logfilter FAILED "no busybox of the image, or no redact.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/logfilter.log
  rg_log "$L" bash "$HERE/log_filter_test.sh" "$bb" "$T/$SD"
  v=$(rg_pass "$L" '^LOGFILTER PASSED$' '^  FAIL ')
  rg_item logfilter "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5; do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item logfilter.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item logfilter.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

# what the report says of the sound: each codec, node by node, and each open stream
stage_codecs() {
  local bb L m v T=$RG_W/le-codecs S=packages/sysutils/hades-diag/scripts
  bb=$(busybox_of_image)
  rg_le_tree "$T" $S/codec-state.awk $S/collect.sh
  if [ -z "$bb" ] || [ ! -f "$T/$S/codec-state.awk" ] || [ ! -f "$T/$S/collect.sh" ]; then
    rg_item codecs FAILED "no busybox of the image, or no codec-state.awk or collect.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/codecs.log
  rg_log "$L" bash "$HERE/codec_state_test.sh" "$bb" "$T/$S/codec-state.awk" "$T/$S/collect.sh"
  v=$(rg_pass "$L" '^CODECS PASSED$' '^  FAIL ')
  rg_item codecs "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6; do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item codecs.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item codecs.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

# what sshd is told while root has the default password, and the line of the report on the network access
stage_netaccess() {
  local bb L m v T=$RG_W/le-netaccess SP=packages/network/openssh/scripts/sshd-default-password NA=packages/sysutils/hades-diag/scripts/net-access.sh
  bb=$(busybox_of_image)
  rg_le_tree "$T" $SP $NA
  if [ -z "$bb" ] || [ ! -f "$T/$SP" ] || [ ! -f "$T/$NA" ]; then
    rg_item netaccess FAILED "no busybox of the image, or no sshd-default-password or net-access.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/netaccess.log
  rg_log "$L" bash "$HERE/sshd_password_test.sh" "$bb" "$T/$SP" "$T/$NA"
  v=$(rg_pass "$L" '^SSHD PASSED$' '^  FAIL ')
  rg_item netaccess "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M7; do
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item netaccess.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item netaccess.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

# the add-on of the recipe with every patch at -F0 into $1, or a FAILED item for $2 and status 1
addon_of_recipe() {
  local P=packages/mediacenter/LibreELEC-settings ver sha tb p
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz")
  rg_le_tree $1.le $P/patches
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$sha" ]; then
    rg_item $2 FAILED "no LibreELEC-settings-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1
  fi
  tar -xzf "$tb" --strip-components=1 -C $1
  for p in $(ls $1.le/$P/patches/*.patch | sort); do
    patch -d $1 -p1 -F0 -s --no-backup-if-mismatch < "$p" ||
      { rg_item $2 FAILED "patch $(basename $p) does not apply with -F0"; return 1; }
  done
}
# a copy of the add-on $1 with the patches from number $2 on reversed (the last first) into $3; a number is 9979, or
# 9999-22 among those that go on after it
addon_without() {
  local P=packages/mediacenter/LibreELEC-settings p n
  rg_fresh $3; cp -a $1/. $3/
  for p in $(ls $1.le/$P/patches/LibreELEC-settings-[0-9]*-*.patch | sort -r); do
    n=$(basename "$p" | sed -E 's/^LibreELEC-settings-([0-9]+(-[0-9]{2})?)-.*/\1/')
    [[ ! $n < $2 ]] || continue
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $3 < "$p" || return 1
  done
}

# The add-on enables ConnMan on every page. Only Network and Connections
# should consume their signals, including the network step of the wizard.
check_connman_pages() {
  local S=$1 L v check n f e
  L=$RG_W/logs/connman-pages.log
  rg_log "$L" timeout 30 python3 -IB "$HERE/connman_pages_test.py" "$S/src"
  v=$(rg_pass "$L" '^Ran 38 tests in ' '^(FAIL|ERROR)|skipped=|unexpected success|expected failure')
  if [ "$(grep -c '^== exit ' "$L")" != 1 ] || [ "$(rg_last "$L")" != OK ] ||
     [ "$(grep -c '^test_.* (.*) \.\.\. ok$' "$L")" != 38 ] || [ "$(grep -c '^Ran ' "$L")" != 1 ]; then
    v="FAILED incomplete ConnMan page checks"
  fi
  for check in close_and_shutdown fast_unchanged_list focus_after_switch hidden_change keep_focus keep_selection \
               late_reply leave_and_return network_labels_after_switch network_reply_after_switch network_setting \
               other_pages overlapping_replies reentrant_row_insertion refresh_after_error \
               refresh_recovers_after_control_error translation_after_switch updates_position visible_list \
               network_control_overlap network_signal_during_query service_and_property_selection \
               service_query_updates system_during_network_insert window_replaced wizard \
               ipv4_address_and_method ipv4_method_only ipv4_page_change ipv4_during_insert ipv4_interleaved_changes \
               state_in_words state_shown row_keeps_focus windows_say_what_they_ask \
               adapter_connected_and_removed adapter_during_query adapter_other_pages; do
    if ! grep -q "^test_$check (.*) \.\.\. ok$" "$L"; then
      v="FAILED missing ConnMan check $check"
    fi
  done
  rg_item connman-pages "$(rg_say "$v")" "$(rg_rest "$v")"
  # a row that keeps what it said when its state changes, one that says ConnMan's word, a window that shows it, a menu that
  # takes the focus from the line that was open, and a pad for a number that does not say which
  local m
  for m in "kept|state_in_words|lib/modules/connman.py|s/^        if name in self.SAID:$/        if False:/" \
           "raw|state_in_words|lib/modules/connman.py|s/'ready': 15207, //" \
           "window|state_shown|skins/Default/1080i/service-LibreELEC-Settings-wizard.xml|s/Property(StateSaid)/Property(State)/" \
           "jump|row_keeps_focus|lib/oeWindows.py|s/ and self.getControl(focusId).getSelectedPosition() != self.lastMenu:/:/" \
           "nameless|windows_say_what_they_ask|lib/oeWindows.py|s/numeric(0, title, strValue)/numeric(0, 'LibreELEC.tv', strValue)/"; do
    IFS='|' read -r n check f e <<< "$m"
    rg_fresh "$S/mutant"; cp -a "$S/src/." "$S/mutant/"; sed -i "$e" "$S/mutant/resources/$f"
    L=$RG_W/logs/connman-pages.$n.log
    rg_log "$L" timeout 30 python3 -IB "$HERE/connman_pages_test.py" "$S/mutant"
    if cmp -s "$S/src/resources/$f" "$S/mutant/resources/$f"; then
      rg_item connman-pages.$n FAILED "the error does not apply"
    elif [ "$(rg_last "$L")" = 'FAILED (failures=1)' ] && grep -q "^FAIL: test_$check " "$L"; then
      rg_item connman-pages.$n PASSED "caught by $check"
    else
      rg_item connman-pages.$n FAILED "unexpected result: $(rg_last "$L")"
    fi
  done
  if addon_without "$S/src" 9905 "$S/without"; then
    L=$RG_W/logs/connman-pages.without-9905.log
    rg_log "$L" timeout 30 python3 -IB "$HERE/connman_pages_test.py" "$S/without" \
      ConnectionPages.test_other_pages ConnectionPages.test_updates_position \
      ConnectionPages.test_keep_focus ConnectionPages.test_window_replaced
    if [ "$(rg_exit "$L")" = 1 ] && [ "$(grep -c '^== exit ' "$L")" = 1 ] &&
       [ "$(rg_last "$L")" = 'FAILED (failures=4)' ] && [ "$(rg_san "$L")" = 0 ] &&
       [ "$(grep -c '^Ran ' "$L")" = 1 ] && grep -q '^Ran 4 tests in ' "$L" &&
       [ "$(grep -c '^FAIL: ' "$L")" = 4 ] && ! grep -qE '^ERROR:|skipped=' "$L" &&
       grep -q '^FAIL: test_other_pages ' "$L" && grep -q '^FAIL: test_updates_position ' "$L" &&
       grep -q '^FAIL: test_keep_focus ' "$L" && grep -q '^FAIL: test_window_replaced ' "$L" &&
       grep -q '^AssertionError: .*queried services from another page$' "$L" &&
       grep -q '^AssertionError: .*a technology change reloaded Updates$' "$L" &&
       grep -q '^AssertionError: .*stole focus from System$' "$L" &&
       grep -q '^AssertionError: .*reset the replacement window$' "$L"; then
      rg_item connman-pages.without-9905 PASSED "refreshes hidden controls, Updates and a replacement window"
    else
      rg_item connman-pages.without-9905 FAILED "unexpected result: $(rg_last "$L")"
    fi
  else
    rg_item connman-pages.without-9905 FAILED "the patch does not reverse"
  fi
  if addon_without "$S/src" 9906 "$S/without"; then
    L=$RG_W/logs/connman-pages.without-9906.log
    rg_log "$L" timeout 30 python3 -IB "$HERE/connman_pages_test.py" "$S/without" \
      ConnectionPages.test_ipv4_address_and_method ConnectionPages.test_ipv4_method_only \
      ConnectionPages.test_ipv4_interleaved_changes
    if [ "$(rg_exit "$L")" = 1 ] && [ "$(grep -c '^== exit ' "$L")" = 1 ] &&
       [ "$(rg_last "$L")" = 'FAILED (failures=4)' ] && [ "$(rg_san "$L")" = 0 ] &&
       [ "$(grep -c '^Ran ' "$L")" = 1 ] && grep -q '^Ran 3 tests in ' "$L" &&
       [ "$(grep -c '^FAIL: ' "$L")" = 4 ] && ! grep -qE '^ERROR:|skipped=' "$L" &&
       grep -q '^FAIL: test_ipv4_address_and_method ' "$L" && grep -q '^FAIL: test_ipv4_method_only ' "$L" &&
       grep -q "^FAIL: test_ipv4_interleaved_changes .* (during='query')$" "$L" &&
       grep -q "^FAIL: test_ipv4_interleaved_changes .* (during='insertion')$" "$L" &&
       [ "$(grep -Fxc "AssertionError: '' != 'dhcp'" "$L")" = 2 ] &&
       grep -Fxq "AssertionError: '' != 'manual'" "$L" &&
       grep -Fxq "AssertionError: 'dhcp' != '192.0.2.1'" "$L"; then
      rg_item connman-pages.without-9906 PASSED "loses the IPv4 method or writes it over the address"
    else
      rg_item connman-pages.without-9906 FAILED "unexpected result: $(rg_last "$L")"
    fi
  else
    rg_item connman-pages.without-9906 FAILED "the patch does not reverse"
  fi
  if addon_without "$S/src" 9908 "$S/without"; then
    if grep -rqE 'TechnologyAdded|TechnologyRemoved|on_technologies_changed' "$S/without/resources/lib"; then
      rg_item connman-pages.without-9908 FAILED "the page still hears of adapters"
    else
      rg_item connman-pages.without-9908 PASSED "the page does not hear of an adapter connected or removed"
    fi
  else
    rg_item connman-pages.without-9908 FAILED "the patch does not reverse"
  fi
}

# Services of the LibreELEC settings add-on (9095, 9096, 9545, 9880, 9882, 9891): the add-on of the recipe, the
# same without 9891, without 9882, without 9880, without 9545, without 9096 and without 9095, and mutations of the
# patched add-on
stage_servicessettings() {
  local S=$RG_W/servicessettings L n v m
  rg_fresh $S/src
  addon_of_recipe $S/src services-settings || return 1
  check_connman_pages "$S"
  # A device query, translation or control update may outlive the window.
  # Check all refresh cases on the recipe and exercise failures without
  # the fixes even if an older bug masks one of the individual calls.
  L=$RG_W/logs/bluetooth-refresh.log
  rg_log "$L" timeout 30 python3 -IB "$HERE/bluetooth_refresh_test.py" "$S/src/resources/lib/modules/bluetooth.py"
  v=$(rg_pass "$L" '^Ran 15 tests in ' '^(FAIL|ERROR)|skipped=|unexpected success|expected failure')
  local check
  if [ "$(grep -c '^== exit ' "$L")" != 1 ] || [ "$(rg_last "$L")" != OK ] ||
     [ "$(grep -c '^test_.* (.*) \.\.\. ok$' "$L")" != 15 ] || [ "$(grep -c '^Ran ' "$L")" != 1 ]; then
    v="FAILED incomplete Bluetooth refresh checks"
  fi
  for check in results keep_last_good_result_and_recover replace_device_keep_selection \
               nonempty_reply_after_reopen already_stopping late_reply late_translation \
               window_changes_during_update connection_labels_per_refresh batch_selection \
               unchanged_list_and_removed_selection close_during_row_update \
               overlapping_replies notification_during_insert control_error_does_not_block_a_newer_result; do
    if ! grep -q "^test_$check (.*) \.\.\. ok$" "$L"; then
      v="FAILED missing Bluetooth refresh check $check"
    fi
  done
  rg_item bluetooth-refresh "$(rg_say "$v")" "$(rg_rest "$v")"
  if addon_without "$S/src" 9898 "$S/without"; then
    L=$RG_W/logs/bluetooth-refresh.without-9898.log
    rg_log "$L" timeout 30 python3 -IB "$HERE/bluetooth_refresh_test.py" "$S/without/resources/lib/modules/bluetooth.py"
    if [ "$(rg_exit "$L")" = 1 ] && [ "$(grep -c '^== exit ' "$L")" = 1 ] &&
       [ "$(grep -c '^Ran ' "$L")" = 1 ] && grep -q '^Ran 15 tests in ' "$L" &&
       grep -q '^FAIL: test_late_reply ' "$L" &&
       grep -q '^FAIL: test_keep_last_good_result_and_recover ' "$L" &&
       grep -q '^FAIL: test_nonempty_reply_after_reopen ' "$L" &&
       grep -q '^FAIL: test_late_translation ' "$L" &&
       grep -q '^FAIL: test_window_changes_during_update ' "$L" &&
       grep -q '^FAIL: test_batch_selection ' "$L" &&
       grep -q '^FAIL: test_close_during_row_update ' "$L" &&
       grep -q '^FAIL: test_overlapping_replies ' "$L" &&
       grep -q '^FAIL: test_notification_during_insert ' "$L" &&
       grep -q '^FAIL: test_control_error_does_not_block_a_newer_result ' "$L" &&
       [ "$(rg_san "$L")" = 0 ] && grep -q '^FAILED (failures=[1-9][0-9]*)$' "$L" && ! grep -Eq '^ERROR:|skipped=|unexpected success|expected failure' "$L"; then
      rg_item bluetooth-refresh.without-9898 PASSED "the previous code updates stale controls and rescans rows"
    else
      rg_item bluetooth-refresh.without-9898 FAILED "unexpected result: $(rg_last "$L")"
    fi
  else
    rg_item bluetooth-refresh.without-9898 FAILED "the patch does not reverse"
  fi
  # Both Bluetooth workers can receive a stop request before entering run.
  L=$RG_W/logs/bluetooth-workers.log
  rg_log "$L" timeout 30 python3 -IB "$HERE/bluetooth_workers_test.py" "$S/src/resources/lib/modules/bluetooth.py"
  v=$(rg_pass "$L" '^Ran 18 tests in ' '^(FAIL|ERROR)|skipped=|unexpected success|expected failure')
  if [ "$(grep -c '^== exit ' "$L")" != 1 ] || [ "$(rg_last "$L")" != OK ] || [ "$(grep -c '^test_.* (.*) \.\.\. ok$' "$L")" != 18 ] ||
     [ "$(grep '^test_.* (.*) \.\.\. ok$' "$L" | cut -d' ' -f1 | sort -u | wc -l)" != 18 ]; then
    v="FAILED incomplete Bluetooth worker checks"
  fi
  rg_item bluetooth-workers "$(rg_say "$v")" "$(rg_rest "$v")"
  if addon_without "$S/src" 9899 "$S/without"; then
    L=$RG_W/logs/bluetooth-workers.without-9899.log
    rg_log "$L" timeout 30 python3 -IB "$HERE/bluetooth_workers_test.py" "$S/without/resources/lib/modules/bluetooth.py" \
      Workers.test_scan_stopped_before_run Workers.test_countdown_stopped_before_run \
      Workers.test_timer_expires Workers.test_closed_window_does_not_start_discovery
    if [ "$(grep -c '^== exit ' "$L")" = 1 ] && [ "$(rg_exit "$L")" = 1 ] && [ "$(rg_last "$L")" = 'FAILED (failures=4)' ] &&
       [ "$(rg_san "$L")" = 0 ] && ! grep -qE '^ERROR:|skipped=' "$L" &&
       grep -q '^Ran 4 tests in ' "$L" && [ "$(grep -c '^FAIL: ' "$L")" = 4 ] &&
       grep -q '^FAIL: test_scan_stopped_before_run ' "$L" &&
       grep -q '^FAIL: test_countdown_stopped_before_run ' "$L" &&
       grep -q '^FAIL: test_timer_expires ' "$L" &&
       grep -q '^FAIL: test_closed_window_does_not_start_discovery ' "$L" &&
       grep -q '^AssertionError: .*read the menu after cancellation$' "$L" &&
       grep -q '^AssertionError: .*updated the countdown after cancellation$' "$L" &&
       grep -q '^AssertionError: .*cannot join current thread' "$L" &&
       grep -q '^AssertionError: .*started discovery after closing settings$' "$L"; then
      rg_item bluetooth-workers.without-9899 PASSED "both workers ignored cancellation and the timer joined itself"
    else
      rg_item bluetooth-workers.without-9899 FAILED "unexpected result: $(rg_last "$L")"
    fi
  else
    rg_item bluetooth-workers.without-9899 FAILED "the patch does not reverse"
  fi
  if addon_without "$S/src" 9909 "$S/without"; then
    L=$RG_W/logs/bluetooth-workers.without-9909.log
    rg_log "$L" timeout 30 python3 -IB "$HERE/bluetooth_workers_test.py" "$S/without/resources/lib/modules/bluetooth.py" \
      Workers.test_paired_closes_the_code
    if [ "$(rg_exit "$L")" = 1 ] && [ "$(rg_last "$L")" = 'FAILED (failures=1)' ] && ! grep -qE '^ERROR:|skipped=' "$L" &&
       grep -q '^AssertionError: .*the code stayed on the screen after pairing$' "$L"; then
      rg_item bluetooth-workers.without-9909 PASSED "the code stays on the screen after pairing"
    else
      rg_item bluetooth-workers.without-9909 FAILED "unexpected result: $(rg_last "$L")"
    fi
  else
    rg_item bluetooth-workers.without-9909 FAILED "the patch does not reverse"
  fi
  L=$RG_W/logs/services-settings.log
  rg_log "$L" python3 -I "$HERE/services_settings_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item services-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for n in 9930 9912 9891 9882 9880 9545 9096 9095; do
    addon_without $S/src $n $S/without || { rg_item services-settings.without-$n FAILED "it does not reverse"; continue; }
    L=$RG_W/logs/services-settings.without-$n.log
    rg_log "$L" python3 -I "$HERE/services_settings_test.py" $S/without
    [ "$(rg_exit $L)" != 0 ] && rg_item services-settings.without-$n PASSED "it fails without $n: $(rg_last $L | cut -c1-120)" ||
      rg_item services-settings.without-$n FAILED "it passes without $n"
  done
  # mutations of the add-on: <name> <file under resources/lib> <sed program>
  while IFS='|' read -r m f prog; do
    [ -n "$m" ] || continue
    rg_fresh $S/mut; cp -a $S/src/. $S/mut/
    sed -i -e "$prog" "$S/mut/resources/lib/$f"
    if cmp -s "$S/mut/resources/lib/$f" "$S/src/resources/lib/$f"; then rg_item services-settings.mut.$m FAILED "its text is no longer in $f"; continue; fi
    L=$RG_W/logs/services-settings.mut.$m.log
    rg_log "$L" python3 -I "$HERE/services_settings_test.py" $S/mut
    [ "$(rg_exit $L)" != 0 ] && rg_item services-settings.mut.$m PASSED "caught: $(rg_last $L | cut -c1-100)" ||
      rg_item services-settings.mut.$m FAILED "not caught"
  done <<'MUT'
M1|modules/services.py|s/            if xbmcDialog.yesno(title, oe._(34149), defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) is not True:/            if False:/
M2|modules/services.py|s/        if xbmcDialog.yesno(oe._(34129), text, defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) is True and \\/        if xbmcDialog.yesno(oe._(34129), text, defaultbutton=xbmcgui.DLG_YESNO_YES_BTN) is True and \\/
M3|hades_netaccess.py|s/        return {'samba': 'open', 'ssh': 'accepts', 'firewall': 'none', 'airplay': True}/        return {'samba': 'open', 'ssh': 'accepts', 'firewall': 'home', 'airplay': True}/
M4|modules/services.py|s/                if samba\['samba_password'\]\['value'\] in ('', 'libreelec'):/                if samba['samba_password']['value'] in ('',):/
M5|modules/services.py|s/            state = 34143/            state = 34121/
M6|modules/services.py|s/    PHONE_SETTINGS = ('services.webserverauthentication', 'services.webserver', 'services.esenabled',/    PHONE_SETTINGS = ('services.webserver', 'services.webserverauthentication', 'services.esenabled',/
M7|modules/services.py|s/                    self.phone_remote_undo(turned_on)/                    pass/
M8|modules/services.py|s/            if setting == 'services.webserverauthentication':/            if False:/
M9|hades_netaccess.py|s/        return not samba_secure and as_libreelec/        return False/
M10|modules/services.py|s/        text = oe._(34130) if every else oe._(34172)/        text = oe._(34130)/
M11|modules/services.py|/            options\['SAMBA_GUEST_ALL'\] = /,+1d
M12|hades_netaccess.py|s/('open' if samba_guest_all else 'guest')/('open' if samba_guest_all else 'open')/
M13|modules/services.py|s/        open_all = samba\['samba_secure'\]\['value'\] == '0' and samba\['samba_guest_all'\]\['value'\] == '1'/        open_all = False/
M14|modules/services.py|/            options\['SAMBA_ENCRYPT'\] = /d
M15|modules/services.py|s/ and self.samba_encrypt_chosen() != 'off':/ and False:/
M16|modules/services.py|s/on and self.samba_encrypt_chosen() != 'required'/on/
M17|modules/services.py|s/        return option if option in ('desired', 'required') else 'off'/        return option/
M18|modules/services.py|s/            if getattr(oe, 'winOeMain', None) is None:/            if True:/
M19|modules/services.py|s/                    self.do_phone_browser()$/                    pass/
M20|modules/services.py|s/                if self.has_phone_browser() and xbmcDialog.yesno/                if xbmcDialog.yesno/
MUT
  rg_rm $S/without $S/mut
}

# the setting "Wake from sleep" of the LibreELEC settings add-on: the add-on of the recipe (archive checked against
# PKG_SHA256, every patch with -F0), with stand-ins for Kodi; and the same with LibreELEC-settings-9093 reversed (and
# every patch after it, the last first), which must fail
stage_wakesettings() {
  local P=packages/mediacenter/LibreELEC-settings ver sha tb S=$RG_W/wakesettings L p n v
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz")
  rg_fresh $S/src $S/without
  rg_le_tree $S/le $P/patches
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$sha" ]; then
    rg_item wake-settings FAILED "no LibreELEC-settings-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"
    rg_item wake-settings.without-9093 FAILED "no LibreELEC-settings source"; return 1
  fi
  tar -xzf "$tb" --strip-components=1 -C $S/src
  for p in $(ls $S/le/$P/patches/*.patch | sort); do
    patch -d $S/src -p1 -F0 -s --no-backup-if-mismatch < "$p" ||
      { rg_item wake-settings FAILED "patch $(basename $p) does not apply with -F0"; return 1; }
  done
  L=$RG_W/logs/wake-settings.log
  rg_log "$L" python3 -I "$HERE/wake_settings_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item wake-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  # (the same without 9094, the list of devices, and without 9093, the setting: each reversed with what comes after it)
  for n in 9094 9093; do
    rg_fresh $S/without; cp -a $S/src/. $S/without/
    for p in $(ls $S/le/$P/patches/LibreELEC-settings-[0-9]*-*.patch | sort -r); do
      v=$(basename "$p" | sed -E 's/^LibreELEC-settings-([0-9]+)-.*/\1/')
      [ "$v" -ge $n ] || continue
      patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without < "$p" ||
        { rg_item wake-settings.without-$n FAILED "$(basename $p) does not reverse"; continue 2; }
    done
    L=$RG_W/logs/wake-settings.without-$n.log
    rg_log "$L" python3 -I "$HERE/wake_settings_test.py" $S/without
    [ "$(rg_exit $L)" != 0 ] && rg_item wake-settings.without-$n PASSED "it fails without $n: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item wake-settings.without-$n FAILED "it passes without $n"
  done
  # (3.1) what is said and offered of a sleep that the PC did not come back from; and with one rule changed
  rg_le_tree $S/le packages/sysutils/hades-wake
  local RET=$S/le/packages/sysutils/hades-wake/scripts/sleep-return.sh file prog
  L=$RG_W/logs/sleep-settings.log
  rg_log "$L" python3 -I "$HERE/sleep_settings_test.py" $S/src $RET
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item sleep-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  while IFS='|' read -r n file prog; do
    rg_fresh $S/without; cp -a $S/src/. $S/without/
    sed -i -e "$prog" $S/without/resources/lib/$file
    if cmp -s $S/without/resources/lib/$file $S/src/resources/lib/$file; then rg_item sleep-settings.$n FAILED "its text is no longer there"; continue; fi
    L=$RG_W/logs/sleep-settings.$n.log
    rg_log "$L" python3 -I "$HERE/sleep_settings_test.py" $S/without $RET
    if [ "$(rg_exit $L)" = 1 ] && grep -a -q '^FAIL: ' $L; then rg_item sleep-settings.$n PASSED "caught: $(grep -a -m1 '^FAIL: ' $L | cut -c7-120)"
    else rg_item sleep-settings.$n FAILED "not caught: $(rg_last $L)"; fi
  done <<'MUT'
resting|hades_sleep.py|s/^        if not hades_clock.resting():$/        if False:/
again|hades_sleep.py|s/35220 if news == 'usb4' else 35290/35220/
once|hades_sleep.py|s/^        if helper('told') is None:$/        if False:/
closed|hades_sleep.py|s/defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) is not True:$/defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) is None:/
value|hades_sleep.py|s/^POWER_OFF = 1$/POWER_OFF = 0/
asked|hades_sleep.py|s/^        if shutdown_state() != SUSPEND:$/        if False:/
taken|hades_sleep.py|s/^        if shutdown_state() != POWER_OFF:$/        if False:/
shown|hades_sleep.py|s/^    return 'auto' if known.get('controller', 'none') != 'none' or .*$/    return 'auto'/
words|hades_sleep.py|s/^    if choice == 'auto' and known.get('usb4') == 'without':$/    if False:/
focus|modules/system.py|s/for _, text in hades_sleep.CHOICES\], preselect=words.index(now))$/for _, text in hades_sleep.CHOICES], preselect=0)/
MUT
  rg_rm $S/without
}

# the boot partition in the init (flash_test.sh, with the busybox of the initramfs): the wait, the USB controllers taken
# out of DMA translation when it is not there (after a shorter wait on a fault of the IOMMU), what the screen says when it
# is not found (with the tables of ACPI that did not load), which partitions are /flash and /storage and when the USB
# disks are waited for, the drive that proves its secret (a list that cannot be read, a medium put in its place), and the
# switch of the IOMMU before /flash/post-flash.sh; each of its 56 mutations must fail a check
stage_flash() {
  local bb L v m T=$RG_W/le-flash I=packages/sysutils/busybox/scripts/init
  bb=${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}/initramfs/usr/bin/busybox
  rg_le_tree "$T" $I
  if [ ! -x "$bb" ] || [ ! -f "$T/$I" ]; then
    rg_item flash FAILED "no busybox of the initramfs, or no init at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/flash.log
  rg_log "$L" bash "$HERE/flash_test.sh" "$bb" "$T/$I"
  v=$(rg_pass "$L" '^FLASH PASSED$' '^  FAIL ')
  rg_item flash "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(seq 1 57); do
    m=M$m
    if grep -a -q "^mutation $m (.*) caught" "$L"; then rg_item flash.mut.$m PASSED "$(grep -a -m1 "^mutation $m " "$L" | cut -c1-150)"
    else rg_item flash.mut.$m FAILED "$(grep -a -m1 "^mutation $m " "$L" || echo 'no line of it')"; fi
  done
}

# (2.0) the time zone left at UTC on a clock in local time: the rule of clock-measure (clock_zone_test.sh, with the busybox
# of the image) and the question of the settings add-on (clock_zone_notice_test.py), and the same without 9441
stage_clockzone() {
  local bb L v m T=$RG_W/le-clockzone S=$RG_W/clockzone CM=packages/sysutils/busybox/scripts/clock-measure
  bb=$(busybox_of_image)
  rg_le_tree "$T" $CM
  if [ -z "$bb" ] || [ ! -f "$T/$CM" ]; then
    rg_item clock-zone FAILED "no busybox of the image, or no clock-measure at $REGRESS_LE_REF"
  else
    L=$RG_W/logs/clock-zone.log
    rg_log "$L" bash "$HERE/clock_zone_test.sh" "$bb" "$T/$CM"
    v=$(rg_pass "$L" '^clock-zone: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
    rg_item clock-zone "$(rg_say "$v")" "$(rg_rest "$v")"
    for m in M1 M2 M3 M4 M5 M6; do
      if grep -a -q "^mutation $m caught" "$L"; then rg_item clock-zone.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
      else rg_item clock-zone.mut.$m FAILED "$(grep -a -m1 "MUTATION $m" "$L" || echo 'no line of it')"; fi
    done
  fi
  rg_fresh $S/src
  addon_of_recipe $S/src clock-zone-notice || return 1
  L=$RG_W/logs/clock-zone-notice.log
  rg_log "$L" python3 -I "$HERE/clock_zone_notice_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item clock-zone-notice "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9441 $S/without; then
    L=$RG_W/logs/clock-zone-notice.without-9441.log
    rg_log "$L" python3 -I "$HERE/clock_zone_notice_test.py" $S/without
    [ "$(rg_exit $L)" != 0 ] && rg_item clock-zone-notice.without-9441 PASSED "it fails without 9441: $(rg_last $L | cut -c1-120)" ||
      rg_item clock-zone-notice.without-9441 FAILED "it passes without 9441"
  else rg_item clock-zone-notice.without-9441 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (3.0) the two looks that the settings add-on shows side by side once (two_looks_test.py), the same without 9926, and
# copies that ask it wrong: each must fail
stage_twolooks() {
  local L v n f old new S=$RG_W/twolooks P=packages/mediacenter/LibreELEC-settings
  rg_fresh $S/src
  addon_of_recipe $S/src two-looks || return 1
  rg_le_tree $S/brand $P/brand
  L=$RG_W/logs/two-looks.log
  rg_log "$L" python3 -I "$HERE/two_looks_test.py" $S/src $S/brand/$P/brand
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item two-looks "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9926 $S/without; then
    L=$RG_W/logs/two-looks.without-9926.log
    rg_log "$L" python3 -I "$HERE/two_looks_test.py" $S/without
    [ "$(rg_exit $L)" != 0 ] && rg_item two-looks.without-9926 PASSED "it fails without 9926: $(rg_last $L | cut -c1-120)" ||
      rg_item two-looks.without-9926 FAILED "it passes without 9926"
  else rg_item two-looks.without-9926 FAILED "it does not reverse"; fi
  if addon_without $S/src 9964 $S/without; then
    L=$RG_W/logs/two-looks.without-9964.log
    rg_log "$L" python3 -I "$HERE/two_looks_test.py" $S/without
    grep -a -q '^FAIL: 9: the colour' $L && rg_item two-looks.without-9964 PASSED "it fails without 9964: $(rg_last $L | cut -c1-120)" ||
      rg_item two-looks.without-9964 FAILED "it passes without 9964"
  else rg_item two-looks.without-9964 FAILED "it does not reverse"; fi
  while IFS='|' read -r n f old new; do
    rg_fresh $S/mut; cp -a $S/src/. $S/mut/
    if ! $RG_PY - "$S/mut/$f" "$old" "$new" <<'EOF'
import sys
p, a, b = sys.argv[1:4]
s = open(p, encoding='utf-8').read()
if s.count(a) != 1:
    sys.exit(1)
open(p, 'w', encoding='utf-8').write(s.replace(a, b))
EOF
    then rg_item two-looks.mut.$n FAILED "what it changes is not there"; continue; fi
    L=$RG_W/logs/two-looks.mut.$n.log
    rg_log "$L" python3 -I "$HERE/two_looks_test.py" $S/mut $S/brand/$P/brand
    if grep -a -q '^FAILED (' "$L"; then rg_item two-looks.mut.$n PASSED "it fails as it must: $(grep -a -m1 '^FAIL' "$L" | cut -c1-140)"
    else rg_item two-looks.mut.$n FAILED "nothing fails: $(rg_last $L | cut -c1-120)"; fi
  done <<'EOF'
asked-again|resources/lib/hades_skin.py|oe.write_setting('hades', 'skin', 'asked')|pass
over-a-video|resources/lib/hades_skin.py|self.playing = True|self.playing = False
over-another-look|resources/lib/hades_skin.py|if xbmc.getSkinDir() != ESTUARY:|if xbmc.getSkinDir() == HADES:
hades-first|resources/skins/Default/1080i/service-LibreELEC-Settings-skin.xml|<defaultcontrol always="true">101<|<defaultcontrol always="true">102<
hades-whatever-is-pressed|resources/lib/hades_skin.py|if chosen == HADES:|if chosen != ESTUARY:
after-the-others|service.py|    propose_skin()|    pass
colour-over-the-question|resources/lib/hades_skin.py|if rested and rests:|if here:
colour-before-it-is-kept|resources/lib/hades_skin.py|if rested and rests:|if rests:
colour-of-estuary|resources/lib/hades_skin.py|if before and not here:|if before and here is None:
colour-over-a-video|resources/lib/hades_skin.py|if monitor.waitForAbort(1) or xbmc.Player().isPlaying():|if monitor.waitForAbort(1):
EOF
  rg_rm $S/mut $S/without
}

# (3.0) a test of a part of the settings add-on, $2, on the add-on of the recipe, the same without the patch $3, and with
# each of the copies of standard input (name~file~what it has~what it has instead), which must fail; $1 is the stage, what
# follows goes to the test after the add-on
addon_part() {
  local name=$1 test=$2 patch=$3 L v n f old new S=$RG_W/$1; shift 3
  rg_fresh $S/src
  addon_of_recipe $S/src $name || return 1
  L=$RG_W/logs/$name.log
  rg_log "$L" python3 -I "$HERE/$test" $S/src "$@"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item $name "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src $patch $S/without; then
    L=$RG_W/logs/$name.without-$patch.log
    rg_log "$L" python3 -I "$HERE/$test" $S/without "$@"
    [ "$(rg_exit $L)" != 0 ] && rg_item $name.without-$patch PASSED "it fails without $patch: $(rg_last $L | cut -c1-120)" ||
      rg_item $name.without-$patch FAILED "it passes without $patch"
  else rg_item $name.without-$patch FAILED "it does not reverse"; fi
  while IFS='~' read -r n f old new; do
    rg_fresh $S/mut; cp -a $S/src/. $S/mut/
    if ! $RG_PY - "$S/mut/$f" "$old" "$new" <<'EOF'
import sys
import xml.etree.ElementTree as ET
p, a, b = sys.argv[1:4]
s = open(p, encoding='utf-8').read()
if s.count(a) != 1:
    sys.exit(1)
s = s.replace(a, b)
if p.endswith('.xml'):
    ET.fromstring(s)
else:
    compile(s, p, 'exec')
open(p, 'w', encoding='utf-8').write(s)
EOF
    then rg_item $name.mut.$n FAILED "what it changes is not there, or is no program any more"; continue; fi
    L=$RG_W/logs/$name.mut.$n.log
    rg_log "$L" python3 -I "$HERE/$test" $S/mut "$@"
    # (a check that fails, or the add-on itself, changed so, that ends with an error)
    if [ "$(rg_exit $L)" = 0 ]; then rg_item $name.mut.$n FAILED "nothing fails: $(rg_last $L | cut -c1-120)"
    else rg_item $name.mut.$n PASSED "it fails as it must: $(grep -a -m1 '^FAIL' "$L" | cut -c1-140; grep -a -q '^FAIL' "$L" || rg_last $L | cut -c1-120)"; fi
  done
  rg_rm $S/mut $S/without
}

# (3.0) what was answered in the installer, put in place before the wizard of the first start (first_setup_test.py)
stage_firstsetup() {
  addon_part firstsetup first_setup_test.py 9945 "$RG_W/firstsetup/work" <<'EOF'
no-limits~resources/lib/hades_setup.py~or not FIELDS[field](value)~
twice~resources/lib/hades_setup.py~            twice.add(field)~            pass
through-a-link~resources/lib/hades_setup.py~os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW~os.O_RDONLY | os.O_DIRECTORY
passwords-stay~resources/lib/hades_setup.py~            keep_only(left, self.path)~            pass
an-open-network-of-that-name~resources/lib/hades_setup.py~(not as_answered or is_open == (key is None))~True
for-ever~resources/lib/hades_setup.py~while time.monotonic() < until:~while time.monotonic() < until + 600:
password-again~resources/lib/modules/connman.py~key, self.answer[1] = self.answer[1], None~key = self.answer[1]
safe-mode~service.py~if oe.BOOT_STATUS == 'SAFE':~if False:
clean-start~service.py~        elif not is_clean():~        else:
file-stays~resources/lib/oeWindows.py~                    self.setup.end()~                    pass
page-asked-again~resources/lib/oeWindows.py~if self.setup is not None and strModule in self.setup.skip:~if False:
back-on-the-first-page~resources/lib/oeWindows.py~strModule == "system" or self.wizards == []~strModule == "system"
EOF
}

# (3.0) the language chosen in the wizard, put in Kodi as soon as it can be had, and the page of the network while there
# is none (first_language_test.py)
stage_firstlanguage() {
  local X=resources/skins/Default/1080i/service-LibreELEC-Settings
  addon_part firstlanguage first_language_test.py 9989 <<EOF
any-question~resources/lib/hades_language.py~!= xbmc.getLocalizedString(TITLE):~== 'no title':
over-a-video~resources/lib/hades_language.py~xbmc.Player().isPlaying() or~False or
over-another-window~resources/lib/hades_language.py~xbmcgui.getCurrentWindowId() != hades_skin.HOME or~False or
over-the-choice-of-kodi~resources/lib/hades_language.py~        if now != ENGLISH:~        if False:
one-press~resources/lib/hades_language.py~            xbmc.executebuiltin(f'SendClick({DIALOG},{YES})')~            asked or xbmc.executebuiltin(f'SendClick({DIALOG},{YES})')
without-a-network~resources/lib/hades_language.py~xbmc.getIPAddress() in ('', '127.0.0.1', '0.0.0.0')~False
repository-not-read~resources/lib/hades_language.py~                xbmc.executebuiltin('UpdateAddonRepos')~                pass
all-day~resources/lib/hades_language.py~            if _tries >= TRIES:~            if False:
forgotten-too-early~resources/lib/hades_language.py~                    return 'not there yet'~                    return want('') or 'not there yet'
only-after-the-wizard~service.py~    put_language()~    pass
after-the-looks~service.py~    put_language(first=True)~    pass
the-wizard-does-not-say~resources/lib/oeWindows.py~hades_language.want(lang_new)~pass
not-that-of-the-image~resources/lib/hades_language.py~ or os.path.isfile(os.path.join(IMAGE, addon, 'addon.xml'))~
any-folder~resources/lib/hades_language.py~os.path.isfile(os.path.join(IMAGE, addon, 'addon.xml'))~os.path.isdir(os.path.join(IMAGE, addon))
loaded-again-for-nothing~resources/lib/hades_language.py~    if not addon or now is None or now == addon or not here(addon):~    if not addon or now is None or not here(addon):
before-its-look-is-there~resources/lib/hades_language.py~        xbmc.executebuiltin('CancelAlarm(hades.language,true)', True)~        pass
waits-for-ever~resources/lib/hades_language.py~        if time.monotonic() >= until or monitor.waitForAbort(0.1):~        if time.monotonic() >= until + 60 or monitor.waitForAbort(0.1):
not-before-the-first-page~resources/lib/oe.py~    if setup is not None and setup.language:~    if False:
one-window-only~resources/lib/oe.py~        if not winOeMain.to_speak:~        if True:
begins-again~resources/lib/oe.py~        onward = True~        pass
refused-and-not-known~resources/lib/oe.py~            oeWindows.lang_refused.add(winOeMain.to_speak)~            pass
over-the-networks~$X-wizard.xml~<visible>Integer.IsEqual(Container(1200).NumItems,0)</visible>~
EOF
}

# (3.0) a copy of the settings with a password, opened by System > Backup > Restore (settings_copy_test.py), and the
# commands of its page
stage_settingscopy() {
  rg_le_tree "$RG_W/settingscopy/doc" docs/settings-copy.md
  addon_part settingscopy settings_copy_test.py 9946 "$RG_W/settingscopy/work" "$RG_W/settingscopy/doc/docs/settings-copy.md" <<'EOF'
no-mac~resources/lib/hades_copy.py~if not hmac.compare_digest(said.digest(), mac):~if not good:
any-iterations~resources/lib/hades_copy.py~not LEAST <= int(iterations) <= MOST or ~
password-in-the-command~resources/lib/hades_copy.py~f'fd:{r}'~f'pass:{password}'
letters-as-typed~resources/lib/hades_copy.py~unicodedata.normalize('NFC', password)~password
part-stays~resources/lib/hades_copy.py~                os.remove(part)~                pass
what-did-not-open-stays~resources/lib/modules/system.py~                    if copy_success != 1:~                    if False:
password-in-the-log~resources/lib/modules/system.py~log.log(f'Copy with a password: {came}', log.INFO)~log.log(f'Copy with a password: {password}', log.INFO)
EOF
  local S=$RG_W/settingscopy T=$RG_W/settingscopy/le L v n old new
  local X=tools/hades-installer-linux/LibreELEC-Hades-Installer.py W=tools/hades-installer/Setup.cs I=$REGRESS_LE_BUILD/image/system
  [ -d $S/src ] || return 1
  rg_le_tree $T $X $W || { rg_item settingscopy.installers FAILED "no installers at $REGRESS_LE_REF"; return 1; }
  [ -f "$I/usr/share/zoneinfo/tzdata.zi" ] || I=
  L=$RG_W/logs/settingscopy.installers.log
  rg_log "$L" python3 "$HERE/../installer/settings_test.py" $S/src $S/work $T/$X $T/$W ${I:+"$I"}
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item settingscopy.installers "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  # (what is wrong in each one: a file more, a time cut at 2038, a name that is not UTF-8, the mac, a language)
  while IFS='~' read -r n old new; do
    $RG_PY - "$T/$X" "$old" "$new" > $T/wrong.py <<'EOF'
import sys
p, a, b = sys.argv[1:4]
s = open(p, encoding='utf-8').read()
if s.count(a) != 1:
    sys.exit(1)
sys.stdout.reconfigure(encoding='utf-8')
print(s.replace(a, b), end='')
EOF
    [ -s $T/wrong.py ] || { rg_item settingscopy.installers.mut.$n FAILED "the mutant does not apply"; continue; }
    L=$RG_W/logs/settingscopy.installers.mut.$n.log
    rg_log "$L" python3 "$HERE/../installer/settings_test.py" $S/src $S/work $T/wrong.py $T/$W
    if [ "$(rg_exit $L)" = 0 ]; then rg_item settingscopy.installers.mut.$n FAILED "nothing fails: $(rg_last $L | cut -c1-120)"
    else rg_item settingscopy.installers.mut.$n PASSED "it fails as it must: $(grep -a -m1 '^FAIL' "$L" | cut -c1-140; grep -a -q '^FAIL' "$L" || rg_last $L | cut -c1-120)"; fi
  done <<'EOF'
thumbnails~ b'.kodi/userdata/Thumbnails',~
after-2038~            self.time += (_u32(raw, 0x88) & 3) << 32~            pass
one-size-of-block~self.read(begin * self.block, n * self.block)~self.read(begin * 1024, n * self.block)
no-mac~            head = copy_head(salt, says.digest())~            head = copy_head(salt, bytes(32))
a-language~'eu_es', 'Euskara'~'eu_xx', 'Euskara'
EOF
  rg_rm $T $S/work
}

# (2.0) Wi-Fi power saving, off unless the user turns it on: wifi-power-save, its drop-in, the recipe and the lines of
# the diagnostics (wifi_power_save_test.sh, with the busybox of the image and iwd_quirk_check built with the ell of iwd),
# and the setting of the settings add-on (wifi_power_save_settings_test.py), and the same without 9442
stage_wifips() {
  local bb L v m iwd O T=$RG_W/le-wifips S=$RG_W/wifips
  local WPS=packages/network/iwd/scripts/wifi-power-save MK=packages/network/iwd/package.mk
  local DI=packages/network/iwd/system.d/iwd.service.d/hades-wifi-power-save.conf
  local CO=packages/sysutils/hades-diag/scripts/collect.sh
  bb=$(busybox_of_image)
  iwd=$(ls -d "$REGRESS_LE_BUILD"/build/iwd-* 2> /dev/null | sort | tail -n 1)
  O=$iwd/.x86_64-libreelec-linux-gnu
  rg_le_tree "$T" $WPS $MK $DI $CO
  rg_fresh $S/src
  if [ -z "$bb" ] || [ ! -f "$T/$WPS" ] || [ ! -f "$T/$DI" ] || [ -z "$iwd" ] || [ ! -f "$O/ell/.libs/libell-internal.a" ]; then
    rg_item wifi-power-save FAILED "no busybox of the image, no wifi-power-save or its drop-in at $REGRESS_LE_REF, or no ell of iwd in the build folder"
  elif ! rg_log "$RG_W/logs/iwd-quirk-check.build.log" gcc -O1 -Wall -Werror -I"$iwd" -I"$O" -o $S/iwd_quirk_check \
         "$HERE/iwd_quirk_check.c" "$O/ell/.libs/libell-internal.a"; then
    rg_item wifi-power-save FAILED "iwd_quirk_check does not build: $(rg_last "$RG_W/logs/iwd-quirk-check.build.log")"
  else
    L=$RG_W/logs/wifi-power-save.log
    rg_log "$L" bash "$HERE/wifi_power_save_test.sh" "$bb" "$T/$WPS" "$T/$DI" "$T/$MK" "$T/$CO" $S/iwd_quirk_check
    v=$(rg_pass "$L" '^wifi-power-save: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
    rg_item wifi-power-save "$(rg_say "$v")" "$(rg_rest "$v")"
    for m in M1 M2 M3 M4 M5 M6 M7; do
      if grep -a -q "^mutation $m caught" "$L"; then rg_item wifi-power-save.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
      else rg_item wifi-power-save.mut.$m FAILED "$(grep -a -m1 "MUTATION $m" "$L" || echo 'no line of it')"; fi
    done
  fi
  addon_of_recipe $S/src wifi-power-save-settings || return 1
  L=$RG_W/logs/wifi-power-save-settings.log
  rg_log "$L" python3 -I "$HERE/wifi_power_save_settings_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item wifi-power-save-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9442 $S/without; then
    L=$RG_W/logs/wifi-power-save-settings.without-9442.log
    rg_log "$L" python3 -I "$HERE/wifi_power_save_settings_test.py" $S/without
    [ "$(rg_exit $L)" != 0 ] && rg_item wifi-power-save-settings.without-9442 PASSED "it fails without 9442: $(rg_last $L | cut -c1-120)" ||
      rg_item wifi-power-save-settings.without-9442 FAILED "it passes without 9442"
  else rg_item wifi-power-save-settings.without-9442 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (3.0) turning the computer on over the network: wake-on-lan, its rule of udev and the recipe (wake_on_lan_test.sh, with
# the busybox of the image), and the switches of the settings add-on (wake_on_lan_settings_test.py), and the same without
# 9940
stage_wakeonlan() {
  local bb L v m T=$RG_W/le-wakeonlan S=$RG_W/wakeonlan P=packages/network/ethtool
  bb=$(busybox_of_image)
  rg_le_tree "$T" $P
  rg_fresh $S/src
  if [ -z "$bb" ] || [ ! -f "$T/$P/scripts/wake-on-lan" ]; then
    rg_item wake-on-lan FAILED "no busybox of the image, or no wake-on-lan at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/wake-on-lan.log
  rg_log "$L" bash "$HERE/wake_on_lan_test.sh" "$bb" "$T/$P/scripts/wake-on-lan" "$T/$P/udev.d/99-wakeup-eth.rules" "$T/$P/package.mk"
  v=$(rg_pass "$L" '^wake-on-lan: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item wake-on-lan "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M7 M8 M9 M10; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item wake-on-lan.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item wake-on-lan.mut.$m FAILED "$(grep -a -m1 "MUTATION $m" "$L" || echo 'no line of it')"; fi
  done
  addon_of_recipe $S/src wake-on-lan-settings || return 1
  L=$RG_W/logs/wake-on-lan-settings.log
  rg_log "$L" python3 -I -B "$HERE/wake_on_lan_settings_test.py" $S/src "$T/$P/scripts/wake-on-lan"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item wake-on-lan-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9940 $S/without; then
    L=$RG_W/logs/wake-on-lan-settings.without-9940.log
    rg_log "$L" python3 -I -B "$HERE/wake_on_lan_settings_test.py" $S/without "$T/$P/scripts/wake-on-lan"
    [ "$(rg_exit $L)" != 0 ] && rg_item wake-on-lan-settings.without-9940 PASSED "it fails without 9940: $(rg_last $L | cut -c1-120)" ||
      rg_item wake-on-lan-settings.without-9940 FAILED "it passes without 9940"
  else rg_item wake-on-lan-settings.without-9940 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (3.0) the windows of the settings add-on in the drawing of Hades: their numbers, arrows, letters, pictures and colours
stage_settingswindows() {
  local K T=$RG_W/le-settingswindows X=resources/skins/Default/1080i/service-LibreELEC-Settings
  K=$(rg_kodi) || { rg_item settingswindows FAILED "no tree of Kodi"; return 1; }
  rg_le_tree "$T" packages/mediacenter/LibreELEC-settings packages/mediacenter/kodi-theme-Hades/overlay packages/mediacenter/hades-fonts
  addon_part settingswindows settings_windows_test.py 9973 "$T" "$K" <<EOF
explanation-renumbered~$X-mainWindow.xml~type="textbox" id="1400"~type="textbox" id="1410"
title-of-another-kind~$X-wizard.xml~<control type="textbox" id="1399">~<control type="label" id="1399">
code-without-its-bar~$X-getPasskey.xml~type="progress" id="1704"~type="progress" id="1705"
focus-on-nothing~$X-wizard.xml~<defaultcontrol always="true">1201<~<defaultcontrol always="true">1400<
page-sent-to-the-list~$X-mainWindow.xml~<onclick>PageDown(1097)</onclick>~<onclick>PageDown(1100)</onclick>
networks-without-bar~$X-mainWindow.xml~<pagecontrol>1098</pagecontrol>~<pagecontrol>-</pagecontrol>
previous-out-of-reach~resources/lib/oeWindows.py~# Hades: left of Next is Previous, which no key reached on a page with two choices~self.buttons[2] = self.buttons[4]
up-to-a-hidden-button~resources/lib/oeWindows.py~self.getControl(self.buttons[1]['id']).controlUp(self.getControl(self.radiobuttons[1]['id']))~self.getControl(self.buttons[1]['id']).controlUp(self.getControl(self.buttons[3]['id']))
steps-without-the-display~resources/lib/oeWindows.py~'display': 33890, ~
next-step-lit~resources/lib/oeWindows.py~{steps[at][1]}[/COLOR]~{steps[-1][1]}[/COLOR]
mark-one-late~resources/lib/oeWindows.py~'now' if n == at~'now' if n == at + 1
mark-left-after-a-failure~resources/lib/oeWindows.py~self.setProperty(f'step.{n}', '')~pass
steps-after-a-failure~resources/lib/oeWindows.py~if now is None and oe.BOOT_STATUS == "SAFE":~if now is None and oe.BOOT_STATUS == "SAVE":
name-of-the-system-cut~resources/lib/oeWindows.py~.replace('LibreELEC', 'LibreELEC Hades')~
letter-of-the-skin~$X-wizard.xml~<font>HadesStep</font>~<font>font45</font>
shape-of-nobody~$X-getPasskey.xml~shapes/bar.png</midtexture>~shapes/stick.png</midtexture>
left-to-the-skin~$X-getPasskey.xml~<reveal>false</reveal>~
picture-taken-away~$X-wizard.xml~<texture>wizard.jpg</texture>~<texture>bg.jpg</texture>
device-without-icon~$X-mainWindow.xml~<texture colordiffuse="FF0B0B0D" fallback="bt.png">~<texture colordiffuse="FF0B0B0D">
blue-again~$X-getPasskey.xml~colordiffuse="FFFFDEB3"~colordiffuse="FF12B2E7"
colour-by-its-name~resources/lib/oeWindows.py~'blue': 'FFF7F6F2'~'blue': 'white'
blue-of-the-texts-forgotten~resources/lib/oeWindows.py~'blue': 'FFF7F6F2', ~
explanation-as-it-comes~resources/lib/oeWindows.py~in_colours(oe._(setting['InfoText']))~oe._(setting['InfoText'])
language-left-out~resources/lib/oeWindows.py~('gl_es', 'Galego'), ~
language-in-boxes~resources/lib/oeWindows.py~('ta_in', 'தமிழ்')~('ta_in', 'தமிழ் ქ')
language-of-the-first-page-only~resources/lib/oeWindows.py~        if controlID == 1500 and not self.change_language():~        if controlID == 1500:
language-that-is-not-here~resources/lib/oeWindows.py~                or not hades_language.here(lang_new):~                or False:
language-asked-for-ever~resources/lib/oeWindows.py~ or lang_new in lang_refused or ~ or 
languages-shown-twice~resources/lib/oeWindows.py~not begun and (self.onward or self.setup~not begun and (self.setup
dark-for-good~resources/lib/oeWindows.py~            xbmcgui.Window(10000).clearProperty('hades.wizard.onward')~            pass
remote-nowhere~resources/lib/oeWindows.py~            if self.getFocusId() in (0, self.guiLangList):~            if False:
fades-in-again~$X-wizard.xml~ condition="String.IsEmpty(Window(home).Property(hades.wizard.onward))"~
none-marked~resources/lib/oeWindows.py~'1' if code == now else ''~''
mark-of-the-one-before~resources/lib/oeWindows.py~'1' if item.getProperty('code') == code else ''~item.getProperty('chosen')
language-at-the-edge~resources/lib/oeWindows.py~rows.selectItem(min(at + 2, len(codes) - 1))~pass
the-same-again~resources/lib/oeWindows.py~if code == self.language():~if False:
page-without-its-words~resources/lib/oeWindows.py~self.set_wizard_text(oe._(34950))~pass
languages-after-a-failure~resources/lib/oeWindows.py~if oe.BOOT_STATUS == "SAFE":~if oe.BOOT_STATUS == "SAVE":
empty-as-it-is~resources/lib/oe.py~codeNew or __addon__.getLocalizedString(code))~codeNew)
quotation-marks-lost~resources/lib/oe.py~texts[int(ident)] = re.sub(~text = text.replace('"', ''); texts[int(ident)] = re.sub(
text-of-no-catalogue~$X-mainWindow.xml~\$ADDON[service.libreelec.settings 32100]~\$ADDON[service.libreelec.settings 39999]
EOF
  rg_rm "$T"
}

# (3.0) the check of the picture and the sound asked for from the settings of the skin (check_from_skin_test.py)
stage_checkfromskin() {
  local T=$RG_W/le-checkfromskin X=packages/mediacenter/kodi-theme-Hades/overlay/xml
  rg_le_tree "$T" $X
  addon_part checkfromskin check_from_skin_test.py 9979 "$T/$X" <<'EOF'
always-the-window~default.py~sys.argv[1:] == ['check']~sys.argv[1:] == ['checks']
always-the-check~default.py~if sys.argv[1:] == ['check'] else~if True else
past-the-code~service.py~if oe.PIN.isEnabled() or system is None~if system is None
with-nothing-to-check-with~service.py~ or not system.can_check():~:
over-the-window~service.py~        if window is not None and window.visible:~        if False:
not-before-it-was-opened~service.py~        if window is not None and window.visible:~        if window is not None:
waits-for-none~resources/lib/modules/system.py~while back and getattr~while getattr
two-at-a-time~resources/lib/modules/system.py~if not self.CHECKING.acquire(blocking=False):~if self.CHECKING.locked() and False:
window-after-it~service.py~system.run_check(back=False)~system.run_check()
EOF
  rg_rm "$T"
}

# (3.1) the settings of this add-on in the search of Kodi (find_settings_test.py)
stage_findsettings() {
  addon_part findsettings find_settings_test.py 9999 <<'EOF'
what-is-hidden~resources/lib/hades_find.py~                    if 'hidden' in setting:~                    if False:
the-hidden-group~resources/lib/hades_find.py~                if 'hidden' in group:~                if False:
what-is-off~resources/lib/hades_find.py~if module is None or not module.ENABLED:~if module is None:
pages-first~resources/lib/hades_find.py~    return found + pages~    return pages + found
its-state-in-its-name~resources/lib/hades_find.py~setting.get('menuname', setting['name'])~setting['name']
as-it-is-written~resources/lib/hades_find.py~quote(str(part), safe='')~str(part)
told-each-time~resources/lib/hades_find.py~    if now != told:~    if True:
too-soon~resources/lib/hades_find.py~            return True~            return False
not-what-brings-it~resources/lib/hades_find.py~, {'entry': parent}~
always-the-window~default.py~    MESSAGE = f'hades-open {sys.argv[2]}'~    pass
over-the-window~service.py~        if window is None or not window.visible:~        if True:
in-the-wizard~service.py~        elif where is not None and hasattr(window, 'wanted'):~        elif where is not None:
to-nowhere~service.py~        elif where is not None and hasattr(window, 'wanted'):~        elif hasattr(window, 'wanted'):
closed-by-kodi~service.py~        if (window is None or not window.visible or~        if (True or
not-the-wizard~service.py~, 'service-LibreELEC-Settings-wizard.xml')~,)
what-opened-it-goes-on~service.py~        window.close()~        pass
before-that-has-ended~service.py~        for i in range(50):~        for i in range(0):
for-ever~service.py~        for i in range(50):~        for i in range(500):
it-listens-no-more~service.py~threading.Thread(target=self.hades_open, args=(message.partition(' ')[2],), daemon=True).start()~self.hades_open(message.partition(' ')[2])
EOF
}

# DBussy as the image has it, or without one of its patches: dbussy_of_tree <name> <folder> [<number>]
dbussy_of_tree() {
  local P=packages/python/system/dbussy ver tb p
  ver=$(rg_pkgvar $P PKG_VERSION); tb=$(rg_source dbussy "dbussy-$ver.tar.gz")
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$(rg_pkgvar $P PKG_SHA256)" ]; then
    rg_item $1 FAILED "no dbussy-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1
  fi
  command -v dbus-daemon > /dev/null || { rg_item $1 FAILED "no dbus-daemon in this system"; return 1; }
  rg_fresh $2; rg_fresh $2.le; tar -xzf "$tb" --strip-components=1 -C $2; rg_le_tree $2.le $P/patches
  for p in $(ls $2.le/$P/patches/*.patch | sort); do
    case $p in */dbussy-${3:-none}-*) continue ;; esac
    patch -d $2 -p1 -F0 -s --no-backup-if-mismatch < "$p" || { rg_item $1 FAILED "it does not apply: ${p##*/}"; return 1; }
  done
}

# (3.1.1) the settings add-on and a change of profile (own_bus_test.py)
stage_ownbus() {
  local D=$RG_W/ownbus.dbussy
  dbussy_of_tree ownbus $D || return 1
  addon_part ownbus own_bus_test.py 9999-22 "$RG_W/ownbus.work" "$D" <<'EOF'
that-of-the-process~resources/lib/dbus_utils.py~private=True~private=False
one-for-everything~resources/lib/dbus_utils.py~CALLS = own_bus()~CALLS = BUS
from-any-thread~resources/lib/dbus_utils.py~    return wait_for(run(), function.__name__)~    return function(**kwargs)
what-was-read-stays~resources/lib/dbus_utils.py~while BUS.connection.dispatch() == dbussy.DBUS.DISPATCH_DATA_REMAINS:~while False:
once-only~resources/lib/dbus_utils.py~                await self.registered()~                pass
it-stays-open~resources/lib/dbus_utils.py~        BUS.connection.close()~        pass
ends-with-the-bus~resources/lib/dbus_utils.py~connection.set_exit_on_disconnect(False)~connection.set_exit_on_disconnect(True)
calls-go-on~resources/lib/dbus_utils.py~                task.cancel()~                pass
a-page-goes-on~resources/lib/dbus_utils.py~        hang_up()~        pass
a-page-holds-the-end~service.py~(no_answer.start, self.close_windows~(self.close_windows
a-daemon-holds-the-end~resources/lib/dbus_utils.py~'UnregisterAgent', 1)~'UnregisterAgent')
for-ever~resources/lib/dbus_utils.py~future.result(limit or LIMIT)~future.result()
after-the-end~resources/lib/dbus_utils.py~if not self.is_stopped and self.is_alive():~if True:
the-question-stays~service.py~        if dbus_utils.DIALOG_LOCK.locked():~        if False:
one-that-fails-ends-it~service.py~                    log.log(f'the end of {step.__qualname__}: {e!r}', log.ERROR)~                    raise
windows-stay~service.py~dbus_utils.LOOP_THREAD.stop, oe.release, no_answer~dbus_utils.LOOP_THREAD.stop, no_answer
EOF
  rg_rm $D $D.le "$RG_W/ownbus.work"
}

# (3.1.1) what Hades changes in DBussy (dbussy_test.py)
stage_dbussy() {
  local D=$RG_W/dbussy.lib L v n
  for n in "" 9001 9002; do
    dbussy_of_tree dbussy $D $n || return 1
    L=$RG_W/logs/dbussy${n:+.without-$n}.log
    rg_log "$L" timeout 60 python3 -I "$HERE/dbussy_test.py" $D "$RG_W/dbussy.work" 4
    if [ -z "$n" ]; then v=$(rg_pass "$L" '^ALL PASSED$'); rg_item dbussy "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
    elif [ "$(rg_exit $L)" = 0 ]; then rg_item dbussy.without-$n FAILED "it passes without $n"
    else rg_item dbussy.without-$n PASSED "it fails without $n: $(grep -a -m1 '^FAIL\|assertion' "$L" | cut -c1-140)"; fi
  done
  rg_rm $D $D.le "$RG_W/dbussy.work"
}

# (3.1.1) the settings add-on and a server that does not answer (slow_server_test.py)
stage_slowserver() {
  addon_part slowserver slow_server_test.py 9999-23 "$RG_W/slowserver/work" <<'EOF'
for-ever~resources/lib/oe.py~urllib.request.urlopen(url, timeout=URL_SILENT)~urllib.request.urlopen(url)
now-and-then~resources/lib/oe.py~if time.monotonic() > end or xbmcm.abortRequested():~if xbmcm.abortRequested():
half-of-it~resources/lib/oe.py~            if getattr(response, 'length', None):~            if False:
only-some-errors~resources/lib/oe.py~URL_ERRORS = (OSError, http.client.HTTPException, ValueError)~URL_ERRORS = (OSError,)
download-for-ever~resources/lib/oe.py~safe=':/'), timeout=URL_SILENT)~safe=':/'))
half-a-download~resources/lib/oe.py~if size and local_file.tell() != size:~if False:
it-stays-there~resources/lib/oe.py~        if not whole and os.path.exists(destination):~        if False:
refused~resources/lib/oe.py~refused = isinstance(err, urllib.error.HTTPError)~refused = False
time-zone-for-ever~resources/lib/timezone.py~urlopen(url, timeout=10)~urlopen(url)
asks-after-the-end~resources/lib/modules/updates.py~                updates.check_updates_v2()~                oe.dictModules['updates'].check_updates_v2(); oe.dictModules['updates']
looks-after-the-end~resources/lib/modules/updates.py~                    updates.hades_look_at_placed()~                    oe.dictModules['updates'].hades_look_at_placed()
EOF
}

# (3.1.1) the file of the settings add-on (settings_file_test.py)
stage_settingsfile() {
  addon_part settingsfile settings_file_test.py 9999-24 "$RG_W/settingsfile/work" <<'EOF'
over-itself~resources/lib/hades_keep.py~        os.replace(part, path)~        raise OSError(1, 'over itself')
not-on-the-disk~resources/lib/hades_keep.py~        _beside(path, part, data)~        kept, os.fsync = os.fsync, int; _beside(path, part, data); os.fsync = kept
no-copy~resources/lib/hades_keep.py~        if before is not None and whole(before):~        if False:
over-the-copy-too~resources/lib/hades_keep.py~        if before is not None and whole(before):~        if before is not None:
a-disk-that-fails~resources/lib/hades_keep.py~        if e.errno == errno.EIO or not os.path.isfile(path):~        if not os.path.isfile(path):
its-copy-is-itself~resources/lib/hades_keep.py~    if os.path.exists(good) and os.path.samefile(path, good):~    if False:
a-full-disk~resources/lib/hades_keep.py~                if e.errno in NO_ROOM:~                if False:
other-permissions~resources/lib/hades_keep.py~            os.fchmod(fd, st.st_mode & 0o7777)~            pass
damaged-deleted~resources/lib/oe.py~    name = os.path.basename(hades_keep.set_aside(configFile))~    name = 'none'; os.remove(configFile)
without-its-copy~resources/lib/oe.py~    xml_conf = parse_config(good) if good else None~    xml_conf = None
of-something-else~resources/lib/oe.py~    return xml_conf if xml_conf.documentElement.tagName == 'libreelec' else None~    return xml_conf
all-at-once~resources/lib/oe.py~conf_lock = threading.RLock()~conf_lock = __import__('contextlib').nullcontext()
not-said~resources/lib/oe.py~    xbmcDialog.notification(xbmc.getLocalizedString(66451~    str(xbmc.getLocalizedString(66451
EOF
}

# (3.0) the explanation of the row that is chosen in the settings add-on (settings_help_test.py, with stand-ins for Kodi),
# and the same without 9969
stage_settingshelp() {
  local L v S=$RG_W/settingshelp
  rg_fresh $S/src
  addon_of_recipe $S/src settings-help || return 1
  L=$RG_W/logs/settings-help.log
  rg_log "$L" python3 -IB "$HERE/settings_help_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item settings-help "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9969 $S/without; then
    L=$RG_W/logs/settings-help.without-9969.log
    rg_log "$L" python3 -IB "$HERE/settings_help_test.py" $S/without
    v=$(rg_fails "$L" 12 '^FAIL: ')
    rg_item settings-help.without-9969 "$(rg_say "$v")" "$(rg_rest "$v")"
  else rg_item settings-help.without-9969 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (2.0) the firewall of the settings add-on when its service failed (firewall_settings_test.py, with stand-ins for
# Kodi), and the same without 9881
stage_firewallsettings() {
  local L v S=$RG_W/firewallsettings
  rg_fresh $S/src
  addon_of_recipe $S/src firewall-settings || return 1
  L=$RG_W/logs/firewall-settings.log
  rg_log "$L" python3 -I "$HERE/firewall_settings_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item firewall-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9881 $S/without; then
    L=$RG_W/logs/firewall-settings.without-9881.log
    rg_log "$L" python3 -I "$HERE/firewall_settings_test.py" $S/without
    [ "$(rg_exit $L)" != 0 ] && rg_item firewall-settings.without-9881 PASSED "it fails without 9881: $(rg_last $L | cut -c1-120)" ||
      rg_item firewall-settings.without-9881 FAILED "it passes without 9881"
  else rg_item firewall-settings.without-9881 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (2.0) write access to an internal partition in the settings add-on (internal_write_settings_test.py, with stand-ins
# for Kodi, and internal-mount of the tree for where it leaves why a partition is read-only), and the same without 9540
stage_internalwrite() {
  local L v T=$RG_W/le-internalwrite S=$RG_W/internalwrite IM=packages/sysutils/udevil/scripts/internal-mount
  rg_le_tree "$T" $IM
  rg_fresh $S/src
  if [ ! -f "$T/$IM" ]; then
    rg_item internal-write-settings FAILED "no internal-mount at $REGRESS_LE_REF"; return 1
  fi
  addon_of_recipe $S/src internal-write-settings || return 1
  L=$RG_W/logs/internal-write-settings.log
  rg_log "$L" python3 -I "$HERE/internal_write_settings_test.py" $S/src "$T/$IM"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item internal-write-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  if addon_without $S/src 9540 $S/without; then
    L=$RG_W/logs/internal-write-settings.without-9540.log
    rg_log "$L" python3 -I "$HERE/internal_write_settings_test.py" $S/without "$T/$IM"
    [ "$(rg_exit $L)" != 0 ] && rg_item internal-write-settings.without-9540 PASSED "it fails without 9540: $(rg_last $L | cut -c1-120)" ||
      rg_item internal-write-settings.without-9540 FAILED "it passes without 9540"
  else rg_item internal-write-settings.without-9540 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (2.0) the seal in the settings add-on (seal_settings_test.py, with stand-ins for Kodi, the init of the tree for the
# requests it takes and the results it leaves, and its patches of Linux for the words of a refused firmware and of a
# copy of the drive), the same without 9791 (only the checks of a reset that could not be made fail), without 9790
# (only those of the copies, and of the reset, which 9791 adds after it), without 9740 (only those of the firmware and
# of the patches after it) and without 9611
stage_sealsettings() {
  local L v n f m T=$RG_W/le-sealsettings S=$RG_W/sealsettings I=packages/sysutils/busybox/scripts/init
  local K=projects/Generic/patches/linux/x86
  rg_le_tree "$T" $I $K $HADES_VERITY
  rg_fresh $S/src
  if [ ! -f "$T/$I" ] || [ ! -d "$T/$K" ]; then
    rg_item seal-settings FAILED "no init or no patches of Linux at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/seal-settings.log
  verity_here "$T" "$T/hades-verity" || { rg_item seal-settings FAILED "hades-verity does not compile"; return 1; }
  addon_of_recipe $S/src seal-settings || return 1
  L=$RG_W/logs/seal-settings.log
  rg_log "$L" python3 -I -B "$HERE/seal_settings_test.py" $S/src "$T/$I" "$T/$K" "$T/hades-verity"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item seal-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in O1 O2 O3 O4 O5 O6 O7 O8 O9 O10 O11 O12 O13; do
    if grep -a -q "^ok:   mutation $m caught" "$L"; then rg_item seal-settings.mut.$m PASSED "it fails as it must"
    else rg_item seal-settings.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  if addon_without $S/src 9911 $S/without; then
    L=$RG_W/logs/seal-settings.without-9911.log
    rg_log "$L" python3 -I -B "$HERE/seal_settings_test.py" $S/without "$T/$I" "$T/$K" "$T/hades-verity"
    n=$(grep -c '^FAIL: ' $L); f=$(grep -c '^FAIL: others: ' $L)
    [ "$(rg_exit $L)" != 0 ] && [ "$n" -gt 0 ] && [ "$f" = "$n" ] &&
      rg_item seal-settings.without-9911 PASSED "it fails without 9911, in the checks of the other systems only: $n" ||
      rg_item seal-settings.without-9911 FAILED "exit $(rg_exit $L), $n failed checks, $f of them of the other systems"
  else rg_item seal-settings.without-9911 FAILED "it does not reverse"; fi
  rg_rm $S/without
  if addon_without $S/src 9791 $S/without; then
    L=$RG_W/logs/seal-settings.without-9791.log
    rg_log "$L" python3 -I -B "$HERE/seal_settings_test.py" $S/without "$T/$I" "$T/$K" "$T/hades-verity"
    n=$(grep -c '^FAIL: ' $L); f=$(grep -c -E '^FAIL: (reset|others): ' $L); v=$(grep -c '^FAIL: reset: ' $L)
    [ "$(rg_exit $L)" != 0 ] && [ "$v" -gt 0 ] && [ "$f" = "$n" ] &&
      rg_item seal-settings.without-9791 PASSED "it fails without 9791, in the checks of the reset ($v) and of what came after it only: $n" ||
      rg_item seal-settings.without-9791 FAILED "exit $(rg_exit $L), $n failed checks, $f of them of the reset or later, $v of the reset"
  else rg_item seal-settings.without-9791 FAILED "it does not reverse"; fi
  rg_rm $S/without
  if addon_without $S/src 9790 $S/without; then
    L=$RG_W/logs/seal-settings.without-9790.log
    rg_log "$L" python3 -I -B "$HERE/seal_settings_test.py" $S/without "$T/$I" "$T/$K" "$T/hades-verity"
    n=$(grep -c '^FAIL: ' $L); f=$(grep -c -E '^FAIL: (copies|reset|others): ' $L); v=$(grep -c '^FAIL: copies: ' $L)
    [ "$(rg_exit $L)" != 0 ] && [ "$v" -gt 0 ] && [ "$f" = "$n" ] &&
      rg_item seal-settings.without-9790 PASSED "it fails without 9790, in the checks of the copies ($v) and of what came after them only: $n" ||
      rg_item seal-settings.without-9790 FAILED "exit $(rg_exit $L), $n failed checks, $f of them of the copies or later, $v of the copies"
  else rg_item seal-settings.without-9790 FAILED "it does not reverse"; fi
  rg_rm $S/without
  if addon_without $S/src 9740 $S/without; then
    L=$RG_W/logs/seal-settings.without-9740.log
    rg_log "$L" python3 -I -B "$HERE/seal_settings_test.py" $S/without "$T/$I" "$T/$K" "$T/hades-verity"
    n=$(grep -c '^FAIL: ' $L); f=$(grep -c -E '^FAIL: (firmware|copies|reset|others): ' $L); v=$(grep -c '^FAIL: firmware: ' $L)
    [ "$(rg_exit $L)" != 0 ] && [ "$v" -gt 0 ] && [ "$f" = "$n" ] &&
      rg_item seal-settings.without-9740 PASSED "it fails without 9740, in the checks of the firmware ($v) and of what came after them only: $n" ||
      rg_item seal-settings.without-9740 FAILED "exit $(rg_exit $L), $n failed checks, $f of them of the firmware or later, $v of the firmware"
  else rg_item seal-settings.without-9740 FAILED "it does not reverse"; fi
  rg_rm $S/without
  if addon_without $S/src 9611 $S/without; then
    L=$RG_W/logs/seal-settings.without-9611.log
    rg_log "$L" python3 -I -B "$HERE/seal_settings_test.py" $S/without "$T/$I" "$T/$K" "$T/hades-verity"
    [ "$(rg_exit $L)" != 0 ] && rg_item seal-settings.without-9611 PASSED "it fails without 9611: $(rg_last $L | cut -c1-120)" ||
      rg_item seal-settings.without-9611 FAILED "it passes without 9611"
  else rg_item seal-settings.without-9611 FAILED "it does not reverse"; fi
  rg_rm $S/without
}

# (2.0, D5) what the entry of the boot menus that shows the internal disks says of itself (menu_label_test.sh, with the
# busybox of the image), and each of its 27 mutations
stage_menulabel() {
  local bb L v m T=$RG_W/le-menulabel ID=packages/sysutils/busybox/scripts/internal-disks
  local KL=packages/sysutils/hades-diag/scripts/kernel-line.sh
  bb=$(busybox_of_image)
  rg_le_tree "$T" $ID $KL
  if [ -z "$bb" ] || [ ! -f "$T/$ID" ] || [ ! -f "$T/$KL" ] || [ ! -f "$MN/today/EFI_BOOT_grub.cfg" ] ||
     [ ! -d "$MN/menus-older-text" ]; then
    rg_item menu-label FAILED "no busybox of the image, no internal-disks or kernel-line.sh at $REGRESS_LE_REF, or no menus (stage menus)"
    return 1
  fi
  L=$RG_W/logs/menu-label.log
  rg_log "$L" bash "$HERE/menu_label_test.sh" "$bb" "$T/$ID" "$MN/today" "$MN/menus-older-look" "$MN/menus-older-text" \
    "$RG_W/menu-label" "$T/$KL"
  v=$(rg_pass "$L" '^menu-label: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item menu-label "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M7 M8 M9 M10 M11 M12 M13 M14 M15 M16 M17 M18 M19 M20 M21 M22 M23 M24 K1 K2 K3; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item menu-label.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item menu-label.mut.$m FAILED "$(grep -a -m1 "MUTATION $m" "$L" || echo 'no line of it')"; fi
  done
}

stage_targetgen() {
  local bb old=${REGRESS_LE_OLD:-v1.0} T=$RG_W/le-targetgen O=$RG_W/le-targetgen-old L v
  local G=packages/sysutils/busybox/scripts/libreelec-target-generator
  bb=$(busybox_of_image)
  if [ -z "$bb" ] || ! git -C "$REGRESS_LE_GIT" rev-parse --verify -q "$old^{commit}" > /dev/null; then
    rg_item target-generator FAILED "no busybox of the image or no ref $old"
    rg_item target-generator.old FAILED "the same"; return 1
  fi
  rg_le_tree "$T" $G
  rg_fresh "$O"
  git -C "$REGRESS_LE_GIT" archive "$old" $G | tar -x -C "$O"
  L=$RG_W/logs/target-generator.log
  rg_log "$L" bash "$HERE/target_generator_test.sh" "$bb" "$T/$G" "$RG_W/target-generator"
  v=$(rg_pass "$L" '^target-generator: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item target-generator "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/target-generator-old.log
  rg_log "$L" bash "$HERE/target_generator_test.sh" "$bb" "$O/$G" "$RG_W/target-generator-old"
  v=$(rg_fails "$L" 2 '^FAIL ')
  rg_item target-generator.old "$(rg_say "$v")" "$(rg_rest "$v") (the generator of $old)"
}

# (2.0) the restore of a backup reads it through before anything is changed (restore_filter_test.py), and each of its
# 8 mutations; the backup of Hades and the stores of discs (LibreELEC-settings-9720), and its 2 mutations
stage_restorefilter() {
  local L v m T=$RG_W/le-restorefilter B=packages/mediacenter/LibreELEC-settings/scripts/backup-restore
  local P=packages/mediacenter/LibreELEC-settings E=$RG_W/restore-filter-le ver sha tb A=$RG_W/restore-filter-addon want
  rg_le_tree "$T" $B
  if [ ! -f "$T/$B" ]; then
    rg_item restore-filter FAILED "no backup-restore at $REGRESS_LE_REF"; return 1
  fi
  # (LibreELEC's own backup: system.py of the archive of the recipe, without the patches of Hades)
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz")
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$sha" ]; then
    rg_item restore-filter FAILED "no LibreELEC-settings-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1
  fi
  rg_fresh "$E"
  tar -xzf "$tb" -C "$E" --strip-components=1 --wildcards '*/resources/lib/modules/system.py'
  rg_fresh "$RG_W/restore-filter" "$A"
  # (2.0: the add-on of the recipe with its patches, for the backup of Hades)
  addon_of_recipe "$A" restore-filter || return 1
  L=$RG_W/logs/restore-filter.log
  rg_log "$L" python3 -I "$HERE/restore_filter_test.py" "$T/$B" "$RG_W/restore-filter" "$E/resources/lib/modules/system.py" "$A"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item restore-filter "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in M1 M2 M3 M4 M5 M6 M7 M8 M9 M10 M11 M12 M13 M14 M15 M16 M17 M18 M19 M20 M21 M22 M23; do
    if grep -a -q "^ok: mutation $m " "$L"; then rg_item restore-filter.mut.$m PASSED "$(grep -a -m1 "^ok: mutation $m " "$L" | cut -c5-150)"
    else rg_item restore-filter.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  # (2.0) the add-on without LibreELEC-settings-9720, and with BACKUP_SKIP of hades_update.py short of the BD-Live store
  for m in without-9720 skip-short; do
    case $m in
      without-9720) want='^FAIL: the backup of Hades: '
        addon_without "$A" 9720 "$A-$m" ;;
      skip-short) want='^FAIL: the copies before an update and a restore '
        rg_fresh "$A-$m" && cp -a "$A/." "$A-$m/" &&
          grep -q "'/storage/.cache/hades-bdlive/buda.img', " "$A-$m/resources/lib/hades_update.py" &&
          sed -i "s|'/storage/.cache/hades-bdlive/buda.img', ||" "$A-$m/resources/lib/hades_update.py" ;;
    esac || { rg_item restore-filter.mut.$m FAILED "the add-on of the mutation could not be made"; continue; }
    L=$RG_W/logs/restore-filter.$m.log
    rg_fresh "$RG_W/restore-filter"
    rg_log "$L" python3 -I "$HERE/restore_filter_test.py" "$T/$B" "$RG_W/restore-filter" "$E/resources/lib/modules/system.py" "$A-$m"
    if [ "$(rg_exit $L)" != 0 ] && grep -a -q "$want" "$L"; then
      rg_item restore-filter.mut.$m PASSED "it fails as it must: $(grep -a -m1 "$want" "$L" | cut -c1-150)"
    else rg_item restore-filter.mut.$m FAILED "it does not fail its check: $(rg_last $L)"; fi
  done
  rg_rm "$RG_W/restore-filter" "$E" "$A" "$A.le" "$A-without-9720" "$A-skip-short"
}

# (2.0) the old copies of the key of Secure Boot where no file reads them (key_copies_test.py), and its mutations
stage_keycopies() {
  local L v m T=$RG_W/le-keycopies K=projects/Generic/filesystem/usr/lib/libreelec/hades-key-copies
  rg_le_tree "$T" $K
  if [ ! -f "$T/$K" ]; then
    rg_item key-copies FAILED "no hades-key-copies at $REGRESS_LE_REF"; return 1
  fi
  rg_fresh "$RG_W/key-copies"
  L=$RG_W/logs/key-copies.log
  rg_log "$L" python3 -I "$HERE/key_copies_test.py" "$T/$K" "$RG_W/key-copies"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item key-copies "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in K1 K2 K3 K4 K5 K6 K7 K8 K9 K10; do
    if grep -a -q "^ok: mutation $m " "$L"; then rg_item key-copies.mut.$m PASSED "$(grep -a -m1 "^ok: mutation $m " "$L" | cut -c5-150)"
    else rg_item key-copies.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/key-copies" "$T"
}

# (2.0) the yes of a person at the computer before the seal: hades-confirm and its texts (confirm_test.py), what the init
# counts of the attempts (confirm_init_test.sh), and their mutations
stage_confirm() {
  local bb L v m S=$RG_W/confirm T=$RG_W/le-confirm I=packages/sysutils/busybox/scripts/init
  local C=projects/Generic/filesystem/usr/lib/libreelec/hades-confirm F=packages/sysutils/busybox/scripts/functions
  # (the busybox of the initramfs, which runs the init: it has fewer applets and options than the system's)
  bb=${REGRESS_LE_BUILD:-}/initramfs/usr/bin/busybox
  rg_le_tree "$T" $C $I $F $HADES_VERITY
  if [ ! -x "$bb" ] || [ ! -f "$T/$C" ] || [ ! -f "$T/$I" ]; then
    rg_item confirm FAILED "no busybox of the initramfs, or no hades-confirm or init at $REGRESS_LE_REF"; return 1
  fi
  rg_fresh $S/src
  addon_of_recipe $S/src confirm || return 1
  L=$RG_W/logs/confirm.log
  rg_log "$L" python3 -I "$HERE/confirm_test.py" "$T/$C" $S/src "$T/$I" $S/work
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item confirm "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in P1 P2 P3 P4 P5 P6 P7 P8 P9 P10 P11 P12 P13 P14 P15 P16 P17 P18 P19 P20 P21 P22 P23 P24 P25 P26 P27 P28 P29 K1 K2 K3 K4 K5 K6 F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12 F13; do
    if grep -a -q "^ok: mutation $m " "$L"; then rg_item confirm.mut.$m PASSED "$(grep -a -m1 "^ok: mutation $m " "$L" | cut -c5-150)"
    else rg_item confirm.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  if addon_without $S/src 9613 $S/without; then
    L=$RG_W/logs/confirm.without-9613.log
    rg_log "$L" python3 -I "$HERE/confirm_test.py" "$T/$C" $S/without "$T/$I" $S/work
    [ "$(rg_exit $L)" != 0 ] && rg_item confirm.without-9613 PASSED "it fails without 9613: $(grep -a -c '^FAIL' $L) checks" ||
      rg_item confirm.without-9613 FAILED "it passes without 9613"
  else rg_item confirm.without-9613 FAILED "it does not reverse"; fi
  if addon_without $S/src 9798 $S/without; then
    L=$RG_W/logs/confirm.without-9798.log
    rg_log "$L" python3 -I "$HERE/confirm_test.py" "$T/$C" $S/without "$T/$I" $S/work
    [ "$(rg_exit $L)" != 0 ] && rg_item confirm.without-9798 PASSED "it fails without 9798: $(grep -a -c '^FAIL' $L) checks" ||
      rg_item confirm.without-9798 FAILED "it passes without 9798"
  else rg_item confirm.without-9798 FAILED "it does not reverse"; fi
  L=$RG_W/logs/confirm-init.log
  verity_here "$T" $S/hades-verity || { rg_item confirm-init FAILED "hades-verity does not compile"; return 1; }
  rg_log "$L" bash "$HERE/confirm_init_test.sh" "$bb" "$T/$I" $S/init $S/hades-verity "$T/$F"
  v=$(rg_pass "$L" '^confirm-init: [1-9][0-9]* checks passed, 0 failed$' '^FAIL |^MUTATION ')
  rg_item confirm-init "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in M1 M2 M3 M4 M5 M6 M8 M9 M10 M11 M12 M13 M14 M16 M17 M18 M19 M20 L1 L2; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item confirm-init.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item confirm-init.mut.$m FAILED "$(grep -a -m1 "MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm $S
}

# (2.0) what the init decides before the seal from the boot partition and the storage (seal_init_test.sh), on the
# menus of scripts/mkimage of the tree and of older images, and its mutations
stage_sealinit() {
  local bb L v m kl S=$RG_W/sealinit T=$RG_W/le-sealinit I=packages/sysutils/busybox/scripts/init
  local LT=$RG_W/le-sealinit
  bb=${REGRESS_LE_BUILD:-}/initramfs/usr/bin/busybox
  rg_le_tree "$T" $I scripts/mkimage projects/Generic/linux/linux.x86_64.conf $HADES_VERITY
  kl=$(sed -n 's/^CONFIG_CMDLINE="\(.*\)"$/\1/p' "$T/projects/Generic/linux/linux.x86_64.conf")
  if [ ! -x "$bb" ] || [ ! -f "$T/$I" ] || [ -z "$kl" ]; then
    rg_item sealinit FAILED "no busybox of the initramfs, or no init or CONFIG_CMDLINE at $REGRESS_LE_REF"; return 1
  fi
  rg_fresh $S/menus
  verity_here "$T" $S/hades-verity || { rg_item sealinit FAILED "hades-verity does not compile"; return 1; }
  if ! menus_of_mkimage $S/menus/today > $S/menus.log 2>&1; then
    rg_item sealinit FAILED "the menus of scripts/mkimage: $(tail -n 1 $S/menus.log)"; return 1
  fi
  cp -a "$HERE/ref/menus-older-look" "$HERE/ref/menus-older-text" $S/menus/
  L=$RG_W/logs/sealinit.log
  rg_log "$L" bash "$HERE/seal_init_test.sh" "$bb" "$T/$I" $S/work $S/hades-verity "$kl" $S/menus/today $S/menus/menus-older-look \
    $S/menus/menus-older-text
  v=$(rg_pass "$L" '^seal-init: [0-9]+ checks passed, 0 failed$' '^FAIL |^MUTATION ')
  rg_item sealinit "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(seq 1 89); do
    if grep -a -q "^mutation M$m caught" "$L"; then rg_item sealinit.mut.M$m PASSED "$(grep -a -m1 "^mutation M$m caught" "$L" | cut -c1-150)"
    else rg_item sealinit.mut.M$m FAILED "$(grep -a -m1 "MUTATION M$m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm $S "$T"
}

# (2.0) the fonts of the theme of GRUB are what make-boot-theme.py makes of their sources (boot_fonts_test.py)
stage_bootfonts() {
  local L v T=$RG_W/le-bootfonts O=$RG_W/bootfonts P=packages/x11/font/liberation-fonts-ttf ver sha tb
  if ! python3 -I -c 'import PIL, numpy' 2> /dev/null; then
    rg_item boot-fonts NOT-RUN "no Pillow or NumPy in the Python of the host"; return 0
  fi
  rg_le_tree "$T" packages/tools/grub/theme packages/mediacenter/kodi/brand/src
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source liberation-fonts-ttf "liberation-fonts-ttf-$ver.tar.gz")
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$sha" ]; then
    rg_item boot-fonts FAILED "no liberation-fonts-ttf-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1
  fi
  rg_fresh "$O/lib"
  tar -xzf "$tb" -C "$O/lib" --strip-components=1
  L=$RG_W/logs/boot-fonts.log
  rg_log "$L" python3 -I "$HERE/boot_fonts_test.py" "$T" "$O/lib" "$O/work"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item boot-fonts "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok; $(grep -c '^ok: mutation' $L) of 4 mutations caught)"
  rg_rm "$O" "$T"
}

stage_factoryreset() {
  local bb L v F=packages/mediacenter/LibreELEC-settings/scripts/factory-reset
  bb=$(busybox_of_image)
  rg_le_tree "$RG_W/le-reset" "$F"
  if [ -z "$bb" ] || [ ! -f "$RG_W/le-reset/$F" ]; then
    rg_item factory-reset FAILED "no busybox of the image, or no factory-reset at $REGRESS_LE_REF"
    rg_item factory-reset.first-found FAILED "no busybox of the image"; return 1
  fi
  L=$RG_W/logs/factory-reset.log
  rg_log "$L" bash "$HERE/factory_reset_test.sh" "$bb" "$RG_W/le-reset/$F" "$RG_W/factory-reset"
  v=$(rg_pass "$L" '^factory-reset: [1-9][0-9]* checks passed, 0 failed$' '^FAIL |^MUTATION ')
  rg_item factory-reset "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(seq 1 10); do
    if grep -a -q "^mutation R$m caught" "$L"; then rg_item factory-reset.mut.R$m PASSED "$(grep -a -m1 "^mutation R$m caught" "$L" | cut -c1-150)"
    else rg_item factory-reset.mut.R$m FAILED "$(grep -a -m1 "MUTATION R$m " "$L" || echo 'no line of it')"; fi
  done
  # (the choice of before: the first partition that blkid gives for the identifier)
  sed 's|target="$(mounted_storage)"|target="$(blkid -U x)"|' "$RG_W/le-reset/$F" > "$RG_W/factory-reset-first-found"
  L=$RG_W/logs/factory-reset-first-found.log
  rg_log "$L" bash "$HERE/factory_reset_test.sh" "$bb" "$RG_W/factory-reset-first-found" "$RG_W/factory-reset"
  v=$(rg_fails "$L" 2 '^FAIL ')
  rg_item factory-reset.first-found "$(rg_say "$v")" "$(rg_rest "$v")"
}

# (2.0) the secret of the drive when the first start makes the storage again (fs_resize_test.sh), and its mutations
stage_fsresize() {
  local bb L v m F=packages/sysutils/busybox/scripts/fs-resize
  bb=$(busybox_of_image)
  rg_le_tree "$RG_W/le-fsresize" "$F" "${F%/*}/hades-first-setup"
  if [ -z "$bb" ] || [ ! -f "$RG_W/le-fsresize/$F" ]; then
    rg_item fs-resize FAILED "no busybox of the image, or no fs-resize at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/fs-resize.log
  rg_log "$L" bash "$HERE/fs_resize_test.sh" "$bb" "$RG_W/le-fsresize/$F" "$RG_W/fs-resize"
  v=$(rg_pass "$L" '^fs-resize: [1-9][0-9]* checks passed, 0 failed$' '^FAIL |^MUTATION ')
  rg_item fs-resize "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in F{1..15} S{1..9}; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item fs-resize.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item fs-resize.mut.$m FAILED "$(grep -a -m1 "MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
}

# (2.0) a new Secure Boot key in place of one made before 2.0 (sb_renew_test.py) and what the init does with the key of
# the computer (sb_init_test.sh), and their mutations
stage_sbrenew() {
  local bb L v m S=$RG_W/sbrenew T=$RG_W/le-sbrenew I=packages/sysutils/busybox/scripts/init
  local P=packages/sysutils/hades-secureboot/scripts V=tools/hades-installer/TestVectors.cs
  # (the busybox of the initramfs, which runs the init: it has fewer applets than the system's, and no rmdir)
  bb=${REGRESS_LE_BUILD:-}/initramfs/usr/bin/busybox
  rg_le_tree "$T" $P $V $I
  if [ ! -x "$bb" ] || [ ! -f "$T/$P/hades-sb-renew" ] || [ ! -f "$T/$V" ] || [ ! -f "$T/$I" ]; then
    rg_item sb-renew FAILED "no busybox of the initramfs, or no hades-sb-renew, TestVectors.cs or init at $REGRESS_LE_REF"
    return 1
  fi
  rg_fresh $S
  L=$RG_W/logs/sb-renew.log
  rg_log "$L" python3 -I "$HERE/sb_renew_test.py" "$T/$P" "$T/$V" $S/renew
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item sb-renew "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in R1 R2 R3 R4 R5 R6 R7 R8 R9 R10 R11 R12 R13 R14 R15 R16 R17 R18 R19 R20 R21 R22 R23 R24 R25 R26 S1 S2 S3 S4 S5; do
    if grep -a -q "^ok: mutation $m caught" "$L"; then rg_item sb-renew.mut.$m PASSED "it fails as it must"
    else rg_item sb-renew.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  L=$RG_W/logs/sb-init.log
  rg_log "$L" bash "$HERE/sb_init_test.sh" "$bb" "$T/$I" "$T/$P/hades-sb-sign" $S/init
  v=$(rg_pass "$L" '^sb-init: [1-9][0-9]* checks passed, 0 failed$' '^  FAIL |^MUTATION ')
  rg_item sb-init "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(printf 'I%s ' $(seq 1 28)) $(printf 'T%s ' $(seq 1 20)); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item sb-init.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item sb-init.mut.$m FAILED "$(grep -a -m1 "MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm $S "$T"
}

# (3.0) the Secure Boot key of the computer kept in its TPM: the program that talks to the TPM (tpm_test.py) and the renewal
# with it (tpm_renew_test.py), the gate of the kernel (tpm_gate_test.py, which needs no TPM), and their mutations
stage_tpmkey() {
  local L v m t n k S=$RG_W/tpmkey T=$RG_W/le-tpmkey P=packages/sysutils/hades-secureboot/scripts V=tools/hades-installer/TestVectors.cs
  local C=$HADES_VERITY/hades-tpm.c K=projects/Generic/patches/linux/x86
  rg_le_tree "$T" $P $V $HADES_VERITY $K
  K=$(ls "$T/$K"/linux-9846-*.patch 2>/dev/null)
  if [ ! -f "$T/$C" ] || [ ! -f "$K" ] || [ ! -f "$T/$V" ] || [ ! -f "$T/$P/hades-sb-renew" ]; then
    rg_item tpm-key FAILED "no hades-tpm.c, linux-9846, TestVectors.cs or hades-sb-renew at $REGRESS_LE_REF"; return 1
  fi
  rg_fresh $S
  for t in gate key renew; do
    L=$RG_W/logs/tpm-$t.log
    if [ $t != gate ] && ! { command -v swtpm && command -v swtpm_setup; } >/dev/null; then rg_item tpm-$t NOT-RUN "no swtpm on the host"; continue; fi
    case $t in
      gate) rg_log "$L" python3 -I -B "$HERE/tpm_gate_test.py" "$K" $S/gate; n=G k=11 ;;
      key) rg_log "$L" python3 -I -B "$HERE/tpm_test.py" "$T/$C" "$K" $S/key; n=P k=17 ;;
      renew) rg_log "$L" python3 -B "$HERE/tpm_renew_test.py" "$T/$P" "$T/$V" "$T/$C" $S/renew; n=N k=14 ;;
    esac
    v=$(rg_pass "$L" '^ALL PASSED')
    rg_item tpm-$t "$(rg_say "$v")" "$(rg_rest "$v") ($(rg_last $L | cut -c1-100))"
    for m in $(printf "$n%s " $(seq 1 $k)); do
      if grep -a -q "^mutation $m caught" "$L"; then rg_item tpm-$t.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
      else rg_item tpm-$t.mut.$m FAILED "$(grep -a -m1 "MUTATION $m " "$L" || echo 'no line of it')"; fi
    done
  done
  rg_rm $S "$T"
}

# (2.0) the Secure Boot key in the LibreELEC settings add-on (LibreELEC-settings-9795, sbkey_settings_test.py), its
# mutations, and the same with 9795 reversed, which must fail
stage_sbkeysettings() {
  local L v m S=$RG_W/sbkeysettings T=$RG_W/le-sbkeysettings I=packages/sysutils/busybox/scripts/init
  local P=packages/sysutils/hades-secureboot/scripts/hades-sb-renew
  rg_le_tree "$T" $I $P $HADES_VERITY
  rg_fresh $S/src
  if [ ! -f "$T/$I" ] || [ ! -f "$T/$P" ]; then
    rg_item sbkey-settings FAILED "no init or no hades-sb-renew at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/sbkey-settings.log
  verity_here "$T" "$T/hades-verity" || { rg_item sbkey-settings FAILED "hades-verity does not compile"; return 1; }
  addon_of_recipe $S/src sbkey-settings || return 1
  L=$RG_W/logs/sbkey-settings.log
  rg_log "$L" python3 -I -B "$HERE/sbkey_settings_test.py" $S/src "$T/$I" "$T/$P" "$T/hades-verity"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item sbkey-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in M1 M2 M3 M4 M5 M6 M7 T1 T2 T3 T4 T5 T6 T7 T8 T9 T10 T11 T12 T13 T14 T15; do
    if grep -a -q "^ok:   mutation $m caught" "$L"; then rg_item sbkey-settings.mut.$m PASSED "it fails as it must"
    else rg_item sbkey-settings.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  for m in 9955 9795; do
    if addon_without $S/src $m $S/without; then
      L=$RG_W/logs/sbkey-settings.without-$m.log
      rg_log "$L" python3 -I -B "$HERE/sbkey_settings_test.py" $S/without "$T/$I" "$T/$P" "$T/hades-verity"
      [ "$(rg_exit $L)" != 0 ] && rg_item sbkey-settings.without-$m PASSED "it fails without $m: $(rg_last $L | cut -c1-120)" ||
        rg_item sbkey-settings.without-$m FAILED "it passes without $m"
    else rg_item sbkey-settings.without-$m FAILED "it does not reverse"; fi
  done
  rg_rm $S "$T"
}

# (2.0) the free clusters of the boot partition written over with zeros (flash_clear_test.py), and its mutations
stage_flashclear() {
  local L v m T=$RG_W/le-flashclear K=projects/Generic/filesystem/usr/lib/libreelec/hades-flash-clear
  rg_le_tree "$T" $K
  if [ ! -f "$T/$K" ] || [ ! -x "${REGRESS_LE_BUILD:-}/toolchain/sbin/mkfs.fat" ]; then
    rg_item flash-clear FAILED "no hades-flash-clear at $REGRESS_LE_REF, or no dosfstools in the toolchain of the build folder"
    return 1
  fi
  L=$RG_W/logs/flash-clear.log
  rg_log "$L" python3 -I "$HERE/flash_clear_test.py" "$T/$K" "$REGRESS_LE_BUILD/toolchain" "$RG_W/flash-clear"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item flash-clear "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12 F13 F14; do
    if grep -a -q "^ok: mutation $m " "$L"; then rg_item flash-clear.mut.$m PASSED "$(grep -a -m1 "^ok: mutation $m " "$L" | cut -c5-150)"
    else rg_item flash-clear.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/flash-clear" "$T"
}

# (2.0) the kernel of before that an update leaves behind, with Secure Boot (sb_roll_test.sh), and its mutations
stage_sbroll() {
  local bb pe L v m T=$RG_W/le-sbroll I=packages/sysutils/busybox/scripts/init
  local S=packages/sysutils/hades-secureboot/scripts/hades-sb-sign
  bb=${REGRESS_LE_BUILD:-}/initramfs/usr/bin/busybox
  pe=$(ls "${REGRESS_LE_BUILD:-}"/install_pkg/grub-*/usr/share/grub/bootx64.efi 2> /dev/null | sort | tail -n 1)
  rg_le_tree "$T" $I $S
  if [ ! -x "$bb" ] || [ -z "$pe" ] || [ ! -f "$T/$I" ] || [ ! -f "$T/$S" ]; then
    rg_item sb-roll FAILED "no busybox of the initramfs or GRUB in the build folder, or no init or hades-sb-sign at $REGRESS_LE_REF"
    return 1
  fi
  L=$RG_W/logs/sb-roll.log
  rg_log "$L" bash "$HERE/sb_roll_test.sh" "$bb" "$T/$I" "$T/$S" "$pe" "$RG_W/sb-roll"
  v=$(rg_pass "$L" '^sb-roll: [0-9]+ checks passed, 0 failed$' '^FAIL |^MUTATION ')
  rg_item sb-roll "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(seq 1 26); do
    if grep -a -q "^mutation M$m caught" "$L"; then rg_item sb-roll.mut.M$m PASSED "$(grep -a -m1 "^mutation M$m caught" "$L" | cut -c1-150)"
    else rg_item sb-roll.mut.M$m FAILED "$(grep -a -m1 "MUTATION M$m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/sb-roll" "$T"
}

# (3.0) whether the kernel of another build says that it stays closed with Secure Boot (hades-sb-sign closed)
stage_sbclosed() {
  local k L v m T=$RG_W/le-sbclosed S=packages/sysutils/hades-secureboot/scripts/hades-sb-sign
  k=$(ls "${REGRESS_LE_BUILD:-}"/build/linux-*/arch/x86/boot/bzImage 2> /dev/null | sort | tail -n 1)
  rg_le_tree "$T" $S
  if [ -z "$k" ] || [ ! -f "$T/$S" ]; then
    rg_item sb-closed FAILED "no kernel in the build folder, or no hades-sb-sign at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/sb-closed.log
  rg_log "$L" python3 -I "$HERE/sb_closed_test.py" "$T/$S" "$RG_W/sb-closed" "$k"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item sb-closed "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) ok)"
  for m in X1 X2 X3 X4 X5; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item sb-closed.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item sb-closed.mut.$m FAILED "$(grep -a -m1 "MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/sb-closed" "$T"
}

# (3.0) the power cut at every write of an update (flash_cuts.py), and its mutations
stage_powercut() {
  local L k v m T=$RG_W/le-powercut
  k=$(ls "${REGRESS_LE_BUILD:-}"/build/linux-[0-9]*/arch/x86/boot/bzImage 2> /dev/null | sort | tail -n 1)
  rg_le_tree "$T" packages/sysutils/busybox/scripts projects/Generic/filesystem/usr packages/sysutils/hades-secureboot/scripts
  if [ -z "$k" ] || [ ! -x "$REGRESS_LE_BUILD/toolchain/sbin/mkfs.fat" ] || [ ! -w /dev/kvm ]; then
    rg_item powercut FAILED "no kernel or no dosfstools in the build folder, or no KVM on this computer"
    return 1
  fi
  L=$RG_W/logs/powercut.log
  rg_log "$L" python3 -I "$HERE/flash_cuts.py" "$k" "$T" "$REGRESS_LE_BUILD/toolchain" "$RG_W/powercut"
  v=$(rg_pass "$L" '^ALL PASSED: [0-9]+ checks$' '^FAIL ')
  rg_item powercut "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' "$L") ok)"
  for m in C1 C2 C3 C4 C5; do
    if grep -a -q "^ok   mutation $m caught " "$L"; then rg_item powercut.mut.$m PASSED "$(grep -a -m1 "^ok   mutation $m " "$L" | cut -c6-150)"
    else rg_item powercut.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/powercut" "$T"
}

# (3.0) the next start of the PC, chosen once (bootnext_test.py), and its mutations
stage_bootnext() {
  local bb L v m T=$RG_W/le-bootnext S=projects/Generic/filesystem/usr/lib/libreelec/hades-bootnext
  bb=$(busybox_of_image)
  rg_le_tree "$T" $S
  if [ -z "$bb" ] || [ ! -f "$T/$S" ]; then
    rg_item bootnext FAILED "no busybox of the image, or no hades-bootnext at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/bootnext.log
  rg_log "$L" python3 -I "$HERE/bootnext_test.py" "$bb" "$T/$S" "$RG_W/bootnext"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item bootnext "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(seq 1 32); do
    if grep -a -q "^ok: mutation B$m caught" "$L"; then rg_item bootnext.mut.B$m PASSED "$(grep -a -m1 "^ok: mutation B$m caught" "$L" | cut -c5-150)"
    else rg_item bootnext.mut.B$m FAILED "$(grep -a -m1 "mutation B$m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/bootnext" "$T"
}

# (3.0) another system of the PC allowed at the computer (boot_allow_test.py), and its mutations
stage_bootallow() {
  local bb rb L v m T=$RG_W/le-bootallow S=projects/Generic/filesystem/usr/lib/libreelec/hades-bootnext
  local I=packages/sysutils/busybox/scripts/init P=projects/Generic/filesystem/usr/lib/libreelec/hades-systems-menu
  # (the busybox of the initramfs runs the init, and the one of the image hades-bootnext, as in a start)
  bb=${REGRESS_LE_BUILD:-}/initramfs/usr/bin/busybox rb=$(busybox_of_image)
  rg_le_tree "$T" $S $I $P $HADES_VERITY
  if [ ! -x "$bb" ] || [ -z "$rb" ] || [ ! -f "$T/$S" ] || [ ! -f "$T/$I" ] || [ ! -f "$T/$P" ] ||
     [ ! -f "$MN/today/EFI_BOOT_grub.cfg" ]; then
    rg_item boot-allow FAILED "no busybox of the initramfs or of the image, no menus of today (stage menus), or no hades-bootnext, hades-systems-menu or init at $REGRESS_LE_REF"
    return 1
  fi
  L=$RG_W/logs/boot-allow.log
  verity_here "$T" "$T/hades-verity" || { rg_item boot-allow FAILED "hades-verity does not compile"; return 1; }
  rg_log "$L" python3 -I "$HERE/boot_allow_test.py" "$bb" "$rb" "$T/$I" "$T/$S" "$T/hades-verity" \
    "$T/$P" "$MN/today" "$RG_W/boot-allow"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item boot-allow "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(seq 1 32); do
    if grep -a -q "^ok: mutation A$m caught" "$L"; then rg_item boot-allow.mut.A$m PASSED "$(grep -a -m1 "^ok: mutation A$m caught" "$L" | cut -c5-150)"
    else rg_item boot-allow.mut.A$m FAILED "$(grep -a -m1 "mutation A$m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/boot-allow" "$T"
}

# (3.0) the menu of the systems of this computer (systems_menu_test.py), and its mutations
stage_systemsmenu() {
  local bb L v m T=$RG_W/le-systemsmenu S=projects/Generic/filesystem/usr/lib/libreelec/hades-systems-menu
  local D=packages/sysutils/busybox/scripts/internal-disks I=packages/tools/installer/scripts/installer-bootmenus
  local TH=packages/tools/grub/theme/hades P=$RG_W/systems-picture
  local C=${REGRESS_LE_BUILD:-}/toolchain/bin/grub-script-check
  bb=$(busybox_of_image)
  m=$(screens_made) || { rg_item systems-menu FAILED "${m:-the build folder}"; return 1; }
  # (the names are drawn by the program of the screens, built for this computer)
  printf '#!/bin/bash\nexec "%s/screens-test" "%s/kit" "$@"\n' "$RG_W/screens" "$RG_W/screens" > "$P"; chmod 755 "$P"
  rg_le_tree "$T" $S $D $I $TH ${S%/*}/hades-menu-once ${S%/lib/*}/share/bootloader/update.sh
  if [ -z "$bb" ] || [ ! -f "$T/$S" ] || [ ! -f "$MN/today/EFI_BOOT_grub.cfg" ] || [ ! -x "$C" ]; then
    rg_item systems-menu FAILED "no busybox of the image, no grub-script-check, no menus of today (stage menus) or no hades-systems-menu at $REGRESS_LE_REF"
    return 1
  fi
  L=$RG_W/logs/systems-menu.log
  rg_log "$L" $RG_PY "$HERE/systems_menu_test.py" "$T/$S" "$T/$D" "$T/$I" "$bb" "$MN/today" "$T/$TH" "$P" "$RG_W/systems-menu" "$C"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item systems-menu "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(seq -f S%g 1 31) U1 U2; do
    if grep -a -q "^ok: mutation $m caught" "$L"; then rg_item systems-menu.mut.$m PASSED "$(grep -a -m1 "^ok: mutation $m caught" "$L" | cut -c5-150)"
    else rg_item systems-menu.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/systems-menu" "$T"
}

# (3.0) that menu in the settings add-on (systems_settings_test.py, with stand-ins for Kodi and the init of the tree for
# the contract), and its mutations; and the add-on without it
stage_systemssettings() {
  local L v m T=$RG_W/le-systemssettings S=$RG_W/systemssettings I=packages/sysutils/busybox/scripts/init
  rg_le_tree "$T" $I $HADES_VERITY
  rg_fresh $S/src
  [ -f "$T/$I" ] || { rg_item systems-settings FAILED "no init at $REGRESS_LE_REF"; return 1; }
  verity_here "$T" "$T/hades-verity" || { rg_item systems-settings FAILED "hades-verity does not compile"; return 1; }
  addon_of_recipe $S/src systems-settings || return 1
  L=$RG_W/logs/systems-settings.log
  rg_log "$L" python3 -I -B "$HERE/systems_settings_test.py" $S/src "$T/$I" "$T/hades-verity"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item systems-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(seq 1 13); do
    if grep -a -q "^ok:   mutation Y$m caught" "$L"; then rg_item systems-settings.mut.Y$m PASSED "$(grep -a -m1 "^ok:   mutation Y$m caught" "$L" | cut -c7-150)"
    else rg_item systems-settings.mut.Y$m FAILED "$(grep -a -m1 "mutation Y$m " "$L" || echo 'no line of it')"; fi
  done
  if addon_without $S/src 9933 $S/without; then
    L=$RG_W/logs/systems-settings.without-9933.log
    rg_log "$L" python3 -I -B "$HERE/systems_settings_test.py" $S/without "$T/$I" "$T/hades-verity"
    [ "$(rg_exit $L)" != 0 ] && [ "$(grep -c '^FAIL: ' $L)" -gt 0 ] &&
      rg_item systems-settings.without-9933 PASSED "it fails without 9933: $(grep -c '^FAIL: ' $L) checks" ||
      rg_item systems-settings.without-9933 FAILED "it passes without 9933"
  else rg_item systems-settings.without-9933 FAILED "it does not reverse"; fi
  rg_rm "$S" "$T"
}

# two changes of GRUB, compiled for this computer: the output that the boot menu is drawn on (grub-9028) and the picture
# that the selected entry has of its own (grub-9029); the sources are the ones of the build
stage_grubpatches() {
  local T=$RG_W/le-grubpatches L=$RG_W/logs/grub-patches.log P=packages/tools/grub/patches v src
  src=$(ls -d "${REGRESS_LE_BUILD:-/nowhere}"/build/grub-[0-9]* 2> /dev/null | sort | tail -n 1)
  [ -f "$src/grub-core/video/efi_gop.c" ] || { rg_item grub-patches NOT-RUN "no sources of GRUB in REGRESS_LE_BUILD"; return 0; }
  rg_le_tree "$T" $P || { rg_item grub-patches FAILED "no $P at $REGRESS_LE_REF"; return 1; }
  rg_log "$L" python3 -IB "$HERE/grub_patches_test.py" "$src" "$T/$P" "$RG_W/grub-patches"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item grub-patches "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' "$L") ok)"
  rg_rm "$T"
}

# (3.0) the page "Protection status" in the settings, and the removal of a key (protection_settings_test.py)
stage_protectionsettings() {
  local L v m S=$RG_W/protectionsettings T=$RG_W/le-protectionsettings I=packages/sysutils/busybox/scripts/init
  local P=packages/sysutils/hades-secureboot/scripts/hades-sb-renew
  rg_le_tree "$T" $I $P $HADES_VERITY
  rg_fresh $S/src
  if [ ! -f "$T/$I" ] || [ ! -f "$T/$P" ]; then
    rg_item protection-settings FAILED "no init or no hades-sb-renew at $REGRESS_LE_REF"; return 1
  fi
  verity_here "$T" "$T/hades-verity" || { rg_item protection-settings FAILED "hades-verity does not compile"; return 1; }
  addon_of_recipe $S/src protection-settings || return 1
  L=$RG_W/logs/protection-settings.log
  rg_log "$L" python3 -I -B "$HERE/protection_settings_test.py" $S/src "$T/$I" "$T/$P" "$T/hades-verity"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item protection-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(seq 1 22); do
    if grep -a -q "^ok:   mutation W$m caught" "$L"; then rg_item protection-settings.mut.W$m PASSED "it fails as it must"
    else rg_item protection-settings.mut.W$m FAILED "$(grep -a -m1 "mutation W$m " "$L" || echo 'no line of it')"; fi
  done
  if addon_without $S/src 9922 $S/without; then
    L=$RG_W/logs/protection-settings.without-9922.log
    rg_log "$L" python3 -I -B "$HERE/protection_settings_test.py" $S/without "$T/$I" "$T/$P" "$T/hades-verity"
    [ "$(rg_exit $L)" != 0 ] && rg_item protection-settings.without-9922 PASSED "it fails without 9922: $(rg_last $L | cut -c1-120)" ||
      rg_item protection-settings.without-9922 FAILED "it passes without 9922"
  else rg_item protection-settings.without-9922 FAILED "it does not reverse"; fi
  rg_rm $S "$T"
}

# (3.0) one choice for all of the protection, what starts by itself, a clean start and the copies of the settings, in the
# settings add-on (protection_levels_test.py), with the hades-verity and the hades-autorun of the tree
stage_protectionlevels() {
  local L v m n S=$RG_W/protectionlevels T=$RG_W/le-protectionlevels I=packages/sysutils/busybox/scripts/init
  local A=packages/sysutils/hades-autorun/scripts
  rg_le_tree "$T" $I $A $HADES_VERITY
  rg_fresh $S/src
  if [ ! -f "$T/$I" ] || [ ! -f "$T/$A/hades-autorun" ]; then
    rg_item protection-levels FAILED "no init or no hades-autorun at $REGRESS_LE_REF"; return 1
  fi
  verity_here "$T" "$T/hades-verity" || { rg_item protection-levels FAILED "hades-verity does not compile"; return 1; }
  addon_of_recipe $S/src protection-levels || return 1
  L=$RG_W/logs/protection-levels.log
  rg_log "$L" python3 -I -B "$HERE/protection_levels_test.py" $S/src "$T/$I" "$T/hades-verity" "$T/$A"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item protection-levels "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(sed -n "s/^    ('\([PSUHDV][0-9]*\)', .*/\1/p" "$HERE/protection_levels_test.py"); do
    if grep -a -q "^ok:   mutation $m caught" "$L"; then rg_item protection-levels.mut.$m PASSED "$(grep -a -m1 "mutation $m caught" "$L" | cut -c7-150)"
    else rg_item protection-levels.mut.$m FAILED "$(grep -a -m1 "mutation $m" "$L" || echo 'no line of it')"; fi
  done
  for n in 9929 9928 9927; do
    if addon_without $S/src $n $S/without; then
      L=$RG_W/logs/protection-levels.without-$n.log
      rg_log "$L" env PROTECTION_LEVELS_MUTANT=1 python3 -I -B "$HERE/protection_levels_test.py" $S/without "$T/$I" "$T/hades-verity" "$T/$A"
      [ "$(rg_exit $L)" != 0 ] && rg_item protection-levels.without-$n PASSED "it fails without $n: $(rg_last $L | cut -c1-120)" ||
        rg_item protection-levels.without-$n FAILED "it passes without $n"
    else rg_item protection-levels.without-$n FAILED "it does not reverse"; fi
  done
  rg_rm $S "$T"
}

# (3.0) the two kernels for User-Mode Linux that systemstart, ownstart, systemcut, trial and owncut run the init in, of the archive of the
# kernel of Generic (uml_kernels.sh); made once for the three stages: their folder, or, with status 1, why not
uml_of_recipe() {
  local ver sha name tb U=$RG_W/uml
  read -r ver sha name < <(python3 -I "$HERE/../linux/dcn_packets.py" recipe "$1/packages/linux/package.mk")
  [ ${#sha} = 64 ] && [ -n "$name" ] || { echo "no version or hash of linux at $REGRESS_LE_REF"; return 1; }
  tb=$(rg_source linux "$name") || { echo "no $name in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] || { echo "sha256 of $tb is not PKG_SHA256 $sha"; return 1; }
  sha="$sha $(sha256sum < "$HERE/uml_kernels.sh" | cut -c1-64)"
  if [ "$(cat "$U.made" 2> /dev/null)" != "$sha" ] || [ ! -x "$U/linux-b" ]; then
    rm -f "$U.made"
    JOBS=${REGRESS_JOBS:-6} rg_log $RG_W/logs/uml-kernels.log bash "$HERE/uml_kernels.sh" "$tb" "$REGRESS_LE_BUILD/toolchain" "$U" ||
      { echo "the kernels for User-Mode Linux were not built: $(tail -n 2 $RG_W/logs/uml-kernels.log | head -n 1)"; return 1; }
    echo "$sha" > "$U.made"
  fi
  echo "$U"
}
LAB_TREE="packages/linux/package.mk packages/sysutils/busybox/scripts packages/sysutils/hades-verity packages/sysutils/hades-autorun
  packages/sysutils/hades-secureboot/scripts packages/sysutils/hades-crypt projects/Generic/filesystem/usr/lib/libreelec/hades-confirm
  projects/Generic/filesystem/usr/lib/libreelec/hades_screen.py scripts/system-verity"

# (3.0) what a start does with a system that it can check, and with one that it cannot (system_start_test.py)
stage_systemstart() {
  local L v m U T=$RG_W/le-systemstart
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item system-start FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  L=$RG_W/logs/system-start.log
  rg_log "$L" python3 -I -B "$HERE/system_start_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/system-start"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item system-start "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) ok)"
  for m in $(sed -n "s/^    ('\([IVA][0-9]*\)', .*/\1/p" "$HERE/system_start_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item system-start.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item system-start.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/system-start" "$T"
}

# the init and the hades-confirm of 2.0.1, into the folder $1
BEFORE=v2.0.1
init_of_before() {
  git -C "$REGRESS_LE_GIT" rev-parse --verify -q "$BEFORE^{commit}" > /dev/null || return 1
  rg_fresh "$1"
  git -C "$REGRESS_LE_GIT" show $BEFORE:packages/sysutils/busybox/scripts/init > "$1/init"
  git -C "$REGRESS_LE_GIT" show $BEFORE:projects/Generic/filesystem/usr/lib/libreelec/hades-confirm > "$1/hades-confirm"
}

# (3.0) what a start does with what the person has, and with what the person chose (own_start_test.py); a build that is
# not of Hades is one with the init of 2.0.1
stage_ownstart() {
  local L v m U T=$RG_W/le-ownstart O=$RG_W/ownstart-old
  init_of_before "$O" || { rg_item own-start FAILED "no ref $BEFORE in REGRESS_LE_GIT"; return 1; }
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item own-start FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  L=$RG_W/logs/own-start.log
  rg_log "$L" python3 -I -B "$HERE/own_start_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/own-start" "$O"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item own-start "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) ok)"
  for m in $(sed -n "s/^    ('\(O[0-9]*\)', .*/\1/p" "$HERE/own_start_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item own-start.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item own-start.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/own-start" "$T" "$O"
}

# (3.0) the power cut at every step of an update, from and to 2.0.1 too, until a release starts (system_cut_test.py)
stage_systemcut() {
  local L v m U T=$RG_W/le-systemcut O=$RG_W/systemcut-old
  init_of_before "$O" || { rg_item system-cut FAILED "no ref $BEFORE in REGRESS_LE_GIT"; return 1; }
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item system-cut FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  L=$RG_W/logs/system-cut.log
  rg_log "$L" python3 -I -B "$HERE/system_cut_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/system-cut" "$O"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item system-cut "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) of 6 cases)"
  for m in C1 C2 C3; do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item system-cut.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item system-cut.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/system-cut" "$T" "$O"
}

# (3.1) a new version on trial, and the one before that comes back
stage_trial() {
  local L v m U T=$RG_W/le-trial
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item trial FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  L=$RG_W/logs/trial.log
  rg_log "$L" python3 -I -B "$HERE/trial_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/trial"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item trial "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) of 15 scenes)"
  for m in $(sed -n "s/^    ('\(T[0-9]*\)', .*/\1/p" "$HERE/trial_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item trial.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item trial.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/trial" "$T"
}

# (3.1) the starts of a new version that GRUB counts, where its kernel never gets to its init
stage_trialgrub() {
  local L v m bb T=$RG_W/le-trialgrub
  rg_le_tree "$T" scripts/mkimage packages/sysutils/busybox/scripts packages/tools/grub/theme
  bb=$(ls "$REGRESS_LE_BUILD"/initramfs/usr/bin/busybox 2> /dev/null)
  if [ -z "$bb" ] || [ ! -w /dev/kvm ] || [ ! -f /usr/share/OVMF/OVMF_CODE_4M.fd ]; then
    rg_item trial-grub FAILED "no busybox of the initramfs in REGRESS_LE_BUILD, no KVM or no OVMF on this computer"; return 1
  fi
  if ! ( LT=$T; menus_of_mkimage "$RG_W/trial-grub-menus" ) > "$RG_W/logs/trial-grub-menus.log" 2>&1; then
    rg_item trial-grub FAILED "$(tail -n 1 "$RG_W/logs/trial-grub-menus.log")"; return 1
  fi
  L=$RG_W/logs/trial-grub.log
  rg_log "$L" python3 -I -B "$HERE/trial_grub_test.py" "$T" "$REGRESS_LE_BUILD" "$RG_W/trial-grub-menus/EFI_BOOT_grub.cfg" "$bb" "$RG_W/trial-grub"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item trial-grub "$(rg_say "$v")" "$(rg_rest "$v")"
  for m in $(sed -n "s/^        ('\(G[0-9]*\)', .*/\1/p" "$HERE/trial_grub_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item trial-grub.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item trial-grub.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/trial-grub" "$RG_W/trial-grub-menus" "$T"
}

# (3.0) the disks of a motherboard in RAID mode, outside the kernel (raid_disks_test.py)
stage_raiddisks() {
  local L v m k S=$RG_W/raiddisks T=$RG_W/le-raiddisks B=packages/sysutils/busybox/scripts I=packages/tools/installer/scripts/installer
  local K=projects/Generic/patches/linux/x86
  rg_le_tree "$T" $B $I $K
  rg_fresh $S/src
  k=$(grep -l '^+++ b/drivers/ata/hades_raid\.c$' "$T/$K"/linux-*.patch 2> /dev/null | head -n 1)
  if [ ! -f "$T/$B/internal-disk-choice" ] || [ ! -f "$T/$I" ] || [ -z "$k" ]; then
    rg_item raid-disks FAILED "no internal-disk-choice, no installer or no patch with drivers/ata/hades_raid.c at $REGRESS_LE_REF"; return 1
  fi
  addon_of_recipe $S/src raid-disks || return 1
  L=$RG_W/logs/raid-disks.log
  rg_log "$L" python3 -I -B "$HERE/raid_disks_test.py" "$(busybox_of_image)" "$T/$B/internal-disk-choice" \
    "$T/$B/internal-partitions" "$T/$I" $S/src "$k" $S/work
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item raid-disks "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(seq 1 13); do
    if grep -a -q "^ok:   mutation D$m caught" "$L"; then rg_item raid-disks.mut.D$m PASSED "it fails as it must"
    else rg_item raid-disks.mut.D$m FAILED "$(grep -a -m1 "mutation D$m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm $S "$T"
}

# (3.0) the disk that the installer of the image erases whole, as it shows it (installer_disk_test.sh)
stage_installerdisk() {
  local bb L v old=${REGRESS_LE_OLD_INSTALLER:-v2.0.1} T=$RG_W/le-installerdisk O=$RG_W/le-installerdisk-old
  local I=packages/tools/installer/scripts/installer
  bb=${REGRESS_LE_BUILD:-}/image/system/usr/bin/busybox
  rg_le_tree "$T" $I
  rg_fresh "$O"
  if [ ! -x "$bb" ] || [ ! -f "$T/$I" ] || ! git -C "$REGRESS_LE_GIT" archive "$old" $I | tar -x -C "$O"; then
    rg_item installer-disk FAILED "no busybox of the image, or no installer at $REGRESS_LE_REF or $old"; return 1
  fi
  L=$RG_W/logs/installer-disk.log
  rg_log "$L" bash "$HERE/installer_disk_test.sh" "$bb" "$T/$I" "$O/$I"
  v=$(rg_pass "$L" '^[1-9][0-9]* passed, 0 failed$' '^FAIL ')
  rg_item installer-disk "$(rg_say "$v")" "$(rg_rest "$v")"
  sed 's/\$HADES_DISK_CARD/$INSTALL_DEVICE_FULL/' "$T/$I" > "$T/no-card.sh"
  L=$RG_W/logs/installer-disk-no-card.log
  rg_log "$L" bash "$HERE/installer_disk_test.sh" "$bb" "$T/no-card.sh" "$O/$I"
  v=$(rg_fails "$L" 2 '^FAIL ')
  rg_item installer-disk.mut.no-card "$(rg_say "$v")" "the questions say only the name of the menu: $(rg_rest "$v")"
  rg_rm "$T" "$O"
}

# (3.0) VERSION.TXT in an update in place (version_file_test.sh), and an update.sh with each of its rules taken out
stage_versionfile() {
  local bb L v m what n old new U=projects/Generic/filesystem/usr/share/bootloader/update.sh T=$RG_W/le-versionfile
  local I=tools/hades-installer-linux/LibreELEC-Hades-Installer.py
  bb=${REGRESS_LE_BUILD:-}/initramfs/usr/bin/busybox
  rg_le_tree "$T" $U $I
  if [ ! -x "$bb" ] || [ ! -f "$T/$U" ] || [ ! -f "$T/$I" ]; then
    rg_item version-file FAILED "no busybox of the initramfs, or no update.sh or installer for Linux at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/version-file.log
  rg_log "$L" bash "$HERE/version_file_test.sh" "$bb" "$T/$U" "$T/$I"
  v=$(rg_pass "$L" '^version-file: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
  rg_item version-file "$(rg_say "$v")" "$(rg_rest "$v")"
  while IFS='~' read -r m n what old new; do
    awk -v old="$old" -v new="$new" 'BEGIN { rc = 1 } { i = index($0, old); if (i) { rc = 0; $0 = substr($0, 1, i - 1) new substr($0, i + length(old)) } print }
      END { exit rc }' "$T/$U" > "$T/$m.sh" || { rg_item version-file.mut.$m FAILED "the mutation does not apply to update.sh"; continue; }
    L=$RG_W/logs/version-file-$m.log
    rg_log "$L" bash "$HERE/version_file_test.sh" "$bb" "$T/$m.sh" "$T/$I"
    v=$(rg_fails "$L" "$n" '^FAIL ')
    rg_item version-file.mut.$m "$(rg_say "$v")" "$what: $(rg_rest "$v")"
  done << 'EOF'
compared~1~the SYSTEM that is there is not compared with that of the update~"$line" != "$(version_head "$from")"~"$line" = none
kept~3~the lines of the SYSTEMs of before are not kept~head -n 3)~head -n 0)
form~1~any version is written as it comes~grep -q "$VERSION_LINE" || return 0~grep -q .
EOF
  rg_rm "$T"
}

stage_owncut() {
  local L v m U T=$RG_W/le-owncut O=$RG_W/owncut-old
  init_of_before "$O" || { rg_item own-cut FAILED "no ref $BEFORE in REGRESS_LE_GIT"; return 1; }
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item own-cut FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  L=$RG_W/logs/own-cut.log
  rg_log "$L" python3 -I -B "$HERE/own_cut_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/own-cut" "$O"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item own-cut "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) of 14 cases)"
  for m in $(sed -n "s/^    ('\(B[0-9]*\)', .*/\1/p" "$HERE/own_cut_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item own-cut.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item own-cut.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/own-cut" "$T" "$O"
}

# (3.0) a storage on a larger disk grows in a sealed start, and the power cut in the middle (grow_storage_test.py)
stage_growstorage() {
  local L v image=${REGRESS_LE_IMAGE:-} T=$RG_W/le-growstorage
  [ -n "$image" ] || image=$(ls -t "${REGRESS_LE_BUILD:-}"/../target/*.system 2> /dev/null | head -n 1)
  image=${image%.system}
  rg_le_tree "$T" packages/sysutils/busybox/scripts tools/hades-installer-linux
  if [ ! -f "$image.kernel" ] || [ ! -f "$image.system" ] || [ ! -w /dev/kvm ]; then
    rg_item growstorage FAILED "no image (REGRESS_LE_IMAGE), or no KVM on this computer"; return 1
  fi
  L=$RG_W/logs/growstorage.log
  rg_log "$L" python3 -I "$HERE/grow_storage_test.py" "$T" "$image.kernel" "$image.system" "$RG_W/growstorage"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item growstorage "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' "$L") ok)"
  for v in G1 G2; do
    if grep -a -q "^ok: mutation $v caught" "$L"; then rg_item growstorage.mut.$v PASSED "$(grep -a -m1 "^ok: mutation $v" "$L" | cut -c5-150)"
    else rg_item growstorage.mut.$v FAILED "$(grep -a -m1 "mutation $v" "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/growstorage" "$T"
}

. "$RG_LIB/run_parts.sh"
# (3.0) a storage that a person encrypts (crypt_start_test.py, crypt_cut_test.py): in the lab, with the real cryptsetup
crypt_lab() {
  local top
  for top in "$REGRESS_LE_BUILD/image/system" $(echo "${REGRESS_CRYPT_FROM:-}" | tr : ' '); do
    [ -e "$top/usr/sbin/cryptsetup" ] && return 0
  done
  return 1
}

stage_cryptstart() {
  local L v m U T=$RG_W/le-cryptstart
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item crypt-start FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  crypt_lab || { rg_item crypt-start NOT-RUN "no cryptsetup in REGRESS_LE_BUILD, and no REGRESS_CRYPT_FROM"; return 0; }
  L=$RG_W/logs/crypt-start.log
  rg_log "$L" python3 -I -B "$HERE/crypt_start_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/crypt-start"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item crypt-start "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' $L) ok)"
  for m in $(sed -n "s/^    ('\([PI][0-9]*\)', .*/\1/p" "$HERE/crypt_start_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item crypt-start.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item crypt-start.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/crypt-start" "$T"
}

# (3.0) an encrypted storage in a sealed start, on the kernel of an image (crypt_seal_test.py)
stage_cryptseal() {
  local L v k image=${REGRESS_LE_IMAGE:-} n=0 from
  local reference=${REGRESS_CRYPT_REFERENCE:-} ref_log=$RG_W/logs/crypt-seal-reference.log
  local -a controls=()
  [ -n "$image" ] || image=$(ls -t "${REGRESS_LE_BUILD:-}"/../target/*.system 2> /dev/null | head -n 1)
  image=${image%.system}
  if [ ! -f "$image.kernel" ] || [ ! -f "$image.system" ] || [ ! -w /dev/kvm ]; then
    rg_item crypt-seal FAILED "no image (REGRESS_LE_IMAGE), or no KVM on this computer"; return 1
  fi
  from=$(echo "${REGRESS_CRYPT_FROM:-}" | tr : ' ')
  L=$RG_W/logs/crypt-seal.log
  if [ -n "$reference" ]; then
    reference=${reference%.system}
    if [ ! -f "$reference.kernel" ] || [ ! -f "$reference.system" ]; then
      rg_item crypt-seal.reference FAILED "missing reference image"; return 1
    fi
    controls=(--controls "$L.access")
  fi
  rg_log "$L" python3 -I -B "$HERE/crypt_seal_test.py" "${controls[@]}" "$image.kernel" "$image.system" "$RG_W/crypt-seal" $from
  v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL: ')
  rg_item crypt-seal "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' "$L") ok)"
  if [ -n "$reference" ]; then
    # Use the reference kernel with its own filesystem and modules. Check
    # access on both images without ever counting a setup error as evidence.
    rg_log "$ref_log" python3 -I -B "$HERE/crypt_seal_test.py" --controls "$ref_log.access" \
      "$reference.kernel" "$reference.system" "$RG_W/crypt-seal-reference"
    if v=$(python3 -I -B "$HERE/boot_control_check.py" --paired "$L" "$image" "$ref_log" "$reference" 2>&1); then
      rg_item crypt-seal.reference PASSED "$v"
    else
      rg_item crypt-seal.reference FAILED "invalid reference: ${v:0:150}"
    fi
    rg_rm "$RG_W/crypt-seal-reference"
  elif [ -z "${REGRESS_CRYPT_KERNELS:-}" ]; then
    rg_item crypt-seal.without NOT-RUN "no reference image or control kernel"
  fi
  for k in $(echo "${REGRESS_CRYPT_KERNELS:-}" | tr : ' '); do
    n=$((n + 1)) L=$RG_W/logs/crypt-seal-$n.log
    rg_log "$L" python3 -I "$HERE/crypt_seal_test.py" "$k" "$image.system" "$RG_W/crypt-seal" $from
    if v=$(python3 -I "$HERE/boot_control_check.py" "$RG_W/logs/crypt-seal.log" "$L" 2>&1); then
      rg_item crypt-seal.${k##*/} PASSED "$v"
    else
      rg_item crypt-seal.${k##*/} FAILED "invalid control: ${v:0:150}"
    fi
  done
  rg_rm "$RG_W/crypt-seal"
}

stage_cryptcut() {
  local L v m U T=$RG_W/le-cryptcut
  rg_le_tree "$T" $LAB_TREE
  if [ ! -d "${REGRESS_LE_BUILD:-}/image/system/usr" ] || ! U=$(uml_of_recipe "$T"); then
    rg_item crypt-cut FAILED "${U:-no system tree of an image in REGRESS_LE_BUILD}"; return 1
  fi
  crypt_lab || { rg_item crypt-cut NOT-RUN "no cryptsetup in REGRESS_LE_BUILD, and no REGRESS_CRYPT_FROM"; return 0; }
  L=$RG_W/logs/crypt-cut.log
  rg_log "$L" python3 -I -B "$HERE/crypt_cut_test.py" "$T" "$REGRESS_LE_BUILD" "$U" "$RG_W/crypt-cut" ${REGRESS_CRYPT_CUTS:-encrypt:60 decrypt:60 keys:40 mutants}
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]*$' '^FAIL ')
  rg_item crypt-cut "$(rg_say "$v")" "$(rg_rest "$v")"
  case " ${REGRESS_CRYPT_CUTS:-mutants} " in *" mutants "*)
    for m in $(sed -n "s/^    ('\(K[0-9]*\)', .*/\1/p" "$HERE/crypt_cut_test.py"); do
      if grep -a -q "^ok   $m: " "$L"; then rg_item crypt-cut.mut.$m PASSED "$(grep -a -m1 "^ok   $m: " "$L" | cut -c6-155)"
      else rg_item crypt-cut.mut.$m FAILED "$(grep -a -m1 "^FAIL $m: " "$L" || echo 'no line of it')"; fi
    done ;;
  esac
  rg_rm "$RG_W/crypt-cut" "$T"
}

# (3.1.1) what the settings add-on says: translated, and a window that is left is not an error
stage_settingstexts() {
  local L v m n f e S=$RG_W/settingstexts P
  rg_fresh $S/src
  addon_of_recipe $S/src settings-texts || return 1
  L=$RG_W/logs/settings-texts.log
  rg_log "$L" timeout 60 python3 -I -B "$HERE/settings_texts_test.py" $S/src
  v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL')
  rg_item settings-texts "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  P=$(ls $S/src.le/packages/mediacenter/LibreELEC-settings/patches/*-say-everything-in-the-language-of-the-interface.patch)
  for m in "without-it||" \
           "refused|modules/bluetooth.py|s/^        self.parent.refused = True$/        pass/" \
           "six-digits|modules/bluetooth.py|s/(self.device_name(device), '%06u' % passkey)/(self.device_name(device), passkey)/" \
           "first-left|modules/system.py|s/^        if not newpin:$/        if False:/" \
           "second-left|modules/system.py|s/^           if not newpinConfirm:$/           if False:/" \
           "own-word|oeWindows.py|/setProperty('word', items2/d" \
           "raw-word|oeWindows.py|s/^                        if 'said' in setting:$/                        if False:/" \
           "in-the-code|modules/connman.py|s/ui_tools.notification(oe._(35246), oe._(32101))/ui_tools.notification('Network Error', oe._(32101))/"; do
    IFS='|' read -r n f e <<< "$m"
    rg_fresh $S/mutant; cp -a $S/src/. $S/mutant/
    if [ "$n" = without-it ]; then patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/mutant < "$P"
    else sed -i "$e" "$S/mutant/resources/lib/$f"; fi
    if diff -rq $S/src/resources $S/mutant/resources > /dev/null; then
      rg_item settings-texts.$n FAILED "the error does not apply"; continue
    fi
    L=$RG_W/logs/settings-texts.$n.log
    rg_log "$L" timeout 60 python3 -I -B "$HERE/settings_texts_test.py" $S/mutant
    v=$(rg_fails "$L" - '^FAIL: ')
    rg_item settings-texts.$n "$(rg_say "$v")" "$(rg_rest "$v")"
  done
  rg_rm $S
}

# (3.1.1) what is the power button of the computer for the two programs that ask for a person at it
stage_powerbutton() {
  local L v m T=$RG_W/le-powerbutton C=projects/Generic/filesystem/usr/lib/libreelec/hades-confirm
  rg_le_tree "$T" $C $HADES_VERITY packages/mediacenter/kodi/config projects/Generic/linux
  [ -f "$T/$C" ] || { rg_item power-button FAILED "no hades-confirm at $REGRESS_LE_REF"; return 1; }
  L=$RG_W/logs/power-button.log
  rg_log "$L" python3 -I -B "$HERE/power_button_test.py" "$T" "$RG_W/power-button" gcc
  v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL')
  rg_item power-button "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(sed -n "s/^    '\(B[0-9]*\)': (.*/\1/p" "$HERE/power_button_test.py"); do
    if grep -a -q "^ok: mutation $m caught" "$L"; then rg_item power-button.mut.$m PASSED "$(grep -a -m1 "^ok: mutation $m " "$L" | cut -c5-155)"
    else rg_item power-button.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/power-button" "$T"
}

# (3.0) the encryption of the storage in the settings add-on (9956 and 9957)
stage_cryptsettings() {
  local L v m T=$RG_W/le-cryptsettings S=$RG_W/cryptsettings I=packages/sysutils/busybox/scripts/init C=packages/sysutils/hades-crypt/scripts/hades-crypt
  rg_le_tree "$T" $I $C
  rg_fresh $S/src
  [ -f "$T/$I" ] && [ -f "$T/$C" ] || { rg_item crypt-settings FAILED "no init or no hades-crypt at $REGRESS_LE_REF"; return 1; }
  addon_of_recipe $S/src crypt-settings || return 1
  L=$RG_W/logs/crypt-settings.log
  rg_log "$L" python3 -I -B "$HERE/crypt_settings_test.py" $S/src "$T/$I" "$T/$C"
  v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL')
  rg_item crypt-settings "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $(sed -n "s/^    ('\(C[0-9]*\)', .*/\1/p" "$HERE/crypt_settings_test.py"); do
    if grep -a -q "^ok:   mutation $m caught" "$L"; then rg_item crypt-settings.mut.$m PASSED "it fails as it must"
    else rg_item crypt-settings.mut.$m FAILED "$(grep -a -m1 "mutation $m " "$L" || echo 'no line of it')"; fi
  done
  if addon_without $S/src 9956 $S/without; then
    L=$RG_W/logs/crypt-settings.without-9956.log
    rg_log "$L" python3 -I -B "$HERE/crypt_settings_test.py" $S/without "$T/$I" "$T/$C"
    [ "$(rg_exit $L)" != 0 ] && rg_item crypt-settings.without-9956 PASSED "it fails without 9956: $(grep -m1 '^FAIL\|Error' $L | cut -c1-120)" ||
      rg_item crypt-settings.without-9956 FAILED "it passes without 9956"
  else rg_item crypt-settings.without-9956 FAILED "it does not reverse"; fi
  rg_rm $S "$T"
}

# (3.0) what looks for the disk of the storage, with an encrypted one
stage_cryptplaces() {
  local L v m bb T=$RG_W/le-cryptplaces C=packages/sysutils/busybox/scripts/internal-disk-choice W=packages/sysutils/hades-diag/scripts/watch-dv.sh
  bb=$(busybox_of_image)
  rg_le_tree "$T" $C $W
  if [ -z "$bb" ] || [ ! -f "$T/$C" ] || [ ! -f "$T/$W" ]; then
    rg_item crypt-places FAILED "no busybox of the image, or no internal-disk-choice or watch-dv.sh at $REGRESS_LE_REF"; return 1
  fi
  L=$RG_W/logs/crypt-places.log
  rg_log "$L" bash "$HERE/crypt_places_test.sh" "$bb" "$T/$C" "$T/$W"
  v=$(rg_pass "$L" '^crypt places: 0 failed$' '^FAIL')
  rg_item crypt-places "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  for m in $C $W; do
    cp "$T/$m" "$T/kept"; grep -v '/slaves/' "$T/kept" > "$T/$m"
    L=$RG_W/logs/crypt-places.$(basename $m).log
    rg_log "$L" bash "$HERE/crypt_places_test.sh" "$bb" "$T/$C" "$T/$W"
    v=$(rg_fails "$L" 1 '^FAIL: ')
    rg_item crypt-places.mut.$(basename $m) "$(rg_say "$v")" "$(rg_rest "$v")"
    cp "$T/kept" "$T/$m"
  done
  rg_rm "$T"
}

rg_parts_main wake flash "menus today olderlook oldertext notice themeupdate installer picture screens installerscreens termfont scripts pictureask netwait notreturned codecs afternvidia nvidiasleep sleepreport outputstart wake wakesettings logfilter netaccess servicessettings flash clockzone twolooks firstsetup firstlanguage settingscopy wifips settingshelp settingswindows checkfromskin findsettings ownbus dbussy slowserver settingsfile wakeonlan firewallsettings internalwrite sealsettings menulabel targetgen restorefilter keycopies settingstexts powerbutton confirm sealinit bootfonts factoryreset fsresize sbrenew tpmkey sbkeysettings flashclear sbroll sbclosed powercut bootnext bootallow systemsmenu systemssettings grubpatches protectionsettings protectionlevels systemstart ownstart systemcut trial trialgrub owncut raiddisks installerdisk versionfile growstorage cryptstart cryptcut cryptplaces cryptsettings cryptseal" "$@"
