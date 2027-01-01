// LibreELEC Hades installer for Windows: tests of moving to another disk (Move.cs) and of the space for films (Films.cs), on disks that are
// kept in memory. The drive that moves and what each move of it has to give are those of the installer for Linux (MoveVectors.cs).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    // A disk of any size, of which only the pages of 4096 bytes that were written are kept
    sealed class SparseDisk : Stream
    {
        const int Unit = 4096;
        readonly long size;
        long at;
        public readonly Dictionary<long, byte[]> Pages = new Dictionary<long, byte[]>();
        public int Writes;
        public int CutAt = -1;      // this write, counted from 0, fails, and so do those after it: the power went
        public long FlipAt = -1;    // the byte that is not given back as it was written
        public long FailAt = -1;    // a read of this byte fails

        public SparseDisk(long size) { this.size = size; }
        public override bool CanRead { get { return true; } }
        public override bool CanSeek { get { return true; } }
        public override bool CanWrite { get { return true; } }
        public override long Length { get { return size; } }
        public override long Position { get { return at; } set { at = value; } }
        public override void Flush() { }
        public override long Seek(long offset, SeekOrigin origin)
        {
            if (origin != SeekOrigin.Begin) throw new NotSupportedException();
            return at = offset;
        }
        public override void SetLength(long value) { throw new NotSupportedException(); }

        public override int Read(byte[] buffer, int offset, int count)
        {
            count = (int)Math.Min(count, size - at);
            for (int o = 0; o < count; )
            {
                int k = Math.Min(count - o, Unit - (int)(at % Unit));
                byte[] page;
                if (FailAt >= at && FailAt < at + k) throw new IOException("a sector that cannot be read");
                if (Pages.TryGetValue(at / Unit, out page)) Buffer.BlockCopy(page, (int)(at % Unit), buffer, offset + o, k);
                else Array.Clear(buffer, offset + o, k);
                if (FlipAt >= at && FlipAt < at + k) buffer[offset + o + (int)(FlipAt - at)] ^= 0x40;
                o += k;
                at += k;
            }
            return count;
        }

        public override void Write(byte[] buffer, int offset, int count)
        {
            if (CutAt >= 0 && Writes >= CutAt) throw new IOException("cut");
            ++Writes;
            if (at + count > size) throw new IOException("a write past the end");
            for (int o = 0; o < count; )
            {
                int k = Math.Min(count - o, Unit - (int)(at % Unit));
                byte[] page;
                if (!Pages.TryGetValue(at / Unit, out page)) Pages[at / Unit] = page = new byte[Unit];
                Buffer.BlockCopy(buffer, offset + o, page, (int)(at % Unit), k);
                o += k;
                at += k;
            }
        }

        public void Put(long where, byte[] bytes)
        {
            at = where;
            Write(bytes, 0, bytes.Length);
        }

        public byte[] Get(long where, int count)
        {
            var bytes = new byte[count];
            at = where;
            if (Read(bytes, 0, count) != count) throw new EndOfStreamException();
            return bytes;
        }

        // The digest of its pages with something in them, each with its number
        public string Digest()
        {
            var numbers = new List<long>(Pages.Keys);
            numbers.Sort();
            using (var sha = SHA256.Create())
            {
                foreach (long k in numbers)
                {
                    byte[] page = Pages[k];
                    if (Array.TrueForAll(page, delegate(byte b) { return b == 0; })) continue;
                    sha.TransformBlock(BitConverter.GetBytes(k), 0, 8, null, 0);
                    sha.TransformBlock(page, 0, Unit, null, 0);
                }
                sha.TransformFinalBlock(new byte[0], 0, 0);
                return Words.Hex(sha.Hash);
            }
        }
    }

    static partial class SelfTest
    {
        const long MoveSystem = 1L << 20, MoveStorage = 4L << 20, MoveFilms = 24L << 20;

        // The drive of the tests; without: another program took its third partition off its table; locked: its storage is encrypted (LuksTests)
        static SparseDisk MoveDrive(bool without = false, bool locked = false)
        {
            byte[] data;
            using (var packed = new GZipStream(new MemoryStream(Convert.FromBase64String(MoveVectors.Drive)), CompressionMode.Decompress))
            using (var all = new MemoryStream())
            {
                packed.CopyTo(all);
                data = all.ToArray();
            }
            var disk = new SparseDisk(29L << 20);
            for (int o = 0; o < data.Length; )
            {
                int first = BitConverter.ToInt32(data, o), n = BitConverter.ToInt32(data, o + 4) * 512;
                disk.Put(first * 512L, Der.Slice(data, o + 8, o + 8 + n));
                o += 8 + n;
            }
            if (without)
            {
                byte[] table = disk.Get(0, 34 * 512);
                Array.Clear(table, 1024 + 256, 128);
                BitConverter.GetBytes(Crc32.Of(table, 1024, 128 * 128)).CopyTo(table, 512 + 88);
                Array.Clear(table, 512 + 16, 4);
                BitConverter.GetBytes(Crc32.Of(table, 512, 92)).CopyTo(table, 512 + 16);
                disk.Put(0, table);
            }
            if (locked) disk.Put(MoveStorage, Gunzip(MoveVectors.Locked));
            return disk;
        }

        static MoveIds TestMoveIds()
        {
            Func<int, Guid> own = delegate(int i) { return new Guid(new byte[] { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA0, 0, 0, (byte)i }); };
            return new MoveIds { Disk = own(0), System = own(1), Storage = own(2), Films = own(3), FilmsSerial = 0xF11E5000, Serial = 0xCAFE0123,
                                 StorageFs = "aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee" };
        }

        // A disk with something else where it matters
        static SparseDisk OtherDisk(long size)
        {
            var disk = new SparseDisk(size);
            var some = new byte[2 << 20];
            for (int i = 0; i < some.Length; ++i) some[i] = 0xEE;
            disk.Put(0, some);
            disk.Put(size - (1 << 20), Der.Slice(some, 0, 1 << 20));
            disk.Writes = 0;
            return disk;
        }

        static MovePlan PlanOf(SparseDisk from) { return new MovePlan(from.Get, MoveSystem, MoveStorage); }

        // What a move of the drive, spoiled so, says; null: it could be moved
        static string MoveRefused(Action<SparseDisk> spoil, long size = 64L << 20)
        {
            SparseDisk from = MoveDrive();
            spoil(from);
            try { PlanOf(from).Prepare(size, false, TestMoveIds()); }
            catch (MoveException e) { return e.Message; }
            return null;
        }

        static void ChangeSuper(SparseDisk disk, Action<byte[]> how)
        {
            string uuid = Engine.Ext4Uuid(disk.Get(MoveStorage, 2048));
            byte[] sb = disk.Get(MoveStorage + 1024, 1024);
            how(sb);
            disk.Put(MoveStorage + 1024, Identity.WithUuid(sb, uuid));
        }

        // Every place of the drive with that text becomes the other, of the same length
        static void ChangeText(SparseDisk disk, long from, long to, string old, string now)
        {
            byte[] all = disk.Get(from, (int)(to - from));
            string text = Encoding.GetEncoding(28591).GetString(all);
            if (old.Length != now.Length || !text.Contains(old)) throw new InvalidDataException("the drive of the tests has no \"" + old + "\"");
            disk.Put(from, Encoding.GetEncoding(28591).GetBytes(text.Replace(old, now)));
        }

        static void MoveTests()
        {
            foreach (object[] v in MoveVectors.Films)
            {
                var pieces = new List<Piece>();
                var behind = new List<Patch>();
                ExFat.New((long)v[0], (long)v[1], 0xF11E5000, Films.Label, pieces, behind);
                var disk = new SparseDisk((long)v[1]);
                foreach (Patch p in behind) disk.Put(p.Offset - (long)v[0], p.Bytes);
                Check("films: an exFAT of " + v[1] + " bytes is the one of the installer for Linux", disk.Digest() == (string)v[2]);
            }
            foreach (object[] v in MoveVectors.Moves)
            {
                SparseDisk from = MoveDrive((bool)v[3], (bool)v[4]), to = OtherDisk((long)v[1]);
                string before = from.Digest(), sent = null;
                from.Writes = 0;
                MovePlan plan = PlanOf(from);
                plan.Prepare((long)v[1], (bool)v[2], TestMoveIds());
                long last = 0;
                sent = plan.Write(to, delegate(string stage, long done, long total) { last = done == total ? last + 1 : last; }, null);
                Check("move: " + v[0] + ": the same bytes as the installer for Linux", to.Digest() == (string)v[5]);
                Check("move: " + v[0] + ": the drive that it moves from was only read, and is as it was", from.Writes == 0 && from.Digest() == before);
                Check("move: " + v[0] + ": the bar gets to the end of writing and of reading back", last == 2 && sent.Length == 64);
                List<TablePart> parts = DiskTable.Read(to.Get);
                Check("move: " + v[0] + ": the other disk has the partitions of a LibreELEC Hades of its place",
                      parts != null && parts.Count == ((bool)v[3] ? 2 : 3) && parts[0].Type == ((bool)v[2] ? Engine.EfiSystem : DiskTable.Data) &&
                      parts[1].Type == Engine.LinuxData && ((parts[1].Flags & DiskTable.Grow) != 0) == plan.Grows && plan.Grows == ((bool)v[3] && !(bool)v[4]) &&
                      (parts.Count == 2 || parts[2].Name == Films.Name && parts[2].Type == DiskTable.Data));
                // (moved once more, to the size of the first: it can)
                var again = new MovePlan(to.Get, parts[0].Start, parts[1].Start);
                again.Prepare(again.Need, false, null);
                Check("move: " + v[0] + ": it can be moved again, with identifiers of its own", again.Ids.StorageFs != TestMoveIds().StorageFs &&
                      again.Ids.Serial != TestMoveIds().Serial);
            }

            // the power goes at each of the writes
            {
                SparseDisk from = MoveDrive();
                string before = from.Digest();
                int writes, starts = 0, wrong = 0, cuts = 0;
                {
                    SparseDisk to = OtherDisk(60L << 20);
                    MovePlan plan = PlanOf(from);
                    plan.Prepare(to.Length, true, TestMoveIds());
                    plan.Write(to, null, null);
                    writes = to.Writes;
                }
                for (int cut = 1; cut < writes; ++cut)
                {
                    SparseDisk to = OtherDisk(60L << 20);
                    to.CutAt = cut;
                    MovePlan plan = PlanOf(from);
                    plan.Prepare(to.Length, true, TestMoveIds());
                    try { plan.Write(to, null, null); ++wrong; }
                    catch (IOException) { ++cuts; }
                    // (without its first sectors no firmware starts it, and Windows and Linux see an empty disk)
                    if (!Array.TrueForAll(to.Get(0, 34 * 512), delegate(byte b) { return b == 0; })) ++starts;
                }
                Check("move: the power goes at each of the " + writes + " writes: the other disk has no partition table until the last one", writes > 6 &&
                      cuts == writes - 1 && starts == 0 && wrong == 0);
                Check("move: ... and the drive that it moves from is as it was", from.Digest() == before && from.Writes > 0);
            }

            // what stops it while it is written
            Func<Action<SparseDisk, SparseDisk>, KeyValuePair<string, bool>> stopped = delegate(Action<SparseDisk, SparseDisk> how)
            {
                SparseDisk from = MoveDrive(), to = OtherDisk(60L << 20);
                MovePlan plan = PlanOf(from);
                plan.Prepare(to.Length, true, TestMoveIds());
                how(from, to);
                string said = "";
                try { plan.Write(to, null, null); }
                catch (MoveException e) { said = e.Message; }
                to.FlipAt = -1;
                return new KeyValuePair<string, bool>(said, Array.TrueForAll(to.Get(0, 34 * 512), delegate(byte b) { return b == 0; }));
            };
            KeyValuePair<string, bool> r = stopped(delegate(SparseDisk from, SparseDisk to) { from.FailAt = MoveStorage + 4096; });
            Check("move: a drive with a sector that cannot be read: said, and the other disk is left empty", r.Key.Contains("may be failing") && r.Value);
            r = stopped(delegate(SparseDisk from, SparseDisk to) { to.FlipAt = (12L << 20) + 5000; });
            Check("move: another disk that does not keep what is written: said, and it is left empty", r.Key.Contains("Use another one") && r.Value);
            r = stopped(delegate(SparseDisk from, SparseDisk to) { to.FlipAt = 100; });
            Check("move: ... nor its first sectors: said, and it is left empty", r.Key.Contains("Use another one") && r.Value);
            r = stopped(delegate(SparseDisk from, SparseDisk to) { ChangeSuper(from, delegate(byte[] sb) { sb[0x30] ^= 1; }); });
            Check("move: a drive that something wrote on meanwhile: said, and the other disk is left empty", r.Key.Contains("Something wrote") && r.Value);
            r = stopped(delegate(SparseDisk from, SparseDisk to) { from.Put(MoveFilms + 106, new byte[] { 2 }); });
            Check("move: ... in its space for films too", r.Key.Contains("Something wrote") && r.Value);

            // drives that are not moved as they are, and what is said
            string off = L.T("Start Hades with this drive, turn it off from its menu and come back: that way everything is saved.");
            Check("move: the drive of the tests is moved", MoveRefused(delegate { }) == null);
            Check("move: to a disk that is too small: it says how much it needs", (MoveRefused(delegate { }, 20L << 20) ?? "").StartsWith("It is too small"));
            Check("move: a storage that was not closed: started and turned off first",
                  MoveRefused(delegate(SparseDisk d) { ChangeSuper(d, delegate(byte[] sb) { sb[0x60] |= 4; }); }) == off);
            Check("move: ... one with files to forget",
                  MoveRefused(delegate(SparseDisk d) { ChangeSuper(d, delegate(byte[] sb) { sb[0x66] |= 1; }); }) == off);
            Check("move: a storage with a fault: the start checks it", (MoveRefused(delegate(SparseDisk d) {
                byte[] b = d.Get(MoveStorage + 2048 + 0x18, 1);
                b[0] ^= 1;
                d.Put(MoveStorage + 2048 + 0x18, b); }) ?? "").Contains("has a fault"));
            Check("move: one that never started: a new installation is what it needs",
                  (MoveRefused(delegate(SparseDisk d) { ChangeText(d, MoveStorage, MoveFilms, "xplease_resize_me", ".please_resize_me"); }) ?? "").Contains("has not started yet"));
            Check("move: an update that was cut short: started first",
                  MoveRefused(delegate(SparseDisk d) { MoveRootName(d, ".hades-update-journal", "HADES-~1   "); }) == off);
            string repair = "Check and repair";
            Check("move: boot menus that are not those of LibreELEC Hades: checked and repaired first", (MoveRefused(delegate(SparseDisk d) {
                ChangeText(d, MoveSystem, MoveStorage, "disk=UUID=", "disk=uuid="); }) ?? "").Contains(repair));
            Check("move: ... a partition table that is not whole", (MoveRefused(delegate(SparseDisk d) { d.Put(1024 + 40, new byte[] { 1 }); }) ?? "").Contains(repair));
            Check("move: a space for films that was not ejected: opened and ejected first",
                  (MoveRefused(delegate(SparseDisk d) { d.Put(MoveFilms + 106, new byte[] { 2 }); }) ?? "").Contains("space for films"));

            FilmsOfAnInstall();
            LuksTests();
        }

        // An empty file at the top of the system partition: its long name goes before it, as Fat.cs reads it
        static void MoveRootName(SparseDisk d, string name, string shortName)
        {
            string why;
            Fat16 fat = Fat16.Open(delegate(long at, int n) { return d.Get(MoveSystem + at, n); }, MoveStorage - MoveSystem, out why);
            var root = (byte[])fat.Root.Clone();
            int e = 0;
            while (root[e] != 0) e += 32;
            LongName(name, shortName).CopyTo(root, e);
            d.Put(MoveSystem + fat.RootAt, root);
        }

        // A name of a FAT with its long one before it
        static byte[] LongName(string name, string shortName)
        {
            byte sum = 0;
            foreach (char c in shortName) sum = (byte)((sum << 7 | sum >> 1) + c);
            int parts = (name.Length + 12) / 13;
            var all = new byte[(parts + 1) * 32];
            int[] at = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            for (int part = parts, e = 0; part >= 1; --part, e += 32)
            {
                all[e] = (byte)(part | (part == parts ? 0x40 : 0));
                all[e + 11] = 0x0F;
                all[e + 13] = sum;
                for (int i = 0; i < 13; ++i)
                {
                    int k = (part - 1) * 13 + i;
                    int c = k < name.Length ? name[k] : k == name.Length ? 0 : 0xFFFF;
                    all[e + at[i]] = (byte)c;
                    all[e + at[i] + 1] = (byte)(c >> 8);
                }
            }
            Encoding.ASCII.GetBytes(shortName).CopyTo(all, parts * 32);
            all[parts * 32 + 11] = 0x20;
            return all;
        }

        static void FilmsOfAnInstall()
        {
            const long GiB = 1L << 30;
            Check("films: a drive of 8 GB has no room for them, one of 16 GB has", Films.Most(7750000000L) == 0 && Films.Most(16L * 1000 * 1000 * 1000) >= Films.FewestGB);
            Check("films: a quarter of the drive is offered for LibreELEC Hades, from 16 to 64 GB",
                  Films.Offered(31L * GiB) == 16 && Films.Offered(128 * GiB) == 32 && Films.Offered(4000 * GiB) == 64);
            Check("films: ... and the least on a drive of 16 GB", Films.Offered(16L * 1000 * 1000 * 1000) == Films.FewestGB);
            foreach (long hades in new[] { Films.HadesLeast - 1, 31 * GiB })
            {
                bool refused = false;
                try { new Films(31 * GiB, hades); }
                catch (InvalidOperationException) { refused = true; }
                Check("films: " + hades + " bytes for LibreELEC Hades of a drive of 31 GB: refused", refused);
            }
            long[] hideAt;
            byte[] img = MakeImage(4, true, out hideAt);
            ImagePlan plan;
            string path = Path.Combine(Path.GetTempPath(), "hades-films-" + Guid.NewGuid().ToString("N") + ".img");
            File.WriteAllBytes(path, img);
            try
            {
                plan = Engine.Plan(path, true, null, null);
                long size = 31 * GiB + 512 * 77;
                foreach (bool stopsShort in new[] { false, true })
                {
                    SparseDisk bare = OtherDisk(size), with = OtherDisk(size);
                    List<Patch> none = Engine.Patches(plan, false, true, null, false);
                    Engine.WriteWhole(plan, bare, size, none, null, null);
                    var films = new Films(size, 16 * GiB);
                    List<Patch> patches = films.Put(plan, none);
                    if (stopsShort)
                    {
                        // the power goes at each write: nothing to start from until the last one
                        int last = with.Writes, starts = 0, cuts = 0;
                        Engine.WriteWhole(plan, with, size, patches, null, null, films);
                        last = with.Writes;
                        for (int cut = 1; cut < last; ++cut)
                        {
                            SparseDisk to = OtherDisk(size);
                            to.CutAt = cut;
                            try { Engine.WriteWhole(plan, to, size, patches, null, null, films); }
                            catch (IOException) { ++cuts; }
                            if (DiskTable.Read(to.Get) != null) ++starts;
                        }
                        Check("films: the power goes at each of the " + last + " writes: no partition table until the last one", last > 3 && cuts == last - 1 && starts == 0);
                        continue;
                    }
                    WriteResult result = Engine.WriteWhole(plan, with, size, patches, null, null, films);
                    Check("films: what was written was read back", result.Verified);
                    List<TablePart> parts = DiskTable.Read(with.Get);
                    Check("films: the drive has the system, the storage up to 16 GB, and the films to the end", parts != null && parts.Count == 3 &&
                          parts[0].Start == plan.System.Start && parts[0].Size == plan.System.Size && parts[1].Start == plan.Storage.Start &&
                          parts[1].End == 16 * GiB && parts[2].Start == 16 * GiB && parts[2].End == (size - 33 * 512) / (1 << 20) * (1 << 20) &&
                          parts[2].Name == Films.Name && parts[2].Type == DiskTable.Data && parts[0].Own != parts[2].Own && parts[1].Flags == 0);
                    Check("films: it is told by its name, and the storage is not one", Films.Is(parts[2]) && !Films.Is(parts[1]) && !Films.Is(parts[0]));
                    Check("films: its copy of the partition table is at its end", Encoding.ASCII.GetString(with.Get(size / 512 * 512 - 512, 8)) == "EFI PART");
                    long a = plan.System.Start, n = plan.Storage.End - a;
                    Check("films: the system and the storage are those of an install without them", FatEdit.Same(with.Get(a, (int)n), bare.Get(a, (int)n)) &&
                          FatEdit.Same(with.Get(0, 446), bare.Get(0, 446)));
                    var exfat = new ExFatOnDisk(delegate(long at, int count) { return with.Get(parts[2].Start + at, count); }, parts[2].Size);
                    Check("films: their space is an empty exFAT", exfat.Used.Count == 1);
                    var flip = OtherDisk(size);
                    flip.FlipAt = 16 * GiB + 512;
                    Check("films: a drive that does not keep what is written there: seen", !Engine.WriteWhole(plan, flip, size, patches, null, null, films).Verified);
                }
            }
            finally { File.Delete(path); }
        }

        static DiskInfo MovesFrom()
        {
            PartitionInfo system, storage;
            DiskInfo d = HadesDisk(4, '\0', out system, out storage);
            d.Name = "Samsung T7";
            d.BusType = 7;
            d.HasHades = true;
            return d;
        }

        // Where the Hades of a drive can go, made up: 1 it is being read; 2 to two disks; 3 it was not turned off; 4 there is no other disk
        static Mover.Offer MadeOffer(int turn, DiskInfo[] to)
        {
            if (turn == 1) return null;
            var o = new Mover.Offer { Need = 5L << 30, Taken = 2900L << 20, Films = turn == 2 ? 12L << 30 : 0, Shares = turn == 4 };
            if (turn == 3) o.Refused = L.T("Start Hades with this drive, turn it off from its menu and come back: that way everything is saved.");
            if (turn == 2) o.Disks.AddRange(to);
            else o.Others.Add(new KeyValuePair<DiskInfo, string>(to[0], MovePlan.TooSmall(4L << 30, 5L << 30)));
            return o;
        }

        // Moving, and the space for films, from the window to what writes
        static void MoveInTheWindow(string directory)
        {
            string file = Path.Combine(directory, "films-window.img");
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), small = Make(6, "USB Flash Drive 8GB", 7, 7, 'Y'), has = MovesFrom(), ssd = Make(7, "Crucial MX500", 11, 465, 'Z');
            data.Disks.AddRange(new[] { stick, small, has, ssd });
            MainForm.Test = data;
            var asked = new List<string>();
            string question = "";
            bool answer = true;
            Operations.Asked = delegate(string what) { asked.Add(what); };
            var yes = new Timer { Interval = 40 };
            yes.Tick += delegate
            {
                foreach (Form f in Forms())
                {
                    var q = f as ConfirmForm;
                    if (q == null || !q.Visible) continue;
                    question = q.Said;
                    if (answer) q.AnswerYes(); else q.Close();
                }
            };
            yes.Start();
            Action go = delegate { Pump(delegate { return asked.Count > 0; }, 60); Pump(delegate { return true; }, 1); };
            try
            {
                SbSynth s = MakeSbImage(directory, Path.GetFileName(file), false, false, false, false, true, null, false, Gunzip(SettingsVectors.Storage1k));
                File.WriteAllText(file + ".sha256", Sha(s.Image, 0, s.Image.Length) + "  " + Path.GetFileName(file) + "\n");
                using (var form = new MainForm(file))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.SelectDisk(stick);
                    Check("films: the page is not made for who does not open it", !form.WasOpened(Page.Films) && !form.WasOpened(Page.Move));
                    form.PressGo();
                    go();
                    Check("films: with nothing chosen, nothing of it reaches what writes nor is said (" + string.Join("", asked.ToArray()) + ")",
                          asked.Count == 1 && !asked[0].Contains("for Hades") && !question.Contains("Films"));
                    form.HideDone();
                    form.SelectDisk(stick);
                    form.ShowOptions();
                    form.Go(Page.Films);
                    Check("films: its page is of the installing (the bar says so)", form.InstallIsHere);
                    form.FilmsWanted = true;
                    form.ShowInstall();
                    form.AnswersChanged();
                    Check("films: they are said on the panel (" + form.NoticeText + ")", form.NoticeText.Contains("16 GB for Hades, 13 GB for films"));
                    asked.Clear();
                    form.PressGo();
                    go();
                    Check("films: ... in the question, and they go to what writes (" + string.Join("", asked.ToArray()) + ")",
                          asked.Count == 1 && asked[0].EndsWith(", " + (16L << 30) + " bytes for Hades", StringComparison.Ordinal) && question.Contains("Films"));
                    form.HideDone();
                    form.SelectDisk(small);
                    asked.Clear();
                    Check("films: a drive with no room for them says so, and Hades goes on it all the same (" + form.NoticeText + ")",
                          form.GoReady && form.NoticeText.Contains("There is no room for a space for films"));
                    form.PressGo();
                    go();
                    Check("films: ... without them", asked.Count == 1 && !asked[0].Contains("for Hades"));
                    form.HideDone();
                    form.SelectDisk(has);
                    Pump(delegate { return form.UpdateReady; }, 60);
                    asked.Clear();
                    form.PressUpdate();
                    go();
                    Check("films: an update has nothing of them", asked.Count == 1 && !asked[0].Contains("for Hades"));
                    form.HideDone();

                    form.Go(Page.Tools);
                    ((ToolsPage)form.ToolShown).Choose(has);
                    data.Move = MadeOffer(2, new[] { stick, ssd });
                    form.Go(Page.Move);
                    var page = (MovePage)form.ToolShown;
                    Check("move: with no disk chosen, there is nothing to press", !MainForm.Press(page, L.T("Erase and move...")));
                    Check("move: a disk is chosen", page.Choose(ssd));
                    asked.Clear();
                    answer = false;
                    question = "";
                    MainForm.Press(page, L.T("Erase and move..."));
                    Pump(delegate { return question.Length > 0; }, 60);
                    Pump(delegate { return true; }, 1);
                    Check("move: the question says what is erased and where it comes from, and a no does nothing (" + question.Replace("\r\n", " | ") + ")",
                          asked.Count == 0 && question.Contains("Crucial MX500") && question.Contains("from Samsung T7, which is only read") && question.Contains("Films") && page.Visible);
                    answer = true;
                    MainForm.Press(page, L.T("Erase and move..."));
                    go();
                    Check("move: a yes moves that drive to that disk (" + string.Join("", asked.ToArray()) + ")", asked.Count == 1 && asked[0] == "move disk 4 -> disk 7");
                    form.HideDone();
                }
            }
            finally
            {
                yes.Stop();
                yes.Dispose();
                Operations.Asked = null;
                MainForm.Test = before;
                ImageFile.Release();
                File.Delete(file);
                File.Delete(file + ".sha256");
            }
        }

        // The two pages in every language: what is pressed has a name, and nothing said there sends anybody away
        static void MovePages()
        {
            string before = L.Language;
            MainForm.TestData was = MainForm.Test;
            var data = new MainForm.TestData();
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), has = MovesFrom(), ssd = Make(7, "Crucial MX500", 11, 465, 'Z');
            data.Disks.AddRange(new[] { stick, has, ssd });
            MainForm.Test = data;
            var unnamed = new List<string>();
            var said = new HashSet<string>();
            int named = 0;
            try
            {
                foreach (string code in L.Codes)
                {
                    L.Language = code;
                    using (var form = new MainForm(null))
                    {
                        form.Show();
                        Pump(delegate { return true; }, 1);
                        for (int turn = 0; turn < 7; ++turn)
                        {
                            if (turn == 6) form.SelectDisk(stick);
                            data.Move = turn == 0 || turn > 4 ? null : MadeOffer(turn, new[] { stick, ssd });
                            if (turn > 0 && turn < 5) form.Go(Page.Tools);
                            form.Go(turn == 0 || turn > 4 ? Page.Films : Page.Move);
                            Control page = form.ToolShown;
                            var move = page as MovePage;
                            for (int chosen = 0; chosen < (turn == 2 ? 2 : 1); ++chosen)
                            {
                                if (chosen > 0) move.Choose(ssd);
                                for (Control c = page.GetNextControl(page, true); c != null; c = page.GetNextControl(c, true))
                                {
                                    if (!c.Visible || !(c is ButtonBase || c is ListControl || c is LinkLabel || c is TextBoxBase)) continue;
                                    if (string.IsNullOrEmpty((c.AccessibilityObject.Name ?? "").Trim())) unnamed.Add(code + ": " + c.GetType().Name + " at " + c.Bounds);
                                    else ++named;
                                }
                                if (code == "en") Texts(page, said);
                            }
                        }
                    }
                }
            }
            finally { L.Language = before; MainForm.Test = was; }
            Check("move and films: everything that is pressed has a name for a screen reader (" + named + ")" +
                  (unnamed.Count > 0 ? "; NOT: " + string.Join("; ", unnamed.ToArray()) : ""), unnamed.Count == 0 && named > 20 * L.Codes.Length);
            Check("... and where the drive has other partitions, that they stay there is said", said.Any(delegate(string x) { return x.Contains("What else is on that disk stays there."); }));
            string[] away = said.Where(SendsAway).ToArray();
            Check("... and no word of them sends anybody away (" + said.Count + " texts)" + (away.Length > 0 ? ": " + string.Join(" / ", away) : ""), away.Length == 0 && said.Count > 20);
        }

        static void CaptureMove(string directory)
        {
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), has = MovesFrom(), ssd = Make(7, "Crucial MX500", 11, 465, 'Z');
            data.Disks.AddRange(new[] { stick, has, ssd });
            MainForm.Test = data;
            string file = Path.Combine(directory, "LibreELEC-Hades-test.img");
            try
            {
                SbSynth s = MakeSbImage(directory, Path.GetFileName(file), false, false, false, false, true, null, false, Gunzip(SettingsVectors.Storage4k));
                File.WriteAllText(file + ".sha256", Sha(s.Image, 0, s.Image.Length) + "  " + Path.GetFileName(file) + "\n");
                using (var form = new MainForm(file))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 180);
                    form.SelectDisk(stick);
                    form.ShowOptions();
                    form.Go(Page.Films);
                    Save(form, Path.Combine(directory, "62-films.png"));
                    form.FilmsWanted = true;
                    form.ShowOptions();
                    form.Go(Page.Films);
                    Save(form, Path.Combine(directory, "63-films-chosen.png"));
                    form.ShowOptions();
                    Save(form, Path.Combine(directory, "64-options-films.png"));
                    form.ShowInstall();
                    Pump(delegate { return form.GoReady; }, 60);
                    Save(form, Path.Combine(directory, "65-install-films.png"));
                    using (ConfirmForm ask = MainForm.AskErase(stick, "", 13L << 30))
                    {
                        ask.Show();
                        Save(ask, Path.Combine(directory, "66-ask-films.png"));
                    }
                    form.Go(Page.Tools);
                    ((ToolsPage)form.ToolShown).Choose(has);
                    Save(form, Path.Combine(directory, "67-tools-move.png"));
                    foreach (int turn in new[] { 1, 2, 3, 4 })
                    {
                        data.Move = MadeOffer(turn, new[] { stick, ssd });
                        form.Go(Page.Tools);
                        form.Go(Page.Move);
                        Save(form, Path.Combine(directory, new[] { "68-move-looking", "69-move", "70-move-turn-off-first", "71-move-no-disk" }[turn - 1] + ".png"));
                        if (turn != 2) continue;
                        ((MovePage)form.ToolShown).Choose(ssd);
                        Save(form, Path.Combine(directory, "72-move-chosen.png"));
                    }
                    using (ConfirmForm ask = MainForm.AskMove(has, ssd))
                    {
                        ask.Show();
                        Save(ask, Path.Combine(directory, "73-ask-move.png"));
                    }
                    using (ConfirmForm ask = MainForm.AskHold(has, true))
                    {
                        ask.Show();
                        Save(ask, Path.Combine(directory, "74-ask-hold.png"));
                    }
                    form.ShowDone(ssd, Place.Internal, false, null, null, null, new Mover.Result { Bytes = 2900L << 20, Grows = true, Known = false });
                    Save(form, Path.Combine(directory, "75-moved.png"));
                    form.HideDone();
                }
            }
            finally
            {
                MainForm.Test = before;
                ImageFile.Release();
                foreach (string f in new[] { file, file + ".sha256" }) File.Delete(f);
            }
        }
    }

    // On virtual disks (--vhd-test): a space for films as Windows sees it, and the LibreELEC Hades of that disk moved to another one
    static partial class VhdTest
    {
        // The letter that Windows gives the space for films of a disk, once it does
        static char FilmsLetter(Func<DiskInfo> disk)
        {
            for (int i = 0; i < 20; ++i, System.Threading.Thread.Sleep(1000))
                foreach (PartitionInfo p in disk().Partitions)
                    if (p.Letter != '\0' && Disks.Volume(p.Letter).Label == Films.Label) return p.Letter;
            return '\0';
        }

        // LibreELEC Hades is not moved before its first start: the mark of a storage that never started is renamed, on the disk itself
        static bool AsIfStarted(DiskInfo d, PartitionInfo storage)
        {
            byte[] mark = Encoding.ASCII.GetBytes(".please_resize_me"), data = new byte[32 << 20];
            using (FileStream f = Native.OpenPartition(d.Number, storage.Number, storage.Offset, storage.Size))
            {
                ReadFull(f, data, data.Length);
                for (int at = 8; at + mark.Length <= data.Length; ++at)
                {
                    // (an entry of a folder of ext4: the length of the name and its kind go before the name)
                    if (data[at] != mark[0] || data[at - 2] != mark.Length || data[at - 1] != 1) continue;
                    int k = 0;
                    while (k < mark.Length && data[at + k] == mark[k]) ++k;
                    if (k < mark.Length) continue;
                    data[at] = (byte)'x';
                    int sector = at / 4096 * 4096;
                    f.Seek(sector, SeekOrigin.Begin);
                    f.Write(data, sector, 4096);
                    f.Flush();
                    return true;
                }
            }
            return false;
        }

        static void Moves(string directory, ImagePlan plan, Action<string, bool> check, Action<string> say)
        {
            string other = Path.Combine(directory, "hades-prueba-2.vhd");
            bool attached = false;
            try
            {
                const long hades = Films.HadesLeast;
                Operations.InstallWhole(Find(), plan, Place.Usb, false, Quiet, null, null, null, hades);
                DiskInfo from = Find();
                PartitionInfo system, storage;
                bool has = Disks.FindHades(from, out system, out storage);
                check("films: the disk has three partitions, and LibreELEC Hades is seen as one", has && from.Partitions.Count == 3 && storage.End == hades);
                char there = FilmsLetter(Find);
                check("films: Windows opens their space, in exFAT and empty (" + there + ":)", there != '\0' && Disks.Volume(there).FileSystem == "exFAT" &&
                      new DriveInfo(there.ToString()).AvailableFreeSpace > from.Size - hades - (256L << 20));
                if (!has || there == '\0') return;
                string folder = there + ":\\Films of the test";
                Directory.CreateDirectory(folder);
                var random = new Random(11);
                for (int i = 0; i < 6; ++i)
                {
                    var data = new byte[(3 << 20) + 1000 * i];
                    random.NextBytes(data);
                    File.WriteAllBytes(Path.Combine(folder, "película " + i + ".mkv"), data);
                }
                string films = FilesHash(folder);
                string said = "";
                Make(other, "OTRO", '\0');
                attached = true;
                DiskInfo to = FindFile(other);
                string before = Print(to);
                try { Mover.Run(Find(), to, Quiet); }
                catch (MoveException e) { said = e.Message; }
                check("move: before its first start it is not moved, and the other disk is as it was (" + said + ")", said.Length > 0 && Print(FindFile(other)) == before);
                check("move: (the mark of the first start is taken away)", AsIfStarted(from, storage));
                said = "";
                using (Microsoft.Win32.SafeHandles.SafeFileHandle held = Native.OpenFolder(folder))
                {
                    try { Mover.Run(Find(), to, Quiet); }
                    catch (PartitionInUseException e) { said = e.Message; }
                    check("move: a program has a folder of its space for films open: it is asked, and the other disk is as it was (" + said + ")",
                          said.Length > 0 && Print(FindFile(other)) == before);
                    Mover.Run(Find(), to, Quiet, true);
                }
                Action<string> moved = delegate(string how)
                {
                    DiskInfo now = FindFile(other);
                    PartitionInfo s, t;
                    string why = "";
                    check("move, " + how + ": the other disk has LibreELEC Hades, whose menus start it, and its space for films (" + why + ")",
                          Disks.FindHades(now, out s, out t) && now.Partitions.Count == 3 && Disks.OneHades(now.Number, s, t, out why));
                    char here = FilmsLetter(delegate { return FindFile(other); });
                    check("move, " + how + ": the films are the same (" + here + ":)", here != '\0' && here != there && FilesHash(here + folder.Substring(1)) == films);
                    char still = FilmsLetter(Find);
                    check("move, " + how + ": the first disk has its LibreELEC Hades and its films as they were", still != '\0' &&
                          FilesHash(still + folder.Substring(1)) == films && Table(Find()) == Table(from));
                };
                moved("taking the drive from the program");
                Mover.Run(Find(), FindFile(other), Quiet);
                moved("with nothing open");
            }
            catch (Exception e)
            {
                check("films and moving end without an exception: " + e, false);
            }
            finally
            {
                try
                {
                    if (attached) DiskPartFile(other, "detach vdisk\r\n");
                    if (File.Exists(other)) File.Delete(other);
                }
                catch (Exception e) { check("the second virtual disk could not be removed: " + e.Message, false); }
            }
        }
    }
}
