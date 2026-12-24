// LibreELEC Hades installer for Windows: what the diagnostics of a drive saved (the folder hades-diag of its system partition, which Windows
// does not show), copied into a folder of this PC. The drive is only read. The copy is a new folder, checked file by file against what the
// drive gave, and nothing that is there already is touched. It is the same copy that Hades makes to a USB drive (hades-diag, to-usb.sh).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Hades.Installer
{
    sealed class DiagCopy
    {
        const string Filtered = ".filtered", Sums = "SHA256SUMS.txt";
        public DiagItem Folder;         // hades-diag, with what is copied of it; null: the drive has none
        public int Files, Starts;       // copied: its files, and its folders of a start
        public int LeftOut, Damaged;    // folders that have not been through the filter of Hades; and what could not be read
        public long Bytes;
        public string Where;            // the folder that was made; null: not copied yet

        // What a drive has. It throws where the system partition cannot be read.
        public static DiagCopy Of(DiskInfo d)
        {
            PartitionInfo system, storage;
            if (!Disks.FindHades(d, out system, out storage)) throw new InvalidOperationException("the disk has no Hades");
            using (FileStream f = DriveCheck.Open(d)) return Of(new DiskSlice(f, system.Offset, system.Size), system.Size);
        }

        public static DiagCopy Of(Stream system, long length)
        {
            string why;
            Fat16 fat = Fat16.Open(DiagFolder.Reader(system, length), length, out why);
            if (fat == null) throw new InvalidDataException(why);
            var c = new DiagCopy();
            c.Folder = DiagFolder.ReadWhole(fat, out c.Damaged);
            if (c.Folder == null)
            {
                if (DiagFolder.Find(fat) != null) throw new InvalidDataException("the folder cannot be read");
                return c;
            }
            // The folders that have not been through the filter that takes the names and the addresses out (folder.sh, FILTERED: the number in
            // their file .filtered, which every start of Hades brings up to date) stay on the drive, as they do in the copy that Hades makes.
            int newest = 0;
            foreach (DiagItem i in c.Folder.Items) if (i.Folder) newest = Math.Max(newest, FilterOf(i));
            c.Folder.Items.RemoveAll(delegate(DiagItem i)
            {
                if (!i.Folder) return false;
                if (i.Name.EndsWith(".part", StringComparison.OrdinalIgnoreCase)) return true;
                bool raw = newest == 0 || FilterOf(i) < newest;
                if (raw) ++c.LeftOut;
                return raw;
            });
            foreach (DiagItem i in c.Folder.Items) if (i.Folder) ++c.Starts;
            c.Count(c.Folder);
            return c;
        }

        static int FilterOf(DiagItem folder)
        {
            foreach (DiagItem i in folder.Items)
                if (!i.Folder && string.Equals(i.Name, Filtered, StringComparison.OrdinalIgnoreCase))
                {
                    int n;
                    return i.Data.Length <= 16 && int.TryParse(Encoding.ASCII.GetString(i.Data).Trim(), out n) ? n : 0;
                }
            return 0;
        }

        void Count(DiagItem folder)
        {
            foreach (DiagItem i in folder.Items)
                if (i.Folder) Count(i);
                else { ++Files; Bytes += i.Data.Length; }
        }

        // The copy, into a new folder of the one that was chosen, named after the time. Where it cannot be whole, nothing of it is left.
        public void Save(string into, DateTime now, Func<bool> cancelled)
        {
            var made = new List<string>();
            string name = DiagFolder.Name + "-" + now.ToString("yyyy-MM-dd-HH.mm.ss", System.Globalization.CultureInfo.InvariantCulture);
            var sums = new StringBuilder();
            try
            {
                using (var parent = new OwnFolder(into))
                using (OwnFolder own = parent.MakeFolder(name))
                {
                    made.Add(own.Where);
                    Write(own, Folder, "", made, sums, cancelled ?? delegate { return false; });
                    Put(own, Sums, Encoding.UTF8.GetBytes(sums.ToString()), made);
                    Where = own.Where;
                }
            }
            catch (Exception)
            {
                // (only what was made here, each by its own name, and a folder only once it is empty)
                for (int i = made.Count - 1; i >= 0; --i)
                    try { if (Directory.Exists(made[i])) Directory.Delete(made[i], false); else File.Delete(made[i]); }
                    catch (Exception e) { Log.Line("diagnostics: " + made[i] + " is left: " + e.Message); }
                throw;
            }
            Log.Line("diagnostics: " + Files + " files, " + Bytes + " bytes, copied to " + Where + (LeftOut > 0 ? "; not through the filter, left out: " + LeftOut : "") +
                     (Damaged > 0 ? "; could not be read: " + Damaged : ""));
        }

        static void Write(OwnFolder to, DiagItem folder, string path, List<string> made, StringBuilder sums, Func<bool> cancelled)
        {
            var taken = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            if (path.Length == 0) taken.Add(Sums);
            foreach (DiagItem i in folder.Items)
            {
                if (cancelled()) throw new OperationCanceledException();
                string name = Safe(i.Name, taken);
                if (i.Folder)
                    using (OwnFolder sub = to.MakeFolder(name))
                    {
                        made.Add(sub.Where);
                        Write(sub, i, path + name + "/", made, sums, cancelled);
                    }
                else sums.Append(Put(to, name, i.Data, made)).Append("  ./").Append(path).Append(name).Append('\n');
            }
        }

        // A new file with data, read back: its SHA-256, as sha256sum writes it
        static string Put(OwnFolder to, string name, byte[] data, List<string> made)
        {
            using (FileStream f = to.Make(name))
            using (var sha = SHA256.Create())
            {
                made.Add(Path.Combine(to.Where, name));
                f.Write(data, 0, data.Length);
                f.Flush(true);
                f.Seek(0, SeekOrigin.Begin);
                string sum = Words.Hex(sha.ComputeHash(data)).ToLowerInvariant();
                if (f.Length != data.Length || Words.Hex(sha.ComputeHash(f)).ToLowerInvariant() != sum)
                    throw new IOException(L.F("What was read back of {0} is not what was written.", name));
                return sum;
            }
        }

        // A name of the drive as one that Windows takes: a drive may say anything as a name
        public static string Safe(string name, HashSet<string> taken)
        {
            var s = new StringBuilder();
            foreach (char c in name) s.Append(c < 32 || "<>:\"/\\|?*".IndexOf(c) >= 0 ? '_' : c);
            while (s.Length > 0 && (s[s.Length - 1] == '.' || s[s.Length - 1] == ' ')) s[s.Length - 1] = '_';
            string clean = s.ToString(), stem = clean.Split('.')[0].TrimEnd(' ').ToUpperInvariant();
            bool device = stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" || stem == "CONOUT$" ||
                          (stem.Length == 4 && (stem.StartsWith("COM", StringComparison.Ordinal) || stem.StartsWith("LPT", StringComparison.Ordinal)));
            if (clean.Length == 0 || device) clean = "_" + clean;
            string found = clean;
            for (int n = 2; !taken.Add(found); ++n) found = clean + "-" + n;
            return found;
        }
    }
}
