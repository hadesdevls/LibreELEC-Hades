// LibreELEC Hades installer for Windows: a QR code (ISO/IEC 18004) of a short text, for a phone to read from the screen. It is the encoder of
// Kodi in Hades (xbmc/utils/QrCode.h), written again here, and the one of the installer for Linux (qr_code): the three give the same modules.
// Byte mode, error correction level M (15 % of the code may be unreadable), the smallest version that holds the text, up to version 25 (117
// modules a side, 997 bytes), and the mask with the least penalty. Nothing else of the standard is written.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace Hades.Installer
{
    sealed class Qr
    {
        public const int Quiet = 4;      // the light modules that the standard asks for around the code
        const int Most = 25;
        // Table 9, level M: the error correction codewords of a block, and the blocks
        static readonly int[] ecc = { 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26, 26, 28, 28, 28, 28 };
        static readonly int[] blocks = { 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16, 17, 17, 18, 20, 21 };

        public readonly int Version, Size; // Size: the modules of a side, without the quiet zone
        readonly bool[] dark, isFixed;     // Size * Size, row by row

        public bool At(int x, int y) { return dark[y * Size + x]; }

        // The code of a text; null where it does not fit
        public static Qr Of(byte[] text)
        {
            int version = 1;
            while (version <= Most && text.Length > Capacity(version)) ++version;
            if (version > Most) return null;
            byte[] codewords = Codewords(text, version);
            Qr best = null;
            int least = int.MaxValue;
            for (int mask = 0; mask < 8; ++mask)
            {
                var q = new Qr(version);
                q.Draw(codewords);
                q.Mask(mask);
                q.SetFormat(mask);
                int penalty = q.Penalty();
                if (penalty < least) { least = penalty; best = q; }
            }
            return best;
        }

        static int SizeOf(int version) { return 17 + 4 * version; }

        // The bytes of text that a version holds
        internal static int Capacity(int version) { return DataCodewords(version) - (version < 10 ? 2 : 3); }

        static int DataCodewords(int version) { return RawBits(version) / 8 - ecc[version - 1] * blocks[version - 1]; }

        // The centres of the alignment patterns, on either axis (Annex E)
        static int[] Alignment(int version)
        {
            if (version == 1) return new int[0];
            int count = version / 7 + 2, last = SizeOf(version) - 7;
            // (even steps from the last one back, as wide as fit between it and 6; no version up to 25 is an exception to it)
            int step = (last - 6 + 2 * (count - 1) - 1) / (2 * (count - 1)) * 2;
            var centres = new int[count];
            for (int i = count - 1, at = last; i > 0; --i, at -= step) centres[i] = at;
            centres[0] = 6;
            return centres;
        }

        // The modules that carry codewords, in bits (the ones left over included)
        static int RawBits(int version)
        {
            int size = SizeOf(version), bits = size * size - 3 * 64 - 2 * (size - 16) - 31; // finders, timing, format
            if (version >= 7) bits -= 36;
            int n = Alignment(version).Length;
            if (n > 0) bits -= (n * n - 3) * 25 - 2 * (n - 2) * 5; // (those over a timing pattern share 5 with it)
            return bits;
        }

        // Multiplication in GF(256) modulo x^8 + x^4 + x^3 + x^2 + 1
        static byte Multiply(int a, int b)
        {
            int r = 0;
            for (int i = 7; i >= 0; --i) r = ((r << 1) ^ ((r >> 7) * 0x11D) ^ (((b >> i) & 1) * a)) & 0xFF;
            return (byte)r;
        }

        // The Reed-Solomon codewords of a block
        static byte[] Correction(byte[] data, int from, int length, int count)
        {
            // the generator, (x - 2^0) (x - 2^1) ..., without its first coefficient, which is 1
            var generator = new byte[count];
            generator[count - 1] = 1;
            byte root = 1;
            for (int i = 0; i < count; ++i)
            {
                for (int j = 0; j < count; ++j) generator[j] = (byte)(Multiply(generator[j], root) ^ (j + 1 < count ? generator[j + 1] : 0));
                root = Multiply(root, 2);
            }
            var rest = new byte[count];
            for (int at = from; at < from + length; ++at)
            {
                int factor = data[at] ^ rest[0];
                Buffer.BlockCopy(rest, 1, rest, 0, count - 1);
                rest[count - 1] = 0;
                for (int j = 0; j < count; ++j) rest[j] ^= Multiply(generator[j], factor);
            }
            return rest;
        }

        // The codewords of a text: its bits, the padding, the correction, by blocks in turns (7.4 to 7.6)
        static byte[] Codewords(byte[] text, int version)
        {
            int capacity = DataCodewords(version), used = 0;
            var data = new byte[capacity];
            Action<int, int> put = delegate(int value, int bits)
            {
                for (int i = bits - 1; i >= 0; --i, ++used) data[used / 8] |= (byte)(((value >> i) & 1) << (7 - used % 8));
            };
            put(4, 4); // byte mode
            put(text.Length, version < 10 ? 8 : 16);
            foreach (byte b in text) put(b, 8);
            put(0, Math.Min(4, capacity * 8 - used));
            for (int i = 0, at = (used + 7) / 8; at < capacity; ++i, ++at) data[at] = (byte)(i % 2 == 0 ? 0xEC : 0x11);

            int count = blocks[version - 1], correction = ecc[version - 1], shortLength = capacity / count;
            int longBlocks = capacity % count; // the last ones hold one more
            var starts = new int[count];
            var lengths = new int[count];
            var checks = new byte[count][];
            for (int i = 0, at = 0; i < count; ++i)
            {
                starts[i] = at;
                lengths[i] = shortLength + (i >= count - longBlocks ? 1 : 0);
                checks[i] = Correction(data, at, lengths[i], correction);
                at += lengths[i];
            }
            var all = new List<byte>();
            for (int i = 0; i <= shortLength; ++i)
                for (int b = 0; b < count; ++b) if (i < lengths[b]) all.Add(data[starts[b] + i]);
            for (int i = 0; i < correction; ++i)
                for (int b = 0; b < count; ++b) all.Add(checks[b][i]);
            return all.ToArray();
        }

        Qr(int version)
        {
            Version = version;
            Size = SizeOf(version);
            dark = new bool[Size * Size];
            isFixed = new bool[Size * Size];
            // timing, finders with their separators, alignment
            for (int i = 0; i < Size; ++i)
            {
                Fix(6, i, i % 2 == 0);
                Fix(i, 6, i % 2 == 0);
            }
            Finder(3, 3);
            Finder(Size - 4, 3);
            Finder(3, Size - 4);
            int[] centres = Alignment(version);
            foreach (int cy in centres)
                foreach (int cx in centres)
                {
                    if ((cx == 6 && cy == 6) || (cx == 6 && cy == Size - 7) || (cx == Size - 7 && cy == 6)) continue;
                    for (int dy = -2; dy <= 2; ++dy)
                        for (int dx = -2; dx <= 2; ++dx) Fix(cx + dx, cy + dy, Math.Max(Math.Abs(dx), Math.Abs(dy)) != 1);
                }
            SetFormat(0); // (their place, before the codewords are drawn around them)
            if (version >= 7)
            {
                // the 18 bits of the version (7.10)
                int rest = version;
                for (int i = 0; i < 12; ++i) rest = (rest << 1) ^ ((rest >> 11) * 0x1F25);
                int bits = version << 12 | rest;
                for (int i = 0; i < 18; ++i)
                {
                    bool on = (bits >> i & 1) != 0;
                    Fix(Size - 11 + i % 3, i / 3, on);
                    Fix(i / 3, Size - 11 + i % 3, on);
                }
            }
        }

        void Fix(int x, int y, bool on)
        {
            dark[y * Size + x] = on;
            isFixed[y * Size + x] = true;
        }

        void Finder(int cx, int cy)
        {
            for (int dy = -4; dy <= 4; ++dy)
                for (int dx = -4; dx <= 4; ++dx)
                {
                    int x = cx + dx, y = cy + dy, ring = Math.Max(Math.Abs(dx), Math.Abs(dy));
                    if (x >= 0 && x < Size && y >= 0 && y < Size) Fix(x, y, ring != 2 && ring != 4);
                }
        }

        // The 15 bits of the format, level M and the mask, protected and masked (7.9)
        void SetFormat(int mask)
        {
            int rest = mask; // (level M is 00)
            for (int i = 0; i < 10; ++i) rest = (rest << 1) ^ ((rest >> 9) * 0x537);
            int bits = (mask << 10 | rest) ^ 0x5412;
            Func<int, bool> bit = delegate(int i) { return (bits >> i & 1) != 0; };
            for (int i = 0; i <= 5; ++i) Fix(8, i, bit(i));
            Fix(8, 7, bit(6));
            Fix(8, 8, bit(7));
            Fix(7, 8, bit(8));
            for (int i = 9; i < 15; ++i) Fix(14 - i, 8, bit(i));
            for (int i = 0; i < 8; ++i) Fix(Size - 1 - i, 8, bit(i));
            for (int i = 8; i < 15; ++i) Fix(8, Size - 15 + i, bit(i));
            Fix(8, Size - 8, true);
        }

        // The codewords, in columns two modules wide from the right edge, up and down by turns
        void Draw(byte[] codewords)
        {
            int bit = 0;
            bool up = true;
            for (int right = Size - 1; right >= 1; right -= 2, up = !up)
            {
                if (right == 6) right = 5; // (the column of the vertical timing pattern)
                for (int i = 0; i < Size; ++i)
                    for (int j = 0; j < 2; ++j)
                    {
                        int at = (up ? Size - 1 - i : i) * Size + right - j;
                        if (isFixed[at] || bit >= codewords.Length * 8) continue;
                        dark[at] = (codewords[bit / 8] >> (7 - bit % 8) & 1) != 0;
                        ++bit;
                    }
            }
        }

        static bool Masked(int mask, int x, int y)
        {
            switch (mask)
            {
                case 0: return (x + y) % 2 == 0;
                case 1: return y % 2 == 0;
                case 2: return x % 3 == 0;
                case 3: return (x + y) % 3 == 0;
                case 4: return (x / 3 + y / 2) % 2 == 0;
                case 5: return x * y % 2 + x * y % 3 == 0;
                case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
                default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
            }
        }

        void Mask(int mask)
        {
            for (int y = 0; y < Size; ++y)
                for (int x = 0; x < Size; ++x) if (!isFixed[y * Size + x] && Masked(mask, x, y)) dark[y * Size + x] ^= true;
        }

        // What makes a mask hard to read (7.8.3)
        int Penalty()
        {
            // 1:1:3:1:1 with four light modules on a side
            bool[] finder = { true, false, true, true, true, false, true, false, false, false, false };
            int penalty = 0, total = 0;
            for (int line = 0; line < 2 * Size; ++line)
            {
                int first = line < Size ? line * Size : line - Size, step = line < Size ? 1 : Size, run = 1;
                for (int i = 1; i <= Size; ++i)
                {
                    if (i < Size && dark[first + i * step] == dark[first + (i - 1) * step]) { ++run; continue; }
                    if (run >= 5) penalty += run - 2;
                    run = 1;
                }
                for (int i = 0; i + 11 <= Size; ++i)
                {
                    bool forward = true, backward = true;
                    for (int k = 0; k < 11; ++k)
                    {
                        forward &= dark[first + (i + k) * step] == finder[k];
                        backward &= dark[first + (i + k) * step] == finder[10 - k];
                    }
                    penalty += (forward ? 40 : 0) + (backward ? 40 : 0);
                }
            }
            for (int y = 0; y < Size; ++y)
                for (int x = 0; x < Size; ++x)
                {
                    bool here = At(x, y);
                    if (here) ++total;
                    if (x + 1 < Size && y + 1 < Size && here == At(x + 1, y) && here == At(x, y + 1) && here == At(x + 1, y + 1)) penalty += 3;
                }
            int modules = Size * Size;
            return penalty + Math.Abs(total * 20 - modules * 10) / modules * 10;
        }
    }

    // A code on the screen: dark on white whatever the colours of the window are, since a phone reads it so, and in whole pixels, so that no
    // module is wider than another
    sealed class QrView : Control
    {
        Qr code;

        public QrView()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            AccessibleRole = AccessibleRole.Graphic;
        }

        public Qr Code { get { return code; } set { code = value; Invalidate(); } }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.Clear(Color.White);
            if (code == null) return;
            g.SmoothingMode = SmoothingMode.None;
            int module = Math.Max(1, Math.Min(Width, Height) / (code.Size + 2 * Qr.Quiet)), left = (Width - module * code.Size) / 2, top = (Height - module * code.Size) / 2;
            for (int y = 0; y < code.Size; ++y)
                for (int x = 0; x < code.Size; ++x)
                {
                    if (!code.At(x, y)) continue;
                    int from = x; // (those that follow one another in one, so that no line is left between them)
                    while (x + 1 < code.Size && code.At(x + 1, y)) ++x;
                    g.FillRectangle(Brushes.Black, left + from * module, top + y * module, (x - from + 1) * module, module);
                }
        }
    }
}
