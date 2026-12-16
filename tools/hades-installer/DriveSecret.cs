// LibreELEC Hades installer for Windows: the secret of the drive. With Secure Boot, the start of Hades proves that the drive it starts
// from is one that this PC knows: the storage of the drive keeps a secret of 4096 bytes for each PC that starts it, each in its own place
// of the file /.hades-secureboot/drive, and the firmware variable HadesDrives of this PC lists the SHA-256 of the secret of each drive
// that it starts, with the PARTUUID of its storage and where in it the secret is. Only the kernel reads a secret, and only before the
// seal. The kernel makes a secret where a start may (security/hades/drive.c of linux-9930); this installer makes one when it installs
// or updates with Secure Boot, so that the first start of a drive already proves it and asks nothing.
// The rules are those of the kernel (include/linux/hades_seal_rules.h), written again here, and the self-test holds them to the vectors
// of the kernel's definition. The secret is no key: it is random, it is never written anywhere but the drive, and this program keeps it
// in memory only while it writes it and reads it back, and then writes zeros over it. The variable is not authenticated: Windows
// writes it as it writes MokNew (WindowsFirmware), with nothing in it but hashes, identifiers and sector numbers.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Hades.Installer
{
    // The list of the drives (HadesDrives) and the map of the places of the file of the drive's secrets, as the kernel has them.
    static class DriveRules
    {
        public static readonly Guid Guid = new Guid("950551e4-7795-4444-a31d-91365264cad8");
        public const string Name = "HadesDrives";
        public const uint Attributes = 7; // non-volatile, boot services, runtime; no authentication

        // the list: a head of 16 bytes ("HadesDrv", the version 1, the number of entries, 6 zeros), then up to 16 entries of 88 bytes
        public const int Head = 16, Entry = 88, Max = 16, Sectors = 8, UuidAt = 32, StartAt = 72, CountAt = 80, SerialAt = 84;
        // the file: a map of 4096 bytes ("HadesMap", the version 1, 7 zeros, then 16 numbers of 4 bytes, one for each place), then the
        // 16 places of 4096 bytes; in no more than 3 runs of sectors (the seal keeps all of it)
        public const int Places = 16, MapSize = 4096, NumbersAt = 16, FileSize = (Places + 1) * MapSize, MaxRuns = 3;
        public const string FilePath = ".hades-secureboot/drive";

        static readonly byte[] ListMagic = Encoding.ASCII.GetBytes("HadesDrv"), MapMagic = Encoding.ASCII.GetBytes("HadesMap");
        static readonly byte[] HashHead = Encoding.ASCII.GetBytes("hades-drive 1");

        static ulong Le(byte[] b, int at, int n)
        {
            ulong v = 0;
            while (n-- > 0) v = v << 8 | b[at + n];
            return v;
        }

        static void PutLe(byte[] b, int at, ulong v, int n)
        {
            for (int i = 0; i < n; ++i) b[at + i] = (byte)(v >> (8 * i));
        }

        // ---- the list

        // hades_seal_drives_count: the number of entries of the list, or -1 when it is not one
        public static int Count(byte[] data)
        {
            if (data == null || data.Length < Head) return -1;
            for (int i = 0; i < 8; ++i) if (data[i] != ListMagic[i]) return -1;
            if (data[8] != 1) return -1;
            int n = data[9];
            if (n > Max) return -1;
            if (data.Length != Head + n * Entry) return -1;
            return n;
        }

        public static int EntryAt(int i) { return Head + i * Entry; }

        // the number of the entry i: a later entry has a higher one
        public static uint Serial(byte[] list, int i) { return (uint)Le(list, EntryAt(i) + SerialAt, 4); }

        // where the secret of the entry i is, in sectors of 512 bytes from the start of its partition, and how many
        public static long Start(byte[] list, int i) { return (long)Le(list, EntryAt(i) + StartAt, 8); }
        public static long SectorCount(byte[] list, int i) { return (long)Le(list, EntryAt(i) + CountAt, 4); }

        // hades_seal_uuid_is: the PARTUUID of the entry i, with its letters in either case and a zero after it, is uuid (lower case)
        public static bool UuidIs(byte[] list, int i, string uuid)
        {
            if (string.IsNullOrEmpty(uuid) || uuid.Length >= StartAt - UuidAt) return false;
            int at = EntryAt(i) + UuidAt;
            for (int k = 0; k < uuid.Length; ++k)
            {
                char c = (char)list[at + k];
                if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
                if (c != uuid[k]) return false;
            }
            return list[at + uuid.Length] == 0;
        }

        // hades_seal_drives_find: the entry of that PARTUUID among the n of the list, or -1
        public static int Find(byte[] list, int n, string uuid)
        {
            for (int i = 0; i < n; ++i) if (UuidIs(list, i, uuid)) return i;
            return -1;
        }

        // hades_seal_drives_index: the entry that a new secret of that storage takes: its own, else a new one, else the one written first
        public static int Index(byte[] list, int n, string uuid)
        {
            int i = Find(list, n, uuid);
            if (i >= 0) return i;
            if (n < Max) return n;
            int oldest = 0;
            for (i = 1; i < n; ++i) if (Serial(list, i) < Serial(list, oldest)) oldest = i;
            return oldest;
        }

        // The SHA-256 of "hades-drive 1" (13 bytes, no NUL) and the 4096 bytes of a secret: what an entry keeps of it
        public static byte[] Hash(byte[] secret)
        {
            if (secret == null || secret.Length != Sectors * 512) throw new ArgumentException("a secret is 4096 bytes");
            using (SHA256 h = SHA256.Create())
            {
                h.TransformBlock(HashHead, 0, HashHead.Length, null, 0);
                h.TransformFinalBlock(secret, 0, secret.Length);
                return h.Hash;
            }
        }

        // The list with the entry of a new secret of the storage uuid (lower case), which is at start (sectors from the start of the
        // partition): list may be null or not a list (then it is made anew, as the kernel does). at: which entry it took.
        public static byte[] WithEntry(byte[] list, string uuid, byte[] hash, long start, out int at)
        {
            if (string.IsNullOrEmpty(uuid) || uuid.Length >= StartAt - UuidAt || hash == null || hash.Length != 32)
                throw new ArgumentException("an entry needs a PARTUUID and a SHA-256");
            int n = Count(list);
            if (n < 0) n = 0;
            at = Index(list, n, uuid);
            uint serial = 0;
            for (int i = 0; i < n; ++i) serial = Math.Max(serial, Serial(list, i));
            int count = at == n ? n + 1 : n;
            var o = new byte[Head + count * Entry];
            if (n > 0) Buffer.BlockCopy(list, Head, o, Head, n * Entry);
            Buffer.BlockCopy(ListMagic, 0, o, 0, 8);
            o[8] = 1;
            o[9] = (byte)count;
            int e = EntryAt(at);
            Array.Clear(o, e, Entry);
            Buffer.BlockCopy(hash, 0, o, e, 32);
            Encoding.ASCII.GetBytes(uuid, 0, uuid.Length, o, e + UuidAt);
            PutLe(o, e + StartAt, (ulong)start, 8);
            PutLe(o, e + CountAt, Sectors, 4);
            PutLe(o, e + SerialAt, unchecked(serial + 1), 4);
            return o;
        }

        // The list without its entry i, the others as they were, in their order; null when none is left
        public static byte[] WithoutEntry(byte[] list, int i)
        {
            int n = Count(list);
            if (n < 0 || i < 0 || i >= n) throw new ArgumentException("no such entry");
            if (n == 1) return null;
            var o = new byte[Head + (n - 1) * Entry];
            Buffer.BlockCopy(list, 0, o, 0, Head);
            o[9] = (byte)(n - 1);
            Buffer.BlockCopy(list, Head, o, Head, i * Entry);
            Buffer.BlockCopy(list, EntryAt(i + 1), o, EntryAt(i), (n - 1 - i) * Entry);
            return o;
        }

        // ---- the map of the places

        public static uint Number(byte[] map, int k) { return (uint)Le(map, NumbersAt + 4 * k, 4); }

        // hades_seal_map_ok: its head, and a number left in each place
        public static bool MapOk(byte[] map)
        {
            if (map == null || map.Length != MapSize) return false;
            for (int i = 0; i < 8; ++i) if (map[i] != MapMagic[i]) return false;
            if (map[8] != 1) return false;
            for (int k = 0; k < Places; ++k) if (Number(map, k) == 0xffffffff) return false;
            return true;
        }

        // hades_seal_map_fresh: a map with every place free
        public static byte[] MapFresh()
        {
            var map = new byte[MapSize];
            Buffer.BlockCopy(MapMagic, 0, map, 0, 8);
            map[8] = 1;
            return map;
        }

        // hades_seal_map_oldest: the place taken first, a free one before any (the first of those)
        public static int MapOldest(byte[] map)
        {
            int oldest = 0;
            for (int k = 1; k < Places; ++k) if (Number(map, k) < Number(map, oldest)) oldest = k;
            return oldest;
        }

        // hades_seal_map_pick: the place of this PC (mine: where its entry says that its secret is; -1: none of this file), else the oldest
        public static int MapPick(byte[] map, int mine)
        {
            if (mine < 0 || mine >= Places) return MapOldest(map);
            return mine;
        }

        // hades_seal_map_take: the place k taken, with a number higher than those of the others
        public static void MapTake(byte[] map, int k)
        {
            uint top = 0;
            for (int i = 0; i < Places; ++i) top = Math.Max(top, Number(map, i));
            PutLe(map, NumbersAt + 4 * k, unchecked(top + 1), 4);
        }

        // hades_seal_drive_read_ok: the sectors of an entry may be read on a partition (partSectors long): only where the entry names
        // that partition, only 8 sectors, past its first 8 and inside it
        public static bool ReadOk(bool sameUuid, long start, long count, long partSectors)
        {
            if (!sameUuid) return false;
            if (count != Sectors) return false;
            if (start < Sectors) return false;
            if (start > partSectors || partSectors - start < count) return false;
            return true;
        }
    }

    // The file of the drive's secrets in an ext4, as the kernel takes it (drive_file, drive_at): HADES_MAP_FILE bytes, every block on
    // the disk (no hole), in no more than 3 runs, with blocks of a size that divides 4096; the map and each place where their 4096
    // bytes are 8 sectors in a row of the partition, past its first 8.
    sealed class DriveFile
    {
        public Ext4File File;
        public string Why;
        public bool Clean;
        public long MapAt = -1;                                  // the map, in bytes from the start of the partition
        public readonly long[] PlaceAt = new long[DriveRules.Places]; // each place; -1: not 8 sectors in a row
        public bool Valid { get { return File != null && Why == null; } }

        public DriveFile()
        {
            for (int k = 0; k < DriveRules.Places; ++k) PlaceAt[k] = -1;
        }

        public static DriveFile Read(Func<long, int, byte[]> read, long size)
        {
            var d = new DriveFile();
            try
            {
                string why;
                Ext4 fs = Ext4.Open(read, size, out why);
                if (fs == null) { d.Why = "not an ext4 that can be read (" + why + ")"; return d; }
                d.Clean = fs.Clean;
                if (fs.BlockBytes > 4096 || 4096 % fs.BlockBytes != 0) { d.Why = "blocks of " + fs.BlockBytes + " bytes"; return d; }
                Ext4File f = fs.Find(DriveRules.FilePath, DriveRules.FileSize, out why);
                if (f == null) { d.Why = "no file of the drive's secrets (" + why + ")"; return d; }
                d.Take(f, size);
            }
            catch (Exception e) { d.Why = "the file of the drive's secrets could not be read (" + e.Message + ")"; }
            return d;
        }

        // the file that was found, on a partition "size" long: its runs, where its map and each place are
        internal void Take(Ext4File f, long size)
        {
            if (f.Runs.Count > DriveRules.MaxRuns) { Why = "the file of the drive's secrets is in " + f.Runs.Count + " runs, more than " + DriveRules.MaxRuns; return; }
            MapAt = At(f, 0, size);
            if (MapAt < 0) { Why = "the map of the file of the drive's secrets is not in 8 sectors in a row"; return; }
            for (int k = 0; k < DriveRules.Places; ++k) PlaceAt[k] = At(f, (k + 1) * (long)DriveRules.MapSize, size);
            File = f;
        }

        // the 4096 bytes at that place of the file: where they start in the partition, when they are in one run and may be read as an
        // entry names them (ReadOk); -1 otherwise
        static long At(Ext4File f, long offset, long size)
        {
            long pos = 0;
            foreach (long[] r in f.Runs)
            {
                if (offset >= pos && offset + DriveRules.MapSize <= pos + r[1])
                {
                    long at = r[0] + (offset - pos);
                    return at % 512 == 0 && DriveRules.ReadOk(true, at / 512, DriveRules.Sectors, size / 512) ? at : -1;
                }
                pos += r[1];
            }
            return -1;
        }
    }

    static class DriveSecret
    {
        public sealed class Result
        {
            public bool Written;            // the secret is on the drive, read back, and its entry is in HadesDrives, read back
            public bool MapWritten;         // and the map says that its place is taken (else another PC may take it: as the kernel, said)
            public bool ListHadEntries;     // HadesDrives had entries before
            public bool ProvenBefore;       // the drive proved itself already before (its entry and its secret were there)
            public string Uuid;
            public int Place = -1, Entry = -1, Entries;
            public string Note = "";        // what happened, for the log (English)
            public List<string> Steps = new List<string>();
            // the first start of Hades with Secure Boot will ask whether the drive is the user's: nothing was written, this PC lists
            // other drives, and none of its entries proves this one
            public bool WillAsk { get { return !Written && ListHadEntries && !ProvenBefore; } }
        }

#if HADES_TESTS
        // for the tests: the buffers of the last secret, which have to be zeros once Make is done
        internal static readonly List<byte[]> Spent = new List<byte[]>();
#endif

        static void Wipe(byte[] b)
        {
            if (b == null) return;
            Array.Clear(b, 0, b.Length);
#if HADES_TESTS
            Spent.Add(b);
#endif
        }

        // Exactly what is asked of a partition, read in whole pieces of 4096 bytes (a disk takes nothing smaller), keeping nothing
        public static Func<long, int, byte[]> Exact(Stream partition, long size)
        {
            return delegate(long offset, int count)
            {
                if (offset < 0 || count < 0 || offset + count > size) throw new InvalidDataException("a read past the end of the partition");
                long first = offset / 4096 * 4096, last = Math.Min(size, (offset + count + 4095) / 4096 * 4096);
                var piece = new byte[last - first];
                partition.Seek(first, SeekOrigin.Begin);
                int got = 0;
                while (got < piece.Length)
                {
                    int n = partition.Read(piece, got, piece.Length - got);
                    if (n <= 0) throw new EndOfStreamException("the partition gave less than it is long");
                    got += n;
                }
                var result = new byte[count];
                Buffer.BlockCopy(piece, (int)(offset - first), result, 0, count);
                Array.Clear(piece, 0, piece.Length);
                return result;
            };
        }

        // 4096 bytes written at "at" of the partition, in whole pieces of 4096 bytes (read, changed, written); the bytes that were there
        static byte[] Put(Stream partition, long size, long at, byte[] bytes)
        {
            long first = at / 4096 * 4096, last = (at + bytes.Length + 4095) / 4096 * 4096;
            if (last > size) throw new InvalidOperationException("a write past the end of the partition");
            byte[] piece = Exact(partition, size)(first, (int)(last - first));
            var old = new byte[bytes.Length];
            Buffer.BlockCopy(piece, (int)(at - first), old, 0, bytes.Length);
            Buffer.BlockCopy(bytes, 0, piece, (int)(at - first), bytes.Length);
            partition.Seek(first, SeekOrigin.Begin);
            partition.Write(piece, 0, piece.Length);
            partition.Flush();
            Wipe(piece);
            return old;
        }

        static bool Same(byte[] a, byte[] b)
        {
            if (a == null || b == null || a.Length != b.Length) return false;
            int diff = 0;
            for (int i = 0; i < a.Length; ++i) diff |= a[i] ^ b[i];
            return diff == 0;
        }

        // Whether the list proves the drive now: an entry of its PARTUUID whose 8 sectors (read as the kernel reads them) hash to it.
        public static bool Proves(byte[] list, string uuid, Func<long, int, byte[]> read, long size)
        {
            int n = DriveRules.Count(list);
            for (int i = 0; i < n; ++i)
            {
                long start = DriveRules.Start(list, i), count = DriveRules.SectorCount(list, i);
                if (!DriveRules.ReadOk(DriveRules.UuidIs(list, i, uuid), start, count, size / 512)) continue;
                byte[] secret = null;
                try
                {
                    secret = read(start * 512, DriveRules.Sectors * 512);
                    byte[] hash = DriveRules.Hash(secret);
                    bool same = true;
                    for (int k = 0; k < 32; ++k) same &= hash[k] == list[DriveRules.EntryAt(i) + k];
                    if (same) return true;
                }
                catch (Exception) { }
                finally { Wipe(secret); }
            }
            return false;
        }

        // A PARTUUID as the kernel writes it (lower case, as Guid "D"); null when it is none
        public static string Uuid(Guid g) { return g == Guid.Empty ? null : g.ToString("D"); }

        // The secret of the drive, on its storage partition: read and written through "partition" (a stream of the partition from its
        // start, "size" long), whose PARTUUID is uuid; readBack: a reader of the partition from the disk itself, through a handle of its
        // own (null: through the same stream). In the order of the kernel: the secret, written and read back; its entry in the list; the
        // place taken in the map. Where the entry cannot be written, the place gets back what it had and the map is not changed. Never
        // throws: where nothing could be done, nothing was written, and Note says why.
        public static Result Make(IFirmware fw, Stream partition, long size, string uuid, Func<long, int, byte[]> readBack)
        {
            var r = new Result();
            r.Uuid = uuid;
            byte[] secret = null, back = null, old = null;
            try
            {
                if (uuid == null || uuid.Length != 36 || uuid != uuid.ToLowerInvariant()) { r.Note = "no PARTUUID of the storage (" + (uuid ?? "none") + ")"; return r; }
                Func<long, int, byte[]> read = Exact(partition, size);
                if (readBack == null) readBack = read;
                byte[] list = fw.Get(DriveRules.Name, DriveRules.Guid);
                int n = DriveRules.Count(list);
                if (list != null && n < 0) r.Steps.Add("HadesDrives is not a list of drives (" + list.Length + " bytes): it is written again");
                n = Math.Max(n, 0);
                r.ListHadEntries = n > 0;
                r.ProvenBefore = n > 0 && Proves(list, uuid, readBack, size);
                DriveFile file = DriveFile.Read(read, size);
                if (!file.Valid) { r.Note = file.Why; return r; }
                if (!file.Clean) { r.Note = "the file system of the storage was not shut down cleanly: it is not written"; return r; }
                byte[] map = read(file.MapAt, DriveRules.MapSize);
                if (!DriveRules.MapOk(map))
                {
                    r.Steps.Add("the map is not one: made anew");
                    map = DriveRules.MapFresh();
                }
                // this PC's place: the one where its entry says that its secret is, if it is a place of this file; else the oldest
                int had = DriveRules.Find(list, n, uuid), mine = -1;
                for (int k = 0; had >= 0 && k < DriveRules.Places; ++k)
                    if (file.PlaceAt[k] >= 0 && file.PlaceAt[k] / 512 == DriveRules.Start(list, had)) { mine = k; break; }
                int place = DriveRules.MapPick(map, mine);
                long at = file.PlaceAt[place];
                if (at < 0) { r.Note = "place " + (place + 1) + " of the file of the drive's secrets is not in 8 sectors in a row"; return r; }
                r.Place = place;
                // the secret, written and read back from the disk
                secret = new byte[DriveRules.Sectors * 512];
                using (RandomNumberGenerator rng = RandomNumberGenerator.Create()) rng.GetBytes(secret);
                old = Put(partition, size, at, secret);
                back = readBack(at, secret.Length);
                if (!Same(secret, back))
                {
                    Wipe(Put(partition, size, at, old)); // (what Put gives back is what was there: the secret)
                    r.Note = "the secret does not read back as it was written: the place has its old bytes again, and nothing else was written";
                    return r;
                }
                r.Steps.Add("the secret in place " + (place + 1) + " (sector " + at / 512 + "), read back");
                byte[] hash = DriveRules.Hash(back);
                Wipe(secret);
                Wipe(back);
                secret = back = null;
                // its entry in the list, read back
                int entry;
                byte[] wanted = DriveRules.WithEntry(n > 0 ? list : null, uuid, hash, at / 512, out entry);
                string failed = null;
                try
                {
                    fw.Set(DriveRules.Name, DriveRules.Guid, wanted, DriveRules.Attributes);
                    if (!Same(fw.Get(DriveRules.Name, DriveRules.Guid), wanted)) failed = "it is not what was written when it is read back";
                }
                catch (Exception e) { failed = e.Message; }
                if (failed != null)
                {
                    // as it was: the list (where it changed), and the place (so that an entry of before still proves the drive)
                    string undo = "";
                    try
                    {
                        byte[] now = fw.Get(DriveRules.Name, DriveRules.Guid);
                        if (!(now == null && list == null) && !Same(now, list))
                        {
                            if (list != null) fw.Set(DriveRules.Name, DriveRules.Guid, list, DriveRules.Attributes);
                            else fw.Delete(DriveRules.Name, DriveRules.Guid);
                            undo = "; the list of before is back";
                        }
                    }
                    catch (Exception e) { undo = "; the list of before could not be put back (" + e.Message + ")"; }
                    try
                    {
                        Wipe(Put(partition, size, at, old));
                        undo += "; the place has its old bytes again";
                    }
                    catch (Exception e) { undo += "; the place could not get its old bytes back (" + e.Message + ")"; }
                    r.Note = "HadesDrives could not be written (" + failed + ")" + undo + "; the map is as it was";
                    return r;
                }
                r.Written = true;
                r.Entry = entry;
                r.Entries = DriveRules.Count(wanted);
                r.Steps.Add("its entry " + (entry + 1) + " of " + r.Entries + " in HadesDrives, read back");
                // the place taken in the map, last
                DriveRules.MapTake(map, place);
                try
                {
                    Put(partition, size, file.MapAt, map);
                    r.MapWritten = Same(readBack(file.MapAt, DriveRules.MapSize), map);
                }
                catch (Exception e) { r.Steps.Add("the map: " + e.Message); }
                r.Steps.Add(r.MapWritten ? "the map: place " + (place + 1) + " taken, read back" : "the map could not be written: another PC may take the place of this one");
                r.Note = "the secret of the drive is in place " + (place + 1) + ", its entry in HadesDrives";
                return r;
            }
            catch (Exception e)
            {
                r.Note = "the secret of the drive could not be made (" + e.Message + ")";
                return r;
            }
            finally
            {
                Wipe(secret);
                Wipe(back);
                Wipe(old);
            }
        }

        // What "Remove LibreELEC Hades" does in the firmware: the entry of the storage that goes is taken out of HadesDrives, the others
        // stay as they are (other drives of this PC go on proving themselves); with none left, or with a variable that is not a list, the
        // variable goes. Nothing else of the firmware is touched. Never throws: what happened, for the log.
        public static string Forget(IFirmware fw, string uuid)
        {
            try
            {
                byte[] list = fw.Get(DriveRules.Name, DriveRules.Guid);
                if (list == null) return "HadesDrives: none";
                int n = DriveRules.Count(list);
                if (n < 0)
                {
                    fw.Delete(DriveRules.Name, DriveRules.Guid);
                    return "HadesDrives was not a list of drives: deleted";
                }
                int i = uuid == null ? -1 : DriveRules.Find(list, n, uuid);
                if (i < 0)
                {
                    if (n > 0) return "HadesDrives: no entry of " + (uuid ?? "this storage") + " among " + n;
                    fw.Delete(DriveRules.Name, DriveRules.Guid);
                    return "HadesDrives had no entries: deleted";
                }
                byte[] rest = DriveRules.WithoutEntry(list, i);
                if (rest == null)
                {
                    fw.Delete(DriveRules.Name, DriveRules.Guid);
                    return "HadesDrives: the entry of " + uuid + " was the only one: the variable is deleted";
                }
                fw.Set(DriveRules.Name, DriveRules.Guid, rest, DriveRules.Attributes);
                return "HadesDrives: the entry of " + uuid + " taken out, " + (n - 1) + " left" +
                       (Same(fw.Get(DriveRules.Name, DriveRules.Guid), rest) ? "" : " (NOT the same when read back)");
            }
            catch (Exception e) { return "HadesDrives: not changed (" + e.Message + ")"; }
        }
    }
}
