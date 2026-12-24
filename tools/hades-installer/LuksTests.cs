// LibreELEC Hades installer for Windows: the checks of a storage that a person encrypted (Luks.cs), part of the self-test. Everything is made up,
// in memory; the start of the storage is of cryptsetup (MoveVectors.Locked).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        const string LockedUuid = "11111111-2222-4333-8444-555555555555", OtherUuid = "99999999-8888-4777-8666-555555555555";

        static Func<long, int, byte[]> ReadOf(byte[] data) { return delegate(long at, int n) { return Der.Slice(data, (int)at, (int)at + n); }; }

        // The start of an encrypted storage with that UUID
        static byte[] LockedStart(string uuid)
        {
            byte[] data = Gunzip(MoveVectors.Locked);
            foreach (KeyValuePair<long, byte[]> h in Luks.WithUuid(ReadOf(data), uuid)) h.Value.CopyTo(data, (int)h.Key);
            return data;
        }

        // What Luks.WithUuid says of it once it was changed; null: it gives it another UUID
        static string LockedRefused(Action<byte[]> how, bool sums = false)
        {
            byte[] data = Gunzip(MoveVectors.Locked);
            how(data);
            if (sums)
                foreach (int at in new[] { 0, 65536 })
                    using (var sha = SHA256.Create())
                    {
                        Array.Clear(data, at + 448, 64);
                        sha.ComputeHash(data, at, 65536).CopyTo(data, at + 448);
                    }
            try { Luks.WithUuid(ReadOf(data), OtherUuid); return null; }
            catch (InvalidDataException e) { return e.Message; }
        }

        // A file in the root of the boot partition of the drive of the tests, of one cluster at most
        static void AddFile(SparseDisk disk, string name, string shortName, string text)
        {
            string why;
            Fat16 fat = Fat16.Open(delegate(long at, int n) { return disk.Get(MoveSystem + at, n); }, MoveStorage - MoveSystem, out why);
            int c = 2, e = 0;
            while (fat.Table[c] != 0) ++c;
            byte[] root = (byte[])fat.Root.Clone(), entry = LongName(name, shortName), data = Encoding.ASCII.GetBytes(text);
            while (root[e] != 0) e += 32;
            BitConverter.GetBytes((ushort)c).CopyTo(entry, entry.Length - 6);
            BitConverter.GetBytes((uint)data.Length).CopyTo(entry, entry.Length - 4);
            entry.CopyTo(root, e);
            disk.Put(MoveSystem + fat.RootAt, root);
            disk.Put(MoveSystem + fat.ClusterAt(c), data);
            for (int k = 0; k < fat.Fats; ++k) disk.Put(MoveSystem + fat.FatAt + (long)k * fat.FatSectors * Fat16.Sector + 2 * c, new byte[] { 0xFF, 0xFF });
        }

        static bool LockedWorks(SparseDisk disk)
        {
            string why;
            return Luks.Working(Fat16.Open(delegate(long at, int n) { return disk.Get(MoveSystem + at, n); }, MoveStorage - MoveSystem, out why));
        }

        static void LuksTests()
        {
            byte[] old = Gunzip(MoveVectors.Locked), now = LockedStart(OtherUuid);
            bool only = true, first = false, second = false;
            for (int i = 0; i < old.Length; ++i)
            {
                if (old[i] == now[i]) continue;
                int at = i % 65536;
                only &= at >= 168 && at < 204 || at >= 448 && at < 480;
                if (i < 65536) first = true; else second = true;
            }
            Check("encrypted: a LUKS2 of cryptsetup is known, with its UUID; another UUID changes it in its two headers, and their sums, and nothing else",
                  Luks.Is(old) && Luks.Uuid(old) == LockedUuid && Luks.Uuid(now) == OtherUuid && only && first && second);
            var half = new byte[512];
            Buffer.BlockCopy(old, 0, half, 0, 8);
            Check("... one whose first block is still to be written is known, without a UUID; an ext4, zeros and nothing are none", Luks.Is(half) && Luks.Uuid(half) == null &&
                  !Luks.Is(new byte[512]) && !Luks.Is(new byte[0]) && !Luks.Is(null) && !Luks.Is(Encoding.ASCII.GetBytes("LUKS")) && Luks.Uuid(new byte[512]) == null);
            Check("... a header that is damaged, either of the two, one that says another size and one with two UUIDs get no other",
                  LockedRefused(delegate { }) == null && LockedRefused(delegate(byte[] b) { b[5000] ^= 1; }) != null && LockedRefused(delegate(byte[] b) { b[65536 + 5000] ^= 1; }) != null &&
                  LockedRefused(delegate(byte[] b) { b[12] ^= 1; }) != null && (LockedRefused(delegate(byte[] b) { b[65536 + 168] = (byte)'2'; }, true) ?? "").Contains("two UUIDs"));
            Check("... nor one that is being converted", (LockedRefused(delegate(byte[] b) { Encoding.ASCII.GetBytes("online-reencrypt").CopyTo(b, 60000); }, true) ?? "").Contains("being converted"));

            // the check, the copy of the settings
            DriveCheck c = new MadeDrive { Locked = true }.Check();
            Check("check: an encrypted storage is not one that could not be read; the boot menus name it, and nothing is to be repaired: " + c.Storage.Text,
                  c.Storage.Text.StartsWith("Encrypted") && !c.Broken && c.Start.Text.Contains("in place"));
            c = new MadeDrive { Locked = true, Names = OtherUuid }.Check();
            Check("... and menus that name another storage are told: " + c.Start.Text, c.Start.Broken);
            SettingsCopy copy = SettingsCopy.Of(new MemoryStream(now, false), now.Length, null);
            Check("the copy of the settings: none of it is read, and it says where Hades makes one", copy.Encrypted && copy.Files == 0 && SettingsCopy.FromHades.Contains("Create System"));

            // a conversion under way
            var ways = new[]
            {
                new object[] { "encrypting", "hades-crypt", "on yes\ndo encrypt\nstep 3\n", true }, new object[] { "its other copy", "hades-crypt.2", "do decrypt\n", true },
                new object[] { "at rest", "hades-crypt", "on yes\n", false }, new object[] { "a word like it", "hades-crypt", "on yes\nundo x\n", false },
                new object[] { "only what is to be written", "hades-crypt.list", "x", true }, new object[] { "only the header", "hades-crypt.out", "x", true }
            };
            string finish = Luks.LetItFinish;
            foreach (object[] way in ways)
            {
                SparseDisk d = MoveDrive(false, true);
                AddFile(d, (string)way[1], "HADES-~9   ", (string)way[2]);
                string said = null;
                try { PlanOf(d); }
                catch (MoveException e) { said = e.Message; }
                Check("one that Hades is encrypting, or whose encryption it takes off, is told, and it does not move: " + way[0], LockedWorks(d) == (bool)way[3] &&
                      said == ((bool)way[3] ? finish : null));
            }
            {
                SparseDisk d = MoveDrive();
                AddFile(d, "hades-crypt", "HADES-~8   ", "on yes\n");
                AddFile(d, "hades-crypt.list", "HADES-~9   ", "x");
                Check("... a list that is over is nothing under way", !LockedWorks(d));
                d = MoveDrive();
                AddFile(d, "hades-crypt", "HADES-~9   ", "do encrypt\n");
                string said = null;
                try { PlanOf(d); }
                catch (MoveException e) { said = e.Message; }
                Check("... also before anything of its storage says so", said == finish);
            }

            // what has its keys besides its start: the copies of its header on the boot partition
            {
                SparseDisk d = MoveDrive(false, true);
                AddFile(d, "hades-crypt", "HADES-~6   ", "on yes\n");
                AddFile(d, "hades-crypt.header", "HADES-~7   ", "keys of the header");
                AddFile(d, "hades-crypt.out.new", "HADES-~8   ", "keys of the way back");
                AddFile(d, "hades-crypt.headers", "HADES-~9   ", "another file");
                string why, held = "";
                List<long[]> copies = Luks.Copies(Fat16.Open(delegate(long at, int n) { return d.Get(MoveSystem + at, n); }, MoveStorage - MoveSystem, out why));
                foreach (long[] s in copies) held += Encoding.ASCII.GetString(d.Get(MoveSystem + s[0], (int)s[1]));
                Check("remove: the copies of the header of an encrypted storage are found on the boot partition, and nothing else of it", held.Contains("keys of the header") &&
                      held.Contains("keys of the way back") && !held.Contains("on yes") && !held.Contains("another file"));
            }

            // to another disk
            {
                SparseDisk from = MoveDrive(true, true), to = OtherDisk(60L << 20);
                MovePlan plan = PlanOf(from);
                plan.Prepare(to.Length, true, TestMoveIds());
                plan.Write(to, null, null);
                List<TablePart> parts = DiskTable.Read(to.Get);
                byte[] a = from.Get(MoveStorage, 20 << 20), b = to.Get(parts[1].Start, 20 << 20);
                bool same = true;
                for (int i = 0; i < a.Length; ++i) same &= a[i] == b[i] || i < 512 || i >= 65536 && i < 65536 + 512;
                Check("move: every byte of an encrypted storage goes, as it is, with another UUID in its two headers; its partition is larger, and is not one that Hades grows " +
                      "without opening it", plan.Encrypted && same && Luks.Uuid(b) == TestMoveIds().StorageFs && parts[1].Size > a.Length && (parts[1].Flags & DiskTable.Grow) == 0);
                string small = null;
                try { PlanOf(from).Prepare(plan.Need - 4096, true, null); }
                catch (MoveException e) { small = e.Message; }
                PlanOf(from).Prepare(plan.Need, true, null);
                Check("... to a disk where all of its partition fits, and to no smaller one", (small ?? "").StartsWith("It is too small") && plan.Need == (24L << 20) + ExShape.Up(33 * 512, 4096));
                Func<Action<SparseDisk>, string> refused = delegate(Action<SparseDisk> how)
                {
                    SparseDisk d = MoveDrive(true, true);
                    how(d);
                    try { PlanOf(d); return null; }
                    catch (MoveException e) { return e.Message; }
                };
                Check("... one whose header is damaged does not go", (refused(delegate(SparseDisk d) { d.Put(MoveStorage + 6000, new byte[] { 0x5A }); }) ?? "").Contains("has a fault"));
                Check("... nor one that is only begun", refused(delegate(SparseDisk d) { d.Put(MoveStorage, half); }) == finish);
            }
        }
    }
}
