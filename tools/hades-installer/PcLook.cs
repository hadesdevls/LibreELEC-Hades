// LibreELEC Hades installer for Windows: what Hades will have on this PC, as Windows sees it: the graphics card, the displays that are
// connected and what each one says that it takes (its EDID), and how the PC starts. Nothing of it is kept or sent, and none of it needs
// more rights than a person has.
// What is read (PcReading), what it means (Edid, Card) and what is said of it (PcView) are apart, so that each can be tested alone.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Management;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

namespace Hades.Installer
{
    enum DolbySignal { None, Standard, LowLatency, Older }

    // What a display says of itself: the base block of its EDID and all of its extensions. The Dolby Vision block is read with the rule of
    // the player of Hades and of its graphics drivers (ScanDolbyVideo() of Kodi's xbmc/utils/DisplayInfo.cpp), so that both take the same
    // displays: a block with a wrong checksum is skipped, and two Dolby Vision blocks that differ are none.
    sealed class Edid
    {
        public bool Read;           // there is an EDID, and its base block holds
        public bool Whole;          // ... with every block that it counts
        public string Name = "";
        public DolbySignal Dolby = DolbySignal.None;
        public int DolbyVersion = -1;
        public bool Hdr10, Hlg, Hdmi, ThreeD;
        public int Hdr10Plus = -1;  // the application version; -1: not declared
        public int Width, Height, Rate; // its largest picture, and how often a second at the most
        public int Channels;        // of uncompressed sound; 0: none declared
        public bool Ac3, Eac3, TrueHd, Atmos, Dts, DtsHd;

        public bool Uhd { get { return Width >= 3840 && Height >= 2160; } }

        public Edid(byte[] e)
        {
            if (e == null || e.Length < 128 || !Holds(e, 0) || e[0] != 0 || e[7] != 0) return;
            for (int i = 1; i < 7; ++i) if (e[i] != 0xFF) return;
            Read = true;
            for (int at = 54; at < 126; at += 18)
            {
                if (e[at] != 0 || e[at + 1] != 0) Timing(e, at);
                else if (e[at + 3] == 0xFC)
                    for (int i = at + 5; i < at + 18 && e[i] != 10; ++i) if (e[i] >= 32 && e[i] < 127) Name += (char)e[i];
            }
            Name = Name.Trim();
            int blocks = e.Length / 128, counted = e[126];
            // (an HDMI Forum block may count more extensions than the base block can say to old players: HF-EEODB)
            if (blocks > 1 && counted > 0 && e[128] == 2 && e[129] >= 3 && e[130] >= 7 && e[132] >> 5 == 7 && (e[132] & 31) >= 2 && e[133] == 0x78)
                counted = e[134];
            Whole = blocks > counted;
            byte[] dolby = null;
            bool twoDolbys = false, range = false;
            for (int b = 1; b < blocks; ++b)
            {
                int at = b * 128;
                if (!Holds(e, at)) { Whole = false; continue; }
                if (e[at] == 0x70) DisplayId(e, at);
                if (e[at] != 2 || e[at + 1] < 3) continue;
                int end = e[at + 2];
                if (end == 0) continue;
                int pos = 4;
                while (end >= 4 && end <= 127 && pos < end) pos += (e[at + pos] & 31) + 1;
                if (pos != end) { Whole = false; continue; } // (a data block that runs past the others: nothing of the block is taken)
                if ((e[at + 3] & 0x40) != 0) Channels = Math.Max(Channels, 2);
                for (pos = 4; pos < end; pos += (e[at + pos] & 31) + 1)
                    Data(Slice(e, at + pos + 1, e[at + pos] & 31), e[at + pos] >> 5, ref dolby, ref twoDolbys, ref range);
                for (pos = end; pos + 18 <= 127 && (e[at + pos] != 0 || e[at + pos + 1] != 0); pos += 18) Timing(e, at + pos);
            }
            if (dolby != null && !twoDolbys) DolbyVision(dolby, range);
        }

