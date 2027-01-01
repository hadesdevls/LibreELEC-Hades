// LibreELEC Hades installer for Windows: reading a Hades image and writing it, whole or partition by partition, to
// any seekable stream (a disk, a partition, or a file in the tests), and reading back what was written.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace Hades.Installer
{
    sealed class ImagePart
    {
        public int Index;        // in the partition table of the image, from 0
        public Guid Type;
        public long Start, Size; // bytes
        public long End { get { return Start + Size; } }
    }

    // What the installer needs to know of an image before it writes it.
    sealed class ImagePlan
    {
        public string Path;
        public long Size;
        public ImagePart System;   // FAT: the boot loader, KERNEL and SYSTEM
        public ImagePart Storage;  // ext4, made anew at the first boot over its whole partition
        public byte[] Head;        // the first Engine.Head bytes
        public byte[] Tail;        // the last Engine.TailSize bytes (the backup partition table)
        public bool Scanned;
        // Where the boot menus hide the internal disks (Engine.HideInternal), as offsets in the image
        public List<long> HideOffsets = new List<long>();
        // The image says that /storage can be any partition of its disk
        public bool StorageAnywhere;
        // ... and that, installed on an internal disk, it takes the other internal disks away by itself
        // when its entries ask for it (Engine.HideOthers)
        public bool HidesOtherDisks;
        // Where the image has the switch of its diagnostics, off: the name of the file DIAG-OFF.TXT in the
        // root directory of its system partition, as an offset in the image. -1: it has none.
        public long SwitchOffset = -1;
        // The image has its diagnostics on already (a file whose name starts with DIAG-ON): whatever is
        // written from it has them on, and they cannot be asked for or left out.
        public bool SwitchOn;
        // The image says its version in a file of its own (VERSION.TXT, since 3.0). Its boot menu names its entries by what
        // they do; the ones before it, by the names that they have in the files of the menus.
        public bool SaysVersion;
        // Where the boot menus name the storage partition ("disk=UUID=<uuid>": the offsets of the uuid
        // itself), the uuid they name, and the one that the file system of the image's storage has
        public List<long> StorageUuidOffsets = new List<long>();
        public string StorageUuid, StorageUuidInFs;
        // The image writes the choices of the start in forms of a fixed length (BootMenus: "boot-choices" in the first
        // line of its menus), so that an update can carry them
        public bool HasBootChoices;
        // Where the values of the three lines of the wait are (TIMEOUT, GRUB's timeout, the line of the BIOS text menu),
        // and the seconds each says; and where the value (0 or 1) of each kernel option is (BootMenus.Options)
        public List<long>[] WaitOffsets = { new List<long>(), new List<long>(), new List<long>() };
        public List<int>[] WaitValues = { new List<int>(), new List<int>(), new List<int>() };
        public List<long>[] OptionOffsets = { new List<long>(), new List<long>(), new List<long>() };
        // The wait that the image writes by itself, where its three lines say the same, once each; 0 otherwise
        public int BootWait;
        // Where the values (0 or 1) of the kernel line of the diagnostics are ("initcall_debug=", BootMenus.DiagLine, and
        // "log_buf_len=", BootMenus.DiagBuffer, the 0 or 1 of 0M or 1M), on every entry of the two boot menus: eight of
        // each in an image that has it
        public List<long> DiagLineOffsets = new List<long>(), DiagBufferOffsets = new List<long>();
        // Secure Boot (SecureBoot.cs, Fat.cs): whether the image has what it takes to start with it (/secureboot with shim and
        // MokManager), found by Engine.ProbeSecureBoot (SecureState, 0: not looked at, 1: it has it, 2: it has not) and, when the image
        // is read through, everything that the change needs (Sb; Sb.Known says whether it is all there and as it has to be).
        public int SecureState;
        public SbSystem Sb;
        // Where the image takes what is left answered for its first start (Setup): the stretches of a file of its storage; null: it takes none
        public Ext4File Answers;
        // The identifiers of the image that a disk gets its own of (Identity): what the scan found of them
        public IdScan Id = new IdScan();
    }

    sealed class WriteResult
    {
        public long Bytes;
        public string Written; // hash of what was sent to the target
        public string ReadBack; // hash of what the target gives back
        public bool Verified { get { return Written != null && Written == ReadBack; } }
    }

    static class Crc32
    {
        static readonly uint[] Table = Make();

        static uint[] Make()
        {
            var t = new uint[256];
            for (uint i = 0; i < 256; ++i)
            {
                uint c = i;
                for (int k = 0; k < 8; ++k) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }

        public static uint Of(byte[] data, int offset, int count)
        {
            uint c = 0xFFFFFFFFu;
            for (int i = 0; i < count; ++i) c = Table[(c ^ data[offset + i]) & 0xFF] ^ (c >> 8);
            return c ^ 0xFFFFFFFFu;
        }
    }

    // Bytes that replace what the image has at an offset.
    sealed class Patch
    {
        public long Offset;
        public byte[] Bytes;
        // The patch changes the FAT or the root directory of the system partition, and a patch that comes later and is made from the
        // result of this one (DiagFolder puts its folder where the FAT of the image, with this change, has free clusters) may cover
        // the same bytes.
        public bool Layered;
    }

    // The image file that is chosen in the window, held open from the moment that it is chosen until another one is, or the
    // program ends. Its handle shares reading only: while it is open, Windows lets no program write to the file, rename it or
    // delete it (and a file that a program has open for writing, a download that has not finished, cannot be held: Hold says
    // so). Every reading of it (its plan, its SHA-256, what Secure Boot takes from it, the write to a disk) opens that same
    // file again from that handle (ReOpenFile), not by its name: what was checked against what vouches for it is what is
    // written, byte for byte, whatever happens meanwhile to its name or to the folders of its path. On a file system that
    // cannot open a file again from a handle it is opened by its name, and used only when that is still the file that is held
    // (the same volume, the same number of the file in it).
    static class ImageFile
    {
        const uint GenericRead = 0x80000000, ShareRead = 1;
        const int SharingViolation = 32, LockViolation = 33;
        static readonly object gate = new object();
        static string held; // its full path
        static FileStream file;

        // The window says so (Program): what Operations writes is an image that is held, and none other
        public static bool Required;

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern SafeFileHandle ReOpenFile(SafeFileHandle original, uint access, uint share, uint flags);

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle file, byte[] info);

        static string Changed
        {
            get { return L.T("The image file changed after it was checked. Nothing was written: choose it again."); }
        }

        public static void Hold(string path)
        {
            string full = Path.GetFullPath(path);
            FileStream f;
            try { f = new FileStream(full, FileMode.Open, FileAccess.Read, FileShare.Read, 4096); }
            catch (IOException e)
            {
                int code = Marshal.GetHRForException(e) & 0xFFFF;
                if (code != SharingViolation && code != LockViolation) throw;
                throw new IOException(L.T("The image file is open for writing in another program (a download that has not " +
                                          "finished?). Choose it again once that program is done with it."), e);
            }
            lock (gate)
            {
                Drop();
                held = full;
                file = f;
            }
            Log.Line("image " + full + ": held, nothing can change it while it is chosen");
        }

        public static void Release()
        {
            lock (gate) Drop();
        }

        static void Drop()
        {
            if (file != null) file.Dispose();
            file = null;
            held = null;
        }

        static bool IsHeld(string path)
        {
            return file != null && string.Equals(held, Path.GetFullPath(path), StringComparison.OrdinalIgnoreCase);
        }

        // The image at path, to read from its start: the file that is held when it is that one, else by its name
        public static FileStream Open(string path, int buffer)
        {
            lock (gate)
                if (IsHeld(path)) return Again(buffer);
            return new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, buffer);
        }

        // Before a disk is changed for an image: in the window, it is the file that is held, and it can still be read as that
        public static void Confirm(string path)
        {
            lock (gate)
            {
                if (!IsHeld(path))
                {
                    if (!Required) return;
                    Log.Line("image " + path + ": it is not the one that is held (" + (held ?? "none") + ")");
                    throw new InvalidOperationException(Changed);
                }
                using (Again(4096)) { }
            }
        }

        static FileStream Again(int buffer)
        {
            SafeFileHandle h = ReOpenFile(file.SafeFileHandle, GenericRead, ShareRead, 0);
            if (!h.IsInvalid) return new FileStream(h, FileAccess.Read, buffer, false);
            int error = Marshal.GetLastWin32Error();
            h.Dispose();
            var f = new FileStream(held, FileMode.Open, FileAccess.Read, FileShare.Read, buffer);
            if (SameFile(f.SafeFileHandle, file.SafeFileHandle))
            {
                Log.Line("image: opened again by its name (" + error + "), and it is the file that is held");
                return f;
            }
            f.Dispose();
            Log.Line("image " + held + ": its name is not the file that is held any more");
            throw new IOException(Changed);
        }

        // Two handles of the same file: the serial number of their volume and the number of the file in it
        // (BY_HANDLE_FILE_INFORMATION, from byte 28: the serial, the size, the links, the number)
        static bool SameFile(SafeFileHandle a, SafeFileHandle b)
        {
            byte[] x = new byte[52], y = new byte[52];
            if (!GetFileInformationByHandle(a, x) || !GetFileInformationByHandle(b, y)) return false;
            return BitConverter.ToUInt32(x, 28) == BitConverter.ToUInt32(y, 28) && BitConverter.ToUInt32(x, 44) == BitConverter.ToUInt32(y, 44) &&
                   BitConverter.ToUInt32(x, 48) == BitConverter.ToUInt32(y, 48);
        }
    }

    static class Engine
    {
        public const int Chunk = 4 * 1024 * 1024;
        // The start of a disk holds its partition table, and the start of a partition says which file
        // system it has. Both are written last: until then Windows sees nothing there that it could mount
        // while the rest is being written.
        public const int Head = 1024 * 1024;
        public const int TailSize = 64 * 1024;
        const int Sector = 512;
        // the sectors of the disks that an image can be written to (Disks.SectorsFit)
        public const int SectorBytes = Sector;

        // The kernel parameter with which the USB entries of the boot menu keep the NVMe and SATA
        // controllers from starting, so that the internal disks do not exist (scripts/mkimage).
        public const string HideInternal = "initcall_blacklist=nvme_init,ahci_pci_driver_init";
        public const string FeatureStorageAnywhere = "# hades-features: storage-anywhere";
        // On an internal disk that parameter would take away the disk of Hades itself. An image that says
        // this (the first line of its menus, which starts as the one above) knows another way: with this
        // parameter its init detaches the NVMe and SATA disks that Hades is not on, and has the kernel
        // refuse them from then on (busybox/scripts/init, hide_other_disks).
        public const string FeatureOtherDisks = "# hades-features: storage-anywhere other-disks-hidden";
        public const string HideOthers = "hades.otherdisks=hide";
        // The switch of the diagnostics is the name of a file at the top of the system partition, which an
        // image carries as DIAG-OFF.TXT (packages/sysutils/hades-diag). These are the names as the
        // directory of a FAT keeps them: eight characters and three, upper case, no dot.
        public const string SwitchOff = "DIAG-OFFTXT", SwitchOn = "DIAG-ON TXT", VersionFile = "VERSION TXT";
        public static readonly Guid EfiSystem = new Guid("c12a7328-f81f-11d2-ba4b-00a0c93ec93b");
        public static readonly Guid LinuxData = new Guid("0fc63daf-8483-4772-8e79-3d69d8477de4");

        public delegate void Progress(string stage, long done, long total);
        // The stages that Progress names. They are not texts: Operations.Bar words them for the user.
        public const string Checking = "checking", Reading = "reading", Writing = "writing", Verifying = "verifying";

        public static bool IsGzip(string path)
        {
            return path.EndsWith(".gz", StringComparison.OrdinalIgnoreCase);
        }

        // The size of the image as it will be written. For a .gz, what its trailer says (modulo 4 GiB).
        public static long ImageSize(string path)
        {
            using (FileStream f = ImageFile.Open(path, 4096))
            {
                if (!IsGzip(path)) return f.Length;
                if (f.Length < 18) throw new InvalidDataException(L.T("The image file is incomplete."));
                var tail = new byte[4];
                f.Seek(-4, SeekOrigin.End);
                f.Read(tail, 0, 4);
                return BitConverter.ToUInt32(tail, 0);
            }
        }

        internal static Stream OpenImage(string path) { return Open(path); }
        internal static void SkipForward(Stream source, long count) { Skip(source, count); }
        internal static int ReadFull(Stream source, byte[] buffer, int count) { return Fill(source, buffer, count); }

        // Whether the image has /secureboot with shim and MokManager: the system partition is read from its start until the folder
        // has been read (or there is none). It can take as long as unpacking the image up to that folder, so the window does it
        // in the background. Sets plan.SecureState; never throws.
        public static void ProbeSecureBoot(ImagePlan plan)
        {
            try
            {
                var c = new SbCollector(plan, true);
                using (Stream source = Open(plan.Path))
                {
                    Skip(source, plan.System.Start);
                    var buffer = new byte[1 << 20];
                    long done = plan.System.Start;
                    while (!c.Settled && done < plan.System.End)
                    {
                        int want = (int)Math.Min(buffer.Length, plan.System.End - done);
                        int read = Fill(source, buffer, want);
                        if (read <= 0) break;
                        c.Feed(done, buffer, 0, read);
                        done += read;
                    }
                }
                plan.SecureState = c.S.HasSecureDir ? 1 : 2;
            }
            catch (Exception) { plan.SecureState = 2; }
        }

        static Stream Open(string path)
        {
            FileStream file = ImageFile.Open(path, 1 << 20);
            return IsGzip(path) ? (Stream)new GZipStream(file, CompressionMode.Decompress) : file;
        }

        public static string FileHash(string path, Progress progress, Func<bool> cancelled)
        {
            using (FileStream f = ImageFile.Open(path, 1 << 20))
                return FileHash(f, progress, cancelled);
        }

        // The same, of a file that is open, from its first byte
        public static string FileHash(FileStream f, Progress progress, Func<bool> cancelled)
        {
            f.Seek(0, SeekOrigin.Begin);
            using (var sha = SHA256.Create())
            {
                var buffer = new byte[Chunk];
                long done = 0;
                int read;
                while ((read = f.Read(buffer, 0, buffer.Length)) > 0)
                {
                    if (cancelled != null && cancelled()) throw new OperationCanceledException();
                    sha.TransformBlock(buffer, 0, read, null, 0);
                    done += read;
                    if (progress != null) progress(Checking, done, f.Length);
                }
                sha.TransformFinalBlock(buffer, 0, 0);
                return Words.Hex(sha.Hash);
            }
        }

        // The hash that the file next to the image gives for it ("<hash>  <name>"), or null.
        public static string ExpectedHash(string imagePath)
        {
            string side = imagePath + ".sha256";
            if (!File.Exists(side)) return null;
            foreach (string line in File.ReadAllLines(side))
            {
                string t = line.Trim();
                if (t.Length < 64) continue;
                string hash = t.Substring(0, 64).ToLowerInvariant();
                bool hex = true;
                foreach (char c in hash) hex &= (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                if (hex) return hash;
            }
            return null;
        }

        internal static int Fill(Stream source, byte[] buffer, int count)
        {
            int total = 0;
            while (total < count)
            {
                int read = source.Read(buffer, total, count - total);
                if (read <= 0) break;
                total += read;
            }
            return total;
        }

        // ---- the partition table of the image

        sealed class Gpt
        {
            public int Count, EntrySize;
            public long MyLba, AlternateLba, EntriesLba;
            public byte[] Header;      // one sector
        }

        static Gpt ReadGpt(byte[] buffer, int headerAt)
        {
            if (Encoding.ASCII.GetString(buffer, headerAt, 8) != "EFI PART")
                throw new InvalidDataException(L.T("The image does not have the partition table of a Hades image."));
            var g = new Gpt();
            g.Header = new byte[Sector];
            Buffer.BlockCopy(buffer, headerAt, g.Header, 0, Sector);
            int size = BitConverter.ToInt32(buffer, headerAt + 12);
            if (size < 92 || size > Sector)
                throw new InvalidDataException(L.T("The partition table of the image is not valid."));
            var check = new byte[size];
            Buffer.BlockCopy(buffer, headerAt, check, 0, size);
            uint stored = BitConverter.ToUInt32(check, 16);
            check[16] = check[17] = check[18] = check[19] = 0;
            if (Crc32.Of(check, 0, size) != stored)
                throw new InvalidDataException(L.T("The partition table of the image is damaged."));
            g.MyLba = BitConverter.ToInt64(buffer, headerAt + 24);
            g.AlternateLba = BitConverter.ToInt64(buffer, headerAt + 32);
            g.EntriesLba = BitConverter.ToInt64(buffer, headerAt + 72);
            g.Count = BitConverter.ToInt32(buffer, headerAt + 80);
            g.EntrySize = BitConverter.ToInt32(buffer, headerAt + 84);
            if (g.Count < 2 || g.Count > 256 || g.EntrySize != 128)
                throw new InvalidDataException(L.T("The partition table of the image is not that of a Hades image."));
            return g;
        }

        static void SetHeaderCrcs(byte[] header, byte[] entries)
        {
            int size = BitConverter.ToInt32(header, 12);
            Buffer.BlockCopy(BitConverter.GetBytes(Crc32.Of(entries, 0, entries.Length)), 0, header, 88, 4);
            header[16] = header[17] = header[18] = header[19] = 0;
            Buffer.BlockCopy(BitConverter.GetBytes(Crc32.Of(header, 0, size)), 0, header, 16, 4);
        }

        static ImagePart Part(byte[] entries, int index)
        {
            int at = index * 128;
            var type = new byte[16];
            Buffer.BlockCopy(entries, at, type, 0, 16);
            long first = BitConverter.ToInt64(entries, at + 32), last = BitConverter.ToInt64(entries, at + 40);
            var p = new ImagePart();
            p.Index = index;
            p.Type = new Guid(type);
            p.Start = first * Sector;
            p.Size = (last - first + 1) * Sector;
            return p;
        }

        // Reads the image once. scan: all of it, to find what an install on an internal disk changes (it
        // takes as long as unpacking the image); else only its first megabyte.
        public static ImagePlan Plan(string path, bool scan, Progress progress, Func<bool> cancelled)
        {
            var plan = new ImagePlan();
            plan.Path = path;
            plan.Size = ImageSize(path);
            if (plan.Size <= 2 * Head)
                throw new InvalidDataException(L.T("The image is too small to be a Hades image."));
            if (plan.Size % Sector != 0)
                throw new InvalidDataException(L.T("The size of the image is not a multiple of 512 bytes."));
            using (Stream source = Open(path))
            {
                plan.Head = new byte[Head];
                if (Fill(source, plan.Head, Head) != Head)
                    throw new InvalidDataException(L.T("The image is incomplete."));
                Gpt gpt = ReadGpt(plan.Head, Sector);
                long entriesAt = gpt.EntriesLba * Sector;
                if (entriesAt + gpt.Count * 128 > Head)
                    throw new InvalidDataException(L.T("The partition table of the image does not fit where it is expected."));
                var entries = new byte[gpt.Count * 128];
                Buffer.BlockCopy(plan.Head, (int)entriesAt, entries, 0, entries.Length);
                plan.System = Part(entries, 0);
                plan.Storage = Part(entries, 1);
                if (plan.System.Start < Head || plan.System.Size < 64L * Head || plan.Storage.Start < plan.System.End ||
                    plan.Storage.Size < Head || plan.Storage.End > plan.Size || plan.Storage.Type != LinuxData)
                    throw new InvalidDataException(L.T("The partitions of the image are not those of a Hades image."));
                plan.SwitchOffset = FindSwitch(path, plan.System, out plan.SwitchOn, out plan.SaysVersion);
                if (!scan) return plan;

                byte[] hide = Encoding.ASCII.GetBytes(HideInternal), feature = Encoding.ASCII.GetBytes(FeatureStorageAnywhere);
                byte[] others = Encoding.ASCII.GetBytes(FeatureOtherDisks);
                byte[] names = Encoding.ASCII.GetBytes(DiskUuid);
                byte[] choices = Encoding.ASCII.GetBytes(BootMenus.Feature);
                // (what is carried over to the next chunk: the longest string looked for, with what is read after it)
                int keep = Math.Max(Math.Max(Math.Max(hide.Length, others.Length), Math.Max(names.Length + UuidLength, Identity.Longest)),
                                    Math.Max(choices.Length, BootMenus.SayLine.Length + BootMenus.SayWords + 1)) - 1;
                var buffer = new byte[keep + Chunk];
                var secure = new SbCollector(plan, false);
                var super = new byte[2048]; // the start of the storage partition
                plan.Tail = new byte[TailSize];
                Identity.StartScan(plan);
                int carried = 0;
                long done = Head; // offset in the image of buffer[carried]
                int read;
                while ((read = Fill(source, buffer, carried, Chunk)) > 0)
                {
                    if (cancelled != null && cancelled()) throw new OperationCanceledException();
                    int have = carried + read;
                    long bufferStart = done - carried;
                    // only inside the system partition: that is where the boot menus are
                    if (bufferStart < plan.System.End && done + read > plan.System.Start)
                    {
                        foreach (int at in Find(buffer, have, hide))
                        {
                            long where = bufferStart + at;
                            if (where >= plan.System.Start && where + hide.Length <= plan.System.End &&
                                !plan.HideOffsets.Contains(where))
                                plan.HideOffsets.Add(where);
                        }
                        foreach (int at in Find(buffer, have, feature))
                            if (bufferStart + at >= plan.System.Start && bufferStart + at < plan.System.End)
                                plan.StorageAnywhere = true;
                        foreach (int at in Find(buffer, have, others))
                            if (bufferStart + at >= plan.System.Start && bufferStart + at < plan.System.End)
                                plan.HidesOtherDisks = true;
                        foreach (int at in Find(buffer, have, choices))
                            if (bufferStart + at >= plan.System.Start && bufferStart + at < plan.System.End)
                                plan.HasBootChoices = true;
                        BootMenus.Scan(plan, buffer, have, bufferStart);
                        Identity.Find(plan, buffer, have, bufferStart);
                        foreach (int at in Find(buffer, have, names))
                        {
                            int uuidAt = at + names.Length;
                            long where = bufferStart + uuidAt;
                            // one that the buffer cuts comes whole in the next buffer
                            if (uuidAt + UuidLength > have || bufferStart + at < plan.System.Start || where + UuidLength > plan.System.End ||
                                plan.StorageUuidOffsets.Contains(where))
                                continue;
                            string uuid = Encoding.ASCII.GetString(buffer, uuidAt, UuidLength);
                            if (!IsUuid(uuid)) continue;
                            if (plan.StorageUuid == null) plan.StorageUuid = uuid;
                            else if (plan.StorageUuid != uuid) plan.StorageUuid = "";
                            plan.StorageUuidOffsets.Add(where);
                        }
                    }
                    // the start of the storage partition, where its file system says which one it is
                    {
                        long from = Math.Max(done, plan.Storage.Start), to = Math.Min(done + read, plan.Storage.Start + super.Length);
                        if (from < to)
                            Buffer.BlockCopy(buffer, carried + (int)(from - done), super, (int)(from - plan.Storage.Start), (int)(to - from));
                    }
                    secure.Feed(done, buffer, carried, read);
                    Identity.Take(plan, done, buffer, carried, read);
                    done += read;
                    // the last bytes of the image, whatever the chunks were: only what is new in this buffer
                    if (read >= TailSize) Buffer.BlockCopy(buffer, have - TailSize, plan.Tail, 0, TailSize);
                    else
                    {
                        Buffer.BlockCopy(plan.Tail, read, plan.Tail, 0, TailSize - read);
                        Buffer.BlockCopy(buffer, carried, plan.Tail, TailSize - read, read);
                    }
                    carried = Math.Min(keep, have);
                    Buffer.BlockCopy(buffer, have - carried, buffer, 0, carried);
                    if (progress != null) progress(Reading, done, plan.Size);
                }
                if (done != plan.Size) throw new InvalidDataException(Incomplete(done, plan.Size));
                plan.HideOffsets.Sort();
                plan.StorageUuidOffsets.Sort();
                foreach (List<long> o in plan.OptionOffsets) o.Sort();
                plan.DiagLineOffsets.Sort();
                plan.DiagBufferOffsets.Sort();
                if (plan.WaitValues[0].Count == 1 && plan.WaitValues[1].Count == 1 && plan.WaitValues[2].Count == 1 &&
                    plan.WaitValues[0][0] == plan.WaitValues[1][0] && plan.WaitValues[1][0] == plan.WaitValues[2][0])
                    plan.BootWait = plan.WaitValues[0][0];
                plan.StorageUuidInFs = Ext4Uuid(super);
                Identity.EndScan(plan);
                secure.Finish();
                plan.Sb = secure.S;
                plan.SecureState = secure.S.Known || secure.S.HasSecureDir ? 1 : 2;
                plan.Answers = Setup.Find(secure.S.Storage);
                plan.Scanned = true;
            }
            return plan;
        }

        static string Incomplete(long has, long declared)
        {
            return L.F("The image is incomplete: it has {0} of {1} bytes.", has, declared);
        }

        static int Fill(Stream source, byte[] buffer, int offset, int count)
        {
            int total = 0;
            while (total < count)
            {
                int read = source.Read(buffer, offset + total, count - total);
                if (read <= 0) break;
                total += read;
            }
            return total;
        }

        internal static List<int> Find(byte[] buffer, int length, byte[] what)
        {
            var found = new List<int>();
            for (int i = 0; i + what.Length <= length; ++i)
            {
                if (buffer[i] != what[0]) continue;
                int k = 1;
                while (k < what.Length && buffer[i + k] == what[k]) ++k;
                if (k == what.Length) found.Add(i);
            }
            return found;
        }

        // ---- an update: the system partition of a new image for a storage partition that is already there

        public const string DiskUuid = "disk=UUID=";
        public const int UuidLength = 36;

        public static bool IsUuid(string text)
        {
            if (text == null || text.Length != UuidLength) return false;
            for (int i = 0; i < text.Length; ++i)
            {
                char c = text[i];
                bool dash = i == 8 || i == 13 || i == 18 || i == 23;
                if (dash ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
            }
            return true;
        }

        // The UUID of an ext4 file system, from the first 2048 bytes of its partition; null when those
        // are not the start of one.
        public static string Ext4Uuid(byte[] start)
        {
            if (start == null || start.Length < 2048 || start[1024 + 0x38] != 0x53 || start[1024 + 0x39] != 0xEF) return null;
            var sb = new StringBuilder(UuidLength);
            for (int i = 0; i < 16; ++i)
            {
                if (i == 4 || i == 6 || i == 8 || i == 10) sb.Append('-');
                sb.Append(start[1024 + 0x68 + i].ToString("x2"));
            }
            return sb.ToString();
        }

        // The label of an ext4 file system (its volume name), from the first 2048 bytes of its partition: "" where it has none;
        // null when those are not the start of one. It is only shown: what is not plain ASCII is shown as "?".
        public static string Ext4Label(byte[] start)
        {
            if (Ext4Uuid(start) == null) return null;
            var sb = new StringBuilder(16);
            for (int i = 0; i < 16 && start[1024 + 0x78 + i] != 0; ++i)
            {
                byte c = start[1024 + 0x78 + i];
                sb.Append(c >= 0x20 && c < 0x7F ? (char)c : '?');
            }
            return sb.ToString();
        }

        // The boot menus of the image name the storage partition by the UUID of the image's own. A disk
        // that already has Hades has another one, made when it was installed: the menus are made to name
        // that one, so that what the user has there (settings, add-ons) stays.
        public static List<Patch> KeepStorage(ImagePlan plan, string existing)
        {
            if (!plan.Scanned) throw new InvalidOperationException("The image was not scanned.");
            if (!IsUuid(existing))
                throw new InvalidOperationException(L.T("The Hades storage on that disk is not recognized."));
            // two menus, two entries each that use the storage
            if (plan.StorageUuidOffsets.Count != 4 || !IsUuid(plan.StorageUuid) || plan.StorageUuid != plan.StorageUuidInFs)
                throw new InvalidDataException(L.F(
                    "The boot menus of this image are not the ones this installer knows ({0} entries that name the storage, 4 were " +
                    "expected). It cannot be used to update.", plan.StorageUuidOffsets.Count));
            var patches = new List<Patch>();
            foreach (long at in plan.StorageUuidOffsets) patches.Add(Make(at, Encoding.ASCII.GetBytes(existing)));
            return patches;
        }

        // ---- the switch of the diagnostics

        public enum Switch { None, Off, On }

        static void Skip(Stream source, long count)
        {
            var buffer = new byte[64 * 1024];
            while (count > 0)
            {
                int want = (int)Math.Min(buffer.Length, count);
                if (Fill(source, buffer, want) != want) throw new EndOfStreamException();
                count -= want;
            }
        }

        // How the name of a file starts when the diagnostics are on.
        public const string SwitchStart = "DIAG-ON";

        // The name that a directory entry has by itself: "DIAG-ON.TXT" for "DIAG-ON TXT".
        internal static string ShortName(byte[] root, int e)
        {
            string name = Encoding.ASCII.GetString(root, e, 8).TrimEnd(' '), ending = Encoding.ASCII.GetString(root, e + 8, 3).TrimEnd(' ');
            return ending.Length == 0 ? name : name + "." + ending;
        }

        // What the entries of a long name carry of the short name that they belong to.
        internal static byte ShortSum(byte[] root, int e)
        {
            int sum = 0;
            for (int i = 0; i < 11; ++i) sum = (((sum & 1) << 7) + (sum >> 1) + root[e + i]) & 0xFF;
            return (byte)sum;
        }

        // The (up to 13) letters that one entry of a long name holds.
        internal static string LongPart(byte[] root, int e)
        {
            var part = new StringBuilder();
            foreach (int at in new[] { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 })
            {
                char c = (char)BitConverter.ToUInt16(root, e + at);
                if (c == 0) break;         // the end of the name
                if (c != 0xFFFF) part.Append(c);
            }
            return part.ToString();
        }

        // The switch in a system partition of Hades. partition: a stream that is at the first byte of the
        // partition; it is only read forward and in whole sectors, so it can be an image that is unpacked
        // as it is read, or a disk. size: how long the partition is (or how much of it the stream has):
        // nothing is looked for beyond that. at: where the name of the file is, from the start of the
        // partition. None: there is no such file, or the partition is not a FAT with a root directory of
        // a fixed size (FAT12 and FAT16, which is what the images have).
        // Off is the file as an image has it, by its whole name and with no long name next to it: it is what
        // gets changed. On is any file whose name starts with DIAG-ON, as Hades itself takes it (somebody who
        // renames the file by hand may end up with another ending, or with two: DIAG-ON.TXT.TXT, when Windows
        // hides the ending). The name of a file is its long name when it has one, as Linux shows it: the
        // short name of DIAG-ON.TXT.TXT is DIAG-O~1.TXT.
        // version: whether there is a file that says the version (ImagePlan.SaysVersion).
        public static Switch ReadSwitch(Stream partition, long size, out long at)
        {
            bool version;
            return ReadSwitch(partition, size, out at, out version);
        }

        public static Switch ReadSwitch(Stream partition, long size, out long at, out bool version)
        {
            at = -1;
            version = false;
            var boot = new byte[Sector];
            if (size < Sector || Fill(partition, boot, Sector) != Sector || boot[510] != 0x55 || boot[511] != 0xAA) return Switch.None;
            int bytesPerSector = BitConverter.ToUInt16(boot, 11), reserved = BitConverter.ToUInt16(boot, 14), fats = boot[16];
            int rootEntries = BitConverter.ToUInt16(boot, 17), fatSectors = BitConverter.ToUInt16(boot, 22);
            if (bytesPerSector != Sector || reserved < 1 || fats < 1 || fats > 2 || fatSectors < 1 ||
                rootEntries < 16 || rootEntries > 4096 || rootEntries % 16 != 0)
                return Switch.None;
            long rootAt = (long)(reserved + fats * fatSectors) * Sector;
            var root = new byte[rootEntries * 32];
            if (rootAt + root.Length > size) return Switch.None;
            try { Skip(partition, rootAt - Sector); }
            catch (EndOfStreamException) { return Switch.None; }
            if (Fill(partition, root, root.Length) != root.Length) return Switch.None;
            Switch found = Switch.None;
            // the long name that the entries before a file spell, last part first: what is gathered of it, the
            // number of the part that must come next (0: it is whole) and what it carries of its short name
            string longName = null;
            int next = 0;
            byte sum = 0;
            for (int e = 0; e < root.Length; e += 32)
            {
                if (root[e] == 0) break; // the end of the directory
                if (root[e] == 0xE5) { longName = null; continue; } // a deleted entry
                if ((root[e + 11] & 0x3F) == 0x0F)
                {
                    // a part of a long name
                    int order = root[e] & 0x3F;
                    if ((root[e] & 0x40) != 0) { longName = ""; next = order; sum = root[e + 13]; }
                    if (longName == null || order < 1 || order != next || root[e + 13] != sum) { longName = null; continue; }
                    longName = LongPart(root, e) + longName;
                    next = order - 1;
                    continue;
                }
                // (a long name that is not whole, or not of this entry, is nobody's: both systems leave it out)
                string spelled = longName != null && next == 0 && sum == ShortSum(root, e) ? longName : null;
                longName = null;
                if ((root[e + 11] & 0x18) != 0) continue; // the label of the volume or a folder
                string name = Encoding.ASCII.GetString(root, e, 11);
                version |= spelled == null && name == VersionFile;
                bool on = (spelled ?? ShortName(root, e)).StartsWith(SwitchStart, StringComparison.OrdinalIgnoreCase);
                if (found == Switch.On) continue;
                if (on || (found == Switch.None && spelled == null && name == SwitchOff))
                {
                    found = on ? Switch.On : Switch.Off;
                    at = rootAt + e;
                }
            }
            return found;
        }

        // Where an image has the switch, off, as an offset in the image; -1 when it does not have it so
        // (also an image that cannot be read that far: what is wrong with it is said where it is read whole).
        // on: the image has its diagnostics on already. version: as in ReadSwitch.
        static long FindSwitch(string path, ImagePart system, out bool on, out bool version)
        {
            on = version = false;
            try
            {
                using (Stream source = Open(path))
                {
                    Skip(source, system.Start);
                    long at;
                    Switch state = ReadSwitch(source, system.Size, out at, out version);
                    on = state == Switch.On;
                    return state == Switch.Off ? system.Start + at : -1;
                }
            }
            catch (IOException) { return -1; }
            catch (InvalidDataException) { return -1; }
        }

        // The first "count" bytes of the system partition of the image, as the image has them (DiagFolder: the
        // start of its file system, up to its first cluster).
        public static byte[] SystemStart(ImagePlan plan, int count)
        {
            if (count < 0 || count > plan.System.Size) throw new InvalidOperationException("Past the system partition of the image.");
            using (Stream source = Open(plan.Path))
            {
                Skip(source, plan.System.Start);
                var bytes = new byte[count];
                if (Fill(source, bytes, count) != count) throw new InvalidDataException(L.T("The image is incomplete."));
                return bytes;
            }
        }

        // The diagnostics turned on in what is written: the file DIAG-OFF.TXT of the image is DIAG-ON.TXT
        // on the disk.
        public static Patch DiagnosticsOn(ImagePlan plan)
        {
            if (plan.SwitchOffset < 0)
                throw new InvalidDataException(plan.SwitchOn
                    ? L.T("This Hades image has its diagnostics on already.")
                    : L.T("This Hades image has no diagnostics to turn on. A more recent one is needed."));
            return Make(plan.SwitchOffset, Encoding.ASCII.GetBytes(SwitchOn));
        }

        // With the diagnostics on, the kernel line of the diagnostics on as well: initcall_debug=1 and log_buf_len=1M on every
        // entry of the two boot menus (scripts/mkimage writes 0 and 0M), so that the very first start of what is written has
        // the kernel note each driver that it starts, with room in its log for that; the journal of a start that hangs then
        // names the driver that did not return. The system does the same when its switch is turned (hades-diag,
        // kernel-line.sh), and at a start after the switch was turned by hand. Only where the image has both words on its
        // eight entries, each once: an image from before them has none, and the system of a newer image gives them at its
        // first start with the diagnostics on; menus that have them elsewhere than this installer knows are left as they are,
        // and so is an image that was not read through (Plan with scan): nothing else knows where the words are.
        public static List<Patch> DiagnosticsKernelLine(ImagePlan plan)
        {
            var patches = new List<Patch>();
            if (!plan.Scanned || plan.DiagLineOffsets.Count != BootMenus.DiagLineEntries ||
                plan.DiagBufferOffsets.Count != BootMenus.DiagLineEntries) return patches;
            foreach (long at in plan.DiagLineOffsets) patches.Add(Make(at, Encoding.ASCII.GetBytes("1")));
            foreach (long at in plan.DiagBufferOffsets) patches.Add(Make(at, Encoding.ASCII.GetBytes("1")));
            return patches;
        }

        // What DiagnosticsKernelLine does with this image, for the log
        public static string DiagnosticsKernelLineSummary(ImagePlan plan)
        {
            if (!plan.Scanned) return "the kernel line of the diagnostics: the image was not read through, initcall_debug left as it is";
            int n = plan.DiagLineOffsets.Count, b = plan.DiagBufferOffsets.Count;
            if (n == 0 && b == 0) return "the kernel line of the diagnostics: not in this image (its system sets it at its first start with them on)";
            if (n != BootMenus.DiagLineEntries || b != BootMenus.DiagLineEntries)
                return "the kernel line of the diagnostics: " + n + " and " + b + " places, " + BootMenus.DiagLineEntries +
                       " of each expected: left as the image has it";
            return "the kernel line of the diagnostics: initcall_debug=1 log_buf_len=1M in its " + n + " places";
        }

        // Every change that is made to an image as it is written, and nothing else decides them.
        // inside: for a disk inside the PC. table: the whole image is written, with its partition table.
        // storage: an update: the identifier of the storage that the disk already has (null: an install).
        // diagnostics: with the switch of the diagnostics turned on, and their kernel line (DiagnosticsKernelLine). boot: an
        // update: what the old boot menus said of the start (their wait and kernel options), carried into the new ones where
        // the image can take it (BootMenus.Keep). The kernel line of the diagnostics is not carried: it follows the box.
        // secure: the change for Secure Boot (SecureBoot.Build): shim, GRUB and the kernel signed, and the key slot. It writes the entries of KERNEL
        // and of the certificate in the root directory, and the switch of the diagnostics another one: they do not cover the same bytes, but if they
        // ever did the later patch wins, and the switch is the one that goes later.
        // ids: the identifiers that the disk gets (Identity): the GUIDs of its partition table (table), the serial number of its boot partition
        // and, with no storage that the disk has already, the UUID of its storage; null: those of the image.
        // answers: what the first start of a new installation finds answered (Setup); null: nothing, as the image has it.
        public static List<Patch> Patches(ImagePlan plan, bool inside, bool table, string storage, bool diagnostics,
                                          BootChoices boot = null, SbBuild secure = null, Ids ids = null, Setup answers = null)
        {
            var patches = new List<Patch>();
            if (storage != null) patches.AddRange(KeepStorage(plan, storage));
            else if (ids != null && ids.StorageFs != null)
            {
                patches.AddRange(KeepStorage(plan, ids.StorageFs));
                patches.AddRange(Identity.StoragePatches(plan, ids.StorageFs));
            }
            if (ids != null && ids.HasSerial) patches.AddRange(Identity.SerialPatches(plan, ids.Serial));
            if (inside) patches.AddRange(ForInternalDisk(plan));
            if (table && (inside || (ids != null && ids.Disk != Guid.Empty))) patches.AddRange(Table(plan, inside, ids));
            if (secure != null)
            {
                patches.AddRange(secure.System);
                patches.AddRange(secure.Storage);
            }
            if (diagnostics)
            {
                patches.Add(DiagnosticsOn(plan));
                patches.AddRange(DiagnosticsKernelLine(plan));
            }
            if (boot != null) patches.AddRange(BootMenus.Keep(plan, boot));
            if (answers != null && answers.Any) patches.AddRange(answers.Patches(plan));
            return patches;
        }

        // ---- what an install on an internal disk changes in the image

        // The boot menus for a disk inside the PC. The parameter with which a USB drive hides the internal
        // disks would hide the disk of Hades itself. In its place goes the one with which the image takes
        // the other internal disks away by itself, when the image says that it can (FeatureOtherDisks); an
        // older image gets nothing there, and sees them all, read-only. Spaces up to the length of what was
        // there, so that no file changes its size.
        public static List<Patch> ForInternalDisk(ImagePlan plan)
        {
            if (!plan.Scanned) throw new InvalidOperationException("The image was not scanned.");
            // two menus (GRUB and syslinux), two entries each
            if (plan.HideOffsets.Count != 4)
                throw new InvalidDataException(L.F(
                    "The boot menus of this image are not the ones this installer knows ({0} entries that hide the internal disks, 4 " +
                    "were expected). It cannot be used to install on an internal disk.", plan.HideOffsets.Count));
            var patches = new List<Patch>();
            string put = (plan.HidesOtherDisks ? HideOthers : "").PadRight(HideInternal.Length);
            foreach (long at in plan.HideOffsets) patches.Add(Make(at, Encoding.ASCII.GetBytes(put)));
            return patches;
        }

        // The system partition marked as an EFI system partition, in both copies of the partition table:
        // the firmware of a PC looks for its boot loader there on a fixed disk.
        public static List<Patch> SystemAsEfi(ImagePlan plan) { return Table(plan, true, null); }

        // The partition table of the image with what changes on the disk, in both of its copies, their checksums made again: the
        // system partition as an EFI system partition (efi), and the GUIDs of the disk and of the two partitions (ids, where it has them)
        public static List<Patch> Table(ImagePlan plan, bool efi, Ids ids)
        {
            if (!plan.Scanned) throw new InvalidOperationException("The image was not scanned.");
            Gpt primary = ReadGpt(plan.Head, Sector);
            long tailStart = plan.Size - TailSize;
            long backupAt = primary.AlternateLba * Sector - tailStart;
            if (backupAt < 0 || backupAt + Sector > TailSize)
                throw new InvalidDataException(L.T("The backup copy of the partition table is not at the end of the image."));
            Gpt backup = ReadGpt(plan.Tail, (int)backupAt);
            var entries = new byte[primary.Count * 128];
            Buffer.BlockCopy(plan.Head, (int)(primary.EntriesLba * Sector), entries, 0, entries.Length);
            if (efi) Buffer.BlockCopy(EfiSystem.ToByteArray(), 0, entries, 0, 16);
            if (ids != null && ids.Disk != Guid.Empty)
            {
                Buffer.BlockCopy(ids.Disk.ToByteArray(), 0, primary.Header, 56, 16);
                Buffer.BlockCopy(ids.Disk.ToByteArray(), 0, backup.Header, 56, 16);
                Buffer.BlockCopy(ids.System.ToByteArray(), 0, entries, plan.System.Index * 128 + 16, 16);
                Buffer.BlockCopy(ids.Storage.ToByteArray(), 0, entries, plan.Storage.Index * 128 + 16, 16);
            }
            SetHeaderCrcs(primary.Header, entries);
            SetHeaderCrcs(backup.Header, entries);
            long backupEntries = backup.EntriesLba * Sector;
            if (backupEntries < tailStart || backupEntries + entries.Length > plan.Size)
                throw new InvalidDataException(L.T("The backup copy of the partition table is not where it is expected."));
            var patches = new List<Patch>();
            patches.Add(Make(primary.EntriesLba * Sector, entries));
            patches.Add(Make(Sector, primary.Header));
            patches.Add(Make(backupEntries, entries));
            patches.Add(Make(primary.AlternateLba * Sector, backup.Header));
            return patches;
        }

        // The entries of the partition table of the image, and where they, those of its copy at the end and the header of that copy are
        internal static byte[] TableEntries(ImagePlan plan, out long at, out long backupEntriesAt, out long backupAt)
        {
            Gpt primary = ReadGpt(plan.Head, Sector);
            at = primary.EntriesLba * Sector;
            backupAt = primary.AlternateLba * Sector;
            backupEntriesAt = ReadGpt(plan.Tail, (int)(backupAt - (plan.Size - TailSize))).EntriesLba * Sector;
            return Der.Slice(plan.Head, (int)at, (int)at + primary.Count * 128);
        }

        static Patch Make(long offset, byte[] bytes)
        {
            var p = new Patch();
            p.Offset = offset;
            p.Bytes = bytes;
            return p;
        }

        internal static void Apply(List<Patch> patches, byte[] buffer, long bufferOffset, int count)
        {
            if (patches == null) return;
            foreach (Patch p in patches)
            {
                long from = Math.Max(p.Offset, bufferOffset), to = Math.Min(p.Offset + p.Bytes.Length, bufferOffset + count);
                if (from < to) Buffer.BlockCopy(p.Bytes, (int)(from - p.Offset), buffer, (int)(from - bufferOffset), (int)(to - from));
            }
        }

        // ---- writing

        // One place the image, or a part of it, goes to.
        public sealed class Target
        {
            public Stream Stream;
            public long Capacity;
            public long From, Length; // the part of the image that goes there, to the start of the stream
            public WriteResult Result = new WriteResult();
            internal byte[] First;
            internal SHA256 Sha = SHA256.Create();
        }

        // The whole image to a disk. films: what goes behind it, before its first megabyte (Films.Put), or null
        public static WriteResult WriteWhole(ImagePlan plan, Stream target, long capacity, List<Patch> patches,
                                             Progress progress, Func<bool> cancelled, Films films = null)
        {
            var t = new Target();
            t.Stream = target;
            t.Capacity = capacity;
            t.From = 0;
            t.Length = plan.Size;
            Write(plan, new[] { t }, patches, progress, cancelled, films);
            return t.Result;
        }

        // Parts of the image, each to its target, in one pass over the image; then each is read back. films: with the first target,
        // what goes behind the image.
        public static void Write(ImagePlan plan, Target[] targets, List<Patch> patches, Progress progress, Func<bool> cancelled, Films films = null)
        {
            long total = 0;
            foreach (Target t in targets)
            {
                if (t.Length < Head || t.Length % Sector != 0 || t.From % Sector != 0 || t.From < 0 || t.From + t.Length > plan.Size)
                    throw new InvalidOperationException("The part of the image to write is not valid.");
                if (t.Length > t.Capacity)
                    throw new InvalidOperationException(L.T("The image does not fit on the destination."));
                t.First = new byte[Head];
                total += t.Length;
            }
            long written = 0;
            using (Stream source = Open(plan.Path))
            {
                var buffer = new byte[Chunk];
                long offset = 0;
                int read;
                while ((read = FillFromImage(source, buffer)) > 0)
                {
                    if (cancelled != null && cancelled()) throw new OperationCanceledException();
                    if (read % Sector != 0 || offset + read > plan.Size)
                        throw new InvalidDataException(L.T("The image is not the size that it says it is."));
                    Apply(patches, buffer, offset, read);
                    foreach (Target t in targets)
                    {
                        long from = Math.Max(offset, t.From), to = Math.Min(offset + read, t.From + t.Length);
                        if (from >= to) continue;
                        int at = (int)(from - offset), count = (int)(to - from);
                        long where = from - t.From;
                        t.Sha.TransformBlock(buffer, at, count, null, 0);
                        // the first megabyte of each target is kept for the end
                        if (where < Head)
                        {
                            int keep = (int)Math.Min(count, Head - where);
                            Buffer.BlockCopy(buffer, at, t.First, (int)where, keep);
                            at += keep;
                            count -= keep;
                            where += keep;
                        }
                        if (count > 0)
                        {
                            if (count % Sector != 0 || where % Sector != 0) throw new InvalidOperationException("Unaligned write.");
                            t.Stream.Seek(where, SeekOrigin.Begin);
                            t.Stream.Write(buffer, at, count);
                        }
                        written += to - from;
                    }
                    offset += read;
                    if (progress != null) progress(Writing, written, total);
                }
                if (offset != plan.Size) throw new InvalidDataException(Incomplete(offset, plan.Size));
            }
            string behind = films == null ? null : Pieces.Write(null, targets[0].Stream, films.Pieces, films.Behind, null, cancelled);
            foreach (Target t in targets)
            {
                t.Sha.TransformFinalBlock(new byte[0], 0, 0);
                t.Stream.Seek(0, SeekOrigin.Begin);
                t.Stream.Write(t.First, 0, Head);
                t.Stream.Flush();
                t.Result.Bytes = t.Length;
                t.Result.Written = Words.Hex(t.Sha.Hash);
            }
            long checkedBytes = 0;
            foreach (Target t in targets)
            {
                long before = checkedBytes;
                t.Result.ReadBack = ReadHash(t.Stream, t.Length, delegate(string stage, long done, long all)
                {
                    if (progress != null) progress(Verifying, before + done, total);
                }, cancelled);
                checkedBytes += t.Length;
            }
            if (behind != null && Pieces.Read(targets[0].Stream, films.Pieces, null, cancelled) != behind)
            {
                Log.Line("the space for films is not what was written");
                targets[0].Result.ReadBack = "";
            }
        }

        // (what fails here is the disk that the image is on, not the one that is written)
        internal static int FillFromImage(Stream source, byte[] buffer)
        {
            try { return Fill(source, buffer, Chunk); }
            catch (EndOfStreamException) { throw; }
            catch (IOException e) { throw new ImageGoneException(e); }
        }

        public static string ReadHash(Stream target, long length, Progress progress, Func<bool> cancelled)
        {
            using (var sha = SHA256.Create())
            {
                var buffer = new byte[Chunk];
                long left = length;
                target.Seek(0, SeekOrigin.Begin);
                while (left > 0)
                {
                    if (cancelled != null && cancelled()) throw new OperationCanceledException();
                    int want = (int)Math.Min(buffer.Length, left);
                    int read = Fill(target, buffer, want);
                    if (read != want)
                        throw new IOException(L.T("Not everything that was written could be read back."));
                    sha.TransformBlock(buffer, 0, read, null, 0);
                    left -= read;
                    if (progress != null) progress(Verifying, length - left, length);
                }
                sha.TransformFinalBlock(buffer, 0, 0);
                return Words.Hex(sha.Hash);
            }
        }
    }
}
