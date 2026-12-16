// LibreELEC Hades installer for Windows: the part of the test of the virtual disk (--vhd-test) that is about Secure Boot. It installs with the box ticked on the
// virtual disk and then updates it, and reads back from the disk, with the readers of the tests, what was written. The firmware of this PC is never written
// here: the request to enrol the key goes to a firmware in memory, and writing to the real one is not allowed in a test (WindowsFirmware.Allowed).
// With an image whose storage has the file of the drive's secrets, it checks the secret of the drive on the disk and its entry in HadesDrives of that firmware,
// after the install, after the update and after Hades is taken off.
// It needs administrator rights like the rest of the test, so it has not been run by the person who wrote it: the user runs it (test-installer.cmd).
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace Hades.Installer
{
    static partial class VhdTest
    {
        // plan: the image, read through. Runs on the disk of the test (Find()); the disk has Hades on it (the blocks before this one leave it there) or is empty:
        // the install erases it in any case, as the test of the whole disk does.
        static void SecureBoot(ImagePlan plan, Action<string, bool> check, Action<string> say, ref int notRun)
        {
            if (plan.SecureState != 1 || plan.Sb == null || !plan.Sb.Known)
            {
                ++notRun;
                say("NOT RUN: this image does not have /secureboot (" + (plan.Sb == null ? "not read through" : plan.Sb.Why) + "): nothing about Secure Boot on the disk.");
                return;
            }
            check("the firmware of this PC is not written by this test", !WindowsFirmware.Allowed);
            // (an image of before 2.0 has no file of the drive's secrets in its storage: then nothing of the secret of the drive is written)
            bool driveFile = DriveFile.Read(DiagFolder.Reader(plan.Sb.Storage), plan.Sb.Storage.Length).Valid;
            var fake = new FakeFirmware();
            var install = new SbJob();
            install.Enabled = true;
            install.Firmware = fake;
            DiskInfo disk = Find();
            Operations.InstallWhole(disk, plan, Place.Internal, false, Quiet, install);
            check("Secure Boot, whole disk: the request to enrol went to the firmware in memory and not to the one of this PC (three variables, the code kept" +
                  (driveFile ? ", and HadesDrives" : "") + ")",
                  install.Enrolled && !install.Manual && install.Code != null && install.Code.Length == 4 && fake.Vars.Count == (driveFile ? 4 : 3) && Enroll.Pending(fake));
            byte[] cert = install.Cert;
            DiskInfo now = Find();
            PartitionInfo system, storage;
            bool has = Disks.FindHades(now, out system, out storage);
            check("Secure Boot, whole disk: Hades is on the disk", has);
            if (!has || cert == null) return;
            string problem;
            string signed1 = Read(now, system, storage, cert, plan, out problem);
            check("Secure Boot, whole disk, read back from the disk: the FATs are alike and sound, bootx64.efi is shim, mmx64.efi is MokManager, grubx64.efi and KERNEL are signed " +
                  "with the key of the PC, HADES-SB.CER is its certificate, and the slot of the storage holds the key" + (problem.Length > 0 ? " (" + problem + ")" : ""),
                  problem.Length == 0);
            if (!driveFile)
            {
                ++notRun;
                say("NOT RUN: the storage of this image has no file of the drive's secrets: nothing of the secret of the drive on the disk.");
            }
            else
                check("Secure Boot, whole disk: the secret of the drive is in its storage, read back from the disk, and its entry, the only one of HadesDrives of " +
                      "the firmware in memory, names the PARTUUID that Windows reads and proves the drive (" + (install.Drive == null ? "not tried" : install.Drive.Note) + ")",
                      install.Drive != null && install.Drive.Written && install.Drive.MapWritten && !install.Drive.WillAsk && Proven(fake, now, storage));
            // an update of that Hades with the box ticked: the key of the disk is read from its slot, the certificate from its system partition, and nothing is enrolled again
            var update = new SbJob();
            update.Enabled = true;
            // (the firmware of the update has what the install left in HadesDrives, and nothing of shim)
            var updateFw = new FakeFirmware();
            byte[] listed = fake.Get(DriveRules.Name, DriveRules.Guid);
            if (listed != null) updateFw.Set(DriveRules.Name, DriveRules.Guid, listed, DriveRules.Attributes);
            updateFw.Log.Clear();
            update.Firmware = updateFw;
            Find();
            Operations.Update(Find(), plan, Place.Internal, false, Quiet, false, update);
            check("Secure Boot, update: the key of the disk is kept (read from its slot), its certificate is the one that was there, and nothing of shim is asked of the firmware",
                  update.KeyKept && !update.NewKey && update.Code == null && !update.Enrolled && !updateFw.Log.Any(l => !l.EndsWith(" " + DriveRules.Name + " 104")) &&
                  update.Cert != null && HexOf(update.Cert) == HexOf(cert));
            now = Find();
            has = Disks.FindHades(now, out system, out storage);
            string after = has ? Read(now, system, storage, cert, plan, out problem) : "";
            check("Secure Boot, update, read back from the disk: all as after the install, with the same key and certificate" + (problem.Length > 0 ? " (" + problem + ")" : ""),
                  has && problem.Length == 0);
            if (driveFile)
                check("Secure Boot, update: the secret of the drive is made again in its own place (the entry of this PC proved the drive before), and that entry, " +
                      "still the only one, proves it (" + (update.Drive == null ? "not tried" : update.Drive.Note) + ")",
                      update.Drive != null && update.Drive.Written && update.Drive.ProvenBefore && install.Drive != null && update.Drive.Place == install.Drive.Place &&
                      updateFw.Log.Count == 1 && has && Proven(updateFw, now, storage));
            // an update without the box: the boot goes back to GRUB alone, the slot keeps the key, nothing is asked of the firmware
            Find();
            Operations.Update(Find(), plan, Place.Internal, false, Quiet, false, null);
            now = Find();
            has = Disks.FindHades(now, out system, out storage);
            byte[] gx = null, bx = null;
            SbSlot slot = null;
            if (has)
            {
                using (FileStream raw = Native.OpenDisk(now.Number, false))
                {
                    var view = new DiskSlice(raw, system.Offset, system.Size);
                    Func<long, int, byte[]> read = DiagFolder.Reader(view, system.Size);
                    bx = SelfTest.ReadFatFile(read, system.Size, "EFI/BOOT/bootx64.efi");
                    gx = SelfTest.ReadFatFile(read, system.Size, "EFI/BOOT/grubx64.efi");
                }
                slot = SbDisk.SlotOnDisk(now.Number, storage);
            }
            check("Secure Boot, an update without the box: /EFI/BOOT/bootx64.efi is GRUB as the image has it (not shim), there is no grubx64.efi and no HADES-SB.CER, and the key is still in the slot",
                  has && bx != null && HexOf(bx) == HexOf(plan.Sb.GrubBytes) && gx == null && SbDisk.CertOnDisk(now.Number, system) == null && slot != null && slot.Valid && !slot.Empty);
            say("   Secure Boot, read back from the disk: after the install, " + signed1 + "; after the update with the box, " + (after.Length > 0 ? after : "no Hades on the disk"));
            // Hades taken off: its entry goes from HadesDrives (here the middle one of three), and the others and the rest of the firmware stay
            if (driveFile && has)
            {
                string uuid = DriveSecret.Uuid(FirmwareBoot.PartitionGuid(now.Number, storage.Offset));
                int at;
                byte[] three = DriveRules.WithEntry(null, "0b9d2c1e-3f4a-4b5c-8d6e-7f8091a2b3c4", Enumerable.Repeat((byte)0xB2, 32).ToArray(), 200, out at);
                three = DriveRules.WithEntry(three, uuid, Enumerable.Repeat((byte)0xA1, 32).ToArray(), 100, out at);
                three = DriveRules.WithEntry(three, "c4b3a291-8f7e-4d6c-9b5a-4e3d2c1b0a9f", Enumerable.Repeat((byte)0xC3, 32).ToArray(), 300, out at);
                var gone = new FakeFirmware();
                gone.Set(DriveRules.Name, DriveRules.Guid, three, DriveRules.Attributes);
                gone.Set(Mok.New, Mok.ShimGuid, new byte[] { 1, 2, 3 }, Mok.Attributes);
                gone.Log.Clear();
                Operations.Uninstall(Find(), plan.Path, Quiet, Place.Internal, gone);
                byte[] two = gone.Get(DriveRules.Name, DriveRules.Guid);
                check("Secure Boot, Hades taken off: its entry goes from HadesDrives (the middle one of three: " + uuid + "), the other two stay byte for byte, and " +
                      "nothing else of the firmware is touched (" + string.Join(", ", gone.Log.ToArray()) + ")",
                      uuid != null && two != null && DriveRules.Count(two) == 2 && two.Skip(16).Take(88).SequenceEqual(three.Skip(16).Take(88)) &&
                      two.Skip(16 + 88).SequenceEqual(three.Skip(16 + 2 * 88)) && gone.Log.Count == 1 &&
                      gone.Get(Mok.New, Mok.ShimGuid).SequenceEqual(new byte[] { 1, 2, 3 }));
            }
        }

        // the list of that firmware has one entry, of the PARTUUID that Windows reads for the storage, and it proves the drive, read from the disk
        static bool Proven(FakeFirmware fw, DiskInfo disk, PartitionInfo storage)
        {
            string uuid = DriveSecret.Uuid(FirmwareBoot.PartitionGuid(disk.Number, storage.Offset));
            byte[] list = fw.Get(DriveRules.Name, DriveRules.Guid);
            if (uuid == null || DriveRules.Count(list) != 1 || !DriveRules.UuidIs(list, 0, uuid)) return false;
            using (FileStream raw = Native.OpenDisk(disk.Number, false))
                return DriveSecret.Proves(list, uuid, DriveSecret.Exact(new DiskSlice(raw, storage.Offset, storage.Size), storage.Size), storage.Size);
        }

        static string HexOf(byte[] b) { return Words.Hex(b); }

        // What is on the disk, read through the physical drive: "" when it is all as it has to be, in problem what is not.
        static string Read(DiskInfo now, PartitionInfo system, PartitionInfo storage, byte[] cert, ImagePlan plan, out string problem)
        {
            problem = "";
            using (FileStream raw = Native.OpenDisk(now.Number, false))
            {
                var view = new DiskSlice(raw, system.Offset, system.Size);
                Func<long, int, byte[]> read = DiagFolder.Reader(view, system.Size);
                string sound = SelfTest.FatProblems(read, system.Size);
                if (sound != null) { problem = sound; return "not sound"; }
                byte[] bx = SelfTest.ReadFatFile(read, system.Size, "EFI/BOOT/bootx64.efi"), mx = SelfTest.ReadFatFile(read, system.Size, "EFI/BOOT/mmx64.efi");
                byte[] gx = SelfTest.ReadFatFile(read, system.Size, "EFI/BOOT/grubx64.efi"), kx = SelfTest.ReadFatFile(read, system.Size, "KERNEL");
                byte[] cx = SelfTest.ReadFatFile(read, system.Size, "HADES-SB.CER");
                if (bx == null || HexOf(bx) != HexOf(plan.Sb.ShimBytes)) problem += " bootx64.efi is not shim;";
                if (mx == null || HexOf(mx) != HexOf(plan.Sb.MmBytes)) problem += " mmx64.efi is not MokManager;";
                if (gx == null || Authenticode.Verify(gx, cert) != null) problem += " grubx64.efi is not signed with the certificate;";
                if (kx == null || Authenticode.Verify(kx, cert) != null) problem += " KERNEL is not signed with the certificate;";
                if (cx == null || HexOf(cx) != HexOf(cert)) problem += " HADES-SB.CER is not the certificate;";
                SbSlot slot = SbSlot.Read(DiagFolder.Reader(new DiskSlice(raw, storage.Offset, storage.Size), storage.Size), storage.Size);
                if (!slot.Valid || slot.KeyPem == null) problem += " the slot has no key;";
                else
                {
                    using (SbKey key = SbKey.FromPem(slot.KeyPem))
                        if (SbCert.Check(cert, key) != null) problem += " the key of the slot is not the certificate's;";
                }
            }
            problem = problem.Trim();
            return problem.Length == 0 ? "as it has to be" : "wrong";
        }
    }
}