        static bool Holds(byte[] e, int at)
        {
            int sum = 0;
            for (int i = 0; i < 128; ++i) sum += e[at + i];
            return sum % 256 == 0;
        }

        static byte[] Slice(byte[] e, int at, int length)
        {
            var part = new byte[length];
            Array.Copy(e, at, part, 0, length);
            return part;
        }

        // One data block of a CTA-861 extension
        void Data(byte[] d, int tag, ref byte[] dolby, ref bool twoDolbys, ref bool range)
        {
            int extended = tag == 7 && d.Length > 0 ? d[0] : -1;
            if (tag == 1)
                for (int i = 0; i + 3 <= d.Length; i += 3)
                {
                    int channels = (d[i] & 7) + 1;
                    switch (d[i] >> 3 & 15)
                    {
                        case 1: Channels = Math.Max(Channels, channels); break;
                        case 2: Ac3 = true; break;
                        case 7: Dts = true; break;
                        case 10: Eac3 = true; Atmos |= (d[i + 2] & 1) != 0; break;
                        case 11: DtsHd = true; break;
                        case 12: TrueHd = true; Atmos |= (d[i + 2] & 1) != 0; break;
                    }
                }
            else if (tag == 2 || extended == 14)
                for (int i = tag == 2 ? 0 : 1; i < d.Length; ++i) Vic(d[i] >= 129 && d[i] <= 192 ? d[i] - 128 : d[i]);
            else if (tag == 3 && d.Length >= 5 && d[0] == 0x03 && d[1] == 0x0C && d[2] == 0x00) HdmiBlock(d);
            else if (extended == 0 && d.Length == 2) range |= (d[1] & 0x40) != 0; // (the source chooses the range of RGB: QS)
            else if (extended == 6 && d.Length >= 2)
            {
                Hdr10 |= (d[1] & 4) != 0;
                Hlg |= (d[1] & 8) != 0;
            }
            else if (extended == 1 && d.Length >= 5 && d[1] == 0x8B && d[2] == 0x84 && d[3] == 0x90) Hdr10Plus = Math.Max(Hdr10Plus, d[4] & 3);
            else if (extended == 1 && d.Length >= 4 && d[1] == 0x46 && d[2] == 0xD0 && d[3] == 0x00)
            {
                if (d.Length < 5) twoDolbys = true; // (no version: as if they differed, none)
                bool same = dolby != null && dolby.Length == d.Length;
                for (int i = 0; same && i < d.Length; ++i) same = d[i] == dolby[i];
                if (dolby == null) dolby = d;
                else if (!same) twoDolbys = true;
            }
        }

        void DolbyVision(byte[] d, bool range)
        {
            DolbyVersion = d[4] >> 5;
            bool standard = DolbyVersion == 2 && d.Length >= 11 ? (d[6] & 3) >= 2 : DolbyVersion == 1 && d.Length == 11 && (d[7] & 3) == 1;
            // (the Standard signal is RGB in full range, which the display has to let the source choose: DV_DISPLAY::NeedsRangeSelection())
            if (standard) Dolby = range ? DolbySignal.Standard : DolbySignal.None;
            else if (DolbyVersion == 2 && d.Length >= 11) Dolby = DolbySignal.LowLatency;
            else if (range && (DolbyVersion == 0 && d.Length == 25 || DolbyVersion == 1 && (d.Length == 14 || d.Length == 11 && (d[7] & 3) == 0)))
                Dolby = DolbySignal.Older;
        }

