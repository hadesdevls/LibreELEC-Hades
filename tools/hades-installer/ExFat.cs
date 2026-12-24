// LibreELEC Hades installer for Windows: the exFAT of the space for films: a new one, and one that goes to another disk.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// As the exFAT specification of Microsoft says it. The installer for Linux (ExShape, exfat_new, ExFat) makes the same bytes, and the
// tests of the two have the same vectors.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Hades.Installer
{
    // Where the parts of an exFAT are, in bytes from the start of its partition: its FAT, and its clusters (Heap, how many: Count).
    sealed class ExShape
    {
        const int Sector = Engine.SectorBytes;
        public const long MiB = 1024 * 1024;
        public long Size, Fat, FatBytes, Heap;
        public int Cluster;
        public uint Count;

        public ExShape(long size, int cluster = 0)
        {
            Size = size / Sector * Sector;
            Cluster = cluster > 0 ? cluster : size <= 256 * MiB ? 4096 : size <= 32768 * MiB ? 32768 : 131072;
            Fat = MiB;
            FatBytes = Up(((Size - Fat - 9) / (Cluster + 4) + 3) * 4, Sector);
            Heap = Up(Fat + FatBytes, MiB);
            Count = (uint)Math.Max(0, (Size - Heap) / Cluster);
        }

        // n, or the next multiple of step
        public static long Up(long n, long step) { return (n + step - 1) / step * step; }
        public long At(uint c) { return Heap + (long)(c - 2) * Cluster; }

        // Its two boot regions, for a partition that starts at start
        public byte[] Boot(long start, uint root, uint serial)
        {
            var b = new byte[12 * Sector];
            b[0] = 0xEB; b[1] = 0x76; b[2] = 0x90;
            Encoding.ASCII.GetBytes("EXFAT   ").CopyTo(b, 3);
            Put(b, 64, (ulong)(start / Sector), 8);
            Put(b, 72, (ulong)(Size / Sector), 8);
            Put(b, 80, (ulong)(Fat / Sector), 4);
            Put(b, 84, (ulong)(FatBytes / Sector), 4);
            Put(b, 88, (ulong)(Heap / Sector), 4);
            Put(b, 92, Count, 4);
            Put(b, 96, root, 4);
            Put(b, 100, serial, 4);
            Put(b, 104, 0x100, 2);
            b[108] = 9;
            for (int s = Cluster / Sector; s > 1; s >>= 1) ++b[109];
            b[110] = 1;
            b[111] = 0x80;
            b[112] = 0xFF;
            for (int i = 120; i < 510; ++i) b[i] = 0xF4;
            for (int s = 0; s < 9; ++s) { b[s * Sector + 510] = 0x55; b[s * Sector + 511] = 0xAA; }
            uint sum = Sum(b, 11 * Sector, true);
            for (int i = 11 * Sector; i < b.Length; i += 4) Put(b, i, sum, 4);
            var two = new byte[2 * b.Length];
            b.CopyTo(two, 0);
            b.CopyTo(two, b.Length);
            return two;
        }

        public static void Put(byte[] b, int at, ulong value, int bytes)
        {
            for (int i = 0; i < bytes; ++i) b[at + i] = (byte)(value >> 8 * i);
        }

        // The checksum of exFAT. boot: of its boot sectors, whose flags and percent of use it leaves out
        public static uint Sum(byte[] data, int count, bool boot)
        {
            uint sum = 0;
            for (int i = 0; i < count; ++i)
                if (!boot || i != 106 && i != 107 && i != 112) sum = (sum << 31 | sum >> 1) + data[i];
            return sum;
        }
    }

    static class ExFat
    {
        // The capitals, as the specification recommends them: <first>:<how many>[/2]:<what is added>, /2 every other one
        const string UpCase =
            "0061:26:-32 00E0:23:-32 00F8:7:-32 00FF:1:+121 0101:24/2:-1 0133:3/2:-1 013A:8/2:-1 014B:23/2:-1 017A:3/2:-1 0180:1:+195 " +
            "0183:2/2:-1 0188:1:-1 018C:1:-1 0192:1:-1 0195:1:+97 0199:1:-1 019A:1:+163 019E:1:+130 01A1:3/2:-1 01A8:1:-1 01AD:1:-1 " +
            "01B0:1:-1 01B4:2/2:-1 01B9:1:-1 01BD:1:-1 01BF:1:+56 01C6:1:-2 01C9:1:-2 01CC:1:-2 01CE:8/2:-1 01DD:1:-79 01DF:9/2:-1 " +
            "01F3:1:-2 01F5:1:-1 01F9:20/2:-1 0223:9/2:-1 023A:1:+10795 023C:1:-1 023E:1:+10792 0242:1:-1 0247:5/2:-1 0253:1:-210 " +
            "0254:1:-206 0256:2:-205 0259:1:-202 025B:1:-203 0260:1:-205 0263:1:-207 0268:1:-209 0269:1:-211 026B:1:+10743 026F:1:-211 " +
            "0272:1:-213 0275:1:-214 027D:1:+10727 0280:1:-218 0283:1:-218 0288:1:-218 0289:1:-69 028A:2:-217 028C:1:-71 0292:1:-219 " +
            "037B:3:+130 03AC:1:-38 03AD:3:-37 03B1:17:-32 03C2:1:-31 03C3:9:-32 03CC:1:-64 03CD:2:-63 03D9:12/2:-1 03F2:1:+7 03F8:1:-1 " +
            "03FB:1:-1 0430:32:-32 0450:16:-80 0461:17/2:-1 048B:27/2:-1 04C2:7/2:-1 04CF:1:-15 04D1:34/2:-1 0561:38:-48 1D7D:1:+3814 " +
            "1E01:75/2:-1 1EA1:45/2:-1 1F00:8:+8 1F10:6:+8 1F20:8:+8 1F30:8:+8 1F40:6:+8 1F51:4/2:+8 1F60:8:+8 1F70:2:+74 1F72:4:+86 " +
            "1F76:2:+100 1F78:2:+128 1F7A:2:+112 1F7C:2:+126 1F80:8:+8 1F90:8:+8 1FA0:8:+8 1FB0:2:+8 1FB3:1:+9 1FCC:1:-9 1FD0:2:+8 " +
            "1FE0:2:+8 1FE5:1:+7 1FFC:1:-9 214E:1:-28 2170:16:-16 2184:1:-1 24D0:26:-26 2C30:47:-48 2C61:1:-1 2C68:3/2:-1 2C76:1:-1 " +
            "2C81:50/2:-1 2D00:38:-7264 FF41:26:-32";

        // Their table: one character of 16 bits for each, and 0xFFFF and a number for that many that stay as they are
        public static byte[] Capitals()
        {
            var capital = new int[0x10000];
            for (int c = 0; c < capital.Length; ++c) capital[c] = c;
            foreach (string run in UpCase.Split(' '))
            {
                string[] w = run.Split(':');
                string[] n = w[1].Split('/');
                int c = Convert.ToInt32(w[0], 16), step = n.Length > 1 ? 2 : 1, by = int.Parse(w[2], System.Globalization.CultureInfo.InvariantCulture);
                for (int i = int.Parse(n[0], System.Globalization.CultureInfo.InvariantCulture); i > 0; --i, c += step) capital[c] += by;
            }
            var bytes = new List<byte>();
            Action<int> put = delegate(int v) { bytes.Add((byte)v); bytes.Add((byte)(v >> 8)); };
            for (int c = 0; c < 0x10000; )
            {
                int n = 0;
                while (c + n < 0x10000 && capital[c + n] == c + n) ++n;
                if (n > 512) { put(0xFFFF); put(n); }
                else
                {
                    n = Math.Max(n, 1);
                    for (int i = 0; i < n; ++i) put(capital[c + i]);
                }
                c += n;
            }
            return bytes.ToArray();
        }

        // A new exFAT for the partition of "size" bytes at "start" of a disk: what is written of it, from the start of the disk
        public static void New(long start, long size, uint serial, string label, List<Piece> pieces, List<Patch> patches)
        {
            var s = new ExShape(size);
            byte[] capitals = Capitals();
            long bitmap = (s.Count + 7L) / 8;
            var chains = new List<uint> { 0xFFFFFFF8, 0xFFFFFFFF };
            var first = new uint[3];
            long[] lengths = { bitmap, capitals.Length, 96 };
            for (int i = 0; i < 3; ++i)
            {
                first[i] = (uint)chains.Count;
                for (long k = ExShape.Up(lengths[i], s.Cluster) / s.Cluster; k > 1; --k) chains.Add((uint)chains.Count + 1);
                chains.Add(0xFFFFFFFF);
            }
            int taken = chains.Count - 2;
            var root = new byte[96];
            byte[] name = Encoding.Unicode.GetBytes(label);
            root[0] = 0x83;
            root[1] = (byte)label.Length;
            name.CopyTo(root, 2);
            root[32] = 0x81;
            ExShape.Put(root, 52, first[0], 4);
            ExShape.Put(root, 56, (ulong)bitmap, 8);
            root[64] = 0x82;
            ExShape.Put(root, 68, ExShape.Sum(capitals, capitals.Length, false), 4);
            ExShape.Put(root, 84, first[1], 4);
            ExShape.Put(root, 88, (ulong)capitals.Length, 8);
            var bits = new byte[(taken + 7) / 8];
            for (int i = 0; i < taken; ++i) bits[i >> 3] |= (byte)(1 << (i & 7));
            pieces.Add(new Piece(start, s.At((uint)taken + 2), Piece.Zero));
            patches.Add(Films.At(start, s.Boot(start, first[2], serial)));
            patches.Add(Films.At(start + s.Fat, Words32(chains)));
            patches.Add(Films.At(start + s.At(first[0]), bits));
            patches.Add(Films.At(start + s.At(first[1]), capitals));
            patches.Add(Films.At(start + s.At(first[2]), root));
        }

        public static byte[] Words32(IList<uint> values)
        {
            var b = new byte[values.Count * 4];
            for (int i = 0; i < values.Count; ++i) ExShape.Put(b, 4 * i, values[i], 4);
            return b;
        }
    }

    // The exFAT of a space for films as it is on a disk: its shape, and what is in use of it (Used, in clusters from 0). Throws
    // InvalidDataException where it is not one that is copied.
    sealed class ExFatOnDisk
    {
        const int Sector = Engine.SectorBytes;
        readonly Func<long, int, byte[]> read;
        readonly byte[] boot, dir, bits;
        readonly long fat, heap;
        readonly uint count, root;
        readonly int entry;
        readonly List<uint> rootChain, bitsChain;
        public readonly int Cluster;
        public readonly List<long[]> Used = new List<long[]>();

        static void Need(bool good, string why) { if (!good) throw new InvalidDataException(why); }
        static uint U32(byte[] b, int at) { return BitConverter.ToUInt32(b, at); }

        public ExFatOnDisk(Func<long, int, byte[]> read, long size)
        {
            this.read = read;
            byte[] b = boot = read(0, 12 * Sector);
            Need(Encoding.ASCII.GetString(b, 3, 8) == "EXFAT   " && b[510] == 0x55 && b[511] == 0xAA, "it is not an exFAT");
            uint sum = ExShape.Sum(b, 11 * Sector, true);
            for (int i = 11 * Sector; i < b.Length; i += 4) Need(U32(b, i) == sum, "its first sectors do not have the checksum that they say");
            ulong length = BitConverter.ToUInt64(b, 72);
            uint fatAt = U32(b, 80), fatLength = U32(b, 84), heapAt = U32(b, 88);
            count = U32(b, 92);
            root = U32(b, 96);
            Need(b[105] == 1 && b[108] == 9 && b[109] <= 16 && b[110] == 1 && length <= (ulong)(size / Sector), "it is an exFAT that this program does not know");
            Need((b[106] & 6) == 0, "it was not put away as it has to be");
            Cluster = Sector << b[109];
            fat = (long)fatAt * Sector;
            heap = (long)heapAt * Sector;
            Need(count > 0 && count < 0xFFFFFFF6 && fatAt >= 24 && (long)fatLength * Sector >= (count + 2L) * 4 && (long)heapAt >= (long)fatAt + fatLength &&
                 heap + (long)count * Cluster <= (long)length * Sector, "its first sectors say what cannot be");
            rootChain = Chain(root, 4096);
            dir = All(rootChain);
            entry = -1;
            for (int o = 0; o < dir.Length && entry < 0; o += 32) if (dir[o] == 0x81) entry = o;
            Need(entry >= 0 && (dir[entry + 1] & 1) == 0, "it does not say what is in use");
            long n = BitConverter.ToInt64(dir, entry + 24);
            Need(n >= (count + 7L) / 8 && n <= (count + 7L) / 8 + Cluster, "what says what is in use is not as long as it has to be");
            bitsChain = Chain(U32(dir, entry + 20), ExShape.Up(n, Cluster) / Cluster);
            byte[] all = All(bitsChain);
            Need(all.LongLength >= n, "what says what is in use does not hold");
            bits = new byte[(count + 7L) / 8];
            Buffer.BlockCopy(all, 0, bits, 0, bits.Length);
            Runs.InBits(bits, count, 0, Used);
            foreach (List<uint> chain in new[] { rootChain, bitsChain })
                foreach (uint c in chain) Need((bits[(c - 2) >> 3] >> (int)((c - 2) & 7) & 1) != 0, "what says what is in use does not hold");
        }

        byte[] At(uint c) { return read(heap + (long)(c - 2) * Cluster, Cluster); }

        byte[] All(List<uint> chain)
        {
            var all = new byte[(long)chain.Count * Cluster];
            for (int i = 0; i < chain.Count; ++i) At(chain[i]).CopyTo(all, (long)i * Cluster);
            return all;
        }

        List<uint> Chain(uint c, long most)
        {
            var chain = new List<uint>();
            while (c != 0xFFFFFFFF)
            {
                Need(c >= 2 && c < count + 2L && chain.Count < most, "a chain of clusters is broken");
                chain.Add(c);
                c = U32(read(fat + 4L * c, 4), 0);
            }
            return chain;
        }

        // What does not change while nobody writes to it, from the start of the disk (its partition starts at "at")
        public IEnumerable<Patch> Still(long at)
        {
            yield return Films.At(at, boot);
            foreach (List<uint> chain in new[] { rootChain, bitsChain })
                foreach (uint c in chain) yield return Films.At(at + heap + (long)(c - 2) * Cluster, At(c));
        }

        // This file system for the partition of "size" bytes at "to" of another disk, no smaller than the one of now, at "source": every
        // cluster keeps its number
        public void Move(long to, long size, uint serial, long source, List<Piece> pieces, List<Patch> patches)
        {
            var s = new ExShape(size, Cluster);
            int have = bitsChain.Count, need = (int)(ExShape.Up((s.Count + 7L) / 8, Cluster) / Cluster);
            // (what says what is in use, longer: at the end of the new clusters, which are all free)
            if (need > have && (long)s.Count - need < count)
            {
                s.Count = (uint)Math.Min(s.Count, (long)have * Cluster * 8);
                need = have;
                s.Size = s.Heap + (long)s.Count * Cluster;
            }
            Need(s.Count >= count, "it does not fit");
            var map = new byte[(s.Count + 7L) / 8];
            bits.CopyTo(map, 0);
            var newRoot = (byte[])dir.Clone();
            List<uint> chain = bitsChain;
            var used = new List<long[]>(Used);
            if (need > have)
            {
                chain = new List<uint>();
                for (uint c = s.Count + 2 - (uint)need; c < s.Count + 2; ++c) chain.Add(c);
                foreach (uint c in bitsChain)
                {
                    map[(c - 2) >> 3] &= (byte)~(1 << (int)((c - 2) & 7));
                    patches.Add(Films.At(to + s.Fat + 4L * c, new byte[4]));
                }
                foreach (uint c in chain) map[(c - 2) >> 3] |= (byte)(1 << (int)((c - 2) & 7));
                var next = new List<uint>(chain.GetRange(1, chain.Count - 1)) { 0xFFFFFFFF };
                patches.Add(Films.At(to + s.Fat + 4L * chain[0], ExFat.Words32(next)));
            }
            foreach (uint c in chain) used.Add(new long[] { c - 2, 1 });
            ExShape.Put(newRoot, entry + 20, chain[0], 4);
            ExShape.Put(newRoot, entry + 24, (ulong)map.LongLength, 8);
            for (int i = 0; i < need; ++i) patches.Add(Films.At(to + s.At(chain[i]), Cut(map, (long)i * Cluster)));
            int k = entry / Cluster;
            patches.Add(Films.At(to + s.At(rootChain[k]), Cut(newRoot, (long)k * Cluster)));
            patches.Add(Films.At(to, s.Boot(to, root, serial)));
            long table = (count + 2L) * 4, end = 0;
            var parts = new List<Piece> { new Piece(0, s.Fat, Piece.Zero), new Piece(s.Fat, table, fat), new Piece(s.Fat + table, s.Heap - s.Fat - table, Piece.Zero) };
            foreach (long[] r in Runs.Joined(used))
            {
                long had = Math.Max(0, Math.Min(r[1], count - r[0]));
                if (had > 0) parts.Add(new Piece(s.Heap + r[0] * Cluster, had * Cluster, heap + r[0] * Cluster));
                if (r[1] > had) parts.Add(new Piece(s.Heap + (r[0] + had) * Cluster, (r[1] - had) * Cluster, Piece.Zero));
            }
            foreach (Piece p in parts)
            {
                if (p.To > end && p.To - end <= Pieces.Gap) pieces.Add(new Piece(to + end, p.To - end, Piece.Zero));
                pieces.Add(new Piece(to + p.To, p.Length, p.From == Piece.Zero ? Piece.Zero : source + p.From));
                end = p.To + p.Length;
            }
        }

        byte[] Cut(byte[] all, long from)
        {
            var b = new byte[Math.Min(Cluster, all.LongLength - from)];
            Array.Copy(all, from, b, 0, b.Length);
            return b;
        }
    }
}
