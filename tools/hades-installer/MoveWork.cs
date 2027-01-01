// LibreELEC Hades installer for Windows: the work of moving LibreELEC Hades to another disk (Move.cs says what is written).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// The disk that it moves from is opened with the right to read and no other, and the volumes that Windows mounts of its LibreELEC Hades are
// locked while it lasts, through handles that cannot write either, so that no program writes on them meanwhile. The other disk is
// chosen, looked at again, held and erased as for an install on the whole disk (Operations.InstallWhole).
using System;
using System.Collections.Generic;
using System.IO;

namespace Hades.Installer
{
    static class Mover
    {
        // What came of it
        public sealed class Result
        {
            public long Bytes;         // written and read back
            public bool Grows;         // LibreELEC Hades makes its storage larger by itself
            public bool? Known;        // with Secure Boot: whether this PC knows the disk now; null: that LibreELEC Hades does not start with it
        }

        // What moving the LibreELEC Hades of a drive would be, for the page that asks it (PageMove.cs)
        public sealed class Offer
        {
            public string Refused;                                  // why it cannot move as it is; null: it can
            public long Taken, Need;                                // about how much goes; the least that the other disk has to have
            public long Films;                                      // the size of its space for films; 0: it has none
            public bool Shares;                                     // its disk has other partitions, which stay there
            public bool Encrypted;                                  // its storage is
            public List<DiskInfo> Disks = new List<DiskInfo>();     // where it can go
            public List<KeyValuePair<DiskInfo, string>> Others = new List<KeyValuePair<DiskInfo, string>>(); // where it cannot, and why
        }

        // Reads the drive and looks at the disks of this PC. uefi: it starts by UEFI, as a disk inside it needs (Operations)
        public static Offer Look(DiskInfo from, bool uefi)
        {
            var offer = new Offer();
            MovePlan plan;
            try { plan = Plan(from); }
            catch (MoveException e)
            {
                offer.Refused = e.Message;
                return offer;
            }
            offer.Taken = plan.Taken;
            offer.Need = plan.Need;
            offer.Films = plan.FilmsPart != null ? plan.FilmsPart.Size : 0;
            offer.Shares = !plan.Alone;
            offer.Encrypted = plan.Encrypted;
            Keep keep = Installer.Disks.Keeping(null);
            List<string> guarded = Installer.Disks.Protected();
            foreach (DiskInfo d in Installer.Disks.List())
            {
                if (d.Number == from.Number || d.Size <= 0) continue;
                string why = Refusal(d, from, plan, keep, guarded);
                if (why == null && !d.Removable && !uefi) why = L.T("This PC starts in legacy mode (BIOS): here Hades goes on a USB drive.");
                Log.Line("move: disk " + d.Number + ": " + (why ?? "offered"));
                if (why == null) offer.Disks.Add(d);
                else if (!d.IsBoot && !d.IsSystem) offer.Others.Add(new KeyValuePair<DiskInfo, string>(d, why));
            }
            return offer;
        }

        // Bytes of a disk from a handle of it, in whole pieces of 4096 (a disk takes nothing smaller), with nothing kept
        public static Func<long, int, byte[]> Reader(Stream disk, long size)
        {
            const int Unit = 4096;
            return delegate(long at, int count)
            {
                if (at < 0 || count < 0 || at + count > size) throw new InvalidDataException("a read past the end of the disk");
                long from = at / Unit * Unit, end = Math.Min(ExShape.Up(at + count, Unit), size);
                var bytes = new byte[end - from];
                disk.Seek(from, SeekOrigin.Begin);
                if (Engine.ReadFull(disk, bytes, bytes.Length) != bytes.Length) throw new EndOfStreamException("the disk gave less than was asked");
                return from == at && bytes.Length == count ? bytes : Der.Slice(bytes, (int)(at - from), (int)(at - from) + count);
            };
        }

        // What moving the LibreELEC Hades of a disk needs, read before a disk is chosen for it. Throws MoveException where it cannot be moved
        static MovePlan Plan(DiskInfo from)
        {
            PartitionInfo system, storage;
            if (!Disks.FindHades(from, out system, out storage)) throw new MoveException(L.T("Hades was not found on that disk. Nothing was touched."), "no Hades");
            using (FileStream f = Native.OpenDiskAt(from.Path, false)) return new MovePlan(Reader(f, from.Size), system.Offset, storage.Offset);
        }