        // The HDMI block (HDMI 1.4b, 8.3.2): its 4K modes, and whether the display takes 3D
        void HdmiBlock(byte[] d)
        {
            Hdmi = true;
            if (d.Length < 8 || (d[7] & 0x20) == 0) return;
            int at = 8 + ((d[7] & 0x80) != 0 ? 2 : 0) + ((d[7] & 0x40) != 0 ? 2 : 0);
            if (at + 1 >= d.Length) return;
            ThreeD = (d[at] & 0x80) != 0;
            int vics = d[at + 1] >> 5;
            for (int i = 0; i < vics && at + 2 + i < d.Length; ++i)
                if (d[at + 2 + i] >= 1 && d[at + 2 + i] <= 3) Mode(3840, 2160, d[at + 2 + i] == 1 ? 30 : d[at + 2 + i] == 2 ? 25 : 24);
            // (3D of particular modes, without the common ones)
            ThreeD |= (d[at] & 0x60) == 0 && (d[at + 1] & 31) > 0 && at + 2 + vics < d.Length;
        }

        // The modes of CTA-861 that tell a large picture: those of 3840x2160, and 1080p for what has no more
        void Vic(int vic)
        {
            if (vic >= 103 && vic <= 107) vic -= 10;
            switch (vic)
            {
                case 93: Mode(3840, 2160, 24); break;
                case 94: Mode(3840, 2160, 25); break;
                case 95: Mode(3840, 2160, 30); break;
                case 96: Mode(3840, 2160, 50); break;
                case 97: Mode(3840, 2160, 60); break;
                case 114: case 116: Mode(3840, 2160, 48); break;
                case 117: case 119: Mode(3840, 2160, 100); break;
                case 118: case 120: Mode(3840, 2160, 120); break;
                case 16: Mode(1920, 1080, 60); break;
                case 31: Mode(1920, 1080, 50); break;
                case 63: Mode(1920, 1080, 120); break;
            }
        }

        void Mode(int width, int height, int rate)
        {
            long area = (long)width * height, have = (long)Width * Height;
            if (area < have || (area == have && rate <= Rate)) return;
            Width = width;
            Height = height;
            Rate = rate;
        }

        void Timing(byte[] e, int at)
        {
            int clock = e[at] | e[at + 1] << 8, width = e[at + 2] | (e[at + 4] & 0xF0) << 4, height = e[at + 5] | (e[at + 7] & 0xF0) << 4,
                across = width + (e[at + 3] | (e[at + 4] & 15) << 8), down = height + (e[at + 6] | (e[at + 7] & 15) << 8);
            if ((e[at + 17] & 0x80) == 0 && across > 0 && down > 0) Mode(width, height, (int)Math.Round(clock * 10000.0 / ((double)across * down)));
        }

        // The detailed timings of a DisplayID extension (its blocks 0x03 and 0x22), where monitors have their fastest modes
        void DisplayId(byte[] e, int at)
        {
            int end = at + Math.Min(126, 5 + e[at + 2]);
            for (int pos = at + 5; pos + 3 <= end && e[pos + 2] > 0; pos += 3 + e[pos + 2])
            {
                if (e[pos] != 0x03 && e[pos] != 0x22) continue;
                for (int t = pos + 3; t + 20 <= pos + 3 + e[pos + 2] && t + 20 <= end; t += 20)
                {
                    double clock = ((e[t] | e[t + 1] << 8 | e[t + 2] << 16) + 1) * (e[pos] == 0x03 ? 10000.0 : 1000.0);
                    int width = (e[t + 4] | e[t + 5] << 8) + 1, height = (e[t + 12] | e[t + 13] << 8) + 1,
                        across = width + (e[t + 6] | e[t + 7] << 8) + 1, down = height + (e[t + 14] | e[t + 15] << 8) + 1;
                    if ((e[t + 3] & 0x10) == 0) Mode(width, height, (int)Math.Round(clock / ((double)across * down)));
                }
            }
        }
    }

