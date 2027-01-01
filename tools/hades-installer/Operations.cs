// LibreELEC Hades installer for Windows: the three ways of putting Hades on a disk, and taking it off again.
// Nothing here asks the user anything: the window does that before it calls these. Each of them looks the
// disk up again and refuses when it is not the one that was chosen or is no longer one that may be written.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;

namespace Hades.Installer
{
    static class Operations
    {
        public delegate void Report(int permille, string text);

        const long MiB = 1024 * 1024;
        public const long StorageLeast = 8 * 1024 * MiB; // the least room for /storage next to the data of a disk

        static long Down(long value) { return value / MiB * MiB; }
        static long Up(long value) { return (value + MiB - 1) / MiB * MiB; }

        // The disk as it is now, when it is still the chosen one and may still be changed in the way that is
        // meant. keep: what must not be erased, as it is now (Disks.Keeping, with the image that is used).
        // erases: the whole disk is about to be erased, which a disk that holds this program, the image or
        // the files of the user never is (Disks.Refusal).
        public static DiskInfo Current(DiskInfo chosen, Place place, long imageSize, Keep keep, bool erases)
        {
            List<string> guarded = Disks.Protected();
            foreach (DiskInfo d in Disks.List())
            {
                if (d.Number != chosen.Number) continue;
                // the same disk, by what identifies it and by where Windows opens it, with the partition table that it had
                if (!d.SameAs(chosen) || !d.SameTable(chosen))
                    throw new InvalidOperationException(L.T("The disk has changed since you chose it. Nothing was written: choose it again."));
                string why = Disks.Refusal(d, place, imageSize, keep, guarded, erases);
                if (why != null)
                    throw new InvalidOperationException(L.Sentences(L.T("The disk can no longer be used."), why));
                return d;
            }
            throw new InvalidOperationException(L.T("The disk is no longer connected. Nothing was written."));
        }

        // What is said when the disk is no longer the one that was chosen (DiskPin), by how far the work had gone
        internal static string ChangedBefore
        {
            get { return L.T("The drive changed while it was being prepared. Nothing was written: start again."); }
        }

        static string ChangedErased
        {
            get
            {
                return L.T("The drive changed after it was erased, so nothing more was written to it or to any other drive. Start again.");
            }
        }

        static string ChangedDeleted
        {
            get
            {
                return L.T("The drive changed while LibreELEC Hades was being removed from it, so nothing more was done to it or to any " +
                           "other drive. Disk Management in Windows shows what is left on it.");
            }
        }

        static string ChangedShrunk
        {
            get { return L.T("The drive changed while room was being made on it, so nothing more was done to it or to any other drive."); }
        }

#if HADES_TESTS
        // Tests only (VhdTest): called at the named steps of the work on a disk, where a test changes what the PC has
        public static Action<string> Step;
        // Tests only (SelfTest.SameAsBefore): what the window asks for is given to it, in words, and nothing is done
        public static Action<string> Asked;
#endif

        internal static void At(string step)
        {
#if HADES_TESTS
            if (Step != null) Step(step);
#endif
        }

        // rate: bytes a second (Countdown); 0: not known
        static string StageText(string stage, long done, long total, double rate = 0)
        {
            string a = Words.Size(done), b = Words.Size(total);
            if (stage == Engine.Verifying) return Countdown.Line(L.F("Verifying...  {0} of {1}", a, b), total - done, rate);
            if (stage == Engine.Writing) return Countdown.Line(L.F("Writing...  {0} of {1}", a, b), total - done, rate, true);
            if (stage == Engine.Reading) return L.F("Reading the image...  {0} of {1}", a, b);
            return L.F("Checking the image...  {0} of {1}", a, b);
        }

        internal static Engine.Progress Bar(Report report)
        {
            // (writing and reading back go each at its own pace)
            Countdown writing = new Countdown(), verifying = new Countdown();
            return delegate(string stage, long done, long total)
            {
                double part = total > 0 ? (double)done / total : 0;
                // writing is the first 60 % of the bar, reading back the rest
                int permille = (int)(stage == Engine.Verifying ? 600 + 400 * part : 50 + 550 * part);
                report(permille, StageText(stage, done, total, (stage == Engine.Verifying ? verifying : writing).At(done)));
            };
        }

        // The image read through before it is written, the first 5 % of the bar
        static Engine.Progress ScanBar(Report report)
        {
            return delegate(string stage, long done, long total)
            {
                double part = total > 0 ? (double)done / total : 0;
                report((int)(50 * part), StageText(stage, done, total));
            };
        }

        // The whole disk for Hades: everything on it is erased and the image is written as it is (USB), or
        // with its boot menus and its partition table changed for a disk inside the PC. diagnostics: with
        // the switch of its diagnostics turned on, and their kernel line (Engine.DiagnosticsKernelLine). answers: what its first start
        // finds answered (Setup). hades: the bytes of a USB drive that are for Hades, and the rest is a space for films (Films); 0: all of it.
        public static WriteResult InstallWhole(DiskInfo disk, ImagePlan plan, Place place, bool diagnostics, Report report, SbJob secure = null,
                                               Pace pace = null, Setup answers = null, long hades = 0)
        {
#if HADES_TESTS
            if (Asked != null)
            {
                Asked("whole " + place + " disk " + disk.Number + " <- " + System.IO.Path.GetFileName(plan.Path) + ", diagnostics " + diagnostics + ", secure " +
                      (secure != null) + (answers != null ? ", answers " + answers.Fields() : "") + (hades > 0 ? ", " + hades + " bytes for Hades" : ""));
                return new WriteResult();
            }
#endif
            try
            {
                return InstallWholeCore(disk, plan, place, diagnostics, report, secure != null && secure.Enabled ? secure : null, pace, answers, hades);
            }
            finally { if (secure != null) secure.Dispose(); }
        }

        static WriteResult InstallWholeCore(DiskInfo disk, ImagePlan plan, Place place, bool diagnostics, Report report, SbJob secure, Pace pace,
                                            Setup answers, long hades)
        {
            // (an image for a USB drive that has not been read through is, once: for the identifiers of its own that the disk gets
            // (Identity), which are wherever its menus name its partitions; and with them where its kernel line of the diagnostics
            // is, and where the boot loader and the kernel are for Secure Boot)
            if (!plan.Scanned) plan = Engine.Plan(plan.Path, true, ScanBar(report), null);
            report(0, L.T("Preparing the disk..."));
            SbBuild build = secure != null ? secure.PrepareInstall(plan) : null;
            Ids ids = Identity.New(plan, true);
            List<Patch> patches = Engine.Patches(plan, place == Place.Internal, true, null, diagnostics, null, build, ids, answers);
            if (hades > 0 && place != Place.Usb) throw new InvalidOperationException("a space for films inside the PC");
            Films films = hades > 0 ? new Films(disk.Size, hades) : null;
            if (films != null) patches = films.Put(plan, patches);
            ImageFile.Confirm(plan.Path);
            DiskInfo now = Current(disk, place, plan.Size, Disks.Keeping(plan.Path), true);
            At("current");
            using (DiskPin pin = DiskPin.Take(now, true, ChangedBefore))
                return InstallWholeOn(pin, disk, plan, place, diagnostics, report, secure, ids, patches, pace, films);
        }

