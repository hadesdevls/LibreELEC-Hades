// LibreELEC Hades installer for Windows: the window (MainForm), the texts of its questions.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    // The questions before something is written, one method each
    sealed partial class MainForm
    {
        // The questions before a disk is changed. (Made here, so that the screenshots of the tests show them as they are asked.)

        public static ConfirmForm AskErase(DiskInfo disk, string secureNote = "", long films = 0)
        {
            var sb = new StringBuilder();
            if (disk.UsedBytes > 0)
                sb.AppendLine(L.F("It holds {0} of files, which will be lost.",
                                  Words.Size(disk.UsedBytes)));
            sb.Append(L.T("No other disk of this PC is touched."));
            if (secureNote.Length > 0) sb.AppendLine().AppendLine().Append(secureNote);
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("ERASE");
            return new ConfirmForm(L.T("EVERYTHING on this disk will be ERASED"), true, sb.ToString(), word, L.T("Erase and install"),
                                   disk, new DiskBar(L.T("Now: it is all erased"), DiskMap.Now(disk)), new DiskBar(L.T("After"), DiskMap.Erased(disk, films)));
        }

        // The disk that Hades moves to, which is erased. films: its space for films, there
        public static ConfirmForm AskMove(DiskInfo from, DiskInfo to, long films = 0)
        {
            string details = (to.UsedBytes > 0 ? L.F("It holds {0} of files, which will be lost.", Words.Size(to.UsedBytes)) + "\r\n" : "") +
                             L.F("Hades is copied to it from {0}, which is only read. No other disk is touched.", from.ShownName) + "\r\n" +
                             L.T("Do not unplug either of them, or turn the PC off, until it finishes.");
            return new ConfirmForm(L.T("EVERYTHING on this disk will be ERASED"), true, details, L.T("ERASE"), L.T("Erase and move"),
                                   to, new DiskBar(L.T("Now: it is all erased"), DiskMap.Now(to)), new DiskBar(L.T("After"), DiskMap.Erased(to, films)));
        }

        static string WslHolds
        {
            get
            {
                return L.T("WSL (Linux on Windows) is running on this PC, and keeps open the drives that were connected when it started: it may well be what " +
                           "holds this one. Taking the drive from WSL may leave WSL without its Windows drives until WSL is restarted: if you have work in " +
                           "progress there, finish it first.");
            }
        }

        static string CloseOrTake
        {
            get { return L.T("You can close whatever has it open and start again, or let the installer release it: what those programs have open on it stops working for them."); }
        }

        // A program has the drive that Hades moves from open
        public static ConfirmForm AskHold(DiskInfo from, bool wsl)
        {
            string details = L.T("A program has the drive that you move from open, and could write on it while it is copied. Nothing has been written.") + "\r\n\r\n";
            if (wsl) details += WslHolds + "\r\n\r\n";
            details += CloseOrTake;
            return new ConfirmForm(L.T("Windows is using that drive"), false, details, null, L.T("Release it and move"), from);
        }

        // smaller: how much smaller the partition of that letter will be
        public static ConfirmForm AskBeside(DiskInfo disk, char letter, long smaller, string secureNote = "")
        {
            string details = L.F("Partition {0}: will be made {1} smaller, and the two Hades partitions will be created in the space that frees up.",
                    letter, Words.Size(smaller)) + "\r\n\r\n" +
                L.F("Your files on {0}: are not erased. No other disk is touched.",
                    letter) + "\r\n" +
                L.T("Do not turn the PC off until it finishes.") +
                (secureNote.Length > 0 ? "\r\n\r\n" + secureNote : "");
            return new ConfirmForm(L.F("Make room on {0}: and install LibreELEC Hades", letter),
                                   false, details,
                                   L.T("INSTALL"), L.T("Make room and install"),
                                   disk, new DiskBar(L.T("Now"), DiskMap.Now(disk)), new DiskBar(L.T("After: nothing is erased"), DiskMap.Beside(disk, letter, smaller)));
        }

        // hidesOthers: the disk is inside the PC and the image hides the other internal disks by itself (the
        // Hades that is replaced may be one that saw them)
        // twin: another connected drive that is a copy of this one, or null; namesAnother: its start menu does not name its storage
        public static ConfirmForm AskUpdate(DiskInfo disk, string imageName, bool hidesOthers = false, string secureNote = "", Twin twin = null, bool namesAnother = false)
        {
            string others = !hidesOthers ? "" : "\r\n\r\n" + L.T(
                "With this version, Hades inside the PC does not see the other NVMe and SATA disks. An entry of its start menu shows " +
                "them, read-only.");
            string details = (twin != null ? twin.Text(disk.ShownName) + "\r\n\r\n" : "") +
                (namesAnother ? L.T("The start menu of this drive names another drive. The update puts that right.") + "\r\n\r\n" : "") +
                L.F("The Hades system on this drive is replaced by the one in the image ({0}).", imageName) + "\r\n\r\n" +
                L.T("Your settings, your add-ons and whatever you have saved in Hades are not touched. No other disk is touched.") + "\r\n\r\n" +
                L.T("The boot partition of Hades (Windows calls it LIBREELEC) is replaced whole: if you put anything there by hand, " +
                    "copy it first. What its diagnostics saved there (the folder hades-diag) is kept: the installer copies it into the " +
                    "new partition, checks it, and says so when it is done.") + "\r\n" +
                L.T("Do not unplug the drive or turn the PC off until it finishes.") +
                others + (secureNote.Length > 0 ? "\r\n\r\n" + secureNote : "");
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("UPDATE");
            return new ConfirmForm(L.T("Update LibreELEC Hades on this drive"), false, details, word, L.T("Update"),
                                   disk, null, new DiskBar(L.T("After: only the system changes"), DiskMap.Now(disk)));
        }

        // The system partition of the Hades that is being updated is open in some program, and Windows did
        // not let it be locked: whether to take it from that program. Nothing is typed: the update was
        // confirmed that way a moment ago. letter: the one that Windows gives the partition ('\0': none).
        // wsl: WSL is running (Wsl.Running), which holds drives open without showing it anywhere.
        public static ConfirmForm AskTake(DiskInfo disk, char letter, bool wsl)
        {
            string details = (letter == '\0'
                ? L.T("A program has the Hades system partition of this drive open, and Windows does not let it be replaced meanwhile. " +
                      "Nothing has been written.")
                : L.F("A program has the Hades system partition of this drive ({0}:) open, and Windows does not let it be replaced " +
                      "meanwhile. Nothing has been written.", letter)) + "\r\n\r\n";
            // (what WSL does when a partition is taken from it has not been seen: the worst that can be
            // expected is said, as something that may happen)
            if (wsl)
                details += L.T(
                    "WSL (Linux on Windows) is running on this PC. It keeps open the disk drives that were connected when it " +
                    "started, even if nothing there uses them, and closing windows does not change that: it may well be what " +
                    "holds this one. Taking the partition from WSL may leave WSL without its Windows drives until WSL is " +
                    "restarted: if you have work in progress there, finish it first, or close WSL and update again.") + "\r\n\r\n";
            details += L.T(
                "You can close whatever has it open and update again, or let the installer release the partition: what those " +
                "programs have open on it stops working for them. Only that partition is released, the one that is " +
                "replaced whole.\r\n\r\n" +
                "If you are copying something from it right now, cancel and wait for the copy to end.");
            return new ConfirmForm(L.T("Windows is using that partition"), false, details, null,
                                   L.T("Release it and update"), disk);
        }

        // ... and when a code for the phone was going into it (KeyJob): the partition is not replaced, only one small file goes in
        public static ConfirmForm AskTakeForCode(DiskInfo disk, bool wsl)
        {
            string details = L.T("A program has this drive open, and Windows lets nothing be written on it meanwhile. Nothing has been written.") + "\r\n\r\n";
            if (wsl) details += WslHolds + "\r\n\r\n";
            details += CloseOrTake + "\r\n\r\n" + L.T("If you are copying something to it right now, cancel and wait for the copy to end.");
            return new ConfirmForm(L.T("Windows is using that drive"), false, details, null, L.T("Release it and continue"), disk);
        }

        // What was found of an image that LibreELEC Hades did not sign, or whose signature does not hold, in one line (the
        // line of the window under the list, for the second; the first sentence of AskUnsigned, for the first)
        public static string OriginText(OriginCheck found)
        {
            string text = OriginWhat(found);
            // (copies of a second download next to it, "SHA256SUMS (1)", were tried too: Release.Check)
            if (found.OtherCopies)
                text = L.Sentences(text, L.T("The other copies of them there (such as SHA256SUMS (1)) are not of this image either."));
            return text;
        }

        static string OriginWhat(OriginCheck found)
        {
            // (what the signed list of releases that "Download..." keeps next to the image says: Channel.CheckCatalog)
            if (found.Catalog)
                switch (found.What)
                {
                    case Found.Withdrawn:
                        return L.F("LibreELEC Hades has withdrawn this release ({0}), most likely for its security: its policy no longer " +
                                   "lets it be installed. Download a newer one.", found.Version);
                    case Found.OtherHash:
                        return L.T("The signed list of releases next to it (hades-releases.json) gives this image another checksum: it " +
                                   "was changed. Download it again.");
                    case Found.NotListed:
                    case Found.NotHashed:
                    case Found.NoList:
                        return L.T("The signed list of releases next to it (hades-releases.json) does not list this image.");
                    default:
                        return L.T("The list of releases next to it (hades-releases.json) does not hold its signature of LibreELEC " +
                                   "Hades. Download the image again.");
                }
            switch (found.What)
            {
                case Found.NoSignature:
                    return L.T("There is no SHA256SUMS.sig next to it.");
                case Found.NoList:
                    return L.T("There is a SHA256SUMS.sig next to it, but no SHA256SUMS.");
                case Found.NotListed:
                case Found.NotHashed:
                    return L.T("The signed SHA256SUMS next to it does not list this image.");
                case Found.NotASignature:
                    return L.T("SHA256SUMS.sig next to it is not a signature of LibreELEC Hades. Download the release again.");
                case Found.OtherKey:
                    return L.T("SHA256SUMS.sig next to it was not made with a key of LibreELEC Hades. Download the release again.");
                case Found.Changed:
                    // (most often a list and a signature of two releases in one folder of downloads)
                    return L.T("SHA256SUMS and SHA256SUMS.sig next to it are not of the same release, or one of them was changed. " +
                               "Put the two of this image's release next to it (download them again, into a folder of their own) " +
                               "and choose it again.");
                case Found.OtherHash:
                    return L.T("The signed SHA256SUMS gives this image another checksum: it was changed. Download it again.");
                default:
                    return L.T("SHA256SUMS or SHA256SUMS.sig next to it cannot be read.");
            }
        }

        // An image that LibreELEC Hades did not sign: written only when the user types a word, after what that means is said.
        // secure: the box of Secure Boot is ticked, so this PC's own key will sign its start.
        public static ConfirmForm AskUnsigned(string imageName, OriginCheck found, bool secure)
        {
            string details = imageName + "\r\n" + OriginText(found) + "\r\n\r\n" + L.T(
                "LibreELEC Hades signs the list of the files of each release (SHA256SUMS, with its signature SHA256SUMS.sig), " +
                "and this installer checks it with the keys of LibreELEC Hades. This image has no such signature, so nothing " +
                "says who made it.\r\n\r\n" +
                "If you downloaded it from the release page of LibreELEC Hades, cancel, put SHA256SUMS and SHA256SUMS.sig of the " +
                "same release next to it, and choose it again, or download it with \"Download...\" in this window. Releases " +
                "before 1.2.3 have no signature.\r\n\r\n" +
                "Write it anyway only if you trust where it comes from, such as an image you built yourself.");
            if (secure)
                details += "\r\n\r\n" + L.T("Secure Boot is ticked: this PC's own key will sign the start of this image, so the PC will trust it.");
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("UNSIGNED");
            return new ConfirmForm(L.T("This image is not signed by LibreELEC Hades"), true, details, word, L.T("Use this image"));
        }

        // The partitions that removing Hades deletes, one line each (its number, its size and its label), as the question names
        // them: the two of Hades; with the whole disk erased (WholeDisk), every partition on it. storageLabel: that of the file
        // system of the storage ("" or null: none is shown but "ext4"; Luks.Name: encrypted).
        public static List<string> RemovalLines(DiskInfo disk, PartitionInfo system, PartitionInfo storage, Operations.Removal how,
                                                string storageLabel)
        {
            var lines = new List<string>();
            foreach (PartitionInfo p in disk.Partitions)
            {
                if (how != Operations.Removal.WholeDisk && p != system && p != storage) continue;
                string label;
                if (p == system) label = Disks.HadesLabel;
                else if (p == storage) label = string.IsNullOrEmpty(storageLabel) ? "ext4" : storageLabel == Luks.Name ? "STORAGE (" + Luks.Name + ")" : storageLabel + " (ext4)";
                // Translators: in the question before Hades is taken off a disk, what is said of a partition of Windows that holds no files
                else if (p.GptType == Disks.ReservedType) label = L.T("reserved by Windows, no files");
                else label = "";
                if (p.Letter != '\0') label += " (" + p.Letter + ":)";
                // Translators: one partition that removing Hades deletes: {0} its number, {1} its size, {2} its label
                lines.Add(L.F("Partition {0}: {1}, {2}", p.Number, Words.Size(p.Size), label));
            }
            return lines;
        }

        // usb: a USB drive, which is then left as a normal drive. deleted: the partitions that go (RemovalLines; null: not named);
        // whole: the whole disk is erased. films: it has a space for films, which stays.
        public static ConfirmForm AskRemove(DiskInfo disk, bool usb = false, List<string> deleted = null, bool whole = false, bool films = false)
        {
            // Translators: what the person types to confirm: a word, or two, in capitals where the language has them; at most 20 characters
            string word = L.T("REMOVE");
            string named = "";
            if (deleted != null && deleted.Count > 0)
                named = (whole ? L.T("The whole disk is erased, with these partitions:")
                                            : L.T("These partitions are deleted:")) +
                        "\r\n" + string.Join("\r\n", deleted.ConvertAll(delegate(string line) { return "•  " + line; }).ToArray()) + "\r\n\r\n";
            if (films && !whole) named += L.T("Your space for films stays, with what it holds.") + "\r\n\r\n";
            // (not ticked: it can take hours, and who keeps the drive does not need it)
            string also = L.T("Overwrite everything it held too"), alsoDetail = L.Sentences(
                L.T("If you are giving the drive away or selling it: this way no recovery program finds your accounts and your settings."),
                L.T("It takes as long as filling the drive, from minutes to hours."),
                L.T("An SSD or a memory stick can keep old pieces where no program reaches: change the passwords that matter too."));
            DiskBar now = new DiskBar(L.T("Now"), DiskMap.Now(disk)), after = new DiskBar(L.T("After"), DiskMap.Removed(disk, whole, usb));
            if (usb)
                return new ConfirmForm(L.T("Remove LibreELEC Hades from this drive"), true,
                                       named + L.T(
                    "LibreELEC Hades is removed from this drive, with everything it has stored (settings, add-ons). A drive with nothing " +
                    "else on it is erased and left as a normal USB drive: one empty exFAT volume, which Windows, Mac and most TVs can " +
                    "read. Another partition that you made on it is not touched.\r\n\r\nNo other disk of this PC is touched."),
                                       word, L.T("Remove LibreELEC Hades"), disk, now, after, also, alsoDetail);
            string details = named + L.T(
                "The Hades partitions on this disk are deleted, with everything Hades has stored (settings, add-ons).\r\n\r\n" +
                "If Hades shares the disk with your files, they are not touched and their partition gets the space back. " +
                "If the whole disk was for Hades, it is left empty and ready for Windows.");
            return new ConfirmForm(L.T("Remove LibreELEC Hades from this disk"), true, details, word, L.T("Remove LibreELEC Hades"), disk, now, after,
                                   also, alsoDetail);
        }
    }
}