    // What a graphics card sends with Hades, by its number (PCI): the rules are those of the drivers and of the player of Hades, not what
    // Windows does with it.
    enum Family
    {
        Unknown,        // nothing is known of it here: it is seen when Hades starts
        Nvidia,         // its driver 620: GeForce GTX 16 and RTX 20 and newer
        Nvidia580,      // its driver 580: Maxwell, Pascal and Volta, the numbers that its list of supported cards gives to that branch
        NvidiaOlder,    // none of the two
        Amd,            // display hardware DCN: Dolby Vision, HDR10+
        AmdDce,         // Polaris and Vega cards: Dolby Vision once Hades has checked the card, on Vega as an option (amdgpu.dvbridge_dce)
        Intel,          // display version 10 and later
        Intel9,         // display version 9: HDR10 over HDMI only as an option (i915.hdmi_hdr_gmp)
        IntelOlder,     // before: no Dolby Vision (intel_dv_lab_platform_supported()) and no HDR over HDMI
        Virtual         // that of a virtual machine
    }

    static class Card
    {
        static bool In(int n, params int[] ranges)
        {
            for (int i = 0; i < ranges.Length; i += 2) if (n >= ranges[i] && n <= ranges[i + 1]) return true;
            return false;
        }

        // vendor, device: its PCI numbers; 0: Windows gives none (that of Hyper-V, for one, is not on a PCI bus)
        public static Family Of(int vendor, int device)
        {
            switch (vendor)
            {
                case 0x10DE:
                    return device >= 0x1E02 ? Family.Nvidia : In(device, 0x1340, 0x1DF6) ? Family.Nvidia580 : Family.NvidiaOlder;
                case 0x1002:
                    if (In(device, 0x67C0, 0x67FF, 0x6FDF, 0x6FDF, 0x6980, 0x699F, 0x694C, 0x694F, 0x6860, 0x687F, 0x69A0, 0x69AF, 0x66A0, 0x66AF))
                        return Family.AmdDce;
                    // (DCN 2.0.1, which has no Dolby Vision; the accelerators without a display; and the graphics of the processors before Ryzen)
                    if (In(device, 0x13DB, 0x13FE, 0x143F, 0x143F, 0x7388, 0x7390, 0x7408, 0x7410, 0x1304, 0x131D)) return Family.Unknown;
                    return In(device, 0x1100, 0x1FFF, 0x7310, 0x77FF) ? Family.Amd : Family.Unknown;
                case 0x8086:
                    if (In(device, 0x1900, 0x193F, 0x0A84, 0x0A84, 0x1A84, 0x1A85, 0x5A84, 0x5A85, 0x5900, 0x593F, 0x87C0, 0x87CA, 0x3E90, 0x3EA9,
                           0x9B00, 0x9BFF)) return Family.Intel9;
                    if (In(device, 0x3184, 0x3185, 0x4500, 0x4FFF, 0x5690, 0x56FF, 0x6400, 0x64FF, 0x7D00, 0x7DFF, 0x8A00, 0x8AFF, 0x9A00, 0x9AFF,
                           0xA700, 0xA7FF, 0xB000, 0xB0FF, 0xB640, 0xB640, 0xE200, 0xE2FF, 0xFD80, 0xFD8F)) return Family.Intel;
                    return In(device, 0x0000, 0x0FFF, 0x1600, 0x163F, 0x22B0, 0x22B3, 0x2500, 0x2FFF, 0x3500, 0x35FF, 0x7100, 0x71FF, 0xA000, 0xA0FF)
                        ? Family.IntelOlder : Family.Unknown;
                case 0x15AD: case 0x80EE: case 0x1AF4: case 0x1B36: case 0x1234: case 0x1414:
                    return Family.Virtual;
            }
            return Family.Unknown;
        }

        public static bool Dolby(Family f) { return f == Family.Nvidia || f == Family.Nvidia580 || f == Family.Amd || f == Family.Intel || f == Family.Intel9; }
        public static bool Hdr(Family f) { return f == Family.Nvidia || f == Family.Nvidia580 || f == Family.Amd || f == Family.AmdDce || f == Family.Intel; }
        public static bool Hdr10Plus(Family f) { return f == Family.Nvidia || f == Family.Nvidia580 || f == Family.Amd || f == Family.Intel; }
    }