        // A disk that is held and is going to be written whole, erased
        internal static void Erase(DiskPin pin, DiskInfo disk)
        {
            // Each volume of the disk written out and dismounted first, taken from the programs that have it open: Windows
            // erases a disk whose volume is in use all the same, and what that volume still had to write must not land on
            // the partitions that are written in its place (Native.FlushAndDismount). Then the disk is erased at once.
            foreach (PartitionInfo p in pin.Disk.Partitions) pin.FlushAndDismount(p);
            Disks.Clear(pin);
            pin.Stage = ChangedErased;
            At("erased");
            System.Threading.Thread.Sleep(1500);
            // erasing leaves a disk without partitions; what identifies it has to be the same
            DiskInfo after = pin.Now();
            if (!after.SameAs(disk) || after.Partitions.Count != 0) throw pin.Changed();
        }

        static WriteResult InstallWholeOn(DiskPin pin, DiskInfo disk, ImagePlan plan, Place place, bool diagnostics, Report report,
                                          SbJob secure, Ids ids, List<Patch> patches, Pace pace, Films films)
        {
            Erase(pin, disk);
            WriteResult result;
            using (FileStream target = pin.OpenWhole(true))
            {
                result = Engine.WriteWhole(plan, pace == null ? target : pace.Around(target), disk.Size, patches, Bar(report), null, films);
                Sample(pace, target, plan.System.Start, plan.System.Size, result.Verified);
            }
            Disks.Refresh(disk.Number);
            Log.Line("whole " + place + (diagnostics ? ", diagnostics on (" + Engine.DiagnosticsKernelLineSummary(plan) + ")" : "") + ": " +
                     result.Bytes + " bytes, written " + result.Written + ", read back " + result.ReadBack + "; " + ids.Summary(plan) +
                     (films != null ? "; " + films.Summary() : ""));
            if (!result.Verified) throw new IOException(Mismatch);
            // (only now, with everything written and read back: the request to the firmware, and the secret of the drive in its storage,
            // whose PARTUUID is the one that the partition table was given, as Windows reads it from the disk)
            if (secure != null)
            {
                secure.Finish();
                DiskInfo written = null;
                try { written = pin.Now(); }
                catch (DiskChangedException) { }
                PartitionInfo system, storage;
                if (written != null && Disks.FindHades(written, out system, out storage))
                {
                    Guid seen = pin.PartitionGuid(storage.Offset);
                    if (seen != Guid.Empty && ids.Disk != Guid.Empty && seen != ids.Storage)
                        secure.NoDrive("Windows reads the storage as " + seen.ToString("D") + ", and the partition table was given " + ids.Storage.ToString("D"));
                    else ProveDrive(secure, pin, storage, seen != Guid.Empty ? seen : ids.Storage);
                }
                else secure.NoDrive("the storage of the disk that was written was not found");
            }
            return result;
        }

        // How fast the drive reads small pieces (Pace), in what was just written and read back
        static void Sample(Pace pace, System.IO.Stream target, long from, long length, bool verified)
        {
            if (pace == null || !verified) return;
            pace.Sample(target, from, length);
            Log.Line("speed: " + pace);
        }

        // The secret of the drive (SbJob.ProveDrive) in the storage of a disk that was just written: through a handle of the partition,
        // read back through a handle of the whole disk, both on the disk of the pin. Never throws.
        internal static void ProveDrive(SbJob secure, DiskPin pin, PartitionInfo storage, Guid partUuid)
        {
            try
            {
                using (FileStream s = pin.OpenPartition(storage.Number, storage.Offset, storage.Size))
                    secure.ProveDrive(s, storage.Size, DriveSecret.Uuid(partUuid), delegate(long at, int count)
                    {
                        using (FileStream raw = pin.OpenWhole(false))
                            return DriveSecret.Exact(new DiskSlice(raw, storage.Offset, storage.Size), storage.Size)(at, count);
                    });
            }
            catch (Exception e) { secure.NoDrive("the storage could not be opened (" + e.Message + ")"); }
        }

        public static string Mismatch
        {
            get
            {
                return L.T("What was written does NOT match the image. Do not start the PC from that disk. " +
                           "The usual cause is a faulty USB stick or a failing USB port: try another port or another drive.");
            }
        }

        // (the window says it too, before it lets the user ask)
        public static string AlreadyThere
        {
            get
            {
                return L.T("That disk already has Hades: update it, or remove it before installing it again next to your files.");
            }
        }

        static string NotFound
        {
            get
            {
                return L.T("Hades was not found on that disk. Nothing was touched.");
            }
        }

        // Neither of the two partitions of Hades is written over or deleted while this program or the image
        // that is used is on it (Disks.KeptOnHades): what is said then.
        static InvalidOperationException OnHades(PartitionInfo held)
        {
            return new InvalidOperationException(held.Letter != '\0'
                ? L.F("This program or the image is on a partition of the Hades of that disk ({0}:), which would be lost. Copy them to " +
                      "another disk and start this program from there. Nothing was touched.", held.Letter)
                : L.T("This program or the image is on a partition of the Hades of that disk, which would be lost. Copy them to " +
                      "another disk and start this program from there. Nothing was touched."));
        }

        public enum Removal { Refused, WholeDisk, Partitions }

        // How Hades is taken off a disk: nothing else decides it. Refused: this program or the image that
        // is chosen is on one of its two partitions (held). WholeDisk: the disk has nothing but Hades and
        // is erased. Partitions: its two partitions are deleted and "before", the volume with a letter that
        // ends where they start, gets the room back (null: there is none, and the room is left unallocated).
        public static Removal HowToRemove(DiskInfo now, PartitionInfo system, PartitionInfo storage, Keep keep,
                                          out PartitionInfo held, out PartitionInfo before)
        {
            before = null;
            held = Disks.KeptOnHades(now, system, storage, keep);
            if (held != null) return Removal.Refused;
            if (Disks.OnlyHades(now, system, storage, keep)) return Removal.WholeDisk;
            foreach (PartitionInfo p in now.Partitions)
                if (p.Letter != '\0' && p.End <= system.Offset && system.Offset - p.End <= 16 * MiB) before = p;
            return Removal.Partitions;
        }

        // What a volume could give to Hades, in bytes (0: nothing). least: what the volume has to keep.
        public static long Spare(int disk, PartitionInfo volume, ImagePlan plan, out long least)
        {
            long most;
            Disks.SupportedSize(disk, volume.Number, out least, out most);
            long spare = Down(volume.Size - least) - 2 * MiB;
            return spare >= plan.System.Size + StorageLeast ? spare : 0;
        }

