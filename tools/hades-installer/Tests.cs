// LibreELEC Hades installer for Windows: its tests. --selftest writes images to files and to memory, never
// to a disk; --capture draws the window with made-up disks, in both languages. What they write is for whoever
// works on the program: it is in English. They are built only into LibreELEC-Hades-Installer-tests.exe
// (build.ps1, /define:HADES_TESTS), never into the program that is published.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace Hades.Installer
{
    // A stream that remembers where it was written, and can give one byte back wrong.
    sealed class ProbeStream : Stream
    {
        readonly Stream inner;
        public readonly List<long> Writes = new List<long>();
        public long FlipAt = -1;

        public ProbeStream(Stream inner) { this.inner = inner; }
        public override bool CanRead { get { return true; } }
        public override bool CanSeek { get { return true; } }
        public override bool CanWrite { get { return true; } }
        public override long Length { get { return inner.Length; } }
        public override long Position { get { return inner.Position; } set { inner.Position = value; } }
        public override void Flush() { inner.Flush(); }
        public override long Seek(long offset, SeekOrigin origin) { return inner.Seek(offset, origin); }
        public override void SetLength(long value) { inner.SetLength(value); }
        public override int Read(byte[] buffer, int offset, int count)
        {
            long at = inner.Position;
            int read = inner.Read(buffer, offset, count);
            if (FlipAt >= at && FlipAt < at + read) buffer[offset + (int)(FlipAt - at)] ^= 0x40;
            return read;
        }
        public override void Write(byte[] buffer, int offset, int count)
        {
            Writes.Add(inner.Position);
            inner.Write(buffer, offset, count);
        }
    }

    static partial class SelfTest
    {
        static StreamWriter output;
        static int failures;

        public static void Say(string text)
        {
            output.WriteLine(text);
            output.Flush();
        }

        public static void Check(string what, bool ok)
        {
            Say((ok ? "ok:   " : "FAIL: ") + what);
            if (!ok) ++failures;
        }

        const int S = 512;
        const long Sectors = 180224; // 88 MiB
        const long P1 = 8192, P1Size = 131072, P2 = 139264, P2Size = 32768;

        static void PutGuid(byte[] buffer, long at, Guid g) { Buffer.BlockCopy(g.ToByteArray(), 0, buffer, (int)at, 16); }
        static void Put64(byte[] buffer, long at, long v) { Buffer.BlockCopy(BitConverter.GetBytes(v), 0, buffer, (int)at, 8); }
        static void Put32(byte[] buffer, long at, uint v) { Buffer.BlockCopy(BitConverter.GetBytes(v), 0, buffer, (int)at, 4); }

        // An image with the partition table of a Hades image, both copies, and boot menus made of noise
        // with the strings that the installer looks for.
        public const string ImageUuid = "acee72c1-eba0-4086-bd80-15a3a0d180d8";

        // others: the image says that it hides the other internal disks by itself. fat: its system partition
        // starts as a FAT16 does, with a root directory that holds the switch of the diagnostics: 1 off, as an
        // image has it; 2 on; 3 no such file, only what must not be taken for it; 4 to 11: see PutFat.
        public const int RootAt = (1 + 2 * 8) * S; // where that root directory is, from the start of the partition
        public const int SwitchEntry = 6;          // ... and which of its entries the switch is

        static void Entry(byte[] img, long root, int index, string name, byte attributes)
        {
            Buffer.BlockCopy(Encoding.ASCII.GetBytes(name), 0, img, (int)(root + index * 32), 11);
            img[root + index * 32 + 11] = attributes;
        }

        // A file with a long name, as Windows and Linux write it: the entries that spell the name, last part
        // first, and then the entry with its short name. Returns the index of that last entry. astray: the
        // parts say that they are of another short name.
        static int LongEntry(byte[] img, long root, int index, string longName, string shortName, bool astray = false)
        {
            byte check = 0;
            foreach (byte b in Encoding.ASCII.GetBytes(shortName)) check = (byte)((((check & 1) << 7) + (check >> 1) + b) & 0xFF);
            int parts = (longName.Length + 12) / 13;
            for (int part = parts; part >= 1; --part, ++index)
            {
                long e = root + index * 32;
                Array.Clear(img, (int)e, 32);
                img[e] = (byte)(part | (part == parts ? 0x40 : 0));
                img[e + 11] = 0x0F;
                img[e + 13] = astray ? (byte)(check ^ 0x55) : check;
                int[] places = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
                for (int i = 0; i < 13; ++i)
                {
                    int letter = (part - 1) * 13 + i;
                    ushort c = letter < longName.Length ? longName[letter] : letter == longName.Length ? (ushort)0 : (ushort)0xFFFF;
                    img[e + places[i]] = (byte)c; img[e + places[i] + 1] = (byte)(c >> 8);
                }
            }
            Entry(img, root, index, shortName, 0x20);
            return index;
        }

        // Which entry of the root directory the switch of an image made with "fat" is, and what it says.
        public static int SwitchIndex(int fat) { return fat == 5 ? 7 : fat == 7 || fat == 8 ? 8 : SwitchEntry; }
        public static Engine.Switch SwitchState(int fat)
        {
            return fat == 1 || fat == 4 ? Engine.Switch.Off
                 : fat == 2 || (fat >= 5 && fat <= 9) ? Engine.Switch.On : Engine.Switch.None;
        }

        static void PutFat(byte[] img, int fat)
        {
            long p = P1 * S;
            Array.Clear(img, (int)p, S);
            img[p + 12] = 2;   // 512 bytes in a sector
            img[p + 13] = 4;   // sectors in a cluster
            img[p + 14] = 1;   // reserved sectors
            img[p + 16] = 2;   // copies of the FAT
            img[p + 18] = 2;   // 512 entries in the root directory
            img[p + 22] = 8;   // sectors in each FAT
            img[p + 510] = 0x55; img[p + 511] = 0xAA;
            long root = p + RootAt;
            Array.Clear(img, (int)root, 512 * 32);
            // (4: the label of the volume has the name of the switch, on: a label is no file)
            Entry(img, root, 0, fat == 4 ? Engine.SwitchOn : "LIBREELEC  ", 0x08);
            Entry(img, root, 1, "KERNEL     ", 0x20);
            // a file that had the name of the switch and was deleted, a folder with that name, and a long name
            // whose letters are those of the name
            Entry(img, root, 2, Engine.SwitchOn, 0x20);
            img[root + 2 * 32] = 0xE5;
            Entry(img, root, 3, Engine.SwitchOn, 0x10);
            Entry(img, root, 4, Engine.SwitchOn, 0x0F);
            Entry(img, root, 5, "NOTICE~1MD ", 0x20);
            int last = SwitchEntry;
            if (fat == 2) Entry(img, root, SwitchEntry, Engine.SwitchOn, 0x20);
            // (6: turned on by hand, and the file was given another ending)
            else if (fat == 6) Entry(img, root, SwitchEntry, "DIAG-ON TX ", 0x20);
            else if (fat == 3) Entry(img, root, SwitchEntry, "SYSTEM     ", 0x20);
            // (7: turned on by hand in Windows, which hid the ending: the file has two, and a long name whose
            // short one does not start as the switch does; 8: the same in small letters)
            else if (fat == 7) last = LongEntry(img, root, SwitchEntry, "DIAG-ON.TXT.TXT", "DIAG-O~1TXT");
            else if (fat == 8) last = LongEntry(img, root, SwitchEntry, "diag-on.txt.txt", "DIAG-O~1TXT");
            // (9: another letter after the name, and no long name)
            else if (fat == 9) Entry(img, root, SwitchEntry, "DIAG-ONXTXT", 0x20);
            // (10: a long name that says the switch is off, with a short name that could be of either;
            // 11: a long name that says "on" and is not of the file after it: it is nobody's;
            // 12: the switch, off, with a long name next to it: its short name alone cannot be changed)
            else if (fat == 10) last = LongEntry(img, root, SwitchEntry, "DIAG-OFF.TXT.TXT", "DIAG-O~1TXT");
            else if (fat == 11) last = LongEntry(img, root, SwitchEntry, "DIAG-ON.TXT.TXT", "SYSTEM     ", true);
            else if (fat == 12) last = LongEntry(img, root, SwitchEntry, "diag-off.txt", Engine.SwitchOff);
            else Entry(img, root, SwitchEntry, Engine.SwitchOff, 0x20);
            // (13: its version in a file, after the switch, that is off; 14: the same, after the switch, on; 15: a folder
            // with that name)
            if (fat >= 13)
            {
                if (fat == 14) Entry(img, root, SwitchEntry, Engine.SwitchOn, 0x20);
                Entry(img, root, last = 7, Engine.VersionFile, (byte)(fat == 15 ? 0x10 : 0x20));
            }
            // (5: both files are there: the diagnostics are on)
            if (fat == 5) Entry(img, root, last = 7, Engine.SwitchOn, 0x20);
            // (after the end of the directory nothing counts)
            Entry(img, root, last + 2, Engine.SwitchOn, 0x20);
        }

        public static byte[] MakeImage(int hides, bool feature, out long[] hideAt, int names = 4, bool others = false, int fat = 0)
        {
            var img = new byte[Sectors * S];
            uint x = 12345;
            for (int i = 0; i < img.Length; ++i) { x = x * 1664525 + 1013904223; img[i] = (byte)(x >> 24); }
            Array.Clear(img, 0, 34 * S);
            Array.Clear(img, (int)((Sectors - 33) * S), 33 * S);
            img[510] = 0x55; img[511] = 0xAA; img[450] = 0xEE;
            var entries = new byte[128 * 128];
            PutGuid(entries, 0, new Guid("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"));
            PutGuid(entries, 16, new Guid("824afa7e-2531-48d1-bf90-a06814c618d9"));
            Put64(entries, 32, P1); Put64(entries, 40, P1 + P1Size - 1);
            PutGuid(entries, 128, Engine.LinuxData);
            PutGuid(entries, 144, new Guid("b5763f06-f704-413a-9498-c4d993f05bbe"));
            Put64(entries, 160, P2); Put64(entries, 168, P2 + P2Size - 1);
            for (int copy = 0; copy < 2; ++copy)
            {
                long me = copy == 0 ? 1 : Sectors - 1, other = copy == 0 ? Sectors - 1 : 1;
                long entriesLba = copy == 0 ? 2 : Sectors - 33;
                var h = new byte[S];
                Buffer.BlockCopy(Encoding.ASCII.GetBytes("EFI PART"), 0, h, 0, 8);
                Put32(h, 8, 0x00010000); Put32(h, 12, 92);
                Put64(h, 24, me); Put64(h, 32, other); Put64(h, 40, 34); Put64(h, 48, Sectors - 34);
                PutGuid(h, 56, new Guid("2bca3777-06db-4914-a864-14639097bb67"));
                Put64(h, 72, entriesLba); Put32(h, 80, 128); Put32(h, 84, 128);
                Put32(h, 88, Crc32.Of(entries, 0, entries.Length));
                Put32(h, 16, Crc32.Of(h, 0, 92));
                Buffer.BlockCopy(h, 0, img, (int)(me * S), S);
                Buffer.BlockCopy(entries, 0, img, (int)(entriesLba * S), entries.Length);
            }
            // one string across a chunk of the scan (they start at 1 MiB), one across a chunk of the write.
            // With "others", the one at the chunk of the scan ends right before it instead: it is whole in
            // what the scan carries over to its next chunk, and must not be counted twice.
            long[] places = { P1 * S + 1000, 9L * 1048576 - (others ? Engine.HideInternal.Length + 1 : 20), 8L * 1048576 - 10,
                              (P1 + P1Size) * S - 100 };
            hideAt = new long[hides];
            byte[] hide = Encoding.ASCII.GetBytes(Engine.HideInternal);
            for (int i = 0; i < hides; ++i)
            {
                hideAt[i] = places[i];
                Buffer.BlockCopy(hide, 0, img, (int)places[i], hide.Length);
            }
            Array.Sort(hideAt);
            if (feature)
            {
                byte[] tag = Encoding.ASCII.GetBytes(others ? Engine.FeatureOtherDisks : Engine.FeatureStorageAnywhere);
                // (the longer one with all but its last byte in one chunk of the scan: the scan has to carry
                // that much over to the next)
                Buffer.BlockCopy(tag, 0, img, others ? 5 * 1048576 - (tag.Length - 1) : (int)(P1 * S + 5000), tag.Length);
            }
            if (fat != 0) PutFat(img, fat);
            // the entries that use the storage name it; one of them across a chunk of the scan
            long[] nameAt = { P1 * S + 2000, 13L * 1048576 - 20, 30L * 1048576 + 5, (P1 + P1Size) * S - 400 };
            byte[] name = Encoding.ASCII.GetBytes(Engine.DiskUuid + ImageUuid);
            for (int i = 0; i < names; ++i) Buffer.BlockCopy(name, 0, img, (int)nameAt[i], name.Length);
            // ... and the storage partition starts as an ext4 file system of that UUID does
            long super = P2 * S + 1024;
            img[super + 0x38] = 0x53; img[super + 0x39] = 0xEF;
            Buffer.BlockCopy(Guid.ParseExact(ImageUuid, "D").ToByteArray(), 0, img, (int)(super + 0x68), 16);
            // (a Guid keeps its first three fields the other way round: put them as the text reads)
            byte[] u = new byte[16];
            string hex = ImageUuid.Replace("-", "");
            for (int i = 0; i < 16; ++i) u[i] = Convert.ToByte(hex.Substring(2 * i, 2), 16);
            Buffer.BlockCopy(u, 0, img, (int)(super + 0x68), 16);
            return img;
        }

        static string Sha(byte[] data, int offset, int count)
        {
            using (var sha = SHA256.Create()) return Words.Hex(sha.ComputeHash(data, offset, count));
        }

        static int Count(byte[] data, string what)
        {
            byte[] w = Encoding.ASCII.GetBytes(what);
            int n = 0;
            for (int i = 0; i + w.Length <= data.Length; ++i)
            {
                if (data[i] != w[0]) continue;
                int k = 1;
                while (k < w.Length && data[i + k] == w[k]) ++k;
                if (k == w.Length) ++n;
            }
            return n;
        }

        static MemoryStream Disk(long size)
        {
            var m = new MemoryStream();
            var fill = new byte[1 << 20];
            for (int i = 0; i < fill.Length; ++i) fill[i] = 0xEE;
            for (long done = 0; done < size; done += fill.Length) m.Write(fill, 0, fill.Length);
            m.Position = 0;
            return m;
        }

        // Whether text is what the format template (a text with markers {0}, {1}..., as L.T gives it) makes with some values
        static bool Matches(string text, string template)
        {
            string pattern = Regex.Replace(Regex.Escape(template.Replace("{{", "\u0001").Replace("}}", "\u0002")), @"\\\{\d+[^}]*}", "(.*)");
            pattern = pattern.Replace("\u0001", "\\{").Replace("\u0002", "}");
            return text != null && Regex.IsMatch(text, "^" + pattern + "$", RegexOptions.Singleline);
        }

        // The languages: each catalog that the program carries is read whole and has every text of the others, with the
        // markers of its English in each translation (texts.py checks the same in the sources: this is what the program
        // carries); the plural forms of each language; the language of a culture of Windows; that a missing or broken
        // translation is said in English; and what a person may type to confirm.
        static void Languages()
        {
            string before = L.Language;
            Dictionary<string, string[]> both = L.Catalog("es"); // (the texts of the installer for Linux too: the three below are of this one alone)
            int texts = both.Count, ours = L.Catalog("ar").Count;
            foreach (string code in L.Codes)
            {
                if (code == "en") continue;
                Dictionary<string, string[]> c = L.Catalog(code);
                int bad = 0, translated = 0;
                foreach (KeyValuePair<string, string[]> e in c)
                {
                    string[] keys = e.Key.Split('\0');
                    if (e.Value.Length != (keys.Length == 2 ? L.Plurals(code) : 1)) { ++bad; continue; }
                    bool all = true;
                    for (int i = 0; i < e.Value.Length; ++i)
                    {
                        string english = keys.Length == 2 ? keys[L.Plurals(code) == 1 ? 1 : Math.Min(i, 1)] : keys[0];
                        if (e.Value[i].Length == 0) all = false;
                        else if (Markers(e.Value[i]) != Markers(english)) ++bad;
                    }
                    if (all) ++translated;
                }
                Check(code + ": its catalog is read whole (" + c.Count + " texts, " + translated + " translated), and each " +
                      "translation has the markers of its English", bad == 0 && texts > 500 &&
                      (code == "ar" || code == "he" || code == "fa" ? c.Count == ours && ours > 700 && translated == ours && c.Keys.All(k => both.ContainsKey(k)) : c.Count == texts));
            }
            long[] numbers = { 0, 1, 2, 4, 5, 11, 12, 14, 21, 22, 25, 101, 111, 112, 1000 };
            string[] forms = { "101111111111111", "101111111111111", "101111111111111", "001111111111111", "101111111111111",
                               "001111111111111", "101111111111111", "101111111111111", "201122222122222", "201122220120222",
                               "101111111111111", "000000000000000", "000000000000000", "000000000000000", "000000000000000",
                               "012334444445445", "101111111111111", "001111111111111" };
            bool plurals = true;
            for (int i = 0; i < L.Codes.Length; ++i)
            {
                var sb = new StringBuilder();
                foreach (long n in numbers) sb.Append(L.Plural(L.Codes[i], n));
                plurals &= sb.ToString() == forms[i] && L.Plurals(L.Codes[i]) == (forms[i].Contains("5") ? 6 : forms[i].Contains("2") ? 3 : forms[i].Contains("1") ? 2 : 1);
            }
            Check("the plural form that each number takes in each language (those of the Plural-Forms of the catalogs)", plurals);
            string[,] cultures = { { "en-US", "en" }, { "es-MX", "es" }, { "de-AT", "de" }, { "fr-CA", "fr" }, { "pt-BR", "pt_br" },
                                   { "pt-PT", "pt_pt" }, { "pt-AO", "pt_pt" }, { "zh-CN", "zh_cn" }, { "zh-SG", "zh_cn" },
                                   { "zh-TW", "zh_tw" }, { "zh-HK", "zh_tw" }, { "zh-Hant", "zh_tw" }, { "ja-JP", "ja" },
                                   { "ko-KR", "ko" }, { "ar-SA", "ar" }, { "ar-EG", "ar" }, { "he-IL", "he" }, { "fa-IR", "fa" }, { "prs-AF", "fa" },
                                   { "sv-SE", "en" }, { "", "en" } };
            bool of = true;
            for (int i = 0; i < cultures.GetLength(0); ++i)
                of &= L.Of(CultureInfo.GetCultureInfo(cultures[i, 0])) == cultures[i, 1];
            Check("the language of a culture of Windows: Portuguese of Brazil or of Portugal, Chinese simplified or traditional, " +
                  "English for one that the installer does not have", of && Throws(delegate { L.Language = "xx"; }));
            const string start = "\u200F\u200E", end = "\u200E\u200F", drive = "UEFI: Samsung T7 (931 GB), Partition 1";
            string marker = "{0}: 64.0 GB";
            L.Language = "ar";
            Check("in a language that is written from right to left, a name with a mark or a size inside is one piece, with nothing in it, also where it was one " +
                  "already; a size is one too; and two names with the end of a sentence between them are two",
                  L.F(marker, drive) == start + drive + end + ": " + start + "64.0\u00A0GB" + end && L.F(marker, L.Piece(drive)) == L.F(marker, drive) &&
                      L.F(marker, 25).StartsWith("25:") && L.Sentences("USB.", "Secure Boot") == "USB. \u200FSecure Boot" && L.Sentences(L.T("Close"), drive) == L.T("Close") + " " + drive);
            L.Language = "es";
            Check("... and in the others nothing of that is done", L.F(marker, drive) == drive + ": 64.0 GB" && L.Sentences("USB.", "Secure Boot") == "USB. Secure Boot");
            // (made-up texts, put into the catalog of Spanish for this alone, and taken out again; they are not written in
            // the calls, so that texts.py does not take them for texts of the program)
            L.Language = "es";
            Dictionary<string, string[]> es = L.Catalog("es");
            string broken = "A made-up text {0}", none = "A text that no catalog has", one = "{0} made-up text", other = "{0} made-up texts";
            es[broken] = new[] { "Un texto inventado {1}" };
            es[one + "\0" + other] = new[] { "{0} texto inventado", "" };
            bool fallback = L.F(broken, 7) == "A made-up text 7" && L.T(none) == none && L.P(1, one, other) == "1 texto inventado" &&
                            L.P(3, one, other) == "3 made-up texts";
            es.Remove(broken);
            es.Remove(one + "\0" + other);
            Check("a translation whose markers do not fit, or that is empty, gives way to the English, and a text without one is " +
                  "said in English", fallback);
            string unsigned = L.T("UNSIGNED"), erase = L.T("ERASE");
            Check("what is typed to confirm: the word of the language or its English, without case, accents or extra spaces " +
                  "(\"" + unsigned + "\")",
                  unsigned != "UNSIGNED" && L.Typed(" " + unsigned.ToLowerInvariant().Replace(" ", "  ") + " ", unsigned) &&
                      L.Typed("unsigned", unsigned) && L.Typed(erase.ToLowerInvariant(), erase) &&
                      L.Typed(erase.Normalize(NormalizationForm.FormD).Replace("\u0301", ""), erase) && !L.Typed("", erase) &&
                      !L.Typed(erase.Substring(1), erase) && !L.Typed("ERASE?", erase));
            L.Language = "zh_cn";
            bool together = L.Sentences("一。", "", "二。") == "一。二。";
            L.Language = "de";
            Check("sentences: a space between them, none in Chinese and Japanese, and an empty one left out",
                  together && L.Sentences("Eins.", "", "Zwei.") == "Eins. Zwei." && L.Paragraphs("a", "", "b") == "a\r\n\r\nb");
            L.Language = before;
        }

        static string Markers(string text)
        {
            var found = new List<string>();
            foreach (Match m in Regex.Matches(text, @"\{\{|\}\}|\{[^{}]*\}")) found.Add(m.Value);
            found.Sort(StringComparer.Ordinal);
            string rest = Regex.Replace(text, @"\{\{|\}\}|\{[^{}]*\}", "");
            return string.Join("|", found.ToArray()) + (rest.IndexOf('{') >= 0 || rest.IndexOf('}') >= 0 ? "|stray" : "");
        }

        // The rule of fit.txt (Fits), on made-up overflows: one where English fits fails; one as in English passes, and one
        // cut less than in English too; one that needs more lines than English in the same box fails.
        static void FitRule(string directory)
        {
            string root = Path.Combine(directory, "fit-rule");
            Directory.CreateDirectory(root);
            Func<string, string> capture = folder => Path.Combine(Path.Combine(root, folder), "a.png");
            overflows.Clear();
            overflows[capture("en")] = new List<string> { "A in 100x20 (Segoe UI 13): needs 101x21: x",
                                                          "B in 100x20 (Segoe UI 13): needs 300x18: y" };
            overflows[capture("es")] = new List<string> { "A in 100x20 (Segoe UI 13): needs 99x21: x",
                                                          "B in 100x20 (Segoe UI 13): needs 250x18: y",
                                                          "C in 100x20 (Segoe UI 13): needs 101x21: z" };
            overflows[capture("de")] = new List<string> { "A in 100x20 (Segoe UI 13): needs 99x42: x" };
            int bad = Fits(root);
            string[] fit = File.ReadAllLines(Path.Combine(root, "fit.txt"));
            Check("fit.txt: a text where English fits, and one with more lines than English, fail; the others pass",
                  bad == 2 && Array.IndexOf(fit, "FAIL: es/a.png: C in 100x20 (Segoe UI 13): needs 101x21: z") >= 0 &&
                  Array.IndexOf(fit, "FAIL: de/a.png: A in 100x20 (Segoe UI 13): needs 99x42: x") >= 0);
            overflows.Clear();
        }

        static bool Throws(Action action)
        {
            try { action(); return false; }
            catch (Exception) { return true; }
        }

        public static int Run(string directory, string realImage)
        {
            Directory.CreateDirectory(directory);
            L.Language = "en";
            output = new StreamWriter(Path.Combine(directory, "selftest.txt"), false, new UTF8Encoding(false));
            try
            {
                // (the mutation tests of Secure Boot run only its part: HADES_SELFTEST_ONLY=secureboot; those of the disks and of
                // the image that is held, and those of what vouches for an image: disks, channel; those of what is written: same; those of the window: look; those of the tools, and those of what is left ready
                // and of the copy of the settings: tools, setup; those of moving to another disk and of the space for films: move; those of going back and of what is said when something stops: back; those of the code for one phone: key;
                // and what is written of the image that was given: image)
                string only = Environment.GetEnvironmentVariable("HADES_SELFTEST_ONLY");
                if (only == "secureboot" || only == "back" || only == "disks" || only == "channel" || only == "same" || only == "look" || only == "tools" || only == "setup" || only == "move" || only == "key" ||
                    (only == "image" && realImage != null))
                {
                    if (only == "secureboot") SecureBootParts(directory, realImage);
                    if (only == "same") SameAsBefore(directory);
                    if (only == "look") Look(directory);
                    if (only == "tools") Tools(directory);
                    if (only == "setup")
                    {
                        Answers(directory);
                        AnswersInTheWindow(directory);
                        SetupPages();
                        Copies(directory);
                    }
                    if (only == "move")
                    {
                        MoveTests();
                        MoveInTheWindow(directory);
                        MovePages();
                    }
                    if (only == "key") PhoneKeys(directory);
                    if (only == "back") { GoingBack(directory); Troubles(directory); }
                    if (only == "image") Real(directory, realImage);
                    if (only == "disks")
                    {
                        Classification(null);
                        DiskPins(directory);
                        HeldImage(directory);
                    }
                    if (only == "channel")
                    {
                        Signatures(directory);
                        Downloads(directory);
                    }
                    Say(failures > 0 ? "FAILED: " + failures : notRun > 0 ? "PASSED, BUT " + notRun + " PART(S) NOT RUN: see above" : "ALL PASSED");
                    output.Close();
                    return failures;
                }
                SameAsBefore(directory);
                Look(directory);
                Tools(directory);
                Answers(directory);
                AnswersInTheWindow(directory);
                SetupPages();
                Copies(directory);
                MoveTests();
                MoveInTheWindow(directory);
                MovePages();
                PhoneKeys(directory);
                GoingBack(directory);
                Troubles(directory);
                Languages();
                FitRule(directory);
                long[] hideAt;
                byte[] img = MakeImage(4, true, out hideAt);
                string raw = Path.Combine(directory, "synthetic.img"), packed = raw + ".gz";
                File.WriteAllBytes(raw, img);
                using (var f = File.Create(packed))
                using (var gz = new GZipStream(f, CompressionMode.Compress))
                    gz.Write(img, 0, img.Length);
                string whole = Sha(img, 0, img.Length);

                foreach (string path in new[] { raw, packed })
                {
                    string kind = Engine.IsGzip(path) ? "compressed" : "uncompressed";
                    ImagePlan plan = Engine.Plan(path, true, null, null);
                    bool places = plan.HideOffsets.Count == 4;
                    for (int i = 0; places && i < 4; ++i) places &= plan.HideOffsets[i] == hideAt[i];
                    Check(kind + " image: its size, its two partitions and what its menus say",
                          plan.Size == img.Length && plan.System.Start == P1 * S && plan.System.Size == P1Size * S &&
                              plan.Storage.Start == P2 * S && plan.Storage.Size == P2Size * S && places && plan.StorageAnywhere);
                    Check(kind + " image: the four entries that use the storage name it by the identifier that the storage of " +
                          "the image has",
                          plan.StorageUuidOffsets.Count == 4 && plan.StorageUuid == ImageUuid && plan.StorageUuidInFs == ImageUuid);

                    // an update: the system partition alone, its menus naming the storage that the disk has
                    {
                        const string there = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
                        List<Patch> keepStorage = Engine.KeepStorage(plan, there);
                        keepStorage.AddRange(Engine.ForInternalDisk(plan));
                        var target = new ProbeStream(Disk(P1Size * S));
                        var part = new Engine.Target();
                        part.Stream = target; part.Capacity = P1Size * S; part.From = plan.System.Start; part.Length = plan.System.Size;
                        Engine.Write(plan, new[] { part }, keepStorage, null, null);
                        var updated = new byte[P1Size * S];
                        target.Position = 0;
                        target.Read(updated, 0, updated.Length);
                        long different = 0;
                        for (int i = 0; i < updated.Length; ++i) different += updated[i] != img[P1 * S + i] ? 1 : 0;
                        Check(kind + " image, update: the system partition names the storage that the disk already has in its " +
                              "four entries, and nothing changes but that and the hiding of the internal disks",
                              part.Result.Verified && Count(updated, there) == 4 && Count(updated, ImageUuid) == 0 &&
                                  Count(updated, Engine.HideInternal) == 0 && different > 4 * 20 &&
                                  different <= 4 * Engine.UuidLength + 4 * Engine.HideInternal.Length);
                        Check("... and an identifier that is not one is refused",
                              Throws(delegate { Engine.KeepStorage(plan, "not-a-uuid"); }) &&
                                  Throws(delegate { Engine.KeepStorage(plan, null); }) &&
                                  Throws(delegate { Engine.KeepStorage(plan, there.ToUpperInvariant()); }));
                    }

                    // as on a USB drive: the image as it is
                    var disk = new ProbeStream(Disk(100L << 20));
                    WriteResult r = Engine.WriteWhole(plan, disk, 100L << 20, null, null, null);
                    disk.Position = 0;
                    var got = new byte[100 << 20];
                    disk.Read(got, 0, got.Length);
                    bool tail = true;
                    for (int i = img.Length; i < got.Length; ++i) tail &= got[i] == 0xEE;
                    Check(kind + " image, whole disk: what is written is the image, what is read back matches, and nothing beyond it",
                          r.Verified && r.Written == whole && Sha(got, 0, img.Length) == whole && tail && r.Bytes == img.Length);
                    Check("... the first megabyte, with the partition table, is written last",
                          disk.Writes.Count > 2 && disk.Writes[0] >= Engine.Head && disk.Writes[disk.Writes.Count - 1] == 0);

                    // as on an internal disk: the menus changed and the system partition an EFI one
                    List<Patch> patches = Engine.ForInternalDisk(plan);
                    patches.AddRange(Engine.SystemAsEfi(plan));
                    var inner = Disk(100L << 20);
                    r = Engine.WriteWhole(plan, inner, 100L << 20, patches, null, null);
                    inner.Position = 0;
                    inner.Read(got, 0, got.Length);
                    string changed = Path.Combine(directory, "internal.img");
                    using (var f = File.Create(changed)) f.Write(got, 0, img.Length);
                    ImagePlan again = Engine.Plan(changed, true, null, null);
                    long differing = 0;
                    for (int i = 0; i < img.Length; ++i) differing += got[i] != img[i] ? 1 : 0;
                    Check(kind + " image, internal disk: the menus no longer hide the internal disks and the system partition " +
                          "is an EFI partition in both copies of the table, which are still valid",
                          r.Verified && again.HideOffsets.Count == 0 && again.System.Type == Engine.EfiSystem &&
                              again.Storage.Type == Engine.LinuxData && again.StorageAnywhere && !Throws(delegate { Engine.SystemAsEfi(again); }) &&
                              // (an image that does not say that it hides the other disks by itself is not asked to)
                              !plan.HidesOtherDisks && Count(got, Engine.HideOthers) == 0);
                    Say("      bytes that differ from the image: " + differing);
                    Check("... and nothing else changes: at most the 4 texts, the two partition types and the checksums of the two headers",
                          differing > 4 * 40 && differing <= 4 * Engine.HideInternal.Length + 2 * 16 + 2 * 8);

                    // next to the data of a disk: each partition to its own place
                    var system = new ProbeStream(Disk(P1Size * S));
                    var storage = new ProbeStream(Disk((P2Size + 4096) * S));
                    var parts = new Engine.Target[2];
                    parts[0] = new Engine.Target();
                    parts[0].Stream = system; parts[0].Capacity = P1Size * S; parts[0].From = plan.System.Start; parts[0].Length = plan.System.Size;
                    parts[1] = new Engine.Target();
                    parts[1].Stream = storage; parts[1].Capacity = (P2Size + 4096) * S; parts[1].From = plan.Storage.Start; parts[1].Length = plan.Storage.Size;
                    Engine.Write(plan, parts, Engine.ForInternalDisk(plan), null, null);
                    var sys = new byte[P1Size * S];
                    system.Position = 0;
                    system.Read(sys, 0, sys.Length);
                    var sto = new byte[(P2Size + 4096) * S];
                    storage.Position = 0;
                    storage.Read(sto, 0, sto.Length);
                    long sysDiff = 0;
                    for (int i = 0; i < sys.Length; ++i) sysDiff += sys[i] != img[P1 * S + i] ? 1 : 0;
                    bool stoSame = Sha(sto, 0, (int)(P2Size * S)) == Sha(img, (int)(P2 * S), (int)(P2Size * S));
                    bool beyond = true;
                    for (long i = P2Size * S; i < sto.Length; ++i) beyond &= sto[i] == 0xEE;
                    // (an image that does not hide the other disks by itself gets spaces where the parameter was)
                    bool spaces = true;
                    foreach (long where in hideAt)
                        for (int i = 0; i < Engine.HideInternal.Length; ++i) spaces &= sys[where - P1 * S + i] == (byte)' ';
                    Check(kind + " image, next to the data: each partition goes to its place, the system one with its menus changed " +
                          "and the storage one as it is, both read back the same, and nothing beyond them",
                          parts[0].Result.Verified && parts[1].Result.Verified && Count(sys, Engine.HideInternal) == 0 && spaces &&
                              sysDiff > 4 * 40 && sysDiff <= 4 * Engine.HideInternal.Length && stoSame && beyond &&
                              system.Writes[system.Writes.Count - 1] == 0 && storage.Writes[storage.Writes.Count - 1] == 0);

                    // what must not go through
                    var small = Disk(80L << 20);
                    bool refused = Throws(delegate { Engine.WriteWhole(plan, small, 80L << 20, null, null, null); });
                    var kept = small.ToArray();
                    bool untouched = true;
                    foreach (byte b in kept) untouched &= b == 0xEE;
                    Check(kind + " image: a destination smaller than the image is refused and nothing is written", refused && untouched);
                    var faulty = new ProbeStream(Disk(100L << 20));
                    faulty.FlipAt = 40L << 20;
                    r = Engine.WriteWhole(plan, faulty, 100L << 20, null, null, null);
                    Check(kind + " image: a single bit that the disk gives back changed is found when reading back", !r.Verified);
                }

                long[] unused;
                Newer(directory);
                BootText();
                BootMarked();
                BootNamesStorage();
                BootPatches(directory);
                DiagLine(directory);
                FirmwareBootChecks();
                IdentityChecks(directory);
                File.WriteAllBytes(raw, MakeImage(3, false, out unused));
                ImagePlan odd = Engine.Plan(raw, true, null, null);
                Check("an image whose menus are not the known ones (3 entries that hide disks) is not installed on an internal disk, " +
                      "and one without the mark is not offered next to the data of a disk",
                      Throws(delegate { Engine.ForInternalDisk(odd); }) && !odd.StorageAnywhere);
                File.WriteAllBytes(raw, MakeImage(4, true, out unused, 3));
                ImagePlan fewer = Engine.Plan(raw, true, null, null);
                Check("an image whose menus name the storage another number of times cannot be used to update",
                      Throws(delegate { Engine.KeepStorage(fewer, "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0"); }));
                byte[] broken = MakeImage(4, true, out unused);
                broken[S + 60] ^= 1;
                File.WriteAllBytes(raw, broken);
                Check("a damaged partition table is refused", Throws(delegate { Engine.Plan(raw, false, null, null); }));
                File.WriteAllBytes(raw, new byte[3 << 20]);
                Check("a file that is not an image is refused", Throws(delegate { Engine.Plan(raw, false, null, null); }));

                File.WriteAllBytes(raw, img);
                File.WriteAllText(raw + ".sha256", whole + "  synthetic.img\n");
                bool match = Engine.ExpectedHash(raw) == whole && Engine.FileHash(raw, null, null) == whole;
                img[img.Length / 2] ^= 1;
                File.WriteAllBytes(raw, img);
                Check("the hash in the .sha256 file is compared with that of the image, and a changed image does not match",
                      match && Engine.FileHash(raw, null, null) != Engine.ExpectedHash(raw) && Engine.ExpectedHash(packed) == null);
                // whether an image is the one that LibreELEC Hades published: SHA256SUMS signed (SignatureTests.cs)
                Signatures(directory);
                // the releases that LibreELEC Hades publishes, downloaded when the user asks (DownloadTests.cs)
                Downloads(directory);

                // A partition that a program does not let go of. The program that serves the files of Windows
                // to WSL is told from the others that Windows starts in the same way; and the question that is
                // then asked needs nothing typed, does not take the partition with the Enter key, names the
                // letter of the partition when it has one, and speaks of WSL only where WSL is running.
                Check("the file server of WSL is known by its command line, and no other program is taken for it",
                      Wsl.IsFileServer(@"C:\WINDOWS\system32\DllHost.exe /Processid:{DFB65C4C-B34F-435D-AFE9-A86218684AA8}") &&
                          Wsl.IsFileServer("\"c:\\windows\\system32\\dllhost.exe\" /processid:{dfb65c4c-b34f-435d-afe9-a86218684aa8}") &&
                          !Wsl.IsFileServer(@"C:\WINDOWS\system32\DllHost.exe /Processid:{973D20D7-562D-44B9-B70B-5A0F49CCDF3F}") &&
                          !Wsl.IsFileServer(@"C:\Program Files\WSL\wslhost.exe {DFB65C4C-B34F-435D-AFE9-A86218684AA8}") &&
                          !Wsl.IsFileServer("") && !Wsl.IsFileServer(null));
                {
                    DiskInfo drive = Make(5, "Portable SSD", 7, 117, '\0');
                    bool asked;
                    using (ConfirmForm withAll = MainForm.AskTake(drive, 'H', true))
                    using (ConfirmForm bare = MainForm.AskTake(drive, '\0', false))
                    using (ConfirmForm typed = MainForm.AskUpdate(drive, "image.img.gz"))
                        asked = withAll.ActionReady && withAll.EnterCancels && !withAll.EnterActs && withAll.Said.Contains("(H:)") &&
                                withAll.Said.Contains("WSL") &&
                                bare.ActionReady && bare.EnterCancels && !bare.EnterActs && !bare.Said.Contains(":)") &&
                                !bare.Said.Contains("WSL") &&
                                !typed.ActionReady && typed.EnterActs && !typed.EnterCancels;
                    Check("a partition that a program has open: the question whether to take it needs nothing typed, the Enter key " +
                          "does not take it, and it names the partition and WSL only when there is a letter and WSL is running", asked);
                }

                Diag();
                Chosen();
                WindowsMount();
                Classification(realImage);
                DiskPins(directory);
                HeldImage(directory);
                LogNames(directory);
                if (realImage != null) Real(directory, realImage);
                SecureBootParts(directory, realImage);
                foreach (string f in new[] { raw, packed, raw + ".sha256", Path.Combine(directory, "internal.img") })
                    File.Delete(f);
            }
            catch (Exception e)
            {
                Check("the tests end without an exception: " + e, false);
            }
            // (as the test of the virtual disk says it: an image that lacks what a part is about is not a pass of that part)
            Say(failures > 0 ? "FAILED: " + failures
                             : notRun > 0 ? "PASSED, BUT " + notRun + " PART(S) NOT RUN: see above" : "ALL PASSED");
            output.Close();
            return failures;
        }

        static int notRun;

        // ---- the folder hades-diag across an update (DiagFolder)

        // A FAT16 partition as mtools makes one: "clusters" clusters of one sector, two FATs, 512 entries in the root
        // directory, a label, and a file KERNEL in its first "used" clusters.
        static byte[] Fat16Partition(int clusters, int used)
        {
            const int rootSectors = 512 * 32 / S;
            int fatSectors = ((clusters + 2) * 2 + S - 1) / S;
            int total = 1 + 2 * fatSectors + rootSectors + clusters;
            var p = new byte[(long)total * S];
            p[12] = 2;                        // 512 bytes in a sector
            p[13] = 1;                        // one sector in a cluster
            p[14] = 1;                        // reserved sectors
            p[16] = 2;                        // copies of the FAT
            p[18] = 2;                        // 512 entries in the root directory
            p[19] = (byte)total; p[20] = (byte)(total >> 8);
            p[21] = 0xF8;
            p[22] = (byte)fatSectors; p[23] = (byte)(fatSectors >> 8);
            p[510] = 0x55; p[511] = 0xAA;
            long root = (long)S * (1 + 2 * fatSectors), data = root + rootSectors * S;
            for (int copy = 0; copy < 2; ++copy)
            {
                long fat = S + (long)copy * fatSectors * S;
                p[fat] = 0xF8; p[fat + 1] = 0xFF; p[fat + 2] = 0xFF; p[fat + 3] = 0xFF;
                for (int c = 2; c < 2 + used; ++c)
                {
                    int next = c + 1 < 2 + used ? c + 1 : 0xFFFF;
                    p[fat + 2 * c] = (byte)next; p[fat + 2 * c + 1] = (byte)(next >> 8);
                }
            }
            Entry(p, root, 0, "LIBREELEC  ", 0x08);
            Entry(p, root, 1, "KERNEL     ", 0x20);
            p[root + 32 + 26] = 2;
            Buffer.BlockCopy(BitConverter.GetBytes((uint)(used * S)), 0, p, (int)(root + 32 + 28), 4);
            byte[] noise = Noise(used * S, 5);
            Buffer.BlockCopy(noise, 0, p, (int)data, noise.Length);
            return p;
        }

        // A short entry: name (eleven letters), attributes, the bits that say which part is in small letters, times
        // made up, size.
        static byte[] ShortEntry(string name11, byte attributes, byte small, long size)
        {
            var e = new byte[32];
            Buffer.BlockCopy(Encoding.ASCII.GetBytes(name11), 0, e, 0, 11);
            e[11] = attributes;
            e[12] = small;
            e[13] = 17;
            e[14] = 0x20; e[15] = 0x5A; e[16] = 0x55; e[17] = 0x5D;
            e[18] = 0x55; e[19] = 0x5D;
            e[22] = 0x21; e[23] = 0x5A; e[24] = 0x55; e[25] = 0x5D;
            Buffer.BlockCopy(BitConverter.GetBytes((uint)size), 0, e, 28, 4);
            return e;
        }

        // The entries that spell a long name for a short entry, last part first, as Windows and Linux write them.
        static byte[] LongNames(string longName, byte[] own)
        {
            byte check = 0;
            for (int i = 0; i < 11; ++i) check = (byte)((((check & 1) << 7) + (check >> 1) + own[i]) & 0xFF);
            int parts = (longName.Length + 12) / 13;
            var all = new byte[parts * 32];
            int[] places = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            for (int part = parts, e = 0; part >= 1; --part, e += 32)
            {
                all[e] = (byte)(part | (part == parts ? 0x40 : 0));
                all[e + 11] = 0x0F;
                all[e + 13] = check;
                for (int i = 0; i < 13; ++i)
                {
                    int letter = (part - 1) * 13 + i;
                    ushort c = letter < longName.Length ? longName[letter] : letter == longName.Length ? (ushort)0 : (ushort)0xFFFF;
                    all[e + places[i]] = (byte)c; all[e + places[i] + 1] = (byte)(c >> 8);
                }
            }
            return all;
        }

        // A file (data) or a folder (data null) of a made-up hades-diag.
        static DiagItem Item(string name, string name11, byte small, bool longName, byte[] data, params DiagItem[] items)
        {
            var i = new DiagItem();
            i.Folder = data == null;
            i.Own = ShortEntry(name11, i.Folder ? (byte)0x10 : (byte)0x20, small, i.Folder ? 0 : data.Length);
            i.Names = longName ? LongNames(name, i.Own) : new byte[0];
            i.Name = name;
            i.Data = data;
            i.Items.AddRange(items);
            return i;
        }

        static byte[] Noise(int length, int seed)
        {
            var b = new byte[length];
            new Random(seed).NextBytes(b);
            return b;
        }

        // What the diagnostics of a few starts leave, as Linux writes it: long names, short names in small letters,
        // files of no cluster, of one, of a part of one and of several, and a folder whose directory takes several
        // clusters. 48 files in 8 folders. scale: how many times larger the files are.
        static DiagItem DiagTree(int scale = 1)
        {
            var many = new List<DiagItem>();
            for (int i = 0; i < 40; ++i)
                many.Add(Item("card" + i + "-HDMI-A-1.txt", ("CARD" + i + "-~1").Substring(0, 8) + "TXT", 0, true, Noise(i * 37 * scale, i)));
            return Item("hades-diag", "HADES-~1   ", 0, true, null,
                Item("README.txt", "README  TXT", 0x10, false, Noise(300, 1)),
                Item("LEEME.txt", "LEEME   TXT", 0x10, false, Noise(280, 2)),
                Item("start-1", "START-1    ", 0x08, false, null,
                     Item("1-minute", "1-MINUTE   ", 0x08, false, null,
                          Item("kodi.log.gz", "KODILO~1GZ ", 0, true, Noise(5000 * scale, 3)),
                          Item("empty.txt", "EMPTY   TXT", 0x18, false, new byte[0]),
                          Item(".filtered", "FILTER~1   ", 0, true, new byte[0])),
                     Item("shutdown", "SHUTDOWN   ", 0x08, false, null,
                          Item("one.bin", "ONE     BIN", 0x18, false, Noise(512, 4)),
                          Item("more.bin", "MORE    BIN", 0x18, false, Noise(513 * scale, 5)))),
                Item("start-2", "START-2    ", 0x08, false, null, Item("cards", "CARDS      ", 0x08, false, null, many.ToArray())),
                Item("start-10", "START-10   ", 0x08, false, null,
                     Item("4-minutes", "4-MINU~1   ", 0, true, null, Item("dmesg.txt", "DMESG   TXT", 0x18, false, Noise(1500 * scale, 6)))));
        }

        static byte[] Slice(byte[] b, int count)
        {
            var s = new byte[count];
            Buffer.BlockCopy(b, 0, s, 0, count);
            return s;
        }

        // A copy of a partition that is at "systemStart" of its image, with patches of that image put on it.
        static byte[] Patched(byte[] partition, long systemStart, List<Patch> patches)
        {
            var p = (byte[])partition.Clone();
            foreach (Patch x in patches) Buffer.BlockCopy(x.Bytes, 0, p, (int)(x.Offset - systemStart), x.Bytes.Length);
            return p;
        }

        // A made-up folder put into a partition the way an update puts one: the partition with it.
        static byte[] WithDiag(byte[] partition, DiagItem folder)
        {
            string why;
            Fat16 f = Fat16.Open(DiagFolder.Reader(partition), partition.Length, out why);
            DiagKeep k = DiagFolder.Place(new DiagKeep(), folder, delegate { return Slice(partition, (int)f.DataAt); }, partition.Length, 0,
                                          new List<Patch>(), 0);
            if (k.State != DiagKeep.Outcome.Kept) throw new InvalidOperationException("a made-up folder could not be put: " + k.Summary());
            return Patched(partition, 0, k.Patches);
        }

        // What an update keeps, and, as the update does once it has written the partition, read back from what it
        // wrote (the image with the other changes and with those of the folder).
        static DiagKeep KeepFrom(byte[] old, byte[] image, long systemStart, List<Patch> others, long reserve)
        {
            string why;
            Fat16 f = Fat16.Open(DiagFolder.Reader(image), image.Length, out why);
            DiagKeep keep = DiagFolder.Keep(DiagFolder.Reader(old), old.Length, delegate { return Slice(image, (int)f.DataAt); }, image.Length,
                                            systemStart, others, reserve);
            byte[] written = Patched(Patched(image, systemStart, others), systemStart, keep.Patches);
            DiagFolder.Confirm(keep, DiagFolder.Reader(written), written.Length);
            return keep;
        }

        // The folder hades-diag of a partition, read whole as an update reads it; null where there is none.
        static DiagItem Reread(byte[] partition)
        {
            string why;
            int damaged;
            Fat16 f = Fat16.Open(DiagFolder.Reader(partition), partition.Length, out why);
            return f == null ? null : DiagFolder.ReadWhole(f, out damaged);
        }

        // Where the short entry with that name is (the first place that has its eleven letters and the attributes of
        // a file).
        static int FindShort(byte[] p, string name11)
        {
            byte[] w = Encoding.ASCII.GetBytes(name11);
            for (int i = 0; i + 12 <= p.Length; i += 32)
            {
                int k = 0;
                while (k < 11 && p[i + k] == w[k]) ++k;
                if (k == 11 && p[i + 11] == 0x20) return i;
            }
            return -1;
        }

        static void SetFat(byte[] p, Fat16 f, int cluster, int value)
        {
            for (int copy = 0; copy < f.Fats; ++copy)
            {
                long at = f.FatAt + (long)copy * f.FatSectors * S + 2 * cluster;
                p[at] = (byte)value;
                p[at + 1] = (byte)(value >> 8);
            }
        }

        static void Diag()
        {
            const long At = 4L << 20; // where the system partition is in its made-up image
            const int Root = S * (1 + 2 * 17);
            byte[] blank = Fat16Partition(4200, 30);
            byte[] old = WithDiag(blank, DiagTree());
            // the new system partition: its own file is larger, so what is free is elsewhere
            byte[] image = Fat16Partition(4200, 700);
            // another change of the update: a name in the root directory, as the switch of the diagnostics is changed
            var others = new List<Patch>();
            var renamed = new Patch();
            renamed.Offset = At + Root + 32;
            renamed.Bytes = Encoding.ASCII.GetBytes("KERNELX    ");
            others.Add(renamed);
            string why, where;
            Fat16 geometry = Fat16.Open(DiagFolder.Reader(image), image.Length, out why);
            Check("hades-diag: the made-up partitions are taken for FAT16, with the root directory where the test puts it",
                  geometry != null && geometry.Clusters == 4200 && geometry.RootAt == Root && geometry.SameFats);

            DiagKeep keep = KeepFrom(old, image, At, others, 0);
            Say("      " + keep.Summary());
            Check("hades-diag: kept from the old partition, every file and folder of it, and said so",
                  keep.State == DiagKeep.Outcome.Kept && keep.Files == 48 && keep.Folders == 8 && keep.Damaged == 0 &&
                      keep.LeftOut.Count == 0 && keep.Patches.Count > 0 && keep.Verified && keep.Text().Contains("48 files") &&
                      keep.Text().Contains("checked file by file"));
            byte[] updated = Patched(image, At, others);
            byte[] withKept = Patched(updated, At, keep.Patches);
            Check("... read from the new partition, it is the folder that was put into the old one: names, long names, times, " +
                  "what each file holds", DiagFolder.Same(DiagTree(), Reread(withKept) ?? new DiagItem(), out where));
            Fat16 after = Fat16.Open(DiagFolder.Reader(withKept), withKept.Length, out why);
            bool untouched = after != null && after.SameFats;
            for (int c = 0; untouched && c < 2 + 700; ++c) untouched = after.Table[c] == geometry.Table[c];
            for (long i = 0; untouched && i < geometry.ClusterAt(702); ++i)
                untouched = (i >= geometry.FatAt && i < geometry.RootAt) || (i >= Root + 64 && i < geometry.DataAt) || withKept[i] == updated[i];
            Check("... and what the new partition had stays as it was: boot sector, the first two entries of its root directory, " +
                  "the FAT of its file, and the file; its two FATs are still the same", untouched);
            keep.Verified = false;
            DiagFolder.Confirm(keep, DiagFolder.Reader(withKept), withKept.Length);
            Check("... read back as an update reads it from the disk afterwards, it is said to be the same", keep.Verified);
            byte[] flipped = (byte[])withKept.Clone();
            DiagItem readBack = Reread(withKept);
            if (readBack != null) flipped[geometry.ClusterAt(readBack.Items[2].Items[0].Items[0].First) + 10] ^= 0x20;
            DiagKeep again = KeepFrom(old, image, At, others, 0);
            DiagFolder.Confirm(again, DiagFolder.Reader(flipped), flipped.Length);
            Check("... and one byte of it that the disk gives back changed is found, and said", again.State == DiagKeep.Outcome.Kept &&
                  !again.Verified && again.Text().Contains("do not trust"));

            DiagItem shown = Reread(old);
            Check("hades-diag: short names are taken with the small letters that their entry says, long names as they are spelled",
                  shown != null && shown.Items.Count == 5 && shown.Items[0].Name == "README.txt" && shown.Items[2].Name == "start-1" &&
                      shown.Items[2].Items[0].Items[1].Name == "empty.txt" && shown.Items[2].Items[0].Items[2].Name == ".filtered");

            // nothing to keep, and a partition that cannot be read
            keep = KeepFrom(blank, image, At, others, 0);
            Check("hades-diag: an old partition without the folder: nothing to keep, nothing is changed, nothing is said",
                  keep.State == DiagKeep.Outcome.NoFolder && keep.Patches.Count == 0 && keep.Text() == "");
            keep = KeepFrom(Noise(blank.Length, 9), image, At, others, 0);
            Check("... one that is not a FAT16: whether there was a folder cannot be told, and that is said; nothing is changed",
                  keep.State == DiagKeep.Outcome.Unknown && keep.Why == DiagKeep.Cause.Unreadable && keep.Patches.Count == 0 &&
                      keep.Text().Contains("could not be told"));

            // what cannot be read on the old partition is left out, and counted
            Fat16 oldFat = Fat16.Open(DiagFolder.Reader(old), old.Length, out why);
            byte[] broken = (byte[])old.Clone();
            SetFat(broken, oldFat, shown.Items[2].Items[0].Items[0].First, 0);
            keep = KeepFrom(broken, image, At, others, 0);
            Check("hades-diag: a file whose chain is cut on the old partition is left out, counted and said; the rest is kept",
                  keep.State == DiagKeep.Outcome.Kept && keep.Damaged == 1 && keep.Files == 47 && keep.Text().Contains("could not be read"));
            broken = (byte[])old.Clone();
            List<int> cards = oldFat.Chain(shown.Items[3].Items[0].First, 100);
            SetFat(broken, oldFat, cards[cards.Count - 1], cards[0]);
            keep = KeepFrom(broken, image, At, others, 0);
            Check("... a folder whose chain comes back to itself is left out with what is in it, and counted",
                  cards.Count > 1 && keep.State == DiagKeep.Outcome.Kept && keep.Damaged == 1 && keep.Files == 8);
            broken = (byte[])old.Clone();
            SetFat(broken, oldFat, shown.First, 0);
            keep = KeepFrom(broken, image, At, others, 0);
            Check("... a folder hades-diag that cannot be read at all is not kept, and that is said",
                  keep.State == DiagKeep.Outcome.NotKept && keep.Why == DiagKeep.Cause.Damaged && keep.Patches.Count == 0 &&
                      keep.Text().Contains("could not be kept"));
            broken = (byte[])old.Clone();
            int log = FindShort(broken, "KODILO~1GZ "), dmesg = FindShort(broken, "DMESG   TXT");
            broken[log - 32 + 13] ^= 0x55;
            broken[dmesg] = 0xE5;
            keep = KeepFrom(broken, image, At, others, 0);
            DiagItem odd = keep.State == DiagKeep.Outcome.Kept ? Reread(Patched(updated, At, keep.Patches)) : null;
            Check("... a long name that is not of the entry after it is not carried (the file keeps the short name that both " +
                  "systems show), and a deleted file is not brought back",
                  log > 0 && dmesg > 0 && odd != null && odd.Items[2].Items[0].Items[0].Name == "KODILO~1.GZ" &&
                      odd.Items[2].Items[0].Items[0].Names.Length == 0 && odd.Items[4].Items[0].Items.Count == 0 && keep.Files == 47);

            // room: the reserve stays free, the oldest starts go first, by their number
            int cb = geometry.ClusterBytes, free = 0;
            for (int c = 2; c <= geometry.Clusters + 1; ++c) if (geometry.Table[c] == 0) ++free;
            DiagItem tree = DiagTree();
            long need = DiagFolder.Need(tree, cb), first = DiagFolder.Need(tree.Items[2], cb), second = DiagFolder.Need(tree.Items[3], cb);
            keep = KeepFrom(old, image, At, others, (free - need + first) * cb);
            Check("hades-diag: with room for all but its oldest start, that one is left out and named, and the rest is kept",
                  keep.State == DiagKeep.Outcome.Kept && keep.LeftOut.Count == 1 && keep.LeftOut[0] == "start-1" &&
                      keep.Text().Contains("start-1") && keep.Text().Contains("no room") && keep.Files == 43);
            keep = KeepFrom(old, image, At, others, (free - need + first + second) * cb);
            Check("... with room for one start less, start-1 and start-2 go, not start-10 (by their number, as start.sh counts them)",
                  keep.State == DiagKeep.Outcome.Kept && keep.LeftOut.Count == 2 && keep.LeftOut[1] == "start-2");
            keep = KeepFrom(old, image, At, others, (long)free * cb);
            Check("... with no room at all, it is not kept, and that is said",
                  keep.State == DiagKeep.Outcome.NotKept && keep.Why == DiagKeep.Cause.NoRoom && keep.Patches.Count == 0 &&
                      keep.Text().Contains("could not be kept"));

            // a new partition that it cannot go into
            byte[] taken = WithDiag(Fat16Partition(4200, 700), Item("Hades-Diag", "HADES-~1   ", 0, true, null));
            keep = KeepFrom(old, taken, At, others, 0);
            Check("hades-diag: an image that has something of that name already: not kept, said",
                  keep.State == DiagKeep.Outcome.NotKept && keep.Why == DiagKeep.Cause.NameTaken);
            byte[] full = Fat16Partition(4200, 700);
            for (int e = 2; e < 512; ++e) Entry(full, Root, e, ("F" + e).PadRight(8) + "TXT", 0x20);
            keep = KeepFrom(old, full, At, others, 0);
            Check("... one whose root directory is full: not kept, said", keep.State == DiagKeep.Outcome.NotKept && keep.Why == DiagKeep.Cause.NoRoom);
            byte[] differ = Fat16Partition(4200, 700);
            differ[S + 17 * S + 2 * 4000] = 7;
            keep = KeepFrom(old, differ, At, others, 0);
            Check("... one whose two FATs differ: not kept, said", keep.State == DiagKeep.Outcome.NotKept && keep.Why == DiagKeep.Cause.ImageUnknown);
            var over = new List<Patch>(others);
            var into = new Patch();
            into.Offset = At + geometry.ClusterAt(710);
            into.Bytes = new byte[cb];
            over.Add(into);
            keep = KeepFrom(old, image, At, over, 0);
            Check("... and where another change of the update writes into a cluster that the folder would take: not kept",
                  keep.State == DiagKeep.Outcome.NotKept && keep.Patches.Count == 0);
        }

        // What Windows puts in a FAT partition that it mounts, as the test of the virtual disk found it on the system
        // partition of a whole-disk install: a folder System Volume Information in the root directory (entries 2 and on
        // here, free in the image), with two files in it, in clusters that were free (702 to 705), with their entries
        // in both FATs; and, with "dirty", the bits of a volume in use. folderAt: the first cluster of that folder.
        static byte[] WithSystemVolumeInformation(byte[] partition, bool dirty, int folderAt = 702, string name = VhdTest.SystemVolumeInformation)
        {
            string why;
            byte[] p = (byte[])partition.Clone();
            Fat16 f = Fat16.Open(DiagFolder.Reader(p), p.Length, out why);
            int a = folderAt, b = folderAt + 1, c = folderAt + 2, d = folderAt + 3;
            byte[] own = ShortEntry("SYSTEM~1   ", 0x16, 0, 0);
            own[26] = (byte)a; own[27] = (byte)(a >> 8);
            byte[] names = LongNames(name, own);
            Buffer.BlockCopy(names, 0, p, (int)f.RootAt + 64, names.Length);
            Buffer.BlockCopy(own, 0, p, (int)f.RootAt + 64 + names.Length, 32);
            var dir = new byte[f.ClusterBytes];
            byte[] dot = ShortEntry(".          ", 0x10, 0, 0), dotdot = ShortEntry("..         ", 0x10, 0, 0);
            dot[26] = (byte)a; dot[27] = (byte)(a >> 8);
            Buffer.BlockCopy(dot, 0, dir, 0, 32);
            Buffer.BlockCopy(dotdot, 0, dir, 32, 32);
            byte[] settings = ShortEntry("WPSETT~1DAT", 0x20, 0, 12), guid = ShortEntry("INDEXE~1   ", 0x20, 0, 600);
            settings[26] = (byte)b; settings[27] = (byte)(b >> 8);
            guid[26] = (byte)c; guid[27] = (byte)(c >> 8);
            int put = 64;
            foreach (byte[][] e in new[] { new[] { LongNames("WPSettings.dat", settings), settings }, new[] { LongNames("IndexerVolumeGuid", guid), guid } })
            {
                Buffer.BlockCopy(e[0], 0, dir, put, e[0].Length);
                Buffer.BlockCopy(e[1], 0, dir, put + e[0].Length, 32);
                put += e[0].Length + 32;
            }
            Buffer.BlockCopy(dir, 0, p, (int)f.ClusterAt(a), dir.Length);
            Buffer.BlockCopy(Noise(12, 21), 0, p, (int)f.ClusterAt(b), 12);
            Buffer.BlockCopy(Noise(600, 22), 0, p, (int)f.ClusterAt(c), 600);
            SetFat(p, f, a, 0xFFFF);
            SetFat(p, f, b, 0xFFFF);
            SetFat(p, f, c, d);
            SetFat(p, f, d, 0xFFFF);
            if (dirty)
            {
                p[37] |= 1;
                SetFat(p, f, 1, 0x7FFF);
            }
            return p;
        }

        static void WindowsMount()
        {
            byte[] image = Fat16Partition(4200, 700);
            int windows = 0, other = 0;
            string why = null;
            Func<byte[], string> compare = delegate(byte[] disk)
            {
                VhdTest.WindowsOnly(new MemoryStream(image), new MemoryStream(disk), image.Length, out windows, out other, out why);
                return windows + "/" + other + (why != null ? "/" + why : "");
            };
            Check("whole disk in the test of the virtual disk: a system partition that is what was written has no block that differs",
                  compare(image) == "0/0");
            byte[] mounted = WithSystemVolumeInformation(image, true);
            string got = compare(mounted);
            Say("      Windows mounted it: " + got);
            Check("... one that Windows mounted (System Volume Information in free entries and clusters, its FAT entries, the bits of " +
                  "a volume in use) has only blocks that are what Windows writes", windows > 4 && other == 0 && why == null);
            Check("... the bits of a volume in use alone are Windows' (two blocks: the boot sector with the first FAT, and the second " +
                  "FAT)", CompareDirtyOnly(image, compare) == "2/0");
            byte[] more = (byte[])mounted.Clone();
            more[DataOf(image, 10) + 5] ^= 1;
            Check("... a byte of a file of the image that changed as well is not Windows'", compare(more) != null && other == 1 && why == null);
            more = (byte[])mounted.Clone();
            Entry(more, S * (1 + 2 * 17), 20, "FOO     TXT", 0x20);
            Check("... nor is another entry of the root directory", (compare(more) != null) && other == 1);
            more = (byte[])mounted.Clone();
            string unused;
            Fat16 f = Fat16.Open(DiagFolder.Reader(more), more.Length, out unused);
            SetFat(more, f, 10, 0xFFFF);
            Check("... nor the entry of a cluster that the image uses, in the FAT", compare(more) != null && other >= 1);
            more = (byte[])mounted.Clone();
            more[37] |= 4;
            Check("... nor another bit of the byte of the boot sector that says that the volume is in use", compare(more) != null && other == 1);
            Check("... a folder of another name is not taken for it", compare(WithSystemVolumeInformation(image, false, 702, "System Volume Informatio")) != null &&
                  other > 0 && windows == 0);
            Check("... nor one in clusters that the image uses (and what was there is not Windows')",
                  compare(WithSystemVolumeInformation(image, false, 300)) != null && why != null && other > 0);
        }

        // where cluster c of the made-up partitions starts
        static int DataOf(byte[] partition, int c)
        {
            string why;
            return (int)Fat16.Open(DiagFolder.Reader(partition), partition.Length, out why).ClusterAt(c);
        }

        static string CompareDirtyOnly(byte[] image, Func<byte[], string> compare)
        {
            string why;
            byte[] p = (byte[])image.Clone();
            Fat16 f = Fat16.Open(DiagFolder.Reader(p), p.Length, out why);
            p[37] |= 1;
            SetFat(p, f, 1, 0x7FFF);
            return compare(p);
        }

        // The files of what a person chose, made up: the two copies of some of them, those of several clusters, and one with nothing in it
        static DiagItem[] ChosenItems()
        {
            return new[] { Item("hades-boot-allowed", "HADES-~2   ", 0, true, Noise(1300, 21)), Item("hades-boot-allowed.2", "HADES-~12  ", 0, true, Noise(1300, 22)),
                           Item("hades-systems", "HADES-~3   ", 0, true, Noise(400, 23)), Item("hades-systems.2", "HADES-~22  ", 0, true, Noise(400, 24)),
                           Item("hades-text", "HADES-~4   ", 0, true, new byte[0]),
                           Item("hades-protection", "HADES-~5   ", 0, true, Noise(500, 35)), Item("hades-protection.2", "HADES-~6   ", 0, true, Noise(500, 36)),
                           Item("hades-unsealed.2", "HADES-~7   ", 0, true, Noise(420, 37)),
                           Item("hades-writable", "HADES-~8   ", 0, true, Noise(460, 38)),
                           Item("hades-scripts", "HADES-~9   ", 0, true, Noise(610, 39)),
                           Item("hades-autorun", "HADES-~30  ", 0, true, Noise(5000, 60)),
                           Item("hades-copies", "HADES-~31  ", 0, true, Noise(900, 61)),
                           Item("hades-update-anchor.2", "HADES-~32  ", 0, true, Noise(2100, 62)) };
        }

        // A partition with those files in it
        static byte[] WithChosen(byte[] partition, params DiagItem[] items)
        {
            string why;
            Fat16 f = Fat16.Open(DiagFolder.Reader(partition), partition.Length, out why);
            var files = new BootFiles();
            files.Files.AddRange(items);
            files.Place(Slice(partition, (int)f.DataAt), partition.Length, 0, new List<Patch>());
            return Patched(partition, 0, files.Patches);
        }

        // What an update keeps of them
        static BootFiles KeepChosen(byte[] old, byte[] image, long systemStart, List<Patch> others)
        {
            string why;
            Fat16 f = Fat16.Open(DiagFolder.Reader(image), image.Length, out why);
            return BootFiles.Keep(DiagFolder.Reader(old), old.Length, delegate { return Slice(image, (int)f.DataAt); }, image.Length, systemStart, others);
        }

        // Whether a partition has each of those files as it was made up, but for its short name, and its two FATs are the same
        static bool HasChosen(byte[] partition, params DiagItem[] items)
        {
            string why, where;
            Fat16 f = Fat16.Open(DiagFolder.Reader(partition), partition.Length, out why);
            if (f == null || !f.SameFats) return false;
            List<DiagItem> there = DiagFolder.Entries(f.Root);
            foreach (DiagItem item in items)
            {
                DiagItem has = there.Find(delegate(DiagItem i) { return i.Name == item.Name; });
                if (has == null || !DiagFolder.ReadFile(f, has) || has.Data.Length != item.Data.Length) return false;
                Buffer.BlockCopy(has.Own, 0, item.Own, 0, 11);
                item.Own[12] = has.Own[12];
                item.Names = has.Names;
                if (!DiagFolder.Same(item, has, out where)) return false;
            }
            return true;
        }

        static void Chosen()
        {
            const long At = 4L << 20;
            const int Root = S * (1 + 2 * 17);
            string why, where;
            byte[] blank = Fat16Partition(4200, 30), image = Fat16Partition(4200, 700);
            byte[] old = WithDiag(WithChosen(blank, ChosenItems()), DiagTree());
            var others = new List<Patch>();
            var renamed = new Patch();
            renamed.Offset = At + Root + 32;
            renamed.Bytes = Encoding.ASCII.GetBytes("KERNELX    ");
            others.Add(renamed);
            Fat16 geometry = Fat16.Open(DiagFolder.Reader(image), image.Length, out why);

            BootFiles kept = KeepChosen(old, image, At, others);
            Say("      " + kept.Summary());
            byte[] updated = Patched(image, At, others), with = Patched(updated, At, kept.Patches);
            Check("what was chosen of the start, the seal and the other systems: its files are in the new partition as they were, and nothing is said of them",
                  kept.Files.Count == 13 && !kept.Lost && kept.Text() == "" && HasChosen(with, ChosenItems()));
            Fat16 after = Fat16.Open(DiagFolder.Reader(with), with.Length, out why);
            bool untouched = after != null;
            for (int c = 0; untouched && c < 2 + 700; ++c) untouched = after.Table[c] == geometry.Table[c];
            for (long i = 0; untouched && i < geometry.ClusterAt(702); ++i)
                untouched = (i >= geometry.FatAt && i < geometry.RootAt) || (i >= Root + 64 && i < geometry.DataAt) || with[i] == updated[i];
            Check("... and what the new partition had stays as it was", untouched);

            // hades-diag goes in after them, as DiagFolder.Prepare puts it
            var both = new List<Patch>(others);
            both.AddRange(kept.Patches);
            DiagKeep keep = KeepFrom(old, image, At, both, 0);
            byte[] all = Patched(with, At, keep.Patches);
            Check("... with the folder hades-diag after them: both are there",
                  keep.State == DiagKeep.Outcome.Kept && keep.Verified && HasChosen(all, ChosenItems()) &&
                      DiagFolder.Same(DiagTree(), Reread(all) ?? new DiagItem(), out where));

            // their short names are taken in the image, by files with other names
            byte[] taken = WithChosen(image, Item("hades-one-more.txt", "HADES-~3   ", 0, true, Noise(10, 1)), Item("hades-two-more.txt", "HADES~1    ", 0, true, Noise(10, 2)));
            kept = KeepChosen(old, taken, At, new List<Patch>());
            with = Patched(taken, At, kept.Patches);
            Fat16 f = Fat16.Open(DiagFolder.Reader(with), with.Length, out why);
            var shorts = new HashSet<string>();
            bool alone = true;
            for (int e = 0; e < f.Root.Length && f.Root[e] != 0; e += 32)
                if ((f.Root[e + 11] & 0x3F) != 0x0F) alone &= shorts.Add(Encoding.ASCII.GetString(f.Root, e, 11));
            Check("... where the image has one of their short names for another file, that one is kept with another short name",
                  kept.Files.Count == 13 && alone && HasChosen(with, ChosenItems()) && DiagFolder.Entries(f.Root).Count == 16);

            // one copy is enough; without both, it is said
            Fat16 was = Fat16.Open(DiagFolder.Reader(old), old.Length, out why);
            List<DiagItem> there = DiagFolder.Entries(was.Root);
            Func<string, int> first = delegate(string name) { return there.Find(delegate(DiagItem i) { return i.Name == name; }).First; };
            byte[] broken = (byte[])old.Clone();
            SetFat(broken, was, first("hades-boot-allowed"), 0);
            kept = KeepChosen(broken, image, At, others);
            Check("... a copy that cannot be read is left out, and the other one is kept: nothing is lost",
                  kept.Files.Count == 12 && !kept.Lost && HasChosen(Patched(updated, At, kept.Patches), ChosenItems()[1], ChosenItems()[2], ChosenItems()[3]));
            SetFat(broken, was, first("hades-boot-allowed.2"), 0);
            kept = KeepChosen(broken, image, At, others);
            Check("... neither of the two can be read: it is said, and the others are kept",
                  kept.Files.Count == 11 && kept.Lost && kept.Text().Contains("choose it again") && HasChosen(Patched(updated, At, kept.Patches), ChosenItems()[2]));

            // nothing to keep, and nowhere to keep it
            kept = KeepChosen(blank, image, At, others);
            Check("... none of them on the old partition: nothing changes and nothing is said", kept.Patches.Count == 0 && !kept.Lost && kept.Text() == "");
            kept = KeepChosen(Noise(blank.Length, 9), image, At, others);
            Check("... an old partition that cannot be read: nothing changes", kept.Patches.Count == 0 && !kept.Lost);
            kept = KeepChosen(old, Fat16Partition(4200, 4199), At, others);
            Check("... no room in the new partition: nothing changes, and it is said", kept.Patches.Count == 0 && kept.Lost && kept.Text().Length > 0);
            byte[] differ = (byte[])image.Clone();
            differ[geometry.FatAt + geometry.FatSectors * S + 3000] ^= 1;
            kept = KeepChosen(old, differ, At, others);
            Check("... a new partition whose two FATs differ: nothing changes, and it is said", kept.Patches.Count == 0 && kept.Lost);
            kept = KeepChosen(WithChosen(blank, Item("hades-systems", "HADES-~3   ", 0, true, Noise((72 << 10) + 1, 3))), image, At, others);
            Check("... one that is larger than any that Hades writes is not kept, and it is said", kept.Patches.Count == 0 && kept.Lost);
            kept = KeepChosen(old, WithChosen(image, Item("hades-systems", "HADES-~9   ", 0, true, Noise(5, 3))), At, others);
            Check("... an image that has a file of the same name: nothing changes, and it is said", kept.Patches.Count == 0 && kept.Lost);
        }

        // The folder hades-diag across an update of a real image: a made-up one, of the size of the real ones, put
        // into the system partition that was just written for that image (as if Hades had saved it there); an update
        // from that partition keeps it, and what it writes is, but for the folder, what it writes without it.
        static void DiagReal(string directory, ImagePlan plan, string system)
        {
            string old = Path.Combine(directory, "real-sistema-con-diag.bin");
            File.Copy(system, old, true);
            using (var o = new FileStream(old, FileMode.Open, FileAccess.ReadWrite))
            {
                string why;
                Fat16 f = Fat16.Open(DiagFolder.Reader(o, o.Length), o.Length, out why);
                Check("real image: its system partition is a FAT16 (" + (why ?? "") + ")", f != null);
                if (f == null) return;
                byte[] meta = new byte[f.DataAt];
                o.Seek(0, SeekOrigin.Begin);
                o.Read(meta, 0, meta.Length);
                // (with the files of what a person chose, which go before it: BootFiles)
                var chosen = new BootFiles();
                chosen.Files.AddRange(ChosenItems());
                chosen.Place((byte[])meta.Clone(), o.Length, 0, new List<Patch>());
                foreach (Patch p in chosen.Patches) { o.Seek(p.Offset, SeekOrigin.Begin); o.Write(p.Bytes, 0, p.Bytes.Length); }
                o.Seek(0, SeekOrigin.Begin);
                o.Read(meta, 0, meta.Length);
                DiagKeep put = DiagFolder.Place(new DiagKeep(), DiagTree(300), delegate { return (byte[])meta.Clone(); }, o.Length, 0,
                                                new List<Patch>(), DiagFolder.Reserve);
                Check("... a made-up hades-diag of " + Words.Size(put.Bytes) + " is put into it", put.State == DiagKeep.Outcome.Kept);
                foreach (Patch p in put.Patches) { o.Seek(p.Offset, SeekOrigin.Begin); o.Write(p.Bytes, 0, p.Bytes.Length); }
            }
            const string there = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
            List<Patch> patches = Engine.Patches(plan, true, false, there, plan.SwitchOffset >= 0);
            DiagKeep keep;
            using (var o = new FileStream(old, FileMode.Open, FileAccess.Read)) keep = DiagFolder.Prepare(plan, o, o.Length, patches);
            Say("      " + keep.Summary());
            string with = Path.Combine(directory, "real-sistema-actualizado-diag.bin"), without = Path.Combine(directory, "real-sistema-actualizado.bin");
            var all = new List<Patch>(patches);
            all.AddRange(keep.Patches);
            bool verified = true;
            foreach (string file in new[] { with, without })
                using (var f = new FileStream(file, FileMode.Create, FileAccess.ReadWrite))
                {
                    var part = new Engine.Target();
                    part.Stream = f; part.Capacity = plan.System.Size; part.From = plan.System.Start; part.Length = plan.System.Size;
                    Engine.Write(plan, new[] { part }, file == with ? all : patches, null, null);
                    verified &= part.Result.Verified;
                    if (file == with) DiagFolder.Confirm(keep, DiagFolder.Reader(f, plan.System.Size), plan.System.Size);
                }
            Check("real image, update: the folder hades-diag of the old system partition is kept, every file of it (48 files in " +
                  "8 folders), and read back from what was written it is the same",
                  keep.State == DiagKeep.Outcome.Kept && keep.Files == 48 && keep.Folders == 8 && keep.Verified && verified);
            Check("... and so are the files of what a person chose of the other systems", keep.Chosen.Files.Count == ChosenItems().Length && !keep.Chosen.Lost &&
                  HasChosen(File.ReadAllBytes(with), ChosenItems()));
            // what is written with the folder is what is written without it, but where its patches are
            long differ = 0, inside = 0;
            var spans = new List<Patch>(keep.Patches);
            spans.Sort(delegate(Patch x, Patch y) { return x.Offset.CompareTo(y.Offset); });
            using (var a = new FileStream(with, FileMode.Open, FileAccess.Read))
            using (var b = new FileStream(without, FileMode.Open, FileAccess.Read))
            {
                var x = new byte[1 << 20];
                var y = new byte[1 << 20];
                int s = 0;
                for (long done = 0; done < plan.System.Size; done += x.Length)
                {
                    int want = (int)Math.Min(x.Length, plan.System.Size - done);
                    a.Read(x, 0, want);
                    b.Read(y, 0, want);
                    for (int i = 0; i < want; ++i)
                    {
                        if (x[i] == y[i]) continue;
                        long at = plan.System.Start + done + i;
                        while (s < spans.Count && spans[s].Offset + spans[s].Bytes.Length <= at) ++s;
                        if (s < spans.Count && spans[s].Offset <= at) ++inside;
                        else ++differ;
                    }
                }
            }
            Say("      bytes that differ from the update without the folder: " + inside + " where its patches are, " + differ + " elsewhere");
            Check("... and the rest of what the update writes is what it writes without the folder, byte for byte", differ == 0 && inside > 0);
            File.Delete(without);
            File.Delete(old);
        }

        // An image that says that it hides the other internal disks by itself and that has the switch of the
        // diagnostics: what the installer finds in it, and what it writes for an internal disk and with the
        // diagnostics turned on.
        static void Newer(string directory)
        {
            long[] at, unused;
            byte[] img = MakeImage(4, true, out at, 4, true, 1);
            string raw = Path.Combine(directory, "newer.img"), packed = raw + ".gz";
            File.WriteAllBytes(raw, img);
            using (var f = File.Create(packed))
            using (var gz = new GZipStream(f, CompressionMode.Compress))
                gz.Write(img, 0, img.Length);
            const long inPartition = RootAt + SwitchEntry * 32;
            long switchAt = P1 * S + inPartition;
            foreach (string path in new[] { raw, packed })
            {
                string kind = Engine.IsGzip(path) ? "compressed" : "uncompressed";
                ImagePlan quick = Engine.Plan(path, false, null, null), plan = Engine.Plan(path, true, null, null);
                Check(kind + " newer image: it says that it hides the other internal disks by itself, and the switch of its " +
                      "diagnostics is found, off, with and without reading the image through",
                      plan.HidesOtherDisks && plan.StorageAnywhere && plan.HideOffsets.Count == 4 && plan.SwitchOffset == switchAt &&
                          !quick.Scanned && quick.SwitchOffset == switchAt);

                // the system partition for an internal disk
                var system = new ProbeStream(Disk(P1Size * S));
                var part = new Engine.Target();
                part.Stream = system; part.Capacity = P1Size * S; part.From = plan.System.Start; part.Length = plan.System.Size;
                Engine.Write(plan, new[] { part }, Engine.ForInternalDisk(plan), null, null);
                var sys = new byte[P1Size * S];
                system.Position = 0;
                system.Read(sys, 0, sys.Length);
                long different = 0;
                for (int i = 0; i < sys.Length; ++i) different += sys[i] != img[P1 * S + i] ? 1 : 0;
                bool inPlace = true;
                string put = Engine.HideOthers.PadRight(Engine.HideInternal.Length);
                foreach (long where in at)
                    inPlace &= Encoding.ASCII.GetString(sys, (int)(where - P1 * S), put.Length) == put;
                long there;
                Check(kind + " newer image, internal disk: each of its four entries asks it to hide the other disks, in the place " +
                      "of what hid them all and no longer than that; nothing else changes, and the switch stays off",
                      part.Result.Verified && inPlace && Count(sys, Engine.HideOthers) == 4 && Count(sys, Engine.HideInternal) == 0 &&
                          different > 4 * 20 && different <= 4 * Engine.HideInternal.Length &&
                          Engine.ReadSwitch(new MemoryStream(sys), sys.Length, out there) == Engine.Switch.Off && there == inPartition);

                // the whole image, as on a USB drive, with the diagnostics turned on
                var disk = new ProbeStream(Disk(100L << 20));
                WriteResult r = Engine.WriteWhole(quick, disk, 100L << 20, Engine.Patches(quick, false, true, null, true), null, null);
                var got = new byte[img.Length];
                disk.Position = 0;
                disk.Read(got, 0, got.Length);
                different = 0;
                for (int i = 0; i < got.Length; ++i) different += got[i] != img[i] ? 1 : 0;
                Engine.Switch state = Engine.ReadSwitch(new MemoryStream(got, (int)(P1 * S), (int)(P1Size * S)), P1Size * S, out there);
                Check(kind + " newer image, diagnostics: what is written has the switch on and is two bytes away from the image " +
                      "(the FF of OFF), and it reads back the same",
                      r.Verified && different == 2 && state == Engine.Switch.On && there == inPartition &&
                          Encoding.ASCII.GetString(got, (int)switchAt, 11) == Engine.SwitchOn);

                // which changes each way of writing makes: an install on a USB drive none, unless the diagnostics
                // are asked for; inside the PC the four entries, and with the whole image its partition table
                // too (twice the entries and the header); an update the four names of the storage
                const string there2 = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
                Func<List<Patch>, bool> turnsOn = delegate(List<Patch> list)
                {
                    int hits = 0;
                    foreach (Patch p in list) if (p.Offset == switchAt && Encoding.ASCII.GetString(p.Bytes) == Engine.SwitchOn) ++hits;
                    return hits == 1;
                };
                bool counts = Engine.Patches(plan, false, true, null, false).Count == 0 &&
                              Engine.Patches(plan, false, true, null, true).Count == 1 &&
                              Engine.Patches(plan, true, true, null, false).Count == 8 &&
                              Engine.Patches(plan, true, true, null, true).Count == 9 &&
                              Engine.Patches(plan, true, false, null, false).Count == 4 &&
                              Engine.Patches(plan, true, false, null, true).Count == 5 &&
                              Engine.Patches(plan, false, false, there2, false).Count == 4 &&
                              Engine.Patches(plan, false, false, there2, true).Count == 5 &&
                              Engine.Patches(plan, true, false, there2, false).Count == 8 &&
                              Engine.Patches(plan, true, false, there2, true).Count == 9;
                bool asked = true;
                foreach (bool inside in new[] { false, true })
                    foreach (bool table in new[] { false, true })
                        foreach (string storage in new[] { null, there2 })
                            asked &= turnsOn(Engine.Patches(plan, inside, table, storage, true)) &&
                                     !turnsOn(Engine.Patches(plan, inside, table, storage, false));
                Check(kind + " newer image: every way of writing makes the changes it should and no other, and turns the " +
                      "diagnostics on exactly when they are asked for", counts && asked);
            }
            // what is not a switch that can be turned on, and what tells that the diagnostics are on
            bool none = true, told = true;
            string wrong = "";
            foreach (int fat in new[] { 0, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12 })
            {
                byte[] other = MakeImage(4, true, out unused, 4, true, fat);
                File.WriteAllBytes(raw, other);
                ImagePlan plan = Engine.Plan(raw, false, null, null);
                long there;
                Engine.Switch state = Engine.ReadSwitch(new MemoryStream(other, (int)(P1 * S), (int)(P1Size * S)), P1Size * S, out there);
                bool on = fat != 0 && SwitchState(fat) == Engine.Switch.On;
                bool ok = plan.SwitchOffset == -1 && Throws(delegate { Engine.DiagnosticsOn(plan); }) &&
                          state == (on ? Engine.Switch.On : Engine.Switch.None) &&
                          there == (on ? RootAt + SwitchIndex(fat) * 32 : -1);
                none &= ok;
                // ... and the image says that it has them on, which is what is written from it whatever is asked
                told &= plan.SwitchOn == on;
                if (!ok || plan.SwitchOn != on) wrong += " " + fat + ":" + state + "@" + there + (plan.SwitchOn ? "+" : "-");
            }
            Check("an image without the switch, off, has no diagnostics to turn on: one whose system partition is not a FAT, " +
                  "one that has only a deleted file, a folder and a long name like it, one whose long name says OFF or is of " +
                  "no file, one whose switch has a long name next to it, and the ones that have them on already (the file as " +
                  "the installer leaves it, next to the one that is off, with another ending, with two endings and a long " +
                  "name, in small letters, or with one more letter)" + wrong,
                  none);
            Check("an image says that it has its diagnostics on exactly when it has a file whose name starts with DIAG-ON" + wrong,
                  told);
            File.WriteAllBytes(raw, MakeImage(4, true, out unused, 4, true, 4));
            Check("a volume whose label is the name of the switch, on: the label is no file, and the switch is found, off",
                  Engine.Plan(raw, false, null, null).SwitchOffset == switchAt);
            // (the boot menu of an image that says its version names its entries in another way: Window.GoodToKnow)
            string says = "";
            foreach (int fat in new[] { 1, 13, 14, 15 })
            {
                File.WriteAllBytes(raw, MakeImage(4, true, out unused, 4, true, fat));
                ImagePlan plan = Engine.Plan(raw, false, null, null);
                says += fat + ":" + (plan.SaysVersion ? "+" : "-") + (plan.SwitchOn ? "on" : plan.SwitchOffset == switchAt ? "off" : "?") + " ";
            }
            Check("an image says its version where it has the file VERSION.TXT, whatever its switch says, and a folder with that name is " +
                  "no file: " + says, says == "1:-off 13:+off 14:+on 15:-off ");
            // a partition that ends before its root directory does, and what is not a FAT of the kind an image has
            long cut;
            var whole = new byte[RootAt + 512 * 32];
            Buffer.BlockCopy(img, (int)(P1 * S), whole, 0, whole.Length);
            Check("the switch is read from a partition that ends with its root directory, and not from one that is cut short " +
                  "or said to be shorter than that",
                  Engine.ReadSwitch(new MemoryStream(whole), whole.Length, out cut) == Engine.Switch.Off && cut == inPartition &&
                      Engine.ReadSwitch(new MemoryStream(whole, 0, whole.Length - S), whole.Length, out cut) == Engine.Switch.None &&
                      Engine.ReadSwitch(new MemoryStream(whole), whole.Length - 1, out cut) == Engine.Switch.None &&
                      Engine.ReadSwitch(new MemoryStream(whole, 0, S), whole.Length, out cut) == Engine.Switch.None &&
                      Engine.ReadSwitch(new MemoryStream(new byte[100]), 100, out cut) == Engine.Switch.None);
            // (offset in the boot sector, value): no root directory of its own (FAT32), no sector size (exFAT), nothing
            // reserved (NTFS), three copies of the FAT, a FAT of no sectors, sectors of 4096 bytes, no signature
            bool refused = true;
            foreach (int[] change in new[] { new[] { 18, 0 }, new[] { 12, 0 }, new[] { 14, 0 }, new[] { 16, 3 }, new[] { 22, 0 },
                                             new[] { 12, 16 }, new[] { 510, 0 } })
            {
                var odd = (byte[])whole.Clone();
                odd[change[0]] = (byte)change[1];
                refused &= Engine.ReadSwitch(new MemoryStream(odd), odd.Length, out cut) == Engine.Switch.None && cut == -1;
            }
            Check("nothing is looked for in a partition that is not a FAT with a root directory of its own and sectors of 512 bytes",
                  refused);
            File.Delete(raw);
            File.Delete(packed);
        }

        static DiskInfo Make(int number, string name, int bus, long gb, char letter)
        {
            var d = new DiskInfo();
            d.Number = number;
            d.Name = name;
            d.Serial = "SERIAL" + number;
            d.UniqueId = "ID" + number;
            d.BusType = bus;
            d.Size = gb << 30;
            d.PartitionStyle = 2;
            if (letter != '\0')
            {
                var p = new PartitionInfo();
                p.Number = 2; p.Offset = 16L << 20; p.Size = d.Size - (32L << 20); p.Letter = letter; p.GptType = Disks.BasicType;
                d.Partitions.Add(p);
                var v = new VolumeInfo();
                v.Letter = letter; v.Label = L.T("Data"); v.FileSystem = "NTFS"; v.Ready = true; v.Size = p.Size; v.Used = p.Size / 3;
                d.Volumes.Add(v);
            }
            return d;
        }

        static PartitionInfo Part(int number, long size, string type, char letter)
        {
            var p = new PartitionInfo();
            p.Number = number; p.Size = size; p.GptType = type; p.Letter = letter;
            return p;
        }

        // A made-up internal disk with the given partitions, one after another, and after them the two of
        // Hades. systemLetter: the letter that Windows gives the system partition of Hades when the disk was
        // written as a USB drive is ('\0': none, as the installer leaves it on an internal disk).
        static DiskInfo HadesDisk(int number, char systemLetter, out PartitionInfo system, out PartitionInfo storage,
                                  params PartitionInfo[] others)
        {
            DiskInfo d = Make(number, "Disk with Hades " + number, 17, 1863, '\0');
            long at = 1L << 20;
            foreach (PartitionInfo p in others)
            {
                p.Offset = at;
                at = p.End;
                d.Partitions.Add(p);
            }
            system = Part(others.Length + 1, 1L << 30, systemLetter != '\0' ? Disks.BasicType : Disks.EfiType, systemLetter);
            system.Offset = at;
            storage = Part(others.Length + 2, 64L << 30, Disks.LinuxType, '\0');
            storage.Offset = system.End;
            d.Hades = system;
            d.Partitions.Add(system);
            d.Partitions.Add(storage);
            foreach (PartitionInfo p in d.Partitions)
            {
                if (p.Letter == '\0') continue;
                var v = new VolumeInfo();
                v.Letter = p.Letter; v.FileSystem = p == system ? "FAT32" : "NTFS"; v.Ready = true; v.Size = p.Size; v.Used = p.Size / 2;
                d.Volumes.Add(v);
            }
            return d;
        }

        static Keep Keeps(char windows, params char[] others)
        {
            var keep = new Keep();
            keep.Windows = windows;
            keep.Letters.Add(windows);
            keep.Letters.AddRange(others);
            return keep;
        }

        static Extent Stretch(int disk, long offset, long length)
        {
            var e = new Extent();
            e.Disk = disk; e.Offset = offset; e.Length = length;
            return e;
        }

        // realImage: the image that the tests were given, if any (here only where it is counts: on a PC with
        // more than one disk, an image on another disk than Windows makes the last check tell disks apart).
        // The disk that a destructive step acts on is the one that the person chose, not whatever disk has its number now
        // (DiskInfo.SameAs and SameTable, Disks.TableId, DiskPin, Disks.DataPartition), and a disk with sectors of 4096 bytes
        // is not written an image made for sectors of 512 (Disks.SectorsFit). Without a disk: what can be told apart here.
        static void DiskPins(string directory)
        {
            Func<string, DiskInfo> stick = delegate(string path)
            {
                DiskInfo d = Make(3, "Stick", 7, 29, 'F');
                d.Path = path;
                d.TableId = "0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f9";
                d.LogicalSector = 512;
                return d;
            };
            const string pathA = @"\\?\usbstor#disk&ven_one&prod_stick#0001#{53f56307-b6bf-11d0-94f2-00a0c91efb8b}";
            const string pathB = @"\\?\usbstor#disk&ven_one&prod_stick#0002#{53f56307-b6bf-11d0-94f2-00a0c91efb8b}";
            DiskInfo chosen = stick(pathA), again = stick(pathA), other = stick(pathB);
            Check("a disk is the one that was chosen only with the same device path: another drive that Windows gives its number " +
                  "(of the same model, name and size) is not", chosen.SameAs(again) && !chosen.SameAs(other));
            var tables = new List<DiskInfo>();
            DiskInfo t = stick(pathA);
            t.TableId = "0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8fa";
            tables.Add(t);
            t = stick(pathA);
            t.PartitionStyle = 1;
            tables.Add(t);
            t = stick(pathA);
            t.Partitions[0].Offset += 1L << 20;
            tables.Add(t);
            t = stick(pathA);
            t.Partitions[0].Size -= 1L << 20;
            tables.Add(t);
            t = stick(pathA);
            t.Partitions[0].GptType = Engine.LinuxData.ToString("B");
            tables.Add(t);
            t = stick(pathA);
            t.Partitions.Add(Part(3, 1L << 20, Disks.BasicType, '\0'));
            tables.Add(t);
            bool allOther = true;
            foreach (DiskInfo d in tables) allOther &= chosen.SameAs(d) && !chosen.SameTable(d);
            Check("... and it has the partition table that the person saw: its identifier, its style, and where each partition " +
                  "starts, how long it is and its type (still the same disk, with another table)", chosen.SameTable(again) && allOther);
            Check("the identifier of a partition table as Windows lists it: the GUID of a GPT disk, in lower case and without braces; " +
                  "the signature of an MBR disk, in eight hex digits; nothing for a disk without a table",
                  Disks.TableId(2, "{0A1B2C3D-4E5F-6071-8293-A4B5C6D7E8F9}", null) == "0a1b2c3d-4e5f-6071-8293-a4b5c6d7e8f9" &&
                      Disks.TableId(1, "", (uint)0xDEADBEEF) == "deadbeef" && Disks.TableId(1, null, (uint)0x1234) == "00001234" &&
                      Disks.TableId(1, "", null) == "00000000" && Disks.TableId(0, "{0A1B2C3D-4E5F-6071-8293-A4B5C6D7E8F9}", (uint)5) == "");

            // A disk that cannot be held, or whose handle does not answer as the disk that was chosen, is never used: here a
            // file (which is no disk of that number), with a partition table listed and without one, and a disk that is not there
            string file = Path.Combine(directory, "not-a-disk.bin");
            File.WriteAllBytes(file, new byte[64 << 10]);
            Func<DiskInfo, string> take = delegate(DiskInfo d)
            {
                try
                {
                    using (DiskPin.Take(d, true, "STAGE")) return "held";
                }
                catch (DiskChangedException e) { return e.Message; }
                catch (Exception e) { return e.GetType().Name + ": " + e.Message; }
            };
            DiskInfo notDisk = stick(file);
            notDisk.Number = 99;
            DiskInfo blank = stick(file);
            blank.Number = 99;
            blank.TableId = "";
            DiskInfo gone = stick("");
            gone.Number = 999;
            string asFile = take(notDisk), asBlank = take(blank), asGone = take(gone);
            byte[] after = File.ReadAllBytes(file);
            bool zeros = after.Length == 64 << 10;
            foreach (byte b in after) zeros &= b == 0;
            File.Delete(file);
            Check("a disk that cannot be held, or whose handle does not answer as that disk (a file, a disk that is not there), " +
                  "is not used: nothing is done to it, and what is said is how far the work had gone",
                  asFile == "STAGE" && asBlank == "STAGE" && asGone == "STAGE" && zeros);
            if (asFile != "STAGE" || asBlank != "STAGE" || asGone != "STAGE") Say("      " + asFile + " / " + asBlank + " / " + asGone);

            // The data partition that is formatted when Hades is taken off a whole disk
            Func<int, long, string, char, PartitionInfo> at = delegate(int number, long offset, string type, char letter)
            {
                PartitionInfo p = Part(number, 8L << 30, type, letter);
                p.Offset = offset;
                return p;
            };
            const long M = 1L << 20;
            var two = new List<PartitionInfo> { at(1, M, "", 'E'), at(2, 9000 * M, "", 'F') };
            var gpt = new List<PartitionInfo> { at(1, M, Disks.BasicType, 'E'), at(2, 17 * M, Engine.EfiSystem.ToString("B"), 'S'),
                                                 at(3, 9000 * M, Disks.BasicType, '\0') };
            int n;
            PartitionInfo second = Disks.DataPartition(two, 9000 * M, true, out n);
            PartitionInfo none = Disks.DataPartition(two, 5 * M, true, out n);
            PartitionInfo unsure = Disks.DataPartition(two, -1, true, out n);
            int unsureCount = n;
            PartitionInfo only = Disks.DataPartition(two.GetRange(0, 1), -1, true, out n);
            PartitionInfo noLetter = Disks.DataPartition(gpt, 9000 * M, false, out n);
            PartitionInfo gptOne = Disks.DataPartition(gpt, M, false, out n);
            Check("the data partition that is formatted is the one that Windows says it made (where it starts), the only one of " +
                  "its kind with a letter: never another volume of the disk, and none when that is not sure",
                  second == two[1] && none == null && unsure == null && unsureCount == 2 && only == two[0] && noLetter == null &&
                      gptOne == gpt[0]);

            // Sectors of 4096 bytes
            Keep keep = Keeps('C', 'D');
            long image = 1L << 30;
            DiskInfo e512 = stick(pathA), k4 = stick(pathA), unknown = stick(pathA), inside = Make(1, "Data disk", 17, 1863, 'E');
            k4.LogicalSector = 4096;
            unknown.LogicalSector = 0;
            inside.LogicalSector = 4096;
            string why = Disks.Classify(k4, Place.Usb, image, keep, null);
            Check("a drive with sectors of 4096 bytes is not offered for an image, and says why; one of 512 (512e too), or whose " +
                  "sectors Windows does not say, is offered as before, and so is a drive of 4096 where no image is written yet",
                  why == Disks.SectorsReason(4096) && why.Contains("4096") && Disks.Classify(inside, Place.Internal, image, keep, null) != null &&
                      Disks.Classify(e512, Place.Usb, image, keep, null) == null && Disks.Classify(unknown, Place.Usb, image, keep, null) == null &&
                      Disks.Classify(k4, Place.Usb, 0, keep, null) == null);
            Check("... and the disk itself, asked before anything is written, is refused with a sentence that says that nothing was written",
                  !Disks.SectorsFit(4096) && !Disks.SectorsFit(520) && Disks.SectorsFit(512) && Disks.SectorsFit(0) &&
                      Disks.SectorsRefusal(4096).Contains("4096") && Disks.SectorsRefusal(4096).Contains("Nothing was written"));
        }

        // The log names the disks, their partitions and file systems by names of this run (Log.Private): no serial number, GUID,
        // UUID nor serial number of a FAT volume as it is, the same name for the same one in every line, another for another.
        static void LogNames(string directory)
        {
            string folder = Path.Combine(directory, "log");
            Directory.CreateDirectory(folder);
            string file = Path.Combine(folder, Log.Name);
            if (File.Exists(file)) File.Delete(file);
            const string part = "0b9d2c1e-3f4a-4b5c-8d6e-7f8091a2b3c4", fs = "c4b3a291-8f7e-4d6c-9b5a-4e3d2c1b0a9f",
                         other = "0b9d2c1e-3f4a-4b5c-8d6e-7f8091a2b3c5";
            string text;
            try
            {
                Log.Open(folder);
                Log.Drive("A1B2C3D4E5F6");
                Log.Drive("1000");
                Log.Line("update: system #2; the storage is " + fs + " (the image names " + part + "); the boot partition is 1A2B-3C4D; " +
                         "type " + Disks.LinuxType + "; serial A1B2C3D4E5F6; 10000 bytes");
                Log.Line("disk 3: Windows gives that number to \\\\?\\usbstor#disk&ven_generic&prod_flash_disk&rev_1.00#a1b2c3d4e5f6&0#" +
                         "{53f56307-b6bf-11d0-94f2-00a0c91efb8b} now; " + part.ToUpperInvariant() + " {" + part + "} " + other +
                         " 1A2B-3C4D HadesDrives-950551e4-7795-4444-a31d-91365264cad8");
            }
            finally { Log.Close(); }
            text = File.ReadAllText(file);
            string[] lines = text.Split(new[] { "\r\n" }, StringSplitOptions.RemoveEmptyEntries);
            var names = new List<List<string>>();
            foreach (string line in lines)
            {
                var found = new List<string>();
                foreach (Match m in Regex.Matches(line, "(?:uuid|serial|volume)~[0-9a-f]{8}")) found.Add(m.Value);
                names.Add(found);
            }
            string s = Log.Id("serial", "A1B2C3D4E5F6"), p = Log.Id("uuid", part), f = Log.Id("uuid", fs), o = Log.Id("uuid", other),
                   v = Log.Id("volume", "1A2B-3C4D");
            bool ok = lines.Length == 2 && text.IndexOf("a1b2c3d4e5f6", StringComparison.OrdinalIgnoreCase) < 0 &&
                      text.IndexOf(part, StringComparison.OrdinalIgnoreCase) < 0 && !text.Contains(fs) && !text.Contains(other) &&
                      !text.Contains("1A2B-3C4D") && text.Contains(Disks.LinuxType.Trim('{', '}')) && text.Contains("10000 bytes") &&
                      text.Contains("{53f56307-b6bf-11d0-94f2-00a0c91efb8b}") && text.Contains("HadesDrives-950551e4-7795-4444-a31d-91365264cad8") &&
                      string.Join(" ", names[0]) == string.Join(" ", new[] { f, p, v, s }) &&
                      string.Join(" ", names[1]) == string.Join(" ", new[] { s, p, p, o, v }) &&
                      p != o && p != "uuid~" + Sha(Encoding.UTF8.GetBytes("uuid:" + part), 0, ("uuid:" + part).Length).Substring(0, 8);
            Check("the log names a disk, its partitions and file systems by names of this run (kind~...): no serial number, GUID, " +
                  "UUID nor FAT serial in it, also inside a path of Windows, the same name for the same one in every line and in any " +
                  "case, another for another; the types of partitions and the vendors of EFI variables as they are", ok);

            string[,] paths =
            {
                { @"writing C:\Users\Ana Gil\Downloads\LibreELEC-Hades.img.gz: 12 bytes", @"writing C:\Users\[user]\Downloads\LibreELEC-Hades.img.gz: 12 bytes" },
                { @"cannot open 'c:\users\ana\x.img' or D:\Users\ANA~1\y (denied)", @"cannot open 'c:\users\[user]\x.img' or D:\Users\[user]\y (denied)" },
                { @"the folder is C:\Users\ana now", @"the folder is C:\Users\[user] now" },
                { @"\\?\C:\Users\ana\x", @"\\?\C:\Users\[user]\x" },
                { @"image \\NAS-ANA\Films of Ana\hades\x.img.gz", @"image \\[computer]\[share]\hades\x.img.gz" },
                { @"image \\?\UNC\NAS-ANA\Films\x.img.gz", @"image \\?\UNC\[computer]\[share]\x.img.gz" },
                // nobody's: as they are
                { @"C:\Users\Public\Downloads\x.img, D:\Hades\x.img.gz, E:\", @"C:\Users\Public\Downloads\x.img, D:\Hades\x.img.gz, E:\" },
                { @"\\.\PhysicalDrive3, \\?\GLOBALROOT\Device\Harddisk3\Partition1\x, \\.\pipe\y", @"\\.\PhysicalDrive3, \\?\GLOBALROOT\Device\Harddisk3\Partition1\x, \\.\pipe\y" }
            };
            string wrong = "";
            for (int i = 0; i < paths.GetLength(0); ++i)
                if (Log.Private(paths[i, 0]) != paths[i, 1] || Log.Private(paths[i, 1]) != paths[i, 1]) wrong += " <" + Log.Private(paths[i, 0]) + ">";
            Check("the log does not say who uses this PC (the folder of a user in a path), nor the computer and the share where an image " +
                  "is; the folders of nobody and the paths of disks as they are" + wrong, wrong == "");
        }

        // The image that the person chose is held from then on (ImageFile): no program can write it, rename it or delete it,
        // and what is planned, checked and written is read from that file, whatever its name comes to be.
        static void HeldImage(string directory)
        {
            long[] unused;
            byte[] img = MakeImage(4, true, out unused);
            string folder = Path.Combine(directory, "held");
            if (Directory.Exists(folder)) Directory.Delete(folder, true);
            string first = Path.Combine(folder, "first"), second = Path.Combine(folder, "second"), link = Path.Combine(folder, "link");
            Directory.CreateDirectory(first);
            Directory.CreateDirectory(second);
            string path = Path.Combine(first, "chosen.img");
            File.WriteAllBytes(path, img);
            byte[] otherImg = (byte[])img.Clone();
            otherImg[otherImg.Length / 2] ^= 1;
            File.WriteAllBytes(Path.Combine(second, "chosen.img"), otherImg);
            string whole = Sha(img, 0, img.Length), otherHash = Sha(otherImg, 0, otherImg.Length);
            try
            {
                ImageFile.Hold(path);
                ImagePlan plan = Engine.Plan(path, true, null, null);
                bool write = Throws(delegate { File.WriteAllBytes(path, otherImg); });
                bool open = Throws(delegate { using (new FileStream(path, FileMode.Open, FileAccess.Write, FileShare.ReadWrite | FileShare.Delete)) { } });
                bool rename = Throws(delegate { File.Move(path, path + ".old"); });
                bool delete = Throws(delegate { File.Delete(path); });
                Check("the image that was chosen is held: while it is, no program can write it, open it to write, rename it or delete it",
                      write && open && rename && delete && File.Exists(path) && !File.Exists(path + ".old") &&
                          Engine.FileHash(path, null, null) == whole && plan.Size == img.Length);
                ImageFile.Release();

                // chosen through a junction, which is then made to point to another folder with another file of that name
                string through = Path.Combine(link, "chosen.img");
                if (!Junction(link, first))
                {
                    Say("NOT RUN: a junction could not be made here (mklink /J), so the image chosen through one is not tried.");
                    ++notRun;
                }
                else
                {
                    ImageFile.Hold(through);
                    bool moved = Directory.Exists(link) && Unjunction(link) && Junction(link, second);
                    string now = Engine.FileHash(through, null, null);
                    ImagePlan again = Engine.Plan(through, true, null, null);
                    bool confirmed = !Throws(delegate { ImageFile.Confirm(through); });
                    bool byName;
                    using (var f = new FileStream(through, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                        byName = f.Length == otherImg.Length && Sha(ReadWhole(f), 0, otherImg.Length) == otherHash;
                    Check("... and what is read of it, for the plan, the hash and the writing, is that file, even when its name now " +
                          "leads to another one", moved && byName && now == whole && again.Size == img.Length && confirmed);
                    ImageFile.Release();
                    Unjunction(link);
                }

                // open to write by another program when it is chosen (a download that has not finished)
                string message = null;
                using (new FileStream(path, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite))
                {
                    try { ImageFile.Hold(path); message = "held"; }
                    catch (IOException e) { message = e.Message; }
                }
                Check("an image that another program has open to write is not taken, and it says so", message != null &&
                      message.Contains("open for writing in another program"));

                // what Operations writes in the window is the image that is held, and no other
                bool before = ImageFile.Required;
                ImageFile.Required = true;
                bool refused = Throws(delegate { ImageFile.Confirm(path); });
                ImageFile.Hold(path);
                bool taken = !Throws(delegate { ImageFile.Confirm(path); });
                bool otherRefused = Throws(delegate { ImageFile.Confirm(Path.Combine(second, "chosen.img")); });
                ImageFile.Required = before;
                Check("... in the window, an image that is not the one held is not written", refused && taken && otherRefused);
                ImageFile.Release();
                bool free = !Throws(delegate { File.WriteAllBytes(path, otherImg); }) && Engine.FileHash(path, null, null) == otherHash;
                Check("... and once another image is chosen, or none, the file is free again", free);
            }
            finally
            {
                ImageFile.Release();
                if (Directory.Exists(link)) Unjunction(link);
                if (Directory.Exists(folder)) Directory.Delete(folder, true);
            }
        }

        static byte[] ReadWhole(Stream s)
        {
            var b = new byte[s.Length];
            ReadAll(s, b);
            return b;
        }

        // A junction (mklink /J: no administrator needed) and its removal, which leaves the folder that it points to as it is
        static bool Junction(string link, string target)
        {
            var info = new System.Diagnostics.ProcessStartInfo("cmd.exe", "/c mklink /J \"" + link + "\" \"" + target + "\"");
            info.UseShellExecute = false;
            info.CreateNoWindow = true;
            info.RedirectStandardOutput = true;
            using (var p = System.Diagnostics.Process.Start(info))
            {
                p.StandardOutput.ReadToEnd();
                p.WaitForExit();
                return p.ExitCode == 0 && Directory.Exists(link);
            }
        }

        static bool Unjunction(string link)
        {
            try
            {
                Directory.Delete(link, false);
                return !Directory.Exists(link);
            }
            catch (IOException) { return false; }
        }

        static void Classification(string realImage)
        {
            Keep keep = Keeps('C', 'D');
            var guarded = new List<string>(new[] { "SERIAL7" });
            long image = 1L << 30;
            DiskInfo windows = Make(0, "Windows disk", 17, 1863, 'C');
            windows.IsBoot = windows.IsSystem = true;
            DiskInfo data = Make(1, "Data disk", 17, 1863, 'E');
            DiskInfo program = Make(2, "Disk with the program", 17, 1863, 'D');
            DiskInfo stick = Make(3, "Stick", 7, 29, 'F');
            DiskInfo tiny = Make(4, "Small stick", 7, 0, 'G');
            tiny.Size = 512L << 20;
            DiskInfo locked = Make(5, "Card", 12, 64, 'H');
            locked.IsReadOnly = true;
            DiskInfo virtualDisk = Make(6, "Virtual disk", 15, 20, 'I');
            DiskInfo guardedDisk = Make(7, "Protected disk", 17, 1863, 'J');
            DiskInfo usbWithProgram = Make(8, "USB with the program", 7, 500, 'D');
            // the program on a partition of 100 MB, with nothing else on the disk that has a letter
            DiskInfo programSmall = Make(9, "Disk with the program on a small partition", 17, 1863, 'D');
            programSmall.Partitions[0].Size = programSmall.Volumes[0].Size = 100L << 20;
            // ... and on the second of two volumes
            DiskInfo programSecond = Make(10, "Disk with two volumes", 17, 1863, 'K');
            {
                var p = new PartitionInfo();
                p.Number = 3; p.Offset = programSecond.Partitions[0].End; p.Size = 64L << 30; p.Letter = 'D'; p.GptType = Disks.BasicType;
                programSecond.Partitions[0].Size -= p.Size;
                p.Offset = programSecond.Partitions[0].End;
                programSecond.Partitions.Add(p);
                var v = new VolumeInfo();
                v.Letter = 'D'; v.FileSystem = "NTFS"; v.Ready = true; v.Size = p.Size; v.Used = p.Size / 2;
                programSecond.Volumes.Add(v);
            }
            DiskInfo guardedProgram = Make(11, "Protected disk with the program", 17, 1863, 'D');
            guarded.Add("SERIAL11");
            DiskInfo lockedInside = Make(12, "Write-protected internal disk", 17, 1863, 'L');
            lockedInside.IsReadOnly = true;
            Disks.AllowVirtual = false;
            Check("USB: the stick is offered and nothing else (not the Windows disk, nor the internal ones, nor the small one, nor " +
                  "the write-protected one, nor the one that holds this program)",
                  Disks.Classify(stick, Place.Usb, image, keep, guarded) == null &&
                      Disks.Classify(windows, Place.Usb, image, keep, guarded) != null &&
                      Disks.Classify(data, Place.Usb, image, keep, guarded) != null &&
                      Disks.Classify(tiny, Place.Usb, image, keep, guarded) != null &&
                      Disks.Classify(locked, Place.Usb, image, keep, guarded) != null &&
                      Disks.Classify(virtualDisk, Place.Usb, image, keep, guarded) != null &&
                      Disks.Classify(usbWithProgram, Place.Usb, image, keep, guarded) != null);
            Check("internal disk: the data disk and the one that holds this program are offered, and nothing else (not the " +
                  "Windows disk, nor the one on the list of protected disks, nor a USB stick, nor a virtual disk)",
                  Disks.Classify(data, Place.Internal, image, keep, guarded) == null &&
                      Disks.Classify(program, Place.Internal, image, keep, guarded) == null &&
                      Disks.Classify(windows, Place.Internal, image, keep, guarded) != null &&
                      Disks.Classify(guardedDisk, Place.Internal, image, keep, guarded) != null &&
                      Disks.Classify(stick, Place.Internal, image, keep, guarded) != null &&
                      Disks.Classify(virtualDisk, Place.Internal, image, keep, guarded) != null);
            // What erases a whole disk and what does not. The disk that holds this program (or the image, or the
            // files of the user: any letter that is kept) can give room, be updated and have Hades taken off it,
            // and can never be erased.
            Check("the disk that holds this program: room can be made on it, and erasing it is refused; the data disk can be both",
                  Disks.Kept(program, keep) == "D:" && Disks.Kept(data, keep) == null &&
                      Disks.Refusal(program, Place.Internal, image, keep, guarded, false) == null &&
                      Disks.Refusal(program, Place.Internal, image, keep, guarded, true) != null &&
                      Disks.Refusal(data, Place.Internal, image, keep, guarded, false) == null &&
                      Disks.Refusal(data, Place.Internal, image, keep, guarded, true) == null);
            Check("... whatever the partition that it is on: a small one, or one of several",
                  Disks.Refusal(programSmall, Place.Internal, image, keep, guarded, true) != null &&
                      Disks.Refusal(programSmall, Place.Internal, image, keep, guarded, false) == null &&
                      Disks.Refusal(programSecond, Place.Internal, image, keep, guarded, true) != null &&
                      Disks.Kept(programSecond, keep) == "D:");
            Check("... and no way of using a disk gets past what keeps it from being offered: the Windows disk, a protected " +
                  "one that also holds this program, a write-protected one",
                  Disks.Refusal(windows, Place.Internal, image, keep, guarded, false) != null &&
                      Disks.Refusal(windows, Place.Internal, image, keep, guarded, true) != null &&
                      Disks.Refusal(guardedProgram, Place.Internal, image, keep, guarded, false) != null &&
                      Disks.Refusal(guardedProgram, Place.Internal, image, keep, guarded, true) != null &&
                      Disks.Refusal(lockedInside, Place.Internal, image, keep, guarded, false) != null);
            Check("a USB drive is only ever used whole: the one that holds this program is not offered, to make room or otherwise",
                  Disks.Refusal(usbWithProgram, Place.Usb, image, keep, guarded, false) != null &&
                      Disks.Refusal(usbWithProgram, Place.Usb, image, keep, guarded, true) != null &&
                      Disks.Refusal(stick, Place.Usb, image, keep, guarded, true) == null);
            Disks.AllowVirtual = true;
            Check("only in the tests does a virtual disk count as an internal one", Disks.Classify(virtualDisk, Place.Internal, image, keep, guarded) == null);
            Disks.AllowVirtual = false;

            // Windows says of its disk that it starts from it. Should it not say so, the folder of Windows does:
            // by its letter, and by where it is.
            DiskInfo unflagged = Make(13, "Windows disk that Windows does not flag", 17, 1863, 'C');
            DiskInfo elsewhere = Make(14, "... and whose volume is not known by that letter", 17, 1863, 'M');
            Keep windowsThere = Keeps('C', 'D');
            windowsThere.WindowsDisks.Add(14);
            string onIt = L.T("Windows is on it.");
            Check("the disk that Windows is on is not used in any way, even if Windows does not say that it starts from it: it is " +
                  "known by the letter of the folder of Windows, and by where that folder is",
                  Disks.Refusal(unflagged, Place.Internal, image, keep, guarded, false) == onIt &&
                      Disks.Refusal(unflagged, Place.Internal, image, keep, guarded, true) == onIt &&
                      Disks.Refusal(elsewhere, Place.Internal, image, windowsThere, guarded, false) == onIt &&
                      Disks.Refusal(elsewhere, Place.Internal, image, windowsThere, guarded, true) == onIt &&
                      // (the same disk when the folder of Windows is not on it: a data disk)
                      Disks.Refusal(elsewhere, Place.Internal, image, keep, guarded, true) == null);

            // What must be kept, known by where its volume is and not by a letter of its path: this program or
            // the image in a folder that is a mount point or a junction, on a SUBST letter, on a volume
            // without a letter.
            DiskInfo reached = Make(15, "Disk reached through a folder", 17, 1863, 'N');
            DiskInfo unlettered = Make(16, "Disk whose volume has no letter", 17, 1863, '\0');
            unlettered.Partitions.Add(Part(2, unlettered.Size - (32L << 20), Disks.BasicType, '\0'));
            unlettered.Partitions[0].Offset = 16L << 20;
            DiskInfo stickReached = Make(17, "Stick reached through a folder", 7, 500, 'O');
            Keep byPlace = Keeps('C', 'S'); // (S: a letter that no volume has)
            byPlace.Extents.Add(Stretch(15, reached.Partitions[0].Offset, reached.Partitions[0].Size));
            byPlace.Extents.Add(Stretch(16, unlettered.Partitions[0].Offset, unlettered.Partitions[0].Size));
            byPlace.Extents.Add(Stretch(17, stickReached.Partitions[0].Offset, stickReached.Partitions[0].Size));
            Check("what must be kept is found by where it really is, when the letter of its path does not say so (a folder that " +
                  "leads to another disk, a volume without a letter): that disk is not erased either, and room can be made on it",
                  Disks.Kept(reached, byPlace) == "N:" && Disks.Kept(unlettered, byPlace) == "" && Disks.Kept(data, byPlace) == null &&
                      Disks.Refusal(reached, Place.Internal, image, byPlace, guarded, true) != null &&
                      Disks.Refusal(reached, Place.Internal, image, byPlace, guarded, false) == null &&
                      Disks.Refusal(unlettered, Place.Internal, image, byPlace, guarded, true) != null &&
                      Disks.Refusal(unlettered, Place.Internal, image, byPlace, guarded, false) == null &&
                      Disks.Refusal(data, Place.Internal, image, byPlace, guarded, true) == null);
            Check("... and a USB drive that holds it is not offered",
                  Disks.Classify(stickReached, Place.Usb, image, byPlace, guarded) != null &&
                      Disks.Classify(stickReached, Place.Usb, image, keep, guarded) == null);

            // Taking Hades off a disk: when the disk is erased, and when only the two partitions of Hades go.
            PartitionInfo s, t;
            Keep nothing = Keeps('C');
            bool erased = Disks.OnlyHades(HadesDisk(20, '\0', out s, out t), s, t, nothing);
            erased = Disks.OnlyHades(HadesDisk(21, '\0', out s, out t, Part(1, 16L << 20, Disks.ReservedType, '\0')), s, t, nothing) && erased;
            // (written as a USB drive is: its system partition has a letter, and nothing that is kept is on it)
            erased = Disks.OnlyHades(HadesDisk(22, 'H', out s, out t), s, t, nothing) && erased;
            Check("taking Hades off: a disk with nothing but Hades (and, at most, the reserved partition of Windows, which holds no " +
                  "data) is erased and left empty for Windows", erased);
            bool spared = !Disks.OnlyHades(HadesDisk(23, '\0', out s, out t, Part(1, 100L << 20, Disks.BasicType, 'P')), s, t, nothing);
            spared = !Disks.OnlyHades(HadesDisk(24, '\0', out s, out t, Part(1, 100L << 20, Disks.EfiType, '\0')), s, t, nothing) && spared;
            spared = !Disks.OnlyHades(HadesDisk(25, '\0', out s, out t, Part(1, 16L << 20, Disks.ReservedType, '\0'),
                                                Part(2, 500L << 30, Disks.BasicType, 'Q')), s, t, nothing) && spared;
            Check("... and with any other partition on it, however small and with or without a letter, the disk is not erased: only " +
                  "the two partitions of Hades go", spared);
            DiskInfo held = HadesDisk(26, '\0', out s, out t);
            Keep beyond = Keeps('C');
            beyond.Extents.Add(Stretch(26, t.End + (1L << 30), 1L << 30)); // (a volume that Windows does not list as a partition)
            Check("... nor is a disk erased that holds what must be kept, wherever on it that is",
                  !Disks.OnlyHades(held, s, t, beyond) && Disks.OnlyHades(held, s, t, nothing));
            // A disk written as a USB drive is and then put inside the PC: Windows gives the system partition
            // of Hades a letter, and this program or the image can be on it.
            DiskInfo lettered = HadesDisk(27, 'H', out s, out t);
            Keep onHades = Keeps('C', 'H');
            Keep onHadesByPlace = Keeps('C', 'S');
            onHadesByPlace.Extents.Add(Stretch(27, s.Offset, s.Size));
            Check("the partition of Hades that this program or the image is on is found, by its letter and by its place: that " +
                  "Hades is neither updated nor taken off; with them elsewhere, there is none",
                  Disks.KeptOnHades(lettered, s, t, onHades) == s && Disks.KeptOnHades(lettered, s, t, onHadesByPlace) == s &&
                      Disks.KeptOnHades(lettered, s, t, nothing) == null && Disks.KeptOnHades(lettered, s, t, keep) == null &&
                      !Disks.OnlyHades(lettered, s, t, onHades) && !Disks.OnlyHades(lettered, s, t, onHadesByPlace));

            // The whole of what "Remove" decides (Operations.Uninstall does what this says, and nothing else).
            PartitionInfo heldOn, grows;
            DiskInfo shared = HadesDisk(28, '\0', out s, out t, Part(1, 16L << 20, Disks.ReservedType, '\0'),
                                        Part(2, 500L << 30, Disks.BasicType, 'Q'));
            bool how = Operations.HowToRemove(shared, s, t, nothing, out heldOn, out grows) == Operations.Removal.Partitions &&
                       heldOn == null && grows != null && grows.Letter == 'Q';
            // (with this program on that volume: the same)
            how = Operations.HowToRemove(shared, s, t, Keeps('C', 'Q'), out heldOn, out grows) == Operations.Removal.Partitions &&
                  heldOn == null && grows != null && grows.Letter == 'Q' && how;
            // (a partition without a letter before Hades: nothing gets the room back, and nothing else is touched)
            DiskInfo afterOther = HadesDisk(29, '\0', out s, out t, Part(1, 100L << 20, Disks.EfiType, '\0'));
            how = Operations.HowToRemove(afterOther, s, t, nothing, out heldOn, out grows) == Operations.Removal.Partitions &&
                  grows == null && how;
            DiskInfo onlyIt = HadesDisk(30, '\0', out s, out t);
            how = Operations.HowToRemove(onlyIt, s, t, nothing, out heldOn, out grows) == Operations.Removal.WholeDisk &&
                  heldOn == null && grows == null && how;
            DiskInfo asUsb = HadesDisk(31, 'H', out s, out t);
            how = Operations.HowToRemove(asUsb, s, t, Keeps('C', 'H'), out heldOn, out grows) == Operations.Removal.Refused &&
                  heldOn == s && how;
            how = Operations.HowToRemove(asUsb, s, t, nothing, out heldOn, out grows) == Operations.Removal.WholeDisk && how;
            Check("what removing Hades does: next to a volume, its two partitions go and that volume gets the room back, also with " +
                  "this program on it; after a partition without a letter, they go and nothing else is touched; a disk with " +
                  "nothing else is erased; with this program or the image on a partition of Hades, nothing is done", how);

            // What the question names before Hades is taken off (MainForm.RemovalLines, in AskRemove): the partitions that go, each
            // with its number, its size and its label, and no other; with the disk erased, every partition on it. And Hades is
            // taken off only as the person was told (Operations.SameRemoval).
            PartitionInfo rs, rt;
            DiskInfo twoGo = HadesDisk(32, '\0', out rs, out rt, Part(1, 16L << 20, Disks.ReservedType, '\0'),
                                       Part(2, 500L << 30, Disks.BasicType, 'Q'));
            List<string> named = MainForm.RemovalLines(twoGo, rs, rt, Operations.Removal.Partitions, "STORAGE");
            bool names = named.Count == 2 && named[0] == L.F("Partition {0}: {1}, {2}", 3, Words.Size(1L << 30), "LIBREELEC") &&
                         named[1] == L.F("Partition {0}: {1}, {2}", 4, Words.Size(64L << 30), "STORAGE (ext4)");
            names &= MainForm.RemovalLines(twoGo, rs, rt, Operations.Removal.Partitions, Luks.Name)[1] ==
                     L.F("Partition {0}: {1}, {2}", 4, Words.Size(64L << 30), "STORAGE (LUKS)");
            string asked;
            using (ConfirmForm c = MainForm.AskRemove(twoGo, false, named))
                asked = c.Said;
            names &= asked.Contains(L.T("These partitions are deleted:")) && asked.Contains(named[0]) && asked.Contains(named[1]) &&
                     !asked.Contains(L.T("The whole disk is erased, with these partitions:")) && !asked.Contains("Partition 2:");
            DiskInfo allGo = HadesDisk(33, 'H', out rs, out rt, Part(1, 16L << 20, Disks.ReservedType, '\0'));
            named = MainForm.RemovalLines(allGo, rs, rt, Operations.Removal.WholeDisk, null);
            names &= named.Count == 3 && named[0] == L.F("Partition {0}: {1}, {2}", 1, Words.Size(16L << 20), L.T("reserved by Windows, no files")) &&
                     named[1] == L.F("Partition {0}: {1}, {2}", 2, Words.Size(1L << 30), "LIBREELEC (H:)") &&
                     named[2] == L.F("Partition {0}: {1}, {2}", 3, Words.Size(64L << 30), "ext4");
            using (ConfirmForm c = MainForm.AskRemove(allGo, true, named, true))
                asked = c.Said;
            names &= asked.Contains(L.T("The whole disk is erased, with these partitions:")) && asked.Contains(named[0]) &&
                     asked.Contains(named[2]) && !asked.Contains(L.T("Your space for films stays, with what it holds."));
            // (a space for films is another partition of the drive: it is not among those that go, and the question says that it stays)
            using (ConfirmForm c = MainForm.AskRemove(twoGo, true, new List<string> { "x" }, false, true))
                names &= c.Said.Contains(L.T("Your space for films stays, with what it holds."));
            bool sameOnly = true;
            foreach (Operations.Removal told in new[] { Operations.Removal.Partitions, Operations.Removal.WholeDisk })
                foreach (Operations.Removal now in new[] { Operations.Removal.Partitions, Operations.Removal.WholeDisk })
                {
                    bool stopped = false;
                    try { Operations.SameRemoval(told, now); }
                    catch (InvalidOperationException) { stopped = true; }
                    sameOnly &= stopped == (told != now);
                }
            try { Operations.SameRemoval(null, Operations.Removal.WholeDisk); }
            catch (InvalidOperationException) { sameOnly = false; }
            var ext = new byte[2048];
            ext[1024 + 0x38] = 0x53; ext[1024 + 0x39] = 0xEF;
            Encoding.ASCII.GetBytes("STORAGE").CopyTo(ext, 1024 + 0x78);
            OverwriteChecks(twoGo, allGo);
            bool label = Engine.Ext4Label(ext) == "STORAGE";
            Encoding.ASCII.GetBytes("0123456789abcdef").CopyTo(ext, 1024 + 0x78);
            label &= Engine.Ext4Label(ext) == "0123456789abcdef";
            ext[1024 + 0x78] = 0;
            label &= Engine.Ext4Label(ext) == "";
            ext[1024 + 0x38] = 0;
            label &= Engine.Ext4Label(ext) == null;
            Check("the question before Hades is taken off names the partitions that go, each with its number, size and label (that " +
                  "of its storage read from its ext4), and no other; with the disk erased, every partition on it; and Hades is taken " +
                  "off only as the question said (another way now: nothing is done)", names && sameOnly && label);

            // This PC: nothing is read from its disks but what Windows says of them. Where the folder of
            // Windows is, asked through its path, has to be on the disk that Windows says it starts from.
            Keep here = Disks.Keeping(null);
            List<DiskInfo> real = Disks.List();
            bool known = here.WindowsDisks.Count > 0, agrees = true;
            foreach (DiskInfo d in real)
                if (here.WindowsDisks.Contains(d.Number) && !d.IsBoot) agrees = false;
            Say("      this PC: Windows (" + here.Windows + ":) is on disk " + string.Join(", ", here.WindowsDisks) + "; this program, on disk " +
                string.Join(", ", Native.Extents(Application.ExecutablePath).ConvertAll(delegate(Extent e) { return e.Disk; })));
            Check("this PC: the disk that the folder of Windows is on, asked through its path, is one that Windows says it starts " +
                  "from, and the disk that this program is on is known too",
                  known && agrees && Native.Extents(Application.ExecutablePath).Count > 0);
            // ... and the place that Windows gives for the volume of a path is that of the partition which has
            // the letter of that path: the same disk, the same start and the same length
            int compared = 0;
            bool samePlace = true;
            foreach (string path in new[] { Environment.SystemDirectory, Application.ExecutablePath, realImage })
            {
                if (path == null || path.Length < 2 || path[1] != ':') continue;
                foreach (DiskInfo d in real)
                    foreach (PartitionInfo p in d.Partitions)
                    {
                        if (p.Letter != char.ToUpperInvariant(path[0])) continue;
                        List<Extent> at = Native.Extents(path);
                        bool same = at.Count == 1 && at[0].Disk == d.Number && at[0].Offset == p.Offset && at[0].Length == p.Size;
                        Say("      " + path.Substring(0, 2) + " partition " + d.Number + "/" + p.Number + " at " + p.Offset + ", " + p.Size +
                            " bytes; Windows says of that path: " + (at.Count == 0 ? "nothing" : "disk " + at[0].Disk + " at " +
                            at[0].Offset + ", " + at[0].Length + " bytes" + (at.Count > 1 ? ", and " + (at.Count - 1) + " more" : "")));
                        ++compared;
                        if (!same) samePlace = false;
                    }
            }
            Check("... and the place that Windows gives for a path is that of the partition with its letter: disk, start and length",
                  compared > 0 && samePlace);
            // an empty list: the PC is said to have no other disk only when it has none
            string language = L.Language;
            L.Language = "en";
            var onlyWindows = new List<DiskInfo>(new[] { windows, stick });
            var leftOut = new List<DiskInfo>(new[] { windows, program, guardedDisk, stick });
            Check("no disk offered: a PC with nothing but the Windows disk is told that it has no other, and one whose two other " +
                  "internal disks are left out is told that it has two and where to read why",
                  Disks.NothingToOffer(onlyWindows, Place.Internal).Contains("has no internal disk") &&
                      Disks.NothingToOffer(leftOut, Place.Internal).Contains("has 2 more internal disks") &&
                      Disks.NothingToOffer(leftOut, Place.Internal).Contains("says why") &&
                      Disks.NothingToOffer(new List<DiskInfo>(new[] { windows, guardedDisk }), Place.Internal).Contains("one more internal disk"));
            Check("... and the same for USB: nothing plugged in asks for a drive, a drive that cannot be used is said to be there",
                  Disks.NothingToOffer(new List<DiskInfo>(new[] { windows, program }), Place.Usb).Contains("Plug in") &&
                      Disks.NothingToOffer(new List<DiskInfo>(new[] { windows, tiny }), Place.Usb).Contains("plugged in cannot be used") &&
                      Disks.NothingToOffer(new List<DiskInfo>(new[] { tiny, locked }), Place.Usb).Contains("None of the 2 USB drives"));
            L.Language = language;
        }

        // A real image: what the installer finds in it, and what it would write for an internal disk, left
        // in files so that a virtual machine can start from them.
        static void Real(string directory, string image)
        {
            ImagePlan plan = Engine.Plan(image, true, null, null);
            Say("real image " + Path.GetFileName(image) + ": " + plan.Size + " bytes; system " + plan.System.Start + "+" + plan.System.Size +
                " (" + plan.System.Type + "), storage " + plan.Storage.Start + "+" + plan.Storage.Size + "; " + plan.HideOffsets.Count +
                " entries that hide the internal disks; mark of storage on any partition: " + plan.StorageAnywhere +
                "; hides the other internal disks by itself: " + plan.HidesOtherDisks + "; switch of the diagnostics at: " + plan.SwitchOffset);
            Check("real image: 4 entries that hide the internal disks, in the system partition", plan.HideOffsets.Count == 4);
            // (an older image has neither of the two: not failed, and not passed either)
            if (!plan.HidesOtherDisks)
            {
                Say("NOT RUN: this image does not say that it hides the other internal disks by itself.");
                ++notRun;
            }
            if (plan.SwitchOffset < 0)
            {
                Say("NOT RUN: this image has no switch for the diagnostics.");
                ++notRun;
            }
            bool diagnose = plan.SwitchOffset >= 0;
            // (with identifiers of its own, as Operations.InstallWhole writes it)
            Ids wholeIds = Identity.New(plan, true);
            List<Patch> patches = Engine.Patches(plan, true, true, null, false, null, null, wholeIds);
            // the whole disk with the diagnostics on, the two partitions next to the data without them: a virtual machine
            // starts both
            if (diagnose) patches.Add(Engine.DiagnosticsOn(plan));
            // (the names of these files, and of the one of SimulateUpdate, are the ones that the scripts that start them in a
            // virtual machine know)
            string whole = Path.Combine(directory, "real-disco-entero.img");
            using (var f = new FileStream(whole, FileMode.Create, FileAccess.ReadWrite))
            {
                f.SetLength(plan.Size);
                WriteResult r = Engine.WriteWhole(plan, f, plan.Size, patches, null, null);
                Check("real image, whole internal disk: written to a file and read back the same", r.Verified);
            }
            ImagePlan again = Engine.Plan(whole, true, null, null);
            Check("... its partition table is valid, the system partition is an EFI one and the menus do not hide the internal disks",
                  again.System.Type == Engine.EfiSystem && again.HideOffsets.Count == 0 && !Throws(delegate { Engine.SystemAsEfi(again); }));
            RealIds(plan, again, wholeIds, "real image, whole internal disk");
            // the same image as a USB drive is written, with identifiers of its own: two drives that a virtual machine starts together
            string usb = Path.Combine(directory, "real-usb.img");
            Ids usbIds = Identity.New(plan, true);
            using (var f = new FileStream(usb, FileMode.Create, FileAccess.ReadWrite))
            {
                f.SetLength(plan.Size);
                Check("real image, USB drive: written to a file and read back the same",
                      Engine.WriteWhole(plan, f, plan.Size, Engine.Patches(plan, false, true, null, false, null, null, usbIds), null, null).Verified);
            }
            RealIds(plan, Engine.Plan(usb, true, null, null), usbIds, "real image, USB drive");
            if (plan.HidesOtherDisks || diagnose)
            {
                // what was written, read again: the start of the system partition, where the menus of syslinux and the
                // root directory are, and the menu of GRUB wherever it is
                var head = new byte[4 << 20];
                long others = 0;
                Engine.Switch state;
                long there;
                using (var f = new FileStream(whole, FileMode.Open, FileAccess.Read))
                {
                    f.Seek(plan.System.Start, SeekOrigin.Begin);
                    f.Read(head, 0, head.Length);
                    state = Engine.ReadSwitch(new MemoryStream(head), head.Length, out there);
                    f.Seek(plan.System.Start, SeekOrigin.Begin);
                    // (in pieces that overlap by less than the text: one that a piece cuts is whole in the next,
                    // and none is counted twice, because only those that start in the piece itself count)
                    const int piece = 8 << 20;
                    byte[] text = Encoding.ASCII.GetBytes(Engine.HideOthers + " ");
                    var chunk = new byte[piece + text.Length - 1];
                    for (long done = 0; done < plan.System.Size; done += piece)
                    {
                        f.Seek(plan.System.Start + done, SeekOrigin.Begin);
                        int read = f.Read(chunk, 0, (int)Math.Min(chunk.Length, plan.System.Size - done));
                        for (int i = 0; i < piece && i + text.Length <= read; ++i)
                        {
                            int k = 0;
                            while (k < text.Length && chunk[i + k] == text[k]) ++k;
                            if (k == text.Length) ++others;
                        }
                    }
                }
                Say("      entries that ask to hide the other disks: " + others + "; switch: " + state);
                if (plan.HidesOtherDisks)
                    Check("... its four entries ask the image to hide the other internal disks", others == 4);
                if (diagnose)
                    Check("... and the switch of its diagnostics is on, where the image has it off",
                          state == Engine.Switch.On && plan.System.Start + there == plan.SwitchOffset && again.SwitchOffset == -1);
            }
            string sys = Path.Combine(directory, "real-sistema.bin"), sto = Path.Combine(directory, "real-almacenamiento.bin");
            using (var a = new FileStream(sys, FileMode.Create, FileAccess.ReadWrite))
            using (var b = new FileStream(sto, FileMode.Create, FileAccess.ReadWrite))
            {
                var parts = new Engine.Target[2];
                parts[0] = new Engine.Target();
                parts[0].Stream = a; parts[0].Capacity = plan.System.Size; parts[0].From = plan.System.Start; parts[0].Length = plan.System.Size;
                parts[1] = new Engine.Target();
                parts[1].Stream = b; parts[1].Capacity = plan.Storage.Size; parts[1].From = plan.Storage.Start; parts[1].Length = plan.Storage.Size;
                Engine.Write(plan, parts, Engine.ForInternalDisk(plan), null, null);
                Check("real image, next to the data: the two partitions written to files and read back the same",
                      parts[0].Result.Verified && parts[1].Result.Verified);
            }
            DiagReal(directory, plan, sys);
            BootReal(directory, plan, sys);
        }

        // What was written from a real image (again) has the identifiers that it was given (ids), none of the image's (plan)
        static void RealIds(ImagePlan plan, ImagePlan again, Ids ids, string what)
        {
            Guid disk, imageDisk;
            List<Guid> parts = Identity.TableIds(again.Head, out disk), imageParts = Identity.TableIds(plan.Head, out imageDisk);
            Say("      " + ids.Summary(plan));
            if (!Identity.KnowsSerial(plan) || !Identity.KnowsStorage(plan))
            {
                Say("NOT RUN: this image does not name its partitions as this installer knows (boot partition " + Identity.KnowsSerial(plan) +
                    ", storage " + Identity.KnowsStorage(plan) + "): they keep its identifiers");
                ++notRun;
            }
            Check(what + ": the disk and its partitions have GUIDs of their own, the boot partition its serial number in its boot sector " +
                  "and in its 12 places of the menus, and the storage its UUID in each superblock (their checksums right) and in its 4 entries",
                  parts != null && imageParts != null && disk == ids.Disk && disk != imageDisk && parts.Count == 2 && parts[0] == ids.System &&
                      parts[1] == ids.Storage && parts[0] != imageParts[0] && parts[1] != imageParts[1] && !Throws(delegate { Engine.Table(again, false, null); }) &&
                      (!Identity.KnowsSerial(plan) || (Identity.KnowsSerial(again) && again.Id.SerialText == Identity.SerialText(ids.Serial) &&
                                                       again.Id.Values.Count == plan.Id.Values.Count && again.Id.SerialText != plan.Id.SerialText)) &&
                      (!Identity.KnowsStorage(plan) || (Identity.KnowsStorage(again) && again.StorageUuidInFs == ids.StorageFs &&
                                                        again.StorageUuid == ids.StorageFs && again.Id.Supers.Count == plan.Id.Supers.Count)));
        }

        // An image like the ones that the self-test makes, with what a current image has (it says that it hides the other
        // disks by itself, and has the switch of the diagnostics), in a file with its .sha256: for the screenshots.
        public static int MakeTestImage(string file)
        {
            long[] unused;
            byte[] img = MakeImage(4, true, out unused, 4, true, 1);
            File.WriteAllBytes(file, img);
            File.WriteAllText(file + ".sha256", Sha(img, 0, img.Length) + "  " + Path.GetFileName(file) + "\n");
            return 0;
        }

        // The system partition as an update would write it for a storage of the given UUID, to a file: for
        // a virtual machine to start a disk that was updated. old: the system partition that the update replaces,
        // in a file, from which the folder hades-diag is kept as Operations.Update keeps it (null: none).
        // serial: the serial number of the boot partition that the disk has (XXXX-XXXX); with old, the one of that partition; with
        // neither, the image's (a disk written before the installer gave each its own)
        public static int SimulateUpdate(string directory, string image, string existing, bool inside, bool diagnostics, string old = null,
                                         string serial = null)
        {
            Directory.CreateDirectory(directory);
            ImagePlan plan = Engine.Plan(image, true, null, null);
            uint has = plan.Id.ImageSerial;
            if (old != null)
            {
                var bootSector = new byte[512];
                using (var o = new FileStream(old, FileMode.Open, FileAccess.Read, FileShare.Read)) ReadAll(o, bootSector);
                if (!Identity.SerialOf(bootSector, out has)) return 1;
            }
            else if (serial != null)
            {
                if (serial.Length != Identity.SerialLength || serial[4] != '-') return 2;
                has = Convert.ToUInt32(serial.Substring(0, 4) + serial.Substring(5), 16);
            }
            Ids ids = Identity.Keep(has);
            List<Patch> patches = Engine.Patches(plan, inside, false, existing, diagnostics, null, null, ids);
            DiagKeep kept = null;
            BootChoices boot = null;
            if (old != null)
                using (var o = new FileStream(old, FileMode.Open, FileAccess.Read, FileShare.Read))
                {
                    // (and the choices of its boot menus, as Operations.Update carries them)
                    boot = BootMenus.Read(DiagFolder.Reader(o, o.Length), o.Length);
                    patches = Engine.Patches(plan, inside, false, existing, diagnostics, boot, null, ids);
                    kept = DiagFolder.Prepare(plan, o, o.Length, patches);
                }
            var all = new List<Patch>(patches);
            if (kept != null) all.AddRange(kept.Patches);
            using (var f = new FileStream(Path.Combine(directory, "sistema-actualizado.bin"), FileMode.Create, FileAccess.ReadWrite))
            {
                var part = new Engine.Target();
                part.Stream = f; part.Capacity = plan.System.Size; part.From = plan.System.Start; part.Length = plan.System.Size;
                Engine.Write(plan, new[] { part }, all, null, null);
                if (kept != null && part.Result.Verified) DiagFolder.Confirm(kept, DiagFolder.Reader(f, plan.System.Size), plan.System.Size);
                File.WriteAllText(Path.Combine(directory, "sistema-actualizado.txt"),
                                  "image " + Path.GetFileName(image) + " names " + plan.StorageUuid + "; written for " + existing +
                                  ", boot partition " + Identity.SerialText(has) + " (the image's: " + plan.Id.SerialText + ")" +
                                  (inside ? "; for a disk inside the PC" : "") + (diagnostics ? "; diagnostics on" : "") +
                                  "; verified " + part.Result.Verified + "; " + part.Result.Written +
                                  (kept != null ? "\r\nhades-diag: " + kept.Summary() : "") +
                                  (boot != null ? "\r\nboot menus: " + boot.Summary() + (plan.HasBootChoices ? ", carried" : ", the image writes its own") : "") +
                                  "\r\n");
                return part.Result.Verified && (kept == null || kept.State == DiagKeep.Outcome.NoFolder ||
                                                (kept.State == DiagKeep.Outcome.Kept && kept.Verified)) ? 0 : 1;
            }
        }

        // Outside Application.Run, Windows Forms takes its synchronization context away each time
        // DoEvents returns, and a BackgroundWorker started then reports from another thread, while the
        // test goes on. The tests keep one of their own; the program itself runs inside Application.Run.
        static void ReadAll(Stream s, byte[] buffer)
        {
            int got = 0, n;
            while (got < buffer.Length && (n = s.Read(buffer, got, buffer.Length - got)) > 0) got += n;
            if (got != buffer.Length) throw new EndOfStreamException();
        }

        static void KeepUiContext()
        {
            WindowsFormsSynchronizationContext.AutoInstall = false;
            if (!(System.Threading.SynchronizationContext.Current is WindowsFormsSynchronizationContext))
                System.Threading.SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
        }

        static void Pump(Func<bool> until, int seconds)
        {
            KeepUiContext();
            DateTime end = DateTime.Now.AddSeconds(seconds);
            do { Application.DoEvents(); System.Threading.Thread.Sleep(30); } while (!until() && DateTime.Now < end);
            Application.DoEvents();
        }

        static void Save(Control what, string path)
        {
            Application.DoEvents();
            Ui.Overflows = new List<string>();
            try
            {
                FitLabels(what, what.Name.Length > 0 ? what.Name : what.GetType().Name);
                using (var bmp = new Bitmap(what.Width, what.Height))
                {
                    what.DrawToBitmap(bmp, new Rectangle(0, 0, what.Width, what.Height));
                    bmp.Save(path, ImageFormat.Png);
                }
                overflows[Path.GetFullPath(path)] = Ui.Overflows;
                int tall = (int)Math.Round(what.ClientSize.Height / Ui.Scale);
                if (what is MainForm && tall > MainForm.Lowest)
                {
                    ++captureFailures;
                    File.AppendAllText(Path.Combine(Path.GetDirectoryName(path), "tall-state.txt"), "FAIL: " + Path.GetFileName(path) + ": " + tall +
                                       " high, and a display of 768 shows " + MainForm.Lowest + " at the most\r\n");
                }
            }
            finally { Ui.Overflows = null; }
        }

        // The texts of the window that do not fit where they are drawn, by the file of each capture
        static readonly Dictionary<string, List<string>> overflows = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);

        // The labels that Windows draws itself (the others go through Ui.Draw): one of a fixed size has to hold its text,
        // wrapped as the label wraps it, and one that sizes itself has to stay inside what holds it.
        static void FitLabels(Control c, string where)
        {
            for (int i = 0; i < c.Controls.Count; ++i)
            {
                Control k = c.Controls[i];
                if (!k.Visible) continue;
                string here = where + "/" + (k.Name.Length > 0 ? k.Name : k.GetType().Name + i);
                var label = k as Label;
                var say = k as Say;
                if (say != null && say.Cut)
                {
                    // (one line, cut on purpose where it is the name of a file; the name of a release says its version, and is whole)
                    if (say.Text.StartsWith("LibreELEC Hades ", StringComparison.Ordinal))
                        Ui.Fit(null, say.Text, say.Font, say.ClientSize, Installer.Say.Line, here);
                }
                else if (label != null && label.Text.Length > 0)
                {
                    TextFormatFlags flags = TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl |
                                            (label.UseMnemonic ? 0 : TextFormatFlags.NoPrefix);
                    if (label.AutoSize)
                    {
                        if (k.Right > c.ClientSize.Width)
                            Ui.Overflows.Add(here + " ends at " + k.Right + ", past the " + c.ClientSize.Width + " of what holds it: " +
                                             label.Text.Replace("\r\n", " / "));
                    }
                    else
                        Ui.Fit(null, label.Text, label.Font, new Size(label.ClientSize.Width - label.Padding.Horizontal,
                               label.ClientSize.Height - label.Padding.Vertical), flags, here);
                }
                FitLabels(k, here);
            }
        }

        // What the captures of each language have that does not fit, and English, in the same capture, has not, or that
        // needs more than English there (more lines in the same box, a wider line where English is cut already): a text
        // made too long by its translation. Written to fit.txt; each one is a failure of the captures.
        static readonly Regex overflowSize = new Regex(@"^(.* in (\d+)x(\d+) \([^()]*\)): needs (\d+)x(\d+): ");

        // Overwriting what LibreELEC Hades held as it is taken off a disk (Operations.OverwriteWhere, Overwrite): what of the disk, in
        // what order, and what is read back; the question asks for it only where its switch is on.
        static void OverwriteChecks(DiskInfo shared, DiskInfo alone)
        {
            bool where = true;
            foreach (bool whole in new[] { false, true })
            {
                DiskInfo d = whole ? alone : shared;
                PartitionInfo s = d.Partitions[d.Partitions.Count - 2], t = d.Partitions[d.Partitions.Count - 1]; // (HadesDisk: the last two)
                List<long[]> inside, head, rest;
                Operations.OverwriteWhere(d.Size, s, t, whole ? Operations.Removal.WholeDisk : Operations.Removal.Partitions, out inside, out head, out rest);
                var all = new List<long[]>();
                foreach (long[] x in inside) all.Add(new[] { t.Offset + x[0], x[1] });
                all.AddRange(head);
                all.AddRange(rest);
                all.Sort(delegate(long[] a, long[] b) { return a[0].CompareTo(b[0]); });
                long at = whole ? 1L << 20 : s.Offset;
                foreach (long[] x in all) { where &= x[0] == at && x[1] > 0; at += x[1]; }
                where &= at == (whole ? Math.Max(d.Size - (1L << 20), t.End) : t.End) && s.End == t.Offset && inside[0][0] == Overwrite.Head && head.Count == 1 &&
                         head[0][0] == t.Offset && head[0][1] == Overwrite.Head;
            }
            Check("overwriting: all of the two partitions of Hades and no byte of another one, or all of a disk that is erased but the two ends with its partition tables, once each; " +
                  "the start of the storage, by which Hades is known, is not among what goes while it is still there", where);

            // ... and through the partition that is made over a disk that is erased whole, before or after its two ends, or with none
            bool split = true;
            foreach (long[] p in new[] { new long[] { 16, 80 }, new long[] { 0, 100 }, new long[] { 35, 40 }, new long[] { 200, 10 }, null })
            {
                PartitionInfo data = p == null ? null : new PartitionInfo { Offset = p[0], Size = p[1] };
                List<long[]> outside = new List<long[]>(), within = new List<long[]>();
                Operations.OverwriteSplit(new List<long[]> { new long[] { 1, 32 }, new long[] { 33, 60 } }, data, outside, within);
                var hit = new int[300];
                foreach (long[] x in outside) for (long i = x[0]; i < x[0] + x[1]; ++i) { ++hit[i]; split &= data == null || i < data.Offset || i >= data.End; }
                foreach (long[] x in within) for (long i = x[0]; i < x[0] + x[1]; ++i) { ++hit[i + p[0]]; split &= i >= 0 && i < p[1]; }
                for (int i = 0; i < hit.Length; ++i) split &= hit[i] == (i >= 1 && i < 93 ? 1 : 0);
            }
            Check("... each byte once too where a partition has part of them, and that part through it", split);

            var was = new byte[24 << 20];
            new Random(7).NextBytes(was);
            var disk = new MemoryStream((byte[])was.Clone());
            long mib = 1L << 20;
            var some = new List<long[]> { new[] { 2 * mib, 9 * mib }, new[] { 12 * mib, 10 * mib + 4096 } };
            var over = new Overwrite { Total = 19 * mib + 4096 };
            var seen = new List<long>();
            over.Progress = delegate(Overwrite o) { seen.Add(o.Done); };
            over.Over(disk, some);
            byte[] now = disk.ToArray();
            bool only = true, twice = false;
            var blocks = new HashSet<string>();
            using (var sha = System.Security.Cryptography.SHA256.Create())
                for (int at = 0; at < now.Length; at += 4096)
                {
                    bool same = true;
                    for (int i = at; i < at + 4096 && same; ++i) same = now[i] == was[i];
                    bool asked = at >= 2 * mib && at < 11 * mib || at >= 12 * mib && at < 22 * mib + 4096;
                    only &= same != asked;
                    if (asked) twice |= !blocks.Add(Words.Hex(sha.ComputeHash(now, at, 4096)));
                }
            bool good = over.Holds(disk, some) && !over.Stopped && over.Done == over.Total && seen.Count == 6 && !over.CanStop &&
                        over.Result == L.F("Everything it held was overwritten ({0}).", Words.Size(over.Total));
            disk.Position = 22 * mib + 4095;
            disk.WriteByte((byte)~now[22 * mib + 4095]);
            Check("... with bytes that are not the same twice, where it is told and nowhere else; and one byte that is not what was written " +
                  "is found when it is read back", only && !twice && good && !over.Holds(disk, some));

            disk = new MemoryStream((byte[])was.Clone());
            var stopped = new Overwrite { Total = over.Total };
            stopped.Progress = delegate(Overwrite o) { if (o.Done >= 8 * mib) o.Stop(); };
            bool could = stopped.CanStop;
            stopped.Over(disk, some);
            bool half = could && !stopped.CanStop && stopped.Stopped && stopped.Done == 8 * mib && stopped.Holds(disk, some);
            stopped.Over(disk, new List<long[]> { new[] { 0, mib } }, true);
            now = disk.ToArray();
            half &= stopped.Done == 9 * mib && now[5] != was[5] | now[6] != was[6] | now[7] != was[7] && now[11 * mib - 1] == was[11 * mib - 1] &&
                    stopped.Result == L.F("You stopped the overwriting at {0} of {1}: what was left could still be recovered.",
                                          Words.Size(9 * mib), Words.Size(over.Total));
            stopped.Failed = true;
            Check("... the person stops it at the next piece, the start of the storage goes all the same, and it is said how far it got; a " +
                  "drive that did not take it is said too", half && stopped.Result.Contains(Words.Size(9 * mib)) == false &&
                  Overwrite.Line(0, 100 * mib, 0) == L.F("Overwriting...  {0} of {1}", Words.Size(0), Words.Size(100 * mib)) &&
                  Overwrite.Line(0, 600 * mib, mib) == Countdown.Line(L.F("Overwriting...  {0} of {1}", Words.Size(0), Words.Size(600 * mib)), 600 * mib, mib) &&
                  Overwrite.Line(0, 600 * mib, mib).EndsWith(L.F("About {0} min left", 10)) &&
                  Overwrite.Line(0, 6000 * mib, mib).EndsWith(L.F("About {0} h {1} min left", 1, 40)));

            bool asks;
            using (ConfirmForm c = MainForm.AskRemove(alone, true, new List<string> { "x" }, true))
            {
                asks = c.Said.Contains(L.T("Overwrite everything it held too")) && !c.Ticked;
                c.Tick();
                asks &= c.Ticked;
            }
            using (var c = new ConfirmForm("a", true, "b", null, "c")) asks &= !c.Ticked && !c.Said.Contains(L.T("Overwrite everything it held too"));
            Check("... it is asked for with a switch that starts off", asks);
        }

        static int Fits(string directory)
        {
            var lines = new List<string>();
            int bad = 0;
            foreach (KeyValuePair<string, List<string>> c in overflows)
            {
                string folder = Path.GetFileName(Path.GetDirectoryName(c.Key)), file = Path.GetFileName(c.Key);
                int dash = folder.IndexOf('-');
                string language = dash < 0 ? folder : folder.Substring(0, dash), set = dash < 0 ? "" : folder.Substring(dash);
                if (Array.IndexOf(L.Codes, language) < 0) continue;
                List<string> english;
                overflows.TryGetValue(Path.Combine(Path.Combine(Path.GetDirectoryName(Path.GetDirectoryName(c.Key)), "en" + set), file), out english);
                // where English does not fit, with the most that it needs there
                var known = new Dictionary<string, Size>();
                if (english != null)
                    foreach (string o in english)
                    {
                        Match m = overflowSize.Match(o);
                        string key = m.Success ? m.Groups[1].Value : o;
                        Size need = m.Success ? new Size(int.Parse(m.Groups[4].Value), int.Parse(m.Groups[5].Value)) : Size.Empty, had;
                        known[key] = known.TryGetValue(key, out had) ? new Size(Math.Max(had.Width, need.Width), Math.Max(had.Height, need.Height)) : need;
                    }
                foreach (string o in c.Value)
                {
                    Match m = overflowSize.Match(o);
                    Size english1;
                    bool fails = false;
                    if (language != "en")
                    {
                        if (!known.TryGetValue(m.Success ? m.Groups[1].Value : o, out english1)) fails = true;
                        else if (m.Success)
                        {
                            int roomW = int.Parse(m.Groups[2].Value), roomH = int.Parse(m.Groups[3].Value);
                            int needW = int.Parse(m.Groups[4].Value), needH = int.Parse(m.Groups[5].Value);
                            fails = (needW > roomW && needW > english1.Width) || (needH > roomH && needH > english1.Height);
                        }
                    }
                    if (fails) ++bad;
                    lines.Add((fails ? "FAIL: " : language == "en" ? "en:   " : "same: ") + folder + "/" + file + ": " + o);
                }
            }
            lines.Sort(StringComparer.Ordinal);
            lines.Add(bad == 0 ? "every text fits as it does in English" : "FAILED: " + bad + " texts that do not fit");
            File.WriteAllLines(Path.Combine(directory, "fit.txt"), lines.ToArray(), new UTF8Encoding(false));
            return bad;
        }

        // The window with made-up disks, drawn to files: once in each language, in the folders "en" and "es".
        public static int Capture(string directory, string image)
        {
            captureFailures = 0;
            Directory.CreateDirectory(directory);
            captureSecureImage = MakeSbImage(directory, "sb-capture.img", false, false, false, false);
            File.WriteAllText(captureSecureImage.Path + ".sha256", Sha(captureSecureImage.Image, 0, captureSecureImage.Image.Length) + "  sb-capture.img" + (char)10);
            // the window in each language, at the scales that matter, light and dark. The first (100 %, light) is
            // in the folders "en" and "es"; the others in "en-150", "en-200", "en-dark" and so on. The scale is the one
            // that is drawn: what the display has is not asked.
            Ui.FixedScale = true;
            var sets = new[] { new { Name = "", Scale = 1f, Dark = false }, new { Name = "-contrast", Scale = 1f, Dark = false }, new { Name = "-125", Scale = 1.25f, Dark = false },
                               new { Name = "-150", Scale = 1.5f, Dark = false }, new { Name = "-200", Scale = 2f, Dark = false },
                               new { Name = "-75", Scale = 0.75f, Dark = false }, new { Name = "-dark", Scale = 1f, Dark = true } };
            // (HADES_CAPTURE_ONLY=de,fr-125,...: only those folders, and those of English that fit.txt compares them with; to look
            // again at some languages while their layout is worked on. The captures that count are the whole ones.)
            string only = Environment.GetEnvironmentVariable("HADES_CAPTURE_ONLY");
            var wanted = string.IsNullOrEmpty(only) ? null : new List<string>(only.Split(','));
            foreach (var set in sets)
            {
                Ui.Scale = set.Scale;
                Ui.Dark = set.Dark;
                Ui.FixedContrast = set.Name == "-contrast"; // (the colours of Windows: once is enough, in English)
                foreach (string language in L.Codes)
                {
                    string folder = language + set.Name;
                    if (Ui.FixedContrast && language != "en") continue;
                    if (set.Scale < 1 && language != "en" && language != "de" && language != "ru") continue; // (a low display: the longest texts)
                    if (wanted != null && !wanted.Contains(folder) &&
                        (language != "en" || !wanted.Exists(w => w.Length > 0 && w.EndsWith(set.Name, StringComparison.Ordinal) &&
                                                                 Array.IndexOf(L.Codes, w.Substring(0, w.Length - set.Name.Length)) >= 0)))
                        continue;
                    L.Language = language;
                    CaptureIn(Path.Combine(directory, folder), image);
                    // (at 75 % only the height counts: letters so small are rounded to whole points, one to three more than their place, and what
                    // does not fit for its length does not at 100 % either)
                    if (set.Scale < 1)
                        foreach (string drawn in new List<string>(overflows.Keys))
                            if (drawn.StartsWith(Path.Combine(directory, folder) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) overflows.Remove(drawn);
                }
            }
            Ui.FixedContrast = false;
            ImageFile.Release(); // a window may still hold the last image it was given
            foreach (string f in new[] { captureSecureImage.Path, captureSecureImage.Path + ".sha256" }) File.Delete(f);
            captureFailures += Fits(directory);
            // (what a page did wrong while it was drawn is in the files of its folder: named here too, where it is looked for)
            var wrong = new List<string>();
            foreach (string f in Directory.GetFiles(directory, "*.txt", SearchOption.AllDirectories))
                foreach (string line in File.ReadAllLines(f))
                    if (Path.GetDirectoryName(f) != directory.TrimEnd('\\', '/') && line.StartsWith("FAIL", StringComparison.Ordinal))
                        wrong.Add(f.Substring(directory.Length).TrimStart('\\', '/') + ": " + line);
            wrong.Add(captureFailures == 0 ? "ALL PASSED" : "FAILED: " + captureFailures + ", texts and pages");
            File.AppendAllLines(Path.Combine(directory, "fit.txt"), wrong.ToArray(), new UTF8Encoding(false));
            return captureFailures;
        }

        static int captureFailures;
        static SbSynth captureSecureImage;

        static void CaptureIn(string directory, string image)
        {
            Directory.CreateDirectory(directory);
            // (HADES_CAPTURE_PART=tools: only the pages of the tools, while they are worked on)
            if (Environment.GetEnvironmentVariable("HADES_CAPTURE_PART") == "tools") { CaptureTools(directory, image); return; }
            if (Environment.GetEnvironmentVariable("HADES_CAPTURE_PART") == "setup") { CaptureSetup(directory); return; }
            if (Environment.GetEnvironmentVariable("HADES_CAPTURE_PART") == "move") { CaptureMove(directory); return; }
            if (Environment.GetEnvironmentVariable("HADES_CAPTURE_PART") == "key") { CaptureKey(directory); CaptureBack(directory); return; }
            var data = new MainForm.TestData();
            data.Spare = 700L << 30;
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X');
            stick.Volumes[0].Label = "USB";
            stick.Volumes[0].FileSystem = "FAT32";
            DiskInfo external = Make(4, "Samsung T7", 7, 931, 'Y');
            external.Volumes[0].Label = L.Language == "es" ? "Copias" : "Backups"; // (a label that a person gave the volume)
            DiskInfo second = Make(1, "WD Blue SN580 1TB", 17, 931, 'Z');
            // an internal disk that this program is on (made up, as the disks are: where the program really is
            // does not count here)
            const char ownLetter = 'K';
            DiskInfo own = Make(2, "Kingston KC3000 2TB", 17, 1863, ownLetter);
            own.Volumes[0].Label = L.Language == "es" ? "Juegos" : "Games";
            data.Keep.Windows = 'C';
            data.Keep.Letters.Add('C');
            data.Keep.Letters.Add(ownLetter);
            data.Disks.Add(stick);
            data.Disks.Add(external);
            data.Disks.Add(second);
            data.Disks.Add(own);
            DiskInfo windows = Make(0, "Samsung SSD 980 1TB", 17, 931, 'C');
            windows.IsBoot = windows.IsSystem = true;
            data.Disks.Add(windows);
            MainForm.Test = data;
            using (var form = new MainForm(image))
            {
                form.Show();
                Pump(delegate { return !form.Scanning; }, 180);
                form.SelectFirst();
                Save(form, Path.Combine(directory, "1-usb.png"));
                form.ShowInternal();
                Pump(delegate { return !form.Scanning; }, 180);
                form.SelectFirst();
                Pump(delegate { return true; }, 1);
                Save(form, Path.Combine(directory, "2-internal-beside.png"));
                form.ChooseWhole();
                Save(form, Path.Combine(directory, "3-internal-whole.png"));
                using (ConfirmForm confirm = MainForm.AskErase(stick))
                {
                    confirm.Show();
                    Save(confirm, Path.Combine(directory, "4-confirm.png"));
                }
                // the questions before Hades is taken off a disk, which name the partitions that go: next to the files of a disk,
                // and from a USB drive that is erased whole
                {
                    PartitionInfo rs, rt;
                    DiskInfo beside = HadesDisk(6, '\0', out rs, out rt, Part(1, 16L << 20, Disks.ReservedType, '\0'),
                                                Part(2, 900L << 30, Disks.BasicType, 'D'));
                    using (ConfirmForm confirm = MainForm.AskRemove(beside, false,
                                                                    MainForm.RemovalLines(beside, rs, rt, Operations.Removal.Partitions, "STORAGE")))
                    {
                        confirm.Show();
                        Save(confirm, Path.Combine(directory, "19-confirm-remove.png"));
                    }
                    DiskInfo drive = HadesDisk(7, 'H', out rs, out rt);
                    drive.BusType = 7;
                    using (ConfirmForm confirm = MainForm.AskRemove(drive, true,
                                                                    MainForm.RemovalLines(drive, rs, rt, Operations.Removal.WholeDisk, "STORAGE"), true))
                    {
                        confirm.Show();
                        Save(confirm, Path.Combine(directory, "19b-confirm-remove-usb.png"));
                        confirm.Tick();
                        Save(confirm, Path.Combine(directory, "19c-confirm-remove-overwrite.png"));
                    }
                }
                // the disk that this program is on: room can be made on it, and it cannot be used whole
                bool offered = form.SelectDisk(own);
                form.ChooseBeside();
                Pump(delegate { return true; }, 1);
                bool roomReady = form.GoReady;
                string roomStatus = form.StatusText;
                Save(form, Path.Combine(directory, "9-own-disk-beside.png"));
                form.ChooseWhole();
                Pump(delegate { return true; }, 1);
                bool wholeReady = form.GoReady;
                string wholeStatus = form.StatusText;
                Save(form, Path.Combine(directory, "10-own-disk-whole.png"));
                form.SelectDisk(second);
                Pump(delegate { return true; }, 1);
                bool otherWholeReady = form.GoReady;
                form.SelectDisk(stick);
                form.ShowWorking(700);
                Save(form, Path.Combine(directory, "15-working.png"));
                form.EndWorking();
                // ... and while something is done to a disk that shows its options (removing Hades): all of them off
                form.SelectDisk(second);
                form.ChooseBeside();
                form.ShowWorking(340, true, new Overwrite { Done = 374L << 30, Total = 1100L << 30 });
                Save(form, Path.Combine(directory, "20c-overwriting.png"));
                form.EndWorking();
                form.ShowWorking(300, true);
                Save(form, Path.Combine(directory, "16-removing.png"));
                form.EndWorking();
                form.SelectDisk(second);
                Pump(delegate { return true; }, 1);
                form.ShowOptions();
                Save(form, Path.Combine(directory, "2b-more-options.png"));
                form.ShowInstall();
                // (the same with no image yet: the button downloads one, and not for a disk that cannot take it)
                // (the status names the letter as the language brackets it: "(K:)", or "（K:）" in Chinese and Japanese; one that goes from
                // right to left has the marks of its order around the name)
                wholeStatus = wholeStatus.Replace("\u200e", "").Replace("\u200f", "");
                bool named = wholeStatus.Contains("(" + ownLetter + ":)") || wholeStatus.Contains("（" + ownLetter + ":）");
                bool ok = offered && !wholeReady && named && roomReady && otherWholeReady;
                if (!ok) ++captureFailures;
                File.WriteAllText(Path.Combine(directory, "9-state.txt"),
                                  (ok ? "ok:   " : "FAIL: ") + (image == null ? "(no image: only what does not need one) " : "") +
                                  "the disk that this program is on (" + ownLetter + ":) is offered: " + offered +
                                  "; to make room, the button is on: " + roomReady + " (" + roomStatus + "); whole, the button is on: " +
                                  wholeReady + " (" + wholeStatus + "); another disk whole, the button is on: " + otherWholeReady + "\r\n");
                form.ShowDone(second, Place.Internal, false, null, null, Pace.Made(3214, 1870, 9400));
                Save(form, Path.Combine(directory, "5-done.png"));
                // With the panel of "done" on show, a device that comes or goes and a display of another scale: what is behind
                // the panel stays hidden (the keyboard cannot reach it there), the list of disks is not made again, and the
                // panel is laid out again at the new scale (18-done-rescaled.png). Once the panel goes, what waited is done.
                {
                    float scale = Ui.Scale, other = scale >= 2f ? 1.25f : scale * 1.5f;
                    int loaded = form.DisksLoaded;
                    form.DevicesChangedForTest();
                    Pump(delegate { return true; }, 1);
                    bool afterDevice = form.OnlyDoneShows && form.DisksLoaded == loaded && form.DoneWaits;
                    form.ScaleChangedForTest(other);
                    Pump(delegate { return true; }, 1);
                    bool afterScale = form.OnlyDoneShows && form.DisksLoaded == loaded;
                    // (below, to a pixel: the height of the page and the place of the button are rounded each by itself)
                    bool laidOut = form.DoneBounds.Width == Ui.S(944) && form.CloseBounds.Size == new Size(Ui.S(340), Ui.S(48)) &&
                                   (Mirror.On ? form.DoneBounds.Width - form.CloseBounds.Right : form.CloseBounds.Left) == Ui.S(20) && Math.Abs(form.DoneBounds.Height - form.CloseBounds.Bottom - Ui.S(20)) <= 1;
                    Save(form, Path.Combine(directory, "18-done-rescaled.png"));
                    form.ScaleChangedForTest(scale);
                    Pump(delegate { return true; }, 1);
                    laidOut &= form.DoneBounds.Width == Ui.S(944) && form.OnlyDoneShows;
                    form.HideDone();
                    Pump(delegate { return true; }, 1);
                    bool afterGone = !form.DoneWaits && form.DisksLoaded == loaded + 1 && form.ListShows && !form.OnlyDoneShows;
                    bool doneOk = afterDevice && afterScale && laidOut && afterGone;
                    if (!doneOk) ++captureFailures;
                    File.WriteAllText(Path.Combine(directory, "18-done-state.txt"),
                                      (doneOk ? "ok:   " : "FAIL: ") + "the panel of \"done\": after a device came or went, only the panel shows " +
                                      "and the list waits: " + afterDevice + "; after a display of another scale (" + other + "), the same: " +
                                      afterScale + "; the panel laid out at that scale and back: " + laidOut + "; once the panel goes, " +
                                      "the list is made again and shows: " + afterGone + "\r\n");
                }
            }
            // a unit that already has Hades: updating it comes first
            DiskInfo has = Make(5, "Portable SSD", 7, 117, '\0');
            var hadesSystem = new PartitionInfo();
            hadesSystem.Number = 1; hadesSystem.Offset = 4L << 20; hadesSystem.Size = 1L << 30; hadesSystem.GptType = Disks.BasicType;
            var hadesStorage = new PartitionInfo();
            hadesStorage.Number = 2; hadesStorage.Offset = hadesSystem.End; hadesStorage.Size = has.Size - hadesStorage.Offset - (1L << 20);
            hadesStorage.GptType = Disks.LinuxType;
            has.Partitions.Add(hadesSystem);
            has.Partitions.Add(hadesStorage);
            has.HasHades = true;
            has.Hades = hadesSystem;
            data.Disks.Insert(0, has);
            data.Diagnostics.Add(has); // ... and its Hades has the diagnostics turned on
            // The box of the diagnostics, with an image chosen after the disk was: it is off without an image,
            // and then says what the disk has, when the image can turn them on.
            bool offWithout, followsImage = true;
            using (var form = new MainForm(null))
            {
                form.Show();
                Pump(delegate { return true; }, 1);
                form.SelectFirst();
                Pump(delegate { return true; }, 1);
                offWithout = !form.DiagnosticsTicked && !form.DiagnosticsCanBeSet;
                if (image != null)
                {
                    form.ChooseImageForTest(image);
                    Pump(delegate { return !form.Scanning; }, 180);
                    followsImage = form.DiagnosticsTicked == form.SwitchKnown && form.DiagnosticsCanBeSet == form.SwitchKnown;
                }
            }
            // An image that has its diagnostics on already: the box is on, a click does not change it, and it
            // says that the image always saves them.
            bool always;
            {
                long[] unused;
                string on = Path.Combine(directory, "always-on.img");
                byte[] made = MakeImage(4, true, out unused, 4, true, 2);
                File.WriteAllBytes(on, made);
                File.WriteAllText(on + ".sha256", Sha(made, 0, made.Length) + "  " + Path.GetFileName(on) + "\n");
                using (var form = new MainForm(on))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 180);
                    form.SelectDisk(stick);
                    Pump(delegate { return true; }, 1);
                    bool before = form.DiagnosticsTicked;
                    form.ClickDiagnostics();
                    always = form.SwitchAlways && !form.SwitchKnown && before && form.DiagnosticsTicked && !form.DiagnosticsCanBeSet &&
                             form.DiagnosticsText == L.T("This image always saves them.");
                    Save(form, Path.Combine(directory, "12-image-always-on.png"));
                }
                ImageFile.Release(); // the window held the image it was given (ImageFile)
                File.Delete(on);
                File.Delete(on + ".sha256");
            }
            // an image with its signed list: verified (with the key of the tests trusted), and the same list with the keys of
            // the publisher (it does not match); and the question before an image that is not signed
            CaptureSignatures(directory, stick);
            CaptureDownload(directory);
            using (var form = new MainForm(image))
            {
                form.Show();
                Pump(delegate { return !form.Scanning; }, 180);
                form.SelectFirst();
                Pump(delegate { return form.UpdateReady; }, 180);
                // ... it starts as the disk has them; once the user has set it, it stays as set whatever disk is
                // chosen; and for a disk without Hades it starts off
                bool known = form.SwitchKnown;
                bool startsAsDisk = form.DiagnosticsTicked == known && form.DiagnosticsCanBeSet == known;
                bool staysAsSet = true, offForNew = true;
                if (known)
                {
                    form.SelectDisk(stick);
                    Pump(delegate { return true; }, 1);
                    offForNew = !form.DiagnosticsTicked;
                    form.SelectDisk(has);
                    Pump(delegate { return true; }, 1);
                    startsAsDisk &= form.DiagnosticsTicked;
                    form.ClickDiagnostics(); // the user turns them off
                    staysAsSet &= !form.DiagnosticsTicked;
                    form.SelectDisk(stick);
                    Pump(delegate { return true; }, 1);
                    staysAsSet &= !form.DiagnosticsTicked;
                    form.SelectDisk(has);
                    Pump(delegate { return true; }, 1);
                    staysAsSet &= !form.DiagnosticsTicked;
                    form.ClickDiagnostics(); // ... and on again
                    form.SelectDisk(stick);
                    Pump(delegate { return true; }, 1);
                    staysAsSet &= form.DiagnosticsTicked;
                    form.SelectDisk(has);
                    Pump(delegate { return form.UpdateReady; }, 30);
                }
                bool boxOk = offWithout && followsImage && startsAsDisk && staysAsSet && offForNew && always;
                if (!boxOk) ++captureFailures;
                File.WriteAllText(Path.Combine(directory, "11-diagnostics.txt"),
                                  (boxOk ? "ok:   " : "FAIL: ") + "the box of the diagnostics. The image has the switch: " + known +
                                  "; without an image it is off: " + offWithout + "; with the image chosen after the disk it says what " +
                                  "the disk has: " + followsImage + "; it starts as the disk has them: " + startsAsDisk +
                                  "; off for a disk without Hades: " + offForNew + "; it stays as the user set it: " + staysAsSet +
                                  "; with an image that has them on already it is on, cannot be changed and says so: " + always + "\r\n");
                File.WriteAllText(Path.Combine(directory, "6-state.txt"), "update ready: " + form.UpdateReady + "; scanning: " +
                                  form.Scanning + "; status: " + form.StatusText + "\r\n");
                Save(form, Path.Combine(directory, "6-usb-with-hades.png"));
                // "Restart into Hades" in the bar at the left; not while a drive is updated
                bool restartBar = form.RestartOffered;
                form.ShowWorking(300);
                Save(form, Path.Combine(directory, "17-updating.png"));
                bool restartOffWorking = !form.RestartOffered;
                form.EndWorking();
                using (ConfirmForm confirm = MainForm.AskUpdate(has, Path.GetFileName(image ?? "LibreELEC-Generic.x86_64-2.0.img.gz")))
                {
                    confirm.Show();
                    Save(confirm, Path.Combine(directory, "7-confirm-update.png"));
                }
                // another connected drive is a copy of this one
                var twin = new Twin { Name = "Samsung T7 (931 GB)", OtherName = "SanDisk Extreme (931 GB)", Serial = true, StorageFs = true, Partitions = true };
                using (ConfirmForm confirm = MainForm.AskUpdate(has, Path.GetFileName(image ?? "LibreELEC-Generic.x86_64-2.0.img.gz"), false, "", twin))
                {
                    confirm.Show();
                    Save(confirm, Path.Combine(directory, "7b-confirm-update-copies.png"));
                }
                // its system partition is open in a program that does not let go of it: the question that is
                // asked then, where WSL is running and where it is not
                using (ConfirmForm take = MainForm.AskTake(has, 'H', true))
                {
                    take.Show();
                    Save(take, Path.Combine(directory, "13-confirm-take-wsl.png"));
                }
                using (ConfirmForm take = MainForm.AskTake(has, 'H', false))
                {
                    take.Show();
                    Save(take, Path.Combine(directory, "14-confirm-take.png"));
                }
                // (with the folder hades-diag of that drive kept, as an update says it)
                var kept = new DiagKeep();
                kept.State = DiagKeep.Outcome.Kept;
                kept.Verified = true;
                kept.Files = 137;
                form.ShowDone(has, Place.Usb, true, kept, null, Pace.Made(118, 24.6, 860));
                Save(form, Path.Combine(directory, "8-updated.png"));
                bool restartDone = form.DoneRestartOffered;
                // (and with the choices of its boot menus carried: 3 s and HDR over HDMI on the Intel graphics)
                kept.Boot = new BootKept();
                kept.Boot.Old = BootMenus.FromText(Syslinux("TIMEOUT 030\n", BootMenus.Words(3), "1"), Grub("set timeout=\"03\"\n", "1"));
                kept.Boot.ImageKnows = true;
                kept.Boot.ImageWait = 5;
                kept.Boot.Patches = 9;
                form.ShowDone(has, Place.Usb, true, kept);
                Save(form, Path.Combine(directory, "8b-updated-boot-menu.png"));
                // (and from menus of before 1.0, which waited 10 s by themselves: the image's 5 s, and where to change it)
                kept.Boot = new BootKept();
                kept.Boot.Old = BootMenus.FromText(Unmarked(Syslinux("TIMEOUT 100\n", BootMenus.Words(10))), Unmarked(Grub("set timeout=\"10\"\n")));
                kept.Boot.ImageKnows = true;
                kept.Boot.ImageWait = 5;
                kept.Boot.Patches = 0;
                form.ShowDone(has, Place.Usb, true, kept);
                Save(form, Path.Combine(directory, "8c-updated-boot-menu-before-1.0.png"));
                // ... and with that page gone, a disk inside the PC that has Hades (next to files: made up for this, and taken back)
                form.HideDone();
                Pump(delegate { return true; }, 1);
                restartBar &= form.RestartOffered;
                second.HasHades = true;
                try
                {
                    form.ShowInternal();
                    Pump(delegate { return !form.Scanning; }, 180);
                    form.SelectDisk(second);
                    form.ChooseBeside();
                    Pump(delegate { return true; }, 1);
                    Save(form, Path.Combine(directory, "6b-internal-with-hades.png"));
                }
                finally { second.HasHades = false; }
                bool restartOk = restartBar && restartOffWorking && restartDone;
                if (!restartOk) ++captureFailures;
                File.WriteAllText(Path.Combine(directory, "32-restart-state.txt"),
                                  (restartOk ? "ok:   " : "FAIL: ") + "\"Restart into Hades\". In the bar at the left: " + restartBar +
                                  "; not while a drive is updated: " + restartOffWorking + "; in the page of an update: " + restartDone + "\r\n");
            }
            CaptureSecure(directory, stick, has);
            CaptureTools(directory, image);
            CaptureSetup(directory);
            CaptureMove(directory);
            CaptureKey(directory);
            CaptureBack(directory);
        }
    }
}