    // A display that Windows has on
    sealed class SeenDisplay
    {
        public string Name = "";        // as Windows says it
        public byte[] Edid;
        public int Output = -1;         // how it is connected (DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY)
        public string Graphics = "";    // the graphics card that it is on, as Windows names it
        public int Vendor, Device;

        public bool ByHdmi { get { return Output == 5; } }
        public bool ByDisplayPort { get { return Output == 10 || Output == 18; } } // (18: through USB-C)
        public bool Own { get { return Output == 6 || Output == 11 || Output == 13 || Output == int.MinValue; } } // the screen of a laptop
    }

    // What was read of this PC
    sealed class PcReading
    {
        public List<SeenDisplay> Displays = new List<SeenDisplay>();
        public string Graphics = "";    // the first graphics card, for a PC on which no display was read
        public int Vendor, Device;
        public bool Uefi;
        public int SecureBoot = -1;     // as Pc.SecureBoot: 1, on; 0, off; -1, not known
        public bool Arm;                // its processor is not one of Intel or AMD

        [DllImport("user32.dll")]
        static extern int GetDisplayConfigBufferSizes(uint flags, out int paths, out int modes);
        [DllImport("user32.dll")]
        static extern int QueryDisplayConfig(uint flags, ref int paths, IntPtr path, ref int modes, IntPtr mode, IntPtr topology);
        [DllImport("user32.dll")]
        static extern int DisplayConfigGetDeviceInfo(IntPtr packet);

        // (off the thread of the window: Windows asks the drivers)
        public static PcReading Now()
        {
            var pc = new PcReading();
            pc.Uefi = Native.Uefi;
            pc.SecureBoot = Pc.SecureBoot;
            var names = new Dictionary<int, string>();
            try
            {
                using (var search = new ManagementObjectSearcher(@"root\cimv2", "SELECT Name, PNPDeviceID FROM Win32_VideoController"))
                    foreach (ManagementObject card in search.Get())
                    {
                        int vendor, device;
                        Numbers(Convert.ToString(card["PNPDeviceID"]), out vendor, out device);
                        string name = Convert.ToString(card["Name"]).Trim();
                        if (pc.Graphics.Length == 0 || (pc.Vendor == 0 && vendor != 0)) { pc.Graphics = name; pc.Vendor = vendor; pc.Device = device; }
                        names[vendor << 16 | device] = name;
                    }
                using (var search = new ManagementObjectSearcher(@"root\cimv2", "SELECT Architecture FROM Win32_Processor"))
                    foreach (ManagementObject processor in search.Get())
                    {
                        int kind = Convert.ToInt32(processor["Architecture"]);
                        pc.Arm = kind == 5 || kind == 12;
                    }
            }
            catch (Exception e) { Log.Line("this PC, its graphics: " + e.Message); }
            try { pc.ReadDisplays(names); }
            catch (Exception e) { Log.Line("this PC, its displays: " + e.Message); }
            return pc;
        }

