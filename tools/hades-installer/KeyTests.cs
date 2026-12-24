// LibreELEC Hades installer for Windows: the tests of the code for one phone (part of --selftest), and the screenshots of its page. Every code
// here is made up. What it writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        // (those of phone_key_test.py)
        const string KeyFirst = "Lib-reELEC_Hades012345", KeySecond = "zYxWvUtSrQpOnMlKjIhGfE", KeyFolder = "HADES-~1TXT";
        static readonly DateTime KeyNow = new DateTime(2026, 12, 22, 5, 6, 7);

        static void PhoneKeys(string directory)
        {
            QrCodes();
            KeyLetters();
            KeyWrites();
            KeyCuts();
            KeyRefusals();
            KeyDrives();
            KeyInTheWindow(directory);
            KeyPages();
        }

        // The texts of qr_texts of phone_key_test.py, against what the encoder of Kodi gave
        static void QrCodes()
        {
            var texts = new List<byte[]>();
            foreach (string name in new[] { "libreelec", "tv", new string('a', 63) }) texts.Add(Encoding.ASCII.GetBytes(PhoneKey.Address(name, KeyFirst)));
            texts.Add(new byte[0]);
            for (int version = 1; version <= 25; ++version)
            {
                var b = new byte[Qr.Capacity(version)];
                uint x = (uint)version;
                for (int i = 0; i < b.Length; ++i) { x = x * 1664525 + 1013904223; b[i] = (byte)(x >> 24); }
                texts.Add(b);
            }
            byte[] all = Gunzip(KeyVectors.Codes);
            int at = 0, wrong = 0;
            for (int i = 0; i < texts.Count; ++i)
            {
                Qr q = Qr.Of(texts[i]);
                if (i >= 4 && q.Version != i - 3) ++wrong;
                for (int m = 0; m < q.Size * q.Size; ++m) if (q.At(m % q.Size, m / q.Size) != ((all[at + m / 8] >> (7 - m % 8) & 1) != 0)) ++wrong;
                at += (q.Size * q.Size + 7) / 8;
            }
            Check("qr: the " + texts.Count + " codes, of versions 1 to 25, are those of Kodi, module by module (" + wrong + " that are not)", wrong == 0 && at == all.Length);
            Check("qr: a text that does not fit has no code", Qr.Of(new byte[Qr.Capacity(25) + 1]) == null);
        }

        static void KeyLetters()
        {
            var made = new HashSet<string>();
            bool good = true;
            for (int i = 0; i < 2000; ++i) { string k = PhoneKey.Make(); good &= PhoneKey.Good(k) && made.Add(k); }
            Check("key: 2000 of them, each one different and as Hades wants it", good);
            var bytes = new byte[16];
            for (int i = 0; i < 16; ++i) bytes[i] = (byte)(255 - 9 * i);
            Check("key: 16 bytes as the 22 letters that an address takes", PhoneKey.Spelled(bytes) == Convert.ToBase64String(bytes).Substring(0, 22).Replace('+', '-').Replace('/', '_') &&
                  PhoneKey.Spelled(bytes).IndexOfAny("+/=".ToCharArray()) < 0);
            Check("key: one with few letters that differ, short, long, or with another letter is none", !PhoneKey.Good("aaaaaaaaaaaaabcdefghi") && !PhoneKey.Good("abababababcdefghabcdab") &&
                  !PhoneKey.Good(KeyFirst.Substring(1)) && !PhoneKey.Good(KeyFirst + "a") && !PhoneKey.Good(KeyFirst.Substring(1) + "+") && !PhoneKey.Good(KeyFirst.Substring(1) + "\n") &&
                  Throws(delegate { PhoneKey.Text("aaaaaaaaaaaaaaaaaaaaaa"); }));
            Check("key: the file is always as long, in one sector, and Hades finds the code in it", PhoneKey.Text(KeyFirst).Length == PhoneKey.Text(KeySecond).Length &&
                  PhoneKey.Text(KeyFirst).Length < 512 && PhoneKey.In(PhoneKey.Text(KeyFirst)) == KeyFirst);
            // (the files of phone_key_test.py, where the init of the image says what it finds in each)
            string few = "key=aaaaaaaaaaaaaaaaaaaaaa\n";
            string[] files = { "key=" + KeyFirst, "KEY = " + KeyFirst + " ", "\uFEFFkey=" + KeyFirst + "\r\n", "\t key\t=\t" + KeyFirst + "\t\r\n", "#key=" + KeyFirst + "\n",
                               ";key=" + KeyFirst + "\nkey=" + KeySecond + "\n", "key=" + KeyFirst + "x\n", "my key=" + KeyFirst + "\n", few, few + "key=" + KeyFirst + "\n", "", "key=\n",
                               new string(' ', 4090) + "key=" + KeyFirst + "\n", "\n\nkey=" + KeyFirst + "\nkey=" + KeySecond + "\n", "key=" + KeyFirst + " # mine\n" };
            string[] found = { KeyFirst, KeyFirst, KeyFirst, KeyFirst, null, KeySecond, null, null, null, null, null, null, null, KeyFirst, null };
            int same = 0;
            foreach (Encoding coding in new Encoding[] { new UTF8Encoding(false), Encoding.Unicode, Encoding.BigEndianUnicode })
                for (int i = 0; i < files.Length; ++i) if (PhoneKey.In(coding.GetBytes(files[i])) == found[i]) ++same;
            Check("key: in the files of every editor it finds what Hades finds (" + same + " of 45)", same == 45);
        }

        // A partition that takes whole sectors only, writes down where they go, and stops, or loses them, after some
        sealed class KeyDisk : Stream
        {
            public readonly byte[] P;
            public readonly List<long> Writes = new List<long>();
            public int Flushed, StopsAt = int.MaxValue, LosesFrom = int.MaxValue;
            long at;
            public KeyDisk(byte[] p) { P = (byte[])p.Clone(); }
            public override bool CanRead { get { return true; } }
            public override bool CanSeek { get { return true; } }
            public override bool CanWrite { get { return true; } }
            public override long Length { get { throw new IOException("the parameter is incorrect"); } }
            public override long Position { get { return at; } set { at = value; } }
            public override long Seek(long offset, SeekOrigin origin) { if (origin != SeekOrigin.Begin) throw new IOException("the parameter is incorrect"); return at = offset; }
            public override void SetLength(long value) { throw new NotSupportedException(); }
            public override void Flush() { ++Flushed; }
            public override int Read(byte[] buffer, int offset, int count)
            {
                if (at % S != 0 || count % S != 0) throw new IOException("the parameter is incorrect");
                int n = (int)Math.Min(count, P.Length - at);
                Buffer.BlockCopy(P, (int)at, buffer, offset, n);
                at += n;
                return n;
            }
            public override void Write(byte[] buffer, int offset, int count)
            {
                if (at % S != 0 || count != S) throw new IOException("the parameter is incorrect");
                if (Writes.Count >= StopsAt) throw new IOException("the drive is gone");
                if (Writes.Count < LosesFrom) Buffer.BlockCopy(buffer, offset, P, (int)at, count);
                Writes.Add(at);
                at += count;
            }
            public int Do(string letters) { return KeyJob.On(this, P.Length, letters, KeyNow, Flush); }
            public Func<long, int, byte[]> Reader { get { return delegate(long o, int n) { var b = new byte[n]; Buffer.BlockCopy(P, (int)o, b, 0, n); return b; }; } }
            public Fat16 Fat { get { string why; return Fat16.Open(Reader, P.Length, out why); } }
            public string Code { get { return KeyChange.Has(Fat, SbDir.List(Fat.Root)); } }
        }

        // Each file of the root but those of a code, with its bytes; "?" where its chain is not whole
        static string KeyOthers(byte[] partition)
        {
            Fat16 fat = new KeyDisk(partition).Fat;
            var said = new StringBuilder();
            foreach (DirEnt e in SbDir.List(fat.Root))
            {
                if (e.Name.StartsWith("hades-key.txt", StringComparison.Ordinal)) continue;
                List<int> chain = fat.Chain(e.First, fat.Clusters);
                said.Append(e.Name + " " + e.Size + " ");
                if (chain == null) { said.Append("?;"); continue; }
                foreach (int c in chain) { byte[] b = fat.Cluster(c); said.Append(Sha(b, 0, b.Length)); }
                said.Append(';');
            }
            return said.ToString();
        }

        // How many clusters no file of the root has and are not free; -1: the two FATs differ
        static int KeyLost(byte[] partition)
        {
            Fat16 fat = new KeyDisk(partition).Fat;
            var had = new HashSet<int>();
            foreach (DirEnt e in SbDir.List(fat.Root)) had.UnionWith(fat.Chain(e.First, fat.Clusters) ?? new List<int>());
            int lost = 0;
            for (int c = 2; c < fat.Clusters + 2; ++c)
            {
                int a = Fat16.U16(partition, (int)fat.FatAt + 2 * c), b = Fat16.U16(partition, (int)fat.FatAt + fat.FatSectors * S + 2 * c);
                if (a != b) return -1;
                if (a != 0 && !had.Contains(c)) ++lost;
            }
            return lost;
        }

        static readonly string[] keyCases = { "a drive with no code", "another one in its place", "taken off", "files made by hand", "... taken off", "after one that was cut short" };

        // The partition before each case of phone_key_test.py, and the code that goes in it (null: it is taken off)
        static List<KeyValuePair<byte[], string>> KeyCases()
        {
            byte[] boot = Gunzip(KeyVectors.Boot), used = Gunzip(KeyVectors.BootUsed);
            var one = new KeyDisk(boot);
            one.Do(KeyFirst);
            var two = new KeyDisk(one.P);
            two.Do(KeySecond);
            var cut = new KeyDisk(boot) { StopsAt = 2 };
            Throws(delegate { cut.Do(KeyFirst); });
            return new List<KeyValuePair<byte[], string>>
            {
                new KeyValuePair<byte[], string>(boot, KeyFirst), new KeyValuePair<byte[], string>(one.P, KeySecond), new KeyValuePair<byte[], string>(two.P, null),
                new KeyValuePair<byte[], string>(used, KeySecond), new KeyValuePair<byte[], string>(used, null), new KeyValuePair<byte[], string>(cut.P, KeySecond)
            };
        }

        // What it writes: the same steps as the installer for Linux, and nothing else of the partition
        static void KeyWrites()
        {
            var said = new List<string>();
            int n = 0;
            foreach (KeyValuePair<byte[], string> c in KeyCases())
            {
                var disk = new KeyDisk(c.Key);
                List<Patch> steps = KeyChange.Of(disk.Reader, disk.P.Length, c.Value, KeyNow);
                var all = new MemoryStream();
                foreach (Patch p in steps) { all.Write(BitConverter.GetBytes(p.Offset), 0, 8); all.Write(p.Bytes, 0, p.Bytes.Length); }
                said.Add(steps.Count + " " + Sha(all.ToArray(), 0, (int)all.Length));
                int writes = disk.Do(c.Value);
                var changed = new HashSet<long>();
                for (int i = 0; i < disk.P.Length; ++i) if (disk.P[i] != c.Key[i]) changed.Add(i / S * S);
                string what = "key: " + keyCases[n++];
                Check(what + ": " + writes + " sectors, each flushed, and no other byte of the partition changes", writes == steps.Count && disk.Writes.Count == writes &&
                      disk.Flushed == writes && changed.IsSubsetOf(disk.Writes) && changed.Count > 0);
                Check(what + ": ... Hades finds that code, the other files are the same, and no space is lost",
                      disk.Code == c.Value && KeyOthers(disk.P) == KeyOthers(c.Key) && KeyOthers(disk.P).Contains("SYSTEM") && KeyLost(disk.P) == 0);
                string text = Encoding.GetEncoding(28591).GetString(disk.P);
                Check(what + ": ... and no letters of another one are left anywhere", !text.Contains(c.Value == KeyFirst ? KeySecond : KeyFirst) && !text.Contains("0123456789abcdefGHIJKL") &&
                      (c.Value != null || !text.Contains(KeySecond)));
            }
            Check("key: the same bytes in the same order as the installer for Linux", string.Join("|", said.ToArray()).ToLowerInvariant() == KeyVectors.Steps);
        }

        // The drive goes at each write of each case: what is there is whole, and doing it again puts it right
        static void KeyCuts()
        {
            int cuts = 0, n = 0;
            foreach (KeyValuePair<byte[], string> c in KeyCases())
            {
                var whole = new KeyDisk(c.Key);
                string before = whole.Code, others = KeyOthers(c.Key), wrong = "";
                int writes = whole.Do(c.Value);
                for (int at = 0; at < writes; ++at, ++cuts)
                {
                    var disk = new KeyDisk(c.Key) { StopsAt = at };
                    bool said = false;
                    try { disk.Do(c.Value); }
                    catch (IOException) { said = true; }
                    if (!said) wrong += " " + at + ": nothing said;";
                    if (disk.Fat == null || KeyOthers(disk.P) != others) { wrong += " " + at + ": another file;"; continue; }
                    foreach (DirEnt e in SbDir.List(disk.Fat.Root)) if (disk.Fat.Chain(e.First, disk.Fat.Clusters) == null) wrong += " " + at + ": " + e.Name + " is not whole;";
                    // (of two files made by hand the second one goes first, and then the first one is what Hades takes)
                    string now = disk.Code;
                    if (now != before && now != c.Value && now != null && n < 3) wrong += " " + at + ": another code;";
                    disk.StopsAt = int.MaxValue;
                    disk.Do(c.Value);
                    int lost = KeyLost(disk.P);
                    if (disk.Code != c.Value || KeyOthers(disk.P) != others || lost < 0 || lost > (n == 3 || n == 4 ? 2 : 1)) wrong += " " + at + ": again: " + (disk.Code ?? "none") + ", " + lost + " lost;";
                }
                Check("key: " + keyCases[n++] + ": cut at each of its " + writes + " writes, the partition is whole, and again it is done" + (wrong.Length > 0 ? "; NOT:" + wrong : ""), wrong == "");
            }
            Check("key: (" + cuts + " cuts)", cuts > 30);
            var loses = new KeyDisk(Gunzip(KeyVectors.Boot)) { LosesFrom = 3 };
            string message = "";
            try { loses.Do(KeyFirst); }
            catch (IOException e) { message = e.Message; }
            Check("key: a drive that does not keep what is written: it is said (" + message + ")", message.Contains("read back"));
        }

        // Where it does not go in: why, what puts it right, and nothing written
        static void KeyRefusals()
        {
            byte[] boot = Gunzip(KeyVectors.Boot), used = Gunzip(KeyVectors.BootUsed);
            Fat16 fat = new KeyDisk(boot).Fat;
            int root = (int)fat.RootAt, table = (int)fat.FatAt, size = fat.FatSectors * S;
            Action<string, byte[], string, KeyCannotException.Kind, Action<byte[]>> no = delegate(string what, byte[] from, string letters, KeyCannotException.Kind way, Action<byte[]> change)
            {
                var disk = new KeyDisk(from);
                change(disk.P);
                KeyCannotException why = null;
                try { disk.Do(letters); }
                catch (KeyCannotException e) { why = e; }
                Check("key: " + what + ": nothing is written, and what puts it right is said: " + (why == null ? "" : why.Way + ": " + why.Message),
                      why != null && why.Way == way && disk.Writes.Count == 0 && why.Message.Length > 40);
            };
            // (VERSION.TXT is the second file of the partition: the label and SYSTEM go before)
            Action<byte[]> old = delegate(byte[] p) { p[root + 2 * 32] = (byte)'X'; };
            no("a Hades that does not say its version", boot, KeyFirst, KeyCannotException.Kind.Update, old);
            no("... that says the version of another one", boot, KeyFirst, KeyCannotException.Kind.Update,
               delegate(byte[] p) { p[(int)fat.ClusterAt(SbDir.Find(SbDir.List(fat.Root), "SYSTEM").First)] ^= 1; });
            no("a partition with no room", boot, KeyFirst, KeyCannotException.Kind.Update, delegate(byte[] p)
            {
                for (int copy = 0; copy < 2; ++copy) for (int i = 2; i < fat.Clusters + 2; ++i) if (Fat16.U16(p, table + copy * size + 2 * i) == 0) p[table + copy * size + 2 * i] = p[table + copy * size + 2 * i + 1] = 0xFF;
            });
            no("a root folder with no room", boot, KeyFirst, KeyCannotException.Kind.Update, delegate(byte[] p)
            {
                for (int i = 15; i < 63; ++i) Entry(p, root, i, "FILE" + i.ToString("0000") + "TXT", 0x20);
            });
            no("a partition with no boot sector", boot, KeyFirst, KeyCannotException.Kind.Repair, delegate(byte[] p) { p[510] = 0; });
            no("a file whose space is not whole", used, KeySecond, KeyCannotException.Kind.Repair, delegate(byte[] p)
            {
                int first = SbDir.Find(SbDir.List(new KeyDisk(p).Fat.Root), PhoneKey.File).First;
                p[table + 2 * first] = p[table + 2 * first + 1] = 0;
            });
            no("a folder with its name", boot, KeyFirst, KeyCannotException.Kind.Name, delegate(byte[] p) { LongEntry(p, root, 15, PhoneKey.File, KeyFolder); p[root + 16 * 32 + 11] = 0x10; });
            var off = new KeyDisk(used);
            old(off.P);
            off.P[root + 2 * 32] = used[root + 2 * 32];
            int at = SbDir.Find(SbDir.List(off.Fat.Root), "VERSION.TXT").Offset;
            off.P[root + at] = (byte)'X';
            off.Do(null);
            Check("key: ... but the one that is there is taken off any of them", off.Code == null && off.Writes.Count > 0);
            // (a short name that another file has: the next number)
            var taken = new KeyDisk(boot);
            Entry(taken.P, root, 15, KeyFolder, 0x20);
            Buffer.BlockCopy(new byte[] { 0, 0, 0, 0, 0, 0 }, 0, taken.P, root + 15 * 32 + 26, 6);
            taken.Do(KeyFirst);
            Check("key: its short name is one that no other file has", taken.Code == KeyFirst && Encoding.ASCII.GetString(taken.P).Contains("HADES-~2TXT"));
        }

        // What the page says of a drive
        static void KeyDrives()
        {
            byte[] boot = Gunzip(KeyVectors.Boot), used = Gunzip(KeyVectors.BootUsed), storage = Gunzip(KeyVectors.Storage), first = Gunzip(KeyVectors.StorageFirst);
            Func<byte[], byte[], KeyDrive> of = delegate(byte[] b, byte[] s) { return KeyDrive.Of(new KeyDisk(b), b.Length, new KeyDisk(s), s.Length); };
            KeyDrive k = of(boot, storage);
            Check("key: a drive says its version, its name in the network, that it has no code and that it has started",
                  k.Version == "3.0" && k.Knows && k.Host == "salon-tv" && !k.Waiting && !k.FirstStart);
            Check("key: ... that a code waits", of(used, storage).Waiting);
            byte[] start = (byte[])boot.Clone();
            int at = (int)new KeyDisk(boot).Fat.RootAt + SbDir.Find(SbDir.List(new KeyDisk(boot).Fat.Root), "A.TXT").Offset;
            Encoding.ASCII.GetBytes("FIRSTRUNTXT").CopyTo(start, at);
            k = of(start, first);
            Check("key: ... that it has not started yet, and the name that was left ready for it", k.FirstStart && k.Host == "cine");
            Check("key: ... and one that has started is not called as that", of(boot, first).Host == "libreelec");
            byte[] odd = (byte[])storage.Clone();
            byte[] name = Encoding.ASCII.GetBytes("salon-tv.casa");
            for (int i = 0; i + name.Length < odd.Length; ++i)
            {
                int same = 0;
                while (same < name.Length && odd[i + same] == name[same]) ++same;
                if (same == name.Length) odd[i + 5] = (byte)'/';
            }
            Check("key: a name that no network takes, and a storage that cannot be read: the one that every Hades starts with",
                  of(boot, odd).Host == "libreelec" && of(boot, new byte[1 << 20]).Host == "libreelec");
            bool said = false;
            try { of(new byte[1 << 20], storage); }
            catch (InvalidDataException) { said = true; }
            Check("key: a boot partition that cannot be read is said", said);
        }

        static KeyDrive MadeKeyDrive(bool waiting = false, string version = "3.0", bool first = false)
        {
            return new KeyDrive { Version = version, Waiting = waiting, FirstStart = first, Host = "libreelec" };
        }

        // What is on show in the page of the code
        static string KeySays(MainForm form)
        {
            var said = new HashSet<string>();
            Texts(form.ToolShown, said);
            return string.Join(" | ", said.ToArray());
        }

        static void KeyInTheWindow(string directory)
        {
            MainForm.TestData before = MainForm.Test;
            string language = L.Language, folder = Path.Combine(directory, "key-log");
            Directory.CreateDirectory(folder);
            L.Language = "en";
            var data = new MainForm.TestData { Key = MadeKeyDrive(), KeyLetters = KeyFirst };
            DiskInfo has = MovesFrom();
            data.Disks.AddRange(new[] { Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), has });
            MainForm.Test = data;
            var asked = new List<string>();
            string question = "";
            bool answer = false, inUse = true;
            var hold = new System.Threading.ManualResetEvent(true);
            data.KeyWork = delegate(string letters, bool take)
            {
                hold.WaitOne(20000);
                asked.Add((letters ?? "off") + (take ? ", taking it" : ""));
                if (inUse && !take) throw new PartitionInUseException("a program has it open");
            };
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
            Action<int> until = delegate(int n) { Pump(delegate { return asked.Count >= n; }, 30); Pump(delegate { return true; }, 1); };
            try
            {
                Log.Open(folder);
                using (var form = new MainForm(null))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    form.Go(Page.Tools);
                    form.ChooseInTools(has);
                    form.PressInTool("The TV shows nothing");
                    Check("key: the page of the tools leads to its page, and nothing is done until it is asked for", form.ToolShown is KeyPage && asked.Count == 0 && KeySays(form).Contains("Make the code"));
                    form.PressInTool("Make the code");
                    until(1);
                    Check("key: a program has the partition open: it is asked, with the disk and its serial number, and a no leaves it as it is (" + question.Replace("\r\n", " | ") + ")",
                          asked.Count == 1 && asked[0] == KeyFirst && question.Contains("Nothing has been written") && question.Contains(MainForm.SerialLine(has)) &&
                          KeySays(form).Contains("Try again") && !KeySays(form).Contains(KeyFirst));
                    answer = true;
                    form.PressInTool("Try again");
                    until(3);
                    string said = KeySays(form);
                    Check("key: ... and a yes takes it", asked.Count == 3 && asked[2] == KeyFirst + ", taking it");
                    Check("key: the code is on show, with its address and what to do", said.Contains(PhoneKey.Address("libreelec", KeyFirst)) && said.Contains("Read the code with the camera") &&
                          said.Contains("Start Hades with this drive") && said.Contains("Wait two minutes") && !said.Contains("Make the code"));
                    form.DevicesChangedForTest();
                    Pump(delegate { return true; }, 1);
                    Check("key: a drive that is taken out does not take the code off the screen", KeySays(form).Contains(KeyFirst));
                    data.Key = MadeKeyDrive();
                    form.Go(Page.Tools);
                    form.Go(Page.Key);
                    Pump(delegate { return true; }, 1);
                    Check("key: once the page is left, its letters are nowhere in it", !KeySays(form).Contains(KeyFirst) && KeySays(form).Contains("Make the code"));

                    data.Key = MadeKeyDrive(true);
                    inUse = false;
                    asked.Clear();
                    form.Go(Page.Tools);
                    form.Go(Page.Key);
                    Pump(delegate { return true; }, 1);
                    said = KeySays(form);
                    Check("key: a code that waits is said, and there is another one or none", said.Contains("This drive has a code already") && said.Contains("Make another code") && said.Contains("Remove the code"));
                    hold.Reset();
                    form.PressInTool("Remove the code");
                    form.Go(Page.Tools);
                    Check("key: while it writes, the page stays", form.ToolShown is KeyPage && KeySays(form).Contains("Writing on the drive"));
                    inUse = true;
                    answer = false;
                    hold.Set();
                    until(1);
                    inUse = false;
                    Check("key: ... and to try again is to take it off", KeySays(form).Contains("Try again") && form.PressInTool("Try again"));
                    until(2);
                    Check("key: ... it is taken off, and said", asked.Count == 2 && asked[1] == "off" && KeySays(form).Contains("The code was removed"));

                    data.Key = MadeKeyDrive(false, null);
                    asked.Clear();
                    form.Go(Page.Tools);
                    form.Go(Page.Key);
                    Pump(delegate { return true; }, 1);
                    said = KeySays(form);
                    Check("key: a Hades of before the code: its update is offered, and nothing is written", said.Contains("Update this Hades first") && !said.Contains("Make the code") &&
                          form.PressInTool("Update") && asked.Count == 0 && form.InstallIsHere);
                }
            }
            finally
            {
                Log.Close();
                hold.Set();
                yes.Stop();
                yes.Dispose();
                MainForm.Test = before;
                L.Language = language;
            }
            string log = File.ReadAllText(Path.Combine(folder, Log.Name));
            Check("key: the log says that it was in use, and no letter of the code", log.Contains("the partition is in use") && !log.Contains(KeyFirst) && !log.Contains(KeyFirst.Substring(0, 8)));
        }

        // What the page shows at each turn: 0 it is reading, 1 no code, 2 one waits, 3 a Hades of before, 4 the code, on a USB drive, 5 ... inside the PC and never started,
        // 6 it was taken off, 7 to 10 why it could not
        static void KeyTurn(MainForm form, MainForm.TestData data, int turn, DiskInfo usb, DiskInfo inside)
        {
            data.Key = turn == 0 ? null : MadeKeyDrive(turn == 2 || turn == 6, turn == 3 ? null : "3.0", turn == 5);
            data.KeyLetters = KeyFirst;
            data.KeyWork = delegate
            {
                if (turn == 7) throw KeyCannotException.Full();
                if (turn == 8) throw KeyCannotException.Broken("made up");
                if (turn == 9) throw KeyCannotException.Taken();
                if (turn == 10) throw new IOException(L.T("What was read back is not what was written: the drive may be failing."));
            };
            form.Go(Page.Tools);
            form.ChooseInTools(turn == 5 ? inside : usb);
            form.Go(Page.Key);
            Pump(delegate { return true; }, 1);
            if (turn < 4) return;
            bool done = false;
            MainForm.Press(form.ToolShown, turn == 6 ? L.T("Remove the code") : L.T("Make the code"));
            Pump(delegate { done = !((ToolPage)form.ToolShown).Working; return done; }, 30);
        }

        static void KeyPages()
        {
            string before = L.Language;
            MainForm.TestData was = MainForm.Test;
            var data = new MainForm.TestData();
            PartitionInfo system, storage;
            DiskInfo usb = MovesFrom(), inside = HadesDisk(5, '\0', out system, out storage);
            inside.HasHades = true;
            data.Disks.AddRange(new[] { usb, inside });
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
                        Pump(delegate { return !form.Scanning; }, 60);
                        for (int turn = 0; turn <= 10; ++turn)
                        {
                            KeyTurn(form, data, turn, usb, inside);
                            Control page = form.ToolShown;
                            for (Control c = page.GetNextControl(page, true); c != null; c = page.GetNextControl(c, true))
                            {
                                if (!c.Visible || !(c is ButtonBase || c is ListControl || c is LinkLabel || c is TextBoxBase || c is QrView)) continue;
                                if (string.IsNullOrEmpty((c.AccessibilityObject.Name ?? "").Trim())) unnamed.Add(code + ": " + c.GetType().Name + " at " + c.Bounds);
                                else ++named;
                            }
                            if (code == "en" && turn != 10) Texts(page, said);
                        }
                    }
                }
            }
            finally { L.Language = before; MainForm.Test = was; }
            Check("key: everything that is pressed, and the code, has a name for a screen reader (" + named + ")" + (unnamed.Count > 0 ? "; NOT: " + string.Join("; ", unnamed.ToArray()) : ""),
                  unnamed.Count == 0 && named > 20 * L.Codes.Length);
            string[] away = said.Where(SendsAway).ToArray();
            Check("... and no word of it sends anybody away (" + said.Count + " texts)" + (away.Length > 0 ? ": " + string.Join(" / ", away) : ""), away.Length == 0 && said.Count > 30);
        }

        static void CaptureKey(string directory)
        {
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            PartitionInfo system, storage;
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), usb = MovesFrom(), inside = HadesDisk(5, '\0', out system, out storage);
            inside.HasHades = true;
            data.Disks.AddRange(new[] { stick, usb, inside });
            MainForm.Test = data;
            try
            {
                using (var form = new MainForm(null))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 180);
                    form.Go(Page.Tools);
                    form.ChooseInTools(usb);
                    Save(form, Path.Combine(directory, "80-tools-key.png"));
                    foreach (KeyValuePair<int, string> t in new Dictionary<int, string> { { 1, "81-key" }, { 2, "82-key-waits" }, { 3, "83-key-update-first" }, { 4, "84-key-made" },
                                                                                          { 5, "85-key-made-inside" }, { 6, "86-key-removed" }, { 7, "87-key-no-room" }, { 10, "88-key-not-kept" } })
                    {
                        KeyTurn(form, data, t.Key, usb, inside);
                        Save(form, Path.Combine(directory, t.Value + ".png"));
                    }
                    using (ConfirmForm ask = MainForm.AskTakeForCode(usb, true))
                    {
                        ask.Show();
                        Save(ask, Path.Combine(directory, "89-ask-key-in-use.png"));
                    }
                    form.ShowDone(stick, Place.Usb, false);
                    Save(form, Path.Combine(directory, "90-done-key.png"));
                    form.HideDone();
                }
            }
            finally { MainForm.Test = before; }
        }
    }
}
