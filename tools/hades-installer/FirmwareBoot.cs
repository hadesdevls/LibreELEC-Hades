// LibreELEC Hades installer for Windows: "Restart into LibreELEC Hades".
// The firmware of a PC (UEFI) keeps a list of boot entries and a boot order, Windows first. When a drive with Hades is
// plugged in, most firmware lists it as an entry of its own (on the PC of the user, an ASUS: "UEFI: HIKSEMI, Partition
// 1"). This finds, among the entries that are in the boot order of the firmware already, the one whose device is the
// system partition of a Hades on a disk of this PC, known by the identifier that its partition table gives that
// partition (GPT), never by a drive letter; and sets BootNext to it: the firmware starts that entry at the next start
// only, and deletes BootNext when it does, so the start after that one is Windows again, as always. Nothing else of the
// firmware is written: no boot entry is made, changed, deleted or moved, and the boot order stays as it is. When the
// firmware does not list the drive, it says so and how to start it from the boot menu of the PC. A restart that comes back
// to Windows without Hades is said the next time this program is opened (Afterwards: a note next to the log, and the mark
// of the storage of that Hades, read only).
// It needs administrator rights, which Windows asks for every time, and the privilege to change the variables of the
// firmware, which an administrator has (it is turned on for this program only, and for this run only).
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Management;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using System.Windows.Forms;

namespace Hades.Installer
{
    static class FirmwareBoot
    {
        // the variables of the boot manager of UEFI (EFI_GLOBAL_VARIABLE)
        public const string Global = "{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}";
        // the switch of a shortcut on the desktop (and its Spanish name, as the other switches have one)
        public const string Switch = "--restart-into-hades";
        const string SwitchEs = "--reiniciar-en-hades";

        public static bool IsSwitch(string arg) { return arg == Switch || arg == SwitchEs; }

        // ---- what a boot entry says (EFI_LOAD_OPTION)

        // A partition named in the device path of an entry (the "hard drive" node of UEFI)
        public sealed class HardDrive
        {
            public uint Number;
            public ulong Start, Size;
            public byte Format;          // 1 MBR, 2 GPT
            public byte SignatureType;   // 1 the 32-bit signature of an MBR disk, 2 the GUID of a GPT partition
            public byte[] Signature = new byte[16];
            public Guid PartitionGuid { get { return SignatureType == 2 ? new Guid(Signature) : Guid.Empty; } }
        }

        public sealed class Entry
        {
            public int Number;
            public uint Attributes;
            public string Description = "";
            public string File = "";     // the file of its device path, "" when the firmware starts the default one
            public List<HardDrive> Partitions = new List<HardDrive>();
            public bool Active { get { return (Attributes & 1) != 0; } }
            public bool BootCategory { get { return (Attributes & 0x1F00) == 0; } }
            public string Name { get { return "Boot" + Number.ToString("X4"); } }
            public override string ToString() { return Name + " \"" + Description + "\""; }
        }

        static string Ucs2(byte[] data, ref int at, int end, out bool ended)
        {
            var sb = new StringBuilder();
            ended = false;
            while (at + 1 < end)
            {
                int c = data[at] | data[at + 1] << 8;
                at += 2;
                if (c == 0) { ended = true; break; }
                sb.Append(c < 32 || c == 127 ? '?' : (char)c);
            }
            return sb.ToString();
        }

        // An entry from the bytes of its variable Boot####, or null when they do not hold together: a description
        // without its end, a device path longer than what is there, a node shorter than its own header.
        public static Entry Parse(int number, byte[] data)
        {
            if (data == null || data.Length < 8) return null;
            var e = new Entry();
            e.Number = number;
            e.Attributes = BitConverter.ToUInt32(data, 0);
            int pathLength = BitConverter.ToUInt16(data, 4);
            int i = 6;
            bool ended;
            e.Description = Ucs2(data, ref i, data.Length, out ended);
            if (!ended) return null;
            int last = i + pathLength; // (the end of the device path, not in it)
            if (pathLength < 4 || last > data.Length) return null;
            bool previousFile = false;
            while (i + 4 <= last)
            {
                int type = data[i], sub = data[i + 1], length = data[i + 2] | data[i + 3] << 8;
                if (length < 4 || i + length > last) return null;
                if (type == 0x7F && sub == 0xFF) break;
                if (type == 4 && sub == 1 && length == 42)
                {
                    var hd = new HardDrive();
                    hd.Number = BitConverter.ToUInt32(data, i + 4);
                    hd.Start = BitConverter.ToUInt64(data, i + 8);
                    hd.Size = BitConverter.ToUInt64(data, i + 16);
                    Buffer.BlockCopy(data, i + 24, hd.Signature, 0, 16);
                    hd.Format = data[i + 40];
                    hd.SignatureType = data[i + 41];
                    e.Partitions.Add(hd);
                }
                if (type == 4 && sub == 4)
                {
                    // (two file nodes in a row are one path)
                    int at = i + 4;
                    bool unused;
                    string part = Ucs2(data, ref at, i + length, out unused);
                    e.File = previousFile ? e.File + part : part;
                    previousFile = true;
                }
                else previousFile = false;
                i += length;
            }
            return e;
        }

        // A variable made of 16-bit numbers (BootOrder, BootCurrent, BootNext), or null
        public static List<int> Numbers(byte[] data)
        {
            if (data == null || data.Length == 0 || data.Length % 2 != 0) return null;
            var list = new List<int>();
            for (int i = 0; i < data.Length; i += 2) list.Add(data[i] | data[i + 1] << 8);
            return list;
        }

        // ---- what is looked for

        // The system partition of a Hades on a disk of this PC (a GPT disk: the images of Hades are)
        public sealed class HadesDisk
        {
            public int Disk;
            public string Name = "";
            public long Size;
            public string Bus = "";
            // how the texts name it: "HIKSEMI HS-USB-SYNC C PRO (117 GB, USB)"
            public string Shown { get { return Name + " (" + Words.Size(Size) + ", " + Bus + ")"; } }
            public int Partition;
            public long Offset;
            public Guid PartitionGuid;
            // where its storage partition starts (the one after the system partition, ext4), for StorageMark
            public long StorageOffset = -1;
        }

        public static bool Matches(HardDrive hd, HadesDisk h)
        {
            return hd.SignatureType == 2 && h.PartitionGuid != Guid.Empty && hd.PartitionGuid == h.PartitionGuid;
        }

        // What the firmware has: its boot order, the entry that this start of Windows came from, and the entries of
        // the boot order (null: there, but broken)
        public sealed class Firmware
        {
            public List<int> Order;
            public int Current = -1;
            public int Next = -1;
            public Dictionary<int, Entry> Entries = new Dictionary<int, Entry>();
        }

        public sealed class Found
        {
            public Entry Entry;
            public HadesDisk Hades;
        }