        // Hades next to what a disk already has: one of its volumes is made smaller, and two partitions
        // are added in the room that leaves. No file of the disk is touched.
        public static void InstallBeside(DiskInfo disk, PartitionInfo volume, long storageSize, ImagePlan plan, bool diagnostics,
                                         Report report, SbJob secure = null, Pace pace = null, Setup answers = null)
        {
#if HADES_TESTS
            if (Asked != null)
            {
                Asked("beside disk " + disk.Number + " volume " + volume.Letter + " storage " + storageSize + " <- " + System.IO.Path.GetFileName(plan.Path) +
                      ", diagnostics " + diagnostics + ", secure " + (secure != null) + (answers != null ? ", answers " + answers.Fields() : ""));
                return;
            }
#endif
            try
            {
                InstallBesideCore(disk, volume, storageSize, plan, diagnostics, report, secure != null && secure.Enabled ? secure : null, pace, answers);
            }
            finally { if (secure != null) secure.Dispose(); }
        }

        static void InstallBesideCore(DiskInfo disk, PartitionInfo volume, long storageSize, ImagePlan plan, bool diagnostics,
                                      Report report, SbJob secure, Pace pace, Setup answers)
        {
            if (!plan.Scanned || !plan.StorageAnywhere)
                throw new InvalidOperationException(L.T(
                    "This Hades image cannot be installed next to the data of a disk. A more recent one is needed."));
            if (!Native.Uefi)
                throw new InvalidOperationException(L.T("This PC does not start by UEFI: Hades can only be installed on a USB drive."));
            SbBuild build = secure != null ? secure.PrepareInstall(plan) : null;
            // (the GUIDs of the two partitions are Windows', which makes them)
            Ids ids = Identity.New(plan, false);
            List<Patch> patches = Engine.Patches(plan, true, false, null, diagnostics, null, build, ids, answers);
            // (nothing is erased: the disk may be the one that this program or the image is on)
            ImageFile.Confirm(plan.Path);
            Keep keep = Disks.Keeping(plan.Path);
            DiskInfo now = Current(disk, Place.Internal, plan.Size, keep, false);
            if (now.PartitionStyle != 2)
                throw new InvalidOperationException(L.T("The disk does not use a GPT partition table."));
            PartitionInfo hadSystem, hadStorage;
            if (Disks.FindHades(now, out hadSystem, out hadStorage))
                throw new InvalidOperationException(AlreadyThere);
            PartitionInfo target = null;
            foreach (PartitionInfo p in now.Partitions)
                if (p.Number == volume.Number && p.Offset == volume.Offset && p.Size == volume.Size && p.Letter == volume.Letter) target = p;
            if (target == null || target.Letter == '\0')
                throw new InvalidOperationException(L.T("The chosen partition has changed. Nothing was touched: choose it again."));
            VolumeInfo info = Disks.Volume(target.Letter);
            if (!info.Ready || info.FileSystem != "NTFS")
                throw new InvalidOperationException(L.T("The chosen partition is not NTFS."));
            if (Disks.Encrypted(target.Letter) == 1)
                throw new InvalidOperationException(
                    // (a disk that holds what must be kept cannot be used whole)
                    Disks.Kept(now, keep) == null
                        ? L.F("Partition {0}: is encrypted with BitLocker. Decrypt it first, or use the whole disk.", target.Letter)
                        : L.F("Partition {0}: is encrypted with BitLocker. Decrypt it first.", target.Letter));
            storageSize = Down(storageSize);
            long need = plan.System.Size + storageSize;
            long least;
            long spare = Spare(disk.Number, target, plan, out least);
            if (storageSize < StorageLeast || need > spare)
                throw new InvalidOperationException(L.F(
                    "Partition {0}: cannot give up that much space (it can give up {1}).", target.Letter, Words.Size(spare)));

            At("current");
            using (DiskPin pin = DiskPin.Take(now, true, ChangedBefore))
                BesideOn(pin, target, need, plan, diagnostics, report, secure, ids, patches, pace);
        }

        static void BesideOn(DiskPin pin, PartitionInfo target, long need, ImagePlan plan, bool diagnostics, Report report, SbJob secure,
                             Ids ids, List<Patch> patches, Pace pace)
        {
            long oldSize = target.Size, oldEnd = target.End;
            PartitionInfo system = null, storage = null;
            bool shrunk = false;
            try
            {
                report(10, L.F("Making room on {0}: (Windows moves files if it needs to; this can take a while)...", target.Letter));
                Disks.Resize(pin, target.Number, target.Offset, Down(oldSize - need));
                shrunk = true;
                pin.Stage = ChangedShrunk;
                PartitionInfo small = null;
                foreach (PartitionInfo p in pin.Now().Partitions)
                    if (p.Number == target.Number && p.Offset == target.Offset) small = p;
                if (small == null || small.End > oldEnd - need)
                    throw new InvalidOperationException(L.T("The partition did not end up the size that was asked for."));
                long systemAt = Up(small.End);
                long storageAt = systemAt + plan.System.Size;
                long storageRoom = Down(oldEnd - storageAt);
                if (storageRoom < plan.Storage.Size)
                    throw new InvalidOperationException(L.T("Not enough room was left."));

                report(30, L.T("Creating the Hades partitions..."));
                system = Disks.Create(pin, systemAt, plan.System.Size, Disks.EfiType);
                storage = Disks.Create(pin, storageAt, storageRoom, Disks.LinuxType);
                At("created");
                if (system.Size < plan.System.Size || storage.Size < plan.Storage.Size || system.Offset < small.End ||
                    storage.Offset < system.End || storage.End > oldEnd)
                    throw new InvalidOperationException(L.T("The new partitions are not where they were asked for."));
                Log.Line("beside" + (diagnostics ? ", diagnostics on (" + Engine.DiagnosticsKernelLineSummary(plan) + ")" : "") + ": volume " +
                         target.Letter + ": " + oldSize + " -> " + small.Size +
                         "; system #" + system.Number + " at " +
                         system.Offset + " (" + system.Size + "); storage #" + storage.Number + " at " + storage.Offset + " (" + storage.Size + "); " +
                         ids.Summary(plan));

                var parts = new Engine.Target[2];
                using (FileStream storageStream = pin.OpenPartition(storage.Number, storage.Offset, storage.Size))
                using (FileStream systemStream = pin.OpenPartition(system.Number, system.Offset, system.Size))
                {
                    parts[0] = new Engine.Target();
                    parts[0].Stream = pace == null ? systemStream : pace.Around(systemStream);
                    parts[0].Capacity = system.Size;
                    parts[0].From = plan.System.Start;
                    parts[0].Length = plan.System.Size;
                    parts[1] = new Engine.Target();
                    parts[1].Stream = storageStream;
                    parts[1].Capacity = storage.Size;
                    parts[1].From = plan.Storage.Start;
                    parts[1].Length = plan.Storage.Size;
                    Engine.Write(plan, parts, patches, Bar(report), null);
                    Sample(pace, systemStream, 0, plan.System.Size, parts[0].Result.Verified && parts[1].Result.Verified);
                }
                Log.Line("beside: system written " + parts[0].Result.Written + ", read back " + parts[0].Result.ReadBack +
                         "; storage written " + parts[1].Result.Written + ", read back " + parts[1].Result.ReadBack);
                if (!parts[0].Result.Verified || !parts[1].Result.Verified) throw new IOException(Mismatch);
                Disks.Refresh(pin.Number);
                if (secure != null)
                {
                    secure.Finish();
                    // (the PARTUUID of the storage is the one that Windows gave it)
                    ProveDrive(secure, pin, storage, pin.PartitionGuid(storage.Offset));
                }
            }
            catch (Exception e)
            {
                Log.Line("beside failed: " + e);
                string undone = "";
                At("undo");
                try
                {
                    report(0, L.T("It could not be completed. Undoing the changes..."));
                    // (each step of it on the disk that was changed, and on no other: DiskPin)
                    if (storage != null) Disks.Delete(pin, storage.Number, storage.Offset);
                    if (system != null) Disks.Delete(pin, system.Number, system.Offset);
                    if (shrunk) Disks.Resize(pin, target.Number, target.Offset, oldSize);
                    undone = shrunk ? L.F("It has been undone: {0}: is back to its size and your files are as they were.", target.Letter)
                                    : L.T("Nothing on the disk was changed.");
                }
                catch (DiskChangedException again)
                {
                    Log.Line("undo stopped: " + again.Message);
                    undone = L.F("It could not be undone, because the drive is no longer the one that you chose: your files are still on " +
                                 "{0}:, but it may have been left smaller. Disk Management in Windows can extend it again.", target.Letter);
                }
                catch (Exception again)
                {
                    Log.Line("undo failed: " + again);
                    undone = L.F("It could not be undone completely ({0}): your files are still on {1}:, but some space may have been left " +
                                 "unallocated. Use \"Remove LibreELEC Hades\" or Disk Management in Windows.", again.Message, target.Letter);
                }
                throw new InvalidOperationException(L.Sentences(e.Message, undone), e);
            }
        }

