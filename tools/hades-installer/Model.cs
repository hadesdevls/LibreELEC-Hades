// LibreELEC Hades installer for Windows: what it knows of the disks of the PC, and small helpers. (The languages of its
// texts are in Texts.cs.)
// Built with the C# compiler of the .NET Framework that Windows brings (build.ps1): C# 5 only.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

namespace Hades.Installer
{
    sealed class VolumeInfo
    {
        public char Letter;
        public string Label = "";
        public string FileSystem = "";
        public long Size;
        public long Used;
        public bool Ready;
    }

    sealed class PartitionInfo
    {
        public int Number;
        public long Offset;
        public long Size;
        public string GptType = ""; // "{guid}", lower case; empty on an MBR disk
        public char Letter;
        public long End { get { return Offset + Size; } }
    }

    // A stretch of a disk that a volume is on.
    sealed class Extent
    {
        public int Disk;
        public long Offset;
        public long Length;
    }

    // What must never be erased, and where it is: Windows, the files of the user, this program, the image
    // that is chosen and temporary files (Disks.Keeping). Each of them is known twice: by the drive letter
    // of its path, and by the place on a disk of the volume that it is really on, which is what counts when
    // the path does not say it (a folder that is a mount point or a junction, a SUBST letter).
    sealed class Keep
    {
        public List<char> Letters = new List<char>();
        public List<Extent> Extents = new List<Extent>();
        // Windows itself. Its disk is not used in any way, whatever Windows says of that disk.
        public char Windows;
        public List<int> WindowsDisks = new List<int>();
    }

    sealed class DiskInfo
    {
        public int Number;
        public string Name = ""; // as Windows gives it: it says which disk this is, so it is in no language
        public string Serial = "";
        public string UniqueId = "";
        public string Location = "";
        public long Size;
        public int BusType;
        public bool IsBoot, IsSystem, IsOffline, IsReadOnly;
        public int PartitionStyle; // 0: none (raw), 1: MBR, 2: GPT
        // Where Windows opens the disk itself (MSFT_Disk.Path, "\\?\..."): it names this disk, while its number is only the one
        // that it has now and can pass to another disk (DiskPin)
        public string Path = "";
        // The bytes of a sector as Windows addresses the disk (MSFT_Disk.LogicalSectorSize: 512, also for a disk that is
        // 4096 bytes inside; 4096 for a 4Kn disk); 0: Windows does not say (a card reader with no card in it)
        public int LogicalSector;
        // What identifies its partition table: the GUID of a GPT disk or the signature of an MBR disk (Disks.TableId)
        public string TableId = "";
        public List<PartitionInfo> Partitions = new List<PartitionInfo>();
        public List<VolumeInfo> Volumes = new List<VolumeInfo>();
        public string Excluded; // why it is not offered; null when it is
        public string Kept;     // where on it something is that must not be erased (Disks.Kept): "D:", or "" for a
                                // volume without a letter; null: nowhere
        public bool HasHades;   // a system partition of Hades is on it

        public bool SameAs(DiskInfo other)
        {
            return other != null && Number == other.Number && UniqueId == other.UniqueId && Serial == other.Serial &&
                   Size == other.Size && BusType == other.BusType && Name == other.Name && Path == other.Path;
        }

        // Its partition table as it was when it was listed: the same style, identifier and partitions (where each starts, how
        // long it is and its type), and so the disk that the person saw when they chose it. (Not in SameAs: erasing a disk
        // changes its table, not which disk it is.)
        public bool SameTable(DiskInfo other)
        {
            if (other == null || PartitionStyle != other.PartitionStyle || TableId != other.TableId ||
                Partitions.Count != other.Partitions.Count)
                return false;
            for (int i = 0; i < Partitions.Count; ++i)
            {
                PartitionInfo a = Partitions[i], b = other.Partitions[i];
                if (a.Number != b.Number || a.Offset != b.Offset || a.Size != b.Size || a.GptType != b.GptType) return false;
            }
            return true;
        }

        public string BusName
        {
            get
            {
                switch (BusType)
                {
                    case 7: return "USB";
                    case 12: return L.T("SD card");
                    case 13: return L.T("MMC card");
                    case 17: return "NVMe";
                    case 11: return "SATA";
                    case 3: return "ATA";
                    case 8: return "RAID";
                    case 10: return "SAS";
                    case 15: return L.T("virtual disk");
                    default: return "bus " + BusType;
                }
            }
        }

        public bool Removable { get { return BusType == 7 || BusType == 12 || BusType == 13; } }
        public bool Fixed { get { return BusType == 17 || BusType == 11 || BusType == 3 || BusType == 10 || BusType == 8; } }
        public bool Virtual { get { return BusType == 15; } }

        public long UsedBytes
        {
            get { long n = 0; foreach (VolumeInfo v in Volumes) n += v.Used; return n; }
        }

        // The name to show: a disk that Windows gives no name is called by its number
        public string ShownName { get { return Name.Length > 0 ? Name : L.F("Drive {0}", Number); } }

        public string Title { get { return ShownName + " (" + Words.Size(Size) + ")"; } }

        public string Detail
        {
            get
            {
                // (a list of what is known of it, each item whole)
                var items = new List<string> { BusName };
                if (HasHades) items.Add(L.T("has LibreELEC Hades"));
                if (Volumes.Count == 0)
                    items.Add(Partitions.Count == 0 ? L.T("empty (no partitions)")
                                                    : L.T("no drive letter in Windows"));
                foreach (VolumeInfo v in Volumes)
                    items.Add(v.Label.Length > 0
                                  ? v.Ready ? L.F("{0}: \"{1}\" {2} used", v.Letter, v.Label, Words.Size(v.Used))
                                            : L.F("{0}: \"{1}\"", v.Letter, v.Label)
                                  : v.Ready ? L.F("{0}: {1} used", v.Letter, Words.Size(v.Used))
                                            : v.Letter + ":");
                return L.List(items.ToArray());
            }
        }
    }

    static class Words
    {
        // "29 GB", "1.0 GB", "512 MB"; with the decimal comma of the languages that write one, and their own units
        public static string Size(long bytes)
        {
            CultureInfo numbers = L.Numbers;
            double gb = bytes / 1073741824.0;
            if (gb >= 10) return L.F("{0} GB", Math.Round(gb).ToString("0", numbers));
            if (gb >= 1) return L.F("{0} GB", gb.ToString("0.0", numbers));
            return L.F("{0} MB", Math.Round(bytes / 1048576.0).ToString("0", numbers));
        }

        public static string Hex(byte[] hash)
        {
            var sb = new StringBuilder(hash.Length * 2);
            foreach (byte b in hash) sb.Append(b.ToString("x2"));
            return sb.ToString();
        }
    }

    static class Log
    {
        static string path;
        static readonly object gate = new object();

        public static void Open(string directory)
        {
            try
            {
                path = Path.Combine(directory, "LibreELEC-Hades-Installer.log");
                File.AppendAllText(path, "");
            }
            catch (Exception)
            {
                path = Path.Combine(Path.GetTempPath(), "LibreELEC-Hades-Installer.log");
            }
        }

        // the folder of the log, once it is open (null before): notes of this program go next to it
        public static string Folder { get { return path == null ? null : Path.GetDirectoryName(path); } }

        // the log itself, once it is open (null before), for a sentence that says that the log says why
        public static string Where { get { return path; } }

        public static void Line(string text)
        {
            if (path == null) return;
            lock (gate)
            {
                try { File.AppendAllText(path, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + "  " + text + "\r\n"); }
                catch (Exception) { }
            }
        }
    }
}