        // The entries of the boot order whose device is the system partition of a Hades, in the order of the firmware;
        // the ones that are turned off in the firmware (not active) go to "off". Only boot entries count (not the
        // applications that a firmware may list), and only entries that are in the boot order.
        public static List<Found> Find(Firmware fw, List<HadesDisk> hades, List<Found> off)
        {
            var found = new List<Found>();
            if (fw == null || fw.Order == null || hades == null) return found;
            var seen = new List<int>();
            foreach (int n in fw.Order)
            {
                Entry e;
                if (seen.Contains(n) || !fw.Entries.TryGetValue(n, out e) || e == null || !e.BootCategory) continue;
                seen.Add(n);
                HadesDisk match = null;
                foreach (HardDrive hd in e.Partitions)
                    foreach (HadesDisk h in hades)
                        if (match == null && Matches(hd, h)) match = h;
                if (match == null) continue;
                var f = new Found();
                f.Entry = e;
                f.Hades = match;
                if (e.Active) found.Add(f);
                else if (off != null) off.Add(f);
            }
            return found;
        }

        public enum Outcome { Ready, NotUefi, CannotRead, NoHades, NotListed, TurnedOff }

        // What to do, from what was found: nothing here asks Windows anything (the self-test runs it)
        public static Outcome Decide(bool uefi, Firmware fw, List<HadesDisk> hades, out Found chosen, out List<Found> all)
        {
            chosen = null;
            all = new List<Found>();
            if (!uefi) return Outcome.NotUefi;
            if (fw == null || fw.Order == null) return Outcome.CannotRead;
            if (hades == null || hades.Count == 0) return Outcome.NoHades;
            var off = new List<Found>();
            all = Find(fw, hades, off);
            if (all.Count > 0)
            {
                chosen = all[0];
                return Outcome.Ready;
            }
            if (off.Count > 0)
            {
                chosen = off[0];
                return Outcome.TurnedOff;
            }
            return Outcome.NotListed;
        }

        // The key of the boot menu, by the maker of the PC (or of its board), for the texts; null when not known.
        // laptop: the PC says that it is a portable one (the makers of boards and of laptops differ in it).
        public static string MenuKey(string maker, bool laptop)
        {
            string m = (maker ?? "").Trim().ToLowerInvariant();
            if (m.Length == 0) return null;
            if (m.Contains("asus")) return laptop ? "Esc" : "F8";
            if (m.Contains("micro-star") || m == "msi" || m.StartsWith("msi ")) return "F11";
            if (m.Contains("gigabyte")) return "F12";
            if (m.Contains("asrock")) return "F11";
            if (m.Contains("dell")) return "F12";
            if (m.Contains("hewlett") || m == "hp" || m.StartsWith("hp ")) return "F9";
            if (m.Contains("lenovo")) return "F12";
            if (m.Contains("acer")) return "F12";
            if (m.Contains("intel")) return "F10";
            return null;
        }

        // ---- the firmware of this PC (administrator)

        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern uint GetFirmwareEnvironmentVariableExW(string name, string guid, byte[] buffer, uint size, out uint attributes);

        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern bool SetFirmwareEnvironmentVariableExW(string name, string guid, byte[] value, uint size, uint attributes);

        [StructLayout(LayoutKind.Sequential)]
        struct Luid { public uint Low; public int High; }

        [StructLayout(LayoutKind.Sequential)]
        struct TokenPrivileges { public uint Count; public Luid Luid; public uint Attributes; }

        [DllImport("advapi32.dll", SetLastError = true)]
        static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);