        // Hades is already on the disk: its system partition is replaced by the one of the image, and its
        // storage partition, with what the user has there, is not touched. The boot menus of the image are
        // made to name that storage, and on a disk inside the PC they are changed as when it is installed
        // there (Engine.ForInternalDisk). diagnostics: with the switch of its diagnostics turned on. What the
        // diagnostics had saved on the old system partition (the folder hades-diag) is read from it before it
        // is written over and goes into the new one (DiagFolder); what became of it is returned, and whatever
        // goes wrong with it leaves the update as it would be without it. So do the choices of the start that
        // the old boot menus keep (how long they wait, the kernel options of Kodi's display: BootMenus), with
        // what became of them in the same result (DiagKeep.Boot).
        // A system partition that some program has open is left alone (PartitionInUseException), unless
        // take says to take it from that program (Native.OpenPartition): the user is asked first.
        // twin: another connected drive that is a copy of this one (FindTwin), as the question before it said; null: none.
        public static DiagKeep Update(DiskInfo disk, ImagePlan plan, Place place, bool diagnostics, Report report, bool take = false,
                                      SbJob secure = null, Twin twin = null, Pace pace = null)
        {
#if HADES_TESTS
            if (Asked != null)
            {
                Asked("update " + place + " disk " + disk.Number + " <- " + System.IO.Path.GetFileName(plan.Path) + ", diagnostics " + diagnostics + ", take " + take +
                      ", secure " + (secure != null) + ", twin " + (twin != null));
                return null;
            }
#endif
            try
            {
                return UpdateCore(disk, plan, place, diagnostics, report, take, secure != null && secure.Enabled ? secure : null, twin, pace);
            }
            finally { if (secure != null) secure.Dispose(); }
        }

        static DiagKeep UpdateCore(DiskInfo disk, ImagePlan plan, Place place, bool diagnostics, Report report, bool take, SbJob secure, Twin twin,
                                   Pace pace)
        {
            report(0, L.T("Preparing the update..."));
            // (only the system partition of Hades is written, through a handle that cannot write outside it)
            ImageFile.Confirm(plan.Path);
            Keep keep = Disks.Keeping(plan.Path);
            DiskInfo now = Current(disk, place, 0, keep, false);
            At("current");
            using (DiskPin pin = DiskPin.Take(now, true, ChangedBefore))
                return UpdateOn(pin, plan, diagnostics, report, take, secure, keep, twin, pace);
        }

        // What names the LibreELEC Hades of a disk (Twin), read only
        static Twin.Marks MarksOf(DiskInfo d, PartitionInfo system, PartitionInfo storage)
        {
            var m = new Twin.Marks();
            m.Number = d.Number;
            m.Name = d.ShownName;
            m.Size = Words.Size(d.Size);
            m.HasSerial = Disks.BootSerial(d.Number, system, out m.Serial);
            m.StorageFs = Disks.StorageUuid(d.Number, storage);
            Guid a = FirmwareBoot.PartitionGuid(d.Number, system.Offset), b = FirmwareBoot.PartitionGuid(d.Number, storage.Offset);
            if (a != Guid.Empty && b != Guid.Empty) m.Partitions = a.ToString("D") + " " + b.ToString("D");
            return m;
        }

