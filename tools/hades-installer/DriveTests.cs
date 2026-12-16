// LibreELEC Hades installer for Windows: the tests of the secret of the drive (DriveSecret.cs), of the mark of a key of 2.0 in its
// certificate (SbCert.Mark2), and of the shortcut that is found by its name in any language (FirmwareBoot.ShortcutIn). Part of
// --selftest. Written in English: it is for whoever works on the program.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography.X509Certificates;
using System.Text;

namespace Hades.Installer
{
    // A disk in memory for the tests of the secret of the drive: each write goes into a log (the one of a FakeFirmware, so that what is
    // written to the disk and to the firmware is one list, in its order), and once something was written it can give one byte back wrong.
    sealed class DriveStream : Stream
    {
        readonly MemoryStream inner;
        readonly List<string> log;
        public long FlipAt = -1;
        bool armed;
        public readonly List<long[]> Writes = new List<long[]>(); // {where, how many}
        public DriveStream(byte[] bytes, List<string> log)
        {
            inner = new MemoryStream((byte[])bytes.Clone());
            this.log = log;
        }
        public byte[] Bytes { get { return inner.ToArray(); } }
        public void Poke(long at, byte[] bytes)
        {
            inner.Position = at;
            inner.Write(bytes, 0, bytes.Length);
        }
        public void Disarm() { armed = false; }
        public override bool CanRead { get { return true; } }
        public override bool CanSeek { get { return true; } }
        public override bool CanWrite { get { return true; } }
        public override long Length { get { return inner.Length; } }
        public override long Position { get { return inner.Position; } set { inner.Position = value; } }
        public override void Flush() { inner.Flush(); }
        public override long Seek(long offset, SeekOrigin origin) { return inner.Seek(offset, origin); }
        public override void SetLength(long value) { throw new NotSupportedException(); }
        public override int Read(byte[] buffer, int offset, int count)
        {
            long at = inner.Position;
            int read = inner.Read(buffer, offset, count);
            if (armed && FlipAt >= at && FlipAt < at + read) buffer[offset + (int)(FlipAt - at)] ^= 0x40;
            return read;
        }
        public override void Write(byte[] buffer, int offset, int count)
        {
            Writes.Add(new[] { inner.Position, (long)count });
            if (log != null) log.Add("write " + inner.Position + " " + count);
            armed = true;
            inner.Write(buffer, offset, count);
        }
    }

    // A firmware that gives a variable back with a bit changed once it was written (before, as it was): a write that does not hold.
    sealed class LateWrongFirmware : IFirmware
    {
        public readonly FakeFirmware Inner;
        readonly string name;
        bool written;
        public LateWrongFirmware(FakeFirmware inner, string name) { Inner = inner; this.name = name; }
        public byte[] Get(string n, Guid guid)
        {
            byte[] v = Inner.Get(n, guid);
            if (written && n == name && v != null) v[v.Length - 1] ^= 1;
            return v;
        }
        public void Set(string n, Guid guid, byte[] data, uint attributes)
        {
            Inner.Set(n, guid, data, attributes);
            if (n == name) written = true;
        }
        public void Delete(string n, Guid guid) { Inner.Delete(n, guid); }
    }

    static partial class SelfTest
    {
        // PARTUUIDs of made-up drives
        const string DriveA = "5e1f0a3c-7d42-4b8e-9a61-2c3d4e5f6a7b", DriveB = "0b9d2c1e-3f4a-4b5c-8d6e-7f8091a2b3c4",
                     DriveC = "c4b3a291-8f7e-4d6c-9b5a-4e3d2c1b0a9f", DriveD = "11111111-2222-4333-8444-555555555555";
        static string DriveN(int i) { return "a0a0a0a0-0000-4000-8000-" + i.ToString("x12"); }

        static void Put32(byte[] b, int at, uint v)
        {
            for (int i = 0; i < 4; ++i) b[at + i] = (byte)(v >> (8 * i));
        }

        static byte[] MapOf(params uint[] numbers)
        {
            byte[] map = DriveRules.MapFresh();
            for (int k = 0; k < numbers.Length; ++k) Put32(map, DriveRules.NumbersAt + 4 * k, numbers[k]);
            return map;
        }

        static byte[] Fill(int n, byte value)
        {
            var b = new byte[n];
            for (int i = 0; i < n; ++i) b[i] = value;
            return b;
        }

        static byte[] Part(byte[] b, long at, int n)
        {
            var r = new byte[n];
            Buffer.BlockCopy(b, (int)at, r, 0, n);
            return r;
        }

        static FakeFirmware CopyOf(FakeFirmware fw)
        {
            var c = new FakeFirmware();
            foreach (KeyValuePair<string, byte[]> v in fw.Vars) c.Vars[v.Key] = (byte[])v.Value.Clone();
            return c;
        }

        static byte[] DrivesOf(IFirmware fw) { return fw.Get(DriveRules.Name, DriveRules.Guid); }

        static void DriveParts(string directory)
        {
            Say("---- the secret of the drive (HadesDrives)");
            DriveRuleParts();
            DriveFileParts();
            foreach (bool big in new[] { true, false }) DriveMakeParts(big);
            DriveRefusals();
            DriveForgetParts();
            DriveFirmwareParts();
            Mark2Parts(directory);
            ShortcutParts(directory);
        }

        // ---- the rules of the kernel (include/linux/hades_seal_rules.h)