        [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern bool LookupPrivilegeValue(string system, string name, out Luid luid);

        [DllImport("advapi32.dll", SetLastError = true)]
        static extern bool AdjustTokenPrivileges(IntPtr token, bool disableAll, ref TokenPrivileges state, uint length, IntPtr previous,
                                                 IntPtr returned);

        [DllImport("kernel32.dll")]
        static extern IntPtr GetCurrentProcess();

        [DllImport("kernel32.dll")]
        static extern bool CloseHandle(IntPtr handle);

        [DllImport("user32.dll", SetLastError = true)]
        static extern bool ExitWindowsEx(uint flags, uint reason);

        const int ErrorEnvvarNotFound = 203, ErrorInsufficientBuffer = 122, ErrorNotAllAssigned = 1300;

        // A privilege of this process turned on, or the error of Windows
        static int Privilege(string name)
        {
            IntPtr token;
            if (!OpenProcessToken(GetCurrentProcess(), 0x0020 | 0x0008 /* adjust, query */, out token)) return Marshal.GetLastWin32Error();
            try
            {
                var tp = new TokenPrivileges();
                tp.Count = 1;
                tp.Attributes = 2; // enabled
                if (!LookupPrivilegeValue(null, name, out tp.Luid)) return Marshal.GetLastWin32Error();
                if (!AdjustTokenPrivileges(token, false, ref tp, 0, IntPtr.Zero, IntPtr.Zero)) return Marshal.GetLastWin32Error();
                int error = Marshal.GetLastWin32Error();
                return error == ErrorNotAllAssigned ? error : 0;
            }
            finally { CloseHandle(token); }
        }

        // A variable of the firmware, null when it is not there; throws when it cannot be read
        static byte[] ReadVariable(string name)
        {
            foreach (int size in new[] { 4096, 65536 })
            {
                var buffer = new byte[size];
                uint attributes;
                uint got = GetFirmwareEnvironmentVariableExW(name, Global, buffer, (uint)size, out attributes);
                if (got > 0)
                {
                    var data = new byte[got];
                    Buffer.BlockCopy(buffer, 0, data, 0, (int)got);
                    return data;
                }
                int error = Marshal.GetLastWin32Error();
                if (error == ErrorEnvvarNotFound) return null;
                if (error != ErrorInsufficientBuffer) throw new Win32Exception(error);
            }
            throw new Win32Exception(ErrorInsufficientBuffer);
        }

        // What the firmware of this PC has, or null with the reason (in the words of Windows) in "why"
        public static Firmware ReadFirmware(out string why)
        {
            why = null;
            try
            {
                int p = Privilege("SeSystemEnvironmentPrivilege");
                if (p != 0) throw new Win32Exception(p);
                var fw = new Firmware();
                fw.Order = Numbers(ReadVariable("BootOrder"));
                if (fw.Order == null)
                {
                    why = "no BootOrder";
                    return null;
                }
                List<int> current = Numbers(ReadVariable("BootCurrent")), next = Numbers(ReadVariable("BootNext"));
                if (current != null && current.Count == 1) fw.Current = current[0];
                if (next != null && next.Count == 1) fw.Next = next[0];
                foreach (int n in fw.Order)
                    if (!fw.Entries.ContainsKey(n)) fw.Entries[n] = Parse(n, ReadVariable("Boot" + n.ToString("X4")));
                return fw;
            }
            catch (Win32Exception e)
            {
                why = e.Message + " (" + e.NativeErrorCode + ")";
                return null;
            }
        }

        // The disks of this PC with Hades on them, each by the identifier of its system partition. Only disks that the
        // installer would offer for Hades are looked at (read, as the window does): never the disk of Windows, nor one in the
        // list of protected disks of this PC.
        public static List<HadesDisk> HadesDisks()
        {
            var found = new List<HadesDisk>();
            Keep all = Disks.Keeping(null), windows = new Keep();
            windows.Windows = all.Windows;
            windows.WindowsDisks.AddRange(all.WindowsDisks);
            List<string> guarded = Disks.Protected();
            foreach (DiskInfo d in Disks.List())
            {
                string why = Disks.Classify(d, d.Removable ? Place.Usb : Place.Internal, 0, windows, guarded);
                if (why != null)
                {
                    Log.Line("restart into Hades: disk " + d.Number + " not looked at: " + why);
                    continue;
                }
                PartitionInfo system, storage;
                if (d.PartitionStyle != 2 || !Disks.FindHades(d, out system, out storage)) continue;
                var h = new HadesDisk();
                h.Disk = d.Number;
                h.Name = d.ShownName;
                h.Size = d.Size;
                h.Bus = d.BusName;
                h.Partition = system.Number;
                h.Offset = system.Offset;
                h.StorageOffset = storage.Offset;
                h.PartitionGuid = PartitionGuid(d.Number, system.Offset);
                if (h.PartitionGuid != Guid.Empty) found.Add(h);
                else Log.Line("restart into Hades: disk " + d.Number + " has Hades, but Windows gives no identifier of its partition");
            }
            return found;
        }

        // The GUID that the partition table gives the partition that starts there (Windows reads it from the disk)
        static Guid PartitionGuid(int disk, long offset)
        {
            try
            {
                using (var search = new ManagementObjectSearcher(@"\\.\root\Microsoft\Windows\Storage",
                                                                 "SELECT Offset, Guid FROM MSFT_Partition WHERE DiskNumber = " + disk))
                    foreach (ManagementObject p in search.Get())
                        if (Convert.ToInt64(p["Offset"] ?? -1) == offset && p["Guid"] != null)
                            return new Guid(Convert.ToString(p["Guid"]));
            }
            catch (Exception e) { Log.Line("restart into Hades: partition of disk " + disk + ": " + e.Message); }
            return Guid.Empty;
        }

        // BootNext = number, read back: true when the firmware gives it back
        static bool SetNext(int number, out string why)
        {
            why = null;
            try
            {
                int p = Privilege("SeSystemEnvironmentPrivilege");
                if (p != 0) throw new Win32Exception(p);
                var value = new[] { (byte)(number & 0xFF), (byte)(number >> 8) };
                // non-volatile, and seen by the boot manager and by the system, as the firmware keeps it
                if (!SetFirmwareEnvironmentVariableExW("BootNext", Global, value, 2, 7)) throw new Win32Exception(Marshal.GetLastWin32Error());
                List<int> back = Numbers(ReadVariable("BootNext"));
                if (back != null && back.Count == 1 && back[0] == number) return true;
                why = "BootNext is not what was written";
                return false;
            }
            catch (Win32Exception e)
            {
                why = e.Message + " (" + e.NativeErrorCode + ")";
                return false;
            }
        }

        // BootNext taken away again (when Windows does not restart after all): a variable of one start, which goes
        static void ClearNext()
        {
            try
            {
                if (Privilege("SeSystemEnvironmentPrivilege") == 0 && SetFirmwareEnvironmentVariableExW("BootNext", Global, null, 0, 7))
                    Log.Line("restart into Hades: BootNext taken away again");
            }
            catch (Exception e) { Log.Line("restart into Hades: BootNext not taken away: " + e.Message); }
        }

        static bool Restart(out string why)
        {
            why = null;
            int p = Privilege("SeShutdownPrivilege");
            // a restart that Windows plans, which lets the programs close as they do at any restart
            if (p == 0 && ExitWindowsEx(0x02 /* reboot */, 0x80000000 /* planned */)) return true;
            why = new Win32Exception(p != 0 ? p : Marshal.GetLastWin32Error()).Message;
            return false;
        }

        // The maker of this PC and whether it is a portable one (for the key of its boot menu)
        static void Maker(out string maker, out bool laptop)
        {
            maker = "";
            laptop = false;
            try
            {
                using (var search = new ManagementObjectSearcher("SELECT Manufacturer, PCSystemType FROM Win32_ComputerSystem"))
                    foreach (ManagementObject o in search.Get())
                    {
                        maker = Convert.ToString(o["Manufacturer"] ?? "");
                        laptop = Convert.ToInt32(o["PCSystemType"] ?? 0) == 2;
                    }
                // a PC that a person built: the maker of the board says the key
                if (MenuKey(maker, laptop) == null)
                    using (var search = new ManagementObjectSearcher("SELECT Manufacturer FROM Win32_BaseBoard"))
                        foreach (ManagementObject o in search.Get()) maker = Convert.ToString(o["Manufacturer"] ?? "");
            }
            catch (Exception) { }
        }

        // ---- the texts (made here, so that the self-test and the screenshots show them as they are said)

        static string KeyText(string key)
        {
            string keys = L.T("Common keys: ASUS F8 (laptops Esc), MSI F11, Gigabyte F12, ASRock F11, Dell F12, HP F9, Lenovo F12, Acer F12, " +
                              "Intel NUC F10. The manual of the PC says it for sure.",
                              "Teclas habituales: ASUS F8 (portátiles Esc), MSI F11, Gigabyte F12, ASRock F11, Dell F12, HP F9, Lenovo F12, " +
                              "Acer F12, Intel NUC F10. El manual del PC lo dice con seguridad.");
            if (key == null)
                return L.T("Restart the PC and, as soon as its logo shows, press the key of its boot menu; then choose the drive " +
                           "with LibreELEC Hades. ", "Reinicia el PC y, en cuanto salga su logotipo, pulsa la tecla de su menú de " +
                           "arranque; después elige la unidad con LibreELEC Hades. ") + keys;
            return L.T("Restart the PC and, as soon as its logo shows, press " + key + " (the key of the boot menu of this PC); then " +
                       "choose the drive with LibreELEC Hades. ", "Reinicia el PC y, en cuanto salga su logotipo, pulsa " + key +
                       " (la tecla del menú de arranque de este PC); después elige la unidad con LibreELEC Hades. ") + keys;
        }

        public static string Title { get { return L.T("Restart into LibreELEC Hades", "Reiniciar en LibreELEC Hades"); } }

        // What the window says for an outcome. why: what Windows said, for CannotRead.
        public static string Text(Outcome outcome, Found chosen, List<Found> all, string key, string why, bool shortcutRun)
        {
            switch (outcome)
            {
                case Outcome.Ready:
                    {
                        var sb = new StringBuilder();
                        sb.Append(L.T("The PC restarts and starts LibreELEC Hades from:\r\n", "El PC se reinicia y arranca LibreELEC Hades desde:\r\n"));
                        sb.Append("    ").Append(chosen.Hades.Shown).Append("\r\n");
                        sb.Append(L.T("    entry “", "    entrada «")).Append(chosen.Entry.Description).Append(L.T("” of the boot menu of the PC\r\n\r\n",
                                                                                                                   "» del menú de arranque del PC\r\n\r\n"));
                        if (all != null && all.Count > 1)
                            sb.Append(L.T("More than one drive has LibreELEC Hades: the one that comes first in the boot order of the PC is " +
                                          "used. Unplug the other one to use that one instead.\r\n\r\n",
                                          "Hay más de una unidad con LibreELEC Hades: se usa la primera en el orden de arranque del PC. " +
                                          "Desconecta la otra para usar esa.\r\n\r\n"));
                        sb.Append(L.T("Only for that start: the next time the PC starts, Windows starts as always. Nothing else of the PC is " +
                                      "changed.\r\n\r\n", "Solo para ese arranque: la próxima vez que el PC arranque, arrancará Windows como " +
                                      "siempre. No se cambia nada más del PC.\r\n\r\n"));
                        sb.Append(L.T("Save your work first: Windows closes your programs to restart. If it does not restart, nothing is " +
                                      "left set.", "Guarda antes tu trabajo: Windows cierra tus programas para reiniciar. Si no se reinicia, " +
                                      "no queda nada cambiado."));
                        return sb.ToString();
                    }
                case Outcome.NotUefi:
                    return L.T("This PC starts Windows in the old way (BIOS, not UEFI), so Windows cannot choose what it starts next.\r\n\r\n",
                               "Este PC arranca Windows a la manera antigua (BIOS, no UEFI), así que Windows no puede elegir qué arranca " +
                               "la próxima vez.\r\n\r\n") + KeyText(key);
                case Outcome.CannotRead:
                    return L.T("Windows did not let this program read the boot settings of the PC" + (why != null ? " (" + why + ")" : "") +
                               ". Nothing was changed.\r\n\r\n", "Windows no ha dejado que este programa lea la configuración de " +
                               "arranque del PC" + (why != null ? " (" + why + ")" : "") + ". No se ha cambiado nada.\r\n\r\n") + KeyText(key);
                case Outcome.NoHades:
                    return L.T("No drive with LibreELEC Hades is connected to this PC. Plug in the drive with LibreELEC Hades and try " +
                               "again.", "No hay ninguna unidad con LibreELEC Hades conectada a este PC. Conecta la unidad con LibreELEC " +
                               "Hades y vuelve a intentarlo.");
                case Outcome.TurnedOff:
                    return L.T("The boot menu of the PC has the drive with LibreELEC Hades (" + chosen.Hades.Shown + ", entry “" +
                               chosen.Entry.Description + "”), but it is turned off in the settings of the PC (its BIOS). Nothing was " +
                               "changed: this program does not change those settings.\r\n\r\n",
                               "El menú de arranque del PC tiene la unidad con LibreELEC Hades (" + chosen.Hades.Shown + ", entrada «" +
                               chosen.Entry.Description + "»), pero está desactivada en la configuración del PC (su BIOS). No se ha " +
                               "cambiado nada: este programa no cambia esa configuración.\r\n\r\n") + KeyText(key);
                default:
                    return L.T("The PC does not list the drive with LibreELEC Hades in its boot menu right now. Many PCs list a USB " +
                               "drive only if it was plugged in when the PC started, and an update of the BIOS can clear the list: " +
                               "leave the drive plugged in, restart Windows once, and try again from here. Nothing was changed.\r\n\r\n",
                               "El PC no tiene ahora la unidad con LibreELEC Hades en su menú de arranque. Muchos PC solo incluyen una " +
                               "unidad USB si estaba conectada cuando arrancaron, y una actualización de la BIOS puede vaciar la lista: " +
                               "deja la unidad conectada, reinicia Windows una vez y vuelve a intentarlo desde aquí. No se ha cambiado " +
                               "nada.\r\n\r\n") + KeyText(key);
            }
        }

        // ---- after a restart into Hades: did Hades start?
        // A restart into Hades can come back to Windows without Hades: the firmware did not find the drive at that start
        // (seen on the PC of the user on 2026-12-02: the firmware listed the SSD before the restart and not after it, and
        // Windows saw the SSD only 20 s after it had started), it went on to the next entry (a drive that it cannot start,
        // Secure Boot), or Hades stopped before it started. Nothing of Windows runs at that start to see it, and this
        // program never makes itself start with Windows. So the restart is noted next to the log, with the mark of the
        // storage partition of that Hades as it was then (StorageMark: the parts of its ext4 superblock that every mount
        // changes); and the next time this program is opened (its window or its shortcut) after Windows has started again,
        // the mark is read again: the same mark means that nothing mounted that storage since, so Hades did not start,
        // and this program says so, once, with what the firmware shows now and the key of the boot menu of the PC. A
        // changed mark (Hades started, whatever came after it) says nothing. Nothing is written to the firmware or to
        // the drive for this: the mark is read, the note is a file of this program.

        public const string AttemptName = "LibreELEC-Hades-Installer.restart.txt";
        const string AttemptFormat = "hades-installer-restart-1";
        const string UtcFormat = "yyyy-MM-dd'T'HH:mm:ss'Z'";
        // a note whose drive is not seen again within this many days is dropped without a word
        static readonly TimeSpan AttemptKeep = TimeSpan.FromDays(14);

        // What was set before a restart into Hades
        public sealed class Attempt
        {
            public DateTime Utc;           // when the restart was asked for
            public int Entry;              // the entry that BootNext named
            public string Description = "";
            public Guid PartitionGuid;     // the system partition of that Hades
            public string Drive = "";      // how the texts name the drive
            public string Mark = "";       // StorageMark of its storage then ("" when it could not be read)
        }

        // The parts of an ext4 superblock (the 1024 bytes at 1024 of the partition) that a mount or a write changes: the
        // times of the last mount and write, the count of mounts and its limit, the state, the time of the last check, the
        // kilobytes written, and the high bytes of the times; as hexadecimal (30 bytes, MarkLength digits). null when it is not an
        // ext superblock.
        public const int MarkLength = 60;

        public static string Mark(byte[] superblock)
        {
            if (superblock == null || superblock.Length < 1024 || superblock[0x38] != 0x53 || superblock[0x39] != 0xEF) return null;
            var sb = new StringBuilder();
            foreach (int[] range in new[] { new[] { 0x2C, 0x38 }, new[] { 0x3A, 0x3C }, new[] { 0x40, 0x44 }, new[] { 0x178, 0x180 },
                                            new[] { 0x274, 0x278 } })
                for (int i = range[0]; i < range[1]; ++i) sb.Append(superblock[i].ToString("x2"));
            return sb.ToString();
        }

        // StorageMark of the storage partition at offset of a disk, read only; null when it cannot be read
        static string StorageMark(int disk, long offset)
        {
            if (offset < 0) return null;
            try
            {
                // (4096 bytes from the start of the partition: whole sectors of any disk)
                var first = new byte[4096];
                using (FileStream f = Native.OpenDisk(disk, false))
                {
                    f.Seek(offset, SeekOrigin.Begin);
                    int at = 0, read;
                    while (at < first.Length && (read = f.Read(first, at, first.Length - at)) > 0) at += read;
                    if (at != first.Length) return null;
                }
                var superblock = new byte[1024];
                Buffer.BlockCopy(first, 1024, superblock, 0, 1024);
                return Mark(superblock);
            }
            catch (Exception e)
            {
                Log.Line("restart into Hades: storage of disk " + disk + " not read: " + e.Message);
                return null;
            }
        }

        // The note as its file holds it; null when there is none or it is not one
        public static Attempt ParseAttempt(string text)
        {
            if (text == null || text.Length > 4096) return null;
            var a = new Attempt();
            var seen = new List<string>();
            string[] lines = text.Replace("\r", "").Split('\n');
            if (lines.Length < 1 || lines[0] != AttemptFormat) return null;
            for (int i = 1; i < lines.Length; ++i)
            {
                if (lines[i].Length == 0) continue;
                int eq = lines[i].IndexOf('=');
                if (eq <= 0) return null;
                string k = lines[i].Substring(0, eq), v = lines[i].Substring(eq + 1);
                if (seen.Contains(k)) return null;
                seen.Add(k);
                try
                {
                    if (k == "utc") a.Utc = DateTime.ParseExact(v, UtcFormat, System.Globalization.CultureInfo.InvariantCulture,
                                                                System.Globalization.DateTimeStyles.AdjustToUniversal |
                                                                System.Globalization.DateTimeStyles.AssumeUniversal);
                    else if (k == "entry") a.Entry = int.Parse(v, System.Globalization.NumberStyles.HexNumber);
                    else if (k == "description") a.Description = v;
                    else if (k == "partition") a.PartitionGuid = new Guid(v);
                    else if (k == "drive") a.Drive = v;
                    else if (k == "mark") a.Mark = v;
                    else return null;
                }
                catch (Exception) { return null; }
            }
            if (seen.Count != 6 || a.Entry < 0 || a.Entry > 0xFFFF || a.PartitionGuid == Guid.Empty ||
                (a.Mark.Length != 0 && (a.Mark.Length != MarkLength || !System.Text.RegularExpressions.Regex.IsMatch(a.Mark, "^[0-9a-f]+$"))))
                return null;
            return a;
        }

        public static string AttemptText(Attempt a)
        {
            // (one line each: what a description or a name could carry of line ends is taken out)
            Func<string, string> one = s => (s ?? "").Replace('\r', ' ').Replace('\n', ' ');
            return AttemptFormat + "\n" + "utc=" + a.Utc.ToUniversalTime().ToString(UtcFormat, System.Globalization.CultureInfo.InvariantCulture) +
                   "\nentry=" + a.Entry.ToString("X4") + "\ndescription=" + one(a.Description) + "\npartition=" + a.PartitionGuid.ToString("D") +
                   "\ndrive=" + one(a.Drive) + "\nmark=" + (a.Mark ?? "") + "\n";
        }

        public enum After { None, NotYet, Started, NotFound, Unknown, Gone, Passed, Pending }

        // What became of the restart of note a, from what is seen now: bootUtc, when this start of Windows began; fw, what the
        // firmware lists now (null: not read); markNow, the mark of the storage of that Hades now (null: its drive is not
        // connected, or its storage could not be read). Nothing here asks Windows anything (the self-test runs it).
        //   None      no note;
        //   NotYet    Windows has not started again since the note (the restart did not happen yet): the note stays;
        //   Started   the storage was mounted since: Hades started (whatever came after it); nothing is said;
        //   NotFound  the drive is not seen now: the note stays (until AttemptKeep), as nothing can be told;
        //   Unknown   no mark was read then: nothing can be told, nothing is said;
        //   Gone      Hades did not start, and the firmware no longer lists the entry: it did not find the drive at that start;
        //   Passed    Hades did not start, and the firmware still lists the entry: it went on to Windows;
        //   Pending   Hades did not start, and BootNext still names the entry: the firmware did not use it.
        public static After Judge(Attempt a, DateTime bootUtc, DateTime nowUtc, Firmware fw, string markNow)
        {
            if (a == null) return After.None;
            if (bootUtc <= a.Utc) return After.NotYet;
            if (a.Mark.Length == 0) return After.Unknown;
            if (markNow == null) return nowUtc - a.Utc > AttemptKeep ? After.Unknown : After.NotFound;
            if (markNow != a.Mark) return After.Started;
            if (fw != null && fw.Next == a.Entry) return After.Pending;
            if (fw != null && fw.Order != null)
            {
                Entry e;
                bool listed = fw.Order.Contains(a.Entry) && fw.Entries.TryGetValue(a.Entry, out e) && e != null &&
                              e.Partitions.Exists(hd => hd.SignatureType == 2 && hd.PartitionGuid == a.PartitionGuid);
                if (!listed) return After.Gone;
            }
            return After.Passed;
        }

        // What is said for a judgement that says Hades did not start; null for the others
        public static string AfterText(After after, Attempt a, string key, bool secureBoot)
        {
            if (after != After.Gone && after != After.Passed && after != After.Pending) return null;
            string when = a.Utc.ToLocalTime().ToString("yyyy-MM-dd HH:mm", System.Globalization.CultureInfo.InvariantCulture);
            var sb = new StringBuilder();
            sb.Append(L.T("The last time the PC was restarted into LibreELEC Hades from here (" + when + "), it started Windows again: " +
                          "LibreELEC Hades did not start from " + a.Drive + ".\r\n\r\n",
                          "La última vez que el PC se reinició en LibreELEC Hades desde aquí (" + when + "), volvió a arrancar Windows: " +
                          "LibreELEC Hades no arrancó desde " + a.Drive + ".\r\n\r\n"));
            if (after == After.Gone)
                sb.Append(L.T("When the PC started, it did not find that drive: its boot menu no longer lists it (entry “" + a.Description +
                              "”). Some USB drives are not ready in time when the PC starts. Restart into LibreELEC Hades from here again; " +
                              "if it happens again, use the boot menu of the PC.\r\n\r\n",
                              "Cuando el PC arrancó, no encontró esa unidad: su menú de arranque ya no la incluye (entrada «" + a.Description +
                              "»). Algunas unidades USB no están listas a tiempo cuando el PC arranca. Vuelve a reiniciar en LibreELEC Hades " +
                              "desde aquí; si vuelve a pasar, usa el menú de arranque del PC.\r\n\r\n"));
            else if (after == After.Pending)
                sb.Append(L.T("The PC did not use what was set: it still has LibreELEC Hades (entry “" + a.Description + "”) for its next " +
                              "start, so the next restart may start it.\r\n\r\n",
                              "El PC no usó lo que se le indicó: sigue teniendo LibreELEC Hades (entrada «" + a.Description + "») para su " +
                              "próximo arranque, así que el próximo reinicio puede arrancarlo.\r\n\r\n"));
            else
            {
                sb.Append(L.T("The PC still lists the drive (entry “" + a.Description + "”), but it went on to Windows: it could not start " +
                              "the drive, or LibreELEC Hades stopped before it had started.",
                              "El PC sigue teniendo la unidad (entrada «" + a.Description + "»), pero siguió con Windows: no pudo arrancar " +
                              "la unidad, o LibreELEC Hades se detuvo antes de llegar a arrancar."));
                if (secureBoot)
                    sb.Append(L.T(" Secure Boot is on in this PC: the PC starts LibreELEC Hades with it only when it was installed with " +
                                  "Secure Boot for this PC.", " Secure Boot está activado en este PC: el PC solo arranca LibreELEC Hades " +
                                  "con él cuando se instaló con Secure Boot para este PC."));
                sb.Append("\r\n\r\n");
            }
            return sb.ToString() + KeyText(key);
        }

        [DllImport("kernel32.dll")]
        static extern ulong GetTickCount64();

        static string AttemptPath()
        {
            string folder = Log.Folder;
            return folder == null ? null : Path.Combine(folder, AttemptName);
        }

        // The note of a restart into Hades, kept next to the log (once BootNext is set, before Windows restarts)
        static void NoteAttempt(Found chosen)
        {
            string path = AttemptPath();
            if (path == null) return;
            var a = new Attempt();
            a.Utc = DateTime.UtcNow;
            a.Entry = chosen.Entry.Number;
            a.Description = chosen.Entry.Description;
            a.PartitionGuid = chosen.Hades.PartitionGuid;
            a.Drive = chosen.Hades.Shown;
            a.Mark = StorageMark(chosen.Hades.Disk, chosen.Hades.StorageOffset) ?? "";
            try
            {
                File.WriteAllText(path, AttemptText(a), new UTF8Encoding(false));
                Log.Line("restart into Hades: noted in " + path + (a.Mark.Length == 0 ? " (the storage of the drive was not read: " +
                         "whether Hades starts will not be told)" : ""));
            }
            catch (Exception e) { Log.Line("restart into Hades: not noted: " + e.Message); }
        }

        static void ForgetAttempt(string path)
        {
            try { File.Delete(path); }
            catch (Exception e) { Log.Line("restart into Hades: note not removed: " + e.Message); }
        }

        // Once Log is open, in the window and from the shortcut: a note of a restart into Hades is judged (Judge), what it
        // came to is logged, and when Hades did not start it is said, once. The note goes, unless nothing can be told yet.
        public static void Afterwards(IWin32Window owner)
        {
            string path = AttemptPath();
            if (path == null || !File.Exists(path)) return;
            Attempt a;
            try { a = ParseAttempt(File.ReadAllText(path, Encoding.UTF8)); }
            catch (Exception e)
            {
                Log.Line("restart into Hades: note not read: " + e.Message);
                return;
            }
            if (a == null)
            {
                Log.Line("restart into Hades: " + path + " is not a note of this program: removed");
                ForgetAttempt(path);
                return;
            }
            DateTime now = DateTime.UtcNow, boot = now - TimeSpan.FromMilliseconds(GetTickCount64());
            string why;
            Firmware fw = Native.Uefi ? ReadFirmware(out why) : null;
            string markNow = null;
            try
            {
                foreach (HadesDisk h in HadesDisks())
                    if (h.PartitionGuid == a.PartitionGuid) markNow = StorageMark(h.Disk, h.StorageOffset);
            }
            catch (Exception e) { Log.Line("restart into Hades: disks not looked at: " + e.Message); }
            After after = Judge(a, boot, now, fw, markNow);
            Log.Line("restart into Hades: the restart of " + a.Utc.ToString(UtcFormat, System.Globalization.CultureInfo.InvariantCulture) +
                     " (Boot" + a.Entry.ToString("X4") + " \"" + a.Description + "\", " + a.Drive + ") came to: " + after +
                     (fw != null ? "; boot order now " + Order(fw.Order) + (fw.Next >= 0 ? ", BootNext " + fw.Next.ToString("X4") : "") : "") +
                     "; Windows started " + boot.ToString(UtcFormat, System.Globalization.CultureInfo.InvariantCulture) +
                     "; storage mark " + (markNow == null ? "not read" : markNow == a.Mark ? "the same" : "changed"));
            if (after == After.NotYet || after == After.NotFound) return;
            ForgetAttempt(path);
            string maker;
            bool laptop;
            Maker(out maker, out laptop);
            string text = AfterText(after, a, MenuKey(maker, laptop), Pc.SecureBoot == 1);
            if (text != null) Say(owner, text);
        }

        // ---- the shortcut on the desktop

        public static string ShortcutPath
        {
            get
            {
                return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
                                    L.T("Restart into LibreELEC Hades.lnk", "Reiniciar en LibreELEC Hades.lnk"));
            }
        }

