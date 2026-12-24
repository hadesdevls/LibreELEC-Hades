// LibreELEC Hades installer for Windows: what a disk holds now and what it will hold after each action, in pieces for the question before it
// (DiskBar draws them). It only says: what is written is decided in Operations.cs.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;

namespace Hades.Installer
{
    // A piece of a disk
    sealed class DiskShare
    {
        public string Text;
        public long Size;
        public bool Lit;                // the system of Hades
        public char Letter;
        public DiskShare(string text, long size, bool lit = false, char letter = '\0') { Text = text; Size = size; Lit = lit; Letter = letter; }
    }

    static class DiskMap
    {
        const long Small = 512L << 20;  // (a piece without a letter smaller than this is not drawn: those that Windows keeps for itself)

        static string Yours { get { return L.T("Your settings and add-ons"); } }

        public static List<DiskShare> Now(DiskInfo d)
        {
            var parts = new List<PartitionInfo>(d.Partitions);
            parts.Sort(delegate(PartitionInfo a, PartitionInfo b) { return a.Offset.CompareTo(b.Offset); });
            var pieces = new List<DiskShare>();
            long at = 0;
            for (int i = 0; i < parts.Count; ++i)
            {
                PartitionInfo p = parts[i];
                if (p.Offset - at > Math.Max(1L << 30, d.Size / 50)) pieces.Add(new DiskShare(L.T("Free"), p.Offset - at));
                at = Math.Max(at, p.End);
                // (the two of Hades are next to each other: Disks.FindHades)
                if (d.Hades != null && p.Offset == d.Hades.Offset && i + 1 < parts.Count)
                {
                    pieces.Add(new DiskShare("Hades", p.Size, true));
                    pieces.Add(new DiskShare(Yours, parts[i + 1].Size));
                    at = parts[++i].End;
                    continue;
                }
                VolumeInfo volume = p.Letter == '\0' ? null : d.Volumes.Find(delegate(VolumeInfo v) { return v.Letter == p.Letter; });
                if (volume != null) pieces.Add(new DiskShare(DiskInfo.Known(volume), p.Size, false, p.Letter));
                else if (p.Letter != '\0') pieces.Add(new DiskShare(p.Letter + ":", p.Size, false, p.Letter));
                else if (p.Size >= Small) pieces.Add(new DiskShare(Words.Size(p.Size), p.Size));
            }
            if (pieces.Count == 0) pieces.Add(new DiskShare(d.Partitions.Count == 0 ? L.T("empty (no partitions)") : L.T("no drive letter in Windows"), d.Size));
            else if (d.Size - at > Math.Max(1L << 30, d.Size / 50)) pieces.Add(new DiskShare(L.T("Free"), d.Size - at));
            return pieces;
        }

        // films: the bytes that are for films (0: there is no space for them)
        public static List<DiskShare> Erased(DiskInfo d, long films = 0)
        {
            var pieces = new List<DiskShare> { new DiskShare("Hades", d.Size / 20, true), new DiskShare(Yours, d.Size - films) };
            if (films > 0) pieces.Add(new DiskShare(L.T("Films"), films));
            return pieces;
        }

        // The partition of that letter that much smaller, and the two of Hades after it
        public static List<DiskShare> Beside(DiskInfo d, char letter, long smaller)
        {
            List<DiskShare> pieces = Now(d);
            int i = pieces.FindIndex(delegate(DiskShare p) { return p.Letter == letter; });
            if (i < 0) return pieces;
            pieces[i].Size = Math.Max(1, pieces[i].Size - smaller);
            pieces.Insert(i + 1, new DiskShare("Hades", smaller / 20, true));
            pieces.Insert(i + 2, new DiskShare(Yours, smaller));
            return pieces;
        }

        // whole: the whole disk is erased; usb: it is left as a normal USB drive
        public static List<DiskShare> Removed(DiskInfo d, bool whole, bool usb)
        {
            if (whole) return new List<DiskShare> { new DiskShare(usb ? L.T("An empty USB drive") : L.T("Empty, for Windows"), d.Size) };
            List<DiskShare> pieces = Now(d);
            int i = pieces.FindIndex(delegate(DiskShare p) { return p.Lit; });
            if (i < 0) return pieces;
            long back = pieces[i].Size + pieces[i + 1].Size;
            pieces.RemoveRange(i, 2);
            if (i > 0 && pieces[i - 1].Letter != '\0') pieces[i - 1].Size += back;
            else pieces.Insert(i, new DiskShare(L.T("Free"), back));
            return pieces;
        }

        // For a screen reader, and for the tests
        public static string Said(List<DiskShare> pieces) { return L.List(pieces.ConvertAll(delegate(DiskShare p) { return p.Text; }).ToArray()); }
    }
}