        // Another connected drive that is a copy of this one, which is about to be updated, or null. Reads only, and only the disks
        // that the installer would offer (FirmwareBoot.HadesDisks): never the disk of Windows nor a protected one. A copy inside
        // the same PC that Windows keeps offline, because the two have one GUID, is looked at as well. Never throws: a drive that
        // cannot be read is no reason not to update this one.
        public static Twin FindTwin(DiskInfo disk)
        {
            try
            {
                PartitionInfo system, storage;
                if (!Disks.FindHades(disk, out system, out storage)) return null;
                Keep all = Disks.Keeping(null), windows = new Keep();
                windows.Windows = all.Windows;
                windows.WindowsDisks.AddRange(all.WindowsDisks);
                List<string> guarded = Disks.Protected();
                var others = new List<Twin.Marks>();
                foreach (DiskInfo d in Disks.List())
                {
                    if (d.Number == disk.Number || d.PartitionStyle != 2) continue;
                    bool offline = d.IsOffline;
                    d.IsOffline = d.IsReadOnly = false; // (it is only read)
                    string why = Disks.Classify(d, d.Removable ? Place.Usb : Place.Internal, 0, windows, guarded);
                    PartitionInfo otherSystem, otherStorage;
                    if (why != null || !Disks.FindHades(d, out otherSystem, out otherStorage)) continue;
                    others.Add(MarksOf(d, otherSystem, otherStorage));
                    Log.Line("copies: disk " + d.Number + " has Hades too" + (offline ? " (offline in Windows)" : ""));
                }
                if (others.Count == 0) return null;
                Twin twin = Twin.Of(MarksOf(disk, system, storage), others);
                if (twin == null) return null;
                string no;
                using (FileStream raw = Native.OpenDisk(disk.Number, false))
                    twin.StorageCanChange = Identity.StorageCopies(DiagFolder.Reader(new DiskSlice(raw, storage.Offset, storage.Size), storage.Size),
                                                                   storage.Size, out no) != null;
                Log.Line("copies: disk " + disk.Number + " and another one share" + (twin.Serial ? " the serial number of the boot partition" : "") +
                         (twin.StorageFs ? " the UUID of the storage" + (twin.StorageCanChange ? "" : " (not changed: " + no + ")") : "") +
                         (twin.Partitions ? " the GUIDs of the partitions" : ""));
                return twin;
            }
            catch (Exception e)
            {
                Log.Line("copies: could not be looked for: " + e.Message);
                return null;
            }
        }

        // (what is read of the disk before its system partition is taken is read while the pin says that it is that disk: what is
        // decided from it is about that disk)
        static DiagKeep UpdateOn(DiskPin pin, ImagePlan plan, bool diagnostics, Report report, bool take, SbJob secure, Keep keep, Twin twin,
                                 Pace pace)
        {
            DiskInfo now = pin.Disk;
            PartitionInfo system, storage;
            if (!Disks.FindHades(now, out system, out storage))
                throw new InvalidOperationException(NotFound);
            PartitionInfo held = Disks.KeptOnHades(now, system, storage, keep);
            if (held != null) throw OnHades(held);
            if (system.Size < plan.System.Size)
                throw new InvalidOperationException(L.F(
                    "The system partition of that disk is {0} and the one of this image is {1}: it cannot be updated, it has to be " +
                    "installed from scratch. Nothing was touched.", Words.Size(system.Size), Words.Size(plan.System.Size)));
            // (while its storage is being encrypted, what is on the system partition is part of it)
            using (FileStream raw = Native.OpenDisk(now.Number, false))
            {
                Func<long, int, byte[]> read = DiagFolder.Reader(new DiskSlice(raw, system.Offset, system.Size), system.Size);
                string whyNot;
                Fat16 fat = Fat16.Open(read, system.Size, out whyNot);
                if (fat != null && Luks.Working(fat)) throw new InvalidOperationException(L.Sentences(Luks.LetItFinish, L.T("Nothing was touched.")));
            }
            string existing = Disks.StorageUuid(now.Number, storage);
            if (existing == null)
                throw new InvalidOperationException(L.T(
                    "The Hades storage on that disk cannot be read (the partition that keeps your settings does not have the " +
                    "expected format). Nothing was touched."));
            // the serial number of its boot partition, which the new one keeps (Identity): its boot menus name it, and it is never
            // given that of the image; a new one only where another connected drive is a copy of this one, as the question said (twin)
            uint serial;
            if (!Disks.BootSerial(now.Number, system, out serial)) throw new InvalidOperationException(NotFound);
            Ids ids = Identity.Keep(twin != null && twin.Serial ? Identity.NewSerial(serial, plan.Id.ImageSerial) : serial);
            // (and so the UUID of its storage, where that is only its superblocks: written once the system partition was taken)
            string renewed = twin != null && twin.StorageFs && twin.StorageCanChange ? Identity.NewUuid() : null;
            if (renewed != null)
            {
                Log.Line("update: the storage gets the UUID " + renewed + " (it has " + existing + ", as a copy of this drive)");
                existing = renewed;
            }
            // Secure Boot: which key signs, from the state of the disk (read only): the certificate on its system partition, the key slot of its
            // storage. A key that is made new goes into the slot only once the system partition has been taken, further down.
            SbBuild build = null;
            bool writeSlot = false;
            if (secure != null)
            {
                if (Disks.StorageLabel(now.Number, storage) == Luks.Name)
                    throw new SecureKeyException(2, L.T(
                        "The storage of this Hades is encrypted, and its Secure Boot key is in it: this program cannot read it. Update from inside Hades, which " +
                        "signs with that key. Nothing was changed."));
                byte[] oldCert = SbDisk.CertOnDisk(now.Number, system);
                SbSlot slot = null;
                try { slot = SbDisk.SlotOnDisk(now.Number, storage); }
                catch (Exception e) { Log.Line("secure boot: the key slot could not be read: " + e.Message); }
                build = secure.PrepareUpdate(plan, oldCert, slot, out writeSlot);
            }
            List<Patch> patches = Engine.Patches(plan, !now.Removable, false, existing, diagnostics, null, build, ids);
            Log.Line("update" + (diagnostics ? ", diagnostics on (" + Engine.DiagnosticsKernelLineSummary(plan) + ")" : "") +
                     (take ? ", taking the partition if it is in use" : "") +
                     ": system #" + system.Number + " at " + system.Offset + "; the storage is " + existing +
                     " (the image names " + plan.StorageUuid + "); the boot partition is " + Identity.SerialText(serial) +
                     (ids.Serial != serial ? ", and is now " + Identity.SerialText(ids.Serial) + ", as a copy of this drive has that one" : "") +
                     " (the image's is " + (plan.Id.SerialText ?? "?") + ")");
            var part = new Engine.Target();
            DiagKeep kept;
            using (FileStream stream = pin.OpenPartition(system.Number, system.Offset, system.Size, true, take))
            {
                // what the old boot menus say of the start (their wait, the kernel options of Kodi's display), carried into
                // the new ones (BootMenus): read before anything is written, and so the patches are made again with it
                BootChoices boot = BootMenus.Read(DiagFolder.Reader(stream, system.Size), system.Size);
                // (the serial number, read again now that the partition is this program's alone: it is the one that was read)
                uint again;
                if (!Identity.SerialOf(DiagFolder.Reader(stream, system.Size)(0, 512), out again) || again != serial)
                    throw new InvalidOperationException(L.T("The disk has changed since you chose it. Nothing was written: choose it again."));
                patches = Engine.Patches(plan, !now.Removable, false, existing, diagnostics, boot, build, ids);
                var bootKept = new BootKept();
                bootKept.Old = boot;
                bootKept.ImageKnows = plan.HasBootChoices;
                bootKept.ImageWait = plan.BootWait;
                bootKept.Patches = BootMenus.Keep(plan, boot).Count;
                Log.Line("update: " + bootKept.Summary());
                report(30, L.T("Reading what the diagnostics saved..."));
                kept = DiagFolder.Prepare(plan, stream, system.Size, patches);
                kept.Boot = bootKept;
                Log.Line("update: hades-diag before writing: " + kept.Summary());
                Log.Line("update: files of the choices of the start: " + kept.Chosen.Summary());
                var all = new List<Patch>(patches);
                all.AddRange(kept.Patches);
                part.Stream = pace == null ? stream : pace.Around(stream);
                part.Capacity = system.Size;
                part.From = plan.System.Start;
                part.Length = plan.System.Size;
                // the new key into the slot of the storage (an empty slot, of a clean file system), before the system partition is written: if it
                // does not go in, nothing was written, and if the system partition then fails the key is there for the next try
                if (writeSlot)
                {
                    report(40, L.T("Saving the key of this PC in the Hades storage..."));
                    using (FileStream slotStream = pin.OpenPartition(storage.Number, storage.Offset, storage.Size))
                        SbSlot.WriteTo(slotStream, storage.Size, secure.Key.Pem());
                    Log.Line("secure boot: the key is in the key slot of the storage");
                }
                // (as the key: where it does not go in, nothing was written; and an update that fails later names, the next time, the
                // UUID that the storage has then)
                if (renewed != null)
                    using (FileStream store = pin.OpenPartition(storage.Number, storage.Offset, storage.Size))
                        Identity.RenewStorage(store, storage.Size, renewed);
                Engine.Write(plan, new[] { part }, all, Bar(report), null);
                Sample(pace, stream, 0, plan.System.Size, part.Result.Verified);
                if (part.Result.Verified) DiagFolder.Confirm(kept, DiagFolder.Reader(stream, system.Size), system.Size);
            }
            Disks.Refresh(now.Number);
            if (secure != null && part.Result.Verified)
            {
                secure.Finish();
                // the secret of the drive, where its storage has the file for it (one that has started with 2.0); its place is its own,
                // or the oldest of the map, as the kernel takes it
                ProveDrive(secure, pin, storage, pin.PartitionGuid(storage.Offset));
            }
            Log.Line("update: written " + part.Result.Written + ", read back " + part.Result.ReadBack);
            Log.Line("update: hades-diag: " + kept.Summary());
            if (!part.Result.Verified)
                throw new IOException(L.Sentences(L.T("What was written does NOT match the image. Update again before starting Hades: " +
                                                      "your settings are still on the disk, but the system was left half written."),
                                                  kept.State == DiagKeep.Outcome.Kept
                                                      ? L.T("What its diagnostics had saved (the folder hades-diag) is lost as well.")
                                                      : ""));
            return kept;
        }

