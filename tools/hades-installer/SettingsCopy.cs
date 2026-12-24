// LibreELEC Hades installer for Windows: a copy of the settings of a drive that has Hades, in one file of this PC. The drive is only read;
// Hades itself puts the copy back (System > Restore Backup), with the same checks as any other backup: this program writes nothing into its
// storage. The copy holds what the backup of Hades and its copy before an update hold (hades_update.py: the same folders, the same things left
// out), as a .tar.gz, and with a password, which is what is offered first, inside a file that OpenSSL alone can open: docs/settings-copy.md says
// how it is made. The installer for Linux makes the same.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Hades.Installer
{
    sealed class SettingsCopy
    {
        // What is copied of /storage, and what is not: the thumbnails and what the system makes again (hades_update.py, BACKUP_DIRS, BACKUP_SKIP,
        // BACKUP_SKIP_FILE)
        static readonly string[] Folders = { ".kodi", ".config", ".cache", ".ssh" };
        static readonly HashSet<string> Skipped = new HashSet<string>
        {
            ".kodi/addons/packages", ".kodi/addons/temp", ".kodi/temp", ".cache/hades-bdlive/buda.img", ".cache/hades-bdlive/buda", ".cache/hades-bdj/store",
            ".kodi/userdata/Thumbnails", ".cache/hades-update"
        };
        static readonly Regex SkippedFile = new Regex(@"\A\.kodi/userdata/Database/Textures[0-9]*\.db(?:-journal|-wal|-shm)?\z");
        // What can take many GB and keeps things that a .tar does not carry: it is left out, and the copy names it, so that the restore leaves in
        // place the one that is there (KEPT_DATA, KEPT_MARK)
        const string Docker = ".kodi/userdata/addon_data/service.system.docker/docker", Mark = "needs-LibreELEC-Hades-3.0/";

        public const string Ending = ".hades-copy", FirstLine = "LibreELEC Hades settings copy 1\n";
        public const int Head = 1024, Iterations = 600000, PasswordLeast = 8;

        sealed class Item
        {
            public string Name;     // in the .tar, without its first /
            public Ext4Node Node;   // null: only the name of what was left out
        }

        readonly List<Item> items = new List<Item>();
        Ext4 fs;
        public int Files;
        public long Bytes;          // of its files
        public bool PutAway = true; // the storage was put away as it has to be, by a Hades that was shut down
        public bool Encrypted;      // nothing of it can be read from here
        public bool LeftOut;        // the data of the Docker add-on
        public string Where;        // the file that was made; null: not copied yet

        // What would be copied of a drive. It throws where its storage cannot be read, whole.
        public static SettingsCopy Of(DiskInfo d, Func<bool> cancelled)
        {
            using (FileStream f = DriveCheck.Open(d)) return Of(d, f, cancelled);
        }

        static SettingsCopy Of(DiskInfo d, Stream disk, Func<bool> cancelled)
        {
            PartitionInfo system, storage;
            if (!Disks.FindHades(d, out system, out storage)) throw new InvalidOperationException("the disk has no Hades");
            return Of(new DiskSlice(disk, storage.Offset, storage.Size), storage.Size, cancelled);
        }

        public static SettingsCopy Of(Stream storage, long size, Func<bool> cancelled)
        {
            string why;
            var c = new SettingsCopy();
            if (Luks.Is(DiagFolder.Reader(storage, size)(0, 512)))
            {
                c.Encrypted = true;
                return c;
            }
            c.fs = Ext4.Open(DiagFolder.Reader(storage, size), size, out why);
            if (c.fs == null) throw new InvalidDataException(why);
            c.PutAway = c.fs.PutAway;
            if (!c.PutAway) return c;
            List<KeyValuePair<string, uint>> top = c.fs.List(c.fs.Node(2));
            var seen = new HashSet<uint>();
            foreach (string name in Folders)
                foreach (KeyValuePair<string, uint> e in top)
                {
                    if (e.Key != name) continue;
                    Ext4Node folder = c.fs.Node(e.Value);
                    if (folder.Folder) c.Add(folder, name, seen, 0, cancelled ?? delegate { return false; });
                }
            // (after all the others, as Hades puts it)
            if (c.LeftOut) c.items.Add(new Item { Name = Mark + "storage/" + Docker });
            return c;
        }

        void Add(Ext4Node folder, string path, HashSet<uint> seen, int deep, Func<bool> cancelled)
        {
            if (!seen.Add(folder.Number) || deep > 200) throw new InvalidDataException("a folder that is inside itself");
            foreach (KeyValuePair<string, uint> e in fs.List(folder))
            {
                if (cancelled()) throw new OperationCanceledException();
                string name = path + "/" + e.Key;
                if (Skipped.Contains(name)) continue;
                Ext4Node n = fs.Node(e.Value);
                if (n.Folder)
                {
                    if (fs.List(n).Count == 0) Take(name, n);
                    else if (name == Docker) LeftOut = true;
                    else Add(n, name, seen, deep + 1, cancelled);
                }
                else if (n.Link) Take(name, n);
                else if (n.File && !SkippedFile.IsMatch(name))
                {
                    Take(name, n);
                    ++Files;
                    Bytes += n.Size;
                }
            }
        }

        void Take(string name, Ext4Node n) { items.Add(new Item { Name = "storage/" + name, Node = n }); }

        // ---- the .tar, in the GNU format, byte for byte as the module tarfile of Python writes it

        // How long it is
        long TarBytes()
        {
            long n = 1024;
            foreach (Item i in items) n += 512 + (i.Name.Length > 99 ? 1024 + i.Name.Length : 0) + (i.Node != null && i.Node.File ? (i.Node.Size + 511) / 512 * 512 : 0);
            return n;
        }

        void Tar(Stream to, Action<long> done, Func<bool> cancelled)
        {
            long at = 0;
            Action<byte[], int> put = delegate(byte[] b, int count)
            {
                to.Write(b, 0, count);
                at += count;
                if (done != null) done(at);
            };
            Action pad = delegate { if (at % 512 != 0) put(new byte[512 - at % 512], (int)(512 - at % 512)); };
            foreach (Item i in items)
            {
                if (cancelled()) throw new OperationCanceledException();
                string link = i.Node != null && i.Node.Link ? fs.Target(i.Node) : "", name = i.Name;
                char kind = i.Node == null || i.Node.Folder ? '5' : i.Node.Link ? '2' : '0';
                if (kind == '5') name += "/";
                foreach (KeyValuePair<char, string> big in new[] { new KeyValuePair<char, string>('K', link), new KeyValuePair<char, string>('L', name) })
                {
                    if (big.Value.Length <= 100) continue;
                    byte[] text = Ext4.Bytes.GetBytes(big.Value + "\0");
                    put(Header("././@LongLink", big.Key, "", text.Length, null, 0), 512);
                    put(text, text.Length);
                    pad();
                }
                long size = kind == '0' ? i.Node.Size : 0;
                put(Header(name, kind, link, size, i.Node, i.Node == null ? 0x1C0 : i.Node.Mode & 0xFFF), 512);
                if (size > 0)
                {
                    fs.Read(i.Node, put, cancelled);
                    pad();
                }
            }
            put(new byte[1024], 1024);
            if (at % 10240 != 0) put(new byte[10240 - at % 10240], (int)(10240 - at % 10240));
        }

        static byte[] Header(string name, char kind, string link, long size, Ext4Node node, int mode)
        {
            var h = new byte[512];
            Action<int, int, string> text = delegate(int at, int room, string s) { Ext4.Bytes.GetBytes(s, 0, Math.Min(room, s.Length), h, at); };
            text(0, 100, name);
            Number(h, 100, 8, mode);
            Number(h, 108, 8, node == null ? 0 : node.User);
            Number(h, 116, 8, node == null ? 0 : node.Group);
            Number(h, 124, 12, size);
            Number(h, 136, 12, node == null ? 0 : node.Time);
            text(148, 8, "        ");
            h[156] = (byte)kind;
            text(157, 100, link);
            text(257, 8, "ustar  \0");
            int sum = 0;
            foreach (byte b in h) sum += b;
            text(148, 7, Convert.ToString(sum, 8).PadLeft(6, '0') + "\0");
            return h;
        }

        // A number in octal digits, or in base 256 where it does not fit in them or is less than 0
        static void Number(byte[] h, int at, int room, long n)
        {
            if (n >= 0 && n < 1L << 3 * (room - 1))
            {
                Encoding.ASCII.GetBytes(Convert.ToString(n, 8).PadLeft(room - 1, '0'), 0, room - 1, h, at);
                return;
            }
            for (int i = room - 1; i > 0; --i) { h[at + i] = (byte)n; n >>= 8; }
            h[at] = (byte)(n < 0 ? 0xFF : 0x80);
        }

        // ---- the file

        public static string NameOf(DateTime now, bool secret)
        {
            return "LibreELEC-Hades-settings-" + now.ToString("yyyy-MM-dd-HH.mm.ss", CultureInfo.InvariantCulture) + (secret ? Ending : ".tar.gz");
        }

        // The copy of the drive as it is now, in a new file of that folder. password: null or "": without one. The file is read back; where it
        // cannot be whole, nothing of it is left.
        public static SettingsCopy Save(DiskInfo d, string into, string password, DateTime now, Action<int> progress, Func<bool> cancelled)
        {
            using (FileStream f = DriveCheck.Open(d))
            {
                SettingsCopy c = Of(d, f, cancelled);
                if (c.Encrypted) throw new IOException(FromHades);
                if (!c.PutAway) throw new IOException(NotPutAway);
                c.Write(into, password, now, progress, cancelled);
                return c;
            }
        }

        public static string FromHades { get { return L.T("Make the copy in Hades: the settings of LibreELEC, System, Create System and Kodi Backup."); } }
        public static string NotPutAway { get { return L.T("Start Hades with this drive, turn it off from its menu and come back: that way everything is saved."); } }

        public void Write(string into, string password, DateTime now, Action<int> progress, Func<bool> cancelled)
        {
            string name = NameOf(now, !string.IsNullOrEmpty(password)), made = null;
            Func<bool> stop = cancelled ?? delegate { return false; };
            long total = TarBytes(), room = RoomOf(into);
            // (it is not known how small it gets: that it fits as it is, is enough to say yes; it is tried all the same, and what does not fit says so)
            if (room >= 0 && room < total / 4) throw new IOException(L.F("There is not enough room there: about {0} are needed.", Words.Size(total)));
            try
            {
                using (var folder = new OwnFolder(into))
                using (FileStream f = folder.Make(name))
                {
                    made = Path.Combine(folder.Where, name);
                    int before = -1;
                    Action<long> done = delegate(long at)
                    {
                        int now1000 = (int)(at * 900 / Math.Max(1, total));
                        if (progress != null && now1000 != before) progress(before = now1000);
                    };
                    if (string.IsNullOrEmpty(password)) Plain(f, done, stop);
                    else Secret(f, password, done, stop);
                    if (progress != null) progress(1000);
                }
                Where = made;
            }
            catch (Exception)
            {
                if (made != null)
                    try { File.Delete(made); }
                    catch (Exception e) { Log.Line("settings copy: " + made + " is left: " + e.Message); }
                throw;
            }
            Log.Line("settings copy: " + Files + " files, " + Bytes + " bytes" + (LeftOut ? ", without the data of Docker" : "") + ", to " + made);
        }

        static long RoomOf(string folder)
        {
            try { return new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))).AvailableFreeSpace; }
            catch (Exception) { return -1; } // (a folder of the network: it is seen when it is written)
        }

        void Plain(FileStream f, Action<long> done, Func<bool> stop)
        {
            byte[] sum;
            using (var sha = SHA256.Create())
            {
                using (var both = new CryptoStream(new Kept(f), sha, CryptoStreamMode.Write))
                {
                    Packed(both, done, stop);
                    both.FlushFinalBlock();
                }
                sum = sha.Hash;
            }
            f.Flush(true);
            f.Seek(0, SeekOrigin.Begin);
            using (var sha = SHA256.Create())
                if (!Same(sha.ComputeHash(f), sum)) throw new IOException(L.F("What was read back of {0} is not what was written.", Path.GetFileName(f.Name)));
        }

        void Packed(Stream to, Action<long> done, Func<bool> stop)
        {
            using (var zip = new GZipStream(to, CompressionMode.Compress, true)) Tar(zip, done, stop);
        }

        // What "openssl enc -aes-256-cbc -pbkdf2 -md sha256" writes, after a text that says what it is and vouches for it (docs/settings-copy.md)
        void Secret(FileStream f, string password, Action<long> done, Func<bool> stop)
        {
            byte[] salt = new byte[16], salted = new byte[8], keys, macKey;
            using (RandomNumberGenerator random = RandomNumberGenerator.Create()) { random.GetBytes(salt); random.GetBytes(salted); }
            Keys(password, salt, salted, Iterations, out macKey, out keys);
            var head = new byte[Head];
            f.Write(head, 0, Head); // (its place: it is written last, so that a file that was cut short is never taken for a copy)
            byte[] mac;
            using (var said = new HMACSHA256(macKey))
            {
                using (var all = new CryptoStream(new Kept(f), said, CryptoStreamMode.Write))
                {
                    all.Write(Encoding.ASCII.GetBytes("Salted__"), 0, 8);
                    all.Write(salted, 0, 8);
                    using (var aes = Aes.Create())
                    {
                        aes.Mode = CipherMode.CBC;
                        aes.Padding = PaddingMode.PKCS7;
                        using (ICryptoTransform lockIt = aes.CreateEncryptor(Der.Slice(keys, 0, 32), Der.Slice(keys, 32, 48)))
                        {
                            var closed = new CryptoStream(new Kept(all), lockIt, CryptoStreamMode.Write);
                            Packed(closed, done, stop);
                            closed.FlushFinalBlock();
                        }
                    }
                    all.FlushFinalBlock();
                }
                mac = said.Hash;
            }
            head = HeadOf(Iterations, salt, mac);
            f.Seek(0, SeekOrigin.Begin);
            f.Write(head, 0, Head);
            f.Flush(true);
            // read back: its text, and the rest by its mac
            f.Seek(0, SeekOrigin.Begin);
            var back = new byte[Head];
            for (int got = 0, n; got < Head; got += n) if ((n = f.Read(back, got, Head - got)) <= 0) break;
            using (var said = new HMACSHA256(macKey))
                if (!Same(back, head) || !Same(said.ComputeHash(f), mac))
                    throw new IOException(L.F("What was read back of {0} is not what was written.", Path.GetFileName(f.Name)));
        }

        public static byte[] HeadOf(int iterations, byte[] salt, byte[] mac)
        {
            string text = FirstLine +
                "The settings of LibreELEC Hades, with a password. To put them back: Settings > LibreELEC > System > Restore Backup.\n" +
                "To open it on a computer (it asks for the password):\n" +
                "tail -c +1025 THIS_FILE | openssl enc -d -aes-256-cbc -pbkdf2 -md sha256 -iter " + iterations.ToString(CultureInfo.InvariantCulture) + " -out settings.tar.gz\n" +
                "What each part is: docs/settings-copy.md of LibreELEC Hades\n" +
                "iterations: " + iterations.ToString(CultureInfo.InvariantCulture) + "\nsalt: " + Words.Hex(salt).ToLowerInvariant() + "\nmac: " + Words.Hex(mac).ToLowerInvariant() + "\n";
            return Encoding.ASCII.GetBytes(text.PadRight(Head, '\n'));
        }

        // The two keys of a password: that of the mac, 32 bytes, with the salt of the text; and that of AES with its IV, 48 bytes, with the salt that
        // openssl reads after "Salted__". At the same time: each takes some seconds, which is what makes guessing it slow.
        public static void Keys(string password, byte[] salt, byte[] salted, int iterations, out byte[] macKey, out byte[] keys)
        {
            // (the same letters give the same bytes, whichever keyboard they were typed with)
            byte[] secret = new UTF8Encoding(false).GetBytes(password.Normalize(NormalizationForm.FormC)), first = null;
            Exception wrong = null;
            var other = new System.Threading.Thread(delegate()
            {
                try { first = Derived(secret, salt, iterations, 32); }
                catch (Exception e) { wrong = e; }
            });
            other.IsBackground = true;
            other.Start();
            try { keys = Derived(secret, salted, iterations, 48); }
            finally { other.Join(); Array.Clear(secret, 0, secret.Length); }
            if (wrong != null) throw new IOException(wrong.Message, wrong);
            macKey = first;
        }

        static byte[] Derived(byte[] secret, byte[] salt, int iterations, int count)
        {
            using (var k = new Rfc2898DeriveBytes(secret, salt, iterations, HashAlgorithmName.SHA256)) return k.GetBytes(count);
        }

        static bool Same(byte[] a, byte[] b)
        {
            if (a.Length != b.Length) return false;
            int d = 0;
            for (int i = 0; i < a.Length; ++i) d |= a[i] ^ b[i];
            return d == 0;
        }

        // A stream that is written to and stays open when what writes to it is closed
        sealed class Kept : Stream
        {
            readonly Stream to;
            public Kept(Stream to) { this.to = to; }
            public override bool CanRead { get { return false; } }
            public override bool CanSeek { get { return false; } }
            public override bool CanWrite { get { return true; } }
            public override long Length { get { throw new NotSupportedException(); } }
            public override long Position { get { throw new NotSupportedException(); } set { throw new NotSupportedException(); } }
            public override void Flush() { }
            public override int Read(byte[] b, int at, int count) { throw new NotSupportedException(); }
            public override long Seek(long offset, SeekOrigin origin) { throw new NotSupportedException(); }
            public override void SetLength(long value) { throw new NotSupportedException(); }
            public override void Write(byte[] b, int at, int count) { to.Write(b, at, count); }
        }
    }
}
