// LibreELEC Hades installer for Windows: LibreELEC Hades with everything it has, from one disk to another.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The disk that it moves from is only read. What goes is what is in use of its two partitions, and of its space for films; what is not
// in use goes as zeros or does not go. The other disk gets a partition table and identifiers of its own, as a new installation does
// (Identity), the boot menus say those and are the ones of its place (inside the PC or on USB), and what belongs to one drive alone, its
// secret (DriveSecret), stays behind. It is written with no partition table, read back whole, and only then gets it: cut short at any
// moment, it starts nothing, and the first disk is as it was. The storage keeps the size of its file system in a larger partition, with
// the mark DiskTable.Grow: LibreELEC Hades grows it as it runs (hades-grow-storage). MovePlan of the installer for Linux makes the same
// bytes from the same identifiers.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace Hades.Installer
{
    // What the person reads where a drive cannot be moved as it is.
    sealed class MoveException : Exception
    {
        public MoveException(string said, string why) : base(said) { Log.Line("move: " + why); }
    }

    // What is in use of the ext4 of a storage (Ext4Use of the installer for Linux). Everything that says so has to have the checksum that
    // it says: InvalidDataException otherwise.
    sealed partial class Ext4
    {
        public sealed class Use
        {
            readonly Ext4 fs;
            readonly byte[] sb;
            readonly long blocks;
            readonly int perGroup;
            readonly bool wide;
            public readonly long Bytes, Taken; // how long the file system is; about how much of it is in use
            public readonly bool Orphans;      // files that were deleted while they were open are still to be forgotten
            // After Look: the stretches that are read, and those that go as zeros (the part of the tables of files that never had one)
            public List<long[]> Used, Blank;

            static void Need(bool good, string why) { if (!good) throw new InvalidDataException(why); }

            public Use(Func<long, int, byte[]> read, long size)
            {
                string why;
                fs = Open(read, size, out why);
                Need(fs != null, why);
                sb = read(1024, 1024);
                Need(Identity.SuperOk(sb) && (U32(sb, 0x64) & 0x200) == 0, "its superblock is not one that is known");
                // (meta_bg puts the descriptors of the groups elsewhere)
                Need((fs.Incompat & 0x10) == 0, "descriptors of the groups in meta_bg");
                wide = (fs.Incompat & 0x80) != 0;
                Orphans = (U32(sb, 0x64) & 0x10000) != 0;
                blocks = U32(sb, 4) | (wide ? (long)U32(sb, 0x150) << 32 : 0);
                long free = U32(sb, 0xC) | (wide ? (long)U32(sb, 0x158) << 32 : 0);
                perGroup = (int)U32(sb, 0x20);
                Bytes = blocks * fs.BlockBytes;
                Taken = Bytes - free * fs.BlockBytes;
                Need(perGroup > 0 && perGroup <= 8 * fs.BlockBytes && Bytes <= size && blocks > fs.firstDataBlock && Taken >= 0,
                     "a superblock with values that are not sane");
            }

            public void Look()
            {
                long block = fs.BlockBytes, first0 = fs.firstDataBlock, groups = (blocks - first0 + perGroup - 1) / perGroup;
                uint seed = U32(sb, 0x270);
                long table = ExShape.Up(groups * fs.DescBytes, block);
                // (a superblock, the descriptors and the room for more of them)
                long own = 1 + table / block + U16(sb, 0xCE);
                var copies = new HashSet<long> { 0 };
                foreach (long at in Identity.Backups(sb, fs.size)) copies.Add((at / block - first0) / perGroup);
                List<long[]> used = new List<long[]>(), blank = new List<long[]>();
                byte[] descs = null;
                for (long g = 0; g < groups; ++g)
                {
                    // (the descriptors, 1 MiB of them at a time)
                    int each = (1 << 20) / fs.DescBytes, k = (int)(g % each);
                    if (k == 0) descs = fs.read((first0 + 1) * block + g * fs.DescBytes, (int)Math.Min(1 << 20, table - g * fs.DescBytes));
                    byte[] d = Der.Slice(descs, k * fs.DescBytes, (k + 1) * fs.DescBytes);
                    int stored = U16(d, 0x1E);
                    d[0x1E] = d[0x1F] = 0;
                    uint sum = Identity.Crc32c(Identity.Crc32c(seed, BitConverter.GetBytes((uint)g), 0, 4), d, 0, d.Length);
                    Need((sum & 0xFFFF) == stored, "the descriptor of group " + g + " does not have the checksum that it says");
                    long bitmap = Place(d, 0, 0x20, g), inodes = Place(d, 4, 0x24, g), files = Place(d, 8, 0x28, g), first = first0 + g * perGroup;
                    int flags = U16(d, 0x12), count = (int)Math.Min(perGroup, blocks - first);
                    if ((flags & 2) != 0)
                    {
                        // (its bitmap was never written: what it has is known)
                        if (copies.Contains(g)) used.Add(new[] { first, Math.Min(own, count) });
                    }
                    else
                    {
                        byte[] bits = fs.read(bitmap * block, (int)block);
                        uint said = (uint)U16(d, 0x18) | (wide ? (uint)U16(d, 0x38) << 16 : 0);
                        Need((Identity.Crc32c(seed, bits, 0, perGroup / 8) & (wide ? 0xFFFFFFFF : 0xFFFF)) == said,
                             "the bitmap of group " + g + " does not have the checksum that it says");
                        Runs.InBits(bits, count, first, used);
                    }
                    long all = ExShape.Up((long)fs.InodesPerGroup * fs.InodeBytes, block) / block;
                    long never = (flags & 1) != 0 ? fs.InodesPerGroup : Math.Min(fs.InodesPerGroup, U16(d, 0x1C) | (wide ? U16(d, 0x32) << 16 : 0));
                    long some = ExShape.Up((fs.InodesPerGroup - never) * fs.InodeBytes, block) / block;
                    Need(files + all <= blocks, "the table of files of group " + g + " is past the end");
                    used.Add(new[] { bitmap, 1L });
                    used.Add(new[] { inodes, 1L });
                    used.Add(new[] { files, some });
                    blank.Add(new[] { files + some, all - some });
                }
                blank = Runs.Joined(blank);
                Used = Scaled(Runs.Without(Runs.Joined(used), blank), block);
                Blank = Scaled(blank, block);
            }

            long Place(byte[] d, int low, int high, long group)
            {
                long n = U32(d, low) | (wide ? (long)U32(d, high) << 32 : 0);
                Need(n > 0 && n < blocks, "group " + group + " says that something is past the end");
                return n;
            }

            static List<long[]> Scaled(List<long[]> runs, long block)
            {
                foreach (long[] r in runs) { r[0] *= block; r[1] *= block; }
                return runs;
            }

            // Whether there is something with that name in its root
            public bool Has(string name) { return fs.Lookup(fs.ReadInode(2), name) != 0; }

            // Where the file "path" of so many bytes is, or null
            public List<long[]> Find(string path, long bytes, out string why)
            {
                Ext4File f = fs.Find(path, bytes, out why);
                return f == null ? null : f.Runs;
            }
        }
    }

    // The FAT16 of a system partition as it goes to another disk: what is in use of it, with files changed.
    sealed class FatEdit
    {
        readonly Fat16 fat;
        readonly ushort[] table;
        readonly byte[] root;
        readonly Dictionary<int, byte[]> clusters = new Dictionary<int, byte[]>();
        bool rootChanged, tableChanged;

        public FatEdit(Fat16 fat)
        {
            this.fat = fat;
            table = (ushort[])fat.Table.Clone();
            root = (byte[])fat.Root.Clone();
        }

        byte[] Cluster(int c)
        {
            byte[] b;
            return clusters.TryGetValue(c, out b) ? b : fat.Cluster(c);
        }

        byte[] All(List<int> chain)
        {
            var all = new byte[chain.Count * fat.ClusterBytes];
            for (int i = 0; i < chain.Count; ++i) Cluster(chain[i]).CopyTo(all, i * fat.ClusterBytes);
            return all;
        }

        // The file "path" becomes what "how" gives of its bytes; false where there is none
        public bool Change(string path, Func<byte[], byte[]> how)
        {
            string[] names = path.Split('/');
            byte[] dir = root;
            List<int> dirChain = null;
            for (int i = 0; i < names.Length - 1; ++i)
            {
                DirEnt f = SbDir.Find(SbDir.List(dir), names[i]);
                if (f == null) return false;
                dirChain = f.Folder ? fat.Chain(f.First, 256) : null;
                if (dirChain == null) throw new InvalidDataException("a folder of the system partition is broken");
                dir = All(dirChain);
            }
            DirEnt e = SbDir.Find(SbDir.List(dir), names[names.Length - 1]);
            if (e == null || e.Folder || e.Size <= 0) return false;
            if (e.Size > 256 * 1024) throw new InvalidDataException(path + " is too large to be a boot menu");
            int unit = fat.ClusterBytes;
            List<int> own = fat.Chain(e.First, (int)(ExShape.Up(e.Size, unit) / unit));
            if (own == null || (long)own.Count * unit < e.Size) throw new InvalidDataException(path + ": its chain of clusters is broken");
            byte[] old = Der.Slice(All(own), 0, (int)e.Size), made = how(old);
            while (own.Count * unit < made.Length)
            {
                int c = 2;
                while (c < table.Length && table[c] != 0) ++c;
                if (c == table.Length) throw new InvalidDataException("its system partition is full");
                table[own[own.Count - 1]] = (ushort)c;
                table[c] = 0xFFFF;
                tableChanged = true;
                own.Add(c);
            }
            for (int i = 0; i < own.Count; ++i)
            {
                var b = new byte[unit];
                if (i * unit < made.Length) Buffer.BlockCopy(made, i * unit, b, 0, Math.Min(unit, made.Length - i * unit));
                if (!Same(b, Cluster(own[i]))) clusters[own[i]] = b;
            }
            if (made.Length != old.Length)
            {
                byte[] size = BitConverter.GetBytes((uint)made.Length);
                if (dirChain == null) { size.CopyTo(root, e.Offset + 28); rootChanged = true; }
                else
                {
                    int c = dirChain[e.Offset / unit];
                    var b = (byte[])Cluster(c).Clone();
                    size.CopyTo(b, e.Offset % unit + 28);
                    clusters[c] = b;
                }
            }
            return true;
        }

        internal static bool Same(byte[] a, byte[] b)
        {
            if (a.Length != b.Length) return false;
            for (int i = 0; i < a.Length; ++i) if (a[i] != b[i]) return false;
            return true;
        }

        // What is in use, but the clusters that are new: from the start of the partition
        public List<long[]> Used()
        {
            var used = new List<long[]> { new[] { 0, fat.DataAt } };
            for (int c = 2; c < table.Length; ++c)
                if (table[c] != 0 && table[c] != 0xFFF7 && (fat.Table[c] != 0 || !clusters.ContainsKey(c))) used.Add(new[] { fat.ClusterAt(c), (long)fat.ClusterBytes });
            return Runs.Joined(used);
        }

        public void Patches(long start, List<Patch> into)
        {
            if (rootChanged) into.Add(Films.At(start + fat.RootAt, root));
            if (tableChanged)
            {
                var b = new byte[table.Length * 2];
                Buffer.BlockCopy(table, 0, b, 0, b.Length);
                for (int k = 0; k < fat.Fats; ++k) into.Add(Films.At(start + fat.FatAt + (long)k * fat.FatSectors * Fat16.Sector, b));
            }
            foreach (KeyValuePair<int, byte[]> c in clusters) into.Add(Films.At(start + fat.ClusterAt(c.Key), c.Value));
        }
    }

    // The identifiers that a disk gets when a LibreELEC Hades moves to it.
    sealed class MoveIds
    {
        public Guid Disk = new Guid(Identity.NewUuid()), System = new Guid(Identity.NewUuid()), Storage = new Guid(Identity.NewUuid()),
                    Films = new Guid(Identity.NewUuid());
        public uint FilmsSerial = Identity.NewSerial(), Serial;
        public string StorageFs = Identity.NewUuid();
    }

    // What moving a LibreELEC Hades to another disk writes there. The disk that it moves from is read through "read" (its bytes from its
    // start), and never written. Throws MoveException where it cannot be moved as it is.
    sealed class MovePlan
    {
        const int Sector = Engine.SectorBytes;
        // where the system partition starts on a disk of its own (SYSTEM_PART_START of the image)
        const long OwnStart = 8192L * Sector;
        // (init: HADES_FLASH_JOURNAL; HADES_TRIAL_END and HADES_TRIAL_GRUB: a version that it went back from, or that did not get to its init yet)
        const string JournalFile = ".hades-update-journal", BackFile = ".hades-trial-end", TrialFolder = "hades-trial", ResizeFile = ".please_resize_me";

        readonly Func<long, int, byte[]> read;
        readonly Ext4.Use storageUse;    // null: the storage is encrypted, and is copied whole
        public bool Encrypted { get { return storageUse == null; } }
        readonly Fat16 fat;
        readonly ExFatOnDisk exfat;
        readonly long start, storageAt, filmsAt;
        public readonly TablePart System, Storage, FilmsPart; // on the disk that is read; FilmsPart: null where it has no space for films
        public readonly bool Alone;  // that disk has LibreELEC Hades alone
        public readonly long Need;   // the least that the other disk has to have
        public readonly long Taken;  // about how much is copied
        // After Prepare
        public readonly List<Piece> Pieces = new List<Piece>();
        public readonly List<Patch> Patches = new List<Patch>();
        public MoveIds Ids;
        public long Size, StorageBytes, Bytes;
        public bool Inside, Grows;
        bool secretLeft;
        byte[] head, tail;
        long tailAt;
        readonly List<Patch> still = new List<Patch>();

        // that LibreELEC Hades starts with Secure Boot
        public bool HasCertificate { get { return SbDisk.Cert(Part(System), System.Size) != null; } }

        static string TurnOff { get { return L.T("Start Hades with this drive, turn it off from its menu and come back: that way everything is saved."); } }

        static MoveException SystemFault(string why)
        {
            return new MoveException(L.F("The system of that drive has to be put right first: use “{0}” with it, and come back.", L.T("Check and repair")), why);
        }

        static MoveException StorageFault(string why)
        {
            return new MoveException(L.T("The storage of that drive has a fault: Hades checks it as it starts.") + " " + TurnOff, "the storage: " + why);
        }

        // systemAt, storageAt: where the partitions of LibreELEC Hades start (Disks.FindHades)
        public MovePlan(Func<long, int, byte[]> read, long systemAt, long storageAtOld)
        {
            this.read = read;
            List<TablePart> parts = DiskTable.Read(read);
            if (parts != null)
                foreach (TablePart p in parts)
                {
                    if (p.Start == systemAt) System = p;
                    else if (p.Start == storageAtOld) Storage = p;
                }
            if (System == null || Storage == null) throw SystemFault("the partition table is not whole");
            Alone = true;
            foreach (TablePart p in parts)
            {
                if (p == System || p == Storage || p.Type == DiskTable.Reserved) continue;
                if (FilmsPart == null && Films.Is(p)) FilmsPart = p;
                else Alone = false;
            }
            start = Alone ? System.Start : OwnStart;
            string why;
            bool fresh = false, encrypted = Luks.Is(Part(Storage)(0, Sector));
            try
            {
                if (!encrypted)
                {
                    storageUse = new Ext4.Use(Part(Storage), Storage.Size);
                    if (Identity.StorageCopies(Part(Storage), Storage.Size, out why) == null || storageUse.Orphans)
                        throw new MoveException(TurnOff, "the storage: " + (why.Length > 0 ? why : "its list of files to forget is not empty"));
                    fresh = storageUse.Has(ResizeFile);
                }
            }
            catch (InvalidDataException e) { throw StorageFault(e.Message); }
            if (fresh)
                throw new MoveException(L.T("That Hades has not started yet, and there is nothing of yours on it: install Hades on the other disk."),
                                        "it has not started yet");
            fat = Fat16.Open(Part(System), System.Size, out why);
            if (fat != null && !fat.SameFats) why = "the two copies of its table of files are not the same";
            if (fat == null || !fat.SameFats) throw SystemFault("the system partition: " + why);
            List<DirEnt> top = SbDir.List(fat.Root);
            if (SbDir.Find(top, JournalFile) != null) throw new MoveException(TurnOff, "an update was cut short");
            if (SbDir.Find(top, BackFile) != null || SbDir.Find(DriveCheck.Folder(fat, DriveCheck.Folder(fat, top, "EFI"), "BOOT"), TrialFolder) != null)
                throw new MoveException(TurnOff, "an update is on trial, or it went back from one, and it has not started since");
            if (Luks.Working(fat) || encrypted && Luks.Uuid(Part(Storage)(0, Sector)) == null) throw new MoveException(Luks.LetItFinish, "the storage: it is being converted");
            if (encrypted)
                try { Luks.WithUuid(Part(Storage), Identity.NewUuid()); }
                catch (InvalidDataException e) { throw StorageFault(e.Message); }
            if (FilmsPart != null)
            {
                try { exfat = new ExFatOnDisk(Part(FilmsPart), FilmsPart.Size); }
                catch (InvalidDataException e)
                {
                    throw new MoveException(L.T("The space for films of that drive was not left in order: open it on this PC, eject it as this system does, " +
                                                "and come back. If it asks to check it, let it."), "the space for films: " + e.Message);
                }
            }
            // (with a space for films, LibreELEC Hades keeps its size, and the films get what the other disk has more)
            storageAt = ExShape.Up(start + System.Size, ExShape.MiB);
            filmsAt = ExShape.Up(storageAt + Storage.Size, ExShape.MiB);
            Need = ExShape.Up((FilmsPart != null ? filmsAt + FilmsPart.Size : storageAt + (encrypted ? Storage.Size : storageUse.Bytes)) + 33 * Sector, 4096);
            Taken = System.Size + (encrypted ? Storage.Size : storageUse.Taken);
            if (exfat != null) foreach (long[] r in exfat.Used) Taken += r[1] * exfat.Cluster;
        }

        Func<long, int, byte[]> Part(TablePart p)
        {
            return delegate(long at, int count)
            {
                if (at < 0 || count < 0 || at + count > p.Size) throw new InvalidDataException("a read past the end of the partition");
                return read(p.Start + at, count);
            };
        }

        public static string TooSmall(long size, long need) { return L.F("It is too small ({0}; this Hades needs {1}).", Words.Size(size), Words.Size(need)); }

        // Everything that is written on a disk of "size" bytes, inside the PC or on USB. ids: the identifiers (null: new ones)
        public void Prepare(long size, bool inside, MoveIds ids = null)
        {
            if (size < Need) throw new MoveException(TooSmall(size, Need), "too small: " + size + " of " + Need);
            long end = (size - 33 * Sector) / 4096 * 4096;
            Size = size;
            Inside = inside;
            byte[] boot = Part(System)(0, Sector), first = Part(Storage)(Encrypted ? 0 : 1024, 1024);
            uint serial;
            int backup;
            if (Identity.SerialOffset(boot, out backup) != 39 || !Identity.SerialOf(boot, out serial)) throw SystemFault("its boot sector has no serial number");
            string fs = Engine.Ext4Uuid(Part(Storage)(0, 2048)) ?? Luks.Uuid(Part(Storage)(0, 2048)), why = null;
            Ids = ids;
            if (Ids == null)
            {
                Ids = new MoveIds();
                Ids.Serial = Identity.NewSerial(serial);
                while (Ids.StorageFs == fs) Ids.StorageFs = Identity.NewUuid();
            }
            // the system partition, whole: what is not in use of it goes as zeros (an old kernel, signed as this one, is not carried)
            var edit = new FatEdit(fat);
            var menus = new MoveMenus(Identity.SerialText(Ids.Serial), fs, Ids.StorageFs, inside);
            try
            {
                foreach (string path in new[] { "syslinux.cfg", "EFI/BOOT/grub.cfg" }) if (!edit.Change(path, menus.Menu)) why = "it has no " + path;
                edit.Change("EFI/BOOT/hades-systems/menu.cfg", menus.Systems);
                why = why ?? menus.Why;
            }
            catch (InvalidDataException e) { why = e.Message; }
            if (why != null) throw SystemFault("the boot menus: " + why);
            Runs.ToPieces(Pieces, start, System.Start, edit.Used(), new long[0][], System.Size);
            Patches.Add(Films.At(start + 39, BitConverter.GetBytes(Ids.Serial)));
            edit.Patches(start, Patches);
            // the storage: what is in use of it, with another UUID and without the secret of the drive that is read
            if (Encrypted) CopyClosed();
            else CopyFiles();
            if (exfat != null) exfat.Move(filmsAt, end - filmsAt, Ids.FilmsSerial, FilmsPart.Start, Pieces, Patches);
            StorageBytes = (exfat != null ? filmsAt : end) - storageAt;
            Grows = !Encrypted && StorageBytes - storageUse.Bytes >= ExShape.MiB;
            var entries = new byte[3 * 128];
            DiskTable.Entry(inside ? Engine.EfiSystem : DiskTable.Data, Ids.System, start, System.Size, "system", DiskTable.LegacyBoot).CopyTo(entries, 0);
            DiskTable.Entry(Engine.LinuxData, Ids.Storage, storageAt, StorageBytes, "storage", Grows ? DiskTable.Grow : 0).CopyTo(entries, 128);
            if (exfat != null) DiskTable.Entry(DiskTable.Data, Ids.Films, filmsAt, end - filmsAt, Films.Name, 0).CopyTo(entries, 256);
            head = DiskTable.Whole(size, Ids.Disk, entries, Alone ? Der.Slice(read(0, Sector), 0, 440) : null, out tail, out tailAt);
            Bytes = Installer.Pieces.Total(Pieces);
            // what has to be the same when it was all read: nobody wrote on the disk meanwhile
            still.Add(Films.At(0, read(0, 34 * Sector)));
            still.Add(Films.At(System.Start, read(System.Start, (int)fat.DataAt)));
            still.Add(Films.At(Storage.Start + (Encrypted ? 0 : 1024), first));
            if (exfat != null) still.AddRange(exfat.Still(FilmsPart.Start));
        }

        // The storage, but for the secret of the drive that is read, with another UUID
        void CopyFiles()
        {
            string why;
            try { storageUse.Look(); }
            catch (InvalidDataException e) { throw StorageFault(e.Message); }
            var blank = new List<long[]>(storageUse.Blank);
            List<long[]> secret = storageUse.Find(DriveRules.FilePath, DriveRules.FileSize, out why);
            if (secret != null) blank.AddRange(secret);
            else Log.Line("move: no secret of the drive to leave: " + why);
            secretLeft = secret != null;
            blank = Runs.Joined(blank);
            Runs.ToPieces(Pieces, storageAt, Storage.Start, Runs.Without(storageUse.Used, blank), blank, 0);
            List<long> copies = Identity.StorageCopies(Part(Storage), Storage.Size, out why);
            if (copies == null) throw new MoveException(TurnOff, "the storage: " + why);
            foreach (long at in copies) Patches.Add(Films.At(storageAt + at, Identity.WithUuid(Part(Storage)(at, 1024), Ids.StorageFs)));
        }

        // An encrypted one: every byte of its partition, as it is, with another UUID in its two headers. What is in use of it only LibreELEC Hades
        // knows, which makes its file system as large as the partition once it opens it
        void CopyClosed()
        {
            Runs.ToPieces(Pieces, storageAt, Storage.Start, new List<long[]> { new[] { 0, Storage.Size } }, new long[0][], 0);
            try { foreach (KeyValuePair<long, byte[]> h in Luks.WithUuid(Part(Storage), Ids.StorageFs)) Patches.Add(Films.At(storageAt + h.Key, h.Value)); }
            catch (InvalidDataException e) { throw StorageFault(e.Message); }
        }

        static string Stays { get { return L.T("The drive that you move from stays as it was."); } }
        static string Empty { get { return L.T("The other disk is left empty."); } }

        // Writes it on the other disk: its partition table first of all taken away, the pieces, read back and compared, and then its new
        // table. Returns the SHA-256 of what was written.
        public string Write(Stream target, Engine.Progress progress, Func<bool> cancelled)
        {
            var zeros = new byte[Engine.Head];
            long last = (Size - Engine.Head) / Sector * Sector;
            Put(target, 0, zeros, zeros.Length);
            Put(target, last, zeros, (int)(Size / Sector * Sector - last));
            target.Flush();
            string sent;
            try
            {
                sent = Installer.Pieces.Write(read, target, Pieces, Patches,
                                              delegate(long done) { if (progress != null) progress(Engine.Writing, done, Bytes); }, cancelled);
            }
            catch (SourceException e)
            {
                throw new MoveException(L.T("The drive that you move from did not give all that is on it: it may be failing.") + " " + Empty,
                                        "the disk that is read: " + e.Message);
            }
            target.Flush();
            string bad = L.T("What was read back from the other disk is not what was written: it may be failing. Use another one.") + " " + Stays;
            if (Installer.Pieces.Read(target, Pieces, delegate(long done) { if (progress != null) progress(Engine.Verifying, done, Bytes); }, cancelled) != sent)
                throw new MoveException(bad, "read back: not what was written");
            foreach (Patch p in still)
                if (!FatEdit.Same(read(p.Offset, p.Bytes.Length), p.Bytes))
                    throw new MoveException(L.T("Something wrote on the drive that you move from while it was read: close what uses it and start again.") +
                                            " " + Empty, "the disk that is read changed at byte " + p.Offset);
            Put(target, tailAt, tail, tail.Length);
            target.Flush();
            Put(target, 0, head, head.Length);
            target.Flush();
            if (!FatEdit.Same(Get(target, 0, head.Length), head) || !FatEdit.Same(Get(target, tailAt, tail.Length), tail))
            {
                Put(target, 0, zeros, zeros.Length);
                target.Flush();
                throw new MoveException(bad, "the partition table does not read back");
            }
            return sent;
        }

        static void Put(Stream s, long at, byte[] data, int count)
        {
            s.Seek(at, SeekOrigin.Begin);
            s.Write(data, 0, count);
        }

        static byte[] Get(Stream s, long at, int count)
        {
            var data = new byte[count];
            s.Seek(at, SeekOrigin.Begin);
            Engine.ReadFull(s, data, count);
            return data;
        }

        public string Summary()
        {
            return "system " + System.Size + " bytes to " + start + ", storage " + (Encrypted ? "encrypted, " + Storage.Size : storageUse.Bytes.ToString()) + " of " + StorageBytes + " to " + storageAt +
                   (exfat != null ? ", films " + FilmsPart.Size + " to " + filmsAt : "") + "; " + Bytes + " bytes in " + Pieces.Count + " pieces; boot partition " +
                   Identity.SerialText(Ids.Serial) + ", storage " + Ids.StorageFs + ", partitions " + Ids.System.ToString("D") + " and " + Ids.Storage.ToString("D") +
                   "; " + (Inside ? "inside the PC" : "on USB") + (secretLeft ? "; the secret of the drive is left" : "");
        }
    }

    // The boot menus of a LibreELEC Hades that moves: the names of its partitions, and what hides the other disks in its entries.
    sealed class MoveMenus
    {
        static readonly Encoding text = Encoding.GetEncoding(28591); // (each byte a character, and back)
        readonly string serial, oldFs, newFs;
        readonly bool inside;
        readonly List<string> seen = new List<string>();
        int files, searches, disks, hides;

        public MoveMenus(string serial, string oldFs, string newFs, bool inside)
        {
            this.serial = serial;
            this.oldFs = oldFs;
            this.newFs = newFs;
            this.inside = inside;
        }

        // What each "before" of a menu is followed by, "length" characters long, becomes "value" where "which" says so; how many there are
        static int Name(ref string menu, string before, int length, Func<string, bool> which, string value)
        {
            int n = 0;
            for (int at = menu.IndexOf(before, StringComparison.Ordinal); at >= 0; at = menu.IndexOf(before, at + 1, StringComparison.Ordinal))
            {
                int from = at + before.Length;
                if (from + length > menu.Length || !which(menu.Substring(from, length))) continue;
                menu = menu.Substring(0, from) + value + menu.Substring(from + length);
                ++n;
            }
            return n;
        }

        // A menu for a disk inside the PC, or for a drive on USB. Its length stays where there is room for it.
        public static string For(string menu, bool inside)
        {
            int more = Engine.HideInternal.Length - Engine.HideOthers.Length;
            if (!inside) return Regex.Replace(menu, Regex.Escape(Engine.HideOthers) + "( {" + more + "})?(?=[ \r\n])", Engine.HideInternal);
            bool others = menu.Split('\n')[0].Contains("other-disks-hidden");
            return menu.Replace(Engine.HideInternal, (others ? Engine.HideOthers : "").PadRight(Engine.HideInternal.Length));
        }

        static int Count(string menu, string what)
        {
            int n = 0;
            for (int at = menu.IndexOf(what, StringComparison.Ordinal); at >= 0; at = menu.IndexOf(what, at + what.Length, StringComparison.Ordinal)) ++n;
            return n;
        }

        // syslinux.cfg, and grub.cfg
        public byte[] Menu(byte[] old)
        {
            string menu = text.GetString(old);
            Func<string, bool> any = delegate { return true; };
            seen.Add(Name(ref menu, Identity.BootName, Identity.SerialLength, any, serial).ToString());
            searches += Name(ref menu, Identity.Search, Identity.SerialLength, any, serial);
            disks += Name(ref menu, Engine.DiskUuid, Engine.UuidLength, Engine.IsUuid, newFs);
            menu = For(menu, inside);
            hides += Count(menu, inside ? Engine.HideOthers : Engine.HideInternal);
            ++files;
            return text.GetBytes(menu);
        }

        // The menu of the systems of this computer, where it is turned on, looks for the storage too
        public byte[] Systems(byte[] old)
        {
            string menu = text.GetString(old);
            Name(ref menu, "--set=hades_storage ", Engine.UuidLength, delegate(string v) { return v == oldFs; }, newFs);
            return text.GetBytes(menu);
        }

        // Why they are not the menus that this program knows, or null
        public string Why
        {
            get
            {
                string boots = string.Join("+", seen.ToArray());
                return files == 2 && boots == "4+4" && (searches == 0 || searches == 4) && disks == 4 && hides == 4 ? null :
                       files + " files, " + boots + " entries, " + searches + " searches, " + disks + " of the storage, " + hides + " that hide the disks";
            }
        }
    }
}