        // Why LibreELEC Hades cannot move to the disk d, or null
        public static string Refusal(DiskInfo d, DiskInfo from, MovePlan plan, Keep keep, ICollection<string> guarded)
        {
            if (d.Number == from.Number) return L.T("It is the drive that you move from.");
            string why = Disks.Refusal(d, PlaceOf(d), 0, keep, guarded, true);
            if (why == null && !Disks.SectorsFit(d.LogicalSector)) why = Disks.SectorsReason(d.LogicalSector);
            return why ?? (d.Size < plan.Need ? MovePlan.TooSmall(d.Size, plan.Need) : null);
        }

        public static Place PlaceOf(DiskInfo d) { return d.Removable ? Place.Usb : Place.Internal; }

        // take: what Windows has mounted of the first disk is taken from the programs that have it open (never the first time: PartitionInUseException)
        public static Result Run(DiskInfo from, DiskInfo to, Operations.Report report, bool take = false, IFirmware firmware = null)
        {
#if HADES_TESTS
            if (Operations.Asked != null)
            {
                Operations.Asked("move disk " + from.Number + " -> disk " + to.Number + (take ? ", taking it" : ""));
                return new Result();
            }
#endif
            report(0, L.T("Preparing the disk..."));
            Place place = PlaceOf(to);
            if (to.Number == from.Number) throw new MoveException(L.T("It is the drive that you move from."), "one disk");
            DiskInfo source = Same(from), target = Operations.Current(to, place, 0, Disks.Keeping(null), true);
            PartitionInfo system, storage;
            if (!Disks.FindHades(source, out system, out storage)) throw new MoveException(L.T("Hades was not found on that disk. Nothing was touched."), "no Hades");
            var held = new List<IDisposable>();
            try
            {
                DiskPin sourcePin = DiskPin.Take(source, true, Operations.ChangedBefore);
                held.Add(sourcePin);
                // (what Windows mounts of it: the system partition of a USB drive, and the space for films)
                foreach (PartitionInfo p in source.Partitions)
                    if (p == system || p == storage || p.Offset > storage.Offset && p.GptType == "{" + DiskTable.Data.ToString("D") + "}")
                    {
                        FileStream lockOf = sourcePin.Hold(p, take);
                        if (lockOf != null) held.Add(lockOf);
                    }
                FileStream raw = sourcePin.OpenWhole(false);
                held.Add(raw);
                var plan = new MovePlan(Reader(raw, source.Size), system.Offset, storage.Offset);
                report(20, L.T("Looking at what is on it..."));
                plan.Prepare(target.Size, place == Place.Internal);
                Operations.At("current");
                using (DiskPin pin = DiskPin.Take(target, true, Operations.ChangedBefore))
                    return On(pin, to, plan, report, firmware);
            }
            finally
            {
                held.Reverse();
                foreach (IDisposable h in held) h.Dispose();
            }
        }

        // The disk that it moves from as it is now, when it is the one that was chosen. (It is only read: what a disk has to be to be
        // written is not asked of it.)
        static DiskInfo Same(DiskInfo chosen)
        {
            foreach (DiskInfo d in Disks.List())
                if (d.Number == chosen.Number && d.SameAs(chosen) && d.SameTable(chosen)) return d;
            throw new InvalidOperationException(L.T("The disk has changed since you chose it. Nothing was written: choose it again."));
        }

        static Result On(DiskPin pin, DiskInfo to, MovePlan plan, Operations.Report report, IFirmware firmware)
        {
            report(40, L.T("Preparing the disk..."));
            Operations.Erase(pin, to);
            string sent;
            using (FileStream target = pin.OpenWhole(true)) sent = plan.Write(target, Operations.Bar(report), null);
            Operations.At("moved");
            Disks.Refresh(to.Number);
            Log.Line("move: " + plan.Bytes + " bytes, written and read back " + sent + "; " + plan.Summary());
            var result = new Result { Bytes = plan.Bytes, Grows = plan.Grows };
            // (with Secure Boot, the disk gets a secret of this PC, as one that is installed does)
            if (plan.HasCertificate)
            {
                result.Known = false;
                using (var job = new SbJob { Enabled = true, Firmware = firmware })
                {
                    DiskInfo written = null;
                    try { written = pin.Now(); }
                    catch (DiskChangedException) { }
                    PartitionInfo system, storage;
                    if (written != null && Disks.FindHades(written, out system, out storage) && pin.PartitionGuid(storage.Offset) == plan.Ids.Storage)
                    {
                        Operations.ProveDrive(job, pin, storage, plan.Ids.Storage);
                        result.Known = job.Drive != null && job.Drive.Written;
                    }
                    else Log.Line("move: the storage of the disk that was written was not found: no secret of the drive");
                }
            }
            return result;
        }
    }
}