        static void DriveRuleParts()
        {
            var counting = new byte[4096];
            for (int i = 0; i < counting.Length; ++i) counting[i] = (byte)i;
            Check("the hash of a secret is SHA-256(\"hades-drive 1\" || the secret): the two vectors of the definition (a secret of zeros, and the bytes " +
                  "0..255 sixteen times)",
                  HexOf(DriveRules.Hash(new byte[4096])) == "17f5c7a106e817b62aace9e1355d2a7d37383c8af43d5b8e0117c7273b31900b" &&
                  HexOf(DriveRules.Hash(counting)) == "03717144c46fd3c1a4c9f6062fa032ab991b650239cd8d82a83ac9d43c592009");
            Check("... a secret that is not 4096 bytes is refused",
                  Throws(delegate { DriveRules.Hash(new byte[4095]); }) && Throws(delegate { DriveRules.Hash(null); }));

            // an entry, byte for byte as Python's struct writes it: the head "HadesDrv", 1, the number of entries, 6 zeros; the SHA-256, the
            // PARTUUID and zeros up to 40 bytes, the start (8 bytes), the count 8 (4 bytes) and the serial (4 bytes), all little-endian
            var hash = new byte[32];
            for (int i = 0; i < 32; ++i) hash[i] = (byte)i;
            int at;
            byte[] one = DriveRules.WithEntry(null, DriveA, hash, 9304, out at);
            Check("an entry of HadesDrives, byte for byte (104 bytes: the head and one entry of 88)",
                  at == 0 && DriveRules.Count(one) == 1 && HexOf(one) ==
                  "48616465734472760101000000000000000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f" +
                  "35653166306133632d376434322d346238652d396136312d3263336434653566366137620000000058240000000000000800000001000000");
            Func<Action<byte[]>, int> countOf = delegate(Action<byte[]> mutate)
            {
                var m = (byte[])one.Clone();
                mutate(m);
                return DriveRules.Count(m);
            };
            byte[] empty = Part(one, 0, 16);
            empty[9] = 0;
            Check("a variable that is not a list counts -1 (another head, another version, one entry more or less than its size, 17 entries, a byte " +
                  "too many); a list with no entries counts 0",
                  countOf(m => m[0] = (byte)'h') == -1 && countOf(m => m[8] = 2) == -1 && countOf(m => m[9] = 2) == -1 && countOf(m => m[9] = 0) == -1 &&
                  countOf(m => m[9] = 17) == -1 && DriveRules.Count(Der.Cat(one, new byte[1])) == -1 && DriveRules.Count(null) == -1 &&
                  DriveRules.Count(new byte[15]) == -1 && DriveRules.Count(empty) == 0);
            byte[] upper = DriveRules.WithEntry(null, DriveA.ToUpperInvariant(), hash, 9304, out at);
            Check("the PARTUUID of an entry is found with its letters in either case, and only whole (with a zero after it)",
                  DriveRules.Find(upper, 1, DriveA) == 0 && DriveRules.Find(one, 1, DriveA) == 0 && DriveRules.Find(one, 1, DriveA.Substring(0, 35)) == -1 &&
                  DriveRules.Find(one, 1, DriveB) == -1);
            byte[] other = Fill(32, 0xAA);
            byte[] two = DriveRules.WithEntry(one, DriveB, other, 1234, out at);
            Check("a list with room: a new drive is a new entry at its end, with the serial one above; the first entry stays byte for byte",
                  at == 1 && DriveRules.Count(two) == 2 && Part(two, 16, 88).SequenceEqual(Part(one, 16, 88)) && DriveRules.Serial(two, 1) == 2 &&
                  DriveRules.Start(two, 1) == 1234 && DriveRules.Find(two, 2, DriveB) == 1);
            Check("a variable that is not a list is made anew, as the kernel does: the list that comes of it is that one entry",
                  HexOf(DriveRules.WithEntry(new byte[] { 1, 2, 3 }, DriveA, hash, 9304, out at)) == HexOf(one) && at == 0);

            // a full list: 16 drives with their serials out of order
            uint[] serials = { 7, 3, 12, 9, 15, 4, 11, 6, 14, 5, 13, 8, 16, 10, 2, 17 };
            byte[] full = null;
            for (int i = 0; i < 16; ++i) full = DriveRules.WithEntry(full, DriveN(i), hash, 4096 + 8 * i, out at);
            for (int i = 0; i < 16; ++i) Put32(full, DriveRules.EntryAt(i) + DriveRules.SerialAt, serials[i]);
            byte[] replaced = DriveRules.WithEntry(full, DriveD, other, 777, out at);
            bool othersSame = true;
            for (int i = 0; i < 16; ++i)
                if (i != 14) othersSame &= Part(replaced, DriveRules.EntryAt(i), 88).SequenceEqual(Part(full, DriveRules.EntryAt(i), 88));
            Check("a full list (16 drives): a new drive takes the entry that was written first (serial 2: entry 15, not the first one), with the serial " +
                  "18, one above all; the 15 others stay byte for byte",
                  at == 14 && DriveRules.Count(replaced) == 16 && replaced.Length == full.Length && DriveRules.Serial(replaced, 14) == 18 &&
                  DriveRules.Find(replaced, 16, DriveD) == 14 && DriveRules.Start(replaced, 14) == 777 && othersSame);
            byte[] own = DriveRules.WithEntry(full, DriveN(5), other, 999, out at);
            Check("... a drive that is listed takes its own entry again, also in a full list (entry 6 of 16), with the serial 18",
                  at == 5 && DriveRules.Count(own) == 16 && DriveRules.Serial(own, 5) == 18 && DriveRules.Start(own, 5) == 999 &&
                  Part(own, DriveRules.EntryAt(14), 88).SequenceEqual(Part(full, DriveRules.EntryAt(14), 88)));

            // the map
            byte[] fresh = DriveRules.MapFresh();
            bool zeros = true;
            for (int i = 9; i < fresh.Length; ++i) zeros &= fresh[i] == 0;
            Check("a fresh map: \"HadesMap\", the version 1, then zeros (every place free), 4096 bytes; and it is a map",
                  fresh.Length == 4096 && Encoding.ASCII.GetString(fresh, 0, 8) == "HadesMap" && fresh[8] == 1 && zeros && DriveRules.MapOk(fresh));
            Func<Action<byte[]>, bool> mapOk = delegate(Action<byte[]> mutate)
            {
                byte[] m = DriveRules.MapFresh();
                mutate(m);
                return DriveRules.MapOk(m);
            };
            Check("a map that is not one: another head, another version, a place with the number 0xffffffff (no number is left above it), another " +
                  "size; 0xfffffffe still is one",
                  !mapOk(m => m[0] = (byte)'h') && !mapOk(m => m[8] = 2) && !mapOk(m => Put32(m, DriveRules.NumbersAt + 4 * 9, 0xffffffff)) &&
                  !DriveRules.MapOk(new byte[4095]) && !DriveRules.MapOk(null) && mapOk(m => Put32(m, DriveRules.NumbersAt + 4 * 9, 0xfffffffe)));
            uint[] used = { 5, 9, 3, 7, 11, 2, 8, 6, 14, 10, 13, 4, 12, 15, 16, 17 };
            uint[] withFree = (uint[])used.Clone();
            withFree[9] = 0;
            withFree[12] = 0;
            byte[] allTaken = MapOf(used);
            Check("the place of a drive that has none of its own: a free one before any that is taken (the first free: place 10), else the one taken " +
                  "first (place 6, number 2); place 1 in a fresh map",
                  DriveRules.MapOldest(MapOf(withFree)) == 9 && DriveRules.MapOldest(allTaken) == 5 && DriveRules.MapOldest(fresh) == 0);
            Check("... a drive that has a place of its own takes it (place 4), whatever the map says; one with none (-1), or none of the 16, the oldest",
                  DriveRules.MapPick(allTaken, 3) == 3 && DriveRules.MapPick(MapOf(withFree), 3) == 3 && DriveRules.MapPick(allTaken, -1) == 5 &&
                  DriveRules.MapPick(allTaken, 16) == 5);
            byte[] taken = (byte[])allTaken.Clone();
            DriveRules.MapTake(taken, 9);
            int diff = 0;
            for (int i = 0; i < taken.Length; ++i) diff += taken[i] != allTaken[i] && (i < 16 + 36 || i >= 16 + 40) ? 1 : 0;
            Check("taking a place gives it the number one above all the others (18), and changes nothing else of the map",
                  DriveRules.Number(taken, 9) == 18 && diff == 0);
            Check("the 8 sectors of an entry are read only where it names that partition, only 8, past the first 8 sectors, and inside the partition",
                  DriveRules.ReadOk(true, 8, 8, 16) && DriveRules.ReadOk(true, 992, 8, 1000) && !DriveRules.ReadOk(false, 8, 8, 1000) &&
                  !DriveRules.ReadOk(true, 7, 8, 1000) && !DriveRules.ReadOk(true, 8, 7, 1000) && !DriveRules.ReadOk(true, 8, 16, 1000) &&
                  !DriveRules.ReadOk(true, 993, 8, 1000) && !DriveRules.ReadOk(true, long.MaxValue - 2, 8, 1000));
        }