        // whether the desktop has that shortcut already (it is only looked for: then no box offers to make it again)
        public static bool ShortcutMade { get { return File.Exists(ShortcutPath); } }

        // What a box for the shortcut says, in the window and in the question
        public static string ShortcutText(bool made)
        {
            return made ? L.T("The desktop has a shortcut for this already", "El escritorio ya tiene un acceso directo para esto")
                        : L.T("Also put a shortcut for this on the desktop", "Poner también un acceso directo en el escritorio");
        }

        [ComImport, Guid("00021401-0000-0000-C000-000000000046")]
        class ShellLink { }

        [ComImport, InterfaceType(ComInterfaceType.InterfaceIsIUnknown), Guid("000214F9-0000-0000-C000-000000000046")]
        interface IShellLinkW
        {
            void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder file, int size, IntPtr data, uint flags);
            void GetIDList(out IntPtr list);
            void SetIDList(IntPtr list);
            void GetDescription([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder name, int size);
            void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string name);
            void GetWorkingDirectory([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder dir, int size);
            void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string dir);
            void GetArguments([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder args, int size);
            void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string args);
            void GetHotkey(out short key);
            void SetHotkey(short key);
            void GetShowCmd(out int show);
            void SetShowCmd(int show);
            void GetIconLocation([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder path, int size, out int icon);
            void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string path, int icon);
            void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string path, uint reserved);
            void Resolve(IntPtr window, uint flags);
            void SetPath([MarshalAs(UnmanagedType.LPWStr)] string file);
        }

        // A shortcut that starts this program, where it is now, with the switch. true when it was written.
        public static bool MakeShortcut(string path, string program, out string why)
        {
            why = null;
            try
            {
                var link = (IShellLinkW)new ShellLink();
                link.SetPath(program);
                link.SetArguments(Switch);
                link.SetWorkingDirectory(Path.GetDirectoryName(program));
                link.SetDescription(L.T("Restarts the PC into LibreELEC Hades, once (asks for administrator rights)",
                                        "Reinicia el PC en LibreELEC Hades, una vez (pide permiso de administrador)"));
                link.SetIconLocation(program, 0);
                ((IPersistFile)link).Save(path, true);
                Marshal.ReleaseComObject(link);
                return File.Exists(path);
            }
            catch (Exception e)
            {
                why = e.Message;
                return false;
            }
        }

        // ---- the flow

        // From the window (owner) or from the shortcut (owner null): looks, asks, sets BootNext and restarts. shortcutWanted: the box
        // for a shortcut on the desktop starts ticked (the user ticked it in the window; it is off until then). The shortcut is made only
        // when the PC is restarted with that box ticked. Gives back what that box was left at (shortcutWanted when it was not offered).
        public static bool Ask(IWin32Window owner, bool shortcutRun, bool shortcutWanted = false)
        {
            string maker;
            bool laptop;
            Cursor.Current = Cursors.WaitCursor;
            Maker(out maker, out laptop);
            string key = MenuKey(maker, laptop);
            bool uefi = Native.Uefi;
            string why = null;
            Firmware fw = uefi ? ReadFirmware(out why) : null;
            List<HadesDisk> hades = null;
            if (fw != null)
                try { hades = HadesDisks(); }
                catch (Exception e) { why = e.Message; }
            Found chosen;
            List<Found> all;
            Outcome outcome = Decide(uefi, fw, hades, out chosen, out all);
            Cursor.Current = Cursors.Default;
            Log.Line("restart into Hades: maker \"" + maker + "\"" + (laptop ? " (portable)" : "") + ", UEFI " + uefi +
                     (fw != null ? ", boot order " + Order(fw.Order) + ", this start Boot" + (fw.Current >= 0 ? fw.Current.ToString("X4") : "?") +
                                   (fw.Next >= 0 ? ", BootNext " + fw.Next.ToString("X4") + " already" : "")
                                 : ", firmware not read" + (why != null ? " (" + why + ")" : "")) +
                     "; Hades on " + (hades == null ? "?" : hades.Count + " disk(s)" + Places(hades)) + "; " + outcome +
                     (chosen != null ? ": " + chosen.Entry : "") + (shortcutWanted ? "; the box for a shortcut was ticked in the window" : ""));
            if (fw != null)
                foreach (KeyValuePair<int, Entry> e in fw.Entries)
                    Log.Line("    Boot" + e.Key.ToString("X4") + (e.Value == null ? " (broken)" : " \"" + e.Value.Description + "\"" +
                             (e.Value.Active ? "" : " off") + (e.Value.BootCategory ? "" : " app") + Partitions(e.Value) +
                             (e.Value.File.Length > 0 ? " " + e.Value.File : "")));
            string text = Text(outcome, chosen, all, key, why, shortcutRun);
            using (var form = new RestartForm(text, outcome == Outcome.Ready, !shortcutRun && outcome == Outcome.Ready, shortcutWanted))
            {
                if (owner == null) form.StartPosition = FormStartPosition.CenterScreen;
                bool asked = form.ShowDialog(owner) == DialogResult.OK;
                if (form.OffersShortcut && form.ShortcutCanBeSet) shortcutWanted = form.ShortcutTicked;
                if (!asked || outcome != Outcome.Ready) return shortcutWanted;
                if (form.Shortcut)
                {
                    string where = ShortcutPath, failed;
                    bool made = MakeShortcut(where, Application.ExecutablePath, out failed);
                    Log.Line("restart into Hades: shortcut " + where + (made ? " made" : " not made: " + failed));
                }
                string notSet;
                if (!SetNext(chosen.Entry.Number, out notSet))
                {
                    Log.Line("restart into Hades: BootNext=" + chosen.Entry.Number.ToString("X4") + " not set: " + notSet);
                    Say(owner, L.T("The PC did not take it (" + notSet + "). Nothing was changed, and the PC is not restarted.\r\n\r\n",
                                   "El PC no lo ha aceptado (" + notSet + "). No se ha cambiado nada, y el PC no se reinicia.\r\n\r\n") +
                               KeyText(key));
                    return shortcutWanted;
                }
                Log.Line("restart into Hades: BootNext=" + chosen.Entry.Number.ToString("X4") + " set and read back; restarting");
                // (whether Hades starts is looked at the next time this program is opened: Afterwards)
                NoteAttempt(chosen);
                string notRestarted;
                if (!Restart(out notRestarted))
                {
                    ClearNext();
                    string noted = AttemptPath();
                    if (noted != null && File.Exists(noted)) ForgetAttempt(noted);
                    Log.Line("restart into Hades: Windows did not restart: " + notRestarted);
                    Say(owner, L.T("Windows did not restart (" + notRestarted + "). Nothing is left set: restart from here again when " +
                                   "you want.", "Windows no se ha reiniciado (" + notRestarted + "). No queda nada cambiado: vuelve a " +
                                   "reiniciar desde aquí cuando quieras."));
                }
            }
            return shortcutWanted;
        }

        static void Say(IWin32Window owner, string text)
        {
            using (var form = new RestartForm(text, false, false))
            {
                if (owner == null) form.StartPosition = FormStartPosition.CenterScreen;
                form.ShowDialog(owner);
            }
        }

        static string Order(List<int> order)
        {
            var sb = new StringBuilder();
            foreach (int n in order) sb.Append(sb.Length > 0 ? " " : "").Append(n.ToString("X4"));
            return sb.ToString();
        }

        static string Places(List<HadesDisk> hades)
        {
            var sb = new StringBuilder();
            foreach (HadesDisk h in hades)
                sb.Append(" [disk ").Append(h.Disk).Append(", partition ").Append(h.Partition).Append(' ').Append(h.PartitionGuid.ToString("B")).Append(']');
            return sb.ToString();
        }

        static string Partitions(Entry e)
        {
            var sb = new StringBuilder();
            foreach (HardDrive hd in e.Partitions)
                sb.Append(" HD(").Append(hd.Number).Append(',').Append(hd.SignatureType == 2 ? hd.PartitionGuid.ToString("B") : "MBR").Append(')');
            return sb.ToString();
        }

        // Started from the shortcut on the desktop: with administrator rights (Windows asks), the question, and the restart.
        public static int Run(string here)
        {
            if (!Pc.Elevated)
            {
                try
                {
                    var again = new ProcessStartInfo(Application.ExecutablePath, Switch);
                    again.UseShellExecute = true;
                    again.Verb = "runas";
                    Process.Start(again);
                }
                catch (Win32Exception)
                {
                    MessageBox.Show(L.T("Restarting into LibreELEC Hades needs the administrator permission that Windows has just asked for.",
                                        "Para reiniciar en LibreELEC Hades hace falta el permiso de administrador que Windows acaba de pedir."),
                                    Title, MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
                return 0;
            }
            Log.Open(here);
            if (!Ui.FixedScale) Ui.Scale = Ui.SystemScale();
            Ui.Apply();
            Afterwards(null);
            Ask(null, true);
            return 0;
        }

        // Read only (administrator): what the firmware lists and which entry starts which Hades, into <folder>\boot-entries.txt,
        // to compare with "bcdedit /enum firmware". Nothing is written to the firmware.
        public static int ListEntries(string directory)
        {
            Directory.CreateDirectory(directory);
            var sb = new StringBuilder();
            sb.AppendLine("UEFI: " + Native.Uefi + ", administrator: " + Pc.Elevated);
            string why = null;
            Firmware fw = Native.Uefi ? ReadFirmware(out why) : null;
            if (fw == null) sb.AppendLine("firmware not read" + (why != null ? ": " + why : ""));
            else
            {
                sb.AppendLine("BootOrder: " + Order(fw.Order) + "   BootCurrent: " + (fw.Current >= 0 ? fw.Current.ToString("X4") : "-") +
                              "   BootNext: " + (fw.Next >= 0 ? fw.Next.ToString("X4") : "-"));
                foreach (KeyValuePair<int, Entry> e in fw.Entries)
                    sb.AppendLine("Boot" + e.Key.ToString("X4") + (e.Value == null ? "  (broken)" : "  \"" + e.Value.Description + "\"" +
                                  (e.Value.Active ? "" : "  off") + (e.Value.BootCategory ? "" : "  application") + Partitions(e.Value) +
                                  (e.Value.File.Length > 0 ? "  " + e.Value.File : "")));
                List<HadesDisk> hades = HadesDisks();
                sb.AppendLine("Hades on" + (hades.Count == 0 ? " no disk" : Places(hades)));
                Found chosen;
                List<Found> all;
                Outcome o = Decide(true, fw, hades, out chosen, out all);
                sb.AppendLine("outcome: " + o + (chosen != null ? ", " + chosen.Entry + " on disk " + chosen.Hades.Disk : ""));
            }
            File.WriteAllText(Path.Combine(directory, "boot-entries.txt"), sb.ToString(), new UTF8Encoding(false));
            return 0;
        }
    }

    // The question before the restart, or what was found instead (then with one button)
    sealed class RestartForm : Form
    {
        readonly PillButton ok = new PillButton(), cancel = new PillButton();
        readonly Label what = new Label();
        readonly CheckBox shortcut = new ThemedCheck();
        readonly Label where = new Label();
        readonly Panel top = new Panel();
        readonly bool restarts, offers; // (what Visible says only once the form is on show)

        // ready: Windows restarts with the first button; offerShortcut: with the box for a shortcut on the desktop, which is off unless
        // shortcutWanted (ticked in the window)
        public RestartForm(string details, bool ready, bool offerShortcut, bool shortcutWanted = false)
        {
            Text = FirmwareBoot.Title;
            Font = Ui.F(13f);
            BackColor = Ui.Back;
            ForeColor = Ui.Text;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = false;
            ShowIcon = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoScaleMode = AutoScaleMode.None;
            int width = 600, inner = width - 48;
            int say = TextRenderer.MeasureText(details, Font, new Size(Ui.S(inner), 0), TextFormatFlags.WordBreak).Height;
            say = Math.Max(Ui.S(60), say + Ui.S(6));
            int y = Ui.S(56 + 18);
            top.SetBounds(0, 0, Ui.S(width), Ui.S(56));
            top.BackColor = Ui.Ink;
            top.Paint += PaintBanner;
            what.Text = details;
            what.ForeColor = Ui.Text;
            what.SetBounds(Ui.S(24), y, Ui.S(inner), say);
            y += say;
            restarts = ready;
            offers = offerShortcut;
            shortcut.Visible = offerShortcut;
            if (offerShortcut)
            {
                string folder = Path.GetDirectoryName(Application.ExecutablePath);
                // (off until the user ticks it; a shortcut that is there already shows ticked and cannot be set: nothing is made again)
                bool made = FirmwareBoot.ShortcutMade;
                shortcut.Text = FirmwareBoot.ShortcutText(made);
                shortcut.ForeColor = Ui.Text;
                shortcut.Checked = made || shortcutWanted;
                shortcut.Enabled = !made;
                shortcut.SetBounds(Ui.S(22), y + Ui.S(12), Ui.S(inner), Ui.S(26));
                y += Ui.S(12 + 26);
                where.Text = L.T("It opens this program from " + folder + ": keep that folder where it is.",
                                 "Abre este programa desde " + folder + ": deja esa carpeta donde está.");
                where.Font = Ui.F(12f);
                where.ForeColor = Ui.Soft;
                int tall = TextRenderer.MeasureText(where.Text, where.Font, new Size(Ui.S(inner - 30), 0), TextFormatFlags.WordBreak).Height;
                where.SetBounds(Ui.S(24 + 30), y, Ui.S(inner - 30), tall + Ui.S(4));
                y += tall + Ui.S(4);
            }
            where.Visible = offerShortcut;
            y += Ui.S(18);
            ClientSize = new Size(Ui.S(width), y + Ui.S(40 + 22));
            ok.Text = ready ? L.T("Restart now", "Reiniciar ahora") : L.T("OK", "Aceptar");
            ok.DialogResult = DialogResult.OK;
            ok.Font = Ui.F(14f, "semi");
            ok.BackColor = Ui.Primary;
            ok.ForeColor = Ui.PrimaryText;
            cancel.Text = L.T("Cancel", "Cancelar");
            cancel.DialogResult = DialogResult.Cancel;
            cancel.Font = Ui.F(14f);
            cancel.Outline = true;
            cancel.ForeColor = Ui.Text;
            cancel.Visible = ready;
            if (ready)
            {
                ok.SetBounds(Ui.S(width - 24 - 108 - 10 - 210), y, Ui.S(210), Ui.S(40));
                cancel.SetBounds(Ui.S(width - 24 - 108), y, Ui.S(108), Ui.S(40));
                // (a restart is not done with the Enter key)
                AcceptButton = cancel;
                CancelButton = cancel;
            }
            else
            {
                ok.SetBounds(Ui.S(width - 24 - 140), y, Ui.S(140), Ui.S(40));
                AcceptButton = ok;
                CancelButton = ok;
            }
            Controls.AddRange(new Control[] { what, shortcut, where, ok, cancel, top });
            if (ready) ActiveControl = cancel;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Ui.DarkTitleBar(Handle);
        }

        void PaintBanner(object sender, PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            Ui.DrawMark(g, Ui.Sf(36), top.Height / 2f, Ui.Sf(11), Ui.Disc, true, false);
            TextRenderer.DrawText(g, FirmwareBoot.Title, Ui.F(17f, "semi"), new Rectangle(Ui.S(64), 0, top.Width - Ui.S(80), top.Height), Color.White,
                                  TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPadding);
        }

        public bool Shortcut { get { return offers && shortcut.Enabled && shortcut.Checked; } }
        // what the box shows, and whether it can be set (for the boxes of the window, which say the same)
        public bool ShortcutTicked { get { return shortcut.Checked; } }
        public bool ShortcutCanBeSet { get { return shortcut.Enabled; } }

        // (for the tests)
        public string Said { get { return what.Text; } }
        public bool Restarts { get { return restarts; } }
        public bool EnterCancels { get { return AcceptButton == cancel && ActiveControl == cancel; } }
        public bool OffersShortcut { get { return offers; } }
    }
}