        // The partition table that a disk is left with when Hades is taken off it whole: MBR for a USB drive, as Windows
        // formats a removable one and as an old TV reads it; GPT for a disk inside the PC, and for a USB drive larger than
        // the 2 TiB that an MBR table can hold.
        public static bool RemovalMbr(Place place, long size)
        {
            return place == Place.Usb && size > 0 && size <= (1L << 41);
        }

        // Takes Hades off an internal disk, or off a USB drive (place). Next to anything else: its two partitions go, and
        // the volume before them gets the room back. A disk with nothing but Hades: it is erased and left with one empty
        // volume, NTFS (exFAT on a USB drive, which TVs and other computers read too). imagePath: the image that is chosen
        // in the window, if any, which is kept too. A USB drive that holds this program, the image or files of the user is
        // not offered at all (Disks.Classify), as for an install.
        // firmware: for the tests, a firmware in memory; null: the one of this PC, where writing it is allowed (WindowsFirmware.Allowed).
        // Once the partitions are gone, the entry of the storage goes from HadesDrives of this PC (ForgetDrive).
        // confirmed: how the person was told that it is done (PlanRemoval, before the question); null: not told (the tests of the
        // virtual disk). Done another way now, nothing is done.
        // over: what LibreELEC Hades held is written over too (null: it is not).
        public static string Uninstall(DiskInfo disk, string imagePath, Report report, Place place = Place.Internal, IFirmware firmware = null,
                                       Removal? confirmed = null, Overwrite over = null)
        {
            Keep keep = Disks.Keeping(imagePath);
            DiskInfo now = Current(disk, place, 0, keep, false);
            PartitionInfo system, storage;
            if (!Disks.FindHades(now, out system, out storage))
                throw new InvalidOperationException(NotFound);
            PartitionInfo held, before;
            Removal how = HowToRemove(now, system, storage, keep, out held, out before);
            if (how == Removal.Refused) throw OnHades(held);
            SameRemoval(confirmed, how);
            At("current");
            using (DiskPin pin = DiskPin.Take(now, false, ChangedBefore))
            {
                // (the two partitions are one LibreELEC Hades, read while the pin says that it is that disk: a FAT labelled
                // LIBREELEC that a Linux partition of other data follows is no Hades, and nothing of it is deleted)
                string why;
                if (!Disks.OneHades(pin.Disk.Number, system, storage, out why))
                {
                    Log.Line("uninstall: refused: partitions #" + system.Number + " and #" + storage.Number + " of disk " +
                             pin.Disk.Number + " are not seen as one Hades: " + why);
                    throw new InvalidOperationException(NotOneHades);
                }
                // (the PARTUUID of the storage, read before it goes)
                Guid storageGuid = pin.PartitionGuid(storage.Offset);
                try { return UninstallCore(pin, place, system, storage, how, before, report, over); }
                finally { ForgetDrive(firmware, storageGuid, HadesGone(pin)); }
            }
        }

        static string NotOneHades
        {
            get
            {
                return L.T("The partitions on that disk that look like LibreELEC Hades are not seen as one: its boot menus do not " +
                           "start it with the partition after it. To be safe, nothing was deleted. If those partitions are yours to " +
                           "remove, delete them in Disk Management of Windows.");
            }
        }

        // Hades is taken off a disk only as the person was told (confirmed; null: not told): else nothing is done
        public static void SameRemoval(Removal? confirmed, Removal how)
        {
            if (confirmed.HasValue && confirmed.Value != how)
            {
                Log.Line("uninstall: refused: the person was told " + confirmed.Value + ", it would be " + how);
                throw new InvalidOperationException(L.T("The disk has changed since you chose it. Nothing was written: choose it again."));
            }
        }

