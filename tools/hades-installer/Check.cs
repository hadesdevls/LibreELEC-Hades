// LibreELEC Hades installer for Windows: whether a drive that has Hades is whole. It is only read (its handle has no right to write), and
// what is said of it is what was read: where there is nothing to compare with, that it could be read, and no more. What is not whole is
// put right by the update that this program has always made (MainForm.Repair), never from here.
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
    // What an image says of its two large files, to compare those of a drive with
    sealed class ImageFacts
    {
        public string Kernel, System;   // their MD5, as KERNEL.md5 and SYSTEM.md5 of the image say; null: it does not say
        public string Name = "";        // of the image, for a person
        public bool Signed;             // the signed list of Hades has it

        // In one pass over the image, which may be compressed: the two small files are near the end of its system partition
        public static ImageFacts Of(ImagePlan plan, Func<bool> cancelled)
        {
            var facts = new ImageFacts();
            using (Stream source = Engine.OpenImage(plan.Path))
            {
                var meta = new byte[Math.Min(1L << 20, plan.System.Size)];
                Skip(source, plan.System.Start, cancelled);
                if (Engine.Fill(source, meta, meta.Length) != meta.Length) return facts;
                long at = meta.Length;
                string why;
                Fat16 fat = Fat16.Open(DiagFolder.Reader(meta), plan.System.Size, out why);
                if (fat == null) return facts;
                List<DirEnt> root = SbDir.List(fat.Root);
                var wanted = new SortedList<long, string>();
                foreach (string name in new[] { "KERNEL", "SYSTEM" })
                {
                    DirEnt e = SbDir.Find(root, name + ".md5");
                    if (e == null || e.Size < 32 || e.Size > fat.ClusterBytes || fat.Chain(e.First, 1) == null) continue;
                    long where = fat.ClusterAt(e.First);
                    if (!wanted.ContainsKey(where)) wanted.Add(where, name);
                }
                foreach (KeyValuePair<long, string> w in wanted)
                {
                    var text = new byte[32];
                    if (w.Key + 32 <= meta.Length) Buffer.BlockCopy(meta, (int)w.Key, text, 0, 32);
                    else
                    {
                        if (w.Key < at) continue; // (in what was read already: no image has it there)
                        Skip(source, w.Key - at, cancelled);
                        if (Engine.Fill(source, text, 32) != 32) return facts;
                        at = w.Key + 32;
                    }
                    if (w.Value == "KERNEL") facts.Kernel = DriveCheck.Sum(text); else facts.System = DriveCheck.Sum(text);
                }
            }
            return facts;
        }

        static void Skip(Stream s, long count, Func<bool> cancelled)
        {
            var buffer = new byte[1 << 20];
            while (count > 0)
            {
                if (cancelled != null && cancelled()) throw new OperationCanceledException();
                int read = s.Read(buffer, 0, (int)Math.Min(buffer.Length, count));
                if (read <= 0) throw new EndOfStreamException();
                count -= read;
            }
        }
    }

    // One of the things that are looked at: what was found, for a person
    sealed class CheckRow
    {
        public string Sign, Name, Text = "";
        public bool Broken;             // the update puts it right
        public CheckRow(string sign, string name) { Sign = sign; Name = name; }
    }

    sealed class DriveCheck
    {
        public readonly CheckRow Start = new CheckRow("usb", L.T("Partitions and start")), Files = new CheckRow("shield", L.T("System")),
                                 Storage = new CheckRow("file", L.T("Your settings and add-ons")), Space = new CheckRow("disk", L.T("Space")),
                                 Speed = new CheckRow("speed", L.T("Speed"));
        public CheckRow[] Rows { get { return new[] { Start, Files, Storage, Space, Speed }; } }
        // ... before anything of them is known
        public static CheckRow[] Names() { return new DriveCheck(null, null, null, null, null, null, false).Rows; }
        public bool Broken { get { return Start.Broken || Files.Broken; } }

        const int Sector = Engine.SectorBytes;
        readonly Stream disk;
        readonly PartitionInfo system, storage;
        readonly ImageFacts image;      // null: there is none to compare with
        readonly Engine.Progress progress;
        readonly Func<bool> cancelled;
        readonly Pace pace = new Pace();
        readonly bool stick;            // a memory stick (Pace.Said)

        DriveCheck(Stream disk, PartitionInfo system, PartitionInfo storage, ImageFacts image, Engine.Progress progress, Func<bool> cancelled, bool stick)
        {
            this.stick = stick;
            this.disk = disk;
            this.system = system;
            this.storage = storage;
            this.image = image;
            this.progress = progress;
            this.cancelled = cancelled ?? delegate { return false; };
        }

        // The disk, opened by the name that is only its own, with the right to read and no other
        public static FileStream Open(DiskInfo d) { return Native.OpenDiskAt(d.Path, false); }

        public static DriveCheck Run(DiskInfo d, ImageFacts image, Engine.Progress progress, Func<bool> cancelled)
        {
            PartitionInfo system, storage;
            if (!Disks.FindHades(d, out system, out storage)) throw new InvalidOperationException("the disk has no Hades");
            using (FileStream f = Open(d)) return Run(f, system, storage, image, progress, cancelled, d.Stick);
        }

        public static DriveCheck Run(Stream disk, PartitionInfo system, PartitionInfo storage, ImageFacts image, Engine.Progress progress, Func<bool> cancelled,
                                     bool stick)
        {
            var c = new DriveCheck(disk, system, storage, image, progress, cancelled, stick);
            c.Look();
            foreach (CheckRow r in c.Rows) Log.Line("check: " + r.Sign + (r.Broken ? " (to repair): " : ": ") + r.Text);
            return c;
        }

        void Look()
        {
            var part = new DiskSlice(disk, system.Offset, system.Size);
            Func<long, int, byte[]> read = DiagFolder.Reader(part, system.Size);
            string uuid = LookStorage();
            Fat16 fat = null;
            string why;
            try { fat = Fat16.Open(read, system.Size, out why); }
            catch (Exception e) { why = e.Message; }
            bool tables = LookTables();
            if (fat == null)
            {
                Log.Line("check: the system partition: " + why);
                Start.Broken = Files.Broken = true;
                Start.Text = L.T("The system partition could not be read whole.");
                Files.Text = L.T("Its files are written again with the repair.");
                Space.Text = Speed.Text = L.T("It was not read.");
                return;
            }
            List<DirEnt> root = SbDir.List(fat.Root);
            // (init: HADES_FLASH_JOURNAL, and HADES_TRIAL_END: it went back to the version before, and the first start of that one finishes it)
            byte[] back = Small(fat, SbDir.Find(root, ".hades-trial-end"));
            bool cut = back != null || SbDir.Find(root, ".hades-update-journal") != null;
            var missing = new List<string>();
            foreach (string name in new[] { "syslinux.cfg", "ldlinux.sys", "KERNEL", "SYSTEM" }) if (Chain(fat, SbDir.Find(root, name)) == null) missing.Add(name);
            List<DirEnt> boot = Folder(fat, Folder(fat, root, "EFI"), "BOOT");
            foreach (string name in new[] { "bootx64.efi", "grub.cfg" }) if (Chain(fat, SbDir.Find(boot, name)) == null) missing.Add("EFI/BOOT/" + name);
            if (!missing.Contains("EFI/BOOT/bootx64.efi"))
                try { new PeFile(Bytes(fat, SbDir.Find(boot, "bootx64.efi"))); }
                catch (Exception e) { Log.Line("check: bootx64.efi: " + e.Message); missing.Add("EFI/BOOT/bootx64.efi"); }
            string menus = "";
            bool named = uuid == null || missing.Contains("syslinux.cfg") || BootMenus.NameStorage(read, system.Size, uuid, out menus);
            if (!named) Log.Line("check: " + menus);
            Start.Broken = !fat.SameFats || missing.Count > 0 || !named;
            Start.Text = missing.Count > 0 ? L.F("Missing or cut short: {0}.", L.List(missing.ToArray()))
                       : !fat.SameFats ? L.T("The two copies of its table of files are not the same.")
                       : !named ? L.T("The boot menus name the storage of another drive.")
                       : tables ? L.T("The partition table, the boot menus and everything that starts Hades are in place.")
                       : L.T("Everything that starts Hades is in place. Of the two copies of the partition table, one is not whole.");
            LookFiles(fat, pace.Around(part), root, cut, back == null ? null : Encoding.ASCII.GetString(back));
            pace.Sample(part, 0, system.Size);
            Speed.Text = pace.Said(stick, true);
            if (Speed.Text.Length == 0) Speed.Text = L.T("It was not read.");
            Log.Line("check: speed: " + pace);
            LookSpace(fat, root);
        }

        // Whether the partition table holds, and its spare copy where the table says that it is. (Windows finds the partitions with either.)
        bool LookTables()
        {
            try
            {
                byte[] head = Raw(0, 34 * Sector);
                Guid id;
                if (Identity.TableIds(head, out id) == null) return false;
                long last = BitConverter.ToInt64(head, Sector + 32);
                if (last < 34) return false;
                byte[] end = Raw((last - 32) * Sector, 33 * Sector), h = Der.Slice(end, 32 * Sector, 32 * Sector + 92);
                uint stored = BitConverter.ToUInt32(h, 16);
                h[16] = h[17] = h[18] = h[19] = 0;
                int count = BitConverter.ToInt32(h, 80);
                return Encoding.ASCII.GetString(h, 0, 8) == "EFI PART" && Crc32.Of(h, 0, 92) == stored && count >= 1 && count <= 128 && BitConverter.ToInt32(h, 84) == 128 &&
                       BitConverter.ToInt64(h, 72) == last - 32 && Crc32.Of(end, 0, count * 128) == BitConverter.ToUInt32(h, 88);
            }
            catch (Exception e) { Log.Line("check: the partition table: " + e.Message); return false; }
        }

        byte[] Raw(long at, int count)
        {
            var b = new byte[count];
            disk.Seek(at, SeekOrigin.Begin);
            if (Engine.Fill(disk, b, count) != count) throw new EndOfStreamException();
            return b;
        }

        // Its clusters, where the file is there, not empty and as long as its size says; null where not
        static List<int> Chain(Fat16 fat, DirEnt e)
        {
            if (e == null || e.Folder || e.Size == 0) return null;
            long need = (e.Size + fat.ClusterBytes - 1) / fat.ClusterBytes;
            if (need > fat.Clusters) return null;
            List<int> chain = fat.Chain(e.First, (int)need);
            return chain == null || chain.Count != need ? null : chain;
        }

        internal static List<DirEnt> Folder(Fat16 fat, List<DirEnt> of, string name)
        {
            DirEnt e = SbDir.Find(of, name);
            List<int> chain = e == null || !e.Folder ? null : fat.Chain(e.First, 64);
            var all = new List<byte>();
            if (chain != null) foreach (int c in chain) all.AddRange(fat.Cluster(c));
            return SbDir.List(all.ToArray());
        }

        // A small file, whole; null: there is none, or it is not whole or not small
        internal static byte[] Small(Fat16 fat, DirEnt e) { return Chain(fat, e) == null || e.Size > 4096 ? null : Bytes(fat, e); }

        // A file that Chain takes, of at most the size of a kernel
        static byte[] Bytes(Fat16 fat, DirEnt e)
        {
            var all = new byte[e.Size];
            long at = 0;
            foreach (int c in Chain(fat, e))
            {
                byte[] b = fat.Cluster(c);
                Buffer.BlockCopy(b, 0, all, (int)at, (int)Math.Min(b.Length, e.Size - at));
                at += b.Length;
            }
            return all;
        }

        // the 32 digits at the start of a file that md5sum wrote; null for another thing
        public static string Sum(byte[] text)
        {
            if (text == null || text.Length < 32) return null;
            string s = Encoding.ASCII.GetString(text, 0, 32).ToLowerInvariant();
            foreach (char c in s) if (!(c >= '0' && c <= '9' || c >= 'a' && c <= 'f')) return null;
            return s;
        }

        // KERNEL and SYSTEM, read whole
        // back: what the record of going back says, whose sums are those of KERNEL and SYSTEM until their .md5 are put right; null: there is none
        void LookFiles(Fat16 fat, Stream part, List<DirEnt> root, bool cut, string back)
        {
            byte[] cert = null;
            DirEnt certFile = SbDir.Find(root, SbDisk.CertName);
            if (Chain(fat, certFile) != null && certFile.Size <= 16384) cert = Bytes(fat, certFile);
            var names = new[] { "KERNEL", "SYSTEM" };
            long total = 0, before = 0;
            foreach (string n in names) { DirEnt e = SbDir.Find(root, n); if (e != null) total += e.Size; }
            var wrong = new List<string>();
            var unread = new List<string>();
            bool own = true, same = image != null;
            foreach (string name in names)
            {
                DirEnt e = SbDir.Find(root, name);
                List<int> chain = Chain(fat, e);
                if (chain == null) { wrong.Add(name); continue; }
                string got;
                byte[] whole = null;
                try
                {
                    // (with Secure Boot the kernel was signed for this drive as it was installed: its signature says that it is whole, not its .md5)
                    if (cert != null && name == "KERNEL") whole = Bytes(fat, e);
                    got = Md5(fat, part, chain, e.Size, before, total);
                }
                catch (OperationCanceledException) { throw; }
                catch (Exception x) { Log.Line("check: " + name + ": " + x.Message); unread.Add(name); continue; }
                finally { before += e.Size; }
                if (whole != null)
                {
                    string why = Authenticode.Verify(whole, cert);
                    if (why != null) { Log.Line("check: KERNEL: " + why); wrong.Add(name); }
                    continue;
                }
                DirEnt sum = SbDir.Find(root, name + ".md5");
                string said = back != null ? GoBack.Line(back, name, "[0-9a-f]{32}") : Chain(fat, sum) != null && sum.Size <= 4096 ? Sum(Bytes(fat, sum)) : null, told = image == null ? null : name == "KERNEL" ? image.Kernel : image.System;
                same &= told == got;
                if (said == null) own = false;
                if (said != null && said != got && told != got) wrong.Add(name);
            }
            string version = null;
            try { version = VersionOf(fat, root); }
            catch (Exception e) { Log.Line("check: the version: " + e.Message); }
            // (an update that was cut in between leaves its journal, and Hades finishes it or goes back by itself)
            Files.Broken = unread.Count > 0 || wrong.Count > 0 && (!cut || back != null);
            Files.Text = unread.Count > 0
                    ? L.Sentences(L.F("The drive could not give all of {0}.", L.List(unread.ToArray())), L.T("The repair writes it again. If it happens again, use another drive."))
                : back != null && wrong.Count == 0 ? L.F("Hades went back to {0}, and finishes it when it starts.", GoBack.Line(back, "VERSION", "[ -~]{1,64}") ?? L.T("the previous version"))
                : cut && back == null ? L.T("An update was cut short: Hades finishes it, or goes back to the previous one, when it starts.")
                : wrong.Count > 0 ? L.F("Not as it was written: {0}.", L.List(wrong.ToArray()))
                : L.Sentences(version != null ? L.F("LibreELEC Hades {0}.", version) : L.T("The drive does not say which version it has."),
                  same ? image.Signed ? L.F("Read whole, and the same as that of {0}, which Hades signed.", image.Name) : L.F("Read whole, and the same as that of {0}.", image.Name)
                : own ? L.T("Read whole, and its own checksums say that it is as it was written.")
                : L.T("Read whole. This drive has no checksums to compare it with: choose its image in \"Install\" and check again."));
        }

        // The version that a drive says it has: in VERSION.TXT, which the image and each update write, the line of the SYSTEM that starts with head
        // (its first 4096 bytes); null where there is none: another program may have put that SYSTEM there
        public static string VersionOf(byte[] text, byte[] head)
        {
            if (text == null || text.Length > 4096 || head == null || head.Length != 4096) return null;
            string mine;
            using (var md5 = MD5.Create()) mine = Words.Hex(md5.ComputeHash(head)).ToLowerInvariant();
            foreach (string line in Encoding.ASCII.GetString(text).Split('\n'))
            {
                Match m = Regex.Match(line.Trim(), "^([0-9a-f]{32}) [0-9]{1,10} ([0-9A-Za-z][0-9A-Za-z .+_-]{0,39})$");
                if (m.Success && m.Groups[1].Value == mine) return m.Groups[2].Value;
            }
            return null;
        }

        internal static string VersionOf(Fat16 fat, List<DirEnt> root)
        {
            DirEnt text = SbDir.Find(root, "VERSION.TXT"), system = SbDir.Find(root, "SYSTEM");
            List<int> chain = Chain(fat, system);
            if (Chain(fat, text) == null || text.Size > 4096 || chain == null || system.Size < 4096) return null;
            var head = new List<byte>();
            for (int i = 0; head.Count < 4096; ++i) head.AddRange(fat.Cluster(chain[i]));
            return VersionOf(Bytes(fat, text), head.GetRange(0, 4096).ToArray());
        }

        string Md5(Fat16 fat, Stream part, List<int> chain, long size, long before, long total)
        {
            using (var md5 = MD5.Create())
            {
                var buffer = new byte[4 << 20];
                long done = 0;
                for (int i = 0; i < chain.Count; )
                {
                    if (cancelled()) throw new OperationCanceledException();
                    // the clusters that follow one another on the drive, in one read
                    int n = 1;
                    while (i + n < chain.Count && chain[i + n] == chain[i] + n && (n + 1) * (long)fat.ClusterBytes <= buffer.Length) ++n;
                    int want = (int)Math.Min((long)n * fat.ClusterBytes, size - done), whole = (want + Sector - 1) / Sector * Sector;
                    part.Seek(fat.ClusterAt(chain[i]), SeekOrigin.Begin);
                    if (Engine.Fill(part, buffer, whole) != whole) throw new EndOfStreamException("the drive gave less than was asked");
                    md5.TransformBlock(buffer, 0, want, null, 0);
                    done += want;
                    i += n;
                    if (progress != null) progress("", before + done, total);
                }
                md5.TransformFinalBlock(new byte[0], 0, 0);
                return Words.Hex(md5.Hash).ToLowerInvariant();
            }
        }

        byte[] super;   // of the storage, where it is an ext4

        // The file system of the storage; the name (UUID) that the boot menus have to say, or null
        string LookStorage()
        {
            Func<long, int, byte[]> read = DiagFolder.Reader(new DiskSlice(disk, storage.Offset, storage.Size), storage.Size);
            try
            {
                string why;
                byte[] start = read(0, 512);
                if (Luks.Is(start))
                {
                    Storage.Text = L.T("Encrypted: only Hades opens them, as it starts. From here they are not touched.");
                    return Luks.Uuid(start);
                }
                Ext4 e = Ext4.Open(read, storage.Size, out why);
                if (e == null) Log.Line("check: the storage: " + why);
                else
                {
                    super = read(1024, 1024);
                    Storage.Text = (e.State & 2) != 0 ? L.T("Hades noted a fault in them, and it checks them when it starts. From here they are not touched.")
                                 : !e.Clean ? L.T("The PC was turned off with Hades running: it puts them in order by itself when it starts.")
                                 : L.T("In order, and as Hades left them.");
                    return Engine.Ext4Uuid(read(0, 2048));
                }
            }
            catch (Exception e) { Log.Line("check: the storage: " + e.Message); }
            Storage.Text = L.T("Windows could not read them. Hades checks them when it starts, and from here they are not touched.");
            return null;
        }

        void LookSpace(Fat16 fat, List<DirEnt> root)
        {
            if (super == null)
            {
                Space.Text = L.T("It was not read.");
                return;
            }
            bool wide = (BitConverter.ToUInt32(super, 0x60) & 0x80) != 0; // (INCOMPAT_64BIT: the high halves of the counts)
            long block = 1024L << BitConverter.ToInt32(super, 0x18);
            long total = (BitConverter.ToUInt32(super, 0x04) + (wide ? (long)BitConverter.ToUInt32(super, 0x150) << 32 : 0)) * block,
                 free = (BitConverter.ToUInt32(super, 0x0C) + (wide ? (long)BitConverter.ToUInt32(super, 0x158) << 32 : 0)) * block;
            if (SbDir.Find(root, "FIRSTRUN.TXT") != null && BitConverter.ToUInt32(super, 0x2C) == 0)
            {
                // (Hades has not started yet: an update brings that file back, and the storage was mounted before, s_mtime.
                // The small partition of an image grows over the rest of the drive in that start)
                Space.Text = storage.Size < 1L << 30 ? L.T("The rest of the drive is for your settings, add-ons and library, once Hades starts for the first time.")
                           : L.F("{0} for your settings, add-ons and library, once Hades starts for the first time.", Words.Size(storage.Size));
                return;
            }
            Space.Text = L.F("{0} free of {1} for your settings, add-ons and library.", Words.Size(free), Words.Size(total));
            // (an update that Hades makes: its file and what is taken out of it, or that and a copy of the system of before; init, hades_update_flash)
            long needs = 16L << 20;
            foreach (string name in new[] { "KERNEL", "SYSTEM" }) { DirEnt e = SbDir.Find(root, name); if (e != null) needs += 2 * e.Size; }
            if (free < needs)
                Space.Text = L.Sentences(Space.Text, L.F("Updating from Hades itself needs about {0} free; from this program, none.", Words.Size(needs)));
        }
    }
}