        // ---- the file of the drive's secrets in an ext4

        static void DriveFileParts()
        {
            foreach (bool big in new[] { true, false })
            {
                byte[] fs = Gunzip(big ? DriveVectors.Ext4Drive4k : DriveVectors.Ext4Drive1k);
                long mapAt = big ? DriveVectors.Ext4Drive4kDriveAt : DriveVectors.Ext4Drive1kDriveAt;
                DriveFile d = DriveFile.Read(DiagFolder.Reader(fs), fs.Length);
                bool places = d.Valid;
                for (int k = 0; places && k < DriveRules.Places; ++k) places &= d.PlaceAt[k] == mapAt + DriveRules.MapSize * (k + 1L);
                byte[] content = Part(fs, mapAt, DriveRules.FileSize);
                bool asMade = Encoding.ASCII.GetString(content, 0, 9) == "HadesMap\u0001";
                for (int i = 9; i < 80; ++i) asMade &= content[i] == 0;
                for (int i = 80; i < content.Length; ++i) asMade &= content[i] == (byte)'\n';
                Check("the file of the drive's secrets as mkimage makes it, in an ext4 with blocks of " + (big ? "4096" : "1024") + " bytes: found, in a " +
                      "file system that is clean, its map where debugfs puts the file, its 16 places after it, and what mkimage writes in it",
                      d.Valid && d.Clean && d.MapAt == mapAt && places && asMade && DriveRules.MapOk(Part(fs, mapAt, 4096)));
            }
            // runs of the file, made up: what the kernel takes and what it does not
            Func<long[][], DriveFile> runs = delegate(long[][] r)
            {
                var f = new Ext4File();
                f.Size = DriveRules.FileSize;
                f.BlockBytes = 1024;
                foreach (long[] x in r) f.Runs.Add(x);
                var d = new DriveFile();
                d.Take(f, 1L << 20);
                return d;
            };
            DriveFile three = runs(new[] { new[] { 8192L, 5 * 4096L }, new[] { 65536L, 6 * 4096L }, new[] { 131072L, 6 * 4096L } });
            Check("a file in 3 runs is taken, with each place where its run puts it",
                  three.Valid && three.MapAt == 8192 && three.PlaceAt[3] == 8192 + 4 * 4096 && three.PlaceAt[4] == 65536 && three.PlaceAt[9] == 65536 + 5 * 4096 &&
                  three.PlaceAt[10] == 131072 && three.PlaceAt[15] == 131072 + 5 * 4096);
            DriveFile four = runs(new[] { new[] { 8192L, 5 * 4096L }, new[] { 65536L, 4 * 4096L }, new[] { 98304L, 2 * 4096L }, new[] { 131072L, 6 * 4096L } });
            Check("... a file in 4 runs is not (the seal keeps no more than 3)", !four.Valid && four.Why != null && four.Why.Contains("4 runs"));
            DriveFile split = runs(new[] { new[] { 8192L, 6144L }, new[] { 65536L, DriveRules.FileSize - 6144L } });
            Check("... a place that two runs share is not one that can be written (the 8 sectors of an entry are in a row): place 1 of that file; " +
                  "place 2 is, where its run puts it",
                  split.Valid && split.PlaceAt[0] == -1 && split.PlaceAt[1] == 65536 + 2048);
            Check("... a map in the first 8 sectors of the partition, or one that does not start at a sector, makes the file one that is not used",
                  !runs(new[] { new[] { 2048L, (long)DriveRules.FileSize } }).Valid && !runs(new[] { new[] { 8192L + 100, (long)DriveRules.FileSize } }).Valid);
        }

