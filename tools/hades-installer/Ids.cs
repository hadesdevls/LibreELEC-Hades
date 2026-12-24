// LibreELEC Hades installer for Windows: the identifiers that a disk gets when Hades is written to it.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// An image names its two partitions by identifiers that are the same on every disk that is written from it: the GUID of
// the disk and of each partition in its GPT, the serial number of the FAT of its system partition (which its boot menus
// name, boot=UUID=XXXX-XXXX, and GRUB looks for, search --fs-uuid) and the UUID of the ext4 file system of its storage
// (disk=UUID=). Two disks written from one image could not be told apart: the system that starts takes the boot
// partition and the storage by those identifiers, and where two partitions carry the one it looks for, it stops unless
// the firmware says which one the PC started from (busybox/scripts/init, hades_flash_choose); the seal is refused while
// another partition has the PARTUUID of /flash or /storage (linux-9829). So every disk that this installer writes gets
// identifiers of its own:
//   - the whole disk: a new GUID for the disk and for each of its two partitions, in both copies of the partition table
//     (their checksums made again; the protective MBR is not touched);
//   - the boot partition: a new serial number, in its boot sector (and in the copy of it that a FAT32 has), and in the
//     boot menus wherever they name it (8 entries, and the 4 lines of GRUB that look for it);
//   - the storage: a new UUID for its file system, in each of its superblocks (with their checksums), and in the 4
//     entries of the boot menus that name it.
// Next to the data of a disk, Windows makes the two partitions and gives them GUIDs of its own; the serial number and the
// UUID are new as for the whole disk. An update writes the system partition of the image over the one of the disk: the
// serial number that the disk has already goes into it, and its menus name it and the storage that the disk has (never
// those of the image, nor new ones), but where another drive that is connected is a copy of that disk (Twins): then its
// boot partition gets a serial number of its own, and its storage a UUID of its own where that is only the superblocks
// (StorageCopies), so that the two can be told apart. The GUIDs of the disk and of its partitions stay, as the entries of
// the firmware and the secret of the drive name them. A part that this installer does not know in an image (menus that name the boot
// partition in other places, a file system whose UUID cannot be changed without making its checksums again) is left as
// the image has it, which is what was written before; an update then refuses, as it cannot keep what the disk has.
// The system itself keeps them from then on: its updates copy files to the boot partition and leave its boot sector, and
// write the menus naming the partition that it started from (usr/share/bootloader/update.sh); internal-disks does the same.
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Hades.Installer
{
    // What a disk gets (null or Guid.Empty: as the image has it).
    sealed class Ids
    {
        public Guid Disk, System, Storage; // the GPT: of the disk and of the two partitions (only where the whole disk is written)
        public bool HasSerial;
        public uint Serial;                // the serial number of the FAT of the boot partition
        public string StorageFs;           // the UUID of the file system of the storage, as the menus write it

        public string Summary(ImagePlan plan)
        {
            var sb = new StringBuilder();
            sb.Append(Disk != Guid.Empty ? "disk " + Disk.ToString("D") + ", partitions " + System.ToString("D") + " and " + Storage.ToString("D")
                                         : "partition table as it is");
            sb.Append("; boot partition ").Append(HasSerial ? Identity.SerialText(Serial) : "as the image has it");
            sb.Append(" (the image: ").Append(plan.Id.SerialText ?? "?").Append(')');
            sb.Append("; storage ").Append(StorageFs ?? "as the image has it").Append(" (the image: ").Append(plan.StorageUuidInFs ?? "?").Append(')');
            return sb.ToString();
        }
    }

    // What the scan of an image (Engine.Plan) finds for the identifiers.
    sealed class IdScan
    {
        public uint ImageSerial;
        public string SerialText;                   // the serial number of the image as its menus write it, or null
        public List<long> SerialAt = new List<long>(); // where the boot sector (and its copy) holds the serial number
        public List<long> BootNames = new List<long>(), Searches = new List<long>(); // where the menus name it: the value
        public List<string> Values = new List<string>(); // the values found there
        public List<long> SuperAt = new List<long>(); // the superblocks of the storage's file system, as offsets in the image
        public List<byte[]> Supers = new List<byte[]>();
        internal List<int> SuperHave = new List<int>();
        internal bool BackupsAdded;
    }

    // Another drive with the LibreELEC Hades of this one: a copy of it, whole (a clone made with another program), or both
    // written from one image by a program that gives them the identifiers of the image. The PC that starts with the two
    // connected can take the boot partition of one and the storage of the other.
    sealed class Twin
    {
        public string Name = "", OtherName = ""; // this drive and the other one, as the texts name them
        public bool Serial, StorageFs, Partitions; // what the two share
        public bool StorageCanChange;              // the UUID of the storage of this drive can be changed (StorageCopies)

        // What a drive has. (An identifier that could not be read is like no other.)
        public sealed class Marks
        {
            public string Name = "", Size = "";
            public int Number;
            public bool HasSerial;
            public uint Serial;
            public string StorageFs, Partitions; // the UUID of the storage's file system; the GUIDs of the table

            public string Shown(Marks other)
            {
                // (two drives of one model and size: by the number that Windows gives them)
                bool alike = other.Name == Name && other.Size == Size;
                return Name + " (" + Size + (alike ? ", " + L.F("disk {0}", Number) : "") + ")";
            }
        }

        // The first of the others that shares something with this drive, or null
        public static Twin Of(Marks mine, IEnumerable<Marks> others)
        {
            foreach (Marks o in others)
            {
                if (o.Number == mine.Number) continue;
                var t = new Twin();
                t.Serial = mine.HasSerial && o.HasSerial && mine.Serial == o.Serial;
                t.StorageFs = mine.StorageFs != null && mine.StorageFs == o.StorageFs;
                t.Partitions = mine.Partitions != null && mine.Partitions == o.Partitions;
                if (!t.Serial && !t.StorageFs && !t.Partitions) continue;
                t.Name = mine.Shown(o);
                t.OtherName = o.Shown(mine);
                return t;
            }
            return null;
        }

        // What the question before an update says of it
        public string Text(string model)
        {
            string text = L.F("Two connected drives are copies of each other: {0} and {1}. Your PC can mix them up when it starts.", Name, OtherName);
            if (Serial || (StorageFs && StorageCanChange))
                text += "\r\n" + L.F("This update gives the {0} a new identifier. Your settings and add-ons stay.", model);
            return text + "\r\n" + L.T("Unplug the other drive before you restart.");
        }
    }

    static class Identity
    {
        public const string BootName = "boot=UUID=";
        // the line of each GRUB entry that looks for the boot partition (scripts/mkimage), up to the serial number
        public const string Search = "search --no-floppy --fs-uuid --set=root --hint=\"${root}\" ";
        public const int SerialLength = 9; // XXXX-XXXX
        public static readonly int Longest = Search.Length + SerialLength;
        const int Sector = 512, Super = 1024;

        static readonly RandomNumberGenerator random = RandomNumberGenerator.Create();

        public static string SerialText(uint serial) { return (serial >> 16).ToString("X4") + "-" + (serial & 0xFFFF).ToString("X4"); }

        // Where a FAT boot sector keeps its serial number (from the start of the partition), or -1 when it is not one:
        // a FAT12 or FAT16 at 39, a FAT32 at 67 (and its copy, at the sector its boot sector names); with the signature
        // of the extended boot record (0x29) before it.
        public static int SerialOffset(byte[] boot, out int backupSector)
        {
            backupSector = 0;
            if (boot == null || boot.Length < Sector || boot[510] != 0x55 || boot[511] != 0xAA) return -1;
            int perSector = boot[11] | (boot[12] << 8), fat16 = boot[22] | (boot[23] << 8);
            if (perSector != Sector) return -1;
            if (fat16 != 0) return boot[38] == 0x29 ? 39 : -1;
            backupSector = boot[50] | (boot[51] << 8);
            if (backupSector == 0 || backupSector == 0xFFFF) backupSector = 0;
            return boot[66] == 0x29 ? 67 : -1;
        }

        // The serial number of a FAT boot sector, or false
        public static bool SerialOf(byte[] boot, out uint serial)
        {
            serial = 0;
            int backup, at = SerialOffset(boot, out backup);
            if (at < 0) return false;
            serial = BitConverter.ToUInt32(boot, at);
            return true;
        }

        // ---- the scan of the image

        public static void StartScan(ImagePlan plan)
        {
            plan.Id = new IdScan();
            Grab(plan, plan.System.Start, Sector);
            Grab(plan, plan.Storage.Start + 1024, Super);
        }

        static void Grab(ImagePlan plan, long at, int length)
        {
            plan.Id.SuperAt.Add(at);
            plan.Id.Supers.Add(new byte[length]);
            plan.Id.SuperHave.Add(0);
        }

        // The new bytes of a chunk of the scan (image offsets done to done + read, at buffer[at])
        public static void Take(ImagePlan plan, long done, byte[] buffer, int at, int read)
        {
            IdScan s = plan.Id;
            for (int i = 0; i < s.SuperAt.Count; ++i)
            {
                long from = Math.Max(done, s.SuperAt[i] + s.SuperHave[i]), to = Math.Min(done + read, s.SuperAt[i] + s.Supers[i].Length);
                if (from >= to) continue;
                Buffer.BlockCopy(buffer, at + (int)(from - done), s.Supers[i], (int)(from - s.SuperAt[i]), (int)(to - from));
                s.SuperHave[i] = (int)(to - s.SuperAt[i]);
            }
            // once the first superblock of the storage is whole: where its copies are (they come later in the image)
            if (!s.BackupsAdded && s.SuperHave.Count > 1 && s.SuperHave[1] == Super)
            {
                s.BackupsAdded = true;
                foreach (long b in Backups(s.Supers[1], plan.Storage.Size)) Grab(plan, plan.Storage.Start + b, Super);
            }
        }

        // The places in a buffer of the scan where the menus name the boot partition (only inside the system partition)
        public static void Find(ImagePlan plan, byte[] buffer, int have, long bufferStart)
        {
            Find(plan, buffer, have, bufferStart, BootName, plan.Id.BootNames);
            Find(plan, buffer, have, bufferStart, Search, plan.Id.Searches);
        }

        static void Find(ImagePlan plan, byte[] buffer, int have, long bufferStart, string what, List<long> into)
        {
            byte[] w = Encoding.ASCII.GetBytes(what);
            foreach (int at in Engine.Find(buffer, have, w))
            {
                int valueAt = at + w.Length;
                long where = bufferStart + valueAt;
                // (one that the buffer cuts comes whole in the next one)
                if (valueAt + SerialLength > have || bufferStart + at < plan.System.Start || where + SerialLength > plan.System.End ||
                    into.Contains(where))
                    continue;
                into.Add(where);
                plan.Id.Values.Add(Encoding.ASCII.GetString(buffer, valueAt, SerialLength));
            }
        }

        public static void EndScan(ImagePlan plan)
        {
            IdScan s = plan.Id;
            s.BootNames.Sort();
            s.Searches.Sort();
            int backup;
            if (s.SuperHave[0] == Sector && SerialOffset(s.Supers[0], out backup) >= 0)
            {
                uint serial;
                SerialOf(s.Supers[0], out serial);
                s.ImageSerial = serial;
                s.SerialText = SerialText(serial);
                s.SerialAt.Add(plan.System.Start + SerialOffset(s.Supers[0], out backup));
                if (backup > 0) s.SerialAt.Add(plan.System.Start + (long)backup * Sector + SerialOffset(s.Supers[0], out backup));
            }
        }

        // The image names its boot partition as this installer knows it: its 8 entries (4 in each menu) and, in a GRUB
        // menu of 1.2 or later, the 4 lines that look for it, each with the serial number of its FAT (letters of either case)
        public static bool KnowsSerial(ImagePlan plan)
        {
            IdScan s = plan.Id;
            if (!plan.Scanned || s.SerialText == null || s.BootNames.Count != 8 || (s.Searches.Count != 0 && s.Searches.Count != 4)) return false;
            foreach (string v in s.Values)
                if (!string.Equals(v, s.SerialText, StringComparison.OrdinalIgnoreCase)) return false;
            return true;
        }

        // The GUID of the disk and those of its partitions, in the order of where they start, from the partition table at the
        // start of a disk or an image (its first 34 sectors at least), when both its checksums are right; null otherwise
        public static List<Guid> TableIds(byte[] head, out Guid disk)
        {
            disk = Guid.Empty;
            if (head == null || head.Length < 34 * Sector || Encoding.ASCII.GetString(head, Sector, 8) != "EFI PART") return null;
            int size = BitConverter.ToInt32(head, Sector + 12);
            long entriesLba = BitConverter.ToInt64(head, Sector + 72);
            int count = BitConverter.ToInt32(head, Sector + 80), entrySize = BitConverter.ToInt32(head, Sector + 84);
            if (size < 92 || size > Sector || entrySize != 128 || count < 1 || count > 256 || entriesLba < 2 ||
                entriesLba * Sector + (long)count * 128 > head.Length)
                return null;
            var h = new byte[size];
            Buffer.BlockCopy(head, Sector, h, 0, size);
            uint stored = BitConverter.ToUInt32(h, 16);
            h[16] = h[17] = h[18] = h[19] = 0;
            if (Crc32.Of(h, 0, size) != stored || Crc32.Of(head, (int)(entriesLba * Sector), count * 128) != BitConverter.ToUInt32(head, Sector + 88))
                return null;
            var b = new byte[16];
            Buffer.BlockCopy(head, Sector + 56, b, 0, 16);
            disk = new Guid(b);
            var found = new SortedList<long, Guid>();
            for (int i = 0; i < count; ++i)
            {
                int at = (int)(entriesLba * Sector) + i * 128;
                bool used = false;
                for (int k = 0; k < 16; ++k) if (head[at + k] != 0) used = true;
                if (!used) continue;
                Buffer.BlockCopy(head, at + 16, b, 0, 16);
                long first = BitConverter.ToInt64(head, at + 32);
                if (found.ContainsKey(first)) return null;
                found.Add(first, new Guid(b));
            }
            return new List<Guid>(found.Values);
        }

        // ---- the storage's file system

        // CRC-32C (Castagnoli) as ext4 computes it: no inversion at the end
        static readonly uint[] C = MakeC();

        static uint[] MakeC()
        {
            var t = new uint[256];
            for (uint i = 0; i < 256; ++i)
            {
                uint c = i;
                for (int k = 0; k < 8; ++k) c = (c & 1) != 0 ? 0x82F63B78u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }

        public static uint Crc32c(uint crc, byte[] data, int offset, int count)
        {
            for (int i = 0; i < count; ++i) crc = C[(crc ^ data[offset + i]) & 0xFF] ^ (crc >> 8);
            return crc;
        }

        static uint U32(byte[] b, int at) { return BitConverter.ToUInt32(b, at); }

        const uint IncompatCsumSeed = 0x2000, IncompatRecover = 0x4, Incompat64Bit = 0x80, RoCompatMetadataCsum = 0x400, RoCompatSparse = 0x1, CompatSparse2 = 0x200;

        // Whether a superblock is one whose UUID can be changed by itself: its checksum covers it, and nothing else does
        // (metadata_csum with metadata_csum_seed: the checksums of everything else start from a seed of their own, which
        // tune2fs sets in scripts/mkimage); and its checksum is the one it says.
        public static bool SuperOk(byte[] sb)
        {
            if (sb == null || sb.Length < Super || sb[0x38] != 0x53 || sb[0x39] != 0xEF) return false;
            if ((U32(sb, 0x64) & RoCompatMetadataCsum) == 0 || (U32(sb, 0x60) & IncompatCsumSeed) == 0 || sb[0x175] != 1) return false;
            return Crc32c(0xFFFFFFFFu, sb, 0, 0x3FC) == U32(sb, 0x3FC);
        }

        // Where the copies of the superblock are, from the start of the partition (size bytes): the first block of
        // groups 1, 3, 5, 7, 9, 25, 27, 49... (sparse_super), the two that sparse_super2 names, or every group
        internal static List<long> Backups(byte[] sb, long size)
        {
            var found = new List<long>();
            if (!SuperOk(sb)) return found;
            uint log = U32(sb, 0x18), first = U32(sb, 0x14), perGroup = U32(sb, 0x20);
            if (log > 6 || perGroup == 0) return found;
            long blockSize = 1024L << (int)log;
            ulong blocks = U32(sb, 0x04) | ((U32(sb, 0x60) & Incompat64Bit) != 0 ? (ulong)U32(sb, 0x150) << 32 : 0);
            if (blocks <= first) return found;
            long groups = (long)((blocks - first + perGroup - 1) / perGroup);
            // (a group that starts past the end of the partition ends the look: the ones after it do too)
            for (long g = 1; g < groups && found.Count < 64; ++g)
            {
                long at = (g * perGroup + first) * blockSize;
                if (at + Super > size) break;
                bool has;
                if ((U32(sb, 0x5C) & CompatSparse2) != 0) has = g == U32(sb, 0x24C) || g == U32(sb, 0x250);
                else if ((U32(sb, 0x64) & RoCompatSparse) != 0) has = g == 1 || Power(g, 3) || Power(g, 5) || Power(g, 7);
                else has = true;
                if (has) found.Add(at);
            }
            return found;
        }

        static bool Power(long n, long b) { while (n > 1 && n % b == 0) n /= b; return n == 1; }

        // The image's storage can be given a UUID of its own: every superblock read whole and as SuperOk says, all with the
        // UUID of the first, and the menus naming that UUID in their 4 entries
        public static bool KnowsStorage(ImagePlan plan)
        {
            IdScan s = plan.Id;
            if (!plan.Scanned || s.Supers.Count < 2 || !Engine.IsUuid(plan.StorageUuid) || plan.StorageUuid != plan.StorageUuidInFs ||
                plan.StorageUuidOffsets.Count != 4)
                return false;
            byte[] first = s.Supers[1];
            for (int i = 1; i < s.Supers.Count; ++i)
            {
                byte[] sb = s.Supers[i];
                if (s.SuperHave[i] != Super || !SuperOk(sb)) return false;
                for (int k = 0; k < 16; ++k) if (sb[0x68 + k] != first[0x68 + k]) return false;
            }
            return true;
        }

        public static byte[] UuidBytes(string uuid)
        {
            string hex = uuid.Replace("-", "");
            var b = new byte[16];
            for (int i = 0; i < 16; ++i) b[i] = Convert.ToByte(hex.Substring(2 * i, 2), 16);
            return b;
        }

        // ---- what is written

        static byte[] Random(int n)
        {
            var b = new byte[n];
            random.GetBytes(b);
            return b;
        }

        // a random UUID (version 4), as text
        public static string NewUuid()
        {
            byte[] b = Random(16);
            b[6] = (byte)((b[6] & 0x0F) | 0x40);
            b[8] = (byte)((b[8] & 0x3F) | 0x80);
            string h = Words.Hex(b);
            return h.Substring(0, 8) + "-" + h.Substring(8, 4) + "-" + h.Substring(12, 4) + "-" + h.Substring(16, 4) + "-" + h.Substring(20);
        }

        // The identifiers of a disk written from this image: new ones for whatever of it this installer knows. table: the
        // whole disk is written, with the partition table of the image
        public static Ids New(ImagePlan plan, bool table)
        {
            var ids = new Ids();
            if (table)
            {
                ids.Disk = new Guid(NewUuid());
                ids.System = new Guid(NewUuid());
                ids.Storage = new Guid(NewUuid());
            }
            if (KnowsSerial(plan))
            {
                ids.HasSerial = true;
                ids.Serial = NewSerial(plan.Id.ImageSerial);
            }
            if (KnowsStorage(plan))
            {
                string uuid;
                do uuid = NewUuid(); while (uuid == plan.StorageUuid);
                ids.StorageFs = uuid;
            }
            return ids;
        }

        // A serial number for a boot partition: none of those
        public static uint NewSerial(params uint[] not)
        {
            uint serial;
            do serial = BitConverter.ToUInt32(Random(4), 0); while (serial == 0 || Array.IndexOf(not, serial) >= 0);
            return serial;
        }

        // An update: the serial number of the boot partition that the disk has already
        public static Ids Keep(uint serial)
        {
            var ids = new Ids();
            ids.HasSerial = true;
            ids.Serial = serial;
            return ids;
        }

        static Patch Make(long offset, byte[] bytes)
        {
            var p = new Patch();
            p.Offset = offset;
            p.Bytes = bytes;
            return p;
        }

        // The serial number in the boot sector (and its copy) and wherever the menus name the boot partition
        public static List<Patch> SerialPatches(ImagePlan plan, uint serial)
        {
            if (!KnowsSerial(plan))
                throw new InvalidDataException(L.F(
                    "The boot menus of this image are not the ones this installer knows ({0} places that name the boot partition, 8 or " +
                    "12 were expected). It cannot be used to update.", plan.Id.BootNames.Count + plan.Id.Searches.Count));
            var patches = new List<Patch>();
            foreach (long at in plan.Id.SerialAt) patches.Add(Make(at, BitConverter.GetBytes(serial)));
            byte[] text = Encoding.ASCII.GetBytes(SerialText(serial));
            foreach (long at in plan.Id.BootNames) patches.Add(Make(at, text));
            foreach (long at in plan.Id.Searches) patches.Add(Make(at, text));
            return patches;
        }

        // Where the superblocks of a storage that is in use are (from the start of the partition), when its UUID can be changed in
        // them and nowhere else: the file system was shut down cleanly, with no error and nothing in its journal (which would
        // put the old superblock back), its copies are where they have to be, and every one is as SuperOk says, with one UUID.
        // null, and why, otherwise. (Reads only.)
        public static List<long> StorageCopies(Func<long, int, byte[]> read, long size, out string why)
        {
            why = "";
            try
            {
                byte[] first = read(1024, Super);
                if (!SuperOk(first)) { why = "its superblock is not one that is changed by itself"; return null; }
                if ((first[0x3A] & 1) == 0 || (first[0x3A] & 2) != 0) { why = "its file system was not shut down cleanly, or has errors"; return null; }
                if ((U32(first, 0x60) & IncompatRecover) != 0) { why = "its journal has to be replayed"; return null; }
                var at = new List<long> { 1024 };
                at.AddRange(Backups(first, size));
                foreach (long a in at)
                {
                    byte[] sb = read(a, Super);
                    if (!SuperOk(sb)) { why = "the copy of its superblock at " + a + " is not one that is changed by itself"; return null; }
                    for (int k = 0; k < 16; ++k)
                        if (sb[0x68 + k] != first[0x68 + k]) { why = "the copy of its superblock at " + a + " has another UUID"; return null; }
                }
                return at;
            }
            catch (Exception e) { why = "its superblocks could not be read: " + e.Message; return null; }
        }

        // The UUID of a storage that is in use, in every superblock (StorageCopies looks at it again): the copies first and the
        // first superblock last, in whole pieces of 4096 bytes, and read back. Where something fails, the old bytes are put
        // back, and it throws: the storage is as it was.
        public static void RenewStorage(Stream partition, long size, string uuid)
        {
            Func<long, int, byte[]> read = DiagFolder.Reader(partition, size);
            string why;
            List<long> at = StorageCopies(read, size, out why);
            if (at == null) throw new InvalidOperationException("the UUID of that storage is not changed: " + why);
            byte[] u = UuidBytes(uuid);
            var olds = new List<KeyValuePair<long, byte[]>>();
            try
            {
                for (int i = at.Count - 1; i >= 0; --i)
                {
                    long piece = at[i] / 4096 * 4096;
                    byte[] bytes = read(piece, 4096);
                    olds.Add(new KeyValuePair<long, byte[]>(piece, (byte[])bytes.Clone()));
                    int o = (int)(at[i] - piece);
                    Buffer.BlockCopy(u, 0, bytes, o + 0x68, 16);
                    Buffer.BlockCopy(BitConverter.GetBytes(Crc32c(0xFFFFFFFFu, bytes, o, 0x3FC)), 0, bytes, o + 0x3FC, 4);
                    partition.Seek(piece, SeekOrigin.Begin);
                    partition.Write(bytes, 0, bytes.Length);
                }
                partition.Flush();
                // (from the disk, not from what the reader remembers)
                Func<long, int, byte[]> fresh = DiagFolder.Reader(partition, size);
                List<long> after = StorageCopies(fresh, size, out why);
                if (after == null || after.Count != at.Count || Engine.Ext4Uuid(fresh(0, 2048)) != uuid)
                    throw new IOException("the superblocks do not read back as what was written " + why);
            }
            catch (Exception)
            {
                for (int i = olds.Count - 1; i >= 0; --i)
                {
                    partition.Seek(olds[i].Key, SeekOrigin.Begin);
                    partition.Write(olds[i].Value, 0, olds[i].Value.Length);
                }
                partition.Flush();
                throw;
            }
        }

        // The UUID of the storage's file system in each of its superblocks, each with its checksum made again
        public static List<Patch> StoragePatches(ImagePlan plan, string uuid)
        {
            if (!KnowsStorage(plan)) throw new InvalidOperationException("The file system of the storage of this image is not one whose UUID is changed.");
            var patches = new List<Patch>();
            for (int i = 1; i < plan.Id.Supers.Count; ++i) patches.Add(Make(plan.Id.SuperAt[i], WithUuid(plan.Id.Supers[i], uuid)));
            return patches;
        }

        // A superblock with that UUID, its checksum made again
        internal static byte[] WithUuid(byte[] super, string uuid)
        {
            var sb = (byte[])super.Clone();
            Buffer.BlockCopy(UuidBytes(uuid), 0, sb, 0x68, 16);
            Buffer.BlockCopy(BitConverter.GetBytes(Crc32c(0xFFFFFFFFu, sb, 0, 0x3FC)), 0, sb, 0x3FC, 4);
            return sb;
        }
    }
}
