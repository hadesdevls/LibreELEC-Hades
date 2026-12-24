// LibreELEC Hades installer for Windows: a storage that a person encrypted in LibreELEC Hades (System > Encryption of the storage, since 3.0;
// packages/sysutils/hades-crypt). It is a LUKS2, with the UUID that its ext4 had, by which the boot menus find it. This program never opens it:
// it says what it is, and never takes it for one that is empty or damaged; an update leaves it as it is; moving copies it whole, closed; and
// taking LibreELEC Hades off a disk erases its keys.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Hades.Installer
{
    static class Luks
    {
        public const string Name = "LUKS";
        // One of its two headers: its first part, and the most that the whole of it takes
        const int First = 4096, Most = 4 << 20;
        const int UuidAt = 168, SumAt = 448;
        static readonly byte[] Magic = { (byte)'L', (byte)'U', (byte)'K', (byte)'S', 0xBA, 0xBE }, Second = { (byte)'S', (byte)'K', (byte)'U', (byte)'L', 0xBA, 0xBE };

        static bool Starts(byte[] b, byte[] with)
        {
            for (int i = 0; i < with.Length; ++i) if (b == null || i >= b.Length || b[i] != with[i]) return false;
            return true;
        }

        // Whether a partition that starts like this is encrypted, or is being: while LibreELEC Hades works on it, nothing else of its first block is there
        public static bool Is(byte[] start) { return Starts(start, Magic); }

        // The UUID of its header, from its first 512 bytes, or null
        public static string Uuid(byte[] start)
        {
            if (!Is(start) || start.Length < UuidAt + 40 || start[6] != 0 || start[7] != 2) return null;
            string uuid = Encoding.ASCII.GetString(start, UuidAt, 40).TrimEnd('\0');
            return Engine.IsUuid(uuid) ? uuid : null;
        }

        static long Big(byte[] b, int at)
        {
            long n = 0;
            for (int i = 0; i < 8; ++i) n = n << 8 | b[at + i];
            return n;
        }

        // The first part of each of its two headers with another UUID, and its sum again: {where in the partition, the bytes}. Throws
        // InvalidDataException where they are not two whole headers of one LUKS2 that nothing is being done to
        public static List<KeyValuePair<long, byte[]>> WithUuid(Func<long, int, byte[]> read, string uuid)
        {
            var both = new List<KeyValuePair<long, byte[]>>();
            long size = Big(read(0, First), 8);
            if (size < 2 * First || size > Most || size % First != 0) throw new InvalidDataException("a header of " + size + " bytes");
            string old = null;
            foreach (byte[] magic in new[] { Magic, Second })
            {
                long at = both.Count * size;
                byte[] h = read(at, (int)size);
                if (!Starts(h, magic) || h[6] != 0 || h[7] != 2 || Big(h, 8) != size || Big(h, 256) != at || Encoding.ASCII.GetString(h, 72, 7) != "sha256\0")
                    throw new InvalidDataException("header " + (both.Count + 1) + " is not one of a LUKS2");
                byte[] stored = Der.Slice(h, SumAt, SumAt + 32);
                Array.Clear(h, SumAt, 64);
                if (!FatEdit.Same(Sum(h), stored)) throw new InvalidDataException("header " + (both.Count + 1) + " is damaged");
                string now = Encoding.ASCII.GetString(h, UuidAt, 40);
                if (old != null && now != old) throw new InvalidDataException("its two headers have two UUIDs");
                old = now;
                if (Encoding.ASCII.GetString(h, First, h.Length - First).Contains("online-reencrypt")) throw new InvalidDataException("it is being converted");
                Array.Clear(h, UuidAt, 40);
                Encoding.ASCII.GetBytes(uuid).CopyTo(h, UuidAt);
                Sum(h).CopyTo(h, SumAt);
                both.Add(new KeyValuePair<long, byte[]>(at, Der.Slice(h, 0, First)));
            }
            return both;
        }

        static byte[] Sum(byte[] b) { using (var sha = SHA256.Create()) return sha.ComputeHash(b); }

        // Whether LibreELEC Hades is in the middle of encrypting the storage, or of taking the encryption off: what is on its boot partition then is
        // part of the storage (hades-crypt.list, hades-crypt.out), and nothing but the system itself is to write there
        public static bool Working(Fat16 fat)
        {
            bool read = false;
            List<DiagItem> root = DiagFolder.Entries(fat.Root);
            foreach (string name in new[] { "hades-crypt", "hades-crypt.2" })
                foreach (DiagItem i in root.FindAll(delegate(DiagItem x) { return !x.Folder && string.Equals(x.Name, name, StringComparison.OrdinalIgnoreCase); }))
                {
                    if (i.Size == 0 || i.Size > 72 << 10 || !DiagFolder.ReadFile(fat, i)) continue;
                    read = true;
                    if (("\n" + Encoding.ASCII.GetString(i.Data)).Contains("\ndo ")) return true;
                }
            return !read && root.Exists(delegate(DiagItem i) { return i.Name == "hades-crypt.list" || i.Name == "hades-crypt.out"; });
        }

        // Where the copies of the header are on the boot partition, with the keys that it has: {first byte, how many}
        public static List<long[]> Copies(Fat16 fat)
        {
            var all = new List<long[]>();
            foreach (DiagItem i in DiagFolder.Entries(fat.Root))
            {
                string name = i.Name.ToLowerInvariant();
                if (name.EndsWith(".new")) name = name.Substring(0, name.Length - 4);
                if (i.Folder || i.Size == 0 || name != "hades-crypt.header" && name != "hades-crypt.out") continue;
                List<int> chain = fat.Chain(i.First, (int)Math.Min((i.Size + fat.ClusterBytes - 1) / fat.ClusterBytes, fat.Clusters));
                if (chain != null) foreach (int c in chain)
                {
                    long at = fat.ClusterAt(c);
                    if (all.Count > 0 && all[all.Count - 1][0] + all[all.Count - 1][1] == at) all[all.Count - 1][1] += fat.ClusterBytes;
                    else all.Add(new[] { at, (long)fat.ClusterBytes });
                }
            }
            return all;
        }

        public static string LetItFinish
        {
            get
            {
                return L.T("The storage of that Hades is being encrypted, or its encryption is being taken off. Start Hades with this drive, let it finish, turn " +
                           "it off from its menu and come back.");
            }
        }
    }
}
