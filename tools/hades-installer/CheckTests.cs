// LibreELEC Hades installer for Windows: the tests of the check of a drive and of the copy of its diagnostics, on drives that are made here,
// in files. Part of --selftest. What it writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        // A drive that has Hades, as it is made here: each field changes one thing of it
        sealed class MadeDrive
        {
            public byte[] Kernel = MakePe(new[] { 0x31000, 0x9000, 0x100 }, 3, 24), Files = Noise(1500000, 26), Cert, Boot = MakePe(new[] { 0xC000, 0x4000, 0x140 }, 0, 23);
            public string KernelSum = "", SystemSum = "", Names; // "": as they are; null: no such file; Names: the storage of the menus (null: its own)
            public bool Journal, New, Used;  // (Used: its storage was mounted before)
            public string Version;          // the text of VERSION.TXT, {0} the MD5 of the start of its SYSTEM; null: no such file
            public string Without = "";     // a file that is not there
            public string Trial, Kept, Back, Note; // the texts of .hades-trial, .hades-kept, .hades-trial-end and a go-back file; null: no such file
            public int State = 1;           // of the storage
            public long Blocks, Free;       // of the storage (0: as they are)
            public bool Locked;             // its storage is encrypted
            public Action<byte[], SbFatMaker> Change; // the last word on the system partition
            public byte[] Image;

            public byte[] Make()
            {
                long[] unused;
                Image = MakeImage(0, false, out unused);
                byte[] ext = Gunzip(SbVectors.Ext4Small);
                var super = new byte[2048];
                Buffer.BlockCopy(ext, 0, super, 0, super.Length);
                string uuid = Names ?? Engine.Ext4Uuid(super);
                ext[1024 + 0x3A] = (byte)State;
                if (Blocks > 0) { Put32(ext, 1024 + 0x04, (uint)Blocks); Put32(ext, 1024 + 0x0C, (uint)Free); }
                if (Used) Put32(ext, 1024 + 0x2C, 1);
                byte[] start = new byte[4096];
                Buffer.BlockCopy(Files, 0, start, 0, start.Length);
                var fat = new SbFatMaker(P1Size * S);
                byte[] syslinux = Encoding.ASCII.GetBytes("DEFAULT linux\nLABEL linux\n KERNEL /KERNEL\n APPEND boot=LABEL=LIBREELEC disk=UUID=" + uuid + " quiet\n"),
                       grub = Encoding.ASCII.GetBytes("menuentry \"Run\" {\n linux /KERNEL disk=UUID=" + uuid + " quiet\n}\n");
                int efi = fat.Alloc(1), boot = fat.Alloc(1);
                Func<string, byte[]> text = delegate(string s) { return s == null ? null : Encoding.ASCII.GetBytes(s); };
                Func<string, string, byte[], byte[]> put = delegate(string name11, string name, byte[] data)
                {
                    if (data == null || Without == name11.Replace(" ", "")) return new byte[0];
                    int first = data.Length > 200000 ? fat.AllocFragmented(data.Length) : fat.Alloc(data.Length);
                    fat.Put(first, data);
                    return FileEntry(name11, 0, first, data.Length, name);
                };
                byte[] root = DirBytes(512 * 32, ShortEntry("LIBREELEC  ", 0x08, 0, 0), FileEntry("EFI        ", 0, efi, 0, null, 0x10),
                    put("SYSLINUXCFG", "syslinux.cfg", syslinux), put("LDLINUX SYS", "ldlinux.sys", Noise(60000, 5)), put("KERNEL     ", null, Kernel), put("SYSTEM     ", null, Files),
                    put("KERNEL  MD5", null, KernelSum == null ? null : Encoding.ASCII.GetBytes((KernelSum == "" ? Md5(Kernel) : KernelSum) + "  target/KERNEL\n")),
                    put("SYSTEM  MD5", null, SystemSum == null ? null : Encoding.ASCII.GetBytes((SystemSum == "" ? Md5(Files) : SystemSum) + "  target/SYSTEM\n")),
                    put("HADES-SBCER", null, Cert), put("HADES-~1   ", ".hades-update-journal", Journal ? Noise(80, 6) : null), put("FIRSTRUNTXT", null, New ? Noise(80, 6) : null),
                    put("HADES-~2   ", ".hades-trial", text(Trial)), put("HADES-~3   ", ".hades-kept", text(Kept)), put("HADES-~4   ", ".hades-trial-end", text(Back)), put("GO-BACK TXT", null, text(Note)),
                    put("VERSION TXT", null, Version == null ? null : Encoding.ASCII.GetBytes(Version.Replace("{0}", Md5(start)))));
                fat.PutDir(efi, DirBytes(fat.Cb, ShortEntry(".          ", 0x10, 0, 0), ShortEntry("..         ", 0x10, 0, 0), FileEntry("BOOT       ", 0, boot, 0, null, 0x10)));
                fat.PutDir(boot, DirBytes(fat.Cb, ShortEntry(".          ", 0x10, 0, 0), ShortEntry("..         ", 0x10, 0, 0), put("BOOTX64 EFI", "bootx64.efi", Boot),
                                          put("GRUB    CFG", "grub.cfg", grub)));
                fat.Seal(root);
                if (Change != null) Change(fat.P, fat);
                Buffer.BlockCopy(fat.P, 0, Image, (int)(P1 * S), fat.P.Length);
                Array.Clear(Image, (int)(P2 * S), (int)(P2Size * S));
                if (Locked) ext = LockedStart(Engine.Ext4Uuid(super));
                Buffer.BlockCopy(ext, 0, Image, (int)(P2 * S), ext.Length);
                return Image;
            }

            public static string Md5(byte[] data) { using (var h = MD5.Create()) return Words.Hex(h.ComputeHash(data)).ToLowerInvariant(); }

            public static PartitionInfo SystemPart { get { return new PartitionInfo { Number = 1, Offset = P1 * S, Size = P1Size * S, GptType = Disks.EfiType }; } }
            public static PartitionInfo StoragePart { get { return new PartitionInfo { Number = 2, Offset = P2 * S, Size = P2Size * S, GptType = Disks.LinuxType }; } }

            public DriveCheck Check(ImageFacts image = null) { return Of(new SectorStream(Make()), image); }
            public static DriveCheck Of(Stream disk, ImageFacts image, Func<bool> cancelled = null, Engine.Progress progress = null)
            {
                return DriveCheck.Run(disk, SystemPart, StoragePart, image, progress, cancelled, true);
            }
        }

        // A drive as Windows gives one: whole sectors, from the start of one, and it does not say how long it is; from and to: what it cannot
        // give (nothing)
        sealed class SectorStream : Stream
        {
            readonly Stream inner;
            readonly long from, to;
            public SectorStream(byte[] data, long from = 0, long to = 0) { inner = new MemoryStream(data, false); this.from = from; this.to = to; }
            public override bool CanRead { get { return true; } }
            public override bool CanSeek { get { return true; } }
            public override bool CanWrite { get { return false; } }
            public override long Length { get { throw new IOException("the parameter is incorrect"); } }
            public override long Position { get { return inner.Position; } set { inner.Position = value; } }
            public override long Seek(long offset, SeekOrigin origin)
            {
                if (origin == SeekOrigin.End) throw new IOException("the parameter is incorrect");
                return inner.Seek(offset, origin);
            }
            public override void SetLength(long value) { throw new NotSupportedException(); }
            public override void Flush() { }
            public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }
            public override int Read(byte[] buffer, int offset, int count)
            {
                if (Position % S != 0 || count % S != 0) throw new IOException("the parameter is incorrect");
                if (Position < to && Position + count > from) throw new IOException("a sector that is worn out");
                return inner.Read(buffer, offset, count);
            }
        }

        [StructLayout(LayoutKind.Sequential)]
        struct IoStatus { public IntPtr Status, Information; }
        [DllImport("ntdll.dll")]
        static extern int NtQueryInformationFile(Microsoft.Win32.SafeHandles.SafeFileHandle file, out IoStatus status, out uint info, int length, int kind);

        // What a handle that is open may do, as Windows has it (FileAccessInformation)
        static uint RightsOf(FileStream f)
        {
            IoStatus status;
            uint rights;
            return NtQueryInformationFile(f.SafeFileHandle, out status, out rights, 4, 8) == 0 ? rights : 0xFFFFFFFF;
        }

        // FILE_WRITE_DATA, FILE_APPEND_DATA, FILE_WRITE_EA, FILE_WRITE_ATTRIBUTES, DELETE, WRITE_DAC, WRITE_OWNER, GENERIC_ALL and GENERIC_WRITE
        const uint RightsToChange = 0x2 | 0x4 | 0x10 | 0x100 | 0x10000 | 0x40000 | 0x80000 | 0x10000000 | 0x40000000;

        // The check of a file with a whole image, as an image is once it is written to a drive; result: what it says, in a text file
        public static int CheckFile(string drive, string image, string result)
        {
            L.Language = "en";
            var said = new StringBuilder();
            var clock = System.Diagnostics.Stopwatch.StartNew();
            ImagePlan plan = Engine.Plan(image, false, null, null);
            ImageFacts facts = ImageFacts.Of(plan, null);
            said.AppendLine("the image says: KERNEL " + facts.Kernel + ", SYSTEM " + facts.System + " (" + clock.ElapsedMilliseconds + " ms)");
            facts.Name = Path.GetFileName(image);
            foreach (ImageFacts f in new[] { null, facts })
                using (FileStream disk = Native.OpenDiskAt(drive, false))
                {
                    clock.Restart();
                    DriveCheck c = DriveCheck.Run(disk, new PartitionInfo { Offset = plan.System.Start, Size = plan.System.Size }, new PartitionInfo { Offset = plan.Storage.Start, Size = plan.Storage.Size }, f, null, null, true);
                    foreach (CheckRow r in c.Rows) said.AppendLine(r.Name + (r.Broken ? " (to repair): " : ": ") + r.Text);
                    said.AppendLine("(" + clock.ElapsedMilliseconds + " ms)");
                }
            File.WriteAllText(result, said.ToString());
            return 0;
        }

        static void Checks(string directory)
        {
            string language = L.Language;
            L.Language = "en";
            try
            {
                ChecksIn(directory);
                RepairsAsUpdate(directory);
                DiagCopies(directory);
                Maps();
            }
            finally { L.Language = language; }
        }

        static void ChecksIn(string directory)
        {
            var whole = new MadeDrive();
            DriveCheck c = whole.Check();
            Check("a whole drive is whole: " + c.Start.Text + " " + c.Files.Text, !c.Broken && c.Start.Text.Contains("in place") && c.Files.Text.Contains("own checksums") &&
                  c.Storage.Text.StartsWith("In order") && c.Space.Text.Contains(" free of "));
            var facts = new ImageFacts { Kernel = MadeDrive.Md5(whole.Kernel), System = MadeDrive.Md5(whole.Files), Name = "Hades 3.0", Signed = true };
            c = whole.Check(facts);
            Check("... and the same as the image that is chosen, when it is: " + c.Files.Text, !c.Broken && c.Files.Text.Contains("Hades 3.0, which Hades signed"));
            c = whole.Check(new ImageFacts { Kernel = facts.Kernel, System = facts.Kernel, Name = "Hades 2.0" });
            Check("... and with an image of another version, whole all the same, and nothing is said of that one", !c.Broken && !c.Files.Text.Contains("2.0") && c.Files.Text.Contains("own checksums"));
            c = new MadeDrive { KernelSum = null, SystemSum = null }.Check();
            Check("with nothing to compare with, only that it was read: " + c.Files.Text, !c.Broken && c.Files.Text.StartsWith("The drive does not say which version it has. Read whole. This drive has no checksums"));

            // the version is the one of the line of its SYSTEM, and no other
            string of = new string('0', 32) + " 2000199 2.0.1\r\n", mine = "{0} 3000099 3.0\r\n";
            Check("the version of a drive: " + new MadeDrive { Version = "LibreELEC Hades\r\n" + of + mine }.Check().Files.Text,
                  new MadeDrive { Version = "LibreELEC Hades\r\n" + of + mine }.Check().Files.Text.StartsWith("LibreELEC Hades 3.0. Read whole"));
            foreach (string text in new[] { of, "{0} 3000099\r\n", "{0} 3000099 3.0<b>\r\n", "{0} 3000099 " + new string('3', 41) + "\r\n", new string(' ', 5000) + mine, "" })
                Check("... which is not known where its line is not there, or is not one", new MadeDrive { Version = text }.Check().Files.Text.StartsWith("The drive does not say which version"));

            // each thing that can be wrong is seen, and only that
            Action<string, MadeDrive, bool, string, string> wrong = delegate(string what, MadeDrive d, bool broken, string start, string files)
            {
                DriveCheck r = d.Check();
                Check("the check of a drive, " + what + ": " + r.Start.Text + " / " + r.Files.Text, r.Broken == broken && r.Start.Text.Contains(start) && r.Files.Text.Contains(files));
            };
            var one = new MadeDrive();
            one.Change = delegate(byte[] p, SbFatMaker f)
            {
                for (int i = 0; i + 64 <= p.Length; i += 512) if (p[i] == one.Files[512 * 9] && p[i + 1] == one.Files[512 * 9 + 1] && p[i + 63] == one.Files[512 * 9 + 63]) { p[i + 5] ^= 1; return; }
            };
            wrong("one bit of SYSTEM", one, true, "in place", "Not as it was written: SYSTEM.");
            wrong("a KERNEL that is not that of its checksum", new MadeDrive { KernelSum = facts.System }, true, "in place", "Not as it was written: KERNEL.");
            wrong("without KERNEL", new MadeDrive { Without = "KERNEL" }, true, "Missing or cut short: KERNEL.", "Not as it was written: KERNEL.");
            wrong("without its boot menu", new MadeDrive { Without = "GRUBCFG" }, true, "EFI/BOOT/grub.cfg", "own checksums");
            wrong("with a boot loader that is none", new MadeDrive { Boot = Noise(4000, 9) }, true, "EFI/BOOT/bootx64.efi", "own checksums");
            wrong("with menus that name another storage", new MadeDrive { Names = "00000000-1111-2222-3333-444444444444" }, true, "storage of another drive", "own checksums");
            wrong("with a second table of files that is not the first", new MadeDrive { Change = delegate(byte[] p, SbFatMaker f) { p[f.FatAt + f.FatSectors * 512L + 9001] ^= 4; } }, true,
                  "two copies of its table", "own checksums");
            wrong("with a system partition that is not one", new MadeDrive { Change = delegate(byte[] p, SbFatMaker f) { p[510] = 0; } }, true, "could not be read whole", "written again");
            wrong("with an update that was cut short", new MadeDrive { SystemSum = facts.Kernel, Journal = true }, false, "in place", "Hades finishes it");
            byte[] img = new MadeDrive().Make();
            img[(Sectors - 1) * S + 20] ^= 1;
            c = MadeDrive.Of(new SectorStream(img), null);
            Check("the spare copy of the partition table that does not hold is said, and nothing has to be repaired for it: " + c.Start.Text, !c.Broken && c.Start.Text.Contains("one is not whole"));

            // the storage: looked at, never repaired from here
            foreach (var st in new[] { new { State = 0, Said = "turned off with Hades running" }, new { State = 3, Said = "noted a fault" }, new { State = 1, Said = "In order" } })
                Check("the storage, state " + st.State, new MadeDrive { State = st.State }.Check().Storage.Text.Contains(st.Said) && !new MadeDrive { State = st.State }.Check().Broken);
            img = new MadeDrive().Make();
            Array.Clear(img, (int)(P2 * S), 4096);
            c = MadeDrive.Of(new SectorStream(img), null);
            Check("a storage that is not read is said as not read: " + c.Storage.Text, c.Storage.Text.StartsWith("Windows could not read them") && c.Space.Text == "It was not read." && !c.Broken);
            c = new MadeDrive { Blocks = 28L << 20, Free = 21L << 20 }.Check();
            Check("the space of the storage: " + c.Space.Text, c.Space.Text.StartsWith("21 GB free of 28 GB") || c.Space.Text.StartsWith("84 GB free of 112 GB"));
            Check("... where an update of Hades itself does not fit: " + new MadeDrive { Blocks = 28L << 20, Free = 100 }.Check().Space.Text,
                  new MadeDrive { Blocks = 28L << 20, Free = 100 }.Check().Space.Text.Contains("Updating from Hades itself needs"));
            Check("... of a drive that has not started yet", new MadeDrive { New = true }.Check().Space.Text.Contains("for the first time"));
            Check("... and of one that has, though an update put its FIRSTRUN.TXT back", new MadeDrive { New = true, Used = true }.Check().Space.Text.Contains(" free of "));

            // Secure Boot: the kernel is signed for this drive, and its signature says that it is whole
            using (SbKey key = TestKey())
            {
                byte[] cert = B64(SbVectors.TestCertDer), signed = Authenticode.Sign(MakePe(new[] { 0x31000, 0x9000, 0x100 }, 3, 24), key, cert, "261118123045Z");
                c = new MadeDrive { Kernel = signed, KernelSum = facts.Kernel, Cert = cert }.Check();
                Check("with Secure Boot, the kernel is that of its signature: " + c.Files.Text, !c.Broken && c.Files.Text.Contains("own checksums"));
                var bent = (byte[])signed.Clone();
                bent[0x2000] ^= 1;
                Check("... and not when one bit of it is another", new MadeDrive { Kernel = bent, KernelSum = MadeDrive.Md5(bent), Cert = cert }.Check().Files.Text.Contains("Not as it was written: KERNEL"));
            }

            // a drive that cannot give a part of it; what is not wanted any more; and nonsense in every place of its tables
            img = new MadeDrive().Make();
            long inside = 0;
            byte[] piece = Der.Slice(whole.Files, 700 * 2048, 700 * 2048 + 32);
            for (long at = P1 * S; at < (P1 + P1Size) * S && inside == 0; at += 512) { int k = 0; while (k < 32 && img[at + k] == piece[k]) ++k; if (k == 32) inside = at; }
            c = MadeDrive.Of(new SectorStream(img, inside, inside + 512), null);
            Check("a drive that cannot give a part of SYSTEM: " + c.Files.Text, inside > 0 && c.Files.Broken && c.Files.Text.StartsWith("The drive could not give all of SYSTEM."));
            bool stopped = Throws(delegate { MadeDrive.Of(new SectorStream(img), null, delegate { return true; }); });
            long last = 0, total = 0;
            MadeDrive.Of(new SectorStream(img), null, null, delegate(string s, long done, long all) { if (done >= last) last = done; total = all; });
            Check("the check ends when it is not wanted, and says how far it is", stopped && total == whole.Kernel.Length + whole.Files.Length && last == total);
            var random = new Random(11);
            string failed = null;
            for (int i = 0; i < 200 && failed == null; ++i)
            {
                var was = new SortedList<long, byte>(); // (what is changed is put back: the image is large)
                for (int k = 0; k < 1 + i % 9; ++k)
                {
                    long at = i % 3 == 0 ? random.Next(34 * 512) : i % 3 == 1 ? P1 * S + random.Next(340 * 512) : P2 * S + 1024 + random.Next(1024);
                    if (!was.ContainsKey(at)) was.Add(at, img[at]);
                    img[at] = (byte)random.Next(256);
                }
                try { MadeDrive.Of(new SectorStream(img), null); }
                catch (Exception e) { failed = i + ": " + e; }
                foreach (KeyValuePair<long, byte> w in was) img[w.Key] = w.Value;
            }
            Check("whatever the tables of a drive say, the check ends" + (failed != null ? ": " + failed : ""), failed == null);

            // what the image says, in one pass, also of a compressed one
            string file = Path.Combine(directory, "check.img"), packed = file + ".gz", own = Path.Combine(directory, "check-drive.img");
            File.WriteAllBytes(file, img);
            using (var to = File.Create(packed)) using (var gz = new GZipStream(to, CompressionMode.Compress)) gz.Write(img, 0, img.Length);
            foreach (string path in new[] { file, packed })
            {
                ImageFacts said = ImageFacts.Of(Engine.Plan(path, false, null, null), null);
                Check("what an image says of its files, " + Path.GetFileName(path), said.Kernel == facts.Kernel && said.System == facts.System);
            }

            // reading is reading: the handle that the check opens has no right to change anything, Windows says it, and the drive is the same after
            File.WriteAllBytes(own, img);
            string before = Sha(img, 0, img.Length);
            using (FileStream f = DriveCheck.Open(new DiskInfo { Path = own }))
            {
                uint rights = RightsOf(f);
                bool refused = Throws(delegate { f.Seek(0, SeekOrigin.Begin); f.Write(new byte[512], 0, 512); f.Flush(); });
                DriveCheck r = MadeDrive.Of(f, null);
                Check("the check opens a drive with the right to read and no other (0x" + rights.ToString("X") + ")", (rights & 1) != 0 && (rights & RightsToChange) == 0 && refused && !r.Broken);
            }
            using (FileStream f = Native.OpenDiskAt(own, true)) Check("... which another handle has, and is seen to have", (RightsOf(f) & RightsToChange) != 0);
            byte[] now = File.ReadAllBytes(own);
            Check("... and leaves it as it was", Sha(now, 0, now.Length) == before);
            foreach (string f in new[] { file, packed, own }) File.Delete(f);
            foreach (string s in new[] { c.Storage.Text, c.Space.Text, c.Start.Text }) Check("... said without sending anybody away: " + s, !SendsAway(s));
        }

        // What the question before a disk is changed draws of it, now and after (DiskMap): what is kept is there, what goes is not
        static void Maps()
        {
            Func<List<DiskShare>, string> say = delegate(List<DiskShare> p) { return string.Join("|", p.ConvertAll(delegate(DiskShare s) { return (s.Lit ? "*" : "") + s.Text; }).ToArray()); };
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X');
            Check("the map of a drive that is erased: " + say(DiskMap.Now(stick)), say(DiskMap.Now(stick)).StartsWith("X:") && say(DiskMap.Erased(stick)) == "*Hades|Your settings and add-ons");
            PartitionInfo system, storage;
            DiskInfo both = HadesDisk(6, '\0', out system, out storage, Part(1, 900L << 30, Disks.BasicType, 'D')), only = HadesDisk(5, '\0', out system, out storage);
            both.HasHades = only.HasHades = true;
            string now = say(DiskMap.Now(both));
            Check("... of a disk that has Hades next to files: " + now, now.StartsWith("D:") && now.Contains("|*Hades|Your settings and add-ons"));
            Check("... that Hades is taken off: the files stay, and Hades goes", say(DiskMap.Removed(both, false, false)).StartsWith("D:") && !say(DiskMap.Removed(both, false, false)).Contains("Hades"));
            Check("... that was all of Hades", say(DiskMap.Removed(only, true, false)) == "Empty, for Windows" && say(DiskMap.Removed(only, true, true)) == "An empty USB drive");
            DiskInfo files = Make(1, "WD Blue SN580 1TB", 17, 931, 'Z');
            files.Partitions.Clear();
            files.Partitions.Add(new PartitionInfo { Number = 1, Offset = 1 << 20, Size = 16 << 20, GptType = Disks.ReservedType });
            files.Partitions.Add(new PartitionInfo { Number = 2, Offset = 17 << 20, Size = files.Size - (18 << 20), GptType = Disks.BasicType, Letter = 'Z' });
            string beside = say(DiskMap.Beside(files, 'Z', 40L << 30));
            Check("... that gives room to Hades: what it has stays: " + beside, beside.StartsWith("Z:") && beside.EndsWith("|*Hades|Your settings and add-ons") && say(DiskMap.Now(files)).Split('|').Length == 1);
            float[] w = DiskBar.Widths(new float[] { 60, 90, 80 }, new long[] { 1, 1000, 100 }, 400);
            Check("the pieces of a disk fill its bar, each with room for its name while there is", Math.Abs(w[0] + w[1] + w[2] - 400) < 0.1f && w[0] >= 60 && w[1] > w[2] && w[2] >= 80 &&
                  Math.Abs(DiskBar.Widths(new float[] { 300, 300 }, new long[] { 1, 1 }, 400)[0] - 200) < 0.1f);
            foreach (ConfirmForm c in new[] { MainForm.AskErase(stick), MainForm.AskBeside(files, 'Z', 40L << 30), MainForm.AskUpdate(both, "a.img.gz"), MainForm.AskRemove(both), MainForm.AskTake(both, 'H', true), MainForm.AskTakeForCode(both, true) })
                using (c) Check("the question \"" + c.Text + "\" names the disk, what it has and its serial number",
                                c.Said.Contains(MainForm.SerialLine(c.Said.Contains("USB Flash") ? stick : c.Said.Contains("WD Blue") ? files : both)));
        }

        // ---- the copy of the diagnostics

        static DiagItem Start(int n, string filter, params DiagItem[] more)
        {
            DiagItem s = Item("start-" + n, ("START-" + n + "           ").Substring(0, 11), 0x08, false, null, more);
            s.Items.Add(Item("start.txt", "START   TXT", 0x18, false, Encoding.ASCII.GetBytes("start " + n + "\n")));
            if (filter != null) s.Items.Add(Item(".filtered", "FILTER~1   ", 0, true, Encoding.ASCII.GetBytes(filter)));
            return s;
        }

        static void DiagCopies(string directory)
        {
            string into = Path.Combine(directory, "a folder"), language = L.Language;
            L.Language = "en";
            Directory.CreateDirectory(into);
            try
            {
                byte[] blank = Fat16Partition(4200, 30), journal = Noise(9000, 41);
                DiagItem tree = Item("hades-diag", "HADES-~1   ", 0, true, null, Item("README.txt", "README  TXT", 0x10, false, Noise(300, 1)),
                    Start(1, null), Start(2, "4\n"),
                    Start(3, "5\n", Item("previous-boot", "PREVIO~1   ", 0, true, null, Item("journal.txt.gz", "JOURNA~1GZ ", 0, true, journal)),
                          Item("..\\..\\out.txt", "OUT~1   TXT", 0, true, Noise(20, 3)), Item("NUL.txt", "NUL~1   TXT", 0, true, Noise(21, 3)), Item("a.", "A~1        ", 0, true, Noise(22, 3)),
                          Item("Empty.txt", "EMPTY   TXT", 0, true, new byte[0])),
                    Start(4, "5\n"), Item("start-5.part", "START-~1PAR", 0, true, null, Item("half.txt", "HALF    TXT", 0x18, false, Noise(20, 3))));
                byte[] part = WithDiag(blank, tree);
                string before = Sha(part, 0, part.Length);
                DiagCopy c = DiagCopy.Of(new SectorStream(part), part.Length);
                Check("the diagnostics of a drive: what Hades has not put through its filter is left there, and counted", c.Starts == 2 && c.LeftOut == 2 && c.Damaged == 0 && c.Files == 10);
                var at = new DateTime(2026, 12, 22, 5, 6, 7);
                c.Save(into, at, null);
                string made = Path.Combine(into, "hades-diag-2026-12-22-05.06.07");
                var got = new List<string>(Directory.GetFiles(into, "*", SearchOption.AllDirectories));
                got.Sort(StringComparer.Ordinal);
                string names = string.Join("|", got.ConvertAll(delegate(string f) { return f.Substring(made.Length + 1).Replace('\\', '/'); }).ToArray());
                Check("... the copy is a new folder with all the rest, under names that Windows takes, and nothing outside it: " + names, c.Where == made &&
                      names == "README.txt|SHA256SUMS.txt|start-3/.._.._out.txt|start-3/.filtered|start-3/Empty.txt|start-3/_NUL.txt|start-3/a_|start-3/previous-boot/journal.txt.gz|start-3/start.txt|start-4/.filtered|start-4/start.txt");
                int right = 0;
                foreach (string line in File.ReadAllLines(Path.Combine(made, "SHA256SUMS.txt")))
                {
                    byte[] b = File.ReadAllBytes(Path.Combine(made, line.Substring(66).Replace('/', '\\')));
                    if (Sha(b, 0, b.Length).ToLowerInvariant() == line.Substring(0, 64)) ++right;
                }
                byte[] copied = File.ReadAllBytes(made + "\\start-3\\previous-boot\\journal.txt.gz");
                Check("... file by file, the same", right == 10 && Sha(copied, 0, copied.Length) == Sha(journal, 0, journal.Length));
                Check("... and the drive as it was", Sha(part, 0, part.Length) == before);
                Check("a folder of that name that is there is not touched", Throws(delegate { c.Save(into, at, null); }) && Directory.GetFiles(into, "*", SearchOption.AllDirectories).Length == got.Count);
                int asked = 0;
                bool stopped = Throws(delegate { c.Save(into, at.AddSeconds(1), delegate { return ++asked > 6; }); });
                Check("a copy that is stopped half way leaves nothing behind", stopped && Directory.GetFileSystemEntries(into).Length == 1);
                c = DiagCopy.Of(new SectorStream(blank), blank.Length);
                Check("a drive without diagnostics has none", c.Folder == null && c.Files == 0 && c.Starts == 0);
                Check("a partition that cannot be read is said, not taken for one without them", Throws(delegate { DiagCopy.Of(new SectorStream(new byte[1 << 20]), 1 << 20); }));
                var taken = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                Check("two names that Windows takes for one get two files", DiagCopy.Safe("a?", taken) == "a_" && DiagCopy.Safe("A*", taken) == "A_-2" && DiagCopy.Safe("com1.log", taken) == "_com1.log" && DiagCopy.Safe("", taken) == "_");
            }
            finally
            {
                L.Language = language;
                Directory.Delete(into, true);
            }
        }

        // The repair of a drive is its update, with its questions: from the page of the check, the window asks for the very same
        static void RepairsAsUpdate(string directory)
        {
            string file = Path.Combine(directory, "repair.img");
            byte[] img = SameImage();
            File.WriteAllBytes(file, img);
            File.WriteAllText(file + ".sha256", Sha(img, 0, img.Length) + "  repair.img\n");
            PartitionInfo system, storage;
            var data = new MainForm.TestData();
            DiskInfo usb = HadesDisk(5, '\0', out system, out storage), inner = HadesDisk(6, '\0', out system, out storage);
            usb.BusType = 7;
            usb.HasHades = inner.HasHades = true;
            data.Disks.AddRange(new[] { Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), usb, inner });
            MainForm.TestData before = MainForm.Test;
            MainForm.Test = data;
            var orders = new List<string>();
            string typed = "";
            Operations.Asked = delegate(string what) { orders.Add(what); };
            var answers = new Timer { Interval = 40 };
            answers.Tick += delegate
            {
                foreach (Form f in Forms())
                {
                    var question = f as ConfirmForm;
                    if (question != null && question.Visible) typed += "[" + question.AnswerYes() + "]";
                }
            };
            answers.Start();
            try
            {
                foreach (DiskInfo disk in new[] { usb, inner })
                {
                    data.Check = new MadeDrive { KernelSum = MadeDrive.Md5(new byte[1]) }.Check();
                    string byHand = "", byCheck = "";
                    foreach (bool check in new[] { false, true })
                        using (var form = new MainForm(file))
                        {
                            form.Show();
                            Pump(delegate { return !form.Scanning; }, 60);
                            if (disk == inner) { form.ShowInternal(); Pump(delegate { return !form.Scanning; }, 60); }
                            form.SelectDisk(disk);
                            Pump(delegate { return form.UpdateReady; }, 60);
                            orders.Clear();
                            typed = "";
                            if (!check) form.PressUpdate();
                            else
                            {
                                form.SelectDisk(disk == usb ? data.Disks[0] : usb);
                                form.Go(Page.Tools);
                                form.ChooseInTools(disk);
                                form.Go(Page.Check);
                                form.PressInTool("Repair");
                            }
                            Pump(delegate { return orders.Count > 0; }, 20);
                            string got = (orders.Count > 0 ? orders[0] : "nothing") + "; " + typed;
                            if (check) byCheck = got; else byHand = got;
                            Pump(delegate { return true; }, 1);
                        }
                    Check("the repair is the update, asked for in the same way: " + byCheck, byHand == byCheck && byHand.StartsWith("update "));
                    ImageFile.Release();
                }
            }
            finally
            {
                answers.Stop();
                answers.Dispose();
                Operations.Asked = null;
                MainForm.Test = before;
                File.Delete(file);
                File.Delete(file + ".sha256");
            }
        }
    }
}