        // What taking Hades off a disk (as it was listed) would delete, read before the person is asked, as Uninstall reads it (which
        // reads it all again, and does nothing when it is not the same): how, the two partitions of Hades, and the label of the file
        // system of its storage ("" where it has none, null where it cannot be read). Returns null, or why nothing would be deleted.
        public static string PlanRemoval(DiskInfo disk, string imagePath, out Removal how, out PartitionInfo system,
                                         out PartitionInfo storage, out string storageLabel)
        {
            how = Removal.Refused;
            storageLabel = null;
            if (!Disks.FindHades(disk, out system, out storage)) return NotFound;
            PartitionInfo held, before;
            how = HowToRemove(disk, system, storage, Disks.Keeping(imagePath), out held, out before);
            if (how == Removal.Refused) return OnHades(held).Message;
            string why;
            if (!Disks.OneHades(disk.Number, system, storage, out why))
            {
                Log.Line("uninstall: not asked: partitions #" + system.Number + " and #" + storage.Number + " of disk " + disk.Number +
                         " are not seen as one Hades: " + why);
                return NotOneHades;
            }
            storageLabel = Disks.StorageLabel(disk.Number, storage);
            return null;
        }

        // the disk of the pin has no Hades on it now (false where it cannot be told, and when it is no longer that disk)
        static bool HadesGone(DiskPin pin)
        {
            try
            {
                PartitionInfo system, storage;
                return !Disks.FindHades(pin.Now(), out system, out storage);
            }
            catch (Exception e) { Log.Line("uninstall: the disk could not be looked at again (" + e.Message + ")"); }
            return false;
        }

        // The entry of the storage that went, out of HadesDrives of this PC (DriveSecret.Forget); only when the partitions of Hades are
        // gone from the disk (gone), never with the firmware of this PC from the tests. Never throws.
        static void ForgetDrive(IFirmware fw, Guid storageGuid, bool gone)
        {
            try
            {
                if (!gone) { Log.Line("uninstall: Hades is still on the disk: HadesDrives is left as it is"); return; }
                if (fw == null)
                {
                    if (!Native.Uefi) { Log.Line("uninstall: this PC does not start by UEFI: no HadesDrives"); return; }
                    if (!WindowsFirmware.Allowed) { Log.Line("uninstall: HadesDrives is not written from here"); return; }
                    fw = new WindowsFirmware();
                }
                Log.Line("uninstall: " + DriveSecret.Forget(fw, DriveSecret.Uuid(storageGuid)));
            }
            catch (Exception e) { Log.Line("uninstall: HadesDrives not looked at (" + e.Message + ")"); }
        }

        // What of a disk is written over as LibreELEC Hades is taken off it, in stretches {first byte, how many}. inside: of its storage,
        // while its partitions are there, all but its start, by which it is known (Disks.OneHades). Then, with no partitions: head, that
        // start, of the disk; and rest, its system partition, or the rest of the disk where it is erased whole, but for its first and
        // its last MiB, which have the partition tables and which Windows fills with zeros as it clears a disk.
        internal static void OverwriteWhere(long size, PartitionInfo system, PartitionInfo storage, Removal how, out List<long[]> inside,
                                            out List<long[]> head, out List<long[]> rest)
        {
            long first = Math.Min(Overwrite.Head, storage.Size);
            inside = new List<long[]>();
            if (storage.Size > first) inside.Add(new[] { first, storage.Size - first });
            head = new List<long[]> { new[] { storage.Offset, first } };
            rest = new List<long[]>();
            if (how != Removal.WholeDisk) rest.Add(new[] { system.Offset, system.Size });
            else
            {
                rest.Add(new[] { MiB, storage.Offset - MiB });
                if (size - MiB > storage.End) rest.Add(new[] { storage.End, size - MiB - storage.End });
            }
        }

        // The storage, while LibreELEC Hades is still on the disk: where the drive does not take it, nothing was deleted
        static void OverwriteStorage(DiskPin pin, PartitionInfo storage, List<long[]> inside, Overwrite over)
        {
            bool good = false;
            try
            {
                using (FileStream f = pin.OpenPartition(storage.Number, storage.Offset, storage.Size))
                {
                    over.Over(f, inside);
                    good = over.Holds(f, inside);
                }
            }
            catch (IOException e) { Log.Line("uninstall: overwriting the storage: " + e.Message); }
            if (good) return;
            pin.Check();
            throw new IOException(L.T("Not everything it held could be overwritten: the drive may be failing. Hades is still on it but no longer works: " +
                                      "you can remove it without overwriting. If what it held matters, do not give the drive away."));
        }

        // Stretches of a disk: what of them is in the partition data, counted from its start (within), and what is not (outside)
        internal static void OverwriteSplit(List<long[]> stretches, PartitionInfo data, List<long[]> outside, List<long[]> within)
        {
            foreach (long[] s in stretches)
            {
                long end = s[0] + s[1];
                long from = data == null ? end : Math.Min(Math.Max(s[0], data.Offset), end);
                long to = data == null ? end : Math.Max(Math.Min(end, data.End), from);
                if (from > s[0]) outside.Add(new[] { s[0], from - s[0] });
                if (to > from) within.Add(new[] { from - data.Offset, to - from });
                if (end > to) outside.Add(new[] { to, end - to });
            }
        }

        // The rest of it, once its partitions are gone. data: the partition that was made over the disk that is erased whole, with nothing in
        // it yet: it is there first, so that a disk whose work is cut short (the power, the cable) is one that Windows asks to format, not
        // one without a partition table. null: there is none, and nothing is written where the disk has a partition now.
        static void OverwriteRest(DiskPin pin, List<long[]> head, List<long[]> rest, PartitionInfo data, Overwrite over)
        {
            foreach (PartitionInfo p in pin.Now().Partitions)
            {
                if (data != null && (p.Offset == data.Offset && p.Size == data.Size || p.GptType == Disks.ReservedType)) continue;
                foreach (List<long[]> list in new[] { head, rest })
                    foreach (long[] s in list)
                        if (p.Offset < s[0] + s[1] && s[0] < p.End)
                        {
                            Log.Line("uninstall: partition #" + p.Number + " at " + p.Offset + " is where Hades was: nothing more is overwritten");
                            throw pin.Changed();
                        }
            }
            List<long[]> headOut = new List<long[]>(), headIn = new List<long[]>(), restOut = new List<long[]>(), restIn = new List<long[]>();
            OverwriteSplit(head, data, headOut, headIn);
            OverwriteSplit(rest, data, restOut, restIn);
            try
            {
                bool good = true;
                using (FileStream f = pin.OpenWhole(true)) good &= OverwriteOne(f, headOut, restOut, over);
                if (data != null)
                    using (FileStream f = pin.OpenPartition(data.Number, data.Offset, data.Size)) good &= OverwriteOne(f, headIn, restIn, over);
                over.Failed = !good;
            }
            catch (IOException e)
            {
                Log.Line("uninstall: overwriting the rest: " + e.Message);
                pin.Check();
                over.Failed = true;
            }
            Disks.Refresh(pin.Number);
            if (data != null) At("overwritten");
        }

        static bool OverwriteOne(FileStream f, List<long[]> head, List<long[]> rest, Overwrite over)
        {
            over.Over(f, head, true);
            over.Over(f, rest);
            return over.Holds(f, head) && over.Holds(f, rest);
        }