        // ---- the secret made, as an install or an update with Secure Boot makes it

        static void DriveMakeParts(bool big)
        {
            string blocks = "blocks of " + (big ? "4096" : "1024") + ": ";
            byte[] fs = Gunzip(big ? DriveVectors.Ext4Drive4k : DriveVectors.Ext4Drive1k);
            long size = fs.Length, mapAt = big ? DriveVectors.Ext4Drive4kDriveAt : DriveVectors.Ext4Drive1kDriveAt;
            Func<int, long> placeAt = k => mapAt + DriveRules.MapSize * (k + 1L);
            var pc1 = new FakeFirmware();
            var disk = new DriveStream(fs, pc1.Log);
            DriveSecret.Spent.Clear();
            DriveSecret.Result r = DriveSecret.Make(pc1, disk, size, DriveA, null);
            Say("      (" + r.Note + "; " + string.Join("; ", r.Steps.ToArray()) + ")");
            byte[] after = disk.Bytes, list = DrivesOf(pc1), map = Part(after, mapAt, 4096), secret = Part(after, placeAt(0), 4096);
            long outside = 0;
            for (long i = 0; i < after.Length; ++i)
                if (after[i] != fs[i] && !(i >= placeAt(0) && i < placeAt(0) + 4096) && !(i >= mapAt + 16 && i < mapAt + 20)) ++outside;
            bool restFree = true, tail = true;
            for (int k = 1; k < DriveRules.Places; ++k) restFree &= DriveRules.Number(map, k) == 0;
            for (int i = 80; i < 4096; ++i) tail &= map[i] == (byte)'\n';
            Check(blocks + "the secret of a drive that this PC does not list: written in place 1 of the file; its entry is the only one of HadesDrives " +
                  "(the SHA-256 of what the drive holds there, the PARTUUID, the sector of place 1, 8 sectors, serial 1); the map says that place 1 " +
                  "is taken (1) and keeps the rest of what mkimage wrote; nothing else of the file system changes (" + outside + " bytes)",
                  r.Written && r.MapWritten && r.Place == 0 && r.Entry == 0 && r.Entries == 1 && !r.ListHadEntries && !r.ProvenBefore && !r.WillAsk &&
                  DriveRules.Count(list) == 1 && HexOf(Part(list, 16, 32)) == HexOf(DriveRules.Hash(secret)) && DriveRules.UuidIs(list, 0, DriveA) &&
                  DriveRules.Start(list, 0) == placeAt(0) / 512 && DriveRules.SectorCount(list, 0) == 8 && DriveRules.Serial(list, 0) == 1 &&
                  DriveRules.MapOk(map) && DriveRules.Number(map, 0) == 1 && restFree && tail && outside == 0 &&
                  secret.Count(b => b == (byte)'\n') < 200 && DriveSecret.Proves(list, DriveA, DiagFolder.Reader(after), size));
            bool order = pc1.Log.Count == 3 && pc1.Log[0].StartsWith("write ") && pc1.Log[1] == "set HadesDrives 104" && pc1.Log[2].StartsWith("write ");
            bool aligned = disk.Writes.Count == 2;
            foreach (long[] w in disk.Writes) aligned &= w[0] % 4096 == 0 && w[1] % 4096 == 0;
            aligned = aligned && disk.Writes[0][0] <= placeAt(0) && disk.Writes[0][0] + disk.Writes[0][1] >= placeAt(0) + 4096 &&
                      disk.Writes[1][0] <= mapAt && disk.Writes[1][0] + disk.Writes[1][1] >= mapAt + 4096;
            Check("... in the order of the kernel: the secret, then HadesDrives, then the map; each written in whole pieces of 4096 bytes (" +
                  string.Join(", ", pc1.Log.ToArray()) + ")", order && aligned);
            bool spent = DriveSecret.Spent.Count >= 4;
            foreach (byte[] b in DriveSecret.Spent) spent &= b.All(x => x == 0);
            Check("... the secret leaves nothing in the memory of the program: each buffer that held it is zeros (" + DriveSecret.Spent.Count + ")", spent);

            // the same PC again (an update)
            byte[] before = disk.Bytes;
            DriveSecret.Result again = DriveSecret.Make(pc1, disk, size, DriveA, null);
            byte[] list2 = DrivesOf(pc1), map2 = Part(disk.Bytes, mapAt, 4096);
            Check(blocks + "made again for the same drive by the same PC (an update): its entry proved the drive before, and it takes its own place " +
                  "(1) and its own entry again, with the serial 2 and a new secret; the map says 2",
                  again.Written && again.ProvenBefore && again.ListHadEntries && !again.WillAsk && again.Place == 0 && again.Entry == 0 &&
                  DriveRules.Count(list2) == 1 && DriveRules.Serial(list2, 0) == 2 && DriveRules.Number(map2, 0) == 2 &&
                  !Part(disk.Bytes, placeAt(0), 4096).SequenceEqual(Part(before, placeAt(0), 4096)) &&
                  DriveSecret.Proves(list2, DriveA, DiagFolder.Reader(disk.Bytes), size));

            // another PC that starts the same drive, then the first one again
            var pc2 = new FakeFirmware();
            byte[] place1 = Part(disk.Bytes, placeAt(0), 4096);
            DriveSecret.Result second = DriveSecret.Make(pc2, disk, size, DriveA, null);
            byte[] map3 = Part(disk.Bytes, mapAt, 4096);
            Check(blocks + "another PC that starts the same drive takes the next free place (2), not the one of the first PC, whose secret stays; " +
                  "the drive proves itself to both",
                  second.Written && second.Place == 1 && !second.ListHadEntries && Part(disk.Bytes, placeAt(0), 4096).SequenceEqual(place1) &&
                  DriveRules.Number(map3, 1) == 3 && DriveSecret.Proves(DrivesOf(pc1), DriveA, DiagFolder.Reader(disk.Bytes), size) &&
                  DriveSecret.Proves(DrivesOf(pc2), DriveA, DiagFolder.Reader(disk.Bytes), size));
            DriveSecret.Result back = DriveSecret.Make(pc1, disk, size, DriveA, null);
            Check("... and the first PC again takes its own place (1), not a free one", back.Written && back.Place == 0 && back.ProvenBefore &&
                  DriveRules.Number(Part(disk.Bytes, mapAt, 4096), 0) == 4);

            // an entry of the drive whose sectors are no place of the file: the oldest place, in that same entry
            var pc3 = new FakeFirmware();
            int at;
            pc3.Vars[DriveRules.Guid + "/" + DriveRules.Name] = DriveRules.WithEntry(null, DriveA, new byte[32], 8, out at);
            DriveSecret.Result stray = DriveSecret.Make(pc3, disk, size, DriveA, null);
            Check(blocks + "an entry of the drive whose sectors are no place of the file: it takes the oldest place (the first free: 3), in that same entry",
                  stray.Written && stray.Place == 2 && stray.Entry == 0 && stray.ListHadEntries && !stray.ProvenBefore && DriveRules.Count(DrivesOf(pc3)) == 1 &&
                  DriveRules.Start(DrivesOf(pc3), 0) == placeAt(2) / 512);

            // every place taken: the one taken first
            disk.Poke(mapAt, MapOf(5, 9, 3, 7, 11, 2, 8, 6, 14, 10, 13, 4, 12, 15, 16, 17));
            DriveSecret.Result oldest = DriveSecret.Make(new FakeFirmware(), disk, size, DriveA, null);
            Check(blocks + "every place taken (by 16 PCs): a new PC takes the one taken first (place 6), and the map gives it 18",
                  oldest.Written && oldest.Place == 5 && DriveRules.Number(Part(disk.Bytes, mapAt, 4096), 5) == 18);

            // a map that is not one: made anew
            byte[] bad = MapOf(5, 9, 3, 7, 11, 2, 8, 6, 14, 10, 13, 4, 12, 15, 16, 17);
            bad[8] = 2;
            disk.Poke(mapAt, bad);
            DriveSecret.Result anew = DriveSecret.Make(new FakeFirmware(), disk, size, DriveB, null);
            byte[] expect = DriveRules.MapFresh();
            DriveRules.MapTake(expect, 0);
            Check(blocks + "a map that is not one (version 2) is made anew, as the kernel does: every place free but the one taken now (place 1), the " +
                  "rest of its 4096 bytes zeros",
                  anew.Written && anew.Place == 0 && anew.Steps.Any(s => s.Contains("made anew")) && Part(disk.Bytes, mapAt, 4096).SequenceEqual(expect));

            // HadesDrives that is not a list: written again
            var junk = new FakeFirmware();
            junk.Vars[DriveRules.Guid + "/" + DriveRules.Name] = new byte[] { 1, 2, 3 };
            DriveSecret.Result fromJunk = DriveSecret.Make(junk, disk, size, DriveB, null);
            Check(blocks + "HadesDrives that is not a list is written again with the one entry, as the kernel does",
                  fromJunk.Written && !fromJunk.ListHadEntries && fromJunk.Steps.Any(s => s.Contains("not a list")) && DriveRules.Count(DrivesOf(junk)) == 1);

            // through SbJob, as an install calls it
            var job = new SbJob();
            job.Firmware = new FakeFirmware();
            job.ProveDrive(new MemoryStream((byte[])fs.Clone()), size, DriveA, null);
            Check(blocks + "an install with Secure Boot (SbJob.ProveDrive) makes it through the firmware that it is given, and the first start asks nothing",
                  job.Drive != null && job.Drive.Written && !job.Drive.WillAsk && DriveRules.Count(DrivesOf(job.Firmware)) == 1);
        }

