// LibreELEC Hades installer for Windows: the disks of the PC through the storage management of Windows (what
// Get-Disk, Resize-Partition and New-Partition use), and raw access to a disk or to one partition.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Management;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace Hades.Installer
{
    enum Place { Usb, Internal }

    static class Disks
    {
        const string Scope = @"\\.\root\Microsoft\Windows\Storage";
        public const string EfiType = "{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}";
        public const string LinuxType = "{0fc63daf-8483-4772-8e79-3d69d8477de4}";
        public const string BasicType = "{ebd0a0a2-b9e5-4433-87c0-68b6b72699c7}";
        // The reserved partition that Windows makes on a GPT disk: it holds no data
        public const string ReservedType = "{e3c9e316-0b5c-4db8-817d-f92df00215ae}";
        // The volume label of the system partition of a Hades image (DISTRO_BOOTLABEL; its serial number
        // changes with every build)
        public const string HadesLabel = "LIBREELEC";

        // Tests only: a virtual disk (a .vhd attached to Windows) counts as an internal one.
#pragma warning disable 649 // (set only by the tests, which the published program does not carry: there it stays false)
        public static bool AllowVirtual;
#pragma warning restore 649

        public static List<DiskInfo> List()
        {
            var parts = new Dictionary<int, List<PartitionInfo>>();
            using (var search = new ManagementObjectSearcher(Scope, "SELECT * FROM MSFT_Partition"))
            {
                foreach (ManagementObject p in search.Get())
                {
                    var part = new PartitionInfo();
                    int disk = Convert.ToInt32(p["DiskNumber"]);
                    part.Number = Convert.ToInt32(p["PartitionNumber"]);
                    part.Offset = Convert.ToInt64(p["Offset"] ?? 0);
                    part.Size = Convert.ToInt64(p["Size"] ?? 0);
                    part.GptType = Clean(p["GptType"]).ToLowerInvariant();
                    char letter = p["DriveLetter"] == null ? '\0' : Convert.ToChar(p["DriveLetter"]);
                    part.Letter = letter >= 'A' && letter <= 'Z' ? letter : '\0';
                    if (!parts.ContainsKey(disk)) parts[disk] = new List<PartitionInfo>();
                    parts[disk].Add(part);
                }
            }
            var result = new List<DiskInfo>();
            using (var search = new ManagementObjectSearcher(Scope, "SELECT * FROM MSFT_Disk"))
            {
                foreach (ManagementObject d in search.Get())
                {
                    var disk = new DiskInfo();
                    disk.Number = Convert.ToInt32(d["Number"]);
                    disk.Name = Clean(d["FriendlyName"]);
                    if (disk.Name.Length == 0) disk.Name = Clean(d["Model"]); // (with neither, DiskInfo.ShownName)
                    disk.Serial = Clean(d["SerialNumber"]);
                    Log.Drive(disk.Serial);
                    disk.UniqueId = Clean(d["UniqueId"]);
                    disk.Location = Clean(d["Location"]);
                    disk.Size = Convert.ToInt64(d["Size"] ?? 0);
                    disk.BusType = Convert.ToInt32(d["BusType"] ?? 0);
                    disk.IsBoot = Convert.ToBoolean(d["IsBoot"] ?? false);
                    disk.IsSystem = Convert.ToBoolean(d["IsSystem"] ?? false);
                    disk.IsOffline = Convert.ToBoolean(d["IsOffline"] ?? false);
                    disk.IsReadOnly = Convert.ToBoolean(d["IsReadOnly"] ?? false);
                    disk.PartitionStyle = Convert.ToInt32(d["PartitionStyle"] ?? 0);
                    disk.Path = Clean(Property(d, "Path"));
                    disk.LogicalSector = Convert.ToInt32(Property(d, "LogicalSectorSize") ?? 0);
                    disk.TableId = TableId(disk.PartitionStyle, Clean(Property(d, "Guid")), Property(d, "Signature"));
                    List<PartitionInfo> own;
                    if (parts.TryGetValue(disk.Number, out own))
                    {
                        own.Sort(delegate(PartitionInfo a, PartitionInfo b) { return a.Offset.CompareTo(b.Offset); });
                        disk.Partitions = own;
                        foreach (PartitionInfo p in own)
                            if (p.Letter != '\0') disk.Volumes.Add(Volume(p.Letter));
                    }
                    result.Add(disk);
                }
            }
            result.Sort(delegate(DiskInfo a, DiskInfo b) { return a.Number.CompareTo(b.Number); });
            return result;
        }

        static string Clean(object value)
        {
            return value == null ? "" : Convert.ToString(value).Trim();
        }

        // A property that Windows may not have for that object (null then)
        static object Property(ManagementBaseObject o, string name)
        {
            try { return o[name]; }
            catch (ManagementException) { return null; }
        }

        // What identifies a partition table, as Windows gives it (MSFT_Disk) and as the disk itself does (DiskPin): the GUID of a
        // GPT disk, in lower case and without braces; the signature of an MBR disk, in hexadecimal; "" for a disk without one.
        public static string TableId(int style, string guid, object signature)
        {
            if (style == 2) return (guid ?? "").Trim('{', '}').ToLowerInvariant();
            if (style == 1) return unchecked((uint)Convert.ToInt64(signature ?? 0)).ToString("x8");
            return "";
        }

        public static VolumeInfo Volume(char letter)
        {
            var v = new VolumeInfo();
            v.Letter = letter;
            try
            {
                var info = new DriveInfo(letter.ToString());
                if (info.IsReady)
                {
                    v.Ready = true;
                    v.Label = info.VolumeLabel ?? "";
                    v.FileSystem = info.DriveFormat ?? "";
                    v.Size = info.TotalSize;
                    v.Used = info.TotalSize - info.TotalFreeSpace;
                }
            }
            catch (Exception) { }
            return v;
        }

        // What must never be erased: Windows, the files of the user, this program, the image, temporary
        // files. Each by the drive letter of its path and by where on a disk its volume really is
        // (Native.Extents), which is what counts when the path does not say it. A disk that has one of them
        // is never erased whole: a USB drive, which can only be used whole, is not offered; an internal
        // disk is offered to make room on it, which erases nothing, to update the Hades it has and to take
        // it off again. The disk of Windows itself is not used in any way.
        public static Keep Keeping(string imagePath)
        {
            var keep = new Keep();
            // (the first of them is Windows itself)
            string[] paths = { Environment.SystemDirectory, Application.ExecutablePath, imagePath, Path.GetTempPath(),
                               Environment.GetFolderPath(Environment.SpecialFolder.UserProfile) };
            for (int i = 0; i < paths.Length; ++i)
            {
                string p = paths[i];
                if (string.IsNullOrEmpty(p)) continue;
                if (p.Length >= 2 && p[1] == ':')
                {
                    char c = char.ToUpperInvariant(p[0]);
                    if (!keep.Letters.Contains(c)) keep.Letters.Add(c);
                    if (i == 0) keep.Windows = c;
                }
                foreach (Extent e in Native.Extents(p))
                {
                    keep.Extents.Add(e);
                    if (i == 0 && !keep.WindowsDisks.Contains(e.Disk)) keep.WindowsDisks.Add(e.Disk);
                }
            }
            return keep;
        }

        // Serial numbers that the owner of this PC never wants offered: one per line in
        // %ProgramData%\Hades\discos-protegidos.txt or in a file of that name next to the program. The same
        // files under their English name, protected-disks.txt, are read too: what any of them lists is kept.
        public static List<string> Protected()
        {
            var list = new List<string>();
            string common = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), "Hades");
            string here = Path.GetDirectoryName(Application.ExecutablePath);
            string[] files = {
                Path.Combine(common, "discos-protegidos.txt"), Path.Combine(common, "protected-disks.txt"),
                Path.Combine(here, "discos-protegidos.txt"), Path.Combine(here, "protected-disks.txt") };
            foreach (string f in files)
            {
                try
                {
                    if (!File.Exists(f)) continue;
                    foreach (string line in File.ReadAllLines(f))
                    {
                        string t = line.Trim();
                        if (t.Length > 0 && !t.StartsWith("#")) list.Add(t.ToUpperInvariant());
                    }
                }
                catch (Exception) { }
            }
            return list;
        }

        // Whether something that must be kept (see Keeping) is on a partition of a disk.
        public static bool KeptOn(DiskInfo d, PartitionInfo p, Keep keep)
        {
            if (p.Letter != '\0' && keep.Letters.Contains(p.Letter)) return true;
            foreach (Extent e in keep.Extents)
                if (e.Disk == d.Number && e.Offset < p.End && p.Offset < e.Offset + e.Length) return true;
            return false;
        }

        // Where on the disk something is that must not be erased: the letter of its volume ("D:"), "" when
        // that volume has no letter, or null when nothing of the kind is on the disk.
        public static string Kept(DiskInfo d, Keep keep)
        {
            string found = null;
            foreach (PartitionInfo p in d.Partitions)
            {
                if (!KeptOn(d, p, keep)) continue;
                if (p.Letter != '\0') return p.Letter + ":";
                found = "";
            }
            foreach (VolumeInfo v in d.Volumes)
                if (keep.Letters.Contains(v.Letter)) return v.Letter + ":";
            // (a volume that Windows does not list as a partition of the disk)
            foreach (Extent e in keep.Extents)
                if (e.Disk == d.Number) found = "";
            return found;
        }

        // (a sentence of its own, as every reason why a disk is not offered)
        public static string KeptReason(string where)
        {
            return where.Length > 0
                ? L.F("It holds Windows, your user files, this program or the Hades image ({0}).", where)
                : L.T("It holds Windows, your user files, this program or the Hades image, on a volume without a drive letter.");
        }

        // Whether Windows itself is on the disk: by the letter of its folder, and by where that folder is.
        static bool HoldsWindows(DiskInfo d, Keep keep)
        {
            if (keep.WindowsDisks.Contains(d.Number)) return true;
            if (keep.Windows == '\0') return false;
            foreach (PartitionInfo p in d.Partitions) if (p.Letter == keep.Windows) return true;
            foreach (VolumeInfo v in d.Volumes) if (v.Letter == keep.Windows) return true;
            return false;
        }

        // Why a disk is not offered as a destination, or null: a sentence of its own. An internal
        // disk that is offered may still be one that cannot be used whole: see Refusal().
        public static string Classify(DiskInfo d, Place place, long imageSize, Keep keep, ICollection<string> guarded)
        {
            if (d.IsBoot || d.IsSystem) return L.T("It is the disk that Windows starts from.");
            // (... should Windows not say so of the disk that it is on)
            if (HoldsWindows(d, keep)) return L.T("Windows is on it.");
            // a USB drive can only be used whole
            string kept = Kept(d, keep);
            if (place == Place.Usb && kept != null) return KeptReason(kept);
            if (guarded != null && d.Serial.Length > 0 && guarded.Contains(d.Serial.ToUpperInvariant()))
                return L.T("It is on the list of protected disks of this PC.");
            if (place == Place.Usb)
            {
                if (!d.Removable && !(AllowVirtual && d.Virtual)) return L.F("It is not connected by USB ({0}).", d.BusName);
            }
            else if (!(d.Fixed || (AllowVirtual && d.Virtual)))
                return d.Removable ? L.T("It is connected by USB: choose “USB”.")
                                   : L.F("It is not an internal disk of a kind that this program knows ({0}).", d.BusName);
            if (d.IsReadOnly) return L.T("It is write-protected.");
            if (d.IsOffline) return L.T("It is offline in Windows.");
            if (imageSize > 0 && d.Size < imageSize)
                return L.F("It is smaller than the image ({0}).", Words.Size(imageSize));
            if (imageSize > 0 && !SectorsFit(d.LogicalSector)) return SectorsReason(d.LogicalSector);
            return null;
        }

        // Whether an image of LibreELEC Hades can be written to a disk with sectors of that many bytes as Windows addresses it
        // (0: Windows does not say; the disk itself is asked before anything is written: DiskPin). The image is made for
        // sectors of 512 bytes: its partition table is at byte 512, and on a disk with sectors of 4096 bytes (4Kn) the
        // firmware looks for it at byte 4096, so it would not start, and an update could not find it. A disk that is
        // 4096 bytes inside but addressed in sectors of 512 (512e, most of them) is written as any other.
        public static bool SectorsFit(int bytes)
        {
            return bytes == 0 || bytes == Engine.SectorBytes;
        }

        // (a sentence of its own, as every reason why a disk is not offered)
        public static string SectorsReason(int bytes)
        {
            return L.F("It has sectors of {0} bytes, and LibreELEC Hades needs sectors of 512 bytes.", bytes);
        }

        // What is said when the disk itself says so, before anything is done to it (DiskPin.Take)
        public static string SectorsRefusal(int bytes)
        {
            return L.F("This drive has sectors of {0} bytes. LibreELEC Hades can only be written to a drive with sectors of 512 bytes. " +
                       "Nothing was written.", bytes);
        }

        // Why a disk may not be changed in the way that is meant, or null. What erases the whole disk is
        // also refused for a disk that holds something that must be kept; what erases nothing of what the
        // disk had (room next to its data, an update of its Hades, taking Hades off it) is not.
        public static string Refusal(DiskInfo d, Place place, long imageSize, Keep keep, ICollection<string> guarded, bool erases)
        {
            string why = Classify(d, place, imageSize, keep, guarded);
            if (why == null && erases)
            {
                string kept = Kept(d, keep);
                if (kept != null) why = KeptReason(kept);
            }
            return why;
        }

        // What to say when no disk is offered. A PC whose other internal disks are all left out (protected, or
        // holding Windows' files, this program or the image) has disks: saying that it has none would be false.
        public static string NothingToOffer(IEnumerable<DiskInfo> excluded, Place place)
        {
            int there = 0;
            foreach (DiskInfo d in excluded)
                if (place == Place.Usb ? d.Removable : (d.Fixed && !d.IsBoot && !d.IsSystem)) ++there;
            if (place == Place.Usb)
            {
                if (there == 0)
                    return L.T("Plug in a USB stick or a USB disk. The list updates by itself.");
                return there == 1
                    ? L.T("The USB drive that is plugged in cannot be used here: \"Don't see your drive?\" says why.")
                    : L.F("None of the {0} USB drives plugged in can be used here: \"Don't see your drive?\" says why.", there);
            }
            if (there == 0)
                return L.T("This PC has no internal disk other than the Windows one.");
            return there == 1
                ? L.T("This PC has one more internal disk, but it is not offered: \"Don't see your disk?\" says why.")
                : L.F("This PC has {0} more internal disks, but none of them is offered: \"Don't see your disk?\" says why.", there);
        }

        // ---- changes (administrator)

        static ManagementObject FindDisk(int number)
        {
            using (var search = new ManagementObjectSearcher(Scope, "SELECT * FROM MSFT_Disk WHERE Number = " + number))
                foreach (ManagementObject d in search.Get()) return d;
            throw new InvalidOperationException(L.T("The disk is no longer connected."));
        }

        static ManagementObject FindPartition(int disk, int number)
        {
            using (var search = new ManagementObjectSearcher(Scope, "SELECT * FROM MSFT_Partition WHERE DiskNumber = " + disk +
                                                                    " AND PartitionNumber = " + number))
                foreach (ManagementObject p in search.Get()) return p;
            throw new InvalidOperationException(L.T("The partition no longer exists."));
        }

        // The disk of a pin in the storage management of Windows: the one that has its number now, found between two questions to
        // the pin, and with its path (DiskPin). What it is asked to do then goes to that object, which names the disk by its path.
        static ManagementObject FindDisk(DiskPin pin)
        {
            pin.Check();
            ManagementObject d = FindDisk(pin.Number);
            try
            {
                pin.Owns(Clean(Property(d, "Path")));
                pin.Check();
                return d;
            }
            catch
            {
                d.Dispose();
                throw;
            }
        }

        // A partition of the disk of a pin, of that number, where it starts at offset (or the step is not taken: a number can
        // come to be that of another partition)
        static ManagementObject FindPartition(DiskPin pin, int number, long offset)
        {
            pin.Check();
            ManagementObject p = FindPartition(pin.Number, number);
            try
            {
                pin.Owns(Clean(Property(p, "DiskId")));
                long at = Convert.ToInt64(p["Offset"] ?? -1);
                if (at != offset)
                    throw new InvalidOperationException(L.F(
                        "Partition {0} is not where it was (it starts at {1}, not at {2}). It was not changed.", number, at, offset));
                pin.Check();
                return p;
            }
            catch
            {
                p.Dispose();
                throw;
            }
        }

        // failed: the sentence that says what Windows could not do (the code and what Windows said of it go after it)
        static void Check(ManagementBaseObject result, string failed)
        {
            uint code = Convert.ToUInt32(result["ReturnValue"]);
            if (code == 0) return;
            string detail = "";
            try
            {
                var status = result["ExtendedStatus"] as ManagementBaseObject;
                if (status != null && status["Message"] != null) detail = status["Message"].ToString();
            }
            catch (Exception) { }
            throw new InvalidOperationException(L.Sentences(failed, L.F("Error code: {0}.", code), detail));
        }

        // Removes every partition (what Clear-Disk -RemoveData -RemoveOEM does).
        public static void Clear(DiskPin pin)
        {
            using (ManagementObject d = FindDisk(pin))
            {
                if (Convert.ToInt32(d["PartitionStyle"] ?? 0) == 0) return; // nothing on it
                ManagementBaseObject p = d.GetMethodParameters("Clear");
                p["RemoveData"] = true;
                p["RemoveOEM"] = true;
                p["ZeroOutEntireDisk"] = false;
                Check(d.InvokeMethod("Clear", p, null), L.T("Windows could not delete the partitions of the disk."));
            }
        }

        public static void Refresh(int number)
        {
            try { using (ManagementObject d = FindDisk(number)) d.InvokeMethod("Refresh", null, null); }
            catch (Exception e) { Log.Line("refresh: " + e.Message); }
        }

        public static void InitializeGpt(DiskPin pin) { Initialize(pin, 2); }

        // (as Windows formats a removable drive: an MBR partition table, which an old TV reads too)
        public static void InitializeMbr(DiskPin pin) { Initialize(pin, 1); }

        static void Initialize(DiskPin pin, ushort style)
        {
            using (ManagementObject d = FindDisk(pin))
            {
                ManagementBaseObject p = d.GetMethodParameters("Initialize");
                p["PartitionStyle"] = style;
                Check(d.InvokeMethod("Initialize", p, null), L.T("Windows could not prepare the disk."));
            }
        }

        // The least and the most that a partition can be (Windows asks its file system).
        public static void SupportedSize(int disk, int partition, out long least, out long most)
        {
            using (ManagementObject p = FindPartition(disk, partition)) SupportedSize(p, out least, out most);
        }

        public static void SupportedSize(DiskPin pin, int partition, long offset, out long least, out long most)
        {
            using (ManagementObject p = FindPartition(pin, partition, offset)) SupportedSize(p, out least, out most);
        }

        static void SupportedSize(ManagementObject p, out long least, out long most)
        {
            ManagementBaseObject r = p.InvokeMethod("GetSupportedSize", null, null);
            Check(r, L.T("Windows could not work out how much the partition can be shrunk."));
            least = Convert.ToInt64(r["SizeMin"]);
            most = Convert.ToInt64(r["SizeMax"]);
        }

        public static void Resize(DiskPin pin, int partition, long offset, long size)
        {
            using (ManagementObject p = FindPartition(pin, partition, offset))
            {
                ManagementBaseObject a = p.GetMethodParameters("Resize");
                a["Size"] = (ulong)size;
                Check(p.InvokeMethod("Resize", a, null), L.T("Windows could not resize the partition."));
            }
        }

        // A new partition of the given type at the given place. Returns it as Windows made it.
        public static PartitionInfo Create(DiskPin pin, long offset, long size, string gptType)
        {
            using (ManagementObject d = FindDisk(pin))
            {
                ManagementBaseObject a = d.GetMethodParameters("CreatePartition");
                a["Size"] = (ulong)size;
                a["Offset"] = (ulong)offset;
                a["AssignDriveLetter"] = false;
                a["GptType"] = gptType;
                Check(d.InvokeMethod("CreatePartition", a, null), L.T("Windows could not create a partition."));
            }
            foreach (PartitionInfo p in pin.Now().Partitions)
                if (p.Offset == offset) return p;
            throw new InvalidOperationException(L.T("The new partition is not where it was asked for."));
        }

        // A partition is deleted by its number, and only when the one of that number starts where the one
        // that is meant does: a number can come to be that of another partition.
        public static void Delete(DiskPin pin, int partition, long offset)
        {
            using (ManagementObject p = FindPartition(pin, partition, offset))
                Check(p.InvokeMethod("DeleteObject", null, null), L.T("Windows could not delete the partition."));
        }

        // One volume over the whole disk, with a drive letter: a disk that Windows can use again. NTFS, or exFAT for a USB
        // drive (which TVs and other computers read too). mbr: the disk has an MBR partition table (InitializeMbr), where
        // the partition is of the kind that NTFS and exFAT have (7) and has no GPT type.
        // What is formatted is the partition that was created (where Windows says that it made it), on the disk of the pin, and
        // nothing else: never another volume of the disk that has that number.
        // raw: what is done with the partition before it is formatted, which can take hours; it has no letter until then, so that
        // Windows does not ask meanwhile to format it (null: nothing).
        public static char MakeDataVolume(DiskPin pin, string label, string fileSystem = "NTFS", bool mbr = false, Action<PartitionInfo> raw = null)
        {
            long made = -1;
            using (ManagementObject d = FindDisk(pin))
            {
                ManagementBaseObject a = d.GetMethodParameters("CreatePartition");
                a["UseMaximumSize"] = true;
                a["AssignDriveLetter"] = raw == null;
                if (mbr) a["MbrType"] = (ushort)7;
                else a["GptType"] = BasicType;
                ManagementBaseObject r = d.InvokeMethod("CreatePartition", a, null);
                Check(r, L.T("Windows could not create the data partition."));
                var created = Property(r, "CreatedPartition") as ManagementBaseObject;
                if (created != null) made = Convert.ToInt64(Property(created, "Offset") ?? -1L);
            }
            Operations.At("made");
            System.Threading.Thread.Sleep(1500);
            int count;
            if (raw != null)
            {
                PartitionInfo plain = DataPartition(pin.Now().Partitions, made, mbr, out count, false);
                if (plain == null) throw new InvalidOperationException(L.T("The data partition that was just created was not found."));
                raw(plain);
                using (ManagementObject part = FindPartition(pin, plain.Number, plain.Offset))
                {
                    ManagementBaseObject a = part.GetMethodParameters("AddAccessPath");
                    a["AssignDriveLetter"] = true;
                    Check(part.InvokeMethod("AddAccessPath", a, null), L.T("Windows could not create the data partition."));
                }
                System.Threading.Thread.Sleep(1500);
            }
            PartitionInfo data = DataPartition(pin.Now().Partitions, made, mbr, out count);
            Log.Line("data volume: made at " + made + "; " + count + " such partition(s) on the disk");
            if (data == null) throw new InvalidOperationException(L.T("The data partition that was just created was not found."));
            using (ManagementObject part = FindPartition(pin, data.Number, data.Offset))
            {
                foreach (ManagementObject volume in part.GetRelated("MSFT_Volume"))
                {
                    ManagementBaseObject f = volume.GetMethodParameters("Format");
                    f["FileSystem"] = fileSystem;
                    f["FileSystemLabel"] = label;
                    f["Full"] = false;
                    f["Force"] = true;
                    pin.Check();
                    Check(volume.InvokeMethod("Format", f, null), L.T("Windows could not format the data partition."));
                    return data.Letter;
                }
            }
            throw new InvalidOperationException(L.T("The data partition that was just created was not found."));
        }

        // The partition that MakeDataVolume made: of its kind and with a letter, where Windows said that it made it (made; -1:
        // Windows did not say), and the only one: null when there is none or more than one (count: how many there are).
        // lettered: false: it has no letter yet.
        internal static PartitionInfo DataPartition(List<PartitionInfo> partitions, long made, bool mbr, out int count, bool lettered = true)
        {
            PartitionInfo data = null;
            count = 0;
            foreach (PartitionInfo p in partitions)
            {
                if (lettered && p.Letter == '\0' || (mbr ? p.GptType.Length != 0 : p.GptType != BasicType)) continue;
                if (made >= 0 && p.Offset != made) continue;
                data = p;
                ++count;
            }
            return count == 1 ? data : null;
        }

        // 0: not encrypted, 1: encrypted or being encrypted, -1: not known
        public static int Encrypted(char letter)
        {
            try
            {
                using (var search = new ManagementObjectSearcher(@"\\.\root\CIMV2\Security\MicrosoftVolumeEncryption",
                                                                 "SELECT * FROM Win32_EncryptableVolume WHERE DriveLetter = '" + letter + ":'"))
                    foreach (ManagementObject v in search.Get())
                        return Convert.ToInt32(v["ConversionStatus"] ?? 0) == 0 ? 0 : 1;
            }
            catch (Exception) { }
            return -1;
        }

        // ---- Hades on a disk

        // Whether a partition starts with the FAT boot sector of the system partition of a Hades image.
        public static bool IsHadesSystem(int disk, PartitionInfo p)
        {
            if (p.Size < 512L * 1024 * 1024) return false;
            try
            {
                var sector = new byte[512];
                using (FileStream f = Native.OpenDisk(disk, false))
                {
                    f.Seek(p.Offset, SeekOrigin.Begin);
                    if (f.Read(sector, 0, 512) != 512) return false;
                }
                if (sector[510] != 0x55 || sector[511] != 0xAA) return false;
                // the volume label is at 71 in a FAT32 boot sector and at 43 in a FAT16 one
                string label32 = System.Text.Encoding.ASCII.GetString(sector, 71, 11).TrimEnd();
                string label16 = System.Text.Encoding.ASCII.GetString(sector, 43, 11).TrimEnd();
                return label32 == HadesLabel || label16 == HadesLabel;
            }
            catch (Exception) { return false; }
        }

        // The UUID of the file system on the storage partition of Hades (ext4), or of the LUKS2 that it is where a person encrypted it (Luks), or null.
        public static string StorageUuid(int disk, PartitionInfo storage)
        {
            byte[] start = StorageStart(disk, storage);
            return start == null ? null : Engine.Ext4Uuid(start) ?? Luks.Uuid(start);
        }

        // The label of the file system on the storage partition of Hades (ext4; "" where it has none; Luks.Name: encrypted), or null.
        public static string StorageLabel(int disk, PartitionInfo storage)
        {
            byte[] start = StorageStart(disk, storage);
            return start == null ? null : Luks.Is(start) ? Luks.Name : Engine.Ext4Label(start);
        }

        // The first 2048 bytes of a partition, read only, or null.
        static byte[] StorageStart(int disk, PartitionInfo storage)
        {
            try
            {
                var start = new byte[2048];
                using (FileStream f = Native.OpenDisk(disk, false))
                {
                    f.Seek(storage.Offset, SeekOrigin.Begin);
                    if (f.Read(start, 0, start.Length) != start.Length) return null;
                }
                return start;
            }
            catch (Exception) { return null; }
        }

        // Whether the system partition and the partition after it that FindHades found are one LibreELEC Hades, read only: the
        // storage holds an ext4 file system, or is encrypted, and the boot menus of the system partition start the system with it, by its UUID
        // (BootMenus.NameStorage). FindHades takes the first FAT labelled LIBREELEC that a Linux partition follows: one of
        // someone else's data after a FAT of that name is not taken off the disk. why: what was found, in English, for the log.
        public static bool OneHades(int disk, PartitionInfo system, PartitionInfo storage, out string why)
        {
            string uuid = StorageUuid(disk, storage);
            if (uuid == null)
            {
                why = "the partition after it holds no ext4 file system, nor an encrypted one";
                return false;
            }
            try
            {
                using (FileStream raw = Native.OpenDisk(disk, false))
                    return BootMenus.NameStorage(DiagFolder.Reader(new DiskSlice(raw, system.Offset, system.Size), system.Size),
                                                 system.Size, uuid, out why);
            }
            catch (Exception e)
            {
                why = "the system partition could not be read: " + e.Message;
                return false;
            }
        }

        // The serial number of the FAT of the system partition of Hades on a disk (Identity.SerialOf), or false.
        public static bool BootSerial(int disk, PartitionInfo system, out uint serial)
        {
            serial = 0;
            try
            {
                var boot = new byte[512];
                using (FileStream f = Native.OpenDisk(disk, false))
                {
                    f.Seek(system.Offset, SeekOrigin.Begin);
                    if (f.Read(boot, 0, boot.Length) != boot.Length) return false;
                }
                return Identity.SerialOf(boot, out serial);
            }
            catch (Exception) { return false; }
        }

        // The version that the Hades of a disk says it is, or null
        public static string VersionOn(DiskInfo d, PartitionInfo system)
        {
            try
            {
                using (FileStream f = DriveCheck.Open(d))
                {
                    string why;
                    Fat16 fat = Fat16.Open(DiagFolder.Reader(new DiskSlice(f, system.Offset, system.Size), system.Size), system.Size, out why);
                    return fat == null ? null : DriveCheck.VersionOf(fat, SbDir.List(fat.Root));
                }
            }
            catch (Exception) { return null; }
        }

        // Whether a version is older than another one, both as releases are named ("3.0.1", "1.0-rc2"); false where one of them is of another kind
        public static bool Older(string version, string than)
        {
            int[] a = Numbers(version), b = Numbers(than);
            if (a == null || b == null) return false;
            for (int i = 0; i < a.Length; ++i)
                if (a[i] != b[i]) return a[i] < b[i];
            return false;
        }

        static int[] Numbers(string version)
        {
            var m = System.Text.RegularExpressions.Regex.Match(version ?? "", @"^(\d{1,6})(?:\.(\d{1,6}))?(?:\.(\d{1,6}))?(?:\.(\d{1,6}))?(?:-rc(\d{1,6}))?$");
            if (!m.Success) return null;
            var n = new int[5];
            for (int i = 0; i < 5; ++i) n[i] = m.Groups[i + 1].Success ? int.Parse(m.Groups[i + 1].Value) : i < 4 ? 0 : int.MaxValue; // (a release goes after its rc)
            return n;
        }

        // Whether the Hades of a disk has its diagnostics turned on: the switch on its system partition
        // (Engine.ReadSwitch). False also when it cannot be read.
        public static bool DiagnosticsOn(int disk, PartitionInfo system)
        {
            try
            {
                // the first megabyte of the partition, in one read: the root directory of the FAT that an
                // image has ends well before that
                var start = new byte[1024 * 1024];
                using (FileStream f = Native.OpenDisk(disk, false))
                {
                    f.Seek(system.Offset, SeekOrigin.Begin);
                    if (f.Read(start, 0, start.Length) != start.Length) return false;
                }
                long at;
                return Engine.ReadSwitch(new MemoryStream(start), Math.Min(system.Size, start.Length), out at) == Engine.Switch.On;
            }
            catch (Exception) { return false; }
        }

        // The system partition of Hades on a disk and the storage partition right after it, or false.
        public static bool FindHades(DiskInfo d, out PartitionInfo system, out PartitionInfo storage)
        {
            system = storage = null;
            for (int i = 0; i + 1 < d.Partitions.Count; ++i)
            {
                PartitionInfo a = d.Partitions[i], b = d.Partitions[i + 1];
                if (b.GptType != LinuxType || b.Offset < a.End || b.Offset - a.End > 16L * 1024 * 1024) continue;
                if (!IsHadesSystem(d.Number, a)) continue;
                system = a;
                storage = b;
                return true;
            }
            return false;
        }

        // The disks of this PC that have Hades, among those that the installer would offer: never the disk of Windows nor a protected one,
        // but also one that holds this program or files of the user, as they are only read. what: who asks, for the log.
        public static List<DiskInfo> WithHades(string what)
        {
            var found = new List<DiskInfo>();
            Keep all = Keeping(null), windows = new Keep();
            windows.Windows = all.Windows;
            windows.WindowsDisks.AddRange(all.WindowsDisks);
            List<string> guarded = Protected();
            foreach (DiskInfo d in List())
            {
                string why = Classify(d, d.Removable ? Place.Usb : Place.Internal, 0, windows, guarded);
                if (why != null)
                {
                    Log.Line(what + ": disk " + d.Number + " not looked at: " + why);
                    continue;
                }
                PartitionInfo system, storage;
                if (d.PartitionStyle != 2 || !FindHades(d, out system, out storage)) continue;
                d.HasHades = true;
                d.Hades = system;
                found.Add(d);
            }
            return found;
        }

        // The partition of Hades, of its two, that something that must be kept is on, or null. It happens
        // with a disk that was written as a USB drive is and then put inside the PC: Windows gives its
        // system partition a letter, and the image or this program may have been copied to it. Such a
        // partition is neither written over nor deleted.
        public static PartitionInfo KeptOnHades(DiskInfo d, PartitionInfo system, PartitionInfo storage, Keep keep)
        {
            if (KeptOn(d, system, keep)) return system;
            if (KeptOn(d, storage, keep)) return storage;
            return null;
        }

        // Whether a disk has nothing but Hades: its two partitions and, at most, the reserved partition
        // that Windows puts on a disk, which holds no data. Only such a disk is erased when Hades is taken
        // off it: with any other partition on it, whatever its size and with or without a letter, only the
        // two of Hades go.
        public static bool OnlyHades(DiskInfo d, PartitionInfo system, PartitionInfo storage, Keep keep)
        {
            if (Kept(d, keep) != null) return false;
            foreach (PartitionInfo p in d.Partitions)
                if (p != system && p != storage && p.GptType != ReservedType) return false;
            return true;
        }

