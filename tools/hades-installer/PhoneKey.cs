// LibreELEC Hades installer for Windows: a code for one phone, for a TV that shows nothing (docs/diagnostics.md). It is made here and left in
// the boot partition of a drive that has Hades, as the file hades-key.txt, which Hades takes, and deletes, the next time that it starts
// (hades_key_take of busybox/scripts/init). The phone reads it from the screen. The installer for Linux writes the same bytes.
// The letters of the code are said nowhere else: neither in the log, nor in a file of this PC, nor in what a program is started with.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Hades.Installer
{
    // The code: 16 bytes at random as 22 letters, what goes in the file, and the address that the phone opens
    static class PhoneKey
    {
        public const string File = "hades-key.txt", Twice = File + ".txt"; // (the second is what an editor makes of the first: Hades takes both)
        const int Head = 4096;           // what Hades reads of the file
        // (Hades passes over the lines that start with "#")
        const string First = "# LibreELEC Hades: a code for one phone. Hades takes it, and deletes this file, the next time that it starts.\r\n";

        public static string Make()
        {
            var b = new byte[16];
            while (true)
            {
                using (var random = new RNGCryptoServiceProvider()) random.GetBytes(b);
                string letters = Spelled(b);
                if (Good(letters)) return letters;
            }
        }

        public static string Spelled(byte[] b) { return Convert.ToBase64String(b).TrimEnd('=').Replace('+', '-').Replace('/', '_'); }

        // As Hades has it: with fewer than 10 letters that differ it takes it for one that somebody made up
        public static bool Good(string letters)
        {
            return Regex.IsMatch(letters, @"\A[A-Za-z0-9_-]{22}\z") && new HashSet<char>(letters).Count >= 10;
        }

        // The file: always as long, so that another code goes into the place of one that is there
        public static byte[] Text(string letters)
        {
            if (!Good(letters)) throw new ArgumentException("not a code");
            return Encoding.ASCII.GetBytes(First + "key=" + letters + "\r\n");
        }

        // The code that a file has, as Hades finds it (hades_key_code of the init: a file of any editor, UTF-16 too); null: none that it takes
        public static string In(byte[] file)
        {
            string text = Encoding.GetEncoding(28591).GetString(file, 0, Math.Min(file.Length, Head)).Replace("\0", "").Replace("\r", "");
            foreach (string line in text.Split('\n'))
            {
                Match m = Regex.Match(line, @"\A[^A-Za-z0-9#;]*[Kk][Ee][Yy][ \t]*=[ \t]*([A-Za-z0-9_-]{22})[ \t]*\z");
                if (m.Success) return Good(m.Groups[1].Value) ? m.Groups[1].Value : null;
            }
            return null;
        }

        // (what follows "#" stays in the phone: its browser sends it to nobody)
        public static string Address(string host, string letters) { return "http://" + host + ".local:8421/#" + letters; }
    }

    // Why a code cannot go into a drive, in the language of the window, and what puts it right
    sealed class KeyCannotException : InvalidOperationException
    {
        public enum Kind { Update, Repair, Name }
        public readonly Kind Way;
        KeyCannotException(Kind way, string message) : base(message) { Way = way; }

        public static KeyCannotException Old()
        {
            return new KeyCannotException(Kind.Update, L.T("The code works since version 3.0, and this drive does not say that it has it."));
        }
        public static KeyCannotException Full()
        {
            return new KeyCannotException(Kind.Update, L.T("There is no room left in the boot partition of this drive. An update writes that partition again."));
        }
        public static KeyCannotException Broken(string why)
        {
            Log.Line("phone key: " + why);
            return new KeyCannotException(Kind.Repair, L.T("The boot partition of this drive is not whole. The repair puts it right."));
        }
        public static KeyCannotException Taken()
        {
            return new KeyCannotException(Kind.Name, L.F("There is a folder called {0} in the boot partition of this drive, where the code goes. Take it away, and make the code.", PhoneKey.File));
        }
    }

    // What the page of the code has to know of a drive. It is only read.
    sealed class KeyDrive
    {
        public string Version;      // which Hades it says it has; null: it does not say, as those before 3.0
        public bool Waiting;        // a code that nobody has used yet
        public bool FirstStart;     // it has not started yet: its first start only prepares its space, and leaves the code for the next one
        public string Host = "libreelec"; // its name in the network

        // (VERSION.TXT is of 3.0, and so is the code: a drive that says its version takes it)
        public bool Knows { get { return Version != null; } }

        // It throws where the boot partition cannot be read
        public static KeyDrive Of(DiskInfo d)
        {
            PartitionInfo system, storage;
            if (!Disks.FindHades(d, out system, out storage)) throw new InvalidOperationException("the disk has no Hades");
            using (FileStream f = DriveCheck.Open(d))
                return Of(new DiskSlice(f, system.Offset, system.Size), system.Size, new DiskSlice(f, storage.Offset, storage.Size), storage.Size);
        }

        public static KeyDrive Of(Stream system, long systemSize, Stream storage, long storageSize)
        {
            string why;
            Fat16 fat = Fat16.Open(DiagFolder.Reader(system, systemSize), systemSize, out why);
            if (fat == null) throw new InvalidDataException(why);
            var k = new KeyDrive();
            List<DirEnt> root = SbDir.List(fat.Root);
            k.Version = DriveCheck.VersionOf(fat, root);
            k.Waiting = KeyChange.Has(fat, root) != null;
            k.FirstStart = SbDir.Find(root, "FIRSTRUN.TXT") != null;
            string name = null;
            try { name = NameIn(DiagFolder.Reader(storage, storageSize), storageSize, k.FirstStart); }
            catch (Exception e) { Log.Line("phone key: the name of the drive was not read: " + e.Message); }
            if (name != null) k.Host = name;
            return k;
        }

        // The name that the storage gives the system (.cache/hostname, up to its first dot, as the network has it), or the one that was left ready
        // for its first start; null: none, or none that a network takes
        static string NameIn(Func<long, int, byte[]> read, long size, bool first)
        {
            string why;
            Ext4 fs = Ext4.Open(read, size, out why);
            if (fs == null) throw new InvalidDataException(why);
            string text = Small(fs, ".cache", "hostname");
            if (text == null && first)
                foreach (string line in (Small(fs, ".hades-setup", "answers") ?? "").Split('\n')) if (line.StartsWith("name=", StringComparison.Ordinal)) text = line.Substring(5);
            string name = text == null ? "" : text.Split('\n')[0].Trim().Split('.')[0];
            return Regex.IsMatch(name, @"\A[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\z") ? name : null;
        }

        // A file of a folder of the storage; null: it is not there, or it is not a file
        internal static Ext4Node Node(Ext4 fs, string folder, string file)
        {
            Ext4Node at = fs.Node(2);
            foreach (string name in new[] { folder, file })
            {
                Ext4Node next = null;
                if (at.Folder) foreach (KeyValuePair<string, uint> e in fs.List(at)) if (e.Key == name) next = fs.Node(e.Value);
                if (next == null) return null;
                at = next;
            }
            return at.File ? at : null;
        }

        static string Small(Ext4 fs, string folder, string file)
        {
            Ext4Node at = Node(fs, folder, file);
            if (at == null || at.Size > 4096) return null;
            var text = new StringBuilder();
            fs.Read(at, delegate(byte[] b, int count) { text.Append(Ext4.Bytes.GetString(b, 0, count)); }, null);
            return text.ToString();
        }
    }

    // The change of the boot partition, as the sectors that are written and their order. Only the file is touched: the first sector of its data, its
    // entries in the two FATs and in the root folder. The order is what makes a cut harmless: what is on the drive is whole after each write, with
    // the file or without it (the data goes first and the name last; for one that goes away, its letters go first of all). The most that a cut
    // leaves behind is the space of that file, which no other one has. Another code goes into the place of the one that is there, in one write.
    sealed class KeyChange
    {
        const int Sector = Fat16.Sector;
        readonly Func<long, int, byte[]> read;
        readonly Fat16 fat;
        string name = PhoneKey.File, head = "# LibreELEC Hades: a code for one phone."; // of the file that goes in, and how it starts
        readonly byte[][] fats;
        byte[] root;
        readonly List<Patch> steps = new List<Patch>();

        // letters: the code that goes in; null: the one that is there goes away
        public static List<Patch> Of(Func<long, int, byte[]> read, long size, string letters, DateTime now)
        {
            string why;
            Fat16 fat = Fat16.Open(read, size, out why);
            if (fat == null) throw KeyCannotException.Broken(why);
            var c = new KeyChange(read, fat);
            List<DirEnt> there = SbDir.List(c.root);
            DirEnt file = SbDir.Find(there, PhoneKey.File), twice = SbDir.Find(there, PhoneKey.Twice);
            if (file != null && file.Folder) throw KeyCannotException.Taken();
            byte[] text = letters == null ? null : PhoneKey.Text(letters);
            c.Leftovers();
            // (Hades takes the second file after the first, so that one would win)
            if (twice != null && !twice.Folder) c.Remove(twice);
            if (file != null && text != null && file.Size == text.Length && fat.Chain(file.First, 1) != null) c.Data(file.First, text);
            else
            {
                if (file != null) c.Remove(file);
                if (text != null) c.Add(text, now);
            }
            return c.steps;
        }

        // The same change for the file that asks Hades to go back to the version before (GoBack.cs), or for taking it off
        public static List<Patch> OfGoBack(Func<long, int, byte[]> read, long size, bool put, DateTime now)
        {
            string why;
            Fat16 fat = Fat16.Open(read, size, out why);
            if (fat == null) throw KeyCannotException.Broken(why);
            var c = new KeyChange(read, fat) { name = GoBack.File, head = GoBack.First };
            List<DirEnt> there = GoBack.Asked(fat);
            c.Leftovers();
            if (!put) foreach (DirEnt e in there) c.Remove(e);
            else if (there.Count == 0) c.Add(GoBack.Text, now);
            return c.steps;
        }

        KeyChange(Func<long, int, byte[]> read, Fat16 fat)
        {
            this.read = read;
            this.fat = fat;
            fats = new byte[fat.Fats][];
            for (int i = 0; i < fats.Length; ++i) fats[i] = read(FatAt(i), fat.FatSectors * Sector);
            root = (byte[])fat.Root.Clone();
        }

        long FatAt(int copy) { return fat.FatAt + (long)copy * fat.FatSectors * Sector; }

        void Step(long at, byte[] of, int from)
        {
            var bytes = new byte[Sector];
            Buffer.BlockCopy(of, from, bytes, 0, Math.Min(Sector, of.Length - from));
            steps.Add(new Patch { Offset = at, Bytes = bytes });
        }

        void Data(int cluster, byte[] text) { Step(fat.ClusterAt(cluster), text, 0); }

        // Those clusters with that value in one of the FATs, a sector at a time
        void Mark(int copy, IEnumerable<int> clusters, ushort value)
        {
            var sectors = new SortedDictionary<int, bool>();
            foreach (int c in clusters)
            {
                fats[copy][2 * c] = (byte)value;
                fats[copy][2 * c + 1] = (byte)(value >> 8);
                sectors[2 * c / Sector * Sector] = true;
            }
            foreach (int s in sectors.Keys) Step(FatAt(copy) + s, fats[copy], s);
        }

        // The root folder as it is to be, from its last sector that changes to its first
        void Root(byte[] next)
        {
            for (int s = root.Length - Sector; s >= 0; s -= Sector)
                for (int i = s; i < s + Sector; ++i)
                    if (root[i] != next[i]) { Step(fat.RootAt + s, next, s); break; }
            root = next;
        }

        void Remove(DirEnt e)
        {
            List<int> chain = e.First == 0 ? new List<int>() : fat.Chain(e.First, fat.Clusters);
            if (chain == null) throw KeyCannotException.Broken("the chain of the file that is there is not whole");
            // (its letters first: nothing of them is left where the file was)
            long left = Math.Min(Math.Min(e.Size, 4096), (long)chain.Count * fat.ClusterBytes);
            if (e.Folder) foreach (int c in chain) Step(fat.ClusterAt(c), new byte[Sector], 0); // (an empty one: so that its space is told as such, Leftovers)
            for (long at = 0; at < left; at += Sector) Step(fat.ClusterAt(chain[(int)(at / fat.ClusterBytes)]) + at % fat.ClusterBytes, new byte[Sector], 0);
            var next = (byte[])root.Clone();
            for (int i = e.LongAt >= 0 ? e.LongAt : e.Offset; i <= e.Offset; i += 32) next[i] = 0xE5;
            Root(next);
            for (int copy = 0; copy < fats.Length && chain.Count > 0; ++copy) Mark(copy, chain, 0);
        }

        // What a cut left of this file: space that the first FAT gives as free and the second one does not, with nothing in it but this file. It
        // is made free in both, which are the same again.
        void Leftovers()
        {
            var left = new List<int>();
            for (int c = 2; fats.Length > 1 && c < fat.Clusters + 2; ++c)
                if (Fat16.U16(fats[0], 2 * c) == 0 && Fat16.U16(fats[1], 2 * c) != 0 && Ours(read(fat.ClusterAt(c), Sector))) left.Add(c);
            if (left.Count > 0) Mark(1, left, 0);
        }

        // The cluster that the file takes: the first that is free in both FATs
        int FreeCluster()
        {
            for (int c = 2; c < fat.Clusters + 2; ++c)
                if (Fat16.U16(fats[0], 2 * c) == 0 && (fats.Length == 1 || Fat16.U16(fats[1], 2 * c) == 0)) return c;
            throw KeyCannotException.Full();
        }

        bool Ours(byte[] sector)
        {
            byte[] first = Encoding.ASCII.GetBytes(head);
            bool same = true, empty = true;
            for (int i = 0; i < Sector; ++i)
            {
                empty &= sector[i] == 0;
                if (i < first.Length) same &= sector[i] == first[i];
            }
            return same || empty;
        }

        void Add(byte[] text, DateTime now)
        {
            // the entry of its long name (13 letters, which fill it) and its own; a name of 8.3 in capitals has its own alone
            bool whole = name.Length == 13;
            int cluster = FreeCluster(), at = Slots(whole ? 2 : 1), mine = whole ? at + 32 : at;
            var next = (byte[])root.Clone();
            int end = End(root);
            for (int e = end; e < at; e += 32) next[e] = 0xE5; // (what is left before it is not the end any more)
            if (mine >= end && mine + 32 < next.Length) next[mine + 32] = 0; // (and the end goes after it)
            byte[] own = SbDir.NewEntry(whole ? ShortName() : name.Substring(0, name.IndexOf('.')).PadRight(8) + name.Substring(name.IndexOf('.') + 1), 0, Times(now), cluster, text.Length);
            Buffer.BlockCopy(own, 0, next, mine, 32);
            if (whole)
            {
                Array.Clear(next, at, 32);
                next[at] = 0x41; // the first, and the last, entry of the name
                next[at + 11] = 0x0F;
                next[at + 13] = Engine.ShortSum(next, at + 32);
                int letter = 0;
                foreach (int i in new[] { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 }) next[at + i] = (byte)name[letter++];
            }
            Data(cluster, text);
            for (int copy = fats.Length - 1; copy >= 0; --copy) Mark(copy, new[] { cluster }, 0xFFFF);
            Root(next);
        }

        static int End(byte[] dir)
        {
            for (int e = 0; e < dir.Length; e += 32) if (dir[e] == 0) return e;
            return dir.Length;
        }

        // The place of so many entries that follow one another (one or two): in one sector where there is one, so that the name comes in one write
        int Slots(int count)
        {
            int end = End(root), found = -1, last = 32 * (count - 1);
            for (int e = 0; e + last + 32 <= root.Length; e += 32)
            {
                if ((root[e] != 0xE5 && e < end) || (root[e + last] != 0xE5 && e + last < end)) continue;
                if (e / Sector == (e + last) / Sector) return e;
                if (found < 0) found = e;
            }
            if (found < 0) throw KeyCannotException.Full();
            return found;
        }

        // HADES-~1.TXT, or the first number that no other file has
        string ShortName()
        {
            var taken = new HashSet<string>();
            for (int e = 0; e < End(root); e += 32) if (root[e] != 0xE5 && (root[e + 11] & 0x3F) != 0x0F) taken.Add(Encoding.ASCII.GetString(root, e, 11));
            for (int n = 1; n < 1000; ++n)
            {
                string name = ("HADES-KEY".Substring(0, 7 - n.ToString().Length) + "~" + n).PadRight(8) + "TXT";
                if (!taken.Contains(name)) return name;
            }
            throw KeyCannotException.Full();
        }

        // The times of an entry, as SbDir.NewEntry takes them from another one
        static byte[] Times(DateTime t)
        {
            int time = t.Hour << 11 | t.Minute << 5 | t.Second / 2, day = (Math.Max(1980, t.Year) - 1980) << 9 | t.Month << 5 | t.Day;
            var e = new byte[32];
            foreach (int at in new[] { 14, 22 }) { e[at] = (byte)time; e[at + 1] = (byte)(time >> 8); }
            foreach (int at in new[] { 16, 18, 24 }) { e[at] = (byte)day; e[at + 1] = (byte)(day >> 8); }
            return e;
        }

        // The code that waits in the drive, as Hades will take it; null: none
        public static string Has(Fat16 fat, List<DirEnt> root)
        {
            string found = null;
            foreach (string name in new[] { PhoneKey.File, PhoneKey.Twice })
            {
                DirEnt e = SbDir.Find(root, name);
                List<int> chain = e == null || e.Folder || e.Size == 0 ? null : fat.Chain(e.First, fat.Clusters);
                if (chain == null) continue;
                var bytes = new List<byte>();
                for (int i = 0; i < chain.Count && bytes.Count < 4096; ++i) bytes.AddRange(fat.Cluster(chain[i]));
                found = PhoneKey.In(bytes.GetRange(0, (int)Math.Min(bytes.Count, e.Size)).ToArray()) ?? found;
            }
            return found;
        }

        // Whether the partition has what was written, sector by sector, and the code (null: none) is in it as Hades will find it
        public static bool Holds(Func<long, int, byte[]> read, long size, List<Patch> steps, string letters)
        {
            return Holds(read, size, steps, delegate(Fat16 fat) { return Has(fat, SbDir.List(fat.Root)) == letters; });
        }

        public static bool Holds(Func<long, int, byte[]> read, long size, List<Patch> steps, Func<Fat16, bool> found)
        {
            var seen = new HashSet<long>();
            for (int i = steps.Count - 1; i >= 0; --i)
            {
                if (!seen.Add(steps[i].Offset)) continue; // (a sector that was written twice: what counts is the last time)
                byte[] now = read(steps[i].Offset, steps[i].Bytes.Length);
                for (int b = 0; b < now.Length; ++b) if (now[b] != steps[i].Bytes[b]) return false;
            }
            string why;
            Fat16 fat = Fat16.Open(read, size, out why);
            return fat != null && found(fat);
        }
    }

    // The code put into a drive that was chosen, or taken off it (and the note of GoBack.cs too), by the way in which an update reaches its boot
    // partition (Operations.Update): the disk looked up again, held (DiskPin), and that partition locked, so that no program writes in it meanwhile.
    static class KeyJob
    {
        // letters: null: the one that is there goes away. take: the partition is taken from the programs that have it open; else
        // PartitionInUseException, and nothing was written
        public static void Do(DiskInfo disk, string letters, bool take)
        {
            Do(disk, "phone key: " + (letters == null ? "taken off" : "put into"), take, delegate(Stream s, long size, Action flush) { return On(s, size, letters, DateTime.Now, flush); });
        }

        // on: what is written, on the partition that is open, with its size and how to flush it; how many sectors were
        public static void Do(DiskInfo disk, string what, bool take, Func<Stream, long, Action, int> on)
        {
            Place place = disk.Removable ? Place.Usb : Place.Internal;
            Log.Line(what + " disk " + disk.Number + " " + disk.Name + (take ? ", taking the partition" : ""));
            Keep keep = Disks.Keeping(null);
            DiskInfo now = Operations.Current(disk, place, 0, keep, false);
            using (DiskPin pin = DiskPin.Take(now, true, Operations.ChangedBefore))
            {
                PartitionInfo system, storage;
                if (!Disks.FindHades(now, out system, out storage)) throw new InvalidOperationException(L.T("Hades was not found on that disk. Nothing was touched."));
                if (Disks.KeptOnHades(now, system, storage, keep) != null)
                    throw new InvalidOperationException(L.T("This program is on the drive of Hades itself: copy it to this PC and start it from there. Nothing was touched."));
                using (FileStream stream = pin.OpenPartition(system.Number, system.Offset, system.Size, true, take, true))
                {
                    int writes = on(stream, system.Size, delegate { stream.Flush(true); });
                    Log.Line(what + " the boot partition, read back (" + writes + " sectors)");
                }
                Disks.Refresh(now.Number);
            }
        }

        // The same in a partition that is open; how many sectors were written
        public static int On(Stream partition, long size, string letters, DateTime now, Action flush)
        {
            Func<long, int, byte[]> read = DiagFolder.Reader(partition, size);
            string why;
            Fat16 fat = Fat16.Open(read, size, out why);
            if (fat == null) throw KeyCannotException.Broken(why);
            // (a Hades that does not know the code would leave it there for good)
            if (letters != null && DriveCheck.VersionOf(fat, SbDir.List(fat.Root)) == null) throw KeyCannotException.Old();
            return Put(partition, size, KeyChange.Of(read, size, letters, now), flush, delegate(Fat16 f) { return KeyChange.Has(f, SbDir.List(f.Root)) == letters; });
        }

        // Those sectors in their order, each one flushed, and read back; found: whether the partition says then what it has to
        internal static int Put(Stream partition, long size, List<Patch> steps, Action flush, Func<Fat16, bool> found)
        {
            foreach (Patch p in steps)
            {
                partition.Seek(p.Offset, SeekOrigin.Begin);
                partition.Write(p.Bytes, 0, p.Bytes.Length);
                flush();
            }
            if (!KeyChange.Holds(DiagFolder.Reader(partition, size), size, steps, found))
                throw new IOException(L.T("What was read back is not what was written: the drive may be failing."));
            return steps.Count;
        }
    }
}