        // ---- what is not written, and how it is left

        static void DriveRefusals()
        {
            byte[] fs = Gunzip(DriveVectors.Ext4Drive1k);
            long size = fs.Length, mapAt = DriveVectors.Ext4Drive1kDriveAt, place1 = mapAt + 4096;
            // a PC whose entry proves the drive
            var pc = new FakeFirmware();
            var disk = new DriveStream(fs, pc.Log);
            DriveSecret.Make(pc, disk, size, DriveA, null);
            byte[] listBefore = DrivesOf(pc), diskBefore = disk.Bytes;

            var refusing = CopyOf(pc);
            refusing.RefuseName = DriveRules.Name;
            var d1 = new DriveStream(diskBefore, refusing.Log);
            DriveSecret.Result refused = DriveSecret.Make(refusing, d1, size, DriveA, null);
            Check("HadesDrives refused by the firmware: nothing is written; the list is as it was, not a byte of the drive changes (the place has its " +
                  "secret of before back, the map is as it was), and the entry of before still proves the drive (" + refused.Note + ")",
                  !refused.Written && !refused.MapWritten && refused.Note.Contains("could not be written") && d1.Bytes.SequenceEqual(diskBefore) &&
                  DrivesOf(refusing).SequenceEqual(listBefore) && DriveSecret.Proves(listBefore, DriveA, DiagFolder.Reader(d1.Bytes), size));

            var corrupt = new LateWrongFirmware(CopyOf(pc), DriveRules.Name);
            var d2 = new DriveStream(diskBefore, corrupt.Inner.Log);
            DriveSecret.Result wrong = DriveSecret.Make(corrupt, d2, size, DriveA, null);
            var none = new LateWrongFirmware(new FakeFirmware(), DriveRules.Name);
            var d3 = new DriveStream(diskBefore, none.Inner.Log);
            DriveSecret.Result wrongNew = DriveSecret.Make(none, d3, size, DriveB, null);
            Check("HadesDrives that is not what was written when it is read back: the list of before is written back (or the variable deleted where " +
                  "there was none), and the drive is as it was",
                  !wrong.Written && DrivesOf(corrupt.Inner).SequenceEqual(listBefore) && d2.Bytes.SequenceEqual(diskBefore) &&
                  !wrongNew.Written && none.Inner.Vars.Count == 0 && none.Inner.Log.Contains("delete HadesDrives") && d3.Bytes.SequenceEqual(diskBefore));

            var flaky = CopyOf(pc);
            var d4 = new DriveStream(diskBefore, flaky.Log);
            d4.FlipAt = place1 + 100;
            DriveSecret.Result flipped = DriveSecret.Make(flaky, d4, size, DriveA, null);
            d4.Disarm();
            Check("a drive that gives a changed byte back: nothing is written to the firmware, and the place has its old bytes again (" + flipped.Note + ")",
                  !flipped.Written && !flaky.Log.Any(l => l.StartsWith("set")) && d4.Bytes.SequenceEqual(diskBefore) && flipped.Note.Contains("does not read back"));

            // not cleanly shut down, no file (a storage from before), no PARTUUID: nothing is written, and the reason is said
            var dirty = (byte[])diskBefore.Clone();
            dirty[1024 + 0x3A] = 0;
            var other = new FakeFirmware();
            other.Vars[DriveRules.Guid + "/" + DriveRules.Name] = listBefore;
            var d5 = new DriveStream(dirty, other.Log);
            DriveSecret.Result unclean = DriveSecret.Make(other, d5, size, DriveB, null);
            Check("a file system that was not shut down cleanly: nothing is written; and as this PC lists another drive, the first start may ask",
                  !unclean.Written && unclean.Note.Contains("not shut down cleanly") && other.Log.Count == 0 && d5.Bytes.SequenceEqual(dirty) &&
                  unclean.WillAsk && unclean.ListHadEntries && !unclean.ProvenBefore);
            byte[] old = Gunzip(SbVectors.Ext4Big);
            var fw6 = new FakeFirmware();
            var d6 = new DriveStream(old, fw6.Log);
            DriveSecret.Result noFile = DriveSecret.Make(fw6, d6, old.Length, DriveA, null);
            Check("a storage without the file of the drive's secrets (one that has not started with 2.0): nothing is written, and it is said (" +
                  noFile.Note + "); with no drives listed, the first start asks nothing",
                  !noFile.Written && noFile.Note.Contains("no file of the drive's secrets") && fw6.Log.Count == 0 && d6.Bytes.SequenceEqual(old) && !noFile.WillAsk);
            var fw7 = new FakeFirmware();
            var d7 = new DriveStream(diskBefore, fw7.Log);
            DriveSecret.Result upper = DriveSecret.Make(fw7, d7, size, DriveA.ToUpperInvariant(), null), nothing = DriveSecret.Make(fw7, d7, size, null, null);
            Check("no PARTUUID, or one that is not as the kernel writes it (lower case): nothing is written",
                  !upper.Written && !nothing.Written && upper.Note.Contains("no PARTUUID") && fw7.Log.Count == 0 && d7.Bytes.SequenceEqual(diskBefore));
            // a place that is not 8 sectors in a row is not written
            var job = new SbJob();
            job.Firmware = other;
            job.NoDrive("a test");
            Check("the secret not even tried (SbJob.NoDrive), on a PC that lists drives: the first start may ask", job.Drive.WillAsk && job.Drive.Note == "a test");
        }

