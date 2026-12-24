// LibreELEC Hades installer for Windows: the space for films, and the partition table of a whole disk.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// Part of a USB drive or a memory card kept for films, music and photos, in exFAT: Windows, Mac and Linux show it as a normal drive,
// and LibreELEC Hades with the other drives. It is made only when LibreELEC Hades is installed on the whole drive, behind the storage,
// which then has its size from the start: its file system fills it in the first start (fs-resize) and nothing moves it later. The init
// of LibreELEC Hades knows it by its name, Films.Name, and lets it be written. A disk inside the PC has none: there, LibreELEC Hades
// leaves the other partitions of its disk alone.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Hades.Installer
{
    // A partition as the table of a disk has it.
    sealed class TablePart
    {
        public int Number;       // from 1
        public Guid Type, Own;
        public long Start, Size; // bytes
        public ulong Flags;
        public string Name;
        public long End { get { return Start + Size; } }
    }

    static class DiskTable
    {
        const int Sector = Engine.SectorBytes;
        public static readonly Guid Data = new Guid("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"), Reserved = new Guid("e3c9e316-0b5c-4db8-817d-f92df00215ae");
        // of a partition: "its file system is to be grown to its size" (Discoverable Partitions Specification), and "a BIOS starts from it"
        public const ulong Grow = 1UL << 59, LegacyBoot = 1UL << 2;

        // The table of a disk of "size" bytes, whole, with those entries (and the code that a BIOS starts, or null): the start of the
        // disk, and its last sectors, which go at tailAt
        public static byte[] Whole(long size, Guid disk, byte[] entries, byte[] code, out byte[] tail, out long tailAt)
        {
            long last = size / Sector - 1;
            var all = new byte[128 * 128];
            Buffer.BlockCopy(entries, 0, all, 0, entries.Length);
            var head = new byte[34 * Sector];
            if (code != null) Buffer.BlockCopy(code, 0, head, 0, 440);
            byte[] one = { 0, 0, 2, 0, 0xEE, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0 };
            one.CopyTo(head, 446);
            ExShape.Put(head, 458, (ulong)Math.Min(last, 0xFFFFFFFFL), 4);
            head[510] = 0x55;
            head[511] = 0xAA;
            Header(1, last, 2, last, disk, all).CopyTo(head, Sector);
            all.CopyTo(head, 2 * Sector);
            tail = new byte[33 * Sector];
            all.CopyTo(tail, 0);
            Header(last, 1, last - 32, last, disk, all).CopyTo(tail, 32 * Sector);
            tailAt = (last - 32) * Sector;
            return head;
        }

        static byte[] Header(long mine, long other, long at, long last, Guid disk, byte[] entries)
        {
            var h = new byte[Sector];
            Encoding.ASCII.GetBytes("EFI PART").CopyTo(h, 0);
            ExShape.Put(h, 8, 0x10000, 4);
            ExShape.Put(h, 12, 92, 4);
            ExShape.Put(h, 24, (ulong)mine, 8);
            ExShape.Put(h, 32, (ulong)other, 8);
            ExShape.Put(h, 40, 34, 8);
            ExShape.Put(h, 48, (ulong)(last - 33), 8);
            disk.ToByteArray().CopyTo(h, 56);
            ExShape.Put(h, 72, (ulong)at, 8);
            ExShape.Put(h, 80, 128, 4);
            ExShape.Put(h, 84, 128, 4);
            ExShape.Put(h, 88, Crc32.Of(entries, 0, entries.Length), 4);
            ExShape.Put(h, 16, Crc32.Of(h, 0, 92), 4);
            return h;
        }

        public static byte[] Entry(Guid type, Guid own, long start, long size, string name, ulong flags)
        {
            var e = new byte[128];
            type.ToByteArray().CopyTo(e, 0);
            own.ToByteArray().CopyTo(e, 16);
            ExShape.Put(e, 32, (ulong)(start / Sector), 8);
            ExShape.Put(e, 40, (ulong)((start + size) / Sector - 1), 8);
            ExShape.Put(e, 48, flags, 8);
            Encoding.Unicode.GetBytes(name).CopyTo(e, 56);
            return e;
        }

        // The partitions of a disk, in the order of where they start; null where its table is not whole
        public static List<TablePart> Read(Func<long, int, byte[]> read)
        {
            byte[] head = read(0, 34 * Sector);
            Guid disk;
            if (Identity.TableIds(head, out disk) == null) return null;
            var parts = new List<TablePart>();
            long at = BitConverter.ToInt64(head, Sector + 72) * Sector;
            for (int i = 0; i < BitConverter.ToInt32(head, Sector + 80); ++i)
            {
                int e = (int)at + 128 * i;
                var p = new TablePart { Number = i + 1, Type = new Guid(Der.Slice(head, e, e + 16)), Own = new Guid(Der.Slice(head, e + 16, e + 32)) };
                if (p.Type == Guid.Empty) continue;
                p.Start = BitConverter.ToInt64(head, e + 32) * Sector;
                p.Size = (BitConverter.ToInt64(head, e + 40) + 1) * Sector - p.Start;
                p.Flags = BitConverter.ToUInt64(head, e + 48);
                p.Name = Encoding.Unicode.GetString(head, e + 56, 72).TrimEnd('\0');
                parts.Add(p);
            }
            parts.Sort(delegate(TablePart a, TablePart b) { return a.Start.CompareTo(b.Start); });
            return parts;
        }
    }

    // Where the space for films goes on a drive of "size" bytes, and what is written of it.
    sealed class Films
    {
        const int Sector = Engine.SectorBytes;
        const long MiB = ExShape.MiB, GiB = 1024 * MiB;
        public const string Name = "hades-films", Label = "Films";
        // The least for LibreELEC Hades: its system and what "make room" asks for beside another system
        public const long HadesLeast = 9 * GiB, Least = GiB;

        public readonly long Drive, Start, Size; // bytes
        internal Guid Partition = new Guid(Identity.NewUuid());
        internal uint Serial = Identity.NewSerial();
        public readonly List<Piece> Pieces = new List<Piece>();
        public readonly List<Patch> Behind = new List<Patch>(); // over the pieces

        // Whether a disk has a space for films, read only (false where it cannot be told)
        public static bool On(DiskInfo d)
        {
            try
            {
                using (Stream disk = Native.OpenDisk(d.Number, false))
                {
                    List<TablePart> parts = DiskTable.Read(Mover.Reader(disk, d.Size));
                    return parts != null && parts.Exists(Is);
                }
            }
            catch (Exception) { return false; }
        }

        public static bool Is(TablePart p) { return p.Type == DiskTable.Data && p.Name == Name; }

        public static Patch At(long offset, byte[] bytes) { return new Patch { Offset = offset, Bytes = bytes }; }

        // hades: the bytes for LibreELEC Hades, counted from the start of the drive
        public Films(long drive, long hades)
        {
            Drive = drive;
            Start = ExShape.Up(hades, MiB);
            Size = (drive - 33 * Sector) / MiB * MiB - Start;
            if (hades < HadesLeast || Size < Least) throw new InvalidOperationException("no room for the space for films");
        }

        // The most that LibreELEC Hades can have on a drive of that size with a space for films, in whole GB; 0: there is no room for the two
        public static int Most(long drive)
        {
            long most = ((drive - 33 * Sector) / MiB * MiB - Least - MiB) / GiB;
            return most * GiB >= HadesLeast ? (int)most : 0;
        }

        public const int FewestGB = (int)(HadesLeast / GiB);

        // The GB for LibreELEC Hades that are offered first: a quarter of the drive, from 16 to 64; the least on a drive where 16 would leave little
        public static int Offered(long drive)
        {
            return Most(drive) < 20 ? FewestGB : (int)Math.Max(16, Math.Min(64, drive / 4 / GiB));
        }

        // The patches of an install with the partition table for the whole drive in the place of the one of the image (whose copy at its
        // end is erased: the storage goes over it), and what goes behind the image (Pieces, Behind)
        public List<Patch> Put(ImagePlan plan, List<Patch> patches)
        {
            long entriesAt, backupEntriesAt, backupAt;
            byte[] entries = Engine.TableEntries(plan, out entriesAt, out backupEntriesAt, out backupAt);
            var header = Der.Slice(plan.Head, Sector, 2 * Sector);
            Engine.Apply(patches, entries, entriesAt, entries.Length);
            Engine.Apply(patches, header, Sector, Sector);
            for (int i = 0; i < entries.Length; ++i)
                if (entries[i] != 0 && i / 128 != plan.System.Index && i / 128 != plan.Storage.Index)
                    throw new InvalidDataException(L.T("The partition table of the image is not that of a Hades image."));
            if (Start < plan.Storage.End) throw new InvalidOperationException("no room for the storage of the image");
            var all = new byte[128 * 128];
            Buffer.BlockCopy(entries, 0, all, 0, Math.Min(entries.Length, all.Length));
            ExShape.Put(all, plan.Storage.Index * 128 + 40, (ulong)(Start / Sector - 1), 8);
            int third = 0;
            while (third == plan.System.Index || third == plan.Storage.Index) ++third;
            DiskTable.Entry(DiskTable.Data, Partition, Start, Size, Name, 0).CopyTo(all, third * 128);
            byte[] tail;
            long tailAt;
            byte[] head = DiskTable.Whole(Drive, new Guid(Der.Slice(header, 56, 72)), all, null, out tail, out tailAt);
            var result = new List<Patch>();
            foreach (Patch p in patches)
                if (p.Offset != entriesAt && p.Offset != Sector && p.Offset != backupEntriesAt && p.Offset != backupAt) result.Add(p);
            // (the code that a BIOS starts stays that of the image)
            result.Add(At(446, Der.Slice(head, 446, Sector)));
            result.Add(At(Sector, Der.Slice(head, Sector, head.Length)));
            result.Add(At(backupEntriesAt, new byte[entries.Length]));
            result.Add(At(backupAt, new byte[Sector]));
            ExFat.New(Start, Size, Serial, Label, Pieces, Behind);
            Pieces.Add(new Piece(tailAt, tail.Length, Piece.Zero));
            Behind.Add(At(tailAt, tail));
            return result;
        }

        public string Summary() { return Size + " bytes for films from " + Start + ", partition " + Partition.ToString("D"); }
    }
}