#if HADES_TESTS
        // Tests only: a drive letter for a partition that has none.
        public static void AddLetter(int disk, int partition, char letter)
        {
            using (ManagementObject p = FindPartition(disk, partition))
            {
                ManagementBaseObject a = p.GetMethodParameters("AddAccessPath");
                a["AccessPath"] = letter + ":";
                Check(p.InvokeMethod("AddAccessPath", a, null), "Windows could not give the partition a drive letter.");
            }
        }
#endif

        // --list: how the disks of this PC are classified, into a text file, in English, for whoever works on the program. Nothing
        // is read from the disks but what Windows says of them, and nothing is written but that file. image: the path of an image,
        // as if it had been chosen in the window (it is not opened).
        public static int ListToFile(string file, string image)
        {
            L.Language = "en";
            using (var w = new StreamWriter(file, false, new UTF8Encoding(false)))
            {
                Keep keep = Keeping(image);
                List<string> guarded = Protected();
                w.WriteLine("UEFI: " + Native.Uefi + "; Secure Boot: " + Pc.SecureBoot + "; administrator: " + Pc.Elevated +
                            "; letters that are not touched: " + new string(keep.Letters.ToArray()) + "; protected disks: " + guarded.Count);
                w.WriteLine("Windows (" + keep.Windows + ":) is on disk " + string.Join(", ", keep.WindowsDisks) +
                            "; what is kept is, by where its volumes are, on:");
                var told = new List<string>();
                foreach (Extent e in keep.Extents)
                {
                    string line = "   disk " + e.Disk + " at " + e.Offset + ", " + e.Length + " bytes";
                    if (!told.Contains(line)) { told.Add(line); w.WriteLine(line); }
                }
                foreach (string path in new[] { Application.ExecutablePath, image })
                {
                    if (path == null) continue;
                    var on = new List<string>();
                    foreach (Extent e in Native.Extents(path)) on.Add("disk " + e.Disk + " at " + e.Offset);
                    w.WriteLine("   " + path + ": " + (on.Count > 0 ? string.Join(", ", on) : "NOT KNOWN (only its letter counts)"));
                }
                foreach (DiskInfo d in List())
                {
                    w.WriteLine("disk " + d.Number + ": " + d.Title + "; " + d.Detail + "; partitions " + d.Partitions.Count +
                                "; style " + d.PartitionStyle);
                    w.WriteLine("   USB: " + (d.Size <= 0 ? "no medium" : Classify(d, Place.Usb, 1L << 30, keep, guarded) ?? "OFFERED"));
                    string inside = d.Size <= 0 ? "no medium" : Classify(d, Place.Internal, 1L << 30, keep, guarded);
                    string whole = Refusal(d, Place.Internal, 1L << 30, keep, guarded, true);
                    w.WriteLine("   internal: " + (inside ?? (whole == null ? "OFFERED" : "OFFERED TO MAKE ROOM ONLY (not whole: " + whole + ")")));
                }
            }
            return 0;
        }
    }

    static class Native
    {
        const uint GenericRead = 0x80000000, GenericWrite = 0x40000000;
        const uint ShareRead = 1, ShareWrite = 2, ShareDelete = 4, OpenExisting = 3, WriteThrough = 0x80000000;
        const uint BackupSemantics = 0x02000000; // (what opening a folder asks for)
        const uint FsctlLockVolume = 0x00090018, FsctlDismountVolume = 0x00090020, IoctlDiskGetPartitionInfoEx = 0x00070048;
        const uint FsctlAllowExtendedDasdIo = 0x00090083;
        const uint IoctlVolumeGetVolumeDiskExtents = 0x00560000;
        const uint IoctlStorageGetDeviceNumber = 0x002D1080, IoctlDiskGetDriveGeometryEx = 0x000700A0, IoctlDiskGetDriveLayoutEx = 0x00070050;
        const int FileDeviceDisk = 7;
        const int ErrorMoreData = 234, ErrorAccessDenied = 5;

        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern SafeFileHandle CreateFile(string name, uint access, uint share, IntPtr security, uint disposition,
                                               uint flags, IntPtr template);

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool DeviceIoControl(SafeFileHandle device, uint code, IntPtr input, uint inputSize, IntPtr output,
                                           uint outputSize, out uint returned, IntPtr overlapped);

        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern uint GetFinalPathNameByHandle(SafeFileHandle file, StringBuilder path, uint size, uint flags);

        [DllImport("kernel32.dll")]
        static extern bool SetThreadErrorMode(uint mode, out uint old);

        [DllImport("kernel32.dll")]
        static extern bool GetFirmwareType(out uint type);

        // Where the file or the folder of a path really is: the disk, and the place on it, of the volume
        // that holds it (more than one stretch when the volume spans disks). Windows is asked for the final
        // name of what the path opens, which names its volume whatever the path looks like: a folder that is
        // a mount point or a junction, a SUBST letter, a volume without a letter. Nothing is read from the
        // file, and no rights are needed. Empty when it cannot be known (a network path, a path that does
        // not exist): the drive letter of the path is then all there is.
        public static List<Extent> Extents(string path)
        {
            var found = new List<Extent>();
            uint mode = 0;
            bool quiet = false;
            try
            {
                // (a path on a drive with no medium in it, such as a card reader whose card was taken out: Windows
                // is told not to ask for the medium in a window)
                quiet = SetThreadErrorMode(1, out mode);
                string volume;
                using (SafeFileHandle file = CreateFile(path, 0, ShareRead | ShareWrite | ShareDelete, IntPtr.Zero, OpenExisting,
                                                        BackupSemantics, IntPtr.Zero))
                {
                    if (file.IsInvalid) return found;
                    var name = new StringBuilder(1024);
                    uint length = GetFinalPathNameByHandle(file, name, (uint)name.Capacity, 1 /* the volume by its GUID */);
                    if (length == 0 || length >= name.Capacity) return found;
                    volume = name.ToString();
                }
                // \\?\Volume{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}\folder\file: the volume is up to the brace
                int brace = volume.IndexOf('}');
                if (!volume.StartsWith(@"\\?\Volume{", StringComparison.OrdinalIgnoreCase) || brace < 0) return found;
                using (SafeFileHandle device = CreateFile(volume.Substring(0, brace + 1), 0, ShareRead | ShareWrite, IntPtr.Zero,
                                                          OpenExisting, 0, IntPtr.Zero))
                {
                    if (device.IsInvalid) return found;
                    // VOLUME_DISK_EXTENTS: a count, and from byte 8 on, 24 bytes for each stretch: the number of
                    // the disk, where the stretch starts on it and how long it is
                    int room = 64;
                    for (int attempt = 0; attempt < 2; ++attempt)
                    {
                        IntPtr buffer = Marshal.AllocHGlobal(8 + 24 * room);
                        try
                        {
                            Marshal.WriteInt32(buffer, 0, 0);
                            uint returned;
                            if (DeviceIoControl(device, IoctlVolumeGetVolumeDiskExtents, IntPtr.Zero, 0, buffer, (uint)(8 + 24 * room),
                                                out returned, IntPtr.Zero))
                            {
                                int count = Math.Min(Marshal.ReadInt32(buffer, 0), room);
                                for (int i = 0; i < count; ++i)
                                {
                                    var e = new Extent();
                                    e.Disk = Marshal.ReadInt32(buffer, 8 + 24 * i);
                                    e.Offset = Marshal.ReadInt64(buffer, 8 + 24 * i + 8);
                                    e.Length = Marshal.ReadInt64(buffer, 8 + 24 * i + 16);
                                    found.Add(e);
                                }
                                return found;
                            }
                            // more stretches than there was room for: Windows says how many, and it is asked
                            // again with room for all of them (what it wrote meanwhile is not used)
                            if (Marshal.GetLastWin32Error() != ErrorMoreData) return found;
                            int needed = Marshal.ReadInt32(buffer, 0);
                            if (needed <= room || needed > 4096) return found;
                            room = needed;
                        }
                        finally { Marshal.FreeHGlobal(buffer); }
                    }
                }
            }
            catch (Exception) { found.Clear(); }
            finally
            {
                uint ignored;
                try { if (quiet) SetThreadErrorMode(mode, out ignored); }
                catch (Exception) { }
            }
            return found;
        }

        static FileStream Open(string name, bool write)
        {
            SafeFileHandle handle = CreateFile(name, write ? GenericRead | GenericWrite : GenericRead, ShareRead | ShareWrite,
                                               IntPtr.Zero, OpenExisting, write ? WriteThrough : 0, IntPtr.Zero);
            if (handle.IsInvalid)
                throw new Win32Exception(Marshal.GetLastWin32Error());
            return new FileStream(handle, write ? FileAccess.ReadWrite : FileAccess.Read, 4096, false);
        }

        public static FileStream OpenDisk(int number, bool write)
        {
            return Open(@"\\.\PhysicalDrive" + number, write);
        }

        // A whole disk by the name that Windows gives the disk itself (DiskInfo.Path), not by its number (DiskPin)
        public static FileStream OpenDiskAt(string name, bool write)
        {
            return Open(name, write);
        }

        // A handle of a disk that only asks, with no right to read or to write it (DiskPin); null when it cannot be opened
        public static SafeFileHandle OpenToAsk(string name)
        {
            SafeFileHandle h = CreateFile(name, 0, ShareRead | ShareWrite, IntPtr.Zero, OpenExisting, 0, IntPtr.Zero);
            if (!h.IsInvalid) return h;
            h.Dispose();
            return null;
        }

        // The disk that a handle of a disk or of a partition is on now, as Windows numbers its disks, and the partition (0 for a
        // whole disk). false when it does not answer: the disk that it was opened on is gone, and a handle never comes to be one
        // of another disk, whatever number or name that disk gets.
        public static bool DeviceNumber(SafeFileHandle h, out int disk, out int partition)
        {
            disk = partition = -1;
            IntPtr b = Marshal.AllocHGlobal(12);
            try
            {
                uint returned;
                // STORAGE_DEVICE_NUMBER: the type of the device, the number of the disk, the number of the partition
                if (!DeviceIoControl(h, IoctlStorageGetDeviceNumber, IntPtr.Zero, 0, b, 12, out returned, IntPtr.Zero) || returned < 12 ||
                    Marshal.ReadInt32(b, 0) != FileDeviceDisk)
                    return false;
                disk = Marshal.ReadInt32(b, 4);
                partition = Marshal.ReadInt32(b, 8);
                return true;
            }
            finally { Marshal.FreeHGlobal(b); }
        }

        // The bytes of a sector as the disk itself is addressed (512 also for a disk that is 4096 bytes inside), or 0 when it
        // does not say
        public static int SectorBytes(SafeFileHandle h)
        {
            IntPtr b = Marshal.AllocHGlobal(256);
            try
            {
                uint returned;
                // DISK_GEOMETRY_EX: DISK_GEOMETRY (cylinders 8, media type 4, tracks 4, sectors 4, bytes per sector 4), then the size
                if (!DeviceIoControl(h, IoctlDiskGetDriveGeometryEx, IntPtr.Zero, 0, b, 256, out returned, IntPtr.Zero) || returned < 32)
                    return 0;
                return Marshal.ReadInt32(b, 20);
            }
            finally { Marshal.FreeHGlobal(b); }
        }

        // What identifies the partition table of a disk, as the disk itself says it (Disks.TableId), or null when it does not
        public static string TableId(SafeFileHandle h)
        {
            const int room = 65536; // (the head and 128 partitions of 144 bytes need 18480)
            IntPtr b = Marshal.AllocHGlobal(room);
            try
            {
                uint returned;
                // DRIVE_LAYOUT_INFORMATION_EX: the style (0 MBR, 1 GPT, 2 none), the count, and from byte 8 the signature of an
                // MBR disk or the GUID of a GPT disk
                if (!DeviceIoControl(h, IoctlDiskGetDriveLayoutEx, IntPtr.Zero, 0, b, room, out returned, IntPtr.Zero) || returned < 48)
                    return null;
                int style = Marshal.ReadInt32(b, 0);
                if (style == 1)
                {
                    var g = new byte[16];
                    Marshal.Copy(IntPtr.Add(b, 8), g, 0, 16);
                    return Disks.TableId(2, new Guid(g).ToString("D"), null);
                }
                return style == 0 ? Disks.TableId(1, "", (uint)Marshal.ReadInt32(b, 8)) : "";
            }
            finally { Marshal.FreeHGlobal(b); }
        }

#if HADES_TESTS
        // A folder, held open as a program that shows or serves its files holds it. (For the tests.)
        public static SafeFileHandle OpenFolder(string path)
        {
            SafeFileHandle folder = CreateFile(path, GenericRead, ShareRead | ShareWrite | ShareDelete, IntPtr.Zero, OpenExisting,
                                               BackupSemantics, IntPtr.Zero);
            if (folder.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
            return folder;
        }
#endif

        // One partition, locked and with no file system mounted on it, so that it can be written whole.
        // It is opened by its number, so Windows is asked where the partition behind the handle starts
        // and how long it is: when that is not the place that was meant, nothing is written. A handle of
        // a partition cannot write outside that partition.
        // mustLock: the partition holds a file system that Windows has mounted. It is written only once no
        // other program has it: locked, which Windows grants when nothing has a file or a folder of it
        // open, or, with take, taken from the programs that have.
        // take: when the lock is refused because the partition is in use, Windows is told to dismount the
        // file system all the same (what "format /X" and "chkdsk /X" do). Every handle that other programs
        // have on it stops working. The FAT driver of Windows then puts off the end of the dismount until
        // the handle that asked for it is closed: until then it refuses every attempt to open a file of
        // the partition, and the partition is not mounted again, so what is written through this handle
        // is not mixed with anything of the old file system. That is how the driver is written (fastfat,
        // FatDismountVolume: "we defer the physical dismount until this handle is closed"), not something
        // that the documentation of Windows promises; the test on a virtual disk looks at it (VhdTest).
        // The partition is one that is replaced whole, so what those programs lose is what the update
        // removes anyway.
        // pin: the partition has to be on the disk of that pin (DiskPin.Owns), which is asked before it is locked or dismounted.
        // keeps: only a part of what the partition has changes (KeyJob): what Windows has of its file system in memory and has not
        // written yet is written first, so that taking it from a program loses nothing of what is there.
        public static FileStream OpenPartition(int disk, int partition, long offset, long length, bool mustLock = false,
                                               bool take = false, DiskPin pin = null, bool keeps = false)
        {
            FileStream f = Open(@"\\.\Harddisk" + disk + "Partition" + partition, true);
            if (pin != null)
            {
                try { pin.Owns(f.SafeFileHandle, partition); }
                catch { f.Dispose(); throw; }
            }
            uint returned;
            IntPtr info = Marshal.AllocHGlobal(256);
            try
            {
                bool asked = DeviceIoControl(f.SafeFileHandle, IoctlDiskGetPartitionInfoEx, IntPtr.Zero, 0, info, 256, out returned, IntPtr.Zero);
                long start = asked ? Marshal.ReadInt64(info, 8) : -1, size = asked ? Marshal.ReadInt64(info, 16) : -1;
                if (!asked || start != offset || size != length)
                {
                    f.Dispose();
                    throw new InvalidOperationException(L.F(
                        "Partition {0} is not where it was expected (it starts at {1} and is {2} long; {3} and {4} were expected). Nothing " +
                        "was written to it.", partition, start, size, offset, length));
                }
            }
            finally { Marshal.FreeHGlobal(info); }
            if (keeps)
            {
                try { f.Flush(true); }
                catch (IOException e)
                {
                    Log.Line("partition " + disk + "/" + partition + ": what Windows had of it was not written: " + e.Message);
                    f.Dispose();
                    throw;
                }
            }
            // The whole partition can be read and written through this handle, whatever size the file system
            // that is on it now says that it has (without this, the FAT driver cuts short, without an error,
            // what goes past the end of that file system). A partition with no file system does not know the
            // request, and does not need it.
            bool whole = DeviceIoControl(f.SafeFileHandle, FsctlAllowExtendedDasdIo, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero);
            // (a unit that was just plugged in is often being looked at by the antivirus: that passes. When
            // the partition is going to be taken, the wait was done already, by the attempt before this one)
            bool locked = false;
            int lockError = 0;
            for (int attempt = 0; attempt < (!mustLock ? 1 : take ? 4 : 20) && !locked; ++attempt)
            {
                if (attempt > 0) System.Threading.Thread.Sleep(500);
                locked = DeviceIoControl(f.SafeFileHandle, FsctlLockVolume, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero);
                lockError = locked ? 0 : Marshal.GetLastWin32Error();
            }
            // The lock was refused, and not because a program has the partition open (that is "access
            // denied"): the drive is not ready, was changed, or gives errors. Nothing is taken from anybody
            // on that account, and nothing is written.
            if (mustLock && !locked && lockError != ErrorAccessDenied)
            {
                Log.Line("partition " + disk + "/" + partition + ": not locked (" + lockError + "), left alone");
                f.Dispose();
                throw new InvalidOperationException(L.F(
                    "Windows did not give the installer the Hades system partition of that drive (error {0}). Nothing was written. " +
                    "Unplug the drive and plug it in again, or restart the PC, and try again.", lockError));
            }
            // a partition that Windows is using (a window or a program has it open) is not written over,
            // and its file system is left mounted, unless it was asked to take it
            if (mustLock && !locked && !take)
            {
                Log.Line("partition " + disk + "/" + partition + ": in use (" + lockError + "), left alone");
                f.Dispose();
                throw new PartitionInUseException(L.T(
                    "Windows is using the Hades system partition of that drive. Close the File Explorer windows and the programs " +
                    "that have it open (if you have just plugged it in, wait half a minute) and try again. Nothing was written."));
            }
            bool dismounted = DeviceIoControl(f.SafeFileHandle, FsctlDismountVolume, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero);
            int dismountError = Marshal.GetLastWin32Error();
            Log.Line("partition " + disk + "/" + partition + ": locked " + locked + (locked ? "" : " (" + lockError + ")") +
                     ", dismounted " + dismounted + (dismounted ? "" : " (" + dismountError + ")") +
                     (mustLock && !locked ? dismounted ? ", taken from what had it open" : ", not taken" : "") +
                     (whole ? "" : ", as long as its file system"));
            // neither locked nor dismounted: its file system is still mounted, with other programs on it
            if (mustLock && !locked && !dismounted)
            {
                f.Dispose();
                throw new InvalidOperationException(L.F(
                    "Windows did not let the installer take the Hades system partition of that drive (error {0}). Nothing was written. " +
                    "Close the programs that use that drive, or restart the PC, and update before opening anything else.",
                    dismountError));
            }
            return f;
        }

        // A partition of a disk that is only read (Mover), through a handle with no right to write: its volume locked, so that no program
        // writes on it while the handle is open. take: where a program has it open, the volume is taken from it (dismounted, as "format /X"
        // does); else PartitionInUseException. null where Windows has no volume of it that can be locked (the storage, an ext4).
        public static FileStream Hold(int disk, PartitionInfo p, bool take, DiskPin pin)
        {
            string name = "partition " + disk + "/" + p.Number;
            FileStream f;
            try { f = Open(@"\\.\Harddisk" + disk + "Partition" + p.Number, false); }
            catch (Win32Exception e)
            {
                Log.Line(name + ": not opened to be held (" + e.NativeErrorCode + ")");
                return null;
            }
            bool locked = false, dismounted = false;
            int error = 0;
            uint returned;
            try
            {
                pin.Owns(f.SafeFileHandle, p.Number);
                for (int attempt = 0; attempt < 8 && !locked; ++attempt)
                {
                    // (one that was just plugged in is often being looked at by the antivirus: that passes)
                    if (attempt > 0) System.Threading.Thread.Sleep(500);
                    if (attempt == 4 && !take) break;
                    if (attempt >= 4 && DeviceIoControl(f.SafeFileHandle, FsctlDismountVolume, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero))
                    {
                        // (what the programs have open stays with the volume that was let go, and so does this handle: the lock was refused
                        // on it for as long as they kept theirs. Opened again, it is on a volume that nobody else has.)
                        dismounted = true;
                        f.Dispose();
                        try { f = Open(@"\\.\Harddisk" + disk + "Partition" + p.Number, false); }
                        catch (Win32Exception e)
                        {
                            error = e.NativeErrorCode;
                            break;
                        }
                        pin.Owns(f.SafeFileHandle, p.Number);
                    }
                    locked = DeviceIoControl(f.SafeFileHandle, FsctlLockVolume, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero);
                    error = locked ? 0 : Marshal.GetLastWin32Error();
                    if (!locked && error != ErrorAccessDenied) break; // not "in use": waiting does not help
                }
                Log.Line(name + (p.Letter != '\0' ? " (" + p.Letter + ":)" : "") + ", only to be read: locked " + locked + (locked ? "" : " (" + error + ")") +
                         (dismounted ? ", taken from what had it open" : ""));
                if (locked) return f;
                if (error == ErrorAccessDenied || dismounted || p.Letter != '\0')
                    throw new PartitionInUseException(L.T("Windows is using that drive. Close the File Explorer windows and the programs that have it open (if you " +
                                                          "have just plugged it in, wait half a minute) and try again. Nothing was written."));
            }
            catch
            {
                f.Dispose();
                throw;
            }
            f.Dispose();
            return null;
        }

        // Before a disk is erased whole, for each of its partitions: what its file system still had to write is
        // written out (its cache flushed through a handle of the volume), the volume is locked where Windows grants
        // it (nothing has it open), and dismounted, locked or not, as "format /X" does. A program that has a folder
        // or a file of it open (Explorer, WSL) can then no longer write through it, and the file system has nothing
        // left to write: nothing of the old volume can land on the partitions that are written in its place.
        // A partition without a file system answers these requests with errors, which are only written down. One
        // with a drive letter that cannot be dismounted stops the install, before anything is erased.
        // pin: the partition has to be on the disk of that pin (DiskPin.Owns), which is asked before anything is done to it.
        public static void FlushAndDismount(int disk, PartitionInfo p, DiskPin pin = null)
        {
            string name = "partition " + disk + "/" + p.Number;
            FileStream f;
            try { f = Open(@"\\.\Harddisk" + disk + "Partition" + p.Number, true); }
            catch (Win32Exception e)
            {
                Log.Line(name + ": not opened to be dismounted (" + e.NativeErrorCode + ")");
                if (p.Letter != '\0') throw NotDismounted(p, e.NativeErrorCode);
                return;
            }
            using (f)
            {
                uint returned;
                IntPtr info = Marshal.AllocHGlobal(256);
                try
                {
                    bool asked = DeviceIoControl(f.SafeFileHandle, IoctlDiskGetPartitionInfoEx, IntPtr.Zero, 0, info, 256, out returned, IntPtr.Zero);
                    if (!asked || Marshal.ReadInt64(info, 8) != p.Offset || Marshal.ReadInt64(info, 16) != p.Size)
                        throw new InvalidOperationException(L.T("The disk has changed since you chose it. Nothing was written: choose it again."));
                }
                finally { Marshal.FreeHGlobal(info); }
                if (pin != null) pin.Owns(f.SafeFileHandle, p.Number);
                bool flushed = true;
                try { f.Flush(true); }
                catch (IOException) { flushed = false; }
                bool locked = false;
                int lockError = 0;
                for (int attempt = 0; attempt < 4 && !locked; ++attempt)
                {
                    if (attempt > 0) System.Threading.Thread.Sleep(500);
                    locked = DeviceIoControl(f.SafeFileHandle, FsctlLockVolume, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero);
                    lockError = locked ? 0 : Marshal.GetLastWin32Error();
                    if (!locked && lockError != ErrorAccessDenied) break; // not "in use": waiting does not help
                }
                bool dismounted = DeviceIoControl(f.SafeFileHandle, FsctlDismountVolume, IntPtr.Zero, 0, IntPtr.Zero, 0, out returned, IntPtr.Zero);
                int dismountError = dismounted ? 0 : Marshal.GetLastWin32Error();
                Log.Line(name + (p.Letter != '\0' ? " (" + p.Letter + ":)" : "") + ", before the disk is erased: flushed " + flushed +
                         ", locked " + locked + (locked ? "" : " (" + lockError + ")") + ", dismounted " + dismounted +
                         (dismounted ? "" : " (" + dismountError + ")") + (!locked && dismounted ? ", taken from what had it open" : ""));
                if (!dismounted && p.Letter != '\0') throw NotDismounted(p, dismountError);
            }
        }

        static InvalidOperationException NotDismounted(PartitionInfo p, int error)
        {
            return new InvalidOperationException(L.F(
                "Windows did not let the installer close partition {0}: of that disk before erasing it (error {1}). Nothing was " +
                "written. Close the programs that use that drive, or restart the PC, and try again.", p.Letter, error));
        }

        // Whether this PC was started by UEFI (the other way is the BIOS of older PCs)
        public static bool Uefi
        {
            get
            {
                try { uint type; return GetFirmwareType(out type) && type == 2; }
                catch (Exception) { return false; }
            }
        }
    }

    // The disk that the person chose, held from the moment that Operations looks at it for the last time before changing it
    // until the work on it ends. Windows numbers its disks as they come and go, and the number of one can pass to another
    // while the first is being worked on: a USB drive unplugged and another one plugged in, a USB hub that starts again. The
    // storage management of Windows and the partitions are reached by that number, so what is about to be erased, written or
    // formatted is first made sure to be on this disk:
    //  - a handle of the disk itself is opened by its path (DiskInfo.Path, which names the disk and not its number), with no
    //    right to read or to write: it only asks. A handle stays with the disk that it was opened on, and once that disk is
    //    gone it never answers again, even when another disk gets its number or its path;
    //  - before each step that changes the disk, that handle is asked which number its disk has now (Check): the same one,
    //    and the disk is still there, so that number is still its own;
    //  - what the step acts on (the disk or a partition in the storage management of Windows, a handle of a partition) is
    //    found by that number between two such questions, and has to say that it is on this disk (its path, the number of
    //    its disk). The storage management of Windows then acts on the object that it found, which names the disk by that
    //    path (its ObjectId), not by its number.
    // When the disk is not that one any more, the step is not taken: DiskChangedException, with Stage, which says how far the
    // work had gone. Nothing is ever done to another disk in its place.
    sealed class DiskPin : IDisposable
    {
        readonly SafeFileHandle handle;
        readonly string name;
        public readonly DiskInfo Disk; // as Operations.Current found it
        public string Stage;           // what is said when it is no longer that disk, at this point of the work

        DiskPin(SafeFileHandle handle, string name, DiskInfo disk, string stage)
        {
            this.handle = handle;
            this.name = name;
            Disk = disk;
            Stage = stage;
        }

        public int Number { get { return Disk.Number; } }

        // now: the disk as Operations.Current has just found it, the one that was chosen. image: what is written to it is (a
        // part of) an image of LibreELEC Hades, which needs sectors of 512 bytes (Disks.SectorsFit): a disk with others is
        // refused here, before anything is done to it. stage: what is said when it is not that disk.
        public static DiskPin Take(DiskInfo now, bool image, string stage)
        {
            // (a disk that Windows gives no path for, which does not happen with its own storage management: by its number,
            // which still makes sure that it is the same disk from here to the end)
            string name = now.Path.Length > 0 ? now.Path : @"\\.\PhysicalDrive" + now.Number;
            SafeFileHandle h = Native.OpenToAsk(name);
            if (h == null)
            {
                Log.Line("disk " + now.Number + ": not held (" + Marshal.GetLastWin32Error() + ")");
                throw new DiskChangedException(stage);
            }
            var pin = new DiskPin(h, name, now, stage);
            try
            {
                pin.Check();
                // what identifies its partition table, as the disk says it: the one that the disk was listed with
                // (a disk without a partition table, which some disks say is MBR without a signature, has nothing to compare)
                string table = Native.TableId(h);
                if (now.TableId.Length > 0 && table != now.TableId)
                {
                    // (an MBR signature is named as the log names a GUID: Log.Private)
                    Log.Line("disk " + now.Number + ": its partition table is " + (table == null ? "not read" : Log.Id("table", table)) +
                             ", it was listed with " + Log.Id("table", now.TableId));
                    throw pin.Changed();
                }
                // (what Windows listed when the disk does not say it)
                int sector = Native.SectorBytes(h);
                if (sector == 0) sector = now.LogicalSector;
                Log.Line("disk " + now.Number + ": held by its path" + (now.Path.Length > 0 ? "" : " (none: by its number)") + ", sectors of " +
                         sector + " bytes");
                if (image && !Disks.SectorsFit(sector)) throw new InvalidOperationException(Disks.SectorsRefusal(sector));
                pin.Check();
                return pin;
            }
            catch
            {
                pin.Dispose();
                throw;
            }
        }

        // Whether the disk is still there, with the number that it had
        public bool Here()
        {
            int disk, partition;
            return Native.DeviceNumber(handle, out disk, out partition) && disk == Disk.Number;
        }

        public void Check()
        {
            if (!Here()) throw Changed();
        }

        public DiskChangedException Changed()
        {
            Log.Line("disk " + Disk.Number + ": it is no longer the disk that was chosen; stopped: " + Stage);
            return new DiskChangedException(Stage);
        }

        static bool SamePath(string a, string b)
        {
            return string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
        }

        // A disk or a partition of the storage management of Windows (MSFT_Disk.Path, MSFT_Partition.DiskId): on this disk
        public void Owns(string path)
        {
            if (Disk.Path.Length > 0 && !SamePath(path, Disk.Path))
            {
                Log.Line("disk " + Disk.Number + ": Windows gives that number to " + path + " now");
                throw Changed();
            }
        }

        // A handle of a partition (the one of that number) or of the whole disk (0): on this disk, which is still there
        public void Owns(SafeFileHandle h, int partition)
        {
            Check();
            int disk, part;
            if (!Native.DeviceNumber(h, out disk, out part) || disk != Disk.Number || part != partition) throw Changed();
            Check();
        }

        // The disk as Windows lists it now (Disks.List), when it is still this one
        public DiskInfo Now()
        {
            Check();
            DiskInfo found = null;
            foreach (DiskInfo d in Disks.List()) if (d.Number == Disk.Number) found = d;
            if (found == null) throw Changed();
            Owns(found.Path);
            Check();
            return found;
        }

        // The whole disk, to read or to write it, opened by its path: when that path is now another disk's, which has this
        // number too, this handle no longer answers and nothing is done
        public FileStream OpenWhole(bool write)
        {
            Check();
            FileStream f = Native.OpenDiskAt(name, write);
            try
            {
                Owns(f.SafeFileHandle, 0);
                return f;
            }
            catch
            {
                f.Dispose();
                throw;
            }
        }

        // One partition of this disk (Native.OpenPartition)
        public FileStream OpenPartition(int partition, long offset, long length, bool mustLock = false, bool take = false, bool keeps = false)
        {
            Check();
            return Native.OpenPartition(Disk.Number, partition, offset, length, mustLock, take, this, keeps);
        }

        public void FlushAndDismount(PartitionInfo p)
        {
            Check();
            Native.FlushAndDismount(Disk.Number, p, this);
        }

        // A partition that is going to be read, held so that no program writes on it (Native.Hold); null where Windows has nothing of it
        public FileStream Hold(PartitionInfo p, bool take)
        {
            Check();
            return Native.Hold(Disk.Number, p, take, this);
        }

        // The GUID that the partition table gives the partition that starts at offset (FirmwareBoot.PartitionGuid), when this is
        // still the disk; else empty
        public Guid PartitionGuid(long offset)
        {
            if (!Here()) return Guid.Empty;
            Guid g = FirmwareBoot.PartitionGuid(Disk.Number, offset);
            return Here() ? g : Guid.Empty;
        }

        public void Dispose()
        {
            handle.Dispose();
        }
    }

    // The disk that was chosen is not the one that has its number now (DiskPin): its message says how far the work had gone
    sealed class DiskChangedException : InvalidOperationException
    {
        public DiskChangedException(string message) : base(message) { }
    }

    // A partition with a file system that Windows has mounted and some program has open: it was left as it
    // was. The window then asks whether to take it from that program (MainForm.AskTake).
    sealed class PartitionInUseException : InvalidOperationException
    {
        public PartitionInUseException(string message) : base(message) { }
    }

    // WSL, the Linux of Windows. While it runs, the program that serves the files of Windows to it keeps a
    // folder open on every disk drive that was there when WSL started (Linux sees them as /mnt/<letter>),
    // whether anything in Linux uses them or not. Such a drive cannot be locked, however long one waits,
    // and nothing on the screen says why: so the window says it.
    static class Wsl
    {
        // That program is a DllHost.exe that Windows starts for the class Plan9FileSystem (vp9fs.dll); its
        // command line names the class by this identifier.
        const string FileServer = "DFB65C4C-B34F-435D-AFE9-A86218684AA8";

        public static bool IsFileServer(string commandLine)
        {
            return commandLine != null && commandLine.IndexOf("dllhost", StringComparison.OrdinalIgnoreCase) >= 0 &&
                   commandLine.IndexOf(FileServer, StringComparison.OrdinalIgnoreCase) >= 0;
        }

        // Whether it is running now. false when that cannot be known.
        public static bool Running
        {
            get
            {
                try
                {
                    // (Windows is given three seconds to answer: this is asked from the window)
                    var patience = new EnumerationOptions();
                    patience.Timeout = TimeSpan.FromSeconds(3);
                    using (var search = new ManagementObjectSearcher(@"root\cimv2",
                               "SELECT CommandLine FROM Win32_Process WHERE Name = 'dllhost.exe'", patience))
                    using (ManagementObjectCollection found = search.Get())
                        foreach (ManagementBaseObject process in found)
                            using (process)
                                if (IsFileServer(process["CommandLine"] as string)) return true;
                }
                catch (Exception) { }
                return false;
            }
        }
    }

    static class Pc
    {
        public static bool Elevated
        {
            get { return new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator); }
        }

        // 1: on, 0: off, -1: not known (a PC that does not start by UEFI has no such value)
        public static int SecureBoot
        {
            get
            {
                try
                {
                    object v = Registry.GetValue(@"HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\SecureBoot\State",
                                                 "UEFISecureBootEnabled", null);
                    return v == null ? -1 : Convert.ToInt32(v) != 0 ? 1 : 0;
                }
                catch (Exception) { return -1; }
            }
        }
    }
}