        // The copies of the header of an encrypted storage, in bytes of the disk; none where that partition cannot be read
        static List<long[]> HeaderCopies(DiskPin pin, PartitionInfo system)
        {
            var all = new List<long[]>();
            try
            {
                using (FileStream raw = Native.OpenDisk(pin.Number, false))
                {
                    string why;
                    Fat16 fat = Fat16.Open(DiagFolder.Reader(new DiskSlice(raw, system.Offset, system.Size), system.Size), system.Size, out why);
                    if (fat != null) foreach (long[] s in Luks.Copies(fat)) all.Add(new[] { system.Offset + s[0], s[1] });
                    else Log.Line("uninstall: the system partition: " + why);
                }
            }
            catch (IOException e) { Log.Line("uninstall: the system partition: " + e.Message); }
            return all;
        }

        static string UninstallCore(DiskPin pin, Place place, PartitionInfo system, PartitionInfo storage, Removal how,
                                    PartitionInfo before, Report all, Overwrite over)
        {
            DiskInfo disk = pin.Disk;
            Report report = all;
            List<long[]> inside = null, head = null, rest = null;
            if (over != null)
            {
                OverwriteWhere(disk.Size, system, storage, how, out inside, out head, out rest);
                foreach (List<long[]> list in new[] { inside, head, rest }) foreach (long[] s in list) over.Total += s[1];
                Log.Line("uninstall: what it held is overwritten: " + over.Total + " bytes");
                over.Progress = delegate(Overwrite o) { all(OverwriteAt(o), o.Said); };
                report = delegate(int permille, string text) { all(over.CanStop ? OverwriteAt(over) : OverwriteCut + permille * (1000 - OverwriteCut) / 1000, text); };
                over.Progress(over);
                OverwriteStorage(pin, storage, inside, over);
            }
            if (over == null)
            {
                Action<PartitionInfo> keys = null;
                if (Disks.StorageLabel(disk.Number, storage) == Luks.Name)
                {
                    // (an encrypted storage: with its keys, which are at its start and in the copy of its header, goes all that could open it)
                    OverwriteWhere(disk.Size, system, storage, how, out inside, out head, out rest);
                    List<long[]> copies = HeaderCopies(pin, system);
                    Log.Line("uninstall: the storage is encrypted: its keys are overwritten, with " + copies.Count + " pieces of the copies of its header");
                    keys = delegate(PartitionInfo data) { OverwriteRest(pin, head, copies, data, new Overwrite()); };
                }
                return TakeOff(pin, place, system, storage, how, before, report, keys);
            }
            string told = TakeOff(pin, place, system, storage, how, before, report,
                                  delegate(PartitionInfo data) { OverwriteRest(pin, head, rest, data, over); });
            Log.Line("uninstall: overwritten " + over.Done + " of " + over.Total + (over.Stopped ? ", stopped" : over.Failed ? ", FAILED" : ""));
            return L.Paragraphs(told, over.Result);
        }

        // Of the bar, what overwriting takes
        public const int OverwriteCut = 930;
        static int OverwriteAt(Overwrite o) { return (int)(OverwriteCut * (o.Total > 0 ? (double)o.Done / o.Total : 1)); }

        // gone: what is done as soon as the partitions of LibreELEC Hades are not there, before a volume is formatted or grown where they
        // were; with the partition of that volume, where the disk is erased whole (null: nothing)
        static string TakeOff(DiskPin pin, Place place, PartitionInfo system, PartitionInfo storage, Removal how, PartitionInfo before,
                              Report report, Action<PartitionInfo> gone)
        {
            DiskInfo disk = pin.Disk;
            // (never a disk with anything else on it, nor one that holds what must be kept)
            if (how == Removal.WholeDisk)
            {
                report(200, L.T("Erasing the disk..."));
                // (as before an install on the whole disk: nothing of its volumes may land on the one that is made)
                foreach (PartitionInfo p in disk.Partitions) pin.FlushAndDismount(p);
                Disks.Clear(pin);
                pin.Stage = ChangedDeleted;
                At("removed");
                System.Threading.Thread.Sleep(1500);
                bool mbr = RemovalMbr(place, disk.Size);
                if (mbr) Disks.InitializeMbr(pin);
                else Disks.InitializeGpt(pin);
                report(600, L.T("Creating an empty partition for Windows..."));
                // (the label of the new volume, which is written to the disk)
                // Translators: the name of a drive of Windows (its volume label, exFAT on a USB drive): at most 11 characters
                string label = L.T("Data");
                bool called = false;
                Action<PartitionInfo> raw = null;
                if (gone != null) raw = delegate(PartitionInfo data) { called = true; gone(data); };
                char letter;
                try { letter = Disks.MakeDataVolume(pin, label, place == Place.Usb ? "exFAT" : "NTFS", mbr, raw); }
                catch (Exception)
                {
                    // (Windows made no partition: what Hades held goes all the same)
                    if (gone != null && !called)
                    {
                        try { gone(null); }
                        catch (Exception e) { Log.Line("uninstall: not overwritten: " + e.Message); }
                    }
                    throw;
                }
                Disks.Refresh(disk.Number);
                Log.Line("uninstall: whole " + (place == Place.Usb ? "USB drive " : "disk ") + disk.Number + " -> " + letter + ": (" +
                         (mbr ? "MBR" : "GPT") + ")");
                return L.F("The disk is empty and Windows sees it as {0}:.", letter);
            }
            report(200, L.T("Deleting the Hades partitions..."));
            Disks.Delete(pin, storage.Number, storage.Offset);
            pin.Stage = ChangedDeleted;
            Disks.Delete(pin, system.Number, system.Offset);
            At("removed");
            if (gone != null) gone(null);
            // the volume that gets the room back, as Windows numbers it now
            if (before != null)
            {
                PartitionInfo meant = before;
                before = null;
                foreach (PartitionInfo p in pin.Now().Partitions)
                    if (p.Offset == meant.Offset && p.Size == meant.Size && p.Letter == meant.Letter) before = p;
            }
            if (before == null)
            {
                Disks.Refresh(disk.Number);
                Log.Line("uninstall: partitions deleted, no volume before them to grow");
                return L.T("The Hades partitions have been deleted. The space is left unallocated: you can add it to a volume from " +
                           "Disk Management in Windows.");
            }
            report(600, L.F("Giving the space back to {0}:...", before.Letter));
            long least, most;
            Disks.SupportedSize(pin, before.Number, before.Offset, out least, out most);
            if (most > before.Size) Disks.Resize(pin, before.Number, before.Offset, most);
            Disks.Refresh(disk.Number);
            Log.Line("uninstall: " + before.Letter + ": " + before.Size + " -> " + most);
            string size = Words.Size(Math.Max(most, before.Size));
            return L.F("LibreELEC Hades has been removed and {0}: has its space back ({1}).", before.Letter, size);
        }
    }
}
