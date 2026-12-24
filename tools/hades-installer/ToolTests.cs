// LibreELEC Hades installer for Windows: the tests of its tools (part of --selftest), and their screenshots. The displays are made up here,
// byte by byte. What it writes is for whoever works on the program: in English.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        // ---- made-up displays

        static byte[] Sum(byte[] block)
        {
            int sum = 0;
            for (int i = 0; i < 127; ++i) sum += block[i];
            block[127] = (byte)(256 - sum % 256);
            return block;
        }

        // A detailed timing of that size and rate, with a little blanking
        static byte[] Timing(int width, int height, int rate)
        {
            int across = width + 160, down = height + 40, clock = (int)Math.Round((double)across * down * rate / 10000);
            return new byte[] { (byte)clock, (byte)(clock >> 8), (byte)width, 160, (byte)(width >> 8 << 4), (byte)height, 40, (byte)(height >> 8 << 4),
                                0, 0, 0, 0, 0, 0, 0, 0, 0, 0x1E };
        }

        // The base block of a display with that name and that largest picture
        static byte[] BaseBlock(string name, byte[] timing, int extensions)
        {
            var b = new byte[128];
            for (int i = 1; i < 7; ++i) b[i] = 0xFF;
            b[8] = 0x20; b[9] = 0x85; b[18] = 1; b[19] = 4;
            timing.CopyTo(b, 54);
            b[72 + 3] = 0xFC;
            for (int i = 0; i < 13; ++i) b[72 + 5 + i] = (byte)(i < name.Length ? name[i] : i == name.Length ? 10 : 32);
            b[90 + 3] = b[108 + 3] = 0x10;
            b[126] = (byte)extensions;
            return Sum(b);
        }

        static byte[] Data(int tag, params byte[] bytes) { return Join(new[] { (byte)(tag << 5 | bytes.Length) }, bytes); }

        // An extension of CTA-861 with those data blocks
        static byte[] Cta(params byte[][] blocks)
        {
            byte[] data = Join(blocks);
            var b = new byte[128];
            b[0] = 2; b[1] = 3; b[2] = (byte)(4 + data.Length); b[3] = 0x40;
            data.CopyTo(b, 4);
            return Sum(b);
        }

        static readonly byte[] Range = Data(7, 0, 0x40), Range0 = Data(7, 0, 0x00), Hdr = Data(7, 6, 0x0D, 1), HdrOnly = Data(7, 6, 0x05, 1),
            Plus = Data(7, 1, 0x8B, 0x84, 0x90, 1), Modes = Data(2, 16, 31, 93, 95, 96, 97, 118),
            Hdmi14 = Data(3, 0x03, 0x0C, 0x00, 0x10, 0x00, 0x00, 0x3C, 0x20, 0x80, 0x20, 3), Hdmi2D = Data(3, 0x03, 0x0C, 0x00, 0x10, 0x00),
            // (their first signal: version 0; version 1, 11 and 14 long; version 2 with the Standard signal, and without it)
            Dolby0 = Data(7, Join(new byte[] { 1, 0x46, 0xD0, 0x00, 0x00 }, new byte[20])), Dolby1 = Data(7, 1, 0x46, 0xD0, 0, 0x20, 0, 0, 1, 0, 0, 0),
            Dolby2 = Data(7, 1, 0x46, 0xD0, 0, 0x4B, 0, 0x02, 0, 0, 0, 0), Dolby2Low = Data(7, 1, 0x46, 0xD0, 0, 0x4B, 0, 0x01, 0, 0, 0, 0),
            Sounds = Data(1, 0x0F, 0x7F, 7, 0x15, 7, 0x50, 0x57, 7, 1, 0x67, 0x7F, 1), SoundsDts = Data(1, 0x0F, 0x7F, 7, 0x3D, 7, 0xC0, 0x5F, 0x7E, 1),
            Stereo = Data(1, 0x09, 7, 7), SoundsArc = Data(1, 0x09, 7, 7, 0x15, 7, 0x50, 0x57, 7, 1);

        static byte[] Tv(string name, params byte[][] blocks) { return Join(BaseBlock(name, Timing(3840, 2160, 30), 1), Cta(blocks)); }

        static SeenDisplay Seen(string card, int vendor, int device, int output, byte[] edid, string name = "")
        {
            return new SeenDisplay { Graphics = card, Vendor = vendor, Device = device, Output = output, Edid = edid, Name = name };
        }

        static PcReading ThisPc(params SeenDisplay[] displays)
        {
            var pc = new PcReading { Uefi = true, SecureBoot = 0 };
            pc.Displays.AddRange(displays);
            pc.Graphics = displays.Length > 0 ? displays[0].Graphics : "NVIDIA GeForce RTX 3060";
            pc.Vendor = displays.Length > 0 ? displays[0].Vendor : 0x10DE;
            pc.Device = displays.Length > 0 ? displays[0].Device : 0x2503;
            return pc;
        }

        // ---- the tests

        // What is said of a display, in one line, to compare
        static string Known(byte[] bytes)
        {
            var e = new Edid(bytes);
            var said = new List<string> { !e.Read ? "none" : e.Whole ? "whole" : "part" };
            if (e.Dolby != DolbySignal.None) said.Add("dolby " + e.Dolby + " " + e.DolbyVersion);
            if (e.Hdr10) said.Add("hdr10");
            if (e.Hlg) said.Add("hlg");
            if (e.Hdr10Plus >= 0) said.Add("hdr10+ " + e.Hdr10Plus);
            if (e.ThreeD) said.Add("3d");
            if (e.Width > 0) said.Add(e.Width + "x" + e.Height + "@" + e.Rate);
            if (e.Channels > 0) said.Add("pcm " + e.Channels);
            foreach (string s in new[] { e.Atmos ? "atmos" : "", e.TrueHd ? "truehd" : "", e.Eac3 ? "eac3" : "", e.Ac3 ? "ac3" : "", e.DtsHd ? "dtshd" : "", e.Dts ? "dts" : "" })
                if (s.Length > 0) said.Add(s);
            return string.Join(", ", said.ToArray());
        }

        // (--edids: a folder of EDID files, one line for each; to compare with what the player of Hades reads in the same ones)
        public static int Edids(string folder, string result)
        {
            var lines = new List<string>();
            foreach (KeyValuePair<string, byte[]> d in MadeUp()) File.WriteAllBytes(Path.Combine(folder, "made-up-" + d.Key.Replace(' ', '-') + ".bin"), d.Value);
            foreach (string file in Directory.GetFiles(folder, "*.bin")) lines.Add(Path.GetFileName(file) + ": " + Known(File.ReadAllBytes(file)));
            lines.Sort(StringComparer.Ordinal);
            File.WriteAllLines(result, lines.ToArray());
            return 0;
        }

        // Displays of every kind that is told apart
        static Dictionary<string, byte[]> MadeUp()
        {
            var all = new Dictionary<string, byte[]>();
            all["standard"] = Tv("Hades TV", Modes, Range, Hdr, Plus, Dolby2, Hdmi14, Sounds);
            all["low latency"] = Tv("Hades TV", Modes, Range, Hdr, Dolby2Low);
            all["standard of version 1"] = Tv("Hades TV", Modes, Range, Hdr, Dolby1);
            all["first signal"] = Tv("Hades TV", Modes, Range, Hdr, Dolby0);
            all["standard without the range"] = Tv("Hades TV", Modes, Range0, Hdr, Dolby2);
            all["dolby without a version"] = Tv("Hades TV", Modes, Range, Hdr, Data(7, 1, 0x46, 0xD0, 0));
            all["two dolbys the same"] = Tv("Hades TV", Modes, Range, Hdr, Dolby2, Dolby2);
            all["two dolbys"] = Tv("Hades TV", Modes, Range, Hdr, Dolby2, Dolby2Low);
            all["hdr10 only"] = Tv("Hades TV", Modes, HdrOnly, SoundsDts);
            all["monitor"] = Join(BaseBlock("Hades Desk", Timing(2560, 1440, 60), 0));
            all["stereo 1080p"] = Join(BaseBlock("Hades Old", Timing(1920, 1080, 60), 1), Cta(Data(2, 16, 31), Stereo, Hdmi2D));
            // (a bad checksum in the extension; one that says that it is not whole; data blocks that run past their place)
            byte[] bad = Tv("Hades TV", Modes, Range, Hdr, Dolby2);
            bad[200] ^= 1;
            all["bad extension"] = bad;
            all["short"] = Join(BaseBlock("Hades TV", Timing(3840, 2160, 30), 2), Cta(Modes, Range, Hdr, Dolby2));
            byte[] past = Cta(Modes, Range, Hdr, Dolby2);
            past[2] -= 3;
            all["past its place"] = Join(BaseBlock("Hades TV", Timing(3840, 2160, 30), 1), Sum(past));
            // (an extension that the base block does not count and the HDMI Forum block does: HF-EEODB)
            all["counted by the forum block"] = Join(BaseBlock("Hades TV", Timing(3840, 2160, 30), 1), Cta(Data(7, 0x78, 2), Modes, Range), Cta(Hdr, Dolby2));
            // (the fastest mode of a monitor in a DisplayID extension)
            var id = new byte[128];
            id[0] = 0x70; id[1] = 0x20; id[2] = 121; id[5] = 0x22; id[7] = 20;
            int clock = (int)Math.Round(4000.0 * 2222 * 240 / 1000) - 1;
            new byte[] { (byte)clock, (byte)(clock >> 8), (byte)(clock >> 16), 0, 0xFF, 0x0E, 159, 0, 7, 0, 31, 0, 0x6F, 0x08, 61, 0, 2, 0, 5, 0 }.CopyTo(id, 8);
            all["display id"] = Join(BaseBlock("Hades Fast", Timing(3840, 2160, 60), 1), Sum(id));
            return all;
        }

        static void Tools(string directory)
        {
            Paces(directory);
            Checks(directory);
            Dictionary<string, byte[]> made = MadeUp();
            var wants = new Dictionary<string, string>
            {
                { "standard", "whole, dolby Standard 2, hdr10, hlg, hdr10+ 1, 3d, 3840x2160@120, pcm 8, atmos, truehd, eac3, ac3" },
                { "low latency", "whole, dolby LowLatency 2, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "standard of version 1", "whole, dolby Standard 1, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "first signal", "whole, dolby Older 0, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "standard without the range", "whole, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "dolby without a version", "whole, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "two dolbys the same", "whole, dolby Standard 2, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "two dolbys", "whole, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "hdr10 only", "whole, hdr10, 3840x2160@120, pcm 8, dtshd, dts" },
                { "monitor", "whole, 2560x1440@60" },
                { "stereo 1080p", "whole, 1920x1080@60, pcm 2" },
                { "bad extension", "part, 3840x2160@30" },
                { "short", "part, dolby Standard 2, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "past its place", "part, 3840x2160@30" },
                { "counted by the forum block", "whole, dolby Standard 2, hdr10, hlg, 3840x2160@120, pcm 2" },
                { "display id", "whole, 3840x2160@240" },
            };
            foreach (KeyValuePair<string, byte[]> d in made)
            {
                string is_ = Known(d.Value), want;
                Check("what a display says of itself, " + d.Key + ": " + is_, wants.TryGetValue(d.Key, out want) && is_ == want);
            }
            Check("a display is called by its own name", new Edid(made["standard"]).Name == "Hades TV" && new Edid(made["monitor"]).Name == "Hades Desk");

            // whatever is read of a display, nothing of it stops the program: cut at every byte, with each byte changed, and at random
            bool quiet = true;
            string stopped = "";
            Action<string, byte[]> survives = delegate(string how, byte[] bytes)
            {
                try { new PcView(ThisPc(Seen("GeForce", 0x10DE, 0x2702, 5, bytes)), Seen("GeForce", 0x10DE, 0x2702, 5, bytes)); }
                catch (Exception e) { if (quiet) stopped = how + ": " + e.Message; quiet = false; }
            };
            bool cutKnows = true;
            byte[] full = made["counted by the forum block"];
            survives("none", null);
            for (int n = 0; n <= full.Length; ++n)
            {
                var cut = new byte[n];
                Array.Copy(full, cut, n);
                survives("cut at " + n, cut);
                cutKnows &= new Edid(cut).Read == (n >= 128) && new Edid(cut).Whole == (n >= full.Length);
            }
            bool lies = false;
            for (int i = 0; i < full.Length; ++i)
                foreach (int by in new[] { 1, 0x20, 0xFF })
                {
                    var changed = (byte[])full.Clone();
                    changed[i] ^= (byte)by;
                    survives("byte " + i, changed);
                    lies |= i < 128 ? new Edid(changed).Read : new Edid(changed).Whole; // (its checksum does not hold)
                }
            var random = new Random(7);
            for (int i = 0; i < 20000; ++i)
            {
                var noise = (byte[])full.Clone();
                for (int k = 0; k < 6; ++k) noise[128 + random.Next(256)] = (byte)random.Next(256);
                for (int b = 1; b < 3; ++b) { var block = new byte[128]; Array.Copy(noise, b * 128, block, 0, 128); Sum(block).CopyTo(noise, b * 128); }
                survives("random " + i, noise);
            }
            Check("a display whose words are cut, changed or nonsense is read as far as it holds, and nothing stops" + stopped, quiet && cutKnows && !lies);

            // the graphics cards, by their numbers (from the lists of the drivers of Hades)
            var cards = new object[]
            {
                0x10DE, 0x2702, Family.Nvidia, 0x10DE, 0x2C02, Family.Nvidia, 0x10DE, 0x1E02, Family.Nvidia, 0x10DE, 0x2184, Family.Nvidia, 0x10DE, 0x1B80, Family.Nvidia580,
                0x10DE, 0x1340, Family.Nvidia580, 0x10DE, 0x1DB6, Family.Nvidia580, 0x10DE, 0x0FC6, Family.NvidiaOlder, 0x10DE, 0x1180, Family.NvidiaOlder,
                0x1002, 0x744C, Family.Amd, 0x1002, 0x164E, Family.Amd, 0x1002, 0x15DD, Family.Amd, 0x1002, 0x73BF, Family.Amd, 0x1002, 0x67DF, Family.AmdDce,
                0x1002, 0x687F, Family.AmdDce, 0x1002, 0x6798, Family.Unknown, 0x1002, 0x1309, Family.Unknown,
                0x8086, 0x9A49, Family.Intel, 0x8086, 0x56A0, Family.Intel, 0x8086, 0x64A0, Family.Intel, 0x8086, 0x3185, Family.Intel, 0x8086, 0x3E92, Family.Intel9,
                0x8086, 0x1912, Family.Intel9, 0x8086, 0x5912, Family.Intel9, 0x8086, 0x0412, Family.IntelOlder, 0x8086, 0x1626, Family.IntelOlder,
                0x15AD, 0x0405, Family.Virtual, 0x1414, 0x008E, Family.Virtual, 0x1234, 0x1111, Family.Virtual, 0, 0, Family.Unknown, 0x102B, 0x0522, Family.Unknown
            };
            var wrong = new List<string>();
            for (int i = 0; i < cards.Length; i += 3)
                if (Card.Of((int)cards[i], (int)cards[i + 1]) != (Family)cards[i + 2])
                    wrong.Add(((int)cards[i]).ToString("X4") + ":" + ((int)cards[i + 1]).ToString("X4") + " is " + Card.Of((int)cards[i], (int)cards[i + 1]));
            Check("each graphics card is of the family of its driver" + (wrong.Count > 0 ? ": not " + string.Join(", ", wrong.ToArray()) : ""), wrong.Count == 0);
            int vendor, device;
            PcReading.Numbers(@"PCI\VEN_10DE&DEV_2702&SUBSYS_00000000&REV_A1\4&1234", out vendor, out device);
            bool numbers = vendor == 0x10DE && device == 0x2702;
            PcReading.Numbers(@"VMBUS\{da0a7802-e377-4aac-8e77-0558eb1073f8}", out vendor, out device);
            Check("the numbers of a graphics card, and where Windows keeps what a display says, come out of the names that Windows gives",
                  numbers && vendor == 0 && device == 0 &&
                  PcReading.EdidKey(@"\\?\DISPLAY#ABC1234#5&1a2b3c&0&UID4352#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}") ==
                      @"SYSTEM\CurrentControlSet\Enum\DISPLAY\ABC1234\5&1a2b3c&0&UID4352\Device Parameters" &&
                  PcReading.EdidKey(@"\\?\PCI#..\..#x#{0}") == null && PcReading.EdidKey(null) == null);

            // what a person is told: that of each kind of PC, and never a word that sends somebody away
            Func<int, int, int, string, PcView> on = delegate(int v, int n, int output, string display)
            {
                SeenDisplay d = Seen("Card", v, n, output, display == null ? null : made[display]);
                return new PcView(ThisPc(d), d);
            };
            Check("Dolby Vision is said where this card sends it, over HDMI, to a display that takes it",
                  on(0x10DE, 0x2702, 5, "standard").Picture.Contains("Dolby Vision") && on(0x1002, 0x744C, 5, "low latency").Picture.Contains("Dolby Vision") &&
                  on(0x8086, 0x3E92, 5, "standard").Picture.Contains("Dolby Vision") && on(0x10DE, 0x1B80, 5, "first signal").Picture.Contains("Dolby Vision") &&
                  !on(0x10DE, 0x2702, 10, "standard").Picture.Contains("Dolby Vision") && !on(0x1002, 0x67DF, 5, "standard").Picture.Contains("Dolby Vision") &&
                  !on(0x8086, 0x0412, 5, "standard").Picture.Contains("Dolby Vision") && !on(0x10DE, 0x2702, 5, "hdr10 only").Picture.Contains("Dolby Vision") &&
                  !on(0x10DE, 0x2702, 11, "standard").Picture.Contains("Dolby Vision"));
            Check("... and HDR10, HDR10+ and HLG likewise",
                  on(0x10DE, 0x2702, 5, "standard").Picture.Contains("HDR10+") && on(0x10DE, 0x2702, 10, "standard").Picture.Contains("HDR10") &&
                  on(0x1002, 0x67DF, 5, "standard").Picture.Contains("HDR10") && !on(0x1002, 0x67DF, 5, "standard").Picture.Contains("HDR10+") &&
                  !on(0x8086, 0x3E92, 5, "standard").Picture.Contains("HDR10") && !on(0x8086, 0x0412, 5, "standard").Picture.Contains("HLG") &&
                  on(0x8086, 0x9A49, 5, "standard").Picture.Contains("HLG") && !on(0x10DE, 0x2702, 5, "monitor").Picture.Contains("HDR10"));
            string before = L.Language;
            var said = new HashSet<string>();
            int views = 0;
            foreach (string code in L.Codes)
            {
                L.Language = code;
                for (int c = 0; c < cards.Length; c += 3)
                    foreach (int output in new[] { 5, 10, 11, 0 })
                        foreach (string display in new List<string>(made.Keys) { "" })
                            foreach (int boot in new[] { 0, 1, 2, 3 })
                            {
                                if (code != "en" && boot > 0) continue;
                                SeenDisplay d = display == "" ? null : Seen("Card", (int)cards[c], (int)cards[c + 1], output, made[display]);
                                PcReading pc = d == null ? ThisPc() : ThisPc(d);
                                pc.Vendor = (int)cards[c]; pc.Device = (int)cards[c + 1];
                                pc.Uefi = boot != 1; pc.SecureBoot = boot == 2 ? 1 : 0; pc.Arm = boot == 3;
                                var view = new PcView(pc, d);
                                ++views;
                                if (view.PictureNote.Length == 0 || view.SoundNote.Length == 0 || view.Start.Length == 0 || view.ThreeD.Length == 0) said.Add(code + ": NOTHING SAID");
                                if (code == "en") said.UnionWith(new[] { view.PictureNote, view.SoundNote, view.Start, view.ThreeD, view.Size, view.Display });
                            }
            }
            L.Language = "en";
            using (var page = new MainForm(null))
            {
                MainForm.Test = new MainForm.TestData();
                foreach (Page p in new[] { Page.Tools, Page.Look }) { page.Go(p); Texts(page.ToolShown, said); }
                MainForm.Test = null;
            }
            L.Language = before;
            var away = new List<string>();
            foreach (string s in said) if (SendsAway(s)) away.Add(s);
            Check("no word of what is said of a PC sends anybody away (" + views + " kinds of PC, " + said.Count + " texts)" + (away.Count > 0 ? ": " + string.Join(" / ", away.ToArray()) : ""),
                  away.Count == 0 && said.Count > 30);
        }

        // The words that would make somebody think that Hades is not for their PC, and leave
        static bool SendsAway(string text)
        {
            foreach (string word in new[] { "compatib", "support", "not work", "n't work", "cannot", "can't", "unable", "fail", "wrong", "poor", "bad ", "too slow", "too old", "warning",
                                            "error", "requires", "minimum", "score", "NOTHING SAID" })
                if (text.IndexOf(word, StringComparison.OrdinalIgnoreCase) >= 0) return true;
            return false;
        }

        // Every text on show in a control, in what it holds
        static void Texts(System.Windows.Forms.Control of, HashSet<string> to)
        {
            foreach (System.Windows.Forms.Control c in of.Controls)
            {
                if (c.Text.Length > 0) to.Add(c.Text);
                if (!string.IsNullOrEmpty(c.AccessibleName)) to.Add(c.AccessibleName);
                if (!string.IsNullOrEmpty(c.AccessibleDescription)) to.Add(c.AccessibleDescription);
                Texts(c, to);
            }
        }

        // A stream that writes down everything that is asked of it, on another
        sealed class Asked : Stream
        {
            readonly Stream inner;
            public readonly List<string> Calls = new List<string>();
            public Asked(Stream inner) { this.inner = inner; }
            public override bool CanRead { get { return true; } }
            public override bool CanSeek { get { return true; } }
            public override bool CanWrite { get { return true; } }
            public override long Length { get { return inner.Length; } }
            public override long Position { get { return inner.Position; } set { Calls.Add("at " + value); inner.Position = value; } }
            public override long Seek(long offset, SeekOrigin origin) { Calls.Add("seek " + offset + " " + origin); return inner.Seek(offset, origin); }
            public override void SetLength(long value) { Calls.Add("length " + value); inner.SetLength(value); }
            public override void Flush() { Calls.Add("flush"); inner.Flush(); }
            public override int Read(byte[] buffer, int offset, int count) { Calls.Add("read " + count); return inner.Read(buffer, offset, count); }
            public override void Write(byte[] buffer, int offset, int count) { Calls.Add("write " + count + " " + Sha(buffer, offset, count)); inner.Write(buffer, offset, count); }
        }

        // Timing a drive changes nothing of what is asked of it, and the sample at the end only reads, inside the place that it is given
        static void Paces(string directory)
        {
            long[] unused;
            string file = Path.Combine(directory, "pace.img");
            byte[] img = MakeImage(4, true, out unused);
            File.WriteAllBytes(file, img);
            ImagePlan plan = Engine.Plan(file, true, null, null);
            var plain = new Asked(new MemoryStream(new byte[100 << 20]));
            var under = new Asked(new MemoryStream(new byte[100 << 20]));
            var pace = new Pace();
            List<Patch> patches = Engine.Patches(plan, true, true, null, false);
            WriteResult a = Engine.WriteWhole(plan, plain, 100L << 20, patches, null, null), b = Engine.WriteWhole(plan, pace.Around(under), 100L << 20, patches, null, null);
            bool same = a.Verified && b.Verified && a.Written == b.Written && plain.Calls.Count > 20 && string.Join("|", plain.Calls.ToArray()) == string.Join("|", under.Calls.ToArray());
            Check("a drive that is timed is asked for the same, in the same order, byte for byte (" + plain.Calls.Count + " calls)", same);
            int before = under.Calls.Count;
            pace.Sample(under, plan.System.Start, plan.System.Size);
            bool inside = pace.Small == 256, only = true;
            for (int i = before; i < under.Calls.Count; ++i)
            {
                string[] w = under.Calls[i].Split(' ');
                if (w[0] == "seek") { long at = long.Parse(w[1]); inside &= at >= plan.System.Start && at + 4096 <= plan.System.End && at % 4096 == 0; }
                else only &= w[0] == "read" && int.Parse(w[1]) <= 4096;
            }
            Check("the sample of small reads only reads, inside the partition of the system", inside && only && under.Calls.Count > before + 256);
            var none = new Pace();
            none.Sample(new MemoryStream(new byte[100]), 0, 4096 * 8); // (a drive that gives less than it says)
            Check("what was not measured is not said, and what was is", none.Said(true, true) == "" && new Pace().Said(false, true) == "" && pace.Said(false, true).Length > 20 &&
                  Pace.Made(118, 24.6, 860).Said(true, true).Contains("118") && Pace.Made(118, 24.6, 860).Said(true, true) != Pace.Made(118, 24.6, 860).Said(false, true) &&
                  !SendsAway(Pace.Made(4, 1.5, 20).Said(true, true)));
            File.Delete(file);
        }

        // ---- the screenshots

        static void CaptureTools(string directory, string image)
        {
            MainForm.TestData before = MainForm.Test;
            var data = new MainForm.TestData();
            PartitionInfo system, storage;
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X');
            DiskInfo ssd = HadesDisk(4, '\0', out system, out storage), inside = HadesDisk(5, '\0', out system, out storage);
            ssd.Name = "Samsung T7"; ssd.BusType = 7; ssd.HasHades = inside.HasHades = true;
            data.Disks.AddRange(new[] { stick, ssd, inside });
            byte[] tv = Tv("Hades TV", Modes, Range, Hdr, Plus, Dolby2, Hdmi14, Sounds);
            data.This = ThisPc(Seen("NVIDIA GeForce RTX 3060", 0x10DE, 0x2503, 5, tv));
            MainForm.Test = data;
            try
            {
                using (var form = new MainForm(image))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 180);
                    form.Go(Page.Tools);
                    Pump(delegate { return true; }, 1);
                    Save(form, Path.Combine(directory, "40-tools.png"));
                    form.Go(Page.Look);
                    Save(form, Path.Combine(directory, "41-this-pc.png"));
                    // two displays, the second with an adapter, on a laptop with Secure Boot; and none
                    data.This = ThisPc(Seen("Intel(R) Iris(R) Xe Graphics", 0x8086, 0x9A49, 10, Tv("Hades TV", Modes, Range, Hdr, Dolby2, Hdmi14, SoundsArc)),
                                       Seen("Intel(R) Iris(R) Xe Graphics", 0x8086, 0x9A49, 11, BaseBlock("", Timing(1920, 1200, 60), 0)));
                    data.This.SecureBoot = 1;
                    form.Go(Page.Look);
                    form.LookAgain();
                    Save(form, Path.Combine(directory, "42-this-pc-laptop.png"));
                    data.This = ThisPc();
                    form.LookAgain();
                    Save(form, Path.Combine(directory, "43-this-pc-no-display.png"));
                    // the check of a drive: while it looks, when it is whole and when it can be repaired
                    form.Go(Page.Tools);
                    form.Go(Page.Check);
                    Save(form, Path.Combine(directory, "45-check-working.png"));
                    data.Check = new MadeDrive { Blocks = 28L << 18, Free = 21L << 18 }.Check();
                    data.Check.Speed.Text = Pace.Made(412, 0, 5120).Said(false, true);
                    form.Go(Page.Tools);
                    form.Go(Page.Check);
                    Save(form, Path.Combine(directory, "46-check-whole.png"));
                    var bent = new MadeDrive { Blocks = 28L << 18, Free = 1L << 16, State = 0 };
                    bent.KernelSum = MadeDrive.Md5(bent.Files);
                    bent.Without = "GRUBCFG";
                    data.Check = bent.Check();
                    data.Check.Speed.Text = Pace.Made(118, 0, 860).Said(true, true);
                    form.Go(Page.Tools);
                    form.Go(Page.Check);
                    Save(form, Path.Combine(directory, "47-check-repair.png"));
                    // the diagnostics: none, some, and copied
                    data.Diag = new DiagCopy();
                    form.Go(Page.Diag);
                    Save(form, Path.Combine(directory, "48-diagnostics-none.png"));
                    data.Diag = new DiagCopy { Folder = DiagTree(), Files = 214, Starts = 8, Bytes = 37L << 20, LeftOut = 1 };
                    form.Go(Page.Tools);
                    form.Go(Page.Diag);
                    Save(form, Path.Combine(directory, "49-diagnostics.png"));
                    data.Diag.Where = "C:\\Users\\Hades\\Desktop\\hades-diag-2026-12-22-05.06.07";
                    form.Go(Page.Tools);
                    form.Go(Page.Diag);
                    Save(form, Path.Combine(directory, "50-diagnostics-copied.png"));
                    data.Disks.Clear();
                    form.Go(Page.Tools);
                    Save(form, Path.Combine(directory, "44-tools-no-drive.png"));
                }
            }
            finally { MainForm.Test = before; }
        }
    }
}
