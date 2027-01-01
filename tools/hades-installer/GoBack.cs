// LibreELEC Hades installer for Windows: the version that a drive had before its last update. Since 3.1 Hades keeps it on the drive while there is
// room to spare, and goes back to it by itself where the new one does not get to show anything. Whoever wants it back can ask for it from here, for
// a TV that stays black: a note in the boot partition, whose name starts with "go-back" (init: hades_trial), which Hades takes away as it starts.
// It asks for a yes at the computer before it does anything, so that a drive that somebody else had in hand does not go back by itself.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace Hades.Installer
{
    // What a drive says of the version that it had before
    sealed class GoBack
    {
        public const string File = "GO-BACK.TXT", First = "# LibreELEC Hades: go back to the version before.";
        // (for whoever finds it: Hades looks at its name alone)
        public static readonly byte[] Text = Encoding.ASCII.GetBytes(First + "\r\n# It asks for a yes at the computer first, and this file goes away by itself.\r\n");
        // (init: HADES_TRIAL, HADES_TRIAL_KEPT and HADES_TRIAL_OLD)
        const string OnTrial = ".hades-trial", Kept = ".hades-kept", Folder = ".hades-before";

        public string Before;       // the version that is kept, by its name; null: none is
        public string Now;          // the one that the drive has; null: it does not say
        public bool Waiting;        // it was asked for already

        // It throws where the boot partition cannot be read
        public static GoBack Of(DiskInfo d)
        {
            PartitionInfo system, storage;
            if (!Disks.FindHades(d, out system, out storage)) throw new InvalidOperationException("the disk has no Hades");
            using (FileStream f = DriveCheck.Open(d))
                return Of(new DiskSlice(f, system.Offset, system.Size), system.Size, new DiskSlice(f, storage.Offset, storage.Size), storage.Size);
        }

        public static GoBack Of(Stream system, long systemSize, Stream storage, long storageSize)
        {
            string why;
            Fat16 fat = Fat16.Open(DiagFolder.Reader(system, systemSize), systemSize, out why);
            if (fat == null) throw new InvalidDataException(why);
            List<DirEnt> root = SbDir.List(fat.Root);
            var b = new GoBack();
            b.Now = DriveCheck.VersionOf(fat, root);
            b.Waiting = Asked(fat).Count > 0;
            // (the record of one that is on trial goes first, as Hades does)
            string record = Record(fat, SbDir.Find(root, OnTrial)) ?? Record(fat, SbDir.Find(root, Kept));
            b.Before = record != null && Line(record, "SYSTEM", "[0-9a-f]{32}") != null && Copy(storage, storageSize) ? Line(record, "VERSION", "[ -~]{1,64}") : null;
            Log.Line("go back: this drive has " + (b.Now ?? "a version that it does not say") + ", and keeps " + (b.Before ?? "none") + (b.Waiting ? "; it was asked for" : ""));
            return b;
        }

        static string Record(Fat16 fat, DirEnt e)
        {
            byte[] text = DriveCheck.Small(fat, e);
            return text == null ? null : Encoding.ASCII.GetString(text);
        }

        internal static string Line(string record, string key, string value)
        {
            foreach (string line in record.Split('\n'))
            {
                Match m = Regex.Match(line.TrimEnd('\r'), "^" + key + " (" + value + ")$");
                if (m.Success) return m.Groups[1].Value;
            }
            return null;
        }

        // Whether its copy is in the storage. (Of an encrypted one it is not known from here: what the boot partition says counts, and Hades
        // looks at the copy, whole, before it does anything.)
        static bool Copy(Stream storage, long size)
        {
            Func<long, int, byte[]> read = DiagFolder.Reader(storage, size);
            if (Luks.Is(read(0, 512))) return true;
            string why;
            try
            {
                Ext4 fs = Ext4.Open(read, size, out why);
                if (fs == null) throw new InvalidDataException(why);
                Ext4Node system = KeyDrive.Node(fs, Folder, "SYSTEM"), kernel = KeyDrive.Node(fs, Folder, "KERNEL");
                return system != null && system.Size > 0 && kernel != null && kernel.Size > 0;
            }
            catch (Exception e)
            {
                Log.Line("go back: the storage was not read: " + e.Message);
                return true;
            }
        }

        // The entries that ask for it: any file at the top whose name starts so, or a folder with nothing in it (one with something is somebody's)
        public static List<DirEnt> Asked(Fat16 fat)
        {
            return SbDir.List(fat.Root).FindAll(delegate(DirEnt e)
            {
                if (!e.Name.StartsWith("go-back", StringComparison.OrdinalIgnoreCase)) return false;
                if (!e.Folder) return true;
                List<int> chain = fat.Chain(e.First, fat.Clusters);
                if (chain == null) return false;
                var all = new List<byte>();
                foreach (int c in chain) all.AddRange(fat.Cluster(c));
                return SbDir.List(all.ToArray()).Count == 0;
            });
        }

        // The note put into the drive, or taken off it. take: as in KeyJob.Do
        public static void Do(DiskInfo disk, bool put, bool take)
        {
            KeyJob.Do(disk, "go back: the note " + (put ? "put into" : "taken off"), take, delegate(Stream s, long size, Action flush) { return On(s, size, put, DateTime.Now, flush); });
        }

        // The same in a partition that is open; how many sectors were written
        public static int On(Stream partition, long size, bool put, DateTime now, Action flush)
        {
            return KeyJob.Put(partition, size, KeyChange.OfGoBack(DiagFolder.Reader(partition, size), size, put, now), flush, delegate(Fat16 f) { return Asked(f).Count > 0 == put; });
        }
    }
}