        // the numbers of "PCI\VEN_10DE&DEV_2702&..." and of "\\?\PCI#VEN_10DE&DEV_2702&...": 0 for what is not on a PCI bus
        public static void Numbers(string id, out int vendor, out int device)
        {
            vendor = device = 0;
            string up = (id ?? "").ToUpperInvariant();
            int v = up.IndexOf("VEN_", StringComparison.Ordinal), d = up.IndexOf("DEV_", StringComparison.Ordinal);
            if (v < 0 || d < 0 || v + 8 > up.Length || d + 8 > up.Length) return;
            if (!int.TryParse(up.Substring(v + 4, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out vendor) ||
                !int.TryParse(up.Substring(d + 4, 4), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out device)) vendor = device = 0;
        }

        // The key of the registry where Windows keeps what a display said of itself, from the path of the display
        // (\\?\DISPLAY#GSM81FE#5&1234&0&UID4352#{...}); null for another path
        public static string EdidKey(string path)
        {
            string[] part = (path ?? "").Split('#');
            return part.Length < 3 || !part[0].EndsWith("DISPLAY", StringComparison.OrdinalIgnoreCase) || part[1].Contains("\\") || part[2].Contains("\\")
                ? null : @"SYSTEM\CurrentControlSet\Enum\DISPLAY\" + part[1] + "\\" + part[2] + @"\Device Parameters";
        }

        const int PathSize = 72, ModeSize = 64; // DISPLAYCONFIG_PATH_INFO, DISPLAYCONFIG_MODE_INFO

        void ReadDisplays(Dictionary<int, string> names)
        {
            int paths, modes;
            const uint active = 2; // QDC_ONLY_ACTIVE_PATHS
            if (GetDisplayConfigBufferSizes(active, out paths, out modes) != 0 || paths <= 0) return;
            IntPtr path = Marshal.AllocHGlobal(PathSize * paths), mode = Marshal.AllocHGlobal(ModeSize * Math.Max(1, modes)), packet = Marshal.AllocHGlobal(420);
            try
            {
                if (QueryDisplayConfig(active, ref paths, path, ref modes, mode, IntPtr.Zero) != 0) return;
                for (int i = 0; i < paths; ++i)
                {
                    // (the target of the path: its graphics card, its number there and how it is connected)
                    int at = i * PathSize + 20;
                    long card = Marshal.ReadInt64(path, at);
                    int target = Marshal.ReadInt32(path, at + 8);
                    var display = new SeenDisplay { Output = Marshal.ReadInt32(path, at + 16) };
                    if (Ask(packet, 2, 420, card, target))
                    {
                        display.Name = (Marshal.PtrToStringUni(IntPtr.Add(packet, 36), 64) ?? "").Split('\0')[0].Trim();
                        string key = EdidKey((Marshal.PtrToStringUni(IntPtr.Add(packet, 164), 128) ?? "").Split('\0')[0]);
                        if (key != null)
                            using (RegistryKey k = Registry.LocalMachine.OpenSubKey(key)) display.Edid = k == null ? null : k.GetValue("EDID") as byte[];
                    }
                    if (Ask(packet, 4, 276, card, 0))
                        Numbers((Marshal.PtrToStringUni(IntPtr.Add(packet, 20), 128) ?? "").Split('\0')[0], out display.Vendor, out display.Device);
                    if (!names.TryGetValue(display.Vendor << 16 | display.Device, out display.Graphics)) display.Graphics = Graphics;
                    Displays.Add(display);
                }
            }
            finally
            {
                Marshal.FreeHGlobal(path);
                Marshal.FreeHGlobal(mode);
                Marshal.FreeHGlobal(packet);
            }
        }

        // DisplayConfigGetDeviceInfo: what (2: the name of a display and its path; 4: the path of a graphics card)
        static bool Ask(IntPtr packet, int what, int size, long card, int target)
        {
            for (int i = 0; i < size; i += 4) Marshal.WriteInt32(packet, i, 0);
            Marshal.WriteInt32(packet, 0, what);
            Marshal.WriteInt32(packet, 4, size);
            Marshal.WriteInt64(packet, 8, card);
            Marshal.WriteInt32(packet, 16, target);
            return DisplayConfigGetDeviceInfo(packet) == 0;
        }
    }

    // What is said of a display of this PC: what a person gets, and with what. Never what is missing as a fault, and what Windows does not
    // say is said as not read. (A test goes through every text of it: PcLookTests.)
    sealed class PcView
    {
        public string Graphics, Link = "", Display, Size = "";
        public List<string> Picture = new List<string>(), Sound = new List<string>();
        public string PictureNote = "", SoundNote = "", Start, ThreeD;