        // ---- Remove: the entry of the drive that goes

        static void DriveForgetParts()
        {
            int at;
            byte[] three = DriveRules.WithEntry(null, DriveA, Fill(32, 0xA1), 100, out at);
            three = DriveRules.WithEntry(three, DriveB, Fill(32, 0xB2), 200, out at);
            three = DriveRules.WithEntry(three, DriveC, Fill(32, 0xC3), 300, out at);
            Func<byte[], FakeFirmware> with = delegate(byte[] list)
            {
                var f = new FakeFirmware();
                f.Set(Mok.New, Mok.ShimGuid, new byte[] { 1, 2, 3 }, 7);
                f.Set("db", Mok.DbGuid, new byte[] { 4, 5 }, 7);
                if (list != null) f.Set(DriveRules.Name, DriveRules.Guid, list, 7);
                f.Log.Clear();
                return f;
            };
            Func<FakeFirmware, bool> othersStay = f => f.Get(Mok.New, Mok.ShimGuid).SequenceEqual(new byte[] { 1, 2, 3 }) && f.Get("db", Mok.DbGuid).SequenceEqual(new byte[] { 4, 5 });
            FakeFirmware fw = with(three);
            string said = DriveSecret.Forget(fw, DriveB);
            byte[] two = DrivesOf(fw);
            Check("Remove: the entry of the drive that goes (the middle one of 3) is taken out; the other two stay byte for byte, in their order; the " +
                  "head says 2; nothing else of the firmware is touched (" + said + ")",
                  two != null && two.Length == 16 + 2 * 88 && Part(two, 0, 9).SequenceEqual(Part(three, 0, 9)) && two[9] == 2 &&
                  Part(two, 10, 6).All(b => b == 0) && Part(two, 16, 88).SequenceEqual(Part(three, 16, 88)) &&
                  Part(two, 104, 88).SequenceEqual(Part(three, 16 + 2 * 88, 88)) && fw.Log.Count == 1 && fw.Log[0] == "set HadesDrives 192" && othersStay(fw));
            DriveSecret.Forget(fw, DriveA);
            string last = DriveSecret.Forget(fw, DriveC);
            Check("... the last entry taken out: the variable is deleted, and the variables of shim and the database are still there (" + last + ")",
                  DrivesOf(fw) == null && fw.Log.Last() == "delete HadesDrives" && othersStay(fw));
            FakeFirmware notListed = with(three), junk = with(new byte[] { 9, 9, 9 }), empty = with(Part(three, 0, 16)), nothing = with(null), unknown = with(three);
            empty.Vars[DriveRules.Guid + "/" + DriveRules.Name][9] = 0;
            DriveSecret.Forget(notListed, DriveD);
            DriveSecret.Forget(junk, DriveA);
            DriveSecret.Forget(empty, DriveA);
            DriveSecret.Forget(nothing, DriveA);
            DriveSecret.Forget(unknown, null);
            Check("... a drive that the list does not have, or a storage whose PARTUUID is not known: nothing is written; a variable that is not a " +
                  "list, or a list with no entries, is deleted; with no variable, nothing is written",
                  notListed.Log.Count == 0 && DrivesOf(notListed).SequenceEqual(three) && unknown.Log.Count == 0 &&
                  junk.Log.SequenceEqual(new[] { "delete HadesDrives" }) && empty.Log.SequenceEqual(new[] { "delete HadesDrives" }) && nothing.Log.Count == 0 &&
                  othersStay(junk) && othersStay(empty));
        }

