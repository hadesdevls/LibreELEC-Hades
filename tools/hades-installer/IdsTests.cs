// LibreELEC Hades installer for Windows: tests of the identifiers that a disk gets (Ids.cs).
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        const uint TestSerial = 0x12345678; // "1234-5678"

        // An ext4 superblock of 1 KiB blocks, two groups (the copy in group 1), metadata_csum with its seed, and its checksum
        static byte[] Superblock(string uuid, int group, bool seed = true)
        {
            var sb = new byte[1024];
            Put32(sb, 0x04, (uint)(P2Size * S / 1024));
            Put32(sb, 0x14, 1);
            Put32(sb, 0x18, 0);
            Put32(sb, 0x20, 8192);
            sb[0x38] = 0x53; sb[0x39] = 0xEF;
            Put32(sb, 0x4C, 1);
            sb[0x5A] = (byte)group;
            Put32(sb, 0x60, 0x2u | (seed ? 0x2000u : 0));
            Put32(sb, 0x64, 0x400u | 0x1u);
            Buffer.BlockCopy(Identity.UuidBytes(uuid), 0, sb, 0x68, 16);
            sb[0x175] = 1;
            Put32(sb, 0x3FC, Identity.Crc32c(0xFFFFFFFFu, sb, 0, 0x3FC));
            return sb;
        }

        static readonly long[] BootNameAt = { P1 * S + 40000, P1 * S + 40200, P1 * S + 40400, P1 * S + 40600,
                                              17L * 1048576 - 12, 20L * 1048576, 20L * 1048576 + 200, 20L * 1048576 + 400 };
        static readonly long[] SearchAt = { 21L * 1048576 - 30, 40L * 1048576, 40L * 1048576 + 300, 40L * 1048576 + 600 };

        // An image as a current Hades image names its partitions: the serial number of its FAT in its boot sector, 8 entries
        // of its menus and 4 lines of GRUB (one of each across a chunk of the scan), and a storage whose file system has a
        // copy of its superblock. bootNames: how many entries name it; other: one of them names another serial number.
        static byte[] IdImage(int bootNames = 8, bool other = false, bool seed = true)
        {
            long[] unused;
            byte[] img = MakeImage(4, true, out unused, 4, true, 1);
            long boot = P1 * S;
            img[boot + 38] = 0x29;
            Put32(img, boot + 39, TestSerial);
            string text = Identity.SerialText(TestSerial);
            for (int i = 0; i < bootNames; ++i)
            {
                byte[] w = Encoding.ASCII.GetBytes(Identity.BootName + (other && i == 5 ? "1234-5679" : text) + " ");
                Buffer.BlockCopy(w, 0, img, (int)BootNameAt[i], w.Length);
            }
            foreach (long at in SearchAt)
            {
                byte[] w = Encoding.ASCII.GetBytes("\t" + Identity.Search + text + "\n");
                Buffer.BlockCopy(w, 0, img, (int)at - 1, w.Length);
            }
            Buffer.BlockCopy(Superblock(ImageUuid, 0, seed), 0, img, (int)(P2 * S + 1024), 1024);
            Buffer.BlockCopy(Superblock(ImageUuid, 1, seed), 0, img, (int)(P2 * S + 8193L * 1024), 1024);
            return img;
        }

        static byte[] Written(ImagePlan plan, List<Patch> patches, long size)
        {
            var disk = new ProbeStream(Disk(size));
            WriteResult r = Engine.WriteWhole(plan, disk, size, patches, null, null);
            if (!r.Verified) throw new IOException("not read back the same");
            var got = new byte[plan.Size];
            disk.Position = 0;
            disk.Read(got, 0, got.Length);
            return got;
        }

        // The GUID of the disk and of the two partitions in the backup copy of the partition table of an image, when its
        // checksums are right (Engine.Table reads it); null otherwise
        static List<Guid> BackupIds(ImagePlan plan, out Guid disk)
        {
            disk = Guid.Empty;
            if (Throws(delegate { Engine.Table(plan, false, null); })) return null;
            long alt = BitConverter.ToInt64(plan.Head, S + 32), tailStart = plan.Size - Engine.TailSize;
            int h = (int)(alt * S - tailStart);
            var b = new byte[16];
            Buffer.BlockCopy(plan.Tail, h + 56, b, 0, 16);
            disk = new Guid(b);
            int e = (int)(BitConverter.ToInt64(plan.Tail, h + 72) * S - tailStart);
            var found = new List<Guid>();
            for (int i = 0; i < 2; ++i)
            {
                Buffer.BlockCopy(plan.Tail, e + i * 128 + 16, b, 0, 16);
                found.Add(new Guid(b));
            }
            return found;
        }

        // How many bytes differ between two arrays outside the patches (as offsets of the first)
        static long Outside(byte[] a, byte[] b, List<Patch> patches, out long inside)
        {
            var covered = new bool[a.Length];
            foreach (Patch p in patches)
                for (long i = p.Offset; i < p.Offset + p.Bytes.Length && i < a.Length; ++i) covered[i] = true;
            long outside = 0;
            inside = 0;
            for (int i = 0; i < a.Length; ++i)
                if (a[i] != b[i])
                {
                    if (covered[i]) ++inside;
                    else ++outside;
                }
            return outside;
        }

        // A drive that is a copy of another connected one: what is said, and the identifiers that its update gives it
        static void TwinChecks(ImagePlan plan, byte[] img, Func<uint, byte[]> update, uint has)
        {
            Func<int, string, uint, string, string, Twin.Marks> marks = delegate(int number, string name, uint serial, string fs, string parts)
            {
                return new Twin.Marks { Number = number, Name = name, Size = "931 GB", HasSerial = serial != 0, Serial = serial, StorageFs = fs, Partitions = parts };
            };
            const string fsA = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0", fsB = "1f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
            Twin.Marks one = marks(1, "Samsung T7", has, fsA, "p1 p2"), copy = marks(2, "SanDisk Extreme", has, fsA, "p1 p2"),
                       other = marks(3, "Kingston", 0x11112222, fsB, "p3 p4"), done = marks(2, "SanDisk Extreme", 0x33334444, fsB, "p1 p2"),
                       same = marks(2, "Samsung T7", has, fsA, "p1 p2"), unread = marks(4, "Unread", 0, null, null);
            Twin a = Twin.Of(one, new[] { other, copy }), b = Twin.Of(copy, new[] { one, other });
            Check("two drives that are copies are found in either order, and each is named", a != null && b != null && a.Serial && a.StorageFs &&
                  a.Partitions && a.Name == "Samsung T7 (931 GB)" && a.OtherName == "SanDisk Extreme (931 GB)" && b.Name == a.OtherName && b.OtherName == a.Name);
            Check("... none with the copy unplugged, with drives that have nothing in common, nor with one that cannot be read",
                  Twin.Of(one, new Twin.Marks[0]) == null && Twin.Of(one, new[] { other, unread, one }) == null && Twin.Of(unread, new[] { unread, marks(5, "x", 0, null, null) }) == null);
            Twin renewed = Twin.Of(one, new[] { done }), alike = Twin.Of(one, new[] { same });
            Check("... a copy that has identifiers of its own already is still said (its partitions have the same GUIDs), without a new identifier",
                  renewed != null && !renewed.Serial && !renewed.StorageFs && renewed.Partitions && renewed.Text("Samsung T7").Contains("SanDisk Extreme") &&
                      !renewed.Text("Samsung T7").Contains(L.F("This update gives the {0} a new identifier. Your settings and add-ons stay.", "Samsung T7")) &&
                      a.Text("Samsung T7").Contains(L.F("This update gives the {0} a new identifier. Your settings and add-ons stay.", "Samsung T7")));
            Check("... two of one model and size are told apart by their number", alike != null && alike.Name != alike.OtherName);

            uint read, fresh = Identity.NewSerial(has, TestSerial);
            byte[] sys = update(fresh);
            Check("update of a copy: its boot partition gets a serial number that is neither the one of the two nor the image's, and all its menus name it",
                  fresh != has && fresh != TestSerial && fresh != 0 && Identity.SerialOf(sys, out read) && read == fresh &&
                      Count(sys, Identity.SerialText(fresh)) == 12 && Count(sys, Identity.SerialText(has)) == 0);

            // its storage: a UUID of its own, in the superblock and its copy, and not one byte more
            var store = new byte[P2Size * S];
            for (int i = 0; i < store.Length; ++i) store[i] = (byte)(i * 7 + (i >> 12));
            Action<int, Action<byte[]>> put = delegate(int group, Action<byte[]> change)
            {
                byte[] sb = Superblock(fsA, group);
                sb[0x3A] = 1;
                if (change != null) change(sb);
                Put32(sb, 0x3FC, Identity.Crc32c(0xFFFFFFFFu, sb, 0, 0x3FC));
                Buffer.BlockCopy(sb, 0, store, group == 0 ? 1024 : 8193 * 1024, 1024);
            };
            put(0, null);
            put(1, null);
            string why;
            Func<ProbeStream> open = delegate { var m = new MemoryStream(); m.Write(store, 0, store.Length); return new ProbeStream(m); };
            Func<ProbeStream, byte[]> all = delegate(ProbeStream s) { var x = new byte[store.Length]; s.Position = 0; s.Read(x, 0, x.Length); return x; };
            ProbeStream target = open();
            Identity.RenewStorage(target, store.Length, fsB);
            byte[] after = all(target);
            long wrong = 0, changed = 0;
            for (int i = 0; i < store.Length; ++i)
            {
                bool place = false;
                foreach (int at in new[] { 1024, 8193 * 1024 }) place |= (i >= at + 0x68 && i < at + 0x78) || (i >= at + 0x3FC && i < at + 0x400);
                if (store[i] != after[i]) { if (place) ++changed; else ++wrong; }
            }
            List<long> copies = Identity.StorageCopies(DiagFolder.Reader(after), after.Length, out why);
            Check("... and its storage a UUID of its own, in its superblock and the copy of it, the copy first, and nothing else changes",
                  wrong == 0 && changed > 2 && copies != null && copies.Count == 2 && Engine.Ext4Uuid(after) == fsB && target.Writes.Count == 2 &&
                      target.Writes[0] == 8192 * 1024 && target.Writes[1] == 0);
            ProbeStream flips = open();
            flips.FlipAt = 8193 * 1024 + 0x70;
            bool refused = Throws(delegate { Identity.RenewStorage(flips, store.Length, fsB); });
            flips.FlipAt = -1;
            Check("... a storage whose superblocks do not all have one UUID and right checksums is left as it is", refused && flips.Writes.Count == 0 && Sha(all(flips), 0, store.Length) == Sha(store, 0, store.Length));
            var late = new LateFlip(open(), 8193 * 1024 + 0x70);
            Check("... and where what was written does not read back, the old bytes are put back",
                  Throws(delegate { Identity.RenewStorage(late, store.Length, fsB); }) && late.Ends() && Sha(all(late.Under), 0, store.Length) == Sha(store, 0, store.Length));
            bool left = true;
            foreach (Action<byte[]> change in new Action<byte[]>[] { delegate(byte[] sb) { sb[0x3A] = 0; }, delegate(byte[] sb) { sb[0x3A] = 3; },
                                                                     delegate(byte[] sb) { sb[0x60] |= 4; }, delegate(byte[] sb) { sb[0x61] &= 0xDF; } })
            {
                put(0, change);
                ProbeStream not = open();
                left &= Identity.StorageCopies(DiagFolder.Reader(store), store.Length, out why) == null && why.Length > 0 &&
                        Throws(delegate { Identity.RenewStorage(not, store.Length, fsB); }) && not.Writes.Count == 0;
            }
            Check("... nor is one that was not shut down cleanly, that has errors, whose journal has to be replayed or whose other checksums come from its UUID", left);
        }

        // A stream that gives a byte back wrong once something was written to it
        sealed class LateFlip : Stream
        {
            public readonly ProbeStream Under;
            readonly long at;
            // (whether it did, and from now on it does not)
            public bool Ends() { bool did = Under.FlipAt >= 0; Under.FlipAt = -1; return did; }
            public LateFlip(ProbeStream under, long at) { Under = under; this.at = at; }
            public override bool CanRead { get { return true; } }
            public override bool CanSeek { get { return true; } }
            public override bool CanWrite { get { return true; } }
            public override long Length { get { return Under.Length; } }
            public override long Position { get { return Under.Position; } set { Under.Position = value; } }
            public override void Flush() { Under.Flush(); }
            public override long Seek(long offset, SeekOrigin origin) { return Under.Seek(offset, origin); }
            public override void SetLength(long value) { Under.SetLength(value); }
            public override int Read(byte[] buffer, int offset, int count) { return Under.Read(buffer, offset, count); }
            public override void Write(byte[] buffer, int offset, int count) { Under.Write(buffer, offset, count); if (Under.Writes.Count == 2) Under.FlipAt = at; }
        }

        static void IdentityChecks(string directory)
        {
            string file = Path.Combine(directory, "ids.img"), back = Path.Combine(directory, "ids-written.img");
            try
            {
                byte[] img = IdImage();
                File.WriteAllBytes(file, img);
                ImagePlan plan = Engine.Plan(file, true, null, null);
                IdScan s = plan.Id;
                Check("identifiers: the scan finds the serial number of the boot partition in its boot sector and in its 8 entries and 4 lines " +
                      "of GRUB (one of each across a chunk), and the storage's superblock and its copy",
                      s.SerialText == "1234-5678" && s.SerialAt.Count == 1 && s.SerialAt[0] == P1 * S + 39 && s.BootNames.Count == 8 &&
                          s.Searches.Count == 4 && Identity.KnowsSerial(plan) && s.Supers.Count == 3 && s.SuperAt[2] == P2 * S + 8193L * 1024 &&
                          Identity.KnowsStorage(plan));
                Check("... CRC-32C as ext4 computes it (the check value of \"123456789\", not inverted at the end)",
                      Identity.Crc32c(0xFFFFFFFFu, Encoding.ASCII.GetBytes("123456789"), 0, 9) == ~0xE3069283u);

                Ids one = Identity.New(plan, true), two = Identity.New(plan, true);
                Guid imageDisk;
                List<Guid> imageParts = Identity.TableIds(plan.Head, out imageDisk);
                Check("... two disks written from one image get identifiers of their own, and none is the image's",
                      one.HasSerial && two.HasSerial && one.Serial != two.Serial && one.Serial != TestSerial && one.StorageFs != null &&
                          one.StorageFs != two.StorageFs && one.StorageFs != ImageUuid && Engine.IsUuid(one.StorageFs) &&
                          one.Disk != two.Disk && one.System != two.System && one.Storage != two.Storage && one.Disk != imageDisk &&
                          one.System != imageParts[0] && one.Storage != imageParts[1] && one.System != one.Storage);

                // the whole disk, as a USB drive is written
                List<Patch> patches = Engine.Patches(plan, false, true, null, false, null, null, one);
                byte[] got = Written(plan, patches, 100L << 20);
                File.WriteAllBytes(back, got);
                ImagePlan again = Engine.Plan(back, true, null, null);
                Guid disk, backupDisk;
                List<Guid> parts = Identity.TableIds(again.Head, out disk), backup = BackupIds(again, out backupDisk);
                long changed, outside = Outside(img, got, patches, out changed);
                bool values = true;
                foreach (string v in again.Id.Values) values &= v == Identity.SerialText(one.Serial);
                Check("whole disk: both copies of the partition table have the disk's GUIDs and their checksums are right; the protective MBR " +
                      "is the image's",
                      parts != null && disk == one.Disk && parts.Count == 2 && parts[0] == one.System && parts[1] == one.Storage &&
                          backup != null && backupDisk == one.Disk && backup[0] == one.System && backup[1] == one.Storage &&
                          again.System.Type == plan.System.Type && Sha(got, 0, S) == Sha(img, 0, S));
                Check("... the boot partition has its serial number in its boot sector, its 8 entries and 4 lines of GRUB, and nothing names " +
                      "the image's",
                      again.Id.SerialText == Identity.SerialText(one.Serial) && Identity.KnowsSerial(again) && values &&
                          again.Id.Values.Count == 12 && Count(got, "1234-5678") == 0);
                Check("... the storage's file system has its UUID in its superblock and its copy, with their checksums right, and the menus " +
                      "name it",
                      again.StorageUuidInFs == one.StorageFs && again.StorageUuid == one.StorageFs && Identity.KnowsStorage(again) &&
                          Count(got, ImageUuid) == 0);
                Check("... and nothing else changed (" + changed + " bytes in the places of the identifiers)", outside == 0 && changed > 0);

                // the whole disk inside the PC: the system partition an EFI one as well, in the same partition table
                byte[] inner = Written(plan, Engine.Patches(plan, true, true, null, false, null, null, two), 100L << 20);
                File.WriteAllBytes(back, inner);
                ImagePlan innerPlan = Engine.Plan(back, true, null, null);
                List<Guid> innerParts = Identity.TableIds(innerPlan.Head, out disk);
                Check("... inside the PC: the system partition is an EFI one, with the disk's GUIDs",
                      innerPlan.System.Type == Engine.EfiSystem && innerParts != null && disk == two.Disk && innerParts[0] == two.System &&
                          innerParts[1] == two.Storage && BackupIds(innerPlan, out backupDisk) != null && backupDisk == two.Disk);

                // an update: the serial number that the disk has, never the image's or a new one
                const string there = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
                const uint has = 0xCAFEF00D;
                Func<uint, byte[]> update = delegate(uint serial)
                {
                    var target = new ProbeStream(Disk(P1Size * S));
                    var part = new Engine.Target();
                    part.Stream = target; part.Capacity = P1Size * S; part.From = plan.System.Start; part.Length = plan.System.Size;
                    Engine.Write(plan, new[] { part }, Engine.Patches(plan, false, false, there, false, null, null, Identity.Keep(serial)), null, null);
                    var sys = new byte[P1Size * S];
                    target.Position = 0;
                    target.Read(sys, 0, sys.Length);
                    return sys;
                };
                byte[] updated = update(has);
                uint read;
                Check("update: the boot partition keeps the serial number that the disk had, in its boot sector and wherever its menus name " +
                      "it, and its menus name the storage that the disk has",
                      Identity.SerialOf(updated, out read) && read == has && Count(updated, "CAFE-F00D") == 12 && Count(updated, "1234-5678") == 0 &&
                          Count(updated, there) == 4);
                byte[] old = update(TestSerial);
                long different = 0;
                for (int i = 0; i < old.Length; ++i) different += old[i] != img[P1 * S + i] ? 1 : 0;
                Check("... a disk written before (the serial number of its image) keeps it: only the storage is named otherwise",
                      Identity.SerialOf(old, out read) && read == TestSerial && Count(old, "1234-5678") == 12 && different > 0 &&
                          different <= 4 * Engine.UuidLength);

                TwinChecks(plan, img, update, has);

                // what this installer does not know is left as the image has it, and an update refuses it
                File.WriteAllBytes(file, IdImage(7));
                ImagePlan seven = Engine.Plan(file, true, null, null);
                File.WriteAllBytes(file, IdImage(8, true));
                ImagePlan mixed = Engine.Plan(file, true, null, null);
                Ids sevenIds = Identity.New(seven, true);
                Check("menus that name the boot partition 7 times, or by two serial numbers: its serial number is the image's, the GUIDs " +
                      "are new, and an update with it is refused",
                      !Identity.KnowsSerial(seven) && !Identity.KnowsSerial(mixed) && !sevenIds.HasSerial && sevenIds.Disk != Guid.Empty &&
                          Throws(delegate { Engine.Patches(seven, false, false, there, false, null, null, Identity.Keep(has)); }) &&
                          Throws(delegate { Engine.Patches(mixed, false, false, there, false, null, null, Identity.Keep(has)); }));
                File.WriteAllBytes(file, IdImage(8, false, false));
                ImagePlan noSeed = Engine.Plan(file, true, null, null);
                byte[] bad = IdImage();
                bad[P2 * S + 8193L * 1024 + 0x100] ^= 1;
                File.WriteAllBytes(file, bad);
                ImagePlan badCopy = Engine.Plan(file, true, null, null);
                Check("a storage without metadata_csum_seed, or with a copy of its superblock whose checksum is wrong: its UUID is the " +
                      "image's, and the menus name it",
                      !Identity.KnowsStorage(noSeed) && Identity.New(noSeed, true).StorageFs == null && Identity.KnowsSerial(noSeed) &&
                          !Identity.KnowsStorage(badCopy) && Identity.New(badCopy, false).StorageFs == null);
                var fat32 = new byte[512];
                fat32[11] = 0; fat32[12] = 2; fat32[50] = 6; fat32[66] = 0x29; fat32[510] = 0x55; fat32[511] = 0xAA;
                Put32(fat32, 67, has);
                int backupSector;
                var noSignature = (byte[])fat32.Clone();
                noSignature[66] = 0;
                Check("a FAT32 keeps its serial number at 67, and in the copy of its boot sector; one without the signature of the " +
                      "extended record has none",
                      Identity.SerialOffset(fat32, out backupSector) == 67 && backupSector == 6 && Identity.SerialOf(fat32, out read) &&
                          read == has && Identity.SerialOffset(noSignature, out backupSector) == -1);
            }
            catch (Exception e)
            {
                Check("identifiers: the tests end without an exception: " + e, false);
            }
            finally
            {
                foreach (string f in new[] { file, back }) if (File.Exists(f)) File.Delete(f);
            }
        }
    }
}