        public static string NameOf(SeenDisplay d)
        {
            if (d.Own) return L.T("The laptop's own screen");
            var edid = new Edid(d.Edid);
            return edid.Name.Length > 0 ? edid.Name : d.Name.Length > 0 ? d.Name : L.T("Display");
        }

        // d: null, no display was read
        public PcView(PcReading pc, SeenDisplay d)
        {
            Family family = Card.Of(d == null ? pc.Vendor : d.Vendor, d == null ? pc.Device : d.Device);
            Graphics = Clean(d == null ? pc.Graphics : d.Graphics);
            Display = d == null ? L.T("Your TV") : NameOf(d);
            Link = d == null ? "" : d.ByHdmi ? "HDMI" : d.ByDisplayPort ? "DisplayPort" : "";
            var edid = new Edid(d == null ? null : d.Edid);
            bool known = edid.Read && (edid.Whole || edid.Hdr10 || edid.Dolby != DolbySignal.None);

            var notes = new List<string>();
            if (family == Family.Virtual)
                notes.Add(L.T("Windows is running in a virtual machine here: this is what the machine has, not a PC and its TV."));
            else if (family == Family.NvidiaOlder)
                notes.Add(L.T("The NVIDIA drivers of Hades start at the GeForce GTX 750. If the processor has graphics of its own, connect the TV to the port of the motherboard."));
            else if (!edid.Read)
            {
                var sends = new List<string>();
                if (Card.Dolby(family)) sends.Add("Dolby Vision");
                if (Card.Hdr(family)) sends.Add("HDR10");
                if (Card.Hdr10Plus(family)) sends.Add("HDR10+");
                if (sends.Count > 0) notes.Add(L.F("This graphics card can send {0} to your TV.", L.List(sends.ToArray())));
                notes.Add(L.T("Turn the TV on and look again: this is read from it. Hades also reads it by itself when it starts."));
            }
            else if (d.Own)
                notes.Add(L.T("Connect the TV and look again to see what you get on it."));
            else Pictures(family, edid, d, notes);
            if (edid.Read && family != Family.Virtual)
            {
                if (edid.Width > 0) Size = edid.Uhd ? L.F("4K up to {0} Hz", edid.Rate) : L.F("{0} up to {1} Hz", edid.Width + " x " + edid.Height, edid.Rate);
                if (edid.Uhd) Picture.Insert(0, "4K");
                if (!known) notes.Add(L.T("Windows has only part of what this display declares: Hades reads all of it when it starts."));
                Sounds(edid);
            }
            else SoundNote = L.T("It is read from the TV, or from the sound bar or receiver between it and the PC, when they are on.");
            PictureNote = L.Sentences(notes.ToArray());

            Start = pc.Arm ? L.T("Hades is made for PCs with an Intel or AMD processor, and this one has another: prepare the USB drive here and start one of those PCs with it.")
                  : !pc.Uefi ? L.T("This PC starts the old way (BIOS): here Hades goes on a USB drive.")
                  : pc.SecureBoot == 1 ? L.T("Ready to start from a USB drive. Secure Boot is on: turn on \"Start with Secure Boot\" in \"More options\" when you prepare it.")
                  : L.T("Ready to start from a USB drive");
            ThreeD = !edid.Read ? L.T("It depends on the TV")
                   : edid.ThreeD ? L.T("Films in 3D are seen in 3D on this display")
                   : L.T("Films in 3D are seen in 2D on this display");
        }

        // (without what the makers put around it: "NVIDIA GeForce RTX 4080 SUPER" is a GeForce to everybody)
        static string Clean(string name)
        {
            foreach (string noise in new[] { "(R)", "(TM)", "(tm)", "NVIDIA " }) name = name.Replace(noise, noise == "NVIDIA " ? "" : " ");
            while (name.Contains("  ")) name = name.Replace("  ", " ");
            return name.Trim().Length > 0 ? name.Trim() : L.T("Graphics");
        }