        // ---- the firmware of this PC: only HadesDrives of Hades, besides the three of shim

        static void DriveFirmwareParts()
        {
            Check("HadesDrives may be written to the firmware only by its name and Hades's GUID; the same name in another GUID, and other names " +
                  "in Hades's GUID, may not",
                  WindowsFirmware.Writable(DriveRules.Name, DriveRules.Guid) && WindowsFirmware.Writable(Mok.New, Mok.ShimGuid) &&
                  !WindowsFirmware.Writable(DriveRules.Name, Mok.ShimGuid) && !WindowsFirmware.Writable(DriveRules.Name, Mok.GlobalGuid) &&
                  !WindowsFirmware.Writable(DriveRules.Name, Mok.DbGuid) && !WindowsFirmware.Writable("hadesdrives", DriveRules.Guid) &&
                  !WindowsFirmware.Writable("HadesDrives2", DriveRules.Guid) && !WindowsFirmware.Writable(Mok.New, DriveRules.Guid) &&
                  !WindowsFirmware.Writable("db", DriveRules.Guid) && !WindowsFirmware.Writable("BootOrder", DriveRules.Guid));
            var real = new WindowsFirmware();
            bool before = WindowsFirmware.Allowed;
            bool notHere = !before && ThrowsText(delegate { real.Set(DriveRules.Name, DriveRules.Guid, new byte[] { 1 }, 7); }, "not written from here") &&
                           ThrowsText(delegate { real.Delete(DriveRules.Name, DriveRules.Guid); }, "not written from here");
            WindowsFirmware.Allowed = true;
            bool refused;
            try
            {
                refused = ThrowsText(delegate { real.Set(DriveRules.Name, Mok.GlobalGuid, new byte[] { 1 }, 7); }, "only MokNew") &&
                          ThrowsText(delegate { real.Set("Boot0000", DriveRules.Guid, new byte[] { 1 }, 7); }, "only MokNew") &&
                          ThrowsText(delegate { real.Delete(DriveRules.Name, Mok.ShimGuid); }, "only MokNew");
            }
            finally { WindowsFirmware.Allowed = before; }
            Check("... the firmware of this PC: not written by the tests at all, and even where writing is allowed, HadesDrives in another GUID and " +
                  "another name in Hades's GUID are refused before Windows is asked", notHere && refused);
        }

        // ---- the mark of a key of 2.0

        static byte[] LastExtension(byte[] cert)
        {
            Der.Node top = Der.Read(cert, 0, cert.Length);
            List<Der.Node> t = Der.Kids(cert, Der.Kids(cert, top)[0]);
            Der.Node tagged = t[t.Count - 1];
            if (tagged.Tag != 0xA3) return null;
            List<Der.Node> extensions = Der.Kids(cert, Der.Kids(cert, tagged)[0]);
            return Der.Whole(cert, extensions[extensions.Count - 1]);
        }

        static int Occurrences(byte[] hay, byte[] needle)
        {
            int n = 0;
            for (int i = 0; i + needle.Length <= hay.Length; ++i)
            {
                int k = 0;
                while (k < needle.Length && hay[i + k] == needle[k]) ++k;
                if (k == needle.Length) ++n;
            }
            return n;
        }

        // the SHA-256 of SbCert.Make(the test key, 2026-11-18 00:00:00 UTC, a serial of 16 zeros), whose mark, signature and DER openssl 3.5
        // reads (asn1parse, x509 -text, verify -check_ss_sig, and the same bytes when it writes it again)
        const string Mark2CertHash = "5031605e347524fd6f3a241cf7f5801142a81a8e8cd0e79655e76662fc850744";

