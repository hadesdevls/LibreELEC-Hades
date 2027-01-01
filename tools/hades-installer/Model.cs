// LibreELEC Hades installer for Windows: what it knows of the disks of the PC, and small helpers. (The languages of its
// texts are in Texts.cs.)
// Built with the C# compiler of the .NET Framework that Windows brings (build.ps1): C# 5 only.
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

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
        public PartitionInfo Hades; // ... that one, where it was read (the storage is right after it); null: not read
        public bool DiagnosticsOn, HasCertificate; // ... which has its diagnostics on; which has its certificate of Secure Boot
        public bool KeyInTpm;        // ... whose key of Secure Boot the TPM of the computer keeps
        public string Version;       // ... and which version it says it is (DriveCheck.VersionOf); null: it does not say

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

        // Whether to draw it as a stick (it is only a drawing: what Windows says does not tell a stick from a disk in a USB box)
        public bool Stick { get { return Removable && Size < (250L << 30) && Name.IndexOf("SSD", StringComparison.OrdinalIgnoreCase) < 0; } }

        // (what a screen reader says of it in a list)
        public override string ToString() { return Title + ", " + Detail + ", " + MainForm.SerialLine(this); }

        // The name to show: a disk that Windows gives no name is called by its number
        public string ShownName { get { return Name.Length > 0 ? Name : L.F("Drive {0}", Number); } }

        public string Title { get { return L.Piece(ShownName + " (" + Words.Size(Size) + ")"); } }

        public string Detail { get { return Known(true); } }
        // The same for its card, where a mark says that it has Hades (Art.Disk)
        public string OnCard { get { return Known(false); } }

        string Known(bool whole)
        {
            // (a list of what is known of it, each item whole)
            var items = new List<string> { BusName };
            if (HasHades && whole) items.Add(L.T("has LibreELEC Hades"));
            if (Volumes.Count == 0)
                items.Add(Partitions.Count == 0 ? L.T("empty (no partitions)")
                                                : L.T("no drive letter in Windows"));
            foreach (VolumeInfo v in Volumes) items.Add(Known(v));
            return L.List(items.ToArray());
        }

        public static string Known(VolumeInfo v)
        {
            return v.Label.Length > 0 ? v.Ready ? L.F("{0}: \"{1}\" {2} used", v.Letter, v.Label, Words.Size(v.Used)) : L.F("{0}: \"{1}\"", v.Letter, v.Label)
                                      : v.Ready ? L.F("{0}: {1} used", v.Letter, Words.Size(v.Used)) : v.Letter + ":";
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

    // The log of this program: LibreELEC-Hades-Installer.log in the folder that Open is given, else in the folder of temporary
    // files. This program runs as administrator, and those folders are ones that the person, and any program of theirs, can
    // write: the log is opened once (OwnFolder: a name there that is a link, or a second name of another file, is not written,
    // and the next folder is tried) and stays open, and each line is added to the end of that file, never by its name again.
    static class Log
    {
        public const string Name = "LibreELEC-Hades-Installer.log";
        static string path;
        static FileStream file;
        static readonly object gate = new object();

        public static void Open(string directory)
        {
            lock (gate)
            {
                if (file != null) file.Dispose();
                file = null;
                path = null;
                foreach (string folder in new[] { directory, Path.GetTempPath() })
                {
                    try
                    {
                        using (var own = new OwnFolder(folder))
                        {
                            // (shared for writing too: another copy of this program running at the same time adds its lines)
                            FileStream f = own.Existing(Name, true, FileShare.ReadWrite | FileShare.Delete) ??
                                           own.Make(Name, FileShare.ReadWrite | FileShare.Delete);
                            f.Seek(0, SeekOrigin.End);
                            file = f;
                            path = Path.Combine(own.Where, Name);
                            return;
                        }
                    }
                    catch (Exception) { }
                }
            }
        }

#if HADES_TESTS
        // Tests only: the log closed again (Line writes nothing until it is opened again)
        public static void Close()
        {
            lock (gate)
            {
                if (file != null) file.Dispose();
                file = null;
                path = null;
            }
        }
#endif

        // the folder of the log, once it is open (null before): notes of this program go next to it
        public static string Folder { get { return path == null ? null : Path.GetDirectoryName(path); } }

        // the log itself, once it is open (null before), for a sentence that says that the log says why
        public static string Where { get { return path; } }

        // What identifies a disk is not written to the log as it is (a log is what a person passes on to report a problem): each
        // GUID or UUID (of a partition, of a partition table, of a file system), each serial number of a FAT volume (XXXX-XXXX)
        // and each serial number of a disk that was listed (Drive) becomes a name of its own for this run of the program,
        // kind~xxxxxxxx: HMAC-SHA-256 under a key that this run makes and never writes, the same name in every line of the run.
        // The log still tells which disk and which partition each line is about, and the same one from line to line, and says
        // nothing that identifies the disks of this PC to whoever reads it, nor lets a known serial number be found in it. The
        // well-known GUIDs (the types of partitions, the vendors of EFI variables) stay as they are. (The installer for Linux
        // does the same: log_private.)
        static readonly byte[] key = NewKey();
        static readonly Dictionary<string, string> drives = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        static readonly System.Text.RegularExpressions.Regex uuid = new System.Text.RegularExpressions.Regex(
            "(?<![0-9A-Fa-f])[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}(?![0-9A-Fa-f])");
        static readonly System.Text.RegularExpressions.Regex volumeSerial = new System.Text.RegularExpressions.Regex(
            "(?<![0-9A-Fa-f-])[0-9A-F]{4}-[0-9A-F]{4}(?![0-9A-Fa-f-])");
        // Who uses this PC, by the folder of a user in a path (where an image that was downloaded is), and a computer of the
        // network and its share, where the image is there: "[user]", "[computer]" and "[share]" in their place
        static readonly System.Text.RegularExpressions.Regex userFolder = new System.Text.RegularExpressions.Regex(
            "([A-Za-z]:[\\\\/]+(?:Users|Documents and Settings)[\\\\/]+)(?!(?:Public|Default|All Users)(?![^\\\\/\\s]))" +
            "(?:[^\\\\/:*?\"<>|\\r\\n]+(?=[\\\\/])|[^\\\\/:*?\"<>|\\s]+)", System.Text.RegularExpressions.RegexOptions.IgnoreCase);
        static readonly System.Text.RegularExpressions.Regex netShare = new System.Text.RegularExpressions.Regex(
            "(?<![\\\\:A-Za-z0-9])\\\\\\\\(\\?\\\\UNC\\\\)?(?![?.]\\\\)[^\\\\/:*?\"<>|\\s]+\\\\[^\\\\/:*?\"<>|\\r\\n]+(?=\\\\)");
        public static readonly string[] Known = {
            "c12a7328-f81f-11d2-ba4b-00a0c93ec93b", // the type of an EFI system partition
            "0fc63daf-8483-4772-8e79-3d69d8477de4", // the type of a Linux partition
            "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", // the type of a partition of data of Windows
            "e3c9e316-0b5c-4db8-817d-f92df00215ae", // the type of the reserved partition of Windows
            "8be4df61-93ca-11d2-aa0d-00e098032b8c", // the vendor of the global EFI variables
            "d719b2cb-3d3a-4596-a3bc-dad00e67656f", // the vendor of db and dbx
            "605dab50-e046-4300-abb6-3dd810dd8b23", // the vendor of the variables of shim
            "950551e4-7795-4444-a31d-91365264cad8", // the vendor of HadesDrives
            "a5c059a1-94e4-4aa7-87b5-ab155c2bf072", // the type of an X.509 certificate in an EFI signature list
            "19ce8206-23bb-420c-8598-a7748366a9f1", // the extension of the certificates of Hades
            "53f56307-b6bf-11d0-94f2-00a0c91efb8b"  // the class of the disks of Windows
        };

        static byte[] NewKey()
        {
            var k = new byte[32];
            using (var random = System.Security.Cryptography.RandomNumberGenerator.Create()) random.GetBytes(k);
            return k;
        }

        // The name in the log of the identifier value, of a kind ("uuid", "serial", "volume", "table"): the same for this run.
        public static string Id(string kind, string value)
        {
            if (string.IsNullOrEmpty(value)) return value;
            using (var h = new System.Security.Cryptography.HMACSHA256(key))
                return kind + "~" + Words.Hex(h.ComputeHash(Encoding.UTF8.GetBytes(kind + ":" + value))).Substring(0, 8);
        }

        // The serial number of a disk that was listed: wherever a line of the log has it (also inside a path of Windows that
        // names the disk; not inside a longer word or number), its name of this run is written instead.
        public static void Drive(string serial)
        {
            serial = (serial ?? "").Trim();
            if (serial.Length < 4) return;
            lock (gate)
                if (!drives.ContainsKey(serial)) drives[serial] = Id("serial", serial);
        }

        // text with what identifies a disk in it replaced by its name of this run (Id), and without who uses this PC
        public static string Private(string text)
        {
            if (string.IsNullOrEmpty(text)) return text;
            var words = new List<KeyValuePair<string, string>>();
            lock (gate) words.AddRange(drives);
            words.Sort(delegate(KeyValuePair<string, string> a, KeyValuePair<string, string> b) { return b.Key.Length.CompareTo(a.Key.Length); });
            foreach (KeyValuePair<string, string> w in words)
                text = System.Text.RegularExpressions.Regex.Replace(
                    text, "(?<![0-9A-Za-z])" + System.Text.RegularExpressions.Regex.Escape(w.Key) + "(?![0-9A-Za-z])",
                    w.Value.Replace("$", "$$"), System.Text.RegularExpressions.RegexOptions.IgnoreCase);
            text = uuid.Replace(text, delegate(System.Text.RegularExpressions.Match m)
            {
                string lower = m.Value.ToLowerInvariant();
                return Array.IndexOf(Known, lower) >= 0 ? m.Value : Id("uuid", lower);
            });
            text = userFolder.Replace(text, "$1[user]");
            text = netShare.Replace(text, "\\\\$1[computer]\\[share]");
            return volumeSerial.Replace(text, delegate(System.Text.RegularExpressions.Match m) { return Id("volume", m.Value); });
        }

        public static void Line(string text)
        {
            text = Private(text);
            lock (gate)
            {
                if (file == null) return;
                try
                {
                    byte[] line = Encoding.UTF8.GetBytes(DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + "  " + text + "\r\n");
                    file.Seek(0, SeekOrigin.End);
                    file.Write(line, 0, line.Length);
                    file.Flush();
                }
                catch (Exception) { }
            }
        }
    }

    // A file in a folder that is not a plain file with one name in that folder (a link, a junction, a second name of another
    // file, or a name that leads out of the folder): this program, which runs as administrator, neither writes it nor removes
    // it. Name: its name, for the window.
    sealed class NotPlainFile : IOException
    {
        public readonly string Name;

        public NotPlainFile(string path, string why) : base(path + " is not a plain file of its folder: " + why)
        {
            Name = Path.GetFileName(path);
        }
    }

    // A folder in which this program makes, writes, renames and removes files of its own (a download and the files kept next to
    // it, its log, the note of a restart). It runs as administrator, and the folder is one that the person, and any program of
    // theirs, can write. So the folder is opened once and stays open while it is used, without letting it be renamed or removed
    // (nothing, a junction or a link, is put in its place meanwhile); a file of it is opened by its name without following a
    // link at that name (FILE_FLAG_OPEN_REPARSE_POINT), and taken only when it is a plain file with one name whose final path,
    // as Windows tells it of the handle, is in this folder; and it is then written, renamed (in its folder: to a name, never to a
    // path) and removed through that handle, never by its name again.
    sealed class OwnFolder : IDisposable
    {
        readonly SafeFileHandle dir;
        readonly string final;
        public readonly string Where;

        public OwnFolder(string path)
        {
            Where = Path.GetFullPath(path);
            // (shared for reading and writing, not for deleting: it cannot be renamed or removed while it is open)
            dir = CreateFile(Where, ListDirectory | ReadAttributes | Synchronize, ShareRead | ShareWrite, IntPtr.Zero, OpenExisting,
                             BackupSemantics, IntPtr.Zero);
            if (dir.IsInvalid)
            {
                int e = Marshal.GetLastWin32Error();
                dir.Dispose();
                throw new IOException(Where + ": " + new Win32Exception(e).Message);
            }
            var info = new byte[52];
            final = GetFileInformationByHandle(dir, info) && (BitConverter.ToUInt32(info, 0) & AttributeDirectory) != 0
                ? FinalPath(dir) : null;
            if (final == null)
            {
                dir.Dispose();
                throw new IOException(Where + " is not a folder that can be used");
            }
        }

        public void Dispose()
        {
            dir.Dispose();
        }

        // A new file of that name, for reading and writing; IOException where there is one of that name already
        public FileStream Make(string name, FileShare share = FileShare.Read)
        {
            return Take(name, CreateNew, true, share);
        }

        // A new folder of that name in this one, open in the same way; IOException where there is something of that name already
        public OwnFolder MakeFolder(string name)
        {
            if (name.Length == 0 || name == "." || name == ".." || name.IndexOfAny(new[] { '\\', '/', ':' }) >= 0)
                throw new ArgumentException("not a name of a folder: " + name);
            string path = Path.Combine(Where, name);
            if (Directory.Exists(path) || File.Exists(path)) throw new IOException(path + " is there already");
            Directory.CreateDirectory(path);
            var made = new OwnFolder(path);
            // (never into another folder that took its name in between: it is where it was made, and empty)
            if (string.Equals(made.final.TrimEnd('\\'), final.TrimEnd('\\') + "\\" + name, StringComparison.OrdinalIgnoreCase) &&
                Directory.GetFileSystemEntries(path).Length == 0) return made;
            made.Dispose();
            throw new IOException(path + " is not the folder that was made");
        }

        // The file of that name that is there: null where there is none of that name; NotPlainFile where it is not a plain file
        // with one name in this folder (and nothing of it is touched)
        public FileStream Existing(string name, bool write, FileShare share = FileShare.Read)
        {
            return Take(name, OpenExisting, write, share);
        }

        FileStream Take(string name, uint how, bool write, FileShare share)
        {
            if (name.Length == 0 || name == "." || name == ".." || name.IndexOfAny(new[] { '\\', '/', ':' }) >= 0)
                throw new ArgumentException("not a name of a file: " + name);
            string path = Path.Combine(Where, name);
            SafeFileHandle h = CreateFile(path, GenericRead | (write ? GenericWrite : 0) | DeleteAccess | Synchronize, (uint)share,
                                          IntPtr.Zero, how, AttributeNormal | OpenReparsePoint, IntPtr.Zero);
            if (h.IsInvalid)
            {
                int e = Marshal.GetLastWin32Error();
                h.Dispose();
                if (how == OpenExisting && e == FileNotFound) return null;
                throw new IOException(path + ": " + new Win32Exception(e).Message);
            }
            string why = null;
            var info = new byte[52];
            if (!GetFileInformationByHandle(h, info)) why = "it cannot be looked at";
            else if ((BitConverter.ToUInt32(info, 0) & (AttributeReparsePoint | AttributeDirectory)) != 0)
                why = "it is a link, a junction or a folder";
            else if (BitConverter.ToUInt32(info, 40) != 1) why = "it has " + BitConverter.ToUInt32(info, 40) + " names: it is also another file";
            else
            {
                string at = FinalPath(h);
                if (at == null || !string.Equals(at, final.TrimEnd('\\') + "\\" + name, StringComparison.OrdinalIgnoreCase))
                    why = "its name leads to " + (at ?? "a place that cannot be told") + ", not into " + Where;
            }
            if (why != null)
            {
                // (a file that this program has just made, where it was not meant to be: it goes again, through its handle)
                if (how == CreateNew) MarkGone(h);
                h.Dispose();
                throw new NotPlainFile(path, why);
            }
            return new FileStream(h, write ? FileAccess.ReadWrite : FileAccess.Read, 1 << 16, false);
        }

        // The file open as f goes (once it is closed), through its handle: never another that has its name by then
        public static void Remove(FileStream f)
        {
            f.Flush();
            if (!MarkGone(f.SafeFileHandle))
                throw new IOException("the file could not be removed: " + new Win32Exception(Marshal.GetLastWin32Error()).Message);
        }

        static bool MarkGone(SafeFileHandle h)
        {
            // FILE_DISPOSITION_INFO: DeleteFile
            return SetFileInformationByHandle(h, FileDispositionInfo, new byte[] { 1 }, 1);
        }

        // The file open as f (a file of this folder), renamed to name through its handle, in this folder: the name is taken in the
        // folder that is open (its handle), never against a path; replace: a file of that name that is there is replaced (that
        // name: a link there is replaced, not what it leads to). (NtSetInformationFile, not SetFileInformationByHandle: that one
        // makes a name of a file into a path from the current folder of the program first.)
        public void Rename(FileStream f, string name, bool replace)
        {
            if (name.Length == 0 || name == "." || name == ".." || name.IndexOfAny(new[] { '\\', '/', ':' }) >= 0)
                throw new ArgumentException("not a name of a file: " + name);
            f.Flush();
            // FILE_RENAME_INFORMATION: ReplaceIfExists (a BOOLEAN, padded to a handle), RootDirectory (this folder),
            // FileNameLength in bytes, FileName
            byte[] chars = Encoding.Unicode.GetBytes(name);
            int at = 2 * IntPtr.Size;
            var b = new byte[at + 4 + chars.Length + 2 + IntPtr.Size];
            b[0] = (byte)(replace ? 1 : 0);
            Buffer.BlockCopy(BitConverter.GetBytes(chars.Length), 0, b, at, 4);
            Buffer.BlockCopy(chars, 0, b, at + 4, chars.Length);
            int status;
            bool held = false;
            try
            {
                dir.DangerousAddRef(ref held);
                IntPtr root = dir.DangerousGetHandle();
                byte[] r = IntPtr.Size == 8 ? BitConverter.GetBytes(root.ToInt64()) : BitConverter.GetBytes(root.ToInt32());
                Buffer.BlockCopy(r, 0, b, IntPtr.Size, IntPtr.Size);
                status = NtSetInformationFile(f.SafeFileHandle, new byte[2 * IntPtr.Size], b, (uint)b.Length, FileRenameInformation);
            }
            finally
            {
                if (held) dir.DangerousRelease();
            }
            if (status < 0)
                throw new IOException("the file could not be renamed " + name + ": " + new Win32Exception(RtlNtStatusToDosError(status)).Message);
        }

        // A file of this folder, made with data: written whole under name + ".part" (one of before removed first) and then renamed
        // to name, over what has that name
        public void WriteWhole(string name, byte[] data)
        {
            string part = name + ".part";
            FileStream old = Existing(part, false);
            if (old != null) using (old) Remove(old);
            using (FileStream f = Make(part))
            {
                try
                {
                    f.Write(data, 0, data.Length);
                    f.Flush(true);
                    Rename(f, name, true);
                }
                catch (Exception)
                {
                    try { Remove(f); }
                    catch (IOException) { }
                    throw;
                }
            }
        }

        // The file of that name goes, where it is a plain file of this folder (else NotPlainFile, and nothing of it is
        // touched); false where there is none
        public bool RemoveFile(string name)
        {
            FileStream f = Existing(name, false);
            if (f == null) return false;
            using (f) Remove(f);
            return true;
        }

        // The path of what a handle is, as Windows tells it ("\\?\C:\..."); null where it does not
        static string FinalPath(SafeFileHandle h)
        {
            var sb = new StringBuilder(1024);
            uint n = GetFinalPathNameByHandle(h, sb, (uint)sb.Capacity, 0);
            if (n >= sb.Capacity)
            {
                sb = new StringBuilder((int)n + 1);
                n = GetFinalPathNameByHandle(h, sb, (uint)sb.Capacity, 0);
                if (n >= sb.Capacity) return null;
            }
            return n == 0 ? null : sb.ToString();
        }

        const uint GenericRead = 0x80000000, GenericWrite = 0x40000000, DeleteAccess = 0x00010000, Synchronize = 0x00100000;
        const uint ListDirectory = 0x0001, ReadAttributes = 0x0080, ShareRead = 1, ShareWrite = 2;
        const uint CreateNew = 1, OpenExisting = 3;
        const uint AttributeNormal = 0x80, BackupSemantics = 0x02000000, OpenReparsePoint = 0x00200000;
        const uint AttributeDirectory = 0x10, AttributeReparsePoint = 0x400;
        const int FileNotFound = 2, FileDispositionInfo = 4, FileRenameInformation = 10;

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern SafeFileHandle CreateFile(string name, uint access, uint share, IntPtr security, uint creation, uint flags,
                                                IntPtr template);

        // BY_HANDLE_FILE_INFORMATION (52 bytes): the attributes at 0, the number of names (links) at 40
        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool GetFileInformationByHandle(SafeFileHandle file, byte[] info);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern uint GetFinalPathNameByHandle(SafeFileHandle file, StringBuilder path, uint size, uint flags);

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool SetFileInformationByHandle(SafeFileHandle file, int kind, byte[] info, uint size);

        // (status: an IO_STATUS_BLOCK, two pointers)
        [DllImport("ntdll.dll")]
        static extern int NtSetInformationFile(SafeFileHandle file, byte[] status, byte[] info, uint size, int kind);

        [DllImport("ntdll.dll")]
        static extern int RtlNtStatusToDosError(int status);
    }
}