        void Pictures(Family family, Edid edid, SeenDisplay d, List<string> notes)
        {
            bool dolby = edid.Dolby != DolbySignal.None && edid.Uhd, hdr = edid.Hdr10 && Card.Hdr(family);
            if (family == Family.Unknown)
            {
                notes.Add(L.T("What this graphics card sends is seen when Hades starts."));
                return;
            }
            if (dolby && Card.Dolby(family) && d.ByHdmi)
            {
                Picture.Add("Dolby Vision");
                notes.Add(edid.Dolby == DolbySignal.Standard
                    ? L.F("This display declares Dolby Vision version {0}: it reaches it whole, and the display does its own processing.", edid.DolbyVersion)
                    : edid.Dolby == DolbySignal.LowLatency
                    ? L.F("On this input the display declares Dolby Vision version {0} with low latency, as game modes do: turn it on in the settings of Hades, or leave that mode of the TV.", edid.DolbyVersion)
                    : L.F("This display declares Dolby Vision version {0}, with its first signal: turn it on in the settings of Hades.", edid.DolbyVersion));
            }
            else if (dolby && Card.Dolby(family))
            {
                notes.Add(L.T("This display takes Dolby Vision, and Hades sends it over HDMI: connect it to an HDMI port of this PC."));
                if (edid.Hdmi && family != Family.Nvidia && family != Family.Nvidia580)
                    notes.Add(L.T("Through an adapter, Hades has a test in its settings that shows whether it arrives."));
            }
            else if (dolby && family == Family.AmdDce)
                notes.Add(L.T("Films in Dolby Vision are seen as they are if this Radeon sends them exactly, and in HDR10 if not. Hades checks it when it starts; on a Radeon Vega, once you turn it on in the settings."));
            else if (hdr) notes.Add(L.T("Films in Dolby Vision are seen in HDR10."));
            if (hdr) Picture.Add("HDR10");
            if (edid.Hdr10Plus >= 0 && Card.Hdr10Plus(family)) Picture.Add("HDR10+");
            if (edid.Hlg && Card.Hdr(family)) Picture.Add("HLG");
            if (edid.Hdr10 && family == Family.Intel9)
                notes.Add(Picture.Contains("Dolby Vision") ? L.T("On this Intel graphics, films in HDR10 go out as Dolby Vision, or as HDR10 if you turn it on in the settings.")
                                                           : L.T("On this Intel graphics, HDR10 goes out once you turn it on in the settings of Hades."));
            else if (!hdr && Picture.Count == 0 && notes.Count == 0)
                notes.Add(L.T("Films in HDR and Dolby Vision are seen with their colors adapted to this display."));
        }

        void Sounds(Edid edid)
        {
            if (edid.Atmos) Sound.Add("Dolby Atmos");
            if (edid.TrueHd) Sound.Add("Dolby TrueHD");
            if (edid.Eac3) Sound.Add("Dolby Digital Plus");
            else if (edid.Ac3) Sound.Add("Dolby Digital");
            if (edid.DtsHd) Sound.Add("DTS-HD");
            else if (edid.Dts) Sound.Add("DTS");
            if (edid.Channels == 0 && Sound.Count == 0)
            {
                SoundNote = L.T("This display declares no sound over this cable: Hades can also use the sound output of the PC.");
                return;
            }
            var notes = new List<string>();
            if (Sound.Count > 0) notes.Add(L.T("They go out as they are once you allow passthrough in the audio settings of Hades."));
            // (audiooutput.hadessurroundtodolby)
            if (edid.Channels < 6 && (edid.Ac3 || edid.Eac3)) notes.Add(L.T("The rest is decoded, and surround goes out in Dolby 5.1."));
            else notes.Add(L.F("The rest is decoded and goes out in {0}.", edid.Channels >= 8 ? "7.1" : edid.Channels >= 6 ? "5.1" : L.T("stereo")));
            notes.Add(L.T("A sound bar or a receiver counts here when it is on."));
            SoundNote = L.Sentences(notes.ToArray());
        }
    }
}