        static void Mark2Parts(string directory)
        {
            using (SbKey test = TestKey())
            {
                DateTime when = new DateTime(2026, 11, 18, 0, 0, 0, DateTimeKind.Utc);
                byte[] cert = SbCert.Make(test, when, new byte[16]), plain = SbCert.Make(test, when, new byte[16], false);
                File.WriteAllBytes(Path.Combine(directory, "sb-cert-mark2.der"), cert);
                File.WriteAllBytes(Path.Combine(directory, "sb-cert-nomark.der"), plain);
                Check("the mark of a key of 2.0 is these 28 bytes: the extension of OID 2.25.34302950247156877496004037119261977073, not critical, whose " +
                      "value is INTEGER 2",
                      HexOf(SbCert.Mark2) == "301a061369b3cec181c4bbda889985cca9eec89b9ad371040302" + "0102" &&
                      SbCert.Mark2Oid == "2.25.34302950247156877496004037119261977073");
                Check("... a certificate of a key that this program made carries it once, as its last extension",
                      HexOf(LastExtension(cert) ?? new byte[0]) == HexOf(SbCert.Mark2) && Occurrences(cert, SbCert.Mark2) == 1);
                string seen = "";
                bool windows = false;
                try
                {
                    using (var x = new X509Certificate2(cert))
                    {
                        foreach (X509Extension e in x.Extensions)
                            seen += (seen.Length > 0 ? ", " : "") + (e.Oid.Value.Length > 0 ? e.Oid.Value : "(an OID that Windows does not write out)") +
                                    (e.Critical ? " critical" : "");
                        // (CryptoAPI takes the OID but gives no text for an arc of 128 bits: the OID itself is checked as bytes above, and by openssl)
                        X509Extension mark = x.Extensions.Count == 5 ? x.Extensions[4] : null;
                        windows = mark != null && (mark.Oid.Value == SbCert.Mark2Oid || mark.Oid.Value.Length == 0) && !mark.Critical &&
                                  HexOf(mark.RawData) == "020102";
                    }
                }
                catch (Exception e) { seen = e.Message; }
                Check("... Windows reads the certificate, and the mark as its fifth extension, not critical, with the value 02 01 02; and the certificate " +
                      "checks (" + seen + ")",
                      windows && SbCert.Check(cert, test) == null);
                bool plainOk = false;
                try
                {
                    using (var x = new X509Certificate2(plain)) plainOk = x.Extensions.Count == 4;
                }
                catch (Exception) { }
                Check("... a certificate made for a key that this program did not just make has no mark (4 extensions), and checks as well",
                      Occurrences(plain, SbCert.Mark2) == 0 && plainOk && SbCert.Check(plain, test) == null && HexOf(LastExtension(plain)) != HexOf(SbCert.Mark2));
                Check("... the certificate of the test key (2026-11-18 00:00:00 UTC, a serial of zeros) is, byte for byte, the one that openssl reads " +
                      "with the mark (its SHA-256; sb-cert-mark2.der)",
                      Sha256Of(cert) == Mark2CertHash);
            }
        }

        // ---- the shortcut, by its name in any language

        static void ShortcutParts(string directory)
        {
            const string english = "Restart into LibreELEC Hades.lnk", spanish = "Reiniciar en LibreELEC Hades.lnk";
            string folder = Path.Combine(directory, "shortcut");
            if (Directory.Exists(folder)) Directory.Delete(folder, true);
            Directory.CreateDirectory(folder);
            bool none = FirmwareBoot.ShortcutIn(folder) == null;
            File.WriteAllBytes(Path.Combine(folder, spanish), new byte[0]);
            string inSpanish = FirmwareBoot.ShortcutIn(folder);
            File.Delete(Path.Combine(folder, spanish));
            File.WriteAllBytes(Path.Combine(folder, english), new byte[0]);
            string inEnglish = FirmwareBoot.ShortcutIn(folder);
            Directory.Delete(folder, true);
            List<string> names = L.InEvery(english);
            Check("the shortcut \"Restart into LibreELEC Hades\" is found by its name in the language it was made in (Spanish, while the program " +
                  "speaks English), and in English; a folder without it has none",
                  L.Language == "en" && none && inSpanish == Path.Combine(folder, spanish) && inEnglish == Path.Combine(folder, english));
            Check("... the names that it looks for: English first, then each translation of the catalogs, once each (" + names.Count + ")",
                  names[0] == english && names.Contains(spanish) && names.Distinct().Count() == names.Count && names.All(n => n.EndsWith(".lnk")));
        }

        // ---- the real image: the file of the drive's secrets in its storage, made as an install makes it

        static void DriveReal(byte[] storage)
        {
            DriveFile file = DriveFile.Read(DiagFolder.Reader(storage), storage.Length);
            if (!file.Valid)
            {
                Say("NOT RUN: the secret of the drive in the real image (its storage has no file for it: " + file.Why + ").");
                ++notRun;
                return;
            }
            var fw = new FakeFirmware();
            var disk = new DriveStream(storage, fw.Log);
            DriveSecret.Result r = DriveSecret.Make(fw, disk, storage.Length, DriveA, null);
            Check("real image: the secret of the drive is written in place 1 of the file of its storage, read back, listed in HadesDrives, and the " +
                  "drive proves itself with it (" + r.Note + ")",
                  r.Written && r.MapWritten && r.Place == 0 && file.PlaceAt[0] >= 0 && DriveRules.Start(DrivesOf(fw), 0) == file.PlaceAt[0] / 512 &&
                  DriveSecret.Proves(DrivesOf(fw), DriveA, DiagFolder.Reader(disk.Bytes), storage.Length));
        }
    }
}
